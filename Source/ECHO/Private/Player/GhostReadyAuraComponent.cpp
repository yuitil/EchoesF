//GhostReadyAuraComponent.cpp

#include "Player/GhostReadyAuraComponent.h"
#include "Ghost/GhostCharacter/GhostManagerComponent.h"
#include "Ghost/Data/GhostTypeData.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"

void UGhostReadyAuraComponent::BeginPlay()
{
	Super::BeginPlay();

	//分身の管理から「呼べるようになった」の通知を受け取る
	if (UGhostManagerComponent* GM = GetOwner()->FindComponentByClass<UGhostManagerComponent>())
	{
		GM->OnGhostReady.AddUObject(this, &UGhostReadyAuraComponent::HandleGhostReady);
	}
}

void UGhostReadyAuraComponent::HandleGhostReady(int32 Index)
{
	const UGhostManagerComponent* GM = GetOwner()->FindComponentByClass<UGhostManagerComponent>();
	const UGhostTypeData* Type = GM ? GM->GetTypeData(Index) : nullptr;
	ACharacter* Owner = Cast<ACharacter>(GetOwner());
	if (!Type || !Owner || !m_AuraEffect) return;

	//足元（カプセルの底）に付けて出す。プレイヤーが動いてもついてくる
	//色を入れてから動かし始めるので、最初の粒から正しい色になる
	const float HalfHeight = Owner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	UNiagaraComponent* FX = UNiagaraFunctionLibrary::SpawnSystemAttached(m_AuraEffect, Owner->GetRootComponent(),
		NAME_None, FVector(0.f, 0.f, -HalfHeight) + m_Offset, FRotator::ZeroRotator,
		EAttachLocation::KeepRelativeOffset, true, false);
	if (!FX) return;

	//種類の色を明るくして渡す（透明度はそのまま）
	FLinearColor Color = Type->m_ThemeColor * m_Intensity;
	Color.A = Type->m_ThemeColor.A;
	FX->SetVariableLinearColor(m_ColorParamName, Color);
	FX->Activate();
}