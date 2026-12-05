// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "Ports/CCB_PortVersions.h"
#include "CCB_PortC_Resource.generated.h"

struct FCCB_ReloadCommitResult;

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ResourceReceipt
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Resource")
	FGuid ReceiptId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Resource", meta = (Categories = "CoreCombat.Resource"))
	FGameplayTag ResourceTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Resource")
	float AmountCommitted = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Resource")
	double TimestampSec = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Resource")
	bool bValid = false;
};

UINTERFACE(BlueprintType, meta=(CannotImplementInterfaceInBlueprint))
class CORECOMBAT_API UCCB_CombatResourceProvider : public UInterface
{
	GENERATED_BODY()
};

class CORECOMBAT_API ICCB_CombatResourceProvider
{
	GENERATED_BODY()

public:
	virtual int32 GetPortVersion() const { return CCB_Ports::PortC_Resource_Version; }
	virtual bool CanAfford(const FGameplayTag& ResourceTag, float CostAmount) const = 0;
	virtual FCCB_ResourceReceipt CommitCost(const FGameplayTag& ResourceTag, float CostAmount) = 0;
	virtual bool RollbackCost(const FCCB_ResourceReceipt& Receipt) = 0;
	virtual float GetResourceAmount(const FGameplayTag& ResourceTag) const { return 100.0f; }

	/** Optional magazine reload support for pure Port C providers. */
	virtual bool CanReloadWeapon(int32 MaxRoundsToLoad, FText& OutFailureReason) const
	{
		(void)MaxRoundsToLoad;
		OutFailureReason = NSLOCTEXT("CoreCombat", "PortCReloadUnsupported", "Resource provider does not support magazine reload");
		return false;
	}
	virtual bool CommitWeaponReload(int32 MaxRoundsToLoad, FCCB_ReloadCommitResult& OutResult)
	{
		(void)MaxRoundsToLoad;
		(void)OutResult;
		return false;
	}
};
