//AutonomousGhostAIController.cpp

#include "Ghost/AutonomousGhost/AutonomousGhostAIController.h"
#include "BehaviorTree/BehaviorTree.h"
#include "Engine/Engine.h"

void AAutonomousGhostAIController::StartBehavior(UBehaviorTree* TypeTree, const TArray<FGhostActionData>& Snapshot)
{
	UBehaviorTree* Tree = TypeTree ? TypeTree : SelectTree(Snapshot);
	if (Tree)
	{
		RunBehaviorTree(Tree);
	}
	else
	{
		GEngine->AddOnScreenDebugMessage(-1, 3.f, FColor::Red, TEXT("Ghost: BehaviorTree 未設定"));
	}
}

UBehaviorTree* AAutonomousGhostAIController::SelectTree(const TArray<FGhostActionData>& Snapshot) const
{
	int32 AttackCount = 0;
	int32 DodgeCount = 0;
	for (const FGhostActionData& Action : Snapshot)
	{
		if (Action.Type == EGhostActionType::Attack) ++AttackCount;
		else if (Action.Type == EGhostActionType::Dodge) ++DodgeCount;
	}

	const int32 Total = AttackCount + DodgeCount;
	const float AttackRatio = (Total > 0) ? static_cast<float>(AttackCount) / Total : 0.5f;

	UBehaviorTree* Tree = BalancedTree;
	const TCHAR* TypeName = TEXT("Balanced");
	if (AttackRatio >= m_AttackerRatio)
	{
		Tree = AttackerTree;
		TypeName = TEXT("Attacker");
	}
	else if (AttackRatio <= m_DodgerRatio)
	{
		Tree = DodgerTree;
		TypeName = TEXT("Dodger");
	}

	GEngine->AddOnScreenDebugMessage(-1, 3.f, FColor::Green,
		FString::Printf(TEXT("Ghost Type: %s (Attack %d / Dodge %d)"), TypeName, AttackCount, DodgeCount));

	return Tree ? Tree : BalancedTree;
}