// Copyright @Cooker Dev

#include "Actors/C_SurvivalWorldActors.h"

#include "Animation/AnimMontage.h"
#include "DrawDebugHelpers.h"
#include "Components/BoxComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/UDSC_HeatSourceComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/C_PlayerController.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interaction/CB_InteractionMotionComponent.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "OakhavenTownModule.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "SmartObjectComponent.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "TimerManager.h"
#include "Types/C_OakhavenTags.h"
#include "Types/EGA_Tags.h"
#include "UObject/ConstructorHelpers.h"

namespace OakhavenSurvivalInternal
{
	static APlayerController* ResolvePC(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (APlayerController* PC = Cast<APlayerController>(Actor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(Actor)) return Cast<APlayerController>(Pawn->GetController());
		if (const APlayerState* PS = Cast<APlayerState>(Actor)) return Cast<APlayerController>(PS->GetOwningController());
		return nullptr;
	}

	static UNI_InventoryBaseComponent* ResolveInv(const AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (UNI_InventoryBaseComponent* Direct = Actor->FindComponentByClass<UNI_InventoryBaseComponent>()) return Direct;
		if (const APawn* Pawn = Cast<APawn>(Actor))
		{
			if (const AController* Ctrl = Pawn->GetController())
			{
				if (UNI_InventoryBaseComponent* CtrlInv = Ctrl->FindComponentByClass<UNI_InventoryBaseComponent>()) return CtrlInv;
			}
			if (const APlayerState* PS = Pawn->GetPlayerState())
			{
				if (UNI_InventoryBaseComponent* PSInv = PS->FindComponentByClass<UNI_InventoryBaseComponent>()) return PSInv;
			}
		}
		return nullptr;
	}

	static void SendToast(AActor* TargetActor, const FText& Message)
	{
		if (APlayerController* PC = ResolvePC(TargetActor))
		{
			if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
			{
				BridgePC->ReceiveBridgeInfoMessage(Message);
			}
		}
	}

	static void SetInstigatorHeldVisualSuppressed(AActor* InstigatorActor, FName Reason, bool bSuppressed)
	{
		if (!IsValid(InstigatorActor)) return;
		AActor* PawnActor = InstigatorActor;
		if (AController* Ctrl = Cast<AController>(InstigatorActor)) PawnActor = Ctrl->GetPawn();
		else if (APlayerState* PS = Cast<APlayerState>(InstigatorActor)) PawnActor = PS->GetPawn();
		if (!IsValid(PawnActor)) return;
		if (UNI_HeldItemVisualComponent* HeldVisual = PawnActor->FindComponentByClass<UNI_HeldItemVisualComponent>())
		{
			HeldVisual->SetHeldItemVisualSuppressedAuthoritative(Reason, bSuppressed);
		}
	}

	static bool DoesActorHoldToolInHotbar(const AActor* InstigatorActor, const FGameplayTag& ToolTag)
	{
		if (!ToolTag.IsValid() || !IsValid(InstigatorActor)) return false;

		const AActor* PawnActor = InstigatorActor;
		if (const AController* Ctrl = Cast<AController>(InstigatorActor))
		{
			PawnActor = Ctrl->GetPawn();
		}
		else if (const APlayerState* PS = Cast<APlayerState>(InstigatorActor))
		{
			PawnActor = PS->GetPawn();
		}

		const UNI_HeldItemVisualComponent* HeldVisual = IsValid(PawnActor)
			? PawnActor->FindComponentByClass<UNI_HeldItemVisualComponent>()
			: nullptr;
		if (IsValid(HeldVisual) && HeldVisual->GetHeldItemTag().MatchesTag(ToolTag)) return true;

		APlayerController* PC = ResolvePC(const_cast<AActor*>(InstigatorActor));
		if (const AC_PlayerController* CookerPC = Cast<AC_PlayerController>(PC))
		{
			if (const UNI_InventoryItem* SelectedItem = CookerPC->GetSelectedHotbarItem())
			{
				if (SelectedItem->GetItemTypeTag().MatchesTag(ToolTag)) return true;
			}
			return false;
		}

		// 玩家严格依据快捷栏手持状态判定；仅对非玩家 NPC 保留背包兜底
		if (IsValid(PC) || IsValid(HeldVisual)) return false;

		const UNI_InventoryBaseComponent* Inv = ResolveInv(InstigatorActor);
		if (!IsValid(Inv)) return false;
		return Inv->HasItemByTag(ToolTag, 1, ENI_InventoryTagMatch::IncludeChildren);
	}

	static void GatherEquivalentItemTags(const FGameplayTag& PrimaryTag, TArray<FGameplayTag>& OutTags)
	{
		OutTags.Reset();
		if (!PrimaryTag.IsValid()) return;
		OutTags.Add(PrimaryTag);

		if (PrimaryTag == OakhavenTags::Item_IronOre) OutTags.AddUnique(OakhavenTags::Item_Ore_Iron.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_Ore_Iron) OutTags.AddUnique(OakhavenTags::Item_IronOre.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_CopperOre) OutTags.AddUnique(OakhavenTags::Item_Ore_Copper.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_Ore_Copper) OutTags.AddUnique(OakhavenTags::Item_CopperOre.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_MagicCrystal) OutTags.AddUnique(OakhavenTags::Item_Ore_Crystal.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_Ore_Crystal) OutTags.AddUnique(OakhavenTags::Item_MagicCrystal.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_Crop_WildBerry) OutTags.AddUnique(OakhavenTags::Item_Berry.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_Berry) OutTags.AddUnique(OakhavenTags::Item_Crop_WildBerry.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_Ingredient_Herbs) OutTags.AddUnique(OakhavenTags::Item_Herb.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_Herb) OutTags.AddUnique(OakhavenTags::Item_Ingredient_Herbs.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_Crop_Apple) OutTags.AddUnique(OakhavenTags::Item_Food_Apple.GetTag());
		else if (PrimaryTag == OakhavenTags::Item_Food_Apple) OutTags.AddUnique(OakhavenTags::Item_Crop_Apple.GetTag());
	}

	static int32 GetCombinedItemCount(const UNI_InventoryBaseComponent* Inv, const FGameplayTag& PrimaryTag)
	{
		if (!IsValid(Inv) || !PrimaryTag.IsValid()) return 0;
		TArray<FGameplayTag> Candidates;
		GatherEquivalentItemTags(PrimaryTag, Candidates);
		int32 Total = 0;
		for (const FGameplayTag& Tag : Candidates)
		{
			Total += Inv->GetItemCountByTag(Tag, ENI_InventoryTagMatch::Exact);
		}
		return Total;
	}

	static bool RemoveCombinedItemCount(UNI_InventoryBaseComponent* Inv, const FGameplayTag& PrimaryTag, int32 NeededCount)
	{
		if (!IsValid(Inv) || !PrimaryTag.IsValid() || NeededCount <= 0) return false;
		if (GetCombinedItemCount(Inv, PrimaryTag) < NeededCount) return false;

		TArray<FGameplayTag> Candidates;
		GatherEquivalentItemTags(PrimaryTag, Candidates);
		int32 Remaining = NeededCount;
		for (const FGameplayTag& Tag : Candidates)
		{
			if (Remaining <= 0) break;
			const int32 Available = Inv->GetItemCountByTag(Tag, ENI_InventoryTagMatch::Exact);
			if (Available <= 0) continue;
			const int32 Take = FMath::Min(Available, Remaining);
			if (Inv->TryRemoveItemByTag(Tag, Take, ENI_InventoryTagMatch::Exact).bSuccess)
			{
				Remaining -= Take;
			}
		}
		return Remaining <= 0;
	}

	static const TCHAR* GetCraftingMontagePathForStation(EC_CraftingStationType StationType)
	{
		switch (StationType)
		{
		case EC_CraftingStationType::OreSmelter:
			return TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_IgniteFire.AM_C_Interact_IgniteFire");
		case EC_CraftingStationType::CampfireGrill:
		case EC_CraftingStationType::WindmillMillstone:
			return TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Cook_StirPot.AM_C_Cook_StirPot");
		case EC_CraftingStationType::CarpenterWorkbench:
		default:
			return TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_HammerRepair.AM_C_Gather_HammerRepair");
		}
	}

	static float ResolveInteractionMontageCommitDelay(
		const TSoftObjectPtr<UAnimMontage>& MontageSoft,
		float MinSeconds = 0.75f,
		float MaxSeconds = 2.2f,
		float FallbackSeconds = 1.1f)
	{
		if (MontageSoft.ToSoftObjectPath().IsValid())
		{
			if (const UAnimMontage* LoadedMontage = MontageSoft.LoadSynchronous())
			{
				const float PlayLen = LoadedMontage->GetPlayLength();
				if (PlayLen > KINDA_SMALL_NUMBER)
				{
					return FMath::Clamp(PlayLen, MinSeconds, MaxSeconds);
				}
			}
		}
		return FMath::Clamp(FallbackSeconds, MinSeconds, MaxSeconds);
	}

	static FC_SurvivalDropEntry MakeDrop(const FGameplayTag& InTag, int32 InMin, int32 InMax, float InChance = 1.0f)
	{
		FC_SurvivalDropEntry Entry;
		Entry.ItemTag = InTag;
		Entry.MinCount = FMath::Max(1, InMin);
		Entry.MaxCount = FMath::Max(Entry.MinCount, InMax);
		Entry.DropChance = FMath::Clamp(InChance, 0.0f, 1.0f);
		return Entry;
	}

	static FC_SurvivalItemAmount MakeAmt(const FGameplayTag& InTag, int32 InCount)
	{
		FC_SurvivalItemAmount Amt;
		Amt.ItemTag = InTag;
		Amt.Count = FMath::Max(1, InCount);
		return Amt;
	}

	static FText GetForageDisplayName(EC_ForageNodeType InType)
	{
		switch (InType)
		{
		case EC_ForageNodeType::WildWheat:        return NSLOCTEXT("OakhavenTown", "ForageWheat", "野生小麦穗");
		case EC_ForageNodeType::WildHerbs:        return NSLOCTEXT("OakhavenTown", "ForageHerbs", "野生草药丛");
		case EC_ForageNodeType::ForestMushroom:   return NSLOCTEXT("OakhavenTown", "ForageMushroom", "森林野菇");
		case EC_ForageNodeType::GlowMushroom:     return NSLOCTEXT("OakhavenTown", "ForageGlowMushroom", "荧光蓝菇");
		case EC_ForageNodeType::CoastalShellfish: return NSLOCTEXT("OakhavenTown", "ForageShellfish", "海岸贝类");
		case EC_ForageNodeType::WildBerry:
		default:                                  return NSLOCTEXT("OakhavenTown", "ForageBerry", "野生浆果丛");
		}
	}

	static const TCHAR* GetForageDefaultMeshPath(EC_ForageNodeType InType)
	{
		switch (InType)
		{
		case EC_ForageNodeType::WildWheat:
			return TEXT("/Game/0_Cooker/OakhavenTown/Meshes/FabPacks/GLB_FarmPlants/farm_plants_models_mobile_game_ready_lowpoly/StaticMeshes/Wheat_Plants_0.Wheat_Plants_0");
		case EC_ForageNodeType::WildHerbs:
			return TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Grass_Flowers_Foliage/Meshes/SM_Fol_Plant_1.SM_Fol_Plant_1");
		case EC_ForageNodeType::ForestMushroom:
			return TEXT("/Game/Stylized_Spruce_Forest/Meshes/Debris/SM_Mushroom_01.SM_Mushroom_01");
		case EC_ForageNodeType::GlowMushroom:
			return TEXT("/Game/StylizedIsland/Mesh/Props/SM_Mushrooms/SM_Stylized_Big_Mushroom_01/SM_Stylized_Big_Mushroom_Mesh/SM_Stylized_Big_Mushroom_01.SM_Stylized_Big_Mushroom_01");
		case EC_ForageNodeType::CoastalShellfish:
			return TEXT("/Game/Fab/Megascans/3D/Coast_African_Seashell_Set_01_yluiajq/Medium/SM_yluiajq_tier_2/StaticMeshes/SM_yluiajq_0.SM_yluiajq_0");
		case EC_ForageNodeType::WildBerry:
		default:
			return TEXT("/Game/Fab/NatureForge_FREE__Stylized_Meadow___Farm_Kit/EA_M_Env_Bush_BerryDome_01a/StaticMeshes/EA_M_Env_Bush_BerryDome_01a.EA_M_Env_Bush_BerryDome_01a");
		}
	}
}

// =================================================================================================
// 1. AC_ForageableNodeActor
// =================================================================================================

AC_ForageableNodeActor::AC_ForageableNodeActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetCullDistanceSquared(FMath::Square(8000.0f));

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	IntactMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("IntactMesh"));
	IntactMesh->SetupAttachment(SceneRoot);
	IntactMesh->SetCollisionProfileName(TEXT("NoCollision"));
	IntactMesh->SetCanEverAffectNavigation(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultBerryFinder(
		TEXT("/Game/Fab/NatureForge_FREE__Stylized_Meadow___Farm_Kit/EA_M_Env_Bush_BerryDome_01a/StaticMeshes/EA_M_Env_Bush_BerryDome_01a.EA_M_Env_Bush_BerryDome_01a"));
	if (DefaultBerryFinder.Succeeded())
	{
		IntactMesh->SetStaticMesh(DefaultBerryFinder.Object);
	}

	GlowLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("GlowLight"));
	GlowLight->SetupAttachment(SceneRoot);
	GlowLight->SetRelativeLocation(FVector(0.0f, 0.0f, 65.0f));
	GlowLight->SetLightColor(FLinearColor(0.22f, 0.72f, 1.0f));
	GlowLight->SetIntensity(1400.0f);
	GlowLight->SetAttenuationRadius(320.0f);
	GlowLight->SetCastShadows(false);
	GlowLight->SetVisibility(false);

	InteractionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionSphere"));
	InteractionSphere->SetupAttachment(SceneRoot);
	InteractionSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 55.0f));
	InteractionSphere->SetSphereRadius(115.0f);
	InteractionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionSphere->SetCanEverAffectNavigation(false);

	ForageInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("ForageInteractable"));
	ForageInteractable->SetupAttachment(SceneRoot);
	ForageInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 90.0f));
	ForageInteractable->InteractableData.DisplayText = NSLOCTEXT("OakhavenTown", "ForagePrompt", "采集野生浆果");
	ForageInteractable->InteractableData.TooltipText = NSLOCTEXT("OakhavenTown", "ForageTip", "采摘野外生存物资（次日自然再生）");
	ForageInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	ForageInteractable->ActionTag = OakhavenTags::Action_Forage;

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("ForageNode");
	SmartObjectAffordance->DisplayName = NSLOCTEXT("OakhavenTown", "ForageSOName", "野外采集点");
	SmartObjectAffordance->InteractableTag = OakhavenTags::Interactable_ForageNode;
	SmartObjectAffordance->SupportedActions = { TEXT("forage"), TEXT("gather"), TEXT("harvest"), TEXT("use") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Standing;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = true;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	SmartObjectAffordance->SlotApproachOffset = FVector(95.0f, 0.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, 180.0f, 0.0f);
	SmartObjectAffordance->DefaultUseDurationSeconds = 2.0f;

	ApplyDefaultDropsAndVisuals(EC_ForageNodeType::WildBerry, false);
}

void AC_ForageableNodeActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AC_ForageableNodeActor, NodeType);
	DOREPLIFETIME(AC_ForageableNodeActor, bIsHarvested);
	DOREPLIFETIME(AC_ForageableNodeActor, bIsForagingInProgress);
}

void AC_ForageableNodeActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (DropTable.IsEmpty()) ApplyDefaultDropsAndVisuals(NodeType, false);
	RefreshVisualAndPrompt();
}

void AC_ForageableNodeActor::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(ForageInteractable))
	{
		ForageInteractable->OnInteract.AddDynamic(this, &AC_ForageableNodeActor::HandleForageInteracted);
	}
	if (DropTable.IsEmpty()) ApplyDefaultDropsAndVisuals(NodeType, false);

	if (HasAuthority())
	{
		if (UUDSC_ControlSubsystem* UDSCSub = UUDSC_ControlSubsystem::Get(this))
		{
			DayAdvancedHandle = UDSCSub->OnDayAdvancedNative.AddUObject(
				this, &AC_ForageableNodeActor::HandleGlobalDayAdvanced);
		}
	}

	RefreshVisualAndPrompt();
}

void AC_ForageableNodeActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingForageTimerHandle);
		if (DayAdvancedHandle.IsValid())
		{
			if (UUDSC_ControlSubsystem* UDSCSub = UUDSC_ControlSubsystem::Get(World))
			{
				UDSCSub->OnDayAdvancedNative.Remove(DayAdvancedHandle);
			}
			DayAdvancedHandle.Reset();
		}
	}
	if (HasAuthority()) OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(PendingForageInstigator.Get(), TEXT("Forage"), false);
	PendingForageInstigator.Reset();
	bIsForagingInProgress = false;
	Super::EndPlay(EndPlayReason);
}

void AC_ForageableNodeActor::ConfigureForNodeType(EC_ForageNodeType InNodeType, bool bApplyDefaultMesh)
{
	NodeType = InNodeType;
	ApplyDefaultDropsAndVisuals(InNodeType, bApplyDefaultMesh);
	bIsHarvested = false;
	RefreshVisualAndPrompt();
}

void AC_ForageableNodeActor::ApplyDefaultDropsAndVisuals(EC_ForageNodeType InType, bool bApplyDefaultMesh)
{
	DropTable.Reset();
	switch (InType)
	{
	case EC_ForageNodeType::WildWheat:
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Crop_Wheat, 2, 3, 1.0f));
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Seed_Wheat, 1, 2, 0.70f));
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Fiber, 1, 2, 0.80f));
		break;
	case EC_ForageNodeType::WildHerbs:
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Ingredient_Herbs, 2, 3, 1.0f));
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Fiber, 1, 2, 0.90f));
		break;
	case EC_ForageNodeType::ForestMushroom:
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Crop_WildMushroom, 2, 3, 1.0f));
		break;
	case EC_ForageNodeType::GlowMushroom:
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Crop_GlowMushroom, 1, 2, 1.0f));
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_GlowingSap, 1, 1, 0.45f));
		break;
	case EC_ForageNodeType::CoastalShellfish:
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Shellfish, 2, 3, 1.0f));
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Flint, 1, 1, 0.35f));
		break;
	case EC_ForageNodeType::WildBerry:
	default:
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Crop_WildBerry, 2, 4, 1.0f));
		DropTable.Add(OakhavenSurvivalInternal::MakeDrop(OakhavenTags::Item_Fiber, 1, 2, 0.65f));
		break;
	}

	if (bApplyDefaultMesh && IsValid(IntactMesh))
	{
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, OakhavenSurvivalInternal::GetForageDefaultMeshPath(InType)))
		{
			IntactMesh->SetStaticMesh(Mesh);
		}
		if (InType == EC_ForageNodeType::ForestMushroom)
		{
			IntactMesh->SetRelativeLocation(FVector::ZeroVector);
			IntactMesh->SetRelativeScale3D(FVector(3.8f));
		}
		else
		{
			IntactMesh->SetRelativeLocation(FVector::ZeroVector);
			IntactMesh->SetRelativeScale3D(FVector::OneVector);
		}
	}

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->DisplayName = OakhavenSurvivalInternal::GetForageDisplayName(InType);
	}
}

bool AC_ForageableNodeActor::TryForageAuthoritative(AActor* InstigatorActor)
{
	if (!HasAuthority() || bIsHarvested) return false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingForageTimerHandle);
	}
	OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(PendingForageInstigator.Get(), TEXT("Forage"), false);
	OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(InstigatorActor, TEXT("Forage"), false);
	PendingForageInstigator.Reset();
	bIsForagingInProgress = false;
	bIsHarvested = true;
	DaysSinceHarvested = 0;

	UNI_InventoryBaseComponent* Inv = OakhavenSurvivalInternal::ResolveInv(InstigatorActor);
	TArray<FString> Parts;
	for (const FC_SurvivalDropEntry& Entry : DropTable)
	{
		if (!Entry.ItemTag.IsValid()) continue;
		if (Entry.DropChance < 1.0f && FMath::FRand() > Entry.DropChance) continue;
		const int32 Qty = FMath::RandRange(FMath::Max(1, Entry.MinCount), FMath::Max(Entry.MinCount, Entry.MaxCount));
		if (IsValid(Inv))
		{
			const FNI_InventoryOperationResult AddRes = Inv->TryAddItemByTag(Entry.ItemTag, Qty);
			if (AddRes.bSuccess)
			{
				Parts.Add(FString::Printf(TEXT("%s ×%d"), *OakhavenTags::GetItemDisplayName(Entry.ItemTag).ToString(), Qty));
			}
		}
		else
		{
			Parts.Add(FString::Printf(TEXT("%s ×%d"), *OakhavenTags::GetItemDisplayName(Entry.ItemTag).ToString(), Qty));
		}
	}

	const FString Summary = Parts.IsEmpty()
		? OakhavenSurvivalInternal::GetForageDisplayName(NodeType).ToString()
		: FString::Join(Parts, TEXT("、"));
	OakhavenSurvivalInternal::SendToast(InstigatorActor, FText::Format(
		NSLOCTEXT("OakhavenTown", "ForageSuccess", "采集成功：获得 {0}"),
		FText::FromString(Summary)));

	RefreshVisualAndPrompt();
	ForceNetUpdate();
	return true;
}

void AC_ForageableNodeActor::ComputeForageApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FVector NodeLoc = GetActorLocation();
	FVector AwayDir = IsValid(InstigatorActor)
		? (InstigatorActor->GetActorLocation() - NodeLoc).GetSafeNormal2D()
		: GetActorForwardVector().GetSafeNormal2D();
	if (AwayDir.IsNearlyZero()) AwayDir = FVector::ForwardVector;

	float BushRadiusXY = 28.0f;
	if (IsValid(IntactMesh))
	{
		const FBoxSphereBounds WorldBounds = IntactMesh->Bounds;
		BushRadiusXY = FMath::Clamp(FMath::Max(WorldBounds.BoxExtent.X, WorldBounds.BoxExtent.Y) * 0.75f, 20.0f, 46.0f);
	}

	// 贴近灌木/草药外缘，使弯腰双手真实伸进浆果丛内部采摘
	const float StandDist = FMath::Clamp(BushRadiusXY + 28.0f, 52.0f, 68.0f);
	OutStandLoc = NodeLoc + AwayDir * StandDist;
	OutFaceRot = FRotator(0.0f, (-AwayDir).Rotation().Yaw, 0.0f);
}

bool AC_ForageableNodeActor::BeginForageWithAnimationAuthoritative(
	AActor* InstigatorActor,
	UEI_InteractableComponent* Interactable)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World) || bIsHarvested || bIsForagingInProgress) return false;

	bIsForagingInProgress = true;
	PendingForageInstigator = InstigatorActor;

	const TSoftObjectPtr<UAnimMontage> ForageMontage(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_ForageBush.AM_C_Gather_ForageBush")));
	LastScheduledForageDuration = OakhavenSurvivalInternal::ResolveInteractionMontageCommitDelay(
		ForageMontage, 0.75f, 3.3f, 2.97f);
	UEI_InteractableComponent* TargetInteractable = IsValid(Interactable) ? Interactable : ForageInteractable.Get();

	RefreshVisualAndPrompt();
	ForceNetUpdate();

	auto StartForageAnimAndTimer = [this, ForageMontage, WeakTargetInteractable = TWeakObjectPtr<UEI_InteractableComponent>(TargetInteractable)](AActor* Actor)
	{
		UWorld* CurWorld = GetWorld();
		if (!HasAuthority() || !IsValid(CurWorld) || bIsHarvested || !IsValid(Actor))
		{
			bIsForagingInProgress = false;
			PendingForageInstigator.Reset();
			RefreshVisualAndPrompt();
			ForceNetUpdate();
			return;
		}
		OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(Actor, TEXT("Forage"), true);
		if (UEI_InteractableComponent* EI = WeakTargetInteractable.Get(); IsValid(EI))
		{
			EI->TriggerOneShotInteractionMontage(Actor, ForageMontage);
		}
		CurWorld->GetTimerManager().SetTimer(
			PendingForageTimerHandle,
			this,
			&AC_ForageableNodeActor::HandlePendingForageComplete,
			LastScheduledForageDuration,
			false);
	};

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InstigatorActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeForageApproachTransform(InstigatorActor, StandLoc, FaceRot);

		FCB_InteractionWalkApproachParams WalkParams;
		WalkParams.TargetLocation = StandLoc;
		WalkParams.TargetRotation = FaceRot;
		WalkParams.TargetActor = this;
		WalkParams.WatchMontage = ForageMontage;
		WalkParams.ActionLockDuration = LastScheduledForageDuration;
		WalkParams.ArrivalPosToleranceCm = 8.0f;
		WalkParams.ArrivalYawToleranceDeg = 10.0f;
		WalkParams.MaxApproachSeconds = 2.0f;
		WalkParams.bAllowPlayerCancel = true;
		WalkParams.LockReason = TEXT("ForageNode");

		TWeakObjectPtr<AActor> WeakInstigator(InstigatorActor);
		MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInstigator, StartForageAnimAndTimer](bool bArrived)
		{
			if (!bArrived || !HasAuthority())
			{
				if (HasAuthority() && bIsForagingInProgress)
				{
					bIsForagingInProgress = false;
					PendingForageInstigator.Reset();
					RefreshVisualAndPrompt();
					ForceNetUpdate();
				}
				return;
			}
			StartForageAnimAndTimer(WeakInstigator.Get());
		}));
		return true;
	}

	StartForageAnimAndTimer(InstigatorActor);
	return true;
}

void AC_ForageableNodeActor::HandlePendingForageComplete()
{
	if (!HasAuthority()) return;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingForageTimerHandle);
	}

	AActor* InstigatorActor = PendingForageInstigator.Get();
	PendingForageInstigator.Reset();
	bIsForagingInProgress = false;
	OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(InstigatorActor, TEXT("Forage"), false);

	if (bIsHarvested)
	{
		RefreshVisualAndPrompt();
		ForceNetUpdate();
		return;
	}

	if (!IsValid(InstigatorActor))
	{
		RefreshVisualAndPrompt();
		ForceNetUpdate();
		return;
	}

	TryForageAuthoritative(InstigatorActor);
}

void AC_ForageableNodeActor::RegrowAuthoritative()
{
	if (!HasAuthority()) return;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingForageTimerHandle);
	}
	OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(PendingForageInstigator.Get(), TEXT("Forage"), false);
	PendingForageInstigator.Reset();
	bIsForagingInProgress = false;
	bIsHarvested = false;
	DaysSinceHarvested = 0;
	RefreshVisualAndPrompt();
	ForceNetUpdate();
}

void AC_ForageableNodeActor::OnRep_HarvestState()
{
	RefreshVisualAndPrompt();
}

float AC_ForageableNodeActor::TakeDamage(
	float DamageAmount,
	FDamageEvent const& DamageEvent,
	AController* EventInstigator,
	AActor* DamageCauser)
{
	(void)DamageEvent;
	if (!HasAuthority() || bIsHarvested || bIsForagingInProgress || DamageAmount <= 0.0f) return 0.0f;

	AActor* InstigatorActor = IsValid(EventInstigator) && IsValid(EventInstigator->GetPawn())
		? Cast<AActor>(EventInstigator->GetPawn())
		: DamageCauser;
	if (!OakhavenSurvivalInternal::DoesActorHoldToolInHotbar(InstigatorActor, OakhavenTags::Item_Sickle.GetTag())) return 0.0f;
	return TryForageAuthoritative(InstigatorActor) ? DamageAmount : 0.0f;
}

void AC_ForageableNodeActor::HandleForageInteracted(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	if (bIsLocal || !HasAuthority() || !IsValid(Interactor)) return;
	BeginForageWithAnimationAuthoritative(Interactor->GetOwner(), Interactable);
}

void AC_ForageableNodeActor::RefreshVisualAndPrompt()
{
	if (IsValid(IntactMesh))
	{
		IntactMesh->SetVisibility(!bIsHarvested, true);
		IntactMesh->SetHiddenInGame(bIsHarvested);
	}
	if (IsValid(GlowLight))
	{
		GlowLight->SetVisibility(!bIsHarvested && NodeType == EC_ForageNodeType::GlowMushroom);
	}
	const bool bCanTriggerInteract = !bIsHarvested && !bIsForagingInProgress;
	if (IsValid(InteractionSphere))
	{
		InteractionSphere->SetCollisionEnabled(bCanTriggerInteract ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	}
	if (IsValid(ForageInteractable))
	{
		const FText Name = OakhavenSurvivalInternal::GetForageDisplayName(NodeType);
		FText Display;
		if (bIsHarvested)
		{
			Display = FText::Format(NSLOCTEXT("OakhavenTown", "ForageDone", "{0}（已采集）"), Name);
		}
		else if (bIsForagingInProgress)
		{
			Display = FText::Format(NSLOCTEXT("OakhavenTown", "ForageInProgress", "采集中：{0}..."), Name);
		}
		else
		{
			Display = FText::Format(NSLOCTEXT("OakhavenTown", "ForageDo", "采集{0}"), Name);
		}
		const FText Tip = NSLOCTEXT("OakhavenTown", "ForageTipText", "采集野外物资（次日自然再生）");
		if (HasAuthority())
		{
			ForageInteractable->SetDisplayText(Display);
			ForageInteractable->SetTooltipText(Tip);
			ForageInteractable->SetInteractionActiveAuthority(bCanTriggerInteract);
		}
		else
		{
			ForageInteractable->InteractableData.DisplayText = Display;
			ForageInteractable->InteractableData.TooltipText = Tip;
			ForageInteractable->RefreshInteractableData();
			ForageInteractable->SetInteractionActiveLocalVisual(bCanTriggerInteract);
		}
	}
}

void AC_ForageableNodeActor::HandleGlobalDayAdvanced(int32 NewDay, FName Reason, bool bIsNaturalRollover)
{
	if (!HasAuthority() || !bIsHarvested) return;
	++DaysSinceHarvested;
	if (DaysSinceHarvested >= FMath::Max(1, RegrowAfterDays))
	{
		RegrowAuthoritative();
	}
}

void AC_ForageableNodeActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(OakhavenTags::Interactable_ForageNode);
}

bool AC_ForageableNodeActor::OccupyStation(AActor* WorkerActor)
{
	if (!HasAuthority() || !IsValid(WorkerActor) || bIsHarvested) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != WorkerActor) return false;
	CurrentOccupant = WorkerActor;
	return true;
}

void AC_ForageableNodeActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentOccupant.Get() == WorkerActor) CurrentOccupant.Reset();
}

FGameplayTag AC_ForageableNodeActor::GetStationSkillTag() const { return EGA_Tags::Skill_UniversalEmbodied; }

FTransform AC_ForageableNodeActor::GetStationWorkTransform() const
{
	const FVector Pos = GetActorTransform().TransformPosition(FVector(95.0f, 0.0f, 0.0f));
	const FRotator Facing = (GetActorLocation() - Pos).Rotation();
	return FTransform(FRotator(0.0f, Facing.Yaw, 0.0f), Pos);
}

FName AC_ForageableNodeActor::GetStationAnchorId() const { return IsValid(SmartObjectAffordance) ? SmartObjectAffordance->ObjectId : GetFName(); }
FGameplayTag AC_ForageableNodeActor::GetInteractablePortTag() const { return OakhavenTags::Interactable_ForageNode; }
FName AC_ForageableNodeActor::GetInteractablePortId() const { return GetStationAnchorId(); }

FVector AC_ForageableNodeActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	if (IsValid(RequestingActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeForageApproachTransform(RequestingActor, StandLoc, FaceRot);
		return StandLoc;
	}
	return GetStationWorkTransform().GetLocation();
}

bool AC_ForageableNodeActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
{
	if (bIsHarvested) { OutBlockedReason = TEXT("Forage_Harvested"); return false; }
	if (bIsForagingInProgress) { OutBlockedReason = TEXT("Forage_InProgress"); return false; }
	return true;
}

bool AC_ForageableNodeActor::ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason)
{
	if (!TryForageAuthoritative(RequestingActor)) { OutFailureReason = TEXT("Forage_Failed"); return false; }
	return true;
}

// =================================================================================================
// 2. AC_SurvivalCraftingStationActor
// =================================================================================================

AC_SurvivalCraftingStationActor::AC_SurvivalCraftingStationActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	StationMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StationMesh"));
	StationMesh->SetupAttachment(SceneRoot);
	StationMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	StationMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	StationMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultBenchFinder(
		TEXT("/Game/Mega_Survival_Tools/Models/SM_Workbench.SM_Workbench"));
	if (DefaultBenchFinder.Succeeded())
	{
		StationMesh->SetStaticMesh(DefaultBenchFinder.Object);
	}

	FireVFXComponent = CreateDefaultSubobject<UNiagaraComponent>(TEXT("FireVFXComponent"));
	FireVFXComponent->SetupAttachment(SceneRoot);
	FireVFXComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 35.0f));
	FireVFXComponent->bAutoActivate = false;

	FireNiagaraAsset = TSoftObjectPtr<UNiagaraSystem>(
		FSoftObjectPath(TEXT("/Game/StylizedIsland/StylizedVFX/FirePlace/NS_FirePlace.NS_FirePlace")));

	StationLightComponent = CreateDefaultSubobject<UPointLightComponent>(TEXT("StationLightComponent"));
	StationLightComponent->SetupAttachment(SceneRoot);
	StationLightComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 95.0f));
	StationLightComponent->SetLightColor(FLinearColor(1.0f, 0.56f, 0.20f));
	StationLightComponent->SetIntensity(3600.0f);
	StationLightComponent->SetAttenuationRadius(650.0f);
	StationLightComponent->SetCastShadows(false);
	StationLightComponent->SetVisibility(false);

	HeatSourceComponent = CreateDefaultSubobject<UUDSC_HeatSourceComponent>(TEXT("HeatSourceComponent"));
	HeatSourceComponent->SetupAttachment(SceneRoot);
	HeatSourceComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 55.0f));

	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(SceneRoot);
	InteractionBox->InitBoxExtent(FVector(95.0f, 95.0f, 95.0f));
	InteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, 80.0f));
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionBox->SetCanEverAffectNavigation(false);

	CraftInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("CraftInteractable"));
	CraftInteractable->SetupAttachment(SceneRoot);
	CraftInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 125.0f));
	CraftInteractable->InteractableData.DisplayText = NSLOCTEXT("OakhavenTown", "CraftStationPrompt", "使用木工工作台");
	CraftInteractable->InteractableData.TooltipText = NSLOCTEXT("OakhavenTown", "CraftStationTip", "加工木材或制作生存工具");
	CraftInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	CraftInteractable->ActionTag = OakhavenTags::Action_Craft;

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("SurvivalCraftingStation");
	SmartObjectAffordance->DisplayName = NSLOCTEXT("OakhavenTown", "CraftStationSOName", "生存加工台");
	SmartObjectAffordance->InteractableTag = OakhavenTags::Interactable_CraftStation;
	SmartObjectAffordance->SupportedActions = { TEXT("craft"), TEXT("work"), TEXT("mill"), TEXT("cook"), TEXT("use") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Standing;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = true;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	SmartObjectAffordance->SlotApproachOffset = FVector(120.0f, 0.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, 180.0f, 0.0f);
	SmartObjectAffordance->DefaultUseDurationSeconds = 4.0f;

	ApplyDefaultRecipesAndVisuals(EC_CraftingStationType::CarpenterWorkbench, false);
}

void AC_SurvivalCraftingStationActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AC_SurvivalCraftingStationActor, StationType);
}

void AC_SurvivalCraftingStationActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (Recipes.IsEmpty()) ApplyDefaultRecipesAndVisuals(StationType, false);
	RefreshPromptAndThermalState();
}

void AC_SurvivalCraftingStationActor::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(CraftInteractable))
	{
		CraftInteractable->OnInteract.AddDynamic(this, &AC_SurvivalCraftingStationActor::HandleCraftInteracted);
	}
	if (Recipes.IsEmpty()) ApplyDefaultRecipesAndVisuals(StationType, false);

	RefreshPromptAndThermalState();
}

void AC_SurvivalCraftingStationActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingCraftTimerHandle);
	}
	PendingCraftInstigator.Reset();
	bIsCraftingInProgress = false;
	Super::EndPlay(EndPlayReason);
}

void AC_SurvivalCraftingStationActor::ConfigureForStationType(EC_CraftingStationType InStationType, bool bApplyDefaultMesh)
{
	StationType = InStationType;
	ApplyDefaultRecipesAndVisuals(InStationType, bApplyDefaultMesh);
	RefreshPromptAndThermalState();
}

void AC_SurvivalCraftingStationActor::ApplyDefaultRecipesAndVisuals(EC_CraftingStationType InType, bool bApplyDefaultMesh)
{
	Recipes.Reset();
	bEmitHeatAndFireLight = false;
	const TCHAR* MeshPath = TEXT("/Game/Mega_Survival_Tools/Models/SM_Workbench.SM_Workbench");

	auto AddRecipe = [this](const FText& Name, std::initializer_list<FC_SurvivalItemAmount> Ins, std::initializer_list<FC_SurvivalItemAmount> Outs, bool bSkipIfOwned = false)
	{
		FC_SurvivalRecipe R;
		R.RecipeName = Name;
		R.Inputs.Append(Ins.begin(), static_cast<int32>(Ins.size()));
		R.Outputs.Append(Outs.begin(), static_cast<int32>(Outs.size()));
		R.bSkipIfPlayerAlreadyOwnsOutput = bSkipIfOwned;
		Recipes.Add(MoveTemp(R));
	};

	switch (InType)
	{
	case EC_CraftingStationType::WindmillMillstone:
		StationDisplayName = NSLOCTEXT("OakhavenTown", "StationMillstone", "风车石磨");
		MeshPath = TEXT("/Game/Fab/Megascans/3D/Historic_Medieval_Farm_Millstone_S_02_xishdft/Medium/SM_xishdft_tier_2/StaticMeshes/SM_xishdft_tier_2.SM_xishdft_tier_2");
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecFlour", "研磨小麦面粉"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Crop_Wheat, 2) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Flour, 2) });
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecMillBread", "石磨烘焙乡村面包"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Flour, 2) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Food_Bread, 1) });
		if (IsValid(CraftInteractable)) CraftInteractable->ActionTag = OakhavenTags::Action_MillGrain;
		break;

	case EC_CraftingStationType::OreSmelter:
		StationDisplayName = NSLOCTEXT("OakhavenTown", "StationSmelter", "矿石熔炉");
		MeshPath = TEXT("/Game/Mega_Survival_Tools/Models/SM_MELTING_FURNACE.SM_MELTING_FURNACE");
		bEmitHeatAndFireLight = true;
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecSmeltIron", "熔炼铁锭"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_IronOre, 2), OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Coal, 1) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_IronIngot, 2) });
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecSmeltCopper", "熔炼精炼金属锭"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_CopperOre, 2), OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Coal, 1) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_IronIngot, 1) });
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecCharcoal", "原木炭窑烧煤"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Wood, 3) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Coal, 2) });
		if (IsValid(CraftInteractable)) CraftInteractable->ActionTag = OakhavenTags::Action_Craft;
		break;

	case EC_CraftingStationType::CampfireGrill:
		StationDisplayName = NSLOCTEXT("OakhavenTown", "StationCampfire", "营地篝火灶");
		MeshPath = TEXT("/Game/StylizedIsland/Mesh/Props/SM_Bonfire/SM_Stylized_Bonfire_mesh/SM_Stylized_Bonfire.SM_Stylized_Bonfire");
		bEmitHeatAndFireLight = true;
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecRoastFish", "篝火烤河鱼"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Ingredient_RiverFish, 1) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Food_RoastedFish, 1) });
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecCampBread", "篝火烤面包"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Flour, 2) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Food_Bread, 1) });
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecCampStew", "野外菌菇鲜炖"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Crop_WildMushroom, 2), OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Crop_WildBerry, 2) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Food_MeatStew, 1) });
		if (IsValid(CraftInteractable)) CraftInteractable->ActionTag = OakhavenTags::Action_Craft;
		break;

	case EC_CraftingStationType::CarpenterWorkbench:
	default:
		StationDisplayName = NSLOCTEXT("OakhavenTown", "StationWorkbench", "木工工作台");
		MeshPath = TEXT("/Game/Mega_Survival_Tools/Models/SM_Workbench.SM_Workbench");
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecAxe", "打造伐木斧"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Wood, 2), OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Stone, 2) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Axe, 1) }, true);
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecPickaxe", "打造矿镐"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Wood, 2), OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Stone, 3) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Pickaxe, 1) }, true);
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecHoe", "打造农耕锄头"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Wood, 2), OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Stone, 1) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Hoe, 1) }, true);
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecRod", "制作钓鱼竿"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Wood, 2), OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Fiber, 2) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_FishingRod, 1) }, true);
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecPinePlank", "松木锯切木板"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_PineWood, 2) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Plank, 4) });
		AddRecipe(NSLOCTEXT("OakhavenTown", "RecOakPlank", "原木锯切木板"),
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Wood, 2) },
			{ OakhavenSurvivalInternal::MakeAmt(OakhavenTags::Item_Plank, 3) });
		if (IsValid(CraftInteractable)) CraftInteractable->ActionTag = OakhavenTags::Action_Craft;
		break;
	}

	if (bApplyDefaultMesh && IsValid(StationMesh))
	{
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath))
		{
			StationMesh->SetStaticMesh(Mesh);
		}
	}

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->DisplayName = StationDisplayName;
	}
}

void AC_SurvivalCraftingStationActor::RefreshPromptAndThermalState()
{
	if (IsValid(StationLightComponent))
	{
		StationLightComponent->SetVisibility(bEmitHeatAndFireLight);
	}
	if (IsValid(HeatSourceComponent) && HasAuthority())
	{
		HeatSourceComponent->SetHeatSourceEnabled(bEmitHeatAndFireLight);
	}
	if (IsValid(FireVFXComponent))
	{
		if (bEmitHeatAndFireLight)
		{
			if (!FireVFXComponent->GetAsset() && !FireNiagaraAsset.IsNull())
			{
				if (UNiagaraSystem* NS = FireNiagaraAsset.LoadSynchronous())
				{
					FireVFXComponent->SetAsset(NS);
				}
			}
			if (FireVFXComponent->GetAsset() && !FireVFXComponent->IsActive())
			{
				FireVFXComponent->Activate(true);
			}
		}
		else if (FireVFXComponent->IsActive())
		{
			FireVFXComponent->Deactivate();
		}
	}

	if (IsValid(CraftInteractable))
	{
		const FText Display = FText::Format(NSLOCTEXT("OakhavenTown", "UseStationPrompt", "使用{0}"), StationDisplayName);
		const FText Tip = FText::FromString(BuildRecipeHintSummary());
		if (HasAuthority())
		{
			CraftInteractable->SetDisplayText(Display);
			CraftInteractable->SetTooltipText(Tip);
		}
		else
		{
			CraftInteractable->InteractableData.DisplayText = Display;
			CraftInteractable->InteractableData.TooltipText = Tip;
			CraftInteractable->RefreshInteractableData();
		}
	}
}

FString AC_SurvivalCraftingStationActor::BuildRecipeHintSummary() const
{
	TArray<FString> Parts;
	const int32 MaxShow = FMath::Min(3, Recipes.Num());
	for (int32 i = 0; i < MaxShow; ++i)
	{
		const FC_SurvivalRecipe& R = Recipes[i];
		if (R.Inputs.IsEmpty() || R.Outputs.IsEmpty()) continue;
		Parts.Add(FString::Printf(TEXT("%s×%d→%s×%d"),
			*OakhavenTags::GetItemDisplayName(R.Inputs[0].ItemTag).ToString(),
			R.Inputs[0].Count,
			*OakhavenTags::GetItemDisplayName(R.Outputs[0].ItemTag).ToString(),
			R.Outputs[0].Count));
	}
	return Parts.IsEmpty() ? TEXT("加工制作生存物资") : FString::Join(Parts, TEXT(" / "));
}

const FC_SurvivalRecipe* AC_SurvivalCraftingStationActor::FindFirstCraftableRecipe(const UNI_InventoryBaseComponent* Inv) const
{
	if (!IsValid(Inv)) return nullptr;

	for (const FC_SurvivalRecipe& Recipe : Recipes)
	{
		if (Recipe.Inputs.IsEmpty() || Recipe.Outputs.IsEmpty()) continue;
		if (Recipe.bSkipIfPlayerAlreadyOwnsOutput && Inv->HasItemByTag(Recipe.Outputs[0].ItemTag, 1, ENI_InventoryTagMatch::Exact))
		{
			continue;
		}

		bool bHasAllInputs = true;
		for (const FC_SurvivalItemAmount& In : Recipe.Inputs)
		{
			if (OakhavenSurvivalInternal::GetCombinedItemCount(Inv, In.ItemTag) < In.Count)
			{
				bHasAllInputs = false;
				break;
			}
		}
		if (bHasAllInputs) return &Recipe;
	}
	return nullptr;
}

bool AC_SurvivalCraftingStationActor::TryCraftNextAvailableRecipe(AActor* InstigatorActor)
{
	if (!HasAuthority()) return false;

	UNI_InventoryBaseComponent* Inv = OakhavenSurvivalInternal::ResolveInv(InstigatorActor);
	if (!IsValid(Inv))
	{
		OakhavenSurvivalInternal::SendToast(InstigatorActor, NSLOCTEXT("OakhavenTown", "CraftNoInv", "未找到背包组件，无法加工制作"));
		return false;
	}

	const FC_SurvivalRecipe* MatchedRecipe = FindFirstCraftableRecipe(Inv);
	if (!MatchedRecipe)
	{
		OakhavenSurvivalInternal::SendToast(InstigatorActor, FText::Format(
			NSLOCTEXT("OakhavenTown", "CraftMissingMat", "{0}材料不足！支持配方：{1}"),
			StationDisplayName,
			FText::FromString(BuildRecipeHintSummary())));
		return false;
	}

	TArray<FString> InParts;
	for (const FC_SurvivalItemAmount& In : MatchedRecipe->Inputs)
	{
		if (!OakhavenSurvivalInternal::RemoveCombinedItemCount(Inv, In.ItemTag, In.Count))
		{
			return false;
		}
		InParts.Add(FString::Printf(TEXT("%s×%d"), *OakhavenTags::GetItemDisplayName(In.ItemTag).ToString(), In.Count));
	}

	TArray<FString> OutParts;
	for (const FC_SurvivalItemAmount& Out : MatchedRecipe->Outputs)
	{
		Inv->TryAddItemByTag(Out.ItemTag, Out.Count);
		OutParts.Add(FString::Printf(TEXT("%s×%d"), *OakhavenTags::GetItemDisplayName(Out.ItemTag).ToString(), Out.Count));
	}

	OakhavenSurvivalInternal::SendToast(InstigatorActor, FText::Format(
		NSLOCTEXT("OakhavenTown", "CraftSuccess", "{0}加工成功：消耗 {1} → 获得 {2}"),
		StationDisplayName,
		FText::FromString(FString::Join(InParts, TEXT(" + "))),
		FText::FromString(FString::Join(OutParts, TEXT("、")))));
	return true;
}

void AC_SurvivalCraftingStationActor::ComputeStationApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FVector StationLoc = GetActorLocation();
	FVector CenterWorld = StationLoc;
	float BoundsRadiusXY = 45.0f;
	if (IsValid(StationMesh))
	{
		const FBoxSphereBounds WorldBounds = StationMesh->Bounds;
		CenterWorld = WorldBounds.Origin;
		BoundsRadiusXY = FMath::Clamp(FMath::Max(WorldBounds.BoxExtent.X, WorldBounds.BoxExtent.Y), 28.0f, 120.0f);
	}

	FVector AwayDir = IsValid(InstigatorActor)
		? (InstigatorActor->GetActorLocation() - CenterWorld).GetSafeNormal2D()
		: GetActorForwardVector().GetSafeNormal2D();
	if (AwayDir.IsNearlyZero()) AwayDir = FVector::ForwardVector;

	FVector SurfacePoint = FVector(CenterWorld.X, CenterWorld.Y, StationLoc.Z) + AwayDir * FMath::Clamp(BoundsRadiusXY * 0.72f, 28.0f, 70.0f);
	if (IsValid(StationMesh))
	{
		const FVector TraceEnd(CenterWorld.X, CenterWorld.Y, StationLoc.Z + 70.0f);
		const FVector TraceStart = TraceEnd + AwayDir * (BoundsRadiusXY + 120.0f);
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CraftStationSurfaceTrace), true, InstigatorActor);
		FHitResult Hit;
		if (StationMesh->LineTraceComponent(Hit, TraceStart, TraceEnd, QueryParams) && Hit.bBlockingHit)
		{
			SurfacePoint = Hit.ImpactPoint;
		}
	}

	// 贴近工作台/磨盘/熔炉外缘 42cm：双手真实贴近台面作业
	OutStandLoc = FVector(SurfacePoint.X, SurfacePoint.Y, StationLoc.Z) + AwayDir * 42.0f;
	OutFaceRot = FRotator(0.0f, (-AwayDir).Rotation().Yaw, 0.0f);
}

bool AC_SurvivalCraftingStationActor::BeginCraftWithAnimationAuthoritative(
	AActor* InstigatorActor,
	UEI_InteractableComponent* Interactable)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World) || bIsCraftingInProgress) return false;

	UNI_InventoryBaseComponent* Inv = OakhavenSurvivalInternal::ResolveInv(InstigatorActor);
	if (!IsValid(Inv))
	{
		OakhavenSurvivalInternal::SendToast(InstigatorActor, NSLOCTEXT("OakhavenTown", "CraftNoInv", "未找到背包组件，无法加工制作"));
		return false;
	}
	if (!FindFirstCraftableRecipe(Inv))
	{
		OakhavenSurvivalInternal::SendToast(InstigatorActor, FText::Format(
			NSLOCTEXT("OakhavenTown", "CraftMissingMat", "{0}材料不足！支持配方：{1}"),
			StationDisplayName,
			FText::FromString(BuildRecipeHintSummary())));
		return false;
	}

	bIsCraftingInProgress = true;
	PendingCraftInstigator = InstigatorActor;

	const TSoftObjectPtr<UAnimMontage> CraftMontage(FSoftObjectPath(
		OakhavenSurvivalInternal::GetCraftingMontagePathForStation(StationType)));
	const float Delay = OakhavenSurvivalInternal::ResolveInteractionMontageCommitDelay(CraftMontage, 0.75f, 2.2f, 1.1f);
	UEI_InteractableComponent* TargetInteractable = IsValid(Interactable) ? Interactable : CraftInteractable.Get();

	auto StartCraftAnimAndTimer = [this, CraftMontage, Delay, WeakTargetInteractable = TWeakObjectPtr<UEI_InteractableComponent>(TargetInteractable)](AActor* Actor)
	{
		UWorld* CurWorld = GetWorld();
		if (!HasAuthority() || !IsValid(CurWorld) || !IsValid(Actor))
		{
			bIsCraftingInProgress = false;
			PendingCraftInstigator.Reset();
			return;
		}
		if (UEI_InteractableComponent* EI = WeakTargetInteractable.Get(); IsValid(EI))
		{
			EI->TriggerOneShotInteractionMontage(Actor, CraftMontage);
		}
		CurWorld->GetTimerManager().SetTimer(
			PendingCraftTimerHandle,
			this,
			&AC_SurvivalCraftingStationActor::HandlePendingCraftComplete,
			Delay,
			false);
	};

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InstigatorActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeStationApproachTransform(InstigatorActor, StandLoc, FaceRot);

		FCB_InteractionWalkApproachParams WalkParams;
		WalkParams.TargetLocation = StandLoc;
		WalkParams.TargetRotation = FaceRot;
		WalkParams.TargetActor = this;
		WalkParams.WatchMontage = CraftMontage;
		WalkParams.ActionLockDuration = Delay;
		WalkParams.ArrivalPosToleranceCm = 8.0f;
		WalkParams.ArrivalYawToleranceDeg = 10.0f;
		WalkParams.MaxApproachSeconds = 2.0f;
		WalkParams.bAllowPlayerCancel = true;
		WalkParams.LockReason = TEXT("CraftStation");

		TWeakObjectPtr<AActor> WeakInstigator(InstigatorActor);
		MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInstigator, StartCraftAnimAndTimer](bool bArrived)
		{
			if (!bArrived || !HasAuthority())
			{
				bIsCraftingInProgress = false;
				PendingCraftInstigator.Reset();
				return;
			}
			StartCraftAnimAndTimer(WeakInstigator.Get());
		}));
		return true;
	}

	StartCraftAnimAndTimer(InstigatorActor);
	return true;
}

void AC_SurvivalCraftingStationActor::HandlePendingCraftComplete()
{
	if (!HasAuthority()) return;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingCraftTimerHandle);
	}
	AActor* InstigatorActor = PendingCraftInstigator.Get();
	PendingCraftInstigator.Reset();
	bIsCraftingInProgress = false;

	if (!IsValid(InstigatorActor)) return;
	TryCraftNextAvailableRecipe(InstigatorActor);
}

void AC_SurvivalCraftingStationActor::HandleCraftInteracted(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	if (bIsLocal || !HasAuthority() || !IsValid(Interactor)) return;
	BeginCraftWithAnimationAuthoritative(Interactor->GetOwner(), Interactable);
}

void AC_SurvivalCraftingStationActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(OakhavenTags::Interactable_CraftStation);
}

bool AC_SurvivalCraftingStationActor::OccupyStation(AActor* WorkerActor)
{
	if (!HasAuthority() || !IsValid(WorkerActor)) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != WorkerActor) return false;
	CurrentOccupant = WorkerActor;
	return true;
}

void AC_SurvivalCraftingStationActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentOccupant.Get() == WorkerActor) CurrentOccupant.Reset();
}

FGameplayTag AC_SurvivalCraftingStationActor::GetStationSkillTag() const { return EGA_Tags::Skill_UniversalEmbodied; }

FTransform AC_SurvivalCraftingStationActor::GetStationWorkTransform() const
{
	const FVector Pos = GetActorTransform().TransformPosition(FVector(120.0f, 0.0f, 0.0f));
	const FRotator Facing = (GetActorLocation() - Pos).Rotation();
	return FTransform(FRotator(0.0f, Facing.Yaw, 0.0f), Pos);
}

FName AC_SurvivalCraftingStationActor::GetStationAnchorId() const { return IsValid(SmartObjectAffordance) ? SmartObjectAffordance->ObjectId : GetFName(); }
FGameplayTag AC_SurvivalCraftingStationActor::GetInteractablePortTag() const { return OakhavenTags::Interactable_CraftStation; }
FName AC_SurvivalCraftingStationActor::GetInteractablePortId() const { return GetStationAnchorId(); }

FVector AC_SurvivalCraftingStationActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	if (IsValid(RequestingActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeStationApproachTransform(RequestingActor, StandLoc, FaceRot);
		return StandLoc;
	}
	return GetStationWorkTransform().GetLocation();
}

bool AC_SurvivalCraftingStationActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
{
	return true;
}

bool AC_SurvivalCraftingStationActor::ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason)
{
	if (!TryCraftNextAvailableRecipe(RequestingActor)) { OutFailureReason = TEXT("Craft_MissingMaterials"); return false; }
	return true;
}

// =================================================================================================
// 3. AC_WaterWellActor
// =================================================================================================

AC_WaterWellActor::AC_WaterWellActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	WellMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WellMesh"));
	WellMesh->SetupAttachment(SceneRoot);
	WellMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	WellMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	WellMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultWellFinder(
		TEXT("/Game/StylizedIsland/Mesh/Props/SM_Well/SM_Stylized_Well_mesh/SM_Stylized_Well.SM_Stylized_Well"));
	if (DefaultWellFinder.Succeeded())
	{
		WellMesh->SetStaticMesh(DefaultWellFinder.Object);
	}

	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(SceneRoot);
	InteractionBox->InitBoxExtent(FVector(120.0f, 120.0f, 120.0f));
	InteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, 100.0f));
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionBox->SetCanEverAffectNavigation(false);

	WellInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("WellInteractable"));
	WellInteractable->SetupAttachment(SceneRoot);
	WellInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 145.0f));
	WellInteractable->InteractableData.DisplayText = NSLOCTEXT("OakhavenTown", "WellPrompt", "打水（获取饮用水）");
	WellInteractable->InteractableData.TooltipText = NSLOCTEXT("OakhavenTown", "WellTip", "从水井汲取洁净饮用水与农田灌溉用水");
	WellInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	WellInteractable->ActionTag = OakhavenTags::Action_WaterWell;

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("WaterWell");
	SmartObjectAffordance->DisplayName = NSLOCTEXT("OakhavenTown", "WellSOName", "村庄水井");
	SmartObjectAffordance->InteractableTag = OakhavenTags::Interactable_WaterWell;
	SmartObjectAffordance->SupportedActions = { TEXT("draw_water"), TEXT("drink"), TEXT("use") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Standing;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = true;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	// SM_Stylized_Well 两根竖直木立柱位于局部 ±X 两侧，局部 ±Y 为完全敞开无遮挡的井绳/水桶取水正面
	SmartObjectAffordance->SlotApproachOffset = FVector(0.0f, 122.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, -90.0f, 0.0f);

	WaterItemTag = OakhavenTags::Item_Food_CleanWater;
}

void AC_WaterWellActor::BeginPlay()
{
	Super::BeginPlay();
	if (IsValid(WellInteractable))
	{
		WellInteractable->OnInteract.AddDynamic(this, &AC_WaterWellActor::HandleWellInteracted);
	}
}

void AC_WaterWellActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingDrawTimerHandle);
	}
	if (HasAuthority()) OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(PendingDrawInstigator.Get(), TEXT("WaterWell"), false);
	PendingDrawInstigator.Reset();
	bIsDrawingInProgress = false;
	Super::EndPlay(EndPlayReason);
}

bool AC_WaterWellActor::TryDrawWaterAuthoritative(AActor* InstigatorActor)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World)) return false;

	const double Now = World->GetTimeSeconds();
	if (Now - LastDrawServerTime < DrawCooldownSeconds)
	{
		OakhavenSurvivalInternal::SendToast(InstigatorActor, NSLOCTEXT("OakhavenTown", "WellCooldown", "井绳正在拉起，请稍候片刻..."));
		return false;
	}

	LastDrawServerTime = Now;
	const FGameplayTag TagToGive = WaterItemTag.IsValid() ? WaterItemTag : OakhavenTags::Item_Food_CleanWater;
	if (UNI_InventoryBaseComponent* Inv = OakhavenSurvivalInternal::ResolveInv(InstigatorActor))
	{
		Inv->TryAddItemByTag(TagToGive, FMath::Max(1, WaterYieldPerDraw));
	}

	OakhavenSurvivalInternal::SendToast(InstigatorActor, FText::Format(
		NSLOCTEXT("OakhavenTown", "WellSuccess", "汲水成功：获得 {0} ×{1}"),
		OakhavenTags::GetItemDisplayName(TagToGive),
		FText::AsNumber(FMath::Max(1, WaterYieldPerDraw))));
	return true;
}

void AC_WaterWellActor::ComputeWellApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FVector WellLoc = GetActorLocation();
	FVector PosOpenDir = GetActorRightVector().GetSafeNormal2D();
	if (PosOpenDir.IsNearlyZero()) PosOpenDir = FVector::RightVector;
	const FVector NegOpenDir = -PosOpenDir;

	// SM_Stylized_Well 屋顶两根木立柱位于局部 ±X 侧，强制仅从无立柱遮挡的 ±Y 敞开取水面接近，彻底消除手臂穿木柱与解锁卡死！
	FVector PreferredDir = PosOpenDir;
	FVector AlternateDir = NegOpenDir;
	if (IsValid(InstigatorActor))
	{
		const FVector ToInstigator = (InstigatorActor->GetActorLocation() - WellLoc).GetSafeNormal2D();
		if (FVector::DotProduct(ToInstigator, NegOpenDir) > FVector::DotProduct(ToInstigator, PosOpenDir))
		{
			PreferredDir = NegOpenDir;
			AlternateDir = PosOpenDir;
		}
	}

	auto ResolveOpenSideStandLoc = [this, &WellLoc, InstigatorActor](const FVector& SideDir) -> FVector
	{
		FVector RimPoint = WellLoc + SideDir * 64.0f;
		if (IsValid(WellMesh))
		{
			const FVector TraceEnd(WellLoc.X, WellLoc.Y, WellLoc.Z + 65.0f);
			const FVector TraceStart = TraceEnd + SideDir * 220.0f;
			FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(WaterWellRimTrace), true, InstigatorActor);
			FHitResult Hit;
			if (WellMesh->LineTraceComponent(Hit, TraceStart, TraceEnd, QueryParams) && Hit.bBlockingHit)
			{
				RimPoint = Hit.ImpactPoint;
			}
		}
		// 距石井沿外留 52cm 敞开取水位，双手自然垂握井绳且四向无立柱卡死
		return FVector(RimPoint.X, RimPoint.Y, WellLoc.Z) + SideDir * 52.0f;
	};

	FVector ChosenDir = PreferredDir;
	FVector CandidateLoc = ResolveOpenSideStandLoc(PreferredDir);

	if (UWorld* World = GetWorld())
	{
		FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(WaterWellOpenSideCheck), false, this);
		if (IsValid(InstigatorActor)) OverlapParams.AddIgnoredActor(InstigatorActor);
		const FCollisionShape StandCap = FCollisionShape::MakeCapsule(28.0f, 58.0f);
		if (World->OverlapBlockingTestByChannel(CandidateLoc + FVector(0.0f, 0.0f, 88.0f), FQuat::Identity, ECC_Pawn, StandCap, OverlapParams))
		{
			const FVector AltLoc = ResolveOpenSideStandLoc(AlternateDir);
			if (!World->OverlapBlockingTestByChannel(AltLoc + FVector(0.0f, 0.0f, 88.0f), FQuat::Identity, ECC_Pawn, StandCap, OverlapParams))
			{
				ChosenDir = AlternateDir;
				CandidateLoc = AltLoc;
			}
		}
	}

	OutStandLoc = CandidateLoc;
	OutFaceRot = FRotator(0.0f, (-ChosenDir).Rotation().Yaw, 0.0f);
}

bool AC_WaterWellActor::BeginDrawWaterWithAnimationAuthoritative(
	AActor* InstigatorActor,
	UEI_InteractableComponent* Interactable)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World) || bIsDrawingInProgress) return false;

	const double Now = World->GetTimeSeconds();
	if (Now - LastDrawServerTime < DrawCooldownSeconds)
	{
		OakhavenSurvivalInternal::SendToast(InstigatorActor, NSLOCTEXT("OakhavenTown", "WellCooldown", "井绳正在拉起，请稍候片刻..."));
		return false;
	}

	bIsDrawingInProgress = true;
	PendingDrawInstigator = InstigatorActor;

	const TSoftObjectPtr<UAnimMontage> DrawMontage(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_WellDraw.AM_C_Gather_WellDraw")));
	const float Delay = OakhavenSurvivalInternal::ResolveInteractionMontageCommitDelay(DrawMontage, 0.75f, 3.0f, 1.9f);
	UEI_InteractableComponent* TargetInteractable = IsValid(Interactable) ? Interactable : WellInteractable.Get();

	auto StartDrawAnimAndTimer = [this, DrawMontage, Delay, WeakTargetInteractable = TWeakObjectPtr<UEI_InteractableComponent>(TargetInteractable)](AActor* Actor)
	{
		UWorld* CurWorld = GetWorld();
		if (!HasAuthority() || !IsValid(CurWorld) || !IsValid(Actor))
		{
			bIsDrawingInProgress = false;
			PendingDrawInstigator.Reset();
			return;
		}
		OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(Actor, TEXT("WaterWell"), true);
		if (UEI_InteractableComponent* EI = WeakTargetInteractable.Get(); IsValid(EI))
		{
			EI->TriggerOneShotInteractionMontage(Actor, DrawMontage);
		}
		CurWorld->GetTimerManager().SetTimer(
			PendingDrawTimerHandle,
			this,
			&AC_WaterWellActor::HandlePendingDrawComplete,
			Delay,
			false);
	};

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InstigatorActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeWellApproachTransform(InstigatorActor, StandLoc, FaceRot);

		FCB_InteractionWalkApproachParams WalkParams;
		WalkParams.TargetLocation = StandLoc;
		WalkParams.TargetRotation = FaceRot;
		WalkParams.TargetActor = this;
		WalkParams.WatchMontage = DrawMontage;
		WalkParams.ActionLockDuration = Delay;
		WalkParams.ArrivalPosToleranceCm = 8.0f;
		WalkParams.ArrivalYawToleranceDeg = 10.0f;
		WalkParams.MaxApproachSeconds = 2.0f;
		WalkParams.bAllowPlayerCancel = true;
		WalkParams.LockReason = TEXT("WaterWell");

		TWeakObjectPtr<AActor> WeakInstigator(InstigatorActor);
		MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInstigator, StartDrawAnimAndTimer](bool bArrived)
		{
			if (!bArrived || !HasAuthority())
			{
				bIsDrawingInProgress = false;
				PendingDrawInstigator.Reset();
				return;
			}
			StartDrawAnimAndTimer(WeakInstigator.Get());
		}));
		return true;
	}

	StartDrawAnimAndTimer(InstigatorActor);
	return true;
}

void AC_WaterWellActor::HandlePendingDrawComplete()
{
	if (!HasAuthority()) return;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingDrawTimerHandle);
	}
	AActor* InstigatorActor = PendingDrawInstigator.Get();
	PendingDrawInstigator.Reset();
	bIsDrawingInProgress = false;
	OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(InstigatorActor, TEXT("WaterWell"), false);

	if (!IsValid(InstigatorActor)) return;
	TryDrawWaterAuthoritative(InstigatorActor);
}

void AC_WaterWellActor::HandleWellInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal)
{
	if (bIsLocal || !HasAuthority() || !IsValid(Interactor)) return;
	BeginDrawWaterWithAnimationAuthoritative(Interactor->GetOwner(), Interactable);
}

void AC_WaterWellActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const { TagContainer.AddTag(OakhavenTags::Interactable_WaterWell); }

bool AC_WaterWellActor::OccupyStation(AActor* WorkerActor)
{
	if (!HasAuthority() || !IsValid(WorkerActor)) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != WorkerActor) return false;
	CurrentOccupant = WorkerActor;
	return true;
}

void AC_WaterWellActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentOccupant.Get() == WorkerActor) CurrentOccupant.Reset();
}

FGameplayTag AC_WaterWellActor::GetStationSkillTag() const { return EGA_Tags::Skill_UniversalEmbodied; }

FTransform AC_WaterWellActor::GetStationWorkTransform() const
{
	FVector StandLoc;
	FRotator FaceRot;
	ComputeWellApproachTransform(nullptr, StandLoc, FaceRot);
	return FTransform(FaceRot, StandLoc);
}

FName AC_WaterWellActor::GetStationAnchorId() const { return IsValid(SmartObjectAffordance) ? SmartObjectAffordance->ObjectId : GetFName(); }
FGameplayTag AC_WaterWellActor::GetInteractablePortTag() const { return OakhavenTags::Interactable_WaterWell; }
FName AC_WaterWellActor::GetInteractablePortId() const { return GetStationAnchorId(); }

FVector AC_WaterWellActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	if (IsValid(RequestingActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeWellApproachTransform(RequestingActor, StandLoc, FaceRot);
		return StandLoc;
	}
	return GetStationWorkTransform().GetLocation();
}

bool AC_WaterWellActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const { return true; }

bool AC_WaterWellActor::ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason)
{
	if (!TryDrawWaterAuthoritative(RequestingActor)) { OutFailureReason = TEXT("Well_Cooldown"); return false; }
	return true;
}

// =================================================================================================
// 4. AC_FishingSpotActor
// =================================================================================================

AC_FishingSpotActor::AC_FishingSpotActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	RodMarkerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RodMarkerMesh"));
	RodMarkerMesh->SetupAttachment(SceneRoot);
	RodMarkerMesh->SetCollisionProfileName(TEXT("NoCollision"));
	RodMarkerMesh->SetRelativeLocation(FVector(12.0f, 10.0f, 18.0f));
	RodMarkerMesh->SetRelativeRotation(FRotator(-52.0f, 0.0f, -10.0f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultRodFinder(
		TEXT("/Game/Mega_Survival_Tools/Models/SM_Fishing_Rod.SM_Fishing_Rod"));
	if (DefaultRodFinder.Succeeded())
	{
		RodMarkerMesh->SetStaticMesh(DefaultRodFinder.Object);
	}

	BucketMarkerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BucketMarkerMesh"));
	BucketMarkerMesh->SetupAttachment(SceneRoot);
	BucketMarkerMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	BucketMarkerMesh->SetRelativeLocation(FVector(-4.0f, 22.0f, 0.0f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultBucketFinder(
		TEXT("/Game/Mega_Survival_Tools/Models/SM_Bucket_Of_Water.SM_Bucket_Of_Water"));
	if (DefaultBucketFinder.Succeeded())
	{
		BucketMarkerMesh->SetStaticMesh(DefaultBucketFinder.Object);
	}

	InteractionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionSphere"));
	InteractionSphere->SetupAttachment(SceneRoot);
	InteractionSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 65.0f));
	InteractionSphere->SetSphereRadius(145.0f);
	InteractionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionSphere->SetCanEverAffectNavigation(false);

	FishingInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("FishingInteractable"));
	FishingInteractable->SetupAttachment(SceneRoot);
	FishingInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 115.0f));
	FishingInteractable->InteractableData.DisplayText = NSLOCTEXT("OakhavenTown", "FishPrompt", "港口垂钓");
	FishingInteractable->InteractableData.TooltipText = NSLOCTEXT("OakhavenTown", "FishTip", "在此垂钓河鱼与贝类（快捷栏手持钓鱼竿渔获翻倍）");
	FishingInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	FishingInteractable->ActionTag = OakhavenTags::Action_Fish;

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("FishingSpot");
	SmartObjectAffordance->DisplayName = NSLOCTEXT("OakhavenTown", "FishSOName", "港口垂钓点");
	SmartObjectAffordance->InteractableTag = OakhavenTags::Interactable_FishingSpot;
	SmartObjectAffordance->SupportedActions = { TEXT("fish"), TEXT("gather"), TEXT("use") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Standing;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = true;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	SmartObjectAffordance->SlotApproachOffset = FVector(-95.0f, 0.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator::ZeroRotator;

	FishingRodTag = OakhavenTags::Item_FishingRod;
	PrimaryFishTag = OakhavenTags::Item_Ingredient_RiverFish;
	BonusShellfishTag = OakhavenTags::Item_Shellfish;
}

void AC_FishingSpotActor::BeginPlay()
{
	Super::BeginPlay();
	if (IsValid(FishingInteractable))
	{
		FishingInteractable->OnInteract.AddDynamic(this, &AC_FishingSpotActor::HandleFishInteracted);
	}
}

void AC_FishingSpotActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingFishReelTimerHandle);
		World->GetTimerManager().ClearTimer(PendingFishTimerHandle);
	}
	if (HasAuthority()) OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(PendingFishInstigator.Get(), TEXT("FishingBareHand"), false);
	PendingFishInstigator.Reset();
	PendingFishInteractable.Reset();
	bIsFishingInProgress = false;
	Super::EndPlay(EndPlayReason);
}

float AC_FishingSpotActor::TakeDamage(
	float DamageAmount,
	FDamageEvent const& DamageEvent,
	AController* EventInstigator,
	AActor* DamageCauser)
{
	(void)DamageEvent;
	if (!HasAuthority() || bIsFishingInProgress || DamageAmount <= 0.0f) return 0.0f;

	AActor* InstigatorActor = IsValid(EventInstigator) && IsValid(EventInstigator->GetPawn())
		? Cast<AActor>(EventInstigator->GetPawn())
		: DamageCauser;
	if (!OakhavenSurvivalInternal::DoesActorHoldToolInHotbar(InstigatorActor, FishingRodTag)) return 0.0f;
	return TryFishAuthoritative(InstigatorActor) ? DamageAmount : 0.0f;
}

bool AC_FishingSpotActor::TryFishAuthoritative(AActor* InstigatorActor)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World)) return false;

	const double Now = World->GetTimeSeconds();
	if (Now - LastFishServerTime < FishCooldownSeconds)
	{
		OakhavenSurvivalInternal::SendToast(InstigatorActor, NSLOCTEXT("OakhavenTown", "FishCooldown", "鱼漂正在下沉，请稍后再提竿..."));
		return false;
	}

	LastFishServerTime = Now;
	UNI_InventoryBaseComponent* Inv = OakhavenSurvivalInternal::ResolveInv(InstigatorActor);
	const bool bHasRod = OakhavenSurvivalInternal::DoesActorHoldToolInHotbar(InstigatorActor, FishingRodTag);

	TArray<FString> CatchParts;
	if (bHasRod)
	{
		const int32 FishQty = FMath::RandRange(1, 2);
		if (IsValid(Inv)) Inv->TryAddItemByTag(PrimaryFishTag, FishQty);
		CatchParts.Add(FString::Printf(TEXT("%s ×%d"), *OakhavenTags::GetItemDisplayName(PrimaryFishTag).ToString(), FishQty));

		if (FMath::FRand() <= 0.45f)
		{
			if (IsValid(Inv)) Inv->TryAddItemByTag(BonusShellfishTag, 1);
			CatchParts.Add(FString::Printf(TEXT("%s ×1"), *OakhavenTags::GetItemDisplayName(BonusShellfishTag).ToString()));
		}

		OakhavenSurvivalInternal::SendToast(InstigatorActor, FText::Format(
			NSLOCTEXT("OakhavenTown", "FishRodSuccess", "垂钓满载而归：获得 {0}"),
			FText::FromString(FString::Join(CatchParts, TEXT("、")))));
	}
	else
	{
		const FGameplayTag CatchTag = (FMath::FRand() <= 0.35f) ? PrimaryFishTag : BonusShellfishTag;
		if (IsValid(Inv)) Inv->TryAddItemByTag(CatchTag, 1);
		OakhavenSurvivalInternal::SendToast(InstigatorActor, FText::Format(
			NSLOCTEXT("OakhavenTown", "FishHandSuccess", "徒手摸鱼获得 {0} ×1（快捷栏手持钓鱼竿可稳定钓获河鱼！）"),
			OakhavenTags::GetItemDisplayName(CatchTag)));
	}
	return true;
}

void AC_FishingSpotActor::ComputeFishingApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FTransform WorkTx = GetStationWorkTransform();
	OutStandLoc = WorkTx.GetLocation();
	OutFaceRot = FRotator(0.0f, WorkTx.GetRotation().Rotator().Yaw, 0.0f);

	// 若默认栈桥垂钓锚点被障碍阻挡，则回退至玩家当前一侧距水边 88cm 面向垂钓点
	if (IsValid(InstigatorActor))
	{
		if (UWorld* World = GetWorld())
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(FishingSpotAnchorCheck), false, this);
			Params.AddIgnoredActor(InstigatorActor);
			if (World->OverlapBlockingTestByChannel(OutStandLoc + FVector(0.0f, 0.0f, 88.0f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(26.0f, 55.0f), Params))
			{
				const FVector AwayDir = (InstigatorActor->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
				if (!AwayDir.IsNearlyZero())
				{
					OutStandLoc = GetActorLocation() + AwayDir * 88.0f;
					OutFaceRot = FRotator(0.0f, (-AwayDir).Rotation().Yaw, 0.0f);
				}
			}
		}
	}
}

bool AC_FishingSpotActor::BeginFishWithAnimationAuthoritative(
	AActor* InstigatorActor,
	UEI_InteractableComponent* Interactable)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World) || bIsFishingInProgress) return false;

	const double Now = World->GetTimeSeconds();
	if (Now - LastFishServerTime < FishCooldownSeconds)
	{
		OakhavenSurvivalInternal::SendToast(InstigatorActor, NSLOCTEXT("OakhavenTown", "FishCooldown", "鱼漂正在下沉，请稍后再提竿..."));
		return false;
	}

	bIsFishingInProgress = true;
	PendingFishInstigator = InstigatorActor;

	const bool bHasRod = OakhavenSurvivalInternal::DoesActorHoldToolInHotbar(InstigatorActor, FishingRodTag);
	const TCHAR* MontagePath = bHasRod
		? TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_FishCast.AM_C_Gather_FishCast")
		: TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_ForageBush.AM_C_Gather_ForageBush");
	const TSoftObjectPtr<UAnimMontage> FishMontage((FSoftObjectPath(MontagePath)));
	UEI_InteractableComponent* TargetInteractable = IsValid(Interactable) ? Interactable : FishingInteractable.Get();
	PendingFishInteractable = TargetInteractable;
	const float LockSec = bHasRod ? 1.65f : OakhavenSurvivalInternal::ResolveInteractionMontageCommitDelay(FishMontage, 0.75f, 2.4f, 1.2f);

	auto StartFishAnimAndTimers = [this, bHasRod, FishMontage, WeakTargetInteractable = TWeakObjectPtr<UEI_InteractableComponent>(TargetInteractable)](AActor* Actor)
	{
		UWorld* CurWorld = GetWorld();
		if (!HasAuthority() || !IsValid(CurWorld) || !IsValid(Actor))
		{
			bIsFishingInProgress = false;
			PendingFishInstigator.Reset();
			PendingFishInteractable.Reset();
			return;
		}
		if (!bHasRod) OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(Actor, TEXT("FishingBareHand"), true);
		if (UEI_InteractableComponent* EI = WeakTargetInteractable.Get(); IsValid(EI))
		{
			EI->TriggerOneShotInteractionMontage(Actor, FishMontage);
		}

		if (bHasRod)
		{
			// 串联抛竿 (AM_C_Gather_FishCast) -> 收竿提鱼 (AM_C_Gather_FishReel) 完整闭环
			const float CastPhaseSeconds = 1.50f;
			const float TotalFishDuration = 3.20f;
			CurWorld->GetTimerManager().SetTimer(
				PendingFishReelTimerHandle,
				this,
				&AC_FishingSpotActor::HandlePendingFishReel,
				CastPhaseSeconds,
				false);
			CurWorld->GetTimerManager().SetTimer(
				PendingFishTimerHandle,
				this,
				&AC_FishingSpotActor::HandlePendingFishComplete,
				TotalFishDuration,
				false);
		}
		else
		{
			const float Delay = OakhavenSurvivalInternal::ResolveInteractionMontageCommitDelay(FishMontage, 0.75f, 2.4f, 1.2f);
			CurWorld->GetTimerManager().SetTimer(
				PendingFishTimerHandle,
				this,
				&AC_FishingSpotActor::HandlePendingFishComplete,
				Delay,
				false);
		}
	};

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InstigatorActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeFishingApproachTransform(InstigatorActor, StandLoc, FaceRot);

		FCB_InteractionWalkApproachParams WalkParams;
		WalkParams.TargetLocation = StandLoc;
		WalkParams.TargetRotation = FaceRot;
		WalkParams.TargetActor = this;
		WalkParams.WatchMontage = FishMontage;
		WalkParams.ActionLockDuration = LockSec;
		WalkParams.ArrivalPosToleranceCm = 8.0f;
		WalkParams.ArrivalYawToleranceDeg = 10.0f;
		WalkParams.MaxApproachSeconds = 2.0f;
		WalkParams.bAllowPlayerCancel = true;
		WalkParams.LockReason = TEXT("FishCast");

		TWeakObjectPtr<AActor> WeakInstigator(InstigatorActor);
		MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInstigator, StartFishAnimAndTimers](bool bArrived)
		{
			if (!bArrived || !HasAuthority())
			{
				bIsFishingInProgress = false;
				PendingFishInstigator.Reset();
				PendingFishInteractable.Reset();
				return;
			}
			StartFishAnimAndTimers(WeakInstigator.Get());
		}));
		return true;
	}

	StartFishAnimAndTimers(InstigatorActor);
	return true;
}

void AC_FishingSpotActor::HandlePendingFishReel()
{
	if (!HasAuthority()) return;
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(PendingFishReelTimerHandle);
	if (!bIsFishingInProgress) return;

	AActor* InstigatorActor = PendingFishInstigator.Get();
	UEI_InteractableComponent* TargetInteractable = PendingFishInteractable.IsValid() ? PendingFishInteractable.Get() : FishingInteractable.Get();
	if (!IsValid(InstigatorActor) || !IsValid(TargetInteractable)) return;

	const TSoftObjectPtr<UAnimMontage> ReelMontage(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_FishReel.AM_C_Gather_FishReel")));
	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InstigatorActor))
	{
		MotionComp->BeginAlignToInteractable(this, ReelMontage, TEXT("FishReel"), 80.0f, 145.0f, 0.14f, 1.75f, false);
	}
	TargetInteractable->TriggerOneShotInteractionMontage(InstigatorActor, ReelMontage);
}

void AC_FishingSpotActor::HandlePendingFishComplete()
{
	if (!HasAuthority()) return;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingFishReelTimerHandle);
		World->GetTimerManager().ClearTimer(PendingFishTimerHandle);
	}
	AActor* InstigatorActor = PendingFishInstigator.Get();
	PendingFishInstigator.Reset();
	PendingFishInteractable.Reset();
	bIsFishingInProgress = false;
	OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(InstigatorActor, TEXT("FishingBareHand"), false);

	if (!IsValid(InstigatorActor)) return;
	TryFishAuthoritative(InstigatorActor);
}

void AC_FishingSpotActor::HandleFishInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal)
{
	if (bIsLocal || !HasAuthority() || !IsValid(Interactor)) return;
	BeginFishWithAnimationAuthoritative(Interactor->GetOwner(), Interactable);
}

void AC_FishingSpotActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const { TagContainer.AddTag(OakhavenTags::Interactable_FishingSpot); }

bool AC_FishingSpotActor::OccupyStation(AActor* WorkerActor)
{
	if (!HasAuthority() || !IsValid(WorkerActor)) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != WorkerActor) return false;
	CurrentOccupant = WorkerActor;
	return true;
}

void AC_FishingSpotActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentOccupant.Get() == WorkerActor) CurrentOccupant.Reset();
}

FGameplayTag AC_FishingSpotActor::GetStationSkillTag() const { return EGA_Tags::Skill_UniversalEmbodied; }

FTransform AC_FishingSpotActor::GetStationWorkTransform() const
{
	const FVector Pos = GetActorTransform().TransformPosition(FVector(-95.0f, 0.0f, 0.0f));
	return FTransform(GetActorRotation(), Pos);
}

FName AC_FishingSpotActor::GetStationAnchorId() const { return IsValid(SmartObjectAffordance) ? SmartObjectAffordance->ObjectId : GetFName(); }
FGameplayTag AC_FishingSpotActor::GetInteractablePortTag() const { return OakhavenTags::Interactable_FishingSpot; }
FName AC_FishingSpotActor::GetInteractablePortId() const { return GetStationAnchorId(); }

FVector AC_FishingSpotActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	return GetStationWorkTransform().GetLocation();
}

bool AC_FishingSpotActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const { return true; }

bool AC_FishingSpotActor::ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason)
{
	if (!TryFishAuthoritative(RequestingActor)) { OutFailureReason = TEXT("Fish_Cooldown"); return false; }
	return true;
}

// =================================================================================================
// 5. AC_WindmillBladeRotatorActor
// =================================================================================================

AC_WindmillBladeRotatorActor::AC_WindmillBladeRotatorActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AC_WindmillBladeRotatorActor::BeginPlay()
{
	Super::BeginPlay();
	TryBindBladeActor();
}

void AC_WindmillBladeRotatorActor::TryBindBladeActor()
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	float BestDistSq = FMath::Square(FMath::Max(100.0f, SearchRadiusCm));
	AStaticMeshActor* BestBlade = nullptr;

	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		AStaticMeshActor* Candidate = *It;
		if (!IsValid(Candidate)) continue;
		UStaticMeshComponent* Comp = Candidate->GetStaticMeshComponent();
		if (!IsValid(Comp) || !IsValid(Comp->GetStaticMesh())) continue;
		if (!Comp->GetStaticMesh()->GetName().Contains(TEXT("SM_Mill_Fan"), ESearchCase::IgnoreCase)) continue;

		const float DistSq = FVector::DistSquared(GetActorLocation(), Candidate->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestBlade = Candidate;
		}
	}

	if (IsValid(BestBlade))
	{
		if (UStaticMeshComponent* Comp = BestBlade->GetStaticMeshComponent())
		{
			Comp->SetMobility(EComponentMobility::Movable);
		}
		BoundBladeActor = BestBlade;
	}
}

void AC_WindmillBladeRotatorActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!BoundBladeActor.IsValid())
	{
		RetryBindElapsed += DeltaSeconds;
		if (RetryBindElapsed >= 1.5f)
		{
			RetryBindElapsed = 0.0f;
			TryBindBladeActor();
		}
		return;
	}

	const FVector Axis = LocalRotationAxis.GetSafeNormal();
	if (Axis.IsNearlyZero()) return;

	const FQuat DeltaQ(Axis, FMath::DegreesToRadians(RotationSpeedDegPerSec * DeltaSeconds));
	BoundBladeActor->AddActorLocalRotation(DeltaQ);
}
