// Copyright @Cooker Dev / NormalInventory

#include "Framework/NI_DemoGameMode.h"
#include "Framework/NI_DemoCharacter.h"
#include "Framework/NI_DemoPlayerController.h"
#include "Actors/NI_InventoryInteractableActor.h"
#include "Actors/NI_InventoryInteractionComponent.h"
#include "Actors/NI_ItemBaseActor.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_ItemComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Data/NI_ItemDefinition.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Subsystems/NI_PickupPersistenceSubsystem.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemFragment.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagContainer.h"
#include "UObject/UnrealType.h"

ANI_DemoGameMode::ANI_DemoGameMode()
{
	DefaultPawnClass = ANI_DemoCharacter::StaticClass();
	PlayerControllerClass = ANI_DemoPlayerController::StaticClass();
}

void ANI_DemoGameMode::BeginPlay()
{
	Super::BeginPlay();

	UNI_ItemRegistrySubsystem* Registry = UNI_ItemRegistrySubsystem::Get(this);
	if (!Registry) return;

	Registry->RebuildDefinitionCache();

	static const TCHAR* const DemoAssetPaths[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_RedPotion_S.DA_Demo_RedPotion_S"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_RedPotion_L.DA_Demo_RedPotion_L"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_BluePotion_S.DA_Demo_BluePotion_S"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_BluePotion_L.DA_Demo_BluePotion_L"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ShrinkPotion.DA_Demo_ShrinkPotion"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_Seed.DA_Demo_Seed"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_FireFernFruit.DA_Demo_FireFernFruit"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_LuminDaisy.DA_Demo_LuminDaisy"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ScorchWeapon.DA_Demo_ScorchWeapon"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_WateringCan.DA_Demo_WateringCan"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_Torch.DA_Demo_Torch"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_QuestRelic.DA_Demo_QuestRelic"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_TestFurniture.DA_Demo_TestFurniture"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_BuyOnlyCoupon.DA_Demo_BuyOnlyCoupon"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_SellOnlyGold.DA_Demo_SellOnlyGold"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ContainerBag.DA_Demo_ContainerBag"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ExternalSword.DA_Demo_ExternalSword"),
		TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_NoIconItem.DA_Demo_NoIconItem")
	};
	for (const TCHAR* AssetPath : DemoAssetPaths)
	{
		if (UNI_ItemDefinition* Def = LoadObject<UNI_ItemDefinition>(nullptr, AssetPath))
		{
			Registry->RegisterItemDefinition(Def);
		}
	}

	const TArray<FGameplayTag> DemoTags = {
		GameItems::Consumables::Potions::Red::Small.GetTag(),
		GameItems::Consumables::Potions::Red::Large.GetTag(),
		GameItems::Consumables::Potions::Blue::Small.GetTag(),
		GameItems::Consumables::Potions::Blue::Large.GetTag(),
		GameItems::Consumables::Potions::Shrink.GetTag(),
		GameItems::Materials::Seed.GetTag(),
		GameItems::Craftables::FireFernFruit.GetTag(),
		GameItems::Craftables::LuminDaisy.GetTag(),
		GameItems::Craftables::ScorchPetalBlossom.GetTag(),
		GameItems::Tools::WateringCan.GetTag(),
		GameItems::Tools::Torch.GetTag(),
		GameItems::Quest::Relic.GetTag(),
		GameItems::Consumables::BuyOnly.GetTag(),
		GameItems::Materials::SellOnlyGold.GetTag(),
		GameItems::Container.GetTag(),
		GameItems::BuildAsset::TestFurniture.GetTag(),
		GameItems::BuildAsset::TestPlant.GetTag(),
		GameItems::Weapons::ExternalSword.GetTag()
	};

	Registry->PreloadItemDefinitions(DemoTags);

	UWorld* World = GetWorld();
	if (!World) return;

	static const TPair<FName, const TCHAR*> ShopPromptEntries[] = {
		{ TEXT("Shop_InfiniteGeneral"), TEXT("1号店：无限杂货铺（支持买卖）") },
		{ TEXT("Shop_FinitePawnshop"), TEXT("2号店：有限资金典当行（150G · 限售/收购）") },
		{ TEXT("Shop_AsymmetricPricing"), TEXT("3号店：非对称定价收购商") },
		{ TEXT("Shop_SellOnlyToPlayer"), TEXT("4号店：单向售货亭（仅售不收）") }
	};

	for (TActorIterator<ANI_InventoryInteractableActor> It(World); It; ++It)
	{
		ANI_InventoryInteractableActor* Interactable = *It;
		if (!IsValid(Interactable)) continue;
		UNI_InventoryBaseComponent* InvComp = Interactable->GetInventoryComponent();
		const FName InvId = InvComp ? InvComp->GetPersistentInventoryId() : NAME_None;
		const FString ActorName = Interactable->GetName();

		for (const TPair<FName, const TCHAR*>& Entry : ShopPromptEntries)
		{
			if (InvId == Entry.Key || ActorName.Contains(Entry.Key.ToString()))
			{
				if (UNI_InventoryInteractionComponent* ShopInteractComp = Interactable->FindComponentByClass<UNI_InventoryInteractionComponent>())
				{
					ShopInteractComp->SetDisplayText(FText::FromString(Entry.Value));
				}
				break;
			}
		}

		if (!InvComp) continue;

		if (InvComp->GetPersistentInventoryId() == TEXT("Shop_SellOnlyToPlayer") || Interactable->GetName().Contains(TEXT("Shop_SellOnlyToPlayer")))
		{
			if (UNI_InventoryItem* Slot0Item = InvComp->GetItemAtSlot(0))
			{
				if (Slot0Item->GetItemTypeTag().MatchesTagExact(GameItems::Tools::Torch.GetTag()))
				{
					if (const FNI_DurabilityFragment* OldDur = Slot0Item->GetItemManifest().GetFragment<FNI_DurabilityFragment>())
					{
						if (OldDur->GetMaxDurability() < 60.0f || OldDur->ShouldRemoveWhenDepleted())
						{
							FNI_DurabilityFragment FixedDur = *OldDur;
							FixedDur.SetMaxDurability(60.0f);
							FixedDur.SetCurrentDurability(60.0f);
							FixedDur.SetRemoveWhenDepleted(false);
							InvComp->SetInventoryItemFragment(
								Slot0Item,
								FragmentTags::DurabilityFragment.GetTag(),
								TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(FixedDur),
								true);
						}
					}
				}
			}
		}

		if (InvComp->GetPersistentInventoryId() == TEXT("WorldChest_ZoneH_01") || Interactable->GetName().Contains(TEXT("Chest_Persistent")))
		{
			InitialZoneHChestSaveData = InvComp->CaptureInventorySaveData();
			bHasInitialZoneHChestSnapshot = true;
		}
	}

	UNI_ItemDefinition* DummySeedDef = UNI_ItemRegistrySubsystem::FindDefinition(this, GameItems::Materials::Seed.GetTag());
	if (!DummySeedDef) DummySeedDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_Seed.DA_Demo_Seed"));
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Pawn = *It;
		if (!IsValid(Pawn)) continue;
		UNI_InventoryBaseComponent* InvComp = Pawn->FindComponentByClass<UNI_InventoryBaseComponent>();
		if (!InvComp) continue;
		if (InvComp->GetPersistentInventoryId() == TEXT("Demo_NPC_LootDummy") && InvComp->GetAllInventoryItems().IsEmpty())
		{
			FNI_InventorySaveData SeedSave = InvComp->CaptureInventorySaveData();
			SeedSave.InventoryId = FName(TEXT("Demo_NPC_LootDummy"));
			SeedSave.bUsesExplicitInventoryId = true;
			SeedSave.StorageMode = ENI_InventoryStorageMode::Itemized;
			if (SeedSave.InventorySlotCount <= 0) SeedSave.InventorySlotCount = 10;
			SeedSave.bAllowExternalInteraction = true;
			SeedSave.bAllowPlayerInteraction = true;

			FNI_InventoryItemSaveData SeedEntry;
			SeedEntry.SlotIndex = 0;
			SeedEntry.StackCount = 5;
			SeedEntry.ItemTag = DummySeedDef ? DummySeedDef->GetItemTag() : GameItems::Materials::Seed.GetTag();
			SeedEntry.ItemDefinition = DummySeedDef;
			if (DummySeedDef)
			{
				SeedEntry.ItemManifest = DummySeedDef->BuildManifest(5);
			}
			else
			{
				SeedEntry.ItemManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
				SeedEntry.ItemManifest.SetItemCategory(ENI_ItemCategory::Craftable);
				SeedEntry.ItemManifest.EnsureValidInstanceId();
				FNI_StackableFragment StackFrag;
				StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
				StackFrag.SetMaxStackSize(99);
				StackFrag.SetStackCount(5);
				SeedEntry.ItemManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));
			}
			SeedSave.Items.Add(SeedEntry);
			InvComp->ApplyInventorySaveData(SeedSave);
		}
	}

	InitialZoneHPickups.Reset();
	for (TActorIterator<ANI_ItemBaseActor> It(World); It; ++It)
	{
		ANI_ItemBaseActor* Pickup = *It;
		if (!IsValid(Pickup)) continue;
		const FVector Loc = Pickup->GetActorLocation();
		if (Loc.X <= 0.0f || Loc.Y < 6000.0f) continue;

		UNI_ItemComponent* ItemComp = Pickup->GetItemComponent();
		if (!ItemComp) continue;

		FNI_DemoZoneHPickupSnapshot Snap;
		Snap.ActorClass = Pickup->GetClass();
		Snap.InitialTransform = Pickup->GetActorTransform();
		Snap.InitialManifest = ItemComp->GetItemManifest();
		Snap.PersistentPickupId = ItemComp->GetPersistentPickupId();
		Snap.InitialQuantity = ItemComp->GetPickupQuantity();
		Snap.HighlightQuality = Pickup->GetHighlightQuality();
		Snap.bIsDriftTarget = Pickup->GetName().Contains(TEXT("Pickup_Persist_PhysicsDrift")) || Snap.PersistentPickupId.IsNone();
		if (UNI_ItemDefinition* Def = UNI_ItemRegistrySubsystem::FindDefinition(this, Snap.InitialManifest.GetItemTypeTag()))
		{
			Snap.ItemDefinition = Def;
		}
		InitialZoneHPickups.Add(MoveTemp(Snap));
	}
}

void ANI_DemoGameMode::ResetDemoWorldState(ANI_DemoPlayerController* RequestingPC)
{
	UWorld* World = GetWorld();
	if (!World) return;

	auto ResetSinglePlayerController = [](ANI_DemoPlayerController* TargetPC)
	{
		if (!IsValid(TargetPC)) return;
		if (ANI_DemoCharacter* DemoChar = Cast<ANI_DemoCharacter>(TargetPC->GetPawn()))
		{
			DemoChar->UnequipItem(DemoChar, Equipment::Slot::MainHand.GetTag());
			DemoChar->UnequipItem(DemoChar, Equipment::Slot::OffHand.GetTag());
		}
		if (UNI_InventoryBaseComponent* MainInv = TargetPC->GetMainInventory())
		{
			if (MainInv->HasActiveInventoryInteraction()) MainInv->EndInventoryInteraction();
			FNI_InventorySaveData CleanMain = MainInv->CaptureInventorySaveData();
			CleanMain.Items.Reset();
			CleanMain.LostAndFoundItems.Reset();
			CleanMain.EquippedItems.Reset();
			CleanMain.SlotFilterRules.Reset();
			CleanMain.ContainerAllowedItemTags.Reset();
			CleanMain.ContainerBlockedItemTags.Reset();
			CleanMain.Money = 500;
			CleanMain.InventorySlotCount = 20;
			CleanMain.HotbarSlotCount = 5;
			CleanMain.SelectedHotbarIndex = 0;
			CleanMain.bAllowNestedContainers = true;
			MainInv->ApplyInventorySaveData(CleanMain);
		}
		if (UNI_InventoryBaseComponent* AuxInv = TargetPC->GetBuildingLightweightInventory())
		{
			FNI_InventorySaveData CleanAux = AuxInv->CaptureInventorySaveData();
			CleanAux.LightweightItems.Reset();
			CleanAux.Items.Reset();
			CleanAux.Money = 0;
			AuxInv->ApplyInventorySaveData(CleanAux);
		}
	};

	TSet<ANI_DemoPlayerController*> ResetControllers;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (ANI_DemoPlayerController* PlayerPC = Cast<ANI_DemoPlayerController>(It->Get()))
		{
			ResetControllers.Add(PlayerPC);
			ResetSinglePlayerController(PlayerPC);
		}
	}
	if (IsValid(RequestingPC) && !ResetControllers.Contains(RequestingPC))
	{
		ResetSinglePlayerController(RequestingPC);
	}

	if (bHasInitialZoneHChestSnapshot)
	{
		for (TActorIterator<ANI_InventoryInteractableActor> It(World); It; ++It)
		{
			ANI_InventoryInteractableActor* Interactable = *It;
			if (!IsValid(Interactable)) continue;
			UNI_InventoryBaseComponent* InvComp = Interactable->GetInventoryComponent();
			if (!InvComp) continue;
			if (InvComp->GetPersistentInventoryId() == TEXT("WorldChest_ZoneH_01") || Interactable->GetName().Contains(TEXT("Chest_Persistent")))
			{
				InvComp->ApplyInventorySaveData(InitialZoneHChestSaveData);
				break;
			}
		}
	}

	if (UNI_PickupPersistenceSubsystem* PersistSubsys = World->GetSubsystem<UNI_PickupPersistenceSubsystem>())
	{
		PersistSubsys->SetPickedUpActorIds(TArray<FString>());
		PersistSubsys->SetPartialPickupQuantities(TMap<FString, int32>());
	}

	TArray<ANI_ItemBaseActor*> ExistingZoneHPickups;
	for (TActorIterator<ANI_ItemBaseActor> It(World); It; ++It)
	{
		ANI_ItemBaseActor* Pickup = *It;
		if (!IsValid(Pickup)) continue;
		const FVector Loc = Pickup->GetActorLocation();
		if (Loc.X > 0.0f && Loc.Y >= 6000.0f) ExistingZoneHPickups.Add(Pickup);
	}
	for (ANI_ItemBaseActor* OldPickup : ExistingZoneHPickups)
	{
		if (IsValid(OldPickup)) OldPickup->Destroy();
	}

	FProperty* QualityProp = ANI_ItemBaseActor::StaticClass()->FindPropertyByName(TEXT("HighlightQuality"));
	FProperty* DefProp = UNI_ItemComponent::StaticClass()->FindPropertyByName(TEXT("ItemDefinition"));

	for (const FNI_DemoZoneHPickupSnapshot& Snap : InitialZoneHPickups)
	{
		UClass* ClassToSpawn = Snap.ActorClass ? Snap.ActorClass.Get() : ANI_ItemBaseActor::StaticClass();
		ANI_ItemBaseActor* Respawned = World->SpawnActorDeferred<ANI_ItemBaseActor>(
			ClassToSpawn,
			Snap.InitialTransform,
			nullptr,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Respawned) continue;

		if (QualityProp)
		{
			*QualityProp->ContainerPtrToValuePtr<ENI_ItemQuality>(Respawned) = Snap.HighlightQuality;
		}
		if (UNI_ItemComponent* ItemComp = Respawned->GetItemComponent())
		{
			FName EffectivePersistentId = Snap.PersistentPickupId;
			if (EffectivePersistentId.IsNone() && Snap.bIsDriftTarget)
			{
				EffectivePersistentId = FName(TEXT("Demo_ZoneH_PhysicsDrift"));
			}
			ItemComp->SetPersistentPickupId(EffectivePersistentId);
			ItemComp->SetPersistDynamicPickup(!EffectivePersistentId.IsNone());
			ItemComp->SetPickupQuantity(Snap.InitialQuantity);
			if (DefProp && !Snap.ItemDefinition.IsNull())
			{
				*DefProp->ContainerPtrToValuePtr<TSoftObjectPtr<UNI_ItemDefinition>>(ItemComp) = Snap.ItemDefinition;
			}
			ItemComp->InitItemManifest(Snap.InitialManifest);
		}
		if (Snap.bIsDriftTarget)
		{
			Respawned->Tags.AddUnique(FName(TEXT("Pickup_Persist_PhysicsDrift")));
		}
		Respawned->FinishSpawning(Snap.InitialTransform);
	}
}
