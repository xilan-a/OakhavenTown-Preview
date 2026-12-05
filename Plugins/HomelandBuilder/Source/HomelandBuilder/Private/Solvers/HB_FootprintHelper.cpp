// Copyright Epic Games, Inc. All Rights Reserved.

#include "Solvers/HB_FootprintHelper.h"

#include "Components/BoxComponent.h"
#include "Data/HB_AssetDefinitions.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "HomelandBuilderLog.h"

namespace HB_FootprintHelper
{
namespace
{
	FVector ComputeScaledBoxFootprintSize(const UBoxComponent* Box)
	{
		if (!Box) return FVector::ZeroVector;
		const FVector Scale = Box->GetRelativeScale3D().GetAbs();
		const FVector SafeScale(
			Scale.X > KINDA_SMALL_NUMBER ? Scale.X : 1.0f,
			Scale.Y > KINDA_SMALL_NUMBER ? Scale.Y : 1.0f,
			Scale.Z > KINDA_SMALL_NUMBER ? Scale.Z : 1.0f);
		return (Box->GetUnscaledBoxExtent() * SafeScale * 2.f).GetAbs();
	}

	/** 检查蓝图 SimpleConstructionScript 与 CDO 上第一个 ComponentTag="Footprint" 的 UBoxComponent 尺寸。 */
	bool TryGetFootprintBoxExtentFromActorCDO(const UBuildingAssetDefinition* AssetDefinition, FVector& OutFootprintSize)
	{
		if (!AssetDefinition || AssetDefinition->RenderMode != EHB_RenderMode::Actor || AssetDefinition->ActorClass.IsNull()) return false;

		UClass* ActorClass = AssetDefinition->ActorClass.Get();
		if (!ActorClass) ActorClass = AssetDefinition->ActorClass.LoadSynchronous();
		if (!ActorClass) return false;

		const FName FootprintTag(TEXT("Footprint"));

		// 1) 优先检查蓝图继承链上的 SimpleConstructionScript 节点（UE 中 BP 添加的组件不在 CDO->GetComponents() 内）
		UBlueprintGeneratedClass* LeafBPGC = Cast<UBlueprintGeneratedClass>(ActorClass);
		for (UClass* CurClass = ActorClass; CurClass; CurClass = CurClass->GetSuperClass())
		{
			const UBlueprintGeneratedClass* BPGC = Cast<UBlueprintGeneratedClass>(CurClass);
			if (!BPGC || !BPGC->SimpleConstructionScript) continue;

			const TArray<USCS_Node*>& Nodes = BPGC->SimpleConstructionScript->GetAllNodes();
			for (const USCS_Node* Node : Nodes)
			{
				if (!Node) continue;
				const UActorComponent* CompTemplate = LeafBPGC ? Node->GetActualComponentTemplate(LeafBPGC) : Node->ComponentTemplate.Get();
				if (!CompTemplate) CompTemplate = Node->ComponentTemplate.Get();
				if (const UBoxComponent* BoxTemplate = Cast<UBoxComponent>(CompTemplate))
				{
					if (BoxTemplate->ComponentTags.Contains(FootprintTag))
					{
						OutFootprintSize = ComputeScaledBoxFootprintSize(BoxTemplate);
						if (!OutFootprintSize.IsNearlyZero()) return true;
					}
				}
			}
		}

		// 2) 检查原生 C++ CDO 上通过 CreateDefaultSubobject 创建的 BoxComponent
		const AActor* CDO = Cast<AActor>(ActorClass->GetDefaultObject());
		if (!CDO) return false;

		TArray<UBoxComponent*> BoxComponents;
		CDO->GetComponents<UBoxComponent>(BoxComponents);
		for (const UBoxComponent* Box : BoxComponents)
		{
			if (Box && Box->ComponentTags.Contains(FootprintTag))
			{
				OutFootprintSize = ComputeScaledBoxFootprintSize(Box);
				if (!OutFootprintSize.IsNearlyZero()) return true;
			}
		}
		return false;
	}
} // namespace

FVector ResolveFootprintSize(const UBuildingAssetDefinition* AssetDefinition)
{
	if (!AssetDefinition) return FVector(100.f, 100.f, 100.f);

	if (!AssetDefinition->CachedFootprintSize.IsNearlyZero())
	{
		return AssetDefinition->CachedFootprintSize;
	}

	// 1) Actor BP/CDO 上 ComponentTag="Footprint" 的 BoxComponent（最优先，可视化编辑）
	FVector BoxFootprint = FVector::ZeroVector;
	if (TryGetFootprintBoxExtentFromActorCDO(AssetDefinition, BoxFootprint) && !BoxFootprint.IsNearlyZero())
	{
		AssetDefinition->CachedFootprintSize = BoxFootprint.GetAbs();
		return AssetDefinition->CachedFootprintSize;
	}

	// 2) DataAsset.FootprintSize（fallback）
	if (!AssetDefinition->FootprintSize.IsNearlyZero())
	{
		AssetDefinition->CachedFootprintSize = AssetDefinition->FootprintSize.GetAbs();
		return AssetDefinition->CachedFootprintSize;
	}

	// 3) PreviewMesh bounds（未在内存时按需加载，避免 DS/未加载资产退化并污染缓存）
	UStaticMesh* PreviewMesh = AssetDefinition->PreviewMesh.Get();
	if (!PreviewMesh && !AssetDefinition->PreviewMesh.IsNull())
	{
		PreviewMesh = AssetDefinition->PreviewMesh.LoadSynchronous();
	}
	if (PreviewMesh)
	{
		const FVector MeshSize = (PreviewMesh->GetBounds().BoxExtent * 2.f).GetAbs();
		if (!MeshSize.IsNearlyZero())
		{
			AssetDefinition->CachedFootprintSize = MeshSize;
			return AssetDefinition->CachedFootprintSize;
		}
	}

	UE_LOG(LogHomelandBuilder, Warning,
		TEXT("HB_FootprintHelper::ResolveFootprintSize: asset %s has no Footprint BoxComponent / FootprintSize / PreviewMesh; falling back to 100^3."),
		*GetNameSafe(AssetDefinition));
	// 严禁把兜底 (100,100,100) 写入 CachedFootprintSize，避免资产尚未加载时永久污染缓存
	return FVector(100.f, 100.f, 100.f);
}

} // namespace HB_FootprintHelper
