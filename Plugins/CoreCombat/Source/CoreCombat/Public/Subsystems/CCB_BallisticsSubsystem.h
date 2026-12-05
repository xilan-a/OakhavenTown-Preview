// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/CCB_BallisticsTypes.h"
#include "CCB_BallisticsSubsystem.generated.h"

/**
 * 有限弹速弹道管理子系统 (高性能池化，无需为每颗子弹生成 Actor) (WP5.3)
 */
UCLASS()
class CORECOMBAT_API UCCB_BallisticsSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableGameObject 接口
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	/**
	 * 发射一颗有限弹速子弹 (支持客户端延迟追赶补偿)
	 * @return 分配的子弹 ID，若池已满则返回 INDEX_NONE
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Ballistics")
	int32 FireBallisticBullet(
		const FVector& Origin,
		const FVector& Direction,
		const FCCB_BallisticBulletConfig& Config,
		int32 ShooterId,
		float ClientPingSeconds = 0.0f,
		AActor* ShooterActor = nullptr);

	/** 获取当前活跃飞行的子弹总数 */
	UFUNCTION(BlueprintPure, Category = "CCB|Ballistics")
	int32 GetActiveBulletCount() const;

	/** 重置清空当前所有子弹 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Ballistics")
	void ResetPool();

	/** 获取指定子弹当前快照 */
	bool GetBulletSnapshot(int32 BulletId, FCCB_ActiveBallisticBullet& OutBullet) const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	bool ProcessBulletTrace(FCCB_ActiveBallisticBullet& Bullet, float& InOutDamageScale, const FVector& PrevPos, const FVector& NewPos, UWorld* World);
	void DeactivateBullet(FCCB_ActiveBallisticBullet& Bullet);

	/** 预分配子弹对象池 */
	static constexpr int32 MaxConcurrentBullets = 256;
	TArray<FCCB_ActiveBallisticBullet> BulletPool;
	TArray<float> BulletDamageScales;
	int32 ActiveBulletCount = 0;
	int32 NextBulletIdCounter = 1;
};
