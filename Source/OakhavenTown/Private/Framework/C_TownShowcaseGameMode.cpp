// Copyright @Cooker Dev

#include "Framework/C_TownShowcaseGameMode.h"

#include "Actors/C_TownShowcasePlayerCharacter.h"
#include "Data/GWM_MapDataAsset.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/C_TownShowcasePlayerController.h"
#include "OakhavenTownModule.h"
#include "Settings/C_DeveloperSettings.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	int32 GActiveShowcaseOverrideRefCount = 0;
	uint64 GNextShowcaseOverrideToken = 0;
	bool GHasSavedPriorOverrideSnapshot = false;
	bool GExternalOverrideDetected = false;
	bool GApplyingInternalShowcaseOverride = false;
	UC_DeveloperSettings::FC_RuntimeConfigOverrideSnapshot GSavedPriorOverrideSnapshot;
	FDelegateHandle GExternalSettingsChangedHandle;

	void HandleExternalCookerSettingsChanged()
	{
		if (!GApplyingInternalShowcaseOverride)
		{
			GExternalOverrideDetected = true;
		}
	}
}

AC_TownShowcaseGameMode::AC_TownShowcaseGameMode()
{
	DefaultPawnClass = AC_TownShowcasePlayerCharacter::StaticClass();
	static ConstructorHelpers::FClassFinder<APawn> ShowcasePawnFinder(
		TEXT("/Game/0_Cooker/OakhavenTown/Game/BP_C_TownShowcaseChar.BP_C_TownShowcaseChar_C"));
	if (ShowcasePawnFinder.Class) DefaultPawnClass = ShowcasePawnFinder.Class;

	PlayerControllerClass = AC_TownShowcasePlayerController::StaticClass();
	static ConstructorHelpers::FClassFinder<APlayerController> ShowcasePCFinder(
		TEXT("/Game/0_Cooker/OakhavenTown/Game/BP_C_TownShowcasePC.BP_C_TownShowcasePC_C"));
	if (ShowcasePCFinder.Class) PlayerControllerClass = ShowcasePCFinder.Class;
}

uint64 AC_TownShowcaseGameMode::AcquireShowcaseConfigOverride(float StartTimeOfDay, float DayRealSeconds, bool bUpdateIfActive)
{
	if (GActiveShowcaseOverrideRefCount == 0)
	{
		GSavedPriorOverrideSnapshot = UC_DeveloperSettings::CaptureRuntimeConfigOverrideSnapshot();
		GHasSavedPriorOverrideSnapshot = true;
		GExternalOverrideDetected = false;
		GExternalSettingsChangedHandle = UC_DeveloperSettings::OnSettingsChangedNative().AddStatic(
			&HandleExternalCookerSettingsChanged);
	}

	++GActiveShowcaseOverrideRefCount;

	if ((GActiveShowcaseOverrideRefCount == 1 || bUpdateIfActive) && !GExternalOverrideDetected)
	{
		FC_FeatureConfig ShowcaseConfig = UC_DeveloperSettings::GetActiveConfig();
		ShowcaseConfig.bEnableRestaurantSystem = false;
		ShowcaseConfig.bEnableDiningSystem = false;
		ShowcaseConfig.bAutoPassOutAtSleepDeadline = false;
		ShowcaseConfig.TownDayStartTimeOfDay = FMath::Clamp(StartTimeOfDay, 0.0f, 2400.0f);
		ShowcaseConfig.TownDayRealSeconds = FMath::Max(60.0f, DayRealSeconds);

		TGuardValue<bool> InternalGuard(GApplyingInternalShowcaseOverride, true);
		UC_DeveloperSettings::SetRuntimeFeatureConfigOverride(ShowcaseConfig);
	}

	return ++GNextShowcaseOverrideToken;
}

void AC_TownShowcaseGameMode::ReleaseShowcaseConfigOverride(uint64& InOutToken)
{
	if (InOutToken == 0) return;
	InOutToken = 0;

	if (GActiveShowcaseOverrideRefCount <= 0) return;
	--GActiveShowcaseOverrideRefCount;

	if (GActiveShowcaseOverrideRefCount == 0)
	{
		if (GExternalSettingsChangedHandle.IsValid())
		{
			UC_DeveloperSettings::OnSettingsChangedNative().Remove(GExternalSettingsChangedHandle);
			GExternalSettingsChangedHandle.Reset();
		}

		if (!GExternalOverrideDetected && GHasSavedPriorOverrideSnapshot)
		{
			TGuardValue<bool> InternalGuard(GApplyingInternalShowcaseOverride, true);
			UC_DeveloperSettings::RestoreRuntimeConfigOverrideSnapshot(GSavedPriorOverrideSnapshot);
		}

		GHasSavedPriorOverrideSnapshot = false;
		GExternalOverrideDetected = false;
	}
}

void AC_TownShowcaseGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	// 在 GameState::PostInitializeComponents 之前以引用计数方式施加展示配置覆写（静默餐厅功能，并在离场时恢复先前快照）
	if (ShowcaseConfigToken == 0)
	{
		ShowcaseConfigToken = AcquireShowcaseConfigOverride(ShowcaseStartTimeOfDay, ShowcaseTownDayRealSeconds, true);
	}

	// 在任何 HUD / 小地图 / 世界地图构造前，优先为橡木港展示关卡注入专属 GWM 地图配置
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			static const TCHAR* OakhavenMapAssetPath = TEXT("/Game/0_Cooker/OakhavenTown/Data/Map/DA_GWM_OakhavenTown.DA_GWM_OakhavenTown");
			if (UGWM_MapDataAsset* OakhavenMapData = LoadObject<UGWM_MapDataAsset>(nullptr, OakhavenMapAssetPath))
			{
				for (const FGWM_MapTileConfig& Tile : OakhavenMapData->MapTiles)
				{
					if (!Tile.TileTexture.IsNull()) Tile.TileTexture.LoadSynchronous();
				}
				if (!OakhavenMapData->PlaceholderTileTexture.IsNull()) OakhavenMapData->PlaceholderTileTexture.LoadSynchronous();
				MapSub->SetMapDataAsset(OakhavenMapData);
				MapSub->PreloadTileTexturesForAsset(OakhavenMapData);
				UE_LOG(LogOakhavenTown, Display, TEXT("[OakhavenGWM] InitGame bound '%s' (Tiles=%d)."),
					*OakhavenMapData->GetPathName(), OakhavenMapData->MapTiles.Num());
			}
		}
	}

	Super::InitGame(MapName, Options, ErrorMessage);
}

void AC_TownShowcaseGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReleaseShowcaseConfigOverride(ShowcaseConfigToken);
	Super::EndPlay(EndPlayReason);
}
