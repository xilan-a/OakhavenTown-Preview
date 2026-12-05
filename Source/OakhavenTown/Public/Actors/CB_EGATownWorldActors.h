// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Ports/EGA_CorePorts.h"
#include "Ports/OC_CodexDisplayableInterface.h"
#include "CB_EGATownWorldActors.generated.h"

class AGameModeBase;
class APlayerController;
class UEGA_SkillDataAsset;
class UEI_InteractableComponent;
class UEI_InteractorComponent;
class UGWM_MapDataAsset;
class UGWM_MapPOIComponent;
class UGWM_MapPlayerProxyComponent;
class UOC_CodexEntryData;
class USceneComponent;
class USmartObjectComponent;
class USphereComponent;
class UStaticMeshComponent;
class UUDSC_HeatSourceComponent;

/**
 * 生产运行时级 EGA 城镇工位 Actor（酒馆吧台、铁匠炉砧、集市摊位、卫兵岗哨、旅店床铺等）。
 * 同时实现 IEGA_SmartObjectStationPort、IEGA_WorldInteractablePort 与 IGameplayTagAssetInterface，
 * 并可选启用 UDSC 热源（铁匠炉/酒馆壁炉/篝火）与 GWM 快速传送地标 POI。
 */
UCLASS(BlueprintType, Blueprintable)
class OAKHAVENTOWN_API ACB_EGATownWorkstationActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	ACB_EGATownWorkstationActor();

	virtual void BeginPlay() override;
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;

	// ~Begin IEGA_SmartObjectStationPort
	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override;
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override;
	virtual bool IsStationOccupied() const override { return CurrentOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override;
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override { return StationAnchorId; }
	// ~End IEGA_SmartObjectStationPort

	// ~Begin IEGA_WorldInteractablePort
	virtual FGameplayTag GetInteractablePortTag() const override { return InteractablePortTag; }
	virtual FName GetInteractablePortId() const override { return StationAnchorId; }
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;
	// ~End IEGA_WorldInteractablePort

	/** 供外部查询该工位绑定的 EGA 职业技能列表 */
	const TArray<TObjectPtr<UEGA_SkillDataAsset>>& GetStationSkills() const { return StationSkills; }

public:
	/** 工位唯一逻辑 ID（如 TavernBarStation / BlacksmithAnvil / MarketStall） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownWorkstation|EGA")
	FName StationAnchorId = TEXT("TownWorkstation");

	/** 工位所在地理区域标签 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownWorkstation|EGA", meta = (Categories = "EGA.Location"))
	FGameplayTag StationLocationTag;

	/** 作为世界交互对象端口时的类型标签（如 EGA.Interactable.Anvil / WorkStation / Bed / Chest） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownWorkstation|EGA", meta = (Categories = "EGA.Interactable"))
	FGameplayTag InteractablePortTag;

	/** 入驻该工位时自动热挂载的 EGA 技能资产 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownWorkstation|EGA")
	TArray<TObjectPtr<UEGA_SkillDataAsset>> StationSkills;

	/** 工人站立操作该工位时的相对偏移 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownWorkstation|EGA")
	FVector WorkStandLocalOffset = FVector(110.0f, 0.0f, 0.0f);

	/** 是否锁定（锁定状态下 NPC 执行动作会触发 @Depth 0 物理失败即兴致歉） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownWorkstation|EGA")
	bool bPortLocked = false;

	/** 锁定时回传给 EGA @Depth 0 的机器可读原因码 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownWorkstation|EGA")
	FString LockedFailureReason = TEXT("Station_Locked");

	/** 是否启用 UDSC 空间热源（铁匠炉/壁炉/篝火等开启以温暖附近玩家） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownWorkstation|Thermal")
	bool bEnableHeatSource = false;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownWorkstation|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownWorkstation|Components")
	TObjectPtr<UStaticMeshComponent> StationMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownWorkstation|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownWorkstation|Components")
	TObjectPtr<UUDSC_HeatSourceComponent> HeatSourceComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownWorkstation|Components")
	TObjectPtr<UGWM_MapPOIComponent> MapPOIComponent = nullptr;

private:
	TWeakObjectPtr<AActor> CurrentOccupant;
};

/**
 * 城镇地标锚点 Actor：同时担当 EGA 空间巡游/避雨目标、GWM 快速传送地标 POI 与可查阅的 OmniCodex 铭牌。
 */
UCLASS(BlueprintType, Blueprintable)
class OAKHAVENTOWN_API ACB_EGATownAnchorActor
	: public AActor
	, public IGameplayTagAssetInterface
	, public IOC_CodexDisplayableInterface
{
	GENERATED_BODY()

public:
	ACB_EGATownAnchorActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	// ~Begin IOC_CodexDisplayableInterface
	virtual const UOC_CodexEntryData* GetCodexEntryData_Implementation() const override { return LandmarkCodexEntry; }
	virtual bool IsEntryUnlocked_Implementation() const override;
	// ~End IOC_CodexDisplayableInterface

public:
	/** EGA 地理锚点标签（匹配 ActionPlan 的 LocationAnchorTag） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownAnchor|EGA", meta = (Categories = "EGA.Location"))
	FGameplayTag LocationTag;

	/** 地标展示名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownAnchor|Display")
	FText LandmarkTitle;

	/** 按 F 查阅铭牌时推送给玩家的世界观说明文字 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownAnchor|Display", meta = (MultiLine = "true"))
	FText LandmarkLoreSummary;

	/** 关联的 OmniCodex 地标图鉴词条（按 F 查阅时立即解锁） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownAnchor|Codex")
	TObjectPtr<UOC_CodexEntryData> LandmarkCodexEntry = nullptr;

	/** 是否启用按 F 查阅铭牌交互 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownAnchor|Interaction")
	bool bEnableInspectPlaque = true;

protected:
	UFUNCTION()
	void HandlePlaqueInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownAnchor|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownAnchor|Components")
	TObjectPtr<UStaticMeshComponent> PlaqueMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownAnchor|Components")
	TObjectPtr<USphereComponent> InteractionSphere = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownAnchor|Components")
	TObjectPtr<UEI_InteractableComponent> InspectInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownAnchor|Components")
	TObjectPtr<UGWM_MapPOIComponent> MapPOIComponent = nullptr;
};

/**
 * 放置在城镇展示关卡中的单实例引导器：
 * 1. 自动切换 GeneralWorldMap 至当前城镇专用的地图配置资产（不影响其他关卡）。
 * 2. 在服务端监听每位玩家独立的 UGWM_MapPlayerProxyComponent 区域解锁，仅向该探索玩家解锁对应 OmniCodex 词条（兼容 DedicatedServer）。
 * 3. 在服务端与远端客户端同步施加展示关卡运行时配置覆写并在离场时恢复先前快照。
 * 4. 可选开启离线 ScenarioSim 回退，确保无外网/未配置 API Key 时 EGA 居民同样可实时流式对话与行动。
 */
UCLASS(BlueprintType, Blueprintable)
class OAKHAVENTOWN_API ACB_TownShowcaseBootstrapActor : public AActor
{
	GENERATED_BODY()

public:
	ACB_TownShowcaseBootstrapActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:
	/** 当前城镇关卡专用的世界地图配置资产（BeginPlay 自动注入 UGWM_MapManagerSubsystem） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownShowcase|WorldMap")
	TObjectPtr<UGWM_MapDataAsset> TownMapDataAsset = nullptr;

	/** 区域解锁标签 (Map.Region.*) -> 自动解锁的 OmniCodex 词条标签 (Codex.*) 映射表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownShowcase|Codex", meta = (Categories = "Map.Region,Codex"))
	TMap<FGameplayTag, FGameplayTag> RegionToCodexUnlockMap;

	/** 若 EGA CloudEndpoint.ApiBaseUrl 为空，是否自动挂载 ScenarioSim 离线模拟器以保证即时体验 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownShowcase|EGA")
	bool bAutoMountOfflineScenarioSimFallback = true;

	/** 同步给远端客户端的展示关卡单个游戏日现实秒数（服务端默认从 AC_TownShowcaseGameMode 同步） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_ShowcaseTimeConfig, Category = "TownShowcase|Time", meta = (ClampMin = "60.0"))
	float ReplicatedShowcaseTownDayRealSeconds = 600.0f;

	/** 同步给远端客户端的展示关卡初始时刻（0..2400，服务端默认从 AC_TownShowcaseGameMode 同步） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_ShowcaseTimeConfig, Category = "TownShowcase|Time", meta = (ClampMin = "0.0", ClampMax = "2400.0"))
	float ReplicatedShowcaseStartTimeOfDay = 930.0f;

protected:
	UFUNCTION()
	void OnRep_ShowcaseTimeConfig();

private:
	void BindAllExistingPlayerProxies();
	void TryBindPlayerProxyForActor(AActor* CandidateActor);
	void TryBindPlayerProxy(UGWM_MapPlayerProxyComponent* Proxy);
	void HandlePlayerPostLogin(AGameModeBase* GameMode, APlayerController* NewPlayer);
	void HandleActorSpawned(AActor* SpawnedActor);
	void HandlePlayerRegionUnlocked(FGameplayTag RegionTag, TWeakObjectPtr<UGWM_MapPlayerProxyComponent> WeakProxy);

	TMap<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>, FDelegateHandle> BoundProxyRegionHandles;
	FDelegateHandle PostLoginHandle;
	FDelegateHandle ActorSpawnedHandle;
	uint64 ShowcaseConfigToken = 0;
};
