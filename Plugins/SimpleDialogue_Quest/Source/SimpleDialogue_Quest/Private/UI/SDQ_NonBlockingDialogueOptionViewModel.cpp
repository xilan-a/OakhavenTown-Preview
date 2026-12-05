// Copyright @Xilan

#include "UI/SDQ_NonBlockingDialogueOptionViewModel.h"

void USDQ_NonBlockingDialogueOptionViewModel::SetOptionText(const FText& InOptionText)
{
	if (OptionText.EqualTo(InOptionText)) return;

	OptionText = InOptionText;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(OptionText);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetOptionText);
}

void USDQ_NonBlockingDialogueOptionViewModel::Clear()
{
	SetOptionText(FText::GetEmpty());
}
