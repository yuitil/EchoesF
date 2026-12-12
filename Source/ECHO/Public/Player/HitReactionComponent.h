//HitReactionComponent.h
//被弾したときの反応：のけぞり・吹き飛ばし・画面の揺れ
//・ダメージを受けるかどうか（無敵の判断）や HP は扱わない。キャラクター側で決めてから呼ぶ
//・敵のダメージの種類も知らない。「吹き飛ぶかどうか」は呼ぶ側が決めて渡す
//  （敵の仕様に依存しないので、分身など ACharacter ならどれにでも付けられる）

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HitReactionComponent.generated.h"

class ACharacter;
class UAnimMontage;
class UCameraShakeBase;

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class ECHO_API UHitReactionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHitReactionComponent();

	//のけぞる（bKnockback なら、攻撃してきた相手と反対の方向へ吹き飛ぶ）
	void PlayHitReaction(AActor* DamageCauser, bool bKnockback);

	//被弾したときの画面の揺れ（ダメージが大きいほど強い。プレイヤーが操作しているときだけ）
	void PlayHitShake(float Damage);

	//のけぞりと吹き飛びを打ち切る（死亡・リスポーンのとき）
	void ResetHitStun();

	//のけぞり・吹き飛びのモーションの残りを止める（硬直が解けて動き出したとき）
	void StopReactionMontage();

	//のけぞり中（操作できない）か
	bool IsHitStunned() const { return m_bIsHitStunned; }

protected:
	//被弾モーション
	UPROPERTY(EditAnywhere, Category = "HitReaction")
	TObjectPtr<UAnimMontage> m_HitReactMontage;

	UPROPERTY(EditAnywhere, Category = "HitReaction", meta = (ClampMin = "0.1"))
	float m_HitReactPlayRate = 1.f;

	//のけぞり時間（この間は操作できない）
	UPROPERTY(EditAnywhere, Category = "HitReaction", meta = (ClampMin = "0"))
	float m_HitStunTime = 0.4f;

	//硬直が解けたあと動き出したら、モーションの残りを打ち切って歩きに切り替える（切り替えにかける時間）
	UPROPERTY(EditAnywhere, Category = "HitReaction", meta = (ClampMin = "0"))
	float m_HitReactMoveBlendOut = 0.2f;

	//吹き飛ぶ距離
	UPROPERTY(EditAnywhere, Category = "HitReaction|Knockback", meta = (ClampMin = "0"))
	float m_KnockbackDistance = 500.f;

	//飛ぶときの山の高さ
	UPROPERTY(EditAnywhere, Category = "HitReaction|Knockback", meta = (ClampMin = "0"))
	float m_KnockbackHeight = 80.f;

	//飛んでいる時間（秒）
	UPROPERTY(EditAnywhere, Category = "HitReaction|Knockback", meta = (ClampMin = "0.05"))
	float m_KnockbackDuration = 0.5f;

	//吹き飛んでから操作できるようになるまでの時間（飛んでいる時間も含む）
	UPROPERTY(EditAnywhere, Category = "HitReaction|Knockback", meta = (ClampMin = "0"))
	float m_KnockbackStunTime = 1.0f;

	//吹き飛ぶモーション（未設定なら被弾モーションを使う）
	UPROPERTY(EditAnywhere, Category = "HitReaction|Knockback")
	TObjectPtr<UAnimMontage> m_KnockbackMontage;

	//被弾したときの画面の揺れ（CS_Hit を設定。未設定なら揺れない）
	UPROPERTY(EditAnywhere, Category = "HitReaction|CameraShake")
	TSubclassOf<UCameraShakeBase> m_HitCameraShake;

	//揺れの強さ（小さいダメージのとき／大きいダメージのとき）
	UPROPERTY(EditAnywhere, Category = "HitReaction|CameraShake", meta = (ClampMin = "0"))
	float m_HitShakeMin = 0.4f;

	UPROPERTY(EditAnywhere, Category = "HitReaction|CameraShake", meta = (ClampMin = "0"))
	float m_HitShakeMax = 1.f;

	//このダメージ以上で一番強く揺れる
	UPROPERTY(EditAnywhere, Category = "HitReaction|CameraShake", meta = (ClampMin = "1"))
	float m_HitShakeFullDamage = 40.f;

private:
	bool m_bIsHitStunned = false;
	FTimerHandle m_HitStunTimer;

	void StartKnockback(const FVector& Direction);
	void EndHitStun();
	ACharacter* GetCharacter() const;
};