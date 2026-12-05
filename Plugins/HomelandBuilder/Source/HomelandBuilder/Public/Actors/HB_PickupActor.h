// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "HB_PickupActor.generated.h"

class USceneComponent;
class UStaticMeshComponent;
class USphereComponent;

/**
 * 场景地面可拾取道具 Actor。实现 IHB_InteractableTarget 接口，
 * 玩家对准显示 [F] 拾取 <物品名>，按 F 交互拾入或触发拾取并销毁。
 */
UCLASS(BlueprintType, Blueprintable, meta=(DisplayName="HB Pickup Actor"))
class HOMELANDBUILDER_API AHB_PickupActor : public AActor, public IHB_InteractableTarget
{
	GENERATED_BODY()

public:
	AHB_PickupActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	//~ Begin IHB_InteractableTarget
	virtual bool CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const override;
	virtual void ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag) override;
	//~ End IHB_InteractableTarget

	/** Authority-only execution of pickup logic after client interaction or RPC */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Pickup")
	void ServerExecutePickup(APlayerController* PC);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Pickup")
	UStaticMeshComponent* GetMeshComponent() const { return MeshComponent; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Pickup")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Pickup")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	/** 交互辅助触发球，提供更宽容的准星瞄准判定 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Pickup")
	TObjectPtr<USphereComponent> InteractionSphere;

	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Pickup")
	FText ItemDisplayName;

	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Pickup", meta=(Categories="GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Pickup")
	int32 Quantity = 1;

	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Pickup")
	bool bIsSeed = false;

private:
	bool ShouldTreatAsSeed() const;

	/** 防重入与并发拾取守卫：发放期间与等待销毁期间阻止二次结算 (P1-20) */
	bool bIsBeingPickedUp = false;
};
