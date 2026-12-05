#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "NI_EditorLocTypes.generated.h"

/**
 * Editor localization language preference for NormalInventory and Item Workbench.
 */
UENUM(BlueprintType)
enum class ENI_EditorLanguage : uint8
{
	FollowEditor UMETA(DisplayName = "Follow Editor / 跟随编辑器"),
	English      UMETA(DisplayName = "English / 英文"),
	Chinese      UMETA(DisplayName = "简体中文 / Chinese")
};

/**
 * Single localization entry stored in DataTable asset DT_NI_EditorLoc.
 * RowName is used as the unique localization key (e.g. "Section_Core", "Btn_Save").
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORYEDITOR_API FNI_EditorLocRow : public FTableRowBase
{
	GENERATED_BODY()

	/** Primary English display text. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	FText Text_En;

	/** Primary English tooltip text. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	FText Tooltip_En;

	/** Simplified Chinese display text. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	FText Text_Zh;

	/** Simplified Chinese tooltip text. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	FText Tooltip_Zh;

	/** Optional extra language translations (Key: culture code like "ja", "de", "ru", Value: translated text). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	TMap<FString, FText> ExtraTexts;

	/** Optional extra language tooltips. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Localization")
	TMap<FString, FText> ExtraTooltips;
};
