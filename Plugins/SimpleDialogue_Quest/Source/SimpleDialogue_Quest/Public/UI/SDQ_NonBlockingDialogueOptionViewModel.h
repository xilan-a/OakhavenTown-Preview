// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "SDQ_NonBlockingDialogueOptionViewModel.generated.h"

UCLASS(BlueprintType)
class SIMPLEDIALOGUE_QUEST_API USDQ_NonBlockingDialogueOptionViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="Dialogue|NonBlocking")
	void SetOptionText(const FText& InOptionText);

	UFUNCTION(BlueprintCallable, Category="Dialogue|NonBlocking")
	void Clear();

	UFUNCTION(BlueprintPure, FieldNotify, Category="Dialogue|NonBlocking")
	FText GetOptionText() const { return OptionText; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Transient, Category="Dialogue|NonBlocking", meta=(AllowPrivateAccess="true"))
	FText OptionText;
};
