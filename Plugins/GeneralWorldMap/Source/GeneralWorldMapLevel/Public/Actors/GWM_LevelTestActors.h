// Copyright @Xilan. Showcase Level & QA Testbed Interactive Actors.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "GameplayTagAssetInterface.h"
#include "Interfaces/GWM_TrackableTargetInterface.h"
#include "GWM_LevelTestActors.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UBoxComponent;
class UTextRenderComponent;
class UGWM_MapPOIComponent;

UENUM(BlueprintType)
enum class EGWM_PedestalActionType : uint8
{
	OpenControlCenter UMETA(DisplayName = "Open Control Center"),
	TriggerLateBossSpawn UMETA(DisplayName = "Trigger Late Boss Spawn"),
	FSM_Unresolved UMETA(DisplayName = "FSM Unresolved"),
	FSM_Hidden UMETA(DisplayName = "FSM Hidden"),
	FSM_Active45m UMETA(DisplayName = "FSM Active 45m"),
	FSM_Far1500m UMETA(DisplayName = "FSM Far 1500m"),
	FSM_Complete UMETA(DisplayName = "FSM Complete"),
	ToggleBakedPOIActor UMETA(DisplayName = "Toggle Baked POI Actor"),
	SaveSlot UMETA(DisplayName = "Save Slot"),
	DirtyState UMETA(DisplayName = "Dirty State"),
	LoadSlot UMETA(DisplayName = "Load Slot")
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLevelPedestalInteracted, AController*, Interactor);

/** 交互基座初始配置单包复制结构体 (COND_InitialOnly) */
USTRUCT()
struct GENERALWORLDMAPLEVEL_API FGWM_LevelPedestalRepSetup
{
	GENERATED_BODY()

	UPROPERTY()
	EGWM_PedestalActionType ActionType = EGWM_PedestalActionType::OpenControlCenter;

	UPROPERTY()
	FText PedestalTitle;

	UPROPERTY()
	FText InstructionText;

	UPROPERTY()
	FLinearColor PedestalColor = FLinearColor(0.20f, 0.55f, 0.90f, 1.0f);

	UPROPERTY()
	FVector BaseScale = FVector(0.9f, 0.9f, 1.1f);

	UPROPERTY()
	bool bUseCubeBase = false;

	UPROPERTY()
	bool bHasRepSetup = false;
};

/** 传送光柱初始配置单包复制结构体 (COND_InitialOnly) */
USTRUCT()
struct GENERALWORLDMAPLEVEL_API FGWM_LevelTeleportPillarRepSetup
{
	GENERATED_BODY()

	UPROPERTY()
	FVector DestinationLocation = FVector::ZeroVector;

	UPROPERTY()
	float DestinationYaw = 0.0f;

	UPROPERTY()
	FText DisplayName;

	UPROPERTY()
	FLinearColor PillarColor = FLinearColor(0.10f, 0.65f, 0.95f, 1.0f);

	UPROPERTY()
	FVector PillarScale = FVector(1.2f, 1.2f, 2.2f);

	UPROPERTY()
	bool bHasValidDestination = false;

	UPROPERTY()
	bool bHasRepSetup = false;
};

/** 5 通道测试靶标初始配置单包复制结构体 (COND_InitialOnly) */
USTRUCT()
struct GENERALWORLDMAPLEVEL_API FGWM_LevelTargetDummyRepConfig
{
	GENERATED_BODY()

	UPROPERTY(meta = (Categories = "Map.POI"))
	FGameplayTag TargetTag;

	UPROPERTY(meta = (Categories = "Map.POI"))
	FGameplayTag NPCTag;

	UPROPERTY()
	FString CustomTitle;

	UPROPERTY()
	bool bEnableInterfaceChannel = true;

	UPROPERTY()
	bool bEnableTagAssetChannel = true;

	UPROPERTY()
	bool bEnableFunctionChannel = true;

	UPROPERTY()
	bool bEnablePropertyChannel = true;

	UPROPERTY()
	bool bEnableActorTagChannel = true;

	UPROPERTY()
	FVector DummyScale = FVector(1.0f, 1.0f, 1.8f);

	UPROPERTY()
	FGuid DynamicBossPOIId;

	UPROPERTY()
	bool bHasRepConfig = false;
};

/**
 * 通用交互基座/控制台。
 * 自带网格体、发光/提示文字看板、交互碰撞盒与交互委托广播。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelInteractPedestal : public AActor
{
	GENERATED_BODY()

public:
	AGWM_LevelInteractPedestal(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 在 FinishSpawning 前一次性配置完整参数与外观 */
	void SetupPedestal(
		EGWM_PedestalActionType InActionType,
		const FText& InTitle,
		const FText& InInstructionText,
		const FLinearColor& InColor = FLinearColor(0.20f, 0.55f, 0.90f, 1.0f),
		bool bInUseCubeBase = false,
		const FVector& InBaseScale = FVector(0.9f, 0.9f, 1.1f));

	/** 交互触发入口 */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	virtual void OnInteract(AController* Interactor);

	/** 广播延迟刷怪与任务预分配事件到所有客户端 (R3) */
	UFUNCTION(NetMulticast, Reliable)
	void Multicast_OnLateBossTriggered();

	UPROPERTY(BlueprintAssignable, Category = "Interaction")
	FOnLevelPedestalInteracted OnPedestalInteracted;

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void SetPedestalTitle(const FText& InTitle);

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void SetInstructionText(const FText& InText);

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void SetActionType(EGWM_PedestalActionType InActionType);

	UFUNCTION(BlueprintPure, Category = "Interaction")
	EGWM_PedestalActionType GetActionType() const { return ActionType; }

	UPROPERTY(ReplicatedUsing = OnRep_Setup)
	FGWM_LevelPedestalRepSetup RepSetup;

	/** JIP 同步标记：记录延迟刷怪阶段任务是否仍处于激活状态 */
	UPROPERTY(ReplicatedUsing = OnRep_LateBossQuestActive)
	bool bLateBossQuestActive = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaction")
	EGWM_PedestalActionType ActionType = EGWM_PedestalActionType::OpenControlCenter;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaction")
	FText PedestalTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaction")
	FText InstructionText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaction")
	FLinearColor PedestalColor = FLinearColor(0.20f, 0.55f, 0.90f, 1.0f);

	UFUNCTION()
	void OnRep_Setup();

	UFUNCTION()
	void OnRep_LateBossQuestActive();

	/** 获取屏幕 HUD 瞄准/靠近时的实时交互提示文本 */
	UFUNCTION(BlueprintPure, Category = "Interaction")
	FString GetInteractionPrompt() const;

protected:
	void SyncLateBossQuestSource();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BaseMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UBoxComponent> InteractionBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> TitleLabel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> InstructionLabel;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMeshAsset;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMeshAsset;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedBaseMID;

	FTimerHandle LateBossTimerHandle;

	UPROPERTY(Transient)
	TWeakObjectPtr<class AGWM_LevelTargetDummy> SpawnedLateBoss;
};

/**
 * 展区快捷瞬移门柱。
 * 走入光圈或按 F 交互后，立即将目标 Pawn 传送至目标地点与朝向。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelTeleportPillar : public AActor
{
	GENERATED_BODY()

public:
	AGWM_LevelTeleportPillar(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 在 FinishSpawning 前一次性配置目标坐标、朝向、名称与外观 */
	void SetupPillar(
		const FVector& InDestinationLocation,
		float InDestinationYaw,
		const FText& InDisplayName,
		const FLinearColor& InPillarColor = FLinearColor(0.10f, 0.65f, 0.95f, 1.0f),
		const FVector& InPillarScale = FVector(1.2f, 1.2f, 2.2f));

	UFUNCTION(BlueprintCallable, Category = "Teleport")
	virtual void OnInteract(AController* Interactor);

	UFUNCTION()
	void HandleTriggerOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	void PerformTeleport(AActor* TargetActor);

	UPROPERTY(ReplicatedUsing = OnRep_Setup)
	FGWM_LevelTeleportPillarRepSetup RepSetup;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Teleport")
	FVector DestinationLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Teleport")
	float DestinationYaw = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Teleport")
	FName DestinationTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Teleport")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Teleport")
	FLinearColor PillarColor = FLinearColor(0.10f, 0.65f, 0.95f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Teleport")
	bool bHasValidDestination = false;

	UFUNCTION()
	void OnRep_Setup();

	/** 获取屏幕 HUD 瞄准/靠近时的实时交互提示文本 */
	UFUNCTION(BlueprintPure, Category = "Teleport")
	FString GetInteractionPrompt() const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PillarMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UBoxComponent> TriggerBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> DestinationLabel;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMeshAsset;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedPillarMID;
};

/**
 * 动态往返巡逻商人 NPC。
 * 具备独立 UGWM_MapPOIComponent，持续在两点或多点路径点间匀速移动，驱动动态 POI 追踪与高程箭头测试。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelPatrolMerchant : public AActor
{
	GENERATED_BODY()

public:
	AGWM_LevelPatrolMerchant(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PostNetReceiveLocationAndRotation() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Patrol")
	TArray<FVector> Waypoints;

	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category = "Patrol")
	float MoveSpeed = 400.0f;

	UFUNCTION(BlueprintCallable, Category = "Patrol")
	void SetWaypoints(const TArray<FVector>& InWaypoints);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem")
	TObjectPtr<UGWM_MapPOIComponent> POIComponent;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MeshComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> NameLabel;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMeshAsset;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedMeshMID;

	int32 CurrentWaypointIndex = 0;
	bool bPatrolForward = true;

	bool bHasReceivedNetTransform = false;
	double LastNetReceiveTime = 0.0;
	FVector NetTargetLocation = FVector::ZeroVector;
	FRotator NetTargetRotation = FRotator::ZeroRotator;
	FVector NetEstimatedVelocity = FVector::ZeroVector;
	FVector SmoothedClientLocation = FVector::ZeroVector;
	FRotator SmoothedClientRotation = FRotator::ZeroRotator;
};

/**
 * 5通道动态NPC解析测试靶标。
 * 综合实现：
 * 1. IGWM_TrackableTargetInterface (Channel 1)
 * 2. IGameplayTagAssetInterface (Channel 2)
 * 3. UFUNCTION() FGameplayTag GetNPCTag() (Channel 3)
 * 4. UPROPERTY(meta=(Categories="Map.POI")) FGameplayTag NPCTag (Channel 4)
 * 5. Actor->Tags 匹配 (Channel 5)
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelTargetDummy : public AActor, public IGWM_TrackableTargetInterface, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AGWM_LevelTargetDummy(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 在 FinishSpawning 前一次性配置目标 Tag、通道开关与外观缩放 */
	void SetupDummy(
		const FGameplayTag& InTargetTag,
		const FGameplayTag& InNPCTag,
		const FString& InCustomTitle,
		bool bInEnableInterfaceChannel,
		bool bInEnableTagAssetChannel,
		bool bInEnableFunctionChannel,
		bool bInEnablePropertyChannel,
		bool bInEnableActorTagChannel,
		const FVector& InDummyScale = FVector(1.0f, 1.0f, 1.8f));

	// --- 1. IGWM_TrackableTargetInterface (Channel 1) ---
	virtual FGameplayTag GWM_GetTrackableTargetTag_Implementation() const override;
	virtual FVector GWM_GetTrackableTargetLocation_Implementation() const override;
	virtual bool GWM_IsTrackableTargetActive_Implementation() const override;

	// --- 2. IGameplayTagAssetInterface (Channel 2) ---
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	virtual bool HasMatchingGameplayTag(FGameplayTag TagToCheck) const override;
	virtual bool HasAllMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const override;
	virtual bool HasAnyMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const override;

	// --- 3. 反射函数通道 (Channel 3) ---
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Channel")
	FGameplayTag GetNPCTag() const;

	// --- 初始配置单包复制结构体 (COND_InitialOnly) ---
	UPROPERTY(ReplicatedUsing = OnRep_Config)
	FGWM_LevelTargetDummyRepConfig RepConfig;

	// --- 4. 反射属性通道 (Channel 4，保留顶层属性供 UGWM_QuestTrackingSubsystem 按名反射读取) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Channel", meta = (Categories = "Map.POI"))
	FGameplayTag NPCTag;

	// --- 5. 目标核心配置与通道开关镜像 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Target", meta = (Categories = "Map.POI"))
	FGameplayTag TargetTag;

	UPROPERTY(ReplicatedUsing = OnRep_TargetActive, EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Target")
	bool bTargetActive = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Target")
	FString CustomTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Channels")
	bool bEnableInterfaceChannel = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Channels")
	bool bEnableTagAssetChannel = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Channels")
	bool bEnableFunctionChannel = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Channels")
	bool bEnablePropertyChannel = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Channels")
	bool bEnableActorTagChannel = true;

	/** 切换目标存活/失活状态（模拟 NPC 死亡与复活） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Target")
	void ToggleActive();

	UFUNCTION(BlueprintCallable, Category = "MapSystem|Target")
	void SetTargetActive(bool bActive);

	UFUNCTION()
	void OnRep_Config();

	UFUNCTION()
	void OnRep_TargetActive();

	/** 在服务端与各客户端统一同步动态首领 (Map.POI.BossLate) 的预置 POI 组件与任务源 */
	void SyncDynamicBossPOIAndQuest();

	/** 获取屏幕 HUD 瞄准/靠近时的实时交互提示文本 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Target")
	FString GetInteractionPrompt() const;

	/** 构造期预置的动态首领 POI 组件（常规靶标保持未注册，仅 BossLate 启用并绑定服务端权威 GUID） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem|POI")
	TObjectPtr<UGWM_MapPOIComponent> DynamicBossPOIComponent;

	UPROPERTY(Transient, meta = (Categories = "Map.POI"))
	FGameplayTag RegisteredTargetTag;

protected:
	void ApplyVisualsAndLabel();
	void UnregisterDynamicBossPOI();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> DummyMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> DummyLabel;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMeshAsset;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedDummyMID;
};

/**
 * World Partition 延时流式加载模拟地板。
 * 支持动态开启/关闭碰撞，用于测试快速传送下 MOVE_None 悬停冻结与延时贴地恢复。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelLatentFloor : public AActor
{
	GENERATED_BODY()

public:
	AGWM_LevelLatentFloor(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaTime) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 设置地板实体碰撞状态（仅权威端修改状态并同步） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|WorldPartition")
	void SetFloorActive(bool bActive);

	/** 触发延时恢复地面碰撞（仅权威端生效） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|WorldPartition")
	void TriggerDelayedStreaming(float DelaySeconds = 1.0f);

	UPROPERTY(ReplicatedUsing = OnRep_FloorActive, EditAnywhere, BlueprintReadWrite, Category = "MapSystem|WorldPartition")
	bool bFloorCollisionActive = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|WorldPartition")
	float AutoEnableDelay = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|WorldPartition")
	float PlayerDetectionRadius = 1200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|WorldPartition")
	float PlayerResetDistance = 1500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|WorldPartition")
	float PlayerResetMaxDeltaZ = 600.0f;

	UFUNCTION()
	void OnRep_FloorActive();

protected:
	void ApplyFloorVisualAndCollision();

	UFUNCTION()
	void HandleDelayedActivation();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> FloorMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> StateLabel;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMeshAsset;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedFloorMID;

	FTimerHandle DelayedActivationHandle;
	bool bPlayerEnteredSinceActivation = false;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_LevelLatentFloorAutoActivationTest;
#endif
};
