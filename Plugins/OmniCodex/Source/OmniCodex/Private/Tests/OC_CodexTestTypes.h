// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AssetRegistry/AssetBundleData.h"
#include "Data/OC_CodexEntryData.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Ports/OC_CodexDisplayableInterface.h"
#include "UObject/Object.h"
#include "OC_CodexTestTypes.generated.h"

UCLASS(Hidden, HideDropdown, NotPlaceable, NotBlueprintable, Transient)
class UOC_CodexEntryDataMock : public UOC_CodexEntryData
{
	GENERATED_BODY()

public:
	UOC_CodexEntryDataMock() : Super() {}

#if WITH_EDITORONLY_DATA
	const FAssetBundleData& GetAssetBundleDataForTest() const { return AssetBundleData; }
#endif
};

UCLASS(Hidden, HideDropdown, NotPlaceable, NotBlueprintable, Transient)
class AOC_TestDisplayableActor : public AActor, public IOC_CodexDisplayableInterface
{
	GENERATED_BODY()

public:
	AOC_TestDisplayableActor() : Super() {}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	TObjectPtr<const UOC_CodexEntryData> CodexMetadata;

	virtual const UOC_CodexEntryData* GetCodexEntryData_Implementation() const override
	{
		return CodexMetadata;
	}

	virtual bool IsEntryUnlocked_Implementation() const override
	{
		return false;
	}
};

UCLASS(Hidden, HideDropdown, NotPlaceable, NotBlueprintable, Transient)
class UOC_CodexTestDelegateSink : public UObject
{
	GENERATED_BODY()

public:
	int32 StateChangedCount = 0;
	int32 StateUpdatedCount = 0;
	int32 StateResetCount = 0;

	TArray<FGameplayTag> ChangedTags;
	TArray<FGameplayTag> UpdatedTags;
	TArray<bool> UpdatedStates;

	void ResetCounters()
	{
		StateChangedCount = 0;
		StateUpdatedCount = 0;
		StateResetCount = 0;
		ChangedTags.Reset();
		UpdatedTags.Reset();
		UpdatedStates.Reset();
	}

	UFUNCTION()
	void HandleEntryStateChanged(UPARAM(meta = (Categories = "Codex")) FGameplayTag UnlockedTag)
	{
		++StateChangedCount;
		ChangedTags.Add(UnlockedTag);
	}

	UFUNCTION()
	void HandleEntryStateUpdated(UPARAM(meta = (Categories = "Codex")) FGameplayTag EntryTag, bool bIsUnlocked)
	{
		++StateUpdatedCount;
		UpdatedTags.Add(EntryTag);
		UpdatedStates.Add(bIsUnlocked);
	}

	UFUNCTION()
	void HandleStateReset()
	{
		++StateResetCount;
	}
};
