//BTTask_GhostFlee.h
//アーチャーが、攻撃してきた敵から離れる方向へ逃げる
//逃げ終わったら、ブラックボードの WantsToFlee を false に戻す

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BTTask_GhostFlee.generated.h"

struct FBTGhostFleeMemory
{
	float Elapsed = 0.f;
};

UCLASS()
class ECHO_API UBTTask_GhostFlee : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_GhostFlee();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual uint16 GetInstanceMemorySize() const override { return sizeof(FBTGhostFleeMemory); }

protected:
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;

private:
	//逃げる先にこの距離まで近づいたら到着
	UPROPERTY(EditAnywhere, Category = "Ghost", meta = (ClampMin = "10"))
	float m_AcceptRadius = 60.f;

	//念のためのタイムアウト（引っかかって逃げ続けないように）
	UPROPERTY(EditAnywhere, Category = "Ghost", meta = (ClampMin = "0.1"))
	float m_MaxDuration = 2.f;
};
