// Copyright @Xilan

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Settings/HB_ConfigDataAsset.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Settings/HBF_FarmingSettings.h"
#include "Solvers/HB_PlacementValidation.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Subsystems/HBT_TemplateAuthorityService.h"
#include "Subsystems/HBT_TemplateSubsystem.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Types/HB_Tags.h"

namespace
{
	struct FScopedHBConfigOverride
	{
		explicit FScopedHBConfigOverride(const FHB_FeatureConfig& InConfig)
		{
			UHB_DeveloperSettings::SetRuntimeFeatureConfigOverride(InConfig);
		}

		explicit FScopedHBConfigOverride(const UHB_ConfigDataAsset* InPresetAsset)
		{
			UHB_DeveloperSettings::SetRuntimeConfigOverride(InPresetAsset);
		}

		~FScopedHBConfigOverride()
		{
			UHB_DeveloperSettings::ClearRuntimeConfigOverride();
		}
	};

	struct FScopedHBTestWorld
	{
		UWorld* World = nullptr;

		FScopedHBTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, FName(TEXT("HB_SettingsTestWorld")));
			if (World)
			{
				FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
				WorldContext.SetCurrentWorld(World);
				World->InitializeActorsForPlay(FURL());
				World->BeginPlay();
			}
		}

		~FScopedHBTestWorld()
		{
			if (World)
			{
				GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
				World = nullptr;
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHB_DeveloperSettingsRegistrationAndPresetsTest,
	"HomelandBuilder.Settings.RegistrationAndPresets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHB_DeveloperSettingsRegistrationAndPresetsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const UHB_DeveloperSettings* DevSettings = UHB_DeveloperSettings::Get();
	TestNotNull(TEXT("UHB_DeveloperSettings CDO exists"), DevSettings);
	if (!DevSettings) return false;

	TestEqual(TEXT("UHB_DeveloperSettings ContainerName is Project"), DevSettings->GetContainerName(), FName(TEXT("Project")));
	TestEqual(TEXT("UHB_DeveloperSettings CategoryName is Plugins"), DevSettings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("UHB_DeveloperSettings SectionName is HomelandBuilder"), DevSettings->GetSectionName(), FName(TEXT("HomelandBuilder")));

	const UHB_BuildModeSettings* BuildModeSettings = GetDefault<UHB_BuildModeSettings>();
	TestNotNull(TEXT("UHB_BuildModeSettings CDO exists"), BuildModeSettings);
	if (BuildModeSettings)
	{
		TestEqual(TEXT("UHB_BuildModeSettings CategoryName is Plugins"), BuildModeSettings->GetCategoryName(), FName(TEXT("Plugins")));
	}

	const UHBF_FarmingSettings* FarmingSettings = GetDefault<UHBF_FarmingSettings>();
	TestNotNull(TEXT("UHBF_FarmingSettings CDO exists"), FarmingSettings);
	if (FarmingSettings)
	{
		TestEqual(TEXT("UHBF_FarmingSettings CategoryName is Plugins"), FarmingSettings->GetCategoryName(), FName(TEXT("Plugins")));
	}

	const UHB_ConfigDataAsset* RealisticAsset = UHB_ConfigDataAsset::MakeRealisticPreset();
	TestNotNull(TEXT("Realistic preset asset created"), RealisticAsset);
	if (!RealisticAsset) return false;
	const FHB_FeatureConfig& Realistic = RealisticAsset->Config;
	TestTrue(TEXT("Realistic preset enables placement budget"), Realistic.BuildPlacement.bEnablePlacementBudget);
	TestTrue(TEXT("Realistic preset requires parcel ownership"), Realistic.NetworkAndSecurity.bRequireParcelOwnership);
	TestTrue(TEXT("Realistic preset enables drought wither"), Realistic.Farming.bEnableDroughtWither);
	TestTrue(TEXT("Realistic preset enables template resource cost"), Realistic.TemplateConstruction.bEnableTemplateResourceCost);

	const UHB_ConfigDataAsset* SandboxAsset = UHB_ConfigDataAsset::MakeCreativeSandboxPreset();
	TestNotNull(TEXT("Sandbox preset asset created"), SandboxAsset);
	if (!SandboxAsset) return false;
	const FHB_FeatureConfig& Sandbox = SandboxAsset->Config;
	TestFalse(TEXT("Sandbox preset disables placement budget"), Sandbox.BuildPlacement.bEnablePlacementBudget);
	TestFalse(TEXT("Sandbox preset disables ownership requirement"), Sandbox.NetworkAndSecurity.bRequireParcelOwnership);
	TestFalse(TEXT("Sandbox preset disables drought wither"), Sandbox.Farming.bEnableDroughtWither);
	TestFalse(TEXT("Sandbox preset disables template resource cost"), Sandbox.TemplateConstruction.bEnableTemplateResourceCost);
	TestEqual(TEXT("Sandbox preset sets instant template build days scale to 0"), Sandbox.TemplateConstruction.GlobalTemplateBuildDaysScale, 0.0f);

	const UHB_ConfigDataAsset* MinimalAsset = UHB_ConfigDataAsset::MakeMinimalPerformancePreset();
	TestNotNull(TEXT("Minimal preset asset created"), MinimalAsset);
	if (!MinimalAsset) return false;
	const FHB_FeatureConfig& Minimal = MinimalAsset->Config;
	TestFalse(TEXT("Minimal preset disables ceiling cutaway"), Minimal.SessionAndPresentation.bEnableCeilingCutaway);
	TestFalse(TEXT("Minimal preset disables undo/redo"), Minimal.BuildEditing.bEnableUndoRedo);
	TestFalse(TEXT("Minimal preset disables crop spreading"), Minimal.Farming.bEnableCropSpreading);
	TestFalse(TEXT("Minimal preset disables wild crop spawn"), Minimal.Farming.bEnableWildCropSpawn);

	{
		FScopedHBConfigOverride OverrideScope(SandboxAsset);
		TestFalse(TEXT("GetActiveConfig reflects sandbox asset override"), UHB_DeveloperSettings::GetActiveConfig().BuildPlacement.bEnablePlacementBudget);
	}
	TestTrue(TEXT("Runtime override cleared on scope exit"), UHB_DeveloperSettings::GetActiveConfig().BuildPlacement.bEnablePlacementBudget);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHB_DeveloperSettingsRuntimeTogglesTest,
	"HomelandBuilder.Settings.RuntimeFeatureToggles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHB_DeveloperSettingsRuntimeTogglesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. ValidatePlacement respects bEnableBuildingPlacement
	{
		FHB_FeatureConfig DisabledBuildConfig;
		DisabledBuildConfig.BuildPlacement.bEnableBuildingPlacement = false;
		FScopedHBConfigOverride OverrideScope(DisabledBuildConfig);

		FBuildPlacementQuery Query;
		Query.PlacementContext.ParcelDefinition.ParcelId = FParcelId(FGuid::NewGuid());
		const FBuildPlacementValidationResult Report = UHB_PlacementValidationLibrary::ValidatePlacement(Query);
		TestFalse(TEXT("Placement rejected when bEnableBuildingPlacement is false"), Report.IsAllowed());
	}

	// 2. FarmingSubsystem & TemplateAuthorityService respect toggles and multipliers
	FScopedHBTestWorld TestWorld;
	TestNotNull(TEXT("TestWorld created"), TestWorld.World);
	if (!TestWorld.World) return false;

	UHBF_FarmingSubsystem* FarmingSub = TestWorld.World->GetSubsystem<UHBF_FarmingSubsystem>();
	UHBT_TemplateAuthorityService* TemplateAuth = TestWorld.World->GetSubsystem<UHBT_TemplateAuthorityService>();
	UHBT_TemplateSubsystem* TemplateSub = TestWorld.World->GetSubsystem<UHBT_TemplateSubsystem>();
	TestNotNull(TEXT("FarmingSubsystem exists"), FarmingSub);
	TestNotNull(TEXT("TemplateAuthorityService exists"), TemplateAuth);
	TestNotNull(TEXT("TemplateSubsystem exists"), TemplateSub);

	if (FarmingSub)
	{
		const FGuid SoilId = FGuid::NewGuid();
		FHBF_SoilData SoilData;
		SoilData.OwningObjectId = FPlacedObjectId(SoilId);
		SoilData.OwningParcel = FParcelId(FGuid::NewGuid());
		SoilData.bIsWatered = false;
		FarmingSub->SetSoilData(SoilId, SoilData);

		FHB_FeatureConfig DisabledFarmConfig;
		DisabledFarmConfig.Farming.bEnableFarmingSystem = false;
		{
			FScopedHBConfigOverride OverrideScope(DisabledFarmConfig);
			FPlacedObjectId TargetPlantId;
			UHBF_PlantAssetDefinition* OutPlantDef = nullptr;
			FHB_SnapSocketHandle FreeSocket;
			FTransform PlantingTransform;
			FGameplayTag FertTag;
			int32 FertDays = 0;
			FText DisplayText;

			const EHBF_SoilInteractionAction Action = UHBF_FarmingSubsystem::DetermineSoilInteraction(
				TestWorld.World,
				SoilId,
				FGameplayTag::EmptyTag,
				nullptr,
				TargetPlantId,
				OutPlantDef,
				FreeSocket,
				PlantingTransform,
				FertTag,
				FertDays,
				DisplayText);
			TestEqual(TEXT("Soil interaction returns None when bEnableFarmingSystem is false"), Action, EHBF_SoilInteractionAction::None);
			TestFalse(TEXT("ApplyFertilizerToSoil blocked when bEnableFarmingSystem is false"),
				FarmingSub->ApplyFertilizerToSoil(SoilId, HB_Tags::Surface::Soil, 3));
		}

		FHB_FeatureConfig DisabledFertConfig;
		DisabledFertConfig.Farming.bEnableFertilizerSystem = false;
		{
			FScopedHBConfigOverride OverrideScope(DisabledFertConfig);
			TestFalse(TEXT("ApplyFertilizerToSoil blocked when bEnableFertilizerSystem is false"),
				FarmingSub->ApplyFertilizerToSoil(SoilId, HB_Tags::Surface::Soil, 3));
		}
	}

	if (TemplateAuth && TemplateSub)
	{
		FHB_FeatureConfig DisabledTemplateConfig;
		DisabledTemplateConfig.TemplateConstruction.bEnableTemplateSystem = false;
		FScopedHBConfigOverride OverrideScope(DisabledTemplateConfig);

		const FHBT_TemplateResult OrderRes = TemplateAuth->TryPlaceOrder(
			FParcelId(FGuid::NewGuid()),
			FPrimaryAssetId(TEXT("HBT_Template"), TEXT("TestTemplate")),
			nullptr);
		TestFalse(TEXT("TryPlaceOrder rejected when bEnableTemplateSystem is false"), OrderRes.bSuccess);
		TestEqual(TEXT("AdvanceDays returns 0 when bEnableTemplateSystem is false"), TemplateSub->AdvanceDays(3), 0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
