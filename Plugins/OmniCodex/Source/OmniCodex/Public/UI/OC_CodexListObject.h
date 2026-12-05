// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UObject/Package.h"
#include "OC_CodexListObject.generated.h"

class UOC_CodexEntryData;

/**
 * Lightweight data object (ViewModel) used for ListView / TileView virtualization.
 */
UCLASS(BlueprintType)
class OMNICODEX_API UOC_CodexListObject : public UObject
{
	GENERATED_BODY()

public:
	UOC_CodexListObject() : Super() {}

	UPROPERTY(BlueprintReadOnly, Category = "OmniCodex|ViewModel")
	TObjectPtr<const UOC_CodexEntryData> CodexEntryData;

	UPROPERTY(BlueprintReadWrite, Category = "OmniCodex|ViewModel")
	bool bIsUnlocked = false;

	/** Assigns the immutable entry data asset referenced by this ViewModel. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|UI")
	void SetCodexEntryData(const UOC_CodexEntryData* InEntryData)
	{
		CodexEntryData = InEntryData;
	}

	/** Updates the cached unlock state on this ViewModel. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|UI")
	void SetIsUnlocked(bool bInIsUnlocked)
	{
		bIsUnlocked = bInIsUnlocked;
	}

	/** Blueprint-friendly factory for constructing a virtualized Codex ListView item object. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|UI", meta = (DefaultToSelf = "Outer"))
	static UOC_CodexListObject* CreateCodexListObject(UObject* Outer, const UOC_CodexEntryData* InEntryData, bool bInIsUnlocked = false)
	{
		UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
		UOC_CodexListObject* ListObject = NewObject<UOC_CodexListObject>(EffectiveOuter);
		ListObject->CodexEntryData = InEntryData;
		ListObject->bIsUnlocked = bInIsUnlocked;
		return ListObject;
	}
};
