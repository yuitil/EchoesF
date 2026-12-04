//GhostArrow.h
//アーチャーの分身が撃つ矢
//まっすぐ飛んで、最初に当たった敵にダメージを与えて消える（壁や床に当たっても消える）

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GhostArrow.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class UProjectileMovementComponent;
class UNiagaraSystem;
class USoundBase;
class AGhostCharacter;

UCLASS()
class ECHO_API AGhostArrow : public AActor
{
	GENERATED_BODY()

public:
	AGhostArrow();

	//スポーンの直後（FinishSpawning の前）に呼ぶ：撃った分身、ダメージ、当たったときにプレイヤーへ渡すエネルギー
	void Setup(AGhostCharacter* Shooter, float Damage, float EnergyGain);

protected:
	virtual void BeginPlay() override;

	//当たり判定（壁・床には当たって止まり、キャラはすり抜けながら重なりで判定する）
	UPROPERTY(VisibleAnywhere, Category = "Arrow")
	TObjectPtr<USphereComponent> Collision;

	//見た目
	UPROPERTY(VisibleAnywhere, Category = "Arrow")
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, Category = "Arrow")
	TObjectPtr<UProjectileMovementComponent> Movement;

	//飛ぶ速さ
	UPROPERTY(EditDefaultsOnly, Category = "Arrow", meta = (ClampMin = "100"))
	float m_Speed = 3500.f;

	//何秒で消えるか（外れた矢を残さない）
	UPROPERTY(EditDefaultsOnly, Category = "Arrow", meta = (ClampMin = "0.1"))
	float m_LifeTime = 2.f;

	//当たったときのエフェクトと音
	UPROPERTY(EditDefaultsOnly, Category = "Arrow|Effect")
	TObjectPtr<UNiagaraSystem> m_HitEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Arrow|Effect")
	TObjectPtr<USoundBase> m_HitSound;

private:
	TWeakObjectPtr<AGhostCharacter> m_Shooter;
	float m_Damage = 0.f;
	float m_EnergyGain = 0.f;
	bool m_bHit = false;   //1体に当たったら、それ以上当たらない

	UFUNCTION()
	void OnOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void OnHitWall(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		FVector NormalImpulse, const FHitResult& Hit);

	void PlayHitEffect(const FVector& Location);
};
