//BTTask_GhostFlee.cpp

#include "Ghost/AI/BTTask_GhostFlee.h"
#include "Ghost/Role/GhostArcherComponent.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"

static UGhostArcherComponent* GetArcher(UBehaviorTreeComponent& OwnerComp)
{
	const AAIController* AIC = OwnerComp.GetAIOwner();
	const APawn* Pawn = AIC ? AIC->GetPawn() : nullptr;
	return Pawn ? Pawn->FindComponentByClass<UGhostArcherComponent>() : nullptr;
}

UBTTask_GhostFlee::UBTTask_GhostFlee()
{
	NodeName = TEXT("Ghost Flee");
	bNotifyTick = true;
}

EBTNodeResult::Type UBTTask_GhostFlee::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	AAIController* AIC = OwnerComp.GetAIOwner();
	UGhostArcherComponent* Archer = GetArcher(OwnerComp);
	if (!AIC || !Archer) return EBTNodeResult::Failed;

	//逃げる先がなければ（囲まれているなど）、あきらめて元の行動に戻る
	FVector Dest;
	if (!Archer->GetFleeLocation(Dest))
	{
		Archer->FinishFlee();
		return EBTNodeResult::Failed;
	}

	CastInstanceNodeMemory<FBTGhostFleeMemory>(NodeMemory)->Elapsed = 0.f;

	const EPathFollowingRequestResult::Type Result = AIC->MoveToLocation(Dest, m_AcceptRadius);
	if (Result == EPathFollowingRequestResult::Failed)
	{
		Archer->FinishFlee();
		return EBTNodeResult::Failed;
	}
	if (Result == EPathFollowingRequestResult::AlreadyAtGoal)
	{
		Archer->FinishFlee();
		return EBTNodeResult::Succeeded;
	}
	return EBTNodeResult::InProgress;
}

void UBTTask_GhostFlee::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	AAIController* AIC = OwnerComp.GetAIOwner();
	FBTGhostFleeMemory* Mem = CastInstanceNodeMemory<FBTGhostFleeMemory>(NodeMemory);
	Mem->Elapsed += DeltaSeconds;

	//着いた（移動が止まった）か、時間切れなら終わり
	const bool bArrived = !AIC || AIC->GetMoveStatus() == EPathFollowingStatus::Idle;
	if (bArrived || Mem->Elapsed >= m_MaxDuration)
	{
		if (AIC) AIC->StopMovement();
		if (UGhostArcherComponent* Archer = GetArcher(OwnerComp)) Archer->FinishFlee();
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
	}
}

EBTNodeResult::Type UBTTask_GhostFlee::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	if (AAIController* AIC = OwnerComp.GetAIOwner()) AIC->StopMovement();
	if (UGhostArcherComponent* Archer = GetArcher(OwnerComp)) Archer->FinishFlee();
	return EBTNodeResult::Aborted;
}
