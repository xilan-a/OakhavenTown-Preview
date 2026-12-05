// Copyright @Xilan

#include "Subsystems/HBT_TemplateParcelRegistry.h"

#include "Engine/World.h"
#include "HomelandBuilderLog.h"
#include "Actors/HBT_TemplateParcelActor.h"

void UHBT_TemplateParcelRegistry::RegisterParcel(AHBT_TemplateParcelActor* InParcelActor)
{
	if (!InParcelActor)
	{
		return;
	}

	const FParcelDefinition Definition = InParcelActor->GetParcelDefinition();
	const FParcelId& ParcelId = Definition.ParcelId;
	if (!ParcelId.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Verbose,
			TEXT("HBT_TemplateParcelRegistry: skipping registration of '%s' with invalid ParcelId."),
			*InParcelActor->GetName());
		return;
	}

	if (TWeakObjectPtr<AHBT_TemplateParcelActor>* Existing = RegisteredParcels.Find(ParcelId.Value))
	{
		AHBT_TemplateParcelActor* ExistingActor = Existing->Get();
		if (ExistingActor && ExistingActor != InParcelActor)
		{
			UE_LOG(LogHomelandBuilder, Warning,
				TEXT("HBT_TemplateParcelRegistry: replacing parcel '%s' for ParcelId %s with '%s'."),
				*ExistingActor->GetName(),
				*ParcelId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
				*InParcelActor->GetName());
		}
	}

	RegisteredParcels.Add(ParcelId.Value, InParcelActor);
}

void UHBT_TemplateParcelRegistry::UnregisterParcel(AHBT_TemplateParcelActor* InParcelActor)
{
	if (!InParcelActor)
	{
		return;
	}

	const FParcelDefinition Definition = InParcelActor->GetParcelDefinition();
	const FParcelId& ParcelId = Definition.ParcelId;
	if (!ParcelId.IsValid())
	{
		for (auto It = RegisteredParcels.CreateIterator(); It; ++It)
		{
			if (It.Value().Get() == InParcelActor)
			{
				It.RemoveCurrent();
			}
		}
		return;
	}

	TWeakObjectPtr<AHBT_TemplateParcelActor>* Existing = RegisteredParcels.Find(ParcelId.Value);
	if (Existing && Existing->Get() == InParcelActor)
	{
		RegisteredParcels.Remove(ParcelId.Value);
	}
}

AHBT_TemplateParcelActor* UHBT_TemplateParcelRegistry::FindParcel(const FParcelId& InParcelId) const
{
	if (!InParcelId.IsValid())
	{
		return nullptr;
	}

	if (const TWeakObjectPtr<AHBT_TemplateParcelActor>* Found = RegisteredParcels.Find(InParcelId.Value))
	{
		return Found->Get();
	}

	return nullptr;
}

TArray<AHBT_TemplateParcelActor*> UHBT_TemplateParcelRegistry::GetAllParcels() const
{
	TArray<AHBT_TemplateParcelActor*> Result;
	Result.Reserve(RegisteredParcels.Num());
	for (const TPair<FGuid, TWeakObjectPtr<AHBT_TemplateParcelActor>>& Pair : RegisteredParcels)
	{
		if (AHBT_TemplateParcelActor* Parcel = Pair.Value.Get())
		{
			Result.Add(Parcel);
		}
	}
	return Result;
}

UHBT_TemplateParcelRegistry* UHBT_TemplateParcelRegistry::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}

	const UWorld* World = WorldContext->GetWorld();
	return World ? World->GetSubsystem<UHBT_TemplateParcelRegistry>() : nullptr;
}

void UHBT_TemplateParcelRegistry::Deinitialize()
{
	RegisteredParcels.Reset();
	Super::Deinitialize();
}
