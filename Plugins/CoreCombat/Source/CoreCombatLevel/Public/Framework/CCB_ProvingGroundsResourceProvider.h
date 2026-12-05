// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/NoExportTypes.h"
#include "Types/CCB_CombatTypes.h"
#include "Ports/CCB_ResourceProvider.h"
#include "CCB_ProvingGroundsResourceProvider.generated.h"

class ACCB_ProvingGroundsCharacter;

/**
 * 试炼场世界级规则状态子系统（按 UWorld 隔离，避免多 PIE 实例或自动化测试之间静态变量交叉污染）
 */
UCLASS()
class CORECOMBATLEVEL_API UCCB_ProvingGroundsLevelRulesSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UCCB_ProvingGroundsLevelRulesSubsystem* Get(const UObject* WorldContextObject);

	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category = "CCB|Rules")
	void SetInfiniteAmmo(bool bInEnable) { bInfiniteAmmo = bInEnable; }

	UFUNCTION(BlueprintPure, Category = "CCB|Rules")
	bool IsInfiniteAmmoEnabled() const { return bInfiniteAmmo; }

	UFUNCTION(BlueprintCallable, Category = "CCB|Rules")
	void SetTrajectoryDebug(bool bInEnable, float InDurationSeconds);

	UFUNCTION(BlueprintPure, Category = "CCB|Rules")
	bool IsTrajectoryDrawEnabled() const { return bTrajectoryDraw; }

	UFUNCTION(BlueprintPure, Category = "CCB|Rules")
	float GetTrajectoryDuration() const { return TrajectoryDuration; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override
	{
		return WorldType == EWorldType::Game
			|| WorldType == EWorldType::PIE
			|| WorldType == EWorldType::Editor
			|| WorldType == EWorldType::None;
	}

private:
	bool bInfiniteAmmo = false;
	bool bTrajectoryDraw = false;
	float TrajectoryDuration = 1.5f;
	bool bModifiedGlobalTrajectory = false;
};

/**
 * 验证关卡专用权威资源与弹药提供器
 * 独立于 CoreCombat 核心模块，为关卡内测试角色提供弹药装填与消耗能力。
 */
UCLASS()
class CORECOMBATLEVEL_API UCCB_ProvingGroundsResourceProvider : public UObject, public ICCB_ResourceProvider
{
	GENERATED_BODY()

public:
	/** 查询当前所属 World 是否开启无限弹药（按 World 隔离） */
	UFUNCTION(BlueprintPure, Category = "CCB|Resource")
	bool IsInfiniteAmmoEnabled() const;

	/** 宿主测试角色弱引用 */
	UPROPERTY()
	TWeakObjectPtr<ACCB_ProvingGroundsCharacter> OwningCharacter;

	/** 当前武器弹药快照 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Resource")
	FCCB_WeaponResourceSnapshot WeaponResourceSnapshot;

	//~ Begin ICCB_ResourceProvider Interface
	virtual bool GetWeaponResourceSnapshot_Implementation(FCCB_WeaponResourceSnapshot& OutSnapshot) const override;
	virtual bool CanReloadWeapon_Implementation(int32 MaxRoundsToLoad, FText& OutFailureReason) const override;
	virtual bool CommitWeaponReload_Implementation(int32 MaxRoundsToLoad, FCCB_ReloadCommitResult& OutResult) override;
	virtual bool CanCommitCost_Implementation(const FCCB_ResourceCost& Cost, FText& OutFailureReason) const override;
	virtual bool CommitCost_Implementation(const FCCB_ResourceCost& Cost, FCCB_CostReceipt& OutReceipt) override;
	virtual void RollbackCost_Implementation(const FCCB_CostReceipt& Receipt) override;
	virtual bool SpawnRecoverablePickup_Implementation(const FCCB_CostReceipt& Receipt, const FTransform& SpawnTransform, AActor*& OutPickupActor) override;
	//~ End ICCB_ResourceProvider Interface
};
