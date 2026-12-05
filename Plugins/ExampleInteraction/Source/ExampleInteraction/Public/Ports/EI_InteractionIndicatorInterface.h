// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Types/EI_InteractableData.h"
#include "EI_InteractionIndicatorInterface.generated.h"

class UEI_InteractableComponent;
// This class does not need to be modified.
UINTERFACE(BlueprintType, Blueprintable, MinimalAPI)
class UEI_InteractionIndicatorInterface : public UInterface
{
	GENERATED_BODY()
};

class EXAMPLEINTERACTION_API IEI_InteractionIndicatorInterface
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction|UI")
	void InitializeReferences(UEI_InteractableComponent* InteractableComponent);
	virtual void InitializeReferences_Implementation(UEI_InteractableComponent* InteractableComponent) {}

	/** 3A 工业级 UI 接口：锁定状态与不可交互原因联动 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction|UI")
	void UpdateLockState(bool bIsLocked, const FText& DenyReason);
	virtual void UpdateLockState_Implementation(bool bIsLocked, const FText& DenyReason) {}

	/** 3A 工业级 UI 接口：QTE TimedWindow 判定窗口参数传递，供 UI 材质圆环绘制成功区与完美甜点区 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction|UI")
	void UpdateTimedWindowParameters(float WindowStart, float WindowEnd, float SweetSpotStart, float SweetSpotEnd);
	virtual void UpdateTimedWindowParameters_Implementation(float WindowStart, float WindowEnd, float SweetSpotStart, float SweetSpotEnd) {}

	/** 3A 工业级 UI 接口：单目标多动作交互选项列表数据传递 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction|UI")
	void UpdateInteractionOptions(const TArray<FEI_InteractionOption>& Options);
	virtual void UpdateInteractionOptions_Implementation(const TArray<FEI_InteractionOption>& Options) {}
};
