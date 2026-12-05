// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "Types/GWM_MapData.h"
#include "GWM_WorldMapWidget.generated.h"

class URetainerBox;

/**
 * World Map Base Widget
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_WorldMapWidget : public UUserWidget
{
	GENERATED_BODY()
	
public:
	UGWM_WorldMapWidget(const FObjectInitializer& ObjectInitializer);

	// --- 外部控制接口 ---
	UFUNCTION(BlueprintCallable, Category = "MapSystem|View")
	void SetZoom(float NewZoom, bool bInstant = false);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|View")
	void FocusOnLocation(const FVector2D& NormalizedLocation, bool bInstant = false);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|View")
	void FocusOnPlayer(bool bInstant = false);

	// --- 动态不规则切片加载 (Irregular Tiles) ---
	
	// 在地图构造时调用，用于获取所有需要生成的地图切片并派发蓝图事件
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tiles")
	void InitializeMapTiles();

	// 辅助数学工具：根据传入的单个切片配置，结合全局的 MapBounds，计算出它在 UI (CanvasPanel) 上的像素坐标和大小
	UFUNCTION(BlueprintPure, Category = "MapSystem|Tiles")
	void GetTileUIPlacement(const FGWM_MapTileConfig& TileConfig, FVector2D& OutPosition, FVector2D& OutSize) const;

	// --- 玩家自定义标记事件 ---
	UFUNCTION(BlueprintCallable, Category = "MapSystem|CustomMarker")
	void DismissMarkerMenu();

	// --- 快速传送事件 (Fast Travel) ---
	// 当玩家左键点击允许快速传送的 POI 时触发，可以在蓝图中实现关闭地图 UI、播放渐变动画等逻辑
	UFUNCTION(BlueprintImplementableEvent, Category = "MapSystem|Interaction")
	void OnFastTravelTriggered(class UGWM_MapPOIComponent* DestinationPOI);

	UFUNCTION(BlueprintImplementableEvent, Category = "MapSystem|Interaction")
	void OnFastTravelTriggeredByLocation(UPARAM(meta = (Categories = "Map.POI")) FGameplayTag DestinationPOITag, FVector DestinationLocation);

	UFUNCTION(BlueprintImplementableEvent, Category = "MapSystem|FastTravel")
	void OnFastTravelFailed(UPARAM(meta = (Categories = "Map.POI")) FGameplayTag DestinationPOITag, FVector DestinationLocation, FGuid DestinationStablePOIId);

	UFUNCTION()
	void HandleFastTravelResult(bool bSuccess, UPARAM(meta = (Categories = "Map.POI")) FGameplayTag DestinationPOITag, FVector_NetQuantize DestinationLocation, FGuid DestinationStablePOIId);

protected:
	// --- 自定义标记菜单 (Marker Menu) ---
	UPROPERTY(EditDefaultsOnly, Category = "MapSystem|CustomMarker")
	TSubclassOf<class UGWM_MarkerMenuWidget> MarkerMenuClass;

	UPROPERTY(Transient)
	TObjectPtr<class UGWM_MarkerMenuWidget> MarkerMenuInstance;

	// --- UUserWidget 核心重写 ---
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

protected:
	// --- 追踪与边界高级表现 (3A Level Enhancement) ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Tracking")
	FLinearColor PrimaryTrackingRingColor = FLinearColor(0.2f, 0.85f, 1.0f, 0.9f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Tracking")
	float TrackingRingPulseSpeed = 3.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|View")
	bool bClampPanToViewportBounds = true;

	// --- 强制绑定的蓝图组件 ---
	// 蓝图中必须存在名称完全一致的 RetainerBox 控件，否则无法编译/运行。
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<URetainerBox> MapRetainerBox;

	// 用于挂载所有地图切片的底层画布
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<class UCanvasPanel> CanvasPanel_Root;

	// 生成的切片类
	UPROPERTY(EditDefaultsOnly, Category = "MapSystem|Tiles")
	TSubclassOf<class UGWM_MapTileWidget> MapTileClass;

	UPROPERTY(Transient)
	TArray<TObjectPtr<class UGWM_MapTileWidget>> GeneratedTileWidgets;

	// --- 新增 UI 组件 ---
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<class UProgressBar> ProgressBar_Zoom;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<class UVerticalBox> LegendContainer;

	// 用于大地图显示玩家当前位置和朝向的箭头图标
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<class UWidget> PlayerArrowWidget;

	// 生成的图例项类
	UPROPERTY(EditDefaultsOnly, Category = "MapSystem|Legend")
	TSubclassOf<class UGWM_LegendWidget> LegendItemClass;

	// --- 拖拽平移状态 (Drag State) ---
	bool bIsDragging = false;
	bool bIsLeftMousePressed = false;
	bool bIsMiddleMousePressed = false;
	FVector2D LastMousePosition;
	FVector2D LeftMousePressedPosition;

	// 地图基础尺寸 (用于将屏幕像素Delta转换为归一化UV Delta)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|View")
	FVector2D BaseMapSize = FVector2D(2048.f, 2048.f);

	// --- 交互配置 (Interaction Settings) ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|CustomMarker")
	float CustomMarkerHitThreshold = 20.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Interaction")
	float POIHitThreshold = 25.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Interaction", meta = (ClampMin = "1.0"))
	float FastTravelResultLookupRadius = 300.0f;

	TWeakObjectPtr<class UGWM_MapPOIComponent> HoveredFastTravelPOI;
	TWeakObjectPtr<class UGWM_MapPlayerProxyComponent> BoundFastTravelProxy;

	bool bIsRightMousePressed = false;
	FVector2D RightMousePressedPosition;

	// 是否启用语义缩放过滤（由控制台或调用端动态开关）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Zoom")
	bool bEnableSemanticZoom = true;

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Zoom")
	void SetEnableSemanticZoom(bool bEnable)
	{
		bEnableSemanticZoom = bEnable;
		bClustersDirty = true;
	}

	// --- 聚类算法配置 (Spatial Clustering) ---
	// 两个 POI 图标在屏幕像素上的最小距离，低于此距离则聚类合并
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Clustering")
	float ClusterDistanceThreshold = 30.0f;

	// 默认的静态 POI 图标尺寸
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	FVector2D POIIconSize = FVector2D(32.f, 32.f);

	// 玩家自定义标记图标尺寸
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	FVector2D CustomMarkerIconSize = FVector2D(28.f, 28.f);

	// 是否使用控件自身配置的 POIIconSize / CustomMarkerIconSize 覆盖 DataAsset 中的图标尺寸
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	bool bOverrideDataAssetIconSize = false;

	// 聚类(群组)图标的尺寸
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	FVector2D ClusterIconSize = FVector2D(48.f, 48.f);

	// --- 绘制资源 (Brushes & Fonts) ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	FSlateBrush DefaultPOIBrush;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	FSlateBrush ClusterPOIBrush;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	FSlateFontInfo ClusterTextFont;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	FSlateFontInfo LocationNameFont;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	FLinearColor LocationNameColor = FLinearColor::White;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	FLinearColor LocationNameBackgroundColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.65f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint", meta = (ClampMin = "0.0"))
	float LocationNameVerticalOffset = 4.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Paint")
	bool bShowLocationNames = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Interaction", meta = (ClampMin = "1.0"))
	float FastTravelHoverScale = 1.25f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Interaction")
	FLinearColor FastTravelHoverColor = FLinearColor(1.0f, 0.82f, 0.25f, 1.0f);

	// --- 任务追踪 POI 配置 (Quest Tracking) ---
	
	// 任务追踪图标 Brush (统一图标，不同颜色区分任务)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	FSlateBrush QuestPOIBrush;

	// 任务追踪图标尺寸
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	FVector2D QuestPOIIconSize = FVector2D(36.f, 36.f);

	// 任务编号字体
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	FSlateFontInfo QuestNumberFont;

	// 任务编号文字颜色
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	FLinearColor QuestNumberTextColor = FLinearColor::White;

	// --- 缩放配置 (Zoom Settings) ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|View")
	float MinZoom = 0.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|View")
	float MaxZoom = 5.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|View")
	float DefaultZoom = 2.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|View")
	float ZoomStep = 0.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|View")
	float ZoomInterpSpeed = 10.0f;

	// --- 平移配置 (Pan Settings) ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|View")
	float PanInterpSpeed = 10.0f;

	// --- 当前运行时视角状态 ---
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem|View")
	float CurrentZoom = 1.0f;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem|View")
	float TargetZoom = 1.0f;

	// 0.0 - 1.0 范围内的归一化地图中心坐标
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem|View")
	FVector2D CurrentPan = FVector2D(0.5f, 0.5f);
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem|View")
	FVector2D TargetPan = FVector2D(0.5f, 0.5f);

public:
	// --- 图例交互式过滤 (Interactive Legend Filter) ---
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Legend")
	void SetPOITypeFiltered(UPARAM(meta = (Categories = "Map.POI")) FGameplayTag POITag, bool bFiltered);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Legend")
	void TogglePOITypeFilter(UPARAM(meta = (Categories = "Map.POI")) FGameplayTag POITag);

	UFUNCTION(BlueprintPure, Category = "MapSystem|Legend")
	bool IsPOITypeFiltered(UPARAM(meta = (Categories = "Map.POI")) FGameplayTag POITag) const;

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Legend")
	void ClearPOIFilters();

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Interaction")
	bool bShowHoverTooltip = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Interaction")
	FSlateFontInfo TooltipFont;

	// --- 聚类缓存 (Clustering Cache) ---
	struct FMapClusterNode
	{
		FVector2D ScreenPosition = FVector2D::ZeroVector;
		int32 Count = 0;
		FGameplayTag FirstPOITag;
		TWeakObjectPtr<class UGWM_MapPOIComponent> FirstPOI;
		FGuid StablePOIId;
		FText LocationName;
		bool bCanFastTravel = false;
		bool bNeverCluster = false;
		int32 MaxPriority = 0;

		FVector2D CachedIconSize = FVector2D(32.f, 32.f);
		FLinearColor CachedIconColor = FLinearColor::White;
		FString CachedLocationString;
		FVector2D CachedLocationTextSize = FVector2D::ZeroVector;
		FString CachedClusterCountString;
		FVector2D CachedClusterCountTextSize = FVector2D::ZeroVector;
		bool bSuppressDenseLowPriorityLabel = false;
		TArray<FGuid, TInlineAllocator<4>> MemberStableIds;
		TArray<FGameplayTag, TInlineAllocator<4>> MemberPOITags;
	};

	enum class EMapHitKind : uint8
	{
		None,
		Quest,
		CustomMarker,
		SinglePOI,
		MultiCluster
	};

	struct FMapHitResult
	{
		EMapHitKind Kind = EMapHitKind::None;
		int32 ClusterIndex = INDEX_NONE;
		FGuid StableId;
		FGameplayTag SemanticTag;
		FText Title;
		FText Subtitle;
		FVector2D ScreenPos = FVector2D::ZeroVector;
		bool bCanFastTravel = false;
	};

	bool bIsZoomInterping = false;
	FVector2D ZoomAnchorMouseUV = FVector2D::ZeroVector;
	FVector2D ZoomAnchorLocalPos = FVector2D::ZeroVector;

	mutable TArray<FMapClusterNode> CachedClusters;
	mutable TArray<int32> CachedClusterDrawOrder;
	mutable bool bClustersDirty = true;
	mutable bool bWasUnclusteredAtMaxZoom = false;
	mutable FVector2D CachedPan;
	mutable float CachedZoom = 1.0f;
	mutable FVector2D CachedLocalSize;
	mutable TMap<FGWM_TextMeasureKey, FVector2D> LocationTextSizeCache;
	mutable TMap<FGWM_TextMeasureKey, FVector2D> ClusterTextSizeCache;
	mutable TMap<FGWM_TextMeasureKey, FVector2D> QuestNumberTextSizeCache;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "MapSystem|Legend", meta = (Categories = "Map.POI"))
	TSet<FGameplayTag> FilteredPOITags;

	FGuid HoveredFastTravelStableId;
	FGuid HoveredSinglePOIStableId;
	FGameplayTag HoveredSinglePOITag;
	FText HoveredSinglePOIName;
	bool bHoveredSinglePOICanFastTravel = false;
	FVector2D HoveredSinglePOIScreenPos = FVector2D::ZeroVector;

	FGuid HoveredMarkerId;
	FGameplayTag HoveredMarkerTag;
	FVector2D HoveredMarkerScreenPos = FVector2D::ZeroVector;

	FGameplayTag HoveredQuestTag;
	FText HoveredQuestTitle;
	FText HoveredQuestObjective;
	FVector2D HoveredQuestScreenPos = FVector2D::ZeroVector;

	FVector2D MeasureCachedText(const FString& Text, const FSlateFontInfo& Font, TMap<FGWM_TextMeasureKey, FVector2D>& Cache) const;

	UFUNCTION()
	void OnPOICacheChanged(class UGWM_MapPOIComponent* POI);

	UFUNCTION()
	void OnRegionUnlockedHandler(UPARAM(meta = (Categories = "Map.Region")) FGameplayTag RegionTag);

	UFUNCTION()
	void OnUnlockedRegionsReplacedHandler();

	UFUNCTION()
	void HandleTileTexturesLoaded();

	UFUNCTION()
	void HandleMapDataAssetChanged(class UGWM_MapDataAsset* NewAsset);

	UFUNCTION()
	void HandleWidgetVisibilityChanged(ESlateVisibility InVisibility);

	UFUNCTION()
	void OnLegendFilterToggledHandler(UPARAM(meta = (Categories = "Map.POI")) FGameplayTag POITag, bool bVisible);

	void HandleActiveConfigChanged();
	void HandleMapBoundsChanged();
	void HandleMarkerMenuClosed();

	void SyncBrushesFromDataAsset(const class UGWM_MapDataAsset* DataAsset);
	void RebuildLegendWidgets(const class UGWM_MapDataAsset* DataAsset);
	void UnbindAndClearLegendWidgets();
	void SyncLegendWidgetsFilterVisuals();
	void EnsureFastTravelProxyBound();
	void ResetMouseInteractionState();
	void ClearHoverState();
	void RequestMapRetainerRender();

	void ComputeOverlayPanelRects(
		const FGeometry& WidgetGeometry,
		bool bPreferPaintGeometry,
		FSlateRect& OutLegendRect,
		bool& bOutHasLegendRect,
		FSlateRect& OutZoomRect,
		bool& bOutHasZoomRect) const;

	bool IsUnderOverlayPanelRects(
		const FVector2D& Center,
		const FVector2D& Size,
		const FSlateRect& LegendRect,
		bool bHasLegendRect,
		const FSlateRect& ZoomRect,
		bool bHasZoomRect) const;

	FMapHitResult ResolveTopHitAtLocalPosition(const FGeometry& InGeometry, const FVector2D& LocalMousePos) const;
	bool IsCustomMarkerOwnedByLocalPlayer(const class UGWM_MapPlayerProxyComponent* LocalProxy, const FGuid& MarkerID) const;

	/** 重建 POI 空间哈希聚类数据 */
	void RebuildClusters(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect) const;

private:
	FDelegateHandle ActiveConfigChangedHandle;
	FDelegateHandle MapBoundsChangedHandle;
	FDelegateHandle MarkerMenuClosedHandle;

	FVector2D LastRenderedPan = FVector2D(-1.0f, -1.0f);
	float LastRenderedZoom = -1.0f;
	FVector2D LastRenderedLocalSize = FVector2D::ZeroVector;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_WorldMapWidgetPOITypeFilterHierarchyTest;
	friend class FGWM_WorldMapWidgetDestructDelegateCleanupTest;
	friend class FGWM_POIClusteringMultiMapTest;
	friend class FGWM_WidgetNativePaintSafetyTest;
	friend class FGWM_SettingsFeatureTogglesFullChainTest;
#endif
};
