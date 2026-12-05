// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "NI_PickupPersistenceSubsystem.generated.h"

class AActor;

UCLASS()
class NORMALINVENTORY_API UNI_PickupPersistenceSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static bool IsActorEligibleForPickupPersistence(const AActor* Actor);
	static FString MakePickupActorPersistentId(const AActor* Actor);

	void RecordPickedUpActor(AActor* Actor);
	bool IsActorRecordedPickedUp(const AActor* Actor) const;

	void SetPickedUpActorIds(const TArray<FString>& InActorIds);
	void GetPickedUpActorIds(TArray<FString>& OutActorIds) const;

	void RecordPartialPickup(AActor* Actor, int32 RemainingQuantity);
	int32 GetRemainingPickupQuantity(const AActor* Actor) const;

	void SetPartialPickupQuantities(const TMap<FString, int32>& InQuantities);
	void GetPartialPickupQuantities(TMap<FString, int32>& OutQuantities) const;

	int32 RemovePickedUpActorsFromWorld() const;

private:
	UPROPERTY(Transient)
	TSet<FString> PickedUpActorIds;

	UPROPERTY(Transient)
	TMap<FString, int32> PartialPickupQuantities;
};
