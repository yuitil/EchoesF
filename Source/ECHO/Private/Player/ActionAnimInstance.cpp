//ActionAnimInstance.cpp
//アクションアニメインスタンスソース

#include "Player/ActionAnimInstance.h"
#include "Player/ActionCharacter.h"

void UActionAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const APawn* Pawn = TryGetPawnOwner();
	if (!Pawn) return;   //エディタのプレビューなど

	if (const AActionCharacter* Player = Cast<AActionCharacter>(Pawn))
	{
		//プレイヤー：周りの状況で切り替える
		bIsInCombat = Player->IsInCombat();
	}
	else
	{
		//分身など：常に戦闘の構え
		bIsInCombat = true;
	}
}
