//GhostArcherComponent.cpp

#include "Ghost/Role/GhostArcherComponent.h"
#include "Ghost/Role/GhostArrow.h"
#include "Ghost/GhostCharacter/GhostCharacter.h"
#include "Combat/EnemyQuery.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimMontage.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "NavigationSystem.h"
#include "Kismet/GameplayStatics.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "TimerManager.h"

const FName UGhostArcherComponent::FleeKeyName(TEXT("WantsToFlee"));

float UGhostArcherComponent::Shoot(AActor* Target)
{
	ACharacter* Owner = Cast<ACharacter>(GetOwner());
	if (!Owner || !Target || !m_ArrowClass) return 0.f;

	//ターゲットの方へ向き直る（横の向きだけ）
	FVector To = Target->GetActorLocation() - Owner->GetActorLocation();
	To.Z = 0.f;
	if (!To.IsNearlyZero()) Owner->SetActorRotation(To.Rotation());

	//しばらく撃っていなければ、ぶれを元に戻す
	if (GetWorld()->GetTimeSeconds() - m_LastShotTime > m_SpreadResetTime)
	{
		m_ConsecutiveShots = 0;
	}

	m_ShotTarget = Target;

	//モーション（なければ決めた時間だけ待つ）
	float Duration = m_ShotTimeWithoutMontage;
	if (m_ShootMontage)
	{
		const float Length = Owner->PlayAnimMontage(m_ShootMontage, m_PlayRate);
		if (Length > 0.f) Duration = Length;
	}

	//弦を離す瞬間に矢を出す
	GetWorld()->GetTimerManager().SetTimer(m_ReleaseTimer, this, &UGhostArcherComponent::ReleaseArrow,
		FMath::Max(m_ReleaseDelay, 0.01f), false);

	//矢が出る前に BT が次へ進まないようにする
	return FMath::Max(Duration, m_ReleaseDelay + 0.05f);
}

void UGhostArcherComponent::ReleaseArrow()
{
	AGhostCharacter* Owner = Cast<AGhostCharacter>(GetOwner());
	if (!Owner || !m_ArrowClass) return;

	const FVector Start = GetMuzzleLocation();

	//狙う先：ターゲットの中心（いなくなっていたら正面）
	FVector Dir = Owner->GetActorForwardVector();
	const AActor* Target = m_ShotTarget.Get();
	if (Target && EnemyQuery::IsAliveEnemy(Target))
	{
		Dir = (Target->GetActorLocation() - Start).GetSafeNormal();
	}

	//続けて撃つほどぶれる（狙った方向を中心にした円すいの中で、ランダムな向き）
	const float Spread = GetCurrentSpread();
	if (Spread > 0.f)
	{
		Dir = FMath::VRandCone(Dir, FMath::DegreesToRadians(Spread));
	}

	//ダメージなどを渡してから、スポーンを終える（出た瞬間に当たっても正しく処理できるように）
	const FTransform SpawnTM(Dir.Rotation(), Start);
	if (AGhostArrow* Arrow = GetWorld()->SpawnActorDeferred<AGhostArrow>(m_ArrowClass, SpawnTM, Owner, Owner,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
	{
		Arrow->Setup(Owner, m_Damage, m_EnergyGain);
		Arrow->FinishSpawning(SpawnTM);
	}

	if (m_ShootSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, m_ShootSound, Start);
	}

	if (m_bDebugDraw)
	{
		DrawDebugLine(GetWorld(), Start, Start + Dir * 1500.f, FColor::Green, false, 1.f, 0, 2.f);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 1.f, FColor::Green,
				FString::Printf(TEXT("Archer: %d発目 ぶれ %.1f度"), m_ConsecutiveShots + 1, Spread));
		}
	}

	++m_ConsecutiveShots;
	m_LastShotTime = GetWorld()->GetTimeSeconds();
}

float UGhostArcherComponent::GetCurrentSpread() const
{
	return FMath::Min(m_BaseSpread + m_SpreadPerShot * m_ConsecutiveShots, m_MaxSpread);
}

FVector UGhostArcherComponent::GetMuzzleLocation() const
{
	const ACharacter* Owner = Cast<ACharacter>(GetOwner());
	if (!Owner) return FVector::ZeroVector;

	const USkeletalMeshComponent* MeshComp = Owner->GetMesh();
	if (!m_MuzzleSocket.IsNone() && MeshComp && MeshComp->DoesSocketExist(m_MuzzleSocket))
	{
		return MeshComp->GetSocketLocation(m_MuzzleSocket);
	}

	//ソケットがなければ、胸の前から出す
	return Owner->GetActorLocation() + Owner->GetActorForwardVector() * 60.f + FVector(0.f, 0.f, 40.f);
}

void UGhostArcherComponent::OnDamaged(float Damage, AActor* DamageCauser)
{
	//逃げたばかりなら、続けて逃げない
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - m_LastFleeTime < m_FleeCooldown) return;
	m_LastFleeTime = Now;
	m_Threat = DamageCauser;

	//撃っている途中なら、矢を出すのをやめる
	GetWorld()->GetTimerManager().ClearTimer(m_ReleaseTimer);
	if (ACharacter* Owner = Cast<ACharacter>(GetOwner()))
	{
		if (m_ShootMontage) Owner->StopAnimMontage(m_ShootMontage);
	}

	//BT に「逃げたい」と伝える（BT のデコレーターが、今の行動を中断して逃げる枝へ移る）
	if (UBlackboardComponent* BB = GetBlackboard())
	{
		BB->SetValueAsBool(FleeKeyName, true);
	}

	if (m_bDebugDraw && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 1.5f, FColor::Orange, TEXT("Archer: 攻撃を受けた → 逃げる"));
	}
}

bool UGhostArcherComponent::GetFleeLocation(FVector& OutLocation) const
{
	const AActor* Owner = GetOwner();
	if (!Owner) return false;
	const FVector MyLoc = Owner->GetActorLocation();

	//離れる相手：攻撃してきた相手。いなければ狙っている敵
	const AActor* Threat = m_Threat.Get();
	if (!Threat)
	{
		if (const UBlackboardComponent* BB = GetBlackboard())
		{
			Threat = Cast<AActor>(BB->GetValueAsObject(TEXT("TargetEnemy")));
		}
	}

	FVector Away = Threat ? (MyLoc - Threat->GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
	if (Away.IsNearlyZero()) Away = -Owner->GetActorForwardVector().GetSafeNormal2D();

	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());

	//真後ろが壁などで行けなければ、斜め後ろ → 横 の順に試す
	static const float Angles[] = { 0.f, 35.f, -35.f, 70.f, -70.f };
	for (const float Angle : Angles)
	{
		const FVector Dest = MyLoc + Away.RotateAngleAxis(Angle, FVector::UpVector) * m_FleeDistance;
		if (!Nav)
		{
			OutLocation = Dest;
			return true;
		}

		FNavLocation NavLoc;
		if (Nav->ProjectPointToNavigation(Dest, NavLoc, FVector(200.f, 200.f, 300.f)))
		{
			OutLocation = NavLoc.Location;
			if (m_bDebugDraw)
			{
				DrawDebugSphere(GetWorld(), OutLocation, 40.f, 12, FColor::Orange, false, 2.f);
			}
			return true;
		}
	}
	return false;
}

void UGhostArcherComponent::FinishFlee()
{
	m_Threat.Reset();
	m_ConsecutiveShots = 0;   //逃げたあとは、狙いを立て直してから撃つ

	if (UBlackboardComponent* BB = GetBlackboard())
	{
		BB->SetValueAsBool(FleeKeyName, false);
	}
}

void UGhostArcherComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(m_ReleaseTimer);
	}
	Super::EndPlay(EndPlayReason);
}

UBlackboardComponent* UGhostArcherComponent::GetBlackboard() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	AAIController* AIC = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
	return AIC ? AIC->GetBlackboardComponent() : nullptr;
}
