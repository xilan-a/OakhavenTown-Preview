#pragma once

#include "CoreMinimal.h"
#include "Ports/CCB_ResourceProvider.h"
#include "CCB_TestResourceProvider.generated.h"

/** Minimal deterministic resource provider used by CoreCombat automation tests. */
UCLASS()
class CORECOMBATTESTS_API UCCB_TestResourceProvider : public UObject, public ICCB_ResourceProvider
{
	GENERATED_BODY()

public:
	mutable int32 CanCommitCallCount = 0;
	int32 CommitCallCount = 0;
	int32 RollbackCallCount = 0;
	int32 DryFireObservedCount = 0;
	int32 CommitReloadCallCount = 0;

	UFUNCTION()
	void MarkDryFireObserved() { ++DryFireObservedCount; }
	bool bCanCommit = true;
	bool bCommitSucceeds = true;
	bool bMarkReceiptCommitted = true;
	bool bSupplyReceiptProvider = false;
	bool bCanReload = true;
	bool bReloadSucceeds = true;
	bool bCheckMagazineSpaceAndReserveInCanReload = false;
	FCCB_WeaponResourceSnapshot WeaponResourceSnapshot;

	mutable FCCB_ResourceCost LastCanCommitCost;
	FCCB_ResourceCost LastCommittedCost;
	FCCB_CostReceipt LastRolledBackReceipt;

	virtual bool GetWeaponResourceSnapshot_Implementation(
		FCCB_WeaponResourceSnapshot& OutSnapshot) const override
	{
		OutSnapshot = WeaponResourceSnapshot;
		return OutSnapshot.bHasMagazine;
	}

	virtual bool CanReloadWeapon_Implementation(int32 MaxRoundsToLoad,
		FText& OutFailureReason) const override
	{
		(void)MaxRoundsToLoad;
		if (bCheckMagazineSpaceAndReserveInCanReload && WeaponResourceSnapshot.bHasMagazine)
		{
			const int32 Room = WeaponResourceSnapshot.MagazineCapacity - WeaponResourceSnapshot.MagazineRounds;
			if (Room <= 0 || WeaponResourceSnapshot.ReserveRounds <= 0)
			{
				OutFailureReason = FText::FromString(TEXT("Magazine full or no reserve ammo"));
				return false;
			}
		}
		OutFailureReason = bCanReload
			? FText::GetEmpty()
			: FText::FromString(TEXT("Test reload unavailable"));
		return bCanReload;
	}

	virtual bool CommitWeaponReload_Implementation(int32 MaxRoundsToLoad,
		FCCB_ReloadCommitResult& OutResult) override
	{
		++CommitReloadCallCount;
		const int32 Room = FMath::Max(
			WeaponResourceSnapshot.MagazineCapacity
				- WeaponResourceSnapshot.MagazineRounds, 0);
		const int32 Requested = MaxRoundsToLoad < 0
			? Room
			: FMath::Min(MaxRoundsToLoad, Room);
		const int32 Loaded = bReloadSucceeds
			? FMath::Min(Requested, WeaponResourceSnapshot.ReserveRounds)
			: 0;
		WeaponResourceSnapshot.MagazineRounds += Loaded;
		WeaponResourceSnapshot.ReserveRounds -= Loaded;
		OutResult.bSuccess = bReloadSucceeds && Loaded > 0;
		OutResult.RoundsLoaded = Loaded;
		OutResult.ResourceSnapshot = WeaponResourceSnapshot;
		return OutResult.bSuccess;
	}

	virtual bool CanCommitCost_Implementation(const FCCB_ResourceCost& Cost,
		FText& OutFailureReason) const override
	{
		++CanCommitCallCount;
		LastCanCommitCost = Cost;
		if (WeaponResourceSnapshot.bHasMagazine)
		{
			if (WeaponResourceSnapshot.MagazineRounds < FMath::Max(Cost.Quantity, 1))
			{
				OutFailureReason = FText::FromString(TEXT("Insufficient ammo - reload!"));
				return false;
			}
		}
		OutFailureReason = bCanCommit
			? FText::GetEmpty()
			: FText::FromString(TEXT("Insufficient test resource"));
		return bCanCommit;
	}

	virtual bool CommitCost_Implementation(const FCCB_ResourceCost& Cost,
		FCCB_CostReceipt& OutReceipt) override
	{
		++CommitCallCount;
		LastCommittedCost = Cost;
		if (!bCommitSucceeds) return false;

		if (WeaponResourceSnapshot.bHasMagazine)
		{
			const int32 Qty = FMath::Max(Cost.Quantity, 1);
			if (WeaponResourceSnapshot.MagazineRounds < Qty) return false;
			WeaponResourceSnapshot.MagazineRounds -= Qty;
		}

		OutReceipt.ProviderTransactionId = FGuid(1, 2, 3, 4);
		OutReceipt.ProviderObject = bSupplyReceiptProvider ? this : nullptr;
		OutReceipt.ResourceTag = Cost.ResourceTag;
		OutReceipt.Quantity = Cost.Quantity;
		OutReceipt.bRecoverable = Cost.bRecoverable;
		OutReceipt.bCommitted = bMarkReceiptCommitted;
		return true;
	}

	virtual void RollbackCost_Implementation(const FCCB_CostReceipt& Receipt) override
	{
		++RollbackCallCount;
		LastRolledBackReceipt = Receipt;
	}

	virtual bool SpawnRecoverablePickup_Implementation(
		const FCCB_CostReceipt& Receipt, const FTransform& SpawnTransform,
		AActor*& OutPickupActor) override
	{
		(void)Receipt;
		(void)SpawnTransform;
		OutPickupActor = nullptr;
		return false;
	}
};
