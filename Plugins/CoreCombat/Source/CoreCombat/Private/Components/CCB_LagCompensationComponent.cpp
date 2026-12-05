#include "Components/CCB_LagCompensationComponent.h"
#include "Subsystems/CCB_LagCompensationSubsystem.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"

UCCB_LagCompensationComponent::UCCB_LagCompensationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(false);
}

void UCCB_LagCompensationComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority()) return;

	if (UWorld* World = GetWorld())
	{
		if (UCCB_LagCompensationSubsystem* Subsystem = World->GetSubsystem<UCCB_LagCompensationSubsystem>())
		{
			Subsystem->RegisterTarget(Owner, HitZoneProfile, RewindPrecision);
		}
	}
}

void UCCB_LagCompensationComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AActor* Owner = GetOwner())
	{
		if (Owner->HasAuthority())
		{
			if (UWorld* World = GetWorld())
			{
				if (UCCB_LagCompensationSubsystem* Subsystem = World->GetSubsystem<UCCB_LagCompensationSubsystem>())
				{
					Subsystem->UnregisterTarget(Owner);
				}
			}
		}
	}

	Super::EndPlay(EndPlayReason);
}

bool UCCB_LagCompensationComponent::ValidateRequestTime(double RequestedServerTimeSeconds,
	double CurrentServerTimeSeconds, double OldestSnapshotTimeSeconds,
	float MaximumRequestAgeSecondsValue, float FutureToleranceSecondsValue)
{
	if (!FMath::IsFinite(RequestedServerTimeSeconds)
		|| !FMath::IsFinite(CurrentServerTimeSeconds)
		|| !FMath::IsFinite(OldestSnapshotTimeSeconds))
	{
		return false;
	}

	const double MaximumFutureTime = CurrentServerTimeSeconds
		+ FMath::Max(FutureToleranceSecondsValue, 0.0f);
	const double MinimumAgeTime = CurrentServerTimeSeconds
		- FMath::Max(MaximumRequestAgeSecondsValue, 0.0f);
	return RequestedServerTimeSeconds <= MaximumFutureTime
		&& RequestedServerTimeSeconds >= MinimumAgeTime
		&& RequestedServerTimeSeconds >= OldestSnapshotTimeSeconds;
}
