//SkillComponent.cpp

#include "Player/SkillComponent.h"
#include "Player/SkillDataAsset.h"
#include "Player/ActionCharacter.h"
#include "Player/ActionMovementComponent.h"
#include "Player/CombatComponent.h"
#include "Player/LockOnComponent.h"
#include "Combat/EnemyQuery.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/Character.h"
#include "Animation/AnimInstance.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "GameFramework/RootMotionSource.h"
#include "Animation/AnimMontage.h"
#include "Engine/OverlapResult.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "DrawDebugHelpers.h"
#include "Camera/CameraShakeBase.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "NiagaraSystem.h"

static const FName SkillDashRootMotionName(TEXT("SkillDash"));

// =======================================================================
// コンポーネント
// =======================================================================
USkillComponent::USkillComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;   //ため中だけTickする
}

void USkillComponent::BeginPlay()
{
	Super::BeginPlay();

	//すり抜けを戻すときのために、元のPawnへの応答を覚えておく
	if (const AActionCharacter* Owner = GetOwnerCharacter())
	{
		m_SavedPawnResponse = Owner->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn);
	}
}

AActionCharacter* USkillComponent::GetOwnerCharacter() const
{
	return Cast<AActionCharacter>(GetOwner());
}

bool USkillComponent::CanStart() const
{
	if (!SkillData)
	{
		UE_LOG(LogTemp, Warning, TEXT("SkillComponent: SkillData is NULL"));
		return false;
	}
	return !IsBusy() && GetOwnerCharacter() != nullptr;
}

bool USkillComponent::TryConsume(int32 Cost)
{
	AActionCharacter* Owner = GetOwnerCharacter();
	if (!Owner || !Owner->TryConsumeEnergyStock(Cost))
	{
		if (m_bDebugDraw) GEngine->AddOnScreenDebugMessage(-1, 1.5f, FColor::Orange,
			FString::Printf(TEXT("Not enough stock (need %d)"), Cost));
		return false;
	}
	return true;
}

//技の開始：攻撃を中断し、空中なら重力を止める
void USkillComponent::BeginSkill(ESkillState NewState)
{
	AActionCharacter* Owner = GetOwnerCharacter();
	m_State = NewState;

	if (UCombatComponent* Combat = Owner->FindComponentByClass<UCombatComponent>())
	{
		Combat->CancelAttack();
	}

	UActionMovementComponent* Move = Cast<UActionMovementComponent>(Owner->GetCharacterMovement());
	if (Move && Move->IsFalling() && NewState != ESkillState::Charging)
	{
		Move->SetAirHover(true);
		m_bHovering = true;
	}
	else if (Move)
	{
		Move->StopMovementImmediately();
	}
}

void USkillComponent::FinishSkill(float RecoveryTime)
{
	GetWorld()->GetTimerManager().SetTimer(m_EndTimer, this, &USkillComponent::EndSkill,
		FMath::Max(RecoveryTime, 0.01f), false);
}

void USkillComponent::EndSkill()
{
	//最終奥義のモーションが残っていたら、ブレンドしながら止めて移動のアニメに戻す
	//（残ったままだと、動けるのにモーションが続いて「滑って」見える）
	if (m_State == ESkillState::Ultimate) StopUltimateMontage();
	StopChargeShake(true);

	GetWorld()->GetTimerManager().ClearTimer(m_StepTimer);
	GetWorld()->GetTimerManager().ClearTimer(m_EndTimer);
	SetComponentTickEnabled(false);
	StopOverheadCamera();   //俯瞰カメラは Tick でゆっくり元に戻す
	StopChargeCamera();     //引いたカメラも、なめらかに元へ戻す
	SetPassThroughEnemies(false);
	SetMoveSpeedRate(1.f);
	FreezeCamera(false);
	ClearChargeEffect();
	StopChargeGroundEffect();

	if (m_bHovering)
	{
		if (AActionCharacter* Owner = GetOwnerCharacter())
		{
			if (UActionMovementComponent* Move = Cast<UActionMovementComponent>(Owner->GetCharacterMovement()))
			{
				Move->SetAirHover(false);
			}
		}
		m_bHovering = false;
	}

	if (m_bDebugDraw && m_State != ESkillState::None)
	{
		GEngine->AddOnScreenDebugMessage(-1, 1.5f, FColor::Green, TEXT("Skill End"));
	}
	m_State = ESkillState::None;
	m_ChargeLevel = 0;
	m_PendingTargets.Reset();
}

// -----------------------------------------------------------------------
// 被弾しても技を続けられるか：ため中の弱い攻撃だけ耐える
// -----------------------------------------------------------------------
bool USkillComponent::ResistsHit(bool bHeavyHit) const
{
	return IsCharging() && m_bChargeResistLightHit && !bHeavyHit;
}

// -----------------------------------------------------------------------
// 共通の小道具
// -----------------------------------------------------------------------

//狙う敵：ロックオン中ならその敵、いなければ範囲内で「向きたい方向」に近い敵
AActor* USkillComponent::FindTarget(float Radius, const FVector& PreferDir) const
{
	AActionCharacter* Owner = GetOwnerCharacter();
	if (Owner->LockOnComponent && Owner->LockOnComponent->IsLockedOn())
	{
		AActor* Locked = Owner->LockOnComponent->GetTarget();
		if (EnemyQuery::IsAliveEnemy(Locked)) return Locked;
	}

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SkillFindTarget), false, Owner);
	GetWorld()->OverlapMultiByObjectType(Overlaps, Owner->GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Radius), Params);

	AActor* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();
	for (const FOverlapResult& R : Overlaps)
	{
		AActor* Enemy = R.GetActor();
		if (!EnemyQuery::IsAliveEnemy(Enemy)) continue;

		FVector To = Enemy->GetActorLocation() - Owner->GetActorLocation();
		To.Z = 0.f;
		const float Dist = To.Size();
		const float Dot = Dist > 1.f ? FVector::DotProduct(PreferDir, To / Dist) : 1.f;
		//正面に近いほど・近いほど優先
		const float Score = (1.f - Dot) * 2.f + Dist / Radius;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Enemy;
		}
	}
	return Best;
}

//スティック入力の方向（なければキャラの正面）
FVector USkillComponent::GetInputOrForward() const
{
	const AActionCharacter* Owner = GetOwnerCharacter();
	const FVector Input = Owner->GetLastMovementInputVector().GetSafeNormal2D();
	return Input.IsNearlyZero() ? Owner->GetActorForwardVector().GetSafeNormal2D() : Input;
}

//指定位置へ一定時間で移動（攻撃の踏み込みと同じ仕組み）
void USkillComponent::DashTo(const FVector& Location, float Duration)
{
	AActionCharacter* Owner = GetOwnerCharacter();
	UCharacterMovementComponent* Move = Owner->GetCharacterMovement();

	TSharedPtr<FRootMotionSource_MoveToForce> Dash = MakeShared<FRootMotionSource_MoveToForce>();
	Dash->InstanceName = SkillDashRootMotionName;
	Dash->AccumulateMode = ERootMotionAccumulateMode::Override;
	Dash->Priority = 10;
	Dash->StartLocation = Owner->GetActorLocation();
	Dash->TargetLocation = Location;
	Dash->Duration = Duration;
	Dash->bRestrictSpeedToExpected = true;
	Dash->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	Dash->FinishVelocityParams.SetVelocity = FVector::ZeroVector;

	Move->RemoveRootMotionSource(SkillDashRootMotionName);
	Move->ApplyRootMotionSource(Dash);
}

//敵（Pawn）をすり抜けるかどうか
void USkillComponent::SetPassThroughEnemies(bool bEnable)
{
	if (AActionCharacter* Owner = GetOwnerCharacter())
	{
		Owner->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,
			bEnable ? ECR_Ignore : m_SavedPawnResponse.GetValue());
	}
}

void USkillComponent::SetMoveSpeedRate(float Rate)
{
	if (AActionCharacter* Owner = GetOwnerCharacter())
	{
		if (UActionMovementComponent* Move = Cast<UActionMovementComponent>(Owner->GetCharacterMovement()))
		{
			Move->SetSpeedMultiplier(Rate);
		}
	}
}

//カメラ（SpringArm）をその場に止める／元に戻す
void USkillComponent::FreezeCamera(bool bFreeze, const FVector& Offset)
{
	AActionCharacter* Owner = GetOwnerCharacter();
	if (!Owner) return;

	if (bFreeze)
	{
		USpringArmComponent* Boom = Owner->FindComponentByClass<USpringArmComponent>();
		if (!Boom || m_FrozenBoom.IsValid()) return;

		m_FrozenBoom = Boom;
		m_BoomRelativeLocation = Boom->GetRelativeLocation();
		const FVector WorldLocation = Boom->GetComponentLocation() + Offset;
		//親（キャラ）について行かないようにして、今のワールド位置に置く
		//（SetWorldLocation だと移動量が0とみなされて位置が更新されず、原点に飛ぶので直接入れる）
		Boom->SetUsingAbsoluteLocation(true);
		Boom->SetRelativeLocation_Direct(WorldLocation);
		Boom->UpdateComponentToWorld();
	}
	else if (USpringArmComponent* Boom = m_FrozenBoom.Get())
	{
		Boom->SetUsingAbsoluteLocation(false);
		Boom->SetRelativeLocation_Direct(m_BoomRelativeLocation);
		Boom->UpdateComponentToWorld();
		m_FrozenBoom.Reset();
	}
}


//俯瞰カメラ：距離と角度を、BlendTime かけて切り替える
void USkillComponent::StartOverheadCamera(float ArmLength, float Pitch, float BlendTime)
{
	AActionCharacter* Owner = GetOwnerCharacter();
	USpringArmComponent* Boom = Owner ? Owner->FindComponentByClass<USpringArmComponent>() : nullptr;
	if (!Boom || !Owner->GetController()) return;

	//戻っている途中に再発動したときは、元の値を取り直さない
	if (m_CamBlendAlpha <= 0.f)
	{
		m_SavedArmLength = Boom->TargetArmLength;
		//Pitch は 0〜360 で入っていることがあるので -180〜180 に直す（そのままだと遠回りする）
		m_SavedPitch = FRotator::NormalizeAxis(Owner->GetController()->GetControlRotation().Pitch);
	}
	m_TargetArmLength = ArmLength;
	m_TargetPitch = Pitch;
	m_CamBlendTime = FMath::Max(BlendTime, 0.01f);
	m_CamBlendDir = 1;
	SetComponentTickEnabled(true);
}

//元のカメラへ戻し始める
void USkillComponent::StopOverheadCamera()
{
	if (m_CamBlendAlpha > 0.f || m_CamBlendDir > 0)
	{
		m_CamBlendDir = -1;
		SetComponentTickEnabled(true);
	}
}

//毎フレーム、距離と角度を少しずつ動かす
void USkillComponent::UpdateOverheadCamera(float DeltaTime)
{
	if (m_CamBlendDir == 0) return;

	AActionCharacter* Owner = GetOwnerCharacter();
	USpringArmComponent* Boom = Owner ? Owner->FindComponentByClass<USpringArmComponent>() : nullptr;
	AController* Controller = Owner ? Owner->GetController() : nullptr;
	if (!Boom || !Controller)
	{
		m_CamBlendDir = 0;
		m_CamBlendAlpha = 0.f;
		return;
	}

	m_CamBlendAlpha = FMath::Clamp(m_CamBlendAlpha + m_CamBlendDir * DeltaTime / m_CamBlendTime, 0.f, 1.f);
	//動き出しと止まり際をなめらかにする
	const float T = FMath::InterpEaseInOut(0.f, 1.f, m_CamBlendAlpha, 2.f);

	Boom->TargetArmLength = FMath::Lerp(m_SavedArmLength, m_TargetArmLength, T);
	FRotator Rot = Controller->GetControlRotation();
	Rot.Pitch = FMath::Lerp(m_SavedPitch, m_TargetPitch, T);
	Controller->SetControlRotation(Rot);

	//着いたら止める
	if ((m_CamBlendDir > 0 && m_CamBlendAlpha >= 1.f) || (m_CamBlendDir < 0 && m_CamBlendAlpha <= 0.f))
	{
		m_CamBlendDir = 0;
	}
}

void USkillComponent::PlayMontage(UAnimMontage* Montage)
{
	if (Montage)
	{
		GetOwnerCharacter()->PlayAnimMontage(Montage);
	}
}

//範囲内の敵全員にダメージ。当たった数を返す
int32 USkillComponent::DamageInSphere(const FVector& Center, float Radius, float Damage, TArray<AActor*>* OutHitActors)
{
	AActionCharacter* Owner = GetOwnerCharacter();

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SkillDamage), false, Owner);
	GetWorld()->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Radius), Params);

	TSet<AActor*> Done;
	for (const FOverlapResult& R : Overlaps)
	{
		AActor* Enemy = R.GetActor();
		if (!EnemyQuery::IsAliveEnemy(Enemy) || Done.Contains(Enemy)) continue;
		Done.Add(Enemy);
		UGameplayStatics::ApplyDamage(Enemy, Damage * Owner->GetAttackRate(), Owner->GetController(), Owner, nullptr);
	}

	if (m_bDebugDraw)
	{
		DrawDebugSphere(GetWorld(), Center, Radius, 16, Done.Num() > 0 ? FColor::Red : FColor::Yellow, false, 0.6f);
	}
	//呼び出し側が当たった敵を使いたいとき（吹き飛ばしなど）
	if (OutHitActors) *OutHitActors = Done.Array();

	return Done.Num();
}

//通り道にいる敵を集める（ダメージはまだ与えない）
void USkillComponent::CollectAlongPath(const FVector& Start, const FVector& End, float Radius)
{
	AActionCharacter* Owner = GetOwnerCharacter();

	TArray<FHitResult> Hits;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SkillDashPath), false, Owner);
	GetWorld()->SweepMultiByObjectType(Hits, Start, End, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Radius), Params);

	m_PendingTargets.Reset();
	for (const FHitResult& Hit : Hits)
	{
		AActor* Enemy = Hit.GetActor();
		if (EnemyQuery::IsAliveEnemy(Enemy) && !m_PendingTargets.Contains(Enemy))
		{
			m_PendingTargets.Add(Enemy);
		}
	}

	if (m_bDebugDraw)
	{
		const FVector Center = (Start + End) * 0.5f;
		const float Half = FVector::Dist(Start, End) * 0.5f + Radius;
		const FQuat Rot = FRotationMatrix::MakeFromZ(End - Start).ToQuat();
		DrawDebugCapsule(GetWorld(), Center, Half, Radius, Rot, FColor::Orange, false, 1.f);
	}
}

// =======================================================================
// 1ゲージ技：一閃
// 構え → 一瞬で駆け抜ける（敵をすり抜ける）→ 少し遅れて通り道の敵が斬れる
// =======================================================================
bool USkillComponent::UseDashSlash()
{
	if (!CanStart()) return false;
	const FDashSlashData& D = SkillData->DashSlash;
	if (!TryConsume(D.m_Cost)) return false;

	BeginSkill(ESkillState::DashSlash);

	//構えの間に狙う方向を向いておく
	AActionCharacter* Owner = GetOwnerCharacter();
	const FVector Dir = GetInputOrForward();
	if (AActor* Target = FindTarget(D.m_SearchRadius, Dir))
	{
		FVector To = Target->GetActorLocation() - Owner->GetActorLocation();
		To.Z = 0.f;
		if (!To.IsNearlyZero()) Owner->SetActorRotation(To.Rotation());
	}
	else
	{
		Owner->SetActorRotation(Dir.Rotation());
	}
	PlayMontage(D.Montage);

	GetWorld()->GetTimerManager().SetTimer(m_StepTimer, this, &USkillComponent::DashSlash_Go,
		FMath::Max(D.m_WindupTime, 0.01f), false);
	return true;
}

void USkillComponent::DashSlash_Go()
{
	const FDashSlashData& D = SkillData->DashSlash;
	AActionCharacter* Owner = GetOwnerCharacter();
	const FVector Start = Owner->GetActorLocation();
	const FVector Dir = Owner->GetActorForwardVector().GetSafeNormal2D();

	//敵がいれば敵を通り越すまで、いなければ決まった距離
	float Distance = D.m_Distance;
	if (AActor* Target = FindTarget(D.m_SearchRadius, Dir))
	{
		Distance = FVector::Dist2D(Start, Target->GetActorLocation()) + D.m_Overshoot;
	}
	Distance = FMath::Min(Distance, D.m_MaxDistance);
	FVector End = Start + Dir * Distance;

	//壁にめり込まないよう、地形の手前で止める（敵は無視）
	const UCapsuleComponent* Capsule = Owner->GetCapsuleComponent();
	FHitResult Wall;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SkillDashWall), false, Owner);
	if (GetWorld()->SweepSingleByObjectType(Wall, Start, End, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_WorldStatic),
		FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight() * 0.8f),
		Params))
	{
		End = Wall.Location;
	}

	CollectAlongPath(Start, End, D.m_HitRadius);
	SetPassThroughEnemies(true);
	DashTo(End, D.m_DashTime);

	GetWorld()->GetTimerManager().SetTimer(m_StepTimer, this, &USkillComponent::DashSlash_ApplyDamage,
		D.m_DashTime + D.m_DamageDelay, false);
}

void USkillComponent::DashSlash_ApplyDamage()
{
	const FDashSlashData& D = SkillData->DashSlash;
	AActionCharacter* Owner = GetOwnerCharacter();
	SetPassThroughEnemies(false);

	int32 HitCount = 0;
	for (const TWeakObjectPtr<AActor>& Enemy : m_PendingTargets)
	{
		if (EnemyQuery::IsAliveEnemy(Enemy.Get()))
		{
			UGameplayStatics::ApplyDamage(Enemy.Get(), D.m_Damage * Owner->GetAttackRate(), Owner->GetController(), Owner, nullptr);
			++HitCount;
		}
	}
	if (HitCount > 0) PlayImpactShake(m_DashSlashShake);

	if (m_bDebugDraw)
	{
		GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::Yellow,
			FString::Printf(TEXT("DashSlash hit %d"), m_PendingTargets.Num()));
	}

	FinishSkill(D.m_RecoveryTime);
}

// =======================================================================
// 3ゲージ技：テンペスト
// 敵のまわりを、中心をまたぐように何度も飛び交いながら斬る → 最後に締めの一撃
// =======================================================================
bool USkillComponent::UseTempest()
{
	if (!CanStart()) return false;
	const FTempestData& D = SkillData->Tempest;
	if (!TryConsume(D.m_Cost)) return false;

	BeginSkill(ESkillState::Tempest);

	AActionCharacter* Owner = GetOwnerCharacter();
	const FVector Dir = GetInputOrForward();
	//中心：敵を狙う設定なら近くの敵、そうでなければ発動した場所
	AActor* Target = D.m_bCenterOnTarget ? FindTarget(D.m_SearchRadius, Dir) : nullptr;
	m_TempestTarget = Target;
	m_TempestCenter = Target ? Target->GetActorLocation() : Owner->GetActorLocation();

	//発動した瞬間のキャラの正面方向へずらして固定する（横向きで出しても、アニメが進む方向と一致する）
	if (D.m_bFreezeCamera)
	{
		const FVector Forward = Owner->GetActorForwardVector().GetSafeNormal2D();
		FreezeCamera(true, Forward * D.m_CameraForwardOffset);
	}

	if (D.m_bOverheadCamera) StartOverheadCamera(D.m_CameraArmLength, D.m_CameraPitch, D.m_CameraBlendTime);

	//アニメーション型：動きはモーションに任せ、当たり判定は通知（SkillHit / SkillFinish）で入れる
	if (D.Montage)
	{
		SetPassThroughEnemies(true);
		UAnimInstance* Anim = Owner->GetMesh()->GetAnimInstance();
		if (!Anim)
		{
			EndSkill();
			return true;
		}
		Anim->Montage_Play(D.Montage);

		//モーションが終わったら技を終える
		FOnMontageEnded EndDelegate;
		EndDelegate.BindUObject(this, &USkillComponent::OnTempestMontageEnded);
		Anim->Montage_SetEndDelegate(EndDelegate, D.Montage);
		return true;
	}

	//今いる位置の角度から始める
	const FVector FromCenter = Owner->GetActorLocation() - m_TempestCenter;
	m_TempestAngle = FMath::RadiansToDegrees(FMath::Atan2(FromCenter.Y, FromCenter.X));
	m_TempestStep = 0;

	SetPassThroughEnemies(true);
	Tempest_Step();
	return true;
}

void USkillComponent::Tempest_Step()
{
	const FTempestData& D = SkillData->Tempest;
	AActionCharacter* Owner = GetOwnerCharacter();

	//中心の敵が動いたらついていく
	if (m_TempestTarget.IsValid())
	{
		m_TempestCenter = m_TempestTarget->GetActorLocation();
	}
	m_TempestCenter.Z = Owner->GetActorLocation().Z;

	if (m_TempestStep < D.m_HitCount)
	{
		//反対側の少しずれた位置へ（中心をまたいで斬り抜ける軌道になる）
		m_TempestAngle += 180.f - 40.f + FMath::FRandRange(-25.f, 25.f);
		const float Rad = FMath::DegreesToRadians(m_TempestAngle);
		const FVector Next = m_TempestCenter + FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.f) * D.m_OrbitRadius;

		//進む方向を向いて飛ぶ
		const FVector Move = (Next - Owner->GetActorLocation()).GetSafeNormal2D();
		if (!Move.IsNearlyZero()) Owner->SetActorRotation(Move.Rotation());
		DashTo(Next, D.m_DashTime);

		if (D.SlashMontages.Num() > 0)
		{
			PlayMontage(D.SlashMontages[m_TempestStep % D.SlashMontages.Num()]);
		}
		DamageInSphere(m_TempestCenter, D.m_HitRadius, D.m_Damage);

		++m_TempestStep;
		GetWorld()->GetTimerManager().SetTimer(m_StepTimer, this, &USkillComponent::Tempest_Step,
			D.m_Interval, false);
		return;
	}

	//締め：発動した場所が中心なら、その場所に戻ってから大きく斬る
	//（カメラ固定を解いたときに画面が飛ばないように）
	if (!m_TempestTarget.IsValid())
	{
		DashTo(m_TempestCenter, D.m_DashTime);
	}
	const FVector ToCenter = (m_TempestCenter - Owner->GetActorLocation()).GetSafeNormal2D();
	if (!ToCenter.IsNearlyZero()) Owner->SetActorRotation(ToCenter.Rotation());
	PlayMontage(D.FinishMontage);
	DamageInSphere(m_TempestCenter, D.m_FinishRadius, D.m_FinishDamage);

	SetPassThroughEnemies(false);
	FinishSkill(D.m_RecoveryTime);
}


//アニメーション型テンペスト：斬る瞬間の通知
void USkillComponent::SkillHit()
{
	if (m_State != ESkillState::Tempest || !SkillData) return;
	const FTempestData& D = SkillData->Tempest;
	const FVector Center = D.m_bHitAroundCharacter ? GetOwnerCharacter()->GetActorLocation() : m_TempestCenter;
	if (DamageInSphere(Center, D.m_HitRadius, D.m_Damage) > 0)
	{
		PlayImpactShake(m_TempestHitShake);
	}
}

//アニメーション型テンペスト：締めの一撃の通知
void USkillComponent::SkillFinish()
{
	if (m_State != ESkillState::Tempest || !SkillData) return;
	const FTempestData& D = SkillData->Tempest;
	AActionCharacter* Owner = GetOwnerCharacter();
	const FVector Center = D.m_bHitAroundCharacter ? Owner->GetActorLocation() : m_TempestCenter;

	//先に当たる敵だけ集める（ダメージ0を渡すと ApplyDamage は何もしないので、ここではダメージは入らない）
	TArray<AActor*> HitActors;
	DamageInSphere(Center, D.m_FinishRadius, 0.f, &HitActors);

	for (AActor* Enemy : HitActors)
	{
		ACharacter* EnemyChara = Cast<ACharacter>(Enemy);
		if (!EnemyChara) continue;

		//中心から外側へ
		FVector Dir = EnemyChara->GetActorLocation() - Center;
		Dir.Z = 0.f;
		Dir = Dir.IsNearlyZero() ? Owner->GetActorForwardVector() : Dir.GetSafeNormal();

		//ダメージより先に飛ばす
		//（敵はダメージを受けると、ひるみ処理で自分の動きを止めるため、後からだと打ち消される）
		EnemyChara->LaunchCharacter(Dir * D.m_FinishKnockback + FVector(0.f, 0.f, D.m_FinishKnockUp), true, true);

		UGameplayStatics::ApplyDamage(EnemyChara, D.m_FinishDamage * Owner->GetAttackRate(), Owner->GetController(), Owner, nullptr);
	}

	if (HitActors.Num() > 0) PlayImpactShake(m_TempestFinishShake);

	if (m_bDebugDraw)
	{
		GEngine->AddOnScreenDebugMessage(-1, 1.5f, FColor::Orange,
			FString::Printf(TEXT("Tempest Finish : %d hit"), HitActors.Num()));
	}
}

//モーションが終わったら技も終わり（後隙はモーションの中に含まれている）
void USkillComponent::OnTempestMontageEnded(UAnimMontage* Montage, bool bInterrupted)
{
	if (m_State != ESkillState::Tempest) return;
	EndSkill();
}

// =======================================================================
// 最終奥義：ため斬り（エクスカリバー型）
// 押している間ためる（段階 = ためた時間）→ 離すと段階ぶんゲージを消費し、
// 少し遅れて（振り下ろしの瞬間に）向いている方向へV字の光の斬撃を放つ
// =======================================================================
bool USkillComponent::StartCharge()
{
	if (!CanStart()) return false;
	if (GetAffordableUltimateLevel() < 1)
	{
		if (m_bDebugDraw) GEngine->AddOnScreenDebugMessage(-1, 1.5f, FColor::Orange,
			FString::Printf(TEXT("Not enough stock (need %d)"), GetUltimateStockCost(1)));
		return false;
	}

	BeginSkill(ESkillState::Charging);
	m_ChargeLevel = 0;
	m_ChargeDrained = 0.f;
	SetMoveSpeedRate(SkillData->Ultimate.m_ChargeMoveSpeedRate);
	PlayMontage(SkillData->Ultimate.ChargeMontage);

	//足元のエフェクト（ためている間だけ出す）
	SpawnChargeGroundEffect();
	StartChargeShake();
	StartChargeCamera();
	SetComponentTickEnabled(true);
	return true;
}

void USkillComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UpdateOverheadCamera(DeltaTime);
	UpdatePillarFall(DeltaTime);
	UpdateChargeCamera(DeltaTime);

	if (!IsCharging())
	{
		//カメラの切り替えも、光の柱も終わっていれば Tick を止める
		if (m_CamBlendDir == 0 && m_PillarFallElapsed < 0.f && !m_bChargeCamActive) SetComponentTickEnabled(false);
		return;
	}

	const FUltimateData& U = SkillData->Ultimate;
	const AActionCharacter* Owner = GetOwnerCharacter();
	const float PerStock = Owner->GetEnergyPerStock();

	//ゲージは一定の速さで減っていく（1本ぶん減るのに m_ChargeStepTime 秒）
	//減らせる上限は「今のゲージで払える一番上の段階」の本数ぶん
	//（ため中に分身がエネルギーを稼げば、さらに上までためられる）
	const int32 MaxLevel = GetAffordableUltimateLevel();
	const float Cap = FMath::Min(GetUltimateStockCost(MaxLevel) * PerStock, Owner->GetCurrentEnergy());
	m_ChargeDrained = FMath::Min(m_ChargeDrained + PerStock / U.m_ChargeStepTime * DeltaTime, Cap);
	UpdateChargeShake();

	//段階は「減らした量」で決まる（例：1段=1本、2段=3本、3段=5本）
	int32 NewLevel = 0;
	for (int32 i = 1; i <= MaxLevel; ++i)
	{
		if (m_ChargeDrained + KINDA_SMALL_NUMBER >= GetUltimateStockCost(i) * PerStock) NewLevel = i;
	}

	if (NewLevel != m_ChargeLevel)
	{
		m_ChargeLevel = NewLevel;
		UpdateChargeEffect();
		UpdateChargeGroundEffect();
		SetChargeCameraLevel(m_ChargeLevel);
		if (m_bDebugDraw) GEngine->AddOnScreenDebugMessage(-1, 1.f, FColor::Cyan,
			FString::Printf(TEXT("Charge Lv %d"), m_ChargeLevel));
	}
}

//光の柱を、今の段階のエフェクトに差し替える（ずっと出し続けるのはエフェクト側のループで行う）
void USkillComponent::UpdateChargeEffect()
{
	if (m_ChargeLevel <= 0)
	{
		ClearChargeEffect();
		return;
	}

	UNiagaraSystem* Effect = SkillData->Ultimate.Levels[m_ChargeLevel - 1].ChargeEffect;

	//同じエフェクトのままなら出し直さない（段階が上がっても途切れないように）
	if (const UNiagaraComponent* Current = m_ChargeFX.Get())
	{
		if (Current->GetAsset() == Effect) return;
	}

	ClearChargeEffect();
	m_ChargeFX = SpawnPillar(Effect, 0.f);
}

void USkillComponent::ClearChargeEffect()
{
	if (UNiagaraComponent* FX = m_ChargeFX.Get())
	{
		FX->DestroyComponent();
	}
	m_ChargeFX.Reset();
}

void USkillComponent::ReleaseCharge()
{
	if (!IsCharging()) return;

	const FUltimateData& U = SkillData->Ultimate;
	AActionCharacter* Owner = GetOwnerCharacter();
	SetMoveSpeedRate(1.f);
	//光の柱は放ったあとも残して前に倒し、決めた時間で止める
	StopBeamEffect();
	m_BeamFX = m_ChargeFX;
	m_ChargeFX.Reset();

	//前に倒し始める（倒れきって m_PillarHoldTime たったら UpdatePillarFall で消す）
	if (m_BeamFX.IsValid()) m_PillarFallElapsed = 0.f;

	StopChargeGroundEffect(true); //地面のエフェクトは、放った場所に余韻として残して消す
	StopChargeShake(true);   //ガタガタはすぐ止めて、振り下ろしの振動を目立たせる

	//1段もたまっていなければ何もせず終わり（ゲージは減らない）
	//たまっていれば、ため中に減らした分（ゲージで見えていた分）をそのまま使う
	if (m_ChargeLevel <= 0 || !Owner->TryConsumeEnergy(m_ChargeDrained))
	{
		if (U.ChargeMontage) Owner->StopAnimMontage(U.ChargeMontage);
		EndSkill();
		return;
	}

	const FUltimateLevelData& L = U.Levels[m_ChargeLevel - 1];
	m_UltLevel = m_ChargeLevel;
	m_State = ESkillState::Ultimate;
	Owner->GetCharacterMovement()->StopMovementImmediately();

	//ロックオン中なら敵の方へ向き直ってから放つ
	if (Owner->LockOnComponent && Owner->LockOnComponent->IsLockedOn())
	{
		if (const AActor* Target = Owner->LockOnComponent->GetTarget())
		{
			FVector To = Target->GetActorLocation() - Owner->GetActorLocation();
			To.Z = 0.f;
			if (!To.IsNearlyZero()) Owner->SetActorRotation(To.Rotation());
		}
	}

	//モーション：段階専用があればそれ、なければため用モンタージュの振り下ろしへ
	UAnimInstance* Anim = Owner->GetMesh()->GetAnimInstance();
	if (L.Montage)
	{
		if (U.ChargeMontage) Owner->StopAnimMontage(U.ChargeMontage);
		PlayMontage(L.Montage);
	}
	else if (Anim && U.ChargeMontage && Anim->Montage_IsPlaying(U.ChargeMontage)
		&& U.ChargeMontage->GetSectionIndex(U.m_ReleaseSectionName) != INDEX_NONE)
	{
		Anim->Montage_JumpToSection(U.m_ReleaseSectionName, U.ChargeMontage);
	}
	else if (U.ChargeMontage)
	{
		Owner->StopAnimMontage(U.ChargeMontage);
	}

	if (m_bDebugDraw) GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::Magenta,
		FString::Printf(TEXT("ULTIMATE Lv %d"), m_UltLevel));

	//振り下ろしの瞬間に合わせて斬撃を出す
	GetWorld()->GetTimerManager().SetTimer(m_StepTimer, this, &USkillComponent::Ultimate_Fire,
		FMath::Max(U.m_ReleaseDelay, 0.01f), false);
}

void USkillComponent::Ultimate_Fire()
{
	const FUltimateLevelData& L = SkillData->Ultimate.Levels[m_UltLevel - 1];
	AActionCharacter* Owner = GetOwnerCharacter();

	//放った瞬間の位置と向きで固定（多段ヒットの間に向きが変わっても斬撃はまっすぐ）
	m_UltOrigin = Owner->GetActorLocation();
	m_UltDir = Owner->GetActorForwardVector().GetSafeNormal2D();

	//振り下ろした瞬間の振動
	PlayReleaseShake();

	//ため中からの剣のエフェクトが残っていれば、そちらを使う（重ねて出さない）
	if (L.BeamEffect && !m_BeamFX.IsValid())
	{
		const FUltimateData& U = SkillData->Ultimate;
		StopBeamEffect();

		//プレイヤーの足元から、前に倒れた（地面と平行な）向きで出す
		m_BeamFX = SpawnPillar(L.BeamEffect, 1.f);

		//決めた時間がたったら止める（出しっぱなしにしない）
		GetWorld()->GetTimerManager().SetTimer(m_BeamTimer, this,
			&USkillComponent::StopBeamEffect, U.m_BeamDuration, false);
	}

	m_UltHitsLeft = L.m_HitCount;
	Ultimate_Hit();
}

void USkillComponent::Ultimate_Hit()
{
	const FUltimateLevelData& L = SkillData->Ultimate.Levels[m_UltLevel - 1];

	DamageInWedge(m_UltOrigin, m_UltDir, L);

	//多段ヒットは1ヒットごとに揺らす（強さは段階ごとにスキルデータで決める）
	PlayImpactShake(L.m_HitShakeScale);

	if (--m_UltHitsLeft > 0)
	{
		GetWorld()->GetTimerManager().SetTimer(m_StepTimer, this, &USkillComponent::Ultimate_Hit,
			L.m_HitInterval, false);
	}
	else
	{
		FinishSkill(L.m_RecoveryTime);
	}
}

//前方にV字（先に行くほど広がる帯）の範囲にいる敵にダメージ
int32 USkillComponent::DamageInWedge(const FVector& Origin, const FVector& Dir, const FUltimateLevelData& L)
{
	AActionCharacter* Owner = GetOwnerCharacter();
	const float Tan = FMath::Tan(FMath::DegreesToRadians(L.m_HalfAngle));

	//まず届く範囲の敵をざっくり集める
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SkillWedge), false, Owner);
	GetWorld()->OverlapMultiByObjectType(Overlaps, Origin, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(L.m_Length + 200.f), Params);

	TSet<AActor*> Done;
	for (const FOverlapResult& R : Overlaps)
	{
		AActor* Enemy = R.GetActor();
		if (!EnemyQuery::IsAliveEnemy(Enemy) || Done.Contains(Enemy)) continue;

		FVector To = Enemy->GetActorLocation() - Origin;
		if (FMath::Abs(To.Z) > L.m_HalfHeight) continue;
		To.Z = 0.f;

		//前にどれだけ進んだ位置か / 中心線から横にどれだけずれているか
		const float Forward = FVector::DotProduct(To, Dir);
		if (Forward < 0.f || Forward > L.m_Length) continue;
		const float Side = FMath::Abs(FVector::CrossProduct(Dir, To).Z);

		//その位置での帯の幅（敵の太さぶん少し甘くする）
		float EnemyRadius = 0.f;
		if (const ACharacter* EnemyChara = Cast<ACharacter>(Enemy))
		{
			EnemyRadius = EnemyChara->GetCapsuleComponent()->GetScaledCapsuleRadius();
		}
		if (Side > L.m_BaseWidth + Forward * Tan + EnemyRadius) continue;

		Done.Add(Enemy);
		UGameplayStatics::ApplyDamage(Enemy, L.m_Damage * Owner->GetAttackRate(), Owner->GetController(), Owner, nullptr);
	}

	if (m_bDebugDraw)
	{
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Dir);
		const float EndWidth = L.m_BaseWidth + L.m_Length * Tan;
		const FVector NearL = Origin - Right * L.m_BaseWidth;
		const FVector NearR = Origin + Right * L.m_BaseWidth;
		const FVector FarL = Origin + Dir * L.m_Length - Right * EndWidth;
		const FVector FarR = Origin + Dir * L.m_Length + Right * EndWidth;
		const FColor Color = Done.Num() > 0 ? FColor::Red : FColor::Yellow;
		DrawDebugLine(GetWorld(), NearL, FarL, Color, false, 1.f, 0, 4.f);
		DrawDebugLine(GetWorld(), NearR, FarR, Color, false, 1.f, 0, 4.f);
		DrawDebugLine(GetWorld(), FarL, FarR, Color, false, 1.f, 0, 4.f);
		DrawDebugLine(GetWorld(), NearL, NearR, Color, false, 1.f, 0, 4.f);
	}
	return Done.Num();
}

// -----------------------------------------------------------------------
// 被弾：ため中だけキャンセル（ほかの技の最中は無敵なのでここには来ない）
// -----------------------------------------------------------------------
void USkillComponent::Interrupt()
{
	if (!IsCharging()) return;

	if (SkillData && SkillData->Ultimate.ChargeMontage)
	{
		GetOwnerCharacter()->StopAnimMontage(SkillData->Ultimate.ChargeMontage);
	}
	if (m_bDebugDraw) GEngine->AddOnScreenDebugMessage(-1, 1.5f, FColor::Red, TEXT("Charge Interrupted"));
	EndSkill();
}

void USkillComponent::PlayImpactShake(float Scale)
{
	if (!m_ImpactShake || Scale <= 0.f) return;
	AActionCharacter* Owner = GetOwnerCharacter();
	if (APlayerController* PC = Owner ? Cast<APlayerController>(Owner->GetController()) : nullptr)
	{
		PC->ClientStartCameraShake(m_ImpactShake, Scale);
	}
}

//地面のエフェクトを止める
//bLinger = true（放ったとき）：新しい粒を出すのをやめ、残っている粒は余韻として自然に消えさせる
//bLinger = false（キャンセルなど）：すぐ消す
void USkillComponent::StopChargeGroundEffect(bool bLinger)
{
	FadeOutGroundEffect(m_ChargeGroundFX.Get(), bLinger);
	m_ChargeGroundFX.Reset();

	//段階の差し替えで消えかけている前のエフェクトも同じように
	FadeOutGroundEffect(m_FadingGroundFX.Get(), bLinger);
	m_FadingGroundFX.Reset();
}

void USkillComponent::FadeOutGroundEffect(UNiagaraComponent* FX, bool bLinger)
{
	if (!FX) return;

	if (!bLinger || m_GroundEffectLingerTime <= 0.f)
	{
		FX->DestroyComponent();
		return;
	}

	//プレイヤーから切り離して、放った場所に残す
	FX->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);

	//新しい粒を止める（残っている粒が消えきったら、自動で破棄される）
	FX->Deactivate();

	//粒がずっと残る作りのエフェクトでも、決めた時間で必ず消す
	TWeakObjectPtr<UNiagaraComponent> Weak(FX);
	FTimerHandle Handle;
	GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [Weak]()
		{
			if (UNiagaraComponent* Lingering = Weak.Get())
			{
				Lingering->DestroyComponent();
			}
		}), m_GroundEffectLingerTime, false);
}

void USkillComponent::StopBeamEffect()
{
	//倒し終わったら、その場で消して終わり
	if (UNiagaraComponent* FX = m_BeamFX.Get())
	{
		FX->DestroyComponent();
	}
	m_BeamFX.Reset();
	m_PillarFallElapsed = -1.f;
	GetWorld()->GetTimerManager().ClearTimer(m_BeamTimer);
}

//その段階で使うゲージの本数（データで 0 のときは、段階の番号と同じ本数）
int32 USkillComponent::GetUltimateStockCost(int32 Level) const
{
	if (!SkillData) return 0;
	const TArray<FUltimateLevelData>& Levels = SkillData->Ultimate.Levels;
	if (!Levels.IsValidIndex(Level - 1)) return 0;

	const int32 Cost = Levels[Level - 1].m_StockCost;
	return (Cost > 0) ? Cost : Level;
}

//今持っているゲージで払える、一番上の段階（1本も足りなければ 0）
int32 USkillComponent::GetAffordableUltimateLevel() const
{
	const AActionCharacter* Owner = GetOwnerCharacter();
	if (!Owner || !SkillData) return 0;

	const int32 Stock = Owner->GetEnergyStock();
	int32 Level = 0;
	for (int32 i = 1; i <= SkillData->Ultimate.Levels.Num(); ++i)
	{
		if (GetUltimateStockCost(i) > Stock) break;
		Level = i;
	}
	return Level;
}

//ため始めの地面のエフェクト（共通の ChargeGroundEffect）
void USkillComponent::SpawnChargeGroundEffect()
{
	UNiagaraSystem* Ground = SkillData ? SkillData->Ultimate.ChargeGroundEffect.Get() : nullptr;
	m_ChargeGroundFX = SpawnGroundEffect(Ground);
}

//段階が上がったとき：その段階の地面のエフェクトがあれば差し替える（なければ今のまま）
void USkillComponent::UpdateChargeGroundEffect()
{
	if (!SkillData || !SkillData->Ultimate.Levels.IsValidIndex(m_ChargeLevel - 1)) return;

	UNiagaraSystem* Effect = SkillData->Ultimate.Levels[m_ChargeLevel - 1].GroundEffect;
	if (!Effect) return;

	//同じエフェクトのままなら出し直さない
	if (const UNiagaraComponent* Current = m_ChargeGroundFX.Get())
	{
		if (Current->GetAsset() == Effect) return;
	}

	//2つ前のエフェクトがまだ残っていれば、もう消す
	if (UNiagaraComponent* Older = m_FadingGroundFX.Get())
	{
		Older->DestroyComponent();
	}

	//今のエフェクトは新しく粒を出すのをやめさせ、残っている粒は自然に消えさせる（急に切れないように）
	m_FadingGroundFX = m_ChargeGroundFX;
	if (UNiagaraComponent* Old = m_FadingGroundFX.Get())
	{
		Old->Deactivate();
	}

	m_ChargeGroundFX = SpawnGroundEffect(Effect);
}

//地面のエフェクトを、プレイヤーの足元（カプセルの底）に付けて出す
UNiagaraComponent* USkillComponent::SpawnGroundEffect(UNiagaraSystem* Effect)
{
	AActionCharacter* Owner = GetOwnerCharacter();
	if (!Owner || !Effect) return nullptr;

	const float HalfHeight = Owner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return UNiagaraFunctionLibrary::SpawnSystemAttached(Effect, Owner->GetRootComponent(), NAME_None,
		FVector(0.f, 0.f, -HalfHeight), FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true);
}

//光の柱をプレイヤーの頭上に出す
UNiagaraComponent* USkillComponent::SpawnPillar(UNiagaraSystem* Effect, float FallAlpha)
{
	AActionCharacter* Owner = GetOwnerCharacter();
	if (!Effect || !Owner || !SkillData) return nullptr;

	return UNiagaraFunctionLibrary::SpawnSystemAttached(Effect, Owner->GetRootComponent(), NAME_None,
		GetPillarLocation(FallAlpha), GetPillarRotation(FallAlpha).Rotator(),
		EAttachLocation::KeepRelativeOffset, true);
}

//光の柱の位置：立っている位置から、倒れきった位置へ（どちらも足元から測る）
FVector USkillComponent::GetPillarLocation(float FallAlpha) const
{
	const FUltimateData& U = SkillData->Ultimate;
	const AActionCharacter* Owner = GetOwnerCharacter();
	const float HalfHeight = Owner ? Owner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.f;
	return FVector(0.f, 0.f, -HalfHeight) + FMath::Lerp(U.m_PillarOffset, U.m_PillarFallOffset, FallAlpha);
}

//光の柱の向き：立っている向きに、キャラの横軸まわりの「前への倒れ」を足す
FQuat USkillComponent::GetPillarRotation(float FallAlpha) const
{
	const FUltimateData& U = SkillData->Ultimate;
	const FQuat Fall(FRotator(-U.m_PillarFallAngle * FallAlpha, 0.f, 0.f));
	return Fall * FQuat(U.m_PillarUpRotation);
}

//放ったあと：足元を軸に前へ倒す。止めるまでは、エフェクトが終わっても出し直す
void USkillComponent::UpdatePillarFall(float DeltaTime)
{
	if (m_PillarFallElapsed < 0.f || !SkillData) return;

	const FUltimateData& U = SkillData->Ultimate;
	m_PillarFallElapsed += DeltaTime;

	//倒れきって、少し見せたら消して終わり（出し直さない）
	if (m_PillarFallElapsed >= U.m_PillarFallTime + U.m_PillarHoldTime)
	{
		StopBeamEffect();
		return;
	}

	//最初はゆっくり、最後は速く（振り下ろす勢い）
	const float T = FMath::Clamp(m_PillarFallElapsed / U.m_PillarFallTime, 0.f, 1.f);
	const float Alpha = T * T;

	if (UNiagaraComponent* FX = m_BeamFX.Get())
	{
		FX->SetRelativeLocationAndRotation(GetPillarLocation(Alpha), GetPillarRotation(Alpha));
	}
}

// -----------------------------------------------------------------------
// 最終奥義のカメラシェイクとモーション
// -----------------------------------------------------------------------

//ため中のガタガタ：ため始めに出して、Tick で強さを変え、離したら止める
void USkillComponent::StartChargeShake()
{
	StopChargeShake(true);
	if (!m_ChargeShake) return;

	AActionCharacter* Owner = GetOwnerCharacter();
	APlayerController* PC = Owner ? Cast<APlayerController>(Owner->GetController()) : nullptr;
	if (PC && PC->PlayerCameraManager)
	{
		m_ChargeShakeInstance = PC->PlayerCameraManager->StartCameraShake(m_ChargeShake, m_ChargeShakeMin);
	}
}

void USkillComponent::UpdateChargeShake()
{
	UCameraShakeBase* Shake = m_ChargeShakeInstance.Get();
	const AActionCharacter* Owner = GetOwnerCharacter();
	if (!Shake || !Owner || !SkillData) return;

	const TArray<FUltimateLevelData>& Levels = SkillData->Ultimate.Levels;
	const float PerStock = Owner->GetEnergyPerStock();

	//「ひとつ前の段階の強さ」→「次の段階の強さ」を、たまった量でなめらかにつなぐ
	//（ため始め → 1段目 → 2段目 → 3段目 と、ためるほど徐々に大きくなる）
	float FromEnergy = 0.f;
	float FromScale = m_ChargeShakeMin;
	float Scale = FromScale;
	for (int32 i = 0; i < Levels.Num(); ++i)
	{
		const float ToEnergy = GetUltimateStockCost(i + 1) * PerStock;
		const float ToScale = Levels[i].m_ChargeShakeScale;

		if (m_ChargeDrained < ToEnergy)
		{
			const float T = (ToEnergy > FromEnergy) ? (m_ChargeDrained - FromEnergy) / (ToEnergy - FromEnergy) : 1.f;
			Scale = FMath::Lerp(FromScale, ToScale, FMath::Clamp(T, 0.f, 1.f));
			break;
		}

		//この段階まではたまりきっている
		FromEnergy = ToEnergy;
		FromScale = ToScale;
		Scale = ToScale;
	}
	Shake->ShakeScale = Scale;
}

void USkillComponent::StopChargeShake(bool bImmediately)
{
	UCameraShakeBase* Shake = m_ChargeShakeInstance.Get();
	AActionCharacter* Owner = GetOwnerCharacter();
	APlayerController* PC = Owner ? Cast<APlayerController>(Owner->GetController()) : nullptr;
	if (Shake && PC && PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->StopCameraShake(Shake, bImmediately);
	}
	m_ChargeShakeInstance.Reset();
}

//放った瞬間の振動：強さは段階ごとにスキルデータで決める
void USkillComponent::PlayReleaseShake()
{
	if (!m_ReleaseShake || !SkillData) return;
	if (!SkillData->Ultimate.Levels.IsValidIndex(m_UltLevel - 1)) return;

	const float Scale = SkillData->Ultimate.Levels[m_UltLevel - 1].m_ReleaseShakeScale;
	if (Scale <= 0.f) return;

	AActionCharacter* Owner = GetOwnerCharacter();
	if (APlayerController* PC = Owner ? Cast<APlayerController>(Owner->GetController()) : nullptr)
	{
		PC->ClientStartCameraShake(m_ReleaseShake, Scale);
	}
}

//ため用モンタージュと、段階専用のモンタージュのどちらが流れていても止める
void USkillComponent::StopUltimateMontage()
{
	AActionCharacter* Owner = GetOwnerCharacter();
	UAnimInstance* Anim = (Owner && Owner->GetMesh()) ? Owner->GetMesh()->GetAnimInstance() : nullptr;
	if (!Anim || !SkillData) return;

	const FUltimateData& U = SkillData->Ultimate;
	if (U.ChargeMontage)
	{
		Anim->Montage_Stop(m_UltimateBlendOut, U.ChargeMontage);
	}
	if (U.Levels.IsValidIndex(m_UltLevel - 1) && U.Levels[m_UltLevel - 1].Montage)
	{
		Anim->Montage_Stop(m_UltimateBlendOut, U.Levels[m_UltLevel - 1].Montage);
	}
}

// -----------------------------------------------------------------------
// ため中のカメラ：段階が上がるたびに後ろへ引き、注視点を上げる
// （放ったあとも技が終わるまでは引いたまま。終わったらなめらかに戻す）
// -----------------------------------------------------------------------
void USkillComponent::StartChargeCamera()
{
	AActionCharacter* Owner = GetOwnerCharacter();
	USpringArmComponent* Boom = Owner ? Owner->FindComponentByClass<USpringArmComponent>() : nullptr;
	if (!Boom) return;

	//戻っている途中にまたためたときは、元の値を取り直さない
	//（引いたままの値を「元」として覚えてしまわないように）
	if (!m_bChargeCamActive)
	{
		m_ChargeCamDefaultArm = Boom->TargetArmLength;
		m_ChargeCamDefaultOffset = Boom->SocketOffset;
		m_ChargeCamPull = 0.f;
		m_ChargeCamLift = 0.f;
	}
	m_bChargeCamActive = true;
	m_bChargeCamReturning = false;
	m_ChargeCamTargetPull = 0.f;
	m_ChargeCamTargetLift = 0.f;
}

void USkillComponent::SetChargeCameraLevel(int32 Level)
{
	if (!m_bChargeCamActive || m_bChargeCamReturning || !SkillData) return;

	const TArray<FUltimateLevelData>& Levels = SkillData->Ultimate.Levels;
	if (Levels.IsValidIndex(Level - 1))
	{
		m_ChargeCamTargetPull = Levels[Level - 1].m_CameraPullBack;
		m_ChargeCamTargetLift = Levels[Level - 1].m_CameraLift;
	}
	else
	{
		m_ChargeCamTargetPull = 0.f;
		m_ChargeCamTargetLift = 0.f;
	}
}

void USkillComponent::StopChargeCamera()
{
	if (!m_bChargeCamActive) return;

	m_bChargeCamReturning = true;
	m_ChargeCamTargetPull = 0.f;
	m_ChargeCamTargetLift = 0.f;
	SetComponentTickEnabled(true);   //戻しきるまで Tick を回す
}

void USkillComponent::UpdateChargeCamera(float DeltaTime)
{
	if (!m_bChargeCamActive) return;

	AActionCharacter* Owner = GetOwnerCharacter();
	USpringArmComponent* Boom = Owner ? Owner->FindComponentByClass<USpringArmComponent>() : nullptr;
	if (!Boom)
	{
		m_bChargeCamActive = false;
		return;
	}

	//目標へなめらかに近づける（離れているほど速く、近づくとゆっくり）
	m_ChargeCamPull = FMath::FInterpTo(m_ChargeCamPull, m_ChargeCamTargetPull, DeltaTime, m_ChargeCameraSpeed);
	m_ChargeCamLift = FMath::FInterpTo(m_ChargeCamLift, m_ChargeCamTargetLift, DeltaTime, m_ChargeCameraSpeed);

	Boom->TargetArmLength = m_ChargeCamDefaultArm + m_ChargeCamPull;
	//上げる量はアームの先（SocketOffset）の Z で動かす
	FVector Socket = Boom->SocketOffset;
	Socket.Z = m_ChargeCamDefaultOffset.Z + m_ChargeCamLift;
	Boom->SocketOffset = Socket;

	//戻しきったら、元の値にぴったり戻して終わり
	if (m_bChargeCamReturning && m_ChargeCamPull < 1.f && m_ChargeCamLift < 1.f)
	{
		Boom->TargetArmLength = m_ChargeCamDefaultArm;
		FVector Restored = Boom->SocketOffset;
		Restored.Z = m_ChargeCamDefaultOffset.Z;
		Boom->SocketOffset = Restored;
		m_bChargeCamActive = false;
		m_bChargeCamReturning = false;
	}
}
