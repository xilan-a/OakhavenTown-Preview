// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "HBT_TemplatePanelInterface.generated.h"

class APlayerController;
class AHBT_TemplateParcelActor;

UINTERFACE(MinimalAPI, BlueprintType)
class UHBT_TemplatePanelInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 模板建造面板的抽象接口。
 * 消除 HBT_TemplateParcelActor 和 HBT_TemplateInteractableComponent
 * 跨模块通过裸 struct ProcessEvent 调用的高危 Hack (Stage 2-6)。
 */
class HOMELANDBUILDER_API IHBT_TemplatePanelInterface
{
	GENERATED_BODY()

public:
	/** 初始化模板建造面板 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void InitializeTemplatePanel(APlayerController* InPlayerController, AHBT_TemplateParcelActor* InParcel);

	/** 关闭/逆初始化模板建造面板 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void DeinitializeTemplatePanel();
};
