// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "GameFramework/Actor.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "HB_BuildStationActor.generated.h"

class USceneComponent;
class UStaticMeshComponent;

/**
 * 建造台 Actor 基类。实现 IHB_InteractableTarget 通用交互意图，
 * 视觉部分由蓝图子类负责（替换 StaticMesh / 加 Niagara / 加贴图）。
 */
UCLASS(BlueprintType, Blueprintable, meta=(DisplayName="HB Build Station Actor"))
class HOMELANDBUILDER_API AHB_BuildStationActor : public AActor, public IHB_InteractableTarget
{
	GENERATED_BODY()

public:
	AHB_BuildStationActor();

	virtual void OnConstruction(const FTransform& Transform) override;

	//~ Begin IHB_InteractableTarget
	virtual bool CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const override;
	virtual void ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag) override;
	//~ End IHB_InteractableTarget

	/** 设置绑定的目标地皮（供关卡放置或自动化配置使用） */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildStation")
	void SetTargetParcel(AParcelRuntimeActor* InParcel) { TargetParcel = InParcel; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildStation")
	AParcelRuntimeActor* GetTargetParcel() const { return TargetParcel.Get(); }

	/** 解析目标地皮（优先显式 TargetParcel，否则按包围盒距离查找 30 米内最近地皮） */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildStation")
	AParcelRuntimeActor* ResolveTargetParcel() const;

protected:
	/** 目标地皮（若未指定，交互时自动寻找距离边界 30 米内的最近地皮） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|BuildStation")
	TSoftObjectPtr<AParcelRuntimeActor> TargetParcel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|BuildStation")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|BuildStation")
	TObjectPtr<UStaticMeshComponent> StaticMesh;
};
