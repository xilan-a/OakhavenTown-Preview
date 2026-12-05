// Copyright Cooker. All Rights Reserved.

#include "Workbench/SCGAS_PresetPickerDlg.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Localization/CGAS_EditorLoc.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/MessageDialog.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

void SCGAS_PresetPickerDlg::Construct(const FArguments& Arguments)
{
	TargetClassInfo = Arguments._TargetClassInfo;
	OnPresetApplied = Arguments._OnPresetApplied;

	// 装载预设列表
	const TArray<FCGAS_CharacterPresetDescription>& Presets = FCGAS_CharacterPresetRegistry::GetAvailablePresets();
	for (const FCGAS_CharacterPresetDescription& Preset : Presets)
	{
		PresetList.Add(MakeShared<FCGAS_CharacterPresetDescription>(Preset));
	}

	const TWeakPtr<SCGAS_PresetPickerDlg> WeakSelf = StaticCastWeakPtr<SCGAS_PresetPickerDlg>(AsWeak());

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(12.0f))
		[
			SNew(SVerticalBox)
			// 1. 顶部向导标题
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush(TEXT("Icons.Settings")))
					.ColorAndOpacity(FLinearColor(0.35f, 0.75f, 1.0f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(CGAS_ED_LOC("Preset_Dlg_Title", "Character Preset Archetype Wizard"))
					.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SSeparator)
			]
			// 2. 主体左右分栏 (左侧预设列表，右侧原型详情)
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			.Padding(FMargin(0.0f, 8.0f))
			[
				SNew(SSplitter)
				// 左侧列表
				+ SSplitter::Slot()
				.Value(0.42f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.Padding(4.0f)
					[
						SAssignNew(ListView, SListView<TSharedPtr<FCGAS_CharacterPresetDescription>>)
						.ListItemsSource(&PresetList)
						.OnGenerateRow(this, &SCGAS_PresetPickerDlg::OnGeneratePresetRow)
						.OnSelectionChanged(this, &SCGAS_PresetPickerDlg::OnPresetSelectionChanged)
						.SelectionMode(ESelectionMode::Single)
					]
				]
				// 右侧详情
				+ SSplitter::Slot()
				.Value(0.58f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.Padding(10.0f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
							[
								SAssignNew(DetailTitleText, STextBlock)
								.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
								.ColorAndOpacity(FLinearColor::White)
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
							[
								SAssignNew(DetailModeText, STextBlock)
								.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
								.ColorAndOpacity(FLinearColor(0.4f, 0.8f, 1.0f, 1.0f))
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
							[
								SAssignNew(DetailDescText, STextBlock)
								.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
								.ColorAndOpacity(FLinearColor(0.85f, 0.85f, 0.85f, 1.0f))
								.AutoWrapText(true)
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(SSeparator)
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
							[
								SAssignNew(DetailContentBox, SVerticalBox)
							]
						]
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SSeparator)
			]
			// 3. 底部确定与取消按钮
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			.Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("PrimaryButton"))
					.Text(CGAS_ED_LOC("Preset_Btn_Apply", "Apply Preset"))
					.IsEnabled_Lambda([WeakSelf]()
					{
						const TSharedPtr<SCGAS_PresetPickerDlg> Pinned = WeakSelf.Pin();
						return Pinned.IsValid() && Pinned->CurrentSelectedPreset.IsValid();
					})
					.OnClicked(this, &SCGAS_PresetPickerDlg::HandleApplyClicked)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.Text(CGAS_ED_LOC("Preset_Btn_Cancel", "Cancel"))
					.OnClicked(this, &SCGAS_PresetPickerDlg::HandleCancelClicked)
				]
			]
		]
	];

	if (PresetList.Num() > 0)
	{
		ListView->SetSelection(PresetList[0]);
	}
}

class SCGAS_PresetRow final : public STableRow<TSharedPtr<FCGAS_CharacterPresetDescription>>
{
public:
	SLATE_BEGIN_ARGS(SCGAS_PresetRow) {}
	SLATE_END_ARGS()

	void Construct(
		const FArguments& InArgs,
		const TSharedRef<STableViewBase>& InOwnerTableView,
		TSharedPtr<FCGAS_CharacterPresetDescription> InItem)
	{
		Item = InItem;

		const bool bIsFull = (Item.IsValid() && Item->TargetMode == ECGAS_CharacterRuntimeMode::FullGAS);
		const FLinearColor BadgeBg = bIsFull ? FLinearColor(0.1f, 0.35f, 0.65f, 0.85f) : FLinearColor(0.08f, 0.38f, 0.28f, 0.85f);
		const FText ModeText = bIsFull ? CGAS_ED_LOC("Mode_Full", "FullGAS") : CGAS_ED_LOC("Mode_Sim", "SimNPC");

		STableRow<TSharedPtr<FCGAS_CharacterPresetDescription>>::Construct(
			STableRow<TSharedPtr<FCGAS_CharacterPresetDescription>>::FArguments()
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("NoBorder")))
				.Padding(FMargin(6.0f, 6.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(STextBlock)
							.Text(Item.IsValid() ? Item->GetLocalizedDisplayName() : FText::GetEmpty())
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
							.ColorAndOpacity(FLinearColor::White)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
						[
							SNew(STextBlock)
							.Text(Item.IsValid() ? Item->GetLocalizedCategory() : FText::GetEmpty())
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
						.BorderBackgroundColor(BadgeBg)
						.Padding(FMargin(5.0f, 2.0f))
						[
							SNew(STextBlock)
							.Text(ModeText)
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
							.ColorAndOpacity(FLinearColor::White)
						]
					]
				]
			],
			InOwnerTableView);
	}

private:
	TSharedPtr<FCGAS_CharacterPresetDescription> Item;
};

TSharedRef<ITableRow> SCGAS_PresetPickerDlg::OnGeneratePresetRow(
	TSharedPtr<FCGAS_CharacterPresetDescription> Item,
	const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(SCGAS_PresetRow, OwnerTable, Item);
}

void SCGAS_PresetPickerDlg::OnPresetSelectionChanged(
	TSharedPtr<FCGAS_CharacterPresetDescription> SelectedItem,
	ESelectInfo::Type SelectInfo)
{
	CurrentSelectedPreset = SelectedItem;
	UpdateDetailsView();
}

void SCGAS_PresetPickerDlg::UpdateDetailsView()
{
	if (!DetailTitleText.IsValid() || !DetailModeText.IsValid() || !DetailDescText.IsValid()) return;

	if (!CurrentSelectedPreset.IsValid())
	{
		DetailTitleText->SetText(CGAS_ED_LOC("Preset_NoneSelected", "Select a preset archetype"));
		DetailModeText->SetText(FText::GetEmpty());
		DetailDescText->SetText(FText::GetEmpty());
		if (DetailContentBox.IsValid()) DetailContentBox->ClearChildren();
		return;
	}

	DetailTitleText->SetText(CurrentSelectedPreset->GetLocalizedDisplayName());
	DetailDescText->SetText(CurrentSelectedPreset->GetLocalizedDescription());

	const bool bIsFull = (CurrentSelectedPreset->TargetMode == ECGAS_CharacterRuntimeMode::FullGAS);
	DetailModeText->SetText(bIsFull
		? CGAS_ED_LOC("Preset_Detail_ModeFull", "Target Architecture: FullGAS (Gameplay Ability System)")
		: CGAS_ED_LOC("Preset_Detail_ModeSim", "Target Architecture: SimulatedNPC (Data-Driven Simulation)"));

	if (DetailContentBox.IsValid())
	{
		DetailContentBox->ClearChildren();

		auto AddFeatureBullet = [this](const FText& Label, const FText& Value)
		{
			DetailContentBox->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 2.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(STextBlock)
					.Text(Label)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor(0.7f, 0.85f, 1.0f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(STextBlock)
					.Text(Value)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					.ColorAndOpacity(FLinearColor::White)
					.AutoWrapText(true)
				]
			];
		};

		for (const FCGAS_PresetFeatureSummary& Feature : CurrentSelectedPreset->FeatureSummaries)
		{
			AddFeatureBullet(Feature.GetLocalizedLabel(), Feature.GetLocalizedValue());
		}
	}
}

FReply SCGAS_PresetPickerDlg::HandleApplyClicked()
{
	UCGAS_CharacterClassInfo* Info = TargetClassInfo.Get();
	if (!Info || !CurrentSelectedPreset.IsValid()) return FReply::Handled();

	const FText PresetDisplayName = CurrentSelectedPreset->GetLocalizedDisplayName();
	const EAppReturnType::Type ConfirmResult = FMessageDialog::Open(
		EAppMsgType::YesNo,
		FText::Format(
			CGAS_ED_LOC("Preset_Confirm_Apply", "Applying archetype template '{0}' will configure and overwrite existing profile settings. Do you want to proceed?"),
			PresetDisplayName));

	if (ConfirmResult != EAppReturnType::Yes) return FReply::Handled();

	const FScopedTransaction Transaction(FText::Format(
		CGAS_ED_LOC("Tx_ApplyPreset", "Apply Character Preset {0}"),
		PresetDisplayName));

	bPresetApplied = FCGAS_CharacterPresetRegistry::ApplyPreset(CurrentSelectedPreset->PresetId, Info);

	if (bPresetApplied && OnPresetApplied.IsBound())
	{
		OnPresetApplied.Execute();
	}

	if (FSlateApplication::IsInitialized())
	{
		TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(AsShared());
		if (Window.IsValid()) Window->RequestDestroyWindow();
	}

	return FReply::Handled();
}

FReply SCGAS_PresetPickerDlg::HandleCancelClicked()
{
	if (FSlateApplication::IsInitialized())
	{
		TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(AsShared());
		if (Window.IsValid()) Window->RequestDestroyWindow();
	}
	return FReply::Handled();
}

bool SCGAS_PresetPickerDlg::OpenModal(
	UCGAS_CharacterClassInfo* TargetInfo,
	TSharedPtr<SWidget> ParentWidget,
	FSimpleDelegate OnApplied)
{
	if (!TargetInfo || IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return false;

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(CGAS_ED_LOC("Preset_WinTitle", "Apply Character Preset Archetype"))
		.ClientSize(FVector2D(780.0f, 480.0f))
		.SupportsMaximize(false)
		.SupportsMinimize(false);

	TSharedRef<SCGAS_PresetPickerDlg> PickerDlg = SNew(SCGAS_PresetPickerDlg)
		.TargetClassInfo(TargetInfo)
		.OnPresetApplied(OnApplied);

	Window->SetContent(PickerDlg);

	TSharedPtr<const SWidget> ModalParent;
	if (ParentWidget.IsValid())
	{
		ModalParent = FSlateApplication::Get().FindWidgetWindow(ParentWidget.ToSharedRef());
	}
	if (!ModalParent.IsValid())
	{
		ModalParent = FSlateApplication::Get().GetActiveTopLevelWindow();
	}

	FSlateApplication::Get().AddModalWindow(Window, ModalParent);
	return PickerDlg->WasPresetApplied();
}
