// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "OC_EditorLocTypes.generated.h"

UENUM(BlueprintType)
enum class EOC_EditorLanguage : uint8
{
	FollowEditor UMETA(DisplayName = "Follow Editor"),
	English UMETA(DisplayName = "English"),
	SimplifiedChinese UMETA(DisplayName = "简体中文")
};

USTRUCT(BlueprintType)
struct OMNICODEXEDITOR_API FOC_EditorLocRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	FText Text_En;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	FText Tooltip_En;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	FText Text_Zh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	FText Tooltip_Zh;

	/** Retained for serialization compatibility with existing DT_OC_EditorLoc.uasset (not queried directly). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Localization")
	TMap<FString, FText> ExtraTexts;

	/** Retained for serialization compatibility with existing DT_OC_EditorLoc.uasset (not queried directly). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Localization")
	TMap<FString, FText> ExtraTooltips;
};
