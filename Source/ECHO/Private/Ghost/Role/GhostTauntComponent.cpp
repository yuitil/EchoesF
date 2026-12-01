//GhostTauntComponent.cpp

#include "Ghost/Role/GhostTauntComponent.h"
#include "Combat/EnemyQuery.h"
#include "Enemy/AI/EnemyTargeting.h"
#include "GameFramework/Character.h"
#include "Animation/AnimMontage.h"
#include "NiagaraFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/OverlapResult.h"
#include "Engine/Engine.h"
#include "DrawDebugHelpers.h"
#include "TimerManager.h"

float UGhostTauntComponent::OnSummoned()
{
	ACharacter* Owner = Cast<ACharacter>(GetOwner());
	if (!Owner) return 0.f;

	//叫ぶモーション
	float MontageTime = 0.f;
	if (m_TauntMontage)
	{
		MontageTime = Owner->PlayAnimMontage(m_TauntMontage, m_PlayRate);
	}

	//叫ぶ瞬間に敵を引き付ける
	if (m_ShoutDelay > 0.f)
	{
		GetWorld()->GetTimerManager().SetTimer(m_ShoutTimer, this, &UGhostTauntComponent::Shout, m_ShoutDelay, false);
	}
	else
	{
		Shout();
	}

	//モーションが終わるまで、BT（立ち回り）は待たせる
	return FMath::Max(MontageTime, m_ShoutDelay);
}

void UGhostTauntComponent::Shout()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;

	const FVector Center = Owner->GetActorLocation();

	if (m_ShoutEffect) UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, m_ShoutEffect, Center);
	if (m_ShoutSound)  UGameplayStatics::PlaySoundAtLocation(this, m_ShoutSound, Center);

	//範囲内の、生きている敵を探す
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(Owner);
	GetWorld()->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(m_Radius), Params);

	TSet<AActor*> Taunted;   //当たり判定を複数持つ敵に、2回かけないように
	int32 TauntedCount = 0;
	for (const FOverlapResult& Result : Overlaps)
	{
		AActor* Enemy = Result.GetActor();
		if (!EnemyQuery::IsAliveEnemy(Enemy) || Taunted.Contains(Enemy)) continue;

		Taunted.Add(Enemy);
		if (ApplyTauntTo(Enemy)) { ++TauntedCount; }
	}

	if (m_bDebugDraw)
	{
		DrawDebugSphere(GetWorld(), Center, m_Radius, 24, FColor::Red, false, 2.f);
		GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::Red,
			FString::Printf(TEXT("Taunt: %d 体を引き付けた"), TauntedCount));
	}
}

bool UGhostTauntComponent::ApplyTauntTo(AActor* Enemy)
{
	//敵のターゲット選択に、タンクへの挑発を渡す。
	auto* Targeting = Enemy->FindComponentByClass<UEnemyTargeting>();
	if (!Targeting || m_TauntDuration <= 0.f) { return false; }

	auto* Tank = GetOwner();
	Targeting->ApplyTaunt(Tank, m_TauntDuration);
	return Targeting->GetTauntTarget() == Tank;
}
