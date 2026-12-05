// Copyright Epic Games, Inc. All Rights Reserved.

#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Data/HB_AssetDefinitions.h"
#include "Types/HB_Tags.h"
#include "Engine/AssetManager.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Settings/HBF_FarmingSettings.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "HomelandBuilderLog.h"
#include "Ports/IHB_InventoryAdapter.h"
#include "Ports/IHB_SoilComponent.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Subsystems/HB_LayoutPresentationSubsystem.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Actors/HBF_SoilActor.h"
#include "Containers/StringConv.h"
#include "EngineUtils.h"


namespace
{
UBuildingAssetDefinition* LoadBuildingDefinition(const UObject* WorldContext, const FPrimaryAssetId& AssetId)
{
	if (!AssetId.IsValid()) return nullptr;
	if (UHB_BuildAssetRegistry* Registry = UHB_BuildAssetRegistry::Get(WorldContext))
	{
		if (UBuildingAssetDefinition* Cached = const_cast<UBuildingAssetDefinition*>(Registry->FindAssetDefinition(AssetId))) return Cached;
	}
	const FSoftObjectPath AssetPath = UAssetManager::Get().GetPrimaryAssetPath(AssetId);
	if (!AssetPath.IsValid()) return nullptr;
	return Cast<UBuildingAssetDefinition>(AssetPath.TryLoad());
}

const IHB_SoilTarget* FindSoilTargetOnDefinition(const UBuildingAssetDefinition* Definition)
{
	if (!Definition || Definition->RenderMode != EHB_RenderMode::Actor || Definition->ActorClass.IsNull()) return nullptr;
	UClass* ActorClass = Definition->ActorClass.LoadSynchronous();
	const AActor* CDO = ActorClass ? Cast<AActor>(ActorClass->GetDefaultObject()) : nullptr;
	if (!CDO) return nullptr;
	if (const IHB_SoilTarget* Target = Cast<IHB_SoilTarget>(CDO)) return Target;
	if (UActorComponent* Comp = CDO->FindComponentByInterface(UHB_SoilTarget::StaticClass()))
	{
		return Cast<IHB_SoilTarget>(Comp);
	}
	// 蓝图 SimpleConstructionScript 挂载的土壤交互组件不在 CDO->GetComponents() 中，需要遍历 SCS 节点模板
	UBlueprintGeneratedClass* LeafBPGC = Cast<UBlueprintGeneratedClass>(ActorClass);
	for (UBlueprintGeneratedClass* BPGC = LeafBPGC; BPGC; BPGC = Cast<UBlueprintGeneratedClass>(BPGC->GetSuperClass()))
	{
		USimpleConstructionScript* SCS = BPGC->SimpleConstructionScript;
		if (!SCS) continue;
		for (USCS_Node* Node : SCS->GetAllNodes())
		{
			if (!Node) continue;
			UActorComponent* CompTemplate = LeafBPGC ? Node->GetActualComponentTemplate(LeafBPGC) : Node->ComponentTemplate.Get();
			if (!CompTemplate) CompTemplate = Node->ComponentTemplate.Get();
			if (const IHB_SoilTarget* Target = Cast<IHB_SoilTarget>(CompTemplate))
			{
				return Target;
			}
		}
	}
	return nullptr;
}

/**
 * 在 PlantAssetDefinition 上找第一个 RequireSnap rule，作为 server placement 时反查 Provider 的依据。
 * 返回 RequireSnap rule 实例（已知 RequiredSocketCategoryTag/AttachDirection/SearchDistance）。
 */
const UHB_Rule_RequireSnap* FindRequireSnapRule(const UBuildingAssetDefinition* Definition)
{
	if (!Definition)
	{
		return nullptr;
	}
	for (UBuildPlacementRuleBase* Rule : Definition->PlacementRules)
	{
		if (const UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
		{
			return RequireSnap;
		}
	}
	return nullptr;
}
} // namespace

UHBF_FarmingSubsystem::UHBF_FarmingSubsystem() {}

void UHBF_FarmingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency(UHB_BuildAuthorityService::StaticClass());
	Collection.InitializeDependency(UHB_SnapRegistry::StaticClass());

	Super::Initialize(Collection);

	if (FarmWorldSeed == 1337)
	{
		FarmWorldSeed = static_cast<int64>(FPlatformTime::Cycles64());
		if (FarmWorldSeed == 0) FarmWorldSeed = 1337;
	}

	// ---- 从 Project Settings (HBF_FarmingSettings) 自动加载 FarmingRegistry ----
	const UHBF_FarmingSettings* Settings = GetDefault<UHBF_FarmingSettings>();
	if (Settings && Settings->FarmingRegistries.Num() > 0)
	{
		TArray<UHBF_FarmingRegistry*> LoadedRegistries;
		for (const TSoftObjectPtr<UHBF_FarmingRegistry>& SoftRef : Settings->FarmingRegistries)
		{
			if (SoftRef.IsNull())
			{
				continue;
			}
			UHBF_FarmingRegistry* Registry = SoftRef.LoadSynchronous();
			if (Registry)
			{
				LoadedRegistries.Add(Registry);
			}
			else
			{
				UE_LOG(LogHomelandBuilder, Warning,
					TEXT("HBF_FarmingSettings: failed to load FarmingRegistry '%s'."),
					*SoftRef.ToString());
			}
		}

		if (LoadedRegistries.Num() == 1)
		{
			SetFarmingRegistry(LoadedRegistries[0]);
		}
		else if (LoadedRegistries.Num() > 1)
		{
			// 多份注册表时合并成一份聚合表（Plants、FertilizerEffects、WildSpawnRules）。
			UHBF_FarmingRegistry* AggregateRegistry = NewObject<UHBF_FarmingRegistry>(this);
			for (UHBF_FarmingRegistry* Reg : LoadedRegistries)
			{
				for (const TObjectPtr<UHBF_PlantAssetDefinition>& Plant : Reg->Plants)
				{
					if (Plant)
					{
						AggregateRegistry->Plants.AddUnique(Plant);
					}
				}

				for (const TPair<FGameplayTag, FHBF_FertilizerEffect>& Pair : Reg->FertilizerEffects)
				{
					if (!Pair.Key.IsValid())
					{
						continue;
					}
					if (AggregateRegistry->FertilizerEffects.Contains(Pair.Key))
					{
						UE_LOG(LogHomelandBuilder, Warning,
							TEXT("HBF_FarmingSettings: duplicate fertilizer tag '%s' across registries; later entry wins."),
							*Pair.Key.ToString());
					}
					AggregateRegistry->FertilizerEffects.Add(Pair.Key, Pair.Value);
				}

				AggregateRegistry->WildSpawnRules.Append(Reg->WildSpawnRules);
			}
			SetFarmingRegistry(AggregateRegistry);
		}

		if (ActiveRegistry)
		{
			UE_LOG(LogHomelandBuilder, Log,
				TEXT("HBF_FarmingSubsystem: auto-registered %d plant(s) / %d fertilizer(s) / %d wild rule(s) from %d FarmingRegistry(s)."),
				PlantDefinitionsByAssetId.Num(),
				ActiveRegistry->FertilizerEffects.Num(),
				ActiveRegistry->WildSpawnRules.Num(),
				LoadedRegistries.Num());

			// 打印所有种子 Tag → PlantDef 映射，方便排查「为什么拿着种子不能种」
			UE_LOG(LogHomelandBuilder, Log, TEXT("[HBF] === Seed Tag Index (%d entries) ==="), PlantDefinitionsBySeedTag.Num());
			for (const TPair<FGameplayTag, TObjectPtr<UHBF_PlantAssetDefinition>>& Pair : PlantDefinitionsBySeedTag)
			{
				UE_LOG(LogHomelandBuilder, Log, TEXT("[HBF]   '%s' → '%s'"),
					*Pair.Key.ToString(), Pair.Value ? *Pair.Value->GetName() : TEXT("nullptr"));
			}
			UE_LOG(LogHomelandBuilder, Log, TEXT("[HBF] === End Seed Tag Index ==="));
		}
	}

	BindAuthorityService();
}

void UHBF_FarmingSubsystem::Deinitialize()
{
	UnbindAuthorityService();
	ActiveRegistry = nullptr;
	PlantInstances.Reset();
	SoilStates.Reset();
	PlantsByParcel.Reset();
	SoilsByParcel.Reset();
	PlantDefinitionsByAssetId.Reset();
	PlantDefinitionsBySeedTag.Reset();
	WildPreferredSoils.Reset();
	CachedSoilActors.Reset();
	LastProcessedTimeVersion = FHBF_TimeVersion();
	bHasProcessedAnyTimeVersion = false;
	CachedCurrentSeason = EHBF_Season::Spring;
	HarvestRemovalGuard.Invalidate();
	bIsSyncingSoilVisuals = false;

	Super::Deinitialize();
}

void UHBF_FarmingSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!AuthorityPlacementCommittedHandle.IsValid() || !AuthorityRemovalCommittedHandle.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Log,
			TEXT("[HBF] OnWorldBeginPlay: re-attempting BindAuthorityService."));
		BindAuthorityService();
	}
}

bool UHBF_FarmingSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game
		|| WorldType == EWorldType::PIE
		|| WorldType == EWorldType::GamePreview;
}

void UHBF_FarmingSubsystem::SetFarmingRegistry(UHBF_FarmingRegistry* InRegistry)
{
	ActiveRegistry = InRegistry;

	// 重建两张索引：
	//   PlantDefinitionsByAssetId —— AdvanceDay 按 AssetId 反查配置（含没有种子的果实/野生作物）
	//   PlantDefinitionsBySeedTag —— 种植交互按手持种子 Tag 反查作物
	//
	// 种子 Tag 一律从作物资产自己的 SeedItemTag 读取，策划不需要在注册表里手填第二遍
	// （手填两遍必然会出现「对不上」的情况，而且症状是「种下去长出别的作物」，很难查）。
	PlantDefinitionsByAssetId.Reset();
	PlantDefinitionsBySeedTag.Reset();
	if (!ActiveRegistry) return;

	TArray<UHBF_PlantAssetDefinition*> AllPlants;
	ActiveRegistry->CollectAllPlantDefinitions(AllPlants);
	for (UHBF_PlantAssetDefinition* PlantDef : AllPlants)
	{
		IndexPlantDefinition(PlantDef);
	}
}

void UHBF_FarmingSubsystem::RegisterPlantDefinition(UHBF_PlantAssetDefinition* PlantDef)
{
	IndexPlantDefinition(PlantDef);
}

void UHBF_FarmingSubsystem::IndexPlantDefinition(UHBF_PlantAssetDefinition* PlantDef)
{
	if (!PlantDef) return;
	const FPrimaryAssetId AssetId = PlantDef->GetPrimaryAssetId();
	if (!AssetId.IsValid()) return;
	if (PlantDefinitionsByAssetId.Contains(AssetId)) return; // 已登记（也顺便防止 Spread 果实互相引用导致的无限递归）
	PlantDefinitionsByAssetId.Add(AssetId, PlantDef);

	// 种子 Tag 直接取自资产，不依赖注册表里手填的 Key。
	if (PlantDef->SeedItemTag.IsValid())
	{
		if (const TObjectPtr<UHBF_PlantAssetDefinition>* Existing = PlantDefinitionsBySeedTag.Find(PlantDef->SeedItemTag))
		{
			if (*Existing != PlantDef)
			{
				UE_LOG(LogHomelandBuilder, Warning,
					TEXT("[HBF] Seed tag '%s' is claimed by both '%s' and '%s'; keeping the first one. "
						 "Fix this in the FarmingRegistry — one seed must map to exactly one crop."),
					*PlantDef->SeedItemTag.ToString(),
					*GetNameSafe(Existing->Get()),
					*PlantDef->GetName());
			}
		}
		else
		{
			PlantDefinitionsBySeedTag.Add(PlantDef->SeedItemTag, PlantDef);
		}
	}

	// 蔓延作物的果实定义跟着梗一起登记。
	if (PlantDef->CropCategory == EHBF_CropCategory::Spreading && !PlantDef->SpreadFruitDefinition.IsNull())
	{
		IndexPlantDefinition(PlantDef->SpreadFruitDefinition.LoadSynchronous());
	}
}

UHBF_PlantAssetDefinition* UHBF_FarmingSubsystem::GetPlantDefinitionBySeedTag(FGameplayTag SeedTag) const
{
	if (!SeedTag.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("[HBF] GetPlantDefBySeedTag: SeedTag is invalid/empty"));
		return nullptr;
	}
	if (const TObjectPtr<UHBF_PlantAssetDefinition>* Found = PlantDefinitionsBySeedTag.Find(SeedTag))
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("[HBF] GetPlantDefBySeedTag: EXACT match for '%s' → '%s'"),
			*SeedTag.ToString(), *Found->Get()->GetName());
		return Found->Get();
	}

	// 兜底：仅允许更具体的子级种子 Tag 匹配已注册父级 Tag（禁止宽泛父级 Tag 反向匹配任意作物）
	for (const TPair<FGameplayTag, TObjectPtr<UHBF_PlantAssetDefinition>>& Pair : PlantDefinitionsBySeedTag)
	{
		if (Pair.Key.IsValid() && Pair.Value && SeedTag.MatchesTag(Pair.Key))
		{
			UE_LOG(LogHomelandBuilder, Verbose, TEXT("[HBF] GetPlantDefBySeedTag: HIERARCHY match '%s' -> registered '%s' -> '%s'"),
				*SeedTag.ToString(), *Pair.Key.ToString(), *Pair.Value->GetName());
			return Pair.Value.Get();
		}
	}

	// 全部未命中 → 打印所有已注册的种子 Tag 以便排查
	UE_LOG(LogHomelandBuilder, Verbose, TEXT("[HBF] GetPlantDefBySeedTag: NO match for '%s'. Registered seed tags (%d):"),
		*SeedTag.ToString(), PlantDefinitionsBySeedTag.Num());
	for (const TPair<FGameplayTag, TObjectPtr<UHBF_PlantAssetDefinition>>& Pair : PlantDefinitionsBySeedTag)
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("[HBF]   - '%s' → '%s'"),
			*Pair.Key.ToString(), Pair.Value ? *Pair.Value->GetName() : TEXT("nullptr"));
	}

	return nullptr;
}

UHBF_PlantAssetDefinition* UHBF_FarmingSubsystem::GetPlantDefinitionByAssetId(const FPrimaryAssetId& AssetId) const
{
	if (!AssetId.IsValid()) return nullptr;
	if (const TObjectPtr<UHBF_PlantAssetDefinition>* Found = PlantDefinitionsByAssetId.Find(AssetId))
	{
		return Found->Get();
	}
	if (ActiveRegistry)
	{
		return ActiveRegistry->FindPlantDefinitionByAssetId(AssetId);
	}
	return nullptr;
}

UHBF_PlantAssetDefinition* UHBF_FarmingSubsystem::FindPlantDefinitionByClass(TSubclassOf<AActor> CropClass) const
{
	if (!CropClass) return nullptr;
	for (const auto& Pair : PlantDefinitionsByAssetId)
	{
		if (UHBF_PlantAssetDefinition* PlantDef = Pair.Value)
		{
			if (PlantDef->ActorClass.Get() == CropClass || PlantDef->ActorClass.ToSoftObjectPath() == FSoftObjectPath(CropClass))
			{
				return PlantDef;
			}
		}
	}
	if (ActiveRegistry)
	{
		TArray<UHBF_PlantAssetDefinition*> AllPlants;
		ActiveRegistry->CollectAllPlantDefinitions(AllPlants);
		for (UHBF_PlantAssetDefinition* PlantDef : AllPlants)
		{
			if (PlantDef && (PlantDef->ActorClass.Get() == CropClass || PlantDef->ActorClass.ToSoftObjectPath() == FSoftObjectPath(CropClass)))
			{
				return PlantDef;
			}
		}
	}
	return nullptr;
}

// ==================== Plant runtime state ====================

void UHBF_FarmingSubsystem::SetPlantData(const FPlacedObjectId& InObjectId, const FHBF_PlantInstanceData& InData)
{
	if (!InObjectId.IsValid()) return;

	if (const FHBF_PlantInstanceData* Existing = PlantInstances.Find(InObjectId.Value))
	{
		if (Existing->OwningParcel.IsValid() && Existing->OwningParcel != InData.OwningParcel)
		{
			if (FHBF_ObjectIdList* OldList = PlantsByParcel.Find(Existing->OwningParcel.Value))
			{
				OldList->ObjectIds.RemoveAll([&InObjectId](const FPlacedObjectId& Id) { return Id.Value == InObjectId.Value; });
			}
		}
	}

	PlantInstances.Add(InObjectId.Value, InData);

	if (InData.OwningParcel.IsValid())
	{
		FHBF_ObjectIdList& List = PlantsByParcel.FindOrAdd(InData.OwningParcel.Value);
		if (!List.ObjectIds.ContainsByPredicate([&InObjectId](const FPlacedObjectId& Id) { return Id.Value == InObjectId.Value; }))
		{
			List.ObjectIds.Add(InObjectId);
		}
	}
}

bool UHBF_FarmingSubsystem::GetPlantData(const FPlacedObjectId& InObjectId, FHBF_PlantInstanceData& OutData) const
{
	if (!InObjectId.IsValid()) return false;
	if (const FHBF_PlantInstanceData* Found = PlantInstances.Find(InObjectId.Value))
	{
		OutData = *Found;
		return true;
	}
	return false;
}

bool UHBF_FarmingSubsystem::RemovePlantData(const FPlacedObjectId& InObjectId)
{
	if (!InObjectId.IsValid()) return false;
	if (const FHBF_PlantInstanceData* Found = PlantInstances.Find(InObjectId.Value))
	{
		if (Found->OwningParcel.IsValid())
		{
			if (FHBF_ObjectIdList* List = PlantsByParcel.Find(Found->OwningParcel.Value))
			{
				List->ObjectIds.RemoveAll([&InObjectId](const FPlacedObjectId& Id) { return Id.Value == InObjectId.Value; });
			}
		}
	}
	return PlantInstances.Remove(InObjectId.Value) > 0;
}

EHBF_SoilInteractionAction UHBF_FarmingSubsystem::DetermineSoilInteraction(
	UWorld* World,
	const FGuid& SoilId,
	const FGameplayTag& HeldItemTag,
	APlayerController* PC,
	FPlacedObjectId& OutTargetPlantId,
	UHBF_PlantAssetDefinition*& OutPlantDef,
	FHB_SnapSocketHandle& OutFreeSocketHandle,
	FTransform& OutPlantingTransform,
	FGameplayTag& OutFertilizerTypeTag,
	int32& OutFertilizerDuration,
	FText& OutDisplayText,
	const FGameplayTag& OverrideWateringCanTag)
{
	OutTargetPlantId = FPlacedObjectId();
	OutPlantDef = nullptr;
	OutFreeSocketHandle = FHB_SnapSocketHandle();
	OutPlantingTransform = FTransform::Identity;
	OutFertilizerTypeTag = FGameplayTag::EmptyTag;
	OutFertilizerDuration = 0;
	OutDisplayText = FText::GetEmpty();

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(World);
	if (!ActiveConfig.Farming.bEnableFarmingSystem) return EHBF_SoilInteractionAction::None;

	if (!World || !SoilId.IsValid()) return EHBF_SoilInteractionAction::None;
	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!FarmSub) return EHBF_SoilInteractionAction::None;

	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();

	// 收集该 Soil 上的所有已附着作物
	TArray<FPlacedObjectId> AttachedPlants;
	if (SnapReg)
	{
		SnapReg->GetAttachmentsOfProvider(SoilId, AttachedPlants);
	}
	if (AttachedPlants.Num() == 0)
	{
		const FPlacedObjectId SinglePlant = FarmSub->FindPlantOnProvider(SoilId);
		if (SinglePlant.IsValid()) AttachedPlants.Add(SinglePlant);
	}

	// 1. 顺位一：拔除枯萎作物（枯死作物若不拔除将永久霸占插槽）
	for (const FPlacedObjectId& PlantId : AttachedPlants)
	{
		if (FarmSub->IsPlantDead(PlantId))
		{
			OutTargetPlantId = PlantId;
			OutDisplayText = NSLOCTEXT("HBF", "ClearDeadPlant", "拔除枯萎作物");
			return EHBF_SoilInteractionAction::ClearDead;
		}
	}

	// 2. 顺位二：收获成熟作物
	for (const FPlacedObjectId& PlantId : AttachedPlants)
	{
		if (FarmSub->IsPlantReadyToHarvest(PlantId))
		{
			OutTargetPlantId = PlantId;
			OutDisplayText = NSLOCTEXT("HBF", "Harvest", "收获");
			return EHBF_SoilInteractionAction::Harvest;
		}
	}

	// 3. 顺位三：播种（手持种子且该 Provider 存在空闲 Soil 插槽）
	bool bHeldItemIsSeed = false;
	if (HeldItemTag.IsValid())
	{
		UHBF_PlantAssetDefinition* PlantDef = FarmSub->GetPlantDefinitionBySeedTag(HeldItemTag);
		if (PlantDef)
		{
			bHeldItemIsSeed = true;
			bool bHasFreeSocket = false;
			if (SnapReg && SnapReg->IsProviderRegistered(SoilId))
			{
				bHasFreeSocket = SnapReg->FindCompatibleFreeSocketOnProvider(
					SoilId,
					EHB_AttachDirection::Down,
					HB_Tags::Surface::Soil,
					FPlacedObjectId(),
					OutFreeSocketHandle,
					OutPlantingTransform);
			}
			else
			{
				bHasFreeSocket = (AttachedPlants.Num() == 0);
			}

			if (bHasFreeSocket)
			{
				OutPlantDef = PlantDef;
				OutDisplayText = NSLOCTEXT("HBF", "Plant", "种植");
				return EHBF_SoilInteractionAction::Plant;
			}
		}
	}

	// 4. 顺位四：施肥（手持肥料物品；必须命中已注册肥料表，杜绝无适配器时任意未知 Tag 被误判为 3 天肥料）
	bool bHeldItemIsFertilizer = false;
	if (HeldItemTag.IsValid() && ActiveConfig.Farming.bEnableFertilizerSystem)
	{
		const UHBF_FarmingRegistry* FarmingReg = FarmSub->GetActiveRegistry();
		bool bIsFertilizer = false;
		if (TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(World))
		{
			bIsFertilizer = InvAdapter->ResolveFertilizerItem(PC, HeldItemTag, OutFertilizerTypeTag, OutFertilizerDuration);
		}
		else if (FarmingReg && FarmingReg->FindFertilizerEffect(HeldItemTag))
		{
			OutFertilizerTypeTag = HeldItemTag;
			OutFertilizerDuration = 3;
			bIsFertilizer = true;
		}

		if (bIsFertilizer && FarmingReg && FarmingReg->FindFertilizerEffect(OutFertilizerTypeTag))
		{
			bHeldItemIsFertilizer = true;
			// 避免对已施同种满期肥料的土壤重复施肥导致吞道具 (2.4(1))
			FHBF_SoilData SoilData;
			const bool bHasSoilData = FarmSub->GetSoilData(SoilId, SoilData);
			const bool bAlreadyAppliedSame = bHasSoilData
				&& SoilData.ActiveFertilizerTag.MatchesTagExact(OutFertilizerTypeTag)
				&& SoilData.FertilizerDaysRemaining >= OutFertilizerDuration;
			if (!bAlreadyAppliedSame)
			{
				OutDisplayText = NSLOCTEXT("HBF", "Fertilize", "施肥");
				return EHBF_SoilInteractionAction::Fertilize;
			}
		}
	}

	// 5. 顺位五：浇水润土（工具允许且本日尚未浇水；未显式限定水壶 Tag 时亦禁止把种子/肥料当水浇）
	FHBF_SoilData SoilData;
	const bool bHasSoilData = FarmSub->GetSoilData(SoilId, SoilData);

	const UHBF_FarmingSettings* FarmingSettings = GetDefault<UHBF_FarmingSettings>();
	const FGameplayTag EffectiveWateringCanTag = OverrideWateringCanTag.IsValid()
		? OverrideWateringCanTag
		: (SoilData.WateringCanTag.IsValid() ? SoilData.WateringCanTag : (FarmingSettings ? FarmingSettings->WateringCanTag : FGameplayTag::EmptyTag));

	const bool bToolAllowed = EffectiveWateringCanTag.IsValid()
		? HeldItemTag.MatchesTag(EffectiveWateringCanTag)
		: (!bHeldItemIsSeed && !bHeldItemIsFertilizer);
	if (bToolAllowed)
	{
		if (bHasSoilData && !SoilData.bIsWatered)
		{
			OutDisplayText = NSLOCTEXT("HBF", "Water", "浇水");
			return EHBF_SoilInteractionAction::Water;
		}
	}

	return EHBF_SoilInteractionAction::None;
}

bool UHBF_FarmingSubsystem::TryHarvestPlant(const FPlacedObjectId& InObjectId, APlayerController* Instigator, APawn* InventoryFallbackPawn)
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.Farming.bEnableFarmingSystem) return false;
	if (!InObjectId.IsValid() || !Instigator) return false;

	FHBF_PlantInstanceData PlantData;
	if (!GetPlantData(InObjectId, PlantData) || PlantData.bIsDead || !PlantData.OwningParcel.IsValid()) return false;

	UHBF_PlantAssetDefinition* PlantDef = GetPlantDefinitionByAssetId(PlantData.AssetId);
	if (!PlantDef) return false;
	if (!IsPlantReadyToHarvest(InObjectId)) return false;

	APlayerController* PC = Instigator;
	if (!PC && InventoryFallbackPawn) PC = Cast<APlayerController>(InventoryFallbackPawn->GetController());
	TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this);
	if (!InvAdapter.IsValid() || !PC) return false;

	// 独立校验耕作地皮操作权限（与建造拆除开关 bEnableDemolish 解耦）
	UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this);
	if (!Authority || !Authority->CanPlayerModifyParcel(PlantData.OwningParcel, PC)) return false;

	// ---- 计算掉落物品（含肥料增产与全局倍率） ----
	const FHBF_FertilizerEffect* Fertilizer =
		(ActiveConfig.Farming.bEnableFertilizerSystem && PlantDef->bCanBeFertilized)
			? ResolveFertilizerEffect(PlantData.OwningProviderId)
			: nullptr;
	const float GlobalYieldScale = FMath::Max(0.0f, ActiveConfig.Farming.GlobalHarvestYieldScale);
	const float YieldMultiplier = (Fertilizer ? FMath::Max(0.f, Fertilizer->YieldMultiplier) : 1.f) * GlobalYieldScale;
	const float BonusDropChance = Fertilizer ? Fertilizer->BonusDropChance : 0.f;

	const int64 WorldSeed = FarmWorldSeed;
	const TArray<FHBF_HarvestDropResult> Drops = (GlobalYieldScale > 0.0f)
		? CalculateDeterministicYield(
			WorldSeed,
			InObjectId,
			LastProcessedTimeVersion.DayIndex,
			PlantData.HarvestCount,
			PlantDef,
			YieldMultiplier,
			BonusDropChance)
		: TArray<FHBF_HarvestDropResult>();

	TMap<FGameplayTag, int32> PendingYields;
	for (const FHBF_HarvestDropResult& Drop : Drops)
	{
		if (Drop.ItemTag.IsValid() && Drop.Quantity > 0)
		{
			PendingYields.FindOrAdd(Drop.ItemTag) += Drop.Quantity;
		}
	}

	if (PendingYields.Num() > 0 && !InvAdapter->CanAddItems(PC, PendingYields)) return false;

	// ---- 按作物类型决定收获后行为 ----
	switch (PlantDef->CropCategory)
	{
	case EHBF_CropCategory::Basic:
	case EHBF_CropCategory::Spreading: // 蔓延果实本身配成 Basic；梗走不到这里（IsPlantReadyToHarvest 已挡掉）
	{
		// 先以 bSystemDriven=true 移除作物（与 bEnableDemolish 解耦且不退还地皮预算），移除成功后再发放收获物
		FPlacedObjectRecord RemovedRecord;
		HarvestRemovalGuard = InObjectId.Value; // 收获引起的移除：不要退种子（见成员注释）
		const FBuildResult RemoveResult = Authority->TryRemovePlacedObject(
			PlantData.OwningParcel, InObjectId, Instigator,
			/*bRefundToBackpack*/ false, &RemovedRecord, /*OutServerRevision*/ nullptr,
			/*bSystemDriven*/ true);
		HarvestRemovalGuard.Invalidate();
		if (!RemoveResult.bSuccess) return false;

		if (PendingYields.Num() > 0 && !InvAdapter->AddItems(PC, PendingYields))
		{
			UE_LOG(LogHomelandBuilder, Error,
				TEXT("[HBF] TryHarvestPlant: AddItems failed after CanAddItems succeeded and plant %s was removed."),
				*InObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces));
			return false;
		}
		break;
	}
	case EHBF_CropCategory::Regrowable:
	case EHBF_CropCategory::Wild:
	{
		if (PendingYields.Num() > 0 && !InvAdapter->AddItems(PC, PendingYields)) return false;

		// 收获后回退到再生阶段，不删除植物。
		// DaysGrown 回退只影响外观阶段；再生是否完成由 DaysSinceLastHarvest 这一个时钟决定
		// （见 IsPlantReadyToHarvest），避免「先长回成熟、再等再生天数」的双重计时。
		PlantData.HarvestCount++;
		PlantData.DaysSinceLastHarvest = 0;
		PlantData.bIsReadyToHarvest = false;
		const int32 RegrowStageClamped = FMath::Clamp(PlantDef->RegrowStage, 0, FMath::Max(0, PlantDef->NumGrowthStages - 1));
		PlantData.DaysGrown = RegrowStageClamped * FMath::Max(1, PlantDef->GrowthDaysPerStage);
		SetPlantData(InObjectId, PlantData);

		// 更新外观到再生阶段并清除 ReadyToHarvest (P0-4)
		if (PlantData.OwningObjectId.IsValid() && PlantData.OwningParcel.IsValid())
		{
			if (UHB_BuildReplicationComponent* RepComp = ResolveReplicationComponentForParcel(PlantData.OwningParcel))
			{
				if (RepComp->GetOwner() && RepComp->GetOwner()->HasAuthority())
				{
					const int32 PackedBits = HBF_CropVariantFlags::Pack(RegrowStageClamped, false, false, CachedCurrentSeason);
					RepComp->ServerUpdateVariant(PlantData.OwningObjectId, PackedBits);
				}
			}
		}
		break;
	}
	case EHBF_CropCategory::FruitTree:
	{
		if (PendingYields.Num() > 0 && !InvAdapter->AddItems(PC, PendingYields)) return false;

		// 果树收获：不删除，不回退阶段，只重置产果计时器并同步清除 ReadyToHarvest (P0-4)
		PlantData.HarvestCount++;
		PlantData.DaysSinceLastHarvest = 0;
		PlantData.bIsReadyToHarvest = false;
		SetPlantData(InObjectId, PlantData);

		if (PlantData.OwningObjectId.IsValid() && PlantData.OwningParcel.IsValid())
		{
			if (UHB_BuildReplicationComponent* RepComp = ResolveReplicationComponentForParcel(PlantData.OwningParcel))
			{
				if (RepComp->GetOwner() && RepComp->GetOwner()->HasAuthority())
				{
					const int32 GrowthDays = FMath::Max(1, PlantDef->GrowthDaysPerStage);
					const int32 NumStages = FMath::Max(1, PlantDef->NumGrowthStages);
					const int32 Stage = FMath::Clamp(PlantData.DaysGrown / GrowthDays, 0, NumStages - 1);
					const int32 PackedBits = HBF_CropVariantFlags::Pack(Stage, false, false, CachedCurrentSeason);
					RepComp->ServerUpdateVariant(PlantData.OwningObjectId, PackedBits);
				}
			}
		}
		break;
	}
	}

	OnPlantHarvestedNative.Broadcast(PC, InObjectId, PlantDef, PendingYields);
	if (HasAuthority())
	{
		OnFarmingActionExecutedNative.Broadcast(
			PC,
			EHBF_SoilInteractionAction::Harvest,
			PlantData.OwningProviderId,
			InObjectId,
			PlantDef->SeedItemTag);
	}
	return true;
}

bool UHBF_FarmingSubsystem::IsPlantDead(const FPlacedObjectId& InObjectId) const
{
	FHBF_PlantInstanceData PlantData;
	return GetPlantData(InObjectId, PlantData) && PlantData.bIsDead;
}

bool UHBF_FarmingSubsystem::TryClearDeadPlant(const FPlacedObjectId& InObjectId, APlayerController* Instigator)
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).Farming.bEnableFarmingSystem) return false;
	FHBF_PlantInstanceData PlantData;
	if (!GetPlantData(InObjectId, PlantData) || !PlantData.bIsDead || !PlantData.OwningParcel.IsValid()) return false;

	UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this);
	if (!Authority) return false;

	// bSystemDriven：枯死清理不是玩家的建造行为，不应退还地皮预算；同时允许没有 Instigator
	// 的纯系统清理（例如未来的「换季统一清场」）。
	const FBuildResult RemoveResult = Authority->TryRemovePlacedObject(
		PlantData.OwningParcel, InObjectId, Instigator,
		/*bRefundToBackpack*/ false, /*OutRemovedRecord*/ nullptr, /*OutServerRevision*/ nullptr,
		/*bSystemDriven*/ true);
	if (RemoveResult.bSuccess && HasAuthority())
	{
		const UHBF_PlantAssetDefinition* PlantDef = GetPlantDefinitionByAssetId(PlantData.AssetId);
		const FGameplayTag SeedTag = PlantDef ? PlantDef->SeedItemTag : FGameplayTag::EmptyTag;
		OnFarmingActionExecutedNative.Broadcast(
			Instigator,
			EHBF_SoilInteractionAction::ClearDead,
			PlantData.OwningProviderId,
			InObjectId,
			SeedTag);
	}
	return RemoveResult.bSuccess;
}

const FHBF_FertilizerEffect* UHBF_FarmingSubsystem::ResolveFertilizerEffect(const FGuid& ProviderId) const
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).Farming.bEnableFertilizerSystem) return nullptr;
	if (!ActiveRegistry || !ProviderId.IsValid()) return nullptr;
	const FHBF_SoilData* Soil = SoilStates.Find(ProviderId);
	if (!Soil || Soil->FertilizerDaysRemaining <= 0 || !Soil->ActiveFertilizerTag.IsValid()) return nullptr;
	return ActiveRegistry->FindFertilizerEffect(Soil->ActiveFertilizerTag);
}

void UHBF_FarmingSubsystem::OverwritePlantTable(const TMap<FGuid, FHBF_PlantInstanceData>& InTable)
{
	PlantInstances = InTable;
	PlantsByParcel.Reset();
	for (const TPair<FGuid, FHBF_PlantInstanceData>& Pair : PlantInstances)
	{
		if (Pair.Value.OwningParcel.IsValid())
		{
			FHBF_ObjectIdList& List = PlantsByParcel.FindOrAdd(Pair.Value.OwningParcel.Value);
			const FPlacedObjectId PlantObjectId = Pair.Value.OwningObjectId.IsValid() ? Pair.Value.OwningObjectId : FPlacedObjectId(Pair.Key);
			if (!List.ObjectIds.ContainsByPredicate([&PlantObjectId](const FPlacedObjectId& Id) { return Id.Value == PlantObjectId.Value; }))
			{
				List.ObjectIds.Add(PlantObjectId);
			}
		}
	}
}

// ==================== Soil runtime state ====================

namespace
{
	FString DescribeSeasonNameCN(EHBF_Season Season)
	{
		switch (Season)
		{
		case EHBF_Season::Spring: return TEXT("春季");
		case EHBF_Season::Summer: return TEXT("夏季");
		case EHBF_Season::Autumn: return TEXT("秋季");
		case EHBF_Season::Winter: return TEXT("冬季");
		default: return TEXT("未知");
		}
	}

	FString DescribeFertilizerTagCN(const FGameplayTag& FertilizerTag)
	{
		if (!FertilizerTag.IsValid()) return TEXT("无");
		const FString Str = FertilizerTag.ToString();
		if (Str.Contains(TEXT("Speed"))) return TEXT("速效肥 (+1生长天/日)");
		if (Str.Contains(TEXT("Yield"))) return TEXT("增产肥 (产量×2.0)");
		if (Str.Contains(TEXT("Quality"))) return TEXT("品质肥 (产量×1.5/+25%掉落)");
		if (Str.Contains(TEXT("Luck"))) return TEXT("幸运肥 (+50%掉落率)");
		if (Str.Contains(TEXT("WaterRetention"))) return TEXT("保水肥 (跨日保持湿润)");
		return Str;
	}

	FString DescribeCropCategoryCN(EHBF_CropCategory Category)
	{
		switch (Category)
		{
		case EHBF_CropCategory::Basic:      return TEXT("基础作物");
		case EHBF_CropCategory::Regrowable: return TEXT("再生作物");
		case EHBF_CropCategory::FruitTree:  return TEXT("果树");
		case EHBF_CropCategory::Wild:       return TEXT("野生作物");
		case EHBF_CropCategory::Spreading:  return TEXT("蔓延作物");
		default:                            return TEXT("普通作物");
		}
	}
}

void UHBF_FarmingSubsystem::SetSoilData(const FGuid& InSoilId, const FHBF_SoilData& InData)
{
	if (!InSoilId.IsValid()) return;

	bool bShouldSyncVisuals = false;
	if (const FHBF_SoilData* Existing = SoilStates.Find(InSoilId))
	{
		if (Existing->OwningParcel.IsValid() && Existing->OwningParcel != InData.OwningParcel)
		{
			if (FHBF_ObjectIdList* OldList = SoilsByParcel.Find(Existing->OwningParcel.Value))
			{
				const FPlacedObjectId OldSoilObjId = Existing->OwningObjectId.IsValid() ? Existing->OwningObjectId : FPlacedObjectId(InSoilId);
				OldList->ObjectIds.RemoveAll([&OldSoilObjId](const FPlacedObjectId& Id) { return Id.Value == OldSoilObjId.Value; });
			}
		}

		if (!bIsSyncingSoilVisuals && HasAuthority())
		{
			bShouldSyncVisuals =
				Existing->bIsWatered != InData.bIsWatered ||
				Existing->ActiveFertilizerTag != InData.ActiveFertilizerTag ||
				Existing->FertilizerDaysRemaining != InData.FertilizerDaysRemaining;
		}
	}
	else if (!bIsSyncingSoilVisuals && HasAuthority() && (InData.bIsWatered || InData.ActiveFertilizerTag.IsValid()))
	{
		bShouldSyncVisuals = true;
	}

	SoilStates.Add(InSoilId, InData);

	if (InData.OwningParcel.IsValid())
	{
		FHBF_ObjectIdList& List = SoilsByParcel.FindOrAdd(InData.OwningParcel.Value);
		const FPlacedObjectId SoilObjectId = InData.OwningObjectId.IsValid() ? InData.OwningObjectId : FPlacedObjectId(InSoilId);
		if (!List.ObjectIds.ContainsByPredicate([&SoilObjectId](const FPlacedObjectId& Id) { return Id.Value == SoilObjectId.Value; }))
		{
			List.ObjectIds.Add(SoilObjectId);
		}
	}

	if (bShouldSyncVisuals)
	{
		SyncSoilVisualStateToWorld(InSoilId);
	}
}

bool UHBF_FarmingSubsystem::GetSoilData(const FGuid& InSoilId, FHBF_SoilData& OutData) const
{
	if (!InSoilId.IsValid()) return false;
	if (const FHBF_SoilData* Found = SoilStates.Find(InSoilId))
	{
		OutData = *Found;
		return true;
	}
	return false;
}

bool UHBF_FarmingSubsystem::RemoveSoilData(const FGuid& InSoilId)
{
	if (!InSoilId.IsValid()) return false;
	if (const FHBF_SoilData* Found = SoilStates.Find(InSoilId))
	{
		if (Found->OwningParcel.IsValid())
		{
			if (FHBF_ObjectIdList* List = SoilsByParcel.Find(Found->OwningParcel.Value))
			{
				const FPlacedObjectId SoilObjectId = Found->OwningObjectId.IsValid() ? Found->OwningObjectId : FPlacedObjectId(InSoilId);
				List->ObjectIds.RemoveAll([&SoilObjectId](const FPlacedObjectId& Id) { return Id.Value == SoilObjectId.Value; });
			}
		}
	}
	WildPreferredSoils.Remove(InSoilId);
	CachedSoilActors.Remove(InSoilId);
	return SoilStates.Remove(InSoilId) > 0;
}

bool UHBF_FarmingSubsystem::ApplyFertilizerToSoil(const FGuid& InSoilId, const FGameplayTag& FertilizerTag, int32 DurationDays, APlayerController* Instigator)
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.Farming.bEnableFarmingSystem || !ActiveConfig.Farming.bEnableFertilizerSystem) return false;
	if (!InSoilId.IsValid() || !FertilizerTag.IsValid()) return false;
	FHBF_SoilData SoilData;
	if (!GetSoilData(InSoilId, SoilData)) return false;

	const int32 ClampedDays = FMath::Max(1, DurationDays);
	const bool bChanged = (SoilData.ActiveFertilizerTag != FertilizerTag) || (SoilData.FertilizerDaysRemaining != ClampedDays);
	SoilData.ActiveFertilizerTag = FertilizerTag;
	SoilData.FertilizerDaysRemaining = ClampedDays;
	// SetSoilData 会在有变化且 HasAuthority() 时自动调用 SyncSoilVisualStateToWorld，避免重复同步
	SetSoilData(InSoilId, SoilData);
	if (!bChanged && HasAuthority())
	{
		SyncSoilVisualStateToWorld(InSoilId);
	}
	if (HasAuthority())
	{
		OnFarmingActionExecutedNative.Broadcast(
			Instigator,
			EHBF_SoilInteractionAction::Fertilize,
			InSoilId,
			SoilData.OwningObjectId,
			FertilizerTag);
	}
	return true;
}

void UHBF_FarmingSubsystem::NotifyFarmingActionExecuted(
	APlayerController* Instigator,
	EHBF_SoilInteractionAction Action,
	const FGuid& SoilId,
	const FPlacedObjectId& TargetObjectId,
	const FGameplayTag& ItemOrToolTag)
{
	if (!HasAuthority()) return;
	OnFarmingActionExecutedNative.Broadcast(Instigator, Action, SoilId, TargetObjectId, ItemOrToolTag);
}

bool UHBF_FarmingSubsystem::TryTillGroundAtLocation(
	APlayerController* RequestingPC,
	const FVector& WorldLocation,
	const FGameplayTag& HeldItemTag,
	FText& OutFailureReason)
{
	OutFailureReason = FText::GetEmpty();

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.Farming.bEnableFarmingSystem)
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "FarmingDisabled", "农耕系统当前未启用。");
		return false;
	}
	if (!HasAuthority())
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillNoAuthority", "只能在服务端执行开垦操作。");
		return false;
	}
	if (!IsValid(RequestingPC))
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillInvalidPC", "无效的玩家控制器。");
		return false;
	}
	if (WorldLocation.ContainsNaN() ||
		!FMath::IsFinite(WorldLocation.X) ||
		!FMath::IsFinite(WorldLocation.Y) ||
		!FMath::IsFinite(WorldLocation.Z))
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillInvalidLocation", "开垦位置坐标无效。");
		return false;
	}

	const UHBF_FarmingSettings* FarmingSettings = UHBF_FarmingSettings::Get();
	const FGameplayTag RequiredHoeTag = (FarmingSettings && FarmingSettings->HoeToolTag.IsValid())
		? FarmingSettings->HoeToolTag
		: HB_Tags::Tool::Hoe.GetTag();
	if (!HeldItemTag.IsValid() || (RequiredHoeTag.IsValid() && !HeldItemTag.MatchesTag(RequiredHoeTag)))
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillMissingHoe", "需要手持锄头才能开垦土地。");
		return false;
	}

	UWorld* World = GetWorld();
	UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this);
	if (!World || !Authority)
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillMissingAuthorityService", "建造权威服务不可用。");
		return false;
	}
	if (Authority->IsExternalBuildEditLocked())
	{
		OutFailureReason = Authority->GetExternalBuildEditLockReasonText();
		if (OutFailureReason.IsEmpty())
		{
			OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillExternallyLocked", "当前阶段禁止开垦或编辑地皮。");
		}
		return false;
	}

	TArray<AParcelRuntimeActor*> Parcels;
	if (UHB_ParcelRegistry* ParcelRegistry = UHB_ParcelRegistry::Get(World))
	{
		Parcels = ParcelRegistry->GetAllParcels();
	}
	for (TActorIterator<AParcelRuntimeActor> It(World); It; ++It)
	{
		if (IsValid(*It)) Parcels.AddUnique(*It);
	}

	AParcelRuntimeActor* OwningParcel = nullptr;
	for (AParcelRuntimeActor* CandidateParcel : Parcels)
	{
		if (!IsValid(CandidateParcel)) continue;
		const FBox ExpandedBounds = CandidateParcel->GetParcelWorldBounds().ExpandBy(FVector(25.f, 25.f, 250.f));
		if (!ExpandedBounds.IsInside(WorldLocation)) continue;

		const FParcelId CandidateId = CandidateParcel->GetParcelDefinition().ParcelId;
		if (CandidateId.IsValid() && CandidateParcel->IsParcelEditable() && Authority->CanPlayerModifyParcel(CandidateId, RequestingPC))
		{
			OwningParcel = CandidateParcel;
			break;
		}
		if (!OwningParcel) OwningParcel = CandidateParcel;
	}

	if (!IsValid(OwningParcel))
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillOutsideParcel", "只能在已注册的农场或家园地皮范围内开垦土地。");
		return false;
	}

	const FParcelId ParcelId = OwningParcel->GetParcelDefinition().ParcelId;
	if (!ParcelId.IsValid() || !OwningParcel->IsParcelEditable())
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillParcelNotEditable", "当前地皮不可编辑。");
		return false;
	}
	if (!Authority->CanPlayerModifyParcel(ParcelId, RequestingPC))
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillNoParcelPermission", "你没有在此地皮开垦土地的权限。");
		return false;
	}

	const TSoftObjectPtr<UBuildingAssetDefinition> SoilAssetSoft = FarmingSettings
		? FarmingSettings->DefaultSoilAsset
		: TSoftObjectPtr<UBuildingAssetDefinition>(FSoftObjectPath(TEXT("/HomelandBuilder/Data/Buildings/DA_HBF_SoilActor.DA_HBF_SoilActor")));
	UBuildingAssetDefinition* SoilAsset = SoilAssetSoft.LoadSynchronous();
	if (!IsValid(SoilAsset))
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillMissingSoilAsset", "未配置或无法加载默认耕地资产。");
		return false;
	}

	const FPrimaryAssetId SoilAssetId = SoilAsset->GetPrimaryAssetId();
	if (!SoilAssetId.IsValid())
	{
		OutFailureReason = NSLOCTEXT("HBF_FarmingSubsystem", "TillInvalidSoilAssetId", "默认耕地资产缺少有效的 PrimaryAssetId。");
		return false;
	}

	const UHB_BuildModeSettings* BuildModeSettings = UHB_BuildModeSettings::Get();
	const double GridStep = (BuildModeSettings && BuildModeSettings->GridSnapSize > KINDA_SMALL_NUMBER)
		? static_cast<double>(BuildModeSettings->GridSnapSize)
		: 100.0;

	const FTransform ParcelTransform = OwningParcel->GetActorTransform();
	FVector LocalPoint = ParcelTransform.InverseTransformPosition(WorldLocation);
	LocalPoint.X = FMath::GridSnap(LocalPoint.X, GridStep);
	LocalPoint.Y = FMath::GridSnap(LocalPoint.Y, GridStep);
	const FVector SnappedWorldLocation = ParcelTransform.TransformPosition(LocalPoint);
	const FRotator SnappedWorldRotation(0.f, ParcelTransform.Rotator().Yaw, 0.f);

	FBuildAuthorityPlacementRequest Request;
	Request.ParcelId = ParcelId;
	Request.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Request.AssetId = SoilAssetId;
	Request.RequestedTransform.Location = SnappedWorldLocation;
	Request.RequestedTransform.Rotation = SnappedWorldRotation;
	Request.RequestedTransform.Scale3D = FVector::OneVector;
	Request.VariantBits = 0;
	Request.ClientRevision = 0;

	int32 OutServerRevision = 0;
	const FBuildResult Result = Authority->TryApplySystemPlacement(Request, OutServerRevision);
	if (!Result.bSuccess)
	{
		OutFailureReason = Result.Message.IsEmpty()
			? NSLOCTEXT("HBF_FarmingSubsystem", "TillPlacementFailed", "当前位置无法开垦耕地（可能已有建筑或超出地皮边界）。")
			: Result.Message;
		return false;
	}

	OnFarmingActionExecutedNative.Broadcast(
		RequestingPC,
		EHBF_SoilInteractionAction::Till,
		Request.ObjectId.Value,
		Request.ObjectId,
		HeldItemTag);
	return true;
}

void UHBF_FarmingSubsystem::SetSoilWildSpawnPreferred(const FGuid& InSoilId, bool bPreferred)
{
	if (!InSoilId.IsValid()) return;
	if (bPreferred)
	{
		WildPreferredSoils.Add(InSoilId);
	}
	else
	{
		WildPreferredSoils.Remove(InSoilId);
	}
}

bool UHBF_FarmingSubsystem::IsSoilWildSpawnPreferred(const FGuid& InSoilId) const
{
	if (!InSoilId.IsValid()) return false;
	if (WildPreferredSoils.Contains(InSoilId)) return true;

	if (const UHB_SnapRegistry* SnapRegistry = GetSnapRegistry())
	{
		if (const AActor* OwnerActor = SnapRegistry->GetProviderOwnerActor(InSoilId))
		{
			if (const AHBF_SoilActor* SoilActor = Cast<AHBF_SoilActor>(OwnerActor))
			{
				if (SoilActor->IsWildSpawnPreferred()) return true;
			}
			if (OwnerActor->ActorHasTag(FName(TEXT("WildSpawn"))))
			{
				return true;
			}
		}
	}
	return false;
}

bool UHBF_FarmingSubsystem::HasAnyWildPreferredSoil() const
{
	if (WildPreferredSoils.Num() > 0) return true;
	const UWorld* World = GetWorld();
	if (!World) return false;
	for (TActorIterator<AHBF_SoilActor> It(World); It; ++It)
	{
		const AHBF_SoilActor* Soil = *It;
		if (!IsValid(Soil)) continue;
		if (Soil->IsWildSpawnPreferred() || Soil->ActorHasTag(FName(TEXT("WildSpawn"))))
		{
			return true;
		}
	}
	return false;
}

TArray<uint8> UHBF_FarmingSubsystem::EncodeSoilRuntimeState(const FHBF_SoilData& SoilData, bool bWildPreferred)
{
	TArray<uint8> OutBytes;
	const uint8 Flags =
		(SoilData.bIsWatered ? 0x01 : 0x00) |
		(bWildPreferred ? 0x02 : 0x00) |
		(SoilData.bIsOutdoor ? 0x04 : 0x00);
	const int32 FertDays = SoilData.ActiveFertilizerTag.IsValid() ? FMath::Max(0, SoilData.FertilizerDaysRemaining) : 0;
	const FString FertStr = (FertDays > 0 && SoilData.ActiveFertilizerTag.IsValid()) ? SoilData.ActiveFertilizerTag.ToString() : FString();
	FTCHARToUTF8 Utf8Conv(*FertStr);
	int32 SafeLen = FMath::Clamp(Utf8Conv.Length(), 0, 512);
	// 若发生截断，退回到合法 UTF-8 字符边界，避免撕裂多字节序列
	while (SafeLen > 0 && SafeLen < Utf8Conv.Length() && (static_cast<uint8>(Utf8Conv.Get()[SafeLen]) & 0xC0) == 0x80)
	{
		--SafeLen;
	}
	const uint16 TagLen = static_cast<uint16>(SafeLen);

	OutBytes.Reserve(4 + 1 + 4 + 2 + TagLen);
	OutBytes.Add(static_cast<uint8>('H'));
	OutBytes.Add(static_cast<uint8>('B'));
	OutBytes.Add(static_cast<uint8>('S'));
	OutBytes.Add(static_cast<uint8>('1'));
	OutBytes.Add(Flags);

	// 显式小端编码
	const uint32 DaysLE = static_cast<uint32>(FertDays);
	OutBytes.Add(static_cast<uint8>(DaysLE & 0xFF));
	OutBytes.Add(static_cast<uint8>((DaysLE >> 8) & 0xFF));
	OutBytes.Add(static_cast<uint8>((DaysLE >> 16) & 0xFF));
	OutBytes.Add(static_cast<uint8>((DaysLE >> 24) & 0xFF));

	OutBytes.Add(static_cast<uint8>(TagLen & 0xFF));
	OutBytes.Add(static_cast<uint8>((TagLen >> 8) & 0xFF));

	if (TagLen > 0)
	{
		const int32 StrOffset = OutBytes.AddUninitialized(TagLen);
		FMemory::Memcpy(OutBytes.GetData() + StrOffset, Utf8Conv.Get(), TagLen);
	}

	return OutBytes;
}

bool UHBF_FarmingSubsystem::DecodeSoilRuntimeState(
	const TArray<uint8>& InBytes,
	bool& bOutWatered,
	bool& bOutOutdoor,
	bool& bOutWildPreferred,
	FGameplayTag& OutFertilizerTag,
	int32& OutFertilizerDays,
	const UHBF_FarmingRegistry* Registry)
{
	constexpr int32 HeaderSize = 4 + 1 + 4 + 2;
	if (InBytes.Num() < HeaderSize) return false;
	if (InBytes[0] != static_cast<uint8>('H') ||
		InBytes[1] != static_cast<uint8>('B') ||
		InBytes[2] != static_cast<uint8>('S') ||
		InBytes[3] != static_cast<uint8>('1'))
	{
		return false;
	}

	const uint8 Flags = InBytes[4];

	// 显式小端解码
	const uint32 RawDays =
		static_cast<uint32>(InBytes[5]) |
		(static_cast<uint32>(InBytes[6]) << 8) |
		(static_cast<uint32>(InBytes[7]) << 16) |
		(static_cast<uint32>(InBytes[8]) << 24);
	const int32 FertDays = static_cast<int32>(RawDays);
	if (FertDays < 0) return false;

	const uint16 TagLen = static_cast<uint16>(
		static_cast<uint16>(InBytes[9]) |
		(static_cast<uint16>(InBytes[10]) << 8));
	// 严格长度校验：拒绝截断及尾部脏字节
	if (TagLen > 512 || HeaderSize + static_cast<int32>(TagLen) != InBytes.Num()) return false;

	bOutWatered = (Flags & 0x01) != 0;
	bOutWildPreferred = (Flags & 0x02) != 0;
	bOutOutdoor = (Flags & 0x04) != 0;
	OutFertilizerTag = FGameplayTag::EmptyTag;
	OutFertilizerDays = 0;

	if (TagLen > 0 && FertDays > 0)
	{
		FUTF8ToTCHAR WideConv(reinterpret_cast<const ANSICHAR*>(InBytes.GetData() + HeaderSize), TagLen);
		const FString TagStr(WideConv.Length(), WideConv.Get());
		if (!TagStr.IsEmpty())
		{
			if (Registry)
			{
				// 优先在已注册肥料表中按字符串直接匹配，零不可信 FName 分配
				for (const TPair<FGameplayTag, FHBF_FertilizerEffect>& Pair : Registry->FertilizerEffects)
				{
					if (Pair.Key.IsValid() && Pair.Key.ToString().Equals(TagStr, ESearchCase::IgnoreCase))
					{
						OutFertilizerTag = Pair.Key;
						break;
					}
				}
			}
			else
			{
				// 无注册表上下文（静态工具/单元测试）仅使用 FNAME_Find 查找已有 FName，绝不向全局 FName 池分配不可信字符串
				const FName ExistingTagName(*TagStr, FNAME_Find);
				if (!ExistingTagName.IsNone())
				{
					OutFertilizerTag = FGameplayTag::RequestGameplayTag(ExistingTagName, false);
				}
			}
		}

		if (OutFertilizerTag.IsValid())
		{
			OutFertilizerDays = FertDays;
		}
	}
	return true;
}

void UHBF_FarmingSubsystem::SyncSoilVisualStateToWorld(const FGuid& InSoilId)
{
	if (!InSoilId.IsValid() || bIsSyncingSoilVisuals) return;
	const FHBF_SoilData* Soil = SoilStates.Find(InSoilId);
	if (!Soil) return;

	TGuardValue<bool> SyncGuard(bIsSyncingSoilVisuals, true);

	if (UWorld* World = GetWorld())
	{
		AHBF_SoilActor* TargetSoil = nullptr;
		if (Soil->OwningObjectId.IsValid())
		{
			if (UHB_LayoutPresentationSubsystem* PresSub = World->GetSubsystem<UHB_LayoutPresentationSubsystem>())
			{
				TargetSoil = Cast<AHBF_SoilActor>(PresSub->FindHandle(Soil->OwningObjectId).SpawnedActor.Get());
			}
		}
		if (!TargetSoil)
		{
			if (const TWeakObjectPtr<AHBF_SoilActor>* Cached = CachedSoilActors.Find(InSoilId))
			{
				if (Cached->IsValid() && (*Cached)->GetPlacedObjectId() == InSoilId)
				{
					TargetSoil = Cached->Get();
				}
			}
		}
		if (!TargetSoil)
		{
			for (TActorIterator<AHBF_SoilActor> It(World, AHBF_SoilActor::StaticClass(), EActorIteratorFlags::AllActors); It; ++It)
			{
				if (IsValid(*It) && (*It)->GetPlacedObjectId() == InSoilId)
				{
					TargetSoil = *It;
					CachedSoilActors.Add(InSoilId, TargetSoil);
					break;
				}
			}
		}
		if (TargetSoil)
		{
			TargetSoil->SyncVisualsFromSoilData(*Soil);
		}
	}

	if (HasAuthority() && Soil->OwningParcel.IsValid() && Soil->OwningObjectId.IsValid())
	{
		if (UHB_BuildReplicationComponent* RepComp = ResolveReplicationComponentForParcel(Soil->OwningParcel))
		{
			if (RepComp->GetOwner() && RepComp->GetOwner()->HasAuthority())
			{
				FPlacedObjectRecord ExistingRecord;
				if (RepComp->FindRecord(Soil->OwningObjectId, ExistingRecord))
				{
					const TArray<uint8> EncodedState = EncodeSoilRuntimeState(*Soil, IsSoilWildSpawnPreferred(InSoilId));
					if (ExistingRecord.RuntimeState != EncodedState)
					{
						RepComp->ServerUpdateRuntimeState(Soil->OwningObjectId, EncodedState);
					}
				}
			}
		}
	}
}

bool UHBF_FarmingSubsystem::BuildPlantInspectFeedback(const UWorld* World, const FPlacedObjectId& PlantObjectId, FText& OutTitle, FText& OutBody)
{
	if (!World || !PlantObjectId.IsValid()) return false;
	const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!FarmSub) return false;

	FHBF_PlantInstanceData PlantData;
	if (!FarmSub->GetPlantData(PlantObjectId, PlantData)) return false;

	const UHBF_PlantAssetDefinition* PlantDef = FarmSub->GetPlantDefinitionByAssetId(PlantData.AssetId);
	const FString CropName = (PlantDef && !PlantDef->DisplayName.IsEmpty())
		? PlantDef->DisplayName.ToString()
		: (PlantData.AssetId.IsValid() ? PlantData.AssetId.PrimaryAssetName.ToString() : TEXT("未知作物"));

	OutTitle = FText::FromString(FString::Printf(TEXT("作物状态：%s"), *CropName));

	TArray<FString> Lines;
	if (PlantDef)
	{
		const int32 GrowthDays = FMath::Max(1, PlantDef->GrowthDaysPerStage);
		const int32 NumStages = FMath::Max(1, PlantDef->NumGrowthStages);
		const int32 CurrentStage = FMath::Clamp(PlantData.DaysGrown / GrowthDays, 0, NumStages - 1);
		const int32 MatureDays = PlantDef->GetDaysToMature();

		Lines.Add(FString::Printf(TEXT("类型：%s | 生长阶段：%d / %d（已生长 %d / %d 天）"),
			*DescribeCropCategoryCN(PlantDef->CropCategory),
			CurrentStage + 1, NumStages, PlantData.DaysGrown, MatureDays));

		if (PlantData.bIsDead)
		{
			Lines.Add(TEXT("当前状态：已枯死（请按 [F] 拔除后重新种植）"));
		}
		else if (FarmSub->IsPlantReadyToHarvest(PlantObjectId))
		{
			Lines.Add(TEXT("当前状态：已成熟，可收获！"));
		}
		else
		{
			Lines.Add(TEXT("当前状态：正在生长中"));
		}

		if ((PlantDef->CropCategory == EHBF_CropCategory::Regrowable || PlantDef->CropCategory == EHBF_CropCategory::Wild) && PlantData.HarvestCount > 0)
		{
			Lines.Add(FString::Printf(TEXT("再生进度：%d / %d 天（累计收获 %d 次）"),
				PlantData.DaysSinceLastHarvest, PlantDef->GetRegrowDaysToMature(), PlantData.HarvestCount));
		}
		else if (PlantDef->CropCategory == EHBF_CropCategory::FruitTree)
		{
			Lines.Add(FString::Printf(TEXT("产果周期：%d / %d 天（累计收获 %d 次）"),
				PlantData.DaysSinceLastHarvest, FMath::Max(1, PlantDef->FruitProductionIntervalDays), PlantData.HarvestCount));
		}
		else if (PlantDef->CropCategory == EHBF_CropCategory::Spreading)
		{
			Lines.Add(FString::Printf(TEXT("藤蔓蔓延计时：%d / %d 天（满果上限 %d）"),
				PlantData.DaysSinceLastHarvest, FMath::Max(1, PlantDef->SpreadIntervalDays), PlantDef->MaxSimultaneousFruits));
		}

		FHBF_SoilData SoilData;
		const bool bHasSoil = PlantData.OwningProviderId.IsValid() && FarmSub->GetSoilData(PlantData.OwningProviderId, SoilData);
		const FString WaterText = bHasSoil
			? (SoilData.bIsWatered ? TEXT("已浇水 (湿润)") : TEXT("干燥 (未浇水)"))
			: TEXT("未知");
		if (PlantDef->bRequiresWater && PlantDef->MaxDaysWithoutWater > 0)
		{
			Lines.Add(FString::Printf(TEXT("土壤湿度：%s | 连续缺水：%d / %d 天"),
				*WaterText, PlantData.DaysWithoutWater, PlantDef->MaxDaysWithoutWater));
		}
		else
		{
			Lines.Add(FString::Printf(TEXT("土壤湿度：%s%s"),
				*WaterText, PlantDef->bRequiresWater ? TEXT("（需每日浇水）") : TEXT("（免浇水）")));
		}

		if (bHasSoil && SoilData.ActiveFertilizerTag.IsValid() && SoilData.FertilizerDaysRemaining > 0)
		{
			Lines.Add(FString::Printf(TEXT("肥料增益：%s（剩余 %d 天）"),
				*DescribeFertilizerTagCN(SoilData.ActiveFertilizerTag), SoilData.FertilizerDaysRemaining));
		}
		else
		{
			Lines.Add(TEXT("肥料增益：无"));
		}

		const EHBF_Season Season = FarmSub->GetCurrentSeason();
		const bool bIsIndoor = bHasSoil && !SoilData.bIsOutdoor;
		const bool bSeasonalRestrictions = UHB_DeveloperSettings::GetActiveConfig(World).Farming.bEnableSeasonalRestrictions;
		const bool bSeasonOk = !bSeasonalRestrictions || bIsIndoor || PlantDef->CanGrowInSeason(Season);
		const FString EnvText = bIsIndoor ? TEXT("室内温室（免疫寒冬/降雨）") : TEXT("室外耕地");
		Lines.Add(FString::Printf(TEXT("种植环境：%s | 当前%s（%s）"),
			*EnvText,
			*DescribeSeasonNameCN(Season),
			bSeasonOk ? TEXT("适宜生长") : (PlantDef->OutOfSeasonBehavior == EHBF_OutOfSeasonBehavior::StopGrowing ? TEXT("过季停长") : TEXT("过季将枯死"))));
	}
	else
	{
		Lines.Add(FString::Printf(TEXT("已生长天数：%d | 状态：%s"),
			PlantData.DaysGrown, PlantData.bIsDead ? TEXT("已枯死") : TEXT("生长中")));
	}

	OutBody = FText::FromString(FString::Join(Lines, TEXT("\n")));
	return true;
}

bool UHBF_FarmingSubsystem::BuildSoilInspectFeedback(const UWorld* World, const FGuid& SoilId, FText& OutTitle, FText& OutBody)
{
	if (!World || !SoilId.IsValid()) return false;
	const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!FarmSub) return false;

	FHBF_SoilData SoilData;
	if (!FarmSub->GetSoilData(SoilId, SoilData)) return false;

	const UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	const AActor* SoilActorRaw = SnapReg ? SnapReg->GetProviderOwnerActor(SoilId) : nullptr;
	const AHBF_SoilActor* SoilActor = Cast<AHBF_SoilActor>(SoilActorRaw);

	FString SoilTypeName = TEXT("室外普通耕地");
	int32 TotalSlots = 1;
	if (SoilActor)
	{
		switch (SoilActor->GetSoilVisualPreset())
		{
		case EHBF_SoilVisualPreset::Golden:     SoilTypeName = TEXT("特制金水壶耕地"); break;
		case EHBF_SoilVisualPreset::Greenhouse: SoilTypeName = TEXT("室内温室耕地"); break;
		case EHBF_SoilVisualPreset::PlanterBox: SoilTypeName = TEXT("四槽位种植箱"); TotalSlots = 4; break;
		case EHBF_SoilVisualPreset::Wild:       SoilTypeName = TEXT("野生采集耕地"); break;
		default: break;
		}
	}
	else if (!SoilData.bIsOutdoor)
	{
		SoilTypeName = TEXT("室内温室耕地");
	}

	int32 OccupiedSlots = 0;
	if (SnapReg)
	{
		TArray<FPlacedObjectId> Attached;
		SnapReg->GetAttachmentsOfProvider(SoilId, Attached);
		OccupiedSlots = Attached.Num();
	}

	OutTitle = FText::FromString(FString::Printf(TEXT("土壤状态：%s"), *SoilTypeName));

	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("环境属性：%s | 当前湿度：%s"),
		SoilData.bIsOutdoor ? TEXT("室外耕地（受降雨影响）") : TEXT("室内温室（免降雨、免过季枯死）"),
		SoilData.bIsWatered ? TEXT("已浇水 (湿润)") : TEXT("干燥 (未浇水)")));

	const FString CanText = SoilData.WateringCanTag.ToString().Contains(TEXT("Golden"))
		? TEXT("仅限特制金水壶")
		: TEXT("普通水壶 / 通用");
	Lines.Add(FString::Printf(TEXT("灌溉工具：%s | 槽位占用：%d / %d"), *CanText, OccupiedSlots, TotalSlots));

	if (SoilData.ActiveFertilizerTag.IsValid() && SoilData.FertilizerDaysRemaining > 0)
	{
		Lines.Add(FString::Printf(TEXT("当前肥料：%s（剩余 %d 天）"),
			*DescribeFertilizerTagCN(SoilData.ActiveFertilizerTag), SoilData.FertilizerDaysRemaining));
	}
	else
	{
		Lines.Add(TEXT("当前肥料：无（可手持肥料按 [F] 施肥）"));
	}

	if (!SoilData.OwningParcel.IsValid())
	{
		Lines.Add(TEXT("提示：此地块为展区外展示样本（未绑定建造地皮，请前往展区内耕地种植）"));
	}

	OutBody = FText::FromString(FString::Join(Lines, TEXT("\n")));
	return true;
}

void UHBF_FarmingSubsystem::OverwriteSoilTable(const TMap<FGuid, FHBF_SoilData>& InTable)
{
	SoilStates = InTable;
	SoilsByParcel.Reset();
	for (const TPair<FGuid, FHBF_SoilData>& Pair : SoilStates)
	{
		if (Pair.Value.OwningParcel.IsValid())
		{
			FHBF_ObjectIdList& List = SoilsByParcel.FindOrAdd(Pair.Value.OwningParcel.Value);
			const FPlacedObjectId SoilObjectId = Pair.Value.OwningObjectId.IsValid() ? Pair.Value.OwningObjectId : FPlacedObjectId(Pair.Key);
			if (!List.ObjectIds.ContainsByPredicate([&SoilObjectId](const FPlacedObjectId& Id) { return Id.Value == SoilObjectId.Value; }))
			{
				List.ObjectIds.Add(SoilObjectId);
			}
		}
	}
}

void UHBF_FarmingSubsystem::ResetFarmingState()
{
	PlantInstances.Reset();
	SoilStates.Reset();
	PlantsByParcel.Reset();
	SoilsByParcel.Reset();
	WildPreferredSoils.Reset();
	CachedSoilActors.Reset();
	LastProcessedTimeVersion = FHBF_TimeVersion();
	bHasProcessedAnyTimeVersion = false;
	CachedCurrentSeason = EHBF_Season::Spring;
}

bool UHBF_FarmingSubsystem::IsPlantReadyToHarvest(const FPlacedObjectId& InObjectId) const
{
	FHBF_PlantInstanceData PlantData;
	if (!GetPlantData(InObjectId, PlantData) || PlantData.bIsDead) return false;

	if (const UWorld* World = GetWorld())
	{
		if (World->GetNetMode() == NM_Client)
		{
			return PlantData.bIsReadyToHarvest;
		}
	}

	UHBF_PlantAssetDefinition* PlantDef = GetPlantDefinitionByAssetId(PlantData.AssetId);
	if (!PlantDef) return false;
	const int32 MatureDays = PlantDef->GetDaysToMature();

	// 收获次数上限对所有可重复收获的类型都生效，先统一挡一次。
	if (PlantDef->MaxHarvestCount > 0 && PlantData.HarvestCount >= PlantDef->MaxHarvestCount)
	{
		return false;
	}

	switch (PlantDef->CropCategory)
	{
	case EHBF_CropCategory::Basic:
		return PlantData.DaysGrown >= MatureDays;

	case EHBF_CropCategory::Regrowable:
	case EHBF_CropCategory::Wild:
	{
		if (PlantData.HarvestCount == 0)
		{
			// 首次收获：按正常生长进度判断成熟。
			return PlantData.DaysGrown >= MatureDays;
		}
		// 再生收获：只看 DaysSinceLastHarvest 这一个时钟。DaysGrown 在收获时被回退到
		// RegrowStage，只用于驱动外观，不再作为第二道成熟门槛（否则等待时间会翻倍）。
		return PlantData.DaysSinceLastHarvest >= PlantDef->GetRegrowDaysToMature();
	}
	case EHBF_CropCategory::FruitTree:
	{
		if (PlantData.DaysGrown < MatureDays) return false;
		// 检查产果季节（受 bEnableSeasonalRestrictions 开关统一控制）
		if (UHB_DeveloperSettings::GetActiveConfig(this).Farming.bEnableSeasonalRestrictions
			&& !PlantDef->CanProduceFruitInSeason(CachedCurrentSeason))
		{
			return false;
		}
		// 检查产果间隔
		return PlantData.DaysSinceLastHarvest >= FMath::Max(1, PlantDef->FruitProductionIntervalDays);
	}
	case EHBF_CropCategory::Spreading:
		// 梗本身不可收获；玩家收的是它产出的独立果实对象。
		return false;
	}
	return false;
}

bool UHBF_FarmingSubsystem::TryHarvestPlantOnProvider(const FGuid& InProviderId, APlayerController* Instigator, APawn* InventoryFallbackPawn)
{
	if (!InProviderId.IsValid())
	{
		return false;
	}
	UHB_SnapRegistry* SnapRegistry = GetSnapRegistry();
	if (!SnapRegistry)
	{
		return false;
	}

	TArray<FPlacedObjectId> Attached;
	SnapRegistry->GetAttachmentsOfProvider(InProviderId, Attached);
	for (const FPlacedObjectId& AttachedId : Attached)
	{
		if (!AttachedId.IsValid())
		{
			continue;
		}
		FHBF_PlantInstanceData PlantData;
		if (!GetPlantData(AttachedId, PlantData) || PlantData.bIsDead)
		{
			continue;
		}
		if (TryHarvestPlant(AttachedId, Instigator, InventoryFallbackPawn))
		{
			return true;
		}
	}
	return false;
}

FPlacedObjectId UHBF_FarmingSubsystem::FindPlantOnProvider(const FGuid& InProviderId) const
{
	if (!InProviderId.IsValid())
	{
		return FPlacedObjectId();
	}
	UHB_SnapRegistry* SnapRegistry = GetSnapRegistry();
	if (!SnapRegistry)
	{
		return FPlacedObjectId();
	}
	TArray<FPlacedObjectId> Attached;
	SnapRegistry->GetAttachmentsOfProvider(InProviderId, Attached);
	for (const FPlacedObjectId& AttachedId : Attached)
	{
		if (AttachedId.IsValid() && PlantInstances.Contains(AttachedId.Value))
		{
			return AttachedId;
		}
	}
	return FPlacedObjectId();
}

FParcelId UHBF_FarmingSubsystem::ResolveParcelForProvider(const FGuid& ProviderId) const
{
	if (!ProviderId.IsValid())
	{
		return FParcelId();
	}

	// 1) Soil 已经记录了自己的 Parcel —— 最可靠也最便宜。
	if (const FHBF_SoilData* Soil = SoilStates.Find(ProviderId))
	{
		if (Soil->OwningParcel.IsValid())
		{
			return Soil->OwningParcel;
		}
	}

	// 2) 沿 Provider Owner Actor 的 Owner 链往上找 ParcelRuntimeActor（非 Soil 的基座走这条）。
	if (UHB_SnapRegistry* SnapRegistry = GetSnapRegistry())
	{
		for (AActor* Outer = SnapRegistry->GetProviderOwnerActor(ProviderId); Outer; Outer = Outer->GetOwner())
		{
			if (const AParcelRuntimeActor* ParcelActor = Cast<AParcelRuntimeActor>(Outer))
			{
				return ParcelActor->GetParcelDefinition().ParcelId;
			}
		}
	}

	return FParcelId();
}

UHB_BuildReplicationComponent* UHBF_FarmingSubsystem::ResolveReplicationComponentForParcel(const FParcelId& InParcelId) const
{
	if (!InParcelId.IsValid())
	{
		return nullptr;
	}
	const UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	const UHB_ParcelRegistry* ParcelRegistry = World->GetSubsystem<UHB_ParcelRegistry>();
	if (!ParcelRegistry)
	{
		return nullptr;
	}
	if (AParcelRuntimeActor* ParcelActor = ParcelRegistry->FindParcel(InParcelId))
	{
		return ParcelActor->GetBuildReplicationComponent();
	}
	return nullptr;
}

UHB_SnapRegistry* UHBF_FarmingSubsystem::GetSnapRegistry() const
{
	if (UWorld* World = GetWorld())
	{
		return World->GetSubsystem<UHB_SnapRegistry>();
	}
	return nullptr;
}

void UHBF_FarmingSubsystem::BindAuthorityService()
{
	UWorld* World = GetWorld();
	UHB_BuildAuthorityService* Authority = World ? World->GetSubsystem<UHB_BuildAuthorityService>() : nullptr;
	if (!Authority)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("[HBF] BindAuthorityService: BuildAuthorityService is null."));
		return;
	}

	if (!AuthorityPlacementCommittedHandle.IsValid())
	{
		AuthorityPlacementCommittedHandle = Authority->OnPlacementCommitted.AddUObject(
			this, &UHBF_FarmingSubsystem::HandleAuthorityPlacementCommitted);
	}
	if (!AuthorityRemovalCommittedHandle.IsValid())
	{
		AuthorityRemovalCommittedHandle = Authority->OnRemovalCommitted.AddUObject(
			this, &UHBF_FarmingSubsystem::HandleAuthorityRemovalCommitted);
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("[HBF] BindAuthorityService: bound (placementHandle=%d removalHandle=%d)."),
		AuthorityPlacementCommittedHandle.IsValid() ? 1 : 0,
		AuthorityRemovalCommittedHandle.IsValid() ? 1 : 0);
}

void UHBF_FarmingSubsystem::UnbindAuthorityService()
{
	UWorld* World = GetWorld();
	UHB_BuildAuthorityService* Authority = World ? World->GetSubsystem<UHB_BuildAuthorityService>() : nullptr;
	if (!Authority)
	{
		AuthorityPlacementCommittedHandle.Reset();
		AuthorityRemovalCommittedHandle.Reset();
		return;
	}
	if (AuthorityPlacementCommittedHandle.IsValid())
	{
		Authority->OnPlacementCommitted.Remove(AuthorityPlacementCommittedHandle);
		AuthorityPlacementCommittedHandle.Reset();
	}
	if (AuthorityRemovalCommittedHandle.IsValid())
	{
		Authority->OnRemovalCommitted.Remove(AuthorityRemovalCommittedHandle);
		AuthorityRemovalCommittedHandle.Reset();
	}
}

void UHBF_FarmingSubsystem::HandleAuthorityPlacementCommitted(
	APlayerController* Instigator,
	const AParcelRuntimeActor* Parcel,
	const FBuildAuthorityPlacementRequest& Request,
	int32 ServerRevision)
{
	(void)Instigator;
	(void)ServerRevision;

	UBuildingAssetDefinition* Definition = LoadBuildingDefinition(this, Request.AssetId);
	if (!Definition) return;

	const UHB_BuildReplicationComponent* RepComp = Parcel ? Parcel->GetBuildReplicationComponent() : nullptr;
	if (RepComp && !RepComp->ContainsObject(Request.ObjectId)) return;

	// Soil 路径：在 DedicatedServer 上无需生成 Actor 即可完整构建 SoilData（含 WateringCanTag 与 bWildSpawnPreferred）
	if (const IHB_SoilTarget* SoilTarget = FindSoilTargetOnDefinition(Definition))
	{
		const FGuid SoilId = Request.ObjectId.Value;
		FHBF_SoilData SoilData;
		GetSoilData(SoilId, SoilData);
		SoilData.OwningObjectId = Request.ObjectId;
		SoilData.OwningParcel = Parcel ? Parcel->GetParcelDefinition().ParcelId : Request.ParcelId;
		SoilData.DryVariantBits = SoilTarget->GetDryVariantBits();
		SoilData.WateredVariantBits = SoilTarget->GetWateredVariantBits();
		SoilData.bIsOutdoor = SoilTarget->IsOutdoorSoil();
		const FGameplayTag TargetCanTag = SoilTarget->GetWateringCanTag();
		if (TargetCanTag.IsValid())
		{
			SoilData.WateringCanTag = TargetCanTag;
		}
		SoilData.bIsWatered = (Request.VariantBits == SoilData.WateredVariantBits);
		SetSoilData(SoilId, SoilData);
		if (SoilTarget->IsWildSpawnPreferred())
		{
			SetSoilWildSpawnPreferred(SoilId, true);
		}
		return;
	}

	// Plant 路径：通过资产上的 RequireSnap rule 找到落点对应的 Provider socket，
	// 占用 socket 并写 PlantData(OwningProviderId)。
	if (!Cast<UHBF_PlantAssetDefinition>(Definition)) return;

	UHB_SnapRegistry* SnapRegistry = GetSnapRegistry();
	if (!SnapRegistry)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("[HBF] Plant placement: SnapRegistry unavailable; PlantData not registered for %s."),
			*Request.ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces));
		return;
	}

	const UHB_Rule_RequireSnap* RequireSnap = FindRequireSnapRule(Definition);
	FHB_SnapSocketHandle Handle;
	FTransform SocketWorld;
	const FVector PlantWorldLoc = Request.RequestedTransform.Location;
	bool bResolvedSocket = false;

	if (Parcel && Parcel->GetBuildReplicationComponent())
	{
		FPlacedObjectRecord FoundRecord;
		if (Parcel->GetBuildReplicationComponent()->FindRecord(Request.ObjectId, FoundRecord))
		{
			if (FoundRecord.AttachedSocketHandle.IsValid())
			{
				Handle = FoundRecord.AttachedSocketHandle;
				bResolvedSocket = true;
			}
		}
	}

	if (!bResolvedSocket && RequireSnap && RequireSnap->RequiredSocketCategoryTag.IsValid())
	{
		const float SnapDistScale = FMath::Max(0.1f, UHB_DeveloperSettings::GetActiveConfig(this).BuildPlacement.GlobalSnapSearchDistanceScale);
		bResolvedSocket = SnapRegistry->FindCompatibleFreeSocket(
			PlantWorldLoc,
			RequireSnap->AttachDirection,
			RequireSnap->RequiredSocketCategoryTag,
			RequireSnap->SearchDistance * SnapDistScale,
			Request.ObjectId,
			Handle, SocketWorld);
	}

	if (!bResolvedSocket)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("[HBF] Plant placement at %s could not resolve compatible Provider; PlantData not registered for %s."),
			*PlantWorldLoc.ToString(),
			*Request.ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces));
		return;
	}

	if (!SnapRegistry->OccupySocket(Handle, Request.ObjectId))
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("[HBF] Plant %s placed over occupied socket on Provider %s; OccupySocket failed."),
			*Request.ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
			*Handle.ProviderId.ToString(EGuidFormats::DigitsWithHyphensInBraces));
		return;
	}

	FHBF_PlantInstanceData PlantData;
	GetPlantData(Request.ObjectId, PlantData);
	PlantData.OwningObjectId = Request.ObjectId;
	PlantData.OwningParcel = Parcel ? Parcel->GetParcelDefinition().ParcelId : Request.ParcelId;
	PlantData.AssetId = Request.AssetId;
	PlantData.OwningProviderId = Handle.ProviderId;
	SetPlantData(Request.ObjectId, PlantData);

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("[HBF] Plant placement registered: object=%s provider=%s socket=%d parcel=%s plantInstances=%d"),
		*Request.ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		*Handle.ProviderId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		Handle.SocketIndex,
		*PlantData.OwningParcel.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		PlantInstances.Num());
}

void UHBF_FarmingSubsystem::HandleAuthorityRemovalCommitted(
	APlayerController* Instigator,
	const AParcelRuntimeActor* Parcel,
	const FPlacedObjectRecord& RemovedRecord,
	int32 ServerRevision,
	const TArray<FPlacedObjectId>& RemovedAttachments)
{
	(void)ServerRevision;

	UHB_SnapRegistry* SnapRegistry = GetSnapRegistry();

	// Case 1: 被移除的是 Plant → 释放 Provider socket + 清理 PlantData。
	FHBF_PlantInstanceData PlantData;
	if (GetPlantData(RemovedRecord.ObjectId, PlantData))
	{
		if (SnapRegistry && PlantData.OwningProviderId.IsValid())
		{
			SnapRegistry->ReleaseSocketByAttachment(PlantData.OwningProviderId, RemovedRecord.ObjectId);
		}

		// 退种子：只退玩家自己种下去的作物。系统生成的（蔓延果实、野生作物）玩家从未投入种子，
		// 退了就等于「摘一个野果白得一颗种子」。枯死的作物也不退（种子已经浪费掉了）。
		// 收获引起的移除同样不退 —— 想让收获产出种子请配到 HarvestYields 里。
		const bool bRemovalIsHarvest =
			HarvestRemovalGuard.IsValid() && HarvestRemovalGuard == RemovedRecord.ObjectId.Value;
		if (!bRemovalIsHarvest && !PlantData.bSystemSpawned && !PlantData.bIsDead
			&& UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableDemolishRefundOrDrop)
		{
			if (UHBF_PlantAssetDefinition* PlantDef = GetPlantDefinitionByAssetId(PlantData.AssetId))
			{
				const FGameplayTag SeedItemTagToRefund = PlantDef->SeedItemTag;
				if (SeedItemTagToRefund.IsValid() && Instigator)
				{
					if (TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this))
					{
						InvAdapter->GrantItem(Instigator, SeedItemTagToRefund, 1);
					}
				}
			}
		}

		RemovePlantData(RemovedRecord.ObjectId);
		return;
	}

	// Case 2: 被移除的是 Soil（或其他 Provider）→ 级联移除挂在它上面的所有附件。
	const FGuid RemovedProviderId = RemovedRecord.ObjectId.Value;

	// 优先使用 Authority 在 ServerRemoveItem 之前 snapshot 的 attachments —— race-free 且通用。
	// 仅当 payload 为空（理论上不应发生，除非 Provider 没在 SnapRegistry 注册）时退化到扫
	// PlantInstances 作为兜底，避免遗漏。
	TArray<FPlacedObjectId> AttachmentsToRemove = RemovedAttachments;
	if (AttachmentsToRemove.Num() == 0 && RemovedProviderId.IsValid())
	{
		for (const TPair<FGuid, FHBF_PlantInstanceData>& Pair : PlantInstances)
		{
			if (Pair.Value.OwningProviderId == RemovedProviderId)
			{
				AttachmentsToRemove.Add(Pair.Value.OwningObjectId);
			}
		}
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("[HBF] HandleAuthorityRemovalCommitted Case2: provider=%s plantsToRemove=%d (payload=%d)"),
		*RemovedProviderId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		AttachmentsToRemove.Num(),
		RemovedAttachments.Num());

	if (AttachmentsToRemove.Num() == 0)
	{
		// 没有挂在它上面的 Plant —— 直接清 SoilData 收尾。
		RemoveSoilData(RemovedProviderId);
		return;
	}

	if (UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this))
	{
		const FParcelId FallbackParcel = Parcel ? Parcel->GetParcelDefinition().ParcelId : FParcelId();
		for (const FPlacedObjectId& AttachedId : AttachmentsToRemove)
		{
			const FHBF_PlantInstanceData* KnownPlant = PlantInstances.Find(AttachedId.Value);
			if (!KnownPlant) continue;

			const FParcelId AttachedParcel = KnownPlant->OwningParcel.IsValid() ? KnownPlant->OwningParcel : FallbackParcel;
			FGameplayTag SeedItemTagToRefund;
			if (UHBF_PlantAssetDefinition* PlantDef = GetPlantDefinitionByAssetId(KnownPlant->AssetId))
			{
				SeedItemTagToRefund = PlantDef->SeedItemTag;
			}

			const UHB_BuildReplicationComponent* AttachedRepComp = ResolveReplicationComponentForParcel(AttachedParcel);
			if (AttachedParcel.IsValid() && AttachedRepComp && AttachedRepComp->ContainsObject(AttachedId))
			{
				const FBuildResult RemoveResult = Authority->TryRemovePlacedObject(
					AttachedParcel, AttachedId, Instigator, /*bRefundToBackpack*/ false);
				if (RemoveResult.bSuccess) continue;
				UE_LOG(LogHomelandBuilder, Warning,
					TEXT("[HBF] Failed to cascade-remove attachment %s on provider %s; falling back to local cleanup."),
					*AttachedId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
					*RemovedProviderId.ToString(EGuidFormats::DigitsWithHyphensInBraces));
			}
			else if (!KnownPlant->bSystemSpawned && !KnownPlant->bIsDead && SeedItemTagToRefund.IsValid() && Instigator
				&& UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableDemolishRefundOrDrop)
			{
				if (TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this))
				{
					InvAdapter->GrantItem(Instigator, SeedItemTagToRefund, 1);
				}
			}

			RemovePlantData(AttachedId);
		}
	}

	RemoveSoilData(RemovedProviderId);
	// 注：SnapRegistry 上 Provider 的注销已由 SnapProviderComponent::EndPlay 完成（Soil Actor destroy 时）。
}

// ==================== Day tick ====================

bool UHBF_FarmingSubsystem::HasAuthority() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const ENetMode NetMode = World->GetNetMode();
	return NetMode == NM_Standalone || NetMode == NM_DedicatedServer || NetMode == NM_ListenServer;
}

void UHBF_FarmingSubsystem::AdvanceDay(int32 Days)
{
	// 沿用当前缓存季节（未设置时默认为 Spring），避免管理台切换季节后再单步推进天数时把季节重置回春季
	AdvanceDayWithSeason(Days, CachedCurrentSeason);
}

void UHBF_FarmingSubsystem::AdvanceDayWithSeason(int32 Days, EHBF_Season CurrentSeason)
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.Farming.bEnableFarmingSystem) return;
	if (Days <= 0 || !HasAuthority()) return;

	CachedCurrentSeason = CurrentSeason;

	// ============================================================
	// 重要：本函数采用「两阶段」实现 —— 先纯遍历容器收集数据，
	// 再在迭代外部批量调用 ServerUpdateVariant。原因：ServerUpdateVariant 链式触发
	// OnItemChanged → ActorLayoutRenderer.UpdateActorForItem → SyncPlantDataFromRenderedItem
	// → SetPlantData 改 PlantInstances，可能在迭代时破坏 BitArray 触发崩溃。
	// 同理，蔓延产果 / 野生生成会调 Authority 往布局里塞新对象（进而回写 PlantInstances），
	// 也必须放在迭代之后。
	// ============================================================

	struct FPendingVariantUpdate
	{
		FParcelId Parcel;
		FPlacedObjectId ObjectId;
		int32 NewVariantBits = 0;
	};
	TArray<FPendingVariantUpdate> PendingSoilDryUpdates;
	TArray<FPendingVariantUpdate> PendingPlantStageUpdates;
	PendingSoilDryUpdates.Reserve(SoilStates.Num());
	PendingPlantStageUpdates.Reserve(PlantInstances.Num());

	// 记录初始阶段，用于在循环结束后比较阶段/收获状态是否发生变化
	struct FPlantInitialSnapshot
	{
		int32 Stage = 0;
		bool bReadyToHarvest = false;
		bool bDead = false;
	};
	TMap<FGuid, FPlantInitialSnapshot> InitialSnapshots;
	InitialSnapshots.Reserve(PlantInstances.Num());
	for (const TPair<FGuid, FHBF_PlantInstanceData>& Pair : PlantInstances)
	{
		const FHBF_PlantInstanceData& Plant = Pair.Value;
		const UHBF_PlantAssetDefinition* PlantDef = GetPlantDefinitionByAssetId(Plant.AssetId);
		const int32 GrowthDays = PlantDef ? FMath::Max(1, PlantDef->GrowthDaysPerStage) : 1;
		const int32 NumStages = PlantDef ? FMath::Max(1, PlantDef->NumGrowthStages) : 1;
		const int32 InitStage = FMath::Clamp(Plant.DaysGrown / GrowthDays, 0, NumStages - 1);
		InitialSnapshots.Add(Pair.Key, { InitStage, Plant.bIsReadyToHarvest, Plant.bIsDead });
	}

	// 记录哪些 Soil 在本次多日模拟前是湿润或施肥的，以便模拟结束后同步变体与视觉/RuntimeState
	struct FInitialSoilVisualSnapshot
	{
		bool bIsWatered = false;
		FGameplayTag ActiveFertilizerTag;
		int32 FertilizerDaysRemaining = 0;
	};
	TMap<FGuid, FInitialSoilVisualSnapshot> InitialSoilSnapshots;
	InitialSoilSnapshots.Reserve(SoilStates.Num());
	TSet<FGuid> SoilsToDryVariant;
	for (const TPair<FGuid, FHBF_SoilData>& Pair : SoilStates)
	{
		InitialSoilSnapshots.Add(Pair.Key, FInitialSoilVisualSnapshot{
			Pair.Value.bIsWatered,
			Pair.Value.ActiveFertilizerTag,
			Pair.Value.FertilizerDaysRemaining
		});
		if (Pair.Value.bIsWatered && Pair.Value.OwningObjectId.IsValid())
		{
			SoilsToDryVariant.Add(Pair.Key);
		}
	}

	int32 GrownCount = 0;
	int32 SeasonKilledCount = 0;
	int32 DroughtKilledCount = 0;
	TArray<FPlacedObjectId> StemsReadyToSpread;

	// 逐日递进模拟 (P1 架构修复)：
	// 每一天：
	// 1. 读取当日 Soil 的浇水与肥料状态
	// 2. 作物进行当日的生长判定：
	//    - 季节判定
	//    - 浇水判定（若需水且未浇水，则当日缺水天数+1，超过上限则枯死）
	//    - 肥料加成（仅当日仍在有效期内的肥料提供当日加成）
	//    - 生长天数累加与溢出处理：幼苗在当日达到成熟时，当日由于肥料加成或后续天数带来的多余有效生长天数
	//      正确溢出并累加进 DaysSinceLastHarvest（果树/可再生作物/蔓延作物）
	// 3. 当日结束：Soil 干燥（bIsWatered=false），肥料剩余天数递减
	for (int32 DayStep = 0; DayStep < Days; ++DayStep)
	{
		// 快照本日 Soil 上下文
		struct FSoilDayStepContext
		{
			bool bWatered = false;
			bool bIsOutdoor = true;
			const FHBF_FertilizerEffect* Fertilizer = nullptr;
		};
		TMap<FGuid, FSoilDayStepContext> SoilStepContexts;
		SoilStepContexts.Reserve(SoilStates.Num());
		for (const TPair<FGuid, FHBF_SoilData>& Pair : SoilStates)
		{
			FSoilDayStepContext Context;
			Context.bWatered = Pair.Value.bIsWatered;
			Context.bIsOutdoor = Pair.Value.bIsOutdoor;
			if (ActiveConfig.Farming.bEnableFertilizerSystem && ActiveRegistry && Pair.Value.FertilizerDaysRemaining > 0)
			{
				Context.Fertilizer = ActiveRegistry->FindFertilizerEffect(Pair.Value.ActiveFertilizerTag);
			}
			SoilStepContexts.Add(Pair.Key, Context);
		}

		// 模拟每株植物当日状态
		for (TPair<FGuid, FHBF_PlantInstanceData>& Pair : PlantInstances)
		{
			FHBF_PlantInstanceData& Plant = Pair.Value;
			if (Plant.bIsDead) continue;

			const UHBF_PlantAssetDefinition* PlantDef = GetPlantDefinitionByAssetId(Plant.AssetId);
			if (!PlantDef) continue;

			const int32 MatureDays = PlantDef->GetDaysToMature();

			auto KillPlant = [&Plant]()
			{
				Plant.bIsDead = true;
				Plant.bIsReadyToHarvest = false;
			};

			// ---- 季节检查 ----
			const FSoilDayStepContext* SoilContext = SoilStepContexts.Find(Plant.OwningProviderId);
			const bool bIsIndoor = (SoilContext && !SoilContext->bIsOutdoor);
			if (ActiveConfig.Farming.bEnableSeasonalRestrictions && !bIsIndoor && !PlantDef->CanGrowInSeason(CurrentSeason))
			{
				switch (PlantDef->OutOfSeasonBehavior)
				{
				case EHBF_OutOfSeasonBehavior::Die:
					KillPlant();
					++SeasonKilledCount;
					continue;
				case EHBF_OutOfSeasonBehavior::StopGrowing:
					continue; // 跳过本日生长
				case EHBF_OutOfSeasonBehavior::Unaffected:
					break; // 继续正常生长
				}
			}

			// ---- 浇水检查 ----
			if (PlantDef->bRequiresWater)
			{
				if (!SoilContext || !SoilContext->bWatered)
				{
					Plant.DaysWithoutWater += 1;
					if (ActiveConfig.Farming.bEnableDroughtWither && PlantDef->MaxDaysWithoutWater > 0 && Plant.DaysWithoutWater >= PlantDef->MaxDaysWithoutWater)
					{
						KillPlant();
						++DroughtKilledCount;
					}
					continue; // 缺水本日不生长
				}
				Plant.DaysWithoutWater = 0;
			}

			// ---- 肥料加速与全局生长倍率：把「当日有效生长天数」计算出来 ----
			int32 EffectiveGrowthToday = 1;
			if (ActiveConfig.Farming.bEnableFertilizerSystem && PlantDef->bCanBeFertilized && SoilContext && SoilContext->Fertilizer)
			{
				EffectiveGrowthToday += FMath::Max(0, SoilContext->Fertilizer->BonusGrowthDaysPerDay);
			}
			EffectiveGrowthToday = FMath::Max(0, FMath::RoundToInt(static_cast<float>(EffectiveGrowthToday) * FMath::Max(0.0f, ActiveConfig.Farming.GlobalGrowthSpeedScale)));
			if (EffectiveGrowthToday <= 0) continue;

			// ---- 按类型处理生长与溢出天数 ----
			switch (PlantDef->CropCategory)
			{
			case EHBF_CropCategory::Basic:
			{
				Plant.DaysGrown = FMath::Min(Plant.DaysGrown + EffectiveGrowthToday, MatureDays);
				break;
			}
			case EHBF_CropCategory::Regrowable:
			case EHBF_CropCategory::Wild:
			{
				if (Plant.HarvestCount == 0)
				{
					const int32 NeededToMature = FMath::Max(0, MatureDays - Plant.DaysGrown);
					const int32 GrowthApplied = FMath::Min(EffectiveGrowthToday, NeededToMature);
					Plant.DaysGrown += GrowthApplied;
					// 首次成熟前若有多余天数，由于尚未收获，不需要计入 DaysSinceLastHarvest
				}
				else
				{
					Plant.DaysGrown = FMath::Min(Plant.DaysGrown + EffectiveGrowthToday, MatureDays);
					Plant.DaysSinceLastHarvest += EffectiveGrowthToday;
				}
				break;
			}
			case EHBF_CropCategory::FruitTree:
			{
				const bool bCanProduceFruit = !ActiveConfig.Farming.bEnableSeasonalRestrictions
					|| PlantDef->CanProduceFruitInSeason(CurrentSeason);
				if (Plant.DaysGrown < MatureDays)
				{
					const int32 NeededToMature = FMath::Max(0, MatureDays - Plant.DaysGrown);
					const int32 GrowthApplied = FMath::Min(EffectiveGrowthToday, NeededToMature);
					Plant.DaysGrown += GrowthApplied;
					const int32 OverflowDays = EffectiveGrowthToday - GrowthApplied;
					if (OverflowDays > 0 && bCanProduceFruit)
					{
						Plant.DaysSinceLastHarvest += OverflowDays;
					}
				}
				else if (bCanProduceFruit)
				{
					Plant.DaysSinceLastHarvest += EffectiveGrowthToday;
				}
				break;
			}
			case EHBF_CropCategory::Spreading:
			{
				if (Plant.DaysGrown < MatureDays)
				{
					const int32 NeededToMature = FMath::Max(0, MatureDays - Plant.DaysGrown);
					const int32 GrowthApplied = FMath::Min(EffectiveGrowthToday, NeededToMature);
					Plant.DaysGrown += GrowthApplied;
					const int32 OverflowDays = EffectiveGrowthToday - GrowthApplied;
					if (OverflowDays > 0)
					{
						Plant.DaysSinceLastHarvest += OverflowDays;
						if (Plant.DaysSinceLastHarvest >= FMath::Max(1, PlantDef->SpreadIntervalDays) && Plant.OwningObjectId.IsValid())
						{
							StemsReadyToSpread.AddUnique(Plant.OwningObjectId);
						}
					}
				}
				else
				{
					Plant.DaysSinceLastHarvest += EffectiveGrowthToday;
					if (Plant.DaysSinceLastHarvest >= FMath::Max(1, PlantDef->SpreadIntervalDays) && Plant.OwningObjectId.IsValid())
					{
						StemsReadyToSpread.AddUnique(Plant.OwningObjectId);
					}
				}
				break;
			}
			}

			++GrownCount;
		}

		// 本日结束：土壤浇水重置为干燥（若保水肥生效则保持湿润），肥料剩余天数递减 1
		for (TPair<FGuid, FHBF_SoilData>& Pair : SoilStates)
		{
			FHBF_SoilData& Soil = Pair.Value;
			const FSoilDayStepContext* StepCtx = SoilStepContexts.Find(Pair.Key);
			const bool bKeepWet = StepCtx && StepCtx->Fertilizer && StepCtx->Fertilizer->bRetainWater;
			if (!bKeepWet)
			{
				Soil.bIsWatered = false;
			}
			if (Soil.FertilizerDaysRemaining > 0)
			{
				Soil.FertilizerDaysRemaining = FMath::Max(0, Soil.FertilizerDaysRemaining - 1);
				if (Soil.FertilizerDaysRemaining == 0)
				{
					Soil.ActiveFertilizerTag = FGameplayTag();
				}
			}
		}
	}

	// 收集 Soil 干燥的 Variant 更新与视觉状态同步列表
	for (const FGuid& SoilId : SoilsToDryVariant)
	{
		if (const FHBF_SoilData* Soil = SoilStates.Find(SoilId); Soil && !Soil->bIsWatered)
		{
			FPendingVariantUpdate U;
			U.Parcel = Soil->OwningParcel;
			U.ObjectId = Soil->OwningObjectId;
			U.NewVariantBits = Soil->DryVariantBits;
			PendingSoilDryUpdates.Add(MoveTemp(U));
		}
	}
	TArray<FGuid> SoilsToSyncRuntime;
	for (const TPair<FGuid, FInitialSoilVisualSnapshot>& Pair : InitialSoilSnapshots)
	{
		const FHBF_SoilData* Soil = SoilStates.Find(Pair.Key);
		if (!Soil) continue;
		const bool bChanged = (Soil->bIsWatered != Pair.Value.bIsWatered)
			|| (Soil->FertilizerDaysRemaining != Pair.Value.FertilizerDaysRemaining)
			|| !Soil->ActiveFertilizerTag.MatchesTagExact(Pair.Value.ActiveFertilizerTag);
		if (bChanged)
		{
			SoilsToSyncRuntime.Add(Pair.Key);
		}
	}

	// 收集 Plant 状态变化与可收获状态
	for (TPair<FGuid, FHBF_PlantInstanceData>& Pair : PlantInstances)
	{
		FHBF_PlantInstanceData& Plant = Pair.Value;
		const UHBF_PlantAssetDefinition* PlantDef = GetPlantDefinitionByAssetId(Plant.AssetId);
		if (!PlantDef) continue;

		const int32 GrowthDays = FMath::Max(1, PlantDef->GrowthDaysPerStage);
		const int32 NumStages = FMath::Max(1, PlantDef->NumGrowthStages);
		const int32 MatureDays = PlantDef->GetDaysToMature();
		const int32 FinalStage = FMath::Clamp(Plant.DaysGrown / GrowthDays, 0, NumStages - 1);

		bool bReadyToHarvest = false;
		if (!Plant.bIsDead && (PlantDef->MaxHarvestCount <= 0 || Plant.HarvestCount < PlantDef->MaxHarvestCount))
		{
			switch (PlantDef->CropCategory)
			{
			case EHBF_CropCategory::Basic:
				bReadyToHarvest = (Plant.DaysGrown >= MatureDays);
				break;
			case EHBF_CropCategory::Regrowable:
			case EHBF_CropCategory::Wild:
				bReadyToHarvest = (Plant.HarvestCount == 0) ? (Plant.DaysGrown >= MatureDays) : (Plant.DaysSinceLastHarvest >= PlantDef->GetRegrowDaysToMature());
				break;
			case EHBF_CropCategory::FruitTree:
				bReadyToHarvest = (Plant.DaysGrown >= MatureDays)
					&& (!ActiveConfig.Farming.bEnableSeasonalRestrictions || PlantDef->CanProduceFruitInSeason(CurrentSeason))
					&& (Plant.DaysSinceLastHarvest >= FMath::Max(1, PlantDef->FruitProductionIntervalDays));
				break;
			case EHBF_CropCategory::Spreading:
				bReadyToHarvest = false;
				break;
			}
		}

		Plant.bIsReadyToHarvest = bReadyToHarvest;

		const FPlantInitialSnapshot* InitSnap = InitialSnapshots.Find(Pair.Key);
		const bool bStageChanged = !InitSnap || (InitSnap->Stage != FinalStage);
		const bool bHarvestChanged = !InitSnap || (InitSnap->bReadyToHarvest != bReadyToHarvest);
		const bool bDeadChanged = !InitSnap || (InitSnap->bDead != Plant.bIsDead);

		if ((bStageChanged || bHarvestChanged || bDeadChanged) && Plant.OwningObjectId.IsValid())
		{
			FPendingVariantUpdate U;
			U.Parcel = Plant.OwningParcel;
			U.ObjectId = Plant.OwningObjectId;
			const int32 PackedStage = (Plant.bIsDead && PlantDef && PlantDef->DeadVariantBits >= 0) ? PlantDef->DeadVariantBits : FinalStage;
			U.NewVariantBits = HBF_CropVariantFlags::Pack(PackedStage, bReadyToHarvest, Plant.bIsDead, CurrentSeason);
			PendingPlantStageUpdates.Add(MoveTemp(U));
		}
	}

	// 4) 迭代外批量发出 ServerUpdateVariant。
	auto FlushVariantUpdates = [this](const TArray<FPendingVariantUpdate>& Updates)
	{
		for (const FPendingVariantUpdate& U : Updates)
		{
			bool bHandledByRepComp = false;
			if (UHB_BuildReplicationComponent* RepComp = ResolveReplicationComponentForParcel(U.Parcel))
			{
				if (RepComp->GetOwner() && RepComp->GetOwner()->HasAuthority())
				{
					bHandledByRepComp = RepComp->ServerUpdateVariant(U.ObjectId, U.NewVariantBits);
				}
			}

			if (!bHandledByRepComp)
			{
				// 展厅土壤或独立作物 fallback：通过 UHB_LayoutPresentationSubsystem 或 Object 查找并直接更新 Actor 变体
				if (UWorld* World = GetWorld())
				{
					AActor* TargetActor = nullptr;
					if (UHB_LayoutPresentationSubsystem* PresentationSub = World->GetSubsystem<UHB_LayoutPresentationSubsystem>())
					{
						TargetActor = PresentationSub->FindHandle(U.ObjectId).SpawnedActor.Get();
					}
					if (!TargetActor && World->PersistentLevel)
					{
						for (AActor* Actor : World->PersistentLevel->Actors)
						{
							if (AHB_PlacedActorBase* Placed = Cast<AHB_PlacedActorBase>(Actor))
							{
								if (Placed->GetPlacedObjectId() == U.ObjectId.Value)
								{
									TargetActor = Placed;
									break;
								}
							}
						}
					}
					if (!TargetActor)
					{
						for (TActorIterator<AHB_PlacedActorBase> It(World, AHB_PlacedActorBase::StaticClass(), EActorIteratorFlags::AllActors); It; ++It)
						{
							if (It->GetPlacedObjectId() == U.ObjectId.Value)
							{
								TargetActor = *It;
								break;
							}
						}
					}
					if (TargetActor)
					{
						if (AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(TargetActor))
						{
							PlacedBase->OnVariantChanged_Implementation(U.NewVariantBits);
						}
						else if (TargetActor->GetClass()->ImplementsInterface(UHB_PlacedActorInterface::StaticClass()))
						{
							IHB_PlacedActorInterface::Execute_OnVariantChanged(TargetActor, U.NewVariantBits);
						}
					}
				}
			}
		}
	};
	FlushVariantUpdates(PendingSoilDryUpdates);
	FlushVariantUpdates(PendingPlantStageUpdates);
	for (const FGuid& SoilId : SoilsToSyncRuntime)
	{
		SyncSoilVisualStateToWorld(SoilId);
	}

	// 5) 迭代外执行会修改 PlantInstances 的操作。
	if (ActiveConfig.Farming.bEnableCropSpreading) ProcessSpreadRequests(StemsReadyToSpread);
	if (ActiveConfig.Farming.bEnableWildCropSpawn) ProcessWildSpawn(Days, CurrentSeason);

	LastProcessedTimeVersion.DayIndex += Days;
	LastProcessedTimeVersion.Season = CurrentSeason;
	bHasProcessedAnyTimeVersion = true;

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("HBF_FarmingSubsystem::AdvanceDayWithSeason days=%d season=%d (new DayIndex=%d) plants_grown=%d season_killed=%d drought_killed=%d soils=%d soilDryFlush=%d plantStageFlush=%d spreadStems=%d"),
		Days, static_cast<int32>(CurrentSeason), LastProcessedTimeVersion.DayIndex, GrownCount, SeasonKilledCount, DroughtKilledCount,
		SoilStates.Num(), PendingSoilDryUpdates.Num(), PendingPlantStageUpdates.Num(), StemsReadyToSpread.Num());

	OnDayAdvancedNative.Broadcast(Days);
}

// ==================== 系统生成（蔓延 / 野生） ====================

FPlacedObjectId UHBF_FarmingSubsystem::SystemSpawnPlantAtSocket(
	const FHB_SnapSocketHandle& SocketHandle,
	UHBF_PlantAssetDefinition* PlantDef,
	const FPlacedObjectId& ParentStemObjectId)
{
	UHB_SnapRegistry* SnapRegistry = GetSnapRegistry();
	UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this);
	if (!SnapRegistry || !Authority || !PlantDef || !SocketHandle.IsValid())
	{
		return FPlacedObjectId();
	}

	FTransform SocketWorld;
	if (!SnapRegistry->GetSocketWorldTransform(SocketHandle, SocketWorld))
	{
		return FPlacedObjectId();
	}

	const FParcelId ParcelId = ResolveParcelForProvider(SocketHandle.ProviderId);
	if (!ParcelId.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Verbose,
			TEXT("[HBF] SystemSpawn skipped: provider %s does not belong to any parcel."),
			*SocketHandle.ProviderId.ToString(EGuidFormats::DigitsWithHyphensInBraces));
		return FPlacedObjectId();
	}

	const int32 MatureStage = FMath::Max(0, FMath::Max(1, PlantDef->NumGrowthStages) - 1);
	const bool bSpawnReady = (PlantDef->CropCategory != EHBF_CropCategory::Spreading);
	const int32 PackedVariant = HBF_CropVariantFlags::Pack(MatureStage, bSpawnReady, /*bDead=*/ false, CachedCurrentSeason);

	FBuildAuthorityPlacementRequest Request;
	Request.ParcelId = ParcelId;
	Request.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Request.AssetId = PlantDef->GetPrimaryAssetId();
	Request.RequestedTransform.Location = SocketWorld.GetLocation();
	Request.RequestedTransform.Rotation = SocketWorld.Rotator();
	Request.RequestedTransform.Scale3D = FVector::OneVector;
	Request.VariantBits = PackedVariant;
	Request.AttachedSocketHandle = SocketHandle;

	int32 OutServerRevision = 0;
	const FBuildResult Result = Authority->TryApplySystemPlacement(Request, OutServerRevision);
	if (!Result.bSuccess)
	{
		UE_LOG(LogHomelandBuilder, Verbose,
			TEXT("[HBF] SystemSpawn rejected for asset %s on provider %s (result=%d)."),
			*Request.AssetId.ToString(),
			*SocketHandle.ProviderId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
			static_cast<int32>(Result.ValidationResult));
		return FPlacedObjectId();
	}

	// HandleAuthorityPlacementCommitted 已经建好了 PlantData 并占用了 socket；
	// 这里只补写系统生成特有的字段，并把生长进度设成「一放上去就成熟」。
	FHBF_PlantInstanceData PlantData;
	if (!GetPlantData(Request.ObjectId, PlantData))
	{
		// 放置成功但 PlantData 没建立（例如 socket 反查失败）—— 兜底补写并占用 socket。
		SnapRegistry->OccupySocket(SocketHandle, Request.ObjectId);
		PlantData.OwningObjectId = Request.ObjectId;
		PlantData.OwningParcel = ParcelId;
		PlantData.AssetId = Request.AssetId;
		PlantData.OwningProviderId = SocketHandle.ProviderId;
	}
	PlantData.bSystemSpawned = true;
	PlantData.ParentStemObjectId = ParentStemObjectId;
	PlantData.DaysGrown = PlantDef->GetDaysToMature();
	PlantData.bIsReadyToHarvest = bSpawnReady;
	SetPlantData(Request.ObjectId, PlantData);

	return Request.ObjectId;
}

void UHBF_FarmingSubsystem::ProcessSpreadRequests(const TArray<FPlacedObjectId>& StemIds)
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).Farming.bEnableCropSpreading) return;
	if (StemIds.Num() == 0) return;
	UHB_SnapRegistry* SnapRegistry = GetSnapRegistry();
	if (!SnapRegistry) return;

	for (const FPlacedObjectId& StemId : StemIds)
	{
		FHBF_PlantInstanceData StemData;
		if (!GetPlantData(StemId, StemData) || StemData.bIsDead) continue;

		UHBF_PlantAssetDefinition* StemDef = GetPlantDefinitionByAssetId(StemData.AssetId);
		if (!StemDef || StemDef->CropCategory != EHBF_CropCategory::Spreading) continue;

		UHBF_PlantAssetDefinition* FruitDef = StemDef->SpreadFruitDefinition.LoadSynchronous();
		if (!FruitDef)
		{
			UE_LOG(LogHomelandBuilder, Warning,
				TEXT("[HBF] Spreading crop %s has no SpreadFruitDefinition; no fruit will ever be produced."),
				*StemDef->GetName());
			continue;
		}

		// 当前这根梗已经挂着几个果实？
		int32 AliveFruits = 0;
		for (const TPair<FGuid, FHBF_PlantInstanceData>& Pair : PlantInstances)
		{
			if (Pair.Value.ParentStemObjectId.IsValid() && Pair.Value.ParentStemObjectId.Value == StemId.Value)
			{
				++AliveFruits;
			}
		}

		const int32 MaxFruits = FMath::Max(1, StemDef->MaxSimultaneousFruits);
		const int32 SpreadInterval = FMath::Max(1, StemDef->SpreadIntervalDays);
		if (AliveFruits >= MaxFruits) continue; // 果实已满，计时器保持满值，等玩家摘走后下一天立刻再产

		const FGameplayTag SurfaceTag = StemDef->SpreadSurfaceCategoryTag.IsValid()
			? StemDef->SpreadSurfaceCategoryTag
			: HB_Tags::Surface::Soil;

		// 搜索中心 = 梗所在基座（Soil）的世界位置。解析不到就跳过，绝不能退化成以世界原点为中心搜索。
		FVector SearchCenter = FVector::ZeroVector;
		if (const AActor* StemProviderActor = SnapRegistry->GetProviderOwnerActor(StemData.OwningProviderId))
		{
			SearchCenter = StemProviderActor->GetActorLocation();
		}
		else
		{
			FTransform ProviderTransform;
			if (SnapRegistry->TryGetProviderTransform(StemData.OwningProviderId, ProviderTransform))
			{
				SearchCenter = ProviderTransform.GetLocation();
			}
			else
			{
				UE_LOG(LogHomelandBuilder, Verbose,
					TEXT("[HBF] Spreading crop %s: provider transform unavailable, skipping this tick."),
					*StemId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces));
				continue;
			}
		}

		// 多日推进溢出处理：只要累计天数 >= SpreadInterval 且未达上限，循环生成并按周期扣减（保留余数天数）
		int32 SpawnedThisTick = 0;
		while (StemData.DaysSinceLastHarvest >= SpreadInterval && AliveFruits < MaxFruits)
		{
			TArray<FHB_SnapSocketHandle> FreeSockets;
			SnapRegistry->QueryFreeSockets(
				SurfaceTag,
				EHB_AttachDirection::Down,
				SearchCenter,
				FMath::Max(1.f, StemDef->SpreadSearchRadius),
				FreeSockets);

			// 仅限梗所在地皮内蔓延，严禁越界长入他人地皮或温室
			if (StemData.OwningParcel.IsValid())
			{
				FreeSockets.RemoveAll([this, &StemData](const FHB_SnapSocketHandle& Handle)
				{
					return ResolveParcelForProvider(Handle.ProviderId) != StemData.OwningParcel;
				});
			}
			if (FreeSockets.Num() == 0) break; // 周围没地方了，保持计时器满值

			// 确定性决胜排序 (ProviderId, SocketIndex)，消除 TMap 哈希桶顺序分叉
			FreeSockets.Sort([](const FHB_SnapSocketHandle& A, const FHB_SnapSocketHandle& B)
			{
				if (A.ProviderId != B.ProviderId) return A.ProviderId < B.ProviderId;
				return A.SocketIndex < B.SocketIndex;
			});

			const uint32 StemSeed = HashCombine(
				HashCombine(HashCombine(GetTypeHash(FarmWorldSeed), GetTypeHash(LastProcessedTimeVersion.DayIndex)), GetTypeHash(StemId.Value)),
				GetTypeHash(SpawnedThisTick));
			FRandomStream SpreadStream(static_cast<int32>(StemSeed & 0x7FFFFFFF));
			const FHB_SnapSocketHandle Chosen = FreeSockets[SpreadStream.RandHelper(FreeSockets.Num())];
			const FPlacedObjectId SpawnedFruit = SystemSpawnPlantAtSocket(Chosen, FruitDef, StemId);
			if (!SpawnedFruit.IsValid()) break;

			++AliveFruits;
			++SpawnedThisTick;

			// 产果成功 → 按 SpreadInterval 扣减计时器，保留多日推进溢出余数
			if (GetPlantData(StemId, StemData))
			{
				StemData.DaysSinceLastHarvest = FMath::Max(0, StemData.DaysSinceLastHarvest - SpreadInterval);
				StemData.HarvestCount++;
				SetPlantData(StemId, StemData);
			}
			else
			{
				break;
			}

			UE_LOG(LogHomelandBuilder, Log,
				TEXT("[HBF] Spreading crop %s produced fruit %s (alive fruits now %d, remainingDays=%d)."),
				*StemId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
				*SpawnedFruit.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
				AliveFruits,
				StemData.DaysSinceLastHarvest);
		}
	}
}

void UHBF_FarmingSubsystem::ProcessWildSpawn(int32 Days, EHBF_Season CurrentSeason)
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.Farming.bEnableWildCropSpawn) return;
	if (!ActiveRegistry || ActiveRegistry->WildSpawnRules.Num() == 0) return;
	UHB_SnapRegistry* SnapRegistry = GetSnapRegistry();
	if (!SnapRegistry) return;

	for (int32 RuleIndex = 0; RuleIndex < ActiveRegistry->WildSpawnRules.Num(); ++RuleIndex)
	{
		const FHBF_WildSpawnRule& Rule = ActiveRegistry->WildSpawnRules[RuleIndex];
		if (Rule.PlantDefinition.IsNull()) continue;

		// 季节过滤（0 = 全季节；受 bEnableSeasonalRestrictions 开关控制）
		if (ActiveConfig.Farming.bEnableSeasonalRestrictions
			&& Rule.SpawnSeasons != 0
			&& (Rule.SpawnSeasons & (1 << static_cast<uint8>(CurrentSeason))) == 0)
		{
			continue;
		}

		UHBF_PlantAssetDefinition* PlantDef = Rule.PlantDefinition.LoadSynchronous();
		if (!PlantDef) continue;
		const FPrimaryAssetId RuleAssetId = PlantDef->GetPrimaryAssetId();

		// 当前这条规则已经有多少株活着？
		int32 AliveCount = 0;
		for (const TPair<FGuid, FHBF_PlantInstanceData>& Pair : PlantInstances)
		{
			if (!Pair.Value.bIsDead && Pair.Value.AssetId == RuleAssetId)
			{
				++AliveCount;
			}
		}
		const int32 MaxAlive = Rule.MaxAlive > 0 ? Rule.MaxAlive : MAX_int32;
		if (AliveCount >= MaxAlive) continue;

		// 推进多天时按天独立判定，但一次 AdvanceDay 最多补到上限为止。
		const float EffectiveSpawnChance = FMath::Clamp(Rule.DailySpawnChance, 0.0f, 1.0f);
		if (EffectiveSpawnChance <= 0.0f) continue;

		int32 SpawnsThisTick = 0;
		for (int32 DayOffset = 0; DayOffset < Days && (AliveCount + SpawnsThisTick) < MaxAlive; ++DayOffset)
		{
			const int32 EffectiveDay = LastProcessedTimeVersion.DayIndex + DayOffset;
			const uint32 DaySeed = HashCombine(HashCombine(GetTypeHash(FarmWorldSeed), GetTypeHash(EffectiveDay)), GetTypeHash(RuleIndex));
			FRandomStream DayStream(static_cast<int32>(DaySeed & 0x7FFFFFFF));
			if (EffectiveSpawnChance < 1.0f && DayStream.FRand() >= EffectiveSpawnChance)
			{
				continue;
			}
			++SpawnsThisTick;
		}
		if (SpawnsThisTick == 0) continue;

		const FGameplayTag SurfaceTag = Rule.SurfaceCategoryTag.IsValid()
			? Rule.SurfaceCategoryTag
			: HB_Tags::Surface::Soil;

		TArray<FHB_SnapSocketHandle> FreeSockets;
		SnapRegistry->QueryFreeSockets(
			SurfaceTag,
			EHB_AttachDirection::Down,
			FVector::ZeroVector,
			/*Radius*/ -1.f, // 不限距离：野生作物可以长在世界任何注册的对应表面上
			FreeSockets);
		if (FreeSockets.Num() == 0) continue;

		// 仅对默认 Surface.Soil 规则按野生偏好土壤过滤，避免自定义野生表面被阻断
		if (SurfaceTag.MatchesTagExact(HB_Tags::Surface::Soil) && HasAnyWildPreferredSoil())
		{
			FreeSockets.RemoveAll([this](const FHB_SnapSocketHandle& Handle)
			{
				return !IsSoilWildSpawnPreferred(Handle.ProviderId);
			});
			if (FreeSockets.Num() == 0) continue;
		}

		// 确定性决胜排序 (ProviderId, SocketIndex)，保证跨运行随机选取一致
		FreeSockets.Sort([](const FHB_SnapSocketHandle& A, const FHB_SnapSocketHandle& B)
		{
			if (A.ProviderId != B.ProviderId) return A.ProviderId < B.ProviderId;
			return A.SocketIndex < B.SocketIndex;
		});

		for (int32 SpawnIndex = 0; SpawnIndex < SpawnsThisTick && FreeSockets.Num() > 0; ++SpawnIndex)
		{
			const uint32 PickSeed = HashCombine(HashCombine(HashCombine(GetTypeHash(FarmWorldSeed), GetTypeHash(LastProcessedTimeVersion.DayIndex)), GetTypeHash(RuleIndex)), GetTypeHash(SpawnIndex));
			FRandomStream PickStream(static_cast<int32>(PickSeed & 0x7FFFFFFF));
			const int32 PickIndex = PickStream.RandHelper(FreeSockets.Num());
			const FHB_SnapSocketHandle Chosen = FreeSockets[PickIndex];
			FreeSockets.RemoveAt(PickIndex);

			const FPlacedObjectId Spawned = SystemSpawnPlantAtSocket(Chosen, PlantDef, FPlacedObjectId());
			if (Spawned.IsValid())
			{
				UE_LOG(LogHomelandBuilder, Log,
					TEXT("[HBF] Wild spawn: %s at provider %s."),
					*PlantDef->GetName(),
					*Chosen.ProviderId.ToString(EGuidFormats::DigitsWithHyphensInBraces));
			}
		}
	}
}

void UHBF_FarmingSubsystem::AutoWaterAllSoil()
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.Farming.bEnableFarmingSystem || !ActiveConfig.Farming.bEnableWeatherAutoWatering) return;
	if (!HasAuthority()) return;

	struct FPendingWaterUpdate
	{
		FParcelId Parcel;
		FPlacedObjectId ObjectId;
		int32 WateredBits = 0;
	};
	TArray<FPendingWaterUpdate> PendingUpdates;
	PendingUpdates.Reserve(SoilStates.Num());
	TArray<FGuid> SoilsToSyncRuntime;
	SoilsToSyncRuntime.Reserve(SoilStates.Num());

	for (TPair<FGuid, FHBF_SoilData>& Pair : SoilStates)
	{
		FHBF_SoilData& Soil = Pair.Value;
		if (!Soil.bIsOutdoor)
		{
			continue; // 仅室外 Soil
		}
		if (!Soil.bIsWatered)
		{
			Soil.bIsWatered = true;
			SoilsToSyncRuntime.Add(Pair.Key);
			if (Soil.OwningObjectId.IsValid() && Soil.OwningParcel.IsValid())
			{
				FPendingWaterUpdate U;
				U.Parcel = Soil.OwningParcel;
				U.ObjectId = Soil.OwningObjectId;
				U.WateredBits = Soil.WateredVariantBits;
				PendingUpdates.Add(MoveTemp(U));
			}
		}
	}

	// 批量发出浇水 VariantBits 更新
	for (const FPendingWaterUpdate& U : PendingUpdates)
	{
		bool bHandledByRepComp = false;
		if (UHB_BuildReplicationComponent* RepComp = ResolveReplicationComponentForParcel(U.Parcel))
		{
			if (RepComp->GetOwner() && RepComp->GetOwner()->HasAuthority())
			{
				bHandledByRepComp = RepComp->ServerUpdateVariant(U.ObjectId, U.WateredBits);
			}
		}
		if (!bHandledByRepComp)
		{
			if (UWorld* World = GetWorld())
			{
				for (TActorIterator<AHB_PlacedActorBase> It(World, AHB_PlacedActorBase::StaticClass(), EActorIteratorFlags::AllActors); It; ++It)
				{
					if (It->GetPlacedObjectId() == U.ObjectId.Value)
					{
						It->OnVariantChanged_Implementation(U.WateredBits);
						break;
					}
				}
			}
		}
	}

	for (const FGuid& SoilId : SoilsToSyncRuntime)
	{
		SyncSoilVisualStateToWorld(SoilId);
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("HBF_FarmingSubsystem::AutoWaterAllSoil watered=%d total_soils=%d"),
		PendingUpdates.Num(), SoilStates.Num());
}

void UHBF_FarmingSubsystem::ApplyReplicatedFarmingTimeState(const FHBF_TimeVersion& InTimeVersion, EHBF_Season InSeason)
{
	LastProcessedTimeVersion = InTimeVersion;
	CachedCurrentSeason = InSeason;
	LastProcessedTimeVersion.Season = InSeason;
	bHasProcessedAnyTimeVersion = (InTimeVersion.DayIndex > 0 || InTimeVersion.WeatherVersion > 0 || InSeason != EHBF_Season::Spring);
}

void UHBF_FarmingSubsystem::SyncClientSeasonFromVariantBits(int32 InVariantBits)
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() != NM_Client) return;

	const EHBF_Season UnpackedSeason = HBF_CropVariantFlags::GetSeason(InVariantBits);
	CachedCurrentSeason = UnpackedSeason;
	LastProcessedTimeVersion.Season = UnpackedSeason;
}

bool UHBF_FarmingSubsystem::AdvanceDayWithVersion(const FHBF_TimeVersion& TimeVersion)
{
	if (!HasAuthority()) return false;
	// 必须在提交 LastProcessedTimeVersion 之前检查耕作系统总开关，避免关闭期间吞掉天数
	if (!UHB_DeveloperSettings::GetActiveConfig(this).Farming.bEnableFarmingSystem) return false;

	if (bHasProcessedAnyTimeVersion)
	{
		if (TimeVersion == LastProcessedTimeVersion)
		{
			UE_LOG(LogHomelandBuilder, Log,
				TEXT("[HBF] AdvanceDayWithVersion: TimeVersion (Day %d, Season %d, Weather %d) already processed, skipping (idempotent)."),
				TimeVersion.DayIndex, static_cast<int32>(TimeVersion.Season), TimeVersion.WeatherVersion);
			return false;
		}
		if (TimeVersion.DayIndex < LastProcessedTimeVersion.DayIndex)
		{
			UE_LOG(LogHomelandBuilder, Log,
				TEXT("[HBF] AdvanceDayWithVersion: TimeVersion (Day %d) is outdated (Last Day %d), skipping."),
				TimeVersion.DayIndex, LastProcessedTimeVersion.DayIndex);
			return false;
		}
		if (TimeVersion.DayIndex == LastProcessedTimeVersion.DayIndex)
		{
			// 同日季节或天气版本变更：更新季节与版本状态，不重复推进作物成长天数
			CachedCurrentSeason = TimeVersion.Season;
			LastProcessedTimeVersion = TimeVersion;
			return true;
		}

		const int32 DaysToAdvance = TimeVersion.DayIndex - LastProcessedTimeVersion.DayIndex;
		AdvanceDayWithSeason(DaysToAdvance, TimeVersion.Season);
		LastProcessedTimeVersion = TimeVersion;
		return true;
	}

	const int32 DaysToAdvance = FMath::Max(1, TimeVersion.DayIndex);
	AdvanceDayWithSeason(DaysToAdvance, TimeVersion.Season);
	LastProcessedTimeVersion = TimeVersion;
	bHasProcessedAnyTimeVersion = true;
	return true;
}

TArray<FHBF_HarvestDropResult> UHBF_FarmingSubsystem::CalculateDeterministicYield(
	int64 WorldSeed,
	const FPlacedObjectId& PlantId,
	int32 DayIndex,
	int32 HarvestCount,
	const UHBF_PlantAssetDefinition* PlantDef,
	float YieldMultiplier,
	float BonusDropChance)
{
	TArray<FHBF_HarvestDropResult> Results;
	if (!PlantDef) return Results;

	const int64 CombinedSeed = HashCombine(HashCombine(HashCombine(GetTypeHash(WorldSeed), GetTypeHash(PlantId.Value)), GetTypeHash(DayIndex)), GetTypeHash(HarvestCount));
	FRandomStream Stream(static_cast<int32>(CombinedSeed & 0x7FFFFFFF));

	for (const FHBF_HarvestYield& Yield : PlantDef->HarvestYields)
	{
		if (!Yield.ItemTag.IsValid()) continue;

		const float EffectiveChance = FMath::Clamp(Yield.DropChance + BonusDropChance, 0.0f, 1.0f);
		if (EffectiveChance > 0.0f && (EffectiveChance >= 1.0f || Stream.FRand() < EffectiveChance))
		{
			const int32 MinCount = FMath::Max(0, Yield.MinCount);
			const int32 MaxCount = FMath::Max(MinCount, Yield.MaxCount);
			int32 Quantity = (MinCount == MaxCount) ? MinCount : Stream.RandRange(MinCount, MaxCount);
			if (Quantity <= 0) continue;
			Quantity = FMath::Max(1, FMath::FloorToInt(Quantity * FMath::Max(0.1f, YieldMultiplier)));

			FHBF_HarvestDropResult Drop;
			Drop.ItemTag = Yield.ItemTag;
			Drop.Quantity = Quantity;
			Results.Add(Drop);
		}
	}

	return Results;
}

TArray<FPlacedObjectId> UHBF_FarmingSubsystem::GetPlantsForParcel(const FParcelId& ParcelId) const
{
	if (!ParcelId.IsValid()) return {};
	if (const FHBF_ObjectIdList* Found = PlantsByParcel.Find(ParcelId.Value))
	{
		return Found->ObjectIds;
	}
	return {};
}

TArray<FPlacedObjectId> UHBF_FarmingSubsystem::GetSoilsForParcel(const FParcelId& ParcelId) const
{
	if (!ParcelId.IsValid()) return {};
	if (const FHBF_ObjectIdList* Found = SoilsByParcel.Find(ParcelId.Value))
	{
		return Found->ObjectIds;
	}
	return {};
}

