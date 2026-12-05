// Copyright Epic Games, Inc. All Rights Reserved.

#include "Data/HBF_PlantAssetDefinition.h"

#include "Types/HB_Tags.h"
#include "Actors/HBF_PlantActor.h"
#include "Ports/IHB_ItemDefinition.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Types/HB_SnapTypes.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "HBF_PlantAssetDefinition"

namespace
{
	FGameplayTag ExtractItemTagFromObject(const UObject* Object)
	{
		if (!Object) return FGameplayTag::EmptyTag;
		if (const IHB_ItemDefinitionInterface* ItemInterface = Cast<IHB_ItemDefinitionInterface>(Object))
		{
			const FGameplayTag Tag = ItemInterface->GetItemDefinitionTag();
			if (Tag.IsValid()) return Tag;
		}
		if (const FProperty* Prop = Object->GetClass()->FindPropertyByName(TEXT("ItemTag")))
		{
			if (const FStructProperty* StructProp = CastField<FStructProperty>(Prop))
			{
				if (StructProp->Struct == FGameplayTag::StaticStruct())
				{
					return *StructProp->ContainerPtrToValuePtr<FGameplayTag>(Object);
				}
			}
		}
		return FGameplayTag::EmptyTag;
	}
}

namespace HBF_PlantDefUtils
{
	/** 季节枚举 → 中文名，用于配置摘要与校验消息。 */
	FText SeasonToText(EHBF_Season Season)
	{
		switch (Season)
		{
		case EHBF_Season::Spring: return LOCTEXT("SeasonSpring", "春");
		case EHBF_Season::Summer: return LOCTEXT("SeasonSummer", "夏");
		case EHBF_Season::Autumn: return LOCTEXT("SeasonAutumn", "秋");
		case EHBF_Season::Winter: return LOCTEXT("SeasonWinter", "冬");
		default: return FText::GetEmpty();
		}
	}

	/** 把季节 bitmask 转成「春、夏」这样的可读串；0 视为全季节。 */
	FText SeasonMaskToText(int32 SeasonMask)
	{
		if (SeasonMask == 0)
		{
			return LOCTEXT("SeasonAll", "全年");
		}

		TArray<FText> Parts;
		for (uint8 Index = 0; Index <= static_cast<uint8>(EHBF_Season::Winter); ++Index)
		{
			if ((SeasonMask & (1 << Index)) != 0)
			{
				Parts.Add(SeasonToText(static_cast<EHBF_Season>(Index)));
			}
		}
		if (Parts.Num() == 0)
		{
			return LOCTEXT("SeasonNone", "（无）");
		}
		return FText::Join(LOCTEXT("SeasonSeparator", "、"), Parts);
	}

	FText CropCategoryToText(EHBF_CropCategory Category)
	{
		switch (Category)
		{
		case EHBF_CropCategory::Basic:      return LOCTEXT("CropBasic", "基础作物");
		case EHBF_CropCategory::Regrowable: return LOCTEXT("CropRegrowable", "再生作物");
		case EHBF_CropCategory::FruitTree:  return LOCTEXT("CropFruitTree", "果树");
		case EHBF_CropCategory::Wild:       return LOCTEXT("CropWild", "野生作物");
		case EHBF_CropCategory::Spreading:  return LOCTEXT("CropSpreading", "蔓延作物");
		default:                            return LOCTEXT("CropUnknown", "未知");
		}
	}

	bool CategoryUsesRegrow(EHBF_CropCategory Category)
	{
		return Category == EHBF_CropCategory::Regrowable || Category == EHBF_CropCategory::Wild;
	}
}

UHBF_PlantAssetDefinition::UHBF_PlantAssetDefinition(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 默认放置规则：要求附近有 CategoryTag=HomelandBuilder.Surface.Soil 的 Snap Provider
	// 在向下方向 100cm 范围内（典型 Plant on Soil 用例）。设计师可在 BP 上覆盖这条 rule
	// 或追加 Wall/Table 等其他 RequireSnap 规则实现「同时挂在多种基座」语义。
	UHB_Rule_RequireSnap* RequireSoilSnap = CreateDefaultSubobject<UHB_Rule_RequireSnap>(
		UHB_Rule_RequireSnap::StaticClass()->GetFName());
	RequireSoilSnap->RequiredSocketCategoryTag = HB_Tags::Surface::Soil;
	RequireSoilSnap->AttachDirection = EHB_AttachDirection::Down;
	RequireSoilSnap->SearchDistance = 100.f;
	PlacementRules.Add(RequireSoilSnap);

	// 注意：这里**不要**顺手把 RenderMode 默认改成 Actor。UE 的资产是按 CDO 差量序列化的——
	// 旧资产若当初取的就是默认值 ISM，那个字段根本没写进磁盘，改默认值会让所有旧作物资产
	// 在下次加载时静默变成 Actor 模式（ActorClass 多半是空的，直接不显示了）。
	// 想引导新作物选 Actor，走 IsDataValid 的提示，不要动默认值。
}

const FBuildVariantDefinition* UHBF_PlantAssetDefinition::FindMatchingVariant(int32 InVariantBits) const
{
	if (const FBuildVariantDefinition* Exact = Super::FindMatchingVariant(InVariantBits))
	{
		return Exact;
	}

	if (HBF_CropVariantFlags::IsDead(InVariantBits) && DeadVariantBits >= 0)
	{
		for (const FBuildVariantDefinition& Variant : Variants)
		{
			if (Variant.VariantBits == DeadVariantBits)
			{
				return &Variant;
			}
		}
	}

	const int32 StageBits = HBF_CropVariantFlags::GetStage(InVariantBits);
	for (const FBuildVariantDefinition& Variant : Variants)
	{
		if (Variant.VariantBits == StageBits)
		{
			return &Variant;
		}
	}

	// 回退到首个变体（阶段 0 初始外观）
	return Variants.Num() > 0 ? &Variants[0] : nullptr;
}

int32 UHBF_PlantAssetDefinition::GetDaysToMature() const
{
	const int32 SafeStages = FMath::Max(1, NumGrowthStages);
	return FMath::Max(1, GrowthDaysPerStage) * (SafeStages - 1);
}

bool UHBF_PlantAssetDefinition::CanGrowInSeason(EHBF_Season Season) const
{
	if (GrowSeasons == 0)
	{
		return true; // 0 = 不限季节
	}
	return (GrowSeasons & (1 << static_cast<uint8>(Season))) != 0;
}

bool UHBF_PlantAssetDefinition::CanProduceFruitInSeason(EHBF_Season Season) const
{
	if (FruitSeasons == 0)
	{
		return true; // 0 = 全季产果
	}
	return (FruitSeasons & (1 << static_cast<uint8>(Season))) != 0;
}

int32 UHBF_PlantAssetDefinition::GetRegrowDaysToMature() const
{
	if (RegrowDays > 0)
	{
		return RegrowDays;
	}
	const int32 StagesRemaining = FMath::Max(0, NumGrowthStages - 1 - RegrowStage);
	// 至少 1 天：RegrowStage 直接等于成熟阶段时公式会算出 0，会导致同一天可以无限次收获。
	return FMath::Max(1, StagesRemaining * FMath::Max(1, GrowthDaysPerStage));
}

#if WITH_EDITOR

void UHBF_PlantAssetDefinition::PostLoad()
{
	Super::PostLoad();
	RefreshConfigSummary();
}

void UHBF_PlantAssetDefinition::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	SynchronizeItemDefinitionTags();
	RefreshConfigSummary();
}

void UHBF_PlantAssetDefinition::GenerateGrowthStageVariants()
{
	const int32 StageCount = FMath::Max(1, NumGrowthStages);

	Modify();

	int32 AddedCount = 0;
	auto EnsureVariant = [this, &AddedCount](int32 Bits, const FString& IdSuffix, const FText& DisplayText)
	{
		const bool bExists = Variants.ContainsByPredicate(
			[Bits](const FBuildVariantDefinition& Variant) { return Variant.VariantBits == Bits; });
		if (bExists)
		{
			return; // 已有条目：保留策划配好的 Mesh / 材质 / 名称，不覆盖
		}

		FBuildVariantDefinition NewVariant;
		NewVariant.VariantId = FName(*IdSuffix);
		NewVariant.DisplayName = DisplayText;
		NewVariant.VariantBits = Bits;
		Variants.Add(MoveTemp(NewVariant));
		++AddedCount;
	};

	for (int32 Stage = 0; Stage < StageCount; ++Stage)
	{
		const FText StageText = (Stage == 0)
			? LOCTEXT("VariantStageSeed", "阶段 0（种子）")
			: (Stage == StageCount - 1
				? FText::Format(LOCTEXT("VariantStageMature", "阶段 {0}（成熟）"), Stage)
				: FText::Format(LOCTEXT("VariantStage", "阶段 {0}"), Stage));
		EnsureVariant(Stage, FString::Printf(TEXT("Stage_%d"), Stage), StageText);
	}

	if (DeadVariantBits >= 0)
	{
		EnsureVariant(DeadVariantBits, TEXT("Withered"), LOCTEXT("VariantWithered", "枯萎"));
	}

	// 按 VariantBits 排序，面板里读起来和生长顺序一致。
	Variants.Sort([](const FBuildVariantDefinition& A, const FBuildVariantDefinition& B)
	{
		return A.VariantBits < B.VariantBits;
	});

	MarkPackageDirty();
	RefreshConfigSummary();

	UE_LOG(LogTemp, Log,
		TEXT("[HBF] %s: GenerateGrowthStageVariants added %d variant(s); total %d."),
		*GetName(), AddedCount, Variants.Num());
}

void UHBF_PlantAssetDefinition::ApplyCropCategoryPreset()
{
	Modify();

	switch (CropCategory)
	{
	case EHBF_CropCategory::Basic:
		bRequiresWater = true;
		bCanBeFertilized = true;
		OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Die;
		MaxHarvestCount = 0;
		break;

	case EHBF_CropCategory::Regrowable:
		bRequiresWater = true;
		bCanBeFertilized = true;
		OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Die;
		// 退回到成熟前一个阶段：摘完再长一个阶段就能再摘，是最常见的手感。
		RegrowStage = FMath::Max(0, NumGrowthStages - 2);
		RegrowDays = 0; // 自动推导
		break;

	case EHBF_CropCategory::FruitTree:
		// 树是多年生的：不靠玩家浇水，也不会因为换季就死。
		bRequiresWater = false;
		bCanBeFertilized = false;
		OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Unaffected;
		FruitProductionIntervalDays = FMath::Max(1, FruitProductionIntervalDays);
		break;

	case EHBF_CropCategory::Wild:
		// 野生作物无人照料，自己长自己活。
		bRequiresWater = false;
		bCanBeFertilized = false;
		OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::StopGrowing;
		RegrowStage = FMath::Max(0, NumGrowthStages - 2);
		RegrowDays = 0;
		break;

	case EHBF_CropCategory::Spreading:
		bRequiresWater = true;
		bCanBeFertilized = true;
		OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Die;
		SpreadIntervalDays = FMath::Max(1, SpreadIntervalDays);
		MaxSimultaneousFruits = FMath::Max(1, MaxSimultaneousFruits);
		// 梗自己不产出，产出在果实资产上配。
		HarvestYields.Reset();
		break;
	}

	MarkPackageDirty();
	RefreshConfigSummary();
}

void UHBF_PlantAssetDefinition::UseGenericPlantActor()
{
	const TSoftClassPtr<AActor> GenericPlantClass(AHBF_PlantActor::StaticClass());
	if (RenderMode == EHB_RenderMode::Actor && ActorClass == GenericPlantClass)
	{
		return;
	}

	Modify();
	RenderMode = EHB_RenderMode::Actor;
	ActorClass = GenericPlantClass;
	MarkPackageDirty();
	RefreshConfigSummary();
}

void UHBF_PlantAssetDefinition::SynchronizeItemDefinitionTags()
{
	bool bModifiedForSync = false;
	auto PrepareToModify = [this, &bModifiedForSync]()
	{
		if (!bModifiedForSync)
		{
			Modify();
			bModifiedForSync = true;
		}
	};

#if WITH_EDITORONLY_DATA
	if (!SeedItemDefinition.IsNull())
	{
		if (const UObject* SeedObj = SeedItemDefinition.LoadSynchronous())
		{
			const FGameplayTag DefinitionTag = ExtractItemTagFromObject(SeedObj);
			if (DefinitionTag.IsValid() && !SeedItemTag.MatchesTagExact(DefinitionTag))
			{
				PrepareToModify();
				SeedItemTag = DefinitionTag;
			}
		}
	}

	for (FHBF_HarvestYield& Yield : HarvestYields)
	{
		if (Yield.ItemDefinition.IsNull())
		{
			continue;
		}

		if (const UObject* YieldObj = Yield.ItemDefinition.LoadSynchronous())
		{
			const FGameplayTag DefinitionTag = ExtractItemTagFromObject(YieldObj);
			if (DefinitionTag.IsValid() && !Yield.ItemTag.MatchesTagExact(DefinitionTag))
			{
				PrepareToModify();
				Yield.ItemTag = DefinitionTag;
			}
		}
	}
#endif

	if (bModifiedForSync)
	{
		MarkPackageDirty();
		RefreshConfigSummary();
	}
}

void UHBF_PlantAssetDefinition::RefreshConfigSummary()
{
	using namespace HBF_PlantDefUtils;

	TArray<FText> Lines;

	// ---- 第 1 行：类型 + 成熟耗时 ----
	const int32 MatureDays = GetDaysToMature();
	Lines.Add(FText::Format(
		LOCTEXT("SummaryHeader", "【{0}】播种后 {1} 天成熟（{2} 阶段 × {3} 天/阶段）。"),
		CropCategoryToText(CropCategory),
		MatureDays,
		FMath::Max(1, NumGrowthStages),
		FMath::Max(1, GrowthDaysPerStage)));

	// ---- 第 2 行：浇水 / 施肥 ----
	FText WaterText;
	if (!bRequiresWater)
	{
		WaterText = LOCTEXT("SummaryNoWater", "不需要浇水。");
	}
	else if (MaxDaysWithoutWater > 0)
	{
		WaterText = FText::Format(
			LOCTEXT("SummaryWaterLethal", "需要每天浇水，连续 {0} 天没浇会枯死。"), MaxDaysWithoutWater);
	}
	else
	{
		WaterText = LOCTEXT("SummaryWater", "需要每天浇水（不浇只是停长，不会死）。");
	}
	Lines.Add(FText::Format(
		LOCTEXT("SummaryNeeds", "{0}{1}"),
		WaterText,
		bCanBeFertilized ? LOCTEXT("SummaryFertilizable", "可施肥。") : LOCTEXT("SummaryNotFertilizable", "施肥无效。")));

	// ---- 第 3 行：季节 ----
	FText OutOfSeasonText;
	switch (OutOfSeasonBehavior)
	{
	case EHBF_OutOfSeasonBehavior::Die:
		OutOfSeasonText = LOCTEXT("SummaryOutOfSeasonDie", "过季立即枯死");
		break;
	case EHBF_OutOfSeasonBehavior::StopGrowing:
		OutOfSeasonText = LOCTEXT("SummaryOutOfSeasonStop", "过季停止生长但不死");
		break;
	default:
		OutOfSeasonText = LOCTEXT("SummaryOutOfSeasonNone", "不受季节影响");
		break;
	}
	Lines.Add(FText::Format(
		LOCTEXT("SummarySeason", "可种季节：{0}（{1}）。"),
		SeasonMaskToText(GrowSeasons),
		GrowSeasons == 0 ? LOCTEXT("SummarySeasonUnlimited", "不限季节") : OutOfSeasonText));

#if WITH_EDITORONLY_DATA
	if (!SeedItemDefinition.IsNull())
	{
		Lines.Add(FText::Format(
			LOCTEXT("SummarySeedDefinition", "种子物品：{0}（Tag 自动同步）。"),
			FText::FromString(SeedItemDefinition.GetAssetName())));
	}
	else if (SeedItemTag.IsValid())
	{
		Lines.Add(LOCTEXT("SummarySeedDefinitionMissing",
			"⚠ 已填写种子 Tag，但还没有关联种子 ItemDefinition；可用内容套件工具自动查找或创建。"));
	}
#endif

	// ---- 第 4 行：收获行为（按类型分支） ----
	switch (CropCategory)
	{
	case EHBF_CropCategory::Basic:
		Lines.Add(LOCTEXT("SummaryHarvestBasic", "收获后植株消失，需要重新播种。"));
		break;

	case EHBF_CropCategory::Regrowable:
	case EHBF_CropCategory::Wild:
		Lines.Add(FText::Format(
			LOCTEXT("SummaryHarvestRegrow", "收获后退回阶段 {0}，每 {1} 天可再收一次。{2}"),
			RegrowStage,
			GetRegrowDaysToMature(),
			MaxHarvestCount > 0
				? FText::Format(LOCTEXT("SummaryHarvestLimit", "最多收 {0} 次。"), MaxHarvestCount)
				: LOCTEXT("SummaryHarvestUnlimited", "可无限次收获。")));
		break;

	case EHBF_CropCategory::FruitTree:
		Lines.Add(FText::Format(
			LOCTEXT("SummaryHarvestTree", "长成后在 {0} 每 {1} 天结一次果，植株长期保留。{2}"),
			SeasonMaskToText(FruitSeasons),
			FMath::Max(1, FruitProductionIntervalDays),
			MaxHarvestCount > 0
				? FText::Format(LOCTEXT("SummaryHarvestLimit", "最多收 {0} 次。"), MaxHarvestCount)
				: LOCTEXT("SummaryHarvestUnlimited", "可无限次收获。")));
		break;

	case EHBF_CropCategory::Spreading:
		Lines.Add(FText::Format(
			LOCTEXT("SummaryHarvestSpread", "梗本身不可收获；长成后每 {0} 天在 {1} 厘米内的空地长一个果实，同时最多挂 {2} 个。"),
			FMath::Max(1, SpreadIntervalDays),
			FMath::RoundToInt(SpreadSearchRadius),
			FMath::Max(1, MaxSimultaneousFruits)));
		break;
	}

	// ---- 第 5 行起：产出列表 ----
	if (HarvestYields.Num() > 0)
	{
		TArray<FText> YieldParts;
		for (const FHBF_HarvestYield& Yield : HarvestYields)
		{
			if (!Yield.ItemTag.IsValid())
			{
				continue;
			}
			YieldParts.Add(FText::Format(
				LOCTEXT("SummaryYieldEntry", "{0} ×{1}~{2}（{3}%）"),
				FText::FromName(Yield.ItemTag.GetTagName()),
				Yield.MinCount,
				Yield.MaxCount,
				FMath::RoundToInt(Yield.DropChance * 100.f)));
		}
		if (YieldParts.Num() > 0)
		{
			Lines.Add(FText::Format(
				LOCTEXT("SummaryYields", "收获产出：{0}。"),
				FText::Join(LOCTEXT("SummaryYieldSeparator", "、"), YieldParts)));
		}
	}
	else if (CropCategory != EHBF_CropCategory::Spreading)
	{
		Lines.Add(LOCTEXT("SummaryNoYield", "⚠ 还没配「收获产出」——现在收获拿不到任何东西。"));
	}

	ConfigSummary = FText::Join(FText::FromString(TEXT("\n")), Lines);
}

EDataValidationResult UHBF_PlantAssetDefinition::IsDataValid(FDataValidationContext& Context) const
{
	using namespace HBF_PlantDefUtils;

	EDataValidationResult Result = Super::IsDataValid(Context);

	auto Fail = [&Context, &Result](const FText& Message)
	{
		Context.AddError(Message);
		Result = EDataValidationResult::Invalid;
	};
	auto Warn = [&Context](const FText& Message)
	{
		Context.AddWarning(Message);
	};

	const int32 StageCount = FMath::Max(1, NumGrowthStages);

	// ---------- 生长阶段 ↔ 变体 ----------
	// 作物外观切换靠「VariantBits == 当前阶段序号」精确匹配，缺一个阶段的变体就会静默不换模型。
	TArray<int32> MissingStages;
	for (int32 Stage = 0; Stage < StageCount; ++Stage)
	{
		const bool bHasVariant = Variants.ContainsByPredicate(
			[Stage](const FBuildVariantDefinition& Variant) { return Variant.VariantBits == Stage; });
		if (!bHasVariant)
		{
			MissingStages.Add(Stage);
		}
	}
	if (MissingStages.Num() > 0)
	{
		TArray<FText> StageTexts;
		for (int32 Stage : MissingStages)
		{
			StageTexts.Add(FText::AsNumber(Stage));
		}
		Warn(FText::Format(
			LOCTEXT("ValidateMissingStageVariants",
				"生长阶段 {0} 没有对应的变体条目。点面板上的「生成生长阶段变体」按钮可以一键补齐这些条目，补完之后还要给每条填上该阶段的 Mesh，作物的外观才会随生长变化。"),
			FText::Join(LOCTEXT("CommaSeparator", "、"), StageTexts)));
	}

	// 变体 VariantBits 重复 → ApplyVariantOverridesToActor 只会取第一个，后面的静默失效。
	TSet<int32> SeenBits;
	for (const FBuildVariantDefinition& Variant : Variants)
	{
		if (SeenBits.Contains(Variant.VariantBits))
		{
			Fail(FText::Format(
				LOCTEXT("ValidateDuplicateVariantBits",
					"有多个变体的 VariantBits 都是 {0}。运行时只会用到第一个，其余的永远不会显示。"),
				Variant.VariantBits));
		}
		SeenBits.Add(Variant.VariantBits);
	}

	// ---------- 枯萎变体 ----------
	if (DeadVariantBits >= 0)
	{
		if (DeadVariantBits < StageCount)
		{
			Fail(FText::Format(
				LOCTEXT("ValidateDeadBitsCollide",
					"「枯萎外观 VariantBits」= {0} 与生长阶段 {0} 撞车了。客户端会把这一阶段的作物误判成枯死。"
					"请改成一个大于等于阶段总数（{1}）的值。"),
				DeadVariantBits, StageCount));
		}
		else if (!Variants.ContainsByPredicate(
			[this](const FBuildVariantDefinition& Variant) { return Variant.VariantBits == DeadVariantBits; }))
		{
			Warn(FText::Format(
				LOCTEXT("ValidateDeadVariantMissing",
					"「枯萎外观 VariantBits」= {0}，但 Variants 里没有这个变体，枯死时外观不会变化。"),
				DeadVariantBits));
		}
	}
	else
	{
		// 会枯死却没配枯萎变体 → 客户端收不到枯死信号（PlantInstances 不复制，只能靠 VariantBits 传）。
		const bool bCanWither =
			(GrowSeasons != 0 && OutOfSeasonBehavior == EHBF_OutOfSeasonBehavior::Die)
			|| (bRequiresWater && MaxDaysWithoutWater > 0);
		if (bCanWither)
		{
			Warn(LOCTEXT("ValidateNoDeadVariant",
				"这份配置下作物会枯死（过季枯死或缺水枯死），但没有配「枯萎外观 VariantBits」。"
				"客户端看不到枯萎外观，也不会显示「拔除枯萎作物」的提示 —— 那块地会被永久占住。"));
		}
	}

	// ---------- 渲染模式 ----------
	if (RenderMode == EHB_RenderMode::Actor && ActorClass.IsNull())
	{
		Fail(LOCTEXT("ValidateActorModeNoClass",
			"RenderMode = Actor 但没有指定 ActorClass，这种作物放下去什么都不会显示。"
			"请指定一个继承 AHB_PlacedActorBase 的作物 Actor 蓝图（如 AHBF_PlantActor 或挂载桥接交互组件）。"));
	}
	else if (RenderMode == EHB_RenderMode::ISM)
	{
		Warn(LOCTEXT("ValidateRenderModeISM",
			"RenderMode = ISM：作物不会生成 Actor，也就无法挂载作物独立交互组件，"
			"玩家只能通过脚下的耕地来收获，而且看不到作物自己的「收获 / 拔除」提示。"
			"想让玩家直接点作物收获，请改成 Actor 并指定 ActorClass。"));
	}

	// ---------- 背包 Tag ----------
	if (InventoryItemTag.IsValid())
	{
		Fail(LOCTEXT("ValidateInventoryItemTag",
			"作物资产不能填 InventoryItemTag —— 那是建造背包用的，会导致种一次扣两份物品。"
			"作物只使用「种子物品 Tag」。"));
	}

	// ---------- 产出 ----------
	if (CropCategory != EHBF_CropCategory::Spreading && HarvestYields.Num() == 0)
	{
		Warn(LOCTEXT("ValidateNoYields", "没有配「收获产出」，玩家收获时拿不到任何东西。"));
	}
	// ---------- 产出与种子（纯 DA 驱动，严禁孤儿 Tag） ----------
#if WITH_EDITORONLY_DATA
	for (int32 Index = 0; Index < HarvestYields.Num(); ++Index)
	{
		const FHBF_HarvestYield& Yield = HarvestYields[Index];
		if (Yield.ItemDefinition.IsNull())
		{
			if (!Yield.ItemTag.IsValid())
			{
				Fail(FText::Format(
					LOCTEXT("ValidateYieldDefinitionRequired",
						"「收获产出」第 {0} 条未指定有效 ItemDefinition 资产或 ItemTag。"),
					Index));
			}
		}
		else
		{
			const UObject* YieldDefinition = Yield.ItemDefinition.LoadSynchronous();
			if (!YieldDefinition)
			{
				Fail(FText::Format(
					LOCTEXT("ValidateYieldDefinitionInvalid",
						"「收获产出」第 {0} 条的 ItemDefinition 无法加载。"),
					Index));
			}
			else
			{
				const FGameplayTag ExtractedTag = ExtractItemTagFromObject(YieldDefinition);
				if (!ExtractedTag.IsValid())
				{
					Fail(FText::Format(
						LOCTEXT("ValidateYieldDefinitionNoTag",
							"「收获产出」第 {0} 条的 ItemDefinition 未配置有效 ItemTag。"),
						Index));
				}
				else if (Yield.ItemTag.IsValid() && !Yield.ItemTag.MatchesTagExact(ExtractedTag))
				{
					Fail(FText::Format(
						LOCTEXT("ValidateYieldDefinitionTagMismatch",
							"「收获产出」第 {0} 条的 ItemDefinition 与底层运行时 Tag 不一致。保存资产或点击同步按钮即可修复。"),
						Index));
				}
			}
		}
		if (Yield.MaxCount <= 0)
		{
			Fail(FText::Format(
				LOCTEXT("ValidateYieldZeroMax", "「收获产出」第 {0} 条（{1}）的最多数量是 {2}，永远不会产出。"),
				Index, FText::FromName(Yield.ItemTag.GetTagName()), Yield.MaxCount));
		}
		else if (Yield.MinCount > Yield.MaxCount)
		{
			Warn(FText::Format(
				LOCTEXT("ValidateYieldMinMax", "「收获产出」第 {0} 条（{1}）的最少数量 {2} 大于最多数量 {3}，运行时会按最多数量处理。"),
				Index, FText::FromName(Yield.ItemTag.GetTagName()), Yield.MinCount, Yield.MaxCount));
		}
		if (Yield.DropChance <= 0.f)
		{
			Warn(FText::Format(
				LOCTEXT("ValidateYieldZeroChance", "「收获产出」第 {0} 条（{1}）的掉落概率是 0，永远不会掉。"),
				Index, FText::FromName(Yield.ItemTag.GetTagName())));
		}
	}

	const bool bIsSpreadingFruit = (CropCategory == EHBF_CropCategory::Basic && NumGrowthStages == 1 && !bRequiresWater);
	const bool bPlayerPlanted = !bIsSpreadingFruit && (
		CropCategory == EHBF_CropCategory::Basic
		|| CropCategory == EHBF_CropCategory::Regrowable
		|| CropCategory == EHBF_CropCategory::FruitTree
		|| CropCategory == EHBF_CropCategory::Spreading);

	if (bPlayerPlanted)
	{
		if (SeedItemDefinition.IsNull())
		{
			if (!SeedItemTag.IsValid())
			{
				Fail(LOCTEXT("ValidateSeedDefinitionRequired",
					"作物必须指定有效的种子 ItemDefinition 资产或种子 ItemTag。"));
			}
		}
		else
		{
			const UObject* SeedDefinition = SeedItemDefinition.LoadSynchronous();
			if (!SeedDefinition)
			{
				Fail(LOCTEXT("ValidateSeedDefinitionMissing",
					"指定的种子 ItemDefinition 资产无法加载。请重新选择有效的 DA 资产。"));
			}
			else
			{
				const FGameplayTag ExtractedTag = ExtractItemTagFromObject(SeedDefinition);
				if (!ExtractedTag.IsValid())
				{
					Fail(LOCTEXT("ValidateSeedDefinitionNoTag",
						"指定的种子 ItemDefinition 自身未配置有效 ItemTag，无法用于种植和背包库存匹配。"));
				}
				else if (SeedItemTag.IsValid() && !SeedItemTag.MatchesTagExact(ExtractedTag))
				{
					Fail(LOCTEXT("ValidateSeedDefinitionTagMismatch",
						"种子 ItemDefinition 与运行时种子 Tag 不一致。保存资产或点击「同步物品 Definition 与 Tag」即可修复。"));
				}
			}
		}
	}
#else
	for (int32 Index = 0; Index < HarvestYields.Num(); ++Index)
	{
		const FHBF_HarvestYield& Yield = HarvestYields[Index];
		if (!Yield.ItemTag.IsValid())
		{
			Fail(FText::Format(
				LOCTEXT("ValidateYieldNoTag", "「收获产出」第 {0} 条没有有效物品 Tag，这条产出会被直接跳过。"),
				Index));
			continue;
		}
		if (Yield.MaxCount <= 0)
		{
			Fail(FText::Format(
				LOCTEXT("ValidateYieldZeroMax", "「收获产出」第 {0} 条（{1}）的最多数量是 {2}，永远不会产出。"),
				Index, FText::FromName(Yield.ItemTag.GetTagName()), Yield.MaxCount));
		}
		else if (Yield.MinCount > Yield.MaxCount)
		{
			Warn(FText::Format(
				LOCTEXT("ValidateYieldMinMax", "「收获产出」第 {0} 条（{1}）的最少数量 {2} 大于最多数量 {3}，运行时会按最多数量处理。"),
				Index, FText::FromName(Yield.ItemTag.GetTagName()), Yield.MinCount, Yield.MaxCount));
		}
		if (Yield.DropChance <= 0.f)
		{
			Warn(FText::Format(
				LOCTEXT("ValidateYieldZeroChance", "「收获产出」第 {0} 条（{1}）的掉落概率是 0，永远不会掉。"),
				Index, FText::FromName(Yield.ItemTag.GetTagName())));
		}
	}

	const bool bIsSpreadingFruit = (CropCategory == EHBF_CropCategory::Basic && NumGrowthStages == 1 && !bRequiresWater);
	const bool bPlayerPlanted = !bIsSpreadingFruit && (
		CropCategory == EHBF_CropCategory::Basic
		|| CropCategory == EHBF_CropCategory::Regrowable
		|| CropCategory == EHBF_CropCategory::FruitTree
		|| CropCategory == EHBF_CropCategory::Spreading);
	if (bPlayerPlanted && !SeedItemTag.IsValid())
	{
		Fail(LOCTEXT("ValidateNoSeedTagNonEditor", "没有有效的「种子物品 Tag」，玩家无法种植这种作物。"));
	}
#endif

	// ---------- 再生配置 ----------
	if (CategoryUsesRegrow(CropCategory))
	{
		if (RegrowStage >= StageCount)
		{
			Fail(FText::Format(
				LOCTEXT("ValidateRegrowStageRange",
					"「收获后退回到第几阶段」= {0} 超出了阶段范围（合法值 0 ~ {1}）。"),
				RegrowStage, StageCount - 1));
		}
		else if (RegrowStage == StageCount - 1 && RegrowDays <= 0)
		{
			Warn(FText::Format(
				LOCTEXT("ValidateRegrowStageInstant",
					"「收获后退回到第几阶段」等于成熟阶段（{0}），自动推导出的再生天数会被兜底成 1 天。"
					"若想要别的节奏，请显式填「再生天数」。"),
				RegrowStage));
		}
	}

	// ---------- 果树配置 ----------
	if (CropCategory == EHBF_CropCategory::FruitTree)
	{
		if (GrowSeasons != 0 && FruitSeasons != 0 && (GrowSeasons & FruitSeasons) == 0)
		{
			Warn(FText::Format(
				LOCTEXT("ValidateFruitSeasonDisjoint",
					"可生长季节（{0}）与产果季节（{1}）没有交集。若过季行为不是 Unaffected，这棵树永远结不了果。"),
				SeasonMaskToText(GrowSeasons), SeasonMaskToText(FruitSeasons)));
		}
		if (GrowSeasons != 0 && OutOfSeasonBehavior == EHBF_OutOfSeasonBehavior::Die)
		{
			Warn(LOCTEXT("ValidateTreeSeasonDie",
				"果树限定了生长季节且过季行为是「立即枯死」—— 每次换季这棵树都会死。"
				"多年生果树通常应该选 Unaffected。"));
		}
	}

	// ---------- 蔓延配置 ----------
	if (CropCategory == EHBF_CropCategory::Spreading)
	{
		if (SpreadFruitDefinition.IsNull())
		{
			Fail(LOCTEXT("ValidateSpreadNoFruit",
				"蔓延作物没有指定「果实资产」，梗长成后永远不会结果。"
				"请另建一份 PlantAssetDefinition（类型 Basic、阶段总数 1）并填到这里。"));
		}
		else if (const UHBF_PlantAssetDefinition* FruitDef = SpreadFruitDefinition.LoadSynchronous())
		{
			if (FruitDef == this)
			{
				Fail(LOCTEXT("ValidateSpreadSelfRef", "「果实资产」指向了自己，会造成无限递归。"));
			}
			else if (FruitDef->CropCategory == EHBF_CropCategory::Spreading)
			{
				Fail(LOCTEXT("ValidateSpreadFruitIsSpreading",
					"「果实资产」自己也是蔓延作物。果实应该是 Basic 类型，否则会变成会自我繁殖的作物。"));
			}
			else if (FruitDef->HarvestYields.Num() == 0)
			{
				Warn(LOCTEXT("ValidateSpreadFruitNoYield",
					"「果实资产」没有配收获产出，玩家摘下果实拿不到任何东西。"));
			}
		}

		if (HarvestYields.Num() > 0)
		{
			Warn(LOCTEXT("ValidateSpreadStemYield",
				"蔓延作物的「梗」本身不可收获，这里配的收获产出永远不会发放。产出请配在「果实资产」上。"));
		}
	}
	else if (!SpreadFruitDefinition.IsNull())
	{
		Warn(LOCTEXT("ValidateSpreadFruitUnused",
			"作物类型不是 Spreading，「果实资产」不会被使用。"));
	}

	// ---------- 其它无效组合 ----------
	if (!bRequiresWater && MaxDaysWithoutWater > 0)
	{
		Warn(LOCTEXT("ValidateDroughtWithoutWater",
			"作物不需要浇水，「连续缺水几天枯死」不会生效。"));
	}
	if (MaxHarvestCount > 0
		&& (CropCategory == EHBF_CropCategory::Basic || CropCategory == EHBF_CropCategory::Spreading))
	{
		Warn(LOCTEXT("ValidateMaxHarvestUnused",
			"「最大收获次数」只对再生作物 / 果树 / 野生作物有意义，当前类型下不会生效。"));
	}

	return Result;
}

#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE
