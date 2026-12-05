// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/NI_InventoryInteractableActor.h"
#include "Actors/UDSC_BedActor.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Ports/EGA_CorePorts.h"
#include "C_SmartFurnitureActors.generated.h"

class APlayerController;
class UAnimMontage;
class UBoxComponent;
class UEGA_SmartObjectAffordanceComponent;
class UEI_InteractableComponent;
class UEI_InteractorComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class UPrimitiveComponent;
class USceneComponent;
class USmartObjectComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UUDSC_HeatSourceComponent;
class UUDSC_TimeWeatherComponent;
struct FCB_EGADoorOperationResult;
struct FUDSC_TimeWeatherState;

/** 归属权限分类（区分玩家住宅、NPC 私人所有与公共设施） */
UENUM(BlueprintType)
enum class EC_SmartPropOwnership : uint8
{
	Public   UMETA(DisplayName = "公共可用"),
	Player   UMETA(DisplayName = "玩家私人所有"),
	NPC      UMETA(DisplayName = "NPC 居民私人所有")
};

// =================================================================================================
// 1. AC_SmartDoorActor — 门（平滑开关门动画 + 门锁 + 对应钥匙 + EI + SmartObject）
// =================================================================================================

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_SmartDoorActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_SmartDoorActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	// ~Begin IEGA_SmartObjectStationPort
	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override;
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override;
	virtual bool IsStationOccupied() const override { return CurrentOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override { return FGameplayTag(); }
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;
	// ~End IEGA_SmartObjectStationPort

	// ~Begin IEGA_WorldInteractablePort
	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;
	// ~End IEGA_WorldInteractablePort

	/** 服务端权威开关/解锁门 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Door")
	bool TryToggleOrUnlockDoor(AActor* InstigatorActor, bool bForceUnlockAttempt = true);

	/** 服务端权威上锁/解锁 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Door")
	void SetDoorLockedAuthoritative(bool bNewLocked);

	/** 服务端权威设置开关状态 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Door")
	void SetDoorOpenAuthoritative(bool bNewOpen);

	/** 服务端权威执行来自 EGA MCP 工具的门禁操作（open/close/lock/unlock），同步门扇与 Affordance */
	bool ExecuteAuthoritativeDoorOperation(
		AActor* CallerActor,
		FName CallerEntityId,
		FName Operation,
		FCB_EGADoorOperationResult& InOutResult);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Door")
	bool IsDoorOpen() const { return bIsOpen; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Door")
	bool IsDoorLocked() const { return bIsLocked; }

	/** 检查目标角色背包是否携带对应门钥匙或万能钥匙 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Door")
	bool DoesActorHaveRequiredKey(const AActor* Actor) const;

	/** 配置门所属房屋、锁定状态与对应钥匙 Tag */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Door")
	void ConfigureHouseDoor(FName InHouseId, EC_SmartPropOwnership InOwnership, FName InOwnerResidentId, bool bInLocked, FGameplayTag InKeyTag);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Door")
	UEGA_SmartObjectAffordanceComponent* GetSmartObjectAffordance() const { return SmartObjectAffordance; }

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door")
	FName HouseId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door")
	EC_SmartPropOwnership Ownership = EC_SmartPropOwnership::Public;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door")
	FName OwnerResidentId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_DoorState, Category = "OakhavenTown|Door")
	bool bIsOpen = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_DoorState, Category = "OakhavenTown|Door")
	bool bIsLocked = false;

	/** 解锁此门所需的钥匙物品 Tag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door", meta = (Categories = "GameItems.Key"))
	FGameplayTag RequiredKeyItemTag;

	/** 万能钥匙物品 Tag（可开启任意上锁门） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door", meta = (Categories = "GameItems.Key"))
	FGameplayTag MasterKeyItemTag;

	/** 解锁后是否消耗钥匙（默认 false，房屋钥匙可重复使用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door")
	bool bConsumeKeyOnUnlock = false;

	/** 归属该房屋的 NPC 居民是否可自动开锁进出 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door")
	bool bAllowOwnerNPCAutoUnlock = true;

	/** 开门旋转角度（度；SM_Door_01 负值为向屋内推开，贴合 StylizedIsland 门框朝向） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door|Anim", meta = (ClampMin = "-160.0", ClampMax = "160.0"))
	float OpenYawAngle = -95.0f;

	/** 开关门插值速度（度/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door|Anim", meta = (ClampMin = "30.0"))
	float SwingSpeedDegPerSec = 210.0f;

	/** 是否自动根据门板包围盒计算合页边偏移，避免居中枢轴门绕中心旋转 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door|Anim")
	bool bAutoDetectHingeFromBounds = true;

	/** 手动合页偏移（当 bAutoDetectHingeFromBounds=false 时使用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door|Anim")
	FVector ManualHingeOffset = FVector::ZeroVector;

	/** BeginPlay 时自动隐藏并禁碰重叠的 BP_House_* 静态门板组件，防重影与双碰撞 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door")
	bool bSuppressOverlappingHouseMesh = true;

	/** 开关房门时在交互角色表现网格上播放的蒙太奇 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Door|Anim")
	TSoftObjectPtr<UAnimMontage> DoorInteractMontage;

protected:
	UFUNCTION()
	void OnRep_DoorState();

	UFUNCTION()
	void HandleDoorInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	UFUNCTION()
	void HandleAutoNPCDoorBeginOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleAutoNPCDoorEndOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

	void TryAutoCloseDoorAfterNPCExit();
	void HandleObservedHourChanged(int32 NewHour, const FUDSC_TimeWeatherState& State);

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_PlayLockedRattle();

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_BeginDoorPropSync(AActor* InstigatorActor, bool bTargetOpen, float TargetOpenYawDeg);

	void ClearDoorSyncPrerequisite();
	bool SampleDoorSyncCurveAlpha(float& OutAlpha) const;
	UAnimMontage* ResolveEffectiveDoorMontage() const;

	void RefreshHingeGeometry();
	void RefreshDoorPromptText();
	void SyncAffordanceState();
	float ResolveAwayOpenYawForActor(const AActor* InstigatorActor) const;
	bool IsAnyPawnOverlappingDoorLeaf() const;
	void SetDoorLeafPawnCollisionSuppressed(bool bSuppressed);
	void ComputeDoorHandleApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;
	void BeginDoorInteractWithWalk(AActor* InstigatorActor);
	bool CommitDoorToggleOrUnlockAuthoritative(AActor* InstigatorActor, bool bForceUnlockAttempt);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> DoorPivot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> DoorMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UBoxComponent> InteractionBox = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> DoorInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Door")
	TObjectPtr<UBoxComponent> AutoNPCDoorSensorBox = nullptr;

private:
	/** 本次开门动态旋转目标角（按交互角色所在侧自动背离角色推开，避免门扇扫撞顶飞玩家） */
	UPROPERTY(ReplicatedUsing = OnRep_DoorState)
	float ActiveOpenYawDeg = -95.0f;

	float CurrentYawDeg = 0.0f;
	float RattleTimeRemaining = 0.0f;
	bool bDoorPawnCollisionSuppressed = false;
	bool bDoorCurveSyncActive = false;
	bool bDoorSyncObservedMontagePlaying = false;
	float DoorSyncStartYawDeg = 0.0f;
	float DoorSyncTargetYawDeg = 0.0f;
	float DoorSyncElapsedSec = 0.0f;
	float DoorSyncHighestAlpha = 0.0f;
	TWeakObjectPtr<class USkeletalMeshComponent> DoorSyncVisualMesh;
	TWeakObjectPtr<UAnimMontage> ActiveDoorSyncMontage;
	TWeakObjectPtr<AActor> CurrentOccupant;
	TWeakObjectPtr<AActor> PendingDoorSuppressedActor;
	FTimerHandle DoorSuppressRestoreTimerHandle;
	FTimerHandle DoorContactActionTimerHandle;
	FTimerHandle AutoCloseDoorTimerHandle;
	FName LastAutoDoorNPCId = NAME_None;
	bool bUnlockedForActiveVisit = false;
	TWeakObjectPtr<UUDSC_TimeWeatherComponent> BoundTimeWeatherComponent;
	FDelegateHandle TimeHourChangedHandle;
};

// =================================================================================================
// 2. AC_SmartBedActor — 床（接入 UDSC 时间系统跳过到第二天 + 限制不能睡其他 NPC 的床 + EI + SmartObject）
// =================================================================================================

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_SmartBedActor
	: public AUDSC_BedActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_SmartBedActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	// ~Begin IEGA_SmartObjectStationPort
	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override;
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override;
	virtual bool IsStationOccupied() const override { return CurrentOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override { return FGameplayTag(); }
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;
	// ~End IEGA_SmartObjectStationPort

	// ~Begin IEGA_WorldInteractablePort
	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;
	// ~End IEGA_WorldInteractablePort

	/** 检查目标玩家是否被允许使用此床铺 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Bed")
	bool CanPlayerSleepInBed(const APlayerController* PlayerController, FText& OutDeniedReason) const;

	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Bed")
	void ConfigureHouseBed(FName InHouseId, EC_SmartPropOwnership InOwnership, FName InOwnerResidentId, const FText& InOwnerDisplayName);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Bed")
	UEGA_SmartObjectAffordanceComponent* GetSmartObjectAffordance() const { return SmartObjectAffordance; }

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "OakhavenTown|Bed")
	FName HouseId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "OakhavenTown|Bed")
	EC_SmartPropOwnership Ownership = EC_SmartPropOwnership::Player;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "OakhavenTown|Bed")
	FName OwnerResidentId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "OakhavenTown|Bed")
	FText OwnerDisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed")
	bool bSuppressOverlappingHouseMesh = true;

	/** 上床睡眠时在交互角色表现网格上播放的多段蒙太奇（SitEnterRight/Left -> SitToLieRight/Left -> SleepLoop） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation")
	TSoftObjectPtr<UAnimMontage> SleepMontage;

	/** 下床苏醒时在交互角色表现网格上播放的多段蒙太奇（LieToSitRight/Left -> BedStandUp，绝不平躺浮空滑出） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation")
	TSoftObjectPtr<UAnimMontage> BedWakeMontage;

	/** 站立床侧外沿局部 X 偏移绝对值（cm；SM_Bed 半宽 86.3cm，124cm 留足站立与胶囊清障余量） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation", meta = (ClampMin = "105.0", ClampMax = "165.0"))
	float BedsideStandOffsetX = 124.0f;

	/** 坐稳床沿时的局部 X 偏移绝对值（cm；臀部稳压床垫边缘、双脚自然踏在地面） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation", meta = (ClampMin = "72.0", ClampMax = "112.0"))
	float BedEdgeSitOffsetX = 90.0f;

	/** 上床多段物理动作总时长（秒：SitEdgeEnter 0.95s + SitToLie 1.30s = 2.25s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation", meta = (ClampMin = "1.0", ClampMax = "3.8"))
	float BedEnterSettleDuration = 2.25f;

	/** 下床多段物理动作总时长（秒：LieToSit 1.20s + BedStandUp 1.20s = 2.40s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation", meta = (ClampMin = "1.0", ClampMax = "3.8"))
	float BedExitSettleDuration = 2.40f;

	/** 上床 SitEdge 阶段占比（0.95 / 2.25 ≈ 0.422） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation", meta = (ClampMin = "0.20", ClampMax = "0.70"))
	float BedEnterMidPhaseSplit = 0.422f;

	/** 下床 LieToSit 阶段占比（1.20 / 2.40 = 0.50） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation", meta = (ClampMin = "0.25", ClampMax = "0.75"))
	float BedExitMidPhaseSplit = 0.50f;

	/** 上床躺卧相对床体的局部位置偏移（使角色头枕白枕中央、背臀稳贴羽绒被顶面零下沉零悬浮、双腿自然平伸零穿床尾） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation")
	FVector SleepLieLocOffset = FVector(0.0f, -10.0f, 152.0f);

	/** 上床躺卧相对床体的局部旋转偏移（SM_Bed 沿 Y 轴为床长：-Y 床头 / +Y 床尾） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation")
	FRotator SleepLieRotOffset = FRotator(0.0f, 90.0f, 0.0f);

	/** 单人/最后一人入睡推进至次日前在床垫上展示睡眠姿态的演出时长（秒，须短于 SleepMontage 时长以免起立穿床垫） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Bed|Animation", meta = (ClampMin = "0.0", ClampMax = "5.0"))
	float SinglePlayerSleepTransitionSeconds = 1.25f;

	/** 计算角色平躺在床垫上的世界空间变换 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Bed|Animation")
	FTransform GetBedSleepWorldTransform() const;

protected:
	UFUNCTION()
	void HandleSmartBedInteract(UActorComponent* Interactor, USceneComponent* Interactable, bool bIsLocal);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_ApplyBedLiePosture(APawn* TargetPawn, bool bLying, FTransform LieTransform);

	void ReleaseSleepingPawnOnAuthority(APawn* TargetPawn, bool bStopSleepMontage);
	void ResolveBedSideWaypoints(
		const APawn* TargetPawn,
		float PreferredSideSign,
		FTransform& OutStandTx,
		FTransform& OutBedEdgeSitTx,
		float& OutChosenSideSign) const;
	void HandleSleepCycleResolved(bool bEndedBySleep, bool bRestoreSleepingPlayers, bool bPenalizeAwakePlayers);
	void UnbindBedMotionDelegates();
	void CommitSinglePlayerSleepDayAdvance(
		TWeakObjectPtr<APlayerController> WeakPC,
		TWeakObjectPtr<class UUDSC_TimeWeatherComponent> WeakTime,
		FGuid ResolvedBedId);
	void ArmSinglePlayerSleepAdvanceTimer(
		TWeakObjectPtr<APlayerController> WeakPC,
		TWeakObjectPtr<class UUDSC_TimeWeatherComponent> WeakTime,
		FGuid ResolvedBedId,
		float ShowSeconds);

	void RefreshBedPromptText();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

private:
	TWeakObjectPtr<AActor> CurrentOccupant;
	TArray<TWeakObjectPtr<APawn>> ActiveSleepingPawns;
	TMap<TWeakObjectPtr<APawn>, float> ActiveSleeperSideSignMap;
	FTimerHandle PendingSleepAdvanceTimerHandle;
	TWeakObjectPtr<APlayerController> PendingSleepPC;
	TWeakObjectPtr<class UCB_InteractionMotionComponent> BoundBedMotionComponent;
	FDelegateHandle BedTransitionFinishedHandle;
	FDelegateHandle BedTransitionCanceledHandle;
	TWeakObjectPtr<class UUDSC_TimeWeatherComponent> BoundTimeWeatherComponent;
	FDelegateHandle SleepCycleResolvedHandle;
};

// =================================================================================================
// 3. AC_SmartChestActor — 箱子（接入 NI 箱子容器系统 + EI + SmartObject）
// =================================================================================================

/** 储物箱初始预置补给条目 */
USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_ChestStarterItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest", meta = (ClampMin = "1"))
	int32 Count = 1;
};

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_SmartChestActor
	: public ANI_InventoryInteractableActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_SmartChestActor(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	// ~Begin IEGA_SmartObjectStationPort
	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override;
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override;
	virtual bool IsStationOccupied() const override { return CurrentOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override { return FGameplayTag(); }
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;
	// ~End IEGA_SmartObjectStationPort

	// ~Begin IEGA_WorldInteractablePort
	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;
	// ~End IEGA_WorldInteractablePort

	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Chest")
	void ConfigureHouseContainer(FName InHouseId, EC_SmartPropOwnership InOwnership, FName InOwnerResidentId);

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest")
	FName HouseId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest")
	EC_SmartPropOwnership Ownership = EC_SmartPropOwnership::Public;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest")
	FName OwnerResidentId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest", meta = (ClampMin = "4", ClampMax = "60"))
	int32 ContainerSlotCount = 18;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest")
	FText ContainerDisplayText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest")
	FText ContainerTooltipText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest")
	bool bSuppressOverlappingHouseMesh = true;

	/** 服务端首次 BeginPlay 时若箱内为空则自动预填充的初始生存补给物资 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest")
	TArray<FC_ChestStarterItem> InitialStockItems;

	/** 打开储物箱/衣柜时在交互角色表现网格上播放的蒙太奇 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest|Animation")
	TSoftObjectPtr<UAnimMontage> OpenContainerMontage;

	/** 箱盖完全开启时的掀开角度（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest|Animation", meta = (ClampMin = "35.0", ClampMax = "115.0"))
	float LidOpenAngleDeg = 76.0f;

	/** 箱盖在非动画曲线回退/关箱时的平滑角速度（度/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Chest|Animation", meta = (ClampMin = "45.0"))
	float LidSwingSpeedDegPerSec = 240.0f;

	UPROPERTY(ReplicatedUsing = OnRep_ChestLidOpen)
	bool bIsChestLidOpen = false;

	virtual void OnInventoryInteracted_Implementation(AActor* Interactor) override;

protected:
	UFUNCTION()
	void OnRep_ChestLidOpen();

	UFUNCTION()
	void HandleChestInventoryLockChanged(AActor* Interactor, bool bLocked);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_BeginChestLidSync(AActor* InstigatorActor, bool bTargetOpen);

	void InitializeSplitChestLidVisuals();
	void ApplyChestLidRotation(float AngleDeg);
	void ClearChestSyncPrerequisite();
	bool SampleChestSyncCurveAlpha(float& OutAlpha) const;
	UAnimMontage* ResolveEffectiveChestOpenMontage() const;
	virtual void ApplyContainerPromptAndFilter();
	void ComputeContainerApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> ChestLidPivot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> ChestLidMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

private:
	float CurrentLidAngleDeg = 0.0f;
	float ChestLidLiftSign = 1.0f;
	bool bHasSplitChestLid = false;
	bool bChestCurveSyncActive = false;
	bool bChestSyncObservedMontagePlaying = false;
	float ChestSyncStartAngleDeg = 0.0f;
	float ChestSyncTargetAngleDeg = 0.0f;
	float ChestSyncElapsedSec = 0.0f;
	float ChestSyncHighestAlpha = 0.0f;
	TWeakObjectPtr<class USkeletalMeshComponent> ChestSyncVisualMesh;
	TWeakObjectPtr<UAnimMontage> ActiveChestSyncMontage;
	TWeakObjectPtr<AActor> CurrentOccupant;
};

// =================================================================================================
// 4. AC_SmartWardrobeActor — 衣柜（基于 NI 容器系统，专用于存放装备/武器/工具 + EI + SmartObject）
// =================================================================================================

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_SmartWardrobeActor : public AC_SmartChestActor
{
	GENERATED_BODY()

public:
	AC_SmartWardrobeActor(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** 允许存入衣柜的装备类物品 Tag（包含其子标签，如 GameItems.Equipment / Weapons / Tools） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Wardrobe", meta = (Categories = "GameItems"))
	FGameplayTagContainer AllowedEquipmentTags;

protected:
	virtual void ApplyContainerPromptAndFilter() override;
};

// =================================================================================================
// 5. AC_SmartFireplaceActor — 壁炉/壁柜（按 F 点火/熄火 + UDSC 真热源取暖 + 摇曳灯光照明 + NS_FirePlace + SmartObject）
// =================================================================================================

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_SmartFireplaceActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_SmartFireplaceActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	// ~Begin IEGA_SmartObjectStationPort
	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override;
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override;
	virtual bool IsStationOccupied() const override { return CurrentOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override { return FGameplayTag(); }
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;
	// ~End IEGA_SmartObjectStationPort

	// ~Begin IEGA_WorldInteractablePort
	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;
	// ~End IEGA_WorldInteractablePort

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Fireplace")
	void SetFireplaceLitAuthoritative(bool bNewLit);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Fireplace")
	void ToggleFireplaceAuthoritative(AActor* InstigatorActor = nullptr);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Fireplace")
	bool IsFireplaceLit() const { return bIsLit; }

	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Fireplace")
	void ConfigureHouseFireplace(FName InHouseId, bool bInStartLit);

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fireplace")
	FName HouseId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_IsLit, Category = "OakhavenTown|Fireplace")
	bool bIsLit = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fireplace|Lighting", meta = (ClampMin = "0.0"))
	float BaseLightIntensity = 4800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fireplace|Lighting", meta = (ClampMin = "100.0"))
	float LightAttenuationRadius = 680.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fireplace|Lighting", meta = (ClampMin = "0.0", ClampMax = "0.6"))
	float FlickerAmplitude = 0.16f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fireplace|VFX")
	TSoftObjectPtr<UNiagaraSystem> FireNiagaraAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fireplace")
	bool bSuppressOverlappingHouseMesh = true;

	/** 点燃或熄灭壁炉时在交互角色表现网格上播放的蒙太奇 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fireplace|Animation")
	TSoftObjectPtr<UAnimMontage> IgniteMontage;

protected:
	UFUNCTION()
	void OnRep_IsLit();

	UFUNCTION()
	void HandleFireplaceInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	void ApplyLitVisualsAndHeat();
	void RefreshFireplacePromptText();
	void ComputeFireplaceApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;
	void BeginFireplaceInteractWithWalk(AActor* InstigatorActor);
	void CommitFireplaceToggleAuthoritative(AActor* InstigatorActor);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> FireplaceMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UNiagaraComponent> FireVFXComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UPointLightComponent> FireLightComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UUDSC_HeatSourceComponent> HeatSourceComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UBoxComponent> InteractionBox = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> FireplaceInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

private:
	float FlickerPhase = 0.0f;
	TWeakObjectPtr<AActor> CurrentOccupant;
	TWeakObjectPtr<AActor> PendingIgniteSuppressedActor;
	FTimerHandle IgniteSuppressRestoreTimerHandle;
	FTimerHandle FireplaceContactTimerHandle;
};

// =================================================================================================
// 6. AC_SmartWindowActor — 智能窗户（双扇窗页开关动画 + EI 交互 + SmartObject + GASP 窗台翻越注册）
// =================================================================================================

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_SmartWindowActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_SmartWindowActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	// ~Begin IEGA_SmartObjectStationPort
	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override;
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override;
	virtual bool IsStationOccupied() const override { return CurrentOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override { return FGameplayTag(); }
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;
	// ~End IEGA_SmartObjectStationPort

	// ~Begin IEGA_WorldInteractablePort
	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;
	// ~End IEGA_WorldInteractablePort

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Window")
	bool ToggleWindowAuthoritative(AActor* InteractorActor);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Window")
	void SetWindowOpenAuthoritative(bool bNewOpen);

	/** 服务端权威执行交互式静止翻窗（校验开窗状态与对侧落脚净空，播放 GASP 静止翻越蒙太奇并同步至全端） */
	bool TryVaultWindowAuthoritative(AActor* VaulterActor);

	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Window")
	void ConfigureHouseWindow(FName InHouseId, EC_SmartPropOwnership InOwnership, FName InOwnerResidentId, bool bInitialOpen);

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "OakhavenTown|Window")
	FName HouseId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "OakhavenTown|Window")
	EC_SmartPropOwnership Ownership = EC_SmartPropOwnership::Player;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "OakhavenTown|Window")
	FName OwnerResidentId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_IsOpen, Category = "OakhavenTown|Window")
	bool bIsOpen = false;

	/** 窗洞半宽（厘米，SM_Window_02 单扇宽 ~44.5cm，双扇总宽 ~88cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Window|Geometry", meta = (ClampMin = "20.0", ClampMax = "120.0"))
	float HalfOpeningWidth = 44.0f;

	/** 窗洞净高（厘米，SM_Window_02 高 ~125.7cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Window|Geometry", meta = (ClampMin = "60.0", ClampMax = "200.0"))
	float OpeningHeight = 125.7f;

	/** 窗扇铰链相对墙体中心面的外移距离（厘米；SM_Window_Wall 半厚 ~18.7cm，铰链装在外窗框表面防止开窗穿墙） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Window|Geometry", meta = (ClampMin = "0.0", ClampMax = "40.0"))
	float ShutterHingeOffsetY = 21.5f;

	/** 窗台 GASP 翻越块厚度（厘米；需 <= 58cm 以匹配 GASP Hurdle/Vault Chooser 范围） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Window|Traversal", meta = (ClampMin = "24.0", ClampMax = "56.0"))
	float SillTraversalDepth = 40.0f;

	/** 开窗外摆角度（度；左扇 +Angle、右扇 -Angle 向 +Y 屋外对称敞开，120° 敞开且与外墙零穿模） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Window|Anim", meta = (ClampMin = "45.0", ClampMax = "165.0"))
	float OpenSwingAngle = 120.0f;

	/** 开关窗扇插值速度（度/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Window|Anim", meta = (ClampMin = "45.0"))
	float SwingSpeedDegPerSec = 260.0f;

	/** BeginPlay 时自动隐藏并禁碰重叠的 BP_House_* 静态窗扇组件（SM_Window_01..04） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Window")
	bool bSuppressOverlappingHouseMesh = true;

	/** 推开或关闭窗户时在交互角色表现网格上播放的蒙太奇 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Window|Anim")
	TSoftObjectPtr<UAnimMontage> WindowInteractMontage;

protected:
	UFUNCTION()
	void OnRep_IsOpen();

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_BeginWindowPropSync(AActor* InstigatorActor, bool bTargetOpen);

	void ClearWindowSyncPrerequisite();
	bool SampleWindowSyncCurveAlpha(float& OutAlpha) const;
	UAnimMontage* ResolveEffectiveWindowMontage() const;

	UFUNCTION()
	void HandleWindowInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	void RefreshWindowGeometry();
	void ApplyWindowCollisionAndTraversalState();
	void RefreshWindowPromptText();
	void SyncAffordanceState();
	void ComputeWindowApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;
	void BeginWindowInteractWithWalk(AActor* InteractorActor, UEI_InteractorComponent* InteractorComp = nullptr);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> LeftShutterPivot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> LeftShutterMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> RightShutterPivot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> RightShutterMesh = nullptr;

	/** 注册为 GASP 可翻越窗台的碰撞盒（开窗时启用 ECC_GameTraceChannel1 阻挡，关窗时禁用并附加 Banned 标签） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UBoxComponent> WindowSillTraversalBox = nullptr;

	/** 窗台顶面双坡屋脊防站立碰撞（55° 陡坡 + WalkableSlope_Unwalkable，仅阻挡 Pawn，杜绝角色踩站窗台窄边；翻窗期间由 GASP 临时忽略） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UBoxComponent> SillAntiStandSlopeOuter = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UBoxComponent> SillAntiStandSlopeInner = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UBoxComponent> InteractionBox = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> WindowInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

private:
	float CurrentSwingDeg = 0.0f;
	bool bWindowCurveSyncActive = false;
	bool bWindowSyncObservedMontagePlaying = false;
	float WindowSyncStartDeg = 0.0f;
	float WindowSyncTargetDeg = 0.0f;
	float WindowSyncElapsedSec = 0.0f;
	float WindowSyncHighestAlpha = 0.0f;
	TWeakObjectPtr<class USkeletalMeshComponent> WindowSyncVisualMesh;
	TWeakObjectPtr<UAnimMontage> ActiveWindowSyncMontage;
	TWeakObjectPtr<AActor> CurrentOccupant;
	TWeakObjectPtr<AActor> PendingWindowSuppressedActor;
	FTimerHandle WindowSuppressRestoreTimerHandle;
	FTimerHandle WindowContactTimerHandle;
};
