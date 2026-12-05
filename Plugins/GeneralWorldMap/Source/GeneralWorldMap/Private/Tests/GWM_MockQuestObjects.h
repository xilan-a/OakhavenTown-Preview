// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "GameFramework/Actor.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Interfaces/GWM_QuestPOIProviderInterface.h"
#include "Interfaces/GWM_TrackableTargetInterface.h"
#include "Types/GWM_TrackingData.h"
#include "UI/GWM_MapTileWidget.h"
#include "UI/GWM_WorldMapWidget.h"
#include "GWM_MockQuestObjects.generated.h"

/**
 * 自动化测试专用的 Mock 任务数据提供者
 */
UCLASS(Hidden, NotBlueprintable, NotPlaceable, Transient)
class GENERALWORLDMAP_API UGWM_MockQuestProvider : public UObject, public IGWM_QuestPOIProviderInterface
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TArray<FGWM_QuestSourceData> MockSources;

	virtual void GWM_GatherQuestTrackingSources_Implementation(TArray<FGWM_QuestSourceData>& OutQuestSources) override
	{
		OutQuestSources = MockSources;
	}
};

/**
 * 自动化测试专用的 Mock 可追踪目标 Actor
 */
UCLASS(Hidden, NotBlueprintable, NotPlaceable, Transient)
class GENERALWORLDMAP_API AGWM_MockTrackableActor : public AActor, public IGWM_TrackableTargetInterface
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mock", meta = (Categories = "Map.POI"))
	FGameplayTag MockTargetTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mock")
	bool bMockActive = true;

	virtual FGameplayTag GWM_GetTrackableTargetTag_Implementation() const override
	{
		return MockTargetTag;
	}

	virtual FVector GWM_GetTrackableTargetLocation_Implementation() const override
	{
		return GetActorLocation();
	}

	virtual bool GWM_IsTrackableTargetActive_Implementation() const override
	{
		return bMockActive;
	}
};

/**
 * 自动化测试专用的具体地图切片控件子类（用于合法验证抽象基类 UGWM_MapTileWidget 的 NativePaint 与配置热切换）
 */
UCLASS(Hidden, NotBlueprintable, NotPlaceable, Transient)
class GENERALWORLDMAP_API UGWM_TestMapTileWidget : public UGWM_MapTileWidget
{
	GENERATED_BODY()

public:
	void InvokeNativeConstructForTest() { NativeConstruct(); }
	void InvokeNativeDestructForTest() { NativeDestruct(); }
	void InvokeNativeTickForTest(const FGeometry& MyGeometry, float InDeltaTime) { NativeTick(MyGeometry, InDeltaTime); }

	int32 InvokeNativePaintForTest(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const
	{
		return NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	}

	void SetFogAmountForTest(float InAmount)
	{
		CurrentFogAmount = InAmount;
		TargetFogAmount = InAmount;
	}

	void SetRegionTagForTest(FGameplayTag InTag)
	{
		RegionTag = InTag;
	}
};

/**
 * 自动化测试专用的世界地图控件子类（用于合法驱动受保护的 NativeConstruct / NativeDestruct）
 */
UCLASS(Hidden, NotBlueprintable, NotPlaceable, Transient)
class GENERALWORLDMAP_API UGWM_TestWorldMapWidget : public UGWM_WorldMapWidget
{
	GENERATED_BODY()

public:
	void InvokeNativeConstructForTest() { NativeConstruct(); }
	void InvokeNativeDestructForTest() { NativeDestruct(); }
};

/**
 * 自动化测试专用的玩家代理子类（用于统计主追踪 Server RPC 调用次数以验证防回环守卫）
 */
UCLASS(Hidden, NotBlueprintable, NotPlaceable, Transient)
class GENERALWORLDMAP_API UGWM_TestPlayerProxyComponent : public UGWM_MapPlayerProxyComponent
{
	GENERATED_BODY()

public:
	int32 SetPrimaryTargetRpcCount = 0;

	virtual void Server_SetPrimaryTargetId_Implementation(const FGWM_TrackableId& InTargetId) override
	{
		++SetPrimaryTargetRpcCount;
		Super::Server_SetPrimaryTargetId_Implementation(InTargetId);
	}
};

/**
 * 自动化测试专用的动态多播委托回调计数器
 */
UCLASS(Hidden, NotBlueprintable, NotPlaceable, Transient)
class GENERALWORLDMAP_API UGWM_TestDelegateSpy : public UObject
{
	GENERATED_BODY()

public:
	int32 TrackingSnapshotCount = 0;
	FGWM_TrackingSnapshot LastTrackingSnapshot;

	int32 TrackingStateChangeCount = 0;
	TArray<TPair<EGWM_TrackingTargetState, EGWM_TrackingTargetState>> StateTransitions;

	int32 PrimaryTargetChangeCount = 0;
	FGWM_TrackableId LastPrimaryTargetId;

	int32 RegionUnlockedCount = 0;
	UPROPERTY(meta = (Categories = "Map.Region"))
	FGameplayTag LastUnlockedRegion;

	int32 RegionsReplacedCount = 0;
	int32 QuestPOIDataUpdatedCount = 0;

	void ResetCounters()
	{
		TrackingSnapshotCount = 0;
		LastTrackingSnapshot = FGWM_TrackingSnapshot();
		TrackingStateChangeCount = 0;
		StateTransitions.Reset();
		PrimaryTargetChangeCount = 0;
		LastPrimaryTargetId = FGWM_TrackableId();
		RegionUnlockedCount = 0;
		LastUnlockedRegion = FGameplayTag();
		RegionsReplacedCount = 0;
		QuestPOIDataUpdatedCount = 0;
	}

	UFUNCTION()
	void HandleTrackingSnapshot(const FGWM_TrackingSnapshot& Snapshot)
	{
		++TrackingSnapshotCount;
		LastTrackingSnapshot = Snapshot;
	}

	UFUNCTION()
	void HandleTrackingStateChanged(EGWM_TrackingTargetState NewState, EGWM_TrackingTargetState OldState)
	{
		++TrackingStateChangeCount;
		StateTransitions.Emplace(OldState, NewState);
	}

	UFUNCTION()
	void HandlePrimaryTargetChanged(const FGWM_TrackableId& NewTargetId)
	{
		++PrimaryTargetChangeCount;
		LastPrimaryTargetId = NewTargetId;
	}

	UFUNCTION()
	void HandleRegionUnlocked(UPARAM(meta = (Categories = "Map.Region")) FGameplayTag RegionTag)
	{
		++RegionUnlockedCount;
		LastUnlockedRegion = RegionTag;
	}

	UFUNCTION()
	void HandleUnlockedRegionsReplaced()
	{
		++RegionsReplacedCount;
	}

	UFUNCTION()
	void HandleQuestPOIDataUpdated()
	{
		++QuestPOIDataUpdatedCount;
	}
};
