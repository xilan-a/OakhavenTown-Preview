// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/HB_CoreTypes.h"
#include "Types/HB_LayoutTypes.h"
#include "Types/HBF_FarmingTypes.h"
#include "Types/HB_SnapTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameplayTagContainer.h"
#include "HBF_FarmingSubsystem.generated.h"

class AActor;
class AHBF_SoilActor;
class APawn;
class APlayerController;
class UHBF_FarmingRegistry;
class UHBF_PlantAssetDefinition;
class UBuildingAssetDefinition;
class UHB_BuildReplicationComponent;
class UHB_SnapRegistry;
class AParcelRuntimeActor;

/**
 * Broadcast when AdvanceDay finishes processing growth ticks. UI 或其它系统可监听此事件刷新（如剩余天数 HUD）。
 */
DECLARE_MULTICAST_DELEGATE_OneParam(FHBF_OnDayAdvancedNative, int32 /*DaysAdvanced*/);

using FHBF_HarvestedItemMap = TMap<FGameplayTag, int32>;

/**
 * Broadcast on authority after TryHarvestPlant successfully grants harvest yields and updates/removes the plant.
 */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FHBF_OnPlantHarvestedNative,
	APlayerController* /*Instigator*/,
	const FPlacedObjectId& /*PlantObjectId*/,
	const UHBF_PlantAssetDefinition* /*PlantDefinition*/,
	const FHBF_HarvestedItemMap& /*HarvestedYields*/);

/**
 * Broadcast on authority after any farming action (ClearDead / Harvest / Plant / Fertilize / Water / Till) succeeds.
 */
DECLARE_MULTICAST_DELEGATE_FiveParams(
	FHBF_OnFarmingActionExecutedNative,
	APlayerController* /*Instigator*/,
	EHBF_SoilInteractionAction /*Action*/,
	const FGuid& /*SoilId*/,
	const FPlacedObjectId& /*TargetObjectId*/,
	const FGameplayTag& /*ItemOrToolTag*/);

/**
 * Farming subsystem — Plant 生长 / 浇水 / 肥料 / 收获 / AdvanceDay。
 *
 * 自 Snap System 引入后，「Soil↔Plant 占位」与「Soil 包围盒查询」迁移到 UHB_SnapRegistry：
 *   - Soil 表面的 socket 由 Soil Actor 上的 UHB_SnapProviderComponent 注册；
 *   - Plant 通过 UHB_Rule_RequireSnap 查找 socket，被 SnapRegistry.OccupySocket 占用；
 *   - 拆 Soil 时由本 Subsystem 在 OnRemovalCommitted Case 2 中调 SnapRegistry.GetAttachmentsOfProvider
 *     拿到挂在 Soil 上的所有 Plant id，依次走 Authority cascade remove。
 *
 * 本 Subsystem 仅负责 Plant 实例数据（DaysGrown / OwningProviderId / AssetId / dead）与 Soil 私有状态
 * （bIsWatered / 肥料 / VariantBits）。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBF_FarmingSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UHBF_FarmingSubsystem();

	//~ Begin USubsystem Interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End USubsystem Interface

	//~ Begin UWorldSubsystem Interface
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
	//~ End UWorldSubsystem Interface

	UFUNCTION(BlueprintCallable, Category="Farming|Registry")
	void SetFarmingRegistry(UHBF_FarmingRegistry* InRegistry);

	UFUNCTION(BlueprintPure, Category="Farming|Registry")
	UHBF_PlantAssetDefinition* GetPlantDefinitionBySeedTag(FGameplayTag SeedTag) const;

	UFUNCTION(BlueprintPure, Category="Farming|Registry")
	UHBF_PlantAssetDefinition* GetPlantDefinitionByAssetId(const FPrimaryAssetId& AssetId) const;

	UFUNCTION(BlueprintPure, Category="Farming|Registry")
	UHBF_PlantAssetDefinition* FindPlantDefinitionByClass(TSubclassOf<AActor> CropClass) const;

	/**
	 * 把一个 PlantDefinition 单独登记进 AssetId 索引（连同它引用的蔓延果实定义）。
	 *
	 * 常规流程由 SetFarmingRegistry 自动完成；这个接口用于「没有种子 Tag、也不在
	 * WildSpawnRules 里」的作物定义（例如运行时动态生成的内容、或自动化测试里临时构造的定义）。
	 */
	UFUNCTION(BlueprintCallable, Category="Farming|Registry")
	void RegisterPlantDefinition(UHBF_PlantAssetDefinition* PlantDef);

	/** Debug: get active registry pointer (may be null). */
	const UHBF_FarmingRegistry* GetActiveRegistry() const { return ActiveRegistry.Get(); }

	/** Debug: number of entries in the SeedTag → PlantDef map. */
	int32 GetSeedMapCount() const { return PlantDefinitionsBySeedTag.Num(); }

	// ==================== Plant runtime state ====================

	UFUNCTION(BlueprintCallable, Category="Farming|Plant")
	void SetPlantData(const FPlacedObjectId& InObjectId, const FHBF_PlantInstanceData& InData);

	UFUNCTION(BlueprintCallable, Category="Farming|Plant")
	bool GetPlantData(const FPlacedObjectId& InObjectId, FHBF_PlantInstanceData& OutData) const;

	UFUNCTION(BlueprintCallable, Category="Farming|Plant")
	bool RemovePlantData(const FPlacedObjectId& InObjectId);

	bool TryHarvestPlant(const FPlacedObjectId& InObjectId, APlayerController* Instigator, APawn* InventoryFallbackPawn);

	/**
	 * 清除一株枯死的作物（不产出任何物品）。玩家「拔除」交互与系统清理都走这里。
	 * 非枯死作物返回 false —— 想拆活着的作物请走正常的 Build 拆除流程。
	 */
	UFUNCTION(BlueprintCallable, Category="Farming|Plant")
	bool TryClearDeadPlant(const FPlacedObjectId& InObjectId, APlayerController* Instigator);

	/**
	 * 统一裁决玩家对指定 Soil 的交互动作（按枯死清理 > 收获 > 播种 > 施肥 > 浇水的绝对一致顺位）。
	 * 供客户端交互提示、本地乐观预测及服务端权威执行三方共享同一套逻辑。
	 */
	static EHBF_SoilInteractionAction DetermineSoilInteraction(
		UWorld* World,
		const FGuid& SoilId,
		const FGameplayTag& HeldItemTag,
		APlayerController* PC,
		FPlacedObjectId& OutTargetPlantId,
		UHBF_PlantAssetDefinition*& OutPlantDef,
		FHB_SnapSocketHandle& OutFreeSocketHandle,
		FTransform& OutPlantingTransform,
		FGameplayTag& OutFertilizerTypeTag,
		int32& OutFertilizerDuration,
		FText& OutDisplayText,
		const FGameplayTag& OverrideWateringCanTag = FGameplayTag::EmptyTag);

	/** 该作物是否枯死。找不到实例数据时返回 false。 */
	UFUNCTION(BlueprintPure, Category="Farming|Plant")
	bool IsPlantDead(const FPlacedObjectId& InObjectId) const;

	const TMap<FGuid, FHBF_PlantInstanceData>& GetPlantTable() const { return PlantInstances; }
	void OverwritePlantTable(const TMap<FGuid, FHBF_PlantInstanceData>& InTable);

	// ==================== Soil runtime state ====================

	UFUNCTION(BlueprintCallable, Category="Farming|Soil")
	void SetSoilData(const FGuid& InSoilId, const FHBF_SoilData& InData);

	UFUNCTION(BlueprintCallable, Category="Farming|Soil")
	bool GetSoilData(const FGuid& InSoilId, FHBF_SoilData& OutData) const;

	UFUNCTION(BlueprintCallable, Category="Farming|Soil")
	bool RemoveSoilData(const FGuid& InSoilId);

	UFUNCTION(BlueprintCallable, Category="Farming|Soil")
	bool ApplyFertilizerToSoil(const FGuid& InSoilId, const FGameplayTag& FertilizerTag, int32 DurationDays = 3, APlayerController* Instigator = nullptr);

	/** Authority-only: till ground at WorldLocation to place DefaultSoilAsset inside an editable parcel. */
	UFUNCTION(BlueprintCallable, Category="Farming|Soil")
	bool TryTillGroundAtLocation(
		APlayerController* RequestingPC,
		const FVector& WorldLocation,
		const FGameplayTag& HeldItemTag,
		FText& OutFailureReason);

	/** Authority-only helper used by internal farming executors (e.g. BuildRequestComponent) to broadcast OnFarmingActionExecutedNative. */
	void NotifyFarmingActionExecuted(
		APlayerController* Instigator,
		EHBF_SoilInteractionAction Action,
		const FGuid& SoilId,
		const FPlacedObjectId& TargetObjectId,
		const FGameplayTag& ItemOrToolTag = FGameplayTag::EmptyTag);

	UFUNCTION(BlueprintCallable, Category="Farming|Wild")
	void SetSoilWildSpawnPreferred(const FGuid& InSoilId, bool bPreferred);

	UFUNCTION(BlueprintPure, Category="Farming|Wild")
	bool IsSoilWildSpawnPreferred(const FGuid& InSoilId) const;

	bool HasAnyWildPreferredSoil() const;

	const TSet<FGuid>& GetWildPreferredSoils() const { return WildPreferredSoils; }
	void OverwriteWildPreferredSoils(const TSet<FGuid>& InWildPreferredSoils) { WildPreferredSoils = InWildPreferredSoils; }

	/** 将 Soil 动态状态（湿度/室外/野生标记/肥料）编码为紧凑的 RuntimeState 字节流（带 HBS1 魔数头）。 */
	static TArray<uint8> EncodeSoilRuntimeState(const FHBF_SoilData& SoilData, bool bWildPreferred);

	/** 解码 Soil RuntimeState 字节流；魔数不匹配或长度非法时返回 false。若传入 Registry 则严格匹配已注册肥料表（零不可信 FName 分配）。 */
	static bool DecodeSoilRuntimeState(
		const TArray<uint8>& InBytes,
		bool& bOutWatered,
		bool& bOutOutdoor,
		bool& bOutWildPreferred,
		FGameplayTag& OutFertilizerTag,
		int32& OutFertilizerDays,
		const UHBF_FarmingRegistry* Registry = nullptr);

	/** 将指定 Soil 的湿度与肥料状态同步至场景 Actor 与权威复制组件的 RuntimeState。 */
	void SyncSoilVisualStateToWorld(const FGuid& InSoilId);

	/** 格式化作物详细生长与土壤/肥料状态报告（用于 [F] 观察交互 HUD 卡片）。 */
	static bool BuildPlantInspectFeedback(const UWorld* World, const FPlacedObjectId& PlantObjectId, FText& OutTitle, FText& OutBody);

	/** 格式化土壤状态报告（用于空手 [F] 查看土壤 HUD 卡片）。 */
	static bool BuildSoilInspectFeedback(const UWorld* World, const FGuid& SoilId, FText& OutTitle, FText& OutBody);

	const TMap<FGuid, FHBF_SoilData>& GetSoilTable() const { return SoilStates; }
	void OverwriteSoilTable(const TMap<FGuid, FHBF_SoilData>& InTable);

	UFUNCTION(BlueprintCallable, Category="Farming|State")
	void ResetFarmingState();

	/**
	 * 该作物当前是否可以收获。**所有** UI / 交互层都必须用这个函数判断，不要各自复算成熟度 ——
	 * 不同 CropCategory 的成熟条件（再生天数、产果间隔、产果季节、收获次数上限）都在这里统一实现。
	 */
	UFUNCTION(BlueprintPure, Category="Farming|Plant")
	bool IsPlantReadyToHarvest(const FPlacedObjectId& InObjectId) const;

	/**
	 * 在某个 Snap Provider（典型是 Soil）上查找成熟可收获的 Plant 并调 TryHarvestPlant。
	 * Provider 上的占位关系来自 UHB_SnapRegistry。
	 */
	bool TryHarvestPlantOnProvider(const FGuid& InProviderId, APlayerController* Instigator, APawn* InventoryFallbackPawn);

	/** 取 Provider（典型是 Soil）上挂着的第一株作物。没有则返回无效 Id。 */
	UFUNCTION(BlueprintPure, Category="Farming|Plant")
	FPlacedObjectId FindPlantOnProvider(const FGuid& InProviderId) const;

	// ==================== Day tick (debug / UDS) ====================

	UFUNCTION(BlueprintCallable, CallInEditor, Category="Farming|DayTick", meta=(ToolTip="推进 N 个游戏日（旧版兼容入口，默认 Spring）。"))
	void AdvanceDay(int32 Days = 1);

	/** 推进 N 个游戏日（带季节参数）。项目层应调用此版本，从日历月份映射季节后传入。 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="Farming|DayTick", meta=(ToolTip="推进 N 个游戏日。接受当前季节参数，用于作物季节检查。"))
	void AdvanceDayWithSeason(int32 Days, EHBF_Season CurrentSeason);

	/**
	 * 基于时间版本的幂等日推进 (HB-WP3.2)
	 * 若传入版本与 LastProcessedTimeVersion 完全一致，则视为重复调用并直接跳过，保证幂等性。
	 */
	UFUNCTION(BlueprintCallable, Category="Farming|DayTick")
	bool AdvanceDayWithVersion(const FHBF_TimeVersion& TimeVersion);

	UFUNCTION(BlueprintPure, Category="Farming|Time")
	FHBF_TimeVersion GetLastProcessedTimeVersion() const { return LastProcessedTimeVersion; }

	void SetLastProcessedTimeVersion(const FHBF_TimeVersion& InVersion)
	{
		LastProcessedTimeVersion = InVersion;
		bHasProcessedAnyTimeVersion = (InVersion.DayIndex > 0 || InVersion.WeatherVersion > 0 || InVersion.Season != EHBF_Season::Spring);
	}

	UFUNCTION(BlueprintPure, Category="Farming|Time")
	EHBF_Season GetCurrentSeason() const { return CachedCurrentSeason; }

	void SetCurrentSeason(EHBF_Season InSeason) { CachedCurrentSeason = InSeason; }

	/** 供 GameState / PlayerController 等复制通道同步权威农场时间版本与季节至客户端。 */
	UFUNCTION(BlueprintCallable, Category="Farming|Time")
	void ApplyReplicatedFarmingTimeState(const FHBF_TimeVersion& InTimeVersion, EHBF_Season InSeason);

	/** 客户端从作物 VariantBits 位域解包同步当前季节（收到权威作物状态复制时调用）。 */
	void SyncClientSeasonFromVariantBits(int32 InVariantBits);

	UFUNCTION(BlueprintPure, Category="Farming|Seed")
	int64 GetFarmWorldSeed() const { return FarmWorldSeed; }

	UFUNCTION(BlueprintCallable, Category="Farming|Seed")
	void SetFarmWorldSeed(int64 InSeed) { FarmWorldSeed = InSeed; }

	/**
	 * 确定性随机收获掉落纯计算 (HB-WP3.2)
	 * 使用 WorldSeed + PlantId + DayIndex + HarvestCount 种子，保证重试/网络对齐时掉落完全一致。
	 */
	UFUNCTION(BlueprintPure, Category="Farming|Harvest")
	static TArray<FHBF_HarvestDropResult> CalculateDeterministicYield(
		int64 WorldSeed,
		const FPlacedObjectId& PlantId,
		int32 DayIndex,
		int32 HarvestCount,
		const UHBF_PlantAssetDefinition* PlantDef,
		float YieldMultiplier = 1.0f,
		float BonusDropChance = 0.0f);

	/** 按地皮索引批查询作物与土壤 (HB-WP3.2) */
	UFUNCTION(BlueprintPure, Category="Farming|Indexing")
	TArray<FPlacedObjectId> GetPlantsForParcel(const FParcelId& ParcelId) const;

	UFUNCTION(BlueprintPure, Category="Farming|Indexing")
	TArray<FPlacedObjectId> GetSoilsForParcel(const FParcelId& ParcelId) const;

	/** 雨天自动浇水所有室外 Soil（bIsOutdoor == true）。由项目层在检测到雨天时调用。 */
	UFUNCTION(BlueprintCallable, Category="Farming|Weather", meta=(ToolTip="雨天自动浇水所有 bIsOutdoor==true 的 Soil。"))
	void AutoWaterAllSoil();

	/** 获取缓存的当前季节（由最近一次 AdvanceDayWithSeason 设置）。 */
	UFUNCTION(BlueprintPure, Category="Farming|Season")
	EHBF_Season GetCachedCurrentSeason() const { return CachedCurrentSeason; }

	bool HasAuthority() const;

	FHBF_OnDayAdvancedNative OnDayAdvancedNative;
	FHBF_OnPlantHarvestedNative OnPlantHarvestedNative;
	FHBF_OnFarmingActionExecutedNative OnFarmingActionExecutedNative;

protected:
	UPROPERTY(Transient)
	TObjectPtr<UHBF_FarmingRegistry> ActiveRegistry;

	UPROPERTY(Transient)
	TMap<FGuid, FHBF_PlantInstanceData> PlantInstances;

	UPROPERTY(Transient)
	TMap<FGuid, FHBF_SoilData> SoilStates;

	UPROPERTY(Transient)
	FHBF_TimeVersion LastProcessedTimeVersion;

	UPROPERTY(Transient)
	bool bHasProcessedAnyTimeVersion = false;

	UPROPERTY(Transient)
	TMap<FGuid, FHBF_ObjectIdList> PlantsByParcel;

	UPROPERTY(Transient)
	TMap<FGuid, FHBF_ObjectIdList> SoilsByParcel;

	/**
	 * PrimaryAssetId → PlantDefinition 索引。由 SetFarmingRegistry 从注册表构建。
	 *
	 * 蔓延果实与野生作物没有种子 Tag，AdvanceDay 按 AssetId O(1) 查找它们的配置。
	 */
	UPROPERTY(Transient)
	TMap<FPrimaryAssetId, TObjectPtr<UHBF_PlantAssetDefinition>> PlantDefinitionsByAssetId;

	/**
	 * 种子 Tag → PlantDefinition 索引。**Key 一律取自作物资产自己的 SeedItemTag**，
	 * 而不是注册表里手填的 Map Key —— 让策划只需要在一个地方维护种子 Tag。
	 */
	UPROPERTY(Transient)
	TMap<FGameplayTag, TObjectPtr<UHBF_PlantAssetDefinition>> PlantDefinitionsBySeedTag;

	/** 缓存的当前季节，由 AdvanceDayWithSeason 设置，供 TryHarvestPlant 等查询。 */
	EHBF_Season CachedCurrentSeason = EHBF_Season::Spring;

	/** 农场全局持久化随机种子，保证收获掉落和农业随机在存档与重载间保持确定性。 */
	UPROPERTY(SaveGame)
	int64 FarmWorldSeed = 1337;

private:
	UHB_BuildReplicationComponent* ResolveReplicationComponentForParcel(const FParcelId& InParcelId) const;
	UHB_SnapRegistry* GetSnapRegistry() const;

	/** 把一个 PlantDefinition（以及它引用的蔓延果实定义）登记进 PlantDefinitionsByAssetId。 */
	void IndexPlantDefinition(UHBF_PlantAssetDefinition* PlantDef);

	/** 取当前作用于该 Soil 的肥料效果。没有施肥 / 肥料已过期 / 未配置效果时返回 nullptr。 */
	const FHBF_FertilizerEffect* ResolveFertilizerEffect(const FGuid& ProviderId) const;

	/** 系统驱动地在指定 socket 上放置一株作物，成功时返回新对象 Id（并已写好 PlantData）。 */
	FPlacedObjectId SystemSpawnPlantAtSocket(
		const FHB_SnapSocketHandle& SocketHandle,
		UHBF_PlantAssetDefinition* PlantDef,
		const FPlacedObjectId& ParentStemObjectId);

	/** 反查某个 Provider 属于哪个 Parcel。优先用 SoilStates，其次沿 Owner 链找 ParcelRuntimeActor。 */
	FParcelId ResolveParcelForProvider(const FGuid& ProviderId) const;

	/** AdvanceDay 末尾执行：处理蔓延作物产果请求。 */
	void ProcessSpreadRequests(const TArray<FPlacedObjectId>& StemIds);

	/** AdvanceDay 末尾执行：按注册表规则做野生作物自然生成。 */
	void ProcessWildSpawn(int32 Days, EHBF_Season CurrentSeason);

	void BindAuthorityService();
	void UnbindAuthorityService();
	void HandleAuthorityPlacementCommitted(APlayerController* Instigator, const AParcelRuntimeActor* Parcel, const FBuildAuthorityPlacementRequest& Request, int32 ServerRevision);
	void HandleAuthorityRemovalCommitted(APlayerController* Instigator, const AParcelRuntimeActor* Parcel, const FPlacedObjectRecord& RemovedRecord, int32 ServerRevision, const TArray<FPlacedObjectId>& RemovedAttachments);

	FDelegateHandle AuthorityPlacementCommittedHandle;
	FDelegateHandle AuthorityRemovalCommittedHandle;

	/**
	 * 「本次移除是收获引起的」标记。
	 *
	 * Basic 作物收获会走 Authority 的移除路径，而移除路径的通用行为是「把种子退还给玩家」
	 * （给的是拆掉一株还没长成的作物时的补偿）。收获时不能退：产物里想给种子应该显式配到
	 * HarvestYields 里，否则每次收获都白送一颗种子。
	 *
	 * TryHarvestPlant 在调 TryRemovePlacedObject 前后设置/清空它，OnRemovalCommitted 回调据此跳过退种子。
	 */
	FGuid HarvestRemovalGuard;

	/** 标记优先用于野生作物自然生成的土壤 Provider Id 集合。 */
	TSet<FGuid> WildPreferredSoils;

	/** 缓存 SoilId -> AHBF_SoilActor 弱引用，避免批量同步时 O(N*M) TActorIterator 扫描。 */
	TMap<FGuid, TWeakObjectPtr<AHBF_SoilActor>> CachedSoilActors;

	/** 防止 SyncSoilVisualStateToWorld 与 Actor 回调之间重入。 */
	bool bIsSyncingSoilVisuals = false;
};
