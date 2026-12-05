// Copyright @Cooker Dev / NormalInventory

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AbilitySystemInterface.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Ports/NI_ItemUseHandlerInterface.h"
#include "Types/NI_ItemManifest.h"
#include "GameplayTagContainer.h"
#include "NI_DemoCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UActorComponent;
class UAbilitySystemComponent;
class UNI_HeldItemVisualComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMesh;
class APlayerController;
struct FGameplayEventData;

USTRUCT()
struct FNI_DemoEquippedSlotEntry
{
	GENERATED_BODY()

	UPROPERTY(meta = (Categories = "Equipment.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY()
	FNI_ItemManifest Manifest;
};

/**
 * NormalInventory 演示与 QA 边界测试关卡专用 Character。
 * 挂载 InteractorComponent 与 HeldItemVisualComponent，
 * 实现 INI_EquipmentProviderInterface 与 INI_ItemUseHandlerInterface。
 */
UCLASS()
class NORMALINVENTORYLEVEL_API ANI_DemoCharacter : public ACharacter,
                                                   public IAbilitySystemInterface,
                                                   public INI_EquipmentProviderInterface,
                                                   public INI_ItemUseHandlerInterface
{
	GENERATED_BODY()

public:
	ANI_DemoCharacter();

	void MoveForward(float Value);
	void MoveRight(float Value);

	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	//~ Begin IAbilitySystemInterface
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override { return AbilitySystemComponent; }
	//~ End IAbilitySystemInterface

	UActorComponent* GetInteractorComponent() const { return InteractorComponent; }
	UNI_HeldItemVisualComponent* GetHeldItemVisualComponent() const { return HeldItemVisualComponent; }
	bool IsTorchLit() const { return bIsTorchLit; }
	bool ToggleOrUseSecondaryHandAction(class ANI_DemoPlayerController* RequestingPC);

	//~ Begin INI_EquipmentProviderInterface
	virtual bool CanEquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const override;
	virtual FNI_EquipmentOperationResult EquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest) override;
	virtual FNI_EquipmentOperationResult UnequipItem(AActor* TargetActor, const FGameplayTag& SlotTag) override;
	virtual bool GetEquippedItemManifest(AActor* TargetActor, const FGameplayTag& SlotTag, FNI_ItemManifest& OutManifest) const override;
	virtual void GetAllEquippedSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const override;
	virtual void GetSupportedEquipmentSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const override;
	//~ End INI_EquipmentProviderInterface

	//~ Begin INI_ItemUseHandlerInterface
	virtual bool CanUseItem(AActor* User, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const override;
	virtual bool UseItem(AActor* User, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) override;
	//~ End INI_ItemUseHandlerInterface

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Demo|QA")
	bool bEnableCustomItemUseHandlerOverride = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Demo|QA")
	bool bSimulateOverTimeDurabilityDrain = false;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USpringArmComponent> SpringArmComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UCameraComponent> CameraComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Interaction")
	TObjectPtr<UActorComponent> InteractorComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UNI_HeldItemVisualComponent> HeldItemVisualComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<class UStaticMeshComponent> OffHandMeshComponent;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual")
	TSoftObjectPtr<UMaterialInterface> OffHandColorSurfaceMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual")
	TSoftObjectPtr<UStaticMesh> OffHandFallbackMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> OffHandMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> CachedOffHandBaseMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CachedOffHandFallbackMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GAS")
	TObjectPtr<UAbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY(ReplicatedUsing = OnRep_EquippedEntries)
	TArray<FNI_DemoEquippedSlotEntry> ReplicatedEquippedEntries;

	UPROPERTY(ReplicatedUsing = OnRep_TorchLit, BlueprintReadOnly, Category = "Equipment")
	bool bIsTorchLit = false;

	UFUNCTION()
	void OnRep_EquippedEntries();

	UFUNCTION()
	void OnRep_TorchLit();

	UFUNCTION()
	void HandleHeldItemTagChanged(FGameplayTag OldHeldItemTag, FGameplayTag NewHeldItemTag);

	void SyncReplicatedEquippedEntries();
	void SyncOffHandVisual();
	void SyncEquipmentGameplayEffects();
	void SyncTorchVisualState();
	bool HasActiveTorchInHand() const;
	APlayerController* ResolveUserPlayerController(AActor* User) const;
	void HandleGameplayEventReceived(FGameplayTag EventTag, const FGameplayEventData* Payload);

private:
	TMap<FGameplayTag, FNI_ItemManifest> EquippedItems;
	float OverTimeDrainAccumulator = 0.0f;
	bool bOffHandMaterialLoadAttempted = false;
};
