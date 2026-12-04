//GhostArcherComponent.h
//アーチャーの役割：離れた位置から矢で援護する
//続けて撃つほど狙いがぶれ（しばらく撃たないと戻る）、攻撃を受けると敵から離れるように逃げる

#pragma once

#include "CoreMinimal.h"
#include "Ghost/Role/GhostRoleComponent.h"
#include "GhostArcherComponent.generated.h"

class AGhostArrow;
class UAnimMontage;
class USoundBase;
class UBlackboardComponent;

UCLASS(ClassGroup = (Ghost), meta = (BlueprintSpawnableComponent))
class ECHO_API UGhostArcherComponent : public UGhostRoleComponent
{
	GENERATED_BODY()

public:
	virtual void OnDamaged(float Damage, AActor* DamageCauser) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	//BT から呼ぶ：ターゲットへ1発撃つ。撃ち終わるまでの秒数を返す（撃てなければ 0）
	float Shoot(AActor* Target);

	//逃げる先を決める（BT の逃げるタスクから呼ぶ）。行ける場所がなければ false
	bool GetFleeLocation(FVector& OutLocation) const;

	//逃げ終わった（BT の逃げるタスクから呼ぶ）
	void FinishFlee();

	//ブラックボードのキー名：攻撃を受けて逃げたいとき true
	static const FName FleeKeyName;

protected:
	// --- 撃つ ---
	//撃つ矢（BP_GhostArrow）
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer")
	TSubclassOf<AGhostArrow> m_ArrowClass;

	//撃つモーション（なくても撃てる）
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer")
	TObjectPtr<UAnimMontage> m_ShootMontage;

	UPROPERTY(EditAnywhere, Category = "Ghost|Archer", meta = (ClampMin = "0.1"))
	float m_PlayRate = 1.f;

	//モーションが始まってから矢が出るまで（秒）
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer", meta = (ClampMin = "0"))
	float m_ReleaseDelay = 0.3f;

	//モーションがないときの、1発にかかる時間（秒）
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer", meta = (ClampMin = "0.05"))
	float m_ShotTimeWithoutMontage = 0.6f;

	//矢を出す位置のソケット（空、または見つからなければ、胸の前から出す）
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer")
	FName m_MuzzleSocket;

	//1発のダメージ
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer", meta = (ClampMin = "0"))
	float m_Damage = 8.f;

	//当たったときにプレイヤーへ渡すエネルギー
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer", meta = (ClampMin = "0"))
	float m_EnergyGain = 2.f;

	//撃った瞬間の音
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer|Effect")
	TObjectPtr<USoundBase> m_ShootSound;

	// --- ぶれ ---
	//1発目のぶれ（度。狙った方向からずれる最大の角度）
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer|Spread", meta = (ClampMin = "0"))
	float m_BaseSpread = 1.f;

	//続けて撃つたびに増えるぶれ（度）
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer|Spread", meta = (ClampMin = "0"))
	float m_SpreadPerShot = 2.5f;

	//ぶれの上限（度）
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer|Spread", meta = (ClampMin = "0"))
	float m_MaxSpread = 15.f;

	//この秒数撃たなければ、ぶれが元に戻る
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer|Spread", meta = (ClampMin = "0"))
	float m_SpreadResetTime = 1.5f;

	// --- 逃げる ---
	//攻撃を受けたとき、敵から離れる距離
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer|Flee", meta = (ClampMin = "100"))
	float m_FleeDistance = 600.f;

	//一度逃げたら、次に逃げるまでの秒数（攻撃を受け続けて逃げっぱなしにならないように）
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer|Flee", meta = (ClampMin = "0"))
	float m_FleeCooldown = 3.f;

	//撃った方向、ぶれ、逃げたことを表示する
	UPROPERTY(EditAnywhere, Category = "Ghost|Archer|Debug")
	bool m_bDebugDraw = false;

private:
	TWeakObjectPtr<AActor> m_ShotTarget;   //今撃とうとしている敵
	FTimerHandle m_ReleaseTimer;
	int32 m_ConsecutiveShots = 0;          //続けて撃った数（ぶれの大きさに使う）
	float m_LastShotTime = -100.f;
	TWeakObjectPtr<AActor> m_Threat;       //最後に攻撃してきた相手（そこから離れる）
	float m_LastFleeTime = -100.f;

	void ReleaseArrow();                   //矢を出す
	float GetCurrentSpread() const;        //今のぶれ（度）
	FVector GetMuzzleLocation() const;     //矢を出す位置
	UBlackboardComponent* GetBlackboard() const;
};
