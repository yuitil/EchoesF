//GhostTypeData.h
//分身の種類ごとの設定（タンク・遠距離など）。1種類につき1つ、データアセットとして作る

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GhostTypeData.generated.h"

class AGhostCharacter;
class UBehaviorTree;
class UTexture2D;

UCLASS(BlueprintType)
class ECHO_API UGhostTypeData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	//UI に出す名前
	UPROPERTY(EditAnywhere, Category = "Ghost")
	FText m_DisplayName;

	//UI に出すアイコン
	UPROPERTY(EditAnywhere, Category = "Ghost")
	TObjectPtr<UTexture2D> Icon;

	//種類の色（リキャストが終わったときの、プレイヤーのオーラなどに使う）
	UPROPERTY(EditAnywhere, Category = "Ghost")
	FLinearColor m_ThemeColor = FLinearColor::White;

	//出す分身の BP（GhostCharacter の子）
	UPROPERTY(EditAnywhere, Category = "Ghost")
	TSubclassOf<AGhostCharacter> GhostClass;

	//立ち回りの BT。空なら、プレイヤーの行動記録の傾向から選ぶ（Attacker / Balanced / Dodger）
	UPROPERTY(EditAnywhere, Category = "Ghost")
	TObjectPtr<UBehaviorTree> BehaviorTree;

	//召喚に使うゲージの本数
	UPROPERTY(EditAnywhere, Category = "Ghost", meta = (ClampMin = "0"))
	int32 m_StockCost = 1;

	//寿命（秒）
	UPROPERTY(EditAnywhere, Category = "Ghost", meta = (ClampMin = "5"))
	float m_Lifetime = 30.f;

	//攻撃を受けたとき、ダメージ 1 あたり縮む寿命（秒）。0 なら攻撃を受けても縮まない
	//例：敵の1発が 20 ダメージで、25 秒の寿命を 30 発で尽きさせたい → 25 ÷ (20 × 30) ≒ 0.04
	UPROPERTY(EditAnywhere, Category = "Ghost", meta = (ClampMin = "0"))
	float m_DamageToLife = 0.f;

	//消えてから、もう一度召喚できるまでの時間（秒）
	UPROPERTY(EditAnywhere, Category = "Ghost", meta = (ClampMin = "0"))
	float m_RecastTime = 10.f;
};