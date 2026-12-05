// Copyright Epic Games, Inc. All Rights Reserved.

#include "Subsystems/HB_ParcelRegistry.h"

#include "Engine/World.h"
#include "HomelandBuilderLog.h"
#include "Actors/HB_ParcelRuntimeActor.h"

void UHB_ParcelRegistry::RegisterParcel(AParcelRuntimeActor* InParcelActor)
{
	if (!InParcelActor)
	{
		return;
	}

	const FParcelDefinition Definition = InParcelActor->GetParcelDefinition();
	const FParcelId& ParcelId = Definition.ParcelId;
	if (!ParcelId.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("ParcelRegistry: skipping registration of '%s' (invalid ParcelId)."), *InParcelActor->GetName());
		return;
	}

	if (TWeakObjectPtr<AParcelRuntimeActor>* Existing = RegisteredParcels.Find(ParcelId.Value))
	{
		AParcelRuntimeActor* ExistingActor = Existing->Get();
		if (ExistingActor && ExistingActor != InParcelActor)
		{
			UE_LOG(LogHomelandBuilder, Warning,
				TEXT("ParcelRegistry: replacing existing parcel '%s' for ParcelId %s with '%s'."),
				*ExistingActor->GetName(), *ParcelId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces), *InParcelActor->GetName());
		}
	}

	RegisteredParcels.Add(ParcelId.Value, InParcelActor);
	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("ParcelRegistry: registered '%s' for ParcelId %s (Total=%d)."),
		*InParcelActor->GetName(), *ParcelId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces), RegisteredParcels.Num());
}

void UHB_ParcelRegistry::UnregisterParcel(AParcelRuntimeActor* InParcelActor)
{
	if (!InParcelActor)
	{
		return;
	}

	for (auto It = RegisteredParcels.CreateIterator(); It; ++It)
	{
		if (It.Value().Get() == InParcelActor)
		{
			FGuid LogGuid = It.Key();
			It.RemoveCurrent();
			UE_LOG(LogHomelandBuilder, Verbose,
				TEXT("ParcelRegistry: unregistered '%s' for ParcelId %s (Total=%d)."),
				*InParcelActor->GetName(), *LogGuid.ToString(EGuidFormats::DigitsWithHyphensInBraces), RegisteredParcels.Num());
		}
	}
}

AParcelRuntimeActor* UHB_ParcelRegistry::FindParcel(const FParcelId& InParcelId) const
{
	if (!InParcelId.IsValid())
	{
		return nullptr;
	}

	if (const TWeakObjectPtr<AParcelRuntimeActor>* Found = RegisteredParcels.Find(InParcelId.Value))
	{
		return Found->Get();
	}

	return nullptr;
}

int32 UHB_ParcelRegistry::GetRegisteredParcelCount() const
{
	return RegisteredParcels.Num();
}

TArray<AParcelRuntimeActor*> UHB_ParcelRegistry::GetAllParcels() const
{
	TArray<AParcelRuntimeActor*> Result;
	Result.Reserve(RegisteredParcels.Num());
	for (const TPair<FGuid, TWeakObjectPtr<AParcelRuntimeActor>>& Pair : RegisteredParcels)
	{
		if (AParcelRuntimeActor* Parcel = Pair.Value.Get())
		{
			Result.Add(Parcel);
		}
	}
	return Result;
}

UHB_ParcelRegistry* UHB_ParcelRegistry::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}

	const UWorld* World = WorldContext->GetWorld();
	if (!World)
	{
		return nullptr;
	}

	return World->GetSubsystem<UHB_ParcelRegistry>();
}

void UHB_ParcelRegistry::Deinitialize()
{
	RegisteredParcels.Reset();
	Super::Deinitialize();
}
