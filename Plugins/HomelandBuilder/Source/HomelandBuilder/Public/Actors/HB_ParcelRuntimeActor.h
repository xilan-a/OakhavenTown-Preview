// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Types/HB_LayoutTypes.h"
#include "Types/HB_ParcelTypes.h"
#include "Modules/HB_PlacementRule.h"
#include "GameFramework/Actor.h"
#include "HB_ParcelRuntimeActor.generated.h"

class UBoxComponent;
class UMaterialInstanceDynamic;
class USceneComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UHB_BuildReplicationComponent;
class UHB_InstancedLayoutRendererComponent;
class UHB_ActorLayoutRendererComponent;

UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AParcelRuntimeActor : public AActor
{
	GENERATED_BODY()

public:
	AParcelRuntimeActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
#endif

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void SetParcelDefinition(const FParcelDefinition& InParcelDefinition);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	FParcelDefinition GetParcelDefinition() const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void SetRuntimeState(const FParcelRuntimeState& InRuntimeState);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	FParcelRuntimeState GetRuntimeState() const;

	/** Authority-only: replaces all replicated items with the given snapshot (used by save loading / migration). */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void SetLayoutState(const FBuildLayoutState& InLayoutState);

	/** Returns a layout snapshot composed from the replicated FastArray. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	FBuildLayoutState GetLayoutState() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	UHB_BuildReplicationComponent* GetBuildReplicationComponent() const { return BuildReplicationComponent; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	UHB_InstancedLayoutRendererComponent* GetInstancedLayoutRenderer() const { return InstancedLayoutRenderer; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	UHB_ActorLayoutRendererComponent* GetActorLayoutRenderer() const { return ActorLayoutRenderer; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	FBuildPlacementContext MakePlacementContext() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	bool IsParcelEditable() const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void RefreshParcelVisualization();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void SetParcelVisualFlags(bool bInShowBoundary, bool bInShowEditableMarker);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	bool ShouldShowBoundary() const { return bShowBoundary; }

	FBox GetParcelWorldBounds() const;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION()
	void OnRep_ParcelDefinition();

	/** OnRep for RuntimeState — refresh boundary / marker / UI when budget/editable changes. */
	UFUNCTION()
	void OnRep_RuntimeState();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder")
	TObjectPtr<UBoxComponent> BoundaryComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder")
	TObjectPtr<UTextRenderComponent> MarkerComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder")
	TObjectPtr<UHB_BuildReplicationComponent> BuildReplicationComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder")
	TObjectPtr<UHB_InstancedLayoutRendererComponent> InstancedLayoutRenderer;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder")
	TObjectPtr<UHB_ActorLayoutRendererComponent> ActorLayoutRenderer;

	UPROPERTY(ReplicatedUsing=OnRep_ParcelDefinition, EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="本地皮的静态定义（边界/所有权/允许模板/插槽/房间）。运行时通过 SetParcelDefinition 同步。"))
	FParcelDefinition ParcelDefinition;

	UPROPERTY(ReplicatedUsing=OnRep_RuntimeState, EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="本地皮的运行时状态（建造阶段、是否可编辑、预算余量、修订号）。复制给所有客户端，便于 UI/Marker/可编辑性判断。"))
	FParcelRuntimeState RuntimeState;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="是否在编辑器与游戏中显示边界包围盒（仅可视化辅助，不影响逻辑）。"))
	bool bShowBoundary = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="是否显示「可编辑」文本标记（用于调试/策划快速识别哪个地皮当前可建）。"))
	bool bShowEditableMarker = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ClampMin="100.0", ToolTip="地皮最大可建造高度（厘米），用于包围盒边界可视化与世界包围盒计算。"))
	float MaxBuildHeight = 1000.f;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> BoundaryEdgeComponents;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BoundaryEdgeMaterial;

	/** 上一次注册到 ParcelRegistry / LayoutPresentationSubsystem 时的 ParcelId，用于 OnRep_ParcelDefinition 变更时注销旧键。 */
	FParcelId LastRegisteredParcelId;

	void UpdateBoundaryComponent();
	void UpdateBoundaryEdgeComponents(bool bShouldShowPolygonEdges);
	void UpdateMarkerComponent();
};
