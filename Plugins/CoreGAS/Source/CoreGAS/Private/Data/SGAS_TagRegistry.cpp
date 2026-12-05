// Copyright Cooker. All Rights Reserved.

#include "Data/SGAS_TagRegistry.h"
#include "Types/SGAS_StatTypes.h"
#include "Types/SGAS_TagTypes.h"
#include "Types/CGAS_Tags.h"
#include "GameplayTagsManager.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

// ============================================================================
// FSGAS_TagSource 静态成员定义
// ============================================================================

const FSGAS_TagSource FSGAS_TagSource::DefaultSource = FSGAS_TagSource(FName("Default"));

// ============================================================================
// FSGAS_TagMask 与 USGAS_TagRegistry 互操作实现
// ============================================================================

bool FSGAS_TagMask::HasTag(FGameplayTag Tag, const USGAS_TagRegistry* Registry) const
{
	if (!Registry || !Tag.IsValid() || Bits == 0) return false;
	const FSGAS_TagMask MatchMask = Registry->GetMaskForTagOrParent(Tag);
	if (!MatchMask.IsEmpty()) return HasAny(MatchMask);
	return HasTagExact(Tag, Registry);
}

bool FSGAS_TagMask::HasTagExact(FGameplayTag Tag, const USGAS_TagRegistry* Registry) const
{
	if (!Registry || !Tag.IsValid() || Bits == 0) return false;
	uint8 Bit = 0;
	return Registry->TryGetBitIndex(Tag, Bit) && Test(Bit);
}

void FSGAS_TagMask::AddTag(FGameplayTag Tag, const USGAS_TagRegistry* Registry)
{
	if (!Registry) return;
	uint8 Bit = 0;
	if (Registry->TryGetBitIndex(Tag, Bit)) Set(Bit);
}

void FSGAS_TagMask::RemoveTag(FGameplayTag Tag, const USGAS_TagRegistry* Registry)
{
	if (!Registry) return;
	uint8 Bit = 0;
	if (Registry->TryGetBitIndex(Tag, Bit)) Clear(Bit);
}

FGameplayTagContainer FSGAS_TagMask::ToTagContainer(const USGAS_TagRegistry* Registry) const
{
	FGameplayTagContainer Container;
	if (!Registry || Bits == 0) return Container;

	for (uint8 i = 0; i < MaxBits; ++i)
	{
		if (Test(i))
		{
			const FGameplayTag Tag = Registry->GetTagByBit(i);
			if (Tag.IsValid()) Container.AddTag(Tag);
		}
	}
	return Container;
}

FSGAS_TagMask FSGAS_TagMask::FromTagContainer(const FGameplayTagContainer& Container, const USGAS_TagRegistry* Registry)
{
	FSGAS_TagMask Mask;
	if (!Registry) return Mask;

	for (const FGameplayTag& Tag : Container)
	{
		uint8 Bit = 0;
		if (Registry->TryGetBitIndex(Tag, Bit)) Mask.Set(Bit);
	}
	return Mask;
}

// ============================================================================
// USGAS_TagRegistry 实现
// ============================================================================

USGAS_TagRegistry::USGAS_TagRegistry()
{
	// 严禁在 CDO 构造函数中调用 RequestGameplayTag，避免静态初始化期标签管理器尚未就绪；
	// 默认 ScannedRoots 延迟至非 CDO 实例的 PostInitProperties 中填充。
}

void USGAS_TagRegistry::PostInitProperties()
{
	Super::PostInitProperties();

	if (HasAnyFlags(RF_ClassDefaultObject)) return;

	if (ScannedRoots.IsEmpty())
	{
		auto TryAddRootTag = [this](const FGameplayTag& RootTag)
		{
			if (RootTag.IsValid()) ScannedRoots.AddTag(RootTag);
		};
		TryAddRootTag(CGAS_Tags::Sim::Trait::Root.GetTag());
		TryAddRootTag(CGAS_Tags::Sim::Identity::Root.GetTag());
		TryAddRootTag(CGAS_Tags::Sim::Ability::Root.GetTag());
		TryAddRootTag(CGAS_Tags::Sim::State::Root.GetTag());
	}

	if (TagBindings.IsEmpty() && !ScannedRoots.IsEmpty())
	{
		RebuildFromScannedRoots();
	}
	else
	{
		RebuildRuntimeCache();
	}
}

void USGAS_TagRegistry::PostLoad()
{
	Super::PostLoad();

	// 兼容迁移：如果 TagBindings 为空但定义了 ScannedRoots，自动生成初始绑定保证旧语义不变
	if (TagBindings.IsEmpty() && !ScannedRoots.IsEmpty())
	{
		RebuildFromScannedRoots();
	}
	else
	{
		RebuildRuntimeCache();
	}
}

int32 USGAS_TagRegistry::GetBitIndex(FGameplayTag Tag) const
{
	if (const uint8* Found = TagToFastBitMap.Find(Tag)) return static_cast<int32>(*Found);
	return INDEX_NONE;
}

bool USGAS_TagRegistry::TryGetBitIndex(FGameplayTag Tag, uint8& OutBitIndex) const
{
	if (const uint8* Found = TagToFastBitMap.Find(Tag))
	{
		OutBitIndex = *Found;
		return true;
	}
	return false;
}

FGameplayTag USGAS_TagRegistry::GetTagByBit(int32 BitIndex) const
{
	if (BitIndex < 0 || BitIndex >= FSGAS_TagMask::MaxBits) return FGameplayTag();
	if (const FGameplayTag* Found = FastBitToTagMap.Find(static_cast<uint8>(BitIndex))) return *Found;
	return FGameplayTag();
}

const FSGAS_TagBinding* USGAS_TagRegistry::FindBinding(FGameplayTag Tag) const
{
	return TagToBindingMap.Find(Tag);
}

const FSGAS_TagBinding* USGAS_TagRegistry::FindBindingByBit(uint8 BitIndex) const
{
	return BitToBindingMap.Find(BitIndex);
}

bool USGAS_TagRegistry::IsTagDeprecated(FGameplayTag Tag) const
{
	if (const FSGAS_TagBinding* Found = FindBinding(Tag)) return Found->bDeprecated;
	return false;
}

FSGAS_TagMask USGAS_TagRegistry::GetMaskForTagOrParent(FGameplayTag QueryTag) const
{
	if (const FSGAS_TagMask* Found = PrecomputedParentMasks.Find(QueryTag)) return *Found;
	return FSGAS_TagMask();
}

FSGAS_TagMask USGAS_TagRegistry::GetExclusiveGroupMask(FName GroupName) const
{
	if (const FSGAS_TagMask* Found = PrecomputedExclusiveGroupMasks.Find(GroupName)) return *Found;
	return FSGAS_TagMask();
}

int32 USGAS_TagRegistry::GetMappedTagCount() const
{
	return TagToFastBitMap.Num();
}

void USGAS_TagRegistry::RebuildFromScannedRoots()
{
	TagBindings.Reset();
	UGameplayTagsManager& Manager = UGameplayTagsManager::Get();

	FGameplayTagContainer AllTags;
	Manager.RequestAllGameplayTags(AllTags, /*OnlyIncludeDictionaryTags=*/true);

	TSet<FGameplayTag> Collected;
	for (const FGameplayTag& Tag : AllTags)
	{
		for (const FGameplayTag& Root : ScannedRoots)
		{
			if (Root.IsValid() && Tag != Root && Tag.MatchesTag(Root))
			{
				Collected.Add(Tag);
				break;
			}
		}
	}

	TArray<FGameplayTag> Sorted = Collected.Array();
	Sorted.Sort([](const FGameplayTag& A, const FGameplayTag& B)
	{
		return A.ToString() < B.ToString();
	});

	if (Sorted.Num() > FSGAS_TagMask::MaxBits)
	{
		UE_LOG(LogSimGAS, Error,
			TEXT("[SGAS] TagRegistry '%s' has %d tags but only %d bits available — last %d will be dropped."),
			*GetName(), Sorted.Num(), FSGAS_TagMask::MaxBits, Sorted.Num() - FSGAS_TagMask::MaxBits);
		Sorted.SetNum(FSGAS_TagMask::MaxBits);
	}

	TagBindings.Reserve(Sorted.Num());
	for (int32 i = 0; i < Sorted.Num(); ++i)
	{
		FSGAS_TagBinding Binding;
		Binding.Tag = Sorted[i];
		Binding.Bit = static_cast<uint8>(i);
		Binding.ExclusiveGroup = NAME_None;
		Binding.bDeprecated = false;
		TagBindings.Add(Binding);
	}

	RebuildRuntimeCache();
}

void USGAS_TagRegistry::RebuildBitMap()
{
	RebuildRuntimeCache();
}

void USGAS_TagRegistry::RebuildRuntimeCache()
{
	TagToFastBitMap.Reset();
	FastBitToTagMap.Reset();
	TagToBindingMap.Reset();
	BitToBindingMap.Reset();
	PrecomputedParentMasks.Reset();
	PrecomputedExclusiveGroupMasks.Reset();

	TagToBitIndex.Reset();
	BitToTag.Init(FGameplayTag(), FSGAS_TagMask::MaxBits);

	UGameplayTagsManager& Manager = UGameplayTagsManager::Get();
	TSet<FGameplayTag> SeenTags;
	uint64 UsedBitMask = 0;

	for (const FSGAS_TagBinding& Binding : TagBindings)
	{
		if (!Binding.Tag.IsValid() || Binding.Bit >= FSGAS_TagMask::MaxBits) continue;

		// 防止重复 Tag 或重复 Bit 污染反向映射、父标签掩码与互斥组掩码
		const uint64 BitFlag = (uint64(1) << Binding.Bit);
		if (SeenTags.Contains(Binding.Tag) || (UsedBitMask & BitFlag) != 0)
		{
			UE_LOG(LogSimGAS, Warning,
				TEXT("[SGAS] TagRegistry '%s': Ignoring duplicate tag or bit binding (%s -> Bit %d)."),
				*GetName(), *Binding.Tag.ToString(), Binding.Bit);
			continue;
		}
		SeenTags.Add(Binding.Tag);
		UsedBitMask |= BitFlag;

		TagToFastBitMap.Add(Binding.Tag, Binding.Bit);
		FastBitToTagMap.Add(Binding.Bit, Binding.Tag);
		TagToBindingMap.Add(Binding.Tag, Binding);
		BitToBindingMap.Add(Binding.Bit, Binding);

		TagToBitIndex.Add(Binding.Tag, static_cast<int32>(Binding.Bit));
		BitToTag[Binding.Bit] = Binding.Tag;

		if (Binding.ExclusiveGroup != NAME_None)
		{
			PrecomputedExclusiveGroupMasks.FindOrAdd(Binding.ExclusiveGroup).Set(Binding.Bit);
		}

		// 预计算父标签掩码：向上遍历父节点，使得查询任何父标签都能命中该子标签的 Bit
		FGameplayTag Current = Binding.Tag;
		while (Current.IsValid())
		{
			PrecomputedParentMasks.FindOrAdd(Current).Set(Binding.Bit);
			Current = Manager.RequestGameplayTagDirectParent(Current);
		}
	}

	// 截断 BitToTag 尾部的空项至最高使用位 + 1
	int32 MaxUsedBit = -1;
	for (int32 i = BitToTag.Num() - 1; i >= 0; --i)
	{
		if (BitToTag[i].IsValid())
		{
			MaxUsedBit = i;
			break;
		}
	}
	BitToTag.SetNum(MaxUsedBit + 1);
}

#if WITH_EDITOR
void USGAS_TagRegistry::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RebuildRuntimeCache();
}

EDataValidationResult USGAS_TagRegistry::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	auto AddError = [&Context, &Result](const FText& Message)
	{
		Context.AddError(Message);
		Result = EDataValidationResult::Invalid;
	};
	auto AddWarning = [&Context, &Result](const FText& Message)
	{
		Context.AddWarning(Message);
		if (Result != EDataValidationResult::Invalid) Result = EDataValidationResult::Valid;
	};

	const FGameplayTag SimRoot = CGAS_Tags::Sim::Root.GetTag();

	TMap<uint8, FGameplayTag> BitToFirstTag;
	TSet<FGameplayTag> SeenTags;

	for (int32 Index = 0; Index < TagBindings.Num(); ++Index)
	{
		const FSGAS_TagBinding& Binding = TagBindings[Index];

		// 1. 无效标签校验
		if (!Binding.Tag.IsValid())
		{
			AddError(FText::Format(
				NSLOCTEXT("SGASValidation", "InvalidTag", "第 {0} 个绑定条目未配置有效 GameplayTag。"),
				FText::AsNumber(Index)));
			continue;
		}

		// 2. 越界校验 (Bit >= 64)
		if (Binding.Bit >= FSGAS_TagMask::MaxBits)
		{
			AddError(FText::Format(
				NSLOCTEXT("SGASValidation", "BitOutOfRange", "标签 {0} 的位索引 {1} 越界（允许范围 0..63）。"),
				FText::FromName(Binding.Tag.GetTagName()),
				FText::AsNumber(Binding.Bit)));
		}

		// 3. Sim.* 之外的标签校验
		if (SimRoot.IsValid() && !Binding.Tag.MatchesTag(SimRoot))
		{
			AddError(FText::Format(
				NSLOCTEXT("SGASValidation", "NonSimTag", "标签 {0} 不属于 Sim.* 根分类，无法分配 Sim 位图。"),
				FText::FromName(Binding.Tag.GetTagName())));
		}

		// 4. Tag 重复校验
		if (SeenTags.Contains(Binding.Tag))
		{
			AddError(FText::Format(
				NSLOCTEXT("SGASValidation", "DuplicateTag", "标签 {0} 在绑定列表中重复配置。"),
				FText::FromName(Binding.Tag.GetTagName())));
		}
		SeenTags.Add(Binding.Tag);

		// 5. 位重复校验
		if (const FGameplayTag* ExistingTag = BitToFirstTag.Find(Binding.Bit))
		{
			AddError(FText::Format(
				NSLOCTEXT("SGASValidation", "DuplicateBit", "位索引 {0} 重复分配给不同标签：{1} 与 {2}。"),
				FText::AsNumber(Binding.Bit),
				FText::FromName(ExistingTag->GetTagName()),
				FText::FromName(Binding.Tag.GetTagName())));
		}
		else
		{
			BitToFirstTag.Add(Binding.Bit, Binding.Tag);
		}

		// 6. 废弃标记提示
		if (Binding.bDeprecated)
		{
			AddWarning(FText::Format(
				NSLOCTEXT("SGASValidation", "DeprecatedTagWarning", "标签 {0} 已被标记为废弃。"),
				FText::FromName(Binding.Tag.GetTagName())));
		}
	}

	if (Result != EDataValidationResult::Invalid) Result = EDataValidationResult::Valid;

	return Result;
}
#endif
