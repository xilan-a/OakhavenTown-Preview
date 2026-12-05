// Copyright Cooker Game. All Rights Reserved.

#include "Framework/CCB_ProvingGroundsResourceProvider.h"
#include "Framework/CCB_ProvingGroundsCharacter.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Types/CCB_Tags.h"
#include "Engine/World.h"

UCCB_ProvingGroundsLevelRulesSubsystem* UCCB_ProvingGroundsLevelRulesSubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	UWorld* World = WorldContextObject->GetWorld();
	if (!World) return nullptr;
	return World->GetSubsystem<UCCB_ProvingGroundsLevelRulesSubsystem>();
}

void UCCB_ProvingGroundsLevelRulesSubsystem::SetTrajectoryDebug(bool bInEnable, float InDurationSeconds)
{
	bTrajectoryDraw = bInEnable;
	TrajectoryDuration = FMath::Clamp(InDurationSeconds, 0.25f, 30.0f);
	UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory = bTrajectoryDraw;
	UCCB_HitscanTargetingModule::GlobalDebugTrajectoryDuration = TrajectoryDuration;
	bModifiedGlobalTrajectory = true;
}

void UCCB_ProvingGroundsLevelRulesSubsystem::Deinitialize()
{
	if (bModifiedGlobalTrajectory)
	{
		UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory = false;
		UCCB_HitscanTargetingModule::GlobalDebugTrajectoryDuration = 1.5f;
		bModifiedGlobalTrajectory = false;
	}
	if (UCCB_RulesetSubsystem* RulesSub = UCCB_RulesetSubsystem::Get(GetWorld()))
	{
		RulesSub->ClearWorldFeatureConfigOverride();
	}
	Super::Deinitialize();
}

bool UCCB_ProvingGroundsResourceProvider::IsInfiniteAmmoEnabled() const
{
	const UObject* WorldCtx = OwningCharacter.IsValid()
		? static_cast<const UObject*>(OwningCharacter.Get())
		: static_cast<const UObject*>(GetOuter());
	const UCCB_ProvingGroundsLevelRulesSubsystem* LevelRules = UCCB_ProvingGroundsLevelRulesSubsystem::Get(WorldCtx);
	return LevelRules ? LevelRules->IsInfiniteAmmoEnabled() : false;
}

bool UCCB_ProvingGroundsResourceProvider::GetWeaponResourceSnapshot_Implementation(FCCB_WeaponResourceSnapshot& OutSnapshot) const
{
	OutSnapshot = WeaponResourceSnapshot;
	return OutSnapshot.bHasMagazine;
}

bool UCCB_ProvingGroundsResourceProvider::CanReloadWeapon_Implementation(int32 MaxRoundsToLoad, FText& OutFailureReason) const
{
	(void)MaxRoundsToLoad;
	if (IsInfiniteAmmoEnabled())
	{
		// 无限弹药模式：不消耗备弹，仅弹匣已满时拒绝换弹
		if (WeaponResourceSnapshot.MagazineRounds >= WeaponResourceSnapshot.MagazineCapacity)
		{
			OutFailureReason = FText::FromString(TEXT("弹匣已满 (Magazine Full)"));
			return false;
		}
		OutFailureReason = FText::GetEmpty();
		return true;
	}
	if (WeaponResourceSnapshot.ReserveRounds <= 0)
	{
		OutFailureReason = FText::FromString(TEXT("备弹耗尽 (No Reserve Ammo)"));
		return false;
	}
	if (WeaponResourceSnapshot.MagazineRounds >= WeaponResourceSnapshot.MagazineCapacity)
	{
		OutFailureReason = FText::FromString(TEXT("弹匣已满 (Magazine Full)"));
		return false;
	}
	OutFailureReason = FText::GetEmpty();
	return true;
}

bool UCCB_ProvingGroundsResourceProvider::CommitWeaponReload_Implementation(int32 MaxRoundsToLoad, FCCB_ReloadCommitResult& OutResult)
{
	const bool bInfinite = IsInfiniteAmmoEnabled();
	const int32 Needed = FMath::Max(0, WeaponResourceSnapshot.MagazineCapacity - WeaponResourceSnapshot.MagazineRounds);
	const int32 Requested = (MaxRoundsToLoad < 0) ? Needed : FMath::Min(MaxRoundsToLoad, Needed);
	const int32 Loaded = bInfinite
		? Requested
		: FMath::Min(Requested, WeaponResourceSnapshot.ReserveRounds);

	WeaponResourceSnapshot.MagazineRounds += Loaded;
	if (!bInfinite)
	{
		WeaponResourceSnapshot.ReserveRounds -= Loaded;
	}

	OutResult.bSuccess = (Loaded > 0);
	OutResult.RoundsLoaded = Loaded;
	OutResult.ResourceSnapshot = WeaponResourceSnapshot;
	return OutResult.bSuccess;
}

bool UCCB_ProvingGroundsResourceProvider::CanCommitCost_Implementation(const FCCB_ResourceCost& Cost, FText& OutFailureReason) const
{
	// 服务端权威过热锁死裁决：无论是否开启无限弹药，武器过热期间一律拒绝射击消耗
	if (!Cost.ResourceTag.MatchesTag(CCB_Tags::Resource_Stamina)
		&& OwningCharacter.IsValid()
		&& OwningCharacter->IsWeaponOverheatedLocked())
	{
		OutFailureReason = FText::FromString(TEXT("武器过热锁定 (Weapon Overheated)"));
		return false;
	}

	if (IsInfiniteAmmoEnabled())
	{
		OutFailureReason = FText::GetEmpty();
		return true;
	}
	if (Cost.ResourceTag.MatchesTag(CCB_Tags::Resource_Stamina) && OwningCharacter.IsValid())
	{
		if (OwningCharacter->CurrentStamina < static_cast<float>(Cost.Quantity))
		{
			OutFailureReason = FText::FromString(TEXT("体力不足 (Insufficient Stamina)"));
			return false;
		}
		OutFailureReason = FText::GetEmpty();
		return true;
	}
	if (WeaponResourceSnapshot.bHasMagazine)
	{
		const int32 Required = FMath::Max(Cost.Quantity, 1);
		if (WeaponResourceSnapshot.MagazineRounds < Required)
		{
			OutFailureReason = FText::FromString(TEXT("弹药不足 (Insufficient Ammo)"));
			return false;
		}
	}
	OutFailureReason = FText::GetEmpty();
	return true;
}

bool UCCB_ProvingGroundsResourceProvider::CommitCost_Implementation(const FCCB_ResourceCost& Cost, FCCB_CostReceipt& OutReceipt)
{
	if (!Cost.ResourceTag.MatchesTag(CCB_Tags::Resource_Stamina)
		&& OwningCharacter.IsValid()
		&& OwningCharacter->IsWeaponOverheatedLocked())
	{
		return false;
	}

	const bool bInfinite = IsInfiniteAmmoEnabled();
	if (Cost.ResourceTag.MatchesTag(CCB_Tags::Resource_Stamina) && OwningCharacter.IsValid())
	{
		if (!bInfinite)
		{
			OwningCharacter->CurrentStamina = FMath::Max(0.0f, OwningCharacter->CurrentStamina - static_cast<float>(Cost.Quantity));
		}
	}
	else if (WeaponResourceSnapshot.bHasMagazine && !bInfinite)
	{
		const int32 Deduct = FMath::Min(FMath::Max(Cost.Quantity, 1), WeaponResourceSnapshot.MagazineRounds);
		if (Deduct <= 0) return false;
		WeaponResourceSnapshot.MagazineRounds -= Deduct;
	}

	OutReceipt.ProviderTransactionId = FGuid::NewGuid();
	OutReceipt.ProviderObject = this;
	OutReceipt.ResourceTag = Cost.ResourceTag;
	OutReceipt.Quantity = Cost.Quantity;
	OutReceipt.bRecoverable = Cost.bRecoverable;
	OutReceipt.bCommitted = true;
	return true;
}

void UCCB_ProvingGroundsResourceProvider::RollbackCost_Implementation(const FCCB_CostReceipt& Receipt)
{
	if (Receipt.ResourceTag.MatchesTag(CCB_Tags::Resource_Stamina) && OwningCharacter.IsValid())
	{
		OwningCharacter->CurrentStamina = FMath::Min(OwningCharacter->MaxStamina, OwningCharacter->CurrentStamina + static_cast<float>(Receipt.Quantity));
	}
	else if (WeaponResourceSnapshot.bHasMagazine)
	{
		const int32 Restored = WeaponResourceSnapshot.MagazineRounds + Receipt.Quantity;
		WeaponResourceSnapshot.MagazineRounds = WeaponResourceSnapshot.MagazineCapacity > 0
			? FMath::Min(WeaponResourceSnapshot.MagazineCapacity, Restored)
			: Restored;
	}
}

bool UCCB_ProvingGroundsResourceProvider::SpawnRecoverablePickup_Implementation(
	const FCCB_CostReceipt& Receipt,
	const FTransform& SpawnTransform,
	AActor*& OutPickupActor)
{
	(void)Receipt;
	(void)SpawnTransform;
	OutPickupActor = nullptr;
	return false;
}
