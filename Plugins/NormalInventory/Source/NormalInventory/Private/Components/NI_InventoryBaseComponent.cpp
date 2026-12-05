// Copyright @Xilan

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_InventoryBaseComponentInternal.h"
#include "Actors/NI_PortableContainerActor.h"
#include "Data/NI_InventoryItem.h"
#include "Data/NI_ItemDefinition.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Net/UnrealNetwork.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Types/NI_GameplayTags.h"
#include "UI/NI_InventoryGrid.h"

using namespace NI_InventoryInternal;

static FNI_OnInventoryPromptSuppressionRequested GNI_InventoryPromptSuppressionRequested;

FNI_OnInventoryPromptSuppressionRequested& UNI_InventoryBaseComponent::OnInventoryPromptSuppressionRequested()
{
	return GNI_InventoryPromptSuppressionRequested;
}

UNI_InventoryBaseComponent::UNI_InventoryBaseComponent() : InventoryList(this)
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	bReplicateUsingRegisteredSubObjectList = true;
	bInventoryMenuOpen = false;
	bAllowFreePurchase = false;
	bAllowZeroPriceSale = false;
}

void UNI_InventoryBaseComponent::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	FDoRepLifetimeParams PushParams;
	PushParams.bIsPushBased = true;

	FDoRepLifetimeParams OwnerOnlyPushParams;
	OwnerOnlyPushParams.Condition = COND_OwnerOnly;
	OwnerOnlyPushParams.bIsPushBased = true;

	FDoRepLifetimeParams DynamicPushParams;
	DynamicPushParams.Condition = COND_Dynamic;
	DynamicPushParams.bIsPushBased = true;

	FDoRepLifetimeParams DynamicFastArrayParams;
	DynamicFastArrayParams.Condition = COND_Dynamic;
	DynamicFastArrayParams.bIsPushBased = false;

	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, PersistentInventoryId, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, Money, DynamicPushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, InventoryList, DynamicFastArrayParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, LightweightItems, DynamicPushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, SelectedHotbarIndex, OwnerOnlyPushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, MaxSlotCount, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, MinSlotCount, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, MaxHotbarSlotCount, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, HotbarSlotCount, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, InventorySlotCount, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bIsShopInventory, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bShopCanSellToPlayers, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bShopCanBuyFromPlayers, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bShopHasInfiniteStock, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bShopStoresPurchasedItems, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bShopRequiresMoneyToBuyFromPlayers, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bAllowExternalInteraction, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, InventoryMenuClass, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, MaxInteractionDistance, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bRequireInteractionLineOfSight, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, InteractionLockExpiresAtServerTime, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ActiveInteractionTargetActor, OwnerOnlyPushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ActiveInteractorActor, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, StorageMode, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bAllowFreePurchase, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bAllowZeroPriceSale, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, DynamicShopPriceOverrides, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ServerRevision, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ContainerAllowedItemTags, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ContainerBlockedItemTags, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, SlotFilterRules, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, bAllowNestedContainers, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ContainerItemInstanceId, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, AncestorContainerItemInstanceIds, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ItemAdmissionFilter, PushParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, LostAndFoundItems, OwnerOnlyPushParams);
}

void UNI_InventoryBaseComponent::GetReplicatedCustomConditionState(
	FCustomPropertyConditionState& OutActiveState) const
{
	Super::GetReplicatedCustomConditionState(OutActiveState);

	const ELifetimeCondition ContentCondition = ResolveSubObjectReplicationCondition();
	DOREPDYNAMICCONDITION_INITCONDITION_FAST(ThisClass, Money, ContentCondition);
	DOREPDYNAMICCONDITION_INITCONDITION_FAST(ThisClass, LightweightItems, ContentCondition);
	DOREPDYNAMICCONDITION_INITCONDITION_FAST(ThisClass, InventoryList, ContentCondition);
}

bool UNI_InventoryBaseComponent::ShouldReplicateInventoryContents() const
{
	if (bIsShopInventory || bReplicateItemsToAllClients || IsValid(ActiveInteractorActor)) return true;

	const AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return false;

	return OwnerActor->IsA<APlayerController>() || OwnerActor->IsA<APawn>() || IsValid(OwnerActor->GetOwner());
}

void UNI_InventoryBaseComponent::PreReplication(
	IRepChangedPropertyTracker& ChangedPropertyTracker)
{
	Super::PreReplication(ChangedPropertyTracker);

	const bool bHasVisibleAudience = ShouldReplicateInventoryContents();
	DOREPLIFETIME_ACTIVE_OVERRIDE_FAST(ThisClass, Money, bHasVisibleAudience);
	DOREPLIFETIME_ACTIVE_OVERRIDE_FAST(ThisClass, LightweightItems, bHasVisibleAudience);
	DOREPLIFETIME_ACTIVE_OVERRIDE_FAST(ThisClass, InventoryList, bHasVisibleAudience);
}

void UNI_InventoryBaseComponent::UpdateDynamicReplicationConditions()
{
	if (!HasInventoryAuthority()) return;

	const ELifetimeCondition ContentCondition = ResolveSubObjectReplicationCondition();
	DOREPDYNAMICCONDITION_SETCONDITION_FAST(ThisClass, Money, ContentCondition);
	DOREPDYNAMICCONDITION_SETCONDITION_FAST(ThisClass, LightweightItems, ContentCondition);
	DOREPDYNAMICCONDITION_SETCONDITION_FAST(ThisClass, InventoryList, ContentCondition);
}

void UNI_InventoryBaseComponent::ReadyForReplication()
{
	Super::ReadyForReplication();

	UpdateDynamicReplicationConditions();
	if (IsUsingRegisteredSubObjectList())
	{
		const ELifetimeCondition NetCondition = ResolveSubObjectReplicationCondition();
		for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
		{
			if (IsValid(Entry.Item))
			{
				AddReplicatedSubObject(Entry.Item, NetCondition);
			}
		}
	}
}

void UNI_InventoryBaseComponent::BeginPlay()
{
	Super::BeginPlay();

	InventoryList.SetOwnerComponent(this);

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		if (InventorySlotCount > 0 && InventoryList.GetEntries().Num() > 0)
		{
			InitialSlotCount = InventorySlotCount;
		}
		HotbarSlotCount = ClampHotbarSlotCount(InitialHotbarSlotCount);
		InventorySlotCount = ClampInventorySlotCount(InitialSlotCount);
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, HotbarSlotCount, this);
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, InventorySlotCount, this);

		// 若地图中预存了编辑器生成的条目，在服务端重新规范化构建运行时实例与 FastArray ReplicationID
		if (InventoryList.GetEntries().Num() > 0)
		{
			const FNI_InventorySaveData PreloadedData = CaptureInventorySaveData();
			ApplyInventorySaveData(PreloadedData);
		}
		else if (!DefaultSeedItems.IsEmpty())
		{
			ApplyDefaultSeedItems();
		}

		UpdateDynamicReplicationConditions();
	}
	else
	{
		// 客户端清理从 .umap 磁盘静态加载的未注册 Entries，确保完全由服务端 FastArrayDeltaSerialize 权威同步，杜绝物品翻倍
		if (InventoryList.Entries.Num() > 0)
		{
			InventoryList.Entries.Reset();
		}
		HotbarSlotCount = ClampHotbarSlotCount(HotbarSlotCount);
		InventorySlotCount = ClampInventorySlotCount(InventorySlotCount);
	}

	RebuildItemCountCache();
	ConstructInventory();
}

void UNI_InventoryBaseComponent::EndPlay(
	const EEndPlayReason::Type EndPlayReason)
{
	if (HasInventoryAuthority())
	{
		CloseActivePortableContainer(true);
		FlushAndCloseAllPortableContainerObservers(true);
		if (ActiveInteractionTargetActor)
		{
			EndInventoryInteraction();
		}
		else if (ActiveInteractorActor)
		{
			EndExclusiveInteraction(ActiveInteractorActor);
		}
	}

	APlayerController* PendingViewer = ResolveLocalViewingController();
	CloseInventoryMenu();
	if (IsValid(PendingViewer))
	{
		SetInteractionPromptSuppressedForInventoryMenu(
			PendingViewer,
			FName(*FString::Printf(TEXT("NIInventoryMenu_%s"), *GetPathName())),
			false);
	}

	if (BoundHotbarGrid.IsValid())
	{
		BoundHotbarGrid->OnGridSlotUpdated.RemoveDynamic(
			this, &UNI_InventoryBaseComponent::HandleHotbarGridSlotUpdated);
		BoundHotbarGrid.Reset();
	}

	if (IsValid(InventoryMenu))
	{
		InventoryMenu->RemoveFromParent();
		InventoryMenu = nullptr;
	}

	for (const FNI_PendingCommandPrediction& Pred : PendingPredictions)
	{
		if (Pred.ExternalTargetInventory.IsValid())
		{
			Pred.ExternalTargetInventory->RemoveIncomingExternalPrediction(Pred.CommandId);
			Pred.ExternalTargetInventory->BroadcastInventoryViewChanged();
		}
	}
	PendingPredictions.Reset();
	ClearIncomingExternalPredictions();

	ClearLocalDrag(true);
	ClearInteractionLockTimer();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingInteractionTargetSyncTimerHandle);
		World->GetTimerManager().ClearTimer(PredictionTimeoutTimerHandle);
		World->GetTimerManager().ClearTimer(PortableContainerSyncDebounceTimerHandle);
	}
	bPendingPortableContainerSync = false;
	PendingInteractionTargetRetryCount = 0;
	LocalClientInteractionTargetActor.Reset();
	bHasLocalClientInteractionOverride = false;
	ServerInteractionTargetInventory.Reset();
	LocalViewingController.Reset();

	Super::EndPlay(EndPlayReason);
}

bool UNI_InventoryBaseComponent::HasInventoryAuthority() const
{
	return !GetOwner() || GetOwner()->HasAuthority();
}

bool UNI_InventoryBaseComponent::ValidatePlayerOwnedServerRpcCaller() const
{
	if (!HasInventoryAuthority()) return false;
	if (bDidOverrideActorOwnerForInteraction || bAllowExternalInteraction || bIsShopInventory) return false;
	if (IsValid(ResolvePlayerControllerOwner())) return true;
	// 自动化测试中无 PlayerController 的纯 AActor 玩家模拟体（非外部容器/非商店/非借用 Owner）允许通过
	return GIsAutomationTesting && IsValid(GetOwner()) && !IsValid(GetOwner()->GetOwner());
}

bool UNI_InventoryBaseComponent::CheckServerRpcRateLimit(bool bHeavyRpc)
{
	if (GIsAutomationTesting) return true;

	const APlayerController* OwnerPC = ResolvePlayerControllerOwner();
	if (IsValid(OwnerPC) && OwnerPC->IsLocalController()) return true;

	constexpr double MaxTokens = 24.0;
	constexpr double RefillRatePerSecond = 20.0;
	const double Cost = bHeavyRpc ? 3.0 : 1.0;
	const double Now = FPlatformTime::Seconds();

	if (LastServerRpcRefillTime <= 0.0)
	{
		LastServerRpcRefillTime = Now;
		ServerRpcTokenBucket = MaxTokens;
	}
	else
	{
		const double Elapsed = FMath::Max(0.0, Now - LastServerRpcRefillTime);
		ServerRpcTokenBucket = FMath::Min(MaxTokens, ServerRpcTokenBucket + Elapsed * RefillRatePerSecond);
		LastServerRpcRefillTime = Now;
	}

	if (ServerRpcTokenBucket < Cost) return false;

	ServerRpcTokenBucket -= Cost;
	return true;
}

APlayerController* UNI_InventoryBaseComponent::ResolvePlayerControllerOwner() const
{
	if (APlayerController* OwnerPC = Cast<APlayerController>(GetOwner())) return OwnerPC;
	if (const APawn* OwnerPawn = Cast<APawn>(GetOwner())) return Cast<APlayerController>(OwnerPawn->GetController());
	return nullptr;
}

INI_EquipmentProviderInterface* UNI_InventoryBaseComponent::ResolveEquipmentProviderForActor(
	AActor* ExplicitOwner, AActor*& OutResolvedTargetActor) const
{
	OutResolvedTargetActor = nullptr;
#if WITH_DEV_AUTOMATION_TESTS || WITH_AUTOMATION_TESTS
	if (OverrideEquipmentProvider)
	{
		if (IsValid(ExplicitOwner))
		{
			OutResolvedTargetActor = ExplicitOwner;
		}
		else if (APlayerController* TestPC = ResolvePlayerControllerOwner())
		{
			OutResolvedTargetActor = TestPC->GetPawn() ? Cast<AActor>(TestPC->GetPawn()) : Cast<AActor>(TestPC);
		}
		else
		{
			OutResolvedTargetActor = GetOwner();
		}
		return OverrideEquipmentProvider;
	}
#endif

	AActor* Candidate = ExplicitOwner;
	if (!IsValid(Candidate))
	{
		APlayerController* PC = ResolvePlayerControllerOwner();
		Candidate = PC ? (PC->GetPawn() ? Cast<AActor>(PC->GetPawn()) : Cast<AActor>(PC)) : GetOwner();
	}
	return UNI_InventoryStatics::ResolveEquipmentProvider(Candidate, &OutResolvedTargetActor);
}

INI_EquipmentProviderInterface* UNI_InventoryBaseComponent::ResolveEquipmentProvider(
	AActor*& OutResolvedTargetActor) const
{
	return ResolveEquipmentProviderForActor(nullptr, OutResolvedTargetActor);
}

UNI_InventoryBaseComponent* UNI_InventoryBaseComponent::FindInventoryComponentById(FName InventoryId) const
{
	if (InventoryId.IsNone()) return nullptr;
	if (GetPersistentInventoryId() == InventoryId || GetResolvedInventoryPersistentId() == InventoryId) return const_cast<UNI_InventoryBaseComponent*>(this);

	auto SearchActor = [InventoryId](AActor* InActor) -> UNI_InventoryBaseComponent*
	{
		if (!IsValid(InActor)) return nullptr;
		TArray<UNI_InventoryBaseComponent*> Comps;
		InActor->GetComponents(Comps);
		for (UNI_InventoryBaseComponent* Candidate : Comps)
		{
			if (IsValid(Candidate) && (Candidate->GetPersistentInventoryId() == InventoryId || Candidate->GetResolvedInventoryPersistentId() == InventoryId)) return Candidate;
		}
		return nullptr;
	};

	if (UNI_InventoryBaseComponent* Found = SearchActor(GetOwner())) return Found;
	if (APlayerController* PC = ResolvePlayerControllerOwner())
	{
		if (UNI_InventoryBaseComponent* Found = SearchActor(PC)) return Found;
		if (UNI_InventoryBaseComponent* Found = SearchActor(PC->GetPawn())) return Found;
	}
	else if (APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		if (UNI_InventoryBaseComponent* Found = SearchActor(Pawn->GetController())) return Found;
	}
	if (UNI_InventoryBaseComponent* Found = SearchActor(GetActiveInteractionTargetActor())) return Found;
	if (UNI_InventoryBaseComponent* Found = SearchActor(ActiveInteractorActor)) return Found;
	if (APlayerController* InteractorPC = Cast<APlayerController>(ActiveInteractorActor))
	{
		if (UNI_InventoryBaseComponent* Found = SearchActor(InteractorPC->GetPawn())) return Found;
	}
	else if (APawn* InteractorPawn = Cast<APawn>(ActiveInteractorActor))
	{
		if (UNI_InventoryBaseComponent* Found = SearchActor(InteractorPawn->GetController())) return Found;
	}
	return nullptr;
}

FName UNI_InventoryBaseComponent::GetResolvedInventoryPersistentId() const
{
	if (!PersistentInventoryId.IsNone()) return PersistentInventoryId;

	FString ResolvedPath;
	if (const AActor* OwnerActor = GetOwner())
	{
		ResolvedPath = UNI_InventoryStatics::NormalizePieObjectPath(OwnerActor);
	}
	else
	{
		ResolvedPath = UNI_InventoryStatics::NormalizePieObjectPath(this);
	}

	ResolvedPath += TEXT(".");
	ResolvedPath += GetName();
	return FName(*UNI_InventoryStatics::NormalizePieObjectPath(ResolvedPath));
}

ELifetimeCondition UNI_InventoryBaseComponent::ResolveSubObjectReplicationCondition() const
{
	const bool bPawnInteractionActive = IsValid(ActiveInteractorActor) && IsValid(GetOwner()) && GetOwner()->IsA<APawn>();
	return (bIsShopInventory || bReplicateItemsToAllClients || bPawnInteractionActive)
		? COND_None
		: COND_OwnerOnly;
}

void UNI_InventoryBaseComponent::AddRepSubObj(UObject* SubObj)
{
	if (IsUsingRegisteredSubObjectList() && IsReadyForReplication() && IsValid(SubObj))
	{
		const ELifetimeCondition NetCondition = ResolveSubObjectReplicationCondition();
		AddReplicatedSubObject(SubObj, NetCondition);
	}
}

void UNI_InventoryBaseComponent::RemoveRepSubObj(UObject* SubObj)
{
	if (IsUsingRegisteredSubObjectList() && IsValid(SubObj))
	{
		RemoveReplicatedSubObject(SubObj);
	}
}

void UNI_InventoryBaseComponent::UpdateReplicatedSubObjectsCondition()
{
	UpdateDynamicReplicationConditions();
	if (!IsUsingRegisteredSubObjectList() || !IsReadyForReplication()) return;

	const ELifetimeCondition NetCondition = ResolveSubObjectReplicationCondition();
	bool bUpdatedAnyEntry = false;
	for (FNI_InventoryEntry& Entry : InventoryList.Entries)
	{
		if (IsValid(Entry.Item))
		{
			RemoveReplicatedSubObject(Entry.Item);
			AddReplicatedSubObject(Entry.Item, NetCondition);
			InventoryList.MarkItemDirty(Entry);
			bUpdatedAnyEntry = true;
		}
	}
	if (bUpdatedAnyEntry)
	{
		InventoryList.MarkArrayDirty();
		if (AActor* OwnerActor = GetOwner()) OwnerActor->ForceNetUpdate();
	}
}

void UNI_InventoryBaseComponent::ForceInventoryReplicationUpdate(
	UNI_InventoryBaseComponent* Inventory) const
{
	if (!IsValid(Inventory)) return;

	if (AActor* OwnerActor = Inventory->GetOwner(); IsValid(OwnerActor) && OwnerActor->HasAuthority())
	{
		OwnerActor->FlushNetDormancy();
		OwnerActor->ForceNetUpdate();
	}
}

void UNI_InventoryBaseComponent::SetPersistentInventoryId(FName NewInventoryId)
{
	if (!HasInventoryAuthority()) return;
	if (PersistentInventoryId == NewInventoryId) return;

	PersistentInventoryId = NewInventoryId;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, PersistentInventoryId, this);
}

void UNI_InventoryBaseComponent::AddLostAndFoundEntry(const FNI_LostAndFoundEntry& Entry)
{
	if (!HasInventoryAuthority()) return;

	LostAndFoundItems.Add(Entry);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LostAndFoundItems, this);
}

void UNI_InventoryBaseComponent::ClearLostAndFoundItems()
{
	if (!HasInventoryAuthority()) return;
	if (LostAndFoundItems.IsEmpty()) return;

	LostAndFoundItems.Empty();
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LostAndFoundItems, this);
}

void UNI_InventoryBaseComponent::AddSlotFilterRule(const FNI_SlotFilterRule& Rule)
{
	if (!HasInventoryAuthority()) return;

	SlotFilterRules.Add(Rule);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SlotFilterRules, this);
	ForceInventoryReplicationUpdate(this);
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::ClearSlotFilterRules()
{
	if (!HasInventoryAuthority()) return;

	SlotFilterRules.Empty();
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SlotFilterRules, this);
	ForceInventoryReplicationUpdate(this);
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::SetContainerAllowedItemTags(const FGameplayTagContainer& Tags)
{
	if (!HasInventoryAuthority()) return;

	ContainerAllowedItemTags = Tags;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ContainerAllowedItemTags, this);
	ForceInventoryReplicationUpdate(this);
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::SetContainerBlockedItemTags(const FGameplayTagContainer& Tags)
{
	if (!HasInventoryAuthority()) return;

	ContainerBlockedItemTags = Tags;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ContainerBlockedItemTags, this);
	ForceInventoryReplicationUpdate(this);
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::SetItemAdmissionFilter(const FGameplayTagQuery& NewFilter)
{
	if (!HasInventoryAuthority()) return;

	ItemAdmissionFilter = NewFilter;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ItemAdmissionFilter, this);
	ForceInventoryReplicationUpdate(this);
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::SetContainerItemInstanceId(const FNI_ItemInstanceId& InInstanceId)
{
	if (!HasInventoryAuthority()) return;

	ContainerItemInstanceId = InInstanceId;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ContainerItemInstanceId, this);
	ForceInventoryReplicationUpdate(this);
}

void UNI_InventoryBaseComponent::SetAllowNestedContainers(bool bAllow)
{
	if (!HasInventoryAuthority()) return;

	bAllowNestedContainers = bAllow;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bAllowNestedContainers, this);
	ForceInventoryReplicationUpdate(this);
}

void UNI_InventoryBaseComponent::SetReplicateItemsToAllClients(bool bReplicateAll)
{
	if (!HasInventoryAuthority()) return;
	if (bReplicateItemsToAllClients == bReplicateAll) return;

	bReplicateItemsToAllClients = bReplicateAll;
	UpdateReplicatedSubObjectsCondition();
}

void UNI_InventoryBaseComponent::SetShopInventoryEnabled(bool bEnabled)
{
	if (!HasInventoryAuthority()) return;
	if (bIsShopInventory == bEnabled) return;

	bIsShopInventory = bEnabled;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bIsShopInventory, this);
	UpdateReplicatedSubObjectsCondition();
	ForceInventoryReplicationUpdate(this);

	// End any active shop/container session immediately and clear cached widget so reopening builds the matching mode UI (e.g. free chest/corpse transfer).
	if (ActiveInteractorActor)
	{
		if (UNI_InventoryBaseComponent* InteractorInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(ActiveInteractorActor);
			IsValid(InteractorInv) && InteractorInv->GetActiveInteractionTargetInventory() == this)
		{
			InteractorInv->EndInventoryInteraction();
		}
		if (ActiveInteractorActor)
		{
			EndExclusiveInteraction(ActiveInteractorActor);
		}
	}
	ResetCachedInventoryMenuForModeChange();
}

void UNI_InventoryBaseComponent::OnRep_IsShopInventory()
{
	ResetCachedInventoryMenuForModeChange();
}

void UNI_InventoryBaseComponent::SetShopRules(
	bool bCanSellToPlayers, bool bCanBuyFromPlayers, bool bHasInfiniteStock,
	bool bStoresPurchasedItems, bool bRequiresMoneyToBuyFromPlayers)
{
	if (!HasInventoryAuthority()) return;

	bShopCanSellToPlayers = bCanSellToPlayers;
	bShopCanBuyFromPlayers = bCanBuyFromPlayers;
	bShopHasInfiniteStock = bHasInfiniteStock;
	bShopStoresPurchasedItems = bStoresPurchasedItems;
	bShopRequiresMoneyToBuyFromPlayers = bRequiresMoneyToBuyFromPlayers;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bShopCanSellToPlayers, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bShopCanBuyFromPlayers, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bShopHasInfiniteStock, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bShopStoresPurchasedItems, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bShopRequiresMoneyToBuyFromPlayers, this);
}

void UNI_InventoryBaseComponent::SetAllowFreePurchase(bool bAllow)
{
	if (!HasInventoryAuthority()) return;
	if (bAllowFreePurchase == bAllow) return;

	bAllowFreePurchase = bAllow;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bAllowFreePurchase, this);
}

void UNI_InventoryBaseComponent::SetAllowZeroPriceSale(bool bAllow)
{
	if (!HasInventoryAuthority()) return;
	if (bAllowZeroPriceSale == bAllow) return;

	bAllowZeroPriceSale = bAllow;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bAllowZeroPriceSale, this);
}

namespace NI_ShopExtensionInternal
{
	static FString ResolveDisplayNameForDefinition(const UNI_ItemDefinition* Definition, const FGameplayTag& FallbackTag)
	{
		if (IsValid(Definition))
		{
			for (const TInstancedStruct<FNI_ItemFragment>& Frag : Definition->GetDefaultFragments())
			{
				const FNI_TextFragment* TextFrag = Frag.GetPtr<FNI_TextFragment>();
				if (TextFrag && TextFrag->GetFragmentTag().MatchesTagExact(FragmentTags::ItemNameFragment.GetTag()))
				{
					const FString Str = TextFrag->GetText().ToString().TrimStartAndEnd();
					if (!Str.IsEmpty()) return Str;
				}
			}
			return Definition->GetName();
		}
		if (FallbackTag.IsValid())
		{
			const FString TagStr = FallbackTag.ToString();
			FString Left, Right;
			if (TagStr.Split(TEXT("."), &Left, &Right, ESearchCase::IgnoreCase, ESearchDir::FromEnd)) return Right;
			return TagStr;
		}
		return TEXT("UnknownItem");
	}

	static FString ResolveDisplayNameForItem(const UNI_InventoryItem* Item)
	{
		if (!IsValid(Item)) return TEXT("UnknownItem");
		const FNI_ItemManifest& Manifest = Item->GetItemManifest();
		if (const FNI_TextFragment* NameFrag = Manifest.GetFragmentByTag<FNI_TextFragment>(FragmentTags::ItemNameFragment.GetTag()))
		{
			const FString Str = NameFrag->GetText().ToString().TrimStartAndEnd();
			if (!Str.IsEmpty()) return Str;
		}
		return ResolveDisplayNameForDefinition(Manifest.GetItemDefinition().Get(), Item->GetItemTypeTag());
	}

	static bool DoesQueryMatchBackroomEntry(
		const UObject* WorldContext,
		const FNI_BackroomStockEntry& Entry,
		const FString& QueryLower)
	{
		if (QueryLower.IsEmpty()) return false;
		if (Entry.ItemTag.IsValid())
		{
			const FString TagLower = Entry.ItemTag.ToString().ToLower();
			if (TagLower == QueryLower || TagLower.EndsWith(FString::Printf(TEXT(".%s"), *QueryLower))) return true;
			if (TagLower.Contains(QueryLower)) return true;
		}
		const UNI_ItemDefinition* Def = Entry.ItemDefinition.Get();
		if (!IsValid(Def) && !Entry.ItemDefinition.IsNull()) Def = Entry.ItemDefinition.LoadSynchronous();
		if (!IsValid(Def) && Entry.ItemTag.IsValid()) Def = UNI_ItemRegistrySubsystem::FindDefinition(WorldContext, Entry.ItemTag);
		if (IsValid(Def))
		{
			const FString AssetLower = Def->GetName().ToLower();
			if (AssetLower == QueryLower || AssetLower.Contains(QueryLower)) return true;
			const FString DisplayLower = ResolveDisplayNameForDefinition(Def, Entry.ItemTag).ToLower();
			if (DisplayLower == QueryLower || DisplayLower.Contains(QueryLower)) return true;
		}
		return false;
	}
}

FName UNI_InventoryBaseComponent::ResolveCustomerKeyForActor(const AActor* CustomerActor)
{
	if (!IsValid(CustomerActor)) return NAME_None;

	const APlayerController* PC = Cast<APlayerController>(CustomerActor);
	const APawn* Pawn = Cast<APawn>(CustomerActor);
	if (!IsValid(PC) && IsValid(Pawn)) PC = Cast<APlayerController>(Pawn->GetController());

	const APlayerState* PS = IsValid(PC) ? PC->PlayerState.Get() : (IsValid(Pawn) ? Pawn->GetPlayerState() : nullptr);
	if (IsValid(PS))
	{
		if (PS->GetPlayerId() != 0) return FName(*FString::Printf(TEXT("Player_%d"), PS->GetPlayerId()));
		const FString TrimmedName = PS->GetPlayerName().TrimStartAndEnd();
		if (!TrimmedName.IsEmpty()) return FName(*FString::Printf(TEXT("Player_%s"), *TrimmedName));
	}

	if (IsValid(PC)) return PC->GetFName();
	return CustomerActor->GetFName();
}

void UNI_InventoryBaseComponent::OnRep_DynamicShopPriceOverrides()
{
	OnInventoryViewChanged.Broadcast();
}

bool UNI_InventoryBaseComponent::SetDynamicShopItemPrice(
	FGameplayTag ItemTag,
	int32 NewBuyPrice,
	FName CustomerKey,
	FName OptionalItemId)
{
	if (!HasInventoryAuthority()) return false;
	if (!ItemTag.IsValid() && OptionalItemId.IsNone()) return false;
	if (NewBuyPrice < 0) return false;
	if (NewBuyPrice == 0 && !bAllowFreePurchase) return false;

	bool bUpdated = false;
	for (FNI_ShopItemPriceOverride& Entry : DynamicShopPriceOverrides)
	{
		const bool bSameItem = (ItemTag.IsValid() && Entry.ItemTag == ItemTag)
			|| (!OptionalItemId.IsNone() && Entry.ItemId == OptionalItemId);
		if (bSameItem && Entry.CustomerKey == CustomerKey)
		{
			Entry.OverrideBuyPrice = NewBuyPrice;
			if (ItemTag.IsValid()) Entry.ItemTag = ItemTag;
			if (!OptionalItemId.IsNone()) Entry.ItemId = OptionalItemId;
			bUpdated = true;
			break;
		}
	}

	if (!bUpdated)
	{
		FNI_ShopItemPriceOverride NewEntry;
		NewEntry.ItemTag = ItemTag;
		NewEntry.ItemId = OptionalItemId;
		NewEntry.OverrideBuyPrice = NewBuyPrice;
		NewEntry.CustomerKey = CustomerKey;
		DynamicShopPriceOverrides.Add(MoveTemp(NewEntry));
	}

	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, DynamicShopPriceOverrides, this);
	if (AActor* OwnerActor = GetOwner()) OwnerActor->ForceNetUpdate();
	OnInventoryViewChanged.Broadcast();
	return true;
}

bool UNI_InventoryBaseComponent::ClearDynamicShopItemPrice(FGameplayTag ItemTag, FName CustomerKey)
{
	if (!HasInventoryAuthority()) return false;
	if (!ItemTag.IsValid()) return false;

	const int32 Removed = DynamicShopPriceOverrides.RemoveAll([&](const FNI_ShopItemPriceOverride& Entry)
	{
		return Entry.ItemTag == ItemTag && (CustomerKey.IsNone() || Entry.CustomerKey == CustomerKey);
	});
	if (Removed <= 0) return false;

	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, DynamicShopPriceOverrides, this);
	if (AActor* OwnerActor = GetOwner()) OwnerActor->ForceNetUpdate();
	OnInventoryViewChanged.Broadcast();
	return true;
}

int32 UNI_InventoryBaseComponent::GetEffectiveShopUnitPrice(
	const UNI_InventoryItem* Item,
	bool bBuyingFromShop,
	const AActor* CustomerActor) const
{
	if (!IsValid(Item)) return 0;

	const int32 BasePrice = ResolveTransactionUnitPrice(Item, bBuyingFromShop);
	if (!bBuyingFromShop || DynamicShopPriceOverrides.IsEmpty()) return BasePrice;

	const FGameplayTag ItemTag = Item->GetItemTypeTag();
	const UNI_ItemDefinition* Def = Item->GetItemManifest().GetItemDefinition().Get();
	const FName DefName = IsValid(Def) ? Def->GetFName() : NAME_None;
	const FName CustomerKey = ResolveCustomerKeyForActor(CustomerActor);

	const FNI_ShopItemPriceOverride* CustomerSpecificMatch = nullptr;
	const FNI_ShopItemPriceOverride* ShopWideMatch = nullptr;
	for (const FNI_ShopItemPriceOverride& Entry : DynamicShopPriceOverrides)
	{
		const bool bItemMatches = (Entry.ItemTag.IsValid() && ItemTag.IsValid() && Entry.ItemTag == ItemTag)
			|| (!Entry.ItemId.IsNone() && ((!DefName.IsNone() && Entry.ItemId == DefName)
				|| (ItemTag.IsValid() && Entry.ItemId == ItemTag.GetTagName())));
		if (!bItemMatches) continue;

		if (!CustomerKey.IsNone() && Entry.CustomerKey == CustomerKey)
		{
			CustomerSpecificMatch = &Entry;
			break;
		}
		if (Entry.CustomerKey.IsNone())
		{
			ShopWideMatch = &Entry;
		}
	}

	const FNI_ShopItemPriceOverride* Chosen = CustomerSpecificMatch ? CustomerSpecificMatch : ShopWideMatch;
	if (Chosen) return FMath::Max(0, Chosen->OverrideBuyPrice);
	return BasePrice;
}

bool UNI_InventoryBaseComponent::GetShopBaseBuyPriceForTag(FGameplayTag ItemTag, int32& OutBasePrice) const
{
	OutBasePrice = 0;
	if (!ItemTag.IsValid()) return false;

	for (const UNI_InventoryItem* Item : InventoryList.GetAllItems())
	{
		if (!IsValid(Item) || Item->GetItemTypeTag() != ItemTag) continue;
		OutBasePrice = ResolveTransactionUnitPrice(Item, true);
		return true;
	}

	if (const UNI_ItemDefinition* Def = UNI_ItemRegistrySubsystem::FindDefinition(this, ItemTag))
	{
		const int32 RawPrice = FMath::Max(0, Def->GetBuyPrice());
		const float Scale = FMath::Max(0.0f, UNI_DeveloperSettings::GetActiveConfig().ShopAndEconomy.GlobalShopBuyPriceScale);
		OutBasePrice = FMath::IsNearlyEqual(Scale, 1.0f)
			? RawPrice
			: static_cast<int32>(FMath::Clamp<int64>(FMath::RoundToInt64(static_cast<double>(RawPrice) * static_cast<double>(Scale)), 0, MAX_int32));
		return OutBasePrice > 0;
	}

	return false;
}

int32 UNI_InventoryBaseComponent::GetEffectiveShopBuyPriceForTag(FGameplayTag ItemTag, const AActor* CustomerActor) const
{
	if (!ItemTag.IsValid()) return 0;

	for (const UNI_InventoryItem* Item : InventoryList.GetAllItems())
	{
		if (IsValid(Item) && Item->GetItemTypeTag() == ItemTag)
		{
			return GetEffectiveShopUnitPrice(Item, true, CustomerActor);
		}
	}

	const FName CustomerKey = ResolveCustomerKeyForActor(CustomerActor);
	const FNI_ShopItemPriceOverride* CustomerMatch = nullptr;
	const FNI_ShopItemPriceOverride* GlobalMatch = nullptr;
	for (const FNI_ShopItemPriceOverride& Entry : DynamicShopPriceOverrides)
	{
		if (Entry.ItemTag != ItemTag) continue;
		if (!CustomerKey.IsNone() && Entry.CustomerKey == CustomerKey)
		{
			CustomerMatch = &Entry;
			break;
		}
		if (Entry.CustomerKey.IsNone()) GlobalMatch = &Entry;
	}
	if (CustomerMatch) return FMath::Max(0, CustomerMatch->OverrideBuyPrice);
	if (GlobalMatch) return FMath::Max(0, GlobalMatch->OverrideBuyPrice);

	int32 BasePrice = 0;
	GetShopBaseBuyPriceForTag(ItemTag, BasePrice);
	return BasePrice;
}

bool UNI_InventoryBaseComponent::AddBackroomItem(FGameplayTag ItemTag, int32 Quantity, int32 RevealedBuyPrice)
{
	if (!HasInventoryAuthority()) return false;
	if (!ItemTag.IsValid() || Quantity <= 0) return false;

	const UNI_ItemDefinition* Def = UNI_ItemRegistrySubsystem::FindDefinition(this, ItemTag);
	if (!IsValid(Def)) return false;

	return AddBackroomItemByDefinition(TSoftObjectPtr<UNI_ItemDefinition>(const_cast<UNI_ItemDefinition*>(Def)), Quantity, RevealedBuyPrice);
}

bool UNI_InventoryBaseComponent::AddBackroomItemByDefinition(
	TSoftObjectPtr<UNI_ItemDefinition> ItemDefinition,
	int32 Quantity,
	int32 RevealedBuyPrice)
{
	if (!HasInventoryAuthority()) return false;
	if (ItemDefinition.IsNull() || Quantity <= 0) return false;

	const UNI_ItemDefinition* LoadedDef = ItemDefinition.LoadSynchronous();
	if (!IsValid(LoadedDef) || !LoadedDef->GetItemTag().IsValid()) return false;

	const FGameplayTag ResolvedTag = LoadedDef->GetItemTag();
	for (FNI_BackroomStockEntry& Entry : BackroomStockItems)
	{
		if (Entry.ItemTag == ResolvedTag)
		{
			Entry.Quantity += Quantity;
			if (Entry.ItemDefinition.IsNull()) Entry.ItemDefinition = ItemDefinition;
			if (RevealedBuyPrice > 0) Entry.RevealedBuyPrice = RevealedBuyPrice;
			return true;
		}
	}

	FNI_BackroomStockEntry NewEntry;
	NewEntry.ItemTag = ResolvedTag;
	NewEntry.ItemDefinition = ItemDefinition;
	NewEntry.Quantity = Quantity;
	NewEntry.RevealedBuyPrice = FMath::Max(0, RevealedBuyPrice);
	BackroomStockItems.Add(MoveTemp(NewEntry));
	return true;
}

bool UNI_InventoryBaseComponent::HasBackroomItem(FGameplayTag ItemTag) const
{
	if (!ItemTag.IsValid()) return false;
	for (const FNI_BackroomStockEntry& Entry : BackroomStockItems)
	{
		if (Entry.ItemTag == ItemTag && Entry.Quantity > 0) return true;
	}
	return false;
}

bool UNI_InventoryBaseComponent::HasBackroomItemByQuery(const FString& ItemQuery) const
{
	const FString QueryLower = ItemQuery.TrimStartAndEnd().ToLower();
	if (QueryLower.IsEmpty()) return false;
	for (const FNI_BackroomStockEntry& Entry : BackroomStockItems)
	{
		if (Entry.Quantity <= 0) continue;
		if (NI_ShopExtensionInternal::DoesQueryMatchBackroomEntry(this, Entry, QueryLower)) return true;
	}
	return false;
}

FString UNI_InventoryBaseComponent::GetBackroomSummary() const
{
	TArray<FString> Parts;
	for (const FNI_BackroomStockEntry& Entry : BackroomStockItems)
	{
		if (Entry.Quantity <= 0) continue;
		const UNI_ItemDefinition* Def = Entry.ItemDefinition.Get();
		if (!IsValid(Def) && Entry.ItemTag.IsValid()) Def = UNI_ItemRegistrySubsystem::FindDefinition(this, Entry.ItemTag);
		const FString DisplayName = NI_ShopExtensionInternal::ResolveDisplayNameForDefinition(Def, Entry.ItemTag);
		const int32 Price = Entry.RevealedBuyPrice > 0 ? Entry.RevealedBuyPrice : (IsValid(Def) ? FMath::Max(0, Def->GetBuyPrice()) : 0);
		Parts.Add(FString::Printf(TEXT("%s(%s) x%d [%dg]"),
			*DisplayName,
			*Entry.ItemTag.ToString(),
			Entry.Quantity,
			Price));
	}
	return Parts.IsEmpty() ? TEXT("无私藏库存") : FString::Join(Parts, TEXT(", "));
}

FString UNI_InventoryBaseComponent::GetVisibleShopStockSummary(const AActor* CustomerActor) const
{
	TArray<FString> Parts;
	for (const UNI_InventoryItem* Item : InventoryList.GetAllItems())
	{
		if (!IsValid(Item) || Item->GetTotalStackCount() <= 0) continue;
		const FString DisplayName = NI_ShopExtensionInternal::ResolveDisplayNameForItem(Item);
		const int32 UnitPrice = GetEffectiveShopUnitPrice(Item, true, CustomerActor);
		const FString QtyStr = bShopHasInfiniteStock ? TEXT("无限") : FString::Printf(TEXT("x%d"), Item->GetTotalStackCount());
		Parts.Add(FString::Printf(TEXT("%s(%s) %s %dg"),
			*DisplayName,
			*Item->GetItemTypeTag().ToString(),
			*QtyStr,
			UnitPrice));
	}
	return Parts.IsEmpty() ? TEXT("货架已空") : FString::Join(Parts, TEXT(", "));
}

bool UNI_InventoryBaseComponent::RevealBackroomItem(FGameplayTag ItemTag, int32 Quantity)
{
	if (!HasInventoryAuthority()) return false;
	if (!ItemTag.IsValid() || Quantity <= 0) return false;

	const int32 FoundIdx = BackroomStockItems.IndexOfByPredicate([&](const FNI_BackroomStockEntry& Entry)
	{
		return Entry.ItemTag == ItemTag && Entry.Quantity > 0;
	});
	if (FoundIdx == INDEX_NONE) return false;

	FNI_BackroomStockEntry& Entry = BackroomStockItems[FoundIdx];
	const int32 MoveQty = FMath::Min(Quantity, Entry.Quantity);
	if (MoveQty <= 0) return false;

	const UNI_ItemDefinition* Def = Entry.ItemDefinition.LoadSynchronous();
	if (!IsValid(Def)) Def = UNI_ItemRegistrySubsystem::FindDefinition(this, Entry.ItemTag);
	if (!IsValid(Def)) return false;

	FNI_InventoryOperationResult AddRes = TryAddItemByTag(Entry.ItemTag, MoveQty);
	if (!AddRes.bSuccess)
	{
		AddRes = TryAddItemManifestAtomic(Def->BuildManifest(MoveQty));
	}
	if (!AddRes.bSuccess) return false;

	const int32 RevealedPrice = Entry.RevealedBuyPrice;
	Entry.Quantity -= MoveQty;
	if (Entry.Quantity <= 0) BackroomStockItems.RemoveAt(FoundIdx);

	if (RevealedPrice > 0)
	{
		SetDynamicShopItemPrice(ItemTag, RevealedPrice);
	}
	else
	{
		OnInventoryViewChanged.Broadcast();
	}
	return true;
}

bool UNI_InventoryBaseComponent::RevealBackroomItemByQuery(
	const FString& ItemQuery,
	int32 Quantity,
	FGameplayTag& OutRevealedTag,
	FString& OutDisplayName)
{
	OutRevealedTag = FGameplayTag::EmptyTag;
	OutDisplayName.Reset();
	if (!HasInventoryAuthority()) return false;
	if (Quantity <= 0) return false;

	const FString QueryLower = ItemQuery.TrimStartAndEnd().ToLower();
	if (QueryLower.IsEmpty()) return false;

	for (const FNI_BackroomStockEntry& Entry : BackroomStockItems)
	{
		if (Entry.Quantity <= 0) continue;
		if (!NI_ShopExtensionInternal::DoesQueryMatchBackroomEntry(this, Entry, QueryLower)) continue;

		const FGameplayTag TargetTag = Entry.ItemTag;
		const UNI_ItemDefinition* Def = Entry.ItemDefinition.LoadSynchronous();
		if (!IsValid(Def) && TargetTag.IsValid()) Def = UNI_ItemRegistrySubsystem::FindDefinition(this, TargetTag);
		const FString DisplayName = NI_ShopExtensionInternal::ResolveDisplayNameForDefinition(Def, TargetTag);
		if (!RevealBackroomItem(TargetTag, Quantity)) return false;

		OutRevealedTag = TargetTag;
		OutDisplayName = DisplayName;
		return true;
	}
	return false;
}

bool UNI_InventoryBaseComponent::OpenOrRefreshShopForCustomer(AActor* CustomerActor)
{
	if (!HasInventoryAuthority()) return false;
	if (!IsValid(CustomerActor) || !IsShopInventory()) return false;

	if (!bAllowExternalInteraction) SetAllowExternalInteraction(true);

	UNI_InventoryBaseComponent* CustomerInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(CustomerActor);
	if (!IsValid(CustomerInv))
	{
		if (const APawn* CustomerPawn = Cast<APawn>(CustomerActor))
		{
			if (const APlayerController* CustomerPC = Cast<APlayerController>(CustomerPawn->GetController()))
			{
				CustomerInv = UNI_InventoryStatics::GetInventoryComponent(CustomerPC);
			}
		}
		else if (const APlayerController* CustomerPC = Cast<APlayerController>(CustomerActor))
		{
			CustomerInv = UNI_InventoryStatics::GetInventoryComponent(CustomerPC);
			if (!IsValid(CustomerInv) && IsValid(CustomerPC->GetPawn()))
			{
				CustomerInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(CustomerPC->GetPawn());
			}
		}
	}
	if (!IsValid(CustomerInv) || CustomerInv == this) return false;

	const bool bOpened = CustomerInv->TryBeginInventoryInteraction(GetOwner());
	if (bOpened)
	{
		OnInventoryViewChanged.Broadcast();
		CustomerInv->OnInventoryViewChanged.Broadcast();
	}
	return bOpened;
}

void UNI_InventoryBaseComponent::SetMaxInteractionDistance(float NewDistance)
{
	if (!HasInventoryAuthority()) return;

	MaxInteractionDistance = FMath::Max(0.0f, NewDistance);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, MaxInteractionDistance, this);
}

void UNI_InventoryBaseComponent::SetRequireInteractionLineOfSight(bool bRequire)
{
	if (!HasInventoryAuthority()) return;

	bRequireInteractionLineOfSight = bRequire;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bRequireInteractionLineOfSight, this);
}

void UNI_InventoryBaseComponent::SetInteractionPermissions(
	bool bAllowPlayers, bool bAllowNPCs, bool bAllowActors)
{
	if (!HasInventoryAuthority()) return;

	bAllowPlayerInteraction = bAllowPlayers;
	bAllowNpcInteraction = bAllowNPCs;
	bAllowActorInteraction = bAllowActors;
}

void UNI_InventoryBaseComponent::SetAllowExternalInteraction(bool bAllowExternal)
{
	if (!HasInventoryAuthority()) return;
	if (bAllowExternalInteraction == bAllowExternal) return;

	bAllowExternalInteraction = bAllowExternal;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bAllowExternalInteraction, this);
	UpdateReplicatedSubObjectsCondition();
}

void UNI_InventoryBaseComponent::SetInteractionLockTimeout(
	bool bEnabled, float TimeoutSeconds)
{
	if (!HasInventoryAuthority()) return;

	bEnableInteractionLockTimeout = bEnabled;
	InteractionLockTimeoutSeconds = FMath::Max(1.0f, TimeoutSeconds);
	if (IsValid(ActiveInteractorActor))
	{
		RefreshInteractionLockTimeout(ActiveInteractorActor);
	}
}

void UNI_InventoryBaseComponent::SetMoneyInternal(int32 NewMoney)
{
	const int32 OldMoney = Money;
	Money = FMath::Max(0, NewMoney);
	if (Money != OldMoney)
	{
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, Money, this);
		IncrementServerRevision();
	}
	OnMoneyChanged.Broadcast(OldMoney, Money);
}

bool UNI_InventoryBaseComponent::ConsumeMoneyInternal(int32 Amount)
{
	const int32 SafeAmount = FMath::Max(0, Amount);
	if (Money < SafeAmount) return false;

	SetMoneyInternal(Money - SafeAmount);
	return true;
}

void UNI_InventoryBaseComponent::SetMoney(int32 NewMoney)
{
	if (!HasInventoryAuthority()) return;

	SetMoneyInternal(NewMoney);
}

void UNI_InventoryBaseComponent::AddMoney(int32 Delta)
{
	if (!HasInventoryAuthority()) return;

	SetMoneyInternal(SaturatingAddInt32(Money, Delta));
}

bool UNI_InventoryBaseComponent::ConsumeMoney(int32 Amount)
{
	if (!HasInventoryAuthority()) return false;

	return ConsumeMoneyInternal(FMath::Max(0, Amount));
}

void UNI_InventoryBaseComponent::OnRep_Money(int32 OldMoney)
{
	OnMoneyChanged.Broadcast(OldMoney, Money);
}

void UNI_InventoryBaseComponent::OnRep_HotbarSlotCount()
{
	BroadcastHotbarSlotCountChanged();
	BroadcastSelectedHotbarItemChanged();
}

void UNI_InventoryBaseComponent::OnRep_InventorySlotCount()
{
	RebuildSlotAndInstanceIndex();
	BroadcastInventorySlotCountChanged();
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::OnRep_StorageMode()
{
	RebuildItemCountCache();
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::OnRep_LightweightItems()
{
	RebuildItemCountCache();
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::OnRep_SelectedHotbarIndex(int32 OldIndex)
{
	BroadcastSelectedHotbarItemChanged();
}

void UNI_InventoryBaseComponent::OnRep_LostAndFoundItems()
{
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::OnRep_SlotFilterRules()
{
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::OnRep_ContainerRules()
{
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::OnRep_ServerRevision(int64 OldRevision)
{
	ReconcilePendingPredictions();
	if (!IncomingExternalPredictions.IsEmpty())
	{
		TArray<UNI_InventoryBaseComponent*> InitiatorsToWake;
		for (const FNI_IncomingExternalPredictionEntry& Entry : IncomingExternalPredictions)
		{
			if (UNI_InventoryBaseComponent* Initiator = Entry.InitiatorInventory.Get(); IsValid(Initiator) && Initiator != this)
			{
				InitiatorsToWake.AddUnique(Initiator);
			}
		}
		for (const auto& Pair : IncomingExternalPredictionInitiators)
		{
			if (UNI_InventoryBaseComponent* Initiator = Pair.Value.Get(); IsValid(Initiator) && Initiator != this)
			{
				InitiatorsToWake.AddUnique(Initiator);
			}
		}

		if (!InitiatorsToWake.IsEmpty())
		{
			for (UNI_InventoryBaseComponent* Initiator : InitiatorsToWake)
			{
				Initiator->ReconcilePendingPredictions();
			}
		}
		else
		{
			AActor* TargetActor = IsValid(ActiveInteractorActor) ? ActiveInteractorActor.Get() : GetOwner();
			if (UNI_InventoryBaseComponent* InteractorComp = UNI_InventoryStatics::ResolveAutoResolveTargetFor(TargetActor))
			{
				if (InteractorComp != this)
				{
					InteractorComp->ReconcilePendingPredictions();
				}
			}
		}
	}
	OnServerRevisionChanged.Broadcast(OldRevision, ServerRevision);
}

FScopedRevisionBatcher::FScopedRevisionBatcher(UNI_InventoryBaseComponent* InComp)
	: Comp(InComp)
{
	if (Comp.IsValid()) Comp->BeginTransaction();
}

FScopedRevisionBatcher::~FScopedRevisionBatcher()
{
	Rollback();
}

void FScopedRevisionBatcher::Commit()
{
	if (!bCommitted && Comp.IsValid())
	{
		bCommitted = true;
		Comp->EndTransaction(true);
	}
}

void FScopedRevisionBatcher::DiscardRevisionIncrement()
{
	if (!bCommitted && Comp.IsValid())
	{
		bCommitted = true;
		Comp->EndTransaction(false);
	}
}

void FScopedRevisionBatcher::Rollback()
{
	DiscardRevisionIncrement();
}

void UNI_InventoryBaseComponent::BeginTransaction()
{
	TransactionDepth++;
}

void UNI_InventoryBaseComponent::EndTransaction(bool bCommit)
{
	TransactionDepth = FMath::Max(0, TransactionDepth - 1);
	if (TransactionDepth == 0)
	{
		const bool bShouldBroadcastView = bCommit && bTransactionViewChanged;
		bTransactionViewChanged = false;
		if (bCommit && bTransactionDirty)
		{
			bTransactionDirty = false;
			IncrementServerRevision();
		}
		else
		{
			bTransactionDirty = false;
		}
		if (bShouldBroadcastView && !bSuppressItemChangeEvents)
		{
			OnInventoryViewChanged.Broadcast();
		}
	}
}

int64 UNI_InventoryBaseComponent::IncrementServerRevision()
{
	if (!HasInventoryAuthority()) return ServerRevision;
	if (TransactionDepth > 0)
	{
		bTransactionDirty = true;
		return ServerRevision;
	}

	const int64 OldRevision = ServerRevision;
	ServerRevision++;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ServerRevision, this);
	OnServerRevisionChanged.Broadcast(OldRevision, ServerRevision);
	return ServerRevision;
}

void UNI_InventoryBaseComponent::RecordIdempotentResult(
	const FGuid& CommandId, const FNI_InventoryTransactionResult& Result)
{
	if (!CommandId.IsValid()) return;
	if (!UNI_DeveloperSettings::GetActiveConfig().NetworkAndPersistence.bEnableCommandIdempotencyCache) return;

	if (IdempotencyCache.Num() >= MaxIdempotencyCacheSize)
	{
		if (IdempotencyFifoQueue.Num() > 0)
		{
			const FGuid OldestId = IdempotencyFifoQueue[0];
			IdempotencyFifoQueue.RemoveAt(0);
			IdempotencyCache.Remove(OldestId);
		}
	}

	FNI_IdempotentCacheEntry Entry;
	Entry.Result = Result;
	Entry.CachedTime = FPlatformTime::Seconds();
	IdempotencyCache.Add(CommandId, Entry);
	IdempotencyFifoQueue.Add(CommandId);
}

bool UNI_InventoryBaseComponent::FindIdempotentResult(
	const FGuid& CommandId, FNI_InventoryTransactionResult& OutResult) const
{
	if (!CommandId.IsValid()) return false;
	if (!UNI_DeveloperSettings::GetActiveConfig().NetworkAndPersistence.bEnableCommandIdempotencyCache) return false;

	if (const FNI_IdempotentCacheEntry* Found = IdempotencyCache.Find(CommandId))
	{
		OutResult = Found->Result;
		return true;
	}
	return false;
}
