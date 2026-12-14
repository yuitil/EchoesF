//CombatComponent.h
//コンバットコンポーネントヘッダー
//
//戦闘統括コンポーネント
//コンボの状態管理、現在装備中の武器
//回避、アクショントリガー、無敵時間

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "CombatComponent.generated.h"

class UActionMovementComponent;
class UAnimMontage;
class UCameraShakeBase;
class UForceFeedbackEffect;

//敵にヒットした際、キャラクタークラスにダメージを通知するデリゲート
DECLARE_MULTICAST_DELEGATE_OneParam(FOnHitEnemyDelegate, float);

USTRUCT(BlueprintType)
struct FComboStepData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere)
	UAnimMontage* Montage = nullptr;

	//攻撃判定の球体の半径
	UPROPERTY(EditAnywhere)
	float HitRadius = 60.f;

	//攻撃判定を前方へ伸ばす長さ
	UPROPERTY(EditAnywhere)
	float HitRange = 100.f;

	//敵に与える基本ダメージ
	UPROPERTY(EditAnywhere)
	float Damage = 20.f;

	//吹き飛ばし力（0なら吹き飛ばしなし）
	UPROPERTY(EditAnywhere)
	float LaunchForce = 0.f;

	//この攻撃が敵1体に当たったときに得るエネルギー
	UPROPERTY(EditAnywhere)
	float m_EnergyGain = 10.f;

	//コンボ入力受付開始タイミング
	UPROPERTY(EditAnywhere)
	float ComboWindowStart = 0.5f;

	//コンボリセットまでの時間
	UPROPERTY(EditAnywhere)
	float ComboResetTime = 1.0f;

	//アニメーションの再生速度
	UPROPERTY(EditAnywhere)
	float m_PlayRate = 1.f;
	//アニメーションの再生開始位置(秒)、振りかぶりを省略できる
	UPROPERTY(EditAnywhere)
	float m_StartTime = 0.f;

	//敵がいないときの踏み込み距離
	UPROPERTY(EditAnywhere)
	float m_LungeDistance = 40.f;
	//敵に向かって詰める最大距離
	UPROPERTY(EditAnywhere)
	float m_LungeMaxDistance = 250.f;
	//踏み込みにかける時間（0なら踏み込まない）
	UPROPERTY(EditAnywhere)
	float m_LungeDuration = 0.15f;

	//空中攻撃時の前進距離（0なら前進しない）
	UPROPERTY(EditAnywhere)
	float m_AirLungeDistance = 30.f;

	//当たった瞬間に止まる時間（秒）。0でヒットストップなし
	UPROPERTY(EditAnywhere)
	float m_HitStopTime = 0.06f;

	//当たったときに鳴らす音（空なら鳴らさない）
	UPROPERTY(EditAnywhere)
	TObjectPtr<USoundBase> HitSound = nullptr;

	//当たったときのカメラシェイクの強さ（0 で揺らさない）。シェイクの種類は CombatComponent の m_AttackHitShake
	UPROPERTY(EditAnywhere)
	float m_HitShakeScale = 0.f;

	//当たったときのコントローラーの振動（空なら振動しない）
	UPROPERTY(EditAnywhere)
	TObjectPtr<UForceFeedbackEffect> HitForceFeedback = nullptr;
};

class UComboDataAsset;
class USoundBase;

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class ECHO_API UCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCombatComponent();

	virtual void BeginPlay() override;

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	//攻撃
	void ExecuteAttack();
	//回避（OverrideDirection を渡すとその方向へ回避。AI行動用）
	void ExecuteDodge(const FVector& OverrideDirection = FVector::ZeroVector);
	//キャラクターの着地時などに、空中回避の使用済みフラグをリセットする関数
	void ResetAirDodge();

	//着地時に呼ぶ：空中攻撃の使用済みフラグをリセット
	void ResetAirAttack();

	//AnimationNotifyから呼ばれる、当たり判定
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void CheckHit();

	//被弾などで攻撃を強制的に中断する
	void CancelAttack() { OnComboResetTimeout(); }

	//ジャスト回避の反撃を出す（Target：避けた攻撃の相手。いなければ正面へ）
	bool ExecuteCounter(AActor* Target);

	//反撃の最中か（この間は無敵）
	bool IsCounterAttacking() const;

	//AnimationNotifyから呼ばれる、コンボの次の段階への移行を受け付ける関数
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void OpenComboWindow();

	//AnimationNotifyから呼ばれる、コンボ受付終了関数
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void CloseComboWindow();

	//コンボの段階を取得する関数、AI行動用
	int32 GetCurrentComboIndex() const { return m_iCurrentComboIndex; }

	FOnHitEnemyDelegate OnHitEnemy;

	//攻撃中に移動を制限するための関数
	bool IsPlayingAttackMontage() const;

	//プレイヤーが向きたい方向を渡す関数
	void SetDesiredDirection(const FVector& Dir) { m_DesiredDirection = Dir; }

	//与えるダメージの倍率（フィールダーのバフなど。1.0 で通常）
	void SetDamageRate(float Rate) { m_DamageRate = Rate; }

protected:
	//BPからコンボルートや各段数のパラメータを設定する配列
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Combo")
	TArray<FComboStepData> ComboSteps;

	//コンボの設定データ（設定されていれば、こちらの内容を ComboSteps として使う）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Combo")
	TObjectPtr<UComboDataAsset> ComboData;

	//攻撃開始時に入力方向へ向き直るまでの時間（0なら瞬時）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Combo")
	float m_AttackTurnDuration;

	//吸い付き対象を探す距離
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Assist")
	float m_AssistRange = 400.f;
	//吸い付く角度（基準方向から左右それぞれ何度まで）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Assist")
	float m_AssistHalfAngle = 40.f;
	//敵の中心からこの距離で踏み込みを止める（敵にめり込まないように）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Assist")
	float m_LungeStopDistance = 150.f;
	//吸い付き対象をデバッグ表示する
	UPROPERTY(EditAnywhere, Category = "Combat|Assist")
	bool m_bDebugAssist = false;

	//回避時に押し出す瞬発力な力
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Dodge")
	float m_DodgeForce;

	//回避アクションの持続時間
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Dodge")
	float m_DodgeDuration;

	//次に回避が使用可能になるまでのクールダウン
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Dodge")
	float m_DodgeCooldown;

	//攻撃の途中でも回避でキャンセルできるか
	UPROPERTY(EditAnywhere, Category = "Combat|Dodge")
	bool m_bDodgeCancelAttack = true;

	//攻撃を始めてからこの秒数が経つまでは回避キャンセルできない（0なら出した瞬間からキャンセル可）
	UPROPERTY(EditAnywhere, Category = "Combat|Dodge", meta = (ClampMin = "0"))
	float m_DodgeCancelDelay = 0.f;

	//回避キャンセルしたとき、攻撃モーションを消す速さ（秒）
	UPROPERTY(EditAnywhere, Category = "Combat|Dodge", meta = (ClampMin = "0"))
	float m_DodgeCancelBlendOut = 0.1f;

	//スティックを倒していないときは後ろへ回避する（false なら前へ）
	UPROPERTY(EditAnywhere, Category = "Combat|Dodge")
	bool m_bBackstepWhenNoInput = true;

	// --- ローリング回避（モーションの動きで移動する） ---
	//8方向のローリング [0]前 [1]右前 [2]右 [3]右後ろ [4]後ろ [5]左後ろ [6]左 [7]左前
	//ロックオン外は入力方向を向いて [0] を使う。空なら従来の回避（分身用）
	UPROPERTY(EditAnywhere, Category = "Combat|Dodge|Motion")
	TArray<TObjectPtr<UAnimMontage>> m_DodgeMontages;

	//再生速度
	UPROPERTY(EditAnywhere, Category = "Combat|Dodge|Motion", meta = (ClampMin = "0.1"))
	float m_DodgePlayRate = 1.f;

	//進む距離の倍率（モーションの移動量 × この値）
	UPROPERTY(EditAnywhere, Category = "Combat|Dodge|Motion", meta = (ClampMin = "0.1"))
	float m_DodgeDistanceScale = 1.f;

	//方向ごとの距離の倍率 [0]前 [1]右前 [2]右 [3]右後ろ [4]後ろ [5]左後ろ [6]左 [7]左前
	//m_DodgeDistanceScale にさらにかける。空、または足りない方向は 1
	//（斜めのモーションだけ移動量が大きい、などをそろえる）
	UPROPERTY(EditAnywhere, Category = "Combat|Dodge|Motion", meta = (ClampMin = "0.1"))
	TArray<float> m_DodgeDirectionScales;

	//ローリング中は敵をすり抜ける
	UPROPERTY(EditAnywhere, Category = "Combat|Dodge|Motion")
	bool m_bDodgePassThroughPawns = true;

	//ローリング後も敵と重なっていたら、すり抜けを続ける最大時間（離れたらすぐ戻る）
	UPROPERTY(EditAnywhere, Category = "Combat|Dodge|Motion", meta = (ClampMin = "0"))
	float m_PassThroughMaxExtraTime = 1.f;

	// --- ジャスト回避の反撃 ---
	//反撃の設定（モーション・ダメージ・踏み込みなど。通常攻撃の1段と同じ項目）
	UPROPERTY(EditAnywhere, Category = "Combat|Counter")
	FComboStepData m_CounterStep;

	//反撃のあとに攻撃ボタンを押したとき、コンボの何段目につなぐか（0＝1段目、1＝2段目）
	UPROPERTY(EditAnywhere, Category = "Combat|Counter", meta = (ClampMin = "0"))
	int32 m_CounterFollowUpIndex = 1;

	//攻撃の当たり判定（黄色・赤の球）を表示する
	UPROPERTY(EditAnywhere, Category = "Combat|Debug")
	bool m_bDebugDrawHit = false;

	//ヒットストップ中の時間の速さ（0.05 = ほぼ止まる）
	UPROPERTY(EditAnywhere, Category = "Combat|HitStop", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float m_HitStopTimeDilation = 0.05f;

	//ヒットストップの長さの倍率（分身は小さくする。0でなし）
	UPROPERTY(EditAnywhere, Category = "Combat|HitStop", meta = (ClampMin = "0"))
	float m_HitStopScale = 1.f;

	//通常攻撃が当たったときのカメラシェイク（強さは段ごとの m_HitShakeScale。プレイヤーのときだけ揺らす）
	UPROPERTY(EditAnywhere, Category = "Combat|HitStop")
	TSubclassOf<UCameraShakeBase> m_AttackHitShake;

	//当たったときの音の音量（分身は小さくする）
	UPROPERTY(EditAnywhere, Category = "Combat|Sound", meta = (ClampMin = "0"))
	float m_HitSoundVolume = 1.f;

private:
	//攻撃方向を決める（吸い付き対象がいればOutTargetに入る）
	FVector ResolveAttackDirection(ACharacter* Owner, AActor*& OutTarget) const;
	//基準方向の近くにいる敵を探す
	AActor* FindAssistTarget(ACharacter* Owner, const FVector& BaseDir) const;
	//指定方向への向き直りを開始
	void StartTurn(ACharacter* Owner, const FVector& Dir);
	//踏み込みを開始
	void StartLunge(ACharacter* Owner, const FVector& Dir, const AActor* Target, const FComboStepData& Step);

	// --- 空中攻撃 ---
	bool m_bAirAttack = false;        //今のコンボが空中で始まったか
	bool m_bAirComboAllowed = false;  //空中で次の段に進めるか（前の段が当たったか）
	bool m_bHasAirAttacked = false;   //この滞空中にすでに空中攻撃したか

	void SetAirHover(bool bEnable);
	void EndAirAttack();
	void OnAttackMontageEnded(UAnimMontage* Montage, bool bInterrupted);

	// --- コンボ制御の内容状態変数 ---
	int32 m_iCurrentComboIndex;     //現在コンボの何段目か
	bool m_bIsAttacking;            //現在攻撃モーション中か
	bool m_bComboWindowOpen;        //現在次のコンボ入力を受ける状態か
	bool m_bComboInputBuffered;     //受付窓口が開く前に攻撃ボタンが押された場合の「先行入力」

	FVector m_DesiredDirection = FVector::ZeroVector;   //攻撃開始時に向く方向
	FRotator m_TurnStartRot;     //回転開始時の向き
	FRotator m_TurnTargetRot;    //回転後の向き
	float m_TurnElapsed;   //回転開始からの経過時間
	float m_AttackStartTime = 0.f;   //今の段の攻撃を出した時刻（回避キャンセルの判定用）
	float m_DamageRate = 1.f;        //与えるダメージの倍率（SetDamageRate で変える）

	// --- タイマーハンドル ---
	FTimerHandle ComboResetTimerHandle;
	FTimerHandle DodgeTimerHandle;
	FTimerHandle DodgeCoolDownTimerHandle;

	// --- ヒットストップ ---
	FTimerHandle HitStopTimerHandle;
	TArray<TWeakObjectPtr<AActor>> m_HitStopActors;   //止めている相手（自分も含む）
	void StartHitStop(const TArray<AActor*>& HitActors, float Duration);
	void EndHitStop();

	//当たったときのカメラシェイクと振動（プレイヤーのときだけ）
	void PlayHitFeedback(const FComboStepData& Step);

	// --- 回避制御の内部状態変数 ---
	bool m_bCanDodge;               //現在回避可能かどうか
	bool m_bHasAirDodged;           //空中回避を既に実行したか
	bool m_bIsDodging;

	// --- ローリング ---
	UPROPERTY()
	TObjectPtr<UAnimMontage> m_CurrentDodgeMontage;

	// --- 反撃 ---
	bool m_bCounterActive = false;                //今の攻撃が反撃か
	const FComboStepData* GetCurrentStep() const; //今の攻撃の設定（反撃なら反撃の設定）
	int32 GetNextComboIndex() const;              //次に出すコンボの段

	bool m_bPassingThrough = false;                                   //敵をすり抜け中か
	TEnumAsByte<ECollisionResponse> m_SavedPawnResponse = ECR_Block;  //すり抜け前の設定
	float m_PassThroughDeadline = 0.f;                                //すり抜けを強制的に戻す時刻
	FTimerHandle m_PassThroughTimer;

	//bNoInput：スティックを倒していない（ロックオン外でも振り向かず、その向きのままバックステップする）
	bool StartDodgeMontage(ACharacter* Owner, UActionMovementComponent* MoveComp, const FVector& Dir, bool bNoInput = false);
	int32 GetDodgeIndex(const FVector& Forward, const FVector& Dir) const;
	bool IsOwnerLockedOn() const;
	void OnDodgeBlendingOut(UAnimMontage* Montage, bool bInterrupted);
	void BeginPassThroughPawns(ACharacter* Owner);
	void StartRestorePawnCollision();
	void TryRestorePawnCollision();

	//多段ヒット防止、当たった敵を記録するリスト
	TArray<AActor*> HitActorsThisAttack;

	//地上コンボが敵ごとに何段続けて当たったかを覚える。
	TMap<TWeakObjectPtr<AActor>, int32> m_minionComboHits;

	//指定されたコンボ段数のアニメーション再生とデータ初期化を行う関数
	void ExecuteComboStep(int32 StepIndex);
	//コンボ入力が間に合わずにタイマーが満了した際のリセット関数
	void OnComboResetTimeout();
	//回避時間が終了した際に物理状態を元に戻す関数
	void EndDodge();
	//クールダウンタイマー終了時に回避状態に戻す関数
	void ResetDodgeCooldown();


public:
	bool IsAttacking() const { return m_bIsAttacking; }
	bool IsDodging()   const { return m_bIsDodging; }
};
