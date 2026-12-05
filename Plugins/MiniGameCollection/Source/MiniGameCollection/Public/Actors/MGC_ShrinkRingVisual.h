// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MGC_ShrinkRingVisual.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * 《射击对决》缩圈可视化（纯本地表现，bReplicates=false）：
 * 细扁圆柱矮墙环，每帧按 GameState 同步时钟自行推导半径缩放（与服务器占位判定同一推导式
 * Config.RingRadius(PhaseTime)，不逐帧同步状态），颜色随缩圈 DPS 进度红移。
 *
 * 显示条件：阶段时间 >= Config.RingStartTime（缩圈开始）才显示；
 * 新回合 PhaseTime 归零自动隐回，无需外部生命周期管理。
 * 由 AMGC_ShooterGameState 在各端（专用服务器除外）本地生成并持有，本类不自建/不销毁自身。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ShrinkRingVisual : public AActor
{
	GENERATED_BODY()

public:
	AMGC_ShrinkRingVisual();

	virtual void Tick(float DeltaSeconds) override;

protected:
	/** 细扁圆柱环（引擎圆柱基础半径 50 / 高 100，枢轴居中；世界缩放换算） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	TObjectPtr<UStaticMeshComponent> RingMesh;

	/** 环墙世界高度（厘米；细扁观感） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MGC|Shooter", meta = (ClampMin = "1.0"))
	float RingHeight = 12.f;

	/** 缩圈开始色（金，DPS 低） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MGC|Shooter")
	FLinearColor RingStartColor = FLinearColor(1.0f, 0.82f, 0.25f);

	/** 缩圈终态色（警示红，DPS 最高） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MGC|Shooter")
	FLinearColor RingEndColor = FLinearColor(0.95f, 0.25f, 0.25f);

private:
	/** 惰性创建的Color参数 MID（BasicShapeMaterial 的 Color 参数缺失时为静默无操作） */
	UMaterialInstanceDynamic* EnsureRingMid();

	TWeakObjectPtr<UMaterialInstanceDynamic> RingMid;
};
