// Copyright @Xilan

#pragma once

#include "Types/HB_CoreTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/WeakObjectPtr.h"
#include "HBT_TemplateParcelRegistry.generated.h"

class AHBT_TemplateParcelActor;

/** World-scoped registry for lightweight HBT template parcels. */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBT_TemplateParcelRegistry : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Parcel")
	void RegisterParcel(AHBT_TemplateParcelActor* InParcelActor);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Parcel")
	void UnregisterParcel(AHBT_TemplateParcelActor* InParcelActor);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Parcel")
	AHBT_TemplateParcelActor* FindParcel(const FParcelId& InParcelId) const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Parcel")
	TArray<AHBT_TemplateParcelActor*> GetAllParcels() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Parcel")
	int32 GetRegisteredParcelCount() const { return RegisteredParcels.Num(); }

	static UHBT_TemplateParcelRegistry* Get(const UObject* WorldContext);

protected:
	virtual void Deinitialize() override;

private:
	UPROPERTY(Transient)
	TMap<FGuid, TWeakObjectPtr<AHBT_TemplateParcelActor>> RegisteredParcels;
};
