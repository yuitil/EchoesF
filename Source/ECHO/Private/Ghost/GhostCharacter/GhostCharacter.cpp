//GhostCharacter.cpp

#include "Ghost/GhostCharacter/GhostCharacter.h"
#include "Ghost/GhostEnemy/GhostEnemyComponent.h"
#include "Ghost/AutonomousGhost/AutonomousGhostAIController.h"
#include "Ghost/Data/GhostTypeData.h"
#include "Ghost/Role/GhostRoleComponent.h"
#include "BehaviorTree/BehaviorTree.h"
#include "Player/ActionMovementComponent.h"
#include "Player/CombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/DamageEvents.h"
#include "TimerManager.h"

AGhostCharacter::AGhostCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UActionMovementComponent>(
		ACharacter::CharacterMovementComponentName))
{
	//※ サブオブジェクト名（"CombatComponent_New" など）は、BP に入っている設定値を残すため変えない
	CombatComponent = CreateDefaultSubobject<UCombatComponent>(TEXT("CombatComponent_New"));
	EnemyComponent = CreateDefaultSubobject<UGhostEnemyComponent>(TEXT("EnemyComponent"));

	//移動方向に自動で向く（プレイヤーと同じ設定）
	if (UCharacterMovementComponent* CMC = GetCharacterMovement())
	{
		CMC->bOrientRotationToMovement = true;
		CMC->RotationRate = FRotator(0.f, 1000.f, 0.f);
	}
	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	//スポーンしたら自律行動の AI が憑依する（BP では BP_AutonomousGhostAIController を指定）
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	AIControllerClass = AAutonomousGhostAIController::StaticClass();

	//剣を右手のソケットに付ける
	WeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WeaponMesh"));
	WeaponMesh->SetupAttachment(GetMesh(), TEXT("WeaponSocket"));
	WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AGhostCharacter::InitializeGhost(const TArray<FGhostActionData>& Snapshot, const UGhostTypeData* Type)
{
	//種類ごとの設定（寿命・攻撃を受けたときの縮み方）
	if (Type)
	{
		m_DamageToLife = Type->m_DamageToLife;
		if (EnemyComponent)
		{
			EnemyComponent->m_LifetimeSeconds = Type->m_Lifetime;
		}
	}

	//寿命のカウントを始める
	if (EnemyComponent)
	{
		EnemyComponent->StartLifetimeTimer();
	}

	//立ち回りの BT は、登場の行動（タンクの叫びなど）が終わってから始める
	m_PendingSnapshot = Snapshot;
	m_PendingTree = Type ? Type->BehaviorTree.Get() : nullptr;

	float EntranceTime = 0.f;
	if (UGhostRoleComponent* RoleComp = FindComponentByClass<UGhostRoleComponent>())
	{
		EntranceTime = RoleComp->OnSummoned();
	}

	if (EntranceTime > 0.f)
	{
		GetWorldTimerManager().SetTimer(m_StartAITimer, this, &AGhostCharacter::StartAI, EntranceTime, false);
	}
	else
	{
		StartAI();
	}
}

void AGhostCharacter::StartAI()
{
	//種類ごとの BT があればそれ、なければ行動記録の傾向から選ぶ
	if (AAutonomousGhostAIController* AI = Cast<AAutonomousGhostAIController>(GetController()))
	{
		AI->StartBehavior(m_PendingTree.Get(), m_PendingSnapshot);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[GhostCharacter] AI Controller が AutonomousGhostAIController ではありません"));
	}
	m_PendingSnapshot.Empty();
}

void AGhostCharacter::OnCorrupted()
{
	//全マテリアルを敵の色に差し替える
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (!EnemyMaterial || !MeshComp) return;

	for (int32 i = 0; i < MeshComp->GetNumMaterials(); ++i)
	{
		MeshComp->SetMaterial(i, EnemyMaterial);
	}
}

float AGhostCharacter::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
	AController* EventInstigator, AActor* DamageCauser)
{
	//役割ごとの反応（アーチャーは逃げる）
	if (UGhostRoleComponent* RoleComp = FindComponentByClass<UGhostRoleComponent>())
	{
		RoleComp->OnDamaged(DamageAmount, DamageCauser);
	}

	//縮まない種類は、攻撃を受けても何も起きない
	if (m_DamageToLife <= 0.f || !EnemyComponent) return 0.f;

	const float Actual = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);

	//ダメージぶん寿命を縮める（尽きたらその場で消える）
	EnemyComponent->ReduceLife(Actual * m_DamageToLife);
	return Actual;
}
