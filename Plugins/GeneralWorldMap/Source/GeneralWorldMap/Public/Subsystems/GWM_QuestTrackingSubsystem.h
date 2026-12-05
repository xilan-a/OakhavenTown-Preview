// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/GWM_QuestPOIData.h"
#include "Interfaces/GWM_QuestPOIProviderInterface.h"
#include "Interfaces/GWM_TrackableTargetInterface.h"
#include "Interfaces/GWM_TrackingProviderInterface.h"
#include "GWM_QuestTrackingSubsystem.generated.h"

class UGWM_MapManagerSubsystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnQuestPOIDataUpdated);

/**
 * 通用任务追踪子系统：
 * 负责管理任务追踪 POI 缓存，供地图 Widget（WorldMap / MiniMap）绘制。
 *
 * 核心职责：
 * 1. 注册与管理任务数据源（通过 IGWM_QuestPOIProviderInterface 或直接推送）；
 * 2. 使用 MapManagerSubsystem 将 3D 世界坐标转换为归一化 UV 投影坐标；
 * 3. 按照任务分配稳定的视觉颜色（KCD2 调色盘）与阶段编号；
 * 4. 支持区域搜索多边形与动态目标（如 NPC）的位置追踪与定时更新；
 * 5. 完全解耦外部具体任务系统，保持 100% 独立；
 * 6. 实现 IGWM_TrackingProviderInterface 作为数据提供者接入通用追踪核心 UGWM_TrackingSubsystem。
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_QuestTrackingSubsystem : public UWorldSubsystem, public IGWM_TrackingProviderInterface
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ~Begin IGWM_TrackingProviderInterface
	virtual bool GWM_ResolveTrackableTarget_Implementation(const FGWM_TrackableId& TargetId, FGWM_TrackingTarget& OutTarget) override;
	virtual void GWM_GetAllTrackableTargets_Implementation(TArray<FGWM_TrackingTarget>& OutTargets) override;
	// ~End IGWM_TrackingProviderInterface

	/** 获取 KCD2 任务调色盘总色槽数量 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "MapSystem|QuestTracking")
	static int32 GetQuestPaletteCount();

	/** 获取指定槽位索引的任务颜色（越界自动归一化取模） */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "MapSystem|QuestTracking")
	static FLinearColor GetQuestPaletteColor(int32 SlotIndex);

	/** 获取指定槽位索引的本地化颜色名称（与实际 RGB 颜色 100% 对应） */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "MapSystem|QuestTracking")
	static FText GetQuestPaletteColorName(int32 SlotIndex);

	/** 获取当前所有需要渲染的任务 POI 数据（含静态位置、搜索区域和动态目标位置） */
	UFUNCTION(BlueprintPure, Category = "MapSystem|QuestTracking")
	const TArray<FGWM_QuestPOIEntry>& GetQuestPOIs() const;

	/** 获取指定任务的分配颜色 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|QuestTracking")
	FLinearColor GetQuestColor(const FGameplayTag& QuestTag) const;

	/** 获取指定任务的当前阶段编号 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|QuestTracking")
	int32 GetQuestNumber(const FGameplayTag& QuestTag) const;

	/** 强制刷新缓存并广播更新 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QuestTracking")
	void ForceRefresh();

	/** 设置任务视觉覆写（用于演示控制台动态切换 KCD2 调色盘偏移与阶段编号，传 0 表示使用默认分配） */
	void SetQuestVisualOverride(int32 InPaletteOffset, int32 InStageOverride);

	/** 注册任务数据提供者（拉取模式） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QuestTracking")
	void RegisterQuestProvider(TScriptInterface<IGWM_QuestPOIProviderInterface> Provider);

	/** 注销任务数据提供者 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QuestTracking")
	void UnregisterQuestProvider(TScriptInterface<IGWM_QuestPOIProviderInterface> Provider);

	/** 直接推送/更新任务源数据（推送模式，支持多个独立数据源持有者） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QuestTracking")
	void UpdateQuestSources(UObject* SourceOwner, const TArray<FGWM_QuestSourceData>& InSources);

	/** 清理指定持有者推送的任务源数据 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QuestTracking")
	void RemoveQuestSources(UObject* SourceOwner);

	/** 显式注册可追踪 Actor（与指定 TargetTag 绑定，优先级最高） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QuestTracking")
	void RegisterTrackableActor(const FGameplayTag& TargetTag, AActor* TargetActor);

	/** 注销显式注册的可追踪 Actor */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QuestTracking")
	void UnregisterTrackableActor(const FGameplayTag& TargetTag, AActor* TargetActor);

	/** 任务 POI 数据更新时广播 */
	UPROPERTY(BlueprintAssignable, Category = "MapSystem|QuestTracking")
	FOnQuestPOIDataUpdated OnQuestPOIDataUpdated;

protected:
	/** KCD2 风格颜色调色盘 */
	static const TArray<FLinearColor>& GetColorPalette();

	/** 重建任务 POI 缓存并广播更新 */
	void RebuildQuestPOICache();

	/** 内部缓存重建实现（const Getter 调用时禁止广播，杜绝 Slate NativePaint 重入） */
	void RebuildQuestPOICacheInternal(bool bShouldBroadcast);

	/** 查找世界中具有指定 TargetTag 的目标世界位置 */
	bool FindTrackableTargetLocation(const FGameplayTag& TargetTag, FVector& OutLocation) const;

	/** 确保指定任务有稳定独立的颜色槽位与阶段编号 */
	void EnsureQuestAssignment(const FGameplayTag& QuestTag, int32 StageOrdinal);

	/** 统一读取默认到达半径（优先 MapDataAsset->TrackingArrivalDistance，回退 500cm） */
	float ResolveDefaultArrivalRadius() const;

	/** 按最新激活配置重建或停止动态目标更新定时器 */
	void RefreshDynamicTrackingTimer();

	/** 响应 WorldBeginPlay */
	void HandleWorldBeginPlay();

	/** 响应运行期配置热切换 */
	void HandleActiveConfigChanged();

	/** 注册的外部数据提供者列表 */
	UPROPERTY(Transient)
	TArray<TScriptInterface<IGWM_QuestPOIProviderInterface>> RegisteredProviders;

	/** 推送模式下的任务源数据缓存（SourceOwner -> Sources） */
	TMap<TWeakObjectPtr<UObject>, TArray<FGWM_QuestSourceData>> PushedQuestSources;

	/** 显式注册的可追踪目标映射 */
	UPROPERTY(Transient, meta = (Categories = "NPC,Map.POI,Quest"))
	TMap<FGameplayTag, TWeakObjectPtr<AActor>> RegisteredTrackableActors;

	/** 动态目标位置缓存（运行时自动填充） */
	mutable TMap<FGameplayTag, TWeakObjectPtr<AActor>> CachedTrackableActors;

	/** 动态目标查找失败的负缓存冷却时间表（秒），防止未刷出 NPC 每 0.5 秒引发全场景扫描 */
	mutable TMap<FGameplayTag, double> FailedLookupCooldownMap;

	/** 最终渲染 POI 缓存 */
	UPROPERTY(Transient)
	TArray<FGWM_QuestPOIEntry> CachedQuestPOIs;

	/** QuestTag -> (独立颜色槽位, 颜色, 阶段编号) 映射 */
	struct FQuestAssignment
	{
		int32 ColorSlotIndex = 0;
		FLinearColor Color = FLinearColor::White;
		int32 StageNumber = 1;
	};
	TMap<FGameplayTag, FQuestAssignment> QuestAssignments;

	/** 待延迟生成的动态 NPC 目标列表（解决 World Partition 或 NPC 异步刷出时地图漏显） */
	struct FPendingDynamicQuest
	{
		FGuid SubTargetId;
		FGameplayTag DynamicTag;
		FGameplayTag QuestTag;
		int32 DisplayNumber = 1;
		FLinearColor QuestColor = FLinearColor::White;
		FText QuestTitle;
		FText ObjectiveText;
	};
	TArray<FPendingDynamicQuest> PendingDynamicQuests;

	/** 标记缓存是否需要重建 */
	mutable bool bCacheDirty = true;

	/** 防缓存重建重入守卫 */
	bool bIsRebuildingCache = false;

	/** 调色盘偏移与阶段覆写（0 为不覆写） */
	int32 PaletteIndexOffset = 0;
	int32 StageNumberOverride = 0;

	/** 定时器与委托句柄 */
	FTimerHandle DynamicTrackingTimerHandle;
	FDelegateHandle WorldBeginPlayHandle;
	FDelegateHandle ActiveConfigChangedHandle;
	void UpdateDynamicTargetLocations();

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_QuestTrackingProviderRegistrationTest;
	friend class FGWM_QuestTrackingStaticAndSearchAreaTest;
	friend class FGWM_QuestTrackingDynamicTargetTest;
	friend class FGWM_QuestTrackingDirectSourcePushTest;
#endif
};
