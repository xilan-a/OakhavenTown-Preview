// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Types/HB_CoreTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/WeakObjectPtr.h"
#include "HB_ParcelRegistry.generated.h"

class AParcelRuntimeActor;

/**
 * World-scoped registry that tracks live AParcelRuntimeActor instances by FParcelId.
 * Lives on both server and clients so local prediction code can also resolve parcels.
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHB_ParcelRegistry : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Parcel")
	void RegisterParcel(AParcelRuntimeActor* InParcelActor);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Parcel")
	void UnregisterParcel(AParcelRuntimeActor* InParcelActor);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Parcel")
	AParcelRuntimeActor* FindParcel(const FParcelId& InParcelId) const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Parcel")
	int32 GetRegisteredParcelCount() const;

	/** Returns a copy of all currently registered parcels (stale weak refs are skipped). */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Parcel")
	TArray<AParcelRuntimeActor*> GetAllParcels() const;

	static UHB_ParcelRegistry* Get(const UObject* WorldContext);

protected:
	virtual void Deinitialize() override;

private:
	UPROPERTY(Transient)
	TMap<FGuid, TWeakObjectPtr<AParcelRuntimeActor>> RegisteredParcels;
};
