//BTTask_GhostShoot.h
//アーチャーが、ブラックボードの TargetEnemy へ1発撃ち、撃ち終わるまで待つ

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BTTask_GhostShoot.generated.h"

//タスク実行中の状態（分身ごとに別々に持つ）
struct FBTGhostShootMemory
{
	float Remaining = 0.f;
};

UCLASS()
class ECHO_API UBTTask_GhostShoot : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_GhostShoot();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual uint16 GetInstanceMemorySize() const override { return sizeof(FBTGhostShootMemory); }

protected:
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
};
