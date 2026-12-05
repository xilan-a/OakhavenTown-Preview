// Copyright Cooker Game. All Rights Reserved.

#include "Commandlets/CCB_ValidateCommandlet.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Data/CCB_AmmoTypeDefinition.h"
#include "Data/CCB_AttachmentDefinition.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_BallisticMaterialTable.h"
#include "Data/CCB_CombatRuleSet.h"
#include "Data/CCB_FeelProfile.h"
#include "Data/CCB_GuardProfile.h"
#include "Data/CCB_HitReactionProfile.h"
#include "Data/CCB_HitZoneProfile.h"
#include "Data/CCB_HitboxProfile.h"
#include "Data/CCB_ShotgunTypes.h"
#include "Data/CCB_StatCatalog.h"
#include "Data/CCB_ThrowableDefinition.h"
#include "Data/CCB_WeaponArchetype.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Misc/DataValidation.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Solvers/CCB_SimulationLibrary.h"
#include "Types/CCB_Tags.h"

DEFINE_LOG_CATEGORY_STATIC(LogCCBValidate, Log, All);

namespace
{
	void GatherRealMeshSockets(const UCCB_WeaponDefinition* WeaponDef, TArray<FName>& OutSockets)
	{
		if (!WeaponDef) return;
		if (!WeaponDef->AttachSocket.IsNone()) OutSockets.AddUnique(WeaponDef->AttachSocket);

		if (!WeaponDef->WorldSkeletalMesh.IsNull())
		{
			if (const USkeletalMesh* SkelMesh = WeaponDef->WorldSkeletalMesh.LoadSynchronous())
			{
				const int32 SocketCount = SkelMesh->NumSockets();
				for (int32 i = 0; i < SocketCount; ++i)
				{
					if (const USkeletalMeshSocket* Socket = SkelMesh->GetSocketByIndex(i))
					{
						if (!Socket->SocketName.IsNone()) OutSockets.AddUnique(Socket->SocketName);
					}
				}
			}
		}

		if (!WeaponDef->WorldStaticMesh.IsNull())
		{
			if (const UStaticMesh* StaticMesh = WeaponDef->WorldStaticMesh.LoadSynchronous())
			{
				for (const TObjectPtr<UStaticMeshSocket>& Socket : StaticMesh->Sockets)
				{
					if (Socket && !Socket->SocketName.IsNone()) OutSockets.AddUnique(Socket->SocketName);
				}
			}
		}
	}

	void CollectEditorDataValidationIssues(const UObject* Asset, const FString& AssetPath, TArray<FCCB_ValidationIssue>& OutIssues)
	{
#if WITH_EDITOR
		if (!Asset) return;
		FDataValidationContext ValidationContext;
		const EDataValidationResult Result = Asset->IsDataValid(ValidationContext);
		for (const FDataValidationContext::FIssue& NativeIssue : ValidationContext.GetIssues())
		{
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_DATA");
			Issue.AssetPath = AssetPath;
			Issue.Message = NativeIssue.Message.ToString();
			Issue.FixSuggestion = TEXT("请修复该数据资产中 IsDataValid 报告的无效属性配置。");
			Issue.Severity = (NativeIssue.Severity == EMessageSeverity::Error)
				? ECCB_ValidationSeverity::Error
				: ECCB_ValidationSeverity::Warning;
			OutIssues.Add(Issue);
		}
		if (Result == EDataValidationResult::Invalid && ValidationContext.GetNumErrors() == 0)
		{
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_DATA");
			Issue.Severity = ECCB_ValidationSeverity::Error;
			Issue.AssetPath = AssetPath;
			Issue.Message = TEXT("资产 IsDataValid 返回 Invalid。");
			Issue.FixSuggestion = TEXT("请检查资产内容并在编辑器中重新校验。");
			OutIssues.Add(Issue);
		}
#else
		(void)Asset;
		(void)AssetPath;
		(void)OutIssues;
#endif
	}

	void ParseSuppressionsParam(const FString& Params, TSet<FString>& OutSuppressions)
	{
		FString SuppressionsArg;
		if (!FParse::Value(*Params, TEXT("Suppressions="), SuppressionsArg) || SuppressionsArg.IsEmpty()) return;

		FString FileContent;
		if (FFileHelper::LoadFileToString(FileContent, *SuppressionsArg))
		{
			TArray<FString> Lines;
			FileContent.ParseIntoArrayLines(Lines);
			for (FString Line : Lines)
			{
				Line.TrimStartAndEndInline();
				if (Line.IsEmpty() || Line.StartsWith(TEXT("#")) || Line.StartsWith(TEXT("//"))) continue;
				OutSuppressions.Add(Line);
			}
			return;
		}

		TArray<FString> Entries;
		SuppressionsArg.ParseIntoArray(Entries, TEXT(","), true);
		for (FString Entry : Entries)
		{
			Entry.TrimStartAndEndInline();
			if (!Entry.IsEmpty()) OutSuppressions.Add(Entry);
		}
	}
}

UCCB_ValidateCommandlet::UCCB_ValidateCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UCCB_ValidateCommandlet::RunValidationBatch(
	const TArray<FCCB_ValidationIssue>& InIssues,
	const TSet<FString>& InSuppressions,
	FString& OutReportSummary)
{
	TArray<FCCB_ValidationIssue> ProcessedIssues = InIssues;
	UCCB_AssetValidator::ApplySuppression(ProcessedIssues, InSuppressions);

	const int32 TotalIssues = ProcessedIssues.Num();
	const int32 ActiveErrors = UCCB_AssetValidator::CountActiveErrors(ProcessedIssues);
	int32 SuppressedCount = 0;
	int32 WarningCount = 0;

	for (const FCCB_ValidationIssue& Issue : ProcessedIssues)
	{
		if (Issue.bSuppressed) SuppressedCount++;
		else if (Issue.Severity == ECCB_ValidationSeverity::Warning) WarningCount++;
	}

	OutReportSummary = FString::Printf(
		TEXT("CCB_Validate Summary: Total=%d, ActiveErrors=%d, Warnings=%d, Suppressed=%d"),
		TotalIssues, ActiveErrors, WarningCount, SuppressedCount);

	return (ActiveErrors > 0) ? 1 : 0;
}

int32 UCCB_ValidateCommandlet::Main(const FString& Params)
{
	UE_LOG(LogCCBValidate, Display, TEXT("Starting CCB_Validate Commandlet (-run=CCB_Validate)..."));

	TArray<FCCB_ValidationIssue> AllIssues;
	TSet<FString> Suppressions;
	ParseSuppressionsParam(Params, Suppressions);

	FString ReportOutPath;
	FParse::Value(*Params, TEXT("ReportOut="), ReportOutPath);

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
	AssetRegistry.SearchAllAssets(/*bSynchronousSearch=*/true);

	// 1. 校验所有 UCCB_WeaponDefinition 资产
	TArray<FAssetData> WeaponAssets;
	AssetRegistry.GetAssetsByClass(UCCB_WeaponDefinition::StaticClass()->GetClassPathName(), WeaponAssets, true);
	for (const FAssetData& AssetData : WeaponAssets)
	{
		const FString AssetPath = AssetData.GetObjectPathString();
		const UCCB_WeaponDefinition* WeaponDef = Cast<UCCB_WeaponDefinition>(AssetData.GetAsset());
		if (!WeaponDef)
		{
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_LOAD");
			Issue.Severity = ECCB_ValidationSeverity::Error;
			Issue.AssetPath = AssetPath;
			Issue.Message = TEXT("无法加载 UCCB_WeaponDefinition 资产。");
			Issue.FixSuggestion = TEXT("请检查资产是否损坏或存在失效重定向。");
			AllIssues.Add(Issue);
			continue;
		}

		CollectEditorDataValidationIssues(WeaponDef, AssetPath, AllIssues);

		FCCB_WeaponDoDInput DoDInput;
		DoDInput.AssetPath = AssetPath;
		DoDInput.CategoryTag = WeaponDef->WeaponTag;
		GatherRealMeshSockets(WeaponDef, DoDInput.AvailableSockets);

		// 透传原始操控耗时，绝不注入合成合法默认值掩盖非法资产
		const FCCB_WeaponHandlingConfiguration Handling = WeaponDef->GetResolvedHandlingConfiguration();
		DoDInput.FallbackEquipDuration = Handling.AimInSeconds;
		DoDInput.FallbackReloadDuration = (Handling.ReloadStyle == ECCB_ReloadStyle::PerRound)
			? (Handling.ReloadStartSeconds + Handling.ReloadInsertSeconds + Handling.ReloadEndSeconds)
			: Handling.TacticalReloadSeconds;

		const bool bIsMeleeOrThrown = WeaponDef->WeaponTag.IsValid()
			&& (WeaponDef->WeaponTag.MatchesTag(CCB_Tags::Weapon_Melee)
				|| WeaponDef->WeaponTag.MatchesTag(CCB_Tags::Weapon_Thrown));

		const UCCB_AttackDefinition* PrimaryAttack = nullptr;
		for (const FCCB_AttackBinding& Binding : WeaponDef->AttackBindings)
		{
			if (Binding.AttackDefinition)
			{
				PrimaryAttack = Binding.AttackDefinition;
				break;
			}
		}

		if (!PrimaryAttack)
		{
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_W001");
			Issue.Severity = ECCB_ValidationSeverity::Error;
			Issue.AssetPath = AssetPath;
			Issue.Message = TEXT("武器 AttackBindings 为空或未指定有效的 AttackDefinition。");
			Issue.FixSuggestion = TEXT("请至少在 AttackBindings 中绑定一个有效的 UCCB_AttackDefinition。");
			AllIssues.Add(Issue);
			DoDInput.ActualTTK = -1.0f;
		}
		else
		{
			const float BaseDamage = PrimaryAttack->BaseDamage;
			const float Cooldown = PrimaryAttack->CooldownSeconds;
			const bool bValidDamageAndCooldown = FMath::IsFinite(BaseDamage) && BaseDamage > 0.0f
				&& FMath::IsFinite(Cooldown) && Cooldown > 0.0f;

			int32 Pellets = 1;
			if (const UCCB_ShotgunTargetingModule* ShotgunMod = Cast<UCCB_ShotgunTargetingModule>(PrimaryAttack->TargetingModule))
			{
				Pellets = ShotgunMod->PelletCount;
			}

			const float RawRPM = bValidDamageAndCooldown ? (60.0f / Cooldown) : -1.0f;

			// 校验枪械基础参数与开火模式
			if (!bIsMeleeOrThrown)
			{
				TArray<ECCB_FireModeType> Modes;
				ECCB_FireModeType DefaultMode = ECCB_FireModeType::Semi;
				if (WeaponDef->Archetype && WeaponDef->Archetype->FireModeConfigurations.Num() > 0)
				{
					DefaultMode = WeaponDef->Archetype->FireModeConfigurations[0].ModeType;
					for (const FCCB_FireModeConfig& ModeCfg : WeaponDef->Archetype->FireModeConfigurations)
					{
						Modes.AddUnique(ModeCfg.ModeType);
					}
				}
				else
				{
					DefaultMode = PrimaryAttack->bSupportsHeldInput ? ECCB_FireModeType::Auto : ECCB_FireModeType::Semi;
					Modes.Add(DefaultMode);
				}

				const FName ResolvedMuzzleSocket = DoDInput.AvailableSockets.Contains(FName(TEXT("Muzzle")))
					? FName(TEXT("Muzzle"))
					: NAME_None;

				UCCB_AssetValidator::ValidateWeaponParams(
					AssetPath, RawRPM, Pellets, 30, ResolvedMuzzleSocket, Modes, DefaultMode, AllIssues);
			}

			// 校验命中扫描衰减曲线
			if (const UCCB_HitscanTargetingModule* HitscanMod = Cast<UCCB_HitscanTargetingModule>(PrimaryAttack->TargetingModule))
			{
				if (HitscanMod->DamageFalloffEndDistance > 0.0f || HitscanMod->DamageFalloffStartDistance > 0.0f)
				{
					TArray<TPair<float, float>> FalloffPairs;
					FalloffPairs.Emplace(HitscanMod->DamageFalloffStartDistance / 100.0f, 1.0f);
					FalloffPairs.Emplace(HitscanMod->DamageFalloffEndDistance / 100.0f, HitscanMod->MinimumDamageScale);
					UCCB_AssetValidator::ValidateFalloffPoints(AssetPath, FalloffPairs, AllIssues);
				}
			}

			if (!bValidDamageAndCooldown)
			{
				FCCB_ValidationIssue Issue;
				Issue.RuleId = TEXT("CCB_VAL_W001");
				Issue.Severity = ECCB_ValidationSeverity::Error;
				Issue.AssetPath = AssetPath;
				Issue.Message = FString::Printf(TEXT("主攻击 BaseDamage (%.2f) 或 CooldownSeconds (%.4f) 非法。"), BaseDamage, Cooldown);
				Issue.FixSuggestion = TEXT("请在 UCCB_AttackDefinition 中配置有限正数的 BaseDamage 与 CooldownSeconds。");
				AllIssues.Add(Issue);
				DoDInput.ActualTTK = -1.0f;
			}
			else
			{
				FCCB_TTKWeaponStats Stats;
				Stats.WeaponName = WeaponDef->WeaponTag.GetTagName();
				Stats.BaseDamage = BaseDamage;
				Stats.RoundsPerMinute = RawRPM;
				Stats.PelletsPerShot = FMath::Max(1, Pellets);
				Stats.HeadshotMultiplier = 2.0f;
				Stats.MagazineCapacity = 30;
				Stats.ReloadTimeSeconds = FMath::Max(0.1f, DoDInput.FallbackReloadDuration);

				FCCB_TTKTargetScenario Scenario;
				Scenario.TargetHealth = 100.0f;
				Scenario.HeadshotRatio = 0.0f;
				Scenario.AccuracyRatio = 1.0f;
				const FCCB_TTKResult TTKRes = UCCB_TTKCalculator::CalculateTTK(Stats, Scenario);
				DoDInput.ActualTTK = (FMath::IsFinite(TTKRes.TimeToKillSeconds) && TTKRes.ShotsToKill > 0)
					? TTKRes.TimeToKillSeconds
					: -1.0f;
			}
		}

		UCCB_AssetValidator::ValidateWeaponDoD(DoDInput, AllIssues);
	}

	// 2. 校验 UCCB_WeaponArchetype 衰减配置与原生校验
	TArray<FAssetData> ArchetypeAssets;
	AssetRegistry.GetAssetsByClass(UCCB_WeaponArchetype::StaticClass()->GetClassPathName(), ArchetypeAssets, true);
	for (const FAssetData& AssetData : ArchetypeAssets)
	{
		const FString AssetPath = AssetData.GetObjectPathString();
		if (const UCCB_WeaponArchetype* Archetype = Cast<UCCB_WeaponArchetype>(AssetData.GetAsset()))
		{
			CollectEditorDataValidationIssues(Archetype, AssetPath, AllIssues);
			TArray<TPair<float, float>> FalloffPairs;
			FalloffPairs.Emplace(Archetype->DefaultDamageRangeStartMeters, 1.0f);
			FalloffPairs.Emplace(Archetype->DefaultDamageRangeEndMeters, Archetype->DefaultMinDamageScale);
			UCCB_AssetValidator::ValidateFalloffPoints(AssetPath, FalloffPairs, AllIssues);
		}
	}

	// 3. 校验 UCCB_HitZoneProfile 头部映射与优先级仲裁
	TArray<FAssetData> HitZoneAssets;
	AssetRegistry.GetAssetsByClass(UCCB_HitZoneProfile::StaticClass()->GetClassPathName(), HitZoneAssets, true);
	for (const FAssetData& AssetData : HitZoneAssets)
	{
		const FString AssetPath = AssetData.GetObjectPathString();
		if (const UCCB_HitZoneProfile* HitZoneProfile = Cast<UCCB_HitZoneProfile>(AssetData.GetAsset()))
		{
			CollectEditorDataValidationIssues(HitZoneProfile, AssetPath, AllIssues);
			bool bHasHeadZone = false;
			TSet<int32> SeenPriorities;
			bool bHasDistinctPriorities = true;
			for (const FCCB_HitZoneEntry& Entry : HitZoneProfile->ZoneEntries)
			{
				if (Entry.ZoneTag.MatchesTag(CCB_CoreTags::Zone_Head) || Entry.ZoneTag.MatchesTag(CCB_Tags::HitRegion_Head))
				{
					bHasHeadZone = true;
				}
				SeenPriorities.Add(Entry.Priority);
			}
			if (HitZoneProfile->ZoneEntries.Num() > 1 && SeenPriorities.Num() <= 1)
			{
				bHasDistinctPriorities = false;
			}
			UCCB_AssetValidator::ValidateHitZoneSetup(AssetPath, bHasHeadZone, bHasDistinctPriorities, AllIssues);
		}
	}

	// 4. 校验 UCCB_AttachmentDefinition 互斥/依赖自洽与原生校验
	TArray<FAssetData> AttachmentAssets;
	AssetRegistry.GetAssetsByClass(UCCB_AttachmentDefinition::StaticClass()->GetClassPathName(), AttachmentAssets, true);
	for (const FAssetData& AssetData : AttachmentAssets)
	{
		const FString AssetPath = AssetData.GetObjectPathString();
		if (const UCCB_AttachmentDefinition* Attachment = Cast<UCCB_AttachmentDefinition>(AssetData.GetAsset()))
		{
			CollectEditorDataValidationIssues(Attachment, AssetPath, AllIssues);
			if (Attachment->AttachmentTag.IsValid())
			{
				const FName SelfName = Attachment->AttachmentTag.GetTagName();
				TArray<FName> SelfSelected = { SelfName };
				TArray<TPair<FName, FName>> IncompatiblePairs;
				for (const FGameplayTag& IncompatTag : Attachment->IncompatibleAttachmentTags)
				{
					IncompatiblePairs.Emplace(SelfName, IncompatTag.GetTagName());
				}
				TArray<TPair<FName, FName>> SelfDeps;
				for (const FGameplayTag& ReqTag : Attachment->RequiredAttachmentTags)
				{
					if (ReqTag.MatchesTagExact(Attachment->AttachmentTag))
					{
						SelfDeps.Emplace(SelfName, FName(TEXT("__SelfDependencyCycle__")));
					}
				}
				UCCB_AssetValidator::ValidateAttachments(AssetPath, SelfSelected, IncompatiblePairs, AllIssues, SelfDeps);
			}
		}
	}

	// 5. 校验其余全部 CoreCombat 数据资产类
	const TArray<UClass*> OtherAssetClasses = {
		UCCB_AttackDefinition::StaticClass(),
		UCCB_AmmoTypeDefinition::StaticClass(),
		UCCB_BallisticMaterialTable::StaticClass(),
		UCCB_CombatRuleSet::StaticClass(),
		UCCB_FeelProfile::StaticClass(),
		UCCB_GuardProfile::StaticClass(),
		UCCB_HitReactionProfile::StaticClass(),
		UCCB_HitboxProfile::StaticClass(),
		UCCB_ShotgunPatternAsset::StaticClass(),
		UCCB_StatCatalog::StaticClass(),
		UCCB_ThrowableDefinition::StaticClass()
	};

	for (UClass* AssetClass : OtherAssetClasses)
	{
		if (!AssetClass) continue;
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssetsByClass(AssetClass->GetClassPathName(), Assets, true);
		for (const FAssetData& AssetData : Assets)
		{
			const FString AssetPath = AssetData.GetObjectPathString();
			if (const UObject* LoadedObj = AssetData.GetAsset())
			{
				CollectEditorDataValidationIssues(LoadedObj, AssetPath, AllIssues);
			}
		}
	}

	FString Summary;
	int32 ExitCode = RunValidationBatch(AllIssues, Suppressions, Summary);

	if (!ReportOutPath.IsEmpty())
	{
		TArray<FCCB_ValidationIssue> ProcessedIssues = AllIssues;
		UCCB_AssetValidator::ApplySuppression(ProcessedIssues, Suppressions);

		FString ReportBody = Summary + TEXT("\n");
		for (const FCCB_ValidationIssue& Issue : ProcessedIssues)
		{
			const TCHAR* SevStr = (Issue.Severity == ECCB_ValidationSeverity::Error)
				? TEXT("ERROR")
				: (Issue.Severity == ECCB_ValidationSeverity::Warning ? TEXT("WARN") : TEXT("INFO"));
			ReportBody += FString::Printf(TEXT("[%s]%s %s | %s | %s\n"),
				SevStr,
				Issue.bSuppressed ? TEXT("[SUPPRESSED]") : TEXT(""),
				*Issue.RuleId,
				*Issue.AssetPath,
				*Issue.Message);
		}
		if (!FFileHelper::SaveStringToFile(ReportBody, *ReportOutPath))
		{
			UE_LOG(LogCCBValidate, Error, TEXT("Failed to write validation report to: %s"), *ReportOutPath);
			ExitCode = 1;
		}
		else
		{
			UE_LOG(LogCCBValidate, Display, TEXT("Validation report exported to: %s"), *ReportOutPath);
		}
	}

	UE_LOG(LogCCBValidate, Display, TEXT("%s (ExitCode=%d)"), *Summary, ExitCode);
	return ExitCode;
}
