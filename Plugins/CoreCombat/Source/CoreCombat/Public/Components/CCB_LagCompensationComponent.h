#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/CCB_HitZoneProfile.h"

class UCapsuleComponent;

/** Outcome of validating one server-rewind target against an authoritative ray. */
enum class ECCB_HitscanRewindResult : uint8
{
	Unavailable,
	Miss,
	Hit
};

#include "CCB_LagCompensationComponent.generated.h"

/**
 * Registration component for server-authoritative lag compensation.
 * Mounts configuration (HitZoneProfile, RewindPrecision, Fallback policy)
 * and automatically registers/unregisters the owner actor with UCCB_LagCompensationSubsystem.
 */
UCLASS(ClassGroup=(CoreCombat), meta=(BlueprintSpawnableComponent))
class CORECOMBAT_API UCCB_LagCompensationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCCB_LagCompensationComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Pure validation helper kept public for deterministic automation tests. */
	static bool ValidateRequestTime(double RequestedServerTimeSeconds,
		double CurrentServerTimeSeconds, double OldestSnapshotTimeSeconds,
		float MaximumRequestAgeSeconds, float FutureToleranceSeconds);

	/**
	 * 训练假人/靶标专用：允许"已注册回溯但历史判定 Miss"的目标回退用当前帧射线命中。
	 * 真实玩家保持 false，防止历史 Miss 被当前帧位置改判为命中。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Lag Compensation")
	bool bAllowCurrentFrameFallbackHits = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Lag Compensation")
	TObjectPtr<const UCCB_HitZoneProfile> HitZoneProfile;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Lag Compensation")
	ECCB_RewindPrecision RewindPrecision = ECCB_RewindPrecision::Full;
};
