// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "GameplayTagContainer.h"
#include "SDQ_QuestObjective.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnObjectiveProgressChanged, USDQ_QuestObjective*, Objective);

/**
 * 实例化任务目标的基类。
 * 在运行时，这些目标将从任务资产（Quest Asset）中复制，以便每个玩家/任务实例
 * 可以安全地维护自己的状态。
 */
UCLASS(Abstract, BlueprintType, EditInlineNew, DefaultToInstanced, CollapseCategories)
class SIMPLEDIALOGUE_QUEST_API USDQ_QuestObjective : public UObject
{
	GENERATED_BODY()

public:
	/** 当此目标的进度更新时触发，允许组件评估阶段过渡。 */
	UPROPERTY(BlueprintAssignable)
	FOnObjectiveProgressChanged OnProgressChanged;

	/**
	 * 激活目标，允许它通过子系统或其他单例绑定到事件。
	 * @param ContextObject 通常是拥有它的 WorldQuestComponent 或 PlayerQuestComponent。
	 */
	virtual void ActivateObjective(UObject* ContextObject);

	/**
	 * 停用目标，强制其解除事件绑定。
	 * @param ContextObject 通常是拥有它的 WorldQuestComponent 或 PlayerQuestComponent。
	 */
	virtual void DeactivateObjective(UObject* ContextObject);

	/** 获取当前进度值。 */
	UFUNCTION(BlueprintCallable, Category = "Quest Objective")
	virtual int32 GetProgress() const { return CurrentProgress; }

	/** 检查目标是否已完全完成。 */
	UFUNCTION(BlueprintCallable, Category = "Quest Objective")
	virtual bool IsCompleted() const { return bIsCompleted; }

	/** 获取完成所需的目标进度值。 */
	UFUNCTION(BlueprintCallable, Category = "Quest Objective")
	virtual int32 GetMaxProgress() const { return 1; }

	/** 设置新进度（自动钳制在 [0, MaxProgress]），更新完成状态，并广播 OnProgressChanged 事件。 */
	UFUNCTION(BlueprintCallable, Category = "Quest Objective")
	virtual void SetProgress(int32 NewProgress);

	/** 目标的简短描述（用于 UI 任务追踪与日志列表展示） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest Objective")
	FText ObjectiveDescription;

	/** 是否为可选目标（可选目标未完成时不阻碍阶段进入下一阶段） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest Objective")
	bool bIsOptional = false;

	/** 是否为隐藏目标（隐藏目标在达成前不在追踪 UI 中显示） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest Objective")
	bool bIsHidden = false;

	UFUNCTION(BlueprintCallable, Category = "Quest Objective")
	virtual FText GetObjectiveDescription() const { return ObjectiveDescription; }

	UFUNCTION(BlueprintCallable, Category = "Quest Objective")
	bool IsOptional() const { return bIsOptional; }

	UFUNCTION(BlueprintCallable, Category = "Quest Objective")
	bool IsHidden() const { return bIsHidden; }

	/** 显式标记为已完成或未完成。 */
	UFUNCTION(BlueprintCallable, Category = "Quest Objective")
	virtual void SetCompleted(bool bCompleted);

protected:
	UPROPERTY(BlueprintReadWrite, Category = "Quest Objective")
	int32 CurrentProgress = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Quest Objective")
	bool bIsCompleted = false;
};
