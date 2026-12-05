// Copyright @Cooker Dev

#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "Data/UDSC_UserSettings.h"
#include "Settings/UDSC_DeveloperSettings.h"
#include "Solvers/UDSC_ProfileBindings.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/LightComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "UObject/StructOnScope.h"

UUDSC_ControlSubsystem* UUDSC_ControlSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!World) World = WorldContextObject->GetWorld();
	if (!World) return nullptr;
	return World->GetSubsystem<UUDSC_ControlSubsystem>();
}

bool UUDSC_ControlSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World) return false;
	return World->IsGameWorld() || World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Editor;
}

void UUDSC_ControlSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	CurrentTimeOfDay = 800.0f;
	CurrentWeatherTransitionSeconds = 20.0f;
	bVisualsActive = true;
	LastNegativeDiscoveryWorldSeconds = -1000.0;

	if (UWorld* World = GetWorld())
	{
		const FUDSC_FeatureConfig& Config = UUDSC_DeveloperSettings::GetActiveConfigForWorld(World);
		bAutoDisableConflictingLights = Config.bDisableConflictingLevelEnvironmentActors;
		if (!Config.UDSActorTag.IsNone()) UDSActorTag = Config.UDSActorTag;
		if (!Config.UDWActorTag.IsNone()) UDWActorTag = Config.UDWActorTag;
		if (!Config.UDSConflictKeepActorTag.IsNone()) ConflictKeepActorTag = Config.UDSConflictKeepActorTag;

		ActorSpawnedHandle = World->AddOnActorSpawnedHandler(
			FOnActorSpawned::FDelegate::CreateUObject(this, &UUDSC_ControlSubsystem::HandleActorSpawned));
	}
}

void UUDSC_ControlSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		if (ActorSpawnedHandle.IsValid()) World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
	}
	ActorSpawnedHandle.Reset();

	RestoreConflictingLevelEnvironmentActors();
	CachedSkyActor.Reset();
	CachedWeatherActor.Reset();
	LastConfiguredSkyActor.Reset();
	CachedDateSkyActor.Reset();
	RegisteredTimeWeatherComponent.Reset();
	OnDayAdvancedNative.Clear();
	OnTimeWeatherComponentRegisteredNative.Clear();
	OnTimeWeatherComponentUnregisteredNative.Clear();
	bHasContinuousTimeConfig = false;
	ActiveProfile.Reset();
	CurrentWeatherPreset.Reset();
	LastNegativeDiscoveryWorldSeconds = -1000.0;
	Super::Deinitialize();
}

bool UUDSC_ControlSubsystem::IsProtectedEnvironmentActor(const AActor* Candidate) const
{
	if (!IsValid(Candidate)) return false;
	if (!ConflictKeepActorTag.IsNone() && Candidate->ActorHasTag(ConflictKeepActorTag)) return true;

	const FName ConfigKeepTag = UUDSC_DeveloperSettings::GetActiveConfigForWorld(GetWorld()).UDSConflictKeepActorTag;
	if (!ConfigKeepTag.IsNone() && Candidate->ActorHasTag(ConfigKeepTag)) return true;

	return Candidate->ActorHasTag(FName(TEXT("UDSC.FallbackSky")))
		|| Candidate->ActorHasTag(FName(TEXT("UDSC.KeepEnvironment")))
		|| Candidate->ActorHasTag(FName(TEXT("UDSC_KeepEnvironment")))
		|| Candidate->ActorHasTag(FName(TEXT("Cooker.UDS.KeepEnvironment")))
		|| Candidate->ActorHasTag(FName(TEXT("UDSC_Sun")))
		|| Candidate->ActorHasTag(FName(TEXT("UDSC_Moon")));
}

bool UUDSC_ControlSubsystem::IsConflictingEnvironmentComponent(const USceneComponent* SceneComp)
{
	if (!IsValid(SceneComp)) return false;
	return SceneComp->IsA<UDirectionalLightComponent>()
		|| SceneComp->IsA<USkyLightComponent>()
		|| SceneComp->IsA<USkyAtmosphereComponent>()
		|| SceneComp->IsA<UExponentialHeightFogComponent>()
		|| SceneComp->IsA<UVolumetricCloudComponent>();
}

bool UUDSC_ControlSubsystem::HasRealSkyOrLightCapability(AActor* Candidate) const
{
	if (!IsValid(Candidate) || Candidate->ActorHasTag(FName(TEXT("UDSC.FallbackSky")))) return false;

	if (Candidate->FindComponentByClass<UDirectionalLightComponent>() != nullptr
		|| Candidate->FindComponentByClass<USkyLightComponent>() != nullptr
		|| Candidate->FindComponentByClass<USkyAtmosphereComponent>() != nullptr
		|| Candidate->FindComponentByClass<UExponentialHeightFogComponent>() != nullptr
		|| Candidate->FindComponentByClass<UVolumetricCloudComponent>() != nullptr)
	{
		return true;
	}

	return FUDSC_ReflectionCache::GetProperty(Candidate, "TimeOfDay", {TEXT("Time of Day"), TEXT("TimeOfDay"), TEXT("Time")}) != nullptr;
}

void UUDSC_ControlSubsystem::HandleActorSpawned(AActor* SpawnedActor)
{
	if (!IsValid(SpawnedActor)) return;
	if (CachedSkyActor.IsValid() && CachedWeatherActor.IsValid()) return;

	const bool bIsFallbackOrKeep =
		SpawnedActor->ActorHasTag(FName(TEXT("UDSC.FallbackSky")))
		|| IsProtectedEnvironmentActor(SpawnedActor);

	if (!bIsFallbackOrKeep && !CachedSkyActor.IsValid())
	{
		const bool bMatchesSky =
			(!UDSActorTag.IsNone() && SpawnedActor->ActorHasTag(UDSActorTag))
			|| SpawnedActor->ActorHasTag(FName(TEXT("Ultra_Dynamic_Sky")))
			|| SpawnedActor->ActorHasTag(FName(TEXT("UDSC.Sky")))
			|| SpawnedActor->ActorHasTag(FName(TEXT("Cooker.UDS.Sky")))
			|| SpawnedActor->GetName().Contains(TEXT("Ultra_Dynamic_Sky"));
		if (bMatchesSky)
		{
			CachedSkyActor = SpawnedActor;
			if (bAutoDisableConflictingLights && HasRealSkyOrLightCapability(SpawnedActor))
			{
				DisableConflictingLevelEnvironmentActors(false);
			}
		}
	}

	if (!CachedWeatherActor.IsValid())
	{
		const bool bMatchesWeather =
			(!UDWActorTag.IsNone() && SpawnedActor->ActorHasTag(UDWActorTag))
			|| SpawnedActor->ActorHasTag(FName(TEXT("Ultra_Dynamic_Weather")))
			|| SpawnedActor->ActorHasTag(FName(TEXT("UDSC.Weather")))
			|| SpawnedActor->ActorHasTag(FName(TEXT("Cooker.UDS.Weather")))
			|| SpawnedActor->GetName().Contains(TEXT("Ultra_Dynamic_Weather"));
		if (bMatchesWeather)
		{
			CachedWeatherActor = SpawnedActor;
			if (UUDSC_TimeWeatherComponent* TimeComp = GetTimeWeatherComponent())
			{
				TimeComp->NotifyWeatherActorChanged();
			}
		}
	}
}

void UUDSC_ControlSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	DiscoverActors(true);
	AActor* DiscoveredSky = CachedSkyActor.Get();
	if (bAutoDisableConflictingLights && HasRealSkyOrLightCapability(DiscoveredSky))
	{
		DisableConflictingLevelEnvironmentActors(false);
	}
	SynchronizeDirectionalLightTransforms();
}

void UUDSC_ControlSubsystem::DiscoverActors(bool bForceRefresh)
{
	if (!bForceRefresh && CachedSkyActor.IsValid() && CachedWeatherActor.IsValid()) return;

	UWorld* World = GetWorld();
	if (!World) return;

	const double NowSeconds = World->GetTimeSeconds();
	if (!bForceRefresh && LastNegativeDiscoveryWorldSeconds >= 0.0)
	{
		const double Elapsed = NowSeconds - LastNegativeDiscoveryWorldSeconds;
		if (Elapsed >= 0.0 && Elapsed < static_cast<double>(NegativeDiscoveryCooldownSeconds)) return;
	}

	if (bForceRefresh)
	{
		CachedSkyActor.Reset();
		CachedWeatherActor.Reset();
		LastNegativeDiscoveryWorldSeconds = -1000.0;
	}

	AActor* FallbackSkyCandidate = nullptr;
	AActor* FallbackWeatherCandidate = nullptr;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor)) continue;

		const bool bIsFallbackOrKeep =
			Actor->ActorHasTag(FName(TEXT("UDSC.FallbackSky")))
			|| IsProtectedEnvironmentActor(Actor);

		if (!bIsFallbackOrKeep && !CachedSkyActor.IsValid())
		{
			if ((!UDSActorTag.IsNone() && Actor->ActorHasTag(UDSActorTag))
				|| Actor->ActorHasTag(FName(TEXT("Ultra_Dynamic_Sky")))
				|| Actor->GetName().Contains(TEXT("Ultra_Dynamic_Sky")))
			{
				CachedSkyActor = Actor;
			}
			else if (!FallbackSkyCandidate && (Actor->ActorHasTag(FName(TEXT("Cooker.UDS.Sky"))) || Actor->ActorHasTag(FName(TEXT("UDSC.Sky")))))
			{
				FallbackSkyCandidate = Actor;
			}
		}

		if (!CachedWeatherActor.IsValid())
		{
			if ((!UDWActorTag.IsNone() && Actor->ActorHasTag(UDWActorTag))
				|| Actor->ActorHasTag(FName(TEXT("Ultra_Dynamic_Weather")))
				|| Actor->GetName().Contains(TEXT("Ultra_Dynamic_Weather")))
			{
				CachedWeatherActor = Actor;
			}
			else if (!FallbackWeatherCandidate && (Actor->ActorHasTag(FName(TEXT("Cooker.UDS.Weather"))) || Actor->ActorHasTag(FName(TEXT("UDSC.Weather")))))
			{
				FallbackWeatherCandidate = Actor;
			}
		}

		if (CachedSkyActor.IsValid() && CachedWeatherActor.IsValid()) break;
	}

	if (!CachedSkyActor.IsValid() && IsValid(FallbackSkyCandidate)) CachedSkyActor = FallbackSkyCandidate;
	if (!CachedWeatherActor.IsValid() && IsValid(FallbackWeatherCandidate)) CachedWeatherActor = FallbackWeatherCandidate;

	if (!CachedSkyActor.IsValid() || !CachedWeatherActor.IsValid())
	{
		LastNegativeDiscoveryWorldSeconds = NowSeconds;
	}
	else
	{
		LastNegativeDiscoveryWorldSeconds = -1000.0;
	}

	if (CachedSkyActor.IsValid() && bAutoDisableConflictingLights && HasRealSkyOrLightCapability(CachedSkyActor.Get()))
	{
		DisableConflictingLevelEnvironmentActors(false);
	}
}

AActor* UUDSC_ControlSubsystem::GetSkyActor(bool bForceRefresh) const
{
	if (!bForceRefresh && CachedSkyActor.IsValid()) return CachedSkyActor.Get();
	const_cast<UUDSC_ControlSubsystem*>(this)->DiscoverActors(bForceRefresh);
	return CachedSkyActor.Get();
}

AActor* UUDSC_ControlSubsystem::GetWeatherActor(bool bForceRefresh) const
{
	if (!bForceRefresh && CachedWeatherActor.IsValid()) return CachedWeatherActor.Get();
	const_cast<UUDSC_ControlSubsystem*>(this)->DiscoverActors(bForceRefresh);
	return CachedWeatherActor.Get();
}

void UUDSC_ControlSubsystem::SetSkyActor(AActor* InSkyActor)
{
	if (CachedSkyActor.Get() != InSkyActor)
	{
		LastConfiguredSkyActor.Reset();
		CachedDateSkyActor.Reset();
	}
	CachedSkyActor = InSkyActor;
	if (InSkyActor && bAutoDisableConflictingLights && HasRealSkyOrLightCapability(InSkyActor))
	{
		DisableConflictingLevelEnvironmentActors(false);
	}
	if (InSkyActor && bHasContinuousTimeConfig)
	{
		ConfigureSkyContinuousTime(bDesiredAnimateTimeOfDay, DesiredFullDayRealSeconds, DesiredTimeSpeed);
	}
}

void UUDSC_ControlSubsystem::SetWeatherActor(AActor* InWeatherActor)
{
	const bool bChanged = (CachedWeatherActor.Get() != InWeatherActor);
	CachedWeatherActor = InWeatherActor;
	if (bChanged && IsValid(InWeatherActor))
	{
		if (UUDSC_TimeWeatherComponent* TimeComp = GetTimeWeatherComponent())
		{
			TimeComp->NotifyWeatherActorChanged();
		}
	}
}

void UUDSC_ControlSubsystem::DisableConflictingLevelEnvironmentActors(bool bForceRescan)
{
	AActor* SkyActor = GetSkyActor();
	if (!HasRealSkyOrLightCapability(SkyActor)) return;
	if (!bForceRescan && ConflictingEnvironmentActorsDisabledForSkyActor.Get() == SkyActor && ConflictingEnvironmentActorsDisabledForSkyActor.IsValid()) return;
	DisableConflictingEnvironmentActors(SkyActor);
}

void UUDSC_ControlSubsystem::DisableConflictingEnvironmentActors(AActor* SkyActor)
{
	if (!bAutoDisableConflictingLights) return;
	if (!HasRealSkyOrLightCapability(SkyActor)) return;

	UWorld* World = GetWorld();
	if (!World) return;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor) || Actor == SkyActor || Actor == CachedWeatherActor.Get()) continue;
		if (IsProtectedEnvironmentActor(Actor)) continue;

		TInlineComponentArray<USceneComponent*> AllSceneComponents(Actor);
		TArray<USceneComponent*, TInlineAllocator<8>> ConflictingComponents;
		bool bHasNonConflictingGameplayOrLightComponents = false;

		for (USceneComponent* SceneComp : AllSceneComponents)
		{
			if (!IsValid(SceneComp)) continue;
			if (IsConflictingEnvironmentComponent(SceneComp))
			{
				ConflictingComponents.Add(SceneComp);
			}
			else if (SceneComp->IsA<ULightComponent>() || SceneComp->IsA<UPrimitiveComponent>())
			{
				// Composite actors carrying non-conflicting point/spot lights or colliding/visible meshes must not have actor-level visibility/collision disabled.
				bHasNonConflictingGameplayOrLightComponents = true;
			}
		}

		if (ConflictingComponents.IsEmpty()) continue;

		FSuppressedActorSnapshot& Snapshot = SuppressedActorSnapshots.FindOrAdd(Actor);
		const bool bShouldSuppressActorFlags = !bHasNonConflictingGameplayOrLightComponents;
		if (!Snapshot.bSuppressedActorFlags && Snapshot.ComponentStates.IsEmpty() && bShouldSuppressActorFlags)
		{
			Snapshot.bSuppressedActorFlags = true;
			Snapshot.bHidden = Actor->IsHidden();
			Snapshot.bActorTickEnabled = Actor->IsActorTickEnabled();
		}

		for (USceneComponent* ConflictComp : ConflictingComponents)
		{
			if (!Snapshot.ComponentStates.Contains(ConflictComp))
			{
				FSuppressedComponentSnapshot CompSnapshot;
				CompSnapshot.bVisible = ConflictComp->GetVisibleFlag();
				CompSnapshot.bHiddenInGame = ConflictComp->bHiddenInGame;
				CompSnapshot.bComponentTickEnabled = ConflictComp->IsComponentTickEnabled();
				Snapshot.ComponentStates.Add(ConflictComp, CompSnapshot);
			}

			ConflictComp->SetVisibility(false, false);
			ConflictComp->SetHiddenInGame(true, false);
			ConflictComp->SetComponentTickEnabled(false);
		}

		if (bShouldSuppressActorFlags)
		{
			// Never disable actor collision so level collision volumes/anchors remain intact.
			Actor->SetActorHiddenInGame(true);
			Actor->SetActorTickEnabled(false);
		}

		DisabledConflictingActors.AddUnique(Actor);
	}

	ConflictingEnvironmentActorsDisabledForSkyActor = SkyActor;
}

void UUDSC_ControlSubsystem::RestoreConflictingLevelEnvironmentActors()
{
	for (TWeakObjectPtr<AActor>& ActorPtr : DisabledConflictingActors)
	{
		AActor* Actor = ActorPtr.Get();
		if (!IsValid(Actor)) continue;

		if (const FSuppressedActorSnapshot* Snapshot = SuppressedActorSnapshots.Find(Actor))
		{
			if (Snapshot->bSuppressedActorFlags)
			{
				Actor->SetActorHiddenInGame(Snapshot->bHidden);
				Actor->SetActorTickEnabled(Snapshot->bActorTickEnabled);
			}

			for (const TPair<TWeakObjectPtr<USceneComponent>, FSuppressedComponentSnapshot>& Pair : Snapshot->ComponentStates)
			{
				USceneComponent* SceneComp = Pair.Key.Get();
				if (!IsValid(SceneComp)) continue;
				SceneComp->SetVisibility(Pair.Value.bVisible, false);
				SceneComp->SetHiddenInGame(Pair.Value.bHiddenInGame, false);
				SceneComp->SetComponentTickEnabled(Pair.Value.bComponentTickEnabled);
			}
		}
		else
		{
			Actor->SetActorHiddenInGame(false);
			Actor->SetActorTickEnabled(true);
		}
	}

	SuppressedActorSnapshots.Empty();
	DisabledConflictingActors.Empty();
	ConflictingEnvironmentActorsDisabledForSkyActor.Reset();
}

FRotator UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(float TimeOfDay, float Latitude, float Longitude)
{
	(void)Longitude;
	const float NormalizedTime = FMath::Fmod(FMath::Max(0.0f, TimeOfDay), 2400.0f);
	const float SolarHour = NormalizedTime / 100.0f; // 0.0 - 24.0

	// Hour angle in radians: at 12:00 (noon), HourAngle = 0. Range: [-180 deg, +180 deg]
	const float HourAngleDeg = (SolarHour - 12.0f) * 15.0f;
	const float HourAngleRad = FMath::DegreesToRadians(HourAngleDeg);
	const float LatRad = FMath::DegreesToRadians(Latitude);

	// Solar declination for average equinox/spring transition (~5.0 deg)
	const float DeclinationDeg = 5.0f;
	const float DeclinationRad = FMath::DegreesToRadians(DeclinationDeg);

	// Solar elevation angle (altitude): sin(h) = sin(lat)*sin(dec) + cos(lat)*cos(dec)*cos(H)
	const float SinElevation = FMath::Sin(LatRad) * FMath::Sin(DeclinationRad) +
		FMath::Cos(LatRad) * FMath::Cos(DeclinationRad) * FMath::Cos(HourAngleRad);
	const float ElevationRad = FMath::Asin(FMath::Clamp(SinElevation, -1.0f, 1.0f));
	const float PitchDeg = FMath::RadiansToDegrees(ElevationRad);

	// Solar azimuth angle
	const float YawDeg = FMath::Fmod(HourAngleDeg + 180.0f + 360.0f, 360.0f);

	return FRotator(PitchDeg, YawDeg, 0.0f);
}

bool UUDSC_ControlSubsystem::GetRotatorProperty(
	const UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates,
	FRotator& OutValue)
{
	if (!Target || !IsValid(Target)) return false;

	FProperty* Prop = FUDSC_ReflectionCache::GetProperty(const_cast<UObject*>(Target), Key, Candidates);
	if (!Prop) return false;

	if (const FStructProperty* StructProp = CastField<FStructProperty>(Prop))
	{
		if (StructProp->Struct == TBaseStructure<FRotator>::Get())
		{
			const FRotator* ValPtr = StructProp->ContainerPtrToValuePtr<FRotator>(Target);
			if (!ValPtr) return false;
			OutValue = *ValPtr;
			return true;
		}
	}

	return false;
}

bool UUDSC_ControlSubsystem::SetRotatorProperty(
	UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates,
	const FRotator& InValue)
{
	if (!Target || !IsValid(Target)) return false;

	FProperty* Prop = FUDSC_ReflectionCache::GetProperty(Target, Key, Candidates);
	if (!Prop) return false;

	if (FStructProperty* StructProp = CastField<FStructProperty>(Prop))
	{
		if (StructProp->Struct == TBaseStructure<FRotator>::Get())
		{
			FRotator* ValPtr = StructProp->ContainerPtrToValuePtr<FRotator>(Target);
			if (!ValPtr) return false;
			*ValPtr = InValue;
			return true;
		}
	}

	return false;
}

bool UUDSC_ControlSubsystem::GetSunAndMoonRotation(FRotator& OutSunRotation, FRotator& OutMoonRotation) const
{
	AActor* SkyActor = GetSkyActor();
	if (!SkyActor) return false;

	const bool bHasSun = GetRotatorProperty(
		SkyActor,
		"SunWorldRotation",
		{TEXT("Sun World Rotation"), TEXT("Sun Rotation"), TEXT("SunWorldRotation")},
		OutSunRotation);

	const bool bHasMoon = GetRotatorProperty(
		SkyActor,
		"MoonWorldRotation",
		{TEXT("Moon World Rotation"), TEXT("Moon Rotation"), TEXT("MoonWorldRotation")},
		OutMoonRotation);

	return bHasSun || bHasMoon;
}

bool UUDSC_ControlSubsystem::SynchronizeDirectionalLightTransforms()
{
	AActor* SkyActor = GetSkyActor();
	if (!SkyActor) return false;

	FRotator SunRotation = FRotator::ZeroRotator;
	FRotator MoonRotation = FRotator::ZeroRotator;

	const bool bHasSunRot = GetRotatorProperty(
		SkyActor,
		"SunWorldRotation",
		{TEXT("Sun World Rotation"), TEXT("Sun Rotation"), TEXT("SunWorldRotation")},
		SunRotation);

	const bool bHasMoonRot = GetRotatorProperty(
		SkyActor,
		"MoonWorldRotation",
		{TEXT("Moon World Rotation"), TEXT("Moon Rotation"), TEXT("MoonWorldRotation")},
		MoonRotation);

	if (!bHasSunRot && !bHasMoonRot) return false;

	bool bUpdatedAnyLight = false;
	TInlineComponentArray<UDirectionalLightComponent*> DirectionalLights(SkyActor);
	for (UDirectionalLightComponent* DirectionalLight : DirectionalLights)
	{
		if (!DirectionalLight) continue;

		const FString NormName = FUDSC_ReflectionCache::NormalizeName(DirectionalLight->GetName());
		if (bHasSunRot && NormName.Contains(TEXT("sun")))
		{
			DirectionalLight->SetWorldRotation(SunRotation, false, nullptr, ETeleportType::TeleportPhysics);
			bUpdatedAnyLight = true;
		}
		else if (bHasMoonRot && NormName.Contains(TEXT("moon")))
		{
			DirectionalLight->SetWorldRotation(MoonRotation, false, nullptr, ETeleportType::TeleportPhysics);
			bUpdatedAnyLight = true;
		}
	}

	return bUpdatedAnyLight;
}

bool UUDSC_ControlSubsystem::SetTimeOfDay(float TimeOfDay, bool bUpdateSunRotation)
{
	SyncTrackedTimeOfDay(TimeOfDay);
	AActor* SkyActor = GetSkyActor();
	if (!SkyActor) return false;

	FUDSC_ReflectionCache::SetFloat(
		SkyActor,
		"TimeOfDay",
		{TEXT("Time of Day"), TEXT("TimeOfDay"), TEXT("Time")},
		CurrentTimeOfDay);

	// Note: Authoritative multiplayer time sync is owned by UUDSC_TimeWeatherComponent::State.
	// Only mirror UDS's internal ReplicatedTimeOfDay if the UDS actor itself replicates (levels should keep UDS replication disabled to avoid fighting the 12-unit smooth tolerance).
	if (SkyActor->HasAuthority() && SkyActor->GetIsReplicated())
	{
		FUDSC_ReflectionCache::SetFloat(
			SkyActor,
			"ReplicatedTimeOfDay",
			{TEXT("Replicated Time of Day"), TEXT("ReplicatedTimeOfDay")},
			CurrentTimeOfDay);
	}

	if (bUpdateSunRotation)
	{
		FUDSC_ReflectionCache::Invoke(
			SkyActor,
			"SetSunAndMoonRootRotation",
			{TEXT("Set Sun and Moon Root Rotation"), TEXT("Update Sun and Moon"), TEXT("Update Sun Rotation"), TEXT("Update Sun")});
		FUDSC_ReflectionCache::Invoke(
			SkyActor,
			"UpdateActiveVariables",
			{TEXT("Update Active Variables")});
		SynchronizeDirectionalLightTransforms();
	}

	return true;
}

void UUDSC_ControlSubsystem::SyncTrackedTimeOfDay(float TimeOfDay)
{
	const float Wrapped = FMath::Fmod(FMath::Max(0.0f, TimeOfDay), 2400.0f);
	CurrentTimeOfDay = Wrapped < 0.0f ? Wrapped + 2400.0f : Wrapped;
}

bool UUDSC_ControlSubsystem::GetSkyTimeOfDay(float& OutTimeOfDay) const
{
	AActor* SkyActor = GetSkyActor();
	if (!SkyActor) return false;

	double RawTime = 0.0;
	if (!FUDSC_ReflectionCache::GetFloat(
		SkyActor,
		"TimeOfDay",
		{TEXT("Time of Day"), TEXT("TimeOfDay"), TEXT("Time")},
		RawTime))
	{
		return false;
	}

	const float Wrapped = FMath::Fmod(static_cast<float>(RawTime), 2400.0f);
	OutTimeOfDay = Wrapped < 0.0f ? Wrapped + 2400.0f : Wrapped;
	return true;
}

bool UUDSC_ControlSubsystem::SetSkyDate(int32 Year, int32 Month, int32 Day)
{
	AActor* SkyActor = GetSkyActor();
	if (!SkyActor) return false;

	if (CachedDateSkyActor.Get() == SkyActor
		&& LastAppliedSkyYear == Year
		&& LastAppliedSkyMonth == Month
		&& LastAppliedSkyDay == Day)
	{
		return true;
	}

	bool bWroteAny = false;
	bWroteAny |= FUDSC_ReflectionCache::SetFloat(SkyActor, FName(TEXT("Year")), { TEXT("Year") }, static_cast<double>(Year));
	bWroteAny |= FUDSC_ReflectionCache::SetFloat(SkyActor, FName(TEXT("Month")), { TEXT("Month") }, static_cast<double>(Month));
	bWroteAny |= FUDSC_ReflectionCache::SetFloat(SkyActor, FName(TEXT("Day")), { TEXT("Day") }, static_cast<double>(Day));

	if (bWroteAny)
	{
		FUDSC_ReflectionCache::Invoke(
			SkyActor,
			"StaticPropertiesSimulation",
			{UDSC_Names::Refresh::StaticSimulation, TEXT("StaticPropertiesSimulation")});
	}

	CachedDateSkyActor = SkyActor;
	LastAppliedSkyYear = Year;
	LastAppliedSkyMonth = Month;
	LastAppliedSkyDay = Day;
	return bWroteAny;
}

void UUDSC_ControlSubsystem::SetAnimateTimeOfDay(bool bAnimate)
{
	float FullDaySeconds = DesiredFullDayRealSeconds;
	float Speed = DesiredTimeSpeed;
	if (const UUDSC_TimeWeatherComponent* Comp = GetTimeWeatherComponent())
	{
		FullDaySeconds = Comp->GetState().FullDayRealSeconds;
		Speed = Comp->GetState().TimeSpeed;
	}
	ConfigureSkyContinuousTime(bAnimate, FullDaySeconds, Speed);
}

void UUDSC_ControlSubsystem::ConfigureSkyContinuousTime(bool bAnimate, float FullDayRealSeconds, float TimeSpeed)
{
	bHasContinuousTimeConfig = true;
	bDesiredAnimateTimeOfDay = bAnimate;
	DesiredFullDayRealSeconds = FMath::Max(1.0f, FullDayRealSeconds);
	DesiredTimeSpeed = FMath::Max(0.0f, TimeSpeed);

	AActor* SkyActor = GetSkyActor();
	if (!SkyActor) return;

	if (bVisualsActive)
	{
		SkyActor->SetActorTickEnabled(true);
		if (SkyActor->GetActorTickInterval() > 0.0f) SkyActor->SetActorTickInterval(0.0f);
	}

	const bool bEffectiveAnimate = bDesiredAnimateTimeOfDay && bVisualsActive && DesiredTimeSpeed > KINDA_SMALL_NUMBER;

	bool bSimulateRealSun = false;
	FUDSC_ReflectionCache::GetBool(
		SkyActor,
		"SimulateRealSun",
		{UDSC_Names::Sky::SimulateRealSun, TEXT("SimulateRealSun"), TEXT("bSimulateRealSun")},
		bSimulateRealSun);

	double DawnTime = 600.0;
	double DuskTime = 1800.0;
	FUDSC_ReflectionCache::GetFloat(SkyActor, "DawnTime", {TEXT("Dawn Time"), TEXT("DawnTime")}, DawnTime);
	FUDSC_ReflectionCache::GetFloat(SkyActor, "DuskTime", {TEXT("Dusk Time"), TEXT("DuskTime")}, DuskTime);

	bool bLiveAnimate = !bEffectiveAnimate;
	const bool bReadLiveAnimate = FUDSC_ReflectionCache::GetBool(
		SkyActor,
		"AnimateTimeOfDay",
		{UDSC_Names::Sky::AnimateTimeOfDay, TEXT("AnimateTimeOfDay"), TEXT("bAnimateTimeOfDay")},
		bLiveAnimate);

	const bool bSkyChanged = (LastConfiguredSkyActor.Get() != SkyActor);
	const bool bAnimChanged = bSkyChanged
		|| (bLastAppliedAnimateTimeOfDay != bEffectiveAnimate)
		|| (bReadLiveAnimate && bLiveAnimate != bEffectiveAnimate);
	const bool bSpeedChanged = bSkyChanged
		|| !FMath::IsNearlyEqual(LastAppliedFullDayRealSeconds, DesiredFullDayRealSeconds, 0.01f)
		|| !FMath::IsNearlyEqual(LastAppliedTimeSpeed, DesiredTimeSpeed, 0.001f)
		|| (bLastAppliedSimulateRealSun != bSimulateRealSun)
		|| !FMath::IsNearlyEqual(LastAppliedDawnTime, static_cast<float>(DawnTime), 0.1f)
		|| !FMath::IsNearlyEqual(LastAppliedDuskTime, static_cast<float>(DuskTime), 0.1f);

	if (!bAnimChanged && !bSpeedChanged) return;

	// Never let UDS throttle its own runtime tick or directional light rotation updates into visible steps
	FUDSC_ReflectionCache::SetBool(
		SkyActor,
		"DisableAllRuntimeUpdating",
		{TEXT("Disable All Runtime Updating"), TEXT("DisableAllRuntimeUpdating"), TEXT("bDisableAllRuntimeUpdating")},
		false);
	FUDSC_ReflectionCache::SetBool(
		SkyActor,
		"UseSystemTime",
		{TEXT("Use System Time"), TEXT("UseSystemTime"), TEXT("bUseSystemTime")},
		false);
	FUDSC_ReflectionCache::SetBool(
		SkyActor,
		"UsePeriodicLightUpdate",
		{TEXT("Use Periodic Light Update"), TEXT("UsePeriodicLightUpdate"), TEXT("bUsePeriodicLightUpdate")},
		false);
	FUDSC_ReflectionCache::SetBool(
		SkyActor,
		"UseAngleThresholdLightUpdate",
		{TEXT("Use Angle Threshold Light Update"), TEXT("UseAngleThresholdLightUpdate"), TEXT("bUseAngleThresholdLightUpdate")},
		false);
	FUDSC_ReflectionCache::SetBool(
		SkyActor,
		"HalfRateTick",
		{TEXT("Half Rate Tick"), TEXT("HalfRateTick"), TEXT("bHalfRateTick")},
		false);
	FUDSC_ReflectionCache::SetFloat(
		SkyActor,
		"LightsUpdatePeriod",
		{TEXT("Lights Update Period"), TEXT("LightsUpdatePeriod")},
		0.0);
	FUDSC_ReflectionCache::SetFloat(
		SkyActor,
		"LightsUpdateDegreeThreshold",
		{TEXT("Lights Update Degree Threshold"), TEXT("LightsUpdateDegreeThreshold")},
		0.0);

	// Exact continuous speed math for both Simulate Real Sun == true and Day/Night Length modes:
	// Target rate = (2400.0 * TimeSpeed) / FullDayRealSeconds UDS units per real second.
	const double EffectiveDaySeconds = FMath::Max(1.0, static_cast<double>(DesiredFullDayRealSeconds));
	const double EffectiveSpeed = bEffectiveAnimate ? FMath::Max(0.0, static_cast<double>(DesiredTimeSpeed)) : 0.0;
	const double DaySpan = FMath::Clamp(DuskTime - DawnTime, 1.0, 2399.0);
	const double NightSpan = 2400.0 - DaySpan;
	const double TotalRealMinutes = EffectiveDaySeconds / 60.0;
	const double DayLengthMinutes = TotalRealMinutes * (DaySpan / 2400.0);
	const double NightLengthMinutes = TotalRealMinutes * (NightSpan / 2400.0);
	const double SimulationSpeed = 86400.0 / EffectiveDaySeconds;

	FUDSC_ReflectionCache::SetFloat(SkyActor, "TimeSpeed", {TEXT("Time Speed"), TEXT("TimeSpeed")}, EffectiveSpeed);
	FUDSC_ReflectionCache::SetFloat(SkyActor, "SimulationSpeed", {TEXT("Simulation Speed"), TEXT("SimulationSpeed")}, SimulationSpeed);
	FUDSC_ReflectionCache::SetFloat(
		SkyActor,
		"SimulationSpeedNightMultiplier",
		{TEXT("Simulation Speed Night Multiplier"), TEXT("SimulationSpeedNightMultiplier")},
		1.0);
	FUDSC_ReflectionCache::SetFloat(SkyActor, "DayLength", {TEXT("Day Length"), TEXT("DayLength")}, DayLengthMinutes);
	FUDSC_ReflectionCache::SetFloat(SkyActor, "NightLength", {TEXT("Night Length"), TEXT("NightLength")}, NightLengthMinutes);

	FUDSC_ReflectionCache::SetBool(
		SkyActor,
		"AnimateTimeOfDay",
		{UDSC_Names::Sky::AnimateTimeOfDay, TEXT("AnimateTimeOfDay"), TEXT("bAnimateTimeOfDay")},
		bEffectiveAnimate);

	if (bSpeedChanged || bAnimChanged)
	{
		FUDSC_ReflectionCache::Invoke(SkyActor, "HardResetCache", {TEXT("Hard Reset Cache"), TEXT("HardResetCache")});
	}
	if (bAnimChanged)
	{
		FUDSC_ReflectionCache::Invoke(SkyActor, "BindEventsToTick", {TEXT("Bind Events to Tick"), TEXT("BindEventsToTick")});
	}

	LastConfiguredSkyActor = SkyActor;
	bLastAppliedAnimateTimeOfDay = bEffectiveAnimate;
	LastAppliedFullDayRealSeconds = DesiredFullDayRealSeconds;
	LastAppliedTimeSpeed = DesiredTimeSpeed;
	bLastAppliedSimulateRealSun = bSimulateRealSun;
	LastAppliedDawnTime = static_cast<float>(DawnTime);
	LastAppliedDuskTime = static_cast<float>(DuskTime);
}

void UUDSC_ControlSubsystem::ApplySolarSimulationSettings(const FUDSC_SolarSimulationSettings& Geography)
{
	AActor* SkyActor = GetSkyActor();
	if (!SkyActor) return;

	bool bChanged = false;
	bChanged |= FUDSC_ReflectionCache::SetFloat(SkyActor, "Latitude", {UDSC_Names::Sky::Latitude, TEXT("Latitude")}, Geography.Latitude);
	bChanged |= FUDSC_ReflectionCache::SetFloat(SkyActor, "Longitude", {UDSC_Names::Sky::Longitude, TEXT("Longitude")}, Geography.Longitude);
	bChanged |= FUDSC_ReflectionCache::SetFloat(SkyActor, "TimeZone", {UDSC_Names::Sky::TimeZone, TEXT("TimeZone")}, Geography.TimeZone);
	bChanged |= FUDSC_ReflectionCache::SetBool(
		SkyActor,
		"SimulateRealSun",
		{UDSC_Names::Sky::SimulateRealSun, TEXT("SimulateRealSun"), TEXT("bSimulateRealSun")},
		Geography.bSimulateRealSun);
	bChanged |= FUDSC_ReflectionCache::SetBool(
		SkyActor,
		"SimulateRealMoon",
		{UDSC_Names::Sky::SimulateRealMoon, TEXT("SimulateRealMoon"), TEXT("bSimulateRealMoon")},
		Geography.bSimulateRealMoon);
	bChanged |= FUDSC_ReflectionCache::SetBool(
		SkyActor,
		"SimulateRealStars",
		{UDSC_Names::Sky::SimulateRealStars, TEXT("SimulateRealStars"), TEXT("bSimulateRealStars")},
		Geography.bSimulateRealStars);
	bChanged |= FUDSC_ReflectionCache::SetBool(
		SkyActor,
		"DaylightSavingTime",
		{UDSC_Names::Sky::DaylightSavingTime, TEXT("DaylightSavingTime"), TEXT("bDaylightSavingTime")},
		Geography.bApplyDaylightSavingTime);

	if (bChanged)
	{
		FUDSC_ReflectionCache::Invoke(
			SkyActor,
			"StaticPropertiesSimulation",
			{UDSC_Names::Refresh::StaticSimulation, TEXT("StaticPropertiesSimulation")});
		FUDSC_ReflectionCache::Invoke(
			SkyActor,
			"UpdateActiveVariables",
			{UDSC_Names::Refresh::SkyActiveVariables, TEXT("UpdateActiveVariables")});
		LastConfiguredSkyActor.Reset();
		if (bHasContinuousTimeConfig)
		{
			ConfigureSkyContinuousTime(bDesiredAnimateTimeOfDay, DesiredFullDayRealSeconds, DesiredTimeSpeed);
		}
	}
}

namespace
{
	FString GetNormalizedParamName(const UFunction* Func, const FProperty* Param)
	{
		if (!Func || !Param) return FString();
		const FString Authored = FUDSC_ReflectionCache::NormalizeName(Func->GetAuthoredNameForField(Param));
		if (!Authored.IsEmpty()) return Authored;
		return FUDSC_ReflectionCache::NormalizeName(Param->GetName());
	}
}

bool UUDSC_ControlSubsystem::SetWeatherPreset(UObject* WeatherPresetAsset, float TransitionSeconds)
{
	if (!IsValid(WeatherPresetAsset)) return false;
	AActor* WeatherActor = GetWeatherActor();
	if (!WeatherActor)
	{
		CurrentWeatherPreset = WeatherPresetAsset;
		CurrentWeatherTransitionSeconds = TransitionSeconds;
		return false;
	}

	UFunction* Func = FUDSC_ReflectionCache::GetFunction(
		WeatherActor,
		"ChangeWeather",
		{TEXT("Change Weather"), TEXT("ChangeWeather")});
	if (!Func) return false;

	FStructOnScope ParamsScope(Func);
	uint8* Params = ParamsScope.GetStructMemory();
	if (!Params) return false;

	bool bSetPreset = false;
	FProperty* FallbackTransitionProp = nullptr;
	bool bSetTransition = false;
	const double SafeTransition = FMath::IsFinite(TransitionSeconds) ? FMath::Max(0.0, static_cast<double>(TransitionSeconds)) : 0.0;

	for (TFieldIterator<FProperty> It(Func); It; ++It)
	{
		FProperty* Param = *It;
		if (!Param || !Param->HasAnyPropertyFlags(CPF_Parm) || Param->HasAnyPropertyFlags(CPF_ReturnParm)) continue;

		const FString NormName = GetNormalizedParamName(Func, Param);

		if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Param))
		{
			if (!bSetPreset && ObjProp->PropertyClass && WeatherPresetAsset->IsA(ObjProp->PropertyClass))
			{
				ObjProp->SetObjectPropertyValue_InContainer(Params, WeatherPresetAsset);
				bSetPreset = true;
			}
			continue;
		}

		if (!bSetTransition && (CastField<FDoubleProperty>(Param) || CastField<FFloatProperty>(Param)))
		{
			const bool bLooksLikeTransition = NormName.Contains(TEXT("time")) || NormName.Contains(TEXT("transition")) || NormName.Contains(TEXT("duration"));
			if (bLooksLikeTransition)
			{
				if (FDoubleProperty* DoubleProp = CastField<FDoubleProperty>(Param)) DoubleProp->SetPropertyValue_InContainer(Params, SafeTransition);
				else if (FFloatProperty* FloatProp = CastField<FFloatProperty>(Param)) FloatProp->SetPropertyValue_InContainer(Params, static_cast<float>(SafeTransition));
				bSetTransition = true;
			}
			else if (!FallbackTransitionProp)
			{
				FallbackTransitionProp = Param;
			}
			continue;
		}

		if (FBoolProperty* BoolProp = CastField<FBoolProperty>(Param))
		{
			// Only touch explicit instant/skip/reset flags; never clobber unrelated bool parameters added by newer UDW versions.
			const bool bIsResetOrSkipFlag = NormName.Contains(TEXT("instant"))
				|| NormName.Contains(TEXT("skip"))
				|| NormName.Contains(TEXT("immediate"))
				|| NormName.Contains(TEXT("reset"));
			if (bIsResetOrSkipFlag)
			{
				BoolProp->SetPropertyValue_InContainer(Params, false);
			}
		}
	}

	if (!bSetTransition && FallbackTransitionProp)
	{
		if (FDoubleProperty* DoubleProp = CastField<FDoubleProperty>(FallbackTransitionProp)) DoubleProp->SetPropertyValue_InContainer(Params, SafeTransition);
		else if (FFloatProperty* FloatProp = CastField<FFloatProperty>(FallbackTransitionProp)) FloatProp->SetPropertyValue_InContainer(Params, static_cast<float>(SafeTransition));
	}

	if (bSetPreset)
	{
		WeatherActor->ProcessEvent(Func, Params);
		CurrentWeatherPreset = WeatherPresetAsset;
		CurrentWeatherTransitionSeconds = static_cast<float>(SafeTransition);
		return true;
	}

	return false;
}

bool UUDSC_ControlSubsystem::SetWeatherPresetBySoftPath(const FSoftObjectPath& WeatherPresetPath, float TransitionSeconds)
{
	if (WeatherPresetPath.IsNull()) return false;
	UObject* LoadedAsset = WeatherPresetPath.TryLoad();
	if (!LoadedAsset) return false;
	return SetWeatherPreset(LoadedAsset, TransitionSeconds);
}

void UUDSC_ControlSubsystem::ApplySkyWeatherProfile(const UUDSC_SkyWeatherProfile* Profile, float TransitionDuration)
{
	(void)TransitionDuration;
	ActiveProfile = Profile;
	if (!Profile) return;

	AActor* SkyActor = GetSkyActor();
	AActor* WeatherActor = GetWeatherActor();
	const UUDSC_UserSettings* User = UUDSC_UserSettings::Get();

	if (SkyActor) Profile->ApplyToUDS(SkyActor, User);
	if (WeatherActor) Profile->ApplyToUDW(WeatherActor, User);
	if (SkyActor && bHasContinuousTimeConfig)
	{
		ConfigureSkyContinuousTime(bDesiredAnimateTimeOfDay, DesiredFullDayRealSeconds, DesiredTimeSpeed);
	}
}

void UUDSC_ControlSubsystem::ApplyUserSettings(const UUDSC_UserSettings* Settings)
{
	const UUDSC_UserSettings* Effective = Settings ? Settings : UUDSC_UserSettings::Get();
	if (!Effective) return;

	AActor* SkyActor = GetSkyActor();
	AActor* WeatherActor = GetWeatherActor();
	const bool bHasActiveProfile = ActiveProfile.IsValid();

	if (bHasActiveProfile)
	{
		if (SkyActor) ActiveProfile->ApplyToUDS(SkyActor, Effective);
		if (WeatherActor) ActiveProfile->ApplyToUDW(WeatherActor, Effective);
	}

	// Only write fallback Sky fog/cloud user settings when ActiveProfile did not already apply & refresh them (prevents double-multiply and redundant refreshes).
	if (SkyActor && !bHasActiveProfile)
	{
		bool bDirtyHeightFog = false;
		bool bDirtyCloudMovement = false;

		if (FUDSC_ReflectionCache::SetBool(
			SkyActor,
			"UseVolumetricFog",
			{UDSC_Names::Sky::UseVolumetricFog, TEXT("UseVolumetricFog"), TEXT("bEnableVolumetricFog")},
			Effective->bEnableVolumetricFog))
		{
			bDirtyHeightFog = true;
		}

		if (FUDSC_ReflectionCache::SetFloat(
			SkyActor,
			"VolumetricFogScale",
			{TEXT("Volumetric Fog Scale"), TEXT("VolumetricFogScale"), TEXT("VolumetricFogIntensity")},
			Effective->VolumetricFogIntensity))
		{
			bDirtyHeightFog = true;
		}
		else if (FUDSC_ReflectionCache::SetFloat(
			SkyActor,
			"VolumetricFogExtinction",
			{UDSC_Names::Sky::VolumetricFogExtinction, TEXT("VolumetricFogExtinction")},
			2.5 * Effective->VolumetricFogIntensity))
		{
			bDirtyHeightFog = true;
		}

		if (FUDSC_ReflectionCache::SetFloat(
			SkyActor,
			"CloudSpeedScale",
			{TEXT("Cloud Speed Scale"), TEXT("CloudSpeedScale")},
			Effective->CloudSpeedScale))
		{
			bDirtyCloudMovement = true;
		}
		else if (FUDSC_ReflectionCache::SetFloat(
			SkyActor,
			"CloudSpeed",
			{UDSC_Names::Sky::CloudSpeed, TEXT("CloudSpeed")},
			0.35 * Effective->CloudSpeedScale))
		{
			bDirtyCloudMovement = true;
		}

		if (bDirtyHeightFog) FUDSC_ReflectionCache::Invoke(SkyActor, "StaticHeightFog", {UDSC_Names::Refresh::StaticHeightFog});
		if (bDirtyCloudMovement) FUDSC_ReflectionCache::Invoke(SkyActor, "StaticCloudMovement", {UDSC_Names::Refresh::StaticCloudMovement});
		if (bDirtyHeightFog || bDirtyCloudMovement)
		{
			FUDSC_ReflectionCache::Invoke(SkyActor, "UpdateActiveVariables", {UDSC_Names::Refresh::SkyActiveVariables});
		}
	}

	if (WeatherActor)
	{
		bool bRefreshWeather = false;

		bRefreshWeather |= FUDSC_ReflectionCache::SetFloat(
			WeatherActor,
			"ParticleDensityScale",
			{TEXT("Particle Density Scale"), TEXT("ParticleDensityScale"), TEXT("Weather Particle Density"), TEXT("Spawn Rate Scale"), TEXT("Particle Spawn Rate Scale")},
			Effective->ParticleDensityScale);

		const int32 ClampedCollision = FMath::Clamp(Effective->CollisionQuality, 0, 2);
		if (FUDSC_ReflectionCache::SetFloat(
			WeatherActor,
			"CollisionQuality",
			{TEXT("Particle Collision Quality"), TEXT("Collision Quality"), TEXT("CollisionQuality"), TEXT("Weather Particle Collision")},
			static_cast<double>(ClampedCollision)))
		{
			bRefreshWeather = true;
		}
		else if (FUDSC_ReflectionCache::SetEnum(
			WeatherActor,
			"CollisionQuality",
			{TEXT("Particle Collision Quality"), TEXT("Collision Quality"), TEXT("CollisionQuality"), TEXT("Weather Particle Collision")},
			static_cast<uint8>(ClampedCollision)))
		{
			bRefreshWeather = true;
		}

		bRefreshWeather |= FUDSC_ReflectionCache::SetBool(
			WeatherActor,
			"ReduceLightningFlashes",
			{TEXT("Reduce Lightning Flashes"), TEXT("bReduceLightningFlashes")},
			Effective->bReduceLightningFlashes);

		bRefreshWeather |= FUDSC_ReflectionCache::SetFloat(
			WeatherActor,
			"ScreenShakeScale",
			{TEXT("Screen Shake Scale"), TEXT("ScreenShakeScale"), TEXT("Camera Shake Intensity"), TEXT("Thunder Camera Shake Intensity"), TEXT("Wind Camera Shake Scale")},
			Effective->ScreenShakeScale);

		bRefreshWeather |= FUDSC_ReflectionCache::SetBool(
			WeatherActor,
			"EnableMaterialWeatherEffects",
			{TEXT("Enable Material Weather Effects"), TEXT("Use Material Weather Effects"), TEXT("bEnableMaterialWeatherEffects")},
			Effective->bEnableMaterialWeatherEffects);

		bRefreshWeather |= FUDSC_ReflectionCache::SetBool(
			WeatherActor,
			"EnableTemperatureCameraEffects",
			{TEXT("Enable Temperature Camera Effects"), TEXT("Enable Temperature Visual Effects"), TEXT("Screen Temperature Effects"), TEXT("bEnableTemperatureVisualEffects"), TEXT("bEnableTemperatureCameraEffects")},
			Effective->bEnableTemperatureVisualEffects);

		if (!bHasActiveProfile)
		{
			const float EffectiveFlash = Effective->GetEffectiveLightningFlashScale(1.0f);
			bRefreshWeather |= FUDSC_ReflectionCache::SetFloat(
				WeatherActor,
				"LightningFlashDay",
				{UDSC_Names::Weather::LightningFlashDay, TEXT("LightningFlashDay"), TEXT("Lightning Flash Intensity")},
				EffectiveFlash);
			bRefreshWeather |= FUDSC_ReflectionCache::SetFloat(
				WeatherActor,
				"LightningFlashNight",
				{UDSC_Names::Weather::LightningFlashNight, TEXT("LightningFlashNight")},
				EffectiveFlash);

			const float WetnessScale = Effective->bEnableMaterialWeatherEffects ? Effective->MaterialWetnessIntensity : 0.0f;
			const float SnowScale = Effective->bEnableMaterialWeatherEffects ? 1.0f : 0.0f;
			const float DustScale = Effective->bEnableMaterialWeatherEffects ? 0.5f : 0.0f;
			bRefreshWeather |= FUDSC_ReflectionCache::SetFloat(
				WeatherActor,
				"MaxMaterialWetness",
				{UDSC_Names::Weather::MaxMaterialWetness, TEXT("MaxMaterialWetness")},
				WetnessScale);
			bRefreshWeather |= FUDSC_ReflectionCache::SetFloat(
				WeatherActor,
				"MaxMaterialSnowCoverage",
				{UDSC_Names::Weather::MaxMaterialSnowCoverage, TEXT("MaxMaterialSnowCoverage")},
				SnowScale);
			bRefreshWeather |= FUDSC_ReflectionCache::SetFloat(
				WeatherActor,
				"MaxDustCoverage",
				{UDSC_Names::Weather::MaxDustCoverage, TEXT("MaxDustCoverage")},
				DustScale);
		}

		if (bRefreshWeather)
		{
			FUDSC_ReflectionCache::Invoke(WeatherActor, "ForceTick", {UDSC_Names::Refresh::WeatherForceTick, TEXT("ForceTick")});
		}
	}
}

void UUDSC_ControlSubsystem::SetVisualsActive(bool bActive)
{
	const bool bChanged = (bVisualsActive != bActive);
	bVisualsActive = bActive;
	AActor* SkyActor = GetSkyActor();
	if (SkyActor)
	{
		SkyActor->SetActorHiddenInGame(!bActive);
		SkyActor->SetActorTickEnabled(bActive);
		if (bActive && SkyActor->GetActorTickInterval() > 0.0f) SkyActor->SetActorTickInterval(0.0f);
	}
	AActor* WeatherActor = GetWeatherActor();
	if (WeatherActor)
	{
		WeatherActor->SetActorHiddenInGame(!bActive);
		WeatherActor->SetActorTickEnabled(bActive);
	}
	if (bChanged && SkyActor && bHasContinuousTimeConfig)
	{
		LastConfiguredSkyActor.Reset();
		const UUDSC_TimeWeatherComponent* Comp = GetTimeWeatherComponent();
		const bool bTargetAnim = Comp ? Comp->ShouldAnimateUDSTimeOfDay() : bDesiredAnimateTimeOfDay;
		ConfigureSkyContinuousTime(bTargetAnim, DesiredFullDayRealSeconds, DesiredTimeSpeed);
	}
}

namespace
{
	bool MatchesStructPropertyName(const UStruct* Struct, const FProperty* Prop, const FString& NormTarget)
	{
		if (!Struct || !Prop || NormTarget.IsEmpty()) return false;
		if (FUDSC_ReflectionCache::NormalizeName(Prop->GetName()) == NormTarget) return true;
		if (FUDSC_ReflectionCache::NormalizeName(Struct->GetAuthoredNameForField(Prop)) == NormTarget) return true;
#if WITH_EDITOR
		if (FUDSC_ReflectionCache::NormalizeName(Prop->GetMetaData(TEXT("DisplayName"))) == NormTarget) return true;
#endif
		return false;
	}
}

bool UUDSC_ControlSubsystem::GetNumericStructProperty(
	const UStruct* Struct,
	const void* Container,
	const FString& PropertyName,
	double& OutValue)
{
	if (!Struct || !Container) return false;

	const FString NormTarget = FUDSC_ReflectionCache::NormalizeName(PropertyName);
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		FProperty* Prop = *It;
		if (!Prop) continue;

		if (MatchesStructPropertyName(Struct, Prop, NormTarget))
		{
			if (const FNumericProperty* NumProp = CastField<FNumericProperty>(Prop))
			{
				const void* ValuePtr = NumProp->ContainerPtrToValuePtr<void>(Container);
				if (NumProp->IsFloatingPoint())
				{
					OutValue = NumProp->GetFloatingPointPropertyValue(ValuePtr);
					return true;
				}
				OutValue = static_cast<double>(NumProp->GetSignedIntPropertyValue(ValuePtr));
				return true;
			}
		}
	}
	return false;
}

bool UUDSC_ControlSubsystem::SetNumericStructProperty(
	const UStruct* Struct,
	void* Container,
	const FString& PropertyName,
	double Value)
{
	if (!Struct || !Container) return false;

	const FString NormTarget = FUDSC_ReflectionCache::NormalizeName(PropertyName);
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		FProperty* Prop = *It;
		if (!Prop) continue;

		if (MatchesStructPropertyName(Struct, Prop, NormTarget))
		{
			if (FNumericProperty* NumProp = CastField<FNumericProperty>(Prop))
			{
				void* ValuePtr = NumProp->ContainerPtrToValuePtr<void>(Container);
				if (NumProp->IsFloatingPoint())
				{
					NumProp->SetFloatingPointPropertyValue(ValuePtr, Value);
					return true;
				}
				NumProp->SetIntPropertyValue(ValuePtr, static_cast<int64>(FMath::RoundToDouble(Value)));
				return true;
			}
		}
	}
	return false;
}

bool UUDSC_ControlSubsystem::GetBoolStructProperty(
	const UStruct* Struct,
	const void* Container,
	const FString& PropertyName,
	bool& OutValue)
{
	if (!Struct || !Container) return false;

	const FString NormTarget = FUDSC_ReflectionCache::NormalizeName(PropertyName);
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		FProperty* Prop = *It;
		if (!Prop) continue;

		if (MatchesStructPropertyName(Struct, Prop, NormTarget))
		{
			if (const FBoolProperty* BoolProp = CastField<FBoolProperty>(Prop))
			{
				OutValue = BoolProp->GetPropertyValue(BoolProp->ContainerPtrToValuePtr<void>(Container));
				return true;
			}
		}
	}
	return false;
}

bool UUDSC_ControlSubsystem::CopyUDWWeatherStateToSnapshot(
	const UStruct* WeatherStateStruct,
	const void* WeatherState,
	FUDSC_UDWWeatherStateSnapshot& OutSnapshot)
{
	return GetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Cloud Coverage"), OutSnapshot.CloudCoverage)
		&& GetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Rain"), OutSnapshot.Rain)
		&& GetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Snow"), OutSnapshot.Snow)
		&& GetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Thunder/Lightning"), OutSnapshot.ThunderLightning)
		&& GetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Wind Intensity"), OutSnapshot.WindIntensity)
		&& GetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Fog"), OutSnapshot.Fog)
		&& GetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Dust"), OutSnapshot.Dust)
		&& GetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Material Wetness"), OutSnapshot.MaterialWetness)
		&& GetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Material Snow Coverage"), OutSnapshot.MaterialSnowCoverage)
		&& GetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Material Dust Coverage"), OutSnapshot.MaterialDustCoverage);
}

bool UUDSC_ControlSubsystem::CopySnapshotToUDWWeatherState(
	const FUDSC_UDWWeatherStateSnapshot& Snapshot,
	const UStruct* WeatherStateStruct,
	void* WeatherState)
{
	return SetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Cloud Coverage"), Snapshot.CloudCoverage)
		&& SetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Rain"), Snapshot.Rain)
		&& SetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Snow"), Snapshot.Snow)
		&& SetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Thunder/Lightning"), Snapshot.ThunderLightning)
		&& SetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Wind Intensity"), Snapshot.WindIntensity)
		&& SetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Fog"), Snapshot.Fog)
		&& SetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Dust"), Snapshot.Dust)
		&& SetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Material Wetness"), Snapshot.MaterialWetness)
		&& SetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Material Snow Coverage"), Snapshot.MaterialSnowCoverage)
		&& SetNumericStructProperty(WeatherStateStruct, WeatherState, TEXT("Material Dust Coverage"), Snapshot.MaterialDustCoverage);
}

bool UUDSC_ControlSubsystem::ResumeWeatherTransition(double Duration, double Timer, const FUDSC_UDWWeatherStateSnapshot& Snapshot)
{
	if (Duration <= 0.0 || Timer < 0.0 || Timer >= Duration) return false;
	AActor* WeatherActor = GetWeatherActor();
	if (!WeatherActor) return false;

	UFunction* Function = FUDSC_ReflectionCache::GetFunction(
		WeatherActor,
		"ClientResumeSavedWeatherChange",
		{TEXT("Client Resume Saved Weather Change"), TEXT("Resume Saved Weather Change"), TEXT("ClientResumeSavedWeatherChange")});
	if (!Function) return false;

	FStructOnScope ParamsScope(Function);
	uint8* Params = ParamsScope.GetStructMemory();
	if (!Params) return false;

	const bool bSetDuration = SetNumericStructProperty(Function, Params, TEXT("Transition Duration"), Duration);
	const bool bSetTimer = SetNumericStructProperty(Function, Params, TEXT("Transition Timer"), Timer);

	bool bSetOldState = false;
	FProperty* OldStateProp = nullptr;
	const FString NormOldState = FUDSC_ReflectionCache::NormalizeName(TEXT("OldState"));
	const FString NormOldWeatherState = FUDSC_ReflectionCache::NormalizeName(TEXT("OldWeatherState"));
	for (TFieldIterator<FProperty> It(Function); It; ++It)
	{
		FProperty* Prop = *It;
		if (!Prop) continue;
		if (MatchesStructPropertyName(Function, Prop, NormOldState) || MatchesStructPropertyName(Function, Prop, NormOldWeatherState))
		{
			OldStateProp = Prop;
			break;
		}
	}
	if (FStructProperty* StructProp = CastField<FStructProperty>(OldStateProp))
	{
		if (StructProp->Struct)
		{
			void* OldStateMem = StructProp->ContainerPtrToValuePtr<void>(Params);
			bSetOldState = CopySnapshotToUDWWeatherState(Snapshot, StructProp->Struct, OldStateMem);
		}
	}

	if (!bSetDuration || !bSetTimer || !bSetOldState) return false;

	WeatherActor->ProcessEvent(Function, Params);
	return true;
}

bool UUDSC_ControlSubsystem::CaptureWeatherTransition(
	double& OutDuration,
	double& OutTimer,
	FUDSC_UDWWeatherStateSnapshot& OutSnapshot) const
{
	AActor* SkyActor = GetSkyActor();
	if (!SkyActor) return false;

	UFunction* CreateStateFunc = FUDSC_ReflectionCache::GetFunction(
		SkyActor,
		"CreateUDSAndUDWStateForSaving",
		{TEXT("Create UDS and UDW State for Saving"), TEXT("CreateUDSAndUDWStateForSaving")});
	if (!CreateStateFunc) return false;

	FStructProperty* PackagedStateProp = nullptr;
	for (TFieldIterator<FProperty> It(CreateStateFunc); It; ++It)
	{
		FProperty* Param = *It;
		if (Param && Param->HasAllPropertyFlags(CPF_Parm | CPF_OutParm) && !Param->HasAnyPropertyFlags(CPF_ReturnParm))
		{
			PackagedStateProp = CastField<FStructProperty>(Param);
			if (PackagedStateProp) break;
		}
	}
	if (!PackagedStateProp || !PackagedStateProp->Struct) return false;

	FStructOnScope ParamsScope(CreateStateFunc);
	uint8* Params = ParamsScope.GetStructMemory();
	if (!Params) return false;
	SkyActor->ProcessEvent(CreateStateFunc, Params);

	const void* PackagedState = PackagedStateProp->ContainerPtrToValuePtr<void>(Params);
	if (!PackagedState) return false;

	bool bIncludesWeatherState = false;
	if (!GetBoolStructProperty(PackagedStateProp->Struct, PackagedState, TEXT("Includes Weather State"), bIncludesWeatherState) || !bIncludesWeatherState) return false;

	bool bTransitionActive = false;
	if (!GetBoolStructProperty(PackagedStateProp->Struct, PackagedState, TEXT("Transition Active"), bTransitionActive) || !bTransitionActive) return false;

	double Duration = 0.0;
	double Timer = 0.0;
	if (!GetNumericStructProperty(PackagedStateProp->Struct, PackagedState, TEXT("Transition Duration"), Duration) ||
		!GetNumericStructProperty(PackagedStateProp->Struct, PackagedState, TEXT("Transition Timer"), Timer) ||
		!FMath::IsFinite(Duration) || !FMath::IsFinite(Timer))
	{
		return false;
	}

	FProperty* OldWeatherProp = nullptr;
	const FString NormOld = FUDSC_ReflectionCache::NormalizeName(TEXT("Old Weather State"));
	const FString NormOldShort = FUDSC_ReflectionCache::NormalizeName(TEXT("OldState"));
	for (TFieldIterator<FProperty> It(PackagedStateProp->Struct); It; ++It)
	{
		FProperty* Prop = *It;
		if (!Prop) continue;
		if (MatchesStructPropertyName(PackagedStateProp->Struct, Prop, NormOld) || MatchesStructPropertyName(PackagedStateProp->Struct, Prop, NormOldShort))
		{
			OldWeatherProp = Prop;
			break;
		}
	}
	FStructProperty* OldWeatherStructProp = CastField<FStructProperty>(OldWeatherProp);
	if (!OldWeatherStructProp || !OldWeatherStructProp->Struct) return false;

	const void* OldWeatherState = OldWeatherStructProp->ContainerPtrToValuePtr<void>(PackagedState);
	if (!CopyUDWWeatherStateToSnapshot(OldWeatherStructProp->Struct, OldWeatherState, OutSnapshot)) return false;

	OutDuration = FMath::Max(0.0, Duration);
	OutTimer = FMath::Clamp(Timer, 0.0, OutDuration);
	return true;
}

bool UUDSC_ControlSubsystem::CaptureWeatherTransitionState(FUDSC_WeatherTransitionSaveState& OutState) const
{
	OutState = FUDSC_WeatherTransitionSaveState();
	double Duration = 0.0;
	double Timer = 0.0;
	FUDSC_UDWWeatherStateSnapshot Snapshot;
	if (!CaptureWeatherTransition(Duration, Timer, Snapshot)) return false;

	OutState.bTransitionActive = true;
	OutState.bHasOldWeatherState = true;
	OutState.TransitionDuration = Duration;
	OutState.TransitionTimer = Timer;
	OutState.OldWeatherState = Snapshot;
	if (!OutState.IsResumable())
	{
		OutState = FUDSC_WeatherTransitionSaveState();
		return false;
	}
	return true;
}

bool UUDSC_ControlSubsystem::RestoreWeatherTransitionState(const FUDSC_WeatherTransitionSaveState& InState)
{
	if (!InState.IsResumable()) return true;
	return ResumeWeatherTransition(InState.TransitionDuration, InState.TransitionTimer, InState.OldWeatherState);
}

bool UUDSC_ControlSubsystem::TriggerLightningStrike(FVector CustomLocation, bool bUseCustomLocation)
{
	AActor* WeatherActor = GetWeatherActor();
	if (!WeatherActor) return false;

	UFunction* Func = FUDSC_ReflectionCache::GetFunction(
		WeatherActor,
		"FlashLightning",
		{TEXT("Flash Lightning"), TEXT("FlashLightning"), TEXT("Trigger Lightning Strike"), TEXT("TriggerLightning")});
	if (!Func) return false;

	FStructOnScope ParamsScope(Func);
	uint8* Params = ParamsScope.GetStructMemory();
	if (!Params) return false;

	const FVector SafeLocation = CustomLocation.ContainsNaN() ? FVector::ZeroVector : CustomLocation;
	FStructProperty* FallbackVectorProp = nullptr;
	bool bSetLocation = false;
	FBoolProperty* FallbackBoolProp = nullptr;
	bool bSetUseCustomBool = false;

	auto WriteVectorParam = [Params, &SafeLocation](FStructProperty* StructProp) -> bool
	{
		const UScriptStruct* InnerStruct = StructProp ? StructProp->Struct.Get() : nullptr;
		if (!InnerStruct) return false;
		if (InnerStruct == TBaseStructure<FVector>::Get()
			|| InnerStruct->GetFName() == NAME_Vector
			|| InnerStruct->GetFName() == NAME_Vector3d)
		{
			*StructProp->ContainerPtrToValuePtr<FVector>(Params) = SafeLocation;
			return true;
		}
		if (InnerStruct->GetFName() == NAME_Vector3f)
		{
			*StructProp->ContainerPtrToValuePtr<FVector3f>(Params) = FVector3f(SafeLocation);
			return true;
		}
		return false;
	};

	for (TFieldIterator<FProperty> It(Func); It; ++It)
	{
		FProperty* Param = *It;
		if (!Param || !Param->HasAnyPropertyFlags(CPF_Parm) || Param->HasAnyPropertyFlags(CPF_ReturnParm)) continue;

		const FString NormName = GetNormalizedParamName(Func, Param);

		if (FStructProperty* StructProp = CastField<FStructProperty>(Param))
		{
			const UScriptStruct* InnerStruct = StructProp->Struct.Get();
			const bool bIsVec = InnerStruct && (InnerStruct == TBaseStructure<FVector>::Get()
				|| InnerStruct->GetFName() == NAME_Vector
				|| InnerStruct->GetFName() == NAME_Vector3d
				|| InnerStruct->GetFName() == NAME_Vector3f);
			if (bIsVec)
			{
				if (!bSetLocation && (NormName.Contains(TEXT("location")) || NormName.Contains(TEXT("pos")) || NormName.Contains(TEXT("custom"))))
				{
					bSetLocation = WriteVectorParam(StructProp);
				}
				else if (!FallbackVectorProp)
				{
					FallbackVectorProp = StructProp;
				}
			}
		}
		else if (FBoolProperty* BoolProp = CastField<FBoolProperty>(Param))
		{
			// Match custom/location/override flags by authored parameter name so unrelated lightning flags are preserved.
			if (!bSetUseCustomBool && (NormName.Contains(TEXT("custom")) || NormName.Contains(TEXT("location")) || NormName.Contains(TEXT("specific")) || NormName.Contains(TEXT("override"))))
			{
				BoolProp->SetPropertyValue_InContainer(Params, bUseCustomLocation);
				bSetUseCustomBool = true;
			}
			else if (!FallbackBoolProp)
			{
				FallbackBoolProp = BoolProp;
			}
		}
	}

	if (!bSetLocation && FallbackVectorProp) WriteVectorParam(FallbackVectorProp);
	if (!bSetUseCustomBool && FallbackBoolProp && bUseCustomLocation)
	{
		FallbackBoolProp->SetPropertyValue_InContainer(Params, true);
	}

	WeatherActor->ProcessEvent(Func, Params);
	return true;
}

void UUDSC_ControlSubsystem::RegisterTimeWeatherComponent(UUDSC_TimeWeatherComponent* InComponent)
{
	if (!InComponent) return;
	RegisteredTimeWeatherComponent = InComponent;
	OnTimeWeatherComponentRegisteredNative.Broadcast(InComponent);
}

void UUDSC_ControlSubsystem::UnregisterTimeWeatherComponent(UUDSC_TimeWeatherComponent* InComponent)
{
	if (RegisteredTimeWeatherComponent.Get() == InComponent)
	{
		RegisteredTimeWeatherComponent.Reset();
		OnTimeWeatherComponentUnregisteredNative.Broadcast(InComponent);
	}
}

UUDSC_TimeWeatherComponent* UUDSC_ControlSubsystem::GetTimeWeatherComponent() const
{
	if (RegisteredTimeWeatherComponent.IsValid()) return RegisteredTimeWeatherComponent.Get();
	UWorld* World = GetWorld();
	if (!World) return nullptr;
	if (AGameStateBase* GS = World->GetGameState())
	{
		if (UUDSC_TimeWeatherComponent* Comp = GS->FindComponentByClass<UUDSC_TimeWeatherComponent>())
		{
			RegisteredTimeWeatherComponent = Comp;
			return Comp;
		}
	}
	return nullptr;
}

void UUDSC_ControlSubsystem::BroadcastDayAdvanced(int32 DaysAdvanced, FName SeasonId, bool bIsRainyWeather)
{
	OnDayAdvancedNative.Broadcast(DaysAdvanced, SeasonId, bIsRainyWeather);
}
