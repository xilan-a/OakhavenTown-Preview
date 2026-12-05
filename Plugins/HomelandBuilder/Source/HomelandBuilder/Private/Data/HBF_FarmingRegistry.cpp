// Copyright Epic Games, Inc. All Rights Reserved.

#include "Data/HBF_FarmingRegistry.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "HBF_FarmingRegistry"

UHBF_PlantAssetDefinition* UHBF_FarmingRegistry::FindPlantDefinitionByAssetId(const FPrimaryAssetId& InAssetId) const
{
	if (!InAssetId.IsValid()) return nullptr;

	for (const TObjectPtr<UHBF_PlantAssetDefinition>& Plant : Plants)
	{
		UHBF_PlantAssetDefinition* PlantDef = Plant.Get();
		if (PlantDef && PlantDef->GetPrimaryAssetId() == InAssetId) return PlantDef;
	}
	return nullptr;
}

const FHBF_FertilizerEffect* UHBF_FarmingRegistry::FindFertilizerEffect(const FGameplayTag& FertilizerTag) const
{
	if (!FertilizerTag.IsValid()) return nullptr;
	return FertilizerEffects.Find(FertilizerTag);
}

void UHBF_FarmingRegistry::CollectAllPlantDefinitions(TArray<UHBF_PlantAssetDefinition*>& OutPlants) const
{
	auto AddUnique = [&OutPlants](UHBF_PlantAssetDefinition* PlantDef)
	{
		if (PlantDef) OutPlants.AddUnique(PlantDef);
	};

	for (const TObjectPtr<UHBF_PlantAssetDefinition>& Plant : Plants)
	{
		AddUnique(Plant.Get());
	}
	for (const FHBF_WildSpawnRule& Rule : WildSpawnRules)
	{
		if (!Rule.PlantDefinition.IsNull())
		{
			AddUnique(Rule.PlantDefinition.LoadSynchronous());
		}
	}
}

#if WITH_EDITOR

EDataValidationResult UHBF_FarmingRegistry::IsDataValid(FDataValidationContext& Context) const
{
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

	// ---------- 作物列表 ----------
	TMap<FGameplayTag, const UHBF_PlantAssetDefinition*> SeenSeedTags;
	for (int32 Index = 0; Index < Plants.Num(); ++Index)
	{
		const UHBF_PlantAssetDefinition* PlantDef = Plants[Index].Get();
		if (!PlantDef)
		{
			Fail(FText::Format(
				LOCTEXT("ValidateNullPlant", "「作物列表」第 {0} 项是空的，请填上作物资产或删掉这一行。"),
				Index));
			continue;
		}

		if (!PlantDef->SeedItemTag.IsValid())
		{
			// 没有种子 Tag 是合法的（野生作物 / 蔓延果实），但玩家种不了它，提示一下免得漏填。
			const bool bExpectedToHaveSeed =
				PlantDef->CropCategory == EHBF_CropCategory::Basic
				|| PlantDef->CropCategory == EHBF_CropCategory::Regrowable
				|| PlantDef->CropCategory == EHBF_CropCategory::FruitTree
				|| PlantDef->CropCategory == EHBF_CropCategory::Spreading;
			if (bExpectedToHaveSeed)
			{
				Warn(FText::Format(
					LOCTEXT("ValidatePlantNoSeed",
						"作物「{0}」没有填种子物品 Tag，玩家无法种植它（只能由系统生成）。"),
					FText::FromString(PlantDef->GetName())));
			}
			continue;
		}

		if (const UHBF_PlantAssetDefinition** Existing = SeenSeedTags.Find(PlantDef->SeedItemTag))
		{
			Fail(FText::Format(
				LOCTEXT("ValidateDuplicateSeedTag",
					"种子 Tag「{0}」被「{1}」和「{2}」同时占用。同一个种子只能对应一种作物，"
					"否则玩家种下去长出哪个全看加载顺序。"),
				FText::FromName(PlantDef->SeedItemTag.GetTagName()),
				FText::FromString((*Existing)->GetName()),
				FText::FromString(PlantDef->GetName())));
		}
		else
		{
			SeenSeedTags.Add(PlantDef->SeedItemTag, PlantDef);
		}
	}

	// ---------- 肥料 ----------
	for (const TPair<FGameplayTag, FHBF_FertilizerEffect>& Pair : FertilizerEffects)
	{
		const FHBF_FertilizerEffect& Effect = Pair.Value;
		const bool bDoesNothing =
			Effect.BonusGrowthDaysPerDay <= 0
			&& FMath::IsNearlyEqual(Effect.YieldMultiplier, 1.f)
			&& Effect.BonusDropChance <= 0.f
			&& !Effect.bRetainWater;
		if (bDoesNothing)
		{
			Warn(FText::Format(
				LOCTEXT("ValidateFertilizerNoEffect",
					"肥料「{0}」的三项效果都是默认值，施上去不会有任何变化。"),
				FText::FromName(Pair.Key.GetTagName())));
		}
		if (Effect.YieldMultiplier <= 0.f)
		{
			Fail(FText::Format(
				LOCTEXT("ValidateFertilizerZeroYield",
					"肥料「{0}」的产量倍率是 {1}，会让施过肥的作物几乎收不到东西。"),
				FText::FromName(Pair.Key.GetTagName()), Effect.YieldMultiplier));
		}
	}

	// ---------- 野生生成规则 ----------
	for (int32 Index = 0; Index < WildSpawnRules.Num(); ++Index)
	{
		const FHBF_WildSpawnRule& Rule = WildSpawnRules[Index];
		if (Rule.PlantDefinition.IsNull())
		{
			Fail(FText::Format(
				LOCTEXT("ValidateWildNoPlant", "「野生生成规则」第 {0} 条没有指定作物资产。"), Index));
			continue;
		}

		const UHBF_PlantAssetDefinition* PlantDef = Rule.PlantDefinition.LoadSynchronous();
		if (PlantDef && PlantDef->CropCategory != EHBF_CropCategory::Wild)
		{
			Warn(FText::Format(
				LOCTEXT("ValidateWildWrongCategory",
					"「野生生成规则」第 {0} 条引用的「{1}」作物类型不是 Wild。"
					"自然生成出来的作物会立刻处于成熟状态，非 Wild 类型采完就消失、不会再生。"),
				Index, FText::FromString(PlantDef->GetName())));
		}

		if (Rule.DailySpawnChance <= 0.f)
		{
			Warn(FText::Format(
				LOCTEXT("ValidateWildZeroChance", "「野生生成规则」第 {0} 条的每天生成概率是 0，永远不会生成。"), Index));
		}
		if (Rule.MaxAlive <= 0)
		{
			Warn(FText::Format(
				LOCTEXT("ValidateWildNoCap",
					"「野生生成规则」第 {0} 条的同时存在上限是 0（不限量）。它会一直生成到把所有可用空位占满，"
					"强烈建议填一个具体数字。"),
				Index));
		}
	}

	if (Plants.Num() == 0)
	{
		Warn(LOCTEXT("ValidateEmptyRegistry", "这个注册表里一种作物都没有。"));
	}

	return Result;
}

#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE
