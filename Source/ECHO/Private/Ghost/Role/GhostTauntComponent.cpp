//GhostTauntComponent.cpp

#include "Ghost/Role/GhostTauntComponent.h"
#include "Combat/EnemyQuery.h"
#include "Enemy/Minion/MinionFormation.h"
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
	for (const FOverlapResult& Result : Overlaps)
	{
		AActor* Enemy = Result.GetActor();
		if (!EnemyQuery::IsAliveEnemy(Enemy) || Taunted.Contains(Enemy)) continue;

		Taunted.Add(Enemy);
		ApplyTauntTo(Enemy);
	}

	if (m_bDebugDraw)
	{
		DrawDebugSphere(GetWorld(), Center, m_Radius, 24, FColor::Red, false, 2.f);
		GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::Red,
			FString::Printf(TEXT("Taunt: %d 体を引き付けた"), Taunted.Num()));
	}
}

void UGhostTauntComponent::ApplyTauntTo(AActor* Enemy)
{
	//※ 仮の実装：敵の「攻撃してきた相手に反撃する」仕組みを使って、タンクへ向かわせる
	//  戦闘中の雑魚にしか効かず、分身を狙う人数の上限も残る
	//  敵担当の挑発機能（EnemyTargeting::ApplyTaunt）ができたら、ここだけ差し替える
	if (UMinionFormation* Formation = Enemy->FindComponentByClass<UMinionFormation>())
	{
		Formation->Provoke(GetOwner());
	}
}