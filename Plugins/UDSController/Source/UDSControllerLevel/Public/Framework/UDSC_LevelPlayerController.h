// Copyright (c) 2026 Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Actors/UDSC_LevelTestActors.h"
#include "UDSC_LevelPlayerController.generated.h"

class UUDSC_LevelHUDWidget;
class UUDSC_LevelControlCenterWidget;
class UUDSC_LevelCalendarForecastWidget;
class UUDSC_LevelWeatherSettingsWidget;

/**
 * Showcase & QA PlayerController for UDSCLevel.
 * Manages the HUD, full-screen Control Center ([Tab]), Calendar Forecast UI ([C]),
 * Weather Settings UI ([O]), 3D actor interaction ([F]), and Server authority RPCs.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AUDSC_LevelPlayerController();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void SetupInputComponent() override;

	static FName MakeCalendarPauseTokenForPlayer(const APlayerState* InPlayerState);
	void ReleaseCalendarPauseTokenOnServer();

	// ========================================================================
	// UI & Modal Management
	// ========================================================================
	void EnsureRuntimeWidgetsCreated();

	void SetControlCenterOpen(bool bOpen, int32 TabIndex = -1);
	void ToggleControlCenter();
	void OpenControlCenterAtTab(int32 TabIndex);
	void CloseControlCenter();
	bool IsControlCenterOpen() const { return bIsControlCenterOpen; }

	void SetCalendarForecastOpen(bool bOpen);
	void ToggleCalendarForecastUI();
	void CloseCalendarForecastUI();
	bool IsCalendarForecastOpen() const { return bIsForecastOpen; }

	void SetWeatherSettingsOpen(bool bOpen);
	void ToggleWeatherSettingsUI();
	void CloseWeatherSettingsUI();
	bool IsWeatherSettingsOpen() const { return bIsSettingsOpen; }

	bool IsAnyModalOpen() const { return bIsControlCenterOpen || bIsForecastOpen || bIsSettingsOpen; }
	void UpdateInputModeForVisiblePanels();

	void ToggleDisplayLanguage();
	bool IsUsingChinese() const { return bUseChineseLanguage; }

	void ShowToastMessage(const FString& InMessage, const FLinearColor& InColor = FLinearColor(0.2f, 0.9f, 0.55f, 1.0f));

	UUDSC_LevelHUDWidget* GetHUDWidget() const { return HUDWidget; }
	UUDSC_LevelControlCenterWidget* GetControlCenterWidget() const { return ControlCenterWidget; }
	UUDSC_LevelCalendarForecastWidget* GetCalendarForecastWidget() const { return CalendarForecastWidget; }
	UUDSC_LevelWeatherSettingsWidget* GetWeatherSettingsWidget() const { return WeatherSettingsWidget; }
	AActor* GetFocusedInteractActor() const { return FocusedInteractActor.Get(); }

	// ========================================================================
	// Sleep Consensus & Bed Exhibit Entry Points
	// ========================================================================
	UFUNCTION(BlueprintCallable, Category = "UDSCLevel|Sleep")
	void RequestEnterBedAt(AUDSC_BedActor* BedActor);

	UFUNCTION(BlueprintCallable, Category = "UDSCLevel|Sleep")
	void RequestLeaveBed();

	UFUNCTION(Client, Reliable)
	void ClientSetSleepModeInputActive(bool bActive);

	UFUNCTION()
	void ApplySleepModeInputActivePayload(bool bActive);

	bool IsLocalPlayerSleeping() const;

	// ========================================================================
	// Interaction & Local/Server Execution Entry Points
	// ========================================================================
	void TryInteractWithFocusedActor();
	void ExecutePedestalAction(EUDSC_PedestalActionType ActionType, AUDSC_LevelInteractPedestal* OptionalPedestal = nullptr);
	void TeleportToZoneByIndex(int32 ZoneIndex);
	void TeleportPlayer(const FVector& TargetLocation, const FRotator& TargetRotation, const FString& ZoneLabel);
	bool CanTriggerOverlapTeleport(double CooldownSeconds = 1.2) const;
	void TeleportToZone0() { if (!IsAnyModalOpen()) TeleportToZoneByIndex(0); }
	void TeleportToZone1() { if (!IsAnyModalOpen()) TeleportToZoneByIndex(1); }
	void TeleportToZone2() { if (!IsAnyModalOpen()) TeleportToZoneByIndex(2); }
	void TeleportToZone3() { if (!IsAnyModalOpen()) TeleportToZoneByIndex(3); }
	void TeleportToZone4() { if (!IsAnyModalOpen()) TeleportToZoneByIndex(4); }
	void TeleportToZone5() { if (!IsAnyModalOpen()) TeleportToZoneByIndex(5); }
	void TeleportToZone6() { if (!IsAnyModalOpen()) TeleportToZoneByIndex(6); }
	void TeleportToZone7() { if (!IsAnyModalOpen()) TeleportToZoneByIndex(7); }
	void TeleportToZone8() { if (!IsAnyModalOpen()) TeleportToZoneByIndex(8); }
	void ToggleQuickClockPause();
	void RequestAdvanceNextDay();

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "UDSCLevel|Interaction")
	float InteractionTraceDistance = 950.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "UDSCLevel|Interaction")
	float InteractionSweepRadius = 28.0f;

	// ========================================================================
	// Server Authority RPCs
	// ========================================================================
	UFUNCTION(Server, Reliable)
	void Server_SetDisplayLanguage(bool bInUseChinese);

	UFUNCTION(Server, Reliable)
	void Server_ExecutePedestalAction(EUDSC_PedestalActionType ActionType, AUDSC_LevelInteractPedestal* OptionalPedestal);

	UFUNCTION(Server, Reliable)
	void Server_TeleportToZone(int32 ZoneIndex);

	UFUNCTION(Server, Reliable)
	void Server_TeleportPlayer(FVector TargetLocation, FRotator TargetRotation, const FString& ZoneLabel);

	UFUNCTION(Server, Reliable)
	void Server_SetTimeOfDay(float NewTimeOfDay);

	UFUNCTION(Server, Reliable)
	void Server_SetClockWindowAndCadence(
		float StartTime,
		float StopTime,
		float FullDaySeconds,
		float CadenceMinutes,
		float TimeSpeed,
		bool bAdvancementEnabled);

	UFUNCTION(Server, Reliable)
	void Server_TogglePauseToken(FName ReasonToken);

	UFUNCTION(Server, Reliable)
	void Server_SetPauseToken(FName ReasonToken, bool bPaused);

	UFUNCTION(Server, Reliable)
	void Server_SetSleepAtBed(AUDSC_BedActor* BedActor, bool bWantsToSleep);

	UFUNCTION(Server, Reliable)
	void Server_ClearAllPauseTokens();

	UFUNCTION(Server, Reliable)
	void Server_SetCalendarModeAndSchedule(
		uint8 ModeByte,
		int32 FixedDays,
		bool bRandomizeTown,
		int32 RandomSeed);

	UFUNCTION(Server, Reliable)
	void Server_JumpToDate(int32 Year, int32 Month, int32 Day, float TimeOfDay);

	UFUNCTION(Server, Reliable)
	void Server_AdvanceToNextDay();

	UFUNCTION(Server, Reliable)
	void Server_SetClimateSourceAndGranularity(uint8 SourceByte, uint8 GranularityByte, bool bRecompileBaked);

	UFUNCTION(Server, Reliable)
	void Server_ResampleCurrentSlotWeather();

	UFUNCTION(Server, Reliable)
	void Server_UpdateContinuityAndSolar(
		FUDSC_WeatherContinuityRules ContinuityRules,
		FUDSC_SolarSimulationSettings SolarSettings);

	UFUNCTION(Server, Reliable)
	void Server_ForceWeatherById(FName WeatherId, float TransitionSeconds);

	UFUNCTION(Server, Reliable)
	void Server_LoadPresetProfileByIndex(int32 PresetIndex);

	UFUNCTION(Server, Reliable)
	void Server_ApplyCustomSkyProfile(
		bool bVisualsActive,
		bool bRealSun,
		bool bRealMoon,
		bool bRealStars,
		float CloudCoverage,
		float CloudSpeed,
		float LayerHeightScale,
		float WispsOpacityScale,
		float MoonScale,
		float StarsIntensity,
		float AuroraIntensity,
		float FogExtinction,
		float MaxDustCoverage,
		float WindIntensity,
		float AbsorptionScale,
		float MaxSnowCoverage,
		float MaxMaterialWetness,
		float LightningFlashScale);

	UFUNCTION(Server, Reliable)
	void Server_RunQAStressSuite(int32 SuiteIndex);

	UFUNCTION(Client, Reliable)
	void Client_NotifyActionResult(const FString& ResultMessage, FLinearColor ToastColor);

protected:
	void UpdateInteractionFocus();
	void RefreshInputModeForModals() { UpdateInputModeForVisiblePanels(); }
	void ExecuteServerTeleport(const FVector& TargetLocation, const FRotator& TargetRotation, const FString& ZoneLabel);
	void RecordTeleportTimestamp();
	bool PassesRemoteRpcRateLimit(double WindowSeconds = 0.5, int32 MaxBurst = 16);

	UFUNCTION()
	void HandleControlCenterCloseRequested();

	UFUNCTION()
	void HandleForecastModalCloseRequested();

	UFUNCTION()
	void HandleSettingsModalCloseRequested();

private:
	UPROPERTY(Transient)
	TObjectPtr<UUDSC_LevelHUDWidget> HUDWidget;

	UPROPERTY(Transient)
	TObjectPtr<UUDSC_LevelControlCenterWidget> ControlCenterWidget;

	UPROPERTY(Transient)
	TObjectPtr<UUDSC_LevelCalendarForecastWidget> CalendarForecastWidget;

	UPROPERTY(Transient)
	TObjectPtr<UUDSC_LevelWeatherSettingsWidget> WeatherSettingsWidget;

	TWeakObjectPtr<AActor> FocusedInteractActor;

	FName ActiveCalendarPauseToken = NAME_None;
	double LastTeleportServerTime = -10.0;
	double RemoteRpcWindowStartTime = -10.0;
	int32 RemoteRpcWindowCount = 0;
	bool bIsControlCenterOpen = false;
	bool bIsForecastOpen = false;
	bool bIsSettingsOpen = false;
	bool bUseChineseLanguage = true;
	bool bLocalSleepModeActive = false;
	bool bObservedServerSleeping = false;
};
