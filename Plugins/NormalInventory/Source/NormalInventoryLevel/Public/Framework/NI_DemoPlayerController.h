// Copyright @Cooker Dev / NormalInventory

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "NI_DemoPlayerController.generated.h"

class UNI_InventoryBaseComponent;
class UNI_DemoControlCenterWidget;
class UNI_HotbarWidget;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UEI_InteractionKey;
class ANI_ItemBaseActor;

UENUM()
enum class ENI_DemoControlServerAction : uint8
{
	AddMoney,
	SubMoney,
	ClearInventory,
	FillInventory,
	TryAddItemByTag,
	TryAddItemAtomic,
	SpawnPickupInWorld,
	ApplyInscription,
	ApplyPriceOverride,
	SpawnIdenticalFireFernFruit,
	SpawnDifferentFireFernFruit,
	SetInventorySlotCount,
	SetHotbarSlotCount,
	SortLightweightInventory,
	FilterSlots0to2Tools,
	FilterBlacklistRedPotion,
	FilterAllowCraftablesOnly,
	FilterClearAll,
	CommitItemUse,
	CommitItemUseAutoReload,
	ReloadMagazine,
	ApplyDurabilityLoss25,
	CommitEquippedItemUse,
	ReloadEquippedMagazine,
	ApplyEquippedDurabilityLoss25,
	SetSimulateOverTimeDrain,
	SetAutoSyncHeldItem,
	SetSuppressExternalSwordMesh,
	SetEnableCustomItemUseHandler,
	LightweightAddSeed50,
	LightweightRemoveSeed20,
	LightweightAddWeaponFail,
	TransferPotionsToChest,
	TransferSeedByPersistentId,
	SetMaxInteractionDistance,
	SetLockTimeoutSeconds,
	SpawnDummyAcquireLock,
	DestroyDummyHoldingLock,
	RefreshLockHeartbeat,
	SendMaliciousShopCommand,
	SaveWorldInventories,
	LoadWorldInventories,
	InjectCorruptedSaveData,
	ClaimLostAndFound,
	ForceIncrementServerRevision15,
	SendDuplicateCommandId,
	BindSelfNestingContainerId,
	SimulatePhysicsDrift,
	FilterSlots0to19BlockSeed,
	FilterSlots0to4BlockWeapons,
	SortByPriceDescending,
	ResetWorldState,
	SimulatePredictionRejectRollback,
	DropSelectedHotbarItem
};

/**
 * NormalInventory 演示关卡专用 PlayerController。
 * 挂载双库存组件（MainInventory 与 BuildingLightweightInventory），
 * 并提供全套快捷键绑定（E/F, B/I, 1-9, 滚轮, LMB, R, Tab/~）及多人 Server RPC。
 */
UCLASS()
class NORMALINVENTORYLEVEL_API ANI_DemoPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ANI_DemoPlayerController();

	UFUNCTION(BlueprintPure, Category = "Demo|Inventory")
	UNI_InventoryBaseComponent* GetMainInventory() const { return MainInventory; }

	UFUNCTION(BlueprintPure, Category = "Demo|Inventory")
	UNI_InventoryBaseComponent* GetBuildingLightweightInventory() const { return BuildingLightweightInventory; }

	UFUNCTION(BlueprintPure, Category = "Demo|UI")
	UNI_DemoControlCenterWidget* GetControlCenterWidget() const { return ControlCenterWidget; }

	UFUNCTION(BlueprintCallable, Category = "Demo|UI")
	void ToggleControlCenterWidget();

	UFUNCTION(BlueprintPure, Category = "Demo|Authority")
	bool IsDemoAdmin() const { return bIsDemoAdmin; }

	void SetDemoAdmin(bool bInAdmin);
	bool IsDemoAdminAuthorized() const;

	// 供 UNI_DemoControlCenterWidget 调用的全端同步 RPC 接口
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_TeleportPlayer(FVector TargetLocation, FRotator TargetRotation);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_ExecuteDemoAction(
		ENI_DemoControlServerAction Action,
		FGameplayTag TagParam = FGameplayTag(),
		int32 IntParam = 0,
		float FloatParam = 0.0f,
		const FString& StrParam = TEXT(""),
		UNI_InventoryBaseComponent* TargetInvParam = nullptr);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_UpdateShopAndSecurityConfig(
		UNI_InventoryBaseComponent* TargetInv,
		bool bIsShop,
		bool bCanSell,
		bool bCanBuy,
		bool bInfinite,
		bool bStoresPurchased,
		bool bRequiresMoney,
		bool bAllowFreeBuy,
		bool bAllowZeroSell,
		bool bRequireLOS);

	UFUNCTION(Client, Reliable)
	void Client_AppendAuditLog(const FString& Category, const FString& Message, FLinearColor Color);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void ReceivedPlayer() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void SetupInputComponent() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory")
	TObjectPtr<UNI_InventoryBaseComponent> MainInventory;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory")
	TObjectPtr<UNI_InventoryBaseComponent> BuildingLightweightInventory;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Demo|UI")
	TSoftClassPtr<UNI_DemoControlCenterWidget> ControlCenterWidgetClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Demo|Interaction")
	TSoftObjectPtr<UEI_InteractionKey> DefaultInteractKey;

	UPROPERTY(Replicated)
	bool bIsDemoAdmin = false;

	UPROPERTY(Transient)
	TObjectPtr<UEI_InteractionKey> ResolvedInteractKey;

	UPROPERTY(Transient)
	TObjectPtr<UNI_DemoControlCenterWidget> ControlCenterWidget;

	UPROPERTY(Transient)
	TObjectPtr<UNI_HotbarWidget> HotbarHUDWidget;

	UPROPERTY(Transient)
	TObjectPtr<AActor> ServerSpawnedDummyActor;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> CachedColorSurfaceMaterial;

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_CommitItemUse();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SecondaryUseInput();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_ReloadMagazine();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_InteractInput(bool bPressed);

	UFUNCTION()
	void HandleMainInventoryMenuToggled(bool bIsOpen);

private:
	void HandleInteractPressed();
	void HandleInteractReleased();
	void HandleToggleInventoryMenu();
	void HandleEscapePressed();
	void HandleDropSelectedHotbarItem();
	void HandleHotbarSelect1();
	void HandleHotbarSelect2();
	void HandleHotbarSelect3();
	void HandleHotbarSelect4();
	void HandleHotbarSelect5();
	void HandleHotbarSelect6();
	void HandleHotbarSelect7();
	void HandleHotbarSelect8();
	void HandleHotbarSelect9();
	void HandleHotbarCycleUp();
	void HandleHotbarCycleDown();
	void HandleItemUse();
	void HandleSecondaryUse();
	void HandleItemReload();
	void HandleJumpPressed();
	void HandleJumpReleased();
	void HandleMouseTurn(float Value);
	void HandleMouseLookUp(float Value);
	UEI_InteractionKey* ResolveInteractKey();
	UMaterialInterface* ResolveColorSurfaceMaterial();
	void HandleWorldActorSpawned(AActor* SpawnedActor);
	void ApplyDemoPickupStyling(ANI_ItemBaseActor* PickupActor);

	FDelegateHandle ActorSpawnedHandle;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FNI_DemoLevelBugFixesRegressionTest;
	friend class FNI_DemoLevelMultiplayerAndControlFixesTest;
#endif
};
