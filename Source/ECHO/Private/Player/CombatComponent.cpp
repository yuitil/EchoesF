// CombatComponent.cpp

#include "Player/CombatComponent.h"
#include "Player/ActionMovementComponent.h"
#include "Enemy/EnemyChara.h"
#include "Enemy/Minion/MinionEnemyCharacter.h"
#include "Player/JustDodgeComponent.h"
#include "Player/LockOnComponent.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/Character.h"
#include "DrawDebugHelpers.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "Engine/OverlapResult.h"
#include "Combat/EnemyQuery.h"
#include "Player/ComboDataAsset.h"
#include "Sound/SoundBase.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "Camera/CameraShakeBase.h"

static const FName LungeRootMotionName(TEXT("AttackLunge"));

UCombatComponent::UCombatComponent() :
	m_AttackTurnDuration(0.1f),
	m_TurnElapsed(0.f),
	m_DodgeForce(2200.f),
	m_DodgeDuration(0.1f),
	m_DodgeCooldown(0.7f),
	m_iCurrentComboIndex(0),
	m_bIsAttacking(false),
	m_bComboWindowOpen(false),
	m_bComboInputBuffered(false),
	m_bCanDodge(true),
	m_bHasAirDodged(false),
	m_bIsDodging(false)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UCombatComponent::BeginPlay()
{
	Super::BeginPlay();

	//データアセットが設定されていれば、その内容をコンボとして使う
	if (ComboData)
	{
		ComboSteps = ComboData->Steps;
	}
}

void UCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AActor* Owner = GetOwner();
	if (!Owner) { SetComponentTickEnabled(false); return; }

	m_TurnElapsed += DeltaTime;
	float Alpha = FMath::Clamp(m_TurnElapsed / m_AttackTurnDuration, 0.f, 1.f);
	//最初に速く回って、最後にゆるやかに止まる
	Alpha = FMath::InterpEaseOut(0.f, 1.f, Alpha, 2.f);

	//Slerpで、遠回りせず近い方向へ回す
	const FQuat NewQuat = FQuat::Slerp(m_TurnStartRot.Quaternion(), m_TurnTargetRot.Quaternion(), Alpha);
	Owner->SetActorRotation(NewQuat.Rotator());

	if (Alpha >= 1.f) SetComponentTickEnabled(false);
}

void UCombatComponent::ExecuteAttack()
{

	//モーションが終わっていれば、リセット待ちの途中でも新しい攻撃として扱う
	if (m_bIsAttacking && !IsPlayingAttackMontage())
	{
		OnComboResetTimeout();
	}

	if (m_bIsAttacking)
	{
		//コンボ受付が開いていたら次の段数へ移行
		if (m_bComboWindowOpen)
		{
			int32 NextIndex = GetNextComboIndex();
			ExecuteComboStep(ComboSteps.IsValidIndex(NextIndex) ? NextIndex : 0);
		}
		else
		{
			//受付窓口が開く前にボタンが押されたら先行入力をONにする
			m_bComboInputBuffered = true;
		}
		return;
	}

	ExecuteComboStep(0);
}

FVector UCombatComponent::ResolveAttackDirection(ACharacter* Owner, AActor*& OutTarget) const
{
	OutTarget = nullptr;

	//ロックオン中はロックオン対象を最優先
	if (const ULockOnComponent* LockOn = Owner->FindComponentByClass<ULockOnComponent>())
	{
		if (LockOn->IsLockedOn()) OutTarget = LockOn->GetTarget();
	}

	//基準方向：入力があれば入力方向、なければ今の正面
	const FVector BaseDir = !m_DesiredDirection.IsNearlyZero()
		? m_DesiredDirection.GetSafeNormal2D()
		: Owner->GetActorForwardVector().GetSafeNormal2D();

	//ロックオンしていなければ、基準方向の近くにいる敵を探す
	if (!OutTarget) OutTarget = FindAssistTarget(Owner, BaseDir);

	if (OutTarget)
	{
		const FVector ToTarget = (OutTarget->GetActorLocation() - Owner->GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero()) return ToTarget;
	}
	return BaseDir;
}

AActor* UCombatComponent::FindAssistTarget(ACharacter* Owner, const FVector& BaseDir) const
{
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(Owner);

	GetWorld()->OverlapMultiByObjectType(Overlaps, Owner->GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(m_AssistRange), Params);

	const float CosLimit = FMath::Cos(FMath::DegreesToRadians(m_AssistHalfAngle));
	AActor* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();

	for (const FOverlapResult& Result : Overlaps)
	{
		AActor* Enemy = Result.GetActor();
		//生きている敵だけを対象にする（旧敵・ボスの両方に対応）
		if (!EnemyQuery::IsAliveEnemy(Enemy)) continue;

		FVector ToEnemy = Enemy->GetActorLocation() - Owner->GetActorLocation();
		ToEnemy.Z = 0.f;
		const float Dist = ToEnemy.Size();
		if (Dist < KINDA_SMALL_NUMBER) continue;

		//角度の範囲外は除外
		const float Dot = FVector::DotProduct(BaseDir, ToEnemy / Dist);
		if (Dot < CosLimit) continue;

		//正面に近いほど、距離が近いほど優先
		const float Score = (1.f - Dot) * 10.f + Dist / m_AssistRange;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Enemy;
		}
	}
	return Best;
}

void UCombatComponent::StartTurn(ACharacter* Owner, const FVector& Dir)
{
	m_TurnTargetRot = FRotator(0.f, Dir.Rotation().Yaw, 0.f);

	if (m_AttackTurnDuration <= 0.f)
	{
		Owner->SetActorRotation(m_TurnTargetRot);
		return;
	}
	m_TurnStartRot = Owner->GetActorRotation();
	m_TurnElapsed = 0.f;
	SetComponentTickEnabled(true);
}

void UCombatComponent::StartLunge(ACharacter* Owner, const FVector& Dir,
	const AActor* Target, const FComboStepData& Step)
{
	UCharacterMovementComponent* MoveComp = Owner->GetCharacterMovement();
	if (!MoveComp || Step.m_LungeDuration <= 0.f) return;

	const bool bInAir = !MoveComp->IsMovingOnGround();
	const float DistToTarget = Target
		? FVector::Dist2D(Owner->GetActorLocation(), Target->GetActorLocation())
		: 0.f;

	float Distance = Step.m_LungeDistance;
	if (bInAir)
	{
		//空中：ほんの少しだけ前へ。敵に近すぎるときは進まない
		Distance = Step.m_AirLungeDistance;
		if (Target) Distance = FMath::Min(Distance, FMath::Max(0.f, DistToTarget - m_LungeStopDistance));
	}
	else
	{
		//地上：敵がいれば手前まで詰め、いなければ少し前へ
		Distance = Target
			? FMath::Clamp(DistToTarget - m_LungeStopDistance, 0.f, Step.m_LungeMaxDistance)
			: Step.m_LungeDistance;
	}
	if (Distance <= 1.f) return;   //すでに十分近い

	const FVector Start = Owner->GetActorLocation();

	TSharedPtr<FRootMotionSource_MoveToForce> Lunge = MakeShared<FRootMotionSource_MoveToForce>();
	Lunge->InstanceName = LungeRootMotionName;
	Lunge->AccumulateMode = ERootMotionAccumulateMode::Override;
	Lunge->Priority = 5;
	Lunge->StartLocation = Start;
	Lunge->TargetLocation = Start + Dir * Distance;
	Lunge->Duration = Step.m_LungeDuration;
	Lunge->bRestrictSpeedToExpected = true;
	//踏み込み終了時はピタッと止める
	Lunge->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	Lunge->FinishVelocityParams.SetVelocity = FVector::ZeroVector;

	MoveComp->RemoveRootMotionSource(LungeRootMotionName);   //前の段の踏み込みが残っていれば消す
	MoveComp->ApplyRootMotionSource(Lunge);
}

void UCombatComponent::ExecuteComboStep(int32 StepIndex)
{
	if (!ComboSteps.IsValidIndex(StepIndex)) return;

	ACharacter* OwnerCharacter = Cast<ACharacter>(GetOwner());
	if (!OwnerCharacter) return;

	const FComboStepData& Step = ComboSteps[StepIndex];

	//空中攻撃の判定
	UActionMovementComponent* MoveComp = Cast<UActionMovementComponent>(OwnerCharacter->GetCharacterMovement());
	const bool bInAir = MoveComp && MoveComp->IsFalling();
	if (bInAir)
	{
		if (StepIndex == 0)
		{
			//空中攻撃は1回の滞空につき1セットまで
			if (m_bHasAirAttacked) return;
			m_bHasAirAttacked = true;
			m_bAirAttack = true;
		}
		else if (!m_bAirAttack || !m_bAirComboAllowed)
		{
			//前の段が空振りなら、空中コンボは続かない
			return;
		}
		m_bAirComboAllowed = false;   //この段が当たったら再び true になる
		SetAirHover(true);
	}

	//ステートの更新
	m_bCounterActive = false;   //通常の段に移ったら反撃は終わり
	if (StepIndex == 0) { m_minionComboHits.Reset(); }
	m_iCurrentComboIndex = StepIndex;
	m_AttackStartTime = GetWorld()->GetTimeSeconds();
	m_bIsAttacking = true;
	m_bComboWindowOpen = false;
	m_bComboInputBuffered = false;
	HitActorsThisAttack.Empty();

	//以前のコンボリセットタイマーをクリア、再セット
	GetWorld()->GetTimerManager().ClearTimer(ComboResetTimerHandle);
	GetWorld()->GetTimerManager().SetTimer(
		ComboResetTimerHandle,
		this,
		&UCombatComponent::OnComboResetTimeout,
		Step.ComboResetTime,
		false
	);

	//ダッシュの勢いを消す（踏み込みより先に行う）
	OwnerCharacter->GetCharacterMovement()->StopMovementImmediately();

	//攻撃方向の決定 → 向き直り → 踏み込み
	AActor* AssistTarget = nullptr;
	const FVector AttackDir = ResolveAttackDirection(OwnerCharacter, AssistTarget);
	StartTurn(OwnerCharacter, AttackDir);
	StartLunge(OwnerCharacter, AttackDir, AssistTarget, Step);

	if (m_bDebugAssist && AssistTarget)
	{
		DrawDebugLine(GetWorld(), OwnerCharacter->GetActorLocation(),
			AssistTarget->GetActorLocation(), FColor::Cyan, false, 1.f, 0, 3.f);
	}

	if (Step.Montage)
	{
		if (UAnimInstance* Anim = OwnerCharacter->GetMesh()->GetAnimInstance())
		{
			Anim->Montage_Play(Step.Montage, Step.m_PlayRate,
				EMontagePlayReturnType::MontageLength, Step.m_StartTime);

			//モーション終了時に空中攻撃を終わらせる
			FOnMontageEnded EndDelegate;
			EndDelegate.BindUObject(this, &UCombatComponent::OnAttackMontageEnded);
			Anim->Montage_SetEndDelegate(EndDelegate, Step.Montage);
		}
	}
}

void UCombatComponent::OpenComboWindow()
{
	m_bComboWindowOpen = true;

	//ボタン連打されたら次のコンボを即座に発動させる
	if (m_bComboInputBuffered)
	{
		m_bComboInputBuffered = false;
		int32 NextIndex = GetNextComboIndex();
		if (NextIndex < ComboSteps.Num())
			ExecuteComboStep(NextIndex);
	}
}

void UCombatComponent::CloseComboWindow()
{
	m_bComboWindowOpen = false;
}

void UCombatComponent::OnComboResetTimeout()
{
	//猶予時間に入力がなければコンボステートを初期化
	m_iCurrentComboIndex = 0;
	m_bCounterActive = false;
	m_bIsAttacking = false;
	m_bComboWindowOpen = false;
	m_bComboInputBuffered = false;
	HitActorsThisAttack.Empty();
	GetWorld()->GetTimerManager().ClearTimer(ComboResetTimerHandle);
	EndAirAttack();
}

void UCombatComponent::CheckHit()
{
	//回避キャンセルで攻撃を中断した後、消えかけのモーションの通知で当たらないように
	if (!m_bIsAttacking) return;

	ACharacter* OwnerCharacter = Cast<ACharacter>(GetOwner());
	if (!OwnerCharacter) return;

	//今の攻撃の設定（反撃中なら反撃の設定）
	const FComboStepData* StepPtr = GetCurrentStep();
	if (!StepPtr) return;
	const FComboStepData& Step = *StepPtr;

	//自身の位置からキャラクターの前方へリーチの分だけ伸ばした線分を作成
	FVector Start = OwnerCharacter->GetActorLocation();
	FVector End = Start + OwnerCharacter->GetActorForwardVector() * Step.HitRange;

	TArray<FHitResult> HitResults;
	FCollisionShape Sphere = FCollisionShape::MakeSphere(Step.HitRadius);

	//デバッグ用（フラグがオンのときだけ表示）
	if (m_bDebugDrawHit)
	{
		DrawDebugSphere(GetWorld(), Start, Step.HitRadius, 12, FColor::Yellow, false, 1.f);
		DrawDebugSphere(GetWorld(), End, Step.HitRadius, 12, FColor::Red, false, 1.f);
		DrawDebugLine(GetWorld(), Start, End, FColor::Green, false, 1.f);
	}

	//当たり判定用の球体を移動させる
	bool bHit = GetWorld()->SweepMultiByChannel(
		HitResults, Start, End,
		FQuat::Identity, ECC_Pawn, Sphere);

	bool bHitEnemy = false;

	TArray<AActor*> HitThisCheck;   //今回の判定で当たった敵（ヒットストップと音に使う）

	for (const FHitResult& Hit : HitResults)
	{
		AActor* HitActor = Hit.GetActor();

		//自身を無視、他アクタに重複して当たらないようにする
		if (!HitActor || HitActor == OwnerCharacter) continue;
		if (HitActorsThisAttack.Contains(HitActor)) continue;
		//敵以外（プレイヤー・分身など）には当たらないようにする
		if (!EnemyQuery::IsEnemy(HitActor)) continue;
		HitActorsThisAttack.Add(HitActor);

		//UE標準の汎用ダメージシステムを適応
		const float Damage = UGameplayStatics::ApplyDamage(
			HitActor, Step.Damage * m_DamageRate,
			OwnerCharacter->GetController(),
			OwnerCharacter,
			UDamageType::StaticClass());

		//吹き飛ばし力が設定されている場合ノックバック処理
		AMinionEnemyCharacter* Minion = Cast<AMinionEnemyCharacter>(HitActor);
		if (Minion)
		{
			if (Damage > 0.f)
			{
				constexpr int32 thirdHit = 3;
				const bool groundCombo = !m_bAirAttack && !m_bCounterActive;
				if (groundCombo && m_iCurrentComboIndex < thirdHit)
				{
					int32& hits = m_minionComboHits.FindOrAdd(TWeakObjectPtr<AActor>(HitActor));
					if (hits == m_iCurrentComboIndex) { ++hits; }
					Minion->ReceiveComboPush(*OwnerCharacter, 0.f, hits == thirdHit);
				}
				else if (!groundCombo)
				{
					Minion->ReceiveComboPush(*OwnerCharacter, Step.LaunchForce);
				}
			}
		}
		else if (Step.LaunchForce > 0.f)
		{
			if (ACharacter* HitCharacter = Cast<ACharacter>(HitActor))
			{
				//自分から敵への方向ベクトルわ算出
				FVector LaunchDir = (HitActor->GetActorLocation() - OwnerCharacter->GetActorLocation()).GetSafeNormal();
				LaunchDir.Z = 0.2f; //少し斜め上に打ち上げる
				//敵の移動速度をリセット
				HitCharacter->LaunchCharacter(LaunchDir * Step.LaunchForce, true, true);
			}
		}

		//敵に当たったらキャラクター側にエネルギーを送る（上で敵だけに絞っているので判定は不要）
		bHitEnemy = true;
		HitThisCheck.Add(HitActor);
		OnHitEnemy.Broadcast(Step.m_EnergyGain);

	}

	//当たったときの手応え（ヒットストップと音）
	if (bHitEnemy)
	{
		StartHitStop(HitThisCheck, Step.m_HitStopTime);

		PlayHitFeedback(Step);

		//何体に当たっても音は1回だけ
		if (Step.HitSound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, Step.HitSound,
				HitThisCheck[0]->GetActorLocation(), m_HitSoundVolume);
		}
	}

	if (m_bAirAttack)
	{
		if (bHitEnemy)
		{
			m_bAirComboAllowed = true;
		}
		else if (!m_bAirComboAllowed)
		{
			SetAirHover(false);
		}
	}
}

bool UCombatComponent::IsPlayingAttackMontage() const
{
	const ACharacter* Owner = Cast<ACharacter>(GetOwner());
	const FComboStepData* Step = GetCurrentStep();
	if (!Owner || !Step) return false;

	const UAnimInstance* Anim = Owner->GetMesh() ? Owner->GetMesh()->GetAnimInstance() : nullptr;
	return Anim && Anim->Montage_IsPlaying(Step->Montage);
}

// -----------------------------------------------------------------------
// 空中攻撃
// -----------------------------------------------------------------------
void UCombatComponent::SetAirHover(bool bEnable)
{
	if (ACharacter* Owner = Cast<ACharacter>(GetOwner()))
	{
		if (UActionMovementComponent* MoveComp = Cast<UActionMovementComponent>(Owner->GetCharacterMovement()))
		{
			MoveComp->SetAirHover(bEnable);
		}
	}
}

void UCombatComponent::EndAirAttack()
{
	if (!m_bAirAttack) return;
	m_bAirAttack = false;
	m_bAirComboAllowed = false;
	SetAirHover(false);
}

void UCombatComponent::OnAttackMontageEnded(UAnimMontage* Montage, bool bInterrupted)
{
	//次の段に切り替わっただけなら攻撃継続中なので何もしない
	if (IsPlayingAttackMontage()) return;
	EndAirAttack();
}

void UCombatComponent::ResetAirAttack()
{
	m_bHasAirAttacked = false;
	EndAirAttack();
}

// -----------------------------------------------------------------------
// 回避
// -----------------------------------------------------------------------
void UCombatComponent::ExecuteDodge(const FVector& OverrideDirection)
{
	if (!m_bCanDodge || m_bIsDodging) return;

	//攻撃モーション中の回避キャンセル
	const bool bCancelAttack = IsPlayingAttackMontage();
	if (bCancelAttack)
	{
		if (!m_bDodgeCancelAttack) return;
		//出した直後はキャンセルできない設定のとき
		if (GetWorld()->GetTimeSeconds() - m_AttackStartTime < m_DodgeCancelDelay) return;
	}

	ACharacter* OwnerCharacter = Cast<ACharacter>(GetOwner());
	if (!OwnerCharacter) return;

	UActionMovementComponent* MoveComp = Cast<UActionMovementComponent>(OwnerCharacter->GetCharacterMovement());
	if (!MoveComp) return;

	//ローリングを使うか（モーション未設定の分身などは従来の回避）
	const bool bUseDodgeMontage = m_DodgeMontages.Num() > 0;

	const bool bInAir = MoveComp->IsFalling();
	if (bInAir)
	{
		if (bUseDodgeMontage) return;          //ローリングは地上だけ（空中回避はなし）
		if (m_bHasAirDodged) return;
		m_bHasAirDodged = true;
	}

	//回避が確定したので、攻撃モーションを止めてコンボをリセット
	if (bCancelAttack)
	{
		if (UAnimInstance* Anim = OwnerCharacter->GetMesh()->GetAnimInstance())
		{
			if (const FComboStepData* Current = GetCurrentStep())
			{
				Anim->Montage_Stop(m_DodgeCancelBlendOut, Current->Montage);
			}
		}
		CancelAttack();   //コンボ状態のリセット＋空中攻撃の滞空を解除
	}

	//回避方向：AI指定 → スティックの向き → 入力なしなら後ろ（または前）
	//攻撃中は移動入力がキャラに渡らないので、攻撃中も記録している m_DesiredDirection を使う
	FVector DodgeDirection = OverrideDirection;
	if (DodgeDirection.IsNearlyZero()) DodgeDirection = m_DesiredDirection;
	if (DodgeDirection.IsNearlyZero()) DodgeDirection = MoveComp->GetLastInputVector();
	const bool bNoInput = DodgeDirection.IsNearlyZero();
	if (bNoInput)
	{
		const FVector Forward = OwnerCharacter->GetActorForwardVector();
		DodgeDirection = m_bBackstepWhenNoInput ? -Forward : Forward;
	}
	DodgeDirection = DodgeDirection.GetSafeNormal2D();

	//回避クールダウンタイマーの開始
	m_bCanDodge = false;
	GetWorld()->GetTimerManager().SetTimer(
		DodgeCoolDownTimerHandle, this,
		&UCombatComponent::ResetDodgeCooldown,
		m_DodgeCooldown, false);

	//攻撃キャンセル用
	MoveComp->RemoveRootMotionSource(LungeRootMotionName);

	m_bIsDodging = true;

	//ローリング：モーションの動きで移動する（距離はモーション × 倍率で一定）
	if (bUseDodgeMontage && StartDodgeMontage(OwnerCharacter, MoveComp, DodgeDirection, bNoInput)) return;

	//従来の回避：重力を止めて押し出す（分身用）
	MoveComp->StartDodge(DodgeDirection, m_DodgeForce);
	GetWorld()->GetTimerManager().SetTimer(
		DodgeTimerHandle, this, &UCombatComponent::EndDodge, m_DodgeDuration, false);
}

void UCombatComponent::EndDodge()
{
	if (ACharacter* OwnerCharacter = Cast<ACharacter>(GetOwner()))
	{
		if (UActionMovementComponent* MoveComp =
			Cast<UActionMovementComponent>(OwnerCharacter->GetCharacterMovement()))
		{
			MoveComp->EndDodge();   //従来の回避のときだけ中で処理される
		}
		//ローリングの距離の倍率を元に戻す
		OwnerCharacter->SetAnimRootMotionTranslationScale(1.f);
	}

	//敵のすり抜けは、重なりが解けてから戻す
	if (m_bPassingThrough) StartRestorePawnCollision();

	m_bIsDodging = false;
}

// -----------------------------------------------------------------------
// ローリング回避
// -----------------------------------------------------------------------
bool UCombatComponent::StartDodgeMontage(ACharacter* Owner, UActionMovementComponent* MoveComp, const FVector& Dir, bool bNoInput)
{
	UAnimInstance* Anim = Owner->GetMesh() ? Owner->GetMesh()->GetAnimInstance() : nullptr;
	if (!Anim) return false;

	int32 Index = 0;
	if (IsOwnerLockedOn() || bNoInput)
	{
		//ロックオン中：敵の方を向いたまま、入力方向に合ったローリング
		//入力なし：振り向かず、今の向きのままバックステップ（[4] 後ろのモーション）
		Index = GetDodgeIndex(Owner->GetActorForwardVector(), Dir);
	}
	else
	{
		//ロックオン外で入力あり：入力方向を向いて前ローリング
		Owner->SetActorRotation(Dir.Rotation());
	}

	//その方向のモーションがなければ前ローリングで代用（距離の倍率も前のものを使う）
	if (!m_DodgeMontages.IsValidIndex(Index) || !m_DodgeMontages[Index]) Index = 0;
	UAnimMontage* Montage = m_DodgeMontages[Index].Get();
	if (!Montage) return false;

	//方向ごとの距離の倍率（斜めだけ遠くまで転がるモーションなどをそろえる）
	const float DirScale = m_DodgeDirectionScales.IsValidIndex(Index) ? m_DodgeDirectionScales[Index] : 1.f;

	//走っていた勢いを消してから、モーションの動きだけで進む
	MoveComp->StopMovementImmediately();
	Owner->SetAnimRootMotionTranslationScale(m_DodgeDistanceScale * DirScale);

	if (Anim->Montage_Play(Montage, m_DodgePlayRate) <= 0.f)
	{
		Owner->SetAnimRootMotionTranslationScale(1.f);
		return false;
	}
	m_CurrentDodgeMontage = Montage;

	//モーションが終わり始めたら（または割り込まれたら）回避終了
	FOnMontageBlendingOutStarted BlendOut;
	BlendOut.BindUObject(this, &UCombatComponent::OnDodgeBlendingOut);
	Anim->Montage_SetBlendingOutDelegate(BlendOut, Montage);

	if (m_bDodgePassThroughPawns) BeginPassThroughPawns(Owner);
	return true;
}

int32 UCombatComponent::GetDodgeIndex(const FVector& Forward, const FVector& Dir) const
{
	//キャラの正面から見た入力方向の角度（右がプラス）を45度ごとに8つに分ける
	//[0]前 [1]右前 [2]右 [3]右後ろ [4]後ろ [5]左後ろ [6]左 [7]左前
	const FVector F = Forward.GetSafeNormal2D();
	const float Dot = FVector::DotProduct(F, Dir);
	const float Cross = FVector::CrossProduct(F, Dir).Z;
	const float Angle = FMath::RadiansToDegrees(FMath::Atan2(Cross, Dot));
	return (FMath::RoundToInt(Angle / 45.f) + 8) % 8;
}

bool UCombatComponent::IsOwnerLockedOn() const
{
	const ULockOnComponent* LockOn = GetOwner() ? GetOwner()->FindComponentByClass<ULockOnComponent>() : nullptr;
	return LockOn && LockOn->IsLockedOn();
}

void UCombatComponent::OnDodgeBlendingOut(UAnimMontage* Montage, bool bInterrupted)
{
	if (Montage != m_CurrentDodgeMontage) return;
	m_CurrentDodgeMontage = nullptr;
	EndDodge();
}

// -----------------------------------------------------------------------
// ローリング中の敵のすり抜け
// -----------------------------------------------------------------------
void UCombatComponent::BeginPassThroughPawns(ACharacter* Owner)
{
	UCapsuleComponent* Capsule = Owner->GetCapsuleComponent();
	if (!Capsule) return;

	//すでにすり抜け中なら、元の設定は上書きしない
	if (!m_bPassingThrough)
	{
		m_SavedPawnResponse = Capsule->GetCollisionResponseToChannel(ECC_Pawn);
	}
	GetWorld()->GetTimerManager().ClearTimer(m_PassThroughTimer);
	Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	m_bPassingThrough = true;
}

void UCombatComponent::StartRestorePawnCollision()
{
	m_PassThroughDeadline = GetWorld()->GetTimeSeconds() + m_PassThroughMaxExtraTime;
	TryRestorePawnCollision();

	//まだ重なっていたら、離れるまで少しずつ確認する
	if (m_bPassingThrough)
	{
		GetWorld()->GetTimerManager().SetTimer(m_PassThroughTimer, this,
			&UCombatComponent::TryRestorePawnCollision, 0.05f, true);
	}
}

void UCombatComponent::TryRestorePawnCollision()
{
	ACharacter* Owner = Cast<ACharacter>(GetOwner());
	UCapsuleComponent* Capsule = Owner ? Owner->GetCapsuleComponent() : nullptr;
	if (!Capsule)
	{
		m_bPassingThrough = false;
		GetWorld()->GetTimerManager().ClearTimer(m_PassThroughTimer);
		return;
	}

	//まだ敵と重なっているなら戻さない（急に押し出されてガタッとしないように）
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DodgePassThrough), false, Owner);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(
		Capsule->GetScaledCapsuleRadius() - 2.f, Capsule->GetScaledCapsuleHalfHeight() - 2.f);
	const bool bOverlap = GetWorld()->OverlapAnyTestByObjectType(
		Capsule->GetComponentLocation(), Capsule->GetComponentQuat(),
		FCollisionObjectQueryParams(ECC_Pawn), Shape, Params);

	if (bOverlap && GetWorld()->GetTimeSeconds() < m_PassThroughDeadline) return;

	Capsule->SetCollisionResponseToChannel(ECC_Pawn, m_SavedPawnResponse);
	m_bPassingThrough = false;
	GetWorld()->GetTimerManager().ClearTimer(m_PassThroughTimer);
}

void UCombatComponent::ResetDodgeCooldown()
{
	m_bCanDodge = true;
}

void UCombatComponent::ResetAirDodge()
{
	m_bHasAirDodged = false;
}

// -----------------------------------------------------------------------
// ヒットストップ
// -----------------------------------------------------------------------
void UCombatComponent::StartHitStop(const TArray<AActor*>& HitActors, float Duration)
{
	const float Time = Duration * m_HitStopScale;
	if (Time <= 0.f) return;

	//前のヒットストップが残っていれば先に戻す
	EndHitStop();

	//自分と、当たった敵だけ時間を遅くする（ほかのキャラはそのまま動く）
	if (auto* JustDodge = GetOwner()->FindComponentByClass<UJustDodgeComponent>())
	{
		JustDodge->SetHitStopRate(m_HitStopTimeDilation);
	}
	else
	{
		m_HitStopActors.Add(GetOwner());
	}
	for (AActor* Actor : HitActors)
	{
		m_HitStopActors.Add(Actor);
	}
	for (const TWeakObjectPtr<AActor>& Actor : m_HitStopActors)
	{
		if (Actor.IsValid()) Actor->CustomTimeDilation = m_HitStopTimeDilation;
	}

	//タイマーは世界の時間で進むので、遅くしたキャラの影響を受けずに戻せる
	GetWorld()->GetTimerManager().SetTimer(HitStopTimerHandle, this, &UCombatComponent::EndHitStop, Time, false);
}

void UCombatComponent::EndHitStop()
{
	GetWorld()->GetTimerManager().ClearTimer(HitStopTimerHandle);
	if (auto* JustDodge = GetOwner()->FindComponentByClass<UJustDodgeComponent>())
	{
		JustDodge->SetHitStopRate(1.f);
	}
	for (const TWeakObjectPtr<AActor>& Actor : m_HitStopActors)
	{
		if (Actor.IsValid()) Actor->CustomTimeDilation = 1.f;
	}
	m_HitStopActors.Reset();
}

//当たったときのカメラシェイクと振動
void UCombatComponent::PlayHitFeedback(const FComboStepData& Step)
{
	//プレイヤーのときだけ（分身の攻撃で、カメラやコントローラーを揺らさない）
	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC) return;

	if (m_AttackHitShake && Step.m_HitShakeScale > 0.f)
	{
		PC->ClientStartCameraShake(m_AttackHitShake, Step.m_HitShakeScale);
	}

	if (Step.HitForceFeedback)
	{
		FForceFeedbackParameters Params;
		Params.bIgnoreTimeDilation = true;   //ヒットストップやジャスト回避のスローでも、同じ長さで振動させる
		PC->ClientPlayForceFeedback(Step.HitForceFeedback, Params);
	}
}

void UCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	//止めたまま消えると、敵が遅いままになるので戻す
	EndHitStop();
	Super::EndPlay(EndPlayReason);
}

// -----------------------------------------------------------------------
// ジャスト回避の反撃
// -----------------------------------------------------------------------
const FComboStepData* UCombatComponent::GetCurrentStep() const
{
	if (m_bCounterActive) return &m_CounterStep;
	return ComboSteps.IsValidIndex(m_iCurrentComboIndex) ? &ComboSteps[m_iCurrentComboIndex] : nullptr;
}

int32 UCombatComponent::GetNextComboIndex() const
{
	//反撃のあとは、設定した段からコンボを続ける
	return m_bCounterActive ? m_CounterFollowUpIndex : m_iCurrentComboIndex + 1;
}

bool UCombatComponent::IsCounterAttacking() const
{
	return m_bCounterActive && IsPlayingAttackMontage();
}

bool UCombatComponent::ExecuteCounter(AActor* Target)
{
	if (!m_CounterStep.Montage) return false;

	ACharacter* OwnerCharacter = Cast<ACharacter>(GetOwner());
	UAnimInstance* Anim = (OwnerCharacter && OwnerCharacter->GetMesh())
		? OwnerCharacter->GetMesh()->GetAnimInstance() : nullptr;
	if (!Anim) return false;

	//ステートの更新（反撃は通常のコンボとは別の1段として扱う）
	m_bCounterActive = true;
	m_AttackStartTime = GetWorld()->GetTimeSeconds();
	m_bIsAttacking = true;
	m_bComboWindowOpen = false;
	m_bComboInputBuffered = false;
	HitActorsThisAttack.Empty();

	GetWorld()->GetTimerManager().ClearTimer(ComboResetTimerHandle);
	GetWorld()->GetTimerManager().SetTimer(ComboResetTimerHandle, this,
		&UCombatComponent::OnComboResetTimeout, m_CounterStep.ComboResetTime, false);

	//避けた攻撃の相手に向かって踏み込む（相手がいなければ正面へ）
	OwnerCharacter->GetCharacterMovement()->StopMovementImmediately();
	FVector Dir = OwnerCharacter->GetActorForwardVector();
	if (Target)
	{
		const FVector ToTarget = (Target->GetActorLocation() - OwnerCharacter->GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero()) Dir = ToTarget;
	}
	StartTurn(OwnerCharacter, Dir);
	StartLunge(OwnerCharacter, Dir, Target, m_CounterStep);

	//回避モーション中でも、反撃のモーションで上書きする（回避はそこで終わる）
	Anim->Montage_Play(m_CounterStep.Montage, m_CounterStep.m_PlayRate,
		EMontagePlayReturnType::MontageLength, m_CounterStep.m_StartTime);

	FOnMontageEnded EndDelegate;
	EndDelegate.BindUObject(this, &UCombatComponent::OnAttackMontageEnded);
	Anim->Montage_SetEndDelegate(EndDelegate, m_CounterStep.Montage);
	return true;
}
