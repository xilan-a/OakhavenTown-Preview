// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Types/UDSC_CalendarTypes.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "UDSC_TimeWeatherComponent.generated.h"

class UUDSC_CalendarConfigAsset;
class UUDSC_ClimateProfileAsset;
class UUDSC_SkyWeatherProfile;
class AUDSC_BedActor;
class AController;
class APlayerController;
class APlayerState;

/**
 * Replicated authoritative calendar, clock window, and weather state container.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_TimeWeatherState
{
	GENERATED_BODY()

	// --- Calendar Date ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Calendar")
	FUDSC_CalendarDate CurrentDate;

	/** Direct year value matching CurrentDate.Year. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Calendar")
	int32 Year = 2026;

	/** Direct month value matching CurrentDate.Month (1-12). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Calendar", meta=(ClampMin=1, ClampMax=12))
	int32 Month = 1;

	/** Direct day value matching CurrentDate.Day (1-31). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Calendar", meta=(ClampMin=1, ClampMax=31))
	int32 Day = 1;

	/** Day of week: 0 = Monday, ..., 6 = Sunday. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Calendar", meta=(ClampMin=0, ClampMax=6))
	int32 DayOfWeek = 0;

	/** Total cumulative days advanced since calendar initialization. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Calendar", meta=(ClampMin=0))
	int32 TotalDaysAdvanced = 0;

	/** Total scheduled days in the current month. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Calendar")
	int32 MonthDayCount = 0;

	/** Completed scheduled days in the current month. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Calendar")
	int32 CompletedDaysInMonth = 0;

	// --- Clock & Windowing ---
	/** Current time of day in hundredths of hours (e.g. 800.0f = 08:00, 2400.0f = 24:00, up to 2600.0f = 02:00 late night). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock", meta=(ClampMin=0.0, ClampMax=2600.0))
	float TimeOfDay = 800.0f;

	/** Alias for TimeOfDay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock", meta=(ClampMin=0.0, ClampMax=2600.0))
	float CurrentTimeOfDay = 800.0f;

	/** Daily window start time (e.g. 800.0f = 08:00 wake-up). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock", meta=(ClampMin=0.0, ClampMax=2600.0))
	float ClockStartTime = 800.0f;

	/** Alias for ClockStartTime. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock", meta=(ClampMin=0.0, ClampMax=2600.0))
	float StartTimeOfDay = 800.0f;

	/** Daily window stop/deadline time (e.g. 2400.0f = 24:00 or 2600.0f = 02:00 pass-out deadline). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock", meta=(ClampMin=0.0, ClampMax=2600.0))
	float ClockStopTime = 2400.0f;

	/** Alias for ClockStopTime. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock", meta=(ClampMin=0.0, ClampMax=2600.0))
	float StopTimeOfDay = 2400.0f;

	/** Real-world seconds elapsed for a full 24-hour cycle (default: 240.0s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock", meta=(ClampMin=1.0))
	float FullDayRealSeconds = 240.0f;

	/** Multiplier applied to clock progression rate (default: 1.0f). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock", meta=(ClampMin=0.0))
	float TimeSpeed = 1.0f;

	/** Update interval in game minutes per tick step (default: 10.0m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock", meta=(ClampMin=1.0))
	float ClockUpdateGameMinutes = 10.0f;

	/** True if the clock is paused by any active pause token. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock")
	bool bClockPaused = false;

	/** Alias for bClockPaused. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock")
	bool bIsPaused = false;

	/** Latched flag indicating whether ClockStopTime has been reached for this cycle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock")
	bool bClockStopReached = false;

	/** True if automatic clock advancement is enabled (replicated so clients mirror server sky animation). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Clock")
	bool bClockAdvancementEnabled = true;

	/** Monotonic counter incremented on authoritative time jumps/resets (excludes routine AdvanceClock steps). */
	UPROPERTY()
	uint32 TimeJumpSerial = 0;

	// --- Weather State ---
	/** Active weather preset ID (e.g. "Clear_Skies", "Rain_Light"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	FName WeatherPresetId = FName(TEXT("Clear_Skies"));

	/** Weather family classification of the active preset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	EUDSC_WeatherFamily WeatherFamily = EUDSC_WeatherFamily::Clear;

	/** Duration in seconds for weather blend transitions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather", meta=(ClampMin=0.0))
	float WeatherTransitionSeconds = 20.0f;

	/** Consecutive slot count current weather has persisted (for Markov continuity). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather", meta=(ClampMin=0))
	int32 WeatherConsecutiveSlots = 0;

	/** Alias for WeatherConsecutiveSlots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather", meta=(ClampMin=0))
	int32 WeatherPresetConsecutiveSlots = 0;

	/** True if active weather preset counts as rain for outdoor soil auto-watering. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	bool bCountsAsRain = false;

	/** Current ambient temperature in Celsius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	float CurrentTemperatureCelsius = 15.0f;

	/** Current relative humidity percentage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather", meta=(ClampMin=0.0, ClampMax=100.0))
	float CurrentHumidityPercent = 60.0f;

	/** Controls whether visual environment actors update their rendering representation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Visuals")
	bool bVisualsActive = true;

	bool operator==(const FUDSC_TimeWeatherState& Other) const
	{
		return CurrentDate == Other.CurrentDate
			&& Year == Other.Year
			&& Month == Other.Month
			&& Day == Other.Day
			&& DayOfWeek == Other.DayOfWeek
			&& TotalDaysAdvanced == Other.TotalDaysAdvanced
			&& MonthDayCount == Other.MonthDayCount
			&& CompletedDaysInMonth == Other.CompletedDaysInMonth
			&& FMath::IsNearlyEqual(TimeOfDay, Other.TimeOfDay, 0.01f)
			&& FMath::IsNearlyEqual(ClockStartTime, Other.ClockStartTime, 0.01f)
			&& FMath::IsNearlyEqual(ClockStopTime, Other.ClockStopTime, 0.01f)
			&& FMath::IsNearlyEqual(FullDayRealSeconds, Other.FullDayRealSeconds, 0.01f)
			&& FMath::IsNearlyEqual(TimeSpeed, Other.TimeSpeed, 0.001f)
			&& FMath::IsNearlyEqual(ClockUpdateGameMinutes, Other.ClockUpdateGameMinutes, 0.01f)
			&& bClockPaused == Other.bClockPaused
			&& bClockStopReached == Other.bClockStopReached
			&& bClockAdvancementEnabled == Other.bClockAdvancementEnabled
			&& TimeJumpSerial == Other.TimeJumpSerial
			&& WeatherPresetId == Other.WeatherPresetId
			&& WeatherFamily == Other.WeatherFamily
			&& FMath::IsNearlyEqual(WeatherTransitionSeconds, Other.WeatherTransitionSeconds, 0.01f)
			&& WeatherConsecutiveSlots == Other.WeatherConsecutiveSlots
			&& bCountsAsRain == Other.bCountsAsRain
			&& FMath::IsNearlyEqual(CurrentTemperatureCelsius, Other.CurrentTemperatureCelsius, 0.01f)
			&& FMath::IsNearlyEqual(CurrentHumidityPercent, Other.CurrentHumidityPercent, 0.01f)
			&& bVisualsActive == Other.bVisualsActive;
	}

	bool operator!=(const FUDSC_TimeWeatherState& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * Lossless persistent save game snapshot for calendar, clock, and mid-transition weather.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_TimeWeatherSaveData
{
	GENERATED_BODY()

	/** Core replicated state. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	FUDSC_TimeWeatherState State;

	/** In-progress weather blend transition state. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	FUDSC_WeatherTransitionSaveState WeatherTransition;

	/** Alias for WeatherTransition. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	FUDSC_WeatherTransitionSaveState WeatherTransitionState;

	/** Active pause source token names preserved across save/load. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	TArray<FName> ActivePauseReasons;

	/** Alias for ActivePauseReasons. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	TArray<FName> ActivePauseTokens;

	/** Soft object path to current weather preset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	FSoftObjectPath WeatherPresetPath;

	/** Soft reference to calendar configuration asset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	TSoftObjectPtr<UUDSC_CalendarConfigAsset> CalendarConfig;

	/** Alias for CalendarConfig. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	TSoftObjectPtr<UUDSC_CalendarConfigAsset> CalendarConfigAsset;

	/** Soft reference to climate profile asset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	TSoftObjectPtr<UUDSC_ClimateProfileAsset> ClimateProfile;

	/** Alias for ClimateProfile. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	TSoftObjectPtr<UUDSC_ClimateProfileAsset> ClimateProfileAsset;

	/** Soft reference to visual profile asset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	TSoftObjectPtr<UUDSC_SkyWeatherProfile> VisualProfile;

	/** Alias for VisualProfile. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Save")
	TSoftObjectPtr<UUDSC_SkyWeatherProfile> VisualProfileAsset;

	bool IsValid() const
	{
		return State.CurrentDate.IsValid() && State.TimeOfDay >= 0.0f;
	}
};

// ================================================================================================
// Lifecycle Multicast Delegates (Dynamic for Blueprints + Native for C++ & Tests)
// ================================================================================================

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FUDSC_OnTimeStateChanged,
	const FUDSC_TimeWeatherState&, NewState);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FUDSC_OnHourChanged,
	int32, NewHour,
	const FUDSC_TimeWeatherState&, State);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FUDSC_OnClockStopTimeReached,
	const FUDSC_TimeWeatherState&, State);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FUDSC_OnDayAdvanced,
	int32, DaysAdvanced,
	FName, SeasonId,
	bool, bIsRainyWeather);

DECLARE_MULTICAST_DELEGATE_OneParam(FUDSC_OnTimeStateChangedNative, const FUDSC_TimeWeatherState&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FUDSC_OnHourChangedNative, int32, const FUDSC_TimeWeatherState&);
DECLARE_MULTICAST_DELEGATE_OneParam(FUDSC_OnClockStopTimeReachedNative, const FUDSC_TimeWeatherState&);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FUDSC_OnDayAdvancedNative, int32, FName, bool);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FUDSC_OnSleepCycleResolvedNative, bool /*bEndedBySleep*/, bool /*bRestoreSleepingPlayers*/, bool /*bPenalizeAwakePlayers*/);
DECLARE_DELEGATE_RetVal_OneParam(bool, FUDSC_OnShouldExcludePlayerFromSleepNative, const APlayerState* /*PlayerState*/);

/**
 * Authoritative GameState component managing calendar scheduling, clock windowing,
 * multi-source pause tokens, Markov-driven weather rolls, and save state persistence.
 */
UCLASS(ClassGroup=(UDSController), meta=(BlueprintSpawnableComponent))
class UDSCONTROLLER_API UUDSC_TimeWeatherComponent : public UActorComponent
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FUDSC_TimeWeather_AuthorityGuardsTest;
	friend class FUDSC_TimeWeather_ClockWindowingAndTickingTest;
	friend class FUDSC_TimeWeather_MultiSourcePauseTokensTest;
	friend class FUDSC_TimeWeather_DayAdvancementAndRolloverTest;
	friend class FUDSC_TimeWeather_SaveStateCaptureAndRestorationTest;
	friend class FUDSC_TimeWeather_OnRepStateClientSyncTest;
	friend class FUDSC_TimeWeather_ContinuousUDSAnimationTest;
	friend class FC_Time_CalendarForecastTest;
#endif

public:
	UUDSC_TimeWeatherComponent();

	// --- UActorComponent Lifecycle ---
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ============================================================================================
	// 1. Configuration & Calendar Initialization (Authority Only)
	// ============================================================================================

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Config")
	void ServerConfigureCalendarAndClimate(
		UUDSC_CalendarConfigAsset* InCalendarConfig,
		UUDSC_ClimateProfileAsset* InClimateProfile,
		UUDSC_SkyWeatherProfile* InVisualProfile = nullptr);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Calendar")
	void ServerSetCalendarConfig(UUDSC_CalendarConfigAsset* InConfig, bool bRebuildScheduleNow = true);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Climate")
	void ServerSetClimateProfile(UUDSC_ClimateProfileAsset* InProfile);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Profile")
	void ServerSetVisualProfile(UUDSC_SkyWeatherProfile* InProfile);

	/** Binds client-local fallback config assets when server uses transient runtime assets that cannot replicate by path. */
	void ApplyClientFallbackConfigAssets(
		UUDSC_CalendarConfigAsset* InCalendarConfig,
		UUDSC_ClimateProfileAsset* InClimateProfile,
		UUDSC_SkyWeatherProfile* InVisualProfile = nullptr);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Calendar")
	bool ServerInitializeCalendar(int32 StartYear, int32 StartMonth);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Calendar")
	bool ServerAdvanceToNextDay();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Calendar")
	bool ServerAdvanceToNextTownDay() { return ServerAdvanceToNextDay(); }

	// ============================================================================================
	// 1b. Sleep & Bed Coordination (Authority Only)
	// ============================================================================================

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Sleep")
	bool ServerSetPlayerWantsToSleep(APlayerController* PlayerController, bool bWantsToSleep);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Sleep")
	bool ServerSetPlayerWantsToSleepAtBed(
		APlayerController* PlayerController,
		bool bWantsToSleep,
		const FGuid& BedPlacedObjectId = FGuid(),
		AUDSC_BedActor* ExplicitBedActor = nullptr);

	/** Authority entry point for client-spawned HB beds identified by PlacedObjectId + client wake transform (handles DS where no AUDSC_BedActor exists). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Sleep")
	bool ServerSetPlayerWantsToSleepByPlacedId(
		APlayerController* PlayerController,
		bool bWantsToSleep,
		const FGuid& BedPlacedObjectId,
		const FTransform& WakeTransform);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Sleep")
	bool ServerSleepAndAdvanceToNextDay(bool bRestoreSleepingPlayers = true, bool bPenalizeAwakePlayers = false);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Sleep")
	bool ServerPassOutAndAdvanceToNextDay();

	void ServerHandlePlayerLogout(AController* ExitingController);

	UFUNCTION(BlueprintPure, Category="UDSC|Sleep")
	int32 GetActivePlayerCount(const APlayerState* ExcludedPlayerState = nullptr) const;

	UFUNCTION(BlueprintPure, Category="UDSC|Sleep")
	int32 GetPlayersWaitingForSleepCount(const APlayerState* ExcludedPlayerState = nullptr) const;

	UFUNCTION(BlueprintPure, Category="UDSC|Sleep")
	bool AreAllActivePlayersWaitingForSleep(const APlayerState* ExcludedPlayerState = nullptr) const;

	/** Notifies this component that the world's UDW WeatherActor was bound/replaced so pending client weather can replay immediately. */
	void NotifyWeatherActorChanged();

	bool IsPlayerWaitingForSleep(const APlayerState* PlayerState) const;
	void ClearPlayerSleepStates();

	/** Authority: sets or clears a named external rule preventing players from initiating sleep. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Sleep")
	void SetSleepBlockedReason(FName Reason, bool bLocked);

	/** Returns true when sleep is currently blocked by an external rule (replicated to clients). */
	UFUNCTION(BlueprintPure, Category="UDSC|Sleep")
	bool IsSleepBlocked() const;

	// ============================================================================================
	// 2. Authoritative Clock Control & Windowing (Authority Only)
	// ============================================================================================

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Clock")
	void ServerSetClockWindow(
		float StartTimeOfDay,
		float StopTimeOfDay,
		bool bPreserveCurrentTime = true,
		float FullDayRealSeconds = 240.0f,
		float MinuteStep = 10.0f);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Clock")
	void ServerSetClockPaused(FName PauseReason, bool bPaused);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Clock")
	void ServerClearAllPauseReasons();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Clock")
	bool ServerSetTimeOfDay(float NewTimeOfDay, bool bForceSync = false);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Clock")
	void ServerSetTimeSpeed(float NewSpeed);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Clock")
	void ServerSetClockAdvancementEnabled(bool bEnabled);

	// ============================================================================================
	// 3. Weather Control & Visuals (Authority Only)
	// ============================================================================================

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Weather")
	bool ServerSetWeatherByPresetId(FName WeatherPresetId, float TransitionSeconds = 20.0f);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Visuals")
	void ServerSetVisualsActive(bool bActive);

	// ============================================================================================
	// 4. Forecast & Schedule Queries (Client & Server)
	// ============================================================================================

	UFUNCTION(BlueprintCallable, Category="UDSC|Forecast")
	bool BuildWeatherForecastForDate(
		const FUDSC_CalendarDate& Date,
		bool bUseCurrentLiveWeather,
		FUDSC_WeatherForecastSummary& OutForecast) const;

	UFUNCTION(BlueprintCallable, Category="UDSC|Forecast")
	FORCEINLINE bool BuildForecastForDate(
		const FUDSC_CalendarDate& Date,
		bool bUseLiveWeatherIfToday,
		FUDSC_WeatherForecastSummary& OutForecast) const
	{
		return BuildWeatherForecastForDate(Date, bUseLiveWeatherIfToday, OutForecast);
	}

	UFUNCTION(BlueprintCallable, Category="UDSC|Forecast")
	TArray<FUDSC_CalendarDate> GetMonthSchedule(int32 InYear, int32 InMonth) const;

	UFUNCTION(BlueprintCallable, Category="UDSC|Forecast")
	TArray<FUDSC_CalendarDate> GetTownDateSchedule(int32 InYear, int32 InMonth) const;

	UFUNCTION(BlueprintPure, Category="UDSC|Forecast")
	bool GetNextScheduledDate(FUDSC_CalendarDate& OutNextDate) const;

	UFUNCTION(BlueprintPure, Category="UDSC|Forecast")
	bool GetNextTownDate(FUDSC_CalendarDate& OutNextDate) const;

	void SetCurrentDateForTest(const FUDSC_CalendarDate& InDate)
	{
		State.CurrentDate = InDate;
		State.Year = InDate.Year;
		State.Month = InDate.Month;
		State.Day = InDate.Day;
	}

	UFUNCTION(BlueprintPure, Category="UDSC|Forecast")
	FText ResolveCalendarEventDisplayName(const FUDSC_CalendarDate& Date) const;

	UFUNCTION(BlueprintPure, Category="UDSC|Forecast")
	static FText GetChineseWeatherDisplayName(FName WeatherPresetId);

	// ============================================================================================
	// 5. Getters & Queries
	// ============================================================================================

	UFUNCTION(BlueprintPure, Category="UDSC|Config")
	UUDSC_CalendarConfigAsset* GetCalendarConfig() const { return CalendarConfig; }

	UFUNCTION(BlueprintPure, Category="UDSC|Config")
	UUDSC_ClimateProfileAsset* GetClimateProfile() const { return ClimateProfile; }

	UFUNCTION(BlueprintPure, Category="UDSC|Config")
	UUDSC_SkyWeatherProfile* GetVisualProfile() const { return VisualProfile; }

	UFUNCTION(BlueprintPure, Category="UDSC|Clock")
	bool ShouldAnimateUDSTimeOfDay() const;

	/** Returns continuous [0..2400) UDS-scale time including sub-step accumulator progress on authority. */
	UFUNCTION(BlueprintPure, Category="UDSC|Clock")
	float CalculateContinuousUDSTimeOfDay() const;

	UFUNCTION(BlueprintPure, Category="UDSC|State")
	const FUDSC_TimeWeatherState& GetState() const { return State; }

	UFUNCTION(BlueprintPure, Category="UDSC|State")
	const FUDSC_TimeWeatherState& GetTimeState() const { return State; }

	UFUNCTION(BlueprintPure, Category="UDSC|State")
	const FUDSC_CalendarDate& GetCurrentDate() const { return State.CurrentDate; }

	UFUNCTION(BlueprintPure, Category="UDSC|State")
	float GetTimeOfDay() const { return State.TimeOfDay; }

	UFUNCTION(BlueprintPure, Category="UDSC|State")
	float GetCurrentTimeOfDay() const { return State.TimeOfDay; }

	UFUNCTION(BlueprintPure, Category="UDSC|State")
	FName GetWeatherPresetId() const { return State.WeatherPresetId; }

	UFUNCTION(BlueprintPure, Category="UDSC|Clock")
	bool IsClockPaused() const { return State.bClockPaused; }

	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category="UDSC|Clock")
	bool HasPauseReason(FName PauseReason) const { return ActivePauseSources.Contains(PauseReason); }

	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category="UDSC|Clock")
	TArray<FName> GetActivePauseReasons() const { return ActivePauseSources.Array(); }

	UFUNCTION(BlueprintPure, Category="UDSC|Calendar")
	FName GetSeasonId() const { return GetSeasonIdForMonth(State.CurrentDate.Month); }

	UFUNCTION(BlueprintPure, Category="UDSC|Calendar")
	FName GetSeasonIdForMonth(int32 InMonth) const;

	UFUNCTION(BlueprintPure, Category="UDSC|Authority")
	bool HasAuthority() const;

	// ============================================================================================
	// 6. Save State Capture & Restoration
	// ============================================================================================

	UFUNCTION(BlueprintCallable, Category="UDSC|Save")
	void CaptureSaveState(FUDSC_TimeWeatherSaveData& OutSaveData) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSC|Save")
	bool ApplySaveState(const FUDSC_TimeWeatherSaveData& InSaveData);

	// ============================================================================================
	// 7. Lifecycle Multicast Delegates (Blueprint + Native)
	// ============================================================================================

	UPROPERTY(BlueprintAssignable, Category="UDSC|Events")
	FUDSC_OnTimeStateChanged OnTimeStateChanged;

	UPROPERTY(BlueprintAssignable, Category="UDSC|Events")
	FUDSC_OnHourChanged OnHourChanged;

	UPROPERTY(BlueprintAssignable, Category="UDSC|Events")
	FUDSC_OnClockStopTimeReached OnClockStopTimeReached;

	UPROPERTY(BlueprintAssignable, Category="UDSC|Events")
	FUDSC_OnDayAdvanced OnDayAdvanced;

	FUDSC_OnTimeStateChangedNative OnTimeStateChangedNative;
	FUDSC_OnHourChangedNative OnHourChangedNative;
	FUDSC_OnClockStopTimeReachedNative OnClockStopTimeReachedNative;
	FUDSC_OnDayAdvancedNative OnDayAdvancedNative;
	FUDSC_OnSleepCycleResolvedNative OnSleepCycleResolvedNative;

	/** Optional authority predicate returning true to exclude a PlayerState from active sleep headcount/readiness checks. */
	FUDSC_OnShouldExcludePlayerFromSleepNative OnShouldExcludePlayerFromSleepNative;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Sleep")
	float BedInteractionBindingMaxDistance = 500.0f;

	// ============================================================================================
	// 8. Static Time Conversion Helpers & Replication
	// ============================================================================================

	static int32 TimeOfDayToMinutes(float InTimeOfDay);
	static float MinutesToTimeOfDay(int32 InMinutes);
	static int32 TimeOfDayToHour(float InTimeOfDay);

	UFUNCTION(BlueprintPure, Category="UDSC|Time")
	static float TimeOfDayToUDSScale(float HHMMTime);

	/** Wrap-aware circular distance between two [0..2400) UDS time values. */
	static float CalculateUDSCircularDifference(float UDSTimeA, float UDSTimeB);

	UFUNCTION()
	void OnRep_State(const FUDSC_TimeWeatherState& OldState);

	UFUNCTION()
	void OnRep_ConfigAssets();

protected:
	bool AdvanceClock(float DeltaRealSeconds);
	void CheckAndBroadcastHourChanges(int32 PreviousMinutes, int32 CurrentMinutes);
	void RollWeatherForCurrentDateAndSlot(bool bForceIndependent);
	bool TryApplyClientWeatherToControlSubsystem(float TransitionSeconds);
	void SynchronizeVisualsToControlSubsystem(bool bSyncClock, bool bAllowSmoothDriftTolerance = false);
	void SetTimeOfDayInternal(float NewTimeOfDay);
	void SyncDateFields();
	int32 CalculateDayOfWeek(int32 InYear, int32 InMonth, int32 InDay) const;
	AUDSC_BedActor* ResolveBedForSleepRequest(APlayerController* PlayerController, const FGuid& BedPlacedObjectId, AUDSC_BedActor* ExplicitBedActor) const;
	bool IsEligiblePlayerForSleep(const APlayerState* PlayerState) const;
	void WakePlayersAtSleepLocations();
	void SetPlayerStateSleepFlag(APlayerState* PlayerState, bool bWantsToSleep, AUDSC_BedActor* BoundBed);
	void SetControllerSleepModeActive(APlayerController* PlayerController, bool bSleepModeActive) const;

protected:
	UPROPERTY(ReplicatedUsing=OnRep_State, Transient)
	FUDSC_TimeWeatherState State;

	UPROPERTY(Replicated, Transient, BlueprintReadOnly, Category="UDSC|Sleep")
	bool bSleepBlockedByExternalRule = false;

	UPROPERTY(Transient)
	TSet<FName> SleepBlockedReasons;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing=OnRep_ConfigAssets, Category="UDSC|Config")
	TObjectPtr<UUDSC_CalendarConfigAsset> CalendarConfig;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing=OnRep_ConfigAssets, Category="UDSC|Config")
	TObjectPtr<UUDSC_ClimateProfileAsset> ClimateProfile;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing=OnRep_ConfigAssets, Category="UDSC|Config")
	TObjectPtr<UUDSC_SkyWeatherProfile> VisualProfile;

	UPROPERTY(Transient)
	TObjectPtr<UUDSC_CalendarConfigAsset> ClientFallbackCalendarConfig;

	UPROPERTY(Transient)
	TObjectPtr<UUDSC_ClimateProfileAsset> ClientFallbackClimateProfile;

	UPROPERTY(Transient)
	TObjectPtr<UUDSC_SkyWeatherProfile> ClientFallbackVisualProfile;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Config")
	TMap<int32, FName> CustomMonthToSeasonMap;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Clock")
	bool bClockAdvancementEnabled = true;

	UPROPERTY(Transient)
	TSet<FName> ActivePauseSources;

	UPROPERTY(Transient)
	float ClockUpdateAccumulatorSeconds = 0.0f;

	UPROPERTY(Transient)
	int32 LastBroadcastHour = -1;

	UPROPERTY(Transient)
	int32 LastWeatherSlotIndex = INDEX_NONE;

	UPROPERTY(Transient)
	bool bHasAppliedClientWeather = false;

	UPROPERTY(Transient)
	bool bHasPendingClientWeatherSync = false;

	UPROPERTY(Transient)
	float PendingClientWeatherTransitionSeconds = 0.0f;

	UPROPERTY(Transient)
	bool bHasSyncedInitialClientTime = false;

	UPROPERTY(Transient)
	bool bHasReceivedInitialState = false;

	UPROPERTY(Transient)
	bool bPostBeginPlaySkySynced = false;

	TWeakObjectPtr<AActor> LastPostBeginPlaySkyActor;

	TSet<TWeakObjectPtr<APlayerState>> SleepingPlayerStates;
	TMap<TWeakObjectPtr<APlayerState>, TWeakObjectPtr<AUDSC_BedActor>> BoundBedsByPlayer;
	TMap<TWeakObjectPtr<APlayerState>, FTransform> BoundWakeTransformsByPlayer;
	TMap<TWeakObjectPtr<APlayerState>, FTransform> PreSleepStandingTransformsByPlayer;
};
