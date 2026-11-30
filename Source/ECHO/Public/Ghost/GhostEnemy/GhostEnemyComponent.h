#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Ghost/Data/GhostTypes.h"
#include "GhostEnemyComponent.generated.h"

//状態変化通知デリゲート
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnGhostStateChanged, EGhostLifecycleState, NewState);

UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class ECHO_API UGhostEnemyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
    UGhostEnemyComponent();

    virtual void BeginPlay() override;
    virtual void TickComponent(
        float DeltaTime,
        ELevelTick TickType,
        FActorComponentTickFunction* ThisTickFunction) override;

    // -----------------------------------------------------------------------
    // 外部 API
    // -----------------------------------------------------------------------

    //召喚時に呼んでタイマーをスタートさせる
    void StartLifetimeTimer();

    //消える（寿命が来たとき、HP が 0 になったとき）
    void Vanish();

    //寿命を縮める（攻撃を受けたとき）。縮んで尽きたら、その場で消える
    void ReduceLife(float Seconds);

    //現在の状態を返す
    UFUNCTION(BlueprintPure, Category = "Ghost|Enemy")
    EGhostLifecycleState GetLifecycleState() const { return CurrentState; }

    //残り時間（秒）を返す（UI 用）
    UFUNCTION(BlueprintPure, Category = "Ghost|Enemy")
    float GetRemainingTime() const;

    //正規化した残り時間（0?1）を返す（UI ゲージ用）
    UFUNCTION(BlueprintPure, Category = "Ghost|Enemy")
    float GetRemainingTimeNormalized() const;

    // -----------------------------------------------------------------------
    // イベント
    // -----------------------------------------------------------------------

    //Friendly/Warning/Corrupted/Enemy/Dead のいずれかに変化したとき発火
    UPROPERTY(BlueprintAssignable, Category = "Ghost|Enemy")
    FOnGhostStateChanged OnStateChanged;

    // -----------------------------------------------------------------------
    // 設定
    // -----------------------------------------------------------------------

    //寿命（秒）。召喚時に、種類の設定データ（m_Lifetime）の値が入る
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ghost|Enemy",
        meta = (ClampMin = "5.0", ClampMax = "120.0"))
    float m_LifetimeSeconds;

    //Warning 演出を開始する残り秒数
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ghost|Enemy",
        meta = (ClampMin = "1.0", ClampMax = "10.0"))
    float m_WarningThreshold;

    //寿命が来た時に true=敵化する / false=消滅する
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ghost|Enemy")
    bool m_bCorruptOnExpire = false;

private:
    EGhostLifecycleState CurrentState = EGhostLifecycleState::Friendly;

    float m_ElapsedTime;
    bool  m_bTimerActive;

    //状態を変更してデリゲートを発火する
    void SetState(EGhostLifecycleState NewState);

    //敵化処理（見た目を敵の色にして、状態を Enemy にする）
    void Corrupt();

    //寿命の残りを見て、Warning にする・消す
    void CheckLifetime();
};
