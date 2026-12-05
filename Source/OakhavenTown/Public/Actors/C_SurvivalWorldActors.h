// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/C_MineableRockActor.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Ports/EGA_CorePorts.h"
#include "C_SurvivalWorldActors.generated.h"

class AStaticMeshActor;
class UBoxComponent;
class UEGA_SmartObjectAffordanceComponent;
class UEI_InteractableComponent;
class UEI_InteractorComponent;
class UNI_InventoryBaseComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class USceneComponent;
class USmartObjectComponent;
class USphereComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UUDSC_HeatSourceComponent;

// =================================================================================================
// 1. AC_ForageableNodeActor — 野外可采集资源点（浆果丛 / 野生麦穗 / 草药 / 森林蘑菇 / 荧光菇 / 海岸贝类）
// =================================================================================================

UENUM(BlueprintType)
enum class EC_ForageNodeType : uint8
{
	WildBerry        UMETA(DisplayName = "野生浆果丛"),
	WildWheat        UMETA(DisplayName = "野生小麦穗"),
	WildHerbs        UMETA(DisplayName = "野生草药丛"),
	ForestMushroom   UMETA(DisplayName = "森林野菇"),
	GlowMushroom     UMETA(DisplayName = "荧光蓝菇 (魔法泻湖)"),
	CoastalShellfish UMETA(DisplayName = "海岸贝类潮池")
};

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_ForageableNodeActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_ForageableNodeActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual float TakeDamage(
		float DamageAmount,
		struct FDamageEvent const& DamageEvent,
		class AController* EventInstigator,
		AActor* DamageCauser) override;

	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;

	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override { return OccupyStation(WorkerActor); }
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override { VacateStation(WorkerActor); }
	virtual bool IsStationOccupied() const override { return CurrentOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override;
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;

	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;

	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Forage")
	void ConfigureForNodeType(EC_ForageNodeType InNodeType, bool bApplyDefaultMesh = true);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Forage")
	bool TryForageAuthoritative(AActor* InstigatorActor);

	/** 服务端权威触发动画优先采集：立即播放采摘动画并保持植物可见，待动画结束后再提交采集与发放物品 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Forage")
	bool BeginForageWithAnimationAuthoritative(AActor* InstigatorActor, UEI_InteractableComponent* Interactable = nullptr);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Forage")
	void RegrowAuthoritative();

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Forage")
	bool IsHarvested() const { return bIsHarvested; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Forage")
	bool IsForagingInProgress() const { return bIsForagingInProgress; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Forage")
	float GetLastScheduledForageDuration() const { return LastScheduledForageDuration; }

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_HarvestState, Category = "OakhavenTown|Forage")
	EC_ForageNodeType NodeType = EC_ForageNodeType::WildBerry;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Forage")
	TArray<FC_SurvivalDropEntry> DropTable;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Forage", meta = (ClampMin = "1"))
	int32 RegrowAfterDays = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> IntactMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UPointLightComponent> GlowLight = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USphereComponent> InteractionSphere = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> ForageInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

protected:
	UFUNCTION()
	void OnRep_HarvestState();

	UFUNCTION()
	void HandleForageInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	void ApplyDefaultDropsAndVisuals(EC_ForageNodeType InType, bool bApplyDefaultMesh);
	void RefreshVisualAndPrompt();
	void HandlePendingForageComplete();
	void HandleGlobalDayAdvanced(int32 NewDay, FName Reason, bool bIsNaturalRollover);
	void ComputeForageApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;

protected:
	UPROPERTY(ReplicatedUsing = OnRep_HarvestState)
	bool bIsHarvested = false;

	UPROPERTY(ReplicatedUsing = OnRep_HarvestState)
	bool bIsForagingInProgress = false;

private:
	int32 DaysSinceHarvested = 0;
	float LastScheduledForageDuration = 1.1f;
	TWeakObjectPtr<AActor> CurrentOccupant;
	TWeakObjectPtr<AActor> PendingForageInstigator;
	FTimerHandle PendingForageTimerHandle;
	FDelegateHandle DayAdvancedHandle;
};

// =================================================================================================
// 2. AC_SurvivalCraftingStationActor — 生存加工站（风车磨盘 / 木工台 / 熔炉 / 篝火灶）
// =================================================================================================

UENUM(BlueprintType)
enum class EC_CraftingStationType : uint8
{
	WindmillMillstone  UMETA(DisplayName = "风车石磨 (小麦→面粉/面包)"),
	CarpenterWorkbench UMETA(DisplayName = "木工工作台 (工具/木板)"),
	OreSmelter         UMETA(DisplayName = "矿石熔炉 (铁矿/铜矿+煤→铁锭)"),
	CampfireGrill      UMETA(DisplayName = "营地篝火 (烤鱼/烤面包/炖肉+取暖)")
};

USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_SurvivalItemAmount
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Crafting", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Crafting", meta = (ClampMin = "1"))
	int32 Count = 1;
};

USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_SurvivalRecipe
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Crafting")
	FText RecipeName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Crafting")
	TArray<FC_SurvivalItemAmount> Inputs;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Crafting")
	TArray<FC_SurvivalItemAmount> Outputs;

	/** 为 true 时若玩家背包已持有主产出（如工具类），自动跳过此配方继续匹配后续常规加工配方 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Crafting")
	bool bSkipIfPlayerAlreadyOwnsOutput = false;
};

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_SurvivalCraftingStationActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_SurvivalCraftingStationActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;

	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override { return OccupyStation(WorkerActor); }
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override { VacateStation(WorkerActor); }
	virtual bool IsStationOccupied() const override { return CurrentOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override;
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;

	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;

	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Crafting")
	void ConfigureForStationType(EC_CraftingStationType InStationType, bool bApplyDefaultMesh = true);

	/** 服务端权威尝试执行首个材料满足的配方 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Crafting")
	bool TryCraftNextAvailableRecipe(AActor* InstigatorActor);

	/** 服务端权威触发动画优先加工：先播放加工动画，结束后再扣除材料并发放产出 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Crafting")
	bool BeginCraftWithAnimationAuthoritative(AActor* InstigatorActor, UEI_InteractableComponent* Interactable = nullptr);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Crafting")
	bool IsCraftingInProgress() const { return bIsCraftingInProgress; }

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "OakhavenTown|Crafting")
	EC_CraftingStationType StationType = EC_CraftingStationType::CarpenterWorkbench;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Crafting")
	FText StationDisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Crafting")
	TArray<FC_SurvivalRecipe> Recipes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Crafting")
	bool bEmitHeatAndFireLight = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Crafting")
	TSoftObjectPtr<UNiagaraSystem> FireNiagaraAsset;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> StationMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UNiagaraComponent> FireVFXComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UPointLightComponent> StationLightComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UUDSC_HeatSourceComponent> HeatSourceComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UBoxComponent> InteractionBox = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> CraftInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

protected:
	UFUNCTION()
	void HandleCraftInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	void ApplyDefaultRecipesAndVisuals(EC_CraftingStationType InType, bool bApplyDefaultMesh);
	void RefreshPromptAndThermalState();
	FString BuildRecipeHintSummary() const;
	const FC_SurvivalRecipe* FindFirstCraftableRecipe(const UNI_InventoryBaseComponent* Inv) const;
	void HandlePendingCraftComplete();
	void ComputeStationApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;

private:
	bool bIsCraftingInProgress = false;
	TWeakObjectPtr<AActor> CurrentOccupant;
	TWeakObjectPtr<AActor> PendingCraftInstigator;
	FTimerHandle PendingCraftTimerHandle;
};

// =================================================================================================
// 3. AC_WaterWellActor — 水井取水点（按 F 汲取洁净饮用水，接入 EI + EGA SmartObject）
// =================================================================================================

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_WaterWellActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_WaterWellActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;

	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override { return OccupyStation(WorkerActor); }
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override { VacateStation(WorkerActor); }
	virtual bool IsStationOccupied() const override { return CurrentOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override;
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;

	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|WaterWell")
	bool TryDrawWaterAuthoritative(AActor* InstigatorActor);

	/** 服务端权威触发动画优先打水：先播放汲水动画，动画结束后再入包 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|WaterWell")
	bool BeginDrawWaterWithAnimationAuthoritative(AActor* InstigatorActor, UEI_InteractableComponent* Interactable = nullptr);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|WaterWell")
	bool IsDrawingInProgress() const { return bIsDrawingInProgress; }

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|WaterWell", meta = (Categories = "GameItems"))
	FGameplayTag WaterItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|WaterWell", meta = (ClampMin = "1"))
	int32 WaterYieldPerDraw = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|WaterWell", meta = (ClampMin = "0.5"))
	float DrawCooldownSeconds = 2.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> WellMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UBoxComponent> InteractionBox = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> WellInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

protected:
	UFUNCTION()
	void HandleWellInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	void HandlePendingDrawComplete();
	void ComputeWellApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;

private:
	double LastDrawServerTime = -100.0;
	bool bIsDrawingInProgress = false;
	TWeakObjectPtr<AActor> CurrentOccupant;
	TWeakObjectPtr<AActor> PendingDrawInstigator;
	FTimerHandle PendingDrawTimerHandle;
};

// =================================================================================================
// 4. AC_FishingSpotActor — 港口栈桥与湖畔垂钓点（按 F 垂钓河鱼/贝类，携带鱼竿收益翻倍）
// =================================================================================================

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_FishingSpotActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AC_FishingSpotActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual float TakeDamage(
		float DamageAmount,
		struct FDamageEvent const& DamageEvent,
		class AController* EventInstigator,
		AActor* DamageCauser) override;
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;

	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override { return OccupyStation(WorkerActor); }
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override { VacateStation(WorkerActor); }
	virtual bool IsStationOccupied() const override { return CurrentOccupant.IsValid(); }
	virtual AActor* GetStationOccupantActor() const override { return CurrentOccupant.Get(); }
	virtual FGameplayTag GetStationSkillTag() const override;
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;

	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Fishing")
	bool TryFishAuthoritative(AActor* InstigatorActor);

	/** 服务端权威触发动画优先垂钓：先播放抛竿/摸鱼动画，动画结束后再结算渔获 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Fishing")
	bool BeginFishWithAnimationAuthoritative(AActor* InstigatorActor, UEI_InteractableComponent* Interactable = nullptr);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Fishing")
	bool IsFishingInProgress() const { return bIsFishingInProgress; }

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fishing", meta = (Categories = "GameItems.Tools"))
	FGameplayTag FishingRodTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fishing", meta = (Categories = "GameItems"))
	FGameplayTag PrimaryFishTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fishing", meta = (Categories = "GameItems"))
	FGameplayTag BonusShellfishTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Fishing", meta = (ClampMin = "0.5"))
	float FishCooldownSeconds = 2.5f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> RodMarkerMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> BucketMarkerMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USphereComponent> InteractionSphere = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> FishingInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

protected:
	UFUNCTION()
	void HandleFishInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	void HandlePendingFishReel();
	void HandlePendingFishComplete();
	void ComputeFishingApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const;

private:
	double LastFishServerTime = -100.0;
	bool bIsFishingInProgress = false;
	TWeakObjectPtr<AActor> CurrentOccupant;
	TWeakObjectPtr<AActor> PendingFishInstigator;
	TWeakObjectPtr<UEI_InteractableComponent> PendingFishInteractable;
	FTimerHandle PendingFishReelTimerHandle;
	FTimerHandle PendingFishTimerHandle;
};

// =================================================================================================
// 5. AC_WindmillBladeRotatorActor — 驱动山顶风车叶片（SM_Mill_Fan）持续匀速旋转
// =================================================================================================

UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_WindmillBladeRotatorActor : public AActor
{
	GENERATED_BODY()

public:
	AC_WindmillBladeRotatorActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

public:
	/** 自动搜索周围风车叶片 SM_Mill_Fan 的最大半径 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Windmill", meta = (ClampMin = "100.0"))
	float SearchRadiusCm = 3000.0f;

	/** 每秒旋转角度（度/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Windmill")
	float RotationSpeedDegPerSec = 24.0f;

	/** 局部旋转轴（默认沿局部 Y 轴旋转风车帆翼） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Windmill")
	FVector LocalRotationAxis = FVector(0.0f, 1.0f, 0.0f);

private:
	void TryBindBladeActor();

	TWeakObjectPtr<AStaticMeshActor> BoundBladeActor;
	float RetryBindElapsed = 0.0f;
};
