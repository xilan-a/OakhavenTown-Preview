// Copyright Epic Games, Inc. All Rights Reserved.

#include "Commandlets/CCB_TTKReportCommandlet.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogCCBTTKReport, Log, All);

namespace
{
	double SanitizeFinite(float Value)
	{
		return FMath::IsFinite(Value) ? static_cast<double>(Value) : 0.0;
	}

	bool ParseFloatStrict(const FString& Token, float& OutValue)
	{
		const FString Trimmed = Token.TrimStartAndEnd();
		if (Trimmed.IsEmpty() || !FCString::IsNumeric(*Trimmed)) return false;
		const float Parsed = FCString::Atof(*Trimmed);
		if (!FMath::IsFinite(Parsed)) return false;
		OutValue = Parsed;
		return true;
	}

	bool ParseIntStrict(const FString& Token, int32& OutValue)
	{
		const FString Trimmed = Token.TrimStartAndEnd();
		if (Trimmed.IsEmpty() || !FCString::IsNumeric(*Trimmed)) return false;
		OutValue = FCString::Atoi(*Trimmed);
		return true;
	}
}

UCCB_TTKReportCommandlet::UCCB_TTKReportCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

TArray<FCCB_TTKWeaponStats> UCCB_TTKReportCommandlet::GetStandardWeaponArsenal()
{
	TArray<FCCB_TTKWeaponStats> Arsenal;

	// 1. Assault Rifle
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("AssaultRifle");
		W.BaseDamage = 32.0f;
		W.RoundsPerMinute = 600.0f;
		W.HeadshotMultiplier = 2.0f;
		W.MagazineCapacity = 30;
		W.ReloadTimeSeconds = 2.0f;
		Arsenal.Add(W);
	}

	// 2. Battle Rifle
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("BattleRifle");
		W.BaseDamage = 48.0f;
		W.RoundsPerMinute = 450.0f;
		W.HeadshotMultiplier = 2.0f;
		W.MagazineCapacity = 20;
		W.ReloadTimeSeconds = 2.4f;
		Arsenal.Add(W);
	}

	// 3. Submachine Gun
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("SubmachineGun");
		W.BaseDamage = 22.0f;
		W.RoundsPerMinute = 900.0f;
		W.HeadshotMultiplier = 1.75f;
		W.MagazineCapacity = 35;
		W.ReloadTimeSeconds = 1.8f;
		Arsenal.Add(W);
	}

	// 4. Shotgun (12 pellets x 14 dmg)
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("Shotgun");
		W.BaseDamage = 168.0f;
		W.RoundsPerMinute = 180.0f;
		W.PelletsPerShot = 12;
		W.HeadshotMultiplier = 1.5f;
		W.MagazineCapacity = 8;
		W.ReloadTimeSeconds = 3.2f;
		Arsenal.Add(W);
	}

	// 5. Sniper Rifle
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("SniperRifle");
		W.BaseDamage = 120.0f;
		W.RoundsPerMinute = 45.0f;
		W.HeadshotMultiplier = 2.5f;
		W.MagazineCapacity = 5;
		W.ReloadTimeSeconds = 3.5f;
		Arsenal.Add(W);
	}

	// 6. Pistol
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("Pistol");
		W.BaseDamage = 28.0f;
		W.RoundsPerMinute = 400.0f;
		W.HeadshotMultiplier = 1.7f;
		W.MagazineCapacity = 15;
		W.ReloadTimeSeconds = 1.5f;
		Arsenal.Add(W);
	}

	// 7. Marksman Rifle
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("MarksmanRifle");
		W.BaseDamage = 65.0f;
		W.RoundsPerMinute = 240.0f;
		W.HeadshotMultiplier = 2.0f;
		W.MagazineCapacity = 10;
		W.ReloadTimeSeconds = 2.5f;
		Arsenal.Add(W);
	}

	// 8. Light Machine Gun
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("LightMachineGun");
		W.BaseDamage = 30.0f;
		W.RoundsPerMinute = 720.0f;
		W.HeadshotMultiplier = 1.8f;
		W.MagazineCapacity = 100;
		W.ReloadTimeSeconds = 5.0f;
		Arsenal.Add(W);
	}

	return Arsenal;
}

TArray<FCCB_TTKWeaponStats> UCCB_TTKReportCommandlet::LoadWeaponArsenalFromAssets()
{
	TArray<FCCB_TTKWeaponStats> Arsenal;
	if (!FModuleManager::Get().IsModuleLoaded("AssetRegistry") && !FModuleManager::Get().LoadModule("AssetRegistry"))
	{
		return Arsenal;
	}

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
	AssetRegistry.SearchAllAssets(/*bSynchronousSearch=*/true);

	TArray<FAssetData> WeaponAssets;
	AssetRegistry.GetAssetsByClass(UCCB_WeaponDefinition::StaticClass()->GetClassPathName(), WeaponAssets, true);

	for (const FAssetData& AssetData : WeaponAssets)
	{
		const UCCB_WeaponDefinition* WeaponDef = Cast<UCCB_WeaponDefinition>(AssetData.GetAsset());
		if (!WeaponDef) continue;

		const UCCB_AttackDefinition* PrimaryAttack = nullptr;
		for (const FCCB_AttackBinding& Binding : WeaponDef->AttackBindings)
		{
			if (Binding.AttackDefinition)
			{
				PrimaryAttack = Binding.AttackDefinition;
				break;
			}
		}
		if (!PrimaryAttack || PrimaryAttack->BaseDamage <= 0.0f || PrimaryAttack->CooldownSeconds <= 0.0f) continue;

		FCCB_TTKWeaponStats Stats;
		Stats.WeaponName = WeaponDef->GetFName();
		Stats.BaseDamage = PrimaryAttack->BaseDamage;
		Stats.RoundsPerMinute = 60.0f / PrimaryAttack->CooldownSeconds;
		Stats.HeadshotMultiplier = 2.0f;
		Stats.MagazineCapacity = 30;
		if (const UCCB_ShotgunTargetingModule* ShotgunMod = Cast<UCCB_ShotgunTargetingModule>(PrimaryAttack->TargetingModule))
		{
			Stats.PelletsPerShot = FMath::Max(1, ShotgunMod->PelletCount);
		}
		const FCCB_WeaponHandlingConfiguration Handling = WeaponDef->GetResolvedHandlingConfiguration();
		Stats.ReloadTimeSeconds = Handling.TacticalReloadSeconds > 0.0f ? Handling.TacticalReloadSeconds : 2.0f;
		Arsenal.Add(Stats);
	}

	return Arsenal;
}

TArray<FCCB_TTKReportEntry> UCCB_TTKReportCommandlet::GenerateReportMatrix(
	const TArray<FCCB_TTKWeaponStats>& Weapons,
	const TArray<TTuple<FString, FCCB_TargetScenario>>& Scenarios,
	const TArray<float>& Distances,
	const TArray<FCCB_TTKTargetBand>& TargetBands)
{
	TArray<FCCB_TTKReportEntry> ReportEntries;

	for (const FCCB_TTKWeaponStats& Weapon : Weapons)
	{
		for (const TTuple<FString, FCCB_TargetScenario>& ScenarioPair : Scenarios)
		{
			const FString& ScenarioName = ScenarioPair.Key;
			const FCCB_TargetScenario& Scenario = ScenarioPair.Value;

			for (float Dist : Distances)
			{
				const FCCB_SimTTKResult Sim = UCCB_SimulationLibrary::Sim_TTK(
					Weapon, Scenario, Dist, 0.25f, 0.15f, 0.5f, 300, 1337);

				FCCB_TTKReportEntry Entry;
				Entry.WeaponName = Weapon.WeaponName;
				Entry.ScenarioName = ScenarioName;
				Entry.DistanceMeters = Dist;
				Entry.TheoreticalTTK = Sim.TheoreticalTTK;
				Entry.ExpectedTTK_Median = Sim.ExpectedTTK_Median;
				Entry.ExpectedTTK_P90 = Sim.ExpectedTTK_P90;
				Entry.PreAttackTTK = Sim.PreAttackTTK;
				Entry.ShotsToKill = Sim.ShotsToKill;
				Entry.RawDPS = Sim.RawDPS;
				Entry.EffectiveDPS = Sim.EffectiveDPS;

				// 严格距离匹配 (容差 0.5m，避免相邻距离档位串档)
				for (const FCCB_TTKTargetBand& Band : TargetBands)
				{
					if (Band.WeaponCategory == Weapon.WeaponName && FMath::IsNearlyEqual(Band.DistanceMeters, Dist, 0.5f))
					{
						if (!FMath::IsFinite(Sim.TheoreticalTTK)
							|| Sim.TheoreticalTTK < Band.MinAllowedTTK
							|| Sim.TheoreticalTTK > Band.MaxAllowedTTK)
						{
							Entry.bTargetBandViolation = true;
						}
					}
				}

				ReportEntries.Add(Entry);
			}
		}
	}

	return ReportEntries;
}

FString UCCB_TTKReportCommandlet::MatrixToCSV(const TArray<FCCB_TTKReportEntry>& Entries)
{
	FString CSV = TEXT("Weapon,Scenario,DistanceM,TheoreticalTTK,ExpectedTTK_Median,ExpectedTTK_P90,PreAttackTTK,ShotsToKill,RawDPS,EffectiveDPS,Violation\n");

	for (const FCCB_TTKReportEntry& E : Entries)
	{
		CSV += FString::Printf(TEXT("%s,%s,%.1f,%.4f,%.4f,%.4f,%.4f,%d,%.1f,%.1f,%s\n"),
			*E.WeaponName.ToString(),
			*E.ScenarioName,
			E.DistanceMeters,
			E.TheoreticalTTK,
			E.ExpectedTTK_Median,
			E.ExpectedTTK_P90,
			E.PreAttackTTK,
			E.ShotsToKill,
			E.RawDPS,
			E.EffectiveDPS,
			E.bTargetBandViolation ? TEXT("YES") : TEXT("NO"));
	}

	return CSV;
}

FString UCCB_TTKReportCommandlet::MatrixToJSON(const TArray<FCCB_TTKReportEntry>& Entries)
{
	FString Output;
	TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Output);

	Writer->WriteArrayStart();
	for (const FCCB_TTKReportEntry& E : Entries)
	{
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("weapon"), E.WeaponName.ToString());
		Writer->WriteValue(TEXT("scenario"), E.ScenarioName);
		Writer->WriteValue(TEXT("distance"), SanitizeFinite(E.DistanceMeters));
		Writer->WriteValue(TEXT("theoretical_ttk"), SanitizeFinite(E.TheoreticalTTK));
		Writer->WriteValue(TEXT("expected_median"), SanitizeFinite(E.ExpectedTTK_Median));
		Writer->WriteValue(TEXT("expected_p90"), SanitizeFinite(E.ExpectedTTK_P90));
		Writer->WriteValue(TEXT("pre_attack_ttk"), SanitizeFinite(E.PreAttackTTK));
		Writer->WriteValue(TEXT("shots_to_kill"), E.ShotsToKill);
		Writer->WriteValue(TEXT("raw_dps"), SanitizeFinite(E.RawDPS));
		Writer->WriteValue(TEXT("effective_dps"), SanitizeFinite(E.EffectiveDPS));
		Writer->WriteValue(TEXT("violation"), E.bTargetBandViolation);
		Writer->WriteObjectEnd();
	}
	Writer->WriteArrayEnd();
	Writer->Close();

	return Output;
}

bool UCCB_TTKReportCommandlet::CompareWithGolden(
	const FString& CurrentCSV,
	const FString& GoldenCSV,
	float RelativeTolerance,
	FString& OutDiffReport)
{
	OutDiffReport.Reset();

	TArray<FString> CurLines;
	TArray<FString> GoldLines;
	CurrentCSV.ParseIntoArrayLines(CurLines, /*bCullEmpty=*/true);
	GoldenCSV.ParseIntoArrayLines(GoldLines, /*bCullEmpty=*/true);

	if (CurLines.Num() == 0 || GoldLines.Num() == 0)
	{
		OutDiffReport = TEXT("CSV 内容为空，无法执行 Golden 对比。");
		return false;
	}

	if (CurLines.Num() != GoldLines.Num())
	{
		OutDiffReport = FString::Printf(TEXT("行数不匹配: 当前 %d 行 vs Golden %d 行"), CurLines.Num(), GoldLines.Num());
		return false;
	}

	if (CurLines[0].TrimStartAndEnd() != GoldLines[0].TrimStartAndEnd())
	{
		OutDiffReport = FString::Printf(TEXT("表头不匹配: Cur='%s' vs Gold='%s'"), *CurLines[0], *GoldLines[0]);
		return false;
	}

	bool bPassed = true;
	const float SafeTol = FMath::IsFinite(RelativeTolerance) ? FMath::Max(1e-4f, RelativeTolerance) : 0.05f;

	for (int32 i = 1; i < CurLines.Num(); ++i)
	{
		TArray<FString> CurTokens;
		TArray<FString> GoldTokens;
		CurLines[i].ParseIntoArray(CurTokens, TEXT(","), /*bCullEmpty=*/false);
		GoldLines[i].ParseIntoArray(GoldTokens, TEXT(","), /*bCullEmpty=*/false);

		if (CurTokens.Num() != 11 || GoldTokens.Num() != 11)
		{
			bPassed = false;
			OutDiffReport += FString::Printf(TEXT("第 %d 行格式畸形: CurCols=%d, GoldCols=%d (期望 11 列)\n"),
				i, CurTokens.Num(), GoldTokens.Num());
			continue;
		}

		// 校验行标识: Weapon (0), Scenario (1), DistanceM (2)
		const FString CurWeapon = CurTokens[0].TrimStartAndEnd();
		const FString GoldWeapon = GoldTokens[0].TrimStartAndEnd();
		const FString CurScenario = CurTokens[1].TrimStartAndEnd();
		const FString GoldScenario = GoldTokens[1].TrimStartAndEnd();
		float CurDist = 0.0f;
		float GoldDist = 0.0f;
		if (!ParseFloatStrict(CurTokens[2], CurDist) || !ParseFloatStrict(GoldTokens[2], GoldDist))
		{
			bPassed = false;
			OutDiffReport += FString::Printf(TEXT("第 %d 行距离字段解析失败\n"), i);
			continue;
		}

		if (CurWeapon != GoldWeapon || CurScenario != GoldScenario || !FMath::IsNearlyEqual(CurDist, GoldDist, 1e-2f))
		{
			bPassed = false;
			OutDiffReport += FString::Printf(TEXT("第 %d 行标识不匹配: Cur=[%s %s %.1fm] vs Gold=[%s %s %.1fm]\n"),
				i, *CurWeapon, *CurScenario, CurDist, *GoldWeapon, *GoldScenario, GoldDist);
			continue;
		}

		auto CheckFloatMetric = [&](int32 ColIdx, const TCHAR* MetricLabel)
		{
			float CurVal = 0.0f;
			float GoldVal = 0.0f;
			if (!ParseFloatStrict(CurTokens[ColIdx], CurVal) || !ParseFloatStrict(GoldTokens[ColIdx], GoldVal))
			{
				bPassed = false;
				OutDiffReport += FString::Printf(TEXT("第 %d 行 [%s %s %.0fm] %s 数值非法\n"),
					i, *CurWeapon, *CurScenario, CurDist, MetricLabel);
				return;
			}
			const float Delta = FMath::Abs(CurVal - GoldVal);
			const float Allowed = FMath::Max(1e-3f, FMath::Abs(GoldVal) * SafeTol);
			if (Delta > Allowed)
			{
				bPassed = false;
				OutDiffReport += FString::Printf(TEXT("第 %d 行 [%s %s %.0fm] %s 超出容差: Cur=%.4f vs Gold=%.4f (Diff=%.4f, Limit=%.4f)\n"),
					i, *CurWeapon, *CurScenario, CurDist, MetricLabel, CurVal, GoldVal, Delta, Allowed);
			}
		};

		CheckFloatMetric(3, TEXT("TTK"));
		CheckFloatMetric(4, TEXT("ExpectedTTK_Median"));
		CheckFloatMetric(5, TEXT("ExpectedTTK_P90"));
		CheckFloatMetric(6, TEXT("PreAttackTTK"));

		// ShotsToKill (7): 精确整数校验
		int32 CurSTK = 0;
		int32 GoldSTK = 0;
		if (!ParseIntStrict(CurTokens[7], CurSTK) || !ParseIntStrict(GoldTokens[7], GoldSTK))
		{
			bPassed = false;
			OutDiffReport += FString::Printf(TEXT("第 %d 行 [%s %s %.0fm] ShotsToKill 解析失败\n"), i, *CurWeapon, *CurScenario, CurDist);
		}
		else if (CurSTK != GoldSTK)
		{
			bPassed = false;
			OutDiffReport += FString::Printf(TEXT("第 %d 行 [%s %s %.0fm] ShotsToKill 不匹配: Cur=%d vs Gold=%d\n"),
				i, *CurWeapon, *CurScenario, CurDist, CurSTK, GoldSTK);
		}

		CheckFloatMetric(8, TEXT("RawDPS"));
		CheckFloatMetric(9, TEXT("EffectiveDPS"));

		// Violation (10): 精确匹配
		const FString CurViol = CurTokens[10].TrimStartAndEnd();
		const FString GoldViol = GoldTokens[10].TrimStartAndEnd();
		if (CurViol != GoldViol)
		{
			bPassed = false;
			OutDiffReport += FString::Printf(TEXT("第 %d 行 [%s %s %.0fm] Violation 状态不匹配: Cur=%s vs Gold=%s\n"),
				i, *CurWeapon, *CurScenario, CurDist, *CurViol, *GoldViol);
		}
	}

	return bPassed;
}

FCCB_TTKComparisonResult UCCB_TTKReportCommandlet::CompareWeapons(
	const FCCB_TTKWeaponStats& BaseWeapon,
	const FCCB_TTKWeaponStats& ModWeapon,
	const FCCB_TargetScenario& Scenario,
	float DistanceMeters)
{
	const FCCB_SimTTKResult BaseSim = UCCB_SimulationLibrary::Sim_TTK(BaseWeapon, Scenario, DistanceMeters);
	const FCCB_SimTTKResult ModSim = UCCB_SimulationLibrary::Sim_TTK(ModWeapon, Scenario, DistanceMeters);

	FCCB_TTKComparisonResult Result;
	Result.BaseWeaponName = BaseWeapon.WeaponName;
	Result.ModifiedWeaponName = ModWeapon.WeaponName;
	Result.TTKDelta = ModSim.TheoreticalTTK - BaseSim.TheoreticalTTK;
	Result.ShotsToKillDelta = ModSim.ShotsToKill - BaseSim.ShotsToKill;
	Result.RawDPSDelta = ModSim.RawDPS - BaseSim.RawDPS;
	Result.EffectiveDPSDelta = ModSim.EffectiveDPS - BaseSim.EffectiveDPS;

	return Result;
}

int32 UCCB_TTKReportCommandlet::Main(const FString& Params)
{
	UE_LOG(LogCCBTTKReport, Display, TEXT("[CCB_TTKReport] 开始执行军火库 TTK 报告分析 (-run=CCB_TTKReport)..."));

	FString OutputFile;
	FParse::Value(*Params, TEXT("OutputFile="), OutputFile);

	FString GoldenFile;
	FParse::Value(*Params, TEXT("GoldenFile="), GoldenFile);

	float Tolerance = 0.05f;
	FParse::Value(*Params, TEXT("Tolerance="), Tolerance);

	const bool bUpdateGolden = FParse::Param(*Params, TEXT("UpdateGolden"));
	const bool bUseStandardArsenal = FParse::Param(*Params, TEXT("UseStandardArsenal"));

	// 组装评估场景
	TArray<TTuple<FString, FCCB_TargetScenario>> Scenarios;
	{
		FCCB_TargetScenario SDefault;
		SDefault.Health = 100.0f;
		SDefault.Armor = 0.0f;
		Scenarios.Add(MakeTuple(TEXT("StandardUnarmored"), SDefault));

		FCCB_TargetScenario SArmored;
		SArmored.Health = 100.0f;
		SArmored.Armor = 50.0f;
		SArmored.ArmorAbsorptionRatio = 0.5f;
		Scenarios.Add(MakeTuple(TEXT("HeavyArmor50"), SArmored));
	}

	const TArray<float> Distances = { 10.0f, 25.0f, 50.0f };
	TArray<FCCB_TTKWeaponStats> Arsenal = bUseStandardArsenal
		? GetStandardWeaponArsenal()
		: LoadWeaponArsenalFromAssets();
	if (Arsenal.IsEmpty())
	{
		UE_LOG(LogCCBTTKReport, Display, TEXT("[CCB_TTKReport] 未在 AssetRegistry 发现可用武器资产，回退至标准 8 把基准军火库。"));
		Arsenal = GetStandardWeaponArsenal();
	}

	// 目标带设置
	TArray<FCCB_TTKTargetBand> Bands;
	{
		FCCB_TTKTargetBand B1;
		B1.WeaponCategory = TEXT("AssaultRifle");
		B1.DistanceMeters = 25.0f;
		B1.MinAllowedTTK = 0.15f;
		B1.MaxAllowedTTK = 0.50f;
		Bands.Add(B1);
	}

	const TArray<FCCB_TTKReportEntry> Matrix = GenerateReportMatrix(Arsenal, Scenarios, Distances, Bands);
	const FString CSVContent = MatrixToCSV(Matrix);

	int32 ExitCode = 0;

	// 保存输出报告 (检查磁盘写入失败并返回退出码 1)
	if (!OutputFile.IsEmpty())
	{
		if (!FFileHelper::SaveStringToFile(CSVContent, *OutputFile))
		{
			UE_LOG(LogCCBTTKReport, Error, TEXT("[CCB_TTKReport] 报告写入失败: %s"), *OutputFile);
			return 1;
		}
		UE_LOG(LogCCBTTKReport, Display, TEXT("[CCB_TTKReport] 报告已导出至: %s"), *OutputFile);
	}

	// 目标带违规统计 -> 非零违规必须返回退出码 1
	int32 ViolationCount = 0;
	for (const FCCB_TTKReportEntry& Entry : Matrix)
	{
		if (Entry.bTargetBandViolation)
		{
			++ViolationCount;
			UE_LOG(LogCCBTTKReport, Error, TEXT("[CCB_TTKReport] 目标带违规: Weapon=%s Scenario=%s Dist=%.1fm TheoreticalTTK=%.4fs"),
				*Entry.WeaponName.ToString(), *Entry.ScenarioName, Entry.DistanceMeters, Entry.TheoreticalTTK);
		}
	}
	if (ViolationCount > 0)
	{
		UE_LOG(LogCCBTTKReport, Error, TEXT("[CCB_TTKReport] 检测到 %d 项 TTK 目标带违规！"), ViolationCount);
		ExitCode = 1;
	}

	// Golden Table 对比或更新
	if (!GoldenFile.IsEmpty())
	{
		if (bUpdateGolden)
		{
			if (!FFileHelper::SaveStringToFile(CSVContent, *GoldenFile))
			{
				UE_LOG(LogCCBTTKReport, Error, TEXT("[CCB_TTKReport] 更新 Golden Table 写入失败: %s"), *GoldenFile);
				return 1;
			}
			UE_LOG(LogCCBTTKReport, Display, TEXT("[CCB_TTKReport] 已强制更新 Golden Table: %s"), *GoldenFile);
			return ExitCode;
		}

		FString GoldenCSV;
		if (!FFileHelper::LoadFileToString(GoldenCSV, *GoldenFile))
		{
			UE_LOG(LogCCBTTKReport, Error, TEXT("[CCB_TTKReport] 无法读取 Golden Table: %s"), *GoldenFile);
			return 1;
		}

		FString DiffReport;
		if (!CompareWithGolden(CSVContent, GoldenCSV, Tolerance, DiffReport))
		{
			UE_LOG(LogCCBTTKReport, Error, TEXT("[CCB_TTKReport] TTK 偏差超出容差 (%.1f%%):\n%s"), Tolerance * 100.0f, *DiffReport);
			return 1;
		}

		UE_LOG(LogCCBTTKReport, Display, TEXT("[CCB_TTKReport] Golden Table 对比通过，全部指标在容差内！"));
	}

	return ExitCode;
}
