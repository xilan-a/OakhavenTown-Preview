// Copyright @Xilan

#include "Types/NI_ItemManifest.h"
#include "Types/NI_ItemFragment.h"
#include "UObject/Class.h"
#include "Components/NI_ItemComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Types/NI_GameplayTags.h"
#include "Data/NI_InventoryItem.h"
#include "UI/NI_ItemDescription.h"

#define LOCTEXT_NAMESPACE "NI_ItemManifest"

FText FNI_ItemManifest::GetDisplayName() const
{
	// 1. 优先读取 ItemNameFragment (FNI_TextFragment)
	if (const FNI_TextFragment* NameFragment = GetFragmentByTag<FNI_TextFragment>(FragmentTags::ItemNameFragment))
	{
		const FText NameText = NameFragment->GetText();
		if (!NameText.IsEmptyOrWhitespace()) return NameText;
	}

	// 2. Fallback：ItemTag 最后一段（仅开发期可读性）
	if (ItemType.IsValid())
	{
		const FString TagString = ItemType.ToString();
		int32 LastDotIndex = INDEX_NONE;
		if (TagString.FindLastChar(TEXT('.'), LastDotIndex)) return FText::FromString(TagString.RightChop(LastDotIndex + 1));
		return FText::FromString(TagString);
	}

	// 3. 最终兜底
	return LOCTEXT("UnknownItem", "Item");
}

const FNI_ItemFragment* FNI_ItemManifest::FindFragmentByTag(
	const FGameplayTag& FragmentTag) const
{
	if (!FragmentTag.IsValid()) return nullptr;

	for (const TInstancedStruct<FNI_ItemFragment>& Fragment : Fragments)
	{
		const FNI_ItemFragment* FragmentPtr =
			Fragment.GetPtr<FNI_ItemFragment>();
		if (FragmentPtr &&
			FragmentPtr->GetFragmentTag().MatchesTagExact(FragmentTag))
		{
			return FragmentPtr;
		}
	}
	return nullptr;
}

FNI_ItemFragment* FNI_ItemManifest::FindMutableFragmentByTag(
	const FGameplayTag& FragmentTag)
{
	if (!FragmentTag.IsValid()) return nullptr;

	for (TInstancedStruct<FNI_ItemFragment>& Fragment : Fragments)
	{
		FNI_ItemFragment* FragmentPtr =
			Fragment.GetMutablePtr<FNI_ItemFragment>();
		if (FragmentPtr &&
			FragmentPtr->GetFragmentTag().MatchesTagExact(FragmentTag))
		{
			FragmentPtr->SetRuntimeMutation(true);
			return FragmentPtr;
		}
	}
	return nullptr;
}

bool FNI_ItemManifest::SetFragmentByTag(
	const FGameplayTag& FragmentTag,
	const TInstancedStruct<FNI_ItemFragment>& NewFragment,
	bool bAddIfMissing,
	bool bMarkRuntimeMutation)
{
	if (!FragmentTag.IsValid()) return false;

	TInstancedStruct<FNI_ItemFragment> FragmentCopy = NewFragment;
	FNI_ItemFragment* NewFragmentPtr =
		FragmentCopy.GetMutablePtr<FNI_ItemFragment>();
	if (!NewFragmentPtr) return false;

	if (bMarkRuntimeMutation)
	{
		NewFragmentPtr->SetRuntimeMutation(true);
	}

	if (!NewFragmentPtr->GetFragmentTag().IsValid())
	{
		NewFragmentPtr->SetFragmentTag(FragmentTag);
	}
	else if (!NewFragmentPtr->GetFragmentTag().MatchesTagExact(FragmentTag))
	{
		return false;
	}

	for (TInstancedStruct<FNI_ItemFragment>& ExistingFragment : Fragments)
	{
		const FNI_ItemFragment* ExistingPtr =
			ExistingFragment.GetPtr<FNI_ItemFragment>();
		if (ExistingPtr &&
			ExistingPtr->GetFragmentTag().MatchesTagExact(FragmentTag))
		{
			ExistingFragment = MoveTemp(FragmentCopy);
			return true;
		}
	}

	if (!bAddIfMissing) return false;

	Fragments.Add(MoveTemp(FragmentCopy));
	return true;
}

bool FNI_ItemManifest::RemoveFragmentByTag(const FGameplayTag& FragmentTag)
{
	if (!FragmentTag.IsValid()) return false;

	bool bRemoved = false;
	for (int32 Index = Fragments.Num() - 1; Index >= 0; --Index)
	{
		const FNI_ItemFragment* FragmentPtr =
			Fragments[Index].GetPtr<FNI_ItemFragment>();
		if (FragmentPtr &&
			FragmentPtr->GetFragmentTag().MatchesTagExact(FragmentTag))
		{
			Fragments.RemoveAt(Index);
			bRemoved = true;
		}
	}
	return bRemoved;
}

#undef LOCTEXT_NAMESPACE

UNI_InventoryItem* FNI_ItemManifest::Manifest(UObject* NewOuter)
{
	if (!bHasManifested)
	{
		for (auto& Fragment : Fragments)
		{
			if (FNI_ItemFragment* FragPtr = Fragment.GetMutablePtr<FNI_ItemFragment>())
			{
				FragPtr->Manifest();
			}
		}
		bHasManifested = true;
	}

	UNI_InventoryItem* Item = NewObject<UNI_InventoryItem>(NewOuter, UNI_InventoryItem::StaticClass());
	Item->SetItemManifest(*this);
	// 过去版本会在这里 ClearFragments() 清空源 Manifest；这是难以从函数名推断的副作用。
	// Item 已经持有一份独立的 fragments 副本（SetItemManifest -> FInstancedStruct::Make 是拷贝
	// 语义），所以没必要也不应该破坏调用方手里那份 Manifest；现有调用点全部基于临时/局部 copy
	// 调用，行为等价。若未来确需"移动"语义，应该显式用 `Manifest&&` 重载或改名为
	// CreateInventoryItemAndConsumeFragments，而不是偷偷在普通成员函数里清空 *this。
	return Item;
}

ANI_ItemBaseActor* FNI_ItemManifest::SpawnPickupActor(const UObject* WorldContextObject, const FVector& SpawnLocation, const FRotator& SpawnRotation)
{
	if (PickupActorClass.IsNull() || !IsValid(WorldContextObject)) return nullptr;

	UWorld* World = WorldContextObject->GetWorld();
	if (!World) return nullptr;

	// 原来的 async 加载路径会在失败时直接丢掉物品（调用方已经从库存移除）；
	// 改为同步加载 + 延迟构造初始化 Manifest 后 FinishSpawning，确保 BeginPlay 与首帧网络复制状态完整。
	UClass* LoadedClass = PickupActorClass.Get();
	if (!LoadedClass)
	{
		LoadedClass = PickupActorClass.LoadSynchronous();
	}
	if (!IsValid(LoadedClass)) return nullptr;

	const FTransform SpawnTransform(SpawnRotation, SpawnLocation);
	ANI_ItemBaseActor* SpawnedActor = World->SpawnActorDeferred<ANI_ItemBaseActor>(
		LoadedClass,
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!IsValid(SpawnedActor)) return nullptr;

	if (UNI_ItemComponent* ItemComp =
		SpawnedActor->FindComponentByClass<UNI_ItemComponent>())
	{
		FNI_ItemManifest ManifestCopy = *this;
		ItemComp->InitItemManifest(MoveTemp(ManifestCopy));
	}
	SpawnedActor->FinishSpawning(SpawnTransform);
	return SpawnedActor;
}

void FNI_ItemManifest::AssimilateInventoryFragments(UNI_CompositeBase* Composite) const
{
	if (!IsValid(Composite)) return;
	const auto& InvFragments = GetAllFragmentsOfType<FNI_InventoryItemFragment>();
	for (const auto& InvFragment : InvFragments)
	{
		if (!InvFragment) continue;
		Composite->ApplyFunction([InvFragment](UNI_CompositeBase* Component) {
			if (!IsValid(Component)) return;
			InvFragment->Assimilate(Component);
			});
	}
}

void FNI_ItemManifest::ClearFragments()
{
	for (auto& Fragment : Fragments)
	{
		Fragment.Reset();
	}
	Fragments.Empty();
}

FNI_StackCompatibilityKey FNI_ItemManifest::BuildStackCompatibilityKey() const
{
	FNI_StackCompatibilityKey Key;
	Key.ItemTag = GetItemTypeTag();
	Key.DefinitionVersion = GetDefinitionVersion();
	Key.SchemaVersion = GetSchemaVersion();

	TArray<uint32> SubHashes;
	SubHashes.Reserve(Fragments.Num());
	for (const TInstancedStruct<FNI_ItemFragment>& Frag : Fragments)
	{
		if (!Frag.IsValid()) continue;
		const FNI_ItemFragment* FragPtr = Frag.GetPtr<FNI_ItemFragment>();
		if (!FragPtr || !FragPtr->HasMutableInstanceState()) continue;

		uint32 FragHash = HashCombine(GetTypeHash(Frag.GetScriptStruct()), GetTypeHash(FragPtr->GetFragmentTag()));
		FragHash = HashCombine(FragHash, FragPtr->ComputeStackStateHash());
		SubHashes.Add(FragHash);
	}
	SubHashes.Sort();

	uint32 CombinedHash = 0;
	for (const uint32 SubHash : SubHashes)
	{
		CombinedHash = HashCombine(CombinedHash, SubHash);
	}
	Key.StateHash = CombinedHash;
	return Key;
}

bool FNI_ItemManifest::RequiresSingleInstanceStack() const
{
	for (const TInstancedStruct<FNI_ItemFragment>& Frag : Fragments)
	{
		if (!Frag.IsValid()) continue;
		if (const FNI_ItemFragment* FragmentPtr = Frag.GetPtr<FNI_ItemFragment>())
		{
			if (FragmentPtr->RequiresSingleInstanceStack()) return true;
		}
	}
	return false;
}

bool FNI_ItemManifest::IsStackCompatibleWith(const FNI_ItemManifest& Other) const
{
	if (GetItemTypeTag() != Other.GetItemTypeTag()) return false;
	if (GetItemCategory() != Other.GetItemCategory()) return false;
	if (GetDefinitionVersion() != Other.GetDefinitionVersion()) return false;
	if (GetSchemaVersion() != Other.GetSchemaVersion()) return false;
	if (GetItemDefinition() != Other.GetItemDefinition()) return false;
	if (GetPickupActorClass() != Other.GetPickupActorClass()) return false;

	const auto& FragsA = GetFragments();
	const auto& FragsB = Other.GetFragments();
	if (FragsA.Num() != FragsB.Num()) return false;

	TBitArray<> MatchedBIndices(false, FragsB.Num());

	for (const auto& AFrag : FragsA)
	{
		if (!AFrag.IsValid()) return false;
		const FNI_ItemFragment* AFragPtr = AFrag.GetPtr<FNI_ItemFragment>();
		if (!AFragPtr) return false;

		const FGameplayTag Tag = AFragPtr->GetFragmentTag();
		const UScriptStruct* StructType = AFrag.GetScriptStruct();

		// 在 B 中找未被占用的相同 Tag 且相同类型的 Fragment（双射 1-1 匹配）
		const FNI_ItemFragment* FoundBFragPtr = nullptr;
		int32 FoundBIndex = INDEX_NONE;
		for (int32 BIndex = 0; BIndex < FragsB.Num(); ++BIndex)
		{
			if (MatchedBIndices[BIndex]) continue;
			const auto& BFrag = FragsB[BIndex];
			if (BFrag.IsValid() && BFrag.GetScriptStruct() == StructType)
			{
				const FNI_ItemFragment* CandidateB = BFrag.GetPtr<FNI_ItemFragment>();
				if (CandidateB)
				{
					const FGameplayTag CandidateTag = CandidateB->GetFragmentTag();
					const bool bTagMatches = (!Tag.IsValid() && !CandidateTag.IsValid()) || Tag.MatchesTagExact(CandidateTag);
					if (bTagMatches)
					{
						FoundBFragPtr = CandidateB;
						FoundBIndex = BIndex;
						break;
					}
				}
			}
		}

		if (!FoundBFragPtr || FoundBIndex == INDEX_NONE) return false;
		MatchedBIndices[FoundBIndex] = true;

		// 堆叠最大数量需一致
		if (StructType == FNI_StackableFragment::StaticStruct())
		{
			const FNI_StackableFragment* StackA = static_cast<const FNI_StackableFragment*>(AFragPtr);
			const FNI_StackableFragment* StackB = static_cast<const FNI_StackableFragment*>(FoundBFragPtr);
			if (StackA->GetMaxStackSize() != StackB->GetMaxStackSize()) return false;
		}
		else if (AFragPtr->HasMutableInstanceState() || FoundBFragPtr->HasMutableInstanceState())
		{
			// 面向对象协议：委托给 Fragment 进行实例状态相容性判定
			if (!AFragPtr->IsStackCompatible(FoundBFragPtr)) return false;
		}
		else if (AFragPtr->ShouldParticipateInStackCompatibility() && FoundBFragPtr->ShouldParticipateInStackCompatibility())
		{
			// 非可变实例状态片段进行结构体对比（展示型片段如图标、价格跳过，防止策划热更资产属性导致老存档材料无法合堆）；
			// 忽略 bIsRuntimeMutation 元标记差异，避免只读或无实质变更的写路径破坏合堆。
			if (AFragPtr->IsRuntimeMutation() == FoundBFragPtr->IsRuntimeMutation())
			{
				if (!StructType->CompareScriptStruct(AFrag.GetMemory(), FoundBFragPtr, 0)) return false;
			}
			else
			{
				TInstancedStruct<FNI_ItemFragment> NormalizedA = AFrag;
				TInstancedStruct<FNI_ItemFragment> NormalizedB = FragsB[FoundBIndex];
				if (FNI_ItemFragment* NormAPtr = NormalizedA.GetMutablePtr<FNI_ItemFragment>()) NormAPtr->SetRuntimeMutation(false);
				if (FNI_ItemFragment* NormBPtr = NormalizedB.GetMutablePtr<FNI_ItemFragment>()) NormBPtr->SetRuntimeMutation(false);
				if (!StructType->CompareScriptStruct(NormalizedA.GetMemory(), NormalizedB.GetMemory(), 0)) return false;
			}
		}
	}

	return true;
}

int32 FNI_ItemManifest::GetTotalStackCount() const
{
	if (const FNI_StackableFragment* Stackable = GetFragment<FNI_StackableFragment>()) return Stackable->GetStackCount();
	return 1;
}

void FNI_ItemManifest::SetTotalStackCount(int32 InCount)
{
	if (FNI_StackableFragment* Stackable = GetMutableFragmentNoMutationMark<FNI_StackableFragment>())
	{
		Stackable->SetStackCount(InCount);
	}
}
