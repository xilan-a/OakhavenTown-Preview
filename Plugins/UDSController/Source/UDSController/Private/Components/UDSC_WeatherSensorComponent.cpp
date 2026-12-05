// Copyright @Cooker Dev

#include "Components/UDSC_WeatherSensorComponent.h"
#include "Camera/CameraComponent.h"
#include "CollisionQueryParams.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Data/UDSC_UserSettings.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "Settings/UDSC_DeveloperSettings.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Subsystems/UDSC_HeatSourceSubsystem.h"
#include "TimerManager.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace
{
	bool HasSignificantThermalSnapshotDelta(const FUDSC_ThermalSnapshot& A, const FUDSC_ThermalSnapshot& B)
	{
		return A.State != B.State
			|| !FMath::IsNearlyEqual(A.AmbientTemperatureCelsius, B.AmbientTemperatureCelsius, 0.1f)
			|| !FMath::IsNearlyEqual(A.LocalHeatDeltaCelsius, B.LocalHeatDeltaCelsius, 0.1f)
			|| !FMath::IsNearlyEqual(A.EffectiveTemperatureCelsius, B.EffectiveTemperatureCelsius, 0.1f)
			|| !FMath::IsNearlyEqual(A.Wetness, B.Wetness, 0.01f)
			|| !FMath::IsNearlyEqual(A.WindExposure, B.WindExposure, 0.01f)
			|| !FMath::IsNearlyEqual(A.ColdProtection, B.ColdProtection, 0.01f)
			|| !FMath::IsNearlyEqual(A.HeatProtection, B.HeatProtection, 0.01f)
			|| !FMath::IsNearlyEqual(A.ThermalStress, B.ThermalStress, 0.005f);
	}
}

UUDSC_WeatherSensorComponent::UUDSC_WeatherSensorComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);

	FallbackSample.TemperatureCelsius = 20.0f;
	FallbackSample.Wetness = 0.0f;
	FallbackSample.DirectRainHit = 0.0f;
	FallbackSample.DirectSnowHit = 0.0f;
	FallbackSample.WindExposure = 0.0f;
	FallbackSample.InteriorAlpha = 0.0f;
	FallbackSample.bValid = false;
}

void UUDSC_WeatherSensorComponent::BeginPlay()
{
	Super::BeginPlay();
	if (bAutoDiscoverSensorTarget) ResolveSensorTarget();
	if (bEnableThermalEvaluation) StartThermalEvaluationTimer();
}

void UUDSC_WeatherSensorComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopThermalEvaluationTimer();
	ClearLocalScreenThermalFeedback();
	DetachThermalPostProcessMID();
	ThermalPostProcessMID = nullptr;
	bHasEvaluatedThermalState = false;
	LastThermalEvaluationWorldSeconds = -1.0;
	bHasNetSyncedSnapshot = false;
	Super::EndPlay(EndPlayReason);
}

void UUDSC_WeatherSensorComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(UUDSC_WeatherSensorComponent, ThermalSnapshot, COND_OwnerOnly);
}

UActorComponent* UUDSC_WeatherSensorComponent::ResolveSensorTarget()
{
	return EnsureUDWStatusComponent();
}

UActorComponent* UUDSC_WeatherSensorComponent::EnsureUDWStatusComponent()
{
	if (CachedUDWStatusComponent.IsValid()) return CachedUDWStatusComponent.Get();

	AActor* Owner = GetOwner();
	if (!Owner) return nullptr;

	// 1. Scan existing components on Owner for Weather_Status or required properties (prevents duplicates)
	TInlineComponentArray<UActorComponent*> Components;
	Owner->GetComponents(Components);
	for (UActorComponent* Comp : Components)
	{
		if (!Comp || Comp == this) continue;
		if (FUDSC_ReflectionCache::GetProperty(Comp, FName(TEXT("TemperatureC")), { TEXT("Temperature (C)"), TEXT("Temperature"), TEXT("TemperatureC") }) ||
			Comp->GetClass()->GetName().Contains(TEXT("Weather_Status")))
		{
			CachedUDWStatusComponent = Comp;
			return Comp;
		}
	}

	// 2. Auto-spawn non-replicated local UDW helper component on Server or Client when UDW exists locally
	if (!bAutoSpawnUDWStatusComponent || !ResolveUDWActor()) return nullptr;
	if (!UDWActorWeatherStatusComponentClass.IsValid()) return nullptr;

	UClass* ComponentClass = UDWActorWeatherStatusComponentClass.TryLoadClass<UActorComponent>();
	if (!ComponentClass || !ComponentClass->IsChildOf(UActorComponent::StaticClass())) return nullptr;

	const FName UniqueStatusName = MakeUniqueObjectName(Owner, ComponentClass, TEXT("UDSC_RuntimeWeatherStatus"));
	UActorComponent* NewComp = NewObject<UActorComponent>(Owner, ComponentClass, UniqueStatusName);
	if (!NewComp) return nullptr;

	NewComp->SetIsReplicated(false);
	FUDSC_ReflectionCache::SetFloat(NewComp, FName(TEXT("StatusQueryPeriod")), { TEXT("Status Query Period") }, 2.0);
	FUDSC_ReflectionCache::SetFloat(NewComp, FName(TEXT("UpdateValuesPeriod")), { TEXT("Update Values Period") }, 0.25);
	FUDSC_ReflectionCache::SetFloat(NewComp, FName(TEXT("MaxActiveDistance")), { TEXT("Max Active Distance") }, 200000.0);
	FUDSC_ReflectionCache::SetBool(NewComp, FName(TEXT("TemperatureLocal")), { TEXT("Temperature Local to Actor Location") }, true);
	FUDSC_ReflectionCache::SetBool(NewComp, FName(TEXT("AutoActivate")), { TEXT("bAutoActivate") }, true);

	Owner->AddInstanceComponent(NewComp);
	NewComp->RegisterComponent();
	NewComp->Activate(true);
	CachedUDWStatusComponent = NewComp;
	return NewComp;
}

void UUDSC_WeatherSensorComponent::SetSensorTarget(UActorComponent* InTargetComponent)
{
	if (CachedUDWStatusComponent.Get() != InTargetComponent)
	{
		LastSampleTimestamp = -1000.0;
		CachedSample.bValid = false;
	}
	CachedUDWStatusComponent = InTargetComponent;
}

void UUDSC_WeatherSensorComponent::SetMockMode(bool bEnabled, const FUDSC_LocalWeatherSample& InMockSample)
{
	// Invalidate throttle cache when switching between real and mock sources; preserve throttle window when mutating mock payload in place.
	if (bMockMode != bEnabled)
	{
		LastSampleTimestamp = -1000.0;
		CachedSample.bValid = false;
	}
	bMockMode = bEnabled;
	MockSampleData = InMockSample;
}

bool UUDSC_WeatherSensorComponent::HasValidSensorTarget() const
{
	if (bMockMode) return MockSampleData.bValid;
	return CachedUDWStatusComponent.IsValid() && CachedUDWStatusComponent->IsActive();
}

bool UUDSC_WeatherSensorComponent::SampleLocalWeather(FUDSC_LocalWeatherSample& OutSample, bool bForceRefresh)
{
	const double CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	// 1. Throttling check: return cached sample if called within throttle window
	if (!bForceRefresh && CachedSample.bValid && SampleThrottleInterval > 0.0f)
	{
		if ((CurrentTime - LastSampleTimestamp) >= 0.0 && (CurrentTime - LastSampleTimestamp) < SampleThrottleInterval)
		{
			OutSample = CachedSample;
			return true;
		}
	}

	// 2. Mock mode bypass for testing
	if (bMockMode)
	{
		OutSample = MockSampleData;
		OutSample.SampleTimestamp = CurrentTime;
		CachedSample = OutSample;
		LastSampleTimestamp = CurrentTime;
		return MockSampleData.bValid;
	}

	// 3. Query target component via reflection cache
	UActorComponent* Target = ResolveSensorTarget();
	FUDSC_LocalWeatherSample NewSample;
	bool bSuccess = false;

	if (Target && Target->IsActive())
	{
		bSuccess = QuerySensorTargetProperties(Target, NewSample, nullptr);
	}

	// 4. Fallback to global UDW actor if component query was unavailable
	if (!bSuccess)
	{
		bSuccess = QueryUDWGlobalWeather(NewSample, nullptr);
	}

	// 5. Fallback to pure C++ UUDSC_TimeWeatherComponent synthesis when UDW is absent
	if (!bSuccess)
	{
		bSuccess = SynthesizeWeatherFromTimeComponent(NewSample, nullptr);
	}

	// 6. Return result or safe fallback
	if (bSuccess)
	{
		NewSample.bValid = true;
		NewSample.SampleTimestamp = CurrentTime;
		CachedSample = NewSample;
		LastSampleTimestamp = CurrentTime;
		OutSample = NewSample;
		return true;
	}

	OutSample = FallbackSample;
	OutSample.bValid = false;
	OutSample.SampleTimestamp = CurrentTime;
	CachedSample = OutSample;
	LastSampleTimestamp = CurrentTime;
	return false;
}

bool UUDSC_WeatherSensorComponent::SampleLocalWeatherAtLocation(
	const FVector& WorldLocation,
	FUDSC_LocalWeatherSample& OutSample,
	bool bForceRefresh)
{
	(void)bForceRefresh;
	const double CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	if (bMockMode)
	{
		OutSample = MockSampleData;
		OutSample.SampleTimestamp = CurrentTime;
		return MockSampleData.bValid;
	}

	UActorComponent* Target = ResolveSensorTarget();
	FUDSC_LocalWeatherSample NewSample;
	bool bSuccess = false;

	if (Target && Target->IsActive())
	{
		bSuccess = QuerySensorTargetProperties(Target, NewSample, &WorldLocation);
	}
	if (!bSuccess)
	{
		bSuccess = QueryUDWGlobalWeather(NewSample, &WorldLocation);
	}
	if (!bSuccess)
	{
		bSuccess = SynthesizeWeatherFromTimeComponent(NewSample, &WorldLocation);
	}

	if (bSuccess)
	{
		NewSample.bValid = true;
		NewSample.SampleTimestamp = CurrentTime;
		OutSample = NewSample;
		return true;
	}

	OutSample = FallbackSample;
	OutSample.bValid = false;
	OutSample.SampleTimestamp = CurrentTime;
	return false;
}

bool UUDSC_WeatherSensorComponent::EvaluateOverheadShelter(
	FUDSC_LocalWeatherSample& InOutSample,
	bool bHasPropertyEnclosure,
	float PropertyInteriorAlpha,
	const FVector* LocationOverride) const
{
	bool bRoofHit = false;
	if (const UWorld* World = GetWorld())
	{
		const AActor* Owner = GetOwner();
		const FVector WorldLocation = LocationOverride
			? *LocationOverride
			: (Owner ? Owner->GetActorLocation() : FVector::ZeroVector);
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(UDSC_OverheadShelterTrace), false, Owner);
		if (Owner)
		{
			TArray<AActor*> AttachedActors;
			Owner->GetAttachedActors(AttachedActors, /*bResetArray=*/true, /*bRecursivelyIncludeAttachedActors=*/true);
			QueryParams.AddIgnoredActors(AttachedActors);
		}
		FHitResult HitResult;
		bRoofHit = World->LineTraceSingleByChannel(
			HitResult,
			WorldLocation + FVector(0.0f, 0.0f, 50.0f),
			WorldLocation + FVector(0.0f, 0.0f, 1500.0f),
			ECC_Visibility,
			QueryParams);
	}

	if (bRoofHit)
	{
		InOutSample.InteriorAlpha = 1.0f;
		InOutSample.DirectRainHit = 0.0f;
		InOutSample.DirectSnowHit = 0.0f;
		InOutSample.WindExposure *= 0.15f;
		return true;
	}

	if (bHasPropertyEnclosure)
	{
		InOutSample.InteriorAlpha = FMath::Clamp(PropertyInteriorAlpha, 0.0f, 1.0f);
		if (InOutSample.InteriorAlpha >= 1.0f - KINDA_SMALL_NUMBER)
		{
			InOutSample.DirectRainHit = 0.0f;
			InOutSample.DirectSnowHit = 0.0f;
			InOutSample.WindExposure *= 0.15f;
		}
		else if (InOutSample.InteriorAlpha > 0.0f)
		{
			const float ExposureScale = 1.0f - InOutSample.InteriorAlpha;
			InOutSample.DirectRainHit *= ExposureScale;
			InOutSample.DirectSnowHit *= ExposureScale;
			InOutSample.WindExposure *= FMath::Lerp(1.0f, 0.15f, InOutSample.InteriorAlpha);
		}
		return InOutSample.InteriorAlpha > 0.0f;
	}

	InOutSample.InteriorAlpha = 0.0f;
	return false;
}

bool UUDSC_WeatherSensorComponent::QuerySensorTargetProperties(
	UActorComponent* Target,
	FUDSC_LocalWeatherSample& OutSample,
	const FVector* LocationOverride)
{
	if (!Target) return false;

	FProperty* UDWProp = FUDSC_ReflectionCache::GetProperty(Target, FName(TEXT("UDW")), { TEXT("UDW"), TEXT("Weather Actor"), TEXT("WeatherActor") });
	if (UDWProp)
	{
		if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(UDWProp))
		{
			UObject* UDWObj = ObjProp->GetObjectPropertyValue_InContainer(Target);
			if (!UDWObj) return false;
		}
	}

	double TempVal = 20.0;
	if (!FUDSC_ReflectionCache::GetFloat(Target, FName(TEXT("TemperatureC")), { TEXT("Temperature (C)"), TEXT("Temperature"), TEXT("TemperatureC") }, TempVal)) return false;
	OutSample.TemperatureCelsius = static_cast<float>(TempVal);

	double WetVal = 0.0;
	FUDSC_ReflectionCache::GetFloat(Target, FName(TEXT("Wet")), { TEXT("Wet"), TEXT("Wetness") }, WetVal);
	OutSample.Wetness = FMath::Clamp(static_cast<float>(WetVal), 0.0f, 1.0f);

	double RainVal = 0.0;
	FUDSC_ReflectionCache::GetFloat(Target, FName(TEXT("HitByRain")), { TEXT("Hit by Rain"), TEXT("HitByRain") }, RainVal);
	OutSample.DirectRainHit = FMath::Clamp(static_cast<float>(RainVal), 0.0f, 1.0f);

	double SnowVal = 0.0;
	FUDSC_ReflectionCache::GetFloat(Target, FName(TEXT("HitBySnow")), { TEXT("Hit by Snow"), TEXT("HitBySnow"), TEXT("Snow") }, SnowVal);
	OutSample.DirectSnowHit = FMath::Clamp(static_cast<float>(SnowVal), 0.0f, 1.0f);

	double WindVal = 0.0;
	FUDSC_ReflectionCache::GetFloat(Target, FName(TEXT("Wind")), { TEXT("Wind"), TEXT("WindExposure") }, WindVal);
	OutSample.WindExposure = FMath::Clamp(static_cast<float>(WindVal), 0.0f, 1.0f);

	bool bHasPropertyEnclosure = false;
	float PropertyInteriorAlpha = 0.0f;

	double EnclosureVal = 0.0;
	if (FUDSC_ReflectionCache::GetFloat(
		Target,
		FName(TEXT("InteriorAlpha")),
		{ TEXT("Interior Alpha"), TEXT("InteriorAlpha"), TEXT("Enclosure"), TEXT("Roof Occlusion"), TEXT("RoofOcclusion") },
		EnclosureVal))
	{
		bHasPropertyEnclosure = true;
		PropertyInteriorAlpha = FMath::Clamp(static_cast<float>(EnclosureVal), 0.0f, 1.0f);
	}

	bool bUnderRoof = false;
	if (FUDSC_ReflectionCache::GetBool(
		Target,
		FName(TEXT("UnderRoof")),
		{ TEXT("Under Roof"), TEXT("In Interior"), TEXT("UnderRoof"), TEXT("InInterior") },
		bUnderRoof))
	{
		bHasPropertyEnclosure = true;
		if (bUnderRoof) PropertyInteriorAlpha = 1.0f;
	}

	EvaluateOverheadShelter(OutSample, bHasPropertyEnclosure, PropertyInteriorAlpha, LocationOverride);
	return true;
}

bool UUDSC_WeatherSensorComponent::QueryUDWGlobalWeather(
	FUDSC_LocalWeatherSample& OutSample,
	const FVector* LocationOverride)
{
	AActor* WeatherActor = ResolveUDWActor();
	if (!WeatherActor) return false;

	const FVector WorldLocation = LocationOverride
		? *LocationOverride
		: (GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector);
	bool bGotTemperature = false;

	UFunction* TempFunc = FUDSC_ReflectionCache::GetFunction(WeatherActor, FName(TEXT("GetCurrentTemperature")), { TEXT("Get Current Temperature"), TEXT("GetCurrentTemperature") });
	if (TempFunc)
	{
		FStructOnScope Frame(TempFunc);
		uint8* ParmsMem = Frame.GetStructMemory();
		if (ParmsMem)
		{
			FNumericProperty* ReturnNumProp = nullptr;
			for (TFieldIterator<FProperty> It(TempFunc); It; ++It)
			{
				FProperty* Prop = *It;
				if (!Prop) continue;

				if (Prop->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					ReturnNumProp = CastField<FNumericProperty>(Prop);
					continue;
				}

				const FString AuthoredName = TempFunc->GetAuthoredNameForField(Prop);
				const FString RawName = Prop->GetName();
				void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(ParmsMem);

				auto SetEnumOrInt = [Prop, ValuePtr](int64 InValue)
				{
					if (FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
					{
						if (FNumericProperty* Underlying = EnumProp->GetUnderlyingProperty())
						{
							Underlying->SetIntPropertyValue(ValuePtr, InValue);
						}
					}
					else if (FNumericProperty* NumProp = CastField<FNumericProperty>(Prop))
					{
						NumProp->SetIntPropertyValue(ValuePtr, InValue);
					}
				};

				if (AuthoredName.Equals(TEXT("Sample Location"), ESearchCase::IgnoreCase) ||
					RawName.Equals(TEXT("SampleLocation"), ESearchCase::IgnoreCase) ||
					RawName.StartsWith(TEXT("SampleLocation"), ESearchCase::IgnoreCase) ||
					RawName.StartsWith(TEXT("Sample Location"), ESearchCase::IgnoreCase))
				{
					SetEnumOrInt(2); // Custom Location
				}
				else if (AuthoredName.Equals(TEXT("Scale"), ESearchCase::IgnoreCase) ||
					RawName.Equals(TEXT("Scale"), ESearchCase::IgnoreCase) ||
					RawName.StartsWith(TEXT("Scale_"), ESearchCase::IgnoreCase))
				{
					SetEnumOrInt(1); // Celsius
				}
				else if (AuthoredName.Equals(TEXT("Custom Location"), ESearchCase::IgnoreCase) ||
					RawName.Equals(TEXT("CustomLocation"), ESearchCase::IgnoreCase) ||
					RawName.StartsWith(TEXT("CustomLocation"), ESearchCase::IgnoreCase) ||
					RawName.StartsWith(TEXT("Custom Location"), ESearchCase::IgnoreCase))
				{
					if (FStructProperty* StructProp = CastField<FStructProperty>(Prop))
					{
						const UScriptStruct* InnerStruct = StructProp->Struct;
						if (InnerStruct == TBaseStructure<FVector>::Get() ||
							(InnerStruct && (InnerStruct->GetFName() == NAME_Vector || InnerStruct->GetFName() == NAME_Vector3d)))
						{
							*static_cast<FVector*>(ValuePtr) = WorldLocation;
						}
						else if (InnerStruct && InnerStruct->GetFName() == NAME_Vector3f)
						{
							*static_cast<FVector3f*>(ValuePtr) = FVector3f(WorldLocation);
						}
					}
				}
			}

			WeatherActor->ProcessEvent(TempFunc, ParmsMem);
			if (ReturnNumProp)
			{
				const void* ReturnPtr = ReturnNumProp->ContainerPtrToValuePtr<void>(ParmsMem);
				if (ReturnNumProp->IsFloatingPoint())
				{
					OutSample.TemperatureCelsius = static_cast<float>(ReturnNumProp->GetFloatingPointPropertyValue(ReturnPtr));
					bGotTemperature = true;
				}
				else if (ReturnNumProp->IsInteger())
				{
					OutSample.TemperatureCelsius = static_cast<float>(ReturnNumProp->GetSignedIntPropertyValue(ReturnPtr));
					bGotTemperature = true;
				}
			}
		}
	}

	if (!bGotTemperature)
	{
		double TempVal = 20.0;
		if (FUDSC_ReflectionCache::GetFloat(WeatherActor, FName(TEXT("CurrentTemperature")), { TEXT("Current Temperature"), TEXT("Temperature") }, TempVal))
		{
			OutSample.TemperatureCelsius = static_cast<float>(TempVal);
			bGotTemperature = true;
		}
	}

	if (!bGotTemperature) return false;

	double RainVal = 0.0;
	FUDSC_ReflectionCache::GetFloat(WeatherActor, FName(TEXT("Rain")), { TEXT("Rain"), TEXT("Rain Intensity") }, RainVal);
	OutSample.DirectRainHit = FMath::Clamp(static_cast<float>(RainVal), 0.0f, 1.0f);

	double SnowVal = 0.0;
	FUDSC_ReflectionCache::GetFloat(WeatherActor, FName(TEXT("Snow")), { TEXT("Snow"), TEXT("Snow Intensity") }, SnowVal);
	OutSample.DirectSnowHit = FMath::Clamp(static_cast<float>(SnowVal), 0.0f, 1.0f);

	double WetVal = OutSample.DirectRainHit;
	FUDSC_ReflectionCache::GetFloat(WeatherActor, FName(TEXT("MaterialWetness")), { TEXT("Material Wetness"), TEXT("Wetness") }, WetVal);
	OutSample.Wetness = FMath::Clamp(static_cast<float>(WetVal), 0.0f, 1.0f);

	double WindVal = 0.0;
	FUDSC_ReflectionCache::GetFloat(WeatherActor, FName(TEXT("WindIntensity")), { TEXT("Wind Intensity"), TEXT("Wind") }, WindVal);
	OutSample.WindExposure = FMath::Clamp(static_cast<float>(WindVal), 0.0f, 1.0f);

	EvaluateOverheadShelter(OutSample, false, 0.0f, LocationOverride);
	return true;
}

bool UUDSC_WeatherSensorComponent::SynthesizeWeatherFromTimeComponent(
	FUDSC_LocalWeatherSample& OutSample,
	const FVector* LocationOverride) const
{
	const UWorld* World = GetWorld();
	if (!World) return false;

	const UUDSC_TimeWeatherComponent* TimeComp = nullptr;
	if (const UUDSC_ControlSubsystem* ControlSub = World->GetSubsystem<UUDSC_ControlSubsystem>())
	{
		TimeComp = ControlSub->GetTimeWeatherComponent();
	}
	if (!TimeComp)
	{
		if (const AGameStateBase* GS = World->GetGameState())
		{
			TimeComp = GS->FindComponentByClass<UUDSC_TimeWeatherComponent>();
		}
	}
	if (!TimeComp) return false;

	const FUDSC_TimeWeatherState& State = TimeComp->GetState();
	const float UDSTime = UUDSC_TimeWeatherComponent::TimeOfDayToUDSScale(State.TimeOfDay);
	const float DiurnalWave = -FMath::Cos(((UDSTime - 350.0f) / 2400.0f) * 2.0f * PI);

	float SynthesizedTemp = State.CurrentTemperatureCelsius + DiurnalWave * 2.0f;
	if (const UUDSC_ClimateProfileAsset* Climate = TimeComp->GetClimateProfile())
	{
		// Match UUDSC_TimeWeatherComponent late-night (+1 day) effective date when TimeOfDay >= 2400.
		int32 EffectiveYear = FMath::Max(1, State.CurrentDate.Year);
		int32 EffectiveMonth = FMath::Clamp(State.CurrentDate.Month, 1, 12);
		int32 EffectiveDay = FMath::Max(1, State.CurrentDate.Day);
		if (State.TimeOfDay >= 2400.0f)
		{
			EffectiveDay += 1;
			const int32 DaysInMonth = FDateTime::DaysInMonth(EffectiveYear, EffectiveMonth);
			if (EffectiveDay > DaysInMonth)
			{
				EffectiveDay = 1;
				EffectiveMonth = (EffectiveMonth % 12) + 1;
			}
		}

		const int32 SlotIndex = UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(State.TimeOfDay, Climate->Granularity);
		FUDSC_ResolvedClimateSlotData SlotData;
		if (UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(
			Climate,
			EffectiveMonth,
			EffectiveDay,
			SlotIndex,
			SlotData))
		{
			const float TempMin = SlotData.TemperatureRangeCelsius.X;
			const float TempMax = SlotData.TemperatureRangeCelsius.Y;
			if (TempMax > TempMin)
			{
				const float Swing = FMath::Min(2.5f, 0.25f * (TempMax - TempMin));
				SynthesizedTemp = FMath::Clamp(State.CurrentTemperatureCelsius + DiurnalWave * Swing, TempMin, TempMax);
			}
		}
	}
	OutSample.TemperatureCelsius = SynthesizedTemp;

	OutSample.DirectRainHit = 0.0f;
	OutSample.DirectSnowHit = 0.0f;
	OutSample.Wetness = 0.0f;
	OutSample.WindExposure = 0.10f;

	switch (State.WeatherFamily)
	{
	case EUDSC_WeatherFamily::Storm:
		OutSample.DirectRainHit = 1.0f;
		OutSample.Wetness = 0.95f;
		OutSample.WindExposure = 0.85f;
		break;
	case EUDSC_WeatherFamily::Rain:
		OutSample.DirectRainHit = 0.75f;
		OutSample.Wetness = 0.80f;
		OutSample.WindExposure = 0.45f;
		break;
	case EUDSC_WeatherFamily::Snow:
		OutSample.DirectSnowHit = 0.75f;
		OutSample.Wetness = 0.35f;
		OutSample.WindExposure = 0.50f;
		break;
	case EUDSC_WeatherFamily::Dust:
		OutSample.WindExposure = 0.75f;
		break;
	case EUDSC_WeatherFamily::Fog:
		OutSample.Wetness = 0.20f;
		OutSample.WindExposure = 0.15f;
		break;
	case EUDSC_WeatherFamily::Cloudy:
		OutSample.WindExposure = 0.25f;
		break;
	default:
		if (State.bCountsAsRain)
		{
			OutSample.DirectRainHit = 0.75f;
			OutSample.Wetness = 0.80f;
			OutSample.WindExposure = 0.45f;
		}
		break;
	}

	if (EvaluateOverheadShelter(OutSample, false, 0.0f, LocationOverride))
	{
		OutSample.Wetness = 0.0f;
	}
	return true;
}

AActor* UUDSC_WeatherSensorComponent::ResolveUDWActor() const
{
	if (CachedUDWActor.IsValid()) return CachedUDWActor.Get();

	if (const UWorld* World = GetWorld())
	{
		if (UUDSC_ControlSubsystem* ControlSub = World->GetSubsystem<UUDSC_ControlSubsystem>())
		{
			AActor* WeatherActor = ControlSub->GetWeatherActor();
			if (WeatherActor)
			{
				CachedUDWActor = WeatherActor;
				return WeatherActor;
			}
		}
	}
	return nullptr;
}

bool UUDSC_WeatherSensorComponent::EnsureThermalPostProcessMID()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled()) return false;

	if (const UWorld* World = GetWorld())
	{
		if (World->GetNetMode() == NM_DedicatedServer) return false;
	}

	if (!ThermalPostProcessMID)
	{
		if (ScreenThermalMaterial.IsNull()) return false;
		UMaterialInterface* BaseMaterial = ScreenThermalMaterial.LoadSynchronous();
		if (!BaseMaterial) return false;
		ThermalPostProcessMID = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		if (!ThermalPostProcessMID) return false;
	}

	UCameraComponent* CameraComp = BoundCameraComponent.Get();
	if (!IsValid(CameraComp))
	{
		CameraComp = Pawn->FindComponentByClass<UCameraComponent>();
	}
	if (IsValid(CameraComp) && BoundCameraComponent.Get() != CameraComp)
	{
		if (UCameraComponent* OldCamera = BoundCameraComponent.Get(); IsValid(OldCamera))
		{
			OldCamera->RemoveBlendable(ThermalPostProcessMID);
		}
		BoundCameraComponent = CameraComp;
		CameraComp->AddOrUpdateBlendable(ThermalPostProcessMID, 1.0f);
	}

	return ThermalPostProcessMID != nullptr;
}

void UUDSC_WeatherSensorComponent::DetachThermalPostProcessMID()
{
	if (ThermalPostProcessMID)
	{
		if (UCameraComponent* CameraComp = BoundCameraComponent.Get(); IsValid(CameraComp))
		{
			CameraComp->RemoveBlendable(ThermalPostProcessMID);
		}
		ThermalPostProcessMID->SetScalarParameterValue(TEXT("FrostAlpha"), 0.0f);
		ThermalPostProcessMID->SetScalarParameterValue(TEXT("HeatDistortionAlpha"), 0.0f);
	}
	BoundCameraComponent.Reset();
}

void UUDSC_WeatherSensorComponent::SetLocalScreenThermalFeedback(float FrostAlpha, float HeatDistortionAlpha)
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled()) return;

	const UUDSC_UserSettings* UserSettings = UUDSC_UserSettings::Get();
	if (UserSettings && !UserSettings->bEnableTemperatureVisualEffects)
	{
		ClearLocalScreenThermalFeedback();
		return;
	}

	const float ClampedFrost = FMath::IsFinite(FrostAlpha) ? FMath::Clamp(FrostAlpha, 0.0f, 1.0f) : 0.0f;
	const float ClampedHeat = FMath::IsFinite(HeatDistortionAlpha) ? FMath::Clamp(HeatDistortionAlpha, 0.0f, 1.0f) : 0.0f;
	CurrentFrostAlpha = ClampedFrost;
	CurrentHeatDistortionAlpha = ClampedHeat;

	// UDW / UDS 没有镜头结霜与热扭曲变量（只有雨滴挂镜头），反馈只走自建后处理材质 ThermalPostProcessMID。
	if (EnsureThermalPostProcessMID() && ThermalPostProcessMID)
	{
		ThermalPostProcessMID->SetScalarParameterValue(TEXT("FrostAlpha"), ClampedFrost);
		ThermalPostProcessMID->SetScalarParameterValue(TEXT("HeatDistortionAlpha"), ClampedHeat);
		if (UCameraComponent* CameraComp = BoundCameraComponent.Get(); IsValid(CameraComp))
		{
			const float Weight = (ClampedFrost > KINDA_SMALL_NUMBER || ClampedHeat > KINDA_SMALL_NUMBER) ? 1.0f : 0.0f;
			CameraComp->AddOrUpdateBlendable(ThermalPostProcessMID, Weight);
		}
	}
}

void UUDSC_WeatherSensorComponent::ClearLocalScreenThermalFeedback()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled()) return;

	CurrentFrostAlpha = 0.0f;
	CurrentHeatDistortionAlpha = 0.0f;

	if (ThermalPostProcessMID)
	{
		ThermalPostProcessMID->SetScalarParameterValue(TEXT("FrostAlpha"), 0.0f);
		ThermalPostProcessMID->SetScalarParameterValue(TEXT("HeatDistortionAlpha"), 0.0f);
		if (UCameraComponent* CameraComp = BoundCameraComponent.Get(); IsValid(CameraComp))
		{
			CameraComp->AddOrUpdateBlendable(ThermalPostProcessMID, 0.0f);
		}
	}
}

void UUDSC_WeatherSensorComponent::SetThermalEvaluationEnabled(bool bEnabled)
{
	bEnableThermalEvaluation = bEnabled;
	if (!bEnableThermalEvaluation)
	{
		bHasEvaluatedThermalState = false;
		LastThermalEvaluationWorldSeconds = -1.0;
	}
	if (!HasBegunPlay()) return;

	if (bEnableThermalEvaluation)
	{
		StartThermalEvaluationTimer();
	}
	else
	{
		StopThermalEvaluationTimer();
	}
}

void UUDSC_WeatherSensorComponent::SetThermalProtection(float NewColdProtection, float NewHeatProtection)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	ThermalSnapshot.ColdProtection = FMath::IsFinite(NewColdProtection) ? FMath::Clamp(NewColdProtection, 0.0f, 1.0f) : 0.0f;
	ThermalSnapshot.HeatProtection = FMath::IsFinite(NewHeatProtection) ? FMath::Clamp(NewHeatProtection, 0.0f, 1.0f) : 0.0f;
	EvaluateThermalState();
}

void UUDSC_WeatherSensorComponent::SetDebugAmbientTemperatureOverride(bool bEnabled, float TemperatureCelsius)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	bDebugAmbientTemperatureOverride = bEnabled;
	DebugAmbientTemperatureCelsius = FMath::IsFinite(TemperatureCelsius) ? TemperatureCelsius : 20.0f;
	EvaluateThermalState();
}

float UUDSC_WeatherSensorComponent::CalculateEffectiveTemperatureCelsius(
	float AmbientTemperatureCelsius,
	float Wetness,
	float WindExposure,
	float WetColdPenaltyCelsius,
	float WindColdPenaltyCelsius,
	float LocalHeatDeltaCelsius)
{
	return AmbientTemperatureCelsius
		+ FMath::Max(0.0f, LocalHeatDeltaCelsius)
		- FMath::Clamp(Wetness, 0.0f, 1.0f) * FMath::Max(0.0f, WetColdPenaltyCelsius)
		- FMath::Clamp(WindExposure, 0.0f, 1.0f) * FMath::Max(0.0f, WindColdPenaltyCelsius);
}

float UUDSC_WeatherSensorComponent::CalculateThermalStressTarget(
	float EffectiveTemperatureCelsius,
	float ColdStressStartCelsius,
	float SevereColdCelsius,
	float HeatStressStartCelsius,
	float SevereHeatCelsius,
	float ColdProtection,
	float HeatProtection)
{
	const float SafeColdSpan = FMath::Max(0.1f, ColdStressStartCelsius - SevereColdCelsius);
	const float SafeHeatSpan = FMath::Max(0.1f, SevereHeatCelsius - HeatStressStartCelsius);
	const float ColdExposure = FMath::Clamp(
		(ColdStressStartCelsius - EffectiveTemperatureCelsius) / SafeColdSpan,
		0.0f,
		1.0f) * (1.0f - FMath::Clamp(ColdProtection, 0.0f, 1.0f));
	const float HeatExposure = FMath::Clamp(
		(EffectiveTemperatureCelsius - HeatStressStartCelsius) / SafeHeatSpan,
		0.0f,
		1.0f) * (1.0f - FMath::Clamp(HeatProtection, 0.0f, 1.0f));
	return FMath::Clamp(HeatExposure - ColdExposure, -1.0f, 1.0f);
}

float UUDSC_WeatherSensorComponent::AdvanceThermalStress(
	float CurrentStress,
	float TargetStress,
	float DeltaSeconds,
	float BuildSeconds,
	float RecoverySeconds)
{
	const float SafeDeltaSeconds = FMath::Max(0.0f, DeltaSeconds);
	const bool bRecovering = FMath::IsNearlyZero(TargetStress)
		|| (CurrentStress * TargetStress < 0.0f)
		|| (FMath::Abs(TargetStress) < FMath::Abs(CurrentStress));
	const float Duration = FMath::Max(1.0f, bRecovering ? RecoverySeconds : BuildSeconds);
	return FMath::Clamp(
		FMath::FInterpConstantTo(CurrentStress, TargetStress, SafeDeltaSeconds, 1.0f / Duration),
		-1.0f,
		1.0f);
}

float UUDSC_WeatherSensorComponent::CalculateThermalSeverity(
	float EffectiveTemperatureCelsius,
	float ColdStressStartCelsius,
	float SevereColdCelsius,
	float HeatStressStartCelsius,
	float SevereHeatCelsius)
{
	if (EffectiveTemperatureCelsius < ColdStressStartCelsius)
	{
		const float Span = FMath::Max(0.1f, ColdStressStartCelsius - SevereColdCelsius);
		return FMath::Clamp((ColdStressStartCelsius - EffectiveTemperatureCelsius) / Span, 0.0f, 1.0f);
	}
	if (EffectiveTemperatureCelsius > HeatStressStartCelsius)
	{
		const float Span = FMath::Max(0.1f, SevereHeatCelsius - HeatStressStartCelsius);
		return FMath::Clamp((EffectiveTemperatureCelsius - HeatStressStartCelsius) / Span, 0.0f, 1.0f);
	}
	return 0.0f;
}

void UUDSC_WeatherSensorComponent::EvaluateThermalState()
{
	AActor* Owner = GetOwner();
	const FUDSC_FeatureConfig& Config = UUDSC_DeveloperSettings::GetActiveConfigForWorld(this);
	if (!Owner || !Owner->HasAuthority() || !Config.bEnablePlayerThermalSystem) return;

	UWorld* World = GetWorld();
	const double NowSeconds = World ? World->GetTimeSeconds() : 0.0;
	float ElapsedSeconds = 0.0f;
	if (bHasEvaluatedThermalState)
	{
		const double RawDelta = NowSeconds - LastThermalEvaluationWorldSeconds;
		const float MaxStepSeconds = FMath::Max(1.0f, Config.PlayerThermalEvaluationPeriodSeconds * 4.0f);
		ElapsedSeconds = RawDelta > 0.0
			? FMath::Clamp(static_cast<float>(RawDelta), 0.0f, MaxStepSeconds)
			: 0.0f;
	}
	LastThermalEvaluationWorldSeconds = NowSeconds;
	bHasEvaluatedThermalState = true;

	const FUDSC_ThermalSnapshot PreviousSnapshot = ThermalSnapshot;
	float AmbientTemperature = Config.InteriorTemperatureCelsius;
	float Wetness = 0.0f;
	float WindExposure = 0.0f;
	bool bSampledTemperature = false;

	if (bDebugAmbientTemperatureOverride)
	{
		AmbientTemperature = DebugAmbientTemperatureCelsius;
		bSampledTemperature = true;
	}
	else
	{
		FUDSC_LocalWeatherSample Sample;
		if (SampleLocalWeather(Sample))
		{
			AmbientTemperature = Sample.TemperatureCelsius;
			Wetness = Sample.Wetness;
			WindExposure = Sample.WindExposure;
			bSampledTemperature = true;
		}
	}

	if (!bSampledTemperature)
	{
		AmbientTemperature = Config.InteriorTemperatureCelsius;
	}

	ThermalSnapshot.AmbientTemperatureCelsius = AmbientTemperature;
	ThermalSnapshot.Wetness = FMath::Clamp(Wetness, 0.0f, 1.0f);
	ThermalSnapshot.WindExposure = FMath::Clamp(WindExposure, 0.0f, 1.0f);

	float LocalHeatDeltaCelsius = 0.0f;
	if (World)
	{
		if (UUDSC_HeatSourceSubsystem* HeatSourceSubsystem = World->GetSubsystem<UUDSC_HeatSourceSubsystem>())
		{
			LocalHeatDeltaCelsius = HeatSourceSubsystem->GetTemperatureDeltaAtLocation(Owner->GetActorLocation());
		}
	}
	ThermalSnapshot.LocalHeatDeltaCelsius = FMath::Clamp(
		LocalHeatDeltaCelsius,
		0.0f,
		FMath::Max(0.0f, Config.MaxLocalHeatTemperatureDeltaCelsius));

	const float RawWetness = ThermalSnapshot.Wetness;
	float EffectiveTemperatureCelsius = CalculateEffectiveTemperatureCelsius(
		AmbientTemperature,
		ThermalSnapshot.Wetness,
		ThermalSnapshot.WindExposure,
		Config.WetColdPenaltyCelsius,
		Config.WindColdPenaltyCelsius,
		ThermalSnapshot.LocalHeatDeltaCelsius);

	if (OnSynchronizeWetness || OnSynchronizeEffectiveTemperature)
	{
		if (OnSynchronizeWetness)
		{
			float SyncedWetness = RawWetness;
			OnSynchronizeWetness(SyncedWetness);
			ThermalSnapshot.Wetness = FMath::Clamp(FMath::IsFinite(SyncedWetness) ? SyncedWetness : RawWetness, 0.0f, 1.0f);
			EffectiveTemperatureCelsius = CalculateEffectiveTemperatureCelsius(
				AmbientTemperature,
				ThermalSnapshot.Wetness,
				ThermalSnapshot.WindExposure,
				Config.WetColdPenaltyCelsius,
				Config.WindColdPenaltyCelsius,
				ThermalSnapshot.LocalHeatDeltaCelsius);
		}
		if (OnSynchronizeEffectiveTemperature)
		{
			OnSynchronizeEffectiveTemperature(EffectiveTemperatureCelsius);
		}
	}
	else if (OnSynchronizeThermalInputs)
	{
		// Legacy combined hook: pass raw wetness on pass 2 (if wetness changed) so GAS modifiers never double-stack.
		float SyncedWetness = RawWetness;
		OnSynchronizeThermalInputs(SyncedWetness, EffectiveTemperatureCelsius);
		ThermalSnapshot.Wetness = FMath::Clamp(FMath::IsFinite(SyncedWetness) ? SyncedWetness : RawWetness, 0.0f, 1.0f);
		if (!FMath::IsNearlyEqual(ThermalSnapshot.Wetness, RawWetness, KINDA_SMALL_NUMBER))
		{
			EffectiveTemperatureCelsius = CalculateEffectiveTemperatureCelsius(
				AmbientTemperature,
				ThermalSnapshot.Wetness,
				ThermalSnapshot.WindExposure,
				Config.WetColdPenaltyCelsius,
				Config.WindColdPenaltyCelsius,
				ThermalSnapshot.LocalHeatDeltaCelsius);
			float UnstackedRawWetness = RawWetness;
			OnSynchronizeThermalInputs(UnstackedRawWetness, EffectiveTemperatureCelsius);
		}
	}

	ThermalSnapshot.EffectiveTemperatureCelsius = FMath::IsFinite(EffectiveTemperatureCelsius)
		? EffectiveTemperatureCelsius
		: AmbientTemperature;

	const float TargetStress = CalculateThermalStressTarget(
		ThermalSnapshot.EffectiveTemperatureCelsius,
		Config.ColdStressStartCelsius,
		Config.SevereColdCelsius,
		Config.HeatStressStartCelsius,
		Config.SevereHeatCelsius,
		ThermalSnapshot.ColdProtection,
		ThermalSnapshot.HeatProtection);
	ThermalSnapshot.ThermalStress = AdvanceThermalStress(
		ThermalSnapshot.ThermalStress,
		TargetStress,
		ElapsedSeconds,
		Config.ThermalStressBuildSeconds,
		Config.ThermalStressRecoverySeconds);

	UpdateThermalStateFromStress(PreviousSnapshot);
	ApplyThermalSnapshotCameraFeedback();
	OnThermalSnapshotUpdated.Broadcast(ThermalSnapshot);

	if (!bHasNetSyncedSnapshot || HasSignificantThermalSnapshotDelta(LastNetSyncedSnapshot, ThermalSnapshot))
	{
		LastNetSyncedSnapshot = ThermalSnapshot;
		bHasNetSyncedSnapshot = true;
		Owner->ForceNetUpdate();
	}
}

void UUDSC_WeatherSensorComponent::StartThermalEvaluationTimer()
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	const FUDSC_FeatureConfig& Config = UUDSC_DeveloperSettings::GetActiveConfigForWorld(this);
	if (!Owner || !Owner->HasAuthority() || !World || !Config.bEnablePlayerThermalSystem) return;
	if (World->GetTimerManager().IsTimerActive(ThermalEvaluationTimerHandle)) return;

	const float Period = FMath::Max(0.1f, Config.PlayerThermalEvaluationPeriodSeconds);
	World->GetTimerManager().SetTimer(
		ThermalEvaluationTimerHandle,
		this,
		&UUDSC_WeatherSensorComponent::EvaluateThermalState,
		Period,
		true,
		0.1f);
}

void UUDSC_WeatherSensorComponent::StopThermalEvaluationTimer()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ThermalEvaluationTimerHandle);
	}
}

void UUDSC_WeatherSensorComponent::UpdateThermalStateFromStress(const FUDSC_ThermalSnapshot& PreviousSnapshot)
{
	const FUDSC_FeatureConfig& Config = UUDSC_DeveloperSettings::GetActiveConfigForWorld(this);
	const float Stress = ThermalSnapshot.ThermalStress;
	const float WarningThreshold = FMath::Clamp(Config.ThermalWarningThreshold, 0.0f, 1.0f);
	const float DebuffThreshold = FMath::Clamp(Config.ThermalDebuffThreshold, WarningThreshold, 1.0f);
	const float RecoveryThreshold = FMath::Clamp(Config.ThermalDebuffRecoveryThreshold, 0.0f, DebuffThreshold);

	if (PreviousSnapshot.State == EUDSC_ThermalState::Hypothermia && Stress <= -RecoveryThreshold)
	{
		ThermalSnapshot.State = EUDSC_ThermalState::Hypothermia;
	}
	else if (PreviousSnapshot.State == EUDSC_ThermalState::Heatstroke && Stress >= RecoveryThreshold)
	{
		ThermalSnapshot.State = EUDSC_ThermalState::Heatstroke;
	}
	else if (Stress <= -DebuffThreshold)
	{
		ThermalSnapshot.State = EUDSC_ThermalState::Hypothermia;
	}
	else if (Stress >= DebuffThreshold)
	{
		ThermalSnapshot.State = EUDSC_ThermalState::Heatstroke;
	}
	else if (Stress <= -WarningThreshold)
	{
		ThermalSnapshot.State = EUDSC_ThermalState::Cold;
	}
	else if (Stress >= WarningThreshold)
	{
		ThermalSnapshot.State = EUDSC_ThermalState::Hot;
	}
	else
	{
		ThermalSnapshot.State = EUDSC_ThermalState::Comfortable;
	}

	if (ThermalSnapshot.State != PreviousSnapshot.State)
	{
		OnThermalStateChanged.Broadcast(PreviousSnapshot.State, ThermalSnapshot.State);
	}
}

void UUDSC_WeatherSensorComponent::ApplyThermalSnapshotCameraFeedback()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const UUDSC_UserSettings* UserSettings = UUDSC_UserSettings::Get();
	if (!Pawn || !Pawn->IsLocallyControlled() || !UserSettings) return;

	if (!UserSettings->bEnableTemperatureVisualEffects)
	{
		ClearLocalScreenThermalFeedback();
		return;
	}

	const FUDSC_FeatureConfig& Config = UUDSC_DeveloperSettings::GetActiveConfigForWorld(this);
	const float WarningThreshold = FMath::Clamp(Config.ThermalWarningThreshold, 0.0f, 0.99f);
	const float ColdAlpha = FMath::GetMappedRangeValueClamped(
		FVector2D(WarningThreshold, 1.0f),
		FVector2D(0.0f, UserSettings->MaxThermalScreenFrostContribution),
		-ThermalSnapshot.ThermalStress);
	const float HeatAlpha = FMath::GetMappedRangeValueClamped(
		FVector2D(WarningThreshold, 1.0f),
		FVector2D(0.0f, UserSettings->MaxThermalHeatDistortionContribution),
		ThermalSnapshot.ThermalStress);

	SetLocalScreenThermalFeedback(ColdAlpha, HeatAlpha);
}

void UUDSC_WeatherSensorComponent::OnRep_ThermalSnapshot(FUDSC_ThermalSnapshot PreviousSnapshot)
{
	ApplyThermalSnapshotCameraFeedback();
	OnThermalSnapshotUpdated.Broadcast(ThermalSnapshot);
	if (ThermalSnapshot.State != PreviousSnapshot.State)
	{
		OnThermalStateChanged.Broadcast(PreviousSnapshot.State, ThermalSnapshot.State);
	}
}
