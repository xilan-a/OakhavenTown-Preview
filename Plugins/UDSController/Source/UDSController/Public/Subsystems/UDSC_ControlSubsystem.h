// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "UDSC_ControlSubsystem.generated.h"

class UUDSC_SkyWeatherProfile;
class UUDSC_UserSettings;
class UUDSC_TimeWeatherComponent;
struct FUDSC_SolarSimulationSettings;
class UDirectionalLightComponent;
class USkyLightComponent;
class USkyAtmosphereComponent;
class UExponentialHeightFogComponent;
class UVolumetricCloudComponent;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FUDSC_OnGlobalDayAdvancedNative, int32 /*DaysAdvanced*/, FName /*SeasonId*/, bool /*bIsRainyWeather*/);

/**
 * Snapshot of Ultra Dynamic Weather active parameters during a mid-transition save.
 * Captures all 10 core UDW weather variables for lossless transition resumption.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_UDWWeatherStateSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double CloudCoverage = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double Rain = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double Snow = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double ThunderLightning = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double WindIntensity = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double Fog = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double Dust = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double MaterialWetness = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double MaterialSnowCoverage = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double MaterialDustCoverage = 0.0;

	bool operator==(const FUDSC_UDWWeatherStateSnapshot& Other) const
	{
		return FMath::IsNearlyEqual(CloudCoverage, Other.CloudCoverage, 0.0001)
			&& FMath::IsNearlyEqual(Rain, Other.Rain, 0.0001)
			&& FMath::IsNearlyEqual(Snow, Other.Snow, 0.0001)
			&& FMath::IsNearlyEqual(ThunderLightning, Other.ThunderLightning, 0.0001)
			&& FMath::IsNearlyEqual(WindIntensity, Other.WindIntensity, 0.0001)
			&& FMath::IsNearlyEqual(Fog, Other.Fog, 0.0001)
			&& FMath::IsNearlyEqual(Dust, Other.Dust, 0.0001)
			&& FMath::IsNearlyEqual(MaterialWetness, Other.MaterialWetness, 0.0001)
			&& FMath::IsNearlyEqual(MaterialSnowCoverage, Other.MaterialSnowCoverage, 0.0001)
			&& FMath::IsNearlyEqual(MaterialDustCoverage, Other.MaterialDustCoverage, 0.0001);
	}

	bool operator!=(const FUDSC_UDWWeatherStateSnapshot& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * Complete serialized state of an in-progress weather transition.
 * Preserves the remaining timer, total duration, and starting snapshot across save/load.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_WeatherTransitionSaveState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	bool bTransitionActive = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	bool bHasOldWeatherState = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double TransitionDuration = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	double TransitionTimer = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="UDSC|Weather")
	FUDSC_UDWWeatherStateSnapshot OldWeatherState;

	bool IsResumable() const
	{
		return bTransitionActive
			&& bHasOldWeatherState
			&& FMath::IsFinite(TransitionDuration)
			&& FMath::IsFinite(TransitionTimer)
			&& TransitionDuration > 0.0
			&& TransitionTimer >= 0.0
			&& TransitionTimer < TransitionDuration;
	}
};

/**
 * World Subsystem acting as the primary secondary controller for Ultra Dynamic Sky & Weather.
 * Manages actor discovery, conflicting light suppression, directional light synchronization,
 * reflection-based parameter application, and weather transition save/restore.
 */
UCLASS(BlueprintType)
class UDSCONTROLLER_API UUDSC_ControlSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FUDSC_TimeWeather_Batch1RegressionsTest;
	friend class FUDSC_TimeWeather_ContinuousUDSAnimationTest;
#endif

public:
	// --- Static Accessor ---
	static UUDSC_ControlSubsystem* Get(const UObject* WorldContextObject);

	// --- UWorldSubsystem Lifecycle ---
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	// --- 1. Actor Discovery & Cache ---
	UFUNCTION(BlueprintCallable, Category="UDSC|Discovery")
	void DiscoverActors(bool bForceRefresh = false);

	UFUNCTION(BlueprintCallable, Category="UDSC|Discovery")
	void RescanEnvironmentActors() { DiscoverActors(true); }

	UFUNCTION(BlueprintPure, Category="UDSC|Discovery")
	AActor* GetSkyActor(bool bForceRefresh = false) const;

	UFUNCTION(BlueprintPure, Category="UDSC|Discovery")
	AActor* GetWeatherActor(bool bForceRefresh = false) const;

	UFUNCTION(BlueprintCallable, Category="UDSC|Discovery")
	void SetSkyActor(AActor* InSkyActor);

	UFUNCTION(BlueprintCallable, Category="UDSC|Discovery")
	void SetWeatherActor(AActor* InWeatherActor);

	// --- 2. Conflicting Level Environment Actors ---
	UFUNCTION(BlueprintCallable, Category="UDSC|Lighting")
	void DisableConflictingLevelEnvironmentActors(bool bForceRescan = false);

	UFUNCTION(BlueprintCallable, Category="UDSC|Lighting")
	void DisableConflictingEnvironmentActors(AActor* SkyActor = nullptr);

	UFUNCTION(BlueprintCallable, Category="UDSC|Lighting")
	void RestoreConflictingLevelEnvironmentActors();

	// --- 3. Directional Light Rotation & Solar Sync ---
	UFUNCTION(BlueprintCallable, Category="UDSC|Lighting")
	bool SynchronizeDirectionalLightTransforms();

	UFUNCTION(BlueprintPure, Category="UDSC|Lighting")
	bool GetSunAndMoonRotation(FRotator& OutSunRotation, FRotator& OutMoonRotation) const;

	/** Calculates analytical sun rotation (Pitch elevation, Yaw azimuth) for given time of day [0..2400] and coordinates. */
	UFUNCTION(BlueprintPure, Category="UDSC|Lighting")
	static FRotator CalculateSunRotationFromTimeOfDay(float TimeOfDay, float Latitude = 48.8566f, float Longitude = 2.3522f);

	// --- 4. Sky & Weather Control via Reflection Cache ---
	UFUNCTION(BlueprintCallable, Category="UDSC|Time")
	bool SetTimeOfDay(float TimeOfDay, bool bUpdateSunRotation = true);

	/** Updates tracked CurrentTimeOfDay without snapping the live UDS SkyActor when already smoothly aligned. */
	void SyncTrackedTimeOfDay(float TimeOfDay);

	/** Reads live [0..2400) Time of Day directly from the active SkyActor. */
	UFUNCTION(BlueprintPure, Category="UDSC|Time")
	bool GetSkyTimeOfDay(float& OutTimeOfDay) const;

	/** Pushes calendar Year/Month/Day to the active SkyActor for accurate solar/lunar simulation. */
	UFUNCTION(BlueprintCallable, Category="UDSC|Time")
	bool SetSkyDate(int32 Year, int32 Month, int32 Day);

	UFUNCTION(BlueprintPure, Category="UDSC|Time")
	float GetCurrentTimeOfDay() const { return CurrentTimeOfDay; }

	UFUNCTION(BlueprintCallable, Category="UDSC|Time")
	void SetAnimateTimeOfDay(bool bAnimate);

	/** Configures smooth per-frame UDS Time of Day progression, speed math, tick rate, and RuntimeTick binding. */
	UFUNCTION(BlueprintCallable, Category="UDSC|Time")
	void ConfigureSkyContinuousTime(bool bAnimate, float FullDayRealSeconds, float TimeSpeed = 1.0f);

	/** Applies geographic coordinates and real sun/moon/stars flags to UDS. */
	UFUNCTION(BlueprintCallable, Category="UDSC|Climate")
	void ApplySolarSimulationSettings(const FUDSC_SolarSimulationSettings& Geography);

	UFUNCTION(BlueprintCallable, Category="UDSC|Weather")
	bool SetWeatherPreset(UObject* WeatherPresetAsset, float TransitionSeconds = 20.0f);

	UFUNCTION(BlueprintCallable, Category="UDSC|Weather")
	bool SetWeatherPresetBySoftPath(const FSoftObjectPath& WeatherPresetPath, float TransitionSeconds = 20.0f);

	UFUNCTION(BlueprintPure, Category="UDSC|Weather")
	UObject* GetCurrentWeatherPreset() const { return CurrentWeatherPreset.Get(); }

	UFUNCTION(BlueprintCallable, Category="UDSC|Profile")
	void ApplySkyWeatherProfile(const UUDSC_SkyWeatherProfile* Profile, float TransitionDuration = 0.0f);

	UFUNCTION(BlueprintPure, Category="UDSC|Profile")
	const UUDSC_SkyWeatherProfile* GetActiveProfile() const { return ActiveProfile.Get(); }

	UFUNCTION(BlueprintCallable, Category="UDSC|UserSettings")
	void ApplyUserSettings(const UUDSC_UserSettings* Settings = nullptr);

	UFUNCTION(BlueprintCallable, Category="UDSC|UserSettings")
	void RefreshLocalUserSettings() { ApplyUserSettings(nullptr); }

	void RegisterTimeWeatherComponent(UUDSC_TimeWeatherComponent* InComponent);
	void UnregisterTimeWeatherComponent(UUDSC_TimeWeatherComponent* InComponent);

	UFUNCTION(BlueprintPure, Category="UDSC|Time")
	UUDSC_TimeWeatherComponent* GetTimeWeatherComponent() const;

	void BroadcastDayAdvanced(int32 DaysAdvanced, FName SeasonId, bool bIsRainyWeather);

	FUDSC_OnGlobalDayAdvancedNative OnDayAdvancedNative;
	DECLARE_MULTICAST_DELEGATE_OneParam(FUDSC_OnTimeWeatherComponentRegistrationNative, UUDSC_TimeWeatherComponent*);
	FUDSC_OnTimeWeatherComponentRegistrationNative OnTimeWeatherComponentRegisteredNative;
	FUDSC_OnTimeWeatherComponentRegistrationNative OnTimeWeatherComponentUnregisteredNative;

	UFUNCTION(BlueprintCallable, Category="UDSC|Profile")
	void SetVisualsActive(bool bActive);

	UFUNCTION(BlueprintPure, Category="UDSC|Profile")
	bool IsVisualsActive() const { return bVisualsActive; }

	// --- 5. Weather Transition Snapshot & Save/Resume ---
	UFUNCTION(BlueprintCallable, Category="UDSC|Weather|Transition")
	bool ResumeWeatherTransition(double Duration, double Timer, const FUDSC_UDWWeatherStateSnapshot& Snapshot);

	UFUNCTION(BlueprintCallable, Category="UDSC|Weather|Transition")
	bool CaptureWeatherTransition(double& OutDuration, double& OutTimer, FUDSC_UDWWeatherStateSnapshot& OutSnapshot) const;

	bool CaptureWeatherTransitionState(FUDSC_WeatherTransitionSaveState& OutState) const;
	bool RestoreWeatherTransitionState(const FUDSC_WeatherTransitionSaveState& InState);

	// --- 6. Special Effects & Lightning ---
	UFUNCTION(BlueprintCallable, Category="UDSC|Weather|Effects")
	bool TriggerLightningStrike(FVector CustomLocation = FVector::ZeroVector, bool bUseCustomLocation = false);

	// --- Reflection Helpers ---
	static bool GetRotatorProperty(
		const UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates,
		FRotator& OutValue);

	static bool SetRotatorProperty(
		UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates,
		const FRotator& InValue);

	static bool GetNumericStructProperty(
		const UStruct* Struct,
		const void* Container,
		const FString& PropertyName,
		double& OutValue);

	static bool SetNumericStructProperty(
		const UStruct* Struct,
		void* Container,
		const FString& PropertyName,
		double Value);

	static bool GetBoolStructProperty(
		const UStruct* Struct,
		const void* Container,
		const FString& PropertyName,
		bool& OutValue);

	static bool CopyUDWWeatherStateToSnapshot(
		const UStruct* WeatherStateStruct,
		const void* WeatherState,
		FUDSC_UDWWeatherStateSnapshot& OutSnapshot);

	static bool CopySnapshotToUDWWeatherState(
		const FUDSC_UDWWeatherStateSnapshot& Snapshot,
		const UStruct* WeatherStateStruct,
		void* WeatherState);

public:
	/** Automatic scanning and disabling of conflicting directional lights, skylights, and fogs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Configuration")
	bool bAutoDisableConflictingLights = true;

	/** Actors with this tag will NOT be disabled even if they contain conflicting lighting components. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Configuration")
	FName ConflictKeepActorTag = FName("UDSC_KeepEnvironment");

	/** Actor tag used to discover Ultra Dynamic Sky. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Configuration")
	FName UDSActorTag = FName("Ultra_Dynamic_Sky");

	/** Actor tag used to discover Ultra Dynamic Weather. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Configuration")
	FName UDWActorTag = FName("Ultra_Dynamic_Weather");

private:
	struct FSuppressedComponentSnapshot
	{
		bool bVisible = true;
		bool bHiddenInGame = false;
		bool bComponentTickEnabled = true;
	};

	struct FSuppressedActorSnapshot
	{
		bool bSuppressedActorFlags = false;
		bool bHidden = false;
		bool bActorTickEnabled = true;
		TMap<TWeakObjectPtr<USceneComponent>, FSuppressedComponentSnapshot> ComponentStates;
	};

	bool HasRealSkyOrLightCapability(AActor* Candidate) const;
	bool IsProtectedEnvironmentActor(const AActor* Candidate) const;
	static bool IsConflictingEnvironmentComponent(const USceneComponent* SceneComp);
	void HandleActorSpawned(AActor* SpawnedActor);

	UPROPERTY(Transient)
	mutable TWeakObjectPtr<AActor> CachedSkyActor;

	UPROPERTY(Transient)
	mutable TWeakObjectPtr<AActor> CachedWeatherActor;

	mutable double LastNegativeDiscoveryWorldSeconds = -1000.0;
	float NegativeDiscoveryCooldownSeconds = 1.5f;
	FDelegateHandle ActorSpawnedHandle;

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AActor>> DisabledConflictingActors;

	TMap<TWeakObjectPtr<AActor>, FSuppressedActorSnapshot> SuppressedActorSnapshots;

	UPROPERTY(Transient)
	mutable TWeakObjectPtr<AActor> ConflictingEnvironmentActorsDisabledForSkyActor;

	UPROPERTY(Transient)
	TWeakObjectPtr<const UUDSC_SkyWeatherProfile> ActiveProfile;

	UPROPERTY(Transient)
	TWeakObjectPtr<UObject> CurrentWeatherPreset;

	UPROPERTY(Transient)
	float CurrentTimeOfDay = 800.0f;

	UPROPERTY(Transient)
	float CurrentWeatherTransitionSeconds = 20.0f;

	UPROPERTY(Transient)
	bool bVisualsActive = true;

	UPROPERTY(Transient)
	mutable TWeakObjectPtr<UUDSC_TimeWeatherComponent> RegisteredTimeWeatherComponent;

	TWeakObjectPtr<AActor> LastConfiguredSkyActor;
	TWeakObjectPtr<AActor> CachedDateSkyActor;
	bool bHasContinuousTimeConfig = false;
	bool bDesiredAnimateTimeOfDay = false;
	float DesiredFullDayRealSeconds = 240.0f;
	float DesiredTimeSpeed = 1.0f;
	bool bLastAppliedAnimateTimeOfDay = false;
	float LastAppliedFullDayRealSeconds = -1.0f;
	float LastAppliedTimeSpeed = -1.0f;
	bool bLastAppliedSimulateRealSun = false;
	float LastAppliedDawnTime = -1.0f;
	float LastAppliedDuskTime = -1.0f;
	int32 LastAppliedSkyYear = -1;
	int32 LastAppliedSkyMonth = -1;
	int32 LastAppliedSkyDay = -1;
};
