//GhostFieldComponent.cpp

#include "Ghost/Role/GhostFieldComponent.h"
#include "Player/ActionCharacter.h"
#include "GameFramework/Character.h"
#include "Animation/AnimMontage.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "Components/DecalComponent.h"
#include "Kismet/GameplayStatics.h"
#include "DrawDebugHelpers.h"
#include "TimerManager.h"
#include "Engine/Engine.h"

float UGhostFieldComponent::OnSummoned()
{
	ACharacter* Owner = Cast<ACharacter>(GetOwner());
	if (!Owner) return 0.f;

	//フィールドを作るモーション
	float MontageTime = 0.f;
	if (m_SummonMontage)
	{
		MontageTime = Owner->PlayAnimMontage(m_SummonMontage, m_PlayRate);
	}

	//少し待ってからフィールドを作る
	if (m_FieldDelay > 0.f)
	{
		GetWorld()->GetTimerManager().SetTimer(m_FieldTimer, this, &UGhostFieldComponent::CreateField, m_FieldDelay, false);
	}
	else
	{
		CreateField();
	}

	//モーションが終わるまで、BT は待たせる
	return FMath::Max(MontageTime, m_FieldDelay);
}

void UGhostFieldComponent::CreateField()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;

	//フィールダーの前方。地面の高さに合わせる
	FVector Center = Owner->GetActorLocation() + Owner->GetActorForwardVector().GetSafeNormal2D() * m_FieldDistance;

	FCollisionQueryParams Params;
	Params.AddIgnoredActor(Owner);
	if (AActor* Player = GetPlayer()) Params.AddIgnoredActor(Player);

	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Center + FVector(0.f, 0.f, 200.f), Center - FVector(0.f, 0.f, 1000.f),
		ECC_WorldStatic, Params))
	{
		Center = Hit.ImpactPoint;
	}
	m_FieldCenter = Center;

	//見た目（地面の円とエフェクト）
	if (m_FieldDecalMaterial)
	{
		m_Decal = UGameplayStatics::SpawnDecalAtLocation(this, m_FieldDecalMaterial,
			FVector(200.f, m_Radius, m_Radius), Center, FRotator(-90.f, 0.f, 0.f));
	}
	if (m_FieldEffect)
	{
		m_FieldFX = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, m_FieldEffect, Center);
	}

	//ここから、プレイヤーが中にいるかを調べ続ける
	GetWorld()->GetTimerManager().SetTimer(m_CheckTimer, this, &UGhostFieldComponent::CheckPlayer, 0.1f, true, 0.f);
}

void UGhostFieldComponent::CheckPlayer()
{
	AActionCharacter* Player = GetPlayer();

	//横の距離が半径以内で、高さが大きく離れていなければ「中にいる」
	bool bInside = false;
	if (Player)
	{
		const FVector P = Player->GetActorLocation();
		bInside = FVector::DistSquared2D(P, m_FieldCenter) <= FMath::Square(m_Radius)
			&& FMath::Abs(P.Z - m_FieldCenter.Z) <= m_HeightRange;
	}

	//範囲の表示（プレイヤーが見つからなくても描く）
	if (m_bDebugDraw)
	{
		DrawDebugCircle(GetWorld(), m_FieldCenter + FVector(0.f, 0.f, 5.f), m_Radius, 48,
			bInside ? FColor::Yellow : FColor::White, false, 0.11f, 0, 3.f,
			FVector(1.f, 0.f, 0.f), FVector(0.f, 1.f, 0.f), false);
	}

	if (Player)
	{
		SetPlayerInside(bInside);
	}
}

void UGhostFieldComponent::SetPlayerInside(bool bInside)
{
	if (bInside == m_bPlayerInside) return;
	m_bPlayerInside = bInside;

	AActionCharacter* Player = GetPlayer();
	if (!Player) return;

	if (m_bDebugDraw && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 2.f, bInside ? FColor::Yellow : FColor::White,
			bInside
			? FString::Printf(TEXT("Field: 入った（攻撃 x%.1f / エネルギー x%.1f）"), m_AttackRate, m_EnergyRate)
			: FString(TEXT("Field: 出た（通常）")));
	}

	if (bInside)
	{
		//入った：バフをかけて、プレイヤーにエフェクトを付ける
		Player->SetFieldBuff(m_AttackRate, m_EnergyRate);
		if (m_BuffEffect)
		{
			m_BuffFX = UNiagaraFunctionLibrary::SpawnSystemAttached(m_BuffEffect, Player->GetRootComponent(), NAME_None,
				FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget, true);
		}
	}
	else
	{
		//出た：バフとエフェクトを外す
		Player->SetFieldBuff(1.f, 1.f);
		if (UNiagaraComponent* FX = m_BuffFX.Get())
		{
			FX->DestroyComponent();
		}
		m_BuffFX.Reset();
	}
}

void UGhostFieldComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	//フィールダーが消えたら、バフも見た目も全部消す
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(m_FieldTimer);
		World->GetTimerManager().ClearTimer(m_CheckTimer);
	}
	SetPlayerInside(false);

	if (UDecalComponent* Decal = m_Decal.Get()) Decal->DestroyComponent();
	if (UNiagaraComponent* FX = m_FieldFX.Get()) FX->DestroyComponent();

	Super::EndPlay(EndPlayReason);
}

AActionCharacter* UGhostFieldComponent::GetPlayer() const
{
	//分身の Owner は Possess のときに AIController へ上書きされるので、
	//Owner はたどらず、操作中のプレイヤー（0番）を取る
	return Cast<AActionCharacter>(UGameplayStatics::GetPlayerCharacter(this, 0));
}
