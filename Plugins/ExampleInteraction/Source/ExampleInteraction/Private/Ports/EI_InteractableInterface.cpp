// Copyright Vinipi Studios 2024. All rights reserved.

#include "Ports/EI_InteractableInterface.h"

// 3A 工业级修复：原生 C++ 虚表优先并支持蓝图重写/纯蓝图实现的混合多态派发机制。
// 当对象为 C++ 原生实现时，直接走 Cast<IEI_InteractableInterface> 确保多重继承下的 this 指针 offset 精确修正；
// 若子类在蓝图中覆盖了该函数（Func->GetOuter() != InterfaceClass）或为纯蓝图实现，则走 Execute_EI_* 反射派发。

namespace
{
	thread_local UObject* GCurrentPredictedDispatchTarget = nullptr;

	FORCEINLINE bool IsFunctionOverriddenInBlueprint(const UObject* Target, FName FunctionName)
	{
		if (!IsValid(Target)) return false;
		const UFunction* Func = Target->FindFunction(FunctionName);
		return Func && Func->GetOuter() != UEI_InteractableInterface::StaticClass();
	}
}

void IEI_InteractableInterface::EI_ExecutePredictedInteraction_Implementation(UEI_InteractorComponent* Interactor, EEI_InteractionTriggerType TriggerType)
{
	static const FName ExecuteFuncName(TEXT("EI_ExecuteInteraction"));
	if (IsValid(GCurrentPredictedDispatchTarget) && IsFunctionOverriddenInBlueprint(GCurrentPredictedDispatchTarget, ExecuteFuncName))
	{
		Execute_EI_ExecuteInteraction(GCurrentPredictedDispatchTarget, Interactor, true, TriggerType);
		return;
	}
	EI_ExecuteInteraction_Implementation(Interactor, true, TriggerType);
}

bool IEI_InteractableInterface::EI_TryGetInteractionData(const UObject* Target, FEI_InteractableData& OutData)
{
	if (!IsValid(Target)) return false;

	static const FName FuncName(TEXT("EI_GetInteractionData"));
	if (const IEI_InteractableInterface* Native = Cast<const IEI_InteractableInterface>(Target))
	{
		if (IsFunctionOverriddenInBlueprint(Target, FuncName))
		{
			OutData = Execute_EI_GetInteractionData(Target);
			return true;
		}
		OutData = Native->EI_GetInteractionData_Implementation();
		return true;
	}
	else if (Target->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
	{
		OutData = Execute_EI_GetInteractionData(Target);
		return true;
	}
	return false;
}

bool IEI_InteractableInterface::EI_CanInteractTarget(const UObject* Target, UEI_InteractorComponent* Interactor)
{
	if (!IsValid(Target)) return false;

	static const FName FuncName(TEXT("EI_CanInteractWith"));
	if (const IEI_InteractableInterface* Native = Cast<const IEI_InteractableInterface>(Target))
	{
		if (IsFunctionOverriddenInBlueprint(Target, FuncName)) return Execute_EI_CanInteractWith(Target, Interactor);
		return Native->EI_CanInteractWith_Implementation(Interactor);
	}
	else if (Target->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
	{
		return Execute_EI_CanInteractWith(Target, Interactor);
	}
	return false;
}

FEI_InteractionQueryResult IEI_InteractableInterface::EI_QueryInteractTarget(const UObject* Target, UEI_InteractorComponent* Interactor)
{
	FEI_InteractionQueryResult Result;
	Result.bCanInteract = false;
	if (!IsValid(Target)) return Result;

	static const FName QueryFuncName(TEXT("EI_QueryInteractable"));
	static const FName CanInteractFuncName(TEXT("EI_CanInteractWith"));
	if (const IEI_InteractableInterface* Native = Cast<const IEI_InteractableInterface>(Target))
	{
		if (IsFunctionOverriddenInBlueprint(Target, QueryFuncName)) return Execute_EI_QueryInteractable(Target, Interactor);
		if (IsFunctionOverriddenInBlueprint(Target, CanInteractFuncName))
		{
			Result = Native->EI_QueryInteractable_Implementation(Interactor);
			Result.bCanInteract = Execute_EI_CanInteractWith(Target, Interactor);
			return Result;
		}
		return Native->EI_QueryInteractable_Implementation(Interactor);
	}
	else if (Target->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
	{
		if (IsFunctionOverriddenInBlueprint(Target, QueryFuncName)) return Execute_EI_QueryInteractable(Target, Interactor);
		if (IsFunctionOverriddenInBlueprint(Target, CanInteractFuncName))
		{
			FEI_InteractionQueryResult QueryResult;
			QueryResult.bCanInteract = Execute_EI_CanInteractWith(Target, Interactor);
			return QueryResult;
		}
		FEI_InteractionQueryResult DefaultResult;
		DefaultResult.bCanInteract = true;
		return DefaultResult;
	}
	return Result;
}

bool IEI_InteractableInterface::EI_TryExecuteInteraction(UObject* Target, UEI_InteractorComponent* Interactor, bool bIsLocal, EEI_InteractionTriggerType TriggerType)
{
	if (!IsValid(Target)) return false;

	static const FName FuncName(TEXT("EI_ExecuteInteraction"));
	if (IEI_InteractableInterface* Native = Cast<IEI_InteractableInterface>(Target))
	{
		if (IsFunctionOverriddenInBlueprint(Target, FuncName))
		{
			Execute_EI_ExecuteInteraction(Target, Interactor, bIsLocal, TriggerType);
			return true;
		}
		Native->EI_ExecuteInteraction_Implementation(Interactor, bIsLocal, TriggerType);
		return true;
	}
	else if (Target->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
	{
		Execute_EI_ExecuteInteraction(Target, Interactor, bIsLocal, TriggerType);
		return true;
	}
	return false;
}

bool IEI_InteractableInterface::EI_TryExecutePredictedInteraction(UObject* Target, UEI_InteractorComponent* Interactor, EEI_InteractionTriggerType TriggerType)
{
	if (!IsValid(Target)) return false;

	static const FName PredictedFuncName(TEXT("EI_ExecutePredictedInteraction"));
	const bool bHasPredictedInBP = IsFunctionOverriddenInBlueprint(Target, PredictedFuncName);

	if (IEI_InteractableInterface* Native = Cast<IEI_InteractableInterface>(Target))
	{
		if (bHasPredictedInBP)
		{
			Execute_EI_ExecutePredictedInteraction(Target, Interactor, TriggerType);
			return true;
		}
		TGuardValue<UObject*> TargetGuard(GCurrentPredictedDispatchTarget, Target);
		Native->EI_ExecutePredictedInteraction_Implementation(Interactor, TriggerType);
		return true;
	}
	else if (Target->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
	{
		if (bHasPredictedInBP)
		{
			Execute_EI_ExecutePredictedInteraction(Target, Interactor, TriggerType);
			return true;
		}
		return EI_TryExecuteInteraction(Target, Interactor, true, TriggerType);
	}
	return false;
}

int32 IEI_InteractableInterface::EI_GetTargetPriority(const UObject* Target)
{
	if (!IsValid(Target)) return 0;

	static const FName FuncName(TEXT("EI_GetInteractablePriority"));
	if (const IEI_InteractableInterface* Native = Cast<const IEI_InteractableInterface>(Target))
	{
		if (IsFunctionOverriddenInBlueprint(Target, FuncName)) return Execute_EI_GetInteractablePriority(Target);
		return Native->EI_GetInteractablePriority_Implementation();
	}
	else if (Target->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
	{
		return Execute_EI_GetInteractablePriority(Target);
	}
	return 0;
}

bool IEI_InteractableInterface::EI_IsTargetActive(const UObject* Target)
{
	if (!IsValid(Target)) return false;

	static const FName FuncName(TEXT("EI_IsInteractableActive"));
	if (const IEI_InteractableInterface* Native = Cast<const IEI_InteractableInterface>(Target))
	{
		if (IsFunctionOverriddenInBlueprint(Target, FuncName)) return Execute_EI_IsInteractableActive(Target);
		return Native->EI_IsInteractableActive_Implementation();
	}
	else if (Target->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
	{
		return Execute_EI_IsInteractableActive(Target);
	}
	return false;
}
