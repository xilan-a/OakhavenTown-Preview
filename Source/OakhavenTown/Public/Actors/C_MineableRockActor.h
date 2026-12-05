// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Ports/EGA_CorePorts.h"
#include "C_MineableRockActor.generated.h"

class AC_MineableRockActor;
class UEGA_SmartObjectAffordanceComponent;
class UEI_InteractableComponent;
class UEI_InteractorComponent;
class UMaterialInterface;
class UPointLightComponent;
class USceneComponent;
class USmartObjectComponent;
class USphereComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** 可采集石矿资源类型 */
UENUM(BlueprintType)
enum class EC_RockResourceType : uint8
{
	Stone        UMETA(DisplayName = "普通岩石 (石材/燧石)"),
	CopperOre    UMETA(DisplayName = "铜矿脉 (铜矿/石材)"),
	IronOre      UMETA(DisplayName = "铁矿脉 (铁矿/石材)"),
	Coal         UMETA(DisplayName = "煤矿石 (煤炭/石材)"),
	MagicCrystal UMETA(DisplayName = "魔法水晶矿 (魔法水晶/石材)")
};

/** 矿石采集状态 */
UENUM(BlueprintType)
enum class EC_MineableRockState : uint8
{
	Intact,
	Cracked,
	Depleted
};

/** 通用生存采集掉落条目（矿石/野外采集共用） */
USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_SurvivalDropEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Survival", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Survival", meta = (ClampMin = "1"))
	int32 MinCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Survival", meta = (ClampMin = "1"))
	int32 MaxCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Survival", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DropChance = 1.0f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FC_OnMineableRockDepleted,
	AC_MineableRockActor*, RockActor,
	AActor*, InstigatorActor,
	EC_RockResourceType, ResourceType);

/**
 * 橡木港可采集石材与矿脉 Actor。
 * 支持两种用法：
 * 1. 由 UC_MineableRockSubsystem 从关卡原有 SM_Rock_* 静态岩石按距离动态物化（bManagedByRockSubsystem=true）；
 * 2. 直接放置于场景中的特色矿脉（铜矿、铁矿、煤矿、泻湖魔法水晶矿，独立支持 UDSC 跨日再生）。
 *
 * 多人服务端权威同步：受击震动、开裂状态、枯竭碎石形态、矿镐 2× 效率、NI 物品入包、
 * ExampleInteraction（按 F）与 UE 5.9 SmartObject NPC 自主采矿全链路打通。
 */
UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_MineableRockActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_MineableRockActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(
		float DamageAmount,
		struct FDamageEvent const& DamageEvent,
		class AController* EventInstigator,
		AActor* DamageCauser) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	// ~Begin IEGA_SmartObjectStationPort
	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override;
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override;
	virtual bool IsStationOccupied() const override { return CurrentStationOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentStationOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override;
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

	/** 返回橡木港原生风格化岩石静态网格路径列表（含单岩与岩群，供石矿默认与变体复用） */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Mining|Visual")
	static TArray<FSoftObjectPath> GetNativeStoneRockMeshPaths();

	/** 按矿种应用默认血量、掉落表、网格与光照配置（编辑器装配与运行时通用） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Mining")
	void ConfigureForResourceType(EC_RockResourceType InResourceType, bool bApplyDefaultMesh = true);

	/** 设置单实例自定义网格、缩放与覆写材质（服务端权威同步至所有客户端，并自动适配交互碰撞范围） */
	UFUNCTION(BlueprintCallable, meta = (AutoCreateRefTerm = "InOverrideMaterials"), Category = "OakhavenTown|Mining|Visual")
	void ApplyCustomMeshVisual(
		UStaticMesh* InMesh,
		const FVector& InScale,
		const TArray<UMaterialInterface*>& InOverrideMaterials);

	/** 由 UC_MineableRockSubsystem 在动态物化原生静态岩石/岩群子组件/HISM 实例时初始化 */
	void InitializeFromWorldRockEntry(
		uint32 InRockStableHash,
		UStaticMesh* InRockMesh,
		const FVector& InMeshScale,
		EC_RockResourceType InResourceType = EC_RockResourceType::Stone,
		bool bStartDepleted = false,
		const TArray<UMaterialInterface*>& InOverrideMaterials = TArray<UMaterialInterface*>());

	/** 服务端权威执行一次采矿受击 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Mining")
	bool ApplyMineHit(AActor* InstigatorActor, float Damage = 1.0f);

	/** 服务端权威立即再生为完好矿脉 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Mining")
	void RegrowRockAuthoritative();

	void SetRestoreSourceOnDestroy(bool bRestore) { bRestoreSourceOnDestroy = bRestore; }
	void PrepareSourceRestoreForDestroy();
	uint32 GetRockStableHash() const { return RockStableHash; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Mining")
	EC_MineableRockState GetRockState() const { return RockState; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Mining")
	EC_RockResourceType GetResourceType() const { return ResourceType; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Mining")
	bool IsIntactUntouched() const { return RockState == EC_MineableRockState::Intact && CurrentHealth >= MaxHealth - KINDA_SMALL_NUMBER; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Mining")
	float GetCurrentHealth() const { return CurrentHealth; }

	UPROPERTY(BlueprintAssignable, Category = "OakhavenTown|Mining")
	FC_OnMineableRockDepleted OnRockDepleted;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_RockVisualConfig, Category = "OakhavenTown|Mining")
	EC_RockResourceType ResourceType = EC_RockResourceType::Stone;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Mining", meta = (ClampMin = "1.0"))
	float MaxHealth = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Mining", meta = (ClampMin = "0.1"))
	float MineDamagePerHit = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Mining", meta = (ClampMin = "1.0"))
	float PickaxeDamageMultiplier = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Mining")
	bool bRequirePickaxeTool = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Mining", meta = (Categories = "GameItems.Tools"))
	FGameplayTag RequiredToolTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Mining")
	TArray<FC_SurvivalDropEntry> DropTable;

	/** 独立放置矿脉跨日再生所需天数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Mining", meta = (ClampMin = "1"))
	int32 RegrowAfterDays = 2;

	/** NPC 占槽后的自动周期敲击间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Mining|NPC", meta = (ClampMin = "0.25"))
	float NPCMineIntervalSeconds = 1.35f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> RockPivot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> RockMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> RubbleMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UPointLightComponent> CrystalGlowLight = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USphereComponent> InteractionSphere = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> MineInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

protected:
	UFUNCTION()
	void OnRep_RockVisualConfig();

	UFUNCTION()
	void OnRep_RockState();

	UFUNCTION()
	void OnRep_Health();

	UFUNCTION()
	void HandleInteractableUsed(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	UFUNCTION()
	void HandleAffordanceStateChanged();

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_PlayMineHitFeedback(FVector HitOriginWorld);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_RestoreLocalSourceRock();

	void ApplyDefaultDropTableAndStats(EC_RockResourceType InType);
	void ApplyDefaultMeshForResourceType(EC_RockResourceType InType);
	void FitInteractionComponentsToMeshBounds();
	void RefreshVisualState();
	void UpdateInteractablePromptText();
	bool DoesMinerHoldPickaxe(const AActor* InstigatorActor) const;
	void GrantMineDropsToActor(AActor* InstigatorActor);
	void StartOrStopNPCMineTimer();
	void HandleNPCMineTimerTick();
	void HandleGlobalDayAdvanced(int32 NewDay, FName Reason, bool bIsNaturalRollover);
	void ComputeRockMineApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;

protected:
	UPROPERTY(ReplicatedUsing = OnRep_RockVisualConfig)
	uint32 RockStableHash = 0;

	UPROPERTY(Replicated)
	bool bManagedByRockSubsystem = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_RockVisualConfig, Category = "OakhavenTown|Mining|Visual")
	TObjectPtr<UStaticMesh> SourceRockMesh = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_RockVisualConfig, Category = "OakhavenTown|Mining|Visual")
	FVector SourceRockScale = FVector::OneVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_RockVisualConfig, Category = "OakhavenTown|Mining|Visual")
	TArray<TObjectPtr<UMaterialInterface>> SourceOverrideMaterials;

	UPROPERTY(ReplicatedUsing = OnRep_RockState)
	EC_MineableRockState RockState = EC_MineableRockState::Intact;

	UPROPERTY(ReplicatedUsing = OnRep_Health)
	float CurrentHealth = 4.0f;

	UPROPERTY(Replicated)
	bool bRestoreSourceOnDestroy = false;

private:
	FVector HitShakeOffsetDir = FVector::ForwardVector;
	float HitShakeElapsed = 0.0f;
	float HitShakeDuration = 0.22f;
	bool bPlayingHitShake = false;
	bool bLocalSourceHidden = false;
	int32 DaysSinceDepleted = 0;

	TWeakObjectPtr<AActor> CurrentStationOccupant;
	FTimerHandle NPCMineTimerHandle;
	FTimerHandle PendingMineImpactTimerHandle;
	FDelegateHandle AffordanceStateHandle;
	FDelegateHandle DayAdvancedHandle;
};
