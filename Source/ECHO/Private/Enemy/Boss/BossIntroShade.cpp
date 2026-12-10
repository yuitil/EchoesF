#include "Enemy/Boss/BossEnemyCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"

namespace
{
	//鎧ができる高さを滑らかに更新する間隔。
	constexpr float formStep = 1.f / 60.f;
}

//武器を除き、鎧を登場用のマテリアルに置き換える。
void ABossEnemyCharacter::BeginIntroShade()
{
	if (!m_intro || !m_introShade || m_introShadeTime <= 0.f) { return; }
	if (GetNetMode() == NM_DedicatedServer) { return; }
	EndIntroShade();
	m_introShadeInstance = UMaterialInstanceDynamic::Create(m_introShade, this);
	if (!m_introShadeInstance) { return; }

	//全ての鎧で、足元と頭までの高さを揃える。
	const float halfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float floor = GetActorLocation().Z - halfHeight;
	m_introShadeInstance->SetScalarParameterValue(TEXT("BodyFloor"), floor);
	m_introShadeInstance->SetScalarParameterValue(TEXT("BodyHeight"), halfHeight * 2.f);
	m_introShadeInstance->SetScalarParameterValue(TEXT("FormProgress"), 0.f);

	TInlineComponentArray<USkeletalMeshComponent*> meshes(this);
	for (auto* mesh : meshes)
	{
		if (!mesh->GetSkeletalMeshAsset()) { continue; }

		//登場用の光を見せる間は、通常の光を預かる。
		m_introMaterials.Add({mesh, mesh->GetOverlayMaterial(), INDEX_NONE});
		mesh->SetOverlayMaterial(nullptr);
		for (int32 slot = 0; slot < mesh->GetNumMaterials(); ++slot)
		{
			m_introMaterials.Add({mesh, mesh->GetMaterial(slot), slot});
			mesh->SetMaterial(slot, m_introShadeInstance);
		}
	}
	//煙が動き出すカットシーンと同じ時刻を使う。
	m_introFormStart = GetWorld()->GetTimeSeconds();
	GetWorldTimerManager().SetTimer(m_introShadeTimer, this, &ABossEnemyCharacter::UpdateIntroShade, formStep, true);
}

//最初のフレームから数え、煙が消える所で鎧を完成させる。
void ABossEnemyCharacter::UpdateIntroShade()
{
	if (IsHidden()) { return; }
	const double now = GetWorld()->GetTimeSeconds();

	const float progress = FMath::Clamp(static_cast<float>((now - m_introFormStart) / m_introShadeTime), 0.f, 1.f);
	m_introShadeInstance->SetScalarParameterValue(TEXT("FormProgress"), progress);
	if (progress >= 1.f) { EndIntroShade(); }
}

//完成済みの鎧に戻し、生成用の透過を残さない。
void ABossEnemyCharacter::EndIntroShade()
{
	if (GetWorld()) { GetWorldTimerManager().ClearTimer(m_introShadeTimer); }
	m_introFormStart = -1.;
	for (const auto& saved : m_introMaterials)
	{
		auto* mesh = saved.m_mesh.Get();
		if (!mesh) { continue; }
		if (saved.m_slot == INDEX_NONE)
		{
			if (!mesh->GetOverlayMaterial()) { mesh->SetOverlayMaterial(saved.m_original); }
		}
		else if (mesh->GetMaterial(saved.m_slot) == m_introShadeInstance)
		{
			//差し替え中に止まっていた元の出現マテリアルを完成させる。
			if (auto* original = Cast<UMaterialInstanceDynamic>(saved.m_original))
			{
				original->SetScalarParameterValue(TEXT("SpawnReveal"), 1.f);
			}
			mesh->SetMaterial(saved.m_slot, saved.m_original);
		}
	}
	m_introMaterials.Reset();
	m_introShadeInstance = nullptr;
}
