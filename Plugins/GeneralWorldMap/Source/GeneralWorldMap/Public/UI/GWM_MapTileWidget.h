// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "Types/GWM_MapData.h"
#include "GWM_MapTileWidget.generated.h"

class UImage;
class UMaterialInstanceDynamic;
class UMaterialInterface;
struct FStreamableHandle;

/**
 * 负责单个地图切片的渲染和战争迷雾(按区域)解锁的逻辑
 */
UCLASS(Abstract, Blueprintable)
class GENERALWORLDMAP_API UGWM_MapTileWidget : public UUserWidget
{
	GENERATED_BODY()
	
public:
	UGWM_MapTileWidget(const FObjectInitializer& ObjectInitializer);

	// 从外部初始化这个 Tile 的配置
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tile")
	void InitializeTile(const FGWM_MapTileConfig& InConfig);

	UFUNCTION(BlueprintPure, Category = "MapSystem|Tile")
	bool IsFogAnimating() const { return bFogAnimationActive; }

	UFUNCTION(BlueprintPure, Category = "MapSystem|Tile")
	float GetCurrentFogAmount() const { return CurrentFogAmount; }

	UFUNCTION(BlueprintPure, Category = "MapSystem|Tile", meta = (Categories = "Map.Region"))
	FGameplayTag GetRegionTag() const { return RegionTag; }

	const FGWM_MapTileConfig& GetTileConfig() const { return CachedTileConfig; }

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tile")
	void RefreshFogState(bool bInstant = false);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tile")
	void RefreshTileTexture();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	// 回调函数：当某个区域被解锁时触发
	UFUNCTION()
	void HandleRegionUnlocked(UPARAM(meta = (Categories = "Map.Region")) FGameplayTag UnlockedRegionTag);

	UFUNCTION()
	void HandleUnlockedRegionsReplaced();

	void HandleActiveConfigChanged();

	// 触发蓝图事件，允许蓝图层播放动画或特效
	UFUNCTION(BlueprintImplementableEvent, Category = "MapSystem|Tile")
	void OnTileUnlocked();

	void ApplyTileMaterial();
	void ApplyFogVisuals();
	void EnsureFogLabelCache() const;

	FGWM_MapTileConfig CachedTileConfig;

protected:
	// 绑定的 UI 控件：必须在蓝图中存在同名 Image
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<UImage> TileImage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Material")
	TObjectPtr<UMaterialInterface> TileMaterial;

	// 当前图块所属的区域标签
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem|State", meta = (Categories = "Map.Region"))
	FGameplayTag RegionTag;

	// 控制战争迷雾的平滑过渡参数
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Settings")
	float FogFadeSpeed = 2.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Settings", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LockedFogAmount = 1.0f;

	// 当前的战争迷雾浓度：1=全黑/未探索，0=已探索
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem|State")
	float CurrentFogAmount = 1.0f;
	
	float TargetFogAmount = 1.0f;
	
	// 材质动态实例缓存，用于高效修改参数
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TileMaterialDynamic;

	bool bFogAnimationActive = false;

private:
	FDelegateHandle ActiveConfigChangedHandle;
	TSharedPtr<FStreamableHandle> FogMaterialLoadHandle;

	mutable FString CachedFogLabel;
	mutable FVector2D CachedFogLabelSize = FVector2D(220.0f, 22.0f);
	mutable bool bFogLabelCacheDirty = true;
	mutable bool bFogLabelMeasuredWithRenderer = false;
};
