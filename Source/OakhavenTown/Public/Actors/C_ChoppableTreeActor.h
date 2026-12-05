// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Ports/EGA_CorePorts.h"
#include "C_ChoppableTreeActor.generated.h"

class AC_ChoppableTreeActor;
class UEGA_SmartObjectAffordanceComponent;
class UEI_InteractableComponent;
class UEI_InteractorComponent;
class USceneComponent;
class USmartObjectComponent;
class USphereComponent;
class UStaticMesh;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class EC_ChoppableTreeState : uint8
{
	Standing,
	Falling,
	Stump
};

/** 橡木港可砍伐树种分类（方案 C：决定血量、提示文案、受击震落与砍倒掉落物） */
UENUM(BlueprintType)
enum class EC_TreeSpecies : uint8
{
	Oak         UMETA(DisplayName = "橡树 (普通原木)"),
	Pine        UMETA(DisplayName = "针叶松 (松木/松脂)"),
	AppleFruit  UMETA(DisplayName = "苹果树 (木材/苹果/树苗)"),
	OrangeFruit UMETA(DisplayName = "橙子树 (木材/甜橙/树苗)"),
	MagicWillow UMETA(DisplayName = "荧光蓝柳 (魔法木/荧光树液)")
};

/** 树木砍伐掉落条目 */
USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_TreeDropEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (ClampMin = "1"))
	int32 MinCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (ClampMin = "1"))
	int32 MaxCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DropChance = 1.0f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FC_OnChoppableTreeFelled,
	AC_ChoppableTreeActor*, TreeActor,
	AActor*, InstigatorActor,
	int32, WoodYield);

/**
 * 动态物化的可砍伐树木 Actor（由 UC_ChoppableTreeSubsystem 从 InstancedFoliageActor HISM 按需切换）。
 * 同时支持：
 * 1. 玩家通过 ExampleInteraction（按 F）或近战伤害（TakeDamage / ApplyChopHit）砍伐并按树种获得对应林产与果实；
 * 2. EmbodiedGameAgent NPC 通过 UE 5.9 SmartObject 自动发现、占槽、走近并周期性伐木直至树木倒下；
 * 3. 多人权威状态同步（树种配置、受击晃动、倾倒方向、风格化真实树桩、客户端本地 HISM 隐藏/恢复）。
 */
UCLASS(BlueprintType, Blueprintable)
class OAKHAVENTOWN_API AC_ChoppableTreeActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_ChoppableTreeActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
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

	/** 服务端由 UC_ChoppableTreeSubsystem 在动态物化时绑定源 HISM 树信息与树种 */
	void InitializeFromForestEntry(
		uint32 InTreeStableHash,
		UStaticMesh* InTreeMesh,
		const FVector& InMeshScale,
		EC_TreeSpecies InTreeSpecies = EC_TreeSpecies::Oak,
		bool bStartAsStump = false);

	/** 服务端权威执行一次砍伐受击（玩家交互、近战命中、NPC SmartObject 伐木均汇聚于此） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Tree")
	bool ApplyChopHit(AActor* InstigatorActor, float Damage = 1.0f);

	/** 标记销毁时是否让所有端恢复底层 HISM 实例（未砍完退化回 HISM 或跨日再生时为 true） */
	void SetRestoreHISMOnDestroy(bool bRestore) { bRestoreHISMOnDestroy = bRestore; }

	uint32 GetTreeStableHash() const { return TreeStableHash; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Tree")
	int32 GetTreeStableHashSigned() const { return static_cast<int32>(TreeStableHash); }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Tree")
	EC_ChoppableTreeState GetTreeState() const { return TreeState; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Tree")
	EC_TreeSpecies GetTreeSpecies() const { return TreeSpecies; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Tree")
	bool IsIntactUntouched() const { return TreeState == EC_ChoppableTreeState::Standing && CurrentHealth >= MaxHealth - KINDA_SMALL_NUMBER; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Tree")
	float GetCurrentHealth() const { return CurrentHealth; }

	/** 树木被砍倒时在服务端广播 */
	UPROPERTY(BlueprintAssignable, Category = "OakhavenTown|Tree")
	FC_OnChoppableTreeFelled OnTreeFelled;

public:
	/** 砍倒所需受击血量（按树种自动配置，默认 3 次） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (ClampMin = "1.0"))
	float MaxHealth = 3.0f;

	/** 每次普通交互/NPC 挥砍造成的伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (ClampMin = "0.1"))
	float ChopDamagePerHit = 1.0f;

	/** 玩家/NPC 持有斧头工具时的伤害倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (ClampMin = "1.0"))
	float AxeDamageMultiplier = 2.0f;

	/** 是否强制要求手持/背包拥有斧头才可砍伐 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree")
	bool bRequireAxeTool = false;

	/** 砍倒后主木材产出数量（兼容外部委托） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (ClampMin = "1"))
	int32 WoodYieldOnFell = 3;

	/** 主产出木材物品 Tag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (Categories = "GameItems.Materials"))
	FGameplayTag WoodRewardItemTag;

	/** 按树种生效的完整掉落列表（支持主木材 + 树脂/水果/树苗/荧光树液等） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree")
	TArray<FC_TreeDropEntry> SpeciesDropTable;

	/** 果树受击晃动时概率掉落的果实 Tag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (Categories = "GameItems"))
	FGameplayTag HitShakeFruitTag;

	/** 果树每次受击震落果实的概率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HitShakeFruitChance = 0.0f;

	/** 伐木斧工具 Tag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree", meta = (Categories = "GameItems.Tools"))
	FGameplayTag RequiredToolTag;

	/** NPC 占槽后的自动周期挥砍间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree|NPC", meta = (ClampMin = "0.25"))
	float NPCChopIntervalSeconds = 1.25f;

	/** 倾倒动画时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree|Visual", meta = (ClampMin = "0.2"))
	float FallDurationSeconds = 1.35f;

	/** 倾倒完毕后树干消失转为树桩前的停留时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree|Visual", meta = (ClampMin = "0.0"))
	float PostFallFadeDelaySeconds = 0.8f;

	/** 风格化树桩静态网格（默认加载 StylizedIsland SM_TrunkTree） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree|Visual")
	TObjectPtr<UStaticMesh> CustomStumpMesh = nullptr;

protected:
	UFUNCTION()
	void OnRep_TreeBinding();

	UFUNCTION()
	void OnRep_TreeState();

	UFUNCTION()
	void OnRep_CurrentHealth();

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_PlayChopHitFeedback(FVector HitFromWorldLocation);

	UFUNCTION()
	void HandleInteractableUsed(
		UEI_InteractorComponent* Interactor,
		UEI_InteractableComponent* Interactable,
		bool bIsLocal);

	void HandleAffordanceStateChanged();
	void HandleNPCChopTimerTick();
	void HandleFinishFallingToStump();

	void ApplySpeciesProfile();
	FText GetSpeciesDisplayName() const;
	void ApplyReplicatedMeshAndVisuals();
	void UpdateInteractablePromptText();
	void DisableChoppingCapabilities();
	void GrantWoodRewardToChopper(AActor* InstigatorActor);
	void TryGrantShakeFruitOnHit(AActor* InstigatorActor);
	void NotifyLocalHISMVisibility(bool bHideHISM);
	void StartOrStopNPCChopTimer();
	bool DoesChopperHoldAxe(const AActor* InstigatorActor) const;
	void ComputeTreeChopApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> FallPivot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> TreeMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> StumpMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USphereComponent> InteractionSphere = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> ChopInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

	UPROPERTY(ReplicatedUsing = OnRep_TreeBinding)
	uint32 TreeStableHash = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TreeBinding)
	TObjectPtr<UStaticMesh> SourceTreeMesh = nullptr;

	UPROPERTY(ReplicatedUsing = OnRep_TreeBinding)
	FVector SourceTreeScale = FVector::OneVector;

	UPROPERTY(ReplicatedUsing = OnRep_TreeBinding)
	EC_TreeSpecies TreeSpecies = EC_TreeSpecies::Oak;

	UPROPERTY(ReplicatedUsing = OnRep_TreeState)
	EC_ChoppableTreeState TreeState = EC_ChoppableTreeState::Standing;

	UPROPERTY(ReplicatedUsing = OnRep_CurrentHealth)
	float CurrentHealth = 3.0f;

	UPROPERTY(ReplicatedUsing = OnRep_TreeState)
	FVector ReplicatedFallDirection = FVector::ForwardVector;

	UPROPERTY(Replicated)
	bool bRestoreHISMOnDestroy = false;

private:
	bool bLocalHISMHidden = false;
	bool bStumpIsNativeMesh = false;
	float HitShakeElapsed = 0.0f;
	float HitShakeDuration = 0.35f;
	FVector HitShakeAxis = FVector::RightVector;
	float FallElapsed = 0.0f;

	TWeakObjectPtr<AActor> CurrentStationOccupant;
	FTimerHandle NPCChopTimerHandle;
	FTimerHandle FinishFallTimerHandle;
	FTimerHandle PendingChopImpactTimerHandle;
	FDelegateHandle AffordanceStateHandle;
};
