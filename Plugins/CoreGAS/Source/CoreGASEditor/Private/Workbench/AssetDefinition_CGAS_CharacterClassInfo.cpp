#include "Workbench/AssetDefinition_CGAS_CharacterClassInfo.h"

#include "Workbench/CGAS_CharacterClassInfoEditorToolkit.h"
#include "Workbench/SCGAS_ClassInfoDiffViewer.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Framework/Application/SlateApplication.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_CGAS_CharacterClassInfo)

#define LOCTEXT_NAMESPACE "AssetDefinition_CGAS_CharacterClassInfo"

FText UAssetDefinition_CGAS_CharacterClassInfo::GetAssetDisplayName() const
{
	return LOCTEXT("DisplayName", "CoreGAS Character Definition");
}

FLinearColor UAssetDefinition_CGAS_CharacterClassInfo::GetAssetColor() const
{
	return FLinearColor(FColor(185, 72, 88));
}

TSoftClassPtr<UObject>
UAssetDefinition_CGAS_CharacterClassInfo::GetAssetClass() const
{
	return UCGAS_CharacterClassInfo::StaticClass();
}

TConstArrayView<FAssetCategoryPath>
UAssetDefinition_CGAS_CharacterClassInfo::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = {
		FAssetCategoryPath(EAssetCategoryPaths::Gameplay, LOCTEXT("CoreGASCategory", "CoreGAS"))
	};
	return Categories;
}

EAssetCommandResult UAssetDefinition_CGAS_CharacterClassInfo::OpenAssets(
	const FAssetOpenArgs& OpenArgs) const
{
	if (IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return EAssetCommandResult::Unhandled;

	bool bOpenedAny = false;
	for (UCGAS_CharacterClassInfo* ClassInfo :
		OpenArgs.LoadObjects<UCGAS_CharacterClassInfo>())
	{
		if (!IsValid(ClassInfo)) continue;

		TSharedRef<FCGAS_CharacterClassInfoEditorToolkit> Editor =
			MakeShared<FCGAS_CharacterClassInfoEditorToolkit>();
		Editor->InitCharacterEditor(
			OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, ClassInfo);
		bOpenedAny = true;
	}

	return bOpenedAny
		? EAssetCommandResult::Handled
		: EAssetCommandResult::Unhandled;
}

EAssetCommandResult UAssetDefinition_CGAS_CharacterClassInfo::PerformAssetDiff(
	const FAssetDiffArgs& DiffArgs) const
{
	if (IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return EAssetCommandResult::Unhandled;

	const UCGAS_CharacterClassInfo* OldInfo = Cast<UCGAS_CharacterClassInfo>(DiffArgs.OldAsset);
	const UCGAS_CharacterClassInfo* NewInfo = Cast<UCGAS_CharacterClassInfo>(DiffArgs.NewAsset);
	if (!OldInfo && !NewInfo) return Super::PerformAssetDiff(DiffArgs);

	const UCGAS_CharacterClassInfo* EffectiveCurrent = NewInfo ? NewInfo : OldInfo;
	const UCGAS_CharacterClassInfo* EffectiveBaseline = OldInfo ? OldInfo : NewInfo;
	SCGAS_ClassInfoDiffViewer::OpenDiffWindow(EffectiveCurrent, EffectiveBaseline);
	return EAssetCommandResult::Handled;
}

#undef LOCTEXT_NAMESPACE
