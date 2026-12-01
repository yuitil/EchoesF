//GhostTauntComponent.h
//タンクの役割：召喚されたときに叫んで、周りの敵を引き付ける

#pragma once

#include "CoreMinimal.h"
#include "Ghost/Role/GhostRoleComponent.h"
#include "GhostTauntComponent.generated.h"

class UAnimMontage;
class UNiagaraSystem;
class USoundBase;

UCLASS(ClassGroup = (Ghost), meta = (BlueprintSpawnableComponent))
class ECHO_API UGhostTauntComponent : public UGhostRoleComponent
{
	GENERATED_BODY()

public:
	virtual float OnSummoned() override;

protected:
	//叫ぶモーション
	UPROPERTY(EditAnywhere, Category = "Ghost|Taunt")
	TObjectPtr<UAnimMontage> m_TauntMontage;

	//モーションの再生速度
	UPROPERTY(EditAnywhere, Category = "Ghost|Taunt", meta = (ClampMin = "0.1"))
	float m_PlayRate = 1.f;

	//モーションが始まってから叫ぶ（敵を引き付ける）までの時間
	UPROPERTY(EditAnywhere, Category = "Ghost|Taunt", meta = (ClampMin = "0"))
	float m_ShoutDelay = 0.4f;

	//引き付ける範囲（半径 cm）
	UPROPERTY(EditAnywhere, Category = "Ghost|Taunt", meta = (ClampMin = "100"))
	float m_Radius = 1200.f;

	//敵がタンクを狙う時間（秒）
	UPROPERTY(EditAnywhere, Category = "Ghost|Taunt", meta = (ClampMin = "0"))
	float m_TauntDuration = 5.f;

	//叫んだ瞬間のエフェクトと音
	UPROPERTY(EditAnywhere, Category = "Ghost|Taunt|Effect")
	TObjectPtr<UNiagaraSystem> m_ShoutEffect;

	UPROPERTY(EditAnywhere, Category = "Ghost|Taunt|Effect")
	TObjectPtr<USoundBase> m_ShoutSound;

	//引き付ける範囲と、引き付けた数を表示する
	UPROPERTY(EditAnywhere, Category = "Ghost|Taunt|Debug")
	bool m_bDebugDraw = false;

private:
	FTimerHandle m_ShoutTimer;

	//叫ぶ：範囲内の敵を探して引き付ける
	void Shout();

	//1体の敵を引き付ける
	bool ApplyTauntTo(AActor* Enemy);
};
