//ActionAnimInstance.h
//アクションアニメインスタンスヘッダー
//
//プレイヤーと分身の ABP（ABP_Unarmed）の親。ABP が使う値を C++ で計算する

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "ActionAnimInstance.generated.h"

UCLASS()
class ECHO_API UActionAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	//戦闘の構えにするか
	//プレイヤー：ロックオン中・攻撃を当てた直後・近くに狙ってくる敵がいるとき（AActionCharacter::IsInCombat）
	//分身など、プレイヤー以外：常に戦闘の構え
	UPROPERTY(BlueprintReadOnly, Category = "Action")
	bool bIsInCombat = false;
};
