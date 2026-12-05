// Copyright @Xilan

#include "Components/NI_HeldItemVisualComponent.h"

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/ChildActorComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInterface.h"
#include "Data/NI_ItemDefinition.h"
#include "Types/NI_ItemManifest.h"
#include "Data/NI_InventoryItem.h"
#include "Net/UnrealNetwork.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Types/NI_GameplayTags.h"

namespace
{
	bool TryGetMainHandEquippedItemTag(AActor* OwnerActor, FGameplayTag& OutTag)
	{
		AActor* EquipTarget = nullptr;
		if (INI_EquipmentProviderInterface* Provider = UNI_InventoryStatics::ResolveEquipmentProvider(OwnerActor, &EquipTarget))
		{
			FNI_ItemManifest MainHandManifest;
			if (Provider->GetEquippedItemManifest(EquipTarget, Equipment::Slot::MainHand.GetTag(), MainHandManifest))
			{
				OutTag = MainHandManifest.GetItemTypeTag();
				return OutTag.IsValid();
			}
		}
		return false;
	}

	const FName TagWeaponPresentation(TEXT("WeaponPresentation"));
	const FName TagCookerHeldItemVisual(TEXT("CookerHeldItemVisual"));
	const FName TagCookerVisualMesh(TEXT("CookerVisualMesh"));

	void ApplyHeldItemPresentationTags(UMeshComponent* MeshComp)
	{
		if (!IsValid(MeshComp)) return;
		MeshComp->ComponentTags.AddUnique(TagWeaponPresentation);
		MeshComp->ComponentTags.AddUnique(TagCookerHeldItemVisual);
	}

	UMeshComponent* FindPrimaryMeshComponent(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (UMeshComponent* RootMesh = Cast<UMeshComponent>(Actor->GetRootComponent())) return RootMesh;
		if (USkeletalMeshComponent* SkelMesh = Actor->FindComponentByClass<USkeletalMeshComponent>()) return SkelMesh;
		if (UStaticMeshComponent* StaticMesh = Actor->FindComponentByClass<UStaticMeshComponent>()) return StaticMesh;
		return Actor->FindComponentByClass<UMeshComponent>();
	}
}

UNI_HeldItemVisualComponent::UNI_HeldItemVisualComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UNI_HeldItemVisualComponent::BeginPlay()
{
	Super::BeginPlay();
	if (APawn* PawnOwner = Cast<APawn>(GetOwner()))
	{
		PawnOwner->ReceiveControllerChangedDelegate.AddDynamic(
			this, &ThisClass::HandlePawnControllerChanged);
	}
	BindInventoryValidationEvents();
	RefreshHeldItemVisual();
}

void UNI_HeldItemVisualComponent::EndPlay(
	const EEndPlayReason::Type EndPlayReason)
{
	if (APawn* PawnOwner = Cast<APawn>(GetOwner()))
	{
		PawnOwner->ReceiveControllerChangedDelegate.RemoveDynamic(
			this, &ThisClass::HandlePawnControllerChanged);
	}
	if (BoundValidationInventory.IsValid())
	{
		BoundValidationInventory->OnInventoryViewChanged.RemoveDynamic(
			this, &ThisClass::HandleOwnerInventoryViewChanged);
		BoundValidationInventory->OnSelectedHotbarItemChanged.RemoveDynamic(
			this, &ThisClass::HandleOwnerHotbarSelectionChanged);
		BoundValidationInventory.Reset();
	}
	CancelPendingVisualLoad();
	ClearVisualComponents();

	if (IsValid(StaticMeshComponent))
	{
		StaticMeshComponent->DestroyComponent();
	}
	StaticMeshComponent = nullptr;

	if (IsValid(SkeletalMeshComponent))
	{
		SkeletalMeshComponent->DestroyComponent();
	}
	SkeletalMeshComponent = nullptr;

	if (IsValid(EquippedActorComponent))
	{
		EquippedActorComponent->DestroyComponent();
	}
	EquippedActorComponent = nullptr;

	Super::EndPlay(EndPlayReason);
}

void UNI_HeldItemVisualComponent::HandlePawnControllerChanged(
	APawn* Pawn, AController* OldController, AController* NewController)
{
	BindInventoryValidationEvents();
	AActor* OwnerActor = GetOwner();
	if (bAutoSyncHeldItemWithHotbar && IsValid(OwnerActor) && OwnerActor->HasAuthority())
	{
		HandleOwnerInventoryViewChanged();
		return;
	}
	RefreshHeldItemVisual();
}

bool UNI_HeldItemVisualComponent::GetHeldItemManifest(FNI_ItemManifest& OutManifest) const
{
	if (!HeldItemTag.IsValid()) return false;
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return false;
	UNI_InventoryBaseComponent* Inventory =
		UNI_InventoryStatics::ResolveAutoResolveTargetFor(OwnerActor);
	if (IsValid(Inventory))
	{
		// 1. 优先检查快捷栏当前选中的物品（解决同 Tag 物品不同耐久度/属性时获取错误实例的问题）
		if (UNI_InventoryItem* SelectedItem = Inventory->GetSelectedHotbarItem())
		{
			if (SelectedItem->GetItemTypeTag().MatchesTagExact(HeldItemTag))
			{
				OutManifest = SelectedItem->GetItemManifest();
				return true;
			}
		}
	}

	// 2. 次优检查装备提供者/已穿戴槽位（优先 MainHand，避免主背包非激活同类物品抢先覆盖已穿戴实例）
	AActor* EquipTargetActor = nullptr;
	if (INI_EquipmentProviderInterface* Provider = UNI_InventoryStatics::ResolveEquipmentProvider(OwnerActor, &EquipTargetActor))
	{
		FNI_ItemManifest MainHandManifest;
		if (Provider->GetEquippedItemManifest(EquipTargetActor, Equipment::Slot::MainHand.GetTag(), MainHandManifest)
			&& MainHandManifest.GetItemTypeTag().MatchesTagExact(HeldItemTag))
		{
			OutManifest = MainHandManifest;
			return true;
		}

		TArray<FGameplayTag> EquippedSlots;
		Provider->GetAllEquippedSlots(EquipTargetActor, EquippedSlots);
		for (const FGameplayTag& SlotTag : EquippedSlots)
		{
			FNI_ItemManifest EquippedManifest;
			if (Provider->GetEquippedItemManifest(EquipTargetActor, SlotTag, EquippedManifest)
				&& EquippedManifest.GetItemTypeTag().MatchesTagExact(HeldItemTag))
			{
				OutManifest = EquippedManifest;
				return true;
			}
		}
	}

	// 3. 回退搜索背包其余槽位
	if (IsValid(Inventory))
	{
		for (UNI_InventoryItem* Item : Inventory->GetAllInventoryItems())
		{
			if (Item && Item->GetItemTypeTag().MatchesTagExact(HeldItemTag))
			{
				OutManifest = Item->GetItemManifest();
				return true;
			}
		}
	}

	// 远程客户端（SimulatedProxy）私有背包数据不复制，降级通过全局定义构建静态 Manifest 保证视觉表现正常
	if (const UNI_ItemDefinition* Definition = UNI_ItemRegistrySubsystem::FindDefinition(this, HeldItemTag))
	{
		OutManifest = Definition->BuildManifest(1);
		return true;
	}

	return false;
}

void UNI_HeldItemVisualComponent::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, HeldItemTag);
	DOREPLIFETIME(ThisClass, ExternallyPresentedItemTags);
}

void UNI_HeldItemVisualComponent::SetHeldItemTag(FGameplayTag NewHeldItemTag)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		Server_SetHeldItemTag(NewHeldItemTag);
		return;
	}

	BindInventoryValidationEvents();

	if (HeldItemTag.MatchesTagExact(NewHeldItemTag)) return;

	const FGameplayTag PreviousHeldItemTag = HeldItemTag;
	HeldItemTag = NewHeldItemTag;
	OnHeldItemTagChanged.Broadcast(PreviousHeldItemTag, HeldItemTag);
	RefreshHeldItemVisual();
}

void UNI_HeldItemVisualComponent::ClearHeldItem()
{
	SetHeldItemTag(FGameplayTag::EmptyTag);
}

void UNI_HeldItemVisualComponent::OnRep_HeldItemTag(
	FGameplayTag PreviousHeldItemTag)
{
	OnHeldItemTagChanged.Broadcast(PreviousHeldItemTag, HeldItemTag);
	RefreshHeldItemVisual();
}

void UNI_HeldItemVisualComponent::AddExternallyPresentedItemTag(
	FGameplayTag ItemTag)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (!ItemTag.IsValid() || ExternallyPresentedItemTags.HasTagExact(ItemTag)) return;

	ExternallyPresentedItemTags.AddTag(ItemTag);
	const bool bNowExternallyManaged = IsHeldItemVisualExternallyManaged(HeldItemTag);
	if (bNowExternallyManaged != bLastHeldItemExternallyManaged)
	{
		bLastHeldItemExternallyManaged = bNowExternallyManaged;
		RefreshHeldItemVisual();
	}
}

void UNI_HeldItemVisualComponent::RemoveExternallyPresentedItemTag(FGameplayTag ItemTag)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (!ItemTag.IsValid() || !ExternallyPresentedItemTags.HasTagExact(ItemTag)) return;
	ExternallyPresentedItemTags.RemoveTag(ItemTag);
	const bool bNowExternallyManaged = IsHeldItemVisualExternallyManaged(HeldItemTag);
	if (bNowExternallyManaged != bLastHeldItemExternallyManaged)
	{
		bLastHeldItemExternallyManaged = bNowExternallyManaged;
		RefreshHeldItemVisual();
	}
}

void UNI_HeldItemVisualComponent::OnRep_ExternallyPresentedItemTags()
{
	const bool bNowExternallyManaged = IsHeldItemVisualExternallyManaged(HeldItemTag);
	if (bNowExternallyManaged != bLastHeldItemExternallyManaged)
	{
		bLastHeldItemExternallyManaged = bNowExternallyManaged;
		RefreshHeldItemVisual();
	}
}

bool UNI_HeldItemVisualComponent::IsHeldItemVisualExternallyManaged(
	FGameplayTag ItemTag) const
{
	return ItemTag.IsValid() &&
		ItemTag.MatchesAny(ExternallyPresentedItemTags);
}

void UNI_HeldItemVisualComponent::Server_SetHeldItemTag_Implementation(
	FGameplayTag NewHeldItemTag)
{
	BindInventoryValidationEvents();

	// 清除持有（空 Tag）始终允许——客户端要 "放下" 手中物品不能被阻止。
	// 任何非空 Tag 必须能在拥有者的主背包 / 快捷栏里找到对应物品，否则视为伪造请求拒绝。
	if (NewHeldItemTag.IsValid() && !DoesOwnerHoldInventoryItemWithTag(NewHeldItemTag))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("Server_SetHeldItemTag: actor %s does not own tag %s, rejecting"),
			*GetNameSafe(GetOwner()), *NewHeldItemTag.ToString());
		return;
	}

	SetHeldItemTag(NewHeldItemTag);
}

bool UNI_HeldItemVisualComponent::DoesOwnerHoldInventoryItemWithTag(
	const FGameplayTag& Tag) const
{
	if (!Tag.IsValid()) return false;
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return false;

	UNI_InventoryBaseComponent* Inventory =
		UNI_InventoryStatics::ResolveAutoResolveTargetFor(OwnerActor);
	if (!IsValid(Inventory)) return false;

	// 1. 严格检查当前激活的快捷栏选中槽位
	if (const UNI_InventoryItem* Selected = Inventory->GetSelectedHotbarItem())
	{
		if (Selected->GetItemTypeTag().MatchesTagExact(Tag)) return true;
	}

	// 2. 检查装备提供者/已穿戴槽位（防止穿戴状态武器因不占快捷栏被误判）
	AActor* EquipTargetActor = nullptr;
	if (INI_EquipmentProviderInterface* Provider = UNI_InventoryStatics::ResolveEquipmentProvider(OwnerActor, &EquipTargetActor))
	{
		TArray<FGameplayTag> EquippedSlots;
		Provider->GetAllEquippedSlots(EquipTargetActor, EquippedSlots);
		for (const FGameplayTag& SlotTag : EquippedSlots)
		{
			FNI_ItemManifest EquippedManifest;
			if (Provider->GetEquippedItemManifest(EquipTargetActor, SlotTag, EquippedManifest))
			{
				if (EquippedManifest.GetItemTypeTag().MatchesTagExact(Tag)) return true;
			}
		}
	}

	// 拒绝从主背包非激活/非装备槽位越权手持
	return false;
}

void UNI_HeldItemVisualComponent::RefreshHeldItemVisual()
{
	CancelPendingVisualLoad();
	ClearVisualComponents();

	bLastHeldItemExternallyManaged = IsHeldItemVisualExternallyManaged(HeldItemTag);
	if (!UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableHeldItemVisuals) return;
	if (!HeldItemTag.IsValid()) return;
	if (bLastHeldItemExternallyManaged) return;
	if (GetNetMode() == NM_DedicatedServer) return;

	const UNI_ItemDefinition* Definition =
		UNI_ItemRegistrySubsystem::FindDefinition(this, HeldItemTag);
	if (!IsValid(Definition)) return;

	enum class EHeldVisualAssetKind : uint8
	{
		None,
		EquippedActor,
		StaticMesh,
		SkeletalMesh
	};

	EHeldVisualAssetKind SelectedKind = EHeldVisualAssetKind::None;
	TArray<FSoftObjectPath> AssetsToLoad;
	FSoftObjectPath FallbackMatPath;

	// 仅加载最高优先级的单一视觉资产（EquippedActorClass > HandStaticMesh > HandSkeletalMesh），避免冗余 IO 与内存浪费。
	if (!Definition->GetEquippedActorClass().IsNull())
	{
		SelectedKind = EHeldVisualAssetKind::EquippedActor;
		AssetsToLoad.Add(Definition->GetEquippedActorClass().ToSoftObjectPath());
	}
	else if (!Definition->GetHandStaticMesh().IsNull())
	{
		SelectedKind = EHeldVisualAssetKind::StaticMesh;
		AssetsToLoad.Add(Definition->GetHandStaticMesh().ToSoftObjectPath());
		FallbackMatPath = Definition->GetHandStaticMesh().GetAssetName().Contains(TEXT("Cylinder"))
			? FSoftObjectPath(TEXT("/NormalInventory/Art/Materials/MI_NI_Carpet_Blue.MI_NI_Carpet_Blue"))
			: FSoftObjectPath(TEXT("/NormalInventory/Art/Materials/MI_NI_Pickup_Default.MI_NI_Pickup_Default"));
		if (FallbackMatPath.IsValid())
		{
			AssetsToLoad.AddUnique(FallbackMatPath);
		}
	}
	else if (!Definition->GetHandSkeletalMesh().IsNull())
	{
		SelectedKind = EHeldVisualAssetKind::SkeletalMesh;
		AssetsToLoad.Add(Definition->GetHandSkeletalMesh().ToSoftObjectPath());
	}

	if (SelectedKind == EHeldVisualAssetKind::None || AssetsToLoad.IsEmpty()) return;

	const TWeakObjectPtr<UNI_HeldItemVisualComponent> WeakThis = this;
	const FGameplayTag RequestedTag = HeldItemTag;
	const uint64 RequestGeneration = HeldItemVisualGeneration;
	TSharedRef<bool> bCallbackCompleted = MakeShared<bool>(false);

	TSharedPtr<FStreamableHandle> RequestHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		AssetsToLoad,
		FStreamableDelegate::CreateLambda(
			[WeakThis, RequestedTag, RequestGeneration, SelectedKind, FallbackMatPath, bCallbackCompleted]()
		{
			*bCallbackCompleted = true;
			if (!WeakThis.IsValid() ||
				WeakThis->HeldItemVisualGeneration != RequestGeneration ||
				!WeakThis->HeldItemTag.MatchesTagExact(RequestedTag) ||
				WeakThis->IsHeldItemVisualExternallyManaged(RequestedTag))
			{
				return;
			}
			WeakThis->HeldItemLoadHandle.Reset();

			const UNI_ItemDefinition* LoadedDefinition =
				UNI_ItemRegistrySubsystem::FindDefinition(WeakThis.Get(),
					RequestedTag);
			if (!IsValid(LoadedDefinition)) return;

			const FName TargetSocket = !LoadedDefinition->GetAttachSocket().IsNone()
				? LoadedDefinition->GetAttachSocket()
				: WeakThis->HandSocketName;

			if (SelectedKind == EHeldVisualAssetKind::EquippedActor)
			{
				UClass* EquippedActorClass = LoadedDefinition->GetEquippedActorClass().Get();
				if (!IsValid(EquippedActorClass)) return;

				WeakThis->EnsureEquippedActorComponent();
				WeakThis->AttachVisualComponents(TargetSocket, LoadedDefinition->GetHeldRelativeTransform());
				if (WeakThis->EquippedActorComponent)
				{
					WeakThis->EquippedActorComponent->SetChildActorClass(EquippedActorClass);
					if (AActor* ChildActor = WeakThis->EquippedActorComponent->GetChildActor())
					{
						// 防止 ListenServer 上带 bReplicates=true 的视觉子 Actor 被再次网络复制到客户端导致重影。
						if (ChildActor->GetIsReplicated())
						{
							UE_LOG(LogTemp, Warning,
								TEXT("UNI_HeldItemVisualComponent: EquippedActorClass '%s' has bReplicates=true; disabling replication on visual child actor to avoid duplicate spawns."),
								*GetNameSafe(EquippedActorClass));
							if (AActor* OwnerActor = WeakThis->GetOwner(); IsValid(OwnerActor) && OwnerActor->HasAuthority())
							{
								ChildActor->SetReplicateMovement(false);
								ChildActor->SetReplicates(false);
							}
						}

						TArray<UPrimitiveComponent*> ChildPrimitives;
						ChildActor->GetComponents(ChildPrimitives);
						for (UPrimitiveComponent* Prim : ChildPrimitives)
						{
							if (!IsValid(Prim)) continue;
							Prim->SetCollisionEnabled(ECollisionEnabled::NoCollision);
							Prim->SetGenerateOverlapEvents(false);
						}

						ApplyHeldItemPresentationTags(FindPrimaryMeshComponent(ChildActor));
					}
					// bPropagateToChildren 保持 false：禁止强制点亮子组件 PointLight（如火把关闭态下闪烁亮一帧）
					WeakThis->EquippedActorComponent->SetVisibility(true, false);
					WeakThis->EquippedActorComponent->Activate(true);
				}
				WeakThis->ApplyVisualSuppressionState();
				WeakThis->OnHeldItemVisualApplied.Broadcast();
				return;
			}

			if (SelectedKind == EHeldVisualAssetKind::StaticMesh)
			{
				UStaticMesh* StaticMesh = LoadedDefinition->GetHandStaticMesh().Get();
				if (!IsValid(StaticMesh)) return;

				WeakThis->EnsureStaticMeshComponent();
				WeakThis->AttachVisualComponents(TargetSocket, LoadedDefinition->GetHeldRelativeTransform());
				if (WeakThis->StaticMeshComponent)
				{
					WeakThis->StaticMeshComponent->SetStaticMesh(StaticMesh);
					WeakThis->StaticMeshComponent->EmptyOverrideMaterials();
					UMaterialInterface* Slot0Mat = WeakThis->StaticMeshComponent->GetMaterial(0);
					const FString MatName = GetNameSafe(Slot0Mat);
					if (!IsValid(Slot0Mat) || MatName.Contains(TEXT("BasicShapeMaterial")) || MatName.Contains(TEXT("WorldGridMaterial")))
					{
						if (FallbackMatPath.IsValid())
						{
							if (UMaterialInterface* FallbackMat = Cast<UMaterialInterface>(FallbackMatPath.ResolveObject()))
							{
								WeakThis->StaticMeshComponent->SetMaterial(0, FallbackMat);
							}
						}
					}
					WeakThis->StaticMeshComponent->SetVisibility(true, false);
				}
				WeakThis->ApplyVisualSuppressionState();
				WeakThis->OnHeldItemVisualApplied.Broadcast();
				return;
			}

			if (SelectedKind == EHeldVisualAssetKind::SkeletalMesh)
			{
				USkeletalMesh* SkeletalMesh = LoadedDefinition->GetHandSkeletalMesh().Get();
				if (!IsValid(SkeletalMesh)) return;

				WeakThis->EnsureSkeletalMeshComponent();
				WeakThis->AttachVisualComponents(TargetSocket, LoadedDefinition->GetHeldRelativeTransform());
				if (WeakThis->SkeletalMeshComponent)
				{
					WeakThis->SkeletalMeshComponent->SetSkeletalMesh(SkeletalMesh);
					WeakThis->SkeletalMeshComponent->SetVisibility(true, false);
				}
				WeakThis->ApplyVisualSuppressionState();
				WeakThis->OnHeldItemVisualApplied.Broadcast();
			}
		}));

	if (!(*bCallbackCompleted) && HeldItemVisualGeneration == RequestGeneration)
	{
		HeldItemLoadHandle = MoveTemp(RequestHandle);
	}
}

void UNI_HeldItemVisualComponent::CancelPendingVisualLoad()
{
	++HeldItemVisualGeneration;
	if (!HeldItemLoadHandle.IsValid()) return;

	HeldItemLoadHandle->CancelHandle();
	HeldItemLoadHandle.Reset();
}

void UNI_HeldItemVisualComponent::BindInventoryValidationEvents()
{
	AActor* OwnerActor = GetOwner();
	UNI_InventoryBaseComponent* Inventory = IsValid(OwnerActor)
		? UNI_InventoryStatics::ResolveAutoResolveTargetFor(OwnerActor)
		: nullptr;
	if (BoundValidationInventory.Get() == Inventory) return;

	if (BoundValidationInventory.IsValid())
	{
		BoundValidationInventory->OnInventoryViewChanged.RemoveDynamic(
			this, &ThisClass::HandleOwnerInventoryViewChanged);
		BoundValidationInventory->OnSelectedHotbarItemChanged.RemoveDynamic(
			this, &ThisClass::HandleOwnerHotbarSelectionChanged);
	}
	BoundValidationInventory = Inventory;
	if (IsValid(Inventory))
	{
		Inventory->OnInventoryViewChanged.AddUniqueDynamic(
			this, &ThisClass::HandleOwnerInventoryViewChanged);
		Inventory->OnSelectedHotbarItemChanged.AddUniqueDynamic(
			this, &ThisClass::HandleOwnerHotbarSelectionChanged);
	}
}

void UNI_HeldItemVisualComponent::HandleOwnerHotbarSelectionChanged(int32 SelectedIndex, UNI_InventoryItem* Item)
{
	(void)SelectedIndex;
	AActor* OwnerActor = GetOwner();
	if (bAutoSyncHeldItemWithHotbar && IsValid(OwnerActor) && OwnerActor->HasAuthority())
	{
		if (Item)
		{
			FGameplayTag MainHandTag;
			if (TryGetMainHandEquippedItemTag(OwnerActor, MainHandTag))
			{
				if (const UNI_ItemDefinition* Def = UNI_ItemRegistrySubsystem::FindDefinition(this, Item->GetItemTypeTag()))
				{
					if (Def->GetHandStaticMesh().IsNull() && Def->GetHandSkeletalMesh().IsNull() && Def->GetEquippedActorClass().IsNull())
					{
						SetHeldItemTag(MainHandTag);
						return;
					}
				}
			}
			SetHeldItemTag(Item->GetItemTypeTag());
			return;
		}
	}
	HandleOwnerInventoryViewChanged();
}

void UNI_HeldItemVisualComponent::HandleOwnerInventoryViewChanged()
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return;

	if (bAutoSyncHeldItemWithHotbar && BoundValidationInventory.IsValid())
	{
		FGameplayTag MainHandTag;
		const bool bHasMainHandEquipped = TryGetMainHandEquippedItemTag(OwnerActor, MainHandTag);
		if (bHasMainHandEquipped && HeldItemTag.MatchesTagExact(MainHandTag)) return;

		if (const UNI_InventoryItem* SelectedHotbarItem = BoundValidationInventory->GetSelectedHotbarItem())
		{
			if (!HeldItemTag.MatchesTagExact(SelectedHotbarItem->GetItemTypeTag()))
			{
				SetHeldItemTag(SelectedHotbarItem->GetItemTypeTag());
			}
			return;
		}

		// 快捷栏当前激活槽位为空：若玩家已装备主手武器，自动回退显示主手装备
		if (bHasMainHandEquipped)
		{
			if (!HeldItemTag.MatchesTagExact(MainHandTag))
			{
				SetHeldItemTag(MainHandTag);
			}
			return;
		}

		if (HeldItemTag.IsValid())
		{
			ClearHeldItem();
			return;
		}
	}

	if (HeldItemTag.IsValid() && !DoesOwnerHoldInventoryItemWithTag(HeldItemTag)) ClearHeldItem();
}

void UNI_HeldItemVisualComponent::SetHeldItemVisualSuppressed(FName Reason, bool bSuppressed)
{
	const FName EffectiveReason = Reason.IsNone() ? FName(TEXT("Default")) : Reason;
	if (bSuppressed) VisualSuppressionReasons.Add(EffectiveReason);
	else VisualSuppressionReasons.Remove(EffectiveReason);
	ApplyVisualSuppressionState();
}

void UNI_HeldItemVisualComponent::SetHeldItemVisualSuppressedAuthoritative(FName Reason, bool bSuppressed)
{
	AActor* OwnerActor = GetOwner();
	if (IsValid(OwnerActor) && OwnerActor->HasAuthority())
	{
		Multicast_SetHeldItemVisualSuppressed(Reason, bSuppressed);
		return;
	}
	SetHeldItemVisualSuppressed(Reason, bSuppressed);
}

void UNI_HeldItemVisualComponent::Multicast_SetHeldItemVisualSuppressed_Implementation(FName Reason, bool bSuppressed)
{
	SetHeldItemVisualSuppressed(Reason, bSuppressed);
}

void UNI_HeldItemVisualComponent::ApplyVisualSuppressionState()
{
	const bool bHidden = !VisualSuppressionReasons.IsEmpty();
	if (IsValid(StaticMeshComponent)) StaticMeshComponent->SetHiddenInGame(bHidden, true);
	if (IsValid(SkeletalMeshComponent)) SkeletalMeshComponent->SetHiddenInGame(bHidden, true);
	if (IsValid(EquippedActorComponent))
	{
		EquippedActorComponent->SetHiddenInGame(bHidden, true);
		if (AActor* ChildActor = EquippedActorComponent->GetChildActor())
		{
			ChildActor->SetActorHiddenInGame(bHidden);
		}
	}
}

void UNI_HeldItemVisualComponent::ClearVisualComponents()
{
	if (StaticMeshComponent)
	{
		StaticMeshComponent->SetStaticMesh(nullptr);
		StaticMeshComponent->SetVisibility(false, true);
	}

	if (SkeletalMeshComponent)
	{
		SkeletalMeshComponent->SetSkeletalMesh(nullptr);
		SkeletalMeshComponent->SetVisibility(false, true);
	}

	if (EquippedActorComponent)
	{
		EquippedActorComponent->SetChildActorClass(nullptr);
		EquippedActorComponent->SetVisibility(false, true);
		EquippedActorComponent->Deactivate();
	}
}

UMeshComponent* UNI_HeldItemVisualComponent::GetActiveVisualMeshComponent() const
{
	if (IsValid(SkeletalMeshComponent) && SkeletalMeshComponent->IsVisible() && SkeletalMeshComponent->GetSkeletalMeshAsset() != nullptr)
	{
		return SkeletalMeshComponent;
	}
	if (IsValid(StaticMeshComponent) && StaticMeshComponent->IsVisible() && StaticMeshComponent->GetStaticMesh() != nullptr)
	{
		return StaticMeshComponent;
	}
	if (IsValid(EquippedActorComponent) && EquippedActorComponent->IsVisible())
	{
		if (AActor* ChildActor = EquippedActorComponent->GetChildActor())
		{
			if (UMeshComponent* ChildMesh = FindPrimaryMeshComponent(ChildActor)) return ChildMesh;
		}
	}
	return nullptr;
}

void UNI_HeldItemVisualComponent::EnsureStaticMeshComponent()
{
	if (GetNetMode() == NM_DedicatedServer) return;
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return;

	if (!StaticMeshComponent)
	{
		StaticMeshComponent = NewObject<UStaticMeshComponent>(
			OwnerActor,
			MakeUniqueObjectName(OwnerActor, UStaticMeshComponent::StaticClass(), TEXT("NI_HeldStaticMesh")));
		StaticMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		StaticMeshComponent->SetGenerateOverlapEvents(false);
		ApplyHeldItemPresentationTags(StaticMeshComponent);
		StaticMeshComponent->RegisterComponent();
	}
}

void UNI_HeldItemVisualComponent::EnsureSkeletalMeshComponent()
{
	if (GetNetMode() == NM_DedicatedServer) return;
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return;

	if (!SkeletalMeshComponent)
	{
		SkeletalMeshComponent = NewObject<USkeletalMeshComponent>(
			OwnerActor,
			MakeUniqueObjectName(OwnerActor, USkeletalMeshComponent::StaticClass(), TEXT("NI_HeldSkeletalMesh")));
		SkeletalMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SkeletalMeshComponent->SetGenerateOverlapEvents(false);
		ApplyHeldItemPresentationTags(SkeletalMeshComponent);
		SkeletalMeshComponent->RegisterComponent();
	}
}

void UNI_HeldItemVisualComponent::EnsureEquippedActorComponent()
{
	if (GetNetMode() == NM_DedicatedServer) return;
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return;

	if (!EquippedActorComponent)
	{
		EquippedActorComponent = NewObject<UChildActorComponent>(
			OwnerActor,
			MakeUniqueObjectName(OwnerActor, UChildActorComponent::StaticClass(), TEXT("NI_HeldEquippedActor")));
		EquippedActorComponent->SetIsReplicated(false);
		EquippedActorComponent->RegisterComponent();
		EquippedActorComponent->SetVisibility(false, true);
	}
}

void UNI_HeldItemVisualComponent::EnsureVisualComponents()
{
	EnsureStaticMeshComponent();
	EnsureSkeletalMeshComponent();
	EnsureEquippedActorComponent();
	AttachVisualComponents();
}

USceneComponent* UNI_HeldItemVisualComponent::ResolveAttachParent(FName TargetSocket) const
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return nullptr;

	const FName EffectiveSocket = !TargetSocket.IsNone() ? TargetSocket : HandSocketName;

	const auto ResolveMeshSocket =
		[EffectiveSocket](const USkeletalMeshComponent* MeshComponent, FName& OutResolvedSocket) -> bool
	{
		if (!IsValid(MeshComponent)) return false;
		if (EffectiveSocket.IsNone() || MeshComponent->DoesSocketExist(EffectiveSocket))
		{
			OutResolvedSocket = EffectiveSocket;
			return true;
		}
		if (EffectiveSocket == TEXT("hand_rSocket") && MeshComponent->DoesSocketExist(TEXT("hand_r")))
		{
			OutResolvedSocket = TEXT("hand_r");
			return true;
		}
		return false;
	};

	FName UnusedSocket = NAME_None;
	TArray<USkeletalMeshComponent*> OwnerMeshes;
	OwnerActor->GetComponents(OwnerMeshes);

	USkeletalMeshComponent* PreferredVisualMesh = nullptr;
	for (USkeletalMeshComponent* OwnerMesh : OwnerMeshes)
	{
		if (!IsValid(OwnerMesh) || OwnerMesh == SkeletalMeshComponent) continue;
		if (!OwnerMesh->ComponentHasTag(TagCookerVisualMesh)) continue;
		if (ResolveMeshSocket(OwnerMesh, UnusedSocket)) return OwnerMesh;
		if (!PreferredVisualMesh) PreferredVisualMesh = OwnerMesh;
	}
	if (IsValid(PreferredVisualMesh)) return PreferredVisualMesh;

	if (const ACharacter* CharacterOwner = Cast<ACharacter>(OwnerActor))
	{
		if (USkeletalMeshComponent* CharacterMesh = CharacterOwner->GetMesh())
		{
			if (ResolveMeshSocket(CharacterMesh, UnusedSocket)) return CharacterMesh;
		}
	}

	for (USkeletalMeshComponent* OwnerMesh : OwnerMeshes)
	{
		if (!IsValid(OwnerMesh) || OwnerMesh == SkeletalMeshComponent) continue;
		if (ResolveMeshSocket(OwnerMesh, UnusedSocket)) return OwnerMesh;
	}

	return OwnerActor->GetRootComponent();
}

void UNI_HeldItemVisualComponent::AttachVisualComponents(FName TargetSocket, const FTransform& ItemRelativeTransform)
{
	USceneComponent* AttachParent = ResolveAttachParent(TargetSocket);
	if (!IsValid(AttachParent)) return;

	FName EffectiveSocket = !TargetSocket.IsNone() ? TargetSocket : HandSocketName;
	if (const USkeletalMeshComponent* SkelParent = Cast<USkeletalMeshComponent>(AttachParent))
	{
		if (!EffectiveSocket.IsNone() && !SkelParent->DoesSocketExist(EffectiveSocket) &&
			EffectiveSocket == TEXT("hand_rSocket") && SkelParent->DoesSocketExist(TEXT("hand_r")))
		{
			EffectiveSocket = TEXT("hand_r");
		}
	}

	const FAttachmentTransformRules Rules =
		FAttachmentTransformRules::SnapToTargetNotIncludingScale;

	const FTransform BaseComponentTransform(RelativeRotation, RelativeLocation, RelativeScale);
	const FTransform FinalRelativeTransform = ItemRelativeTransform.Equals(FTransform::Identity)
		? BaseComponentTransform
		: (ItemRelativeTransform * BaseComponentTransform);

	if (StaticMeshComponent)
	{
		StaticMeshComponent->AttachToComponent(AttachParent, Rules, EffectiveSocket);
		StaticMeshComponent->SetRelativeTransform(FinalRelativeTransform);
	}

	if (SkeletalMeshComponent)
	{
		SkeletalMeshComponent->AttachToComponent(AttachParent, Rules, EffectiveSocket);
		SkeletalMeshComponent->SetRelativeTransform(FinalRelativeTransform);
	}

	if (EquippedActorComponent)
	{
		EquippedActorComponent->AttachToComponent(AttachParent, Rules, EffectiveSocket);
		EquippedActorComponent->SetRelativeTransform(FinalRelativeTransform);
	}
}
