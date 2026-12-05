// Copyright Epic Games, Inc. All Rights Reserved.

#include "Data/CCB_BallisticMaterialTable.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UCCB_BallisticMaterialTable::UCCB_BallisticMaterialTable()
{
	DefaultEntry.SurfaceName = FName(TEXT("Default"));
	DefaultEntry.PenetrationResistance = 2.0f;
	DefaultEntry.DamageLossPerCm = 0.03f;
	DefaultEntry.bCanPenetrate = true;
	DefaultEntry.MaxRicochetAngle = 10.0f;
	DefaultEntry.RicochetEnergyRetention = 0.5f;
	DefaultEntry.DefaultThicknessCm = 15.0f;
}

const FCCB_BallisticMaterialEntry& UCCB_BallisticMaterialTable::GetEntryForSurface(EPhysicalSurface SurfaceType) const
{
	const FCCB_BallisticMaterialEntry* Found = SurfaceEntries.Find(SurfaceType);
	if (Found) return *Found;
	return DefaultEntry;
}

UCCB_BallisticMaterialTable* UCCB_BallisticMaterialTable::CreateDefaultTable(UObject* Outer)
{
	UCCB_BallisticMaterialTable* Table = NewObject<UCCB_BallisticMaterialTable>(Outer ? Outer : GetTransientPackage());
	if (!Table) return nullptr;

	// SurfaceType_Default
	Table->DefaultEntry.SurfaceName = FName(TEXT("Default_Standard"));
	Table->DefaultEntry.PenetrationResistance = 2.0f;
	Table->DefaultEntry.DamageLossPerCm = 0.03f;
	Table->DefaultEntry.bCanPenetrate = true;
	Table->DefaultEntry.MaxRicochetAngle = 12.0f;
	Table->DefaultEntry.RicochetEnergyRetention = 0.5f;
	Table->DefaultEntry.DefaultThicknessCm = 15.0f;

	// SurfaceType1 (e.g. Wood)
	FCCB_BallisticMaterialEntry Wood;
	Wood.SurfaceName = FName(TEXT("Wood"));
	Wood.PenetrationResistance = 1.0f; // Easy to penetrate
	Wood.DamageLossPerCm = 0.015f;
	Wood.bCanPenetrate = true;
	Wood.MaxRicochetAngle = 5.0f;
	Wood.RicochetEnergyRetention = 0.3f;
	Wood.DefaultThicknessCm = 8.0f;
	Table->SurfaceEntries.Add(SurfaceType1, Wood);

	// SurfaceType2 (e.g. Metal)
	FCCB_BallisticMaterialEntry Metal;
	Metal.SurfaceName = FName(TEXT("Metal"));
	Metal.PenetrationResistance = 6.0f; // High resistance
	Metal.DamageLossPerCm = 0.08f;
	Metal.bCanPenetrate = true;
	Metal.MaxRicochetAngle = 25.0f; // High ricochet likelihood
	Metal.RicochetEnergyRetention = 0.75f;
	Metal.DefaultThicknessCm = 5.0f;
	Table->SurfaceEntries.Add(SurfaceType2, Metal);

	// SurfaceType3 (e.g. Concrete)
	FCCB_BallisticMaterialEntry Concrete;
	Concrete.SurfaceName = FName(TEXT("Concrete"));
	Concrete.PenetrationResistance = 3.0f;
	Concrete.DamageLossPerCm = 0.05f;
	Concrete.bCanPenetrate = true;
	Concrete.MaxRicochetAngle = 10.0f;
	Concrete.RicochetEnergyRetention = 0.4f;
	Concrete.DefaultThicknessCm = 20.0f;
	Table->SurfaceEntries.Add(SurfaceType3, Concrete);

	return Table;
}

#if WITH_EDITOR
EDataValidationResult UCCB_BallisticMaterialTable::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	auto ValidateEntry = [&](const FString& Label, const FCCB_BallisticMaterialEntry& Entry)
	{
		if (Entry.PenetrationResistance < 0.1f)
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("%s: PenetrationResistance must be >= 0.1."), *Label)));
			Result = EDataValidationResult::Invalid;
		}
		if (Entry.DamageLossPerCm < 0.0f || Entry.DamageLossPerCm > 1.0f)
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("%s: DamageLossPerCm must be in [0.0, 1.0]."), *Label)));
			Result = EDataValidationResult::Invalid;
		}
		if (Entry.MaxRicochetAngle < 0.0f || Entry.MaxRicochetAngle > 45.0f)
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("%s: MaxRicochetAngle must be in [0.0, 45.0]."), *Label)));
			Result = EDataValidationResult::Invalid;
		}
		if (Entry.RicochetEnergyRetention < 0.0f || Entry.RicochetEnergyRetention > 1.0f)
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("%s: RicochetEnergyRetention must be in [0.0, 1.0]."), *Label)));
			Result = EDataValidationResult::Invalid;
		}
		if (Entry.DefaultThicknessCm <= 0.0f)
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("%s: DefaultThicknessCm must be > 0."), *Label)));
			Result = EDataValidationResult::Invalid;
		}
	};

	ValidateEntry(TEXT("DefaultEntry"), DefaultEntry);
	for (const TPair<TEnumAsByte<EPhysicalSurface>, FCCB_BallisticMaterialEntry>& Pair : SurfaceEntries)
	{
		ValidateEntry(FString::Printf(TEXT("SurfaceEntry(%d)"), static_cast<int32>(Pair.Key.GetValue())), Pair.Value);
	}

	if (Context.GetNumErrors() > 0) return EDataValidationResult::Invalid;
	return (Result == EDataValidationResult::NotValidated) ? EDataValidationResult::Valid : Result;
}
#endif
