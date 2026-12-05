// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/GWM_MapData.h"
#include "Data/GWM_MapDataAsset.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "TimerManager.h"
#include "GWM_MapManagerSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPOIRegisteredSignature, class UGWM_MapPOIComponent*, POI);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPOIUnregisteredSignature, class UGWM_MapPOIComponent*, POI);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPOILocationChangedSignature, class UGWM_MapPOIComponent*, POI);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnRegionUnlockedSignature, FGameplayTag, RegionTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnUnlockedRegionsReplacedSignature);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnMapTileTexturesLoaded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMapDataAssetChangedSignature, class UGWM_MapDataAsset*, NewAsset);

/**
 * 
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_MapManagerSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
	
public:
	UPROPERTY(BlueprintAssignable, Category = "MapSystem|POI")
	FOnPOIRegisteredSignature OnPOIRegistered;

	UPROPERTY(BlueprintAssignable, Category = "MapSystem|POI")
	FOnPOIUnregisteredSignature OnPOIUnregistered;

	UPROPERTY(BlueprintAssignable, Category = "MapSystem|POI")
	FOnPOILocationChangedSignature OnPOILocationChanged;

	UPROPERTY(BlueprintAssignable, Category = "MapSystem|Region")
	FOnRegionUnlockedSignature OnRegionUnlocked;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRegionUnlockedNativeSignature, FGameplayTag);
	FOnRegionUnlockedNativeSignature OnRegionUnlockedNative;

	UPROPERTY(BlueprintAssignable, Category = "MapSystem|Region")
	FOnUnlockedRegionsReplacedSignature OnUnlockedRegionsReplaced;

	UPROPERTY(BlueprintAssignable, Category = "MapSystem|Tiles")
	FOnMapTileTexturesLoaded OnTileTexturesLoaded;

	UPROPERTY(BlueprintAssignable, Category = "MapSystem|Data")
	FOnMapDataAssetChangedSignature OnMapDataAssetChanged;

	DECLARE_MULTICAST_DELEGATE(FGWM_OnMapBoundsChanged);
	FGWM_OnMapBoundsChanged OnMapBoundsChanged;

protected:
	UPROPERTY()
	FGWM_MapBounds CurrentMapBounds;

	// 内存中的所有注册POI
	UPROPERTY(Transient)
	TMap<FGuid, TObjectPtr<UGWM_MapPOIComponent>> RegisteredPOIs;

	// 已解锁区域记录
	UPROPERTY(VisibleAnywhere, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	TSet<FGameplayTag> UnlockedRegions;

	// 数据资产配置 (可在蓝图子类或 GameInstance 中初始化)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Data")
	TObjectPtr<class UGWM_MapDataAsset> MapDataAsset;

	// 加载并强引用持有的默认迷雾材质，防止被引擎 GC 误回收
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> LoadedDefaultFogMaterial;

	// 切片纹理的 World 级运行时缓存
	UPROPERTY(Transient)
	TMap<FSoftObjectPath, TObjectPtr<UTexture2D>> LoadedTileTextures;

	TSharedPtr<struct FStreamableHandle> AsyncLoadHandle;

public:
	// --- 切片纹理异步流式与运行时缓存 (World 级生命周期托管) ---
	void RequestAsyncLoadTileTextures(TFunction<void()> OnComplete = nullptr);
	void PreloadTileTexturesForAsset(const UGWM_MapDataAsset* InAsset);
	UTexture2D* GetLoadedPlaceholderTexture(const TSoftObjectPtr<UTexture2D>& PlaceholderRef) const;

	UFUNCTION(BlueprintPure, Category = "MapSystem|Tiles")
	UTexture2D* GetLoadedTileTexture(const struct FGWM_MapTileConfig& TileConfig) const;

	UFUNCTION(BlueprintPure, Category = "MapSystem|Tiles")
	bool IsTileTextureLoaded(const struct FGWM_MapTileConfig& TileConfig) const;

	UFUNCTION(BlueprintPure, Category = "MapSystem|Tiles")
	bool AreAllTilesLoaded() const;
	// --- UWorldSubsystem ---
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// 设置当前地图的物理边界
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Projection")
	void SetMapBounds(const FGWM_MapBounds& InBounds);

	// 核心投影公式：3D 世界坐标 (XYZ) 转换为 2D 归一化坐标 (UV) [0.0 - 1.0]
	UFUNCTION(BlueprintPure, Category = "MapSystem|Projection")
	FVector2D ConvertWorldToNormalized2D(const FVector& WorldLocation) const;

	// 逆投影公式：2D 归一化坐标 (UV) 转换为 3D 世界坐标 (XYZ)
	UFUNCTION(BlueprintPure, Category = "MapSystem|Projection")
	FVector ConvertNormalized2DToWorld(const FVector2D& NormalizedUV, float WorldZ = 0.0f) const;

	UFUNCTION(BlueprintCallable, Category = "MapSystem|POI")
	EGWM_POIRegisterResult RegisterPOI(UGWM_MapPOIComponent* InPOI);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|POI")
	bool UnregisterPOI(UGWM_MapPOIComponent* InPOI);

	/** 按指定 GUID 注销 POI（用于 StablePOIId 变更时精准移除旧索引键） */
	bool UnregisterPOIById(const FGuid& InStableId, UGWM_MapPOIComponent* ExpectedPOI = nullptr);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|POI")
	void NotifyPOILocationChanged(UGWM_MapPOIComponent* InPOI);

	UFUNCTION(BlueprintPure, Category = "MapSystem|POI")
	UGWM_MapPOIComponent* FindPOIByStableId(const FGuid& InStableId) const;

	UFUNCTION(BlueprintPure, Category = "MapSystem|POI")
	TArray<UGWM_MapPOIComponent*> GetAllRegisteredPOIs() const;

	const TArray<TWeakObjectPtr<UGWM_MapPOIComponent>>& GetRegisteredPOICache() const;

	/**
	 * 请求快速传送至指定 POI
	 * @param PC 触发传送的玩家控制器
	 * @param StablePOIId 目标 POI 的全局稳定 GUID
	 * @return 是否成功触发传送（需满足存在性、bCanFastTravel 为 true、迷雾已解锁）
	 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|FastTravel")
	bool RequestFastTravelToPOI(APlayerController* PC, const FGuid& StablePOIId);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	void UnlockRegion(UPARAM(meta = (Categories = "Map.Region")) FGameplayTag RegionTag);

	UFUNCTION(BlueprintPure, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	bool IsRegionUnlocked(UPARAM(meta = (Categories = "Map.Region")) FGameplayTag RegionTag) const;

	/** 分屏友好的按控制器迷雾查询（单本地玩家时等价于 IsRegionUnlocked） */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	bool IsRegionUnlockedForPlayer(const APlayerController* PC, UPARAM(meta = (Categories = "Map.Region")) FGameplayTag RegionTag) const;

	UFUNCTION(BlueprintPure, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	TArray<FGameplayTag> GetUnlockedRegionsSnapshot() const;

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	void ReplaceUnlockedRegions(UPARAM(meta = (Categories = "Map.Region")) const TArray<FGameplayTag>& InUnlockedRegions);

	bool SyncUnlockedRegionsFromProxy(const UGWM_MapPlayerProxyComponent* PlayerProxy);
	bool ReplaceUnlockedRegionsFromProxy(const UGWM_MapPlayerProxyComponent* PlayerProxy, bool bRequireLocalPlayer = true, bool bBroadcastNewlyUnlocked = true);

	/**
	 * 判断给定 Proxy 的 Owner（PlayerState 或 Pawn）是否由本地 PlayerController 控制。
	 * 
	 * 这是 #3 的修复关键：直接用 PC->IsLocalController() 判断归属，
	 * 不依赖 GetLocalPlayerProxy() 可能尚未注册的结果，避免远端 Proxy 提前 BeginPlay 时
	 * 把别人的 UnlockedRegions 灌进本地缓存。
	 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Proxy")
	bool IsProxyLocalPlayer(const UGWM_MapPlayerProxyComponent* PlayerProxy) const;

	UFUNCTION(BlueprintPure, Category = "MapSystem|Data")
	UGWM_MapDataAsset* GetMapDataAsset() const { return MapDataAsset; }

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Data")
	void SetMapDataAsset(UGWM_MapDataAsset* InAsset);

	UFUNCTION(BlueprintPure, Category = "MapSystem|Material")
	UMaterialInterface* GetDefaultFogMaterial() const { return LoadedDefaultFogMaterial; }

	UFUNCTION(BlueprintPure, Category = "MapSystem|POI")
	bool FindBakedPOIByStableId(const FGuid& StablePOIId, struct FGWM_BakedPOIEntry& OutBakedEntry) const;

	UFUNCTION(BlueprintPure, Category = "MapSystem|POI")
	const TArray<struct FGWM_BakedPOIEntry>& GetBakedStaticPOIs() const;
	// ==================== Player Proxies & Custom Markers ====================
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Proxy")
	void RegisterPlayerProxy(class UGWM_MapPlayerProxyComponent* InProxy);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Proxy")
	void UnregisterPlayerProxy(class UGWM_MapPlayerProxyComponent* InProxy);

	UFUNCTION(BlueprintPure, Category = "MapSystem|Proxy")
	TArray<class UGWM_MapPlayerProxyComponent*> GetAllPlayerProxies() const;

	const TArray<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>>& GetPlayerProxyCache() const;

	UFUNCTION(BlueprintCallable, Category = "MapSystem|CustomMarker")
	TArray<struct FGWM_CustomMarker> GetAllVisibleCustomMarkers() const;

	const TArray<FGWM_CustomMarker>& GetVisibleCustomMarkerCache() const;
	void MarkCustomMarkerCacheDirty();

	UFUNCTION(BlueprintCallable, Category = "MapSystem|CustomMarker")
	void HideCustomMarkerLocally(FGuid MarkerID);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|CustomMarker")
	bool ToggleCustomMarkerDimmedLocally(FGuid MarkerID);

	UFUNCTION(BlueprintPure, Category = "MapSystem|CustomMarker")
	bool IsCustomMarkerDimmedLocally(FGuid MarkerID) const;

	UFUNCTION(BlueprintPure, Category = "MapSystem|CustomMarker")
	class UGWM_MapPlayerProxyComponent* GetLocalPlayerProxy() const;

	/** 按指定本地 PlayerController 查询对应的玩家代理（支持分屏） */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Proxy")
	class UGWM_MapPlayerProxyComponent* GetLocalPlayerProxyForController(const APlayerController* PC) const;

	UGWM_MapPOIComponent* FindFastTravelPOINearLocation(const FVector& WorldLocation, float Radius) const;
	bool FindBakedPOINearLocation(const FVector& WorldLocation, float Radius, FGWM_BakedPOIEntry& OutBakedEntry) const;

protected:
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UGWM_MapPlayerProxyComponent>> RegisteredPlayerProxies;

	mutable TSet<FGuid> LocalHiddenMarkers;
	mutable TSet<FGuid> LocalDimmedMarkers;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_MapManagerSubsystemSyncRegionsTest;
	friend class FGWM_MapManagerSubsystemMapSettingsTest;
	friend class FGWM_MapManagerSubsystemSyncRegionsRetryTest;
	friend class FGWM_MapManagerSubsystemStablePOITest;
#endif

private:
	struct FPendingSyncEntry
	{
		int32 RemainingRetries = 0;
		bool bPendingBroadcastNewlyUnlocked = false;
	};

	bool IsDedicatedServerWorld() const;
	void HandleActiveConfigChanged();
	void AddUnlockedRegionToLocalCache(FGameplayTag RegionTag);
	void ApplyUnlockedRegionsFromProxy(const UGWM_MapPlayerProxyComponent* PlayerProxy, bool bBroadcastNewlyUnlocked = true);
	void RebuildRegisteredPOICache() const;
	void RebuildPlayerProxyCache() const;
	void RebuildVisibleCustomMarkerCache() const;

	mutable bool bRegisteredPOICacheDirty = true;
	mutable bool bPlayerProxyCacheDirty = true;
	mutable bool bVisibleCustomMarkerCacheDirty = true;
	mutable TArray<TWeakObjectPtr<UGWM_MapPOIComponent>> CachedRegisteredPOIs;
	mutable TArray<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>> CachedPlayerProxies;
	mutable TArray<FGWM_CustomMarker> CachedVisibleCustomMarkers;

	// 分屏下按 ULocalPlayer 隔离本地迷雾缓存，防止 P2 同步覆写 P1
	TMap<TWeakObjectPtr<class ULocalPlayer>, TSet<FGameplayTag>> PerLocalPlayerUnlockedRegions;

	TWeakObjectPtr<UGWM_MapDataAsset> AsyncLoadTargetAsset;
	TArray<TFunction<void()>> PendingTileLoadCallbacks;
	FDelegateHandle ConfigChangedHandle;

	TMap<TWeakObjectPtr<class UGWM_MapPlayerProxyComponent>, FPendingSyncEntry> PendingSyncProxies;
	FTimerHandle RetryTimerHandle;

	void StartRetryTimer();
	void StopRetryTimer();
	void RetryPendingSyncs();
};
