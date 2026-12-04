//GhostArrow.cpp

#include "Ghost/Role/GhostArrow.h"
#include "Ghost/GhostCharacter/GhostCharacter.h"
#include "Player/CombatComponent.h"
#include "Combat/EnemyQuery.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GameFramework/DamageType.h"
#include "NiagaraFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"

AGhostArrow::AGhostArrow()
{
	PrimaryActorTick.bCanEverTick = false;

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(12.f);
	//壁や床には当たって止まり、キャラ（Pawn）は重なりで判定する（プレイヤーや分身はすり抜ける）
	Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Collision->SetCollisionObjectType(ECC_WorldDynamic);
	Collision->SetCollisionResponseToAllChannels(ECR_Ignore);
	Collision->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Collision->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	Collision->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	Collision->SetGenerateOverlapEvents(true);
	RootComponent = Collision;

	//スポーンした瞬間に重なっていた敵も拾えるように、コンストラクタで登録しておく
	Collision->OnComponentBeginOverlap.AddDynamic(this, &AGhostArrow::OnOverlap);
	Collision->OnComponentHit.AddDynamic(this, &AGhostArrow::OnHitWall);

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Collision);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->UpdatedComponent = Collision;
	Movement->ProjectileGravityScale = 0.f;    //まっすぐ飛ぶ
	Movement->bRotationFollowsVelocity = true; //飛ぶ向きに矢を向ける
	Movement->bShouldBounce = false;
}

void AGhostArrow::Setup(AGhostCharacter* Shooter, float Damage, float EnergyGain)
{
	m_Shooter = Shooter;
	m_Damage = Damage;
	m_EnergyGain = EnergyGain;
}

void AGhostArrow::BeginPlay()
{
	Super::BeginPlay();

	SetLifeSpan(m_LifeTime);

	//向いている方向へ飛ばす（BP で変えた速さを使うため、ここで入れる）
	Movement->MaxSpeed = m_Speed;
	Movement->Velocity = GetActorForwardVector() * m_Speed;
}

void AGhostArrow::OnOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	//生きている敵にだけ当たる（プレイヤー・分身はすり抜ける）
	if (m_bHit || !EnemyQuery::IsAliveEnemy(OtherActor)) return;
	m_bHit = true;

	AGhostCharacter* Shooter = m_Shooter.Get();
	UGameplayStatics::ApplyDamage(OtherActor, m_Damage,
		Shooter ? Shooter->GetController() : nullptr,
		Shooter ? static_cast<AActor*>(Shooter) : this,
		UDamageType::StaticClass());

	//分身の近接攻撃と同じしくみで、プレイヤーにエネルギーを渡す（GhostManager が受け取る）
	if (Shooter && Shooter->CombatComponent && m_EnergyGain > 0.f)
	{
		Shooter->CombatComponent->OnHitEnemy.Broadcast(m_EnergyGain);
	}

	PlayHitEffect(GetActorLocation());
	Destroy();
}

void AGhostArrow::OnHitWall(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	FVector NormalImpulse, const FHitResult& Hit)
{
	if (m_bHit) return;
	m_bHit = true;

	PlayHitEffect(Hit.ImpactPoint);
	Destroy();
}

void AGhostArrow::PlayHitEffect(const FVector& Location)
{
	if (m_HitEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, m_HitEffect, Location, GetActorRotation());
	}
	if (m_HitSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, m_HitSound, Location);
	}
}
