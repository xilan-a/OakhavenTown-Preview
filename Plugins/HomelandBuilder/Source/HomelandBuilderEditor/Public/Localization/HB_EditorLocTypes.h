// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "HB_EditorLocTypes.generated.h"

UENUM(BlueprintType)
enum class EHB_EditorLanguage : uint8
{
	FollowEditor UMETA(DisplayName = "Follow Editor"),
	English UMETA(DisplayName = "English"),
	SimplifiedChinese UMETA(DisplayName = "简体中文")
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDEREDITOR_API FHB_EditorLocRow : public FTableRowBase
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

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	TMap<FString, FText> ExtraTexts;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	TMap<FString, FText> ExtraTooltips;
};
