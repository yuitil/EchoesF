//SkillComponent.h
//ゲージを消費して出す強力な技（一閃・テンペスト・最終奥義）を管理するコンポーネント

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SkillComponent.generated.h"

class USkillDataAsset;
class UAnimMontage;
class AActionCharacter;
class USpringArmComponent;
class UNiagaraComponent;
class UNiagaraSystem;
struct FUltimateLevelData;
class UCameraShakeBase;

UENUM()
enum class ESkillState : uint8
{
	None,
	DashSlash,   //一閃
	Tempest,     //テンペスト
	Charging,    //最終奥義：ため中
	Ultimate     //最終奥義：発動中
};

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class ECHO_API USkillComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USkillComponent();

	//各技の発動。条件を満たさなければ false
	bool UseDashSlash();
	bool UseTempest();
	bool StartCharge();
	void ReleaseCharge();

	//被弾したとき：ため中ならキャンセル（ゲージは減らない）
	void Interrupt();

	//この攻撃を受けても、技を止めずに耐えるか（スーパーアーマー）
	//ため中は、弱い攻撃なら耐える。強い攻撃ではキャンセルされる
	bool ResistsHit(bool bHeavyHit) const;

	bool IsBusy()       const { return m_State != ESkillState::None; }
	bool IsCharging()   const { return m_State == ESkillState::Charging; }
	//ため中以外の技の最中は無敵
	bool IsInvincible() const { return IsBusy() && !IsCharging(); }
	int32 GetChargeLevel() const { return m_ChargeLevel; }

	//ため中に減らしたエネルギー（放つとこの分を使う）。ため中でなければ 0。UI の表示用
	float GetChargeDrainedEnergy() const { return IsCharging() ? m_ChargeDrained : 0.f; }

	//アニメーション通知から呼ぶ（ABP の AnimNotify_SkillHit / AnimNotify_SkillFinish）
	UFUNCTION(BlueprintCallable, Category = "Skill")
	void SkillHit();

	UFUNCTION(BlueprintCallable, Category = "Skill")
	void SkillFinish();

	//技でカメラを動かしている間 true（ロックオンのカメラ処理を止めるため）
	bool IsCameraOverridden() const { return m_CamBlendAlpha > 0.f || m_CamBlendDir != 0; }

protected:
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	UPROPERTY(EditAnywhere, Category = "Skill")
	TObjectPtr<USkillDataAsset> SkillData;

	//当たり判定を表示する
	UPROPERTY(EditAnywhere, Category = "Skill|Debug")
	bool m_bDebugDraw = false;


	// --- 当たったときの画面の揺れ（BPで CS_SkillImpact を設定。未設定なら揺れない） ---
	UPROPERTY(EditAnywhere, Category = "Skill|CameraShake")
	TSubclassOf<UCameraShakeBase> m_ImpactShake;

	//一閃
	UPROPERTY(EditAnywhere, Category = "Skill|CameraShake", meta = (ClampMin = "0"))
	float m_DashSlashShake = 0.7f;

	//テンペストの1撃ごと（多段なので小さめ）
	UPROPERTY(EditAnywhere, Category = "Skill|CameraShake", meta = (ClampMin = "0"))
	float m_TempestHitShake = 0.25f;

	//テンペストの締め
	UPROPERTY(EditAnywhere, Category = "Skill|CameraShake", meta = (ClampMin = "0"))
	float m_TempestFinishShake = 1.f;

	//ため中にずっと揺らす（ガタガタ）。Duration 0（終わらない）のシェイクを入れる
	UPROPERTY(EditAnywhere, Category = "Skill|CameraShake")
	TSubclassOf<UCameraShakeBase> m_ChargeShake;

	//ため始め（まだ1段もたまっていないとき）のガタガタの強さ
	UPROPERTY(EditAnywhere, Category = "Skill|CameraShake", meta = (ClampMin = "0"))
	float m_ChargeShakeMin = 0.15f;

	//放った瞬間の「ドン」
	UPROPERTY(EditAnywhere, Category = "Skill|CameraShake")
	TSubclassOf<UCameraShakeBase> m_ReleaseShake;

	//最終奥義が終わるとき、モーションを何秒かけて移動のアニメに戻すか
	UPROPERTY(EditAnywhere, Category = "Skill|Ultimate", meta = (ClampMin = "0"))
	float m_UltimateBlendOut = 0.25f;

	//ため中のカメラが、段階に合わせて引く／元に戻るときの速さ（大きいほど速い）
	UPROPERTY(EditAnywhere, Category = "Skill|Ultimate", meta = (ClampMin = "0.1"))
	float m_ChargeCameraSpeed = 4.f;

	//放ったあと、地面のエフェクトを余韻として残す最大の時間（秒）
	UPROPERTY(EditAnywhere, Category = "Skill|Ultimate", meta = (ClampMin = "0"))
	float m_GroundEffectLingerTime = 1.5f;

	//ため中に弱い攻撃を受けても、ためを続けるか（強い攻撃では必ずキャンセルされる）
	UPROPERTY(EditAnywhere, Category = "Skill|Ultimate")
	bool m_bChargeResistLightHit = true;

private:
	ESkillState m_State = ESkillState::None;
	FTimerHandle m_StepTimer;
	FTimerHandle m_EndTimer;

	// --- 一閃 ---
	TArray<TWeakObjectPtr<AActor>> m_PendingTargets;   //通り道にいた敵（遅れて斬る）

	// --- テンペスト ---
	TWeakObjectPtr<AActor> m_TempestTarget;
	FVector m_TempestCenter = FVector::ZeroVector;
	float m_TempestAngle = 0.f;
	int32 m_TempestStep = 0;

	// --- カメラ固定 ---
	TWeakObjectPtr<USpringArmComponent> m_FrozenBoom;
	FVector m_BoomRelativeLocation = FVector::ZeroVector;

	// --- 俯瞰カメラ ---
	float m_CamBlendAlpha = 0.f;     //0 = 通常、1 = 俯瞰
	int32 m_CamBlendDir = 0;         //+1 = 俯瞰へ、-1 = 通常へ、0 = 止まっている
	float m_CamBlendTime = 0.25f;
	float m_SavedArmLength = 0.f;
	float m_SavedPitch = 0.f;
	float m_TargetArmLength = 0.f;
	float m_TargetPitch = 0.f;

	// --- 最終奥義 ---
	int32 m_ChargeLevel = 0;
	float m_ChargeDrained = 0.f;                    //ため中に減らしたエネルギー
	float m_PillarFallElapsed = -1.f;               //光の柱を放ってからの時間（-1 なら出ていない）
	int32 m_UltLevel = 0;
	int32 m_UltHitsLeft = 0;
	FVector m_UltOrigin = FVector::ZeroVector;   //放った位置
	FVector m_UltDir = FVector::ForwardVector;   //放った向き
	TWeakObjectPtr<UNiagaraComponent> m_ChargeFX;   //ため中の光の柱

	TWeakObjectPtr<UNiagaraComponent> m_ChargeGroundFX;  //ため中の足元のエフェクト
	TWeakObjectPtr<UNiagaraComponent> m_FadingGroundFX;  //差し替えで消えかけている前の段階の地面のエフェクト
	TWeakObjectPtr<UNiagaraComponent> m_BeamFX;          //放ったあと倒している光の柱
	FTimerHandle m_BeamTimer;
	TWeakObjectPtr<UCameraShakeBase> m_ChargeShakeInstance;   //ため中に揺らしているシェイク

	// --- ため中のカメラ（段階ごとに引く） ---
	bool m_bChargeCamActive = false;      //引いている、または戻している最中
	bool m_bChargeCamReturning = false;   //元に戻している最中
	float m_ChargeCamDefaultArm = 0.f;    //引く前の距離
	FVector m_ChargeCamDefaultOffset = FVector::ZeroVector;   //引く前の注視点
	float m_ChargeCamPull = 0.f;          //今どれだけ引いているか
	float m_ChargeCamLift = 0.f;          //今どれだけ上げているか
	float m_ChargeCamTargetPull = 0.f;    //目標
	float m_ChargeCamTargetLift = 0.f;

	// --- 共通 ---
	bool m_bHovering = false;                         //空中で発動したので重力を止めている
	TEnumAsByte<ECollisionResponse> m_SavedPawnResponse = ECR_Block;

	AActionCharacter* GetOwnerCharacter() const;
	bool CanStart() const;
	bool TryConsume(int32 Cost);
	int32 GetUltimateStockCost(int32 Level) const;   //その段階で使うゲージの本数
	int32 GetAffordableUltimateLevel() const;        //今のゲージで払える一番上の段階
	void BeginSkill(ESkillState NewState);
	void FinishSkill(float RecoveryTime);
	void EndSkill();

	AActor* FindTarget(float Radius, const FVector& PreferDir) const;
	FVector GetInputOrForward() const;
	void DashTo(const FVector& Location, float Duration);
	void SetPassThroughEnemies(bool bEnable);
	void SetMoveSpeedRate(float Rate);
	void PlayMontage(UAnimMontage* Montage);
	void FreezeCamera(bool bFreeze, const FVector& Offset = FVector::ZeroVector);
	void StartOverheadCamera(float ArmLength, float Pitch, float BlendTime);
	void StopOverheadCamera();
	void UpdateOverheadCamera(float DeltaTime);
	void OnTempestMontageEnded(UAnimMontage* Montage, bool bInterrupted);
	int32 DamageInSphere(const FVector& Center, float Radius, float Damage, TArray<AActor*>* OutHitActors = nullptr);
	void CollectAlongPath(const FVector& Start, const FVector& End, float Radius);

	void DashSlash_Go();
	void DashSlash_ApplyDamage();
	void Tempest_Step();
	void Ultimate_Fire();
	void Ultimate_Hit();
	void PlayImpactShake(float Scale);
	void UpdateChargeEffect();
	void ClearChargeEffect();
	void StopChargeGroundEffect(bool bLinger = false);   //true：余韻を残して消す（放ったとき）／false：すぐ消す
	void FadeOutGroundEffect(UNiagaraComponent* FX, bool bLinger);
	void StopBeamEffect();
	void StartChargeShake();                     //ため中のガタガタを始める
	void UpdateChargeShake();                    //たまった量で強さを変える
	void StopChargeShake(bool bImmediately);     //ガタガタを止める
	void PlayReleaseShake();                     //放った瞬間の「ドン」
	void StopUltimateMontage();                  //最終奥義のモーションを止めて移動のアニメに戻す
	void StartChargeCamera();                    //ため始め：今のカメラを覚える
	void SetChargeCameraLevel(int32 Level);      //段階が上がったら、その段階の引きへ
	void StopChargeCamera();                     //技が終わったら、元へ戻し始める
	void UpdateChargeCamera(float DeltaTime);    //毎フレーム、なめらかに近づける
	void SpawnChargeGroundEffect();                                   //足元のエフェクトを出す
	void UpdateChargeGroundEffect();                                  //段階が上がったら、地面のエフェクトを差し替える
	UNiagaraComponent* SpawnGroundEffect(UNiagaraSystem* Effect);     //地面のエフェクトを足元に出す

	UNiagaraComponent* SpawnPillar(UNiagaraSystem* Effect, float FallAlpha);  //光の柱を足元に出す
	FQuat GetPillarRotation(float FallAlpha) const;                   //0=立っている、1=倒れきった
	FVector GetPillarLocation(float FallAlpha) const;                 //0=立っている位置、1=倒れきった位置
	void UpdatePillarFall(float DeltaTime);                           //放ったあと前に倒す
	int32 DamageInWedge(const FVector& Origin, const FVector& Dir, const FUltimateLevelData& Level);
};
