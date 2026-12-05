// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Subsystems/HB_BuildModeSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeInputHintCondensesWASDTest,
	"HomelandBuilder.BuildPanel.InputHints.CondensesWASD",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeInputHintCondensesWASDTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FText DisplayName = UHB_BuildModeSubsystem::FormatActionKeysDisplayNameForHint(
		{ EKeys::W, EKeys::S, EKeys::D, EKeys::A });

	TestEqual(TEXT("Move camera hint uses the player-facing WASD label"), DisplayName.ToString(), FString(TEXT("WASD")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeInputHintUsesFriendlyMouseWheelTest,
	"HomelandBuilder.BuildPanel.InputHints.UsesFriendlyMouseWheel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeInputHintUsesFriendlyMouseWheelTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FText DisplayName = UHB_BuildModeSubsystem::FormatActionKeysDisplayNameForHint({ EKeys::MouseWheelAxis });

	TestEqual(TEXT("Zoom camera hint hides the raw axis key name"), DisplayName.ToString(), FString(TEXT("鼠标滚轮")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeInputHintJoinsCancelKeysTest,
	"HomelandBuilder.BuildPanel.InputHints.JoinsCancelKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeInputHintJoinsCancelKeysTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FText DisplayName = UHB_BuildModeSubsystem::FormatActionKeysDisplayNameForHint(
		{ EKeys::RightMouseButton, EKeys::Escape });

	TestEqual(TEXT("Cancel build hint shows all configured keys"), DisplayName.ToString(), FString(TEXT("鼠标右键 / Escape")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemFallbackIMCToggleCutawayKeyTest,
	"HomelandBuilder.BuildMode.FallbackIMCMapsToggleCutawayKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemFallbackIMCToggleCutawayKeyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("LocalPlayer allocation"), LocalPlayer)) return false;

	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem allocation"), Subsystem)) return false;

	UInputMappingContext* FallbackIMC = NewObject<UInputMappingContext>(Subsystem, TEXT("IMC_TestFallback"));
	UInputAction* TestCutawayAction = NewObject<UInputAction>(Subsystem, TEXT("IA_TestCutaway"));
	Subsystem->ToggleCutawayAction = TestCutawayAction;

	Subsystem->EnsureBuildModeMappingContextDefaults(FallbackIMC);

	bool bFoundCutawayHKey = false;
	for (const FEnhancedActionKeyMapping& Mapping : FallbackIMC->GetMappings())
	{
		if (Mapping.Action == TestCutawayAction && Mapping.Key == EKeys::H)
		{
			bFoundCutawayHKey = true;
			break;
		}
	}

	TestTrue(TEXT("Fallback IMC must map ToggleCutawayAction to EKeys::H"), bFoundCutawayHKey);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
