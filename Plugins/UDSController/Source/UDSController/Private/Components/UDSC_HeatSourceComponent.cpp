// Copyright @Cooker Dev

#include "Components/UDSC_HeatSourceComponent.h"
#include "Components/ActorComponent.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"
#include "Subsystems/UDSC_HeatSourceSubsystem.h"
#include "TimerManager.h"

UUDSC_HeatSourceComponent::UUDSC_HeatSourceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bAutoActivate = false;
	SetIsReplicatedByDefault(true);
}

void UUDSC_HeatSourceComponent::PostInitProperties()
{
	Super::PostInitProperties();
	NetState.bRequestedEnabled = bHeatSourceRequestedEnabled;
	NetState.bExtinguishedByRain = false;
	NetState.OutputPercent = bHeatSourceRequestedEnabled ? 100 : 0;
}

void UUDSC_HeatSourceComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	UUDSC_HeatSourceSubsystem* Subsystem = GetWorld() ? GetWorld()->GetSubsystem<UUDSC_HeatSourceSubsystem>() : nullptr;
	if (Owner && Owner->HasAuthority())
	{
		if (Subsystem) Subsystem->RegisterSource(this);
		RefreshActiveState();
		if (NetState.bRequestedEnabled && bAffectedByRain && !NetState.bExtinguishedByRain) StartRainEvaluation();
	}
	else if (Owner)
	{
		if (Subsystem && IsHeatSourceEnabled()) Subsystem->RegisterSource(this);
		RefreshActiveState();
	}
}

void UUDSC_HeatSourceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopRainEvaluation();

	if (UWorld* World = GetWorld())
	{
		if (UUDSC_HeatSourceSubsystem* Subsystem = World->GetSubsystem<UUDSC_HeatSourceSubsystem>())
		{
			Subsystem->UnregisterSource(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void UUDSC_HeatSourceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UUDSC_HeatSourceComponent, NetState);
}

void UUDSC_HeatSourceComponent::SetHeatSourceEnabled(bool bEnabled)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority()) return;

	const FUDSC_HeatSourceNetState PreviousState = NetState;
	const bool bWasProducing = IsProducingHeat();

	bHeatSourceRequestedEnabled = bEnabled;
	NetState.bRequestedEnabled = bEnabled;
	RainExtinguishProgress = 0.0f;
	if (bEnabled)
	{
		NetState.bExtinguishedByRain = false;
		NetState.OutputPercent = 100;
		if (bAffectedByRain) StartRainEvaluation();
	}
	else
	{
		StopRainEvaluation();
		NetState.OutputPercent = 0;
	}

	RefreshActiveState();
	if (NetState != PreviousState || bWasProducing != IsProducingHeat())
	{
		BroadcastStateChanged();
		Owner->ForceNetUpdate();
	}
}

float UUDSC_HeatSourceComponent::GetTemperatureDeltaAtLocation(const FVector& SampleLocation) const
{
	if (!IsProducingHeat()) return 0.0f;

	return CalculateTemperatureDeltaCelsius(
		PeakTemperatureDeltaCelsius * GetHeatOutputMultiplier(),
		EffectiveRadiusCm,
		DistanceFalloffExponent,
		FVector::Dist(GetComponentLocation(), SampleLocation));
}

float UUDSC_HeatSourceComponent::CalculateTemperatureDeltaCelsius(
	float InPeakTemperatureDeltaCelsius,
	float RadiusCm,
	float FalloffExponent,
	float DistanceCm)
{
	const float SafePeak = FMath::Max(0.0f, InPeakTemperatureDeltaCelsius);
	const float SafeRadius = FMath::Max(1.0f, RadiusCm);
	const float SafeDistance = FMath::Max(0.0f, DistanceCm);
	if (SafePeak <= 0.0f || SafeDistance >= SafeRadius) return 0.0f;

	const float NormalizedProximity = 1.0f - SafeDistance / SafeRadius;
	return SafePeak * FMath::Pow(
		FMath::Clamp(NormalizedProximity, 0.0f, 1.0f),
		FMath::Max(0.1f, FalloffExponent));
}

float UUDSC_HeatSourceComponent::CalculateRainHeatOutputMultiplier(
	float NormalizedRainExposure,
	float MaxHeatSuppression)
{
	const float Exposure = FMath::Clamp(NormalizedRainExposure, 0.0f, 1.0f);
	const float Suppression = FMath::Clamp(MaxHeatSuppression, 0.0f, 1.0f);
	return FMath::Clamp(1.0f - Exposure * Suppression, 0.0f, 1.0f);
}

float UUDSC_HeatSourceComponent::AdvanceRainExtinguishProgress(
	float CurrentProgress,
	float NormalizedRainExposure,
	float DeltaSeconds,
	float ExtinguishExposureThreshold,
	float SecondsToExtinguishAtFullRain,
	float RecoverySeconds)
{
	const float Progress = FMath::Clamp(CurrentProgress, 0.0f, 1.0f);
	const float Exposure = FMath::Clamp(NormalizedRainExposure, 0.0f, 1.0f);
	const float Threshold = FMath::Clamp(ExtinguishExposureThreshold, 0.0f, 1.0f);
	const float SafeDeltaSeconds = FMath::Max(0.0f, DeltaSeconds);
	if (Exposure >= Threshold && Exposure > 0.0f)
	{
		return FMath::Clamp(
			Progress + SafeDeltaSeconds * Exposure / FMath::Max(0.1f, SecondsToExtinguishAtFullRain),
			0.0f,
			1.0f);
	}

	return FMath::Clamp(
		Progress - SafeDeltaSeconds / FMath::Max(0.1f, RecoverySeconds),
		0.0f,
		1.0f);
}

void UUDSC_HeatSourceComponent::ApplyRainExposure(float NormalizedRainExposure, float DeltaSeconds)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !NetState.bRequestedEnabled || NetState.bExtinguishedByRain || !bAffectedByRain) return;

	const FUDSC_HeatSourceNetState PreviousState = NetState;
	const float Exposure = FMath::Clamp(NormalizedRainExposure, 0.0f, 1.0f);
	const float NewMultiplier = CalculateRainHeatOutputMultiplier(Exposure, MaxRainHeatSuppression);
	NetState.OutputPercent = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(NewMultiplier * 100.0f), 0, 100));

	if (bCanBeExtinguishedByRain)
	{
		RainExtinguishProgress = AdvanceRainExtinguishProgress(
			RainExtinguishProgress,
			Exposure,
			DeltaSeconds,
			RainExtinguishExposureThreshold,
			SecondsToExtinguishAtFullRain,
			RainExtinguishRecoverySeconds);
		if (RainExtinguishProgress >= 1.0f)
		{
			NetState.bExtinguishedByRain = true;
			NetState.OutputPercent = 0;
			StopRainEvaluation();
		}
	}
	else
	{
		RainExtinguishProgress = 0.0f;
	}

	RefreshActiveState();
	if (NetState != PreviousState)
	{
		BroadcastStateChanged();
		Owner->ForceNetUpdate();
	}
}

void UUDSC_HeatSourceComponent::EvaluateRainExposure()
{
	UUDSC_WeatherSensorComponent* Sensor = ResolveWeatherSensor();
	if (!Sensor) return;

	FUDSC_LocalWeatherSample Sample;
	if (Sensor->SampleLocalWeatherAtLocation(GetComponentLocation(), Sample))
	{
		ApplyRainExposure(Sample.DirectRainHit, FMath::Max(0.25f, RainEvaluationPeriodSeconds));
	}
}

UUDSC_WeatherSensorComponent* UUDSC_HeatSourceComponent::ResolveWeatherSensor()
{
	if (WeatherSensor.IsValid()) return WeatherSensor.Get();
	AActor* Owner = GetOwner();
	if (!Owner) return nullptr;

	UUDSC_WeatherSensorComponent* Found = Owner->FindComponentByClass<UUDSC_WeatherSensorComponent>();
	if (!Found && Owner->HasAuthority())
	{
		const FName UniqueName = MakeUniqueObjectName(Owner, UUDSC_WeatherSensorComponent::StaticClass(), TEXT("UDSC_HeatSourceWeatherSensor"));
		Found = NewObject<UUDSC_WeatherSensorComponent>(Owner, UniqueName);
		if (Found)
		{
			Found->SetIsReplicated(false);
			Owner->AddInstanceComponent(Found);
			Found->RegisterComponent();
		}
	}
	WeatherSensor = Found;
	return Found;
}

void UUDSC_HeatSourceComponent::RefreshActiveState()
{
	SetActive(IsProducingHeat(), true);
}

void UUDSC_HeatSourceComponent::SetHeatOutputMultiplier(float NewMultiplier)
{
	const uint8 NewPercent = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(NewMultiplier * 100.0f), 0, 100));
	if (NetState.OutputPercent == NewPercent) return;

	NetState.OutputPercent = NewPercent;
	RefreshActiveState();
	BroadcastStateChanged();
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
}

void UUDSC_HeatSourceComponent::BroadcastStateChanged()
{
	OnHeatSourceStateChanged.Broadcast(IsProducingHeat(), NetState.bExtinguishedByRain, GetHeatOutputMultiplier());
}

void UUDSC_HeatSourceComponent::StartRainEvaluation()
{
	UWorld* World = GetWorld();
	if (!World || World->GetTimerManager().IsTimerActive(RainEvaluationTimerHandle)) return;

	const float Period = FMath::Max(0.25f, RainEvaluationPeriodSeconds);
	World->GetTimerManager().SetTimer(
		RainEvaluationTimerHandle,
		this,
		&UUDSC_HeatSourceComponent::EvaluateRainExposure,
		Period,
		true,
		Period);
}

void UUDSC_HeatSourceComponent::StopRainEvaluation()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RainEvaluationTimerHandle);
	}
}

void UUDSC_HeatSourceComponent::OnRep_HeatSourceState()
{
	bHeatSourceRequestedEnabled = NetState.bRequestedEnabled;

	AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority())
	{
		if (UWorld* World = GetWorld())
		{
			if (UUDSC_HeatSourceSubsystem* Subsystem = World->GetSubsystem<UUDSC_HeatSourceSubsystem>())
			{
				if (IsHeatSourceEnabled()) Subsystem->RegisterSource(this);
				else Subsystem->UnregisterSource(this);
			}
		}
	}

	RefreshActiveState();
	BroadcastStateChanged();
}
