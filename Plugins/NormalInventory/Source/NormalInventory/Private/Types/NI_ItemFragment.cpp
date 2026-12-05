// Copyright @Xilan

#include "Types/NI_ItemFragment.h"

#include "Components/NI_InventoryBaseComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Types/NI_GameplayTags.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Ports/NI_ItemUseHandlerInterface.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "UI/NI_ItemDescription.h"

namespace
{
int32 GetIntegralModifierValue(float Value)
{
	return FMath::RoundToInt(Value);
}
}

FNI_ImageFragment::FNI_ImageFragment()
{
	SetFragmentTag(FragmentTags::ImageFragment.GetTag());
}

FNI_StackableFragment::FNI_StackableFragment()
{
	SetFragmentTag(FragmentTags::StackableFragment.GetTag());
}

int32 FNI_StackableFragment::GetMaxStackSize() const
{
	const int32 BaseMaxStack = FMath::Max(1, MaxStackSize);
	if (BaseMaxStack <= 1) return 1;
	const float Scale = FMath::Max(0.1f, UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.GlobalMaxStackSizeScale);
	return FMath::Max(1, FMath::RoundToInt(static_cast<float>(BaseMaxStack) * Scale));
}

FNI_DurabilityFragment::FNI_DurabilityFragment()
{
	SetFragmentTag(FragmentTags::DurabilityFragment.GetTag());
}

FNI_MagazineFragment::FNI_MagazineFragment()
{
	SetFragmentTag(FragmentTags::MagazineFragment.GetTag());
}

void FNI_DurabilityFragment::Manifest()
{
	Super::Manifest();
	if (!GetFragmentTag().IsValid())
	{
		SetFragmentTag(FragmentTags::DurabilityFragment);
	}

	MaxDurability = FMath::Max(0.0f, MaxDurability);
	CurrentDurability = CurrentDurability < 0.0f
		? MaxDurability
		: FMath::Clamp(CurrentDurability, 0.0f, MaxDurability);
	DurabilityPerUse = FMath::Max(0.0f, DurabilityPerUse);
	DurabilityPerSecond = FMath::Max(0.0f, DurabilityPerSecond);
}

void FNI_DurabilityFragment::SetMaxDurability(float InValue)
{
	MaxDurability = FMath::Max(0.0f, InValue);
	if (CurrentDurability >= 0.0f)
	{
		CurrentDurability = FMath::Min(CurrentDurability, MaxDurability);
	}
}

void FNI_DurabilityFragment::SetCurrentDurability(float InValue)
{
	CurrentDurability = FMath::Clamp(InValue, 0.0f, GetMaxDurability());
}

void FNI_MagazineFragment::Manifest()
{
	Super::Manifest();
	if (!GetFragmentTag().IsValid())
	{
		SetFragmentTag(FragmentTags::MagazineFragment);
	}

	MagazineCapacity = FMath::Max(1, MagazineCapacity);
	RoundsInMagazine = RoundsInMagazine < 0
		? 0
		: FMath::Clamp(RoundsInMagazine, 0, MagazineCapacity);
	RoundsPerUse = FMath::Clamp(RoundsPerUse, 1, MagazineCapacity);
}

void FNI_MagazineFragment::SetMagazineCapacity(int32 InCapacity)
{
	MagazineCapacity = FMath::Max(1, InCapacity);
	if (RoundsInMagazine >= 0)
	{
		RoundsInMagazine = FMath::Min(RoundsInMagazine, MagazineCapacity);
	}
	RoundsPerUse = FMath::Clamp(RoundsPerUse, 1, MagazineCapacity);
}

void FNI_MagazineFragment::SetRoundsInMagazine(int32 InRounds)
{
	RoundsInMagazine = FMath::Clamp(InRounds, 0, GetMagazineCapacity());
}

void FNI_MagazineFragment::SetRoundsPerUse(int32 InRounds)
{
	RoundsPerUse = FMath::Clamp(InRounds, 1, GetMagazineCapacity());
}

namespace
{
bool IsTargetSlotCountInRange(int32 TargetSlotCount, int32 MinSlotCount,
	int32 MaxSlotCount)
{
	return TargetSlotCount >= MinSlotCount && TargetSlotCount <= MaxSlotCount;
}
}

bool FNI_MoneyConsumeModifier::CanConsume(APlayerController* PC) const
{
	UNI_InventoryBaseComponent* InventoryComponent = UNI_InventoryStatics::GetInventoryComponent(PC);
	if (!IsValid(InventoryComponent)) return false;
	if (AActor* OwnerActor = InventoryComponent->GetOwner(); IsValid(OwnerActor) && !OwnerActor->HasAuthority()) return false;

	const int32 Delta = GetIntegralModifierValue(Value);
	if (Delta == 0) return false;
	if (Delta < 0 && InventoryComponent->GetMoney() < -Delta) return false;
	return true;
}

bool FNI_MoneyConsumeModifier::OnConsume(APlayerController* PC)
{
	if (!CanConsume(PC)) return false;
	UNI_InventoryBaseComponent* InventoryComponent = UNI_InventoryStatics::GetInventoryComponent(PC);
	const int32 Delta = GetIntegralModifierValue(Value);
	InventoryComponent->AddMoney(Delta);
	return true;
}

bool FNI_InventorySlotConsumeModifier::CanConsume(APlayerController* PC) const
{
	UNI_InventoryBaseComponent* InventoryComponent = UNI_InventoryStatics::GetInventoryComponent(PC);
	if (!IsValid(InventoryComponent)) return false;
	if (AActor* OwnerActor = InventoryComponent->GetOwner(); IsValid(OwnerActor) && !OwnerActor->HasAuthority()) return false;

	const int32 Delta = GetIntegralModifierValue(Value);
	if (Delta == 0) return false;

	const int32 CurrentSlotCount = InventoryComponent->GetInventorySlotCount();
	const int32 TargetSlotCount = CurrentSlotCount + Delta;
	if (!IsTargetSlotCountInRange(TargetSlotCount,
		InventoryComponent->GetMinInventorySlotCount(),
		InventoryComponent->GetMaxInventorySlotCount()))
	{
		return false;
	}

	if (TargetSlotCount < CurrentSlotCount)
	{
		const TArray<UNI_InventoryItem*> AllItems = InventoryComponent->GetAllInventoryItems();
		if (TargetSlotCount < AllItems.Num()) return false;

		TSet<int32> OccupiedSlots;
		TArray<UNI_InventoryItem*> OverflowItems;
		for (UNI_InventoryItem* Item : AllItems)
		{
			if (!IsValid(Item)) continue;
			const int32 SlotIdx = Item->GetSlotIndex();
			if (SlotIdx >= TargetSlotCount)
			{
				OverflowItems.Add(Item);
			}
			else if (SlotIdx >= 0)
			{
				OccupiedSlots.Add(SlotIdx);
			}
		}

		for (const UNI_InventoryItem* OverflowItem : OverflowItems)
		{
			bool bFoundValidSlot = false;
			for (int32 CandidateSlot = 0; CandidateSlot < TargetSlotCount; ++CandidateSlot)
			{
				if (OccupiedSlots.Contains(CandidateSlot)) continue;
				if (!InventoryComponent->CanSlotAcceptManifest(CandidateSlot, OverflowItem->GetItemManifest())) continue;
				OccupiedSlots.Add(CandidateSlot);
				bFoundValidSlot = true;
				break;
			}
			if (!bFoundValidSlot) return false;
		}
	}

	return true;
}

bool FNI_InventorySlotConsumeModifier::OnConsume(APlayerController* PC)
{
	if (!CanConsume(PC)) return false;
	UNI_InventoryBaseComponent* InventoryComponent = UNI_InventoryStatics::GetInventoryComponent(PC);
	const int32 Delta = GetIntegralModifierValue(Value);
	return InventoryComponent->SetInventorySlotCount(InventoryComponent->GetInventorySlotCount() + Delta);
}

bool FNI_HotbarSlotConsumeModifier::CanConsume(APlayerController* PC) const
{
	UNI_InventoryBaseComponent* InventoryComponent = UNI_InventoryStatics::GetInventoryComponent(PC);
	if (!IsValid(InventoryComponent)) return false;
	if (AActor* OwnerActor = InventoryComponent->GetOwner(); IsValid(OwnerActor) && !OwnerActor->HasAuthority()) return false;

	const int32 Delta = GetIntegralModifierValue(Value);
	if (Delta == 0) return false;

	const int32 TargetSlotCount = InventoryComponent->GetHotbarSlotCount() + Delta;
	return IsTargetSlotCountInRange(TargetSlotCount, 1, InventoryComponent->GetMaxHotbarSlotCount());
}

bool FNI_HotbarSlotConsumeModifier::OnConsume(APlayerController* PC)
{
	if (!CanConsume(PC)) return false;
	UNI_InventoryBaseComponent* InventoryComponent = UNI_InventoryStatics::GetInventoryComponent(PC);
	const int32 Delta = GetIntegralModifierValue(Value);
	InventoryComponent->SetHotbarSlotCount(InventoryComponent->GetHotbarSlotCount() + Delta);
	return true;
}

bool FNI_GameplayEventConsumeModifier::CanConsume(APlayerController* PC) const
{
	if (!IsValid(PC) || !EventTag.IsValid()) return false;
	AActor* TargetActor = PC->GetPawn() ? Cast<AActor>(PC->GetPawn()) : Cast<AActor>(PC);
	if (!IsValid(TargetActor)) return false;
	return IsValid(UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(TargetActor));
}

bool FNI_GameplayEventConsumeModifier::OnConsume(APlayerController* PC)
{
	if (!CanConsume(PC)) return false;
	AActor* TargetActor = PC->GetPawn() ? Cast<AActor>(PC->GetPawn()) : Cast<AActor>(PC);
	if (!IsValid(TargetActor)) return false;

	FGameplayEventData Payload;
	Payload.EventTag = EventTag;
	Payload.Instigator = PC;
	Payload.Target = TargetActor;
	Payload.EventMagnitude = EventMagnitude;
	UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(TargetActor, EventTag, Payload);
	return true;
}

bool FNI_GameplayEventConsumeModifier::IsStackCompatible(const FNI_ItemFragment* Other) const
{
	if (!Super::IsStackCompatible(Other)) return false;
	const FNI_GameplayEventConsumeModifier* OtherEvent = static_cast<const FNI_GameplayEventConsumeModifier*>(Other);
	if (!OtherEvent) return false;
	return EventTag == OtherEvent->EventTag
		&& FMath::RoundToInt64(static_cast<double>(EventMagnitude) * 1000.0)
			== FMath::RoundToInt64(static_cast<double>(OtherEvent->EventMagnitude) * 1000.0);
}

uint32 FNI_GameplayEventConsumeModifier::ComputeStackStateHash() const
{
	uint32 Hash = Super::ComputeStackStateHash();
	Hash = HashCombine(Hash, GetTypeHash(EventTag));
	Hash = HashCombine(Hash, GetTypeHash(FMath::RoundToInt64(static_cast<double>(EventMagnitude) * 1000.0)));
	return Hash;
}

void FNI_InventoryItemFragment::Assimilate(UNI_CompositeBase* Composite) const
{
	if (!IsValid(Composite) || !MatchedWidgetTag(Composite)) return;
	Composite->Expand();
}

bool FNI_InventoryItemFragment::MatchedWidgetTag(const UNI_CompositeBase* Composite) const
{
	return IsValid(Composite) &&
		Composite->GetFragmentTag().MatchesTagExact(GetFragmentTag());
}

void FNI_ImageFragment::Assimilate(UNI_CompositeBase* Composite) const
{
	FNI_InventoryItemFragment::Assimilate(Composite);
	if (!MatchedWidgetTag(Composite)) return;

	UNI_Leaf_Image* Leaf = Cast<UNI_Leaf_Image>(Composite);
	if (!IsValid(Leaf)) return;

	Leaf->SetImage(Icon);
	Leaf->SetBoxSize(IconDemensions);
	Leaf->SetImageSize(IconDemensions);
}

void FNI_TextFragment::Assimilate(UNI_CompositeBase* Composite) const
{
	FNI_InventoryItemFragment::Assimilate(Composite);
	if (!MatchedWidgetTag(Composite)) return;

	UNI_Leaf_Text* Leaf = Cast<UNI_Leaf_Text>(Composite);
	if (!IsValid(Leaf)) return;

	Leaf->SetText(FragmentText);
}

void FNI_LabeledNumberFragment::Assimilate(UNI_CompositeBase* Composite) const
{
	FNI_InventoryItemFragment::Assimilate(Composite);
	if (!MatchedWidgetTag(Composite)) return;

	UNI_Leaf_LabeledValue* Leaf = Cast<UNI_Leaf_LabeledValue>(Composite);
	if (!IsValid(Leaf)) return;

	Leaf->SetText_Label(LabelText, bCollapseLabel);

	FNumberFormattingOptions Options;
	Options.MinimumFractionalDigits = GetMinFractionalDigits();
	Options.MaximumFractionalDigits = GetEffectiveFractionalDigits();
	Leaf->SetText_Value(FText::AsNumber(Value, &Options), bCollapseValue);
}

int64 FNI_LabeledNumberFragment::GetQuantizedScaledValue(int32 FractionalDigits) const
{
	const int32 Digits = FMath::Clamp(FractionalDigits, 0, 6);
	const double Scale = FMath::Pow(10.0, static_cast<double>(Digits));
	return FMath::RoundToInt64(static_cast<double>(Value) * Scale);
}

float FNI_LabeledNumberFragment::QuantizeValueToDisplayPrecision(float InValue) const
{
	const int32 Digits = GetEffectiveFractionalDigits();
	const double Scale = FMath::Pow(10.0, static_cast<double>(Digits));
	const int64 QuantizedScaled = FMath::RoundToInt64(static_cast<double>(InValue) * Scale);
	if (QuantizedScaled == 0) return 0.0f;
	return static_cast<float>(static_cast<double>(QuantizedScaled) / Scale);
}

bool FNI_LabeledNumberFragment::IsStackCompatible(const FNI_ItemFragment* Other) const
{
	const FNI_LabeledNumberFragment* OtherNum = static_cast<const FNI_LabeledNumberFragment*>(Other);
	if (!OtherNum) return false;
	if (bHasInstanceValue != OtherNum->bHasInstanceValue) return false;
	const int64 CanonicalA = FMath::RoundToInt64(static_cast<double>(QuantizeValueToDisplayPrecision(Value)) * 1000000.0);
	const int64 CanonicalB = FMath::RoundToInt64(static_cast<double>(OtherNum->QuantizeValueToDisplayPrecision(OtherNum->Value)) * 1000000.0);
	return CanonicalA == CanonicalB;
}

uint32 FNI_LabeledNumberFragment::ComputeStackStateHash() const
{
	const int64 CanonicalVal = FMath::RoundToInt64(static_cast<double>(QuantizeValueToDisplayPrecision(Value)) * 1000000.0);
	return HashCombine(
		GetTypeHash(bHasInstanceValue),
		GetTypeHash(CanonicalVal));
}

void FNI_LabeledNumberFragment::Manifest()
{
	Super::Manifest();
	if (bRandomizeOnManifest)
	{
		Value = FMath::RandRange(Min, Max);
		bHasInstanceValue = true;
	}
	Value = QuantizeValueToDisplayPrecision(Value);
	bRandomizeOnManifest = false;
}

void FNI_ConsumableFragment::Assimilate(UNI_CompositeBase* Composite) const
{
	Super::Assimilate(Composite);
	for (const auto& Modifier : ConsumeModifiers)
	{
		if (const FNI_ConsumeModifier* ModPtr = Modifier.GetPtr<FNI_ConsumeModifier>())
		{
			ModPtr->Assimilate(Composite);
		}
	}
}

bool FNI_ConsumableFragment::CanConsume(APlayerController* PC) const
{
	if (ConsumeModifiers.Num() == 0) return true;
	for (const auto& Modifier : ConsumeModifiers)
	{
		if (const FNI_ConsumeModifier* ModPtr = Modifier.GetPtr<FNI_ConsumeModifier>())
		{
			if (ModPtr->CanConsume(PC)) return true;
		}
	}
	return false;
}

bool FNI_ConsumableFragment::OnConsume(APlayerController* PC)
{
	if (ConsumeModifiers.Num() == 0) return true;

	bool bAnySuccess = false;
	for (auto& Modifier : ConsumeModifiers)
	{
		if (FNI_ConsumeModifier* ModPtr = Modifier.GetMutablePtr<FNI_ConsumeModifier>())
		{
			if (ModPtr->OnConsume(PC))
			{
				bAnySuccess = true;
			}
		}
	}
	return bAnySuccess;
}

void FNI_ConsumableFragment::Manifest()
{
	Super::Manifest();
	for (auto& Modifier : ConsumeModifiers)
	{
		if (FNI_ConsumeModifier* ModPtr = Modifier.GetMutablePtr<FNI_ConsumeModifier>())
		{
			ModPtr->Manifest();
		}
	}
}

bool FNI_ConsumableFragment::HasMutableInstanceState() const
{
	if (bIsRuntimeMutation) return true;
	for (const TInstancedStruct<FNI_ConsumeModifier>& Modifier : ConsumeModifiers)
	{
		if (const FNI_ConsumeModifier* ModPtr = Modifier.GetPtr<FNI_ConsumeModifier>())
		{
			if (ModPtr->HasMutableInstanceState()) return true;
		}
	}
	return false;
}

bool FNI_ConsumableFragment::ShouldPersistInSaveGame() const
{
	if (bIsRuntimeMutation) return true;
	for (const TInstancedStruct<FNI_ConsumeModifier>& Modifier : ConsumeModifiers)
	{
		if (const FNI_ConsumeModifier* ModPtr = Modifier.GetPtr<FNI_ConsumeModifier>())
		{
			if (ModPtr->ShouldPersistInSaveGame()) return true;
		}
	}
	return false;
}

bool FNI_ConsumableFragment::IsStackCompatible(const FNI_ItemFragment* Other) const
{
	const FNI_ConsumableFragment* OtherConsumable = static_cast<const FNI_ConsumableFragment*>(Other);
	if (!OtherConsumable) return false;
	if (ConsumeModifiers.Num() != OtherConsumable->ConsumeModifiers.Num()) return false;

	for (int32 Index = 0; Index < ConsumeModifiers.Num(); ++Index)
	{
		const TInstancedStruct<FNI_ConsumeModifier>& ModA = ConsumeModifiers[Index];
		const TInstancedStruct<FNI_ConsumeModifier>& ModB = OtherConsumable->ConsumeModifiers[Index];
		if (ModA.GetScriptStruct() != ModB.GetScriptStruct()) return false;

		const FNI_ConsumeModifier* PtrA = ModA.GetPtr<FNI_ConsumeModifier>();
		const FNI_ConsumeModifier* PtrB = ModB.GetPtr<FNI_ConsumeModifier>();
		if (!PtrA && !PtrB) continue;
		if (!PtrA || !PtrB) return false;
		if (PtrA->GetFragmentTag() != PtrB->GetFragmentTag()) return false;
		if (!PtrA->IsStackCompatible(PtrB)) return false;
	}
	return true;
}

uint32 FNI_ConsumableFragment::ComputeStackStateHash() const
{
	uint32 Hash = GetTypeHash(ConsumeModifiers.Num());
	for (const TInstancedStruct<FNI_ConsumeModifier>& Modifier : ConsumeModifiers)
	{
		Hash = HashCombine(Hash, GetTypeHash(Modifier.GetScriptStruct()));
		if (const FNI_ConsumeModifier* ModPtr = Modifier.GetPtr<FNI_ConsumeModifier>())
		{
			Hash = HashCombine(Hash, GetTypeHash(ModPtr->GetFragmentTag()));
			Hash = HashCombine(Hash, ModPtr->ComputeStackStateHash());
		}
	}
	return Hash;
}

namespace
{
uint32 HashTagContainerOrderIndependent(const FGameplayTagContainer& Tags)
{
	uint32 Hash = GetTypeHash(Tags.Num());
	for (const FGameplayTag& Tag : Tags)
	{
		Hash ^= GetTypeHash(Tag);
	}
	return Hash;
}
}

void FNI_ContainerFragment::Assimilate(UNI_CompositeBase* Composite) const
{
	FNI_InventoryItemFragment::Assimilate(Composite);
	if (!MatchedWidgetTag(Composite)) return;

	if (UNI_Leaf_LabeledValue* LabeledLeaf = Cast<UNI_Leaf_LabeledValue>(Composite))
	{
		LabeledLeaf->SetText_Label(
			NSLOCTEXT("NormalInventory", "ContainerSlotsLabel", "容器格数"), false);
		LabeledLeaf->SetText_Value(FText::AsNumber(GetSlotCount()), false);
		return;
	}

	if (UNI_Leaf_Text* TextLeaf = Cast<UNI_Leaf_Text>(Composite))
	{
		TextLeaf->SetText(FText::Format(
			NSLOCTEXT("NormalInventory", "ContainerSlotsSummary", "容量: {0} 格"),
			FText::AsNumber(GetSlotCount())));
	}
}

bool FNI_ContainerFragment::IsStackCompatible(const FNI_ItemFragment* Other) const
{
	const FNI_ContainerFragment* OtherContainer = static_cast<const FNI_ContainerFragment*>(Other);
	if (!OtherContainer) return false;
	return GetSlotCount() == OtherContainer->GetSlotCount()
		&& GetGridColumns() == OtherContainer->GetGridColumns()
		&& bAllowNestedContainers == OtherContainer->bAllowNestedContainers
		&& bHasStoredInventory == OtherContainer->bHasStoredInventory
		&& StoredInventoryPayload == OtherContainer->StoredInventoryPayload
		&& AllowedItemTags == OtherContainer->AllowedItemTags
		&& BlockedItemTags == OtherContainer->BlockedItemTags;
}

uint32 FNI_ContainerFragment::ComputeStackStateHash() const
{
	uint32 Hash = HashCombine(GetTypeHash(GetSlotCount()), GetTypeHash(GetGridColumns()));
	Hash = HashCombine(Hash, GetTypeHash(bAllowNestedContainers));
	Hash = HashCombine(Hash, GetTypeHash(bHasStoredInventory));
	Hash = HashCombine(Hash, GetTypeHash(StoredInventoryPayload));
	Hash = HashCombine(Hash, HashTagContainerOrderIndependent(AllowedItemTags));
	Hash = HashCombine(Hash, HashTagContainerOrderIndependent(BlockedItemTags));
	return Hash;
}
