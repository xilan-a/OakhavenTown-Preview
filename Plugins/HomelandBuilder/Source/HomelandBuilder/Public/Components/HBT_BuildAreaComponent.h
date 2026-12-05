// Copyright @Xilan

#pragma once

#include "Components/SceneComponent.h"
#include "Types/HBT_TemplateTypes.h"
#include "Engine/TimerHandle.h"
#include "UObject/SoftObjectPtr.h"
#include "HBT_BuildAreaComponent.generated.h"

class AActor;
class AHBT_TemplateParcelActor;
class UHBT_OrderReplicationComponent;
class ULevelStreamingDynamic;

/**
 * 模板建造的可视化与空气墙管理（每地皮一个）。
 *
 * 行为：
 *  - BeginPlay 时挂到所属 Parcel 的 UHBT_OrderReplicationComponent::OnOrderChangedNative；
 *  - 状态切换时执行：
 *      None      -> 显示 EmptyStageActor（默认空气墙，玩家不可进入）
 *      Building  -> 替换为 ConstructionStageActorClass（脚手架，仍阻挡）
 *      Completed -> 隐藏围挡 + 显示完成态：
 *                    - 优先 SpawnActor(CompletedActorClass)（服务端 SpawnActor，自动复制；推荐 PackedLevelActor）
 *                    - 兜底  在每客户端本地 LoadLevelInstance(CompletedTemplateLevel)
 *  - 服务端在 SpawnActor 后通过 OrderComp->ServerSetCompletedActorId() 回填 GUID，
 *    便于取消/拆除时清理已生成的 Actor 实体。
 *
 * 网络模型：
 *  - 已 SpawnActor 的 Actor 走 UE 自动复制（在服务端 SpawnActor 即可，前提是其 bReplicates=true）；
 *  - LevelStreamingDynamic 是客户端本地路径（每端各自加载，不参与复制）；
 *  - 围挡 / 脚手架 由各端在 OnOrderChanged 时本地 SpawnActor（不需要复制）。
 */
UCLASS(BlueprintType, ClassGroup=("HomelandBuilder|Template"), meta=(BlueprintSpawnableComponent))
class HOMELANDBUILDER_API UHBT_BuildAreaComponent : public USceneComponent
{
	GENERATED_BODY()

public:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FHBT_Audit2_RepairNeededScaffoldPriorityTest;
#endif

	UHBT_BuildAreaComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 强制刷新当前阶段可视化（用于 SaveGame 加载完成后或编辑器测试）。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|BuildArea")
	void RefreshVisualization();

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|BuildArea")
	EHBT_OrderState GetCurrentVisualizedState() const { return VisualizedState; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|BuildArea")
	AHBT_TemplateParcelActor* GetOwningParcel() const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|BuildArea")
	void SetEmptyStageActorClass(const TSoftClassPtr<AActor>& InClass) { EmptyStageActorClass = InClass; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|BuildArea")
	TSoftClassPtr<AActor> GetEmptyStageActorClass() const { return EmptyStageActorClass; }

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|BuildArea")
	void SetDefaultConstructionStageActorClass(const TSoftClassPtr<AActor>& InClass) { DefaultConstructionStageActorClass = InClass; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|BuildArea")
	TSoftClassPtr<AActor> GetDefaultConstructionStageActorClass() const { return DefaultConstructionStageActorClass; }

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|BuildArea")
	void SetUseAirWallBlocker(bool bInUse) { bUseAirWallBlocker = bInUse; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|BuildArea")
	bool GetUseAirWallBlocker() const { return bUseAirWallBlocker; }

protected:
	// ============== 可视化配置（蓝图层暴露） ===============================================

	/** None 状态下显示的"空气墙"Actor 类（可选，BP 设计师配置；空表示用 BoxComponent 兜底）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template|BuildArea",
		meta=(ToolTip="Empty 状态下显示的空气墙/围栏 Actor 类（可选）。空时仅由 BoxComponent 提供阻挡。"))
	TSoftClassPtr<AActor> EmptyStageActorClass;

	/** Building 状态下显示的"脚手架"Actor 类（可选）。空时直接用模板资产里的 ConstructionStageActorClass。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template|BuildArea",
		meta=(ToolTip="Building 状态下显示的脚手架 Actor 类（可选）。空时回退到模板资产 ConstructionStageActorClass。"))
	TSoftClassPtr<AActor> DefaultConstructionStageActorClass;

	/** None / Building 阶段是否启用地皮合并 Box 阻挡。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template|BuildArea",
		meta=(ToolTip="None/Building 阶段是否阻挡角色进入。Completed 阶段始终关闭。"))
	bool bUseAirWallBlocker = true;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> CurrentStageActor;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> CurrentCompletedActor;

	UPROPERTY(Transient)
	TWeakObjectPtr<ULevelStreamingDynamic> CurrentStreamingLevel;

	UPROPERTY(Transient)
	EHBT_OrderState VisualizedState = EHBT_OrderState::None;

	UPROPERTY(Transient)
	FPrimaryAssetId VisualizedTemplateAssetId;

	UPROPERTY(Transient)
	bool bVisualizedRepairedFallback = false;

	UPROPERTY(Transient)
	bool bPendingCompletedSpawn = false;

	UPROPERTY(Transient)
	bool bReplicatedCompletedVisualHandled = false;

	FTimerHandle CompletedSpawnTimerHandle;

private:
	UFUNCTION()
	void HandleOrderChanged_Native(UHBT_OrderReplicationComponent* Component, const FHBT_TemplateOrder& Order);

	void HandleOrderChanged(UHBT_OrderReplicationComponent* Component, const FHBT_TemplateOrder& NewOrder);

	void TransitionTo(EHBT_OrderState NewState, const FHBT_TemplateOrder& Order);
	void DestroyStageActor();
	void DestroyCompletedActor();
	void UnloadStreamingLevel();
	void UpdateAirWall(EHBT_OrderState NewState);

	UHBT_OrderReplicationComponent* ResolveOrderComponent() const;

	FDelegateHandle OrderChangedHandle;

	UPROPERTY(Transient)
	TWeakObjectPtr<UHBT_OrderReplicationComponent> BoundOrderComponent;
};
