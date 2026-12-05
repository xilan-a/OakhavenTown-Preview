// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/NI_InventoryInteractableActor.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "C_TownSurvivalActors.generated.h"

class UAnimMontage;
class UEI_InteractableComponent;
class UEI_InteractorComponent;
class USceneComponent;
class USphereComponent;
class UStaticMesh;
class UStaticMeshComponent;

// =================================================================================================
// 1. AC_MineableOreNodeActor — 可开采矿石节点（铁/铜/金/水晶 + 稿子倍率 + 震动反馈 + 枯竭与再生）
// =================================================================================================

UENUM(BlueprintType)
enum class EC_OreNodeType : uint8
{
	Iron    UMETA(DisplayName = "铁矿"),
	Copper  UMETA(DisplayName = "铜矿"),
	Gold    UMETA(DisplayName = "金矿"),
	Crystal UMETA(DisplayName = "水晶矿")
};

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_MineableOreNodeActor
	: public AActor
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_MineableOreNodeActor();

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

	/** 服务端权威执行一次采矿受击（EI 按 F 与镐子近战挥击均汇聚于此） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Ore")
	bool ApplyMineHit(AActor* InstigatorActor, float Damage = 1.0f);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Ore")
	bool IsDepleted() const { return bIsDepleted; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Ore")
	float GetCurrentHealth() const { return CurrentHealth; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Ore")
	FGameplayTag ResolveOreRewardTag() const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_OreNodeState, Category = "OakhavenTown|Ore")
	EC_OreNodeType OreType = EC_OreNodeType::Iron;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Ore", meta = (ClampMin = "1.0"))
	float MaxHealth = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Ore", meta = (ClampMin = "0.1"))
	float BaseMineDamage = 1.0f;

	/** 持有矿镐工具时的采矿伤害倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Ore", meta = (ClampMin = "1.0"))
	float PickaxeDamageMultiplier = 2.5f;

	/** 是否要求快捷栏手持采矿镐才可开采（默认严格开启） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Ore")
	bool bRequirePickaxeTool = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Ore", meta = (ClampMin = "1"))
	int32 OreYieldOnDeplete = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Ore", meta = (ClampMin = "1.0"))
	float RespawnDelaySeconds = 45.0f;

	/** 可选覆写矿石产出物品 Tag（留空时按 OreType 自动解析 GameItems.Materials.Ore.*） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Ore", meta = (Categories = "GameItems.Materials"))
	FGameplayTag RewardOreItemTag;

	/** 矿镐工具 Tag（默认 GameItems.Tools.Pickaxe） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Ore", meta = (Categories = "GameItems.Tools"))
	FGameplayTag PickaxeToolTag;

	/** 可选自定义矿石静态网格 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Ore|Visual")
	TObjectPtr<UStaticMesh> CustomOreMesh = nullptr;

	/** 交互采矿时触发的采矿蒙太奇 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Ore|Animation")
	TSoftObjectPtr<UAnimMontage> MineMontage;

protected:
	UFUNCTION()
	void OnRep_OreNodeState();

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_PlayMineHitShake(FVector HitFromWorldLocation);

	UFUNCTION()
	void HandleMineInteracted(
		UEI_InteractorComponent* Interactor,
		UEI_InteractableComponent* Interactable,
		bool bIsLocal);

	void HandleRespawnOreNode();
	void RefreshOreVisualAndPrompt();
	void GrantOreRewardToMiner(AActor* InstigatorActor);
	bool DoesMinerHoldPickaxe(const AActor* InstigatorActor) const;
	FText GetOreDisplayName() const;
	void ComputeOreApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> OreMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USphereComponent> InteractionSphere = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> MineInteractable = nullptr;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing = OnRep_OreNodeState, Category = "OakhavenTown|Ore")
	float CurrentHealth = 4.0f;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing = OnRep_OreNodeState, Category = "OakhavenTown|Ore")
	bool bIsDepleted = false;

private:
	FTimerHandle RespawnTimerHandle;
	FTimerHandle PendingOreImpactTimerHandle;
	FVector BaseMeshScale = FVector::OneVector;
	FVector HitShakeAxis = FVector::RightVector;
	float HitShakeTimeRemaining = 0.0f;
	float HitShakeDuration = 0.28f;
};

// =================================================================================================
// 2. AC_ForageBushActor — 可采集野生浆果/草药灌木（EI 交互 + 采集蒙太奇 + 冷却再生）
// =================================================================================================

UENUM(BlueprintType)
enum class EC_ForageBushType : uint8
{
	Berry UMETA(DisplayName = "野生浆果丛"),
	Herb  UMETA(DisplayName = "野生草药丛")
};

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_ForageBushActor
	: public AActor
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_ForageBushActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Forage")
	bool TryForageAuthoritative(AActor* InstigatorActor);

	/** 服务端权威触发动画优先采摘：先播放采摘动画并保持灌木完好可见，待动画完成后再结算入包 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Forage")
	bool BeginForageWithAnimationAuthoritative(AActor* InstigatorActor, UEI_InteractableComponent* Interactable = nullptr);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Forage")
	bool IsHarvested() const { return bIsHarvested; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Forage")
	bool IsForagingInProgress() const { return bIsForagingInProgress; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Forage")
	float GetLastScheduledForageDuration() const { return LastScheduledForageDuration; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Forage")
	FGameplayTag ResolveForageRewardTag() const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_ForageState, Category = "OakhavenTown|Forage")
	EC_ForageBushType BushType = EC_ForageBushType::Berry;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Forage", meta = (ClampMin = "1"))
	int32 ForageYield = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Forage", meta = (ClampMin = "1.0"))
	float RespawnCooldownSeconds = 30.0f;

	/** 可选覆写采集产出物品 Tag（留空时按 BushType 解析 GameItems.Materials.Berry / Herb） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Forage", meta = (Categories = "GameItems.Materials"))
	FGameplayTag RewardItemTag;

	/** 可选自定义灌木静态网格 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Forage|Visual")
	TObjectPtr<UStaticMesh> CustomBushMesh = nullptr;

	/** 采集灌木时触发的蒙太奇 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Forage|Animation")
	TSoftObjectPtr<UAnimMontage> ForageMontage;

protected:
	UFUNCTION()
	void OnRep_ForageState();

	UFUNCTION()
	void HandleForageInteracted(
		UEI_InteractorComponent* Interactor,
		UEI_InteractableComponent* Interactable,
		bool bIsLocal);

	void HandlePendingForageComplete();
	void HandleRespawnBush();
	void RefreshBushVisualAndPrompt();
	FText GetForageDisplayName() const;
	void ComputeBushApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> BushMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USphereComponent> InteractionSphere = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> ForageInteractable = nullptr;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing = OnRep_ForageState, Category = "OakhavenTown|Forage")
	bool bIsHarvested = false;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing = OnRep_ForageState, Category = "OakhavenTown|Forage")
	bool bIsForagingInProgress = false;

private:
	FTimerHandle RespawnTimerHandle;
	FTimerHandle PendingForageTimerHandle;
	TWeakObjectPtr<AActor> PendingForageInstigator;
	float LastScheduledForageDuration = 1.1f;
	FVector BaseBushScale = FVector(1.5f, 1.5f, 1.5f);
};

// =================================================================================================
// 3. AC_TownArmorySupplyActor — 军械架/工具与补给箱（NI 容器或一键套装派发器）
// =================================================================================================

USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_SupplyGrantEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory", meta = (ClampMin = "1"))
	int32 Quantity = 1;
};

UENUM(BlueprintType)
enum class EC_ArmorySupplyKitPreset : uint8
{
	Custom             UMETA(DisplayName = "自定义清单"),
	FirearmsAndAmmo    UMETA(DisplayName = "全枪械与弹药套装"),
	MeleeWeapons       UMETA(DisplayName = "全冷兵器与投掷武器套装"),
	SurvivalAndFarming UMETA(DisplayName = "全生存与农耕工具/种子套装"),
	TavernFoodAndDrinks UMETA(DisplayName = "酒馆饮食与药水补给套装")
};

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_TownArmorySupplyActor
	: public ANI_InventoryInteractableActor
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_TownArmorySupplyActor(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnInventoryInteracted_Implementation(AActor* Interactor) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	/** 服务端权威将 SupplyEntries 填充进本 Actor 的 NI 容器库存 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Armory")
	void PopulateSupplyContainer();

	/** 服务端权威将整套补给直接发放到目标角色背包（用于一键派发模式） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Armory")
	bool DispenseKitToActor(AActor* RecipientActor);

	/** 配置主题补给预设并按需刷新容器与提示文本 */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Armory")
	void ConfigureSupplyPreset(EC_ArmorySupplyKitPreset InPreset, bool bInInstantDispenser = false);

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory")
	EC_ArmorySupplyKitPreset KitPreset = EC_ArmorySupplyKitPreset::FirearmsAndAmmo;

	/** 可配置的补给物品条目列表；留空且 bAutoPopulatePresetIfEmpty=true 时按 KitPreset 自动生成 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory")
	TArray<FC_SupplyGrantEntry> SupplyEntries;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory", meta = (ClampMin = "4", ClampMax = "60"))
	int32 ContainerSlotCount = 24;

	/** 为 false 时作为标准 NI 容器打开自由拿取；为 true 时交互后由服务端直接一键发放整套补给 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory")
	bool bInstantKitDispenser = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory", meta = (ClampMin = "0.5"))
	float DispenserCooldownSeconds = 5.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory")
	bool bAutoPopulatePresetIfEmpty = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory")
	FText SupplyDisplayText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory")
	FText SupplyTooltipText;

	/** 打开军械架/补给箱时触发的交互蒙太奇 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory|Animation")
	TSoftObjectPtr<UAnimMontage> OpenSupplyMontage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory|Animation", meta = (ClampMin = "35.0", ClampMax = "115.0"))
	float LidOpenAngleDeg = 76.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Armory|Animation", meta = (ClampMin = "45.0"))
	float LidSwingSpeedDegPerSec = 240.0f;

	UPROPERTY(ReplicatedUsing = OnRep_SupplyLidOpen)
	bool bIsSupplyLidOpen = false;

protected:
	UFUNCTION()
	void OnRep_SupplyLidOpen();

	UFUNCTION()
	void HandleSupplyInventoryLockChanged(AActor* Interactor, bool bLocked);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_BeginSupplyLidSync(AActor* InstigatorActor, bool bTargetOpen);

	void InitializeSplitSupplyLidVisuals();
	void ApplySupplyLidRotation(float AngleDeg);
	void ClearSupplySyncPrerequisite();
	bool SampleSupplySyncCurveAlpha(float& OutAlpha) const;
	UAnimMontage* ResolveEffectiveSupplyMontage() const;
	void BuildPresetEntries(EC_ArmorySupplyKitPreset Preset, TArray<FC_SupplyGrantEntry>& OutEntries) const;
	void RefreshSupplyPromptText();
	FText ResolveDefaultDisplayText() const;
	FText ResolveDefaultTooltipText() const;
	void ComputeSupplyApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> ChestLidPivot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> ChestLidMesh = nullptr;

private:
	float CurrentLidAngleDeg = 0.0f;
	float SupplyLidLiftSign = 1.0f;
	bool bHasSplitSupplyLid = false;
	bool bSupplyCurveSyncActive = false;
	bool bSupplySyncObservedMontagePlaying = false;
	float SupplySyncStartAngleDeg = 0.0f;
	float SupplySyncTargetAngleDeg = 0.0f;
	float SupplySyncElapsedSec = 0.0f;
	float SupplySyncHighestAlpha = 0.0f;
	TWeakObjectPtr<class USkeletalMeshComponent> SupplySyncVisualMesh;
	TWeakObjectPtr<UAnimMontage> ActiveSupplySyncMontage;
	bool bContainerPopulated = false;
	TMap<TWeakObjectPtr<AActor>, double> LastDispenseTimeByActor;
};
