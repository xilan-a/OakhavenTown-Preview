#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Workbench/CGAS_CharacterClassInfoEditorToolkit.h"
#include "Workbench/CGAS_CharacterClassInfoDiff.h"
#include "Workbench/CGAS_CharacterPresetTemplates.h"
#include "Workbench/SCGAS_ClassInfoDiffViewer.h"
#include "Workbench/SCGAS_CharacterWorkbench.h"
#include "Workbench/SCGAS_CharacterViewport.h"
#include "Workbench/SCGAS_PresetPickerDlg.h"
#include "CoreGASEditor.h"
#include "Workbench/CGAS_CharacterEditorSectionProvider.h"
#include "Workbench/CGAS_CharacterClassInfoFactory.h"
#include "Misc/DataValidation.h"
#include "Misc/ScopeExit.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Solvers/SGAS_SimCore.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Data/SGAS_TagRegistry.h"
#include "Types/CGAS_Tags.h"
#include "Types/SGAS_ThresholdTypes.h"
#include "Localization/CGAS_EditorLoc.h"
#include "Workbench/CGAS_EditorStyle.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Components/SGAS_NPCComponent.h"
#include "Workbench/SSGAS_TagBitGrid.h"
#include "Solvers/CGAS_StateTreePromotionLibrary.h"
#include "Modules/CGAS_CharacterInitializer.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Actors/SGAS_NPCPawn.h"
#include "Components/SphereComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "AbilitySystemComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/Children.h"
#include "Layout/Geometry.h"
#include "NativeGameplayTags.h"
#include "Misc/Guid.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableViewBase.h"

namespace CGAS_EditorTestUtils
{
	struct FEditorTestWorldGuard
	{
		UWorld* World = nullptr;

		explicit FEditorTestWorldGuard(EWorldType::Type InWorldType = EWorldType::Game, const TCHAR* InNamePrefix = TEXT("CGAS_EditorTestWorld"))
		{
			const FName UniqueName(*FString::Printf(TEXT("%s_%s"), InNamePrefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
			World = UWorld::CreateWorld(InWorldType, false, UniqueName);
		}

		~FEditorTestWorldGuard()
		{
			if (!World) return;
			World->DestroyWorld(false);
			World = nullptr;
		}

		UWorld* Get() const { return World; }
		bool IsValid() const { return World != nullptr; }

		FEditorTestWorldGuard(const FEditorTestWorldGuard&) = delete;
		FEditorTestWorldGuard& operator=(const FEditorTestWorldGuard&) = delete;
	};

	static UPackage* MakeUniqueTransientPackage(const TCHAR* Prefix)
	{
		const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		return CreatePackage(*FString::Printf(TEXT("/Engine/Transient/%s_%s"), Prefix, *TestId));
	}

	static TSharedPtr<STableViewBase> FindFirstTableView(const TSharedRef<SWidget>& Widget)
	{
		if (Widget->IsTableView()) return StaticCastSharedRef<STableViewBase>(Widget);

		FChildren* Children = Widget->GetChildren();
		if (!Children) return nullptr;

		const int32 NumChildren = Children->Num();
		for (int32 Idx = 0; Idx < NumChildren; ++Idx)
		{
			if (TSharedPtr<STableViewBase> Found = FindFirstTableView(Children->GetChildAt(Idx))) return Found;
		}
		return nullptr;
	}

	static int32 CountNonEmptyTextBlocks(const TSharedRef<SWidget>& Widget)
	{
		int32 Count = 0;
		if (Widget->GetType() == FName(TEXT("STextBlock")))
		{
			const TSharedRef<STextBlock> TextBlock = StaticCastSharedRef<STextBlock>(Widget);
			if (!TextBlock->GetText().IsEmptyOrWhitespace()) ++Count;
		}

		FChildren* Children = Widget->GetChildren();
		if (!Children) return Count;

		const int32 NumChildren = Children->Num();
		for (int32 Idx = 0; Idx < NumChildren; ++Idx)
		{
			Count += CountNonEmptyTextBlocks(Children->GetChildAt(Idx));
		}
		return Count;
	}

	static bool HasMatchingDescendantText(const TSharedRef<SWidget>& Widget, const FString& SubstringA, const FString& SubstringB)
	{
		if (Widget->GetType() == FName(TEXT("STextBlock")))
		{
			const FString TextStr = StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString();
			if (TextStr.Contains(SubstringA, ESearchCase::IgnoreCase) || TextStr.Contains(SubstringB, ESearchCase::IgnoreCase)) return true;
		}

		FChildren* Children = Widget->GetChildren();
		if (!Children) return false;

		const int32 NumChildren = Children->Num();
		for (int32 Idx = 0; Idx < NumChildren; ++Idx)
		{
			if (HasMatchingDescendantText(Children->GetChildAt(Idx), SubstringA, SubstringB)) return true;
		}
		return false;
	}

	static TSharedPtr<SButton> FindButtonByLabelSubstrings(const TSharedRef<SWidget>& Widget, const FString& SubstringA, const FString& SubstringB)
	{
		if (Widget->GetType() == FName(TEXT("SButton")))
		{
			if (HasMatchingDescendantText(Widget, SubstringA, SubstringB)) return StaticCastSharedRef<SButton>(Widget);
		}

		FChildren* Children = Widget->GetChildren();
		if (!Children) return nullptr;

		const int32 NumChildren = Children->Num();
		for (int32 Idx = 0; Idx < NumChildren; ++Idx)
		{
			if (TSharedPtr<SButton> Found = FindButtonByLabelSubstrings(Children->GetChildAt(Idx), SubstringA, SubstringB)) return Found;
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterWorkbenchSaveablesTest,
	"CoreGAS.Editor.CharacterWorkbench.SaveableObjects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterWorkbenchSaveablesTest::RunTest(
	const FString& Parameters)
{
	(void)Parameters;
	UPackage* PrimaryPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_Character"));
	UPackage* RegistryPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_Registry"));
	UCGAS_CharacterClassInfo* Primary =
		NewObject<UCGAS_CharacterClassInfo>(
			PrimaryPackage, TEXT("Character"), RF_Public | RF_Standalone);
	USGAS_StatRegistry* Registry = NewObject<USGAS_StatRegistry>(
		RegistryPackage, TEXT("Registry"), RF_Public | RF_Standalone);
	ON_SCOPE_EXIT
	{
		if (Primary)
		{
			Primary->ClearFlags(RF_Public | RF_Standalone);
			Primary->MarkAsGarbage();
		}
		if (Registry)
		{
			Registry->ClearFlags(RF_Public | RF_Standalone);
			Registry->MarkAsGarbage();
		}
	};
	if (!TestNotNull(TEXT("Primary CharacterClassInfo"), Primary) || !TestNotNull(TEXT("Auxiliary StatRegistry"), Registry)) return false;

	FCGAS_CharacterClassInfoEditorToolkit Toolkit;
	Toolkit.SetPrimaryEditingObjectForTests(Primary);
	Toolkit.TrackEditingObject(Registry);
	Toolkit.TrackEditingObject(Registry);
	Toolkit.TrackEditingObject(nullptr);

	TestEqual(TEXT("Auxiliary asset is tracked once"),
		Toolkit.GetAuxiliaryEditingObjectCountForTests(), 1);
	TArray<UObject*> SaveableObjects;
	Toolkit.GetSaveableObjects(SaveableObjects);
	TestTrue(TEXT("Primary ClassInfo is saveable"),
		SaveableObjects.Contains(Primary));
	TestTrue(TEXT("Inline-edited StatRegistry participates in Ctrl+S"),
		SaveableObjects.Contains(Registry));
	return true;
}

// -----------------------------------------------------------------------------
// Test 2: Verify Common Editor Localization and Slate Style Access (WP2.6)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_EditorLocAndStyleTest,
	"CoreGAS.Editor.Common.LanguageSwitchAndStyleAccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_EditorLocAndStyleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证公共 Slate 样式访问与注册画刷/色板合法性（无恒真短路）
	const ISlateStyle& Style = FCGAS_EditorStyle::Get();
	TestEqual(TEXT("Editor style registered and has style name"), FCGAS_EditorStyle::GetStyleSetName(), FName(TEXT("CoreGASEditorStyle")));
	TestEqual(TEXT("ISlateStyle instance reports CoreGASEditorStyle"), Style.GetStyleSetName(), FName(TEXT("CoreGASEditorStyle")));

	const FSlateBrush* CardBrush = Style.GetOptionalBrush(TEXT("CoreGAS.CardBackground"), nullptr, nullptr);
	const FSlateBrush* AccentBrush = Style.GetOptionalBrush(TEXT("CoreGAS.Accent"), nullptr, nullptr);
	const FSlateBrush* WarningBrush = Style.GetOptionalBrush(TEXT("CoreGAS.Warning"), nullptr, nullptr);
	const FSlateBrush* SuccessBrush = Style.GetOptionalBrush(TEXT("CoreGAS.Success"), nullptr, nullptr);
	TestNotNull(TEXT("CoreGAS.CardBackground brush is registered"), CardBrush);
	TestNotNull(TEXT("CoreGAS.Accent brush is registered"), AccentBrush);
	TestNotNull(TEXT("CoreGAS.Warning brush is registered"), WarningBrush);
	TestNotNull(TEXT("CoreGAS.Success brush is registered"), SuccessBrush);
	TestNull(TEXT("Unknown style brush returns null"), Style.GetOptionalBrush(TEXT("CoreGAS.NonExistentBrush"), nullptr, nullptr));

	if (CardBrush) TestTrue(TEXT("CardBackground brush tint matches palette"), CardBrush->TintColor.GetSpecifiedColor().Equals(FCGAS_EditorStyle::GetCardBackgroundColor()));
	if (AccentBrush) TestTrue(TEXT("Accent brush tint matches palette"), AccentBrush->TintColor.GetSpecifiedColor().Equals(FCGAS_EditorStyle::GetAccentColor()));
	if (WarningBrush) TestTrue(TEXT("Warning brush tint matches palette"), WarningBrush->TintColor.GetSpecifiedColor().Equals(FCGAS_EditorStyle::GetWarningColor()));
	if (SuccessBrush) TestTrue(TEXT("Success brush tint matches palette"), SuccessBrush->TintColor.GetSpecifiedColor().Equals(FCGAS_EditorStyle::GetSuccessColor()));

	TestTrue(TEXT("Accent color alpha is valid"), FCGAS_EditorStyle::GetAccentColor().A > 0.f);
	TestTrue(TEXT("Success color alpha is valid"), FCGAS_EditorStyle::GetSuccessColor().A > 0.f);
	TestTrue(TEXT("Warning color alpha is valid"), FCGAS_EditorStyle::GetWarningColor().A > 0.f);
	TestTrue(TEXT("Card background color alpha is valid"), FCGAS_EditorStyle::GetCardBackgroundColor().A > 0.f);

	// 2. 验证本地化初始化与语言切换（RAII 兜底解绑并恢复原语言）
	FCGAS_EditorLoc::InitializeIfNeeded();
	const ECGAS_EditorLanguage OriginalLang = FCGAS_EditorLoc::GetCurrentLanguage();

	bool bDelegateFired = false;
	FDelegateHandle Handle = FCGAS_EditorLoc::OnLanguageChanged.AddLambda([&bDelegateFired]()
	{
		bDelegateFired = true;
	});
	ON_SCOPE_EXIT
	{
		FCGAS_EditorLoc::OnLanguageChanged.Remove(Handle);
		FCGAS_EditorLoc::SetLanguage(OriginalLang);
	};

	// 切换到中文
	FCGAS_EditorLoc::SetLanguage(ECGAS_EditorLanguage::Chinese);
	TestTrue(TEXT("Language change delegate fired"), bDelegateFired);
	TestTrue(TEXT("ShouldUseChinese returns true"), FCGAS_EditorLoc::ShouldUseChinese());

	const FText ZhText = FCGAS_EditorLoc::GetText(FName(TEXT("Nav_Overview")), INVTEXT("Overview"));
	TestFalse(TEXT("Localized text is not empty"), ZhText.IsEmpty());

	// 切换到英文
	bDelegateFired = false;
	FCGAS_EditorLoc::SetLanguage(ECGAS_EditorLanguage::English);
	TestTrue(TEXT("Language change delegate fired on EN switch"), bDelegateFired);
	TestFalse(TEXT("ShouldUseChinese returns false"), FCGAS_EditorLoc::ShouldUseChinese());

	return true;
}

// -----------------------------------------------------------------------------
// Test 3: Verify Workbench Section Filtering for Schema V2 (WP-4.1)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterWorkbenchSectionFilteringTest,
	"CoreGAS.Editor.CharacterWorkbench.SectionFiltering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterWorkbenchSectionFilteringTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证 FullGAS 模式下的分区可见性
	const TArray<FName> FullSections = SCGAS_CharacterWorkbench::GetVisibleSectionIdsForMode(
		ECGAS_CharacterRuntimeMode::FullGAS);

	TestTrue(TEXT("FullGAS mode contains Overview"), FullSections.Contains(TEXT("Overview")));
	TestTrue(TEXT("FullGAS mode contains GASAttributes"), FullSections.Contains(TEXT("GASAttributes")));
	TestTrue(TEXT("FullGAS mode contains Abilities"), FullSections.Contains(TEXT("Abilities")));
	TestTrue(TEXT("FullGAS mode contains Advanced"), FullSections.Contains(TEXT("Advanced")));

	TestFalse(TEXT("FullGAS mode must NOT contain SimStats"), FullSections.Contains(TEXT("SimStats")));
	TestFalse(TEXT("FullGAS mode must NOT contain SimTags"), FullSections.Contains(TEXT("SimTags")));
	TestFalse(TEXT("FullGAS mode must NOT contain SimPreview"), FullSections.Contains(TEXT("SimPreview")));

	// 2. 验证 SimulatedNPC 模式下的分区可见性
	const TArray<FName> SimSections = SCGAS_CharacterWorkbench::GetVisibleSectionIdsForMode(
		ECGAS_CharacterRuntimeMode::SimulatedNPC);

	TestTrue(TEXT("SimulatedNPC mode contains Overview"), SimSections.Contains(TEXT("Overview")));
	TestTrue(TEXT("SimulatedNPC mode contains SimStats"), SimSections.Contains(TEXT("SimStats")));
	TestTrue(TEXT("SimulatedNPC mode contains SimTags"), SimSections.Contains(TEXT("SimTags")));
	TestTrue(TEXT("SimulatedNPC mode contains SimPreview"), SimSections.Contains(TEXT("SimPreview")));
	TestTrue(TEXT("SimulatedNPC mode contains Advanced"), SimSections.Contains(TEXT("Advanced")));

	TestFalse(TEXT("SimulatedNPC mode must NOT contain GASAttributes"), SimSections.Contains(TEXT("GASAttributes")));
	TestFalse(TEXT("SimulatedNPC mode must NOT contain Abilities"), SimSections.Contains(TEXT("Abilities")));

	return true;
}

// -----------------------------------------------------------------------------
// Test 4: Verify Mode Switch and Data Reset for Schema V2 (WP-4.1)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterWorkbenchModeSwitchResetTest,
	"CoreGAS.Editor.CharacterWorkbench.ModeSwitchReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterWorkbenchModeSwitchResetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_ResetTest"));
	UCGAS_CharacterClassInfo* ClassInfo = NewObject<UCGAS_CharacterClassInfo>(
		TestPackage, TEXT("TestClassInfo"), RF_Transient);
	ON_SCOPE_EXIT
	{
		if (ClassInfo) ClassInfo->MarkAsGarbage();
	};

	if (!TestNotNull(TEXT("ClassInfo created"), ClassInfo)) return false;

	// 1. 初始化为 FullGAS 并构造一些数据
	UCGAS_FullProfile* FullProfile = ClassInfo->GetOrCreateFullProfile();
	if (!TestNotNull(TEXT("FullProfile created"), FullProfile)) return false;
	FCGAS_InitialAttributeOverride OverrideEntry;
	OverrideEntry.Attribute = UCGAS_AttributeSet::GetHealthAttribute();
	OverrideEntry.InitialValue = FScalableFloat(150.f);
	FullProfile->InitialAttributeOverrides.Add(OverrideEntry);
	TestTrue(TEXT("FullProfile InitialAttributeOverrides populated"), FullProfile->InitialAttributeOverrides.Num() > 0);

	// 2. 执行切换到 SimulatedNPC 模式并重置数据
	ClassInfo->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);

	TestTrue(TEXT("RuntimeMode switched to SimulatedNPC"), ClassInfo->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::SimulatedNPC);
	TestNull(TEXT("FullProfile discarded"), ClassInfo->GetFullProfile());
	TestNotNull(TEXT("SimProfile created"), ClassInfo->GetSimProfile());

	// 3. 执行切换回 FullGAS 模式并重置数据
	ClassInfo->ResetProfileForMode(ECGAS_CharacterRuntimeMode::FullGAS);

	TestTrue(TEXT("RuntimeMode switched back to FullGAS"), ClassInfo->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::FullGAS);
	TestNull(TEXT("SimProfile discarded"), ClassInfo->GetSimProfile());
	UCGAS_FullProfile* RestoredFull = ClassInfo->GetFullProfile();
	if (!TestNotNull(TEXT("New FullProfile created"), RestoredFull)) return false;
	TestTrue(TEXT("Default attribute sets initialized"), RestoredFull->AttributeSets.Num() >= 4);

	return true;
}

// -----------------------------------------------------------------------------
// Test 5: Verify FSGAS_SimCore Step Decay and Time Advancement (WP-4.2)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SimCoreStepTest,
	"CoreGAS.Editor.SimCore.StepDecay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SimCoreStepTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* TestPackage = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/CGAS_SimStep_%s"), *TestId));
	if (!TestPackage) return false;

	USGAS_StatRegistry* StatRegistry = NewObject<USGAS_StatRegistry>(TestPackage);
	if (!TestNotNull(TEXT("StatRegistry exists"), StatRegistry)) return false;

	FSGAS_StatConfig HungerConfig;
	HungerConfig.DefaultValue = 100;
	HungerConfig.MaxValue = 255;
	HungerConfig.DecayPerMinute = -120.0f; // -120/min = -2.0 units per second
	StatRegistry->StatConfigs.Add(ESGAS_Stat::Hunger, HungerConfig);

	FSGAS_SimSnapshot Initial;
	Initial.Timestamp = 0.0f;
	Initial.Stats.SetStat(ESGAS_Stat::Hunger, 100);

	FSGAS_SimSnapshot State = Initial;
	TArray<TObjectPtr<USGAS_StatThresholdRuleSet>> RuleSets;

	// 单步步进 5 秒：100 - 2.0 * 5 = 90
	FSGAS_SimCore::Step(State, 5.0f, StatRegistry, RuleSets, nullptr);
	TestEqual(TEXT("Simulated time advanced by 5s"), State.Timestamp, 5.0f);
	TestEqual(TEXT("Hunger decayed to 90"), State.Stats.GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(90));

	// 再次步进 10 秒：90 - 2.0 * 10 = 70
	FSGAS_SimCore::Step(State, 10.0f, StatRegistry, RuleSets, nullptr);
	TestEqual(TEXT("Simulated time advanced to 15s"), State.Timestamp, 15.0f);
	TestEqual(TEXT("Hunger decayed to 70"), State.Stats.GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(70));

	return true;
}

// -----------------------------------------------------------------------------
// Test 6: Verify FSGAS_SimCore Hysteresis Threshold Evaluation (WP-4.2)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SimCoreHysteresisTest,
	"CoreGAS.Editor.SimCore.HysteresisThreshold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SimCoreHysteresisTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSGAS_StatThreshold Rule;
	Rule.Stat = ESGAS_Stat::Energy;
	Rule.Comparison = ESGAS_ThresholdComparison::LessOrEqual;
	Rule.EnterThreshold = 30;
	Rule.ExitThreshold = 40;

	// 1. 初始未激活，数值 35（在 30~40 之间）：不应触发激活
	bool bActive = FSGAS_SimCore::ComputeRuleState(35, Rule, false);
	TestFalse(TEXT("Value 35 with inactive state stays inactive"), bActive);

	// 2. 数值降到 25（<= 30）：触发激活
	bActive = FSGAS_SimCore::ComputeRuleState(25, Rule, false);
	TestTrue(TEXT("Value 25 triggers activation"), bActive);

	// 3. 数值回升到 35（在 30~40 死区内，且原本已激活）：应保持激活状态
	bActive = FSGAS_SimCore::ComputeRuleState(35, Rule, true);
	TestTrue(TEXT("Value 35 within hysteresis zone keeps active"), bActive);

	// 4. 数值回升到 45（> 40 ExitThreshold）：退出激活
	bActive = FSGAS_SimCore::ComputeRuleState(45, Rule, true);
	TestFalse(TEXT("Value 45 exceeds exit threshold and deactivates"), bActive);

	return true;
}

// -----------------------------------------------------------------------------
// Test 7: Verify FSGAS_SimCore Trajectory Simulation and Event Log (WP-4.2)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SimCoreTrajectoryTest,
	"CoreGAS.Editor.SimCore.TrajectorySimulate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SimCoreTrajectoryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* TestPackage = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/CGAS_SimTrajectory_%s"), *TestId));
	if (!TestPackage) return false;

	USGAS_StatRegistry* StatRegistry = NewObject<USGAS_StatRegistry>(TestPackage);
	USGAS_TagRegistry* TagRegistry = NewObject<USGAS_TagRegistry>(TestPackage);
	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(TestPackage);
	if (!TestNotNull(TEXT("Registry exists"), StatRegistry)
		|| !TestNotNull(TEXT("TagRegistry exists"), TagRegistry)
		|| !TestNotNull(TEXT("RuleSet exists"), RuleSet))
	{
		return false;
	}

	// 注册一个已知的状态 Tag: Sim.Trait.Brave
	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave;
	TestTrue(TEXT("Native tag Sim.Trait.Brave is valid"), BraveTag.IsValid());
	const uint8 BraveBit = 2;
	FSGAS_TagBinding Binding;
	Binding.Tag = BraveTag;
	Binding.Bit = BraveBit;
	TagRegistry->TagBindings.Empty();
	TagRegistry->TagBindings.Add(Binding);
	TagRegistry->RebuildRuntimeCache();

	FSGAS_StatConfig EnergyConfig;
	EnergyConfig.DefaultValue = 50;
	EnergyConfig.MaxValue = 100;
	EnergyConfig.DecayPerMinute = -300.0f; // -300/min = -5.0 units per second
	StatRegistry->StatConfigs.Add(ESGAS_Stat::Energy, EnergyConfig);

	// 设置规则：Energy <= 30 时赋予 BraveTag
	FSGAS_StatThreshold Rule;
	Rule.Stat = ESGAS_Stat::Energy;
	Rule.Comparison = ESGAS_ThresholdComparison::LessOrEqual;
	Rule.EnterThreshold = 30;
	Rule.ExitThreshold = 45;
	Rule.TagToApply = BraveTag;
	RuleSet->ThresholdRules.Add(Rule);

	FSGAS_SimSnapshot Initial;
	Initial.Timestamp = 0.0f;
	Initial.Stats.SetStat(ESGAS_Stat::Energy, 50);

	TArray<TObjectPtr<USGAS_StatThresholdRuleSet>> RuleSets;
	RuleSets.Add(RuleSet);

	// 离线模拟推演 10 秒，每 2 秒一个快照
	const FSGAS_SimTrajectory Trajectory = FSGAS_SimCore::Simulate(
		Initial, 10.0f, 2.0f, StatRegistry, RuleSets, TagRegistry);

	TestEqual(TEXT("Total 6 snapshots (0s, 2s, 4s, 6s, 8s, 10s)"), Trajectory.Snapshots.Num(), 6);
	TestEqual(TEXT("Final simulated time is 10s"), Trajectory.Snapshots.Last().Timestamp, 10.0f);
	TestEqual(TEXT("Energy decayed to 0 at 10s"), Trajectory.Snapshots.Last().Stats.GetStat(ESGAS_Stat::Energy), static_cast<uint8>(0));

	// 验证在第 4 秒时（Energy = 50 - 5 * 4 = 30 <= 30），BraveTag 应该被激活
	if (Trajectory.Snapshots.Num() >= 3)
	{
		TestFalse(TEXT("At 2s (Energy=40) BraveTag is not active"), Trajectory.Snapshots[1].TagMask.Test(BraveBit));
		TestTrue(TEXT("At 4s (Energy=30) BraveTag is active"), Trajectory.Snapshots[2].TagMask.Test(BraveBit));
	}

	// 验证时间线事件日志成功捕获了激活事件
	int32 TotalEvents = 0;
	for (const FSGAS_SimSnapshot& Snap : Trajectory.Snapshots)
	{
		TotalEvents += Snap.TransitionEvents.Num();
	}
	TestTrue(TEXT("Timeline logged at least one event"), TotalEvents > 0);

	return true;
}

// -----------------------------------------------------------------------------
// Test 5: Verify ClassInfo Diff Checker & Visual Diff Viewer (WP-4.3)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ClassInfoDiffCheckerTest,
	"CoreGAS.Editor.DiffChecker.CompareAndDiffViewer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ClassInfoDiffCheckerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* TestPackage = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/CGAS_Diff_%s"), *TestId));

	UCGAS_CharacterClassInfo* Baseline = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("Baseline"));
	UCGAS_CharacterClassInfo* Current = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("Current"));
	if (!TestNotNull(TEXT("Baseline info exists"), Baseline) || !TestNotNull(TEXT("Current info exists"), Current))
	{
		return false;
	}

	Baseline->GetOrCreateFullProfile();
	Current->GetOrCreateFullProfile();

	// 1. 验证完全相同资产时无差异
	TArray<FCGAS_DiffEntry> IdenticalDiffs = FCGAS_ClassInfoDiffChecker::Compare(Current, Baseline);
	TestEqual(TEXT("Identical assets report 0 diffs"), IdenticalDiffs.Num(), 0);

	// 2. 修改模式：验证运行模式差异被捕获
	Current->GetOrCreateSimProfile(); // 切换为 SimulatedNPC
	TArray<FCGAS_DiffEntry> ModeDiffs = FCGAS_ClassInfoDiffChecker::Compare(Current, Baseline);
	TestTrue(TEXT("Mode difference reported"), ModeDiffs.Num() > 0);
	TestTrue(TEXT("Found RuntimeMode diff"), ModeDiffs.ContainsByPredicate([](const FCGAS_DiffEntry& E)
	{
		return E.ItemName.ToString().Contains(TEXT("RuntimeMode"));
	}));

	// 3. 同模式下的属性覆盖与配置增删对比
	Baseline->GetOrCreateSimProfile(); // 两者都为 SimulatedNPC
	USGAS_StatRegistry* StatRegistry = NewObject<USGAS_StatRegistry>(TestPackage);
	UCGAS_SimProfile* CurSim = Current->GetSimProfile();
	UCGAS_SimProfile* BaseSim = Baseline->GetSimProfile();
	CurSim->StatRegistryOverride = StatRegistry;

	// CurSim 增加一个覆盖值
	const FSGAS_StatId HungerId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger);
	CurSim->InitialStatOverrides.Add(HungerId, 75);

	// CurSim 增加一个 Tag
	const FGameplayTag TestTag = CGAS_Tags::Sim::Trait::Brave;
	CurSim->InitialTags.AddTag(TestTag);

	TArray<FCGAS_DiffEntry> SimDiffs = FCGAS_ClassInfoDiffChecker::Compare(Current, Baseline);
	TestTrue(TEXT("Sim changes detected"), SimDiffs.Num() >= 3);

	// 4. 动态晋升 (PromotionFullProfile) 差异测试
	CurSim->bSupportsPromotionToFullGAS = true;
	BaseSim->bSupportsPromotionToFullGAS = false;
	TArray<FCGAS_DiffEntry> PromotionFlagDiffs = FCGAS_ClassInfoDiffChecker::Compare(Current, Baseline);
	TestTrue(TEXT("Promotion flag diff reported"), PromotionFlagDiffs.ContainsByPredicate([](const FCGAS_DiffEntry& E)
	{
		return E.ItemName.ToString().Contains(TEXT("bSupportsPromotionToFullGAS"));
	}));

	BaseSim->bSupportsPromotionToFullGAS = true;
	CurSim->PromotionFullProfile = NewObject<UCGAS_FullProfile>(TestPackage);
	BaseSim->PromotionFullProfile = NewObject<UCGAS_FullProfile>(TestPackage);

	// CurSim 晋升配置增加能力
	FCGAS_GrantedAbility GrantedAb;
	GrantedAb.AbilityClass = TSoftClassPtr<UGameplayAbility>(FSoftObjectPath(TEXT("/Game/Test/GA_PromotionAttack.GA_PromotionAttack_C")));
	GrantedAb.InputTag = CGAS_Tags::Input::LMB;
	GrantedAb.AbilityLevel = 1;
	CurSim->PromotionFullProfile->DefaultAbilities.Add(GrantedAb);

	TArray<FCGAS_DiffEntry> PromotionProfileDiffs = FCGAS_ClassInfoDiffChecker::Compare(Current, Baseline);
	TestTrue(TEXT("Promotion profile ability diff reported"), PromotionProfileDiffs.ContainsByPredicate([](const FCGAS_DiffEntry& E)
	{
		return E.Category.ToString().Contains(TEXT("[晋升战斗]")) && E.ItemName.ToString().Contains(TEXT("GA_PromotionAttack"));
	}));

	// 4.1 测试修改晋升战斗能力的 InputTag 与 Level
	FCGAS_GrantedAbility BaseAb = GrantedAb;
	BaseAb.InputTag = CGAS_Tags::Input::RMB;
	BaseAb.AbilityLevel = 2;
	BaseSim->PromotionFullProfile->DefaultAbilities.Add(BaseAb);

	TArray<FCGAS_DiffEntry> AbilityAttrDiffs = FCGAS_ClassInfoDiffChecker::Compare(Current, Baseline);
	TestTrue(TEXT("Ability InputTag diff reported"), AbilityAttrDiffs.ContainsByPredicate([](const FCGAS_DiffEntry& E)
	{
		return E.Category.ToString().Contains(TEXT("[晋升战斗]")) && E.ItemName.ToString().Contains(TEXT("按键映射"));
	}));
	TestTrue(TEXT("Ability Level diff reported"), AbilityAttrDiffs.ContainsByPredicate([](const FCGAS_DiffEntry& E)
	{
		return E.Category.ToString().Contains(TEXT("[晋升战斗]")) && E.ItemName.ToString().Contains(TEXT("等级"));
	}));

	// 4.2 测试晋升战斗配置的 DefaultAttributes 变更
	CurSim->PromotionFullProfile->DefaultAttributes = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Game/Test/GE_PromotionStats.GE_PromotionStats_C")));
	TArray<FCGAS_DiffEntry> PromotionAttrDiffs = FCGAS_ClassInfoDiffChecker::Compare(Current, Baseline);
	TestTrue(TEXT("Promotion DefaultAttributes diff reported"), PromotionAttrDiffs.ContainsByPredicate([](const FCGAS_DiffEntry& E)
	{
		return E.Category.ToString().Contains(TEXT("[晋升战斗]")) && E.ItemName.ToString().Contains(TEXT("DefaultAttributes"));
	}));

	// 5. 验证 Diff Viewer 控件构建与刷新无崩溃
	TSharedRef<SCGAS_ClassInfoDiffViewer> DiffViewer = SNew(SCGAS_ClassInfoDiffViewer)
		.CurrentInfo(Current)
		.BaselineInfo(Baseline);

	TestEqual(TEXT("DiffViewer diff count matches checker"), DiffViewer->GetDiffCount(), PromotionAttrDiffs.Num());

	return true;
}

// -----------------------------------------------------------------------------
// Test 6: Verify Character Preset Templates & Factory Support (WP-4.4)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterPresetRegistryTests,
	"CoreGAS.Editor.PresetTemplates.RegistryAndFactory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterPresetRegistryTests::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证预设模板库注册完整性
	const TArray<FCGAS_CharacterPresetDescription>& Presets = FCGAS_CharacterPresetRegistry::GetAvailablePresets();
	TestTrue(TEXT("At least 6 built-in presets available"), Presets.Num() >= 6);

	TestNotNull(TEXT("Player_Standard found"), FCGAS_CharacterPresetRegistry::FindPreset(TEXT("Player_Standard")));
	TestNotNull(TEXT("Player_Tank found"), FCGAS_CharacterPresetRegistry::FindPreset(TEXT("Player_Tank")));
	TestNotNull(TEXT("Player_Scout found"), FCGAS_CharacterPresetRegistry::FindPreset(TEXT("Player_Scout")));
	TestNotNull(TEXT("NPC_Citizen found"), FCGAS_CharacterPresetRegistry::FindPreset(TEXT("NPC_Citizen")));
	TestNotNull(TEXT("NPC_Guard found"), FCGAS_CharacterPresetRegistry::FindPreset(TEXT("NPC_Guard")));
	TestNotNull(TEXT("NPC_WildPrey found"), FCGAS_CharacterPresetRegistry::FindPreset(TEXT("NPC_WildPrey")));

	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* TestPackage = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/CGAS_Preset_%s"), *TestId));

	// 2. 验证应用 Player_Standard 预设
	UCGAS_CharacterClassInfo* PlayerInfo = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("PlayerChar"));
	TestTrue(TEXT("Apply Player_Standard succeeded"), FCGAS_CharacterPresetRegistry::ApplyPreset(TEXT("Player_Standard"), PlayerInfo));
	TestEqual(TEXT("Player mode is FullGAS"), PlayerInfo->GetRuntimeMode(), ECGAS_CharacterRuntimeMode::FullGAS);

	UCGAS_FullProfile* FullProfile = PlayerInfo->GetFullProfile();
	if (TestNotNull(TEXT("FullProfile valid"), FullProfile))
	{
		TestEqual(TEXT("Contains 5 attribute sets"), FullProfile->AttributeSets.Num(), 5);
		TestTrue(TEXT("Contains at least 5 attribute overrides"), FullProfile->InitialAttributeOverrides.Num() >= 5);

		// 验证数据校验 100% 通过 (Valid)
		FDataValidationContext ValidationContext;
		const EDataValidationResult ValResult = PlayerInfo->IsDataValid(ValidationContext);
		TestEqual(TEXT("Standard Player passes data validation"), ValResult, EDataValidationResult::Valid);
		TestEqual(TEXT("No validation errors"), ValidationContext.GetNumErrors(), 0u);
	}

	// 3. 验证应用 Player_Tank 预设覆盖高血量（重新获取 FullProfile，避免复用旧指针）
	TestTrue(TEXT("Apply Player_Tank succeeded"), FCGAS_CharacterPresetRegistry::ApplyPreset(TEXT("Player_Tank"), PlayerInfo));
	FullProfile = PlayerInfo->GetFullProfile();
	if (TestNotNull(TEXT("Tank FullProfile valid"), FullProfile))
	{
		float HealthVal = 0.0f;
		for (const FCGAS_InitialAttributeOverride& Over : FullProfile->InitialAttributeOverrides)
		{
			if (Over.Attribute.GetName() == TEXT("Health"))
			{
				HealthVal = Over.InitialValue.GetValueAtLevel(1.0f);
				break;
			}
		}
		TestEqual(TEXT("Tank health is 350"), HealthVal, 350.0f);
	}

	// 4. 验证应用 NPC_Citizen 预设
	UCGAS_CharacterClassInfo* NPCInfo = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("NPCChar"));
	TestTrue(TEXT("Apply NPC_Citizen succeeded"), FCGAS_CharacterPresetRegistry::ApplyPreset(TEXT("NPC_Citizen"), NPCInfo));
	TestEqual(TEXT("NPC mode is SimulatedNPC"), NPCInfo->GetRuntimeMode(), ECGAS_CharacterRuntimeMode::SimulatedNPC);

	UCGAS_SimProfile* SimProfile = NPCInfo->GetSimProfile();
	if (TestNotNull(TEXT("SimProfile valid"), SimProfile))
	{
		TestTrue(TEXT("InitialStatOverrides contains Hunger"), SimProfile->InitialStatOverrides.Contains(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger)));
		TestTrue(TEXT("bAutoSimulate is enabled"), SimProfile->bAutoSimulate);
		TestTrue(TEXT("InitialTags has Sim.Identity.Villager"), SimProfile->InitialTags.HasTag(CGAS_Tags::Sim::Identity::Villager));
	}

	// 5. 验证资产工厂创建新资产并自动套用合规模板
	UCGAS_CharacterClassInfoFactory* Factory = NewObject<UCGAS_CharacterClassInfoFactory>();
	TestNotNull(TEXT("Factory created"), Factory);
	if (Factory)
	{
		UObject* CreatedObj = Factory->FactoryCreateNew(
			UCGAS_CharacterClassInfo::StaticClass(),
			TestPackage,
			TEXT("FactoryCreatedChar"),
			RF_NoFlags,
			nullptr,
			GWarn);

		UCGAS_CharacterClassInfo* FactoryAsset = Cast<UCGAS_CharacterClassInfo>(CreatedObj);
		if (TestNotNull(TEXT("Factory produced valid CharacterClassInfo"), FactoryAsset))
		{
			TestEqual(TEXT("Factory asset defaults to FullGAS"), FactoryAsset->GetRuntimeMode(), ECGAS_CharacterRuntimeMode::FullGAS);
			TestNotNull(TEXT("Factory asset has FullProfile"), FactoryAsset->GetFullProfile());
			if (FactoryAsset->GetFullProfile())
			{
				TestTrue(TEXT("Factory asset has attribute sets"), FactoryAsset->GetFullProfile()->AttributeSets.Num() > 0);
			}
		}
	}

	return true;
}

// ============================================================================
// 6. P1 运行时调试命令与 P2 64 位网格面板测试
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_DebugAndGridToolsTests,
	"CoreGAS.Editor.DebugAndGridTools.ConsoleAndBitGrid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_DebugAndGridToolsTests::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 创建测试 World 与 Subsystem（RAII 守卫确保早退零泄漏）
	CGAS_EditorTestUtils::FEditorTestWorldGuard WorldGuard(EWorldType::Game, TEXT("SimSubsystemTestWorld"));
	UWorld* World = WorldGuard.Get();
	if (!TestNotNull(TEXT("Test world created"), World)) return false;

	USGAS_SimulationSubsystem* Subsystem = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("SimulationSubsystem available"), Subsystem)) return false;

	// 2. 测试 GetAllRegisteredComponents 与注册逻辑
	AActor* DummyActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DummyActor spawned"), DummyActor)) return false;
	USGAS_NPCComponent* NPCComp = NewObject<USGAS_NPCComponent>(DummyActor, TEXT("TestNPCComp"));
	if (!TestNotNull(TEXT("TestNPCComp created"), NPCComp)) return false;
	DummyActor->AddInstanceComponent(NPCComp);
	NPCComp->RegisterComponent();

	Subsystem->RegisterComponent(NPCComp);
	ON_SCOPE_EXIT
	{
		if (Subsystem && NPCComp) Subsystem->UnregisterComponent(NPCComp);
	};
	TArray<USGAS_NPCComponent*> RegisteredComps;
	Subsystem->GetAllRegisteredComponents(RegisteredComps);
	TestTrue(TEXT("GetAllRegisteredComponents contains test component"), RegisteredComps.Contains(NPCComp));

	// 3. 测试控制台命令：TimeScale 调节与暂停
	TArray<FString> TimeScaleArgs;
	TimeScaleArgs.Add(TEXT("3.5"));
	USGAS_SimulationSubsystem::ConsoleCmd_TimeScale(TimeScaleArgs, World);
	TestEqual(TEXT("TimeDilation set to 3.5"), Subsystem->GetTimeDilation(), 3.5f);
	TestFalse(TEXT("Subsystem is not paused"), Subsystem->IsPaused());

	TimeScaleArgs[0] = TEXT("0.0");
	USGAS_SimulationSubsystem::ConsoleCmd_TimeScale(TimeScaleArgs, World);
	TestTrue(TEXT("Subsystem is paused when scale <= 0"), Subsystem->IsPaused());

	// 4. 测试控制台命令：SetStat
	TArray<FString> SetStatArgs;
	SetStatArgs.Add(DummyActor->GetName());
	SetStatArgs.Add(TEXT("Hunger"));
	SetStatArgs.Add(TEXT("180"));
	USGAS_SimulationSubsystem::ConsoleCmd_SetStat(SetStatArgs, World);
	TestEqual(TEXT("Hunger stat updated to 180"), NPCComp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(180));

	// 5. 测试控制台命令：Dump
	TArray<FString> DumpArgs;
	USGAS_SimulationSubsystem::ConsoleCmd_Dump(DumpArgs, World);

	// 6. 测试 P2：64 位网格控件 SSGAS_TagBitGrid 实例化与多状态解析
	UPackage* TestPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_GridTestPackage"));
	USGAS_TagRegistry* TagReg = NewObject<USGAS_TagRegistry>(TestPackage, TEXT("TestTagRegistry"));

	FSGAS_TagBinding B1; B1.Tag = CGAS_Tags::Sim::Stat::Hunger; B1.Bit = 3; B1.bDeprecated = false;
	FSGAS_TagBinding B2; B2.Tag = CGAS_Tags::Sim::Stat::Energy; B2.Bit = 15; B2.ExclusiveGroup = FName(TEXT("VitalGroup")); B2.bDeprecated = false;
	FSGAS_TagBinding B3; B3.Tag = CGAS_Tags::Sim::Stat::Mood; B3.Bit = 28; B3.bDeprecated = true;
	FSGAS_TagBinding B4_Conflict; B4_Conflict.Tag = CGAS_Tags::Sim::Stat::Fatigue; B4_Conflict.Bit = 3; // 重复占用 Bit 3

	TagReg->TagBindings = { B1, B2, B3, B4_Conflict };
	TagReg->RebuildRuntimeCache();

	TSharedPtr<SSGAS_TagBitGrid> GridWidget = SNew(SSGAS_TagBitGrid).Registry(TagReg);
	TestTrue(TEXT("SSGAS_TagBitGrid widget constructed successfully"), GridWidget.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_WP5_AdvancedSchedulingAndPromotionTests,
	"CoreGAS.Editor.WP5.AdvancedSchedulingAndPromotion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_WP5_AdvancedSchedulingAndPromotionTests::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 测试 WP5.2: 惰性求值 (FSGAS_StatAnchor)
	{
		FSGAS_StatAnchor Anchor;
		Anchor.BaseValue = 100.0f;
		Anchor.AnchorSimTime = 0.0;
		Anchor.RatePerMinute = -60.0f; // -1.0/s
		Anchor.MinValue = 0;
		Anchor.MaxValue = 100;

		TestEqual(TEXT("Anchor initial value at t=0"), Anchor.Evaluate(0.0), 100.0f);
		TestEqual(TEXT("Anchor decayed value at t=30s"), Anchor.Evaluate(30.0), 70.0f);
		TestEqual(TEXT("Anchor decayed value at t=60s"), Anchor.Evaluate(60.0), 40.0f);
		TestEqual(TEXT("Anchor clamped value at t=120s"), Anchor.Evaluate(120.0), 0.0f);
	}

	// 2. 测试 WP5.6: 客户端外推结构 (FSGAS_ExtrapolatedStat)
	{
		FSGAS_ExtrapolatedStat ExtrapStat;
		ExtrapStat.StatId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger);
		ExtrapStat.BaseValue = 100.0f;
		ExtrapStat.RatePerMinute = -12.0f; // -0.2/s
		ExtrapStat.ServerSimTime = 10.0;
		ExtrapStat.MaxValue = 100;

		TestEqual(TEXT("Extrapolated value at sync time t=10s"), ExtrapStat.Evaluate(10.0), 100.0f);
		TestEqual(TEXT("Extrapolated value at client time t=35s"), ExtrapStat.Evaluate(35.0), 95.0f);
		TestEqual(TEXT("Extrapolated value clamped at t=600s"), ExtrapStat.Evaluate(600.0), 0.0f);
	}

	// 3. 构建模拟世界与 NPC 测试环境（RAII 守卫确保早退零泄漏）
	CGAS_EditorTestUtils::FEditorTestWorldGuard WorldGuard(EWorldType::Game, TEXT("WP5_TestWorld"));
	UWorld* World = WorldGuard.Get();
	if (!TestNotNull(TEXT("World created"), World)) return false;

	USGAS_SimulationSubsystem* Subsystem = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Subsystem created"), Subsystem)) return false;

	AActor* DummyActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DummyActor spawned"), DummyActor)) return false;

	USGAS_NPCComponent* NPCComp = NewObject<USGAS_NPCComponent>(DummyActor, TEXT("WP5_NPCComp"));
	if (!TestNotNull(TEXT("WP5_NPCComp created"), NPCComp)) return false;
	DummyActor->AddOwnedComponent(NPCComp);
	NPCComp->RegisterComponent();

	UPackage* TestPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_WP5_Package"));
	USGAS_StatRegistry* StatReg = NewObject<USGAS_StatRegistry>(TestPackage, TEXT("WP5_StatReg"));
	FSGAS_StatConfig HungerConfig;
	HungerConfig.DisplayName = FText::FromString(TEXT("饥饿"));
	HungerConfig.DefaultValue = 100;
	HungerConfig.MaxValue = 100;
	HungerConfig.DecayPerMinute = -30.0f; // -0.5/s
	StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, HungerConfig);
	NPCComp->StatRegistry = StatReg;
	NPCComp->InitializeFromRegistry();

	// 4. 测试 WP5.1: 预测下一次跨越阈值时间点
	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(TestPackage, TEXT("WP5_RuleSet"));
	FSGAS_StatThreshold Rule;
	Rule.Stat = ESGAS_Stat::Hunger;
	Rule.Comparison = ESGAS_ThresholdComparison::LessOrEqual;
	Rule.EnterThreshold = 50;
	Rule.ExitThreshold = 55;
	Rule.TagToApply = CGAS_Tags::Sim::State::Hungry;
	RuleSet->ThresholdRules.Add(Rule);
	NPCComp->ThresholdRuleSets.Add(RuleSet);
	NPCComp->BuildThresholdIndex();
	NPCComp->RefreshAllAnchors(0.0);

	ESGAS_Stat PredictedStat = ESGAS_Stat::MAX_STATS;
	const double NextWakeTime = NPCComp->ComputeNextThresholdEventTime(0.0, PredictedStat);
	TestEqual(TEXT("Predicted stat is Hunger"), PredictedStat, ESGAS_Stat::Hunger);
	// 初始值 100 -> 阈值 50，衰减速率 30/min，需要 50 / 30 = 1.6667 分钟 = 100 秒
	TestNearlyEqual(TEXT("Predicted event time is 100s"), static_cast<float>(NextWakeTime), 100.0f, 0.1f);

	// 注册到 Subsystem 并验证事件入堆
	Subsystem->RegisterComponent(NPCComp);
	ON_SCOPE_EXIT
	{
		if (Subsystem && NPCComp) Subsystem->UnregisterComponent(NPCComp);
	};
	TestTrue(TEXT("Event was scheduled into min-heap"), Subsystem->GetScheduledEventCount() > 0);

	// 5. 测试 WP5.3: 模拟 LOD 切换
	NPCComp->SetSimLOD(ESGAS_SimLOD::LOD2_Far);
	TestEqual(TEXT("LOD set to Far"), NPCComp->GetSimLOD(), ESGAS_SimLOD::LOD2_Far);
	NPCComp->SetSimLOD(ESGAS_SimLOD::LOD0_Near);
	TestEqual(TEXT("LOD restored to Near"), NPCComp->GetSimLOD(), ESGAS_SimLOD::LOD0_Near);

	// 6. 测试 WP5.4: StateTree 动态晋升与降级
	UCGAS_CharacterClassInfo* ClassInfo = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("WP5_ClassInfo"));
	UCGAS_FullProfile* FullProfile = NewObject<UCGAS_FullProfile>(ClassInfo, TEXT("WP5_FullProfile"));
	ClassInfo->Profile = FullProfile;

	TestTrue(TEXT("Initially in SimGAS mode"), UCGAS_StateTreePromotionLibrary::IsSimGAS(DummyActor));
	TestFalse(TEXT("Initially not in FullGAS mode"), UCGAS_StateTreePromotionLibrary::IsFullGAS(DummyActor));

	const bool bPromoteOk = UCGAS_StateTreePromotionLibrary::PromoteToFullGAS(DummyActor, ClassInfo);
	TestTrue(TEXT("PromoteToFullGAS succeeded"), bPromoteOk);
	TestTrue(TEXT("Actor is now in FullGAS mode"), UCGAS_StateTreePromotionLibrary::IsFullGAS(DummyActor));
	TestFalse(TEXT("Actor is no longer in SimGAS mode"), UCGAS_StateTreePromotionLibrary::IsSimGAS(DummyActor));
	TestTrue(TEXT("ASC was created and attached"), DummyActor->FindComponentByClass<UAbilitySystemComponent>() != nullptr);

	const bool bDemoteOk = UCGAS_StateTreePromotionLibrary::DemoteToSimGAS(DummyActor, ClassInfo);
	TestTrue(TEXT("DemoteToSimGAS succeeded"), bDemoteOk);
	TestTrue(TEXT("Actor restored to SimGAS mode"), UCGAS_StateTreePromotionLibrary::IsSimGAS(DummyActor));

	return true;
}

// -----------------------------------------------------------------------------
// Test 9: Workbench Extensibility via ICoreGASEditorModule (Schema V3 Star Model)
// -----------------------------------------------------------------------------
namespace CGAS_TestProviders
{
	class FMockSectionProvider final : public ICGAS_CharacterEditorSectionProvider
	{
	public:
		virtual FName GetSectionId() const override { return TEXT("MockInventorySection"); }
		virtual FText GetDisplayName() const override { return FText::FromString(TEXT("Mock Inventory")); }
		virtual ECGAS_WorkbenchNavGroup GetNavGroup() const override { return ECGAS_WorkbenchNavGroup::GameplayExtensions; }
		virtual int32 GetSortOrder() const override { return 42; }

		virtual FCGAS_CharacterEditorSectionStatus GetStatus(const FCGAS_CharacterEditorSectionContext& Context) const override
		{
			FCGAS_CharacterEditorSectionStatus Status;
			Status.State = ECGAS_CharacterSectionState::Ready;
			Status.Summary = FText::FromString(TEXT("Configured"));
			return Status;
		}

		virtual TSharedRef<SWidget> BuildSectionWidget(const FCGAS_CharacterEditorSectionContext& Context) override
		{
			return SNew(STextBlock).Text(FText::FromString(TEXT("Mock Section Content")));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_WorkbenchExtensibilityTest,
	"CoreGAS.Editor.CharacterWorkbench.ExtensibilityRegistry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_WorkbenchExtensibilityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	if (!TestTrue(TEXT("CoreGASEditorModule is available"), ICoreGASEditorModule::IsAvailable()))
	{
		return false;
	}

	ICoreGASEditorModule& EditorModule = ICoreGASEditorModule::Get();

	TSharedRef<CGAS_TestProviders::FMockSectionProvider> Provider =
		MakeShared<CGAS_TestProviders::FMockSectionProvider>();

	bool bDelegateFired = false;
	const FName ProviderId = Provider->GetSectionId();
	FDelegateHandle Handle = EditorModule.OnCharacterEditorSectionsChanged().AddLambda([&bDelegateFired]()
	{
		bDelegateFired = true;
	});
	ON_SCOPE_EXIT
	{
		if (ICoreGASEditorModule::IsAvailable())
		{
			ICoreGASEditorModule& Mod = ICoreGASEditorModule::Get();
			Mod.OnCharacterEditorSectionsChanged().Remove(Handle);
			Mod.UnregisterCharacterEditorSection(ProviderId);
		}
	};

	// 1. 注册外部 Section Provider
	EditorModule.RegisterCharacterEditorSection(Provider);
	TestTrue(TEXT("OnCharacterEditorSectionsChanged delegate fired on register"), bDelegateFired);

	const TArray<TSharedRef<ICGAS_CharacterEditorSectionProvider>>& Sections = EditorModule.GetCharacterEditorSections();
	TestTrue(TEXT("Registered provider is present in module list"), Sections.Contains(Provider));

	// 2. 取消注册
	bDelegateFired = false;
	EditorModule.UnregisterCharacterEditorSection(ProviderId);
	TestTrue(TEXT("OnCharacterEditorSectionsChanged delegate fired on unregister"), bDelegateFired);

	const TArray<TSharedRef<ICGAS_CharacterEditorSectionProvider>>& SectionsAfter = EditorModule.GetCharacterEditorSections();
	TestFalse(TEXT("Provider is removed from module list"), SectionsAfter.Contains(Provider));

	// 3. 验证泛型关联资产 Provider 默认能生成非空 Widget (开箱即用模板)
	class FMockStatRegistrySectionProvider : public TCGAS_AssociatedAssetSectionProvider<USGAS_StatRegistry>
	{
	};
	FMockStatRegistrySectionProvider GenericProvider;
	FCGAS_CharacterEditorSectionContext TestContext;
	TSharedRef<SWidget> SectionWidget = GenericProvider.BuildSectionWidget(TestContext);
	TestTrue(TEXT("Generic SectionProvider returns valid widget"), SectionWidget != SNullWidget::NullWidget);

	return true;
}

// -----------------------------------------------------------------------------
// Test 10: Promotion Workbench Safety (SimProfile preserved, FullGAS sections visible)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_WorkbenchPromotionSafetyTest,
	"CoreGAS.Editor.CharacterWorkbench.PromotionSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_WorkbenchPromotionSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证 GetVisibleSectionIdsForMode: bSupportsPromotion = false 时不包含 FullGAS 分区
	const TArray<FName> NormalSimSections = SCGAS_CharacterWorkbench::GetVisibleSectionIdsForMode(
		ECGAS_CharacterRuntimeMode::SimulatedNPC, false);
	TestFalse(TEXT("Normal SimNPC does not have GASAttributes"), NormalSimSections.Contains(TEXT("GASAttributes")));
	TestFalse(TEXT("Normal SimNPC does not have Abilities"), NormalSimSections.Contains(TEXT("Abilities")));
	TestTrue(TEXT("Normal SimNPC has SimStats"), NormalSimSections.Contains(TEXT("SimStats")));

	// 2. 验证 bSupportsPromotion = true 时包含 FullGAS 分区
	const TArray<FName> PromotionSimSections = SCGAS_CharacterWorkbench::GetVisibleSectionIdsForMode(
		ECGAS_CharacterRuntimeMode::SimulatedNPC, true);
	TestTrue(TEXT("Promotion SimNPC has GASAttributes"), PromotionSimSections.Contains(TEXT("GASAttributes")));
	TestTrue(TEXT("Promotion SimNPC has Abilities"), PromotionSimSections.Contains(TEXT("Abilities")));
	TestTrue(TEXT("Promotion SimNPC still has SimStats"), PromotionSimSections.Contains(TEXT("SimStats")));

	// 3. 验证 SimulatedNPC 模式下编辑 FullProfile 不会破坏 SimProfile
	UPackage* TestPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_BenchPromotionSafetyPkg"));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_BenchSafetyChar"));
	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);

	UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!TestNotNull(TEXT("SimProfile created"), SimProfile)) return false;

	SimProfile->bSupportsPromotionToFullGAS = true;
	TestNull(TEXT("PromotionFullProfile initially null"), SimProfile->PromotionFullProfile.Get());

	// 解析可编辑 FullProfile (自动按需在 SimProfile 下构建 PromotionFullProfile)
	UCGAS_FullProfile* EditableFull = SCGAS_CharacterWorkbench::ResolveEditableFullProfile(Info);
	if (!TestNotNull(TEXT("ResolveEditableFullProfile returned valid profile"), EditableFull)) return false;
	TestEqual(TEXT("Resolved profile is SimProfile->PromotionFullProfile"),
		SimProfile->PromotionFullProfile.Get(), EditableFull);
	TestTrue(TEXT("PromotionFullProfile automatically populated with core attribute sets"),
		EditableFull->AttributeSets.Num() >= 5);
	TestTrue(TEXT("Contains VitalSet"), EditableFull->AttributeSets.Contains(UCGAS_VitalSet::StaticClass()));

	// 核心断言：Info 的 Profile 依然是 SimProfile，RuntimeMode 依然是 SimulatedNPC！
	TestEqual(TEXT("Info Profile is still SimProfile"), Info->Profile.Get(), static_cast<UCGAS_BackendProfile*>(SimProfile));
	TestEqual(TEXT("Info RuntimeMode is still SimulatedNPC"), Info->GetRuntimeMode(), ECGAS_CharacterRuntimeMode::SimulatedNPC);

	// 4. 验证当 bSupportsPromotionToFullGAS 为 false 时，ResolveEditableFullProfile 与 ResolveFullProfileReadOnly 均安全返回 nullptr 且不创建对象
	UCGAS_CharacterClassInfo* NonPromotedInfo = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_BenchNonPromotedChar"));
	NonPromotedInfo->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);
	UCGAS_SimProfile* NonPromotedSim = NonPromotedInfo->GetSimProfile();
	if (TestNotNull(TEXT("NonPromotedSim exists"), NonPromotedSim))
	{
		NonPromotedSim->bSupportsPromotionToFullGAS = false;
		TestNull(TEXT("ResolveEditableFullProfile returns null when promotion is disabled"),
			SCGAS_CharacterWorkbench::ResolveEditableFullProfile(NonPromotedInfo));
		TestNull(TEXT("ResolveFullProfileReadOnly returns null when promotion is disabled"),
			SCGAS_CharacterWorkbench::ResolveFullProfileReadOnly(NonPromotedInfo));
		TestNull(TEXT("PromotionFullProfile remains null"), NonPromotedSim->PromotionFullProfile.Get());
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 11: Associated Asset Soft Reference Status without Pre-loading
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_AssociatedAssetStatusTest,
	"CoreGAS.Editor.CharacterWorkbench.AssociatedAssetStatus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AssociatedAssetStatusTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_AssocStatusPkg"));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_AssocStatusChar"));

	// 添加未载入内存的软资产引用
	const FSoftObjectPath DummyDAPath(TEXT("/Game/Test/DA_UnloadedItem.DA_UnloadedItem"));
	FCGAS_AssociatedDataAssetEntry Entry;
	Entry.AssetClass = UDataAsset::StaticClass();
	Entry.AssociatedAsset = TSoftObjectPtr<UDataAsset>(DummyDAPath);
	Entry.Scope = ECGAS_AssociatedAssetScope::Always;
	Info->AssociatedDataAssets.Add(Entry);

	// 资产此时尚未载入内存
	TestFalse(TEXT("Asset is not in memory"), Entry.AssociatedAsset.IsValid());
	TestFalse(TEXT("Asset pointer is not null"), Entry.AssociatedAsset.IsNull());

	// 使用公共模板 TCGAS_AssociatedAssetSectionProvider 的 GetStatus 验证
	FCGAS_CharacterEditorSectionContext Context;
	Context.ClassInfo = Info;

	class FTestAssociatedAssetSectionProvider : public TCGAS_AssociatedAssetSectionProvider<UDataAsset>
	{
	public:
		virtual FName GetSectionId() const override { return TEXT("Test"); }
		virtual FText GetDisplayName() const override { return FText::FromString(TEXT("Test")); }
		virtual TSharedRef<SWidget> BuildSectionWidget(const FCGAS_CharacterEditorSectionContext& InContext) override { return SNullWidget::NullWidget; }
	};

	FTestAssociatedAssetSectionProvider Provider;
	const FCGAS_CharacterEditorSectionStatus Status = Provider.GetStatus(Context);

	TestEqual(TEXT("Status state is Ready"), Status.State, ECGAS_CharacterSectionState::Ready);
	TestEqual(TEXT("Status summary contains asset name"), Status.Summary.ToString(), FString(TEXT("DA_UnloadedItem")));

	return true;
}

// -----------------------------------------------------------------------------
// Test 11.5: Cascade Validation on Associated DataAssets Without Duplication
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_AssociatedAssetCascadeValidationTest,
	"CoreGAS.Editor.CharacterWorkbench.AssociatedAssetCascadeValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AssociatedAssetCascadeValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_AssocCascadeValTest"));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_CharCascadeVal"));
	if (!TestNotNull(TEXT("CharacterClassInfo exists"), Info)) return false;

	Info->GetOrCreateFullProfile();

	// 创建一个含有已知校验错误（DefaultValue > MaxValue）的 StatRegistry 资产
	USGAS_StatRegistry* StatRegistry = NewObject<USGAS_StatRegistry>(TestPackage, TEXT("DA_BadStatRegistry"));
	FSGAS_StatConfig BadConfig;
	BadConfig.DefaultValue = 100;
	BadConfig.MaxValue = 50;
	StatRegistry->IdStatConfigs.Add(FSGAS_StatId(), BadConfig);

	Info->AddOrUpdateAssociatedDataAssetForEditor(
		USGAS_StatRegistry::StaticClass(),
		StatRegistry,
		ECGAS_AssociatedAssetScope::Always);

	// 1. 执行 ClassInfo->IsDataValid，验证级联校验成功发现子 DA 的错误
	FDataValidationContext Context;
	Info->IsDataValid(Context);
	const int32 ErrorsAfterInfoValidation = Context.GetNumErrors();
	TestTrue(TEXT("Cascade validation found errors in child DA"), ErrorsAfterInfoValidation > 0);

	// 2. 模拟工作台 RefreshValidation，遍历 Provider->ValidateSection
	// 验证 Provider->ValidateSection 默认留空，绝不会对同一子 DA 重复报错
	class FTestAssociatedAssetSectionProvider : public TCGAS_AssociatedAssetSectionProvider<USGAS_StatRegistry>
	{
	public:
		virtual FName GetSectionId() const override { return TEXT("TestProvider"); }
		virtual FText GetDisplayName() const override { return FText::FromString(TEXT("TestProvider")); }
		virtual TSharedRef<SWidget> BuildSectionWidget(const FCGAS_CharacterEditorSectionContext& InContext) override { return SNullWidget::NullWidget; }
	};

	FTestAssociatedAssetSectionProvider Provider;
	Provider.ValidateSection(Info, Context);

	TestEqual(TEXT("No duplicate errors added by Provider::ValidateSection"), Context.GetNumErrors(), static_cast<uint32>(ErrorsAfterInfoValidation));

	// 3. 测试关联资产路径非空但加载失败（丢失/失效资产）时的报错检测
	Info->AssociatedDataAssets.Empty();
	FCGAS_AssociatedDataAssetEntry BadPathEntry;
	BadPathEntry.AssetClass = USGAS_StatRegistry::StaticClass();
	BadPathEntry.AssociatedAsset = TSoftObjectPtr<UDataAsset>(FSoftObjectPath(TEXT("/Game/NonExistent/DA_MissingAsset.DA_MissingAsset")));
	Info->AssociatedDataAssets.Add(BadPathEntry);

	FDataValidationContext ContextMissingAsset;
	Info->IsDataValid(ContextMissingAsset);
	bool bFoundMissingAssetError = false;
	for (const FDataValidationContext::FIssue& Issue : ContextMissingAsset.GetIssues())
	{
		if (Issue.Message.ToString().Contains(TEXT("无法加载，引用的资产可能已被移动或删除")))
		{
			bFoundMissingAssetError = true;
			break;
		}
	}
	TestTrue(TEXT("Missing associated asset reports error"), bFoundMissingAssetError);

	// 4. 测试关联资产类型不匹配时的报错检测
	Info->AssociatedDataAssets.Empty();
	FCGAS_AssociatedDataAssetEntry TypeMismatchEntry;
	TypeMismatchEntry.AssetClass = USGAS_StatRegistry::StaticClass();
	UCGAS_CharacterClassInfo* OtherDA = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_OtherType"));
	TypeMismatchEntry.AssociatedAsset = OtherDA;
	Info->AssociatedDataAssets.Add(TypeMismatchEntry);

	FDataValidationContext ContextTypeMismatch;
	Info->IsDataValid(ContextTypeMismatch);
	bool bFoundTypeMismatchError = false;
	for (const FDataValidationContext::FIssue& Issue : ContextTypeMismatch.GetIssues())
	{
		if (Issue.Message.ToString().Contains(TEXT("不匹配")))
		{
			bFoundTypeMismatchError = true;
			break;
		}
	}
	TestTrue(TEXT("Type mismatch in associated asset reports error"), bFoundTypeMismatchError);

	return true;
}

// -----------------------------------------------------------------------------
// Test 12: Schema V3 Localization and Dynamic Broadcast
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_EditorLocSchemaV3Test,
	"CoreGAS.Editor.Common.SchemaV3Localization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_EditorLocSchemaV3Test::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证 Schema V3 词条存在性
	const FName V3Keys[] = {
		TEXT("Prop_CharacterTag"),
		TEXT("Prop_CharacterDisplayName"),
		TEXT("Prop_CharacterTitle"),
		TEXT("Prop_AvatarIcon"),
		TEXT("Prop_FactionTag"),
		TEXT("Prop_AssociatedDataAssets"),
		TEXT("Prop_CharacterFragments"),
		TEXT("Prop_bSupportsPromotionToFullGAS"),
		TEXT("Prop_PromotionFullProfile")
	};

	for (const FName& Key : V3Keys)
	{
		const FCGAS_EditorLocRow* Row = FCGAS_EditorLoc::FindRow(Key);
		TestNotNull(*FString::Printf(TEXT("Localization entry for %s exists"), *Key.ToString()), Row);
		if (Row)
		{
			TestFalse(*FString::Printf(TEXT("English text for %s is non-empty"), *Key.ToString()), Row->Text_En.IsEmpty());
			TestFalse(*FString::Printf(TEXT("Chinese text for %s is non-empty"), *Key.ToString()), Row->Text_Zh.IsEmpty());
		}
	}

	// 2. 验证 SetLanguage 触发 ICoreGASEditorModule 的工作台多播广播（RAII 兜底解绑并恢复语言）
	if (TestTrue(TEXT("CoreGASEditorModule is available"), ICoreGASEditorModule::IsAvailable()))
	{
		const ECGAS_EditorLanguage CurrentLang = FCGAS_EditorLoc::GetCurrentLanguage();
		bool bBroadcastReceived = false;
		FDelegateHandle Handle = ICoreGASEditorModule::Get().OnCharacterWorkbenchLanguageChanged().AddLambda([&bBroadcastReceived]()
		{
			bBroadcastReceived = true;
		});
		ON_SCOPE_EXIT
		{
			if (ICoreGASEditorModule::IsAvailable())
			{
				ICoreGASEditorModule::Get().OnCharacterWorkbenchLanguageChanged().Remove(Handle);
			}
			FCGAS_EditorLoc::SetLanguage(CurrentLang);
		};

		const ECGAS_EditorLanguage ToggleLang = (CurrentLang == ECGAS_EditorLanguage::Chinese)
			? ECGAS_EditorLanguage::English
			: ECGAS_EditorLanguage::Chinese;

		FCGAS_EditorLoc::SetLanguage(ToggleLang);
		TestTrue(TEXT("OnCharacterWorkbenchLanguageChanged was broadcast"), bBroadcastReceived);
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 13: Generic Associated Asset Section Provider Default Behavior & UI Factory
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_AssociatedAssetSectionProviderDefaultTest,
	"CoreGAS.Editor.SectionProvider.GenericProviderDefaultBehavior",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AssociatedAssetSectionProviderDefaultTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	class FDummyGenericProvider : public TCGAS_AssociatedAssetSectionProvider<USGAS_StatRegistry>
	{
	};

	FDummyGenericProvider Provider;
	TestEqual(TEXT("SectionId matches class name"), Provider.GetSectionId(), USGAS_StatRegistry::StaticClass()->GetFName());
	TestEqual(TEXT("Handled asset class is StatRegistry"), Provider.GetHandledAssetClass(), TSubclassOf<UDataAsset>(USGAS_StatRegistry::StaticClass()));

	UPackage* TestPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_ProviderDefaultTestPkg"));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_CharProviderTest"));
	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::FullGAS);

	FCGAS_CharacterEditorSectionContext Context;
	Context.ClassInfo = Info;

	// 1. 未关联资产时，GetStatus 应该返回 Incomplete
	FCGAS_CharacterEditorSectionStatus StatusBefore = Provider.GetStatus(Context);
	TestEqual(TEXT("Status incomplete when no asset linked"), StatusBefore.State, ECGAS_CharacterSectionState::Incomplete);

	// 2. 验证 BuildSectionWidget 默认调用 MakeAssociatedDataAssetSectionWidget 生成了有效非空 Widget
	TSharedRef<SWidget> Widget = Provider.BuildSectionWidget(Context);
	TestNotEqual(TEXT("BuildSectionWidget does not return NullWidget"), Widget, TSharedRef<SWidget>(SNullWidget::NullWidget));

	// 3. 关联有效资产后，GetStatus 应该返回 Ready 且包含资产名
	USGAS_StatRegistry* StatRegistry = NewObject<USGAS_StatRegistry>(TestPackage, TEXT("DA_ValidRegistry"));
	Info->AddOrUpdateAssociatedDataAssetForEditor(USGAS_StatRegistry::StaticClass(), StatRegistry, ECGAS_AssociatedAssetScope::Always);
	FCGAS_CharacterEditorSectionStatus StatusAfter = Provider.GetStatus(Context);
	TestEqual(TEXT("Status ready when asset is linked"), StatusAfter.State, ECGAS_CharacterSectionState::Ready);
	TestEqual(TEXT("Summary matches asset name"), StatusAfter.Summary.ToString(), StatRegistry->GetName());

	return true;
}

// -----------------------------------------------------------------------------
// Test 14: Associated Asset Section Cache Invalidation & Dynamic Removal
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_WorkbenchCacheInvalidationOnAssetChangeTest,
	"CoreGAS.Editor.CharacterWorkbench.AssociatedAssetCacheInvalidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_WorkbenchCacheInvalidationOnAssetChangeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_CacheInvalTestPkg"));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_CharCacheInval"));
	if (!TestNotNull(TEXT("CharacterClassInfo created"), Info)) return false;
	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::FullGAS);

	USGAS_StatRegistry* RegA = NewObject<USGAS_StatRegistry>(TestPackage, TEXT("DA_StatRegA"));
	USGAS_StatRegistry* RegB = NewObject<USGAS_StatRegistry>(TestPackage, TEXT("DA_StatRegB"));
	if (!TestNotNull(TEXT("RegA created"), RegA) || !TestNotNull(TEXT("RegB created"), RegB)) return false;

	Info->AddOrUpdateAssociatedDataAssetForEditor(USGAS_StatRegistry::StaticClass(), RegA, ECGAS_AssociatedAssetScope::Always);

	UObject* TrackedObject = nullptr;
	bool bRefreshCalled = false;
	bool bValidationCalled = false;
	UObject* UntrackedObject = nullptr;

	FCGAS_CharacterEditorSectionContext Context;
	Context.ClassInfo = Info;
	Context.TrackEditingObject = [&TrackedObject](UObject* Obj) { TrackedObject = Obj; };
	Context.RequestRefresh = [&bRefreshCalled]() { bRefreshCalled = true; };
	Context.RequestValidation = [&bValidationCalled]() { bValidationCalled = true; };
	Context.UntrackEditingObject = [&UntrackedObject](UObject* Obj) { UntrackedObject = Obj; };

	// 1. 构建 Widget 并验证首次关联对象 RegA 被追踪
	TSharedRef<SWidget> SectionWidget = CGAS_CharacterEditorUI::MakeAssociatedDataAssetSectionWidget(
		Context, USGAS_StatRegistry::StaticClass(), INDEX_NONE);
	TestNotEqual(TEXT("Section widget valid"), SectionWidget, TSharedRef<SWidget>(SNullWidget::NullWidget));
	TestEqual(TEXT("Initial associated asset RegA tracked by section widget"), TrackedObject, static_cast<UObject*>(RegA));

	// 2. 动态切换关联资产至 RegB，使 SGenericCharacterDASection 内部路径缓存失效
	Info->AddOrUpdateAssociatedDataAssetForEditor(USGAS_StatRegistry::StaticClass(), RegB, ECGAS_AssociatedAssetScope::Always);
	TestEqual(TEXT("Asset updated to RegB in ClassInfo"), Info->AssociatedDataAssets[0].AssociatedAsset.Get(), static_cast<UDataAsset*>(RegB));

	// 3. 通过真实 UI 按钮「移除关联」触发移除，验证缓存失效取到 RegB 且 3 个回调 spy 全部实际触发
	TSharedPtr<SButton> RemoveButton = CGAS_EditorTestUtils::FindButtonByLabelSubstrings(SectionWidget, TEXT("移除"), TEXT("Remove"));
	if (!TestTrue(TEXT("Found Remove Association button inside section widget"), RemoveButton.IsValid())) return false;
	RemoveButton->SimulateClick();

	TestEqual(TEXT("AssociatedDataAssets empty after UI remove click"), Info->AssociatedDataAssets.Num(), 0);
	TestEqual(TEXT("UntrackEditingObject spy invoked with switched RegB"), UntrackedObject, static_cast<UObject*>(RegB));
	TestTrue(TEXT("RequestRefresh spy invoked on asset removal"), bRefreshCalled);
	TestTrue(TEXT("RequestValidation spy invoked on asset removal"), bValidationCalled);

	return true;
}

// -----------------------------------------------------------------------------
// Test 20: Verify Character Workbench Preview Initial State with Custom Stats
// -----------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterWorkbenchPreviewCustomStatTest,
	"CoreGAS.Editor.CharacterWorkbench.PreviewCustomStatState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterWorkbenchPreviewCustomStatTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);
	UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!TestNotNull(TEXT("SimProfile is valid"), SimProfile)) return false;

	USGAS_StatRegistry* Reg = NewObject<USGAS_StatRegistry>(GetTransientPackage());
	const FGameplayTag Tag_CustomWorkbench = CGAS_Tags::Sim::Stat::CustomWorkbench;
	TestTrue(TEXT("Native tag Sim.Stat.CustomWorkbench is valid"), Tag_CustomWorkbench.IsValid());
	const FSGAS_StatId CustomStatId(Tag_CustomWorkbench);
	FSGAS_StatConfig CustomCfg;
	CustomCfg.StatId = CustomStatId;
	CustomCfg.DefaultValue = 75;
	CustomCfg.MaxValue = 200;
	CustomCfg.DecayPerMinute = -10.0f;
	Reg->IdStatConfigs.Add(CustomStatId, CustomCfg);
	Reg->SyncAndRebuildCache();

	Info->AddOrUpdateAssociatedDataAssetForEditor(USGAS_StatRegistry::StaticClass(), Reg, ECGAS_AssociatedAssetScope::Always);

	uint8 SlotIndex = static_cast<uint8>(INDEX_NONE);
	TestTrue(TEXT("Custom stat registered"), Reg->TryGetSlotIndex(CustomStatId, SlotIndex));

	// Test 1: Defaults applied from IdStatConfigs
	TSharedRef<SCGAS_CharacterWorkbench> Workbench = SNew(SCGAS_CharacterWorkbench)
		.ClassInfo(Info);

	Workbench->EnsurePreviewInitialized();
	TestEqual(TEXT("PreviewInitialState has default value for custom stat"),
		Workbench->PreviewInitialState.Stats.GetStatBySlot(SlotIndex), static_cast<uint8>(75));

	// Test 2: SimProfile overrides custom stat
	SimProfile->InitialStatOverrides.Add(CustomStatId, 120);
	Workbench->bPreviewInitialized = false;
	Workbench->EnsurePreviewInitialized();
	TestEqual(TEXT("PreviewInitialState applies override value for custom stat"),
		Workbench->PreviewInitialState.Stats.GetStatBySlot(SlotIndex), static_cast<uint8>(120));

	return true;
}

// -----------------------------------------------------------------------------
// Test 21: Verify Lightweight PawnConfig Defaults & Runtime Application on ASGAS_NPCPawn
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_PawnConfigAndApplicationTest,
	"CoreGAS.Editor.CharacterWorkbench.PawnConfigAndApplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_PawnConfigAndApplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	if (!TestNotNull(TEXT("CharacterClassInfo created"), Info)) return false;

	// 1. 验证默认轻量化 PawnClass 指向 ASGAS_NPCPawn
	TestEqual(TEXT("Default PawnClass is ASGAS_NPCPawn"),
		Info->PawnConfig.PawnClass.Get(), ASGAS_NPCPawn::StaticClass());
	TestEqual(TEXT("Default ArchetypeMode is ConcreteCharacter"),
		Info->ArchetypeMode, ECGAS_CharacterArchetypeMode::ConcreteCharacter);

	// 2. 修改 PawnConfig 参数并应用到 ASGAS_NPCPawn 实例
	Info->PawnConfig.CollisionRadius = 56.0f;
	Info->PawnConfig.MaxMoveSpeed = 480.0f;
	Info->PawnConfig.MoveAcceleration = 1800.0f;
	Info->PawnConfig.MoveDeceleration = 2400.0f;
	Info->PawnConfig.TurningBoost = 10.0f;
	Info->PawnConfig.MeshRelativeTransform.SetLocation(FVector(0.0f, 0.0f, -56.0f));
	Info->PawnConfig.MeshRelativeTransform.SetScale3D(FVector(1.1f, 1.1f, 1.1f));

	CGAS_EditorTestUtils::FEditorTestWorldGuard WorldGuard(EWorldType::Game, TEXT("CGAS_PawnConfigTestWorld"));
	if (!TestTrue(TEXT("Test world created"), WorldGuard.IsValid())) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASGAS_NPCPawn* TestPawn = WorldGuard.Get()->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FTransform::Identity, SpawnParams);
	if (!TestNotNull(TEXT("TestPawn spawned"), TestPawn)) return false;

	FCGAS_ResolvedCharacterData Resolved;
	TestTrue(TEXT("EvaluateCharacterTemplate succeeded"),
		UCGAS_CharacterInitializer::EvaluateCharacterTemplate(Info, 0, Resolved));
	UCGAS_CharacterInitializer::ApplyPawnPresentationAndMovement(TestPawn, Info, Resolved);

	if (USphereComponent* Sphere = TestPawn->GetCollisionComponent())
	{
		TestEqual(TEXT("Sphere radius updated"), Sphere->GetUnscaledSphereRadius(), 56.0f);
	}
	if (UFloatingPawnMovement* MoveComp = TestPawn->GetFloatingMovementComponent())
	{
		TestEqual(TEXT("MaxSpeed updated"), MoveComp->MaxSpeed, 480.0f);
		TestEqual(TEXT("Acceleration updated"), MoveComp->Acceleration, 1800.0f);
		TestEqual(TEXT("Deceleration updated"), MoveComp->Deceleration, 2400.0f);
		TestEqual(TEXT("TurningBoost updated"), MoveComp->TurningBoost, 10.0f);
	}
	if (USkeletalMeshComponent* MeshComp = TestPawn->GetMeshComponent())
	{
		TestTrue(TEXT("Mesh relative location Z updated"),
			FMath::IsNearlyEqual(MeshComp->GetRelativeLocation().Z, -56.0f, 0.01f));
		TestTrue(TEXT("Mesh relative scale updated"),
			FMath::IsNearlyEqual(MeshComp->GetRelativeScale3D().X, 1.1f, 0.01f));
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 22: Verify RandomTemplate Deterministic Evaluation & Client OnRep Reproduction
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_RandomCharacterTemplateDeterminismTest,
	"CoreGAS.Editor.CharacterWorkbench.RandomTemplateDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_RandomCharacterTemplateDeterminismTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	if (!TestNotNull(TEXT("CharacterClassInfo created"), Info)) return false;

	Info->SetArchetypeMode(ECGAS_CharacterArchetypeMode::RandomTemplate);
	TestTrue(TEXT("IsRandomTemplate returns true"), Info->IsRandomTemplate());

	Info->PawnConfig.MaxMoveSpeed = 300.0f;
	Info->RandomGeneration.ScaleRange = FVector2D(0.85f, 1.25f);

	// FullGAS 随机属性区间配置
	UCGAS_FullProfile* FullProfile = Info->GetOrCreateFullProfile();
	FCGAS_InitialAttributeOverride HealthRange;
	HealthRange.Attribute = UCGAS_VitalSet::GetMaxHealthAttribute();
	HealthRange.InitialValue = FScalableFloat(100.0f);
	HealthRange.bRandomizeInRange = true;
	HealthRange.MaxRandomValue = FScalableFloat(200.0f);
	FullProfile->InitialAttributeOverrides.Add(HealthRange);

	// 1. 相同 Seed 必须产生 100% 一致的抽样结果（主客端确定性同步基石）
	const int32 TestSeed = 8848123;
	FCGAS_ResolvedCharacterData EvalA;
	FCGAS_ResolvedCharacterData EvalB;
	TestTrue(TEXT("EvaluateCharacterTemplate A succeeded"),
		UCGAS_CharacterInitializer::EvaluateCharacterTemplate(Info, TestSeed, EvalA));
	TestTrue(TEXT("EvaluateCharacterTemplate B succeeded"),
		UCGAS_CharacterInitializer::EvaluateCharacterTemplate(Info, TestSeed, EvalB));

	TestEqual(TEXT("Same seed produces identical UniformScale"), EvalA.UniformScale, EvalB.UniformScale);
	TestEqual(TEXT("Same seed produces identical MaxMoveSpeed"), EvalA.MaxMoveSpeed, EvalB.MaxMoveSpeed);
	TestEqual(TEXT("ResolvedFullAttributes count matches"), EvalA.ResolvedFullAttributes.Num(), 1);
	const float MaxHealthA = EvalA.ResolvedFullAttributes.FindRef(UCGAS_VitalSet::GetMaxHealthAttribute());
	const float MaxHealthB = EvalB.ResolvedFullAttributes.FindRef(UCGAS_VitalSet::GetMaxHealthAttribute());
	TestEqual(TEXT("Same seed produces identical randomized MaxHealth"), MaxHealthA, MaxHealthB);

	// 2. 多组不同 Seed 抽样结果均严格落在配置区间内，且存在差异
	bool bSawVariation = false;
	for (int32 SeedIdx = 1; SeedIdx <= 16; ++SeedIdx)
	{
		FCGAS_ResolvedCharacterData Sample;
		UCGAS_CharacterInitializer::EvaluateCharacterTemplate(Info, SeedIdx * 9973, Sample);
		TestTrue(TEXT("UniformScale within [0.85, 1.25]"),
			Sample.UniformScale >= 0.85f - KINDA_SMALL_NUMBER && Sample.UniformScale <= 1.25f + KINDA_SMALL_NUMBER);
		const float SampleHealth = Sample.ResolvedFullAttributes.FindRef(UCGAS_VitalSet::GetMaxHealthAttribute());
		TestTrue(TEXT("Randomized MaxHealth within [100, 200]"),
			SampleHealth >= 100.0f - KINDA_SMALL_NUMBER && SampleHealth <= 200.0f + KINDA_SMALL_NUMBER);
		if (!FMath::IsNearlyEqual(Sample.UniformScale, EvalA.UniformScale, 0.001f))
		{
			bSawVariation = true;
		}
	}
	TestTrue(TEXT("Different seeds produce varied results"), bSawVariation);

	// 3. 验证 ASGAS_NPCPawn 复制结构在客户端 OnRep 时可复现与服务端完全一致的体型与移速
	CGAS_EditorTestUtils::FEditorTestWorldGuard WorldGuard(EWorldType::Game, TEXT("CGAS_RandomDeterminismWorld"));
	if (!TestTrue(TEXT("Determinism test world created"), WorldGuard.IsValid())) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASGAS_NPCPawn* ServerPawn = WorldGuard.Get()->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FTransform::Identity, SpawnParams);
	ASGAS_NPCPawn* ClientPawn = WorldGuard.Get()->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FTransform::Identity, SpawnParams);
	if (!TestNotNull(TEXT("ServerPawn spawned"), ServerPawn) || !TestNotNull(TEXT("ClientPawn spawned"), ClientPawn)) return false;
	ServerPawn->SetReplicatedPawnInitData(Info, TestSeed);
	UCGAS_CharacterInitializer::ApplyPawnPresentationAndMovement(ServerPawn, Info, EvalA);

	// 模拟网络复制到 ClientPawn 并触发 OnRep
	ClientPawn->SetReplicatedPawnInitData(Info, TestSeed);
	if (USGAS_NPCComponent* ClientComp = ClientPawn->GetSGASComponent()) ClientComp->OnRep_PawnInitData();

	TestEqual(TEXT("ClientPawn replicated seed matches ServerPawn"),
		ClientPawn->GetRandomSeed(), ServerPawn->GetRandomSeed());
	if (ClientPawn->GetMeshComponent() && ServerPawn->GetMeshComponent())
	{
		TestTrue(TEXT("ClientPawn mesh scale matches ServerPawn via deterministic seed"),
			ClientPawn->GetMeshComponent()->GetRelativeScale3D().Equals(
				ServerPawn->GetMeshComponent()->GetRelativeScale3D(), 0.001f));
	}
	if (ClientPawn->GetFloatingMovementComponent() && ServerPawn->GetFloatingMovementComponent())
	{
		TestTrue(TEXT("ClientPawn MaxSpeed matches ServerPawn via deterministic seed"),
			FMath::IsNearlyEqual(
				ClientPawn->GetFloatingMovementComponent()->MaxSpeed,
				ServerPawn->GetFloatingMovementComponent()->MaxSpeed,
				0.01f));
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 23: Verify CharacterWorkbench 3D Viewport & Archetype Mode Section Switching
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterWorkbenchViewportAndArchetypeSwitchTest,
	"CoreGAS.Editor.CharacterWorkbench.ViewportAndArchetypeSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterWorkbenchViewportAndArchetypeSwitchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	if (!TestNotNull(TEXT("CharacterClassInfo created"), Info)) return false;

	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::FullGAS);
	Info->RandomGeneration.ScaleRange = FVector2D(0.75f, 1.35f);

	// 1. ConcreteCharacter 模式下应包含 PawnConfig，但不包含 RandomTemplate
	const TArray<FName> ConcreteSections = SCGAS_CharacterWorkbench::GetVisibleSectionIdsForMode(
		ECGAS_CharacterRuntimeMode::FullGAS, false, ECGAS_CharacterArchetypeMode::ConcreteCharacter);
	TestTrue(TEXT("ConcreteCharacter includes PawnConfig"), ConcreteSections.Contains(TEXT("PawnConfig")));
	TestFalse(TEXT("ConcreteCharacter excludes RandomTemplate"), ConcreteSections.Contains(TEXT("RandomTemplate")));

	// 2. RandomTemplate 模式下同时包含 PawnConfig 与 RandomTemplate
	const TArray<FName> RandomSections = SCGAS_CharacterWorkbench::GetVisibleSectionIdsForMode(
		ECGAS_CharacterRuntimeMode::FullGAS, false, ECGAS_CharacterArchetypeMode::RandomTemplate);
	TestTrue(TEXT("RandomTemplate includes PawnConfig"), RandomSections.Contains(TEXT("PawnConfig")));
	TestTrue(TEXT("RandomTemplate includes RandomTemplate"), RandomSections.Contains(TEXT("RandomTemplate")));

	// 3. 实例化 SCGAS_CharacterWorkbench 并验证 3D 视口与模式切换
	TSharedRef<SCGAS_CharacterWorkbench> Workbench = SNew(SCGAS_CharacterWorkbench)
		.ClassInfo(Info);

	TestTrue(TEXT("CharacterViewport widget created"), Workbench->GetCharacterViewport().IsValid());
	TestTrue(TEXT("Viewport expanded by default"), Workbench->IsViewportExpanded());

	Workbench->SetViewportExpanded(false);
	TestFalse(TEXT("Viewport collapsed after SetViewportExpanded(false)"), Workbench->IsViewportExpanded());
	Workbench->SetViewportExpanded(true);
	TestTrue(TEXT("Viewport re-expanded"), Workbench->IsViewportExpanded());

	// 切换至随机角色模板并跳转分区
	Workbench->SwitchArchetypeMode(ECGAS_CharacterArchetypeMode::RandomTemplate);
	TestEqual(TEXT("ClassInfo switched to RandomTemplate"),
		Info->ArchetypeMode, ECGAS_CharacterArchetypeMode::RandomTemplate);

	Workbench->SelectSection(TEXT("PawnConfig"));
	TestEqual(TEXT("SelectedSectionId is PawnConfig"), Workbench->SelectedSectionId, FName(TEXT("PawnConfig")));

	Workbench->SelectSection(TEXT("RandomTemplate"));
	TestEqual(TEXT("SelectedSectionId is RandomTemplate"), Workbench->SelectedSectionId, FName(TEXT("RandomTemplate")));

	// 验证视口 RollRandomPreviewSeed 在无 RHI/编辑器环境下均可安全刷新抽样数据
	if (TSharedPtr<SCGAS_CharacterViewport> Viewport = Workbench->GetCharacterViewport())
	{
		const int32 OldSeed = Viewport->GetCurrentPreviewSeed();
		Viewport->RollRandomPreviewSeed();
		const int32 NewSeed = Viewport->GetCurrentPreviewSeed();
		TestNotEqual(TEXT("RollRandomPreviewSeed changes preview seed"), OldSeed, NewSeed);
		TestEqual(TEXT("LastResolvedData seed matches NewSeed"),
			Viewport->GetLastResolvedData().Seed, NewSeed);
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 24: Verify RPG Persona Config, Random Persona Pool, Height-to-Scale Linkage & Non-Collapsing PawnConfig Edits
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterWorkbenchPersonaAndNoCollapseTest,
	"CoreGAS.Editor.CharacterWorkbench.PersonaAndNoCollapse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterWorkbenchPersonaAndNoCollapseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	if (!TestNotNull(TEXT("CharacterClassInfo created"), Info)) return false;

	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);

	// 1. 验证具体角色模式下的姓名拼接与身高->3D体型缩放联动
	Info->PersonaConfig.Surname = FText::FromString(TEXT("林"));
	Info->PersonaConfig.GivenName = FText::FromString(TEXT("远山"));
	Info->PersonaConfig.bSpaceBetweenNameParts = false;
	Info->PersonaConfig.Gender = ECGAS_CharacterGender::Male;
	Info->PersonaConfig.Age = 34;
	Info->PersonaConfig.HeightCm = 192.5f;
	Info->PersonaConfig.ReferenceHeightCm = 175.0f;
	Info->PersonaConfig.bLinkHeightToMeshScale = true;
	Info->PersonaConfig.WeightKg = 82.0f;
	Info->PersonaConfig.Occupation = FText::FromString(TEXT("铁匠铺掌柜"));

	FCGAS_ResolvedCharacterData ConcreteResolved;
	TestTrue(TEXT("EvaluateCharacterTemplate for ConcreteCharacter succeeded"),
		UCGAS_CharacterInitializer::EvaluateCharacterTemplate(Info, 0, ConcreteResolved));
	TestEqual(TEXT("Concrete full name combined without space"),
		ConcreteResolved.ResolvedDisplayName.ToString(), FString(TEXT("林远山")));
	TestEqual(TEXT("Concrete gender resolved"), ConcreteResolved.ResolvedGender, ECGAS_CharacterGender::Male);
	TestEqual(TEXT("Concrete age resolved"), ConcreteResolved.ResolvedAge, 34);
	TestTrue(TEXT("Concrete height linked to 1.10x UniformScale (192.5 / 175.0)"),
		FMath::IsNearlyEqual(ConcreteResolved.UniformScale, 1.10f, 0.005f));

	// 2. 验证工作台在修改 PawnConfig 或 PersonaConfig 属性时不会销毁重建 ContentBox 导致折叠
	TSharedRef<SCGAS_CharacterWorkbench> Workbench = SNew(SCGAS_CharacterWorkbench)
		.ClassInfo(Info);

	const TArray<FName> VisibleSections = SCGAS_CharacterWorkbench::GetVisibleSectionIdsForMode(
		ECGAS_CharacterRuntimeMode::SimulatedNPC, false, ECGAS_CharacterArchetypeMode::ConcreteCharacter);
	TestTrue(TEXT("Visible sections include PersonaBio"), VisibleSections.Contains(TEXT("PersonaBio")));

	Workbench->SelectSection(TEXT("PawnConfig"));
	TestEqual(TEXT("SelectedSectionId is PawnConfig"), Workbench->SelectedSectionId, FName(TEXT("PawnConfig")));
	const TSharedRef<SWidget> PawnSectionWidgetBefore = Workbench->ContentBox->GetChildren()->GetChildAt(0);

	// 模拟在 PawnConfig 详情面板中连续修改属性
	Info->PawnConfig.MaxMoveSpeed = 520.0f;
	FProperty* PawnConfigProp = FindFProperty<FProperty>(UCGAS_CharacterClassInfo::StaticClass(), TEXT("PawnConfig"));
	FPropertyChangedEvent PawnChangeEvent(PawnConfigProp, EPropertyChangeType::ValueSet);
	Workbench->HandleProfilePropertyChanged(PawnChangeEvent);

	const TSharedRef<SWidget> PawnSectionWidgetAfter = Workbench->ContentBox->GetChildren()->GetChildAt(0);
	TestTrue(TEXT("PawnConfig section widget instance is preserved across property edits (no auto-collapse)"),
		&PawnSectionWidgetBefore.Get() == &PawnSectionWidgetAfter.Get());

	// 切换到 PersonaBio 分区并验证修改身高后不折叠且实时同步至 3D 视口
	Workbench->SelectSection(TEXT("PersonaBio"));
	TestEqual(TEXT("SelectedSectionId is PersonaBio"), Workbench->SelectedSectionId, FName(TEXT("PersonaBio")));
	const TSharedRef<SWidget> PersonaSectionWidgetBefore = Workbench->ContentBox->GetChildren()->GetChildAt(0);

	Info->PersonaConfig.HeightCm = 157.5f; // 157.5 / 175.0 = 0.90x
	FProperty* PersonaConfigProp = FindFProperty<FProperty>(UCGAS_CharacterClassInfo::StaticClass(), TEXT("PersonaConfig"));
	FPropertyChangedEvent PersonaChangeEvent(PersonaConfigProp, EPropertyChangeType::ValueSet);
	Workbench->HandleProfilePropertyChanged(PersonaChangeEvent);

	const TSharedRef<SWidget> PersonaSectionWidgetAfter = Workbench->ContentBox->GetChildren()->GetChildAt(0);
	TestTrue(TEXT("PersonaBio section widget instance is preserved across property edits"),
		&PersonaSectionWidgetBefore.Get() == &PersonaSectionWidgetAfter.Get());
	if (TSharedPtr<SCGAS_CharacterViewport> Viewport = Workbench->GetCharacterViewport())
	{
		TestTrue(TEXT("3D Viewport immediately reflects updated height scale 0.90x"),
			FMath::IsNearlyEqual(Viewport->GetLastResolvedData().UniformScale, 0.90f, 0.005f));
	}

	// 3. 验证随机模板模式下的随机姓名库、性别、年龄/身高/体重区间及主客端复制一致性
	Info->SetArchetypeMode(ECGAS_CharacterArchetypeMode::RandomTemplate);
	Info->RandomGeneration.bRandomizeName = true;
	Info->RandomGeneration.bCombineSurnameAndGivenName = true;
	Info->RandomGeneration.bSpaceBetweenNameParts = false;
	Info->RandomGeneration.RandomSurnamePool = {
		FText::FromString(TEXT("赵")),
		FText::FromString(TEXT("钱")),
		FText::FromString(TEXT("孙")),
		FText::FromString(TEXT("李"))
	};
	Info->RandomGeneration.RandomMaleGivenNamePool = {
		FText::FromString(TEXT("铁柱")),
		FText::FromString(TEXT("阿牛")),
		FText::FromString(TEXT("大壮"))
	};
	Info->RandomGeneration.RandomFemaleGivenNamePool = {
		FText::FromString(TEXT("翠花")),
		FText::FromString(TEXT("小梅")),
		FText::FromString(TEXT("春桃"))
	};
	Info->RandomGeneration.bRandomizeGender = true;
	Info->RandomGeneration.bRandomizeAge = true;
	Info->RandomGeneration.AgeRange = FIntPoint(20, 60);
	Info->RandomGeneration.bRandomizeHeight = true;
	Info->RandomGeneration.HeightCmRange = FVector2D(155.0f, 195.0f);
	Info->RandomGeneration.bRandomizeWeight = true;
	Info->RandomGeneration.WeightKgRange = FVector2D(48.0f, 92.0f);

	const int32 PersonaSeed = 20260808;
	FCGAS_ResolvedCharacterData RandA;
	FCGAS_ResolvedCharacterData RandB;
	TestTrue(TEXT("Evaluate random persona A"), UCGAS_CharacterInitializer::EvaluateCharacterTemplate(Info, PersonaSeed, RandA));
	TestTrue(TEXT("Evaluate random persona B"), UCGAS_CharacterInitializer::EvaluateCharacterTemplate(Info, PersonaSeed, RandB));

	TestEqual(TEXT("Deterministic random name"), RandA.ResolvedDisplayName.ToString(), RandB.ResolvedDisplayName.ToString());
	TestFalse(TEXT("Random name is non-empty"), RandA.ResolvedDisplayName.IsEmptyOrWhitespace());
	TestEqual(TEXT("Deterministic random gender"), RandA.ResolvedGender, RandB.ResolvedGender);
	TestEqual(TEXT("Deterministic random age"), RandA.ResolvedAge, RandB.ResolvedAge);
	TestTrue(TEXT("Random age within [20, 60]"), RandA.ResolvedAge >= 20 && RandA.ResolvedAge <= 60);
	TestTrue(TEXT("Random height within [155, 195]"), RandA.ResolvedHeightCm >= 155.0f && RandA.ResolvedHeightCm <= 195.0f);
	TestTrue(TEXT("Random weight within [48, 92]"), RandA.ResolvedWeightKg >= 48.0f && RandA.ResolvedWeightKg <= 92.0f);
	TestTrue(TEXT("Random height drives UniformScale (ResolvedHeightCm / 175.0)"),
		FMath::IsNearlyEqual(RandA.UniformScale, RandA.ResolvedHeightCm / 175.0f, 0.005f));

	// 验证 ASGAS_NPCPawn 服务端与客户端 OnRep 后 USGAS_NPCComponent 解析出完全一致的姓名、年龄、身高、体重
	CGAS_EditorTestUtils::FEditorTestWorldGuard WorldGuard(EWorldType::Game, TEXT("CGAS_PersonaOnRepWorld"));
	if (!TestTrue(TEXT("Persona test world created"), WorldGuard.IsValid())) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASGAS_NPCPawn* ServerPawn = WorldGuard.Get()->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FTransform::Identity, SpawnParams);
	ASGAS_NPCPawn* ClientPawn = WorldGuard.Get()->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FTransform::Identity, SpawnParams);
	if (!TestNotNull(TEXT("ServerPawn spawned"), ServerPawn) || !TestNotNull(TEXT("ClientPawn spawned"), ClientPawn)) return false;

	ServerPawn->SetReplicatedPawnInitData(Info, PersonaSeed);
	UCGAS_CharacterInitializer::ApplyPawnPresentationAndMovement(ServerPawn, Info, RandA);

	ClientPawn->SetReplicatedPawnInitData(Info, PersonaSeed);
	if (USGAS_NPCComponent* ClientComp = ClientPawn->GetSGASComponent()) ClientComp->OnRep_PawnInitData();

	if (ServerPawn->GetSGASComponent() && ClientPawn->GetSGASComponent())
	{
		TestEqual(TEXT("Client NPCComponent resolved name matches Server"),
			ClientPawn->GetSGASComponent()->GetResolvedCharacterName().ToString(),
			ServerPawn->GetSGASComponent()->GetResolvedCharacterName().ToString());
		TestEqual(TEXT("Client NPCComponent resolved age matches Server"),
			ClientPawn->GetSGASComponent()->GetResolvedAge(),
			ServerPawn->GetSGASComponent()->GetResolvedAge());
		TestTrue(TEXT("Client NPCComponent resolved height matches Server"),
			FMath::IsNearlyEqual(
				ClientPawn->GetSGASComponent()->GetResolvedHeightCm(),
				ServerPawn->GetSGASComponent()->GetResolvedHeightCm(),
				0.01f));
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 25: P0-13 & P0-14 Regression — Dual SCGAS_CharacterViewport Isolation & Safe Teardown
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_DualCharacterViewportIsolationAndSafeTeardownTest,
	"CoreGAS.Editor.CharacterViewport.DualViewportIsolationAndSafeTeardown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_DualCharacterViewportIsolationAndSafeTeardownTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_DualViewportTest"));
	TStrongObjectPtr<UCGAS_CharacterClassInfo> InfoA(NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_ViewportAlpha"), RF_Transient));
	TStrongObjectPtr<UCGAS_CharacterClassInfo> InfoB(NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_ViewportBeta"), RF_Transient));
	if (!TestTrue(TEXT("InfoA valid"), InfoA.IsValid()) || !TestTrue(TEXT("InfoB valid"), InfoB.IsValid())) return false;

	InfoA->ResetProfileForMode(ECGAS_CharacterRuntimeMode::FullGAS);
	InfoA->SetArchetypeMode(ECGAS_CharacterArchetypeMode::ConcreteCharacter);
	InfoA->PawnConfig.CollisionRadius = 45.0f;
	InfoA->PawnConfig.MaxMoveSpeed = 350.0f;
	InfoA->PersonaConfig.FullNameOverride = FText::FromString(TEXT("ViewportAlpha"));
	InfoA->PersonaConfig.HeightCm = 175.0f;
	InfoA->PersonaConfig.ReferenceHeightCm = 175.0f;
	InfoA->PersonaConfig.bLinkHeightToMeshScale = true;

	InfoB->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);
	InfoB->SetArchetypeMode(ECGAS_CharacterArchetypeMode::RandomTemplate);
	InfoB->PawnConfig.CollisionRadius = 68.0f;
	InfoB->PawnConfig.MaxMoveSpeed = 520.0f;
	InfoB->RandomGeneration.ScaleRange = FVector2D(1.15f, 1.35f);
	InfoB->RandomGeneration.bRandomizeHeight = false;
	InfoB->PersonaConfig.FullNameOverride = FText::FromString(TEXT("ViewportBeta"));
	InfoB->PersonaConfig.bLinkHeightToMeshScale = false;

	// 1. 同时创建两个 SCGAS_CharacterViewport 实例（完整 Editor 模式与 -NullRHI 降级模式均安全）
	TSharedPtr<SCGAS_CharacterViewport> ViewportA = SNew(SCGAS_CharacterViewport).ClassInfo(InfoA.Get());
	TSharedPtr<SCGAS_CharacterViewport> ViewportB = SNew(SCGAS_CharacterViewport).ClassInfo(InfoB.Get());
	if (!TestTrue(TEXT("ViewportA constructed"), ViewportA.IsValid()) || !TestTrue(TEXT("ViewportB constructed"), ViewportB.IsValid())) return false;

	// 2. 分别独立设置 Seed 与线框状态并刷新，验证两视口状态与预览解析互不干扰
	ViewportA->SetPreviewSeed(1001);
	ViewportA->SetShowCollisionWireframe(true);
	ViewportB->SetPreviewSeed(42);
	ViewportB->SetShowCollisionWireframe(false);
	ViewportA->RefreshPreview();
	ViewportB->RefreshPreview();

	TestEqual(TEXT("ViewportA keeps its preview seed"), ViewportA->GetCurrentPreviewSeed(), 1001);
	TestEqual(TEXT("ViewportB keeps its preview seed"), ViewportB->GetCurrentPreviewSeed(), 42);
	TestTrue(TEXT("ViewportA collision wireframe enabled"), ViewportA->IsShowingCollisionWireframe());
	TestFalse(TEXT("ViewportB collision wireframe disabled"), ViewportB->IsShowingCollisionWireframe());
	TestNearlyEqual(TEXT("ViewportA resolved CollisionRadius"), ViewportA->GetLastResolvedData().CollisionRadius, 45.0f, 0.01f);
	TestNearlyEqual(TEXT("ViewportB resolved CollisionRadius"), ViewportB->GetLastResolvedData().CollisionRadius, 68.0f, 0.01f);
	TestNearlyEqual(TEXT("ViewportA resolved MaxMoveSpeed"), ViewportA->GetLastResolvedData().MaxMoveSpeed, 350.0f, 0.01f);
	TestNearlyEqual(TEXT("ViewportB resolved MaxMoveSpeed"), ViewportB->GetLastResolvedData().MaxMoveSpeed, 520.0f, 0.01f);

	// 确认在非固定名修复下 GetTransientPackage() 不会产生同名覆写冲突对象
	TestNull(TEXT("No fixed-name CGAS_PreviewCollisionSphere colliding in TransientPackage"),
		FindObjectFast<UObject>(GetTransientPackage(), TEXT("CGAS_PreviewCollisionSphere")));
	TestNull(TEXT("No fixed-name CGAS_PreviewSkeletalMesh colliding in TransientPackage"),
		FindObjectFast<UObject>(GetTransientPackage(), TEXT("CGAS_PreviewSkeletalMesh")));
	TestNull(TEXT("No fixed-name CGAS_PreviewFallbackCylinder colliding in TransientPackage"),
		FindObjectFast<UObject>(GetTransientPackage(), TEXT("CGAS_PreviewFallbackCylinder")));

	// 随机掷骰仅影响 ViewportB，不影响 ViewportA
	const int32 RolledSeedB = ViewportB->RollRandomPreviewSeed();
	TestNotEqual(TEXT("ViewportB seed changed after RollRandomPreviewSeed"), RolledSeedB, 42);
	TestEqual(TEXT("ViewportB LastResolvedData seed matches rolled seed"), ViewportB->GetLastResolvedData().Seed, RolledSeedB);
	TestEqual(TEXT("ViewportA seed unaffected by ViewportB roll"), ViewportA->GetCurrentPreviewSeed(), 1001);
	TestNearlyEqual(TEXT("ViewportA CollisionRadius unaffected by ViewportB roll"), ViewportA->GetLastResolvedData().CollisionRadius, 45.0f, 0.01f);

	// 3. 交错释放 ViewportA -> GC -> 校验 ViewportB 仍可安全刷新与聚焦 -> 释放 ViewportB -> GC（验证 P0-14 逆序析构无 UAF）
	ViewportA.Reset();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	ViewportB->RefreshPreview();
	ViewportB->FocusViewportOnCharacter();
	TestNearlyEqual(TEXT("ViewportB still resolves valid CollisionRadius after ViewportA teardown"),
		ViewportB->GetLastResolvedData().CollisionRadius, 68.0f, 0.01f);

	ViewportB.Reset();
	InfoA.Reset();
	InfoB.Reset();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	TestFalse(TEXT("ViewportA released cleanly"), ViewportA.IsValid());
	TestFalse(TEXT("ViewportB released cleanly"), ViewportB.IsValid());
	return true;
}

// -----------------------------------------------------------------------------
// Test 26: P0-15 Regression — SCGAS_PresetPickerDlg List Rows Render Non-Null Content
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_PresetPickerDlgRowsHaveNonEmptyContentTest,
	"CoreGAS.Editor.PresetPicker.RowsHaveNonEmptyContent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_PresetPickerDlgRowsHaveNonEmptyContentTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const TArray<FCGAS_CharacterPresetDescription>& Presets = FCGAS_CharacterPresetRegistry::GetAvailablePresets();
	TestTrue(TEXT("Preset registry provides built-in presets"), Presets.Num() >= 6);

	if (!FSlateApplication::IsInitialized())
	{
		AddInfo(TEXT("SlateApplication is not initialized; skipping SCGAS_PresetPickerDlg widget tree verification."));
		return true;
	}

	UPackage* TestPackage = CGAS_EditorTestUtils::MakeUniqueTransientPackage(TEXT("CGAS_PresetPickerRowTest"));
	UCGAS_CharacterClassInfo* TargetInfo = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_PresetPickerTarget"), RF_Transient);
	if (!TestNotNull(TEXT("TargetInfo created"), TargetInfo)) return false;

	TSharedRef<SCGAS_PresetPickerDlg> PickerDlg = SNew(SCGAS_PresetPickerDlg)
		.TargetClassInfo(TargetInfo);

	TSharedPtr<STableViewBase> TableView = CGAS_EditorTestUtils::FindFirstTableView(PickerDlg);
	if (!TestTrue(TEXT("SCGAS_PresetPickerDlg contains preset SListView"), TableView.IsValid())) return false;

	// 驱动 SListView 预排版并 Tick，生成全部预设行 STableRow（兼容 -NullRHI Headless）
	PickerDlg->SlatePrepass(1.0f);
	TableView->SlatePrepass(1.0f);
	const FGeometry ListGeometry = FGeometry::MakeRoot(FVector2f(600.0f, 1600.0f), FSlateLayoutTransform());
	TableView->Tick(ListGeometry, 0.0, 0.016f);

	const int32 GeneratedRows = TableView->GetNumGeneratedChildren();
	TestEqual(TEXT("Generated row count matches preset count"), GeneratedRows, Presets.Num());

	for (int32 RowIdx = 0; RowIdx < GeneratedRows; ++RowIdx)
	{
		TSharedPtr<SWidget> RowWidget = TableView->GetGeneratedChildAt(RowIdx);
		if (!TestTrue(*FString::Printf(TEXT("Preset row %d widget is valid"), RowIdx), RowWidget.IsValid())) continue;

		FChildren* RowChildren = RowWidget->GetChildren();
		const bool bHasChildSlot = (RowChildren != nullptr && RowChildren->Num() > 0);
		if (!TestTrue(*FString::Printf(TEXT("Preset row %d has child slot"), RowIdx), bHasChildSlot)) continue;

		const TSharedRef<SWidget> RowContent = RowChildren->GetChildAt(0);
		TestNotEqual(*FString::Printf(TEXT("Preset row %d content is not SNullWidget"), RowIdx),
			RowContent, TSharedRef<SWidget>(SNullWidget::NullWidget));

		const int32 NonEmptyTexts = CGAS_EditorTestUtils::CountNonEmptyTextBlocks(RowContent);
		TestTrue(*FString::Printf(TEXT("Preset row %d contains visible text blocks (found %d)"), RowIdx, NonEmptyTexts),
			NonEmptyTexts >= 2);
	}

	return true;
}

#endif

