//GhostRoleComponent.h
//分身の種類ごとの役割の土台（タンクの挑発、遠距離の援護射撃など）
//種類ごとに子クラスを作り、その種類の分身の BP に付ける

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GhostRoleComponent.generated.h"

UCLASS(Abstract)
class ECHO_API UGhostRoleComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	//召喚された直後に呼ばれる。登場の行動（叫びなど）を始めて、
	//BT（立ち回り）を始めるまで待つ秒数を返す（すぐ動いてよいなら 0）
	virtual float OnSummoned() { return 0.f; }

	//敵から攻撃を受けたときに呼ばれる（アーチャーが逃げるなど）
	//寿命が縮む種類かどうかに関係なく呼ぶ
	virtual void OnDamaged(float Damage, AActor* DamageCauser) {}
};