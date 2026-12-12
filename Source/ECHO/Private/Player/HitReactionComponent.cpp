//HitReactionComponent.cpp

#include "Player/HitReactionComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/RootMotionSource.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraShakeBase.h"
#include "TimerManager.h"

namespace
{
	//吹き飛ばしの Root Motion Source の名前（飛び直し・打ち切りで同じものを探すため）
	const FName KnockbackSourceName = TEXT("Knockback");
}

UHitReactionComponent::UHitReactionComponent()
{
	//毎フレームの処理はない（硬直はタイマーで解く）
	PrimaryComponentTick.bCanEverTick = false;
}

ACharacter* UHitReactionComponent::GetCharacter() const
{
	return Cast<ACharacter>(GetOwner());
}

void UHitReactionComponent::PlayHitReaction(AActor* DamageCauser, bool bKnockback)
{
	ACharacter* Character = GetCharacter();
	if (!Character) return;

	//攻撃してきた相手の方を向く（正面から食らうモーションなので）
	FVector ToCauser = FVector::ZeroVector;
	if (DamageCauser && DamageCauser != Character)
	{
		ToCauser = DamageCauser->GetActorLocation() - Character->GetActorLocation();
		ToCauser.Z = 0.f;
		if (!ToCauser.IsNearlyZero())
		{
			Character->SetActorRotation(ToCauser.Rotation());
		}
	}

	//勢いを止めてモーション再生
	Character->GetCharacterMovement()->StopMovementImmediately();
	if (bKnockback && m_KnockbackMontage)
	{
		Character->PlayAnimMontage(m_KnockbackMontage);
	}
	else if (m_HitReactMontage)
	{
		Character->PlayAnimMontage(m_HitReactMontage, m_HitReactPlayRate);
	}

	//吹き飛ばし：相手と反対の方向へ飛ぶ（相手がわからなければ後ろへ）
	if (bKnockback)
	{
		const FVector Away = ToCauser.IsNearlyZero() ? -Character->GetActorForwardVector() : -ToCauser.GetSafeNormal();
		StartKnockback(Away);
	}

	//のけぞり開始（吹き飛ばしは、飛んでいる間も含めて長めに操作できない）
	//時間が 0 だとタイマーが動かず硬直が解けなくなるので、最低でも少しだけ待つ
	m_bIsHitStunned = true;
	const float StunTime = bKnockback ? m_KnockbackStunTime : m_HitStunTime;
	GetWorld()->GetTimerManager().SetTimer(m_HitStunTimer, this, &UHitReactionComponent::EndHitStun,
		FMath::Max(StunTime, 0.01f), false);
}

void UHitReactionComponent::EndHitStun()
{
	m_bIsHitStunned = false;
}

void UHitReactionComponent::ResetHitStun()
{
	m_bIsHitStunned = false;
	GetWorld()->GetTimerManager().ClearTimer(m_HitStunTimer);

	//飛んでいる途中なら止める（リスポーン直後に前の吹き飛びの続きで動かないように）
	if (ACharacter* Character = GetCharacter())
	{
		Character->GetCharacterMovement()->RemoveRootMotionSource(KnockbackSourceName);
	}
}

//吹き飛ばし：決めた距離・高さ・時間で、山なりに飛ばす
//重力（5.5倍）や摩擦が強いので、速度を与えるだけ（LaunchCharacter）だと飛ぶ距離が安定しない
//Root Motion Source は物理より優先して位置を動かすので、毎回同じ距離になる（壁には当たって止まる）
void UHitReactionComponent::StartKnockback(const FVector& Direction)
{
	ACharacter* Character = GetCharacter();
	if (!Character) return;
	UCharacterMovementComponent* Move = Character->GetCharacterMovement();

	TSharedPtr<FRootMotionSource_JumpForce> Jump = MakeShared<FRootMotionSource_JumpForce>();
	Jump->InstanceName = KnockbackSourceName;
	Jump->AccumulateMode = ERootMotionAccumulateMode::Override;   //入力や重力より優先して動かす
	Jump->Priority = 500;
	Jump->Rotation = Direction.Rotation();
	Jump->Distance = m_KnockbackDistance;
	Jump->Height = m_KnockbackHeight;
	Jump->Duration = m_KnockbackDuration;
	Jump->bDisableTimeout = false;   //決めた時間で必ず終わる
	Jump->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	Jump->FinishVelocityParams.SetVelocity = FVector::ZeroVector;   //着地で勢いを残さない（滑らない）

	//吹き飛んでいる最中にもう一度当たったら、新しい方向で飛び直す
	Move->RemoveRootMotionSource(KnockbackSourceName);
	Move->ApplyRootMotionSource(Jump);
}

void UHitReactionComponent::StopReactionMontage()
{
	ACharacter* Character = GetCharacter();
	UAnimInstance* Anim = Character ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (!Anim) return;

	for (UAnimMontage* React : { m_HitReactMontage.Get(), m_KnockbackMontage.Get() })
	{
		if (React && Anim->Montage_IsPlaying(React))
		{
			Anim->Montage_Stop(m_HitReactMoveBlendOut, React);
		}
	}
}

void UHitReactionComponent::PlayHitShake(float Damage)
{
	if (!m_HitCameraShake) return;

	//プレイヤーが操作しているときだけ揺らす（AI が操作するキャラに付けても揺れない）
	ACharacter* Character = GetCharacter();
	APlayerController* PC = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	if (!PC) return;

	//ダメージが大きいほど強く揺らす
	const float T = FMath::Clamp(Damage / m_HitShakeFullDamage, 0.f, 1.f);
	PC->ClientStartCameraShake(m_HitCameraShake, FMath::Lerp(m_HitShakeMin, m_HitShakeMax, T));
}