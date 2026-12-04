//GhostFieldComponent.h
//フィールダーの役割：目の前にフィールドを作り、中にいるプレイヤーを強化する（攻撃力・エネルギー吸収率）

#pragma once

#include "CoreMinimal.h"
#include "Ghost/Role/GhostRoleComponent.h"
#include "GhostFieldComponent.generated.h"

class UAnimMontage;
class UNiagaraSystem;
class UNiagaraComponent;
class UMaterialInterface;
class UDecalComponent;
class AActionCharacter;

UCLASS(ClassGroup = (Ghost), meta = (BlueprintSpawnableComponent))
class ECHO_API UGhostFieldComponent : public UGhostRoleComponent
{
	GENERATED_BODY()

public:
	virtual float OnSummoned() override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	//フィールドを作るモーション（なくてもよい）
	UPROPERTY(EditAnywhere, Category = "Ghost|Field")
	TObjectPtr<UAnimMontage> m_SummonMontage;

	//モーションの再生速度
	UPROPERTY(EditAnywhere, Category = "Ghost|Field", meta = (ClampMin = "0.1"))
	float m_PlayRate = 1.f;

	//モーションが始まってから、フィールドができるまでの時間
	UPROPERTY(EditAnywhere, Category = "Ghost|Field", meta = (ClampMin = "0"))
	float m_FieldDelay = 0.5f;

	//フィールドの中心（フィールダーの前方、何 cm 先か）
	UPROPERTY(EditAnywhere, Category = "Ghost|Field", meta = (ClampMin = "0"))
	float m_FieldDistance = 250.f;

	//フィールドの半径（cm）
	UPROPERTY(EditAnywhere, Category = "Ghost|Field", meta = (ClampMin = "100"))
	float m_Radius = 450.f;

	//中にいるとみなす高さ（フィールドの地面からの上下の差）。ジャンプしても切れないように大きめに
	UPROPERTY(EditAnywhere, Category = "Ghost|Field", meta = (ClampMin = "100"))
	float m_HeightRange = 600.f;

	//中にいる間の、攻撃力の倍率
	UPROPERTY(EditAnywhere, Category = "Ghost|Field|Buff", meta = (ClampMin = "1"))
	float m_AttackRate = 1.3f;

	//中にいる間の、エネルギー吸収率の倍率
	UPROPERTY(EditAnywhere, Category = "Ghost|Field|Buff", meta = (ClampMin = "1"))
	float m_EnergyRate = 1.5f;

	//地面に描く円（デカールのマテリアル。なくてもよい）
	UPROPERTY(EditAnywhere, Category = "Ghost|Field|Effect")
	TObjectPtr<UMaterialInterface> m_FieldDecalMaterial;

	//フィールドに出し続けるエフェクト（なくてもよい）
	UPROPERTY(EditAnywhere, Category = "Ghost|Field|Effect")
	TObjectPtr<UNiagaraSystem> m_FieldEffect;

	//中にいる間、プレイヤーに付けるエフェクト（なくてもよい）
	UPROPERTY(EditAnywhere, Category = "Ghost|Field|Effect")
	TObjectPtr<UNiagaraSystem> m_BuffEffect;

	//フィールドの範囲を表示する（中にいると黄色）
	UPROPERTY(EditAnywhere, Category = "Ghost|Field|Debug")
	bool m_bDebugDraw = false;

private:
	FVector m_FieldCenter = FVector::ZeroVector;
	bool m_bPlayerInside = false;

	FTimerHandle m_FieldTimer;   //フィールドを作るまでの待ち
	FTimerHandle m_CheckTimer;   //プレイヤーが中にいるかの確認（0.1秒ごと）

	TWeakObjectPtr<UDecalComponent> m_Decal;
	TWeakObjectPtr<UNiagaraComponent> m_FieldFX;
	TWeakObjectPtr<UNiagaraComponent> m_BuffFX;

	//フィールドを作る
	void CreateField();

	//プレイヤーが中にいるか調べて、バフをかける／外す
	void CheckPlayer();
	void SetPlayerInside(bool bInside);

	//このフィールダーを召喚したプレイヤー
	AActionCharacter* GetPlayer() const;
};
