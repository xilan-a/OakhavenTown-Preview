// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/HB_BuildModeViewModel.h"

#include "Actors/HB_ParcelRuntimeActor.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Data/HB_AssetDefinitions.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Engine/AssetManager.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "Modules/HB_BuildCommands.h"
#include "Ports/IHB_InventoryAdapter.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Solvers/HB_PlacementValidation.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Types/HB_InfoMessageTags.h"
#include "UI/HB_AssetCatalogEntryViewModel.h"

UHB_BuildModeViewModel::UHB_BuildModeViewModel()
{
}

void UHB_BuildModeViewModel::Initialize(UHB_BuildModeSubsystem* InSubsystem)
{
	if (!InSubsystem) return;

	WeakSubsystem = InSubsystem;
	CachedCycleVariantAction.Reset();
	CachedCycleKeyName = FText::GetEmpty();
	bHasCachedCycleKeyName = false;
	RefreshAll();
	if (AssetCatalogEntries.IsEmpty() && !WeakPlayerController.IsValid())
	{
		// 若本地 PlayerController 已经通过桥接拥有建造背包，则交由 BindBuildingInventory 决定目录（空背包保持为空，避免被默认资产目录污染）
		APlayerController* OwningPC = nullptr;
		if (const ULocalPlayer* LP = InSubsystem->GetLocalPlayer())
		{
			OwningPC = LP->GetPlayerController(InSubsystem->GetWorld());
		}
		TSharedPtr<IHB_InventoryAdapter> Adapter = OwningPC ? FHB_BridgeRegistry::GetInventoryAdapter(OwningPC) : nullptr;
		if (!Adapter || !Adapter->HasBuildingInventory(OwningPC))
		{
			PopulateCatalogFromAssetRegistry();
		}
	}
}

void UHB_BuildModeViewModel::BindBuildingInventory(APlayerController* InPC)
{
	if (!IsValid(InPC))
	{
		UnbindBuildingInventory();
		return;
	}

	if (WeakPlayerController.Get() == InPC)
	{
		RebuildCatalogFromBuildingInventory();
		return;
	}

	UnbindBuildingInventory();
	WeakPlayerController = InPC;

	if (TSharedPtr<IHB_InventoryAdapter> Adapter = FHB_BridgeRegistry::GetInventoryAdapter(InPC))
	{
		BoundInventoryAdapter = Adapter;
		InventoryChangedHandle = Adapter->BindOnInventoryChanged(
			InPC, FSimpleDelegate::CreateUObject(this, &UHB_BuildModeViewModel::HandleInventoryChanged));
	}

	RebuildCatalogFromBuildingInventory();
}

void UHB_BuildModeViewModel::UnbindBuildingInventory()
{
	APlayerController* PC = WeakPlayerController.Get();
	if (InventoryChangedHandle.IsValid())
	{
		TSharedPtr<IHB_InventoryAdapter> Adapter = BoundInventoryAdapter.Pin();
		if (!Adapter.IsValid()) Adapter = FHB_BridgeRegistry::GetInventoryAdapter(PC ? static_cast<const UObject*>(PC) : static_cast<const UObject*>(this));
		if (Adapter.IsValid())
		{
			Adapter->UnbindOnInventoryChanged(PC, InventoryChangedHandle);
		}
	}
	BoundInventoryAdapter.Reset();
	InventoryChangedHandle.Reset();
	WeakPlayerController.Reset();
}

void UHB_BuildModeViewModel::Deinitialize()
{
	UnbindBuildingInventory();
	WeakSubsystem.Reset();
	CachedCycleVariantAction.Reset();
	CachedCycleKeyName = FText::GetEmpty();
	bHasCachedCycleKeyName = false;
	ClearAssetCatalog();
	SyncBuildModeActive(false);
	SyncBuildSessionActive(false);
	SyncActiveAsset(nullptr);
	SyncValidation(false, EBuildValidationResult::Invalid, FText::GetEmpty());
	SyncParcel(FParcelId(), FText::GetEmpty(), 0, 0, 0);
	SyncVariantStatusText(FText::GetEmpty());
	SyncCommandQueueState(0, false, false);
	SyncSelectedEntry(nullptr);
}

void UHB_BuildModeViewModel::RefreshState()
{
	RefreshAll();
}

void UHB_BuildModeViewModel::RebuildCatalogFromBuildingInventory()
{
	APlayerController* PC = WeakPlayerController.Get();
	if (!PC) return;

	TSharedPtr<IHB_InventoryAdapter> Adapter = FHB_BridgeRegistry::GetInventoryAdapter(PC);
	if (!Adapter)
	{
		PopulateCatalogFromAssetRegistry();
		return;
	}

	const TArray<FHB_InventoryBackpackEntry> Owned = Adapter->EnumerateOwnedBuildingAssets(PC);
	if (Owned.IsEmpty())
	{
		if (Adapter->HasBuildingInventory(PC))
		{
			RebuildCatalogEntriesInternal({}, nullptr);
			OnAssetCatalogRebuilt.Broadcast();
			return;
		}
		PopulateCatalogFromAssetRegistry();
		return;
	}

	TArray<UBuildingAssetDefinition*> AssetDefs;
	TArray<int32> Quantities;
	AssetDefs.Reserve(Owned.Num());
	Quantities.Reserve(Owned.Num());
	for (const FHB_InventoryBackpackEntry& Entry : Owned)
	{
		if (!Entry.AssetDefinition) continue;
		AssetDefs.Add(Entry.AssetDefinition);
		const int32 ResolvedQty = Entry.AssetDefinition->InventoryItemTag.IsValid() ? Entry.Quantity : 99;
		Quantities.Add(ResolvedQty);
	}

	RebuildCatalogEntriesInternal(AssetDefs, &Quantities);
	OnAssetCatalogRebuilt.Broadcast();
}

void UHB_BuildModeViewModel::PopulateCatalogFromAssetRegistry()
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	UWorld* World = Subsystem ? Subsystem->GetWorld() : GetWorld();
	UHB_BuildAssetRegistry* Registry = UHB_BuildAssetRegistry::Get(World);

	TArray<UBuildingAssetDefinition*> Assets;
	const UHB_BuildModeSettings* Settings = GetDefault<UHB_BuildModeSettings>();
	if (Settings && Settings->DefaultBuildingAssets.Num() > 0)
	{
		for (const TSoftObjectPtr<UBuildingAssetDefinition>& SoftDef : Settings->DefaultBuildingAssets)
		{
			if (UBuildingAssetDefinition* Def = SoftDef.LoadSynchronous())
			{
				Assets.AddUnique(Def);
			}
		}
	}
	else
	{
		static const TArray<FString> DefaultElementPaths = {
			TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Floor.DA_HB_Floor"),
			TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Wall.DA_HB_Wall"),
			TEXT("/HomelandBuilder/Data/Buildings/DA_HB_WallDecor.DA_HB_WallDecor"),
			TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"),
			TEXT("/HomelandBuilder/Data/Buildings/DA_HB_TableDecor.DA_HB_TableDecor"),
			TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Ceiling.DA_HB_Ceiling"),
			TEXT("/HomelandBuilder/Data/Buildings/DA_HB_CeilingDecor.DA_HB_CeilingDecor")
		};

		for (const FString& PathStr : DefaultElementPaths)
		{
			if (UBuildingAssetDefinition* Def = Cast<UBuildingAssetDefinition>(FSoftObjectPath(PathStr).TryLoad()))
			{
				Assets.AddUnique(Def);
			}
		}
	}

	if (Registry && WeakPlayerController.IsValid())
	{
		const FString& PreferredPrefix = Registry->GetPreferredAssetPathPrefix();
		for (UBuildingAssetDefinition* Def : Registry->GetAllBuildingAssetDefinitions())
		{
			if (!Def || Def->PreviewMesh.IsNull()) continue;
			if (Cast<UHBF_PlantAssetDefinition>(Def) != nullptr) continue;

			if (!PreferredPrefix.IsEmpty() && !Def->GetPathName().StartsWith(PreferredPrefix)) continue;
			Assets.AddUnique(Def);
		}
	}

	TArray<int32> Quantities;
	Quantities.Init(99, Assets.Num());
	RebuildCatalogEntriesInternal(Assets, &Quantities);
	OnAssetCatalogRebuilt.Broadcast();
}

void UHB_BuildModeViewModel::HandleInventoryChanged()
{
	RebuildCatalogFromBuildingInventory();
}

bool UHB_BuildModeViewModel::IsInitialized() const
{
	return WeakSubsystem.IsValid();
}

void UHB_BuildModeViewModel::RebuildCatalogEntriesInternal(
	const TArray<UBuildingAssetDefinition*>& InAssets,
	const TArray<int32>* InQuantities)
{
	TArray<TObjectPtr<UHB_AssetCatalogEntryViewModel>> NewEntries;
	NewEntries.Reserve(InAssets.Num());

	const UBuildingAssetDefinition* DesiredSelectedAsset = nullptr;
	if (const UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get())
	{
		DesiredSelectedAsset = Subsystem->IsBuildModeActive() ? Subsystem->GetActiveAssetDefinition() : nullptr;
	}
	else if (SelectedEntry)
	{
		DesiredSelectedAsset = SelectedEntry->GetAssetDefinition();
	}

	UHB_AssetCatalogEntryViewModel* RetainedSelected = nullptr;

	for (int32 Index = 0; Index < InAssets.Num(); ++Index)
	{
		UBuildingAssetDefinition* Asset = InAssets[Index];
		if (!Asset) continue;

		UHB_AssetCatalogEntryViewModel* Entry = NewObject<UHB_AssetCatalogEntryViewModel>(this);
		Entry->SetAssetDefinition(Asset);

		if (InQuantities && InQuantities->IsValidIndex(Index))
		{
			Entry->SetQuantity((*InQuantities)[Index]);
		}

		if (DesiredSelectedAsset && DesiredSelectedAsset == Asset && !RetainedSelected)
		{
			Entry->SetSelected(true);
			RetainedSelected = Entry;
		}

		NewEntries.Add(Entry);
	}

	AssetCatalogEntries = MoveTemp(NewEntries);
	SyncSelectedEntry(RetainedSelected);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetAssetCatalogEntries);
}

void UHB_BuildModeViewModel::SetAssetCatalog(const TArray<UBuildingAssetDefinition*>& InAssets)
{
	RebuildCatalogEntriesInternal(InAssets, nullptr);
	OnAssetCatalogRebuilt.Broadcast();
}

void UHB_BuildModeViewModel::ClearAssetCatalog()
{
	if (AssetCatalogEntries.Num() == 0 && SelectedEntry == nullptr) return;

	AssetCatalogEntries.Reset();
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetAssetCatalogEntries);

	SyncSelectedEntry(nullptr);
}

void UHB_BuildModeViewModel::RequestSelectAsset(UHB_AssetCatalogEntryViewModel* Entry)
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return;

	UBuildingAssetDefinition* TargetAsset = Entry ? Entry->GetAssetDefinition() : nullptr;
	if (!TargetAsset) return;

	// 已绑定建造背包时：数量 0 表示玩家不持有该资产，禁止选中（防止预测扣到负数）。
	// 没绑定背包时（开发/调试场景）默认放行。无 ItemTag 的核心建筑构件永远放行。
	if (WeakPlayerController.IsValid() && TargetAsset->InventoryItemTag.IsValid() && Entry && !Entry->IsAvailable())
	{
		Subsystem->RequestInfoMessage(HB_InfoMessageTags::Build_Failure_InsufficientResources);
		return;
	}

	if (Subsystem->IsBuildModeActive())
	{
		Subsystem->SetActiveAssetDefinition(TargetAsset);
	}
	else
	{
		Subsystem->StartBuildMode(TargetAsset);
	}

	SyncSelectedEntry(Entry);
	RefreshAll();
}

void UHB_BuildModeViewModel::RequestStartBuildMode(UBuildingAssetDefinition* InAssetDefinition)
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem || !InAssetDefinition) return;

	Subsystem->StartBuildMode(InAssetDefinition);
	RefreshAll();
}

void UHB_BuildModeViewModel::RequestStopBuildMode()
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return;

	Subsystem->StopBuildMode();
	RefreshAll();
}

void UHB_BuildModeViewModel::RequestExitBuildSession()
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return;

	// StopBuildMode 会联动 EndBuildSession（若处于会话中），所以一次调用即可。
	Subsystem->StopBuildMode();
	RefreshAll();
}

bool UHB_BuildModeViewModel::RequestConfirmPlacement()
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return false;

	const FBuildPlacementValidationResult Validation = Subsystem->GetCurrentValidation();
	if (!Validation.IsAllowed())
	{
		const FGameplayTag InfoTag = UHB_BuildModeSubsystem::MapValidationResultToInfoMessageTag(Validation.FinalResult);
		if (InfoTag.IsValid())
		{
			Subsystem->RequestInfoMessage(InfoTag);
		}
		RefreshAll();
		return false;
	}

	UPlaceObjectBuildCommand* Command = Subsystem->CreatePlaceObjectCommand();
	if (!Command)
	{
		if (Subsystem->GetActiveAssetDefinition())
		{
			Subsystem->RequestInfoMessage(HB_InfoMessageTags::Build_Failure_InsufficientResources);
		}
		RefreshAll();
		return false;
	}

	const bool bSubmitted = Subsystem->SubmitCommand(Command);
	RefreshAll();
	return bSubmitted;
}

bool UHB_BuildModeViewModel::RequestUndo()
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return false;

	const bool bResult = Subsystem->UndoLastCommand();
	RefreshAll();
	return bResult;
}

bool UHB_BuildModeViewModel::RequestRedo()
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return false;

	const bool bResult = Subsystem->RedoLastCommand();
	RefreshAll();
	return bResult;
}

void UHB_BuildModeViewModel::RequestRotateClockwise()
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return;

	Subsystem->RotatePreviewYaw(Subsystem->GetPreviewYawStepDegrees());
	RefreshAll();
}

void UHB_BuildModeViewModel::RequestToggleDemolish()
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return;

	Subsystem->ToggleDemolishMode();
	RefreshAll();
}

void UHB_BuildModeViewModel::RequestToggleCutaway()
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return;

	Subsystem->ToggleCutaway();
	RefreshAll();
}

bool UHB_BuildModeViewModel::IsCutawayEnabled() const
{
	const UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return true;
	return Subsystem->IsCutawayEnabled();
}

void UHB_BuildModeViewModel::RequestRotateBy(float DeltaYawDegrees)
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return;

	Subsystem->RotatePreviewYaw(DeltaYawDegrees);
	RefreshAll();
}

void UHB_BuildModeViewModel::Tick(float DeltaTime)
{
	(void)DeltaTime;
	RefreshAll();
}

TStatId UHB_BuildModeViewModel::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHB_BuildModeViewModel, STATGROUP_Tickables);
}

bool UHB_BuildModeViewModel::IsTickable() const
{
	if (IsTemplate() || !WeakSubsystem.IsValid()) return false;
	const UHB_BuildModeSubsystem* Sub = WeakSubsystem.Get();
	return Sub && (Sub->IsBuildModeActive() || Sub->IsBuildSessionActive());
}

ETickableTickType UHB_BuildModeViewModel::GetTickableTickType() const
{
	return IsTemplate() ? ETickableTickType::Never : ETickableTickType::Conditional;
}

void UHB_BuildModeViewModel::BeginDestroy()
{
	UnbindBuildingInventory();
	WeakSubsystem.Reset();
	OnAssetCatalogRebuilt.Clear();
	OnSessionModeChanged.Clear();
	Super::BeginDestroy();
}

// ---- Internal sync helpers ------------------------------------------------------------------------------------------

void UHB_BuildModeViewModel::RefreshAll()
{
	UHB_BuildModeSubsystem* Subsystem = WeakSubsystem.Get();
	if (!Subsystem) return;

	const bool bActive = Subsystem->IsBuildModeActive();
	SyncBuildModeActive(bActive);
	SyncBuildSessionActive(Subsystem->IsBuildSessionActive());

	FText ModeText = NSLOCTEXT("HomelandBuilder", "Mode_Select", "Mode: Select");
	if (Subsystem->IsDemolishModeActive())
	{
		ModeText = NSLOCTEXT("HomelandBuilder", "Mode_Demolish", "Mode: Demolish");
	}
	else if (Subsystem->IsEditPickupActive())
	{
		ModeText = NSLOCTEXT("HomelandBuilder", "Mode_Edit", "Mode: Edit");
	}
	else if (bActive)
	{
		ModeText = NSLOCTEXT("HomelandBuilder", "Mode_Build", "Mode: Build");
	}
	SyncSessionModeDisplayName(ModeText);

	SyncActiveAsset(Subsystem->GetActiveAssetDefinition());

	const FBuildPlacementValidationResult& Validation = Subsystem->GetCurrentValidation();
	SyncValidation(Validation.IsAllowed(), Validation.FinalResult, Validation.FinalMessage);

	const FParcelDefinition& Definition = Subsystem->GetParcelDefinition();
	const FParcelRuntimeState& Runtime = Subsystem->GetParcelRuntimeState();
	const int32 EffectiveBudgetTotal = Definition.BudgetLimit > 0
		? Definition.BudgetLimit
		: (!Definition.ParcelId.IsValid() ? FMath::Max(0, Runtime.BudgetTotal) : 0);
	const int32 CurrentPlacedCount = Subsystem->GetPredictedLayoutState().PlacedObjects.Num();
	SyncParcel(Definition.ParcelId, Definition.DisplayName, Runtime.BudgetRemaining, EffectiveBudgetTotal, CurrentPlacedCount);

	SyncVariantStatusText(BuildVariantStatusForSubsystem(Subsystem));

	SyncCommandQueueState(Subsystem->GetPendingCommandCount(), Subsystem->CanUndo(), Subsystem->CanRedo());
}

FText UHB_BuildModeViewModel::FormatVariantStatusForAsset(
	const UHB_BuildModeSubsystem* Subsystem,
	const UBuildingAssetDefinition* Asset,
	int32 VariantBits,
	bool bIncludeAssetPrefix) const
{
	if (!Subsystem || !Asset || Asset->Variants.Num() <= 1) return FText::GetEmpty();

	int32 MatchedIndex = 0;
	for (int32 Index = 0; Index < Asset->Variants.Num(); ++Index)
	{
		if (Asset->Variants[Index].VariantBits == VariantBits)
		{
			MatchedIndex = Index;
			break;
		}
	}

	const FBuildVariantDefinition& MatchedVar = Asset->Variants[MatchedIndex];
	const FText VariantName = !MatchedVar.DisplayName.IsEmpty()
		? MatchedVar.DisplayName
		: FText::FromName(MatchedVar.VariantId);

	if (!bHasCachedCycleKeyName)
	{
		if (!CachedCycleVariantAction.IsValid())
		{
			CachedCycleVariantAction = Subsystem->GetCycleVariantInputAction();
		}

		APlayerController* PC = WeakPlayerController.Get();
		if (!PC && Subsystem->GetLocalPlayer())
		{
			PC = Subsystem->GetLocalPlayer()->GetPlayerController(Subsystem->GetWorld());
		}

		CachedCycleKeyName = (PC && CachedCycleVariantAction.IsValid())
			? UHB_BuildModeSubsystem::QueryActionFirstKeyDisplayName(PC, CachedCycleVariantAction.Get())
			: FText::GetEmpty();
		if (CachedCycleKeyName.IsEmpty())
		{
			CachedCycleKeyName = FText::FromString(TEXT("V"));
		}
		else
		{
			bHasCachedCycleKeyName = true;
		}
	}
	const FText& CycleKeyName = CachedCycleKeyName;

	if (bIncludeAssetPrefix)
	{
		const FText AssetName = !Asset->DisplayName.IsEmpty() ? Asset->DisplayName : FText::FromName(Asset->GetFName());
		return FText::Format(
			NSLOCTEXT("HB_BuildPanel", "HoveredVariantHintFmt", "{0} · 变体: {1} ({2}/{3}) [按 {4} 切换]"),
			AssetName,
			VariantName,
			FText::AsNumber(MatchedIndex + 1, &FNumberFormattingOptions::DefaultNoGrouping()),
			FText::AsNumber(Asset->Variants.Num(), &FNumberFormattingOptions::DefaultNoGrouping()),
			CycleKeyName);
	}

	return FText::Format(
		NSLOCTEXT("HB_BuildPanel", "ActiveVariantHintFmt", "变体: {0} ({1}/{2}) [按 {3} 切换]"),
		VariantName,
		FText::AsNumber(MatchedIndex + 1, &FNumberFormattingOptions::DefaultNoGrouping()),
		FText::AsNumber(Asset->Variants.Num(), &FNumberFormattingOptions::DefaultNoGrouping()),
		CycleKeyName);
}

FText UHB_BuildModeViewModel::BuildVariantStatusForSubsystem(const UHB_BuildModeSubsystem* Subsystem) const
{
	if (!Subsystem) return FText::GetEmpty();
	const UObject* WorldContext = Subsystem->GetWorld() ? static_cast<const UObject*>(Subsystem->GetWorld()) : static_cast<const UObject*>(Subsystem);
	if (!UHB_DeveloperSettings::GetActiveConfig(WorldContext).BuildEditing.bEnableVariantCycling) return FText::GetEmpty();

	if (const UBuildingAssetDefinition* CurrentAsset = Subsystem->GetActiveAssetDefinition())
	{
		if (CurrentAsset->Variants.Num() <= 1) return FText::GetEmpty();
		return FormatVariantStatusForAsset(Subsystem, CurrentAsset, Subsystem->GetPreviewVariantBits(), false);
	}

	if (!Subsystem->IsBuildSessionActive() || Subsystem->IsDemolishModeActive() || Subsystem->IsEditPickupActive()) return FText::GetEmpty();

	const FPlacedObjectId TargetObjectId = Subsystem->GetEditHoveredObjectId();
	if (!TargetObjectId.IsValid()) return FText::GetEmpty();

	FPlacedObjectRecord HoveredRecord;
	bool bFoundRecord = false;
	if (const AParcelRuntimeActor* Parcel = Subsystem->GetParcelActorContext())
	{
		if (const UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent())
		{
			bFoundRecord = RepComp->FindRecord(TargetObjectId, HoveredRecord);
		}
	}
	if (!bFoundRecord)
	{
		const FBuildLayoutState Layout = Subsystem->GetPredictedLayoutState();
		if (const FPlacedObjectRecord* Found = Layout.Find(TargetObjectId))
		{
			HoveredRecord = *Found;
			bFoundRecord = true;
		}
	}
	if (!bFoundRecord) return FText::GetEmpty();

	UWorld* World = Subsystem->GetWorld();
	const UBuildingAssetDefinition* HoveredAsset = nullptr;
	if (const UHB_BuildAssetRegistry* AssetRegistry = UHB_BuildAssetRegistry::Get(World))
	{
		HoveredAsset = AssetRegistry->FindAssetDefinition(HoveredRecord.AssetId);
	}
	if (!HoveredAsset)
	{
		if (UAssetManager* AssetManager = UAssetManager::GetIfInitialized())
		{
			HoveredAsset = Cast<UBuildingAssetDefinition>(AssetManager->GetPrimaryAssetObject(HoveredRecord.AssetId));
		}
	}

	if (!HoveredAsset || HoveredAsset->Variants.Num() <= 1) return FText::GetEmpty();
	return FormatVariantStatusForAsset(Subsystem, HoveredAsset, HoveredRecord.VariantBits, true);
}

void UHB_BuildModeViewModel::SyncBuildModeActive(bool bInActive)
{
	if (bBuildModeActive != bInActive)
	{
		bBuildModeActive = bInActive;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(IsBuildModeActive);
	}
}

void UHB_BuildModeViewModel::SyncBuildSessionActive(bool bInActive)
{
	if (bBuildSessionActive != bInActive)
	{
		bBuildSessionActive = bInActive;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(IsBuildSessionActive);
	}
}

void UHB_BuildModeViewModel::SyncSessionModeDisplayName(const FText& InDisplayName)
{
	if (!SessionModeDisplayName.EqualTo(InDisplayName))
	{
		SessionModeDisplayName = InDisplayName;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetSessionModeDisplayName);
		OnSessionModeChanged.Broadcast(SessionModeDisplayName);
	}
}

void UHB_BuildModeViewModel::SyncActiveAsset(UBuildingAssetDefinition* InAsset)
{
	if (ActiveAsset != InAsset)
	{
		ActiveAsset = InAsset;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetActiveAsset);
	}

	FText NewName = FText::GetEmpty();
	if (ActiveAsset)
	{
		NewName = !ActiveAsset->DisplayName.IsEmpty() ? ActiveAsset->DisplayName : FText::FromName(ActiveAsset->GetFName());
	}
	if (!NewName.EqualTo(ActiveAssetDisplayName))
	{
		ActiveAssetDisplayName = NewName;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetActiveAssetDisplayName);
	}

	const FText NewDesc = ActiveAsset ? ActiveAsset->Description : FText::GetEmpty();
	if (!NewDesc.EqualTo(ActiveAssetDescription))
	{
		ActiveAssetDescription = NewDesc;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetActiveAssetDescription);
	}

	if (WeakSubsystem.IsValid())
	{
		UHB_AssetCatalogEntryViewModel* MatchingEntry = nullptr;
		if (InAsset)
		{
			for (UHB_AssetCatalogEntryViewModel* Entry : AssetCatalogEntries)
			{
				if (Entry && Entry->GetAssetDefinition() == InAsset)
				{
					MatchingEntry = Entry;
					break;
				}
			}
		}
		SyncSelectedEntry(MatchingEntry);
	}
}

void UHB_BuildModeViewModel::SyncValidation(bool bInCanPlace, EBuildValidationResult InResult, const FText& InFailureMessage)
{
	if (bCanPlace != bInCanPlace)
	{
		bCanPlace = bInCanPlace;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(CanPlace);
	}

	if (ValidationResult != InResult)
	{
		ValidationResult = InResult;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetValidationResult);
	}

	if (!FailureMessage.EqualTo(InFailureMessage))
	{
		FailureMessage = InFailureMessage;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetFailureMessage);
	}
}

void UHB_BuildModeViewModel::SyncParcel(
	const FParcelId& InParcelId,
	const FText& InDisplayName,
	int32 InBudgetRemaining,
	int32 InBudgetTotal,
	int32 InPlacedCount)
{
	if (ParcelId.Value != InParcelId.Value)
	{
		ParcelId = InParcelId;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetParcelId);
	}

	if (!ParcelDisplayName.EqualTo(InDisplayName))
	{
		ParcelDisplayName = InDisplayName;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetParcelDisplayName);
	}

	if (BudgetRemaining != InBudgetRemaining)
	{
		BudgetRemaining = InBudgetRemaining;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetBudgetRemaining);
	}

	if (BudgetTotal != InBudgetTotal)
	{
		BudgetTotal = InBudgetTotal;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetBudgetTotal);
	}

	if (PlacedObjectCount != InPlacedCount)
	{
		PlacedObjectCount = InPlacedCount;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetPlacedObjectCount);
	}

	const int32 ClampedUsed = InBudgetTotal > 0 ? FMath::Clamp(InBudgetTotal - InBudgetRemaining, 0, InBudgetTotal) : 0;
	const float NewPercent = InBudgetTotal > 0 ? static_cast<float>(ClampedUsed) / static_cast<float>(InBudgetTotal) : 0.f;
	if (!FMath::IsNearlyEqual(BudgetPercent, NewPercent))
	{
		BudgetPercent = NewPercent;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetBudgetPercent);
	}
}

void UHB_BuildModeViewModel::SyncVariantStatusText(const FText& InVariantStatusText)
{
	if (!VariantStatusText.EqualTo(InVariantStatusText))
	{
		VariantStatusText = InVariantStatusText;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetVariantStatusText);
	}
}

void UHB_BuildModeViewModel::SyncCommandQueueState(int32 InPending, bool bInCanUndo, bool bInCanRedo)
{
	if (PendingCommandCount != InPending)
	{
		PendingCommandCount = InPending;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetPendingCommandCount);
	}

	if (bCanUndo != bInCanUndo)
	{
		bCanUndo = bInCanUndo;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(CanUndo);
	}

	if (bCanRedo != bInCanRedo)
	{
		bCanRedo = bInCanRedo;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(CanRedo);
	}
}

void UHB_BuildModeViewModel::SyncSelectedEntry(UHB_AssetCatalogEntryViewModel* InEntry)
{
	if (SelectedEntry == InEntry) return;

	if (SelectedEntry)
	{
		SelectedEntry->SetSelected(false);
	}

	SelectedEntry = InEntry;

	if (SelectedEntry)
	{
		SelectedEntry->SetSelected(true);
	}

	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetSelectedEntry);
}
