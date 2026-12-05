// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "HBF_AdvanceDayConsole.generated.h"

class UStaticMeshComponent;

/**
 * 展厅农耕时间推进交互控制台
 * 玩家按 [F] 交互推进 1 个游戏日，触发全区土壤湿度衰减与作物生长演进。
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHBF_AdvanceDayConsole : public AActor, public IHB_InteractableTarget
{
	GENERATED_BODY()

public:
	AHBF_AdvanceDayConsole();

	virtual void OnConstruction(const FTransform& Transform) override;

	//~ Begin IHB_InteractableTarget
	virtual bool CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const override;
	virtual void ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag) override;
	//~ End IHB_InteractableTarget

	/** Returns the server-authoritative number of days this console advances per interaction. */
	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|AdvanceDay")
	int32 GetDaysToAdvancePerInteract() const { return FMath::Clamp(DaysToAdvancePerInteract, 1, 30); }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HomelandBuilder|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HomelandBuilder|Components")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|AdvanceDay")
	int32 DaysToAdvancePerInteract = 1;
};
