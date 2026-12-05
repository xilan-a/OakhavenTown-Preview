// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "SDQ_NonBlockingDialogueViewModel.generated.h"

UCLASS(BlueprintType)
class SIMPLEDIALOGUE_QUEST_API USDQ_NonBlockingDialogueViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="Dialogue|NonBlocking")
	void SetDialogueLine(const FText& InDialogueLine);

	UFUNCTION(BlueprintCallable, Category="Dialogue|NonBlocking")
	void Clear();

	UFUNCTION(BlueprintPure, FieldNotify, Category="Dialogue|NonBlocking")
	FText GetDialogueLine() const { return DialogueLine; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Transient, Category="Dialogue|NonBlocking", meta=(AllowPrivateAccess="true"))
	FText DialogueLine;
};
