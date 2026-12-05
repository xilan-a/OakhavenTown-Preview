// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Editor localization language preference for CoreGAS Character Workbench.
 */
enum class ECGAS_EditorLanguage : uint8
{
	FollowEditor,
	English,
	Chinese
};

/**
 * Single in-memory localization entry for CoreGAS editor elements.
 */
struct FCGAS_EditorLocRow
{
	FText Text_En;
	FText Tooltip_En;
	FText Text_Zh;
	FText Tooltip_Zh;

	FCGAS_EditorLocRow() = default;
	FCGAS_EditorLocRow(const FText& InEnText, const FText& InEnTip, const FText& InZhText, const FText& InZhTip)
		: Text_En(InEnText), Tooltip_En(InEnTip), Text_Zh(InZhText), Tooltip_Zh(InZhTip)
	{
	}
};
