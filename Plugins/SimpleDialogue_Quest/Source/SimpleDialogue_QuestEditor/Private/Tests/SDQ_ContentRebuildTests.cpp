// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ListView.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/RichTextBlock.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/DataAsset.h"
#include "Settings/SDQ_ConfigDataAsset.h"
#include "Engine/DataTable.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "UI/SDQ_DialogueOptionWidget.h"
#include "UI/SDQ_DialogueWidget.h"
#include "UI/SDQ_NonBlockingDialogueOptionWidget.h"
#include "UI/SDQ_NonBlockingDialogueWidget.h"
#include "UI/SDQ_QuestJournalWidget.h"
#include "UI/SDQ_QuestListEntryWidget.h"
#include "UI/SDQ_QuestTrackerWidget.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"

namespace SDQ_ContentRebuildHelper
{
	static bool SaveAssetPackage(UPackage* Package, UObject* Asset)
	{
		if (!Package || !Asset) return false;

		Package->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Asset);

		const FString PackageFilename = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(PackageFilename), true);

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		return UPackage::SavePackage(Package, Asset, *PackageFilename, SaveArgs);
	}

	static UWidgetBlueprint* CreateOrRecreateWidgetBlueprint(const FString& PackagePath, TSubclassOf<UUserWidget> ParentClass)
	{
		if (!ParentClass) return nullptr;

		const FString AssetName = FPackageName::GetShortName(PackagePath);
		if (UPackage* ExistingPkg = FindPackage(nullptr, *PackagePath))
		{
			ResetLoaders(ExistingPkg);
		}
		const FString ExistingFile = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());
		if (IFileManager::Get().FileExists(*ExistingFile))
		{
			IFileManager::Get().Delete(*ExistingFile, false, true, true);
		}

		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package) return nullptr;
		Package->FullyLoad();

		if (UObject* ExistingObj = StaticFindObjectFast(UObject::StaticClass(), Package, *AssetName))
		{
			ExistingObj->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		}

		UBlueprint* NewBP = FKismetEditorUtilities::CreateBlueprint(
			UUserWidget::StaticClass(),
			Package,
			FName(*AssetName),
			BPTYPE_Normal,
			UWidgetBlueprint::StaticClass(),
			UWidgetBlueprintGeneratedClass::StaticClass(),
			NAME_None);

		UWidgetBlueprint* WidgetBP = Cast<UWidgetBlueprint>(NewBP);
		if (!WidgetBP) return nullptr;

		WidgetBP->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		if (!WidgetBP->WidgetTree)
		{
			WidgetBP->WidgetTree = NewObject<UWidgetTree>(WidgetBP, TEXT("WidgetTree"), RF_Transactional);
		}
		return WidgetBP;
	}

	static void AssignParentAndCompile(UWidgetBlueprint* WidgetBP, TSubclassOf<UUserWidget> ParentClass)
	{
		if (!WidgetBP || !ParentClass) return;
		WidgetBP->ParentClass = ParentClass;
		FBlueprintEditorUtils::RefreshAllNodes(WidgetBP);
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBP);
		FKismetEditorUtilities::CompileBlueprint(WidgetBP);
	}

	template <typename TWidget>
	static TWidget* ConstructBoundWidget(UWidgetTree* WidgetTree, const TCHAR* WidgetName, bool bIsVariable = true)
	{
		if (!WidgetTree) return nullptr;
		TWidget* Widget = WidgetTree->ConstructWidget<TWidget>(TWidget::StaticClass(), FName(WidgetName));
		if (Widget) Widget->bIsVariable = bIsVariable;
		return Widget;
	}

	static void SetObjectPropertyByName(UObject* Target, const TCHAR* PropName, UObject* Value)
	{
		if (!Target) return;
		if (FObjectPropertyBase* Prop = FindFProperty<FObjectPropertyBase>(Target->GetClass(), FName(PropName)))
		{
			Prop->SetObjectPropertyValue_InContainer(Target, Value);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_RebuildCleanContentTreeTest,
	"ManualTools.SDQ.RebuildCleanContentTree",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSDQ_RebuildCleanContentTreeTest::RunTest(const FString& Parameters)
{
	const bool bAllowDestructiveRebuild =
		FParse::Param(FCommandLine::Get(), TEXT("SDQAllowDestructiveContentRebuild")) ||
		Parameters.Contains(TEXT("SDQAllowDestructiveContentRebuild"));
	if (!bAllowDestructiveRebuild)
	{
		AddInfo(TEXT("Skipped ManualTools.SDQ.RebuildCleanContentTree: pass -SDQAllowDestructiveContentRebuild on the command line to execute explicitly."));
		return true;
	}

	TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("SimpleDialogue_Quest"));
	if (!TestTrue(TEXT("SimpleDialogue_Quest plugin should exist"), Plugin.IsValid())) return false;

	const FString ContentRootDir = FPaths::ConvertRelativePathToFull(Plugin->GetContentDir());

	// ════════════════════════════════════════════════════════════════════
	// 1. 迁移字体资产（保留二进制字库数据）
	// ════════════════════════════════════════════════════════════════════
	const FString NewFontFacePkgPath = TEXT("/SimpleDialogue_Quest/UI/Font/NotoSansSC-Black");
	const FString NewFontPkgPath = TEXT("/SimpleDialogue_Quest/UI/Font/NotoSansSC-Black_Font");
	const FString OldFontFaceObjPath = TEXT("/SimpleDialogue_Quest/Widget/Font/NotoSansSC-Black.NotoSansSC-Black");
	const FString OldFontObjPath = TEXT("/SimpleDialogue_Quest/Widget/Font/NotoSansSC-Black_Font.NotoSansSC-Black_Font");

	UFontFace* TargetFontFace = LoadObject<UFontFace>(nullptr, *(NewFontFacePkgPath + TEXT(".NotoSansSC-Black")));
	UFont* TargetFont = LoadObject<UFont>(nullptr, *(NewFontPkgPath + TEXT(".NotoSansSC-Black_Font")));

	if (!TargetFontFace || !TargetFont)
	{
		UFontFace* OldFontFace = LoadObject<UFontFace>(nullptr, *OldFontFaceObjPath);
		UFont* OldFont = LoadObject<UFont>(nullptr, *OldFontObjPath);

		if (OldFontFace && !TargetFontFace)
		{
			UPackage* FontFacePkg = CreatePackage(*NewFontFacePkgPath);
			FontFacePkg->FullyLoad();
			TargetFontFace = Cast<UFontFace>(StaticDuplicateObject(OldFontFace, FontFacePkg, TEXT("NotoSansSC-Black"), RF_Public | RF_Standalone | RF_Transactional));
			if (TestNotNull(TEXT("Duplicated NotoSansSC-Black UFontFace"), TargetFontFace))
			{
				TestTrue(TEXT("Saved migrated NotoSansSC-Black UFontFace"),
					SDQ_ContentRebuildHelper::SaveAssetPackage(FontFacePkg, TargetFontFace));
			}
		}

		if (OldFont && !TargetFont)
		{
			UPackage* FontPkg = CreatePackage(*NewFontPkgPath);
			FontPkg->FullyLoad();
			TargetFont = Cast<UFont>(StaticDuplicateObject(OldFont, FontPkg, TEXT("NotoSansSC-Black_Font"), RF_Public | RF_Standalone | RF_Transactional));
			if (TestNotNull(TEXT("Duplicated NotoSansSC-Black_Font UFont"), TargetFont))
			{
				if (TargetFontFace)
				{
					for (FTypefaceEntry& Entry : TargetFont->CompositeFont.DefaultTypeface.Fonts)
					{
						Entry.Font = FFontData(TargetFontFace, Entry.Font.GetSubFaceIndex());
					}
					for (FTypefaceEntry& Entry : TargetFont->CompositeFont.FallbackTypeface.Typeface.Fonts)
					{
						Entry.Font = FFontData(TargetFontFace, Entry.Font.GetSubFaceIndex());
					}
					for (FCompositeSubFont& SubFont : TargetFont->CompositeFont.SubTypefaces)
					{
						for (FTypefaceEntry& Entry : SubFont.Typeface.Fonts)
						{
							Entry.Font = FFontData(TargetFontFace, Entry.Font.GetSubFaceIndex());
						}
					}
				}
				TestTrue(TEXT("Saved migrated NotoSansSC-Black_Font UFont"),
					SDQ_ContentRebuildHelper::SaveAssetPackage(FontPkg, TargetFont));
			}
		}

		if (OldFontFace) ResetLoaders(OldFontFace->GetOutermost());
		if (OldFont) ResetLoaders(OldFont->GetOutermost());
	}

	const FString NewFontFaceFile = FPackageName::LongPackageNameToFilename(NewFontFacePkgPath, FPackageName::GetAssetPackageExtension());
	const FString NewFontFile = FPackageName::LongPackageNameToFilename(NewFontPkgPath, FPackageName::GetAssetPackageExtension());
	TestTrue(TEXT("FontFace asset file exists in Content/UI/Font"), IFileManager::Get().FileExists(*NewFontFaceFile));
	TestTrue(TEXT("Font asset file exists in Content/UI/Font"), IFileManager::Get().FileExists(*NewFontFile));
	if (!IFileManager::Get().FileExists(*NewFontFaceFile) || !IFileManager::Get().FileExists(*NewFontFile)) return false;

	// ════════════════════════════════════════════════════════════════════
	// 2. 非破坏性旧版目录审计（绝不物理删除任何 Content/ 目录）
	// ════════════════════════════════════════════════════════════════════
	const TArray<FString> LegacyFolders = {
		TEXT("Actor"),
		TEXT("DialogueAsset"),
		TEXT("Maps"),
		TEXT("Materials"),
		TEXT("NPC"),
		TEXT("QuestAsset"),
		TEXT("Showcase"),
		TEXT("TestAssets"),
		TEXT("Widget")
	};

	for (const FString& FolderName : LegacyFolders)
	{
		const FString FullFolderPath = FPaths::Combine(ContentRootDir, FolderName);
		if (IFileManager::Get().DirectoryExists(*FullFolderPath))
		{
			AddInfo(FString::Printf(TEXT("Detected legacy directory '%s' (retained; manual cleanup required, never auto-deleted)."), *FolderName));
		}
	}

	// ════════════════════════════════════════════════════════════════════
	// 3. 全新创建并保存所有新版本资产（零旧版残留）
	// ════════════════════════════════════════════════════════════════════

	// 3.0 确保 /SimpleDialogue_Quest/Input/IA_Quest 存在
	const FString IAQuestPkgPath = TEXT("/SimpleDialogue_Quest/Input/IA_Quest");
	UObject* ExistingIAQuest = LoadObject<UObject>(nullptr, *(IAQuestPkgPath + TEXT(".IA_Quest")));
	if (!ExistingIAQuest)
	{
		if (UClass* InputActionClass = LoadClass<UDataAsset>(nullptr, TEXT("/Script/EnhancedInput.InputAction")))
		{
			UPackage* IAPkg = CreatePackage(*IAQuestPkgPath);
			IAPkg->FullyLoad();
			UObject* NewIA = NewObject<UObject>(IAPkg, InputActionClass, TEXT("IA_Quest"), RF_Public | RF_Standalone | RF_Transactional);
			if (TestNotNull(TEXT("Created IA_Quest InputAction"), NewIA))
			{
				TestTrue(TEXT("Saved IA_Quest InputAction"),
					SDQ_ContentRebuildHelper::SaveAssetPackage(IAPkg, NewIA));
			}
		}
	}

	// 3.1 /SimpleDialogue_Quest/UI/Dialogue/DT_DialogueTextStyles
	const FString StyleTablePkgPath = TEXT("/SimpleDialogue_Quest/UI/Dialogue/DT_DialogueTextStyles");
	if (UPackage* OldPkg = FindPackage(nullptr, *StyleTablePkgPath)) ResetLoaders(OldPkg);
	UPackage* StyleTablePkg = CreatePackage(*StyleTablePkgPath);
	StyleTablePkg->FullyLoad();
	UDataTable* DT_Styles = NewObject<UDataTable>(StyleTablePkg, TEXT("DT_DialogueTextStyles"), RF_Public | RF_Standalone | RF_Transactional);
	DT_Styles->RowStruct = FRichTextStyleRow::StaticStruct();

	auto AddStyleRow = [&](FName RowName, const FLinearColor& Color, int32 FontSize)
	{
		FRichTextStyleRow Row;
		Row.TextStyle.Font = TargetFont ? FSlateFontInfo(TargetFont, FontSize) : FCoreStyle::GetDefaultFontStyle("Regular", FontSize);
		Row.TextStyle.ColorAndOpacity = FSlateColor(Color);
		Row.TextStyle.ShadowColorAndOpacity = FLinearColor(0.0f, 0.0f, 0.0f, 0.85f);
		Row.TextStyle.ShadowOffset = FVector2D(1.0f, 1.0f);
		DT_Styles->AddRow(RowName, Row);
	};

	AddStyleRow(TEXT("Default"), FLinearColor(0.95f, 0.95f, 0.95f, 1.0f), 18);
	AddStyleRow(TEXT("Speaker"), FLinearColor(1.0f, 0.84f, 0.25f, 1.0f), 20);
	AddStyleRow(TEXT("Emphasis"), FLinearColor(0.35f, 0.85f, 1.0f, 1.0f), 18);
	AddStyleRow(TEXT("Highlight"), FLinearColor(1.0f, 0.85f, 0.2f, 1.0f), 18);
	AddStyleRow(TEXT("Warning"), FLinearColor(1.0f, 0.45f, 0.15f, 1.0f), 18);
	AddStyleRow(TEXT("Warn"), FLinearColor(1.0f, 0.55f, 0.05f, 1.0f), 18);
	AddStyleRow(TEXT("Locked"), FLinearColor(0.55f, 0.55f, 0.55f, 0.85f), 17);
	AddStyleRow(TEXT("Read"), FLinearColor(0.65f, 0.68f, 0.72f, 0.9f), 18);
	AddStyleRow(TEXT("b"), FLinearColor::White, 18);
	AddStyleRow(TEXT("Bold"), FLinearColor::White, 18);
	AddStyleRow(TEXT("Error"), FLinearColor(1.0f, 0.25f, 0.25f, 1.0f), 18);
	AddStyleRow(TEXT("Danger"), FLinearColor(1.0f, 0.25f, 0.25f, 1.0f), 18);
	AddStyleRow(TEXT("Success"), FLinearColor(0.2f, 1.0f, 0.35f, 1.0f), 18);
	AddStyleRow(TEXT("Trade"), FLinearColor(0.15f, 0.85f, 1.0f, 1.0f), 18);
	AddStyleRow(TEXT("Gold"), FLinearColor(1.0f, 0.85f, 0.1f, 1.0f), 18);
	AddStyleRow(TEXT("Quest"), FLinearColor(0.85f, 0.4f, 1.0f, 1.0f), 18);
	AddStyleRow(TEXT("Info"), FLinearColor(0.35f, 0.75f, 1.0f, 1.0f), 18);
	AddStyleRow(TEXT("Muted"), FLinearColor(0.6f, 0.6f, 0.6f, 0.9f), 18);
	AddStyleRow(TEXT("Disabled"), FLinearColor(0.45f, 0.45f, 0.45f, 0.8f), 18);
	AddStyleRow(TEXT("ConditionFail"), FLinearColor(0.45f, 0.45f, 0.45f, 0.8f), 18);

	TestTrue(TEXT("Saved DT_DialogueTextStyles"),
		SDQ_ContentRebuildHelper::SaveAssetPackage(StyleTablePkg, DT_Styles));

	// 3.2 /SimpleDialogue_Quest/UI/Dialogue/WBP_OptionWidget
	UWidgetBlueprint* WBP_OptionWidget = SDQ_ContentRebuildHelper::CreateOrRecreateWidgetBlueprint(
		TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_OptionWidget"), USDQ_DialogueOptionWidget::StaticClass());
	if (!TestNotNull(TEXT("Created WBP_OptionWidget"), WBP_OptionWidget)) return false;
	{
		UWidgetTree* Tree = WBP_OptionWidget->WidgetTree;
		UButton* OptionButton = SDQ_ContentRebuildHelper::ConstructBoundWidget<UButton>(Tree, TEXT("OptionButton"), true);
		URichTextBlock* OptionText = SDQ_ContentRebuildHelper::ConstructBoundWidget<URichTextBlock>(Tree, TEXT("OptionText"), true);
		OptionButton->SetBackgroundColor(FLinearColor(0.12f, 0.14f, 0.18f, 0.9f));
		OptionText->SetTextStyleSet(DT_Styles);
		OptionText->SetAutoWrapText(true);
		Tree->RootWidget = OptionButton;
		if (UButtonSlot* BtnSlot = Cast<UButtonSlot>(OptionButton->AddChild(OptionText)))
		{
			BtnSlot->SetPadding(FMargin(16.0f, 8.0f, 16.0f, 8.0f));
			BtnSlot->SetHorizontalAlignment(HAlign_Fill);
			BtnSlot->SetVerticalAlignment(VAlign_Center);
		}

		SDQ_ContentRebuildHelper::AssignParentAndCompile(WBP_OptionWidget, USDQ_DialogueOptionWidget::StaticClass());
		if (UObject* CDO = WBP_OptionWidget->GeneratedClass ? WBP_OptionWidget->GeneratedClass->GetDefaultObject() : nullptr)
		{
			SDQ_ContentRebuildHelper::SetObjectPropertyByName(CDO, TEXT("RichTextStyleSet"), DT_Styles);
		}
		FKismetEditorUtilities::CompileBlueprint(WBP_OptionWidget);
		TestTrue(TEXT("Saved WBP_OptionWidget"),
			SDQ_ContentRebuildHelper::SaveAssetPackage(WBP_OptionWidget->GetOutermost(), WBP_OptionWidget));
	}

	// 3.3 /SimpleDialogue_Quest/UI/Dialogue/WBP_DialogueWidget
	UWidgetBlueprint* WBP_DialogueWidget = SDQ_ContentRebuildHelper::CreateOrRecreateWidgetBlueprint(
		TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_DialogueWidget"), USDQ_DialogueWidget::StaticClass());
	if (!TestNotNull(TEXT("Created WBP_DialogueWidget"), WBP_DialogueWidget)) return false;
	{
		UWidgetTree* Tree = WBP_DialogueWidget->WidgetTree;
		UOverlay* DialogueRoot = SDQ_ContentRebuildHelper::ConstructBoundWidget<UOverlay>(Tree, TEXT("DialogueRoot"), false);
		USizeBox* DialoguePanelSize = SDQ_ContentRebuildHelper::ConstructBoundWidget<USizeBox>(Tree, TEXT("DialoguePanelSize"), false);
		UBorder* DialoguePanel = SDQ_ContentRebuildHelper::ConstructBoundWidget<UBorder>(Tree, TEXT("DialoguePanel"), false);
		UVerticalBox* DialoguePanelStack = SDQ_ContentRebuildHelper::ConstructBoundWidget<UVerticalBox>(Tree, TEXT("DialoguePanelStack"), false);
		URichTextBlock* DialogueText = SDQ_ContentRebuildHelper::ConstructBoundWidget<URichTextBlock>(Tree, TEXT("DialogueText"), true);
		UScrollBox* OptionsScrollBox = SDQ_ContentRebuildHelper::ConstructBoundWidget<UScrollBox>(Tree, TEXT("OptionsScrollBox"), false);
		UVerticalBox* OptionsContainer = SDQ_ContentRebuildHelper::ConstructBoundWidget<UVerticalBox>(Tree, TEXT("OptionsContainer"), true);
		UTextBlock* DownArrowIndicator = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("DownArrowIndicator"), true);

		DialoguePanelSize->SetHeightOverride(280.0f);
		DialoguePanel->SetBrushColor(FLinearColor(0.04f, 0.05f, 0.08f, 0.85f));
		DialoguePanel->SetPadding(FMargin(28.0f, 22.0f, 28.0f, 22.0f));
		DialogueText->SetTextStyleSet(DT_Styles);
		DialogueText->SetAutoWrapText(true);
		OptionsScrollBox->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
		OptionsScrollBox->SetAnimateWheelScrolling(true);
		OptionsScrollBox->SetScrollBarVisibility(ESlateVisibility::Visible);
		DownArrowIndicator->SetText(FText::FromString(TEXT("▼")));
		if (TargetFont) DownArrowIndicator->SetFont(FSlateFontInfo(TargetFont, 16));
		DownArrowIndicator->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.25f, 1.0f)));

		Tree->RootWidget = DialogueRoot;
		if (UOverlaySlot* RootSlot = DialogueRoot->AddChildToOverlay(DialoguePanelSize))
		{
			RootSlot->SetHorizontalAlignment(HAlign_Fill);
			RootSlot->SetVerticalAlignment(VAlign_Bottom);
			RootSlot->SetPadding(FMargin(80.0f, 0.0f, 80.0f, 42.0f));
		}
		DialoguePanelSize->AddChild(DialoguePanel);
		DialoguePanel->AddChild(DialoguePanelStack);
		DialoguePanelStack->AddChildToVerticalBox(DialogueText);
		if (UVerticalBoxSlot* ScrollSlot = DialoguePanelStack->AddChildToVerticalBox(OptionsScrollBox))
		{
			ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ScrollSlot->SetPadding(FMargin(0.0f, 18.0f, 0.0f, 0.0f));
		}
		OptionsScrollBox->AddChild(OptionsContainer);
		if (UVerticalBoxSlot* ArrowSlot = DialoguePanelStack->AddChildToVerticalBox(DownArrowIndicator))
		{
			ArrowSlot->SetHorizontalAlignment(HAlign_Center);
			ArrowSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));
		}

		SDQ_ContentRebuildHelper::AssignParentAndCompile(WBP_DialogueWidget, USDQ_DialogueWidget::StaticClass());
		if (UObject* CDO = WBP_DialogueWidget->GeneratedClass ? WBP_DialogueWidget->GeneratedClass->GetDefaultObject() : nullptr)
		{
			SDQ_ContentRebuildHelper::SetObjectPropertyByName(CDO, TEXT("OptionWidgetClass"), WBP_OptionWidget->GeneratedClass);
			SDQ_ContentRebuildHelper::SetObjectPropertyByName(CDO, TEXT("RichTextStyleSet"), DT_Styles);
		}
		FKismetEditorUtilities::CompileBlueprint(WBP_DialogueWidget);
		TestTrue(TEXT("Saved WBP_DialogueWidget"),
			SDQ_ContentRebuildHelper::SaveAssetPackage(WBP_DialogueWidget->GetOutermost(), WBP_DialogueWidget));
	}

	// 3.4 /SimpleDialogue_Quest/UI/Dialogue/WBP_NonBlockingDialogueOptionWidget
	UWidgetBlueprint* WBP_NonBlockingOptionWidget = SDQ_ContentRebuildHelper::CreateOrRecreateWidgetBlueprint(
		TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_NonBlockingDialogueOptionWidget"), USDQ_NonBlockingDialogueOptionWidget::StaticClass());
	if (!TestNotNull(TEXT("Created WBP_NonBlockingDialogueOptionWidget"), WBP_NonBlockingOptionWidget)) return false;
	{
		UWidgetTree* Tree = WBP_NonBlockingOptionWidget->WidgetTree;
		USizeBox* OptionSizeBox = SDQ_ContentRebuildHelper::ConstructBoundWidget<USizeBox>(Tree, TEXT("OptionSizeBox"), false);
		UButton* OptionButton = SDQ_ContentRebuildHelper::ConstructBoundWidget<UButton>(Tree, TEXT("OptionButton"), true);
		UBorder* OptionPadding = SDQ_ContentRebuildHelper::ConstructBoundWidget<UBorder>(Tree, TEXT("OptionPadding"), false);
		URichTextBlock* OptionText = SDQ_ContentRebuildHelper::ConstructBoundWidget<URichTextBlock>(Tree, TEXT("OptionText"), true);

		OptionSizeBox->SetWidthOverride(380.0f);
		OptionSizeBox->SetMinDesiredHeight(46.0f);
		OptionButton->SetBackgroundColor(FLinearColor(0.08f, 0.09f, 0.12f, 0.88f));
		OptionPadding->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
		OptionPadding->SetPadding(FMargin(14.0f, 8.0f, 14.0f, 8.0f));
		OptionText->SetTextStyleSet(DT_Styles);
		OptionText->SetAutoWrapText(true);
		Tree->RootWidget = OptionSizeBox;
		OptionSizeBox->AddChild(OptionButton);
		if (UButtonSlot* BtnSlot = Cast<UButtonSlot>(OptionButton->AddChild(OptionPadding)))
		{
			BtnSlot->SetPadding(FMargin(0.0f));
			BtnSlot->SetHorizontalAlignment(HAlign_Fill);
			BtnSlot->SetVerticalAlignment(VAlign_Fill);
		}
		OptionPadding->AddChild(OptionText);

		SDQ_ContentRebuildHelper::AssignParentAndCompile(WBP_NonBlockingOptionWidget, USDQ_NonBlockingDialogueOptionWidget::StaticClass());
		if (UObject* CDO = WBP_NonBlockingOptionWidget->GeneratedClass ? WBP_NonBlockingOptionWidget->GeneratedClass->GetDefaultObject() : nullptr)
		{
			SDQ_ContentRebuildHelper::SetObjectPropertyByName(CDO, TEXT("RichTextStyleSet"), DT_Styles);
		}
		FKismetEditorUtilities::CompileBlueprint(WBP_NonBlockingOptionWidget);
		TestTrue(TEXT("Saved WBP_NonBlockingDialogueOptionWidget"),
			SDQ_ContentRebuildHelper::SaveAssetPackage(WBP_NonBlockingOptionWidget->GetOutermost(), WBP_NonBlockingOptionWidget));
	}

	// 3.5 /SimpleDialogue_Quest/UI/Dialogue/WBP_NonBlockingDialogueWidget
	UWidgetBlueprint* WBP_NonBlockingDialogueWidget = SDQ_ContentRebuildHelper::CreateOrRecreateWidgetBlueprint(
		TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_NonBlockingDialogueWidget"), USDQ_NonBlockingDialogueWidget::StaticClass());
	if (!TestNotNull(TEXT("Created WBP_NonBlockingDialogueWidget"), WBP_NonBlockingDialogueWidget)) return false;
	{
		UWidgetTree* Tree = WBP_NonBlockingDialogueWidget->WidgetTree;
		UCanvasPanel* NonBlockingDialogueRoot = SDQ_ContentRebuildHelper::ConstructBoundWidget<UCanvasPanel>(Tree, TEXT("NonBlockingDialogueRoot"), false);
		UBorder* DialogueTextPanel = SDQ_ContentRebuildHelper::ConstructBoundWidget<UBorder>(Tree, TEXT("DialogueTextPanel"), false);
		URichTextBlock* DialogueText = SDQ_ContentRebuildHelper::ConstructBoundWidget<URichTextBlock>(Tree, TEXT("DialogueText"), true);
		UVerticalBox* OptionsContainer = SDQ_ContentRebuildHelper::ConstructBoundWidget<UVerticalBox>(Tree, TEXT("OptionsContainer"), true);
		UTextBlock* DownArrowIndicator = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("DownArrowIndicator"), true);

		DialogueTextPanel->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		DialogueTextPanel->SetPadding(FMargin(18.0f, 10.0f, 18.0f, 10.0f));
		DialogueText->SetTextStyleSet(DT_Styles);
		DialogueText->SetAutoWrapText(true);
		DownArrowIndicator->SetText(FText::FromString(TEXT("▼")));
		if (TargetFont) DownArrowIndicator->SetFont(FSlateFontInfo(TargetFont, 14));
		DownArrowIndicator->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.25f, 1.0f)));

		Tree->RootWidget = NonBlockingDialogueRoot;
		if (UCanvasPanelSlot* TextSlot = NonBlockingDialogueRoot->AddChildToCanvas(DialogueTextPanel))
		{
			TextSlot->SetAnchors(FAnchors(0.5f, 1.0f, 0.5f, 1.0f));
			TextSlot->SetAlignment(FVector2D(0.5f, 1.0f));
			TextSlot->SetPosition(FVector2D(0.0f, -56.0f));
			TextSlot->SetAutoSize(true);
			TextSlot->SetZOrder(10);
		}
		DialogueTextPanel->AddChild(DialogueText);

		if (UCanvasPanelSlot* OptSlot = NonBlockingDialogueRoot->AddChildToCanvas(OptionsContainer))
		{
			OptSlot->SetAnchors(FAnchors(0.0f, 0.5f, 0.0f, 0.5f));
			OptSlot->SetAlignment(FVector2D(0.0f, 0.5f));
			OptSlot->SetPosition(FVector2D(36.0f, 0.0f));
			OptSlot->SetSize(FVector2D(420.0f, 320.0f));
			OptSlot->SetAutoSize(false);
			OptSlot->SetZOrder(20);
		}

		if (UCanvasPanelSlot* ArrowSlot = NonBlockingDialogueRoot->AddChildToCanvas(DownArrowIndicator))
		{
			ArrowSlot->SetAnchors(FAnchors(0.5f, 1.0f, 0.5f, 1.0f));
			ArrowSlot->SetAlignment(FVector2D(0.5f, 1.0f));
			ArrowSlot->SetPosition(FVector2D(0.0f, -24.0f));
			ArrowSlot->SetAutoSize(true);
			ArrowSlot->SetZOrder(15);
		}

		SDQ_ContentRebuildHelper::AssignParentAndCompile(WBP_NonBlockingDialogueWidget, USDQ_NonBlockingDialogueWidget::StaticClass());
		if (UObject* CDO = WBP_NonBlockingDialogueWidget->GeneratedClass ? WBP_NonBlockingDialogueWidget->GeneratedClass->GetDefaultObject() : nullptr)
		{
			SDQ_ContentRebuildHelper::SetObjectPropertyByName(CDO, TEXT("OptionWidgetClass"), WBP_NonBlockingOptionWidget->GeneratedClass);
			SDQ_ContentRebuildHelper::SetObjectPropertyByName(CDO, TEXT("RichTextStyleSet"), DT_Styles);
		}
		FKismetEditorUtilities::CompileBlueprint(WBP_NonBlockingDialogueWidget);
		TestTrue(TEXT("Saved WBP_NonBlockingDialogueWidget"),
			SDQ_ContentRebuildHelper::SaveAssetPackage(WBP_NonBlockingDialogueWidget->GetOutermost(), WBP_NonBlockingDialogueWidget));
	}

	// 3.6 /SimpleDialogue_Quest/UI/Quest/WBP_QuestListEntry
	UWidgetBlueprint* WBP_QuestListEntry = SDQ_ContentRebuildHelper::CreateOrRecreateWidgetBlueprint(
		TEXT("/SimpleDialogue_Quest/UI/Quest/WBP_QuestListEntry"), USDQ_QuestListEntryWidget::StaticClass());
	if (!TestNotNull(TEXT("Created WBP_QuestListEntry"), WBP_QuestListEntry)) return false;
	{
		UWidgetTree* Tree = WBP_QuestListEntry->WidgetTree;
		UHorizontalBox* EntryRow = SDQ_ContentRebuildHelper::ConstructBoundWidget<UHorizontalBox>(Tree, TEXT("EntryRow"), false);
		UOverlay* BadgeOverlay = SDQ_ContentRebuildHelper::ConstructBoundWidget<UOverlay>(Tree, TEXT("BadgeOverlay"), false);
		UImage* Image_TrackingBadge = SDQ_ContentRebuildHelper::ConstructBoundWidget<UImage>(Tree, TEXT("Image_TrackingBadge"), true);
		UTextBlock* Text_TrackingNumber = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Text_TrackingNumber"), true);
		UTextBlock* Text_QuestTitle = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Text_QuestTitle"), true);
		UTextBlock* Text_QuestProgress = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Text_QuestProgress"), true);

		if (TargetFont)
		{
			Text_TrackingNumber->SetFont(FSlateFontInfo(TargetFont, 12));
			Text_QuestTitle->SetFont(FSlateFontInfo(TargetFont, 16));
			Text_QuestProgress->SetFont(FSlateFontInfo(TargetFont, 14));
		}
		Text_QuestProgress->SetColorAndOpacity(FSlateColor(FLinearColor(0.75f, 0.8f, 0.88f, 1.0f)));

		Tree->RootWidget = EntryRow;
		if (UHorizontalBoxSlot* BadgeSlot = EntryRow->AddChildToHorizontalBox(BadgeOverlay))
		{
			BadgeSlot->SetPadding(FMargin(8.0f, 6.0f, 8.0f, 6.0f));
			BadgeSlot->SetVerticalAlignment(VAlign_Center);
		}
		if (UOverlaySlot* ImgSlot = BadgeOverlay->AddChildToOverlay(Image_TrackingBadge))
		{
			ImgSlot->SetHorizontalAlignment(HAlign_Center);
			ImgSlot->SetVerticalAlignment(VAlign_Center);
		}
		if (UOverlaySlot* NumSlot = BadgeOverlay->AddChildToOverlay(Text_TrackingNumber))
		{
			NumSlot->SetHorizontalAlignment(HAlign_Center);
			NumSlot->SetVerticalAlignment(VAlign_Center);
		}
		if (UHorizontalBoxSlot* TitleSlot = EntryRow->AddChildToHorizontalBox(Text_QuestTitle))
		{
			TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			TitleSlot->SetPadding(FMargin(4.0f, 8.0f, 8.0f, 8.0f));
			TitleSlot->SetVerticalAlignment(VAlign_Center);
		}
		if (UHorizontalBoxSlot* ProgSlot = EntryRow->AddChildToHorizontalBox(Text_QuestProgress))
		{
			ProgSlot->SetPadding(FMargin(8.0f, 8.0f, 12.0f, 8.0f));
			ProgSlot->SetVerticalAlignment(VAlign_Center);
		}

		SDQ_ContentRebuildHelper::AssignParentAndCompile(WBP_QuestListEntry, USDQ_QuestListEntryWidget::StaticClass());
		TestTrue(TEXT("Saved WBP_QuestListEntry"),
			SDQ_ContentRebuildHelper::SaveAssetPackage(WBP_QuestListEntry->GetOutermost(), WBP_QuestListEntry));
	}

	// 3.7 /SimpleDialogue_Quest/UI/Quest/WBP_QuestJournalWidget
	UWidgetBlueprint* WBP_QuestJournalWidget = SDQ_ContentRebuildHelper::CreateOrRecreateWidgetBlueprint(
		TEXT("/SimpleDialogue_Quest/UI/Quest/WBP_QuestJournalWidget"), USDQ_QuestJournalWidget::StaticClass());
	if (!TestNotNull(TEXT("Created WBP_QuestJournalWidget"), WBP_QuestJournalWidget)) return false;
	{
		UWidgetTree* Tree = WBP_QuestJournalWidget->WidgetTree;
		UOverlay* JournalRoot = SDQ_ContentRebuildHelper::ConstructBoundWidget<UOverlay>(Tree, TEXT("JournalRoot"), false);
		UBorder* JournalPanel = SDQ_ContentRebuildHelper::ConstructBoundWidget<UBorder>(Tree, TEXT("JournalPanel"), false);
		UHorizontalBox* MainSplit = SDQ_ContentRebuildHelper::ConstructBoundWidget<UHorizontalBox>(Tree, TEXT("MainSplit"), false);
		UVerticalBox* LeftColumn = SDQ_ContentRebuildHelper::ConstructBoundWidget<UVerticalBox>(Tree, TEXT("LeftColumn"), false);
		UHorizontalBox* FilterTabs = SDQ_ContentRebuildHelper::ConstructBoundWidget<UHorizontalBox>(Tree, TEXT("FilterTabs"), false);
		UVerticalBox* RightColumn = SDQ_ContentRebuildHelper::ConstructBoundWidget<UVerticalBox>(Tree, TEXT("RightColumn"), false);

		UButton* Btn_ActiveQuests = SDQ_ContentRebuildHelper::ConstructBoundWidget<UButton>(Tree, TEXT("Btn_ActiveQuests"), true);
		UTextBlock* Label_ActiveQuests = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Label_ActiveQuests"), false);
		UButton* Btn_CompletedQuests = SDQ_ContentRebuildHelper::ConstructBoundWidget<UButton>(Tree, TEXT("Btn_CompletedQuests"), true);
		UTextBlock* Label_CompletedQuests = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Label_CompletedQuests"), false);
		UListView* ListView_Quests = SDQ_ContentRebuildHelper::ConstructBoundWidget<UListView>(Tree, TEXT("ListView_Quests"), true);
		UImage* Image_State = SDQ_ContentRebuildHelper::ConstructBoundWidget<UImage>(Tree, TEXT("Image_State"), true);
		UTextBlock* Text_Stage = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Text_Stage"), true);
		UTextBlock* Text_DetailName = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Text_DetailName"), true);
		UTextBlock* Text_DetailProgress = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Text_DetailProgress"), true);
		URichTextBlock* Text_DetailDescription = SDQ_ContentRebuildHelper::ConstructBoundWidget<URichTextBlock>(Tree, TEXT("Text_DetailDescription"), true);
		UButton* Btn_TrackQuest = SDQ_ContentRebuildHelper::ConstructBoundWidget<UButton>(Tree, TEXT("Btn_TrackQuest"), true);
		UTextBlock* Label_TrackQuest = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Label_TrackQuest"), false);

		JournalPanel->SetBrushColor(FLinearColor(0.05f, 0.06f, 0.09f, 0.92f));
		JournalPanel->SetPadding(FMargin(24.0f, 20.0f, 24.0f, 20.0f));
		Label_ActiveQuests->SetText(NSLOCTEXT("SDQContentRebuild", "ActiveQuestsTab", "Active"));
		Label_CompletedQuests->SetText(NSLOCTEXT("SDQContentRebuild", "CompletedQuestsTab", "Completed"));
		Label_TrackQuest->SetText(NSLOCTEXT("SDQContentRebuild", "TrackQuestBtn", "Track Quest"));
		if (TargetFont)
		{
			Label_ActiveQuests->SetFont(FSlateFontInfo(TargetFont, 15));
			Label_CompletedQuests->SetFont(FSlateFontInfo(TargetFont, 15));
			Label_TrackQuest->SetFont(FSlateFontInfo(TargetFont, 16));
			Text_Stage->SetFont(FSlateFontInfo(TargetFont, 14));
			Text_DetailName->SetFont(FSlateFontInfo(TargetFont, 22));
			Text_DetailProgress->SetFont(FSlateFontInfo(TargetFont, 15));
		}
		Text_DetailName->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.86f, 0.35f, 1.0f)));
		Text_DetailProgress->SetColorAndOpacity(FSlateColor(FLinearColor(0.7f, 0.85f, 1.0f, 1.0f)));
		Text_DetailDescription->SetTextStyleSet(DT_Styles);
		Text_DetailDescription->SetAutoWrapText(true);
		if (FObjectPropertyBase* EntryClassProp = FindFProperty<FObjectPropertyBase>(UListView::StaticClass(), TEXT("EntryWidgetClass")))
		{
			EntryClassProp->SetObjectPropertyValue_InContainer(ListView_Quests, WBP_QuestListEntry->GeneratedClass);
		}

		Tree->RootWidget = JournalRoot;
		if (UOverlaySlot* PanelSlot = JournalRoot->AddChildToOverlay(JournalPanel))
		{
			PanelSlot->SetHorizontalAlignment(HAlign_Fill);
			PanelSlot->SetVerticalAlignment(VAlign_Fill);
			PanelSlot->SetPadding(FMargin(160.0f, 90.0f, 160.0f, 90.0f));
		}
		JournalPanel->AddChild(MainSplit);
		if (UHorizontalBoxSlot* LeftSlot = MainSplit->AddChildToHorizontalBox(LeftColumn))
		{
			FSlateChildSize LeftSize(ESlateSizeRule::Fill);
			LeftSize.Value = 0.38f;
			LeftSlot->SetSize(LeftSize);
			LeftSlot->SetPadding(FMargin(0.0f, 0.0f, 16.0f, 0.0f));
		}
		if (UHorizontalBoxSlot* RightSlot = MainSplit->AddChildToHorizontalBox(RightColumn))
		{
			FSlateChildSize RightSize(ESlateSizeRule::Fill);
			RightSize.Value = 0.62f;
			RightSlot->SetSize(RightSize);
			RightSlot->SetPadding(FMargin(16.0f, 0.0f, 0.0f, 0.0f));
		}

		LeftColumn->AddChildToVerticalBox(FilterTabs);
		Btn_ActiveQuests->AddChild(Label_ActiveQuests);
		Btn_CompletedQuests->AddChild(Label_CompletedQuests);
		if (UHorizontalBoxSlot* TabSlot0 = FilterTabs->AddChildToHorizontalBox(Btn_ActiveQuests))
		{
			TabSlot0->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			TabSlot0->SetPadding(FMargin(0.0f, 0.0f, 6.0f, 8.0f));
		}
		if (UHorizontalBoxSlot* TabSlot1 = FilterTabs->AddChildToHorizontalBox(Btn_CompletedQuests))
		{
			TabSlot1->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			TabSlot1->SetPadding(FMargin(6.0f, 0.0f, 0.0f, 8.0f));
		}
		if (UVerticalBoxSlot* ListSlot = LeftColumn->AddChildToVerticalBox(ListView_Quests))
		{
			ListSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}

		RightColumn->AddChildToVerticalBox(Image_State);
		RightColumn->AddChildToVerticalBox(Text_Stage);
		RightColumn->AddChildToVerticalBox(Text_DetailName);
		RightColumn->AddChildToVerticalBox(Text_DetailProgress);
		if (UVerticalBoxSlot* DescSlot = RightColumn->AddChildToVerticalBox(Text_DetailDescription))
		{
			DescSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			DescSlot->SetPadding(FMargin(0.0f, 12.0f, 0.0f, 12.0f));
		}
		Btn_TrackQuest->AddChild(Label_TrackQuest);
		RightColumn->AddChildToVerticalBox(Btn_TrackQuest);

		SDQ_ContentRebuildHelper::AssignParentAndCompile(WBP_QuestJournalWidget, USDQ_QuestJournalWidget::StaticClass());
		TestTrue(TEXT("Saved WBP_QuestJournalWidget"),
			SDQ_ContentRebuildHelper::SaveAssetPackage(WBP_QuestJournalWidget->GetOutermost(), WBP_QuestJournalWidget));
	}

	// 3.8 /SimpleDialogue_Quest/UI/Quest/WBP_QuestTrackerWidget
	UWidgetBlueprint* WBP_QuestTrackerWidget = SDQ_ContentRebuildHelper::CreateOrRecreateWidgetBlueprint(
		TEXT("/SimpleDialogue_Quest/UI/Quest/WBP_QuestTrackerWidget"), USDQ_QuestTrackerWidget::StaticClass());
	if (!TestNotNull(TEXT("Created WBP_QuestTrackerWidget"), WBP_QuestTrackerWidget)) return false;
	{
		UWidgetTree* Tree = WBP_QuestTrackerWidget->WidgetTree;
		UCanvasPanel* TrackerRoot = SDQ_ContentRebuildHelper::ConstructBoundWidget<UCanvasPanel>(Tree, TEXT("TrackerRoot"), false);
		UBorder* TrackerBorder = SDQ_ContentRebuildHelper::ConstructBoundWidget<UBorder>(Tree, TEXT("TrackerBorder"), false);
		UVerticalBox* TrackerStack = SDQ_ContentRebuildHelper::ConstructBoundWidget<UVerticalBox>(Tree, TEXT("TrackerStack"), false);
		UTextBlock* Text_QuestName = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Text_QuestName"), true);
		UTextBlock* Text_Directive = SDQ_ContentRebuildHelper::ConstructBoundWidget<UTextBlock>(Tree, TEXT("Text_Directive"), true);

		TrackerBorder->SetBrushColor(FLinearColor(0.04f, 0.05f, 0.08f, 0.78f));
		TrackerBorder->SetPadding(FMargin(14.0f, 10.0f, 14.0f, 10.0f));
		if (TargetFont)
		{
			Text_QuestName->SetFont(FSlateFontInfo(TargetFont, 16));
			Text_Directive->SetFont(FSlateFontInfo(TargetFont, 13));
		}
		Text_QuestName->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.3f, 1.0f)));
		Text_Directive->SetColorAndOpacity(FSlateColor(FLinearColor(0.9f, 0.92f, 0.95f, 1.0f)));
		Text_Directive->SetAutoWrapText(true);

		Tree->RootWidget = TrackerRoot;
		if (UCanvasPanelSlot* Slot = TrackerRoot->AddChildToCanvas(TrackerBorder))
		{
			Slot->SetAnchors(FAnchors(1.0f, 0.0f, 1.0f, 0.0f));
			Slot->SetAlignment(FVector2D(1.0f, 0.0f));
			Slot->SetPosition(FVector2D(-32.0f, 32.0f));
			Slot->SetAutoSize(true);
		}
		TrackerBorder->AddChild(TrackerStack);
		TrackerStack->AddChildToVerticalBox(Text_QuestName);
		TrackerStack->AddChildToVerticalBox(Text_Directive);

		SDQ_ContentRebuildHelper::AssignParentAndCompile(WBP_QuestTrackerWidget, USDQ_QuestTrackerWidget::StaticClass());
		TestTrue(TEXT("Saved WBP_QuestTrackerWidget"),
			SDQ_ContentRebuildHelper::SaveAssetPackage(WBP_QuestTrackerWidget->GetOutermost(), WBP_QuestTrackerWidget));
	}

	// 3.9 /SimpleDialogue_Quest/Settings/DA_SDQ_Config_Realistic, DA_SDQ_Config_Arcade, DA_SDQ_Config_Minimal
	auto SaveConfigPreset = [&](const FString& PkgPath, const FString& AssetName, USDQ_ConfigDataAsset* TemplateDA)
	{
		if (!TemplateDA) return;
		if (UPackage* OldPkg = FindPackage(nullptr, *PkgPath)) ResetLoaders(OldPkg);
		UPackage* Pkg = CreatePackage(*PkgPath);
		Pkg->FullyLoad();
		USDQ_ConfigDataAsset* ConfigDA = NewObject<USDQ_ConfigDataAsset>(Pkg, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		ConfigDA->PresetDisplayName = TemplateDA->PresetDisplayName;
		ConfigDA->Config = TemplateDA->Config;
		TestTrue(FString::Printf(TEXT("Saved %s"), *AssetName),
			SDQ_ContentRebuildHelper::SaveAssetPackage(Pkg, ConfigDA));
	};

	SaveConfigPreset(TEXT("/SimpleDialogue_Quest/Settings/DA_SDQ_Config_Realistic"), TEXT("DA_SDQ_Config_Realistic"), USDQ_ConfigDataAsset::MakeRealisticPreset(GetTransientPackage()));
	SaveConfigPreset(TEXT("/SimpleDialogue_Quest/Settings/DA_SDQ_Config_Arcade"), TEXT("DA_SDQ_Config_Arcade"), USDQ_ConfigDataAsset::MakeArcadePreset(GetTransientPackage()));
	SaveConfigPreset(TEXT("/SimpleDialogue_Quest/Settings/DA_SDQ_Config_Minimal"), TEXT("DA_SDQ_Config_Minimal"), USDQ_ConfigDataAsset::MakeMinimalPerformancePreset(GetTransientPackage()));

	// 3.10 确保 /SimpleDialogue_Quest/SimpleDialogue_QuestLevel/Materials/M_SDQ_Master 存在并保存
	const FString MasterMatPkgPath = TEXT("/SimpleDialogue_Quest/SimpleDialogue_QuestLevel/Materials/M_SDQ_Master");
	if (UPackage* OldPkg = FindPackage(nullptr, *MasterMatPkgPath)) ResetLoaders(OldPkg);
	UPackage* MatPkg = CreatePackage(*MasterMatPkgPath);
	MatPkg->FullyLoad();
	UMaterial* MasterMat = NewObject<UMaterial>(MatPkg, TEXT("M_SDQ_Master"), RF_Public | RF_Standalone | RF_Transactional);
	if (MasterMat && MasterMat->GetEditorOnlyData())
	{
		UMaterialExpressionVectorParameter* VecParam = NewObject<UMaterialExpressionVectorParameter>(MasterMat);
		VecParam->ParameterName = TEXT("Color");
		VecParam->DefaultValue = FLinearColor::White;
		MasterMat->GetEditorOnlyData()->ExpressionCollection.Expressions.Add(VecParam);
		MasterMat->GetEditorOnlyData()->BaseColor.Connect(0, VecParam);
		MasterMat->PreEditChange(nullptr);
		MasterMat->PostEditChange();
		TestTrue(TEXT("Saved M_SDQ_Master"),
			SDQ_ContentRebuildHelper::SaveAssetPackage(MatPkg, MasterMat));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
