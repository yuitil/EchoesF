//GhostManagerComponent.h
//分身の召喚と管理（プレイヤーに付ける）
//・種類（タンク・アーチャー・フィールダー）ごとに1体まで
//・十字キー ←→ で種類を選び、X で召喚。出ている種類で X を2回続けて押すと消える
//・消えたら（寿命が尽きた・自分で消した）、種類ごとのリキャストが始まる

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Ghost/Data/GhostTypes.h"
#include "GhostManagerComponent.generated.h"

class AGhostCharacter;
class UGhostTypeData;
class UGhostRecorderComponent;

//召喚・消滅・状態の変化・選択の変更があったとき（UI 用）
DECLARE_MULTICAST_DELEGATE(FOnGhostSlotsChanged);
//分身の攻撃が敵に当たったとき（得たエネルギー）
DECLARE_MULTICAST_DELEGATE_OneParam(FOnGhostHitEnemy, float);
//リキャストが終わって、その枠の分身を呼べるようになったとき（枠の番号）
DECLARE_MULTICAST_DELEGATE_OneParam(FOnGhostReady, int32);

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class ECHO_API UGhostManagerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UGhostManagerComponent();

	//十字キー ←→：選ぶ種類を左右に1つずらす（端まで行ったら反対側へ。未設定の枠は飛ばす）
	void CycleSelection(int32 Direction);

	//X：選んでいる種類を召喚する。出ていれば「消す準備」、準備中にもう一度押すと消す
	void OnSummonPressed();

	//召喚中の分身を全部消して、リキャストもなくす（やられて復帰したとき）
	void DestroyAllGhosts();

	// --- UI 用 ---
	int32 GetSlotCount() const { return m_GhostTypes.Num(); }
	int32 GetSelectedIndex() const { return m_SelectedIndex; }
	const UGhostTypeData* GetTypeData(int32 Index) const;

	//その種類が出ているか
	bool IsActive(int32 Index) const;

	//残り寿命の割合（1 → 0）。出ていなければ 0
	float GetLifeRatio(int32 Index) const;

	//リキャストの進み具合（0 → 1）。1 なら出せる
	float GetRecastRatio(int32 Index) const;

	//「もう一度押すと消える」状態か
	bool IsDismissPending(int32 Index) const;

	//今すぐ召喚できるか（種類あり・出ていない・リキャスト済み・ゲージが足りる）
	bool CanSummon(int32 Index) const;

	//各枠の分身の状態（召喚していない枠は Dead）
	void GetSlotStates(TArray<EGhostLifecycleState>& OutStates) const;

	FOnGhostSlotsChanged OnSlotsChanged;
	FOnGhostHitEnemy OnGhostHitEnemy;
	FOnGhostReady OnGhostReady;

protected:
	virtual void BeginPlay() override;

	//種類の一覧（並び順 = UI のアイコンの左から）。まだ作っていない種類は空のままでよい
	UPROPERTY(EditAnywhere, Category = "Ghost|Manager")
	TArray<TObjectPtr<UGhostTypeData>> m_GhostTypes;

	//BT を種類で決めていないとき、傾向を読むのに使う行動記録の長さ（秒）
	UPROPERTY(EditAnywhere, Category = "Ghost|Manager", meta = (ClampMin = "1"))
	float m_SnapshotDuration = 20.f;

	//召喚する位置（プレイヤーから見て X=前、Y=右）
	UPROPERTY(EditAnywhere, Category = "Ghost|Manager")
	FVector SpawnOffset = FVector(0.f, -100.f, 0.f);

	//X の2回押しで消すとき、1回目から2回目までの受付時間（秒）
	UPROPERTY(EditAnywhere, Category = "Ghost|Manager", meta = (ClampMin = "0.2"))
	float m_DismissWindow = 1.f;

	//出せなかった理由などを画面に出す
	UPROPERTY(EditAnywhere, Category = "Ghost|Manager")
	bool m_bDebugLog = false;

private:
	int32 m_SelectedIndex = 0;

	//枠ごとの召喚中の分身（m_GhostTypes と同じ並び）
	TArray<TWeakObjectPtr<AGhostCharacter>> m_ActiveGhosts;

	//枠ごとの、リキャストが終わる時刻（ゲーム内の時間）
	TArray<float> m_RecastEndTime;

	//枠ごとの、リキャストが終わった瞬間を知らせるタイマー
	TArray<FTimerHandle> m_RecastTimers;

	//消す準備中の枠と、受付が終わる時刻（実時間。スロー中でも受付の長さを変えない）
	int32 m_DismissPendingIndex = INDEX_NONE;
	double m_DismissPendingUntil = 0.0;

	UPROPERTY()
	TObjectPtr<UGhostRecorderComponent> m_Recorder;

	bool TrySummon(int32 Index);
	void Dismiss(int32 Index);
	void DebugLog(const FString& Message, const FColor& Color) const;

	UFUNCTION()
	void HandleGhostDestroyed(AActor* DestroyedActor);

	UFUNCTION()
	void HandleGhostStateChanged(EGhostLifecycleState NewState);

	void HandleGhostHitEnemy(float EnergyGain);

	void HandleRecastFinished(int32 Index);
};