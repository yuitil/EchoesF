//GhostCharacter.h
//分身キャラクター本体
//行動は AutonomousGhostAIController（BT）が行い、寿命と敵化は GhostEnemyComponent が管理する
//種類ごとの役割（タンクの挑発など）は、GhostRoleComponent の子クラスを BP に付けて作る

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Ghost/Data/GhostTypes.h"
#include "GhostCharacter.generated.h"

class UGhostEnemyComponent;
class UCombatComponent;
class UMaterialInterface;
class UStaticMeshComponent;
class UGhostTypeData;
class UBehaviorTree;
class UMaterialInstanceDynamic;

UCLASS()
class ECHO_API AGhostCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AGhostCharacter(const FObjectInitializer& ObjectInitializer);

	//召喚直後に呼ぶ：種類の設定と行動記録を渡して、登場の行動・自律行動・寿命のカウントを始める
	void InitializeGhost(const TArray<FGhostActionData>& Snapshot, const UGhostTypeData* Type);

	//敵化したとき（GhostEnemyComponent から呼ばれる）：見た目を敵の色に変える
	//※ 敵としての動き（AI の切り替え）は、敵化を実装するときに BT で追加する
	void OnCorrupted();

	//敵の攻撃を受けたとき：ダメージに応じて寿命が縮む（縮み方は種類ごとに違う）
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent,
		AController* EventInstigator, AActor* DamageCauser) override;

	//攻撃（プレイヤーと同じコンポーネント）
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ghost|Components")
	UCombatComponent* CombatComponent;

	//寿命と状態（Friendly → Warning → 消滅／敵化）。敵側のコードからも参照している
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ghost|Components")
	UGhostEnemyComponent* EnemyComponent;

	//敵化したときにメッシュへ適用するマテリアル（未設定なら変えない）
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ghost|Visual")
	UMaterialInterface* EnemyMaterial = nullptr;

	//消えそう（Warning）なときの点滅の間隔：残り時間が多いとき → 消える直前（だんだん速くなる）
	UPROPERTY(EditDefaultsOnly, Category = "Ghost|Visual", meta = (ClampMin = "0.02"))
	float m_WarningBlinkSlow = 0.3f;

	UPROPERTY(EditDefaultsOnly, Category = "Ghost|Visual", meta = (ClampMin = "0.02"))
	float m_WarningBlinkFast = 0.07f;

	//点滅で薄くなるときの濃さ（0 = 見えない、1 = 普通）
	//体のマテリアルの BlinkAlpha と、光る縁取りの強さにかける
	UPROPERTY(EditDefaultsOnly, Category = "Ghost|Visual", meta = (ClampMin = "0", ClampMax = "1"))
	float m_WarningFaintAlpha = 0.25f;

protected:
	virtual void BeginPlay() override;

	//手に持たせる剣のメッシュ
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
	UStaticMeshComponent* WeaponMesh;

private:
	//ダメージ 1 あたり縮む寿命（秒）。0 なら攻撃を受けても縮まない
	float m_DamageToLife = 0.f;

	//登場の行動（タンクの叫びなど）が終わってから BT を始めるために、いったん覚えておく
	TArray<FGhostActionData> m_PendingSnapshot;
	TWeakObjectPtr<UBehaviorTree> m_PendingTree;
	FTimerHandle m_StartAITimer;

	//立ち回りの BT を始める
	void StartAI();

	//消えそうなときの点滅
	FTimerHandle m_BlinkTimer;

	bool m_bBlinkFaint = false;   //今、薄くなっているか

	//光る縁取り（オーバーレイ）の強さを変えるためのインスタンスと、元の強さ
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> m_OverlayMID;
	float m_BaseRimIntensity = 0.f;
	float m_BaseLineIntensity = 0.f;

	//寿命の状態が変わったとき（Warning になったら点滅を始め、それ以外なら止める）
	UFUNCTION()
	void HandleLifecycleChanged(EGhostLifecycleState NewState);

	//表示と非表示を切り替えて、次の切り替えを予約する
	void BlinkStep();
	void StopBlink();

	void SetBlinkFaint(bool bFaint);   //薄くする／普通に戻す
};