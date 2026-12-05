// Copyright Cooker Game. All Rights Reserved.

#include "Utils/CCB_LevelVisualUtils.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Crc.h"

namespace
{
	UMaterialInterface* LoadCachedMaterial(const TCHAR* Path, TWeakObjectPtr<UMaterialInterface>& Cached)
	{
		if (UMaterialInterface* Existing = Cached.Get()) return Existing;
		UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(nullptr, Path);
		Cached = Loaded;
		return Loaded;
	}

	UMaterialInterface* GetColorwayParent()
	{
		static TWeakObjectPtr<UMaterialInterface> Parent;
		return LoadCachedMaterial(TEXT("/CoreCombat/Materials/MI_DefaultColorway.MI_DefaultColorway"), Parent);
	}

	UMaterialInterface* GetGridParent()
	{
		static TWeakObjectPtr<UMaterialInterface> Parent;
		return LoadCachedMaterial(TEXT("/CoreCombat/Materials/MI_PrototypeGrid_Gray.MI_PrototypeGrid_Gray"), Parent);
	}

	UMaterialInterface* GetBasicShapeMaterial()
	{
		static TWeakObjectPtr<UMaterialInterface> Mat;
		return LoadCachedMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"), Mat);
	}

	UMaterialInterface* GetWorldGridMaterial()
	{
		static TWeakObjectPtr<UMaterialInterface> Mat;
		return LoadCachedMaterial(TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"), Mat);
	}

	/** 判断组件槽位 0 是否仍是"未着色"的引擎默认材质。 */
	bool IsDefaultMaterial(UMaterialInterface* Mat)
	{
		if (!Mat) return true;
		if (Mat == GetBasicShapeMaterial() || Mat == GetWorldGridMaterial()) return true;
		if (UMaterial::GetDefaultMaterial(MD_Surface) && Mat == UMaterial::GetDefaultMaterial(MD_Surface)) return true;
		return false;
	}

	UMaterialInstanceDynamic* MakeOrGetMID(UMaterialInterface* Parent, const FLinearColor& Color,
		const FName ParamName, TMap<FColor, TWeakObjectPtr<UMaterialInstanceDynamic>>& Cache)
	{
		const FColor Key = Color.ToFColor(false);
		if (const TWeakObjectPtr<UMaterialInstanceDynamic>* Found = Cache.Find(Key))
		{
			if (UMaterialInstanceDynamic* MID = Found->Get()) return MID;
		}
		if (!Parent) return nullptr;

		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
		if (!MID) return nullptr;
		MID->SetVectorParameterValue(ParamName, Color);
		Cache.Add(Key, MID);
		return MID;
	}
}

UMaterialInstanceDynamic* FCCB_LevelVisualUtils::GetColorwayMID(const FLinearColor& Color)
{
	static TMap<FColor, TWeakObjectPtr<UMaterialInstanceDynamic>> Cache;
	return MakeOrGetMID(GetColorwayParent(), Color, TEXT("Base Color"), Cache);
}

UMaterialInstanceDynamic* FCCB_LevelVisualUtils::GetGridMID(const FLinearColor& SurfaceColor)
{
	static TMap<FColor, TWeakObjectPtr<UMaterialInstanceDynamic>> Cache;
	return MakeOrGetMID(GetGridParent(), SurfaceColor, TEXT("SurfaceColor"), Cache);
}

void FCCB_LevelVisualUtils::ApplyMeshColor(UStaticMeshComponent* MeshComp, const FLinearColor& Color)
{
	if (!MeshComp) return;
	if (UMaterialInstanceDynamic* MID = GetColorwayMID(Color))
	{
		MeshComp->SetMaterial(0, MID);
	}
}

FLinearColor FCCB_LevelVisualUtils::GetWingFloorColor(const FString& DebugName)
{
	if (DebugName.Contains(TEXT("CentralHub")))  return FLinearColor(0.10f, 0.11f, 0.14f); // 石墨深灰
	if (DebugName.Contains(TEXT("NorthWing")))   return FLinearColor(0.10f, 0.22f, 0.42f); // 北翼·弹道 = 钢蓝
	if (DebugName.Contains(TEXT("EastWing")))    return FLinearColor(0.42f, 0.26f, 0.08f); // 东翼·射击模式 = 琥珀
	if (DebugName.Contains(TEXT("SouthWing")))   return FLinearColor(0.10f, 0.32f, 0.16f); // 南翼·近战/投掷 = 军绿
	if (DebugName.Contains(TEXT("WestWing")))    return FLinearColor(0.34f, 0.10f, 0.20f); // 西翼·网络/PvP = 绯红
	return FLinearColor(0.20f, 0.21f, 0.24f);
}

FLinearColor FCCB_LevelVisualUtils::GetCategoryColor(const FString& ActorClassName, const FString& ActorName)
{
	auto C = [](float R, float G, float B) { return FLinearColor(R, G, B, 1.0f); };

	if (ActorClassName.Contains(TEXT("Dummy")))          return C(0.95f, 0.40f, 0.15f); // 假人 = 橙红（目标色）
	if (ActorClassName.Contains(TEXT("ShowcasePodium"))) return C(0.16f, 0.42f, 0.92f); // 展台 = 蓝
	if (ActorClassName.Contains(TEXT("Bench")))          return C(0.58f, 0.28f, 0.90f); // 改装台 = 紫
	if (ActorClassName.Contains(TEXT("Console")))        return C(0.08f, 0.68f, 0.74f); // 控制台 = 青
	if (ActorClassName.Contains(TEXT("Switch")))         return C(0.08f, 0.68f, 0.74f);
	if (ActorClassName.Contains(TEXT("Board")))          return C(0.14f, 0.16f, 0.22f); // 靶板 = 深灰蓝（衬托弹孔）
	if (ActorClassName.Contains(TEXT("Rig")))            return C(0.85f, 0.72f, 0.15f); // 实验仪 = 黄
	if (ActorClassName.Contains(TEXT("Bot")))            return C(0.88f, 0.18f, 0.18f); // 陪练机器人 = 红
	if (ActorClassName.Contains(TEXT("Target")))         return C(0.90f, 0.28f, 0.28f); // 靶标 = 红
	if (ActorClassName.Contains(TEXT("Tester")))         return C(0.24f, 0.72f, 0.36f); // 打断测试 = 绿
	if (ActorClassName.Contains(TEXT("Deployable")))     return C(0.42f, 0.50f, 0.26f); // 部署物 = 橄榄
	if (ActorClassName.Contains(TEXT("Manager")))        return C(0.35f, 0.35f, 0.40f);

	// 兜底：稳定名称哈希 → 8 色调色板
	static const FLinearColor Palette[] = {
		C(0.55f, 0.60f, 0.66f), C(0.62f, 0.50f, 0.28f), C(0.32f, 0.55f, 0.62f),
		C(0.50f, 0.36f, 0.58f), C(0.36f, 0.58f, 0.40f), C(0.66f, 0.42f, 0.32f),
		C(0.30f, 0.42f, 0.62f), C(0.58f, 0.58f, 0.34f),
	};
	const uint32 Hash = FCrc::StrCrc32(*(ActorClassName + ActorName));
	return Palette[Hash % UE_ARRAY_COUNT(Palette)];
}

int32 FCCB_LevelVisualUtils::ColorWashWorld(UWorld* World)
{
	if (!World) return 0;
	int32 PaintedCount = 0;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor) continue;
		if (Actor->IsA<APawn>() && !Actor->GetClass()->GetName().Contains(TEXT("Dummy"))) continue;

		TInlineComponentArray<UStaticMeshComponent*> MeshComps;
		Actor->GetComponents(MeshComps);
		if (MeshComps.IsEmpty()) continue;

		bool bNeedsColor = false;
		for (UStaticMeshComponent* Comp : MeshComps)
		{
			if (Comp && Comp->GetStaticMesh() && IsDefaultMaterial(Comp->GetMaterial(0)))
			{
				bNeedsColor = true;
				break;
			}
		}
		if (!bNeedsColor) continue;

		const FLinearColor Color = GetCategoryColor(
			Actor->GetClass()->GetName(), Actor->GetName());
		for (UStaticMeshComponent* Comp : MeshComps)
		{
			if (Comp && Comp->GetStaticMesh() && IsDefaultMaterial(Comp->GetMaterial(0)))
			{
				ApplyMeshColor(Comp, Color);
				++PaintedCount;
			}
		}
	}
	return PaintedCount;
}
