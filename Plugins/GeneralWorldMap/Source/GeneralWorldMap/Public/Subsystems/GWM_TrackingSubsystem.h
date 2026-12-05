// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/GWM_TrackingData.h"
#include "Interfaces/GWM_TrackingProviderInterface.h"
#include "TimerManager.h"
#include "GWM_TrackingSubsystem.generated.h"

class APlayerController;
class UGWM_MapPOIComponent;
class UGWM_MapManagerSubsystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPrimaryTargetChangedSignature, const FGWM_TrackableId&, NewTargetId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTrackingSnapshotUpdatedSignature, const FGWM_TrackingSnapshot&, Snapshot);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTrackingStateChangedSignature, EGWM_TrackingTargetState, NewState, EGWM_TrackingTargetState, OldState);

/**
 * 通用世界追踪子系统。
 * 负责统一管理本地玩家的主追踪目标、状态机推进与实时快照生成。
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_TrackingSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 设置主追踪目标（由地图、任务或外部交互触发） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tracking")
	bool SetPrimaryTarget(const FGWM_TrackableId& TargetId);

	/** 便捷函数：直接将指定 POI 设为主追踪目标 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tracking")
	bool SetPrimaryTargetFromPOI(UGWM_MapPOIComponent* POI);

	/** 清除当前主追踪目标 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tracking")
	void ClearPrimaryTarget();

	/** 获取当前主追踪目标的稳定标识符 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Tracking")
	FGWM_TrackableId GetPrimaryTargetId() const { return PrimaryTargetId; }

	/** 获取当前主追踪目标静态/动态配置 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Tracking")
	const FGWM_TrackingTarget& GetPrimaryTarget() const { return CachedTargetInfo; }

	/** 获取当前最新追踪快照 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Tracking")
	const FGWM_TrackingSnapshot& GetTrackingSnapshot() const { return CurrentSnapshot; }

	/** 获取当前追踪状态 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Tracking")
	EGWM_TrackingTargetState GetTrackingState() const { return CurrentSnapshot.State; }

	/** 注册追踪目标提供者 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tracking")
	void RegisterTrackingProvider(TScriptInterface<IGWM_TrackingProviderInterface> Provider);

	/** 注销追踪目标提供者 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tracking")
	void UnregisterTrackingProvider(TScriptInterface<IGWM_TrackingProviderInterface> Provider);

	/** 解析指定 ID 的追踪目标信息 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tracking")
	bool ResolveTarget(const FGWM_TrackableId& TargetId, FGWM_TrackingTarget& OutTarget) const;

	/** 强制立即刷新一次追踪快照 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tracking")
	void ForceUpdateSnapshot();

	/** 将当前主追踪目标标记为已完成（如任务完成结算时触发），并通知监听者 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tracking")
	void CompletePrimaryTarget();

	/** 主追踪目标改变时广播 */
	UPROPERTY(BlueprintAssignable, Category = "MapSystem|Tracking")
	FOnPrimaryTargetChangedSignature OnPrimaryTargetChanged;

	/** 追踪数据快照更新时广播（带节流） */
	UPROPERTY(BlueprintAssignable, Category = "MapSystem|Tracking")
	FOnTrackingSnapshotUpdatedSignature OnTrackingSnapshotUpdated;

	/** 追踪状态改变时广播 */
	UPROPERTY(BlueprintAssignable, Category = "MapSystem|Tracking")
	FOnTrackingStateChangedSignature OnTrackingStateChanged;

protected:
	/** 定时器驱动更新快照与状态机 */
	void UpdateTrackingTick();

	/** 设置并派发追踪状态迁移 */
	void SetTrackingState(EGWM_TrackingTargetState NewState);

	/** 查找本世界本地玩家控制器（严格校验 IsLocalController，杜绝抓到远端客户端 PC） */
	APlayerController* FindLocalPlayerController() const;

	/** 获取本地观察者（玩家 Pawn / 相机）世界坐标 */
	FVector GetLocalObserverLocation() const;

	/** 按最新激活配置重建或停止追踪定时器 */
	void RefreshTrackingTimer();

	/** 响应运行期配置热切换 */
	void HandleActiveConfigChanged();

	/** 响应 WorldBeginPlay（复核 PIE 进程内 DedicatedServer 状态） */
	void HandleWorldBeginPlay();

	/** 重置快照节流缓存（目标切换或状态退化时调用） */
	void ResetBroadcastThrottle();

	/** 清空快照坐标与视口状态字段，避免退化/清空态向 UI 残留旧目标残影 */
	void ResetSnapshotFields(const FGWM_TrackableId& InTargetId);

	/** 退化至 Unresolved / Hidden 状态并清理脏快照 */
	void TransitionToUnavailableState(EGWM_TrackingTargetState UnavailableState);

	/** 基于已解析目标一次性完成迷雾判定、到达状态推进与快照广播（避免重复 ResolveTarget 与虚假中间态） */
	void ApplyResolvedTargetAndSnapshot(const FGWM_TrackingTarget& Resolved, bool bForceBroadcast);

	/** 统一读取默认到达半径（优先 MapDataAsset->TrackingArrivalDistance，回退 500cm） */
	float ResolveDefaultArrivalRadius(const UGWM_MapManagerSubsystem* MapSub) const;

protected:
	UPROPERTY(Transient)
	FGWM_TrackableId PrimaryTargetId;

	UPROPERTY(Transient)
	FGWM_TrackingTarget CachedTargetInfo;

	UPROPERTY(Transient)
	FGWM_TrackingSnapshot CurrentSnapshot;

	UPROPERTY(Transient)
	TArray<TScriptInterface<IGWM_TrackingProviderInterface>> RegisteredProviders;

	// 定时器采样频率（秒，默认 0.1 秒 10Hz）
	UPROPERTY(EditDefaultsOnly, Category = "MapSystem|Tracking")
	float TrackingTickRate = 0.1f;

	// 距离更新广播阈值（厘米）
	UPROPERTY(EditDefaultsOnly, Category = "MapSystem|Tracking")
	float PositionUpdateThreshold = 10.0f;

	FTimerHandle TrackingTimerHandle;
	FDelegateHandle ActiveConfigChangedHandle;
	FDelegateHandle WorldBeginPlayHandle;

	bool bHasBroadcastSnapshot = false;
	FVector LastBroadcastPlayerLocation = FVector::ZeroVector;
	FVector LastBroadcastTargetLocation = FVector::ZeroVector;
	float LastBroadcastDistance = -1.0f;
	bool bLastBroadcastInViewport = false;
	bool bLastBroadcastClampedToScreenEdge = false;
};
