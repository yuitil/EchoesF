//GhostReadyAuraComponent.h
//分身のリキャストが終わった瞬間に、プレイヤーの体の周りに、その種類の色のオーラを出す
//（UI を見ていなくても、分身を呼べるようになったことに気づけるように）

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GhostReadyAuraComponent.generated.h"

class UNiagaraSystem;

UCLASS(ClassGroup = (Ghost), meta = (BlueprintSpawnableComponent))
class ECHO_API UGhostReadyAuraComponent : public UActorComponent
{
	GENERATED_BODY()

protected:
	virtual void BeginPlay() override;

	//出すオーラのエフェクト（ユーザーパラメータの Color で色を変えられるもの）
	UPROPERTY(EditAnywhere, Category = "Ghost|ReadyAura")
	TObjectPtr<UNiagaraSystem> m_AuraEffect;

	//エフェクトの色のユーザーパラメータ名
	UPROPERTY(EditAnywhere, Category = "Ghost|ReadyAura")
	FName m_ColorParamName = TEXT("Color");

	//色の明るさ（1 より大きいほど強く光る）
	UPROPERTY(EditAnywhere, Category = "Ghost|ReadyAura", meta = (ClampMin = "0"))
	float m_Intensity = 5.f;

	//出す位置のずれ（0 = 足元。カプセルの底）
	UPROPERTY(EditAnywhere, Category = "Ghost|ReadyAura")
	FVector m_Offset = FVector::ZeroVector;

private:
	void HandleGhostReady(int32 Index);
};