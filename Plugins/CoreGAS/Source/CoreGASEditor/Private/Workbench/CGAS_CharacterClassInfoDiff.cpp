#include "Workbench/CGAS_CharacterClassInfoDiff.h"
#include "UObject/UnrealType.h"

namespace
{
	static FString GetFullSoftPath(const FSoftObjectPath& Path)
	{
		return Path.IsNull() ? FString() : Path.ToString();
	}

	static FText FormatSoftPathText(const FString& FullPath)
	{
		return FullPath.IsEmpty() ? INVTEXT("未配置") : FText::FromString(FullPath);
	}

	static FString MakeUniqueKey(const FString& BaseKey, TMap<FString, int32>& KeyCounts)
	{
		int32& Count = KeyCounts.FindOrAdd(BaseKey);
		++Count;
		return Count == 1 ? BaseKey : FString::Printf(TEXT("%s [#%d]"), *BaseKey, Count);
	}

	static void CompareStructProperties(
		TArray<FCGAS_DiffEntry>& Diffs,
		const FText& Category,
		const UScriptStruct* StructType,
		const void* CurStruct,
		const void* BaseStruct,
		const TSet<FName>& HandledProperties)
	{
		if (!StructType || !CurStruct || !BaseStruct) return;

		for (TFieldIterator<FProperty> PropIt(StructType); PropIt; ++PropIt)
		{
			const FProperty* Prop = *PropIt;
			if (!Prop || HandledProperties.Contains(Prop->GetFName())) continue;
			if (Prop->Identical_InContainer(CurStruct, BaseStruct)) continue;

			FString OldStr;
			FString NewStr;
			Prop->ExportTextItem_InContainer(OldStr, BaseStruct, nullptr, nullptr, PPF_None);
			Prop->ExportTextItem_InContainer(NewStr, CurStruct, nullptr, nullptr, PPF_None);

			const FString DisplayStr = Prop->GetDisplayNameText().ToString();
			const FString ItemLabel = DisplayStr.IsEmpty()
				? Prop->GetName()
				: FString::Printf(TEXT("%s (%s)"), *DisplayStr, *Prop->GetName());

			const ECGAS_DiffType DiffType = OldStr.IsEmpty()
				? ECGAS_DiffType::Added
				: (NewStr.IsEmpty() ? ECGAS_DiffType::Removed : ECGAS_DiffType::Modified);

			Diffs.Add(FCGAS_DiffEntry(
				Category,
				FText::FromString(ItemLabel),
				DiffType,
				OldStr.IsEmpty() ? INVTEXT("未配置") : FText::FromString(OldStr),
				NewStr.IsEmpty() ? INVTEXT("未配置") : FText::FromString(NewStr)));
		}
	}

	static void CompareFullProfile(
		TArray<FCGAS_DiffEntry>& Diffs,
		const UCGAS_FullProfile* CurFull,
		const UCGAS_FullProfile* BaseFull,
		const FString& Prefix = FString())
	{
		if (!CurFull && !BaseFull) return;

		const FText AttrSetCat = Prefix.IsEmpty() ? INVTEXT("属性集 (AttributeSets)") : FText::FromString(Prefix + TEXT("属性集 (AttributeSets)"));
		const FText BaseDefCat = Prefix.IsEmpty() ? INVTEXT("基础配置") : FText::FromString(Prefix + TEXT("基础配置"));
		const FText AttrOverrideCat = Prefix.IsEmpty() ? INVTEXT("属性覆盖") : FText::FromString(Prefix + TEXT("属性覆盖"));
		const FText AbilityCat = Prefix.IsEmpty() ? INVTEXT("赋予能力") : FText::FromString(Prefix + TEXT("赋予能力"));
		const FText RandomCat = Prefix.IsEmpty() ? INVTEXT("FullGAS 随机池") : FText::FromString(Prefix + TEXT("FullGAS 随机池"));

		// 对比 AttributeSets (按完整对象路径并区分重复项)
		TMap<FString, int32> BaseSetCounts;
		TSet<FString> BaseSets;
		if (BaseFull)
		{
			for (const TSoftClassPtr<UAttributeSet>& Ptr : BaseFull->AttributeSets)
			{
				if (!Ptr.IsNull()) BaseSets.Add(MakeUniqueKey(GetFullSoftPath(Ptr.ToSoftObjectPath()), BaseSetCounts));
			}
		}
		TMap<FString, int32> CurSetCounts;
		TSet<FString> CurSets;
		if (CurFull)
		{
			for (const TSoftClassPtr<UAttributeSet>& Ptr : CurFull->AttributeSets)
			{
				if (!Ptr.IsNull()) CurSets.Add(MakeUniqueKey(GetFullSoftPath(Ptr.ToSoftObjectPath()), CurSetCounts));
			}
		}

		for (const FString& Removed : BaseSets.Difference(CurSets))
		{
			Diffs.Add(FCGAS_DiffEntry(AttrSetCat, FText::FromString(Removed), ECGAS_DiffType::Removed, INVTEXT("启用"), INVTEXT("移除")));
		}
		for (const FString& Added : CurSets.Difference(BaseSets))
		{
			Diffs.Add(FCGAS_DiffEntry(AttrSetCat, FText::FromString(Added), ECGAS_DiffType::Added, INVTEXT("未配置"), INVTEXT("启用")));
		}

		// 对比 DefaultAttributes (默认属性 GE - 完整对象路径)
		const FString BaseDefAttr = BaseFull ? GetFullSoftPath(BaseFull->DefaultAttributes.ToSoftObjectPath()) : FString();
		const FString CurDefAttr = CurFull ? GetFullSoftPath(CurFull->DefaultAttributes.ToSoftObjectPath()) : FString();
		if (BaseDefAttr != CurDefAttr)
		{
			const ECGAS_DiffType DiffType = BaseDefAttr.IsEmpty() ? ECGAS_DiffType::Added : (CurDefAttr.IsEmpty() ? ECGAS_DiffType::Removed : ECGAS_DiffType::Modified);
			Diffs.Add(FCGAS_DiffEntry(
				BaseDefCat,
				INVTEXT("默认属性 GE (DefaultAttributes)"),
				DiffType,
				FormatSoftPathText(BaseDefAttr),
				FormatSoftPathText(CurDefAttr)));
		}

		// 对比 ReplicationMode (网络复制模式)
		if (BaseFull && CurFull && BaseFull->ReplicationMode != CurFull->ReplicationMode)
		{
			Diffs.Add(FCGAS_DiffEntry(
				BaseDefCat,
				INVTEXT("网络复制模式 (ReplicationMode)"),
				ECGAS_DiffType::Modified,
				UEnum::GetDisplayValueAsText(BaseFull->ReplicationMode),
				UEnum::GetDisplayValueAsText(CurFull->ReplicationMode)));
		}

		// 对比初始属性覆盖 InitialAttributeOverrides (防重复键覆盖 + 区间随机字段)
		TMap<FString, int32> BaseAttrCounts;
		TMap<FString, FCGAS_InitialAttributeOverride> BaseAttrMap;
		if (BaseFull)
		{
			for (const FCGAS_InitialAttributeOverride& Over : BaseFull->InitialAttributeOverrides)
			{
				if (Over.Attribute.IsValid()) BaseAttrMap.Add(MakeUniqueKey(Over.Attribute.GetName(), BaseAttrCounts), Over);
			}
		}
		TMap<FString, int32> CurAttrCounts;
		TMap<FString, FCGAS_InitialAttributeOverride> CurAttrMap;
		if (CurFull)
		{
			for (const FCGAS_InitialAttributeOverride& Over : CurFull->InitialAttributeOverrides)
			{
				if (Over.Attribute.IsValid()) CurAttrMap.Add(MakeUniqueKey(Over.Attribute.GetName(), CurAttrCounts), Over);
			}
		}

		auto FormatAttrOverride = [](const FCGAS_InitialAttributeOverride& Over) -> FText
		{
			const float BaseVal = Over.InitialValue.GetValueAtLevel(1.0f);
			if (Over.bRandomizeInRange)
			{
				return FText::FromString(FString::Printf(TEXT("[%.2f ~ %.2f]"), BaseVal, Over.MaxRandomValue.GetValueAtLevel(1.0f)));
			}
			return FText::AsNumber(BaseVal);
		};

		for (const auto& Pair : BaseAttrMap)
		{
			if (!CurAttrMap.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(AttrOverrideCat, FText::FromString(Pair.Key), ECGAS_DiffType::Removed, FormatAttrOverride(Pair.Value), INVTEXT("未覆盖")));
			}
			else
			{
				const FCGAS_InitialAttributeOverride& BaseOver = Pair.Value;
				const FCGAS_InitialAttributeOverride& CurOver = CurAttrMap[Pair.Key];
				const bool bSameInit = FMath::IsNearlyEqual(BaseOver.InitialValue.GetValueAtLevel(1.0f), CurOver.InitialValue.GetValueAtLevel(1.0f));
				const bool bSameRand = (BaseOver.bRandomizeInRange == CurOver.bRandomizeInRange)
					&& (!BaseOver.bRandomizeInRange || FMath::IsNearlyEqual(BaseOver.MaxRandomValue.GetValueAtLevel(1.0f), CurOver.MaxRandomValue.GetValueAtLevel(1.0f)));
				if (!bSameInit || !bSameRand)
				{
					Diffs.Add(FCGAS_DiffEntry(AttrOverrideCat, FText::FromString(Pair.Key), ECGAS_DiffType::Modified, FormatAttrOverride(BaseOver), FormatAttrOverride(CurOver)));
				}
			}
		}
		for (const auto& Pair : CurAttrMap)
		{
			if (!BaseAttrMap.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(AttrOverrideCat, FText::FromString(Pair.Key), ECGAS_DiffType::Added, INVTEXT("默认值"), FormatAttrOverride(Pair.Value)));
			}
		}

		// 对比默认能力 DefaultAbilities (完整对象路径 + 重复键后缀)
		TMap<FString, int32> BaseAbCounts;
		TMap<FString, FCGAS_GrantedAbility> BaseAbilities;
		if (BaseFull)
		{
			for (const FCGAS_GrantedAbility& Ab : BaseFull->DefaultAbilities)
			{
				if (!Ab.AbilityClass.IsNull())
				{
					const FString Key = MakeUniqueKey(GetFullSoftPath(Ab.AbilityClass.ToSoftObjectPath()), BaseAbCounts);
					BaseAbilities.Add(Key, Ab);
				}
			}
		}
		TMap<FString, int32> CurAbCounts;
		TMap<FString, FCGAS_GrantedAbility> CurAbilities;
		if (CurFull)
		{
			for (const FCGAS_GrantedAbility& Ab : CurFull->DefaultAbilities)
			{
				if (!Ab.AbilityClass.IsNull())
				{
					const FString Key = MakeUniqueKey(GetFullSoftPath(Ab.AbilityClass.ToSoftObjectPath()), CurAbCounts);
					CurAbilities.Add(Key, Ab);
				}
			}
		}

		for (const auto& Pair : BaseAbilities)
		{
			if (!CurAbilities.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(AbilityCat, FText::FromString(Pair.Key), ECGAS_DiffType::Removed, INVTEXT("已配置"), INVTEXT("移除")));
			}
			else
			{
				const FCGAS_GrantedAbility& BaseAb = Pair.Value;
				const FCGAS_GrantedAbility& CurAb = CurAbilities[Pair.Key];

				if (BaseAb.InputTag != CurAb.InputTag)
				{
					const FText BaseTagText = BaseAb.InputTag.IsValid() ? FText::FromName(BaseAb.InputTag.GetTagName()) : INVTEXT("未绑定");
					const FText CurTagText = CurAb.InputTag.IsValid() ? FText::FromName(CurAb.InputTag.GetTagName()) : INVTEXT("未绑定");
					Diffs.Add(FCGAS_DiffEntry(
						AbilityCat,
						FText::FromString(FString::Printf(TEXT("%s (按键映射)"), *Pair.Key)),
						ECGAS_DiffType::Modified,
						BaseTagText,
						CurTagText));
				}

				if (BaseAb.AbilityLevel != CurAb.AbilityLevel)
				{
					Diffs.Add(FCGAS_DiffEntry(
						AbilityCat,
						FText::FromString(FString::Printf(TEXT("%s (等级)"), *Pair.Key)),
						ECGAS_DiffType::Modified,
						FText::AsNumber(BaseAb.AbilityLevel),
						FText::AsNumber(CurAb.AbilityLevel)));
				}
			}
		}
		for (const auto& Pair : CurAbilities)
		{
			if (!BaseAbilities.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(AbilityCat, FText::FromString(Pair.Key), ECGAS_DiffType::Added, INVTEXT("未配置"), INVTEXT("新增")));
			}
		}

		// 对比 FullGAS 随机能力池与数量区间
		const int32 BaseMinAb = BaseFull ? BaseFull->MinRandomAbilitiesToGrant : 0;
		const int32 CurMinAb = CurFull ? CurFull->MinRandomAbilitiesToGrant : 0;
		if (BaseMinAb != CurMinAb)
		{
			Diffs.Add(FCGAS_DiffEntry(RandomCat, INVTEXT("最少随机能力数 (MinRandomAbilitiesToGrant)"), ECGAS_DiffType::Modified, FText::AsNumber(BaseMinAb), FText::AsNumber(CurMinAb)));
		}
		const int32 BaseMaxAb = BaseFull ? BaseFull->MaxRandomAbilitiesToGrant : 1;
		const int32 CurMaxAb = CurFull ? CurFull->MaxRandomAbilitiesToGrant : 1;
		if (BaseMaxAb != CurMaxAb)
		{
			Diffs.Add(FCGAS_DiffEntry(RandomCat, INVTEXT("最多随机能力数 (MaxRandomAbilitiesToGrant)"), ECGAS_DiffType::Modified, FText::AsNumber(BaseMaxAb), FText::AsNumber(CurMaxAb)));
		}

		const FProperty* RandPoolProp = FindFProperty<FProperty>(UCGAS_FullProfile::StaticClass(), GET_MEMBER_NAME_CHECKED(UCGAS_FullProfile, RandomAbilityPool));
		if (RandPoolProp && BaseFull && CurFull && !RandPoolProp->Identical_InContainer(CurFull, BaseFull))
		{
			FString OldPoolStr;
			FString NewPoolStr;
			RandPoolProp->ExportTextItem_InContainer(OldPoolStr, BaseFull, nullptr, nullptr, PPF_None);
			RandPoolProp->ExportTextItem_InContainer(NewPoolStr, CurFull, nullptr, nullptr, PPF_None);
			Diffs.Add(FCGAS_DiffEntry(RandomCat, INVTEXT("随机候选能力池 (RandomAbilityPool)"), ECGAS_DiffType::Modified,
				FText::FromString(FString::Printf(TEXT("%d 项: %s"), BaseFull->RandomAbilityPool.Num(), *OldPoolStr)),
				FText::FromString(FString::Printf(TEXT("%d 项: %s"), CurFull->RandomAbilityPool.Num(), *NewPoolStr))));
		}
		else if (BaseFull && !CurFull && BaseFull->RandomAbilityPool.Num() > 0)
		{
			Diffs.Add(FCGAS_DiffEntry(RandomCat, INVTEXT("随机候选能力池 (RandomAbilityPool)"), ECGAS_DiffType::Removed,
				FText::FromString(FString::Printf(TEXT("%d 项"), BaseFull->RandomAbilityPool.Num())), INVTEXT("移除")));
		}
		else if (!BaseFull && CurFull && CurFull->RandomAbilityPool.Num() > 0)
		{
			Diffs.Add(FCGAS_DiffEntry(RandomCat, INVTEXT("随机候选能力池 (RandomAbilityPool)"), ECGAS_DiffType::Added,
				INVTEXT("未配置"), FText::FromString(FString::Printf(TEXT("%d 项"), CurFull->RandomAbilityPool.Num()))));
		}
	}

	static void CompareSimProfile(
		TArray<FCGAS_DiffEntry>& Diffs,
		const UCGAS_SimProfile* CurSim,
		const UCGAS_SimProfile* BaseSim)
	{
		if (!CurSim && !BaseSim) return;

		// 对比属性表覆盖 (完整对象路径)
		const FString BaseReg = BaseSim ? GetFullSoftPath(BaseSim->StatRegistryOverride.ToSoftObjectPath()) : FString();
		const FString CurReg = CurSim ? GetFullSoftPath(CurSim->StatRegistryOverride.ToSoftObjectPath()) : FString();
		if (BaseReg != CurReg)
		{
			const ECGAS_DiffType DiffType = BaseReg.IsEmpty() ? ECGAS_DiffType::Added : (CurReg.IsEmpty() ? ECGAS_DiffType::Removed : ECGAS_DiffType::Modified);
			Diffs.Add(FCGAS_DiffEntry(
				INVTEXT("Sim配置"),
				INVTEXT("属性表覆盖 (StatRegistryOverride)"),
				DiffType,
				BaseReg.IsEmpty() ? INVTEXT("默认全局表") : FText::FromString(BaseReg),
				CurReg.IsEmpty() ? INVTEXT("默认全局表") : FText::FromString(CurReg)));
		}

		// 对比 bAutoSimulate
		if (CurSim && BaseSim && CurSim->bAutoSimulate != BaseSim->bAutoSimulate)
		{
			Diffs.Add(FCGAS_DiffEntry(
				INVTEXT("Sim配置"),
				INVTEXT("自动模拟衰减 (bAutoSimulate)"),
				ECGAS_DiffType::Modified,
				BaseSim->bAutoSimulate ? INVTEXT("启用") : INVTEXT("禁用"),
				CurSim->bAutoSimulate ? INVTEXT("启用") : INVTEXT("禁用")));
		}

		// 对比 InitialStatOverrides
		TMap<FString, uint8> BaseStatMap;
		if (BaseSim)
		{
			for (const auto& Pair : BaseSim->InitialStatOverrides) BaseStatMap.Add(Pair.Key.ToString(), Pair.Value);
		}
		TMap<FString, uint8> CurStatMap;
		if (CurSim)
		{
			for (const auto& Pair : CurSim->InitialStatOverrides) CurStatMap.Add(Pair.Key.ToString(), Pair.Value);
		}

		for (const auto& Pair : BaseStatMap)
		{
			if (!CurStatMap.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim属性初始值"), FText::FromString(Pair.Key), ECGAS_DiffType::Removed, FText::AsNumber(Pair.Value), INVTEXT("默认值")));
			}
			else if (CurStatMap[Pair.Key] != Pair.Value)
			{
				Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim属性初始值"), FText::FromString(Pair.Key), ECGAS_DiffType::Modified, FText::AsNumber(Pair.Value), FText::AsNumber(CurStatMap[Pair.Key])));
			}
		}
		for (const auto& Pair : CurStatMap)
		{
			if (!BaseStatMap.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim属性初始值"), FText::FromString(Pair.Key), ECGAS_DiffType::Added, INVTEXT("默认值"), FText::AsNumber(Pair.Value)));
			}
		}

		// 对比 RandomStatRanges
		TMap<FString, FCGAS_SimStatRange> BaseRandStats;
		if (BaseSim)
		{
			for (const auto& Pair : BaseSim->RandomStatRanges) BaseRandStats.Add(Pair.Key.ToString(), Pair.Value);
		}
		TMap<FString, FCGAS_SimStatRange> CurRandStats;
		if (CurSim)
		{
			for (const auto& Pair : CurSim->RandomStatRanges) CurRandStats.Add(Pair.Key.ToString(), Pair.Value);
		}
		auto FormatRange = [](const FCGAS_SimStatRange& R) -> FText
		{
			return FText::FromString(FString::Printf(TEXT("[%u ~ %u]"), R.MinValue, R.MaxValue));
		};
		for (const auto& Pair : BaseRandStats)
		{
			if (!CurRandStats.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim随机属性区间"), FText::FromString(Pair.Key), ECGAS_DiffType::Removed, FormatRange(Pair.Value), INVTEXT("移除")));
			}
			else if (CurRandStats[Pair.Key].MinValue != Pair.Value.MinValue || CurRandStats[Pair.Key].MaxValue != Pair.Value.MaxValue)
			{
				Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim随机属性区间"), FText::FromString(Pair.Key), ECGAS_DiffType::Modified, FormatRange(Pair.Value), FormatRange(CurRandStats[Pair.Key])));
			}
		}
		for (const auto& Pair : CurRandStats)
		{
			if (!BaseRandStats.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim随机属性区间"), FText::FromString(Pair.Key), ECGAS_DiffType::Added, INVTEXT("未配置"), FormatRange(Pair.Value)));
			}
		}

		// 对比 InitialTags
		TSet<FName> BaseTags;
		if (BaseSim)
		{
			for (const FGameplayTag& Tag : BaseSim->InitialTags) BaseTags.Add(Tag.GetTagName());
		}
		TSet<FName> CurTags;
		if (CurSim)
		{
			for (const FGameplayTag& Tag : CurSim->InitialTags) CurTags.Add(Tag.GetTagName());
		}

		for (const FName& Removed : BaseTags.Difference(CurTags))
		{
			Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim初始标签"), FText::FromName(Removed), ECGAS_DiffType::Removed, INVTEXT("已激活"), INVTEXT("移除")));
		}
		for (const FName& Added : CurTags.Difference(BaseTags))
		{
			Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim初始标签"), FText::FromName(Added), ECGAS_DiffType::Added, INVTEXT("未包含"), INVTEXT("新增")));
		}

		// 对比 RandomSimTagPool / Min/MaxRandomTagsToGrant
		const int32 BaseMinTags = BaseSim ? BaseSim->MinRandomTagsToGrant : 0;
		const int32 CurMinTags = CurSim ? CurSim->MinRandomTagsToGrant : 0;
		if (BaseMinTags != CurMinTags)
		{
			Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim随机标签池"), INVTEXT("最少随机标签数 (MinRandomTagsToGrant)"), ECGAS_DiffType::Modified, FText::AsNumber(BaseMinTags), FText::AsNumber(CurMinTags)));
		}
		const int32 BaseMaxTags = BaseSim ? BaseSim->MaxRandomTagsToGrant : 1;
		const int32 CurMaxTags = CurSim ? CurSim->MaxRandomTagsToGrant : 1;
		if (BaseMaxTags != CurMaxTags)
		{
			Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim随机标签池"), INVTEXT("最多随机标签数 (MaxRandomTagsToGrant)"), ECGAS_DiffType::Modified, FText::AsNumber(BaseMaxTags), FText::AsNumber(CurMaxTags)));
		}
		const FProperty* RandTagPoolProp = FindFProperty<FProperty>(UCGAS_SimProfile::StaticClass(), GET_MEMBER_NAME_CHECKED(UCGAS_SimProfile, RandomSimTagPool));
		if (RandTagPoolProp && BaseSim && CurSim && !RandTagPoolProp->Identical_InContainer(CurSim, BaseSim))
		{
			FString OldStr;
			FString NewStr;
			RandTagPoolProp->ExportTextItem_InContainer(OldStr, BaseSim, nullptr, nullptr, PPF_None);
			RandTagPoolProp->ExportTextItem_InContainer(NewStr, CurSim, nullptr, nullptr, PPF_None);
			Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim随机标签池"), INVTEXT("随机候选标签池 (RandomSimTagPool)"), ECGAS_DiffType::Modified, FText::FromString(OldStr), FText::FromString(NewStr)));
		}

		// 对比 ThresholdRuleSets (完整对象路径 + 重复键后缀)
		TMap<FString, int32> BaseRuleCounts;
		TSet<FString> BaseRuleSets;
		if (BaseSim)
		{
			for (const auto& Soft : BaseSim->ThresholdRuleSets)
			{
				if (!Soft.IsNull()) BaseRuleSets.Add(MakeUniqueKey(GetFullSoftPath(Soft.ToSoftObjectPath()), BaseRuleCounts));
			}
		}
		TMap<FString, int32> CurRuleCounts;
		TSet<FString> CurRuleSets;
		if (CurSim)
		{
			for (const auto& Soft : CurSim->ThresholdRuleSets)
			{
				if (!Soft.IsNull()) CurRuleSets.Add(MakeUniqueKey(GetFullSoftPath(Soft.ToSoftObjectPath()), CurRuleCounts));
			}
		}

		for (const FString& Removed : BaseRuleSets.Difference(CurRuleSets))
		{
			Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim阈值规则集"), FText::FromString(Removed), ECGAS_DiffType::Removed, INVTEXT("引用中"), INVTEXT("已解绑")));
		}
		for (const FString& Added : CurRuleSets.Difference(BaseRuleSets))
		{
			Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim阈值规则集"), FText::FromString(Added), ECGAS_DiffType::Added, INVTEXT("未绑定"), INVTEXT("绑定引用")));
		}

		// 对比动态晋升 (Dynamic Promotion)
		const bool bCurPromo = CurSim && CurSim->bSupportsPromotionToFullGAS;
		const bool bBasePromo = BaseSim && BaseSim->bSupportsPromotionToFullGAS;
		if (bCurPromo != bBasePromo)
		{
			Diffs.Add(FCGAS_DiffEntry(
				INVTEXT("Sim配置"),
				INVTEXT("启用动态晋升 (bSupportsPromotionToFullGAS)"),
				ECGAS_DiffType::Modified,
				bBasePromo ? INVTEXT("启用") : INVTEXT("未启用"),
				bCurPromo ? INVTEXT("启用") : INVTEXT("未启用")));
		}

		const UCGAS_FullProfile* CurPromoFull = CurSim ? CurSim->PromotionFullProfile.Get() : nullptr;
		const UCGAS_FullProfile* BasePromoFull = BaseSim ? BaseSim->PromotionFullProfile.Get() : nullptr;

		if (bCurPromo && bBasePromo)
		{
			if (!CurPromoFull && BasePromoFull)
			{
				Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim配置"), INVTEXT("晋升配置实例 (PromotionFullProfile)"), ECGAS_DiffType::Removed, INVTEXT("已创建"), INVTEXT("未配置")));
			}
			else if (CurPromoFull && !BasePromoFull)
			{
				Diffs.Add(FCGAS_DiffEntry(INVTEXT("Sim配置"), INVTEXT("晋升配置实例 (PromotionFullProfile)"), ECGAS_DiffType::Added, INVTEXT("未配置"), INVTEXT("已创建")));
			}
		}

		if (bCurPromo || bBasePromo || CurPromoFull || BasePromoFull)
		{
			CompareFullProfile(Diffs, CurPromoFull, BasePromoFull, TEXT("[晋升战斗] "));
		}
	}
}

TArray<FCGAS_DiffEntry> FCGAS_ClassInfoDiffChecker::Compare(
	const UCGAS_CharacterClassInfo* Current,
	const UCGAS_CharacterClassInfo* Baseline)
{
	TArray<FCGAS_DiffEntry> Diffs;
	if (!Current || !Baseline) return Diffs;

	// 1. 比较运行时模式与角色构建模式
	const ECGAS_CharacterRuntimeMode CurMode = Current->GetRuntimeMode();
	const ECGAS_CharacterRuntimeMode BaseMode = Baseline->GetRuntimeMode();
	if (CurMode != BaseMode)
	{
		Diffs.Add(FCGAS_DiffEntry(
			INVTEXT("基础架构"),
			INVTEXT("运行模式 (RuntimeMode)"),
			ECGAS_DiffType::Modified,
			UEnum::GetDisplayValueAsText(BaseMode),
			UEnum::GetDisplayValueAsText(CurMode)));
	}

	if (Current->ArchetypeMode != Baseline->ArchetypeMode)
	{
		Diffs.Add(FCGAS_DiffEntry(
			INVTEXT("基础架构"),
			INVTEXT("构建模式 (ArchetypeMode)"),
			ECGAS_DiffType::Modified,
			UEnum::GetDisplayValueAsText(Baseline->ArchetypeMode),
			UEnum::GetDisplayValueAsText(Current->ArchetypeMode)));
	}

	// 1.2 比较完整 Pawn 实体与外观配置 (显式核心字段 + 反射补全全部其余 Schema V4 字段)
	{
		const FCGAS_PawnConfig& CurPawn = Current->PawnConfig;
		const FCGAS_PawnConfig& BasePawn = Baseline->PawnConfig;
		const FText PawnCat = INVTEXT("Pawn 实体与外观");

		const FString BaseMesh = GetFullSoftPath(BasePawn.SkeletalMesh.ToSoftObjectPath());
		const FString CurMesh = GetFullSoftPath(CurPawn.SkeletalMesh.ToSoftObjectPath());
		if (BaseMesh != CurMesh)
		{
			Diffs.Add(FCGAS_DiffEntry(PawnCat, INVTEXT("骨骼网格体 (SkeletalMesh)"), ECGAS_DiffType::Modified, FormatSoftPathText(BaseMesh), FormatSoftPathText(CurMesh)));
		}

		const FString BaseAnim = GetFullSoftPath(BasePawn.AnimClass.ToSoftObjectPath());
		const FString CurAnim = GetFullSoftPath(CurPawn.AnimClass.ToSoftObjectPath());
		if (BaseAnim != CurAnim)
		{
			Diffs.Add(FCGAS_DiffEntry(PawnCat, INVTEXT("动画蓝图类 (AnimClass)"), ECGAS_DiffType::Modified, FormatSoftPathText(BaseAnim), FormatSoftPathText(CurAnim)));
		}

		if (!FMath::IsNearlyEqual(BasePawn.CollisionRadius, CurPawn.CollisionRadius))
		{
			Diffs.Add(FCGAS_DiffEntry(PawnCat, INVTEXT("碰撞球半径 (CollisionRadius)"), ECGAS_DiffType::Modified, FText::AsNumber(BasePawn.CollisionRadius), FText::AsNumber(CurPawn.CollisionRadius)));
		}

		if (!FMath::IsNearlyEqual(BasePawn.MaxMoveSpeed, CurPawn.MaxMoveSpeed))
		{
			Diffs.Add(FCGAS_DiffEntry(PawnCat, INVTEXT("最大移动速度 (MaxMoveSpeed)"), ECGAS_DiffType::Modified, FText::AsNumber(BasePawn.MaxMoveSpeed), FText::AsNumber(CurPawn.MaxMoveSpeed)));
		}

		static const TSet<FName> HandledPawnProps = {
			GET_MEMBER_NAME_CHECKED(FCGAS_PawnConfig, SkeletalMesh),
			GET_MEMBER_NAME_CHECKED(FCGAS_PawnConfig, AnimClass),
			GET_MEMBER_NAME_CHECKED(FCGAS_PawnConfig, CollisionRadius),
			GET_MEMBER_NAME_CHECKED(FCGAS_PawnConfig, MaxMoveSpeed)
		};
		CompareStructProperties(Diffs, PawnCat, FCGAS_PawnConfig::StaticStruct(), &CurPawn, &BasePawn, HandledPawnProps);
	}

	// 1.3 比较完整 RPG 角色设定与档案 (PersonaConfig)
	{
		const FCGAS_CharacterPersonaConfig& CurPersona = Current->PersonaConfig;
		const FCGAS_CharacterPersonaConfig& BasePersona = Baseline->PersonaConfig;
		const FText PersonaCat = INVTEXT("角色设定与档案 (Persona)");

		const FText BaseFullName = BasePersona.ResolveConcreteFullName();
		const FText CurFullName = CurPersona.ResolveConcreteFullName();
		if (!BaseFullName.EqualTo(CurFullName))
		{
			Diffs.Add(FCGAS_DiffEntry(PersonaCat, INVTEXT("角色姓名 (FullName)"), ECGAS_DiffType::Modified, BaseFullName, CurFullName));
		}

		if (BasePersona.Gender != CurPersona.Gender)
		{
			Diffs.Add(FCGAS_DiffEntry(PersonaCat, INVTEXT("性别 (Gender)"), ECGAS_DiffType::Modified, UEnum::GetDisplayValueAsText(BasePersona.Gender), UEnum::GetDisplayValueAsText(CurPersona.Gender)));
		}

		if (BasePersona.Age != CurPersona.Age)
		{
			Diffs.Add(FCGAS_DiffEntry(PersonaCat, INVTEXT("年龄 (Age)"), ECGAS_DiffType::Modified, FText::AsNumber(BasePersona.Age), FText::AsNumber(CurPersona.Age)));
		}

		if (!FMath::IsNearlyEqual(BasePersona.HeightCm, CurPersona.HeightCm))
		{
			Diffs.Add(FCGAS_DiffEntry(PersonaCat, INVTEXT("身高 cm (HeightCm)"), ECGAS_DiffType::Modified, FText::AsNumber(BasePersona.HeightCm), FText::AsNumber(CurPersona.HeightCm)));
		}

		if (!FMath::IsNearlyEqual(BasePersona.WeightKg, CurPersona.WeightKg))
		{
			Diffs.Add(FCGAS_DiffEntry(PersonaCat, INVTEXT("体重 kg (WeightKg)"), ECGAS_DiffType::Modified, FText::AsNumber(BasePersona.WeightKg), FText::AsNumber(CurPersona.WeightKg)));
		}

		if (!BasePersona.Occupation.EqualTo(CurPersona.Occupation))
		{
			Diffs.Add(FCGAS_DiffEntry(PersonaCat, INVTEXT("职业 (Occupation)"), ECGAS_DiffType::Modified, BasePersona.Occupation, CurPersona.Occupation));
		}

		static const TSet<FName> HandledPersonaProps = {
			GET_MEMBER_NAME_CHECKED(FCGAS_CharacterPersonaConfig, Gender),
			GET_MEMBER_NAME_CHECKED(FCGAS_CharacterPersonaConfig, Age),
			GET_MEMBER_NAME_CHECKED(FCGAS_CharacterPersonaConfig, HeightCm),
			GET_MEMBER_NAME_CHECKED(FCGAS_CharacterPersonaConfig, WeightKg),
			GET_MEMBER_NAME_CHECKED(FCGAS_CharacterPersonaConfig, Occupation)
		};
		CompareStructProperties(Diffs, PersonaCat, FCGAS_CharacterPersonaConfig::StaticStruct(), &CurPersona, &BasePersona, HandledPersonaProps);
	}

	// 1.4 比较完整随机生成规则 (RandomGeneration - Schema V4 全字段)
	{
		static const TSet<FName> EmptyHandledProps;
		CompareStructProperties(
			Diffs,
			INVTEXT("随机角色模板 (RandomGeneration)"),
			FCGAS_RandomGenerationConfig::StaticStruct(),
			&Current->RandomGeneration,
			&Baseline->RandomGeneration,
			EmptyHandledProps);
	}

	// 1.5 比较核心身份与描述 (含 AvatarIcon 完整路径)
	if (Current->CharacterTag != Baseline->CharacterTag)
	{
		Diffs.Add(FCGAS_DiffEntry(
			INVTEXT("角色身份"),
			INVTEXT("角色标签 (CharacterTag)"),
			ECGAS_DiffType::Modified,
			FText::FromName(Baseline->CharacterTag.GetTagName()),
			FText::FromName(Current->CharacterTag.GetTagName())));
	}
	if (!Current->CharacterDisplayName.EqualTo(Baseline->CharacterDisplayName))
	{
		Diffs.Add(FCGAS_DiffEntry(
			INVTEXT("角色身份"),
			INVTEXT("显示名称 (DisplayName)"),
			ECGAS_DiffType::Modified,
			Baseline->CharacterDisplayName,
			Current->CharacterDisplayName));
	}
	if (!Current->CharacterTitle.EqualTo(Baseline->CharacterTitle))
	{
		Diffs.Add(FCGAS_DiffEntry(
			INVTEXT("角色身份"),
			INVTEXT("角色称号 (Title)"),
			ECGAS_DiffType::Modified,
			Baseline->CharacterTitle,
			Current->CharacterTitle));
	}
	const FString BaseAvatarPath = GetFullSoftPath(Baseline->AvatarIcon.ToSoftObjectPath());
	const FString CurAvatarPath = GetFullSoftPath(Current->AvatarIcon.ToSoftObjectPath());
	if (BaseAvatarPath != CurAvatarPath)
	{
		const ECGAS_DiffType DiffType = BaseAvatarPath.IsEmpty() ? ECGAS_DiffType::Added : (CurAvatarPath.IsEmpty() ? ECGAS_DiffType::Removed : ECGAS_DiffType::Modified);
		Diffs.Add(FCGAS_DiffEntry(
			INVTEXT("角色身份"),
			INVTEXT("角色头像 (AvatarIcon)"),
			DiffType,
			FormatSoftPathText(BaseAvatarPath),
			FormatSoftPathText(CurAvatarPath)));
	}
	if (Current->FactionTag != Baseline->FactionTag)
	{
		Diffs.Add(FCGAS_DiffEntry(
			INVTEXT("角色身份"),
			INVTEXT("阵营标签 (FactionTag)"),
			ECGAS_DiffType::Modified,
			FText::FromName(Baseline->FactionTag.GetTagName()),
			FText::FromName(Current->FactionTag.GetTagName())));
	}

	// 1.7 比较内联角色片段 (CharacterFragments)
	{
		const FText FragCat = INVTEXT("内联角色片段 (CharacterFragments)");
		auto FormatFragment = [](const TInstancedStruct<FCGAS_CharacterFragment>& Frag) -> FString
		{
			if (!Frag.IsValid() || !Frag.GetScriptStruct()) return TEXT("<Invalid>");
			FString Exported;
			Frag.GetScriptStruct()->ExportText(Exported, Frag.GetMemory(), nullptr, nullptr, PPF_None, nullptr);
			return FString::Printf(TEXT("%s %s"), *Frag.GetScriptStruct()->GetName(), *Exported);
		};

		TMap<FString, int32> BaseFragCounts;
		TMap<FString, FString> BaseFragMap;
		for (const TInstancedStruct<FCGAS_CharacterFragment>& Frag : Baseline->CharacterFragments)
		{
			const FString TypeName = (Frag.IsValid() && Frag.GetScriptStruct()) ? Frag.GetScriptStruct()->GetPathName() : TEXT("InvalidFragment");
			BaseFragMap.Add(MakeUniqueKey(TypeName, BaseFragCounts), FormatFragment(Frag));
		}
		TMap<FString, int32> CurFragCounts;
		TMap<FString, FString> CurFragMap;
		for (const TInstancedStruct<FCGAS_CharacterFragment>& Frag : Current->CharacterFragments)
		{
			const FString TypeName = (Frag.IsValid() && Frag.GetScriptStruct()) ? Frag.GetScriptStruct()->GetPathName() : TEXT("InvalidFragment");
			CurFragMap.Add(MakeUniqueKey(TypeName, CurFragCounts), FormatFragment(Frag));
		}

		for (const auto& Pair : BaseFragMap)
		{
			if (!CurFragMap.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(FragCat, FText::FromString(Pair.Key), ECGAS_DiffType::Removed, FText::FromString(Pair.Value), INVTEXT("已移除")));
			}
			else if (CurFragMap[Pair.Key] != Pair.Value)
			{
				Diffs.Add(FCGAS_DiffEntry(FragCat, FText::FromString(Pair.Key), ECGAS_DiffType::Modified, FText::FromString(Pair.Value), FText::FromString(CurFragMap[Pair.Key])));
			}
		}
		for (const auto& Pair : CurFragMap)
		{
			if (!BaseFragMap.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(FragCat, FText::FromString(Pair.Key), ECGAS_DiffType::Added, INVTEXT("未配置"), FText::FromString(Pair.Value)));
			}
		}
	}

	// 1.8 比较关联数据资产 (AssociatedDataAssets - 完整路径 + Scope + BundleGroup + 重复键保护)
	{
		struct FAssocSnapshot
		{
			FString AssetPath;
			ECGAS_AssociatedAssetScope Scope = ECGAS_AssociatedAssetScope::Always;
			FName BundleGroup;
		};
		auto FormatAssoc = [](const FAssocSnapshot& S) -> FString
		{
			const FString PathStr = S.AssetPath.IsEmpty() ? TEXT("未关联") : S.AssetPath;
			return FString::Printf(TEXT("%s [Scope=%s, Bundle=%s]"),
				*PathStr,
				*UEnum::GetDisplayValueAsText(S.Scope).ToString(),
				*S.BundleGroup.ToString());
		};

		TMap<FString, int32> BaseAssocCounts;
		TMap<FString, FAssocSnapshot> BaseAssocMap;
		for (const FCGAS_AssociatedDataAssetEntry& Entry : Baseline->AssociatedDataAssets)
		{
			if (Entry.AssetClass)
			{
				const FString Key = MakeUniqueKey(Entry.AssetClass->GetPathName(), BaseAssocCounts);
				BaseAssocMap.Add(Key, { GetFullSoftPath(Entry.AssociatedAsset.ToSoftObjectPath()), Entry.Scope, Entry.BundleGroup });
			}
		}
		TMap<FString, int32> CurAssocCounts;
		TMap<FString, FAssocSnapshot> CurAssocMap;
		for (const FCGAS_AssociatedDataAssetEntry& Entry : Current->AssociatedDataAssets)
		{
			if (Entry.AssetClass)
			{
				const FString Key = MakeUniqueKey(Entry.AssetClass->GetPathName(), CurAssocCounts);
				CurAssocMap.Add(Key, { GetFullSoftPath(Entry.AssociatedAsset.ToSoftObjectPath()), Entry.Scope, Entry.BundleGroup });
			}
		}

		for (const auto& Pair : BaseAssocMap)
		{
			if (!CurAssocMap.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(INVTEXT("关联数据资产"), FText::FromString(Pair.Key), ECGAS_DiffType::Removed, FText::FromString(FormatAssoc(Pair.Value)), INVTEXT("已移除")));
			}
			else
			{
				const FAssocSnapshot& CurVal = CurAssocMap[Pair.Key];
				if (CurVal.AssetPath != Pair.Value.AssetPath || CurVal.Scope != Pair.Value.Scope || CurVal.BundleGroup != Pair.Value.BundleGroup)
				{
					Diffs.Add(FCGAS_DiffEntry(INVTEXT("关联数据资产"), FText::FromString(Pair.Key), ECGAS_DiffType::Modified, FText::FromString(FormatAssoc(Pair.Value)), FText::FromString(FormatAssoc(CurVal))));
				}
			}
		}
		for (const auto& Pair : CurAssocMap)
		{
			if (!BaseAssocMap.Contains(Pair.Key))
			{
				Diffs.Add(FCGAS_DiffEntry(INVTEXT("关联数据资产"), FText::FromString(Pair.Key), ECGAS_DiffType::Added, INVTEXT("未关联"), FText::FromString(FormatAssoc(Pair.Value))));
			}
		}
	}

	// 2. 完整比较 FullProfile 与 SimProfile（含切换运行模式时展示旧模式移除与新模式新增条目）
	const UCGAS_FullProfile* CurFull = Current->GetFullProfile();
	const UCGAS_FullProfile* BaseFull = Baseline->GetFullProfile();
	if (CurFull || BaseFull)
	{
		CompareFullProfile(Diffs, CurFull, BaseFull);
	}

	const UCGAS_SimProfile* CurSim = Current->GetSimProfile();
	const UCGAS_SimProfile* BaseSim = Baseline->GetSimProfile();
	if (CurSim || BaseSim)
	{
		CompareSimProfile(Diffs, CurSim, BaseSim);
	}

	return Diffs;
}
