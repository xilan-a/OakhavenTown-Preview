// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "GWM_MapPOIComponent.generated.h"


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class GENERALWORLDMAP_API UGWM_MapPOIComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	UGWM_MapPOIComponent();

	// 设计时稳定标识符（在关卡加载、网络重连、存档恢复中保持不变）。若未在编辑器显式设置，将在首次生成时自动指定或派生。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_StablePOIId, Category = "MapSystem|POI")
	FGuid StablePOIId;

	// 获取稳定唯一标识符
	UFUNCTION(BlueprintPure, Category = "MapSystem|POI")
	FGuid GetStablePOIId() const;

	// 当网络同步或运行时调整 StablePOIId 后，刷新在 MapManagerSubsystem 中的注册索引
	UFUNCTION(BlueprintCallable, Category = "MapSystem|POI")
	void RefreshRegistration();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// 语义化标签（如：Map.POI.Merchant, Map.POI.Quest）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (Categories = "Map.POI"))
	FGameplayTag POIType;

	// 该 POI 所属的区域标签（用于战争迷雾）。如果为空，则默认一直显示。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (Categories = "Map.Region"))
	FGameplayTag RegionTag;

	// 针对KCD2风格的地点文本标明
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	FText LocationName;

	// 是否为静态POI。如果为true，地图UI仅在初始化时计算一次坐标，避免每帧重复计算的性能开销
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bIsStatic = true;

	// 动态POI的刷新频率 (秒)。数值越小，雷达刷新越平滑
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (EditCondition = "!bIsStatic"))
	float TrackingUpdateRate = 0.1f;

	// 是否允许快速传送 (Fast Travel)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bCanFastTravel = false;

	// 快速传送时的安全落地点三维偏移量
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	FVector TeleportOffset = FVector(0.0f, 0.0f, 100.0f);

	// 是否允许被追踪系统设为主追踪目标
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bCanTrack = true;

	// 是否允许在小地图上显示
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bShowOnMiniMap = true;

	// 未解锁区域时是否依然在地图上可见（例如主城、避难所等常显地标）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bShowWhenUnrevealed = false;

	// 判定为到达该 POI 的距离半径 (厘米)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	float ArrivalRadius = 500.0f;

	// 渲染或图例优先级，数值越大越靠上层显示
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	int32 DisplayPriority = 0;

	// 最小可见缩放层级（<=0 表示不设下限）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "5.0"))
	float MinVisibleZoom = 0.0f;

	// 最大可见缩放层级（<=0 表示不设上限）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "5.0"))
	float MaxVisibleZoom = 0.0f;

	// 检查当前缩放层级是否在可见范围内（<=0 表示不设限制）
	UFUNCTION(BlueprintPure, Category = "MapSystem|POI")
	bool IsZoomVisible(float CurrentZoom) const;

	// 缓存的 2D 归一化坐标 (UV) [0.0 - 1.0]
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem|POI")
	FVector2D CachedNormalized2D = FVector2D(0.5f, 0.5f);

	// 动态获取当前的3D世界坐标
	UFUNCTION(BlueprintPure, Category = "MapSystem|POI")
	virtual FVector GetWorldLocation() const;

	UFUNCTION(BlueprintCallable, Category = "MapSystem|POI")
	void UpdateCachedLocation();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnRep_StablePOIId();

#if WITH_EDITOR
	virtual void PostLoad() override;
	virtual void OnRegister() override;
	virtual void PostDuplicate(bool bDuplicateForPIE) override;
#endif

private:
	void UpdateDynamicTrackingTimer();
	void HandleActiveConfigChanged();

	FTimerHandle TrackingTimerHandle;
	FDelegateHandle ConfigChangedHandle;

	// 标记是否已成功向 Subsystem 注册，防止重复 BeginPlay 产生重复条目
	bool bIsRegisteredWithSubsystem = false;

	// 记录上次注册到 Subsystem 时使用的 GUID，确保 StablePOIId 变更时先按旧 Key 注销
	FGuid LastRegisteredStablePOIId;
};
