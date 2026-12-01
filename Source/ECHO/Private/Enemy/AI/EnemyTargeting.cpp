#include "Enemy/AI/EnemyTargeting.h"
#include "Enemy/Core/EnemyCharacterBase.h"
#include "Ghost/GhostCharacter/GhostCharacter.h"
#include "Ghost/GhostEnemy/GhostEnemyComponent.h"
#include "Kismet/GameplayStatics.h"
#include "EngineUtils.h"
#include "AIController.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Enemy/Minion/MinionFormation.h"
#include "Enemy/Minion/MinionCombatDirector.h"
#include "Enemy/Minion/MinionEnemyCharacter.h"
#include "Engine/World.h"

//攻撃対象にできる相手か調べる。
bool UEnemyTargeting::IsCandidate(AActor* _actor) const
{
	if (const auto* ghost = Cast<AGhostCharacter>(_actor)) { return m_targetClones && IsAvailableClone(ghost); }
	if (!IsValid(_actor) || _actor->IsHidden() || !_actor->CanBeDamaged()) { return false; }
	return _actor == UGameplayStatics::GetPlayerPawn(this, 0);
}

//召喚や反撃でも、同じ条件で活動中の分身を選ぶ。
bool UEnemyTargeting::IsAvailableClone(const AGhostCharacter* _clone)
{
	if (!IsValid(_clone) || _clone->IsHidden() || !_clone->CanBeDamaged()) { return false; }
	if (!_clone->EnemyComponent) { return false; }

	//現在の状態。
	const auto state = _clone->EnemyComponent->GetLifecycleState();
	return state == EGhostLifecycleState::Friendly || state == EGhostLifecycleState::Warning;
}

//次に相手を選び直す時のために、挑発を記録する。
void UEnemyTargeting::ApplyTaunt(AActor* _taunter, float _duration)
{
	//敵の行動を決める側だけで挑発を受ける。
	const auto* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy || !enemy->HasAuthority() || !CanAcceptTaunt()) { return; }
	if (!FMath::IsFinite(_duration) || _duration <= 0.f || !IsCandidate(_taunter)) { return; }

	//最後に受けた挑発の相手と期限を記録する。
	m_taunter = _taunter;
	m_tauntEnd = GetWorld()->GetTimeSeconds() + _duration;
}

//相手が消えた時や期限が来た時は、挑発を解除する。
AActor* UEnemyTargeting::GetTauntTarget()
{
	//現在の挑発相手。
	auto* taunter = m_taunter.Get();
	const auto* world = GetWorld();
	if (taunter && world && world->GetTimeSeconds() < m_tauntEnd &&
		CanAcceptTaunt() && IsCandidate(taunter))
	{
		return taunter;
	}

	ClearTaunt();
	return nullptr;
}

//記録した相手と期限を消す。
void UEnemyTargeting::ClearTaunt()
{
	m_taunter.Reset();
	m_tauntEnd = 0.;
}

//プレイヤー追跡役は、BPで挑発が有効でも本体を優先する。
bool UEnemyTargeting::CanAcceptTaunt() const
{
	const auto* minion = Cast<AMinionEnemyCharacter>(GetOwner());
	const bool playerHunter = minion && minion->m_role == EMinionRole::PlayerHunter;
	return m_acceptTaunt && !playerHunter;
}

//本体を追う担当は、本体が見えている間は狙いを保つ。
bool UEnemyTargeting::KeepsPlayerTarget(AActor* _target) const
{
	if (!m_keepPlayerDuel || !IsValid(_target)) { return false; }
	auto* player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (_target != player) { return false; }
	const auto* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	const auto* ai = enemy ? Cast<AAIController>(enemy->GetController()) : nullptr;
	if (!ai || !ai->LineOfSightTo(player)) { return false; }
	auto* director = GetWorld()->GetSubsystem<UMinionCombatDirector>();
	return director && director->GetPlayerGuard(player) == enemy;
}

//狙う相手を選ぶ。
AActor* UEnemyTargeting::SelectTarget()
{
	return PickTarget(false);
}

//戦闘の役割を考えて雑魚敵の相手を選ぶ。
AActor* UEnemyTargeting::SelectMinionTarget()
{
	return PickTarget(true);
}

//通常の選択より先に、今の攻撃と挑発を確認する。
AActor* UEnemyTargeting::PickTarget(bool _minion)
{
	//処理の対象となる敵。
	auto* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy) { return nullptr; }

	//攻撃が終わるまでは、挑発されても今の相手を変えない。
	auto* taunter = GetTauntTarget();
	if (enemy->IsActing())
	{
		return IsCandidate(enemy->m_combatTarget) ? enemy->m_combatTarget.Get() : nullptr;
	}
	if (taunter) { return taunter; }

	//挑発がなければ影は元の担当に戻る。
	if (m_lockTarget)
	{
		return IsCandidate(m_fixedTarget.Get()) ? m_fixedTarget.Get() : nullptr;
	}
	return _minion ? PickForFormation(enemy) : PickNearby(enemy);
}

//通常の追跡では、距離と視界から相手を選ぶ。
AActor* UEnemyTargeting::PickNearby(AEnemyCharacterBase* _enemy)
{
	//座標は候補ごとに取り直さず、今回の検索で使い回す。
	const FVector from = _enemy->GetActorLocation();
	auto* current = _enemy->m_combatTarget.Get();
	const bool hasCurrent = IsCandidate(current);
	const float currentRange = hasCurrent ? FVector::Dist2D(from, current->GetActorLocation()) : 0.f;
	const auto* formation = _enemy->FindComponentByClass<UMinionFormation>();
	if (formation && formation->IsProvoked() && hasCurrent && currentRange <= m_range)
	{
		return current;
	}

	//ボスは行動の切れ目で本体へ戻る。影の固定相手は上で処理済み。
	auto* player = UGameplayStatics::GetPlayerPawn(this, 0);
	auto* ai = Cast<AAIController>(_enemy->GetController());
	if (m_trackPlayer && _enemy->IsCombatActive() && IsCandidate(player)) { return player; }

	if (m_preferPlayer && IsCandidate(player) && ai)
	{
		const float distance = FVector::Dist2D(from, player->GetActorLocation());
		if (distance <= m_range && ai->LineOfSightTo(player)) { return player; }
	}

	if (m_followTarget && hasCurrent && (m_chaseRange <= 0.f || currentRange <= m_chaseRange))
	{
		return current;
	}

	//今までで最も適した候補。
	AActor* best = nullptr;

	//候補の選ばれやすさ。
	float score = TNumericLimits<float>::Max();

	//候補として調べる処理。
	auto consider = [&](AActor* _actor)
		{
			if (!IsCandidate(_actor)) { return; }

			//相手までの距離。
			float distance = FVector::Dist2D(_actor->GetActorLocation(), from);
			if (distance > FMath::Max(0.f, m_range) || (ai && !ai->LineOfSightTo(_actor))) { return; }
			if (_actor == current) { distance *= FMath::Clamp(m_keepWeight, 0.f, 1.f); }
			if (distance < score)
			{
				score = distance;
				best = _actor;
			}
		};
	consider(player);
	if (m_targetClones)
	{
		for (TActorIterator<AGhostCharacter> it(GetWorld()); it; ++it)
		{
			consider(*it);
		}
	}

	if (!best && hasCurrent && currentRange <= m_range) { return current; }
	return best;
}

//雑魚敵の役割や反撃を見て、通常の追跡より先に相手を選ぶ。
AActor* UEnemyTargeting::PickForFormation(AEnemyCharacterBase* _enemy)
{
	//集団戦での役割を管理する部品。
	auto* formation = _enemy->FindComponentByClass<UMinionFormation>();

	//今の相手を狙い続ける距離。
	const float keepRange = FMath::Max(m_range, m_giveUpRange);
	const float keepDistance = FMath::Square(keepRange);
	const FVector from = _enemy->GetActorLocation();

	//現在の相手を維持するか。
	auto keep = [&](AActor* _actor)
		{
			return IsCandidate(_actor) && FVector::DistSquared2D(from, _actor->GetActorLocation()) <= keepDistance;
		};

	//プレイヤー担当は分身に釣られず、本体へ戻る。
	auto* player = UGameplayStatics::GetPlayerPawn(this, 0);
	auto* director = GetWorld()->GetSubsystem<UMinionCombatDirector>();
	const bool hasPlayer = IsCandidate(player);
	const bool playerNear = hasPlayer && FVector::Dist2D(from, player->GetActorLocation()) <= m_range;
	const auto* minion = Cast<AMinionEnemyCharacter>(_enemy);
	if (minion && minion->m_role == EMinionRole::PlayerHunter && playerNear) { return player; }

	//射手は一発ごとに判断し直す。接近した分身を放置しない。
	if (minion && minion->m_role == EMinionRole::Ranged) { return PickNearby(_enemy); }
	if (playerNear && m_keepPlayerDuel && director->GetPlayerGuard(player) == _enemy)
	{
		return player;
	}

	auto* counter = formation ? formation->GetCounterTarget() : nullptr;
	if (formation && formation->IsProvoked() && keep(counter))
	{
		if (counter == player || !playerNear || director->CanAssignClone(_enemy, player, counter, m_range, m_cloneRatio, m_cloneLimit))
		{
			return counter;
		}
	}
	if (formation && formation->HasTurn() && keep(_enemy->m_combatTarget))
	{
		return _enemy->m_combatTarget;
	}
	if (!m_preferClones || !m_targetClones) { return PickNearby(_enemy); }

	//敵の行動を操作するAI。
	auto* ai = Cast<AAIController>(_enemy->GetController());

	//今までで最も適した候補。
	AActor* best = nullptr;

	//候補の選ばれやすさ。
	float score = TNumericLimits<float>::Max();
	for (TActorIterator<AGhostCharacter> it(GetWorld()); it; ++it)
	{

		//狙っている相手。
		auto* target = *it;
		if (!IsCandidate(target)) { continue; }
		if (playerNear && !director->CanAssignClone(_enemy, player, target, m_range, m_cloneRatio, m_cloneLimit))
		{
			continue;
		}

		//相手までの距離。
		const FVector to = target->GetActorLocation();
		float distance = FVector::Dist2D(from, to);
		if (distance > m_range || (ai && !ai->LineOfSightTo(target))) { continue; }
		if (!_enemy->m_stationary)
		{

			//目的地までの移動経路。
			auto* path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), from, to, _enemy);
			if (!path || !path->IsValid() || path->IsPartial()) { continue; }
		}
		if (target == _enemy->m_combatTarget) { distance *= FMath::Clamp(m_keepWeight, 0.f, 1.f); }
		if (distance < score)
		{
			score = distance;
			best = target;
		}
	}

	//本体が離れていて、担当をまだ調べていない場合だけ確認する。
	if (best && !playerNear && hasPlayer && m_keepPlayerDuel && director->GetPlayerGuard(player) == _enemy)
	{
		return player;
	}

	if (best) { return best; }

	//分身の担当枠が埋まった時に、通常の近距離抽選で分身へ戻さない。
	if (playerNear && ai && ai->LineOfSightTo(player)) { return player; }
	return PickNearby(_enemy);
}
