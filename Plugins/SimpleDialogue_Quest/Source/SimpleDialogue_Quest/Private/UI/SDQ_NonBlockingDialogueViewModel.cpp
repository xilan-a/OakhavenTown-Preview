// Copyright @Xilan

#include "UI/SDQ_NonBlockingDialogueViewModel.h"

void USDQ_NonBlockingDialogueViewModel::SetDialogueLine(const FText& InDialogueLine)
{
	if (DialogueLine.EqualTo(InDialogueLine)) return;

	DialogueLine = InDialogueLine;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(DialogueLine);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetDialogueLine);
}

void USDQ_NonBlockingDialogueViewModel::Clear()
{
	SetDialogueLine(FText::GetEmpty());
}
