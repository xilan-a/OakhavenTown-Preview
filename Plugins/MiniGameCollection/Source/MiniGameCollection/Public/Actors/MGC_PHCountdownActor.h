// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/MGC_PHTypes.h"
#include "MGC_PHCountdownActor.generated.h"

class UTextRenderComponent;

/**
 * 《物品躲猫猫》场地中心常驻显示（纯本地表现，bReplicates=false，各端自建互不影响）：
 * - 躲藏期 "HIDE 21s"（白）/ 猎杀期 "HUNT 98s"（红）——GS GetPhaseTimeRemaining 各端自行推导
 * - Finished 后切胜负横幅 "HUNTERS WIN!"/"PROPS WIN!"（金大字，常驻到关房）
 *
 * 定位：席位出生点质心（与默认道具场 EnsureDefaultPropField 同款场地中心），向下探地后抬升，
 * 生成瞬间面向本机首个本地玩家相机（之后保持固定朝向，同 AMGC_FloatingTextActor 方案）。
 * 文本只在内容变化时刷新（阶段 / 整秒 / 胜方），Tick 无逐帧 SetText 开销。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PHCountdownActor : public AActor
{
	GENERATED_BODY()

public:
	AMGC_PHCountdownActor();

	virtual void Tick(float DeltaSeconds) override;

	/** 本地生成到场地中心（席位出生点质心探地抬升；找不到出生点退化世界原点） */
	static AMGC_PHCountdownActor* SpawnAtArenaCenter(UWorld* World);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UTextRenderComponent> CenterText;

private:
	/** 按当前 GS 阶段/剩余秒/胜方刷新文本（内容无变化则跳过） */
	void RefreshDisplay();

	/** 上次显示的胜方（横幅只在其变化时刷新一次；胜方复制晚于阶段到达时等待 None → 有值） */
	EMGC_PHWinner LastWinner = EMGC_PHWinner::None;

	/** 上次显示的阶段（阶段切换强制重刷，避免两阶段整秒撞值） */
	EMGC_PHPhase LastShownPhase = EMGC_PHPhase::Finished;

	/** 上次显示的整秒数（倒计时数字变化检测；-1 = 首帧必刷） */
	int32 LastShownSeconds = -1;
};
