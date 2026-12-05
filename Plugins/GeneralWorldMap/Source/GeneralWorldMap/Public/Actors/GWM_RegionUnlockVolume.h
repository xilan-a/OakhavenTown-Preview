// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/TriggerBox.h"
#include "GameplayTagContainer.h"
#include "TimerManager.h"
#include "GWM_RegionUnlockVolume.generated.h"

class APawn;
class UGWM_MapPlayerProxyComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnRegionDiscoveredByPlayerSignature, FGameplayTag, RegionTag, APawn*, TriggeringPawn, UGWM_MapPlayerProxyComponent*, PlayerProxy);

/**
 * 放置在关卡中，当玩家踏入时自动解锁对应的地图区域(驱散战争迷雾)
 */
UCLASS(Blueprintable)
class GENERALWORLDMAP_API AGWM_RegionUnlockVolume : public ATriggerBox
{
	GENERATED_BODY()
	
public:
	AGWM_RegionUnlockVolume();

	/** 供 PlayerProxy 在附身/初始化时主动复检当前重叠体积，避免出生早于 Possess 漏解锁 */
	void TryUnlockForOverlappingPawn(APawn* OverlappingPawn);

	UFUNCTION(BlueprintPure, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	FGameplayTag GetRegionToUnlock() const { return RegionToUnlock; }

	/** 服务端多播事件：携带发现区域的玩家 Pawn 与对应 Proxy（适用于多人精准发奖与埋点） */
	UPROPERTY(BlueprintAssignable, Category = "MapSystem|Region", meta = (ToolTip = "服务端事件：当某玩家发现此区域时广播（携带触发 Pawn 与 PlayerProxy）。"))
	FOnRegionDiscoveredByPlayerSignature OnRegionDiscoveredByPlayer;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// 重写以检测重叠事件
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;

	UFUNCTION()
	void HandleUnlockedRegionsReplaced();

protected:
	// 进入该区域后要解锁的地图区域标签
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	FGameplayTag RegionToUnlock;

	// 是否只能被玩家解锁 (通常为 true)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Region")
	bool bOnlyPlayerCanUnlock = true;

	// 解锁后是否销毁此 Volume (避免重复触发)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Region")
	bool bDestroyOnUnlock = true;

	/**
	 * 解锁瞬间触发的 BIE。
	 *
	 * **仅在服务端触发**（NotifyActorBeginOverlap 内有 HasAuthority 守卫）。
	 * 这里适合做服务端副作用：日志、奖励发放、Trace 上报、任务推进等。
	 *
	 * #6：客户端的 UI / 音效提示**不要**绑这个事件——多人客户端永远不会收到。
	 * 请改为在玩家 Proxy 上绑 `UGWM_MapPlayerProxyComponent::OnRegionUnlockedForOwner`，
	 * 或在 `UGWM_MapManagerSubsystem::OnRegionUnlocked` 上订阅。
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "MapSystem|Region", meta = (ToolTip = "服务端事件。客户端 UI/音效请绑 Proxy 上的 OnRegionUnlockedForOwner。"))
	void OnRegionDiscovered();

	/** 携带触发玩家与代理的服务端 BIE（多人精准发奖推荐重写此事件或绑定 OnRegionDiscoveredByPlayer） */
	UFUNCTION(BlueprintImplementableEvent, Category = "MapSystem|Region", meta = (ToolTip = "服务端事件（携带触发玩家与代理）。客户端 UI/音效请绑 Proxy 上的 OnRegionUnlockedForOwner。"))
	void OnRegionDiscoveredWithInstigator(APawn* TriggeringPawn, UGWM_MapPlayerProxyComponent* PlayerProxy);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_RegionUnlockVolumeSaveRestoreTest;
	friend class FGWM_RegionUnlockVolumeListenServerCollisionTest;
#endif

private:
	void RetryPendingUnpossessedPawns();
	void NotifyRegionDiscovered(APawn* TriggeringPawn, UGWM_MapPlayerProxyComponent* PlayerProxy);

	TMap<TWeakObjectPtr<APawn>, int32> PendingUnpossessedPawns;
	FTimerHandle PendingPawnRetryTimerHandle;
};
