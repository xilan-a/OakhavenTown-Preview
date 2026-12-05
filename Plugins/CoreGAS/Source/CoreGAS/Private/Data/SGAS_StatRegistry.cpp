// Copyright Cooker. All Rights Reserved.

#include "Data/SGAS_StatRegistry.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

USGAS_StatRegistry::USGAS_StatRegistry()
{
}

FPrimaryAssetId USGAS_StatRegistry::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("SGAS_StatRegistry"), GetFName());
}

const FSGAS_StatConfig& USGAS_StatRegistry::GetConfigById(FSGAS_StatId StatId) const
{
	if (const FSGAS_StatConfig* Found = IdStatConfigs.Find(StatId)) return *Found;

	// 兼容回退：如果 StatConfigs 中存在旧版枚举条目
	const ESGAS_Stat LegacyEnum = StatId.ToLegacyEnum();
	if (LegacyEnum != ESGAS_Stat::MAX_STATS)
	{
		if (const FSGAS_StatConfig* FoundLegacy = StatConfigs.Find(LegacyEnum)) return *FoundLegacy;
	}

	UE_LOG(LogSimGAS, Verbose,
		TEXT("[SGAS] StatRegistry '%s' is missing config for StatId '%s' — using safe defaults."),
		*GetName(), *StatId.ToString());
	return FallbackDefaultConfig;
}

bool USGAS_StatRegistry::HasStat(FSGAS_StatId StatId) const
{
	if (IdStatConfigs.Contains(StatId)) return true;

	const ESGAS_Stat LegacyEnum = StatId.ToLegacyEnum();
	return LegacyEnum != ESGAS_Stat::MAX_STATS && StatConfigs.Contains(LegacyEnum);
}

void USGAS_StatRegistry::GetAllStatIds(TArray<FSGAS_StatId>& OutIds) const
{
	OutIds.Reset();
	for (const TPair<FSGAS_StatId, FSGAS_StatConfig>& Pair : IdStatConfigs)
	{
		if (Pair.Key.IsValid()) OutIds.Add(Pair.Key);
	}

	// 合并 StatConfigs 中可能尚未迁移的旧枚举
	for (const TPair<ESGAS_Stat, FSGAS_StatConfig>& Pair : StatConfigs)
	{
		const FSGAS_StatId MappedId = FSGAS_StatId::FromLegacyEnum(Pair.Key);
		if (MappedId.IsValid() && !OutIds.Contains(MappedId)) OutIds.Add(MappedId);
	}
}

const FSGAS_StatConfig& USGAS_StatRegistry::GetConfig(ESGAS_Stat Stat) const
{
	if (const FSGAS_StatConfig* Found = StatConfigs.Find(Stat)) return *Found;

	// 尝试通过 FSGAS_StatId 查找
	const FSGAS_StatId MappedId = FSGAS_StatId::FromLegacyEnum(Stat);
	if (MappedId.IsValid())
	{
		if (const FSGAS_StatConfig* FoundId = IdStatConfigs.Find(MappedId)) return *FoundId;
	}

	UE_LOG(LogSimGAS, Verbose,
		TEXT("[SGAS] StatRegistry '%s' is missing config for stat '%d' — using safe defaults."),
		*GetName(), static_cast<int32>(Stat));
	return FallbackDefaultConfig;
}

ESGAS_Stat USGAS_StatRegistry::FindStatByTag(FGameplayTag Tag) const
{
	if (!Tag.IsValid()) return ESGAS_Stat::MAX_STATS;

	// 1. 优先查 StatConfigs
	for (const TPair<ESGAS_Stat, FSGAS_StatConfig>& Pair : StatConfigs)
	{
		if (Pair.Value.AssociatedTag == Tag || Pair.Value.StatId.Tag == Tag) return Pair.Key;
	}

	// 2. 检查 IdStatConfigs 并转换为枚举
	for (const TPair<FSGAS_StatId, FSGAS_StatConfig>& Pair : IdStatConfigs)
	{
		if (Pair.Key.Tag == Tag || Pair.Value.AssociatedTag == Tag || Pair.Value.StatId.Tag == Tag)
		{
			return Pair.Key.ToLegacyEnum();
		}
	}

	return ESGAS_Stat::MAX_STATS;
}

uint8 USGAS_StatRegistry::GetSlotIndex(FSGAS_StatId StatId) const
{
	if (!StatId.IsValid()) return static_cast<uint8>(INDEX_NONE);
	if (const uint8* Found = StatIdToSlotMap.Find(StatId)) return *Found;

	const ESGAS_Stat Legacy = StatId.ToLegacyEnum();
	if (Legacy != ESGAS_Stat::MAX_STATS) return static_cast<uint8>(Legacy);

	return static_cast<uint8>(INDEX_NONE);
}

bool USGAS_StatRegistry::TryGetSlotIndex(FSGAS_StatId StatId, uint8& OutSlot) const
{
	const uint8 Slot = GetSlotIndex(StatId);
	if (Slot < FSGAS_RuntimeStats::NumStats)
	{
		OutSlot = Slot;
		return true;
	}
	return false;
}

const FSGAS_StatConfig* USGAS_StatRegistry::GetConfigBySlot(uint8 SlotIndex) const
{
	if (SlotIndex >= FSGAS_RuntimeStats::NumStats) return nullptr;
	if (const FSGAS_StatId* FoundId = SlotToStatIdMap.Find(SlotIndex))
	{
		if (const FSGAS_StatConfig* Found = IdStatConfigs.Find(*FoundId)) return Found;
		const ESGAS_Stat Legacy = FoundId->ToLegacyEnum();
		if (Legacy != ESGAS_Stat::MAX_STATS)
		{
			if (const FSGAS_StatConfig* LegacyFound = StatConfigs.Find(Legacy)) return LegacyFound;
		}
	}
	if (SlotIndex < FSGAS_RuntimeStats::NumLegacyStats)
	{
		const ESGAS_Stat LegacyEnum = static_cast<ESGAS_Stat>(SlotIndex);
		if (const FSGAS_StatConfig* LegacyFound = StatConfigs.Find(LegacyEnum)) return LegacyFound;
		const FSGAS_StatId LegacyId = FSGAS_StatId::FromLegacyEnum(LegacyEnum);
		if (LegacyId.IsValid()) return IdStatConfigs.Find(LegacyId);
	}
	return nullptr;
}

void USGAS_StatRegistry::SyncAndRebuildCache()
{
	StatIdToSlotMap.Reset();
	SlotToStatIdMap.Reset();

	bool bUsedSlots[FSGAS_RuntimeStats::NumStats] = {};

	// 1. 若旧表有数据且新表为空，自动迁移到新表
	if (IdStatConfigs.Num() == 0 && StatConfigs.Num() > 0)
	{
		for (TPair<ESGAS_Stat, FSGAS_StatConfig>& Pair : StatConfigs)
		{
			const FSGAS_StatId NewId = FSGAS_StatId::FromLegacyEnum(Pair.Key);
			if (!NewId.IsValid()) continue;
			Pair.Value.StatId = NewId;
			if (!Pair.Value.AssociatedTag.IsValid()) Pair.Value.AssociatedTag = NewId.Tag;
			Pair.Value.FixedSlotIndex = static_cast<int32>(Pair.Key);
			Pair.Value.SlotIndex = static_cast<uint8>(Pair.Key);
			IdStatConfigs.Add(NewId, Pair.Value);
		}
	}

	// 2. 前 13 个槽位 (0..12) 固定保留给 ESGAS_Stat 枚举以保证 100% 向下兼容
	for (uint8 i = 0; i < FSGAS_RuntimeStats::NumLegacyStats; ++i)
	{
		bUsedSlots[i] = true;
		const ESGAS_Stat LegacyEnum = static_cast<ESGAS_Stat>(i);
		const FSGAS_StatId LegacyId = FSGAS_StatId::FromLegacyEnum(LegacyEnum);
		if (!LegacyId.IsValid()) continue;

		StatIdToSlotMap.Add(LegacyId, i);
		SlotToStatIdMap.Add(i, LegacyId);
		if (FSGAS_StatConfig* Cfg = StatConfigs.Find(LegacyEnum))
		{
			Cfg->SlotIndex = i;
			Cfg->FixedSlotIndex = static_cast<int32>(i);
		}
		if (FSGAS_StatConfig* IdCfg = IdStatConfigs.Find(LegacyId))
		{
			IdCfg->SlotIndex = i;
			IdCfg->FixedSlotIndex = static_cast<int32>(i);
		}
	}

	// 3. 将 IdStatConfigs 的有效条目向 StatConfigs 双向同步，并收集自定义 Sim.Stat.* (13..31)
	TArray<FSGAS_StatId> CustomStatIds;
	for (TPair<FSGAS_StatId, FSGAS_StatConfig>& Pair : IdStatConfigs)
	{
		if (!Pair.Key.IsValid()) continue;
		Pair.Value.StatId = Pair.Key;
		if (!Pair.Value.AssociatedTag.IsValid()) Pair.Value.AssociatedTag = Pair.Key.Tag;

		const ESGAS_Stat LegacyEnum = Pair.Key.ToLegacyEnum();
		if (LegacyEnum != ESGAS_Stat::MAX_STATS)
		{
			Pair.Value.SlotIndex = static_cast<uint8>(LegacyEnum);
			Pair.Value.FixedSlotIndex = static_cast<int32>(LegacyEnum);
			StatConfigs.FindOrAdd(LegacyEnum) = Pair.Value;
		}
		else
		{
			CustomStatIds.Add(Pair.Key);
		}
	}

	// 按 Tag 字典序排序，确保首次批量分配确定性
	CustomStatIds.Sort([](const FSGAS_StatId& A, const FSGAS_StatId& B)
	{
		return A.GetTagName().LexicalLess(B.GetTagName());
	});

	// 3a. 第一轮：严格尊重已有合法的持久化固化槽位 FixedSlotIndex (13..31)，杜绝新增/重命名破坏存量存档
	TArray<FSGAS_StatId> UnassignedCustomStatIds;
	UnassignedCustomStatIds.Reserve(CustomStatIds.Num());

	for (const FSGAS_StatId& CustomId : CustomStatIds)
	{
		FSGAS_StatConfig* Cfg = IdStatConfigs.Find(CustomId);
		if (!Cfg) continue;

		const int32 Fixed = Cfg->FixedSlotIndex;
		if (Fixed >= static_cast<int32>(FSGAS_RuntimeStats::NumLegacyStats) && Fixed < static_cast<int32>(FSGAS_RuntimeStats::NumStats))
		{
			const uint8 Slot = static_cast<uint8>(Fixed);
			if (!bUsedSlots[Slot])
			{
				bUsedSlots[Slot] = true;
				Cfg->SlotIndex = Slot;
				StatIdToSlotMap.Add(CustomId, Slot);
				SlotToStatIdMap.Add(Slot, CustomId);
				continue;
			}

			UE_LOG(LogSimGAS, Error,
				TEXT("[SGAS] StatRegistry '%s': FixedSlotIndex %d collision on custom stat '%s' — reassigning to a free slot."),
				*GetName(), Fixed, *CustomId.ToString());
		}

		UnassignedCustomStatIds.Add(CustomId);
	}

	// 3b. 第二轮：仅为 INDEX_NONE (或无效/冲突) 的自定义属性分配最低空闲槽位并回写 FixedSlotIndex 固化
	for (const FSGAS_StatId& CustomId : UnassignedCustomStatIds)
	{
		FSGAS_StatConfig* Cfg = IdStatConfigs.Find(CustomId);
		if (!Cfg) continue;

		uint8 FreeSlot = static_cast<uint8>(INDEX_NONE);
		for (uint8 Candidate = FSGAS_RuntimeStats::NumLegacyStats; Candidate < FSGAS_RuntimeStats::NumStats; ++Candidate)
		{
			if (!bUsedSlots[Candidate])
			{
				FreeSlot = Candidate;
				break;
			}
		}

		if (FreeSlot < FSGAS_RuntimeStats::NumStats)
		{
			bUsedSlots[FreeSlot] = true;
			Cfg->SlotIndex = FreeSlot;
			Cfg->FixedSlotIndex = static_cast<int32>(FreeSlot);
			StatIdToSlotMap.Add(CustomId, FreeSlot);
			SlotToStatIdMap.Add(FreeSlot, CustomId);
		}
		else
		{
			Cfg->SlotIndex = static_cast<uint8>(INDEX_NONE);
			UE_LOG(LogSimGAS, Warning,
				TEXT("[SGAS] StatRegistry '%s': Exceeded maximum %d stat slots while assigning slot for '%s'."),
				*GetName(), FSGAS_RuntimeStats::NumStats, *CustomId.ToString());
		}
	}
}

void USGAS_StatRegistry::PostLoad()
{
	Super::PostLoad();
	SyncAndRebuildCache();
}

void USGAS_StatRegistry::PostInitProperties()
{
	Super::PostInitProperties();
	SyncAndRebuildCache();
}

#if WITH_EDITOR
void USGAS_StatRegistry::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	SyncAndRebuildCache();
}

EDataValidationResult USGAS_StatRegistry::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	TSet<FGameplayTag> SeenTags;
	TMap<int32, FSGAS_StatId> FixedSlotOwners;
	int32 CustomStatCount = 0;
	constexpr int32 MaxCustomSlots = static_cast<int32>(FSGAS_RuntimeStats::NumStats - FSGAS_RuntimeStats::NumLegacyStats);

	auto ValidateEntry = [&](const FSGAS_StatId& StatId, const FSGAS_StatConfig& Config, const FString& SourceName)
	{
		if (!StatId.IsValid())
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("SGAS", "InvalidStatIdTag", "属性注册表 {0} 中的条目 {1} 拥有无效的 StatId 标签！"),
				FText::FromString(GetName()),
				FText::FromString(SourceName)));
			Result = EDataValidationResult::Invalid;
		}
		else if (SeenTags.Contains(StatId.Tag))
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("SGAS", "DuplicateStatIdTag", "属性注册表 {0} 存在重复的属性标签: {1}！"),
				FText::FromString(GetName()),
				FText::FromName(StatId.GetTagName())));
			Result = EDataValidationResult::Invalid;
		}
		else
		{
			SeenTags.Add(StatId.Tag);
		}

		if (Config.DefaultValue > Config.MaxValue)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("SGAS", "DefaultExceedsMax", "属性注册表 {0} 中属性 {1} 的初始值 ({2}) 大于最大值 ({3})！"),
				FText::FromString(GetName()),
				FText::FromString(SourceName),
				FText::AsNumber(Config.DefaultValue),
				FText::AsNumber(Config.MaxValue)));
			Result = EDataValidationResult::Invalid;
		}

		if (!FMath::IsFinite(Config.DecayPerMinute))
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("SGAS", "NonFiniteDecay", "属性注册表 {0} 中属性 {1} 的衰减速率包含非法非有限浮点 (NaN/Inf)！"),
				FText::FromString(GetName()),
				FText::FromString(SourceName)));
			Result = EDataValidationResult::Invalid;
		}

		if (Config.QuantizationBits > 8)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("SGAS", "InvalidQuantization", "属性注册表 {0} 中属性 {1} 的量化位数 ({2}) 超出允许范围 (0..8)！"),
				FText::FromString(GetName()),
				FText::FromString(SourceName),
				FText::AsNumber(Config.QuantizationBits)));
			Result = EDataValidationResult::Invalid;
		}

		if (StatId.IsValid() && StatId.ToLegacyEnum() == ESGAS_Stat::MAX_STATS)
		{
			++CustomStatCount;
			if (Config.FixedSlotIndex != INDEX_NONE)
			{
				if (Config.FixedSlotIndex < static_cast<int32>(FSGAS_RuntimeStats::NumLegacyStats) ||
					Config.FixedSlotIndex >= static_cast<int32>(FSGAS_RuntimeStats::NumStats))
				{
					Context.AddError(FText::Format(
						NSLOCTEXT("SGAS", "InvalidFixedSlotRange", "属性注册表 {0} 中自定义属性 {1} 的固化槽位 ({2}) 超出允许范围 (13..31)！"),
						FText::FromString(GetName()),
						FText::FromString(SourceName),
						FText::AsNumber(Config.FixedSlotIndex)));
					Result = EDataValidationResult::Invalid;
				}
				else if (const FSGAS_StatId* ExistingOwner = FixedSlotOwners.Find(Config.FixedSlotIndex))
				{
					Context.AddError(FText::Format(
						NSLOCTEXT("SGAS", "DuplicateFixedSlot", "属性注册表 {0} 中固化槽位 {1} 发生冲突：{2} 与 {3} 指向同一槽位！"),
						FText::FromString(GetName()),
						FText::AsNumber(Config.FixedSlotIndex),
						FText::FromString(ExistingOwner->ToString()),
						FText::FromString(SourceName)));
					Result = EDataValidationResult::Invalid;
				}
				else
				{
					FixedSlotOwners.Add(Config.FixedSlotIndex, StatId);
				}
			}
		}
	};

	for (const TPair<FSGAS_StatId, FSGAS_StatConfig>& Pair : IdStatConfigs)
	{
		ValidateEntry(Pair.Key, Pair.Value, Pair.Key.ToString());
	}

	for (const TPair<ESGAS_Stat, FSGAS_StatConfig>& Pair : StatConfigs)
	{
		const FSGAS_StatId MappedId = Pair.Value.StatId.IsValid() ? Pair.Value.StatId : FSGAS_StatId::FromLegacyEnum(Pair.Key);
		if (const FSGAS_StatConfig* IdCfg = IdStatConfigs.Find(MappedId))
		{
			if (IdCfg->MaxValue != Pair.Value.MaxValue ||
				IdCfg->DefaultValue != Pair.Value.DefaultValue ||
				!FMath::IsNearlyEqual(IdCfg->DecayPerMinute, Pair.Value.DecayPerMinute, 0.0001f))
			{
				Context.AddWarning(FText::Format(
					NSLOCTEXT("SGAS", "DualTableConflict", "属性注册表 {0} 中属性 {1} 在 IdStatConfigs 与旧版 StatConfigs 数值不一致，同步时将以 IdStatConfigs 为准。"),
					FText::FromString(GetName()),
					FText::FromString(MappedId.ToString())));
			}
		}
		else
		{
			ValidateEntry(MappedId, Pair.Value, UEnum::GetValueAsString(Pair.Key));
		}
	}

	if (CustomStatCount > MaxCustomSlots)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("SGAS", "CustomSlotOverflow", "属性注册表 {0} 配置了 {1} 个自定义属性，超出最大允许的 {2} 个自定义槽位（总计上限 32 槽）！"),
			FText::FromString(GetName()),
			FText::AsNumber(CustomStatCount),
			FText::AsNumber(MaxCustomSlots)));
		Result = EDataValidationResult::Invalid;
	}

	if (Result != EDataValidationResult::Invalid) Result = EDataValidationResult::Valid;

	return Result;
}
#endif
