// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UI/SDQ_DialogueOptionWidget.h"
#include "SDQ_NonBlockingDialogueOptionWidget.generated.h"

class USDQ_NonBlockingDialogueOptionViewModel;
class URichTextBlockDecorator;

UCLASS(Blueprintable)
class SIMPLEDIALOGUE_QUEST_API USDQ_NonBlockingDialogueOptionWidget : public USDQ_DialogueOptionWidget
{
	GENERATED_BODY()

public:
	explicit USDQ_NonBlockingDialogueOptionWidget(const FObjectInitializer& ObjectInitializer);
	virtual void SetupOption(const FText& InText, int32 InIndex) override;

protected:
	virtual void NativeConstruct() override;
	virtual void EnsureNativeLayout() override;
	virtual void ApplyOptionRichTextStyle() override;
	virtual void ApplyOptionTextLayoutPolicy() const override;

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|NonBlocking|Style", meta = (ToolTip = "单个非阻塞选项的文字内边距。"))
	FMargin OptionPadding = FMargin(14.f, 8.f);

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|NonBlocking|RichText", meta = (ToolTip = "选项文字 RichText 装饰器列表。"))
	TArray<TSubclassOf<URichTextBlockDecorator>> RichTextDecoratorClasses;

private:
	UPROPERTY(Transient)
	TObjectPtr<USDQ_NonBlockingDialogueOptionViewModel> OptionViewModel;

	bool bViewModelBound = false;

	void EnsureViewModelBinding();
};
