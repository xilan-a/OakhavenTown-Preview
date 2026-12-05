// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Modules/MGC_MinigameSettingSection.h"
#include "Types/MGC_SDTypes.h"
#include "MGC_SDSettingSection.generated.h"

/**
 * 《社交推理》（太空狼人杀）设置分区。
 *
 * 场景布局（任务点环/会议环）、移速与长按时长在本分区直配；
 * 规则数值（击杀冷却/破坏倒计时/任务数/各阶段时长/紧急按钮次数/内鬼人数规则）在 Config。
 */
UCLASS(EditInlineNew, BlueprintType)
class MINIGAMECOLLECTION_API UMGC_SDSettingSection : public UMGC_MinigameSettingSection
{
	GENERATED_BODY()

public:
	UMGC_SDSettingSection();

	virtual FText GetSectionDescription() const override;
	virtual FText GetSectionSummary() const override;

	/** 规则配置（击杀冷却/破坏/任务/阶段时长/紧急按钮次数/内鬼人数规则等） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	FMGC_SDConfig Config;

	/** 场景任务点数量（环形均布，TaskId = 0..N-1） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD", meta = (ClampMin = "4"))
	int32 NumTaskStations = 8;

	/** 任务点环半径（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD", meta = (ClampMin = "100.0"))
	float TaskRingRadius = 700.f;

	/** 会议集结环半径（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD", meta = (ClampMin = "100.0"))
	float MeetingRingRadius = 260.f;

	/** 自由行动移速（厘米/秒；GameMode 经 SetMaxWalkSpeed 下发，角色不硬编码） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD", meta = (ClampMin = "50.0"))
	float MoveSpeed = 450.f;

	/** 任务点长按完成时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD", meta = (ClampMin = "0.5"))
	float TaskHoldSeconds = 2.5f;
};
