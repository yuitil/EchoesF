//BTTask_GhostShoot.cpp

#include "Ghost/AI/BTTask_GhostShoot.h"
#include "Ghost/Role/GhostArcherComponent.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"

UBTTask_GhostShoot::UBTTask_GhostShoot()
{
	NodeName = TEXT("Ghost Shoot");
	bNotifyTick = true;
}

EBTNodeResult::Type UBTTask_GhostShoot::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	const AAIController* AIC = OwnerComp.GetAIOwner();
	APawn* Pawn = AIC ? AIC->GetPawn() : nullptr;
	UGhostArcherComponent* Archer = Pawn ? Pawn->FindComponentByClass<UGhostArcherComponent>() : nullptr;
	const UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!Archer || !BB) return EBTNodeResult::Failed;

	AActor* Target = Cast<AActor>(BB->GetValueAsObject(TEXT("TargetEnemy")));
	const float Duration = Archer->Shoot(Target);
	if (Duration <= 0.f) return EBTNodeResult::Failed;

	CastInstanceNodeMemory<FBTGhostShootMemory>(NodeMemory)->Remaining = Duration;
	return EBTNodeResult::InProgress;
}

void UBTTask_GhostShoot::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	FBTGhostShootMemory* Mem = CastInstanceNodeMemory<FBTGhostShootMemory>(NodeMemory);
	Mem->Remaining -= DeltaSeconds;

	//撃ち終わったら成功
	if (Mem->Remaining <= 0.f)
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
	}
}
