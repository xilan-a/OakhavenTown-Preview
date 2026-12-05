// Copyright @Xilan

#include "Data/NI_ItemDefinition.h"

#include "Settings/NI_DeveloperSettings.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemFragment.h"
#include "UObject/AssetRegistryTagsContext.h"

const FPrimaryAssetType UNI_ItemDefinition::PrimaryAssetType =
	FPrimaryAssetType(TEXT("NI_ItemDefinition"));

const FName UNI_ItemDefinition::ItemTagAssetRegistryTag(TEXT("NI_ItemTag"));

#if WITH_EDITOR
void UNI_ItemDefinition::ApplyEditorDefaults(
	const FNI_ItemDefinitionEditorDefaults& Defaults)
{
	Modify();
	PreEditChange(nullptr);
	ItemTag = Defaults.ItemTag;
	ItemCategory = Defaults.ItemCategory;
	MaxStackSize = FMath::Max(1, Defaults.MaxStackSize);
	BuyPrice = FMath::Max(0, Defaults.BuyPrice);
	SellPrice = FMath::Max(0, Defaults.SellPrice);
	Icon = Defaults.Icon;
	WorldStaticMesh = Defaults.WorldStaticMesh;
	HandStaticMesh = Defaults.HandStaticMesh;
	HandSkeletalMesh = Defaults.HandSkeletalMesh;
	AttachSocket = Defaults.AttachSocket;
	HeldRelativeTransform = Defaults.HeldRelativeTransform;
	PickupActorClass = Defaults.PickupActorClass;
	EquippedActorClass = Defaults.EquippedActorClass;
	PostEditChange();
	MarkPackageDirty();
}

void UNI_ItemDefinition::SetPickupActorClassForEditor(
	TSoftClassPtr<ANI_ItemBaseActor> NewPickupActorClass)
{
	if (PickupActorClass == NewPickupActorClass) return;

	Modify();
	PreEditChange(nullptr);
	PickupActorClass = MoveTemp(NewPickupActorClass);
	PostEditChange();
	MarkPackageDirty();
}

const FNI_ItemFragment* UNI_ItemDefinition::FindDefaultFragmentForEditor(
	const UScriptStruct* FragmentStruct,
	const FGameplayTag FragmentTag) const
{
	if (!FragmentStruct
		|| !FragmentStruct->IsChildOf(FNI_ItemFragment::StaticStruct()))
	{
		return nullptr;
	}

	const FNI_ItemFragment* Match = nullptr;
	for (const TInstancedStruct<FNI_ItemFragment>& Fragment : DefaultFragments)
	{
		if (Fragment.GetScriptStruct() != FragmentStruct) continue;

		const FNI_ItemFragment* FragmentPtr =
			Fragment.GetPtr<FNI_ItemFragment>();
		if (FragmentPtr && FragmentPtr->GetFragmentTag() == FragmentTag)
		{
			if (Match) return nullptr;
			Match = FragmentPtr;
		}
	}

	return Match;
}

FNI_ItemFragment* UNI_ItemDefinition::FindMutableDefaultFragmentForEditor(
	const UScriptStruct* FragmentStruct,
	const FGameplayTag FragmentTag)
{
	if (!FragmentStruct
		|| !FragmentStruct->IsChildOf(FNI_ItemFragment::StaticStruct()))
	{
		return nullptr;
	}

	FNI_ItemFragment* Match = nullptr;
	for (TInstancedStruct<FNI_ItemFragment>& Fragment : DefaultFragments)
	{
		if (Fragment.GetScriptStruct() != FragmentStruct) continue;

		FNI_ItemFragment* FragmentPtr =
			Fragment.GetMutablePtr<FNI_ItemFragment>();
		if (FragmentPtr && FragmentPtr->GetFragmentTag() == FragmentTag)
		{
			if (Match) return nullptr;
			Match = FragmentPtr;
		}
	}

	return Match;
}

FNI_ItemFragment*
UNI_ItemDefinition::FindOrAddMutableDefaultFragmentForEditor(
	const UScriptStruct* FragmentStruct,
	const FGameplayTag FragmentTag)
{
	if (!FragmentStruct
		|| !FragmentStruct->IsChildOf(FNI_ItemFragment::StaticStruct()))
	{
		return nullptr;
	}

	FNI_ItemFragment* ExactMatch = nullptr;
	int32 ExactMatchCount = 0;
	for (TInstancedStruct<FNI_ItemFragment>& Fragment : DefaultFragments)
	{
		FNI_ItemFragment* FragmentPtr =
			Fragment.GetMutablePtr<FNI_ItemFragment>();
		if (!FragmentPtr) continue;

		if (FragmentTag.IsValid()
			&& FragmentPtr->GetFragmentTag() == FragmentTag
			&& Fragment.GetScriptStruct() != FragmentStruct)
		{
			return nullptr;
		}
		if (Fragment.GetScriptStruct() == FragmentStruct
			&& FragmentPtr->GetFragmentTag() == FragmentTag)
		{
			ExactMatch = FragmentPtr;
			++ExactMatchCount;
		}
	}
	if (ExactMatchCount == 1) return ExactMatch;
	if (ExactMatchCount > 1) return nullptr;

	TInstancedStruct<FNI_ItemFragment>& Added = DefaultFragments.AddDefaulted_GetRef();
	Added.InitializeAsScriptStruct(FragmentStruct);
	FNI_ItemFragment* AddedFragment = Added.GetMutablePtr<FNI_ItemFragment>();
	if (AddedFragment && FragmentTag.IsValid())
	{
		AddedFragment->SetFragmentTag(FragmentTag);
	}
	return AddedFragment;
}

int32 UNI_ItemDefinition::RemoveDefaultFragmentsForEditor(
	const UScriptStruct* FragmentStruct,
	const FGameplayTag FragmentTag)
{
	if (!FragmentStruct
		|| !FragmentStruct->IsChildOf(FNI_ItemFragment::StaticStruct()))
	{
		return 0;
	}

	int32 MatchingIndex = INDEX_NONE;
	for (int32 Index = 0; Index < DefaultFragments.Num(); ++Index)
	{
		const TInstancedStruct<FNI_ItemFragment>& Fragment =
			DefaultFragments[Index];
		if (Fragment.GetScriptStruct() != FragmentStruct) continue;

		const FNI_ItemFragment* FragmentPtr =
			Fragment.GetPtr<FNI_ItemFragment>();
		if (FragmentPtr && FragmentPtr->GetFragmentTag() == FragmentTag)
		{
			if (MatchingIndex != INDEX_NONE) return 0;
			MatchingIndex = Index;
		}
	}
	if (MatchingIndex == INDEX_NONE) return 0;

	DefaultFragments.RemoveAt(MatchingIndex);
	return 1;
}
#endif

FPrimaryAssetId UNI_ItemDefinition::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(PrimaryAssetType, GetFName());
}

int32 UNI_ItemDefinition::GetMaxStackSize() const
{
	for (const TInstancedStruct<FNI_ItemFragment>& Frag : DefaultFragments)
	{
		if (const FNI_ItemFragment* Ptr = Frag.GetPtr<FNI_ItemFragment>(); Ptr && Ptr->RequiresSingleInstanceStack()) return 1;
	}
	const int32 BaseMaxStack = FMath::Max(1, MaxStackSize);
	if (BaseMaxStack <= 1) return 1;
	const float Scale = FMath::Max(0.1f, UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.GlobalMaxStackSizeScale);
	return FMath::Max(1, FMath::RoundToInt(static_cast<float>(BaseMaxStack) * Scale));
}

void UNI_ItemDefinition::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

	// 把 ItemTag 作为纯 FName 字符串暴露出去，AssetRegistrySubsystem 只需读元数据即可。
	// 未设置时写空字符串，查询方可据此判定不走元数据快路径。
	const FName TagName = ItemTag.GetTagName();
	Context.AddTag(FAssetRegistryTag(ItemTagAssetRegistryTag,
		TagName.IsNone() ? FString() : TagName.ToString(),
		FAssetRegistryTag::TT_Alphabetical));
}

FNI_ItemManifest UNI_ItemDefinition::BuildManifest(int32 StackCount) const
{
	FNI_ItemManifest Manifest;
	TArray<TInstancedStruct<FNI_ItemFragment>>& ManifestFragments =
		Manifest.GetFragmentsMutable();

	TSet<FGameplayTag> SeenTags;
	for (const TInstancedStruct<FNI_ItemFragment>& Wrapped : DefaultFragments)
	{
		const FNI_ItemFragment* Ptr = Wrapped.GetPtr<FNI_ItemFragment>();
		if (!Ptr) continue;

		const FGameplayTag Tag = Ptr->GetFragmentTag();
		if (Tag.IsValid())
		{
			if (SeenTags.Contains(Tag)) continue;
			SeenTags.Add(Tag);
		}
		ManifestFragments.Add(Wrapped);
	}

	Manifest.SetItemTypeTag(ItemTag);
	Manifest.SetItemCategory(ItemCategory);
	Manifest.SetItemDefinition(
		TSoftObjectPtr<UNI_ItemDefinition>(
			const_cast<UNI_ItemDefinition*>(this)));
	Manifest.SetPickupActorClass(PickupActorClass);
	Manifest.EnsureValidInstanceId();
	Manifest.SetSchemaVersion(1);

	const bool bRequiresSingleInstance = Manifest.RequiresSingleInstanceStack();
	const int32 SafeStackCount = bRequiresSingleInstance ? 1 : FMath::Max(1, StackCount);
	const int32 BaseMaxStackSize = bRequiresSingleInstance ? 1 : GetBaseMaxStackSize();
	if (FNI_StackableFragment* Stackable =
		Manifest.GetMutableFragmentNoMutationMark<FNI_StackableFragment>())
	{
		if (!Stackable->GetFragmentTag().IsValid())
		{
			Stackable->SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		}
		Stackable->SetMaxStackSize(BaseMaxStackSize);
		Stackable->SetStackCount(SafeStackCount);
	}
	else if (BaseMaxStackSize > 1)
	{
		FNI_StackableFragment StackableF;
		StackableF.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackableF.SetMaxStackSize(BaseMaxStackSize);
		StackableF.SetStackCount(SafeStackCount);
		ManifestFragments.Add(
			TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(
				StackableF));
	}

	if (!Icon.IsNull())
	{
		if (FNI_ImageFragment* ImageFragment =
			Manifest.GetMutableFragmentNoMutationMark<FNI_ImageFragment>())
		{
			if (!ImageFragment->GetFragmentTag().IsValid())
			{
				ImageFragment->SetFragmentTag(FragmentTags::ImageFragment.GetTag());
			}
			if (ImageFragment->GetIconSoft().IsNull())
			{
				ImageFragment->SetIcon(Icon);
			}
		}
		else
		{
			FNI_ImageFragment AutoImageFragment;
			AutoImageFragment.SetFragmentTag(FragmentTags::ImageFragment.GetTag());
			AutoImageFragment.SetIcon(Icon);
			ManifestFragments.Add(
				TInstancedStruct<FNI_ItemFragment>::Make<FNI_ImageFragment>(
					AutoImageFragment));
		}
	}

	// Auto-inject price fragments based on ItemDefinition economy values.
	// Sell price shows in the player's inventory description; buy price shows
	// in the shop inventory description. Fragments are only added when the
	// corresponding price is greater than zero, and only when the manifest
	// does not already carry a manually-authored price fragment with the same
	// tag (so designers can override the defaults). When both prices are zero
	// the item is treated as non-sellable, and a label-only price fragment is
	// injected on the SellPriceFragment leaf showing "非卖品".
	auto HasFragmentWithTag =
		[&ManifestFragments](const FGameplayTag& Tag) -> bool
	{
		for (const TInstancedStruct<FNI_ItemFragment>& Existing :
			ManifestFragments)
		{
			if (const FNI_ItemFragment* Fragment =
				Existing.GetPtr<FNI_ItemFragment>())
			{
				if (Fragment->GetFragmentTag().MatchesTagExact(Tag)) return true;
			}
		}
		return false;
	};

	auto InjectPriceFragment =
		[&ManifestFragments, &HasFragmentWithTag](const FGameplayTag& Tag,
		                                          int32 Price,
		                                          const FText& DefaultLabel)
	{
		if (Price <= 0 || !Tag.IsValid() || HasFragmentWithTag(Tag)) return;

		FNI_PriceFragment PriceFragment;
		PriceFragment.SetFragmentTag(Tag);
		PriceFragment.SetPrice(Price);
		PriceFragment.SetLabelText(DefaultLabel);
		ManifestFragments.Add(
			TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(
				PriceFragment));
	};

	if (SellPrice <= 0 && BuyPrice <= 0)
	{
		// Non-sellable item: emit a single label-only fragment so the
		// backpack-side description widget can show "非卖品" via the
		// SellPriceFragment leaf. The shop-side leaf (BuyPriceFragment)
		// receives no fragment, so non-sellable items render no price row
		// in shop UIs.
		if (FragmentTags::SellPriceFragment.GetTag().IsValid() &&
			!HasFragmentWithTag(FragmentTags::SellPriceFragment))
		{
			FNI_PriceFragment PriceFragment;
			PriceFragment.SetFragmentTag(FragmentTags::SellPriceFragment);
			PriceFragment.SetPrice(0);
			PriceFragment.SetLabelText(
				NSLOCTEXT("NI_ItemDefinition", "NonSellableLabel", "非卖品"));
			PriceFragment.SetCollapseValue(true);
			ManifestFragments.Add(
				TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(
					PriceFragment));
		}
	}
	else
	{
		InjectPriceFragment(FragmentTags::SellPriceFragment, SellPrice,
			NSLOCTEXT("NI_ItemDefinition", "SellPriceLabel", "Sell Price"));
		InjectPriceFragment(FragmentTags::BuyPriceFragment, BuyPrice,
			NSLOCTEXT("NI_ItemDefinition", "BuyPriceLabel", "Buy Price"));
	}

	return Manifest;
}

#if WITH_DEV_AUTOMATION_TESTS || WITH_AUTOMATION_TESTS
UNI_ItemDefinition* UNI_ItemDefinition::CreateMockDefinition(
	UObject* Outer, FName Name, FGameplayTag InItemTag, int32 InMaxStackSize,
	int32 InBuyPrice, int32 InSellPrice, ENI_ItemCategory InCategory)
{
	if (!Outer) Outer = GetTransientPackage();
	UNI_ItemDefinition* Def = (Name.IsNone())
		? NewObject<UNI_ItemDefinition>(Outer)
		: NewObject<UNI_ItemDefinition>(Outer, Name);
	if (!Def) return nullptr;

	Def->ItemTag = InItemTag;
	Def->MaxStackSize = FMath::Max(1, InMaxStackSize);
	Def->BuyPrice = FMath::Max(0, InBuyPrice);
	Def->SellPrice = FMath::Max(0, InSellPrice);
	Def->ItemCategory = InCategory;
	return Def;
}
#endif
