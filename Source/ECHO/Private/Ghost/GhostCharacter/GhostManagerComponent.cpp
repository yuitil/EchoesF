//GhostManagerComponent.cpp

#include "Ghost/GhostCharacter/GhostManagerComponent.h"
#include "Ghost/GhostCharacter/GhostCharacter.h"
#include "Ghost/GhostEnemy/GhostEnemyComponent.h"
#include "Ghost/Data/GhostTypeData.h"
#include "Player/ActionCharacter.h"
#include "Player/CombatComponent.h"
#include "Player/GhostRecorderComponent.h"
#include "Engine/Engine.h"
#include "TimerManager.h"

UGhostManagerComponent::UGhostManagerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UGhostManagerComponent::BeginPlay()
{
	Super::BeginPlay();

	m_Recorder = GetOwner()->FindComponentByClass<UGhostRecorderComponent>();
	m_ActiveGhosts.SetNum(m_GhostTypes.Num());
	m_RecastEndTime.Init(0.f, m_GhostTypes.Num());
	m_RecastTimers.SetNum(m_GhostTypes.Num());

	//最初の枠に種類がなければ、種類のある枠まで進めておく
	if (!GetTypeData(m_SelectedIndex))
	{
		CycleSelection(+1);
	}
}

void UGhostManagerComponent::CycleSelection(int32 Direction)
{
	const int32 Num = m_GhostTypes.Num();
	if (Num == 0 || Direction == 0) return;

	const int32 Step = (Direction > 0) ? 1 : -1;
	int32 Index = m_SelectedIndex;
	for (int32 i = 0; i < Num; ++i)
	{
		Index = (Index + Step + Num) % Num;
		if (!GetTypeData(Index)) continue;   //未設定の枠は飛ばす

		if (Index != m_SelectedIndex)
		{
			m_SelectedIndex = Index;
			m_DismissPendingIndex = INDEX_NONE;   //選び直したら、消す準備は取り消し
			OnSlotsChanged.Broadcast();
		}
		return;
	}
}

void UGhostManagerComponent::OnSummonPressed()
{
	const int32 Index = m_SelectedIndex;

	//出ていなければ召喚
	if (!IsActive(Index))
	{
		TrySummon(Index);
		return;
	}

	//出ている種類：1回目は「消す準備」、受付時間内の2回目で消す
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (m_DismissPendingIndex == Index && Now <= m_DismissPendingUntil)
	{
		Dismiss(Index);
	}
	else
	{
		m_DismissPendingIndex = Index;
		m_DismissPendingUntil = Now + m_DismissWindow;
		DebugLog(TEXT("Ghost: もう一度押すと消える"), FColor::Yellow);
		OnSlotsChanged.Broadcast();
	}
}

bool UGhostManagerComponent::TrySummon(int32 Index)
{
	AActionCharacter* Owner = Cast<AActionCharacter>(GetOwner());
	const UGhostTypeData* Type = GetTypeData(Index);
	if (!Owner || !Type || !Type->GhostClass || !m_ActiveGhosts.IsValidIndex(Index))
	{
		DebugLog(TEXT("Ghost: この枠は種類が未設定"), FColor::Orange);
		return false;
	}

	//リキャスト中
	if (GetRecastRatio(Index) < 1.f)
	{
		const float Remain = m_RecastEndTime[Index] - GetWorld()->GetTimeSeconds();
		DebugLog(FString::Printf(TEXT("Ghost: リキャスト中（あと %.1f 秒）"), Remain), FColor::Orange);
		return false;
	}

	//ゲージが足りるか（減らすのは、出せたあと）
	if (Owner->GetEnergyStock() < Type->m_StockCost)
	{
		DebugLog(TEXT("Ghost: ゲージが足りない"), FColor::Red);
		return false;
	}

	//プレイヤーから見た位置に出す
	const FRotator OwnerRot = Owner->GetActorRotation();
	const FVector SpawnLoc = Owner->GetActorLocation() + OwnerRot.RotateVector(SpawnOffset);

	FActorSpawnParameters Params;
	Params.Owner = Owner;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	AGhostCharacter* Ghost = GetWorld()->SpawnActor<AGhostCharacter>(Type->GhostClass, SpawnLoc, OwnerRot, Params);
	if (!Ghost) return false;

	Owner->TryConsumeEnergyStock(Type->m_StockCost);

	//行動記録（BT を種類で決めていないときの、傾向の判定に使う）を渡して行動開始
	const TArray<FGhostActionData> Snapshot = m_Recorder
		? m_Recorder->GetSnapshot(m_SnapshotDuration)
		: TArray<FGhostActionData>();
	Ghost->InitializeGhost(Snapshot, Type);

	//消えたら枠を空けてリキャスト／状態の変化を UI に伝える／分身の攻撃でもエネルギーを得る
	Ghost->OnDestroyed.AddDynamic(this, &UGhostManagerComponent::HandleGhostDestroyed);
	if (Ghost->EnemyComponent)
	{
		Ghost->EnemyComponent->OnStateChanged.AddDynamic(this, &UGhostManagerComponent::HandleGhostStateChanged);
	}
	if (Ghost->CombatComponent)
	{
		Ghost->CombatComponent->OnHitEnemy.AddUObject(this, &UGhostManagerComponent::HandleGhostHitEnemy);
	}

	m_ActiveGhosts[Index] = Ghost;
	OnSlotsChanged.Broadcast();
	return true;
}

void UGhostManagerComponent::Dismiss(int32 Index)
{
	m_DismissPendingIndex = INDEX_NONE;

	AGhostCharacter* Ghost = m_ActiveGhosts.IsValidIndex(Index) ? m_ActiveGhosts[Index].Get() : nullptr;
	if (!Ghost) return;

	//寿命が尽きたときと同じ消え方（状態を Dead にしてから消す）
	//→ HandleGhostDestroyed で枠が空き、リキャストが始まる
	if (Ghost->EnemyComponent)
	{
		Ghost->EnemyComponent->Vanish();
	}
	else
	{
		Ghost->Destroy();
	}
}

void UGhostManagerComponent::DestroyAllGhosts()
{
	for (const TWeakObjectPtr<AGhostCharacter>& G : TArray<TWeakObjectPtr<AGhostCharacter>>(m_ActiveGhosts))
	{
		if (AGhostCharacter* Ghost = G.Get())
		{
			Ghost->Destroy();
		}
	}

	//やられて復帰したときは、すぐ呼べるようにリキャストをなくす
	for (float& EndTime : m_RecastEndTime)
	{
		EndTime = 0.f;
	}

	//リキャストをなくしたので、「呼べるようになった」の通知も出さない
	for (FTimerHandle& Timer : m_RecastTimers)
	{
		GetWorld()->GetTimerManager().ClearTimer(Timer);
	}

	m_DismissPendingIndex = INDEX_NONE;
	OnSlotsChanged.Broadcast();
}

const UGhostTypeData* UGhostManagerComponent::GetTypeData(int32 Index) const
{
	return m_GhostTypes.IsValidIndex(Index) ? m_GhostTypes[Index].Get() : nullptr;
}

bool UGhostManagerComponent::IsActive(int32 Index) const
{
	return m_ActiveGhosts.IsValidIndex(Index) && m_ActiveGhosts[Index].IsValid();
}

float UGhostManagerComponent::GetLifeRatio(int32 Index) const
{
	const AGhostCharacter* Ghost = IsActive(Index) ? m_ActiveGhosts[Index].Get() : nullptr;
	return (Ghost && Ghost->EnemyComponent) ? Ghost->EnemyComponent->GetRemainingTimeNormalized() : 0.f;
}

float UGhostManagerComponent::GetRecastRatio(int32 Index) const
{
	const UGhostTypeData* Type = GetTypeData(Index);
	if (!Type || !m_RecastEndTime.IsValidIndex(Index) || Type->m_RecastTime <= 0.f) return 1.f;

	const float Remain = m_RecastEndTime[Index] - GetWorld()->GetTimeSeconds();
	return (Remain <= 0.f) ? 1.f : FMath::Clamp(1.f - Remain / Type->m_RecastTime, 0.f, 1.f);
}

bool UGhostManagerComponent::IsDismissPending(int32 Index) const
{
	return Index == m_DismissPendingIndex && GetWorld()->GetRealTimeSeconds() <= m_DismissPendingUntil;
}

bool UGhostManagerComponent::CanSummon(int32 Index) const
{
	const UGhostTypeData* Type = GetTypeData(Index);
	const AActionCharacter* Owner = Cast<AActionCharacter>(GetOwner());
	return Type && Type->GhostClass && Owner
		&& !IsActive(Index)
		&& GetRecastRatio(Index) >= 1.f
		&& Owner->GetEnergyStock() >= Type->m_StockCost;
}

void UGhostManagerComponent::GetSlotStates(TArray<EGhostLifecycleState>& OutStates) const
{
	OutStates.Reset();
	for (const TWeakObjectPtr<AGhostCharacter>& G : m_ActiveGhosts)
	{
		const AGhostCharacter* Ghost = G.Get();
		OutStates.Add((Ghost && Ghost->EnemyComponent)
			? Ghost->EnemyComponent->GetLifecycleState()
			: EGhostLifecycleState::Dead);
	}
}

void UGhostManagerComponent::DebugLog(const FString& Message, const FColor& Color) const
{
	if (m_bDebugLog && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 1.5f, Color, Message);
	}
}

void UGhostManagerComponent::HandleGhostDestroyed(AActor* DestroyedActor)
{
	const float Now = GetWorld()->GetTimeSeconds();
	for (int32 i = 0; i < m_ActiveGhosts.Num(); ++i)
	{
		//消える途中の分身も比べられるように、破棄予定のものも含めて取り出す
		if (m_ActiveGhosts[i].Get(true) != DestroyedActor) continue;

		m_ActiveGhosts[i].Reset();
		if (m_DismissPendingIndex == i) m_DismissPendingIndex = INDEX_NONE;

		//消えた理由（寿命が尽きた・自分で消した）にかかわらず、リキャストを始める
		if (const UGhostTypeData* Type = GetTypeData(i))
		{
			m_RecastEndTime[i] = Now + Type->m_RecastTime;

			//リキャストが終わった瞬間を知らせる（プレイヤーのオーラなど）
			if (Type->m_RecastTime > 0.f && m_RecastTimers.IsValidIndex(i))
			{
				GetWorld()->GetTimerManager().SetTimer(m_RecastTimers[i],
					FTimerDelegate::CreateUObject(this, &UGhostManagerComponent::HandleRecastFinished, i),
					Type->m_RecastTime, false);
			}
		}
	}
	OnSlotsChanged.Broadcast();
}

void UGhostManagerComponent::HandleGhostStateChanged(EGhostLifecycleState NewState)
{
	OnSlotsChanged.Broadcast();
}

void UGhostManagerComponent::HandleGhostHitEnemy(float EnergyGain)
{
	OnGhostHitEnemy.Broadcast(EnergyGain);
}

void UGhostManagerComponent::HandleRecastFinished(int32 Index)
{
	OnGhostReady.Broadcast(Index);
	OnSlotsChanged.Broadcast();
}
