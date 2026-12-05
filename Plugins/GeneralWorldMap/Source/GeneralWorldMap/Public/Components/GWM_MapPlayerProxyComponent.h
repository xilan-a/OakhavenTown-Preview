// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Engine/NetSerialization.h"
#include "Components/GWM_MapPOIComponent.h"
#include "GameplayTagContainer.h"
#include "SaveGame/GWM_MapSaveData.h"
#include "GWM_MapPlayerProxyComponent.generated.h"

class APawn;
class ACharacter;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnFastTravelResult, bool, bSuccess, FGameplayTag, DestinationPOITag, FVector_NetQuantize, DestinationLocation, FGuid, DestinationStablePOIId);

/**
 * #6 修复：当前本地玩家的某个区域被解锁时投递——客户端靠 OnRep_ReplicatedUnlockedRegions / OnRep_UnlockedRegions 驱动，
 * 服务端靠 UnlockRegionForOwner 驱动。新增的代理快速给 UI / 音效提示订阅本玩家的区域发现事件。
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnRegionUnlockedForOwner, FGameplayTag, RegionTag);

/**
 * 原子化复制的迷雾区域解锁状态包（COND_OwnerOnly），单属性打包 Regions + Epoch + bSilentSync + SyncSerial，
 * 消除多属性 OnRep 乱序、同包双触发与重连误播 N 次发现动画的问题。
 */
USTRUCT()
struct GENERALWORLDMAP_API FGWM_ReplicatedUnlockedRegions
{
	GENERATED_BODY()

	UPROPERTY(meta = (Categories = "Map.Region"))
	TArray<FGameplayTag> Regions;

	UPROPERTY()
	uint32 SyncSerial = 0;

	UPROPERTY()
	uint8 Epoch = 0;

	UPROPERTY()
	bool bSilentSync = true;
};

USTRUCT(BlueprintType)
struct FGWM_CustomMarker
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|CustomMarker")
	FGuid MarkerID;

	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|CustomMarker")
	FVector2D Normalized2D;

	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|CustomMarker", meta = (Categories = "Map.POI"))
	FGameplayTag IconTag;

	/**
	 * 标记归属玩家的稳定持久化 ID（FName）。
	 * 取自创建者的 GetResolvedPlayerPersistentId()，即 PersistentPlayerId 优先 / 否则
	 * 退化为 PlayerState->GetPlayerName()。这与存档 PlayerPersistentId 同源，
	 * 跨重连/读档比 int32 PlayerId 稳定，自己的标记跨会话也能被识别为「自己的」并可删除。
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|CustomMarker")
	FName OwnerPersistentId;

	FGWM_CustomMarker()
		: MarkerID()
		, Normalized2D(FVector2D::ZeroVector)
		, OwnerPersistentId(NAME_None)
	{}
};

/**
 * 玩家状态的地图代理组件。
 * 突破 Subsystem 和 UI 无法复制的限制，将此组件挂载到 PlayerState 上，
 * 由服务器负责更新坐标，客户端接收后由 ViewModel 平滑插值。
 */
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class GENERALWORLDMAP_API UGWM_MapPlayerProxyComponent : public UGWM_MapPOIComponent
{
	GENERATED_BODY()

public:	
	UGWM_MapPlayerProxyComponent();

	// 显式持久化 ID。如果为 None，将自动从 PlayerState 的名称推导。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "MapSystem|SaveGame")
	FName PersistentPlayerId;

	// 是否为模拟/展示 Bot 代理（用于替代字符串硬编码，结合 PlayerState->IsABot() 统一判定）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "MapSystem|Identity")
	bool bIsSimulatedBotProxy = false;

	/** 判断此代理是否代表 Bot / 模拟队友（综合 bIsSimulatedBotProxy 与 PlayerState->IsABot()） */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Identity")
	bool IsBotProxy() const;

	/** 从当前组件状态捕获存档数据 */
	FGWM_PlayerMapSaveData CaptureMapSaveData() const;

	/** 从存档数据恢复组件状态 */
	bool ApplyMapSaveData(const FGWM_PlayerMapSaveData& SaveData);

	/** 获取解析后的持久化 ID（优先使用显式 ID，否则从 PlayerState 推导） */
	UFUNCTION(BlueprintPure, Category = "MapSystem|SaveGame")
	FName GetResolvedPlayerPersistentId() const;

	/** 是否设置了显式持久化 ID */
	bool HasExplicitPersistentId() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:	
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual FVector GetWorldLocation() const override;

	// 从服务器同步过来的目标 3D 坐标
	UPROPERTY(ReplicatedUsing = OnRep_TargetLocation, Transient, BlueprintReadOnly, Category = "MapSystem|Network")
	FVector_NetQuantize TargetLocation;

	// 网络同步的朝向角（面向所有端同步，保证队友在小地图/大地图上朝向正确）
	UPROPERTY(Replicated, Transient, BlueprintReadOnly, Category = "MapSystem|Network")
	float TargetYaw = 0.0f;

	// 客户端平滑插值显示的归一化 2D 坐标（消除 5Hz 跳变）
	UPROPERTY(Transient, BlueprintReadOnly, Category = "MapSystem|Location")
	FVector2D CurrentDisplayUV = FVector2D::ZeroVector;

	UFUNCTION(BlueprintPure, Category = "MapSystem|Location")
	FVector2D GetDisplayNormalized2D() const { return bHasDisplayUV ? CurrentDisplayUV : CachedNormalized2D; }

	// 客户端平滑插值显示的朝向角（消除 5Hz 跳变与转向阶跃感）
	UPROPERTY(Transient, BlueprintReadOnly, Category = "MapSystem|Location")
	float CurrentDisplayYaw = 0.0f;

	UFUNCTION(BlueprintPure, Category = "MapSystem|Location")
	float GetDisplayYaw() const { return CurrentDisplayYaw; }

	// 同步的玩家自定义标记（设计上对所有玩家可见，其他玩家本地隐藏不能删除）
	UPROPERTY(ReplicatedUsing = OnRep_CustomMarkers, Transient, BlueprintReadOnly, Category = "MapSystem|CustomMarker")
	TArray<FGWM_CustomMarker> CustomMarkers;

	/**
	 * 原子化复制的已解锁区域状态包（COND_OwnerOnly），声明在 UnlockedRegions 之前确保单包内优先原子落地。
	 */
	UPROPERTY(ReplicatedUsing = OnRep_ReplicatedUnlockedRegions, Transient)
	FGWM_ReplicatedUnlockedRegions ReplicatedUnlockedRegionsState;

	/**
	 * 已解锁区域。私有数据，按 owner-only 复制（COND_OwnerOnly），
	 * 其他玩家在客户端上只能看到默认空集合，不会泄漏战争迷雾进度。
	 */
	UPROPERTY(ReplicatedUsing = OnRep_UnlockedRegions, Transient, BlueprintReadOnly, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	TArray<FGameplayTag> UnlockedRegions;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Network", meta = (ClampMin = "0.05"))
	float PositionUpdateInterval = 0.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|CustomMarker", meta = (ClampMin = "1"))
	int32 MaxCustomMarkersPerPlayer = 64;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|CustomMarker", meta = (ClampMin = "0.0"))
	float CustomMarkerAddCooldownSeconds = 0.25f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|CustomMarker", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CustomMarkerDuplicateDistanceUV = 0.005f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|FastTravel", meta = (ClampMin = "1.0"))
	float FastTravelValidationRadius = 250.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|FastTravel")
	FVector FastTravelArrivalOffset = FVector(0.0f, 0.0f, 100.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Tracking", meta = (ClampMin = "0.0"))
	float PrimaryTargetSetCooldownSeconds = 0.05f;

	/**
	 * 主追踪目标 ID。私有数据，按 owner-only 复制（COND_OwnerOnly），
	 * 保证多人联机下各玩家持有各自独立的追踪目标，解决存档与网络下 Host 覆盖全服的问题。
	 */
	UPROPERTY(ReplicatedUsing = OnRep_PrimaryTargetId, Transient, BlueprintReadOnly, Category = "MapSystem|Tracking")
	FGWM_TrackableId ReplicatedPrimaryTargetId;

	UFUNCTION()
	void OnRep_PrimaryTargetId();

	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "MapSystem|Tracking")
	void Server_SetPrimaryTargetId(const FGWM_TrackableId& InTargetId);

	UFUNCTION()
	void HandleLocalPrimaryTargetChanged(const FGWM_TrackableId& NewTargetId);

	UFUNCTION()
	void OnRep_TargetLocation();

	UFUNCTION()
	void OnRep_CustomMarkers();

	UFUNCTION()
	void OnRep_ReplicatedUnlockedRegions();

	UFUNCTION()
	void OnRep_UnlockedRegions();

	UFUNCTION(BlueprintPure, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	bool HasUnlockedRegion(UPARAM(meta = (Categories = "Map.Region")) FGameplayTag InRegionTag) const;

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Region", meta = (Categories = "Map.Region"))
	bool UnlockRegionForOwner(UPARAM(meta = (Categories = "Map.Region")) FGameplayTag InRegionTag);

	/** 权威端原子替换当前玩家的已解锁区域列表（用于读档、重置或脚本回滚） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Region")
	void ReplaceUnlockedRegionsAuthority(UPARAM(meta = (Categories = "Map.Region")) const TArray<FGameplayTag>& InRegions, bool bSilentSync = true);

	const TArray<FGameplayTag>& GetUnlockedRegions() const { return UnlockedRegions; }

	// RPC：添加标记
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "MapSystem|CustomMarker", meta = (Categories = "Map.POI"))
	void Server_AddCustomMarker(FVector2D UV, UPARAM(meta = (Categories = "Map.POI")) FGameplayTag Tag);

	// RPC：移除标记
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "MapSystem|CustomMarker")
	void Server_RemoveCustomMarker(FGuid MarkerID);

	// RPC：通过 GUID 请求快速传送（高可靠，解决动态移动 POI 与 World Partition 卸载态反查失败）
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "MapSystem|FastTravel")
	void Server_RequestFastTravelById(FGuid TargetStablePOIId);

	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "MapSystem|FastTravel")
	void Server_RequestFastTravel(FVector_NetQuantize DestinationLocation);

	/**
	 * 服务器对快速传送做基础校验（POI 有效、bCanFastTravel、tracked Pawn 有效、目标点非 NaN）后，
	 * 调用本扩展点询问是否允许传送。默认实现仅做最基础的安全检查，**不会**校验冷却 / 战斗 / 关卡加载 / NavMesh 等业务规则；
	 * 项目应在 BP 子类或 C++ 派生类覆盖此方法注入这些检查，并在拒绝时返回 false。
	 *
	 * 注意：本插件保持通用，不绑定 Cooker 自家的状态系统。
	 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "MapSystem|FastTravel")
	bool CanFastTravel(const UGWM_MapPOIComponent* DestinationPOI, FVector_NetQuantize DestinationLocation);
	virtual bool CanFastTravel_Implementation(const UGWM_MapPOIComponent* DestinationPOI, FVector_NetQuantize DestinationLocation);

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "MapSystem|FastTravel")
	bool ResolveFastTravelArrivalLocation(const UGWM_MapPOIComponent* DestinationPOI, FVector_NetQuantize DestinationLocation, FVector& OutArrivalLocation) const;
	virtual bool ResolveFastTravelArrivalLocation_Implementation(const UGWM_MapPOIComponent* DestinationPOI, FVector_NetQuantize DestinationLocation, FVector& OutArrivalLocation) const;

	// RPC：客户端接收传送结果
	UFUNCTION(Client, Reliable, Category = "MapSystem|FastTravel")
	void Client_OnFastTravelResult(bool bSuccess, UPARAM(meta = (Categories = "Map.POI")) FGameplayTag DestinationPOITag, FVector_NetQuantize DestinationLocation, FGuid DestinationStablePOIId);

	UPROPERTY(BlueprintAssignable, Category = "MapSystem|FastTravel")
	FOnFastTravelResult OnFastTravelResultDelegate;

	// 快速传送服务端最小冷却时间（秒，<=0 表示无限制）
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|FastTravel", meta = (ClampMin = "0.0"))
	float FastTravelCooldownSeconds = 1.0f;

	// 是否在快速传送时执行向下胶囊体/射线地面碰撞扫描贴地
	bool bEnableFastTravelGroundSweep = true;

	// 当快速传送落点下方未检测到碰撞（如 World Partition 远端流式加载中）时，是否挂起移动 (MOVE_None) 等待地面就绪
	bool bHoldPlayerUntilGroundValid = true;

	void SetFastTravelSafetyOptions(bool bInEnableGroundSweep, bool bInHoldUntilGroundValid);

	DECLARE_MULTICAST_DELEGATE_FourParams(FOnFastTravelResultNative, bool /*bSuccess*/, FGameplayTag /*DestinationPOITag*/, FVector_NetQuantize /*DestinationLocation*/, FGuid /*DestinationStablePOIId*/);
	FOnFastTravelResultNative OnFastTravelResultNative;

	float LastFastTravelServerTime = -100.0f;

	// 服务端读档/初始同步的区域数量，用于客户端精准判定初始同步包，防止进服误触发解锁动画
	UPROPERTY(Replicated)
	int32 InitialSyncRegionCount = 0;

	// 服务端读档/初始化递增版本号（Epoch），保证任意时刻重新读档或切换存档都能被客户端识别为静默全量替换
	UPROPERTY(ReplicatedUsing = OnRep_InitialSyncEpoch)
	uint8 InitialSyncEpoch = 0;

	UFUNCTION()
	void OnRep_InitialSyncEpoch();

	friend class UGWM_MapManagerSubsystem;

private:
	bool Internal_ExecuteFastTravel(
		const UGWM_MapPOIComponent* DestinationPOI,
		const struct FGWM_BakedPOIEntry* OptionalBakedEntry,
		const FVector& FallbackLocation);

public:
	/**
	 * #6 修复：Proxy 上的区域解锁穿透层：客户端 OnRep_UnlockedRegions 检测到新 tag 时广播，
	 * 服务端 UnlockRegionForOwner 成功时直接广播。
	 * UI / 音效通常必须在本端听这个委托而非 Volume 的 BIE OnRegionDiscovered（仅服务端）。
	 */
	UPROPERTY(BlueprintAssignable, Category = "MapSystem|Region")
	FOnRegionUnlockedForOwner OnRegionUnlockedForOwner;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRegionUnlockedForOwnerNative, FGameplayTag);
	FOnRegionUnlockedForOwnerNative OnRegionUnlockedForOwnerNative;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_MapPlayerProxyReplicationTest;
	friend class FGWM_MapPlayerProxyMarkerOwnershipTest;
	friend class FGWM_MapPlayerProxyCustomMarkerWhitelistTest;
	friend class FGWM_MapPlayerProxyFastTravelExtensionTest;
	friend class FGWM_MapPlayerProxyInitialSyncReplacesLocalCacheTest;
	friend class FGWM_MapPlayerProxyReloadIdenticalSaveTest;
#endif

	/** 确保本地客户端绑定到 UGWM_TrackingSubsystem 的主目标变更委托 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Tracking")
	void BindLocalTrackingDelegates();

	/** 供地图子系统在地图边界发生变动时主动刷新归一化坐标 */
	void RefreshCachedNormalizedLocation();

	/** 解析当前代理关联的玩家 Pawn（支持挂在 Pawn 或 PlayerState 上） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Player")
	APawn* ResolveTrackedPawn() const;

private:
	void SyncUnlockedRegionsToLocalSubsystem(bool bBroadcastNewlyUnlocked = true);
	void ReplaceUnlockedRegionsInLocalSubsystem(bool bRequireLocalPlayer = true, bool bBroadcastNewlyUnlocked = true);
	void MarkCustomMarkerCacheDirty();
	void ApplyReplicatedUnlockedRegionsCommon(bool bForceSilentSync, bool bFromAtomicStruct);
	void EndLatentGroundHold(ACharacter* OptionalTargetChar = nullptr, bool bForceRestoreFromFalling = false);
	void CheckOverlappingRegionUnlockVolumes();
	void UpdateServerTickInterval();
	void HandleProxyActiveConfigChanged();

	float PositionUpdateAccumulator = 0.0f;
	bool bHasInitialPosition = false;
	bool bHasDisplayUV = false;
	bool bHasFastTraveled = false;
	bool bHasBoundTrackingDelegates = false;
	bool bHasReceivedInitialUnlockedRegions = false;
	bool bApplyingReplicatedPrimaryTarget = false;
	bool bHasCheckedInitialOverlapVolumes = false;
	uint8 LastHandledSyncEpoch = 0;
	uint32 LastHandledSyncSerial = 0;
	float LastCustomMarkerAddServerTime = -FLT_MAX;
	float PrimaryTargetRateTokens = 8.0f;
	float LastPrimaryTargetTokenTime = -1.0f;

	// 当前快速传送流程中的瞬态烘焙条目上下文（避免 CanFastTravel/ResolveArrivalLocation 空间二次反查）
	mutable const struct FGWM_BakedPOIEntry* ActiveFastTravelBakedEntry = nullptr;

	// 滞留地面保护状态机：确保任意打断/二次传送/失败/EndPlay 均恢复移动模式
	bool bIsHoldingForLatentGround = false;
	TEnumAsByte<EMovementMode> PreHoldMovementMode = MOVE_Walking;
	TWeakObjectPtr<ACharacter> LatentHoldCharacter;

	FDelegateHandle ProxyConfigChangedHandle;

	/**
	 * #6：本地已知的区域集合，用于在 OnRep_UnlockedRegions / UnlockRegionForOwner / ApplyMapSaveData
	 * 之间去重，确保 OnRegionUnlockedForOwner 只对真正"新发现"的区域广播一次。
	 * 不复制、不存档；纯运行时辅助字段。
	 */
	TSet<FGameplayTag> PreviouslyKnownRegions;
	FTimerHandle LatentFastTravelTimerHandle;
	int32 LatentFastTravelRetryCount = 0;
};
