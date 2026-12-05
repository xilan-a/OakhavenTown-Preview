// Copyright @Cooker Dev

#include "Workbench/SMGC_SettingsEditor.h"

#include "Settings/MGC_MinigameSettings.h"
#include "Modules/MGC_MinigameSettingSection.h"
#include "Workbench/MGC_SettingsEditorToolkit.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "ClassViewerModule.h"
#include "ClassViewerFilter.h"
#include "DetailsViewArgs.h"
#include "Engine/Selection.h"
#include "IDetailsView.h"
#include "Kismet2/SClassPickerDialog.h"
#include "Layout/Children.h"
#include "Misc/MessageDialog.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SMGC_SettingsEditor"

namespace
{
	/** 分区类选择过滤器：UMGC_MinigameSettingSection 的非抽象子类 */
	class FMGC_SectionClassFilter final : public IClassViewerFilter
	{
	public:
		virtual bool IsClassAllowed(
			const FClassViewerInitializationOptions& InInitOptions,
			const UClass* InClass,
			TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
		{
			if (!InClass) return false;
			if (InClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_HideDropDown)) return false;
			return InClass->IsChildOf(UMGC_MinigameSettingSection::StaticClass()) &&
				InClass != UMGC_MinigameSettingSection::StaticClass();
		}

		virtual bool IsUnloadedClassAllowed(
			const FClassViewerInitializationOptions& InInitOptions,
			const TSharedRef<const IUnloadedBlueprintData> InUnloadedClassData,
			TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
		{
			TSet<const UClass*> Allowed;
			Allowed.Add(UMGC_MinigameSettingSection::StaticClass());
			return InFilterFuncs->IfInChildOfClassesSet(Allowed, InUnloadedClassData) != EFilterReturn::Failed;
		}
	};
}

void SMGC_SettingsEditor::Construct(const FArguments& InArgs)
{
	Settings = InArgs._Settings;
	EditorToolkit = InArgs._EditorToolkit;

	ChildSlot
	[
		SNew(SVerticalBox)
		// 1. 顶部资产横幅
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			BuildHeroBanner()
		]
		// 2. 主体工作区（左导航 | 右内容）
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSplitter)
			+ SSplitter::Slot()
			.Value(0.26f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
				.Padding(FMargin(4.0f, 6.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SAssignNew(NavigationBox, SVerticalBox)
						]
					]
					// 底部：添加或一键补齐分区
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2.0f, 6.0f, 2.0f, 2.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 0.0f, 0.0f, 4.0f)
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
							.Padding(2.0f)
							[
								SNew(SButton)
								.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
								.HAlign(HAlign_Center)
								.ContentPadding(FMargin(8.0f, 6.0f))
								.ToolTipText(LOCTEXT("Btn_FillDefault_Tip", "一键补齐全部 8 款内置小游戏的默认设置分区"))
								.OnClicked(this, &SMGC_SettingsEditor::OnFillDefaultSectionsClicked)
								[
									SNew(STextBlock)
									.Text(LOCTEXT("Btn_FillDefault", "补齐全部默认分区"))
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
									.ColorAndOpacity(FLinearColor(0.55f, 0.90f, 0.72f, 1.0f))
								]
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
							.Padding(2.0f)
							[
								SNew(SButton)
								.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
								.HAlign(HAlign_Center)
								.ContentPadding(FMargin(8.0f, 7.0f))
								.ToolTipText(LOCTEXT("Btn_AddSection_Tip", "选择一个设置分区类型（新小游戏 = 新分区类），加入本合集"))
								.OnClicked(this, &SMGC_SettingsEditor::OnAddSectionClicked)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(0.0f, 0.0f, 6.0f, 0.0f)
									[
										SNew(SImage)
										.Image(FAppStyle::GetBrush(TEXT("Icons.PlusCircle")))
										.DesiredSizeOverride(FVector2D(14.0f, 14.0f))
										.ColorAndOpacity(FLinearColor(0.65f, 0.45f, 1.0f, 1.0f))
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(STextBlock)
										.Text(LOCTEXT("Btn_AddSection", "+ 添加小游戏设置分区"))
										.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
										.ColorAndOpacity(FLinearColor(0.93f, 0.91f, 1.0f, 1.0f))
									]
								]
							]
						]
					]
				]
			]
			+ SSplitter::Slot()
			.Value(0.74f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
				.Padding(FMargin(10.0f, 10.0f))
				[
					SAssignNew(ContentBox, SBox)
				]
			]
		]
	];

	RefreshSections();
}

// ---------------- Hero 横幅 ----------------

TSharedRef<SWidget> SMGC_SettingsEditor::BuildHeroBanner()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(12.0f, 8.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush(TEXT("Icons.Package")))
				.DesiredSizeOverride(FVector2D(36.0f, 36.0f))
				.ColorAndOpacity(FLinearColor(0.65f, 0.45f, 1.0f, 0.9f))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("HeroTitle", "小游戏设置合集"))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.LargeFont")))
					.ColorAndOpacity(FLinearColor(0.94f, 0.92f, 1.0f))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text_Lambda([this]() -> FText
					{
						if (const UMGC_MinigameSettings* Collection = Settings.Get())
						{
							return FText::AsCultureInvariant(FString::Printf(
								TEXT("%s · %d 个小游戏分区"),
								*Collection->GetName(),
								Collection->Sections.Num()));
						}
						return FText::GetEmpty();
					})
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(12.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("LobbyURL_Label", "默认返回大厅 URL:"))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.MinDesiredWidth(260.0f)
					[
						SNew(SEditableTextBox)
						.HintText(LOCTEXT("LobbyURL_Hint", "留空则回退至来源关卡或 Project Settings"))
						.Text_Lambda([this]() -> FText
						{
							const UMGC_MinigameSettings* Collection = Settings.Get();
							return Collection ? FText::AsCultureInvariant(Collection->DefaultLobbyTravelURL) : FText::GetEmpty();
						})
						.OnTextCommitted_Lambda([this](const FText& NewText, ETextCommit::Type)
						{
							if (UMGC_MinigameSettings* Collection = Settings.Get())
							{
								const FString Trimmed = NewText.ToString().TrimStartAndEnd();
								if (Collection->DefaultLobbyTravelURL != Trimmed)
								{
									FScopedTransaction Transaction(LOCTEXT("Tx_EditLobbyURL", "修改默认返回大厅 URL"));
									Collection->Modify();
									Collection->DefaultLobbyTravelURL = Trimmed;
									Collection->MarkPackageDirty();
								}
							}
						})
					]
				]
			]
		];
}

int32 SMGC_SettingsEditor::GetSectionCount() const
{
	const UMGC_MinigameSettings* Collection = Settings.Get();
	return Collection ? Collection->Sections.Num() : 0;
}

TSharedPtr<SWidget> SMGC_SettingsEditor::GetActiveSectionContent() const
{
	if (!ContentBox.IsValid() || !ContentBox->GetChildren() || ContentBox->GetChildren()->Num() == 0) return nullptr;
	TSharedRef<SWidget> Child = ContentBox->GetChildren()->GetChildAt(0);
	return Child == SNullWidget::NullWidget ? nullptr : TSharedPtr<SWidget>(Child);
}

// ---------------- 导航 ----------------

void SMGC_SettingsEditor::RefreshSections(bool bRebuildContent)
{
	if (bIsRefreshingNavigation || !NavigationBox.IsValid()) return;
	TGuardValue<bool> RefreshGuard(bIsRefreshingNavigation, true);

	NavigationBox->ClearChildren();

	UMGC_MinigameSettings* Collection = Settings.Get();
	if (!Collection)
	{
		SelectedSectionIndex = INDEX_NONE;
		NavigationBox->AddSlot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoAsset", "设置合集资产无效。"))
			];
		if (bRebuildContent && !bIsBuildingSection) RebuildSectionContent();
		return;
	}

	if (SelectedSectionIndex >= Collection->Sections.Num())
	{
		SelectedSectionIndex = Collection->Sections.Num() > 0 ? 0 : INDEX_NONE;
	}

	for (int32 Index = 0; Index < Collection->Sections.Num(); ++Index)
	{
		NavigationBox->AddSlot()
			.AutoHeight()
			.Padding(2.0f, 2.0f)
			[
				BuildSectionNavItem(Index)
			];
	}

	if (Collection->Sections.Num() == 0)
	{
		NavigationBox->AddSlot()
			.AutoHeight()
			.Padding(8.0f, 12.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoSections", "暂无小游戏分区：点击下方「+ 添加小游戏设置分区」开始配置。"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AutoWrapText(true)
			];
	}

	if (bRebuildContent && !bIsBuildingSection) RebuildSectionContent();
}

TSharedRef<SWidget> SMGC_SettingsEditor::BuildSectionNavItem(int32 SectionIndex)
{
	UMGC_MinigameSettingSection* Section = GetSectionAt(SectionIndex);
	const bool bSelected = (SectionIndex == SelectedSectionIndex);

	FText Title = Section ? Section->DisplayName : FText::GetEmpty();
	FText Summary = Section ? GetSectionSummaryText(Section) : FText::GetEmpty();
	if (Summary.IsEmpty())
	{
		Summary = Section ? FText::AsCultureInvariant(Section->GameId.ToString()) : FText::GetEmpty();
	}

	return SNew(SBorder)
		.BorderImage(bSelected
			? FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder"))
			: FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
		.Padding(FMargin(8.0f, 6.0f))
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
			.HAlign(HAlign_Left)
			.ContentPadding(FMargin(6.0f, 5.0f))
			.OnClicked(this, &SMGC_SettingsEditor::OnNavItemClicked, SectionIndex)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(Title)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(bSelected
						? FLinearColor(0.85f, 0.75f, 1.0f)
						: FLinearColor(0.88f, 0.88f, 0.9f))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(Summary)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
		];
}

FReply SMGC_SettingsEditor::OnNavItemClicked(int32 SectionIndex)
{
	SelectSection(SectionIndex);
	return FReply::Handled();
}

FText SMGC_SettingsEditor::GetSectionSummaryText(UMGC_MinigameSettingSection* Section) const
{
	return Section ? Section->GetSectionSummary() : FText::GetEmpty();
}

UMGC_MinigameSettingSection* SMGC_SettingsEditor::GetSectionAt(int32 Index) const
{
	UMGC_MinigameSettings* Collection = Settings.Get();
	return (Collection && Collection->Sections.IsValidIndex(Index))
		? Collection->Sections[Index].Get()
		: nullptr;
}

// ---------------- 内容区 ----------------

void SMGC_SettingsEditor::SelectSection(int32 SectionIndex)
{
	SelectedSectionIndex = SectionIndex;
	RefreshSections();
}

void SMGC_SettingsEditor::RebuildSectionContent()
{
	if (bIsBuildingSection || !ContentBox.IsValid()) return;
	TGuardValue<bool> BuildingGuard(bIsBuildingSection, true);

	UMGC_MinigameSettingSection* Section = GetSectionAt(SelectedSectionIndex);
	if (!Section)
	{
		ContentBox->SetContent(
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 10.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush(TEXT("Icons.PlusCircle")))
					.DesiredSizeOverride(FVector2D(44.0f, 44.0f))
					.ColorAndOpacity(FLinearColor(0.65f, 0.45f, 1.0f, 0.7f))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("EmptyContent", "左侧选择或添加一个小游戏设置分区"))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]);
		if (SectionDetails.IsValid()) SectionDetails->SetObject(nullptr);
		return;
	}

	if (!SectionDetails.IsValid())
	{
		FDetailsViewArgs Args;
		Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		Args.bHideSelectionTip = true;
		Args.bShowOptions = false;
		Args.bShowPropertyMatrixButton = false;
		FPropertyEditorModule& PropertyEditor =
			FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		SectionDetails = PropertyEditor.CreateDetailView(Args);
		SectionDetails->OnFinishedChangingProperties().AddLambda([this](const FPropertyChangedEvent&)
		{
			RefreshSections(false);
		});
	}

	SectionDetails->SetObject(Section);
	if (FMGC_SettingsEditorToolkit* Toolkit = EditorToolkit.Pin().Get())
	{
		Toolkit->TrackEditingObject(Section);
	}

	ContentBox->SetContent(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(4.0f, 2.0f, 4.0f, 8.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						const UMGC_MinigameSettingSection* Cur = GetSectionAt(SelectedSectionIndex);
						return Cur ? Cur->DisplayName : FText::GetEmpty();
					})
					.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
					.ColorAndOpacity(FLinearColor(0.93f, 0.9f, 1.0f))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						const UMGC_MinigameSettingSection* Cur = GetSectionAt(SelectedSectionIndex);
						return Cur ? Cur->GetSectionDescription() : FText::GetEmpty();
					})
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.AutoWrapText(true)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Top)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
				.ContentPadding(FMargin(8.0f, 4.0f))
				.ToolTipText(LOCTEXT("Btn_RemoveSection_Tip", "从合集中移除该分区（分区对象将被删除）"))
				.OnClicked(this, &SMGC_SettingsEditor::OnRemoveSectionClicked)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 5.0f, 0.0f)
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush(TEXT("Icons.Delete")))
						.DesiredSizeOverride(FVector2D(14.0f, 14.0f))
						.ColorAndOpacity(FLinearColor(1.0f, 0.45f, 0.4f, 0.9f))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("Btn_RemoveSection", "移除分区"))
					]
				]
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SectionDetails.ToSharedRef()
		]);
}

// ---------------- 增删分区 ----------------

FReply SMGC_SettingsEditor::OnAddSectionClicked()
{
	UMGC_MinigameSettings* Collection = Settings.Get();
	if (!Collection) return FReply::Unhandled();

	FClassViewerInitializationOptions Options;
	Options.Mode = EClassViewerMode::ClassPicker;
	Options.bShowNoneOption = false;
	// 5.8：单数 ClassFilter 已被 ClassFilters 数组取代
	Options.ClassFilters.Add(MakeShared<FMGC_SectionClassFilter>());

	// 5.8：PickClass 第三参为 UClass*&（TSubclassOf 不再隐式转换）
	UClass* ChosenClass = nullptr;
	const bool bPicked = SClassPickerDialog::PickClass(
		LOCTEXT("PickSectionTitle", "选择设置分区类型"),
		Options,
		ChosenClass,
		UMGC_MinigameSettingSection::StaticClass());
	if (!bPicked || !ChosenClass) return FReply::Handled();

	// 同类型分区只保留一份（重复添加直接选中已有段）
	for (int32 Index = 0; Index < Collection->Sections.Num(); ++Index)
	{
		if (Collection->Sections[Index] && Collection->Sections[Index]->GetClass() == ChosenClass)
		{
			SelectSection(Index);
			return FReply::Handled();
		}
	}

	FScopedTransaction Transaction(LOCTEXT("Tx_AddSection", "添加小游戏设置分区"));
	Collection->Modify();

	UMGC_MinigameSettingSection* NewSection = NewObject<UMGC_MinigameSettingSection>(Collection, ChosenClass);
	if (NewSection->DisplayName.IsEmpty()) NewSection->DisplayName = FText::AsCultureInvariant(ChosenClass->GetDisplayNameText());
	Collection->Sections.Add(NewSection);
	Collection->MarkPackageDirty();

	if (FMGC_SettingsEditorToolkit* Toolkit = EditorToolkit.Pin().Get())
	{
		Toolkit->TrackEditingObject(NewSection);
	}

	SelectSection(Collection->Sections.Num() - 1);
	return FReply::Handled();
}

FReply SMGC_SettingsEditor::OnFillDefaultSectionsClicked()
{
	UMGC_MinigameSettings* Collection = Settings.Get();
	if (!Collection) return FReply::Unhandled();

	FScopedTransaction Transaction(LOCTEXT("Tx_FillDefaultSections", "补齐全部默认小游戏设置分区"));
	Collection->Modify();
	Collection->EnsureDefaultSections();

	if (FMGC_SettingsEditorToolkit* Toolkit = EditorToolkit.Pin().Get())
	{
		for (const TObjectPtr<UMGC_MinigameSettingSection>& Sec : Collection->Sections)
		{
			if (Sec) Toolkit->TrackEditingObject(Sec);
		}
	}

	if (SelectedSectionIndex == INDEX_NONE && Collection->Sections.Num() > 0)
	{
		SelectedSectionIndex = 0;
	}
	RefreshSections();
	return FReply::Handled();
}

FReply SMGC_SettingsEditor::OnRemoveSectionClicked()
{
	UMGC_MinigameSettings* Collection = Settings.Get();
	UMGC_MinigameSettingSection* Section = GetSectionAt(SelectedSectionIndex);
	if (!Collection || !Section) return FReply::Unhandled();

	const FText ConfirmText = FText::AsCultureInvariant(FString::Printf(
		TEXT("确定移除分区「%s」吗？其配置将一并删除。"), *Section->DisplayName.ToString()));
	if (FMessageDialog::Open(EAppMsgType::YesNo, ConfirmText) != EAppReturnType::Yes) return FReply::Handled();

	FScopedTransaction Transaction(LOCTEXT("Tx_RemoveSection", "移除小游戏设置分区"));
	Collection->Modify();

	Collection->Sections.RemoveAll([Section](const TObjectPtr<UMGC_MinigameSettingSection>& Elem)
	{
		return Elem == Section;
	});
	Collection->MarkPackageDirty();

	SelectedSectionIndex = INDEX_NONE;
	RefreshSections();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
