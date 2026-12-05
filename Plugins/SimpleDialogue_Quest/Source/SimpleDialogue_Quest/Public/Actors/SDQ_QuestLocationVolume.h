// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "SDQ_QuestLocationVolume.generated.h"

class APawn;
class UBoxComponent;

/**
 * A simple volume that triggers the 'OnReachLocation' event in the Narrative Subsystem
 * when a player overlaps it. Used for "Reach Location" quest objectives.
 */
UCLASS()
class SIMPLEDIALOGUE_QUEST_API ASDQ_QuestLocationVolume : public AActor
{
	GENERATED_BODY()

public:
	ASDQ_QuestLocationVolume();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest Volume")
	void ConsumeVolume();

	/** Marks this volume consumed for a specific world quest, destroying it only when no other active world quest still needs it. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest Volume")
	void ConsumeVolumeForQuest(const FGuid& QuestGuid);

	UFUNCTION(BlueprintPure, Category = "Quest Volume")
	bool IsConsumed() const { return bConsumed; }

	UFUNCTION(BlueprintPure, Category = "Quest Volume")
	bool IsConsumedForQuest(const FGuid& QuestGuid) const;

	void SetLocationTag(const FGameplayTag& InTag) { LocationTag = InTag; }
	FGameplayTag GetLocationTag() const { return LocationTag; }

	void SetDestroyOnOverlap(bool bDestroy) { bDestroyOnOverlap = bDestroy; }
	bool ShouldDestroyOnOverlap() const { return bDestroyOnOverlap; }

	bool IsPawnCurrentlyOverlapping(const APawn* Pawn) const;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UBoxComponent> CollisionBox;

	/** The location tag to broadcast when overlapped */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest Volume", meta = (Categories = "Quest.Location"))
	FGameplayTag LocationTag;

	/** If true, the volume will be consumed/destroyed after the first valid world quest overlap (for World Quests only) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest Volume")
	bool bDestroyOnOverlap = false;

	UFUNCTION()
	void OnOverlapBegin(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void OnOverlapEnd(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

private:
	/** Tracks currently overlapping player pawns to deduplicate multi-component overlap callbacks. */
	TSet<TWeakObjectPtr<APawn>> OverlappingPawns;

	/** Per-quest consumption set for shared volumes. */
	TSet<FGuid> ConsumedQuestGuids;

	bool bConsumed = false;
};
