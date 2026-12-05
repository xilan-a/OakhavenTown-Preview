// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Types/EI_InteractableData.h"
#include "EI_InteractableInterface.generated.h"

class UEI_InteractorComponent;

UINTERFACE(BlueprintType, MinimalAPI)
class UEI_InteractableInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 抽象交互目标接口。
 * 允许任意 Actor 或 UActorComponent 实现此接口以声明其交互能力，
 * 接口方法带 EI_ 作用域前缀，杜绝在多重继承环境下的函数重名冲突。
 */
class EXAMPLEINTERACTION_API IEI_InteractableInterface
{
	GENERATED_BODY()

public:
	/** 获取该对象的交互配置数据（提示文本、按键、长按/短按类型、冷却时间等） */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	FEI_InteractableData EI_GetInteractionData() const;
	virtual FEI_InteractableData EI_GetInteractionData_Implementation() const { return FEI_InteractableData(); }

	/** 当前是否允许与此对象交互 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	bool EI_CanInteractWith(UEI_InteractorComponent* Interactor) const;
	virtual bool EI_CanInteractWith_Implementation(UEI_InteractorComponent* Interactor) const { return true; }

	/** 3A 工业级结构化查询：查询可交互性与不可交互原因 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	FEI_InteractionQueryResult EI_QueryInteractable(UEI_InteractorComponent* Interactor) const;
	virtual FEI_InteractionQueryResult EI_QueryInteractable_Implementation(UEI_InteractorComponent* Interactor) const
	{
		FEI_InteractionQueryResult Result;
		Result.bCanInteract = EI_CanInteractWith_Implementation(Interactor);
		return Result;
	}

	/** 执行交互逻辑（支持本地预测或服务端权威执行） */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	void EI_ExecuteInteraction(UEI_InteractorComponent* Interactor, bool bIsLocal, EEI_InteractionTriggerType TriggerType);
	virtual void EI_ExecuteInteraction_Implementation(UEI_InteractorComponent* Interactor, bool bIsLocal, EEI_InteractionTriggerType TriggerType) {}

	/** 本地预测交互表现（支持 3A 表现层与权威层契约解耦） */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	void EI_ExecutePredictedInteraction(UEI_InteractorComponent* Interactor, EEI_InteractionTriggerType TriggerType);
	virtual void EI_ExecutePredictedInteraction_Implementation(UEI_InteractorComponent* Interactor, EEI_InteractionTriggerType TriggerType);

	/** 获取交互优先级（数值越大优先级越高） */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	int32 EI_GetInteractablePriority() const;
	virtual int32 EI_GetInteractablePriority_Implementation() const { return 0; }

	/** 交互功能是否处于激活状态 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	bool EI_IsInteractableActive() const;
	virtual bool EI_IsInteractableActive_Implementation() const { return true; }

	/** 静态辅助：安全获取交互数据（优先 C++ 原生虚表，回退蓝图反射） */
	static bool EI_TryGetInteractionData(const UObject* Target, FEI_InteractableData& OutData);

	/** 静态辅助：查询目标是否可交互（优先 C++ 原生虚表，回退蓝图反射） */
	static bool EI_CanInteractTarget(const UObject* Target, UEI_InteractorComponent* Interactor);

	/** 静态辅助：查询目标结构化可交互状态与拒绝原因 */
	static FEI_InteractionQueryResult EI_QueryInteractTarget(const UObject* Target, UEI_InteractorComponent* Interactor);

	/** 静态辅助：执行交互（优先 C++ 原生虚表，回退蓝图反射） */
	static bool EI_TryExecuteInteraction(UObject* Target, UEI_InteractorComponent* Interactor, bool bIsLocal, EEI_InteractionTriggerType TriggerType);

	/** 静态辅助：执行本地预测交互 */
	static bool EI_TryExecutePredictedInteraction(UObject* Target, UEI_InteractorComponent* Interactor, EEI_InteractionTriggerType TriggerType);

	/** 静态辅助：获取交互优先级（优先 C++ 原生虚表，回退蓝图反射） */
	static int32 EI_GetTargetPriority(const UObject* Target);

	/** 静态辅助：查询交互是否处于激活状态（优先 C++ 原生虚表，回退蓝图反射） */
	static bool EI_IsTargetActive(const UObject* Target);
};
