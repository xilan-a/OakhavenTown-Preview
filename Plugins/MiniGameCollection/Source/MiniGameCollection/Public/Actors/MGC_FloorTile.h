// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/MGC_FloorTypes.h"
#include "MGC_FloorTile.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * 《地板消失》单块地砖（每端本地生成，不复制）。
 * 表现完全由时间推导：ApplyTrigger 记录触发三元组后，Tick 内按同步比赛时间
 * 推导状态 —— 警告变色/抖动、坠落位移 + 关闭碰撞、消失隐藏。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_FloorTile : public AActor
{
	GENERATED_BODY()

public:
	AMGC_FloorTile();

	virtual void Tick(float DeltaSeconds) override;

	/** 网格组件（地砖顶面位于 Actor 原点 Z=0） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Floor")
	TObjectPtr<UStaticMeshComponent> Mesh;

	/** 地砖编号（与 FMGC_FloorGrid::ComputeLayout 的下标一致） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|Floor")
	int32 TileId = INDEX_NONE;

	/** 空闲颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|Floor")
	FLinearColor IdleColor = FLinearColor::White;

	/** 警告颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|Floor")
	FLinearColor WarnColor = FLinearColor(1.f, 0.35f, 0.1f);

	/** Triggered 预警渐变上限：Triggered 阶段砖色向警示色插值的最大混合比例（Warning 段自此无缝续升到 1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|Floor", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TriggeredGlowMax = 0.4f;

	/** 警告抖动幅度（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|Floor")
	float ShakeAmplitude = 3.f;

	/** 坠落深度（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|Floor")
	float FallDepth = 600.f;

	/** 初始化：传入配置与初始时间线（未触发） */
	void InitTile(int32 InTileId, const FMGC_FloorConfig& InConfig);

	/** 记录触发三元组（来自复制同步，所有端一致） */
	void ApplyTrigger(float TriggerTime, float Delay);

	/** 由同步后的比赛时间推导当前状态 */
	EMGC_TileState EvaluateState(float SyncedMatchTime) const;

	bool IsTriggered() const { return Timeline.IsTriggered(); }

protected:
	virtual void BeginPlay() override;

	FMGC_FloorConfig Config;
	FMGC_TileTimeline Timeline;
	FVector BaseLocation = FVector::ZeroVector;
	bool bCollisionDisabled = false;
	EMGC_TileState LastVisualState = EMGC_TileState::Idle;
	bool bHiddenAsRemoved = false;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> DynamicMaterial;
};
