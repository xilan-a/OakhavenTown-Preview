// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_LevelControlCenterWidget.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Framework/MNA_LevelPlayerController.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<SWidget> UMNA_LevelControlCenterWidget::MakeSettingRowFrame(
	const FString& Label,
	const FString& Description,
	TSharedRef<SWidget> RightControl)
{
	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.05f, 0.08f, 0.14f, 0.90f))
		.Padding(FMargin(14.0f, 10.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 3.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Label))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
					.ColorAndOpacity(FLinearColor(0.94f, 0.97f, 1.0f, 1.0f))
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock)
					.Text(FText::FromString(Description))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
					.ColorAndOpacity(FLinearColor(0.68f, 0.78f, 0.90f, 1.0f))
					.AutoWrapText(true)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(12.0f, 0.0f, 0.0f, 0.0f)
			[
				RightControl
			]
		];
}

void UMNA_LevelControlCenterWidget::InitDarkEditableTextBoxStyle()
{
	if (DarkEditableTextBoxStyle.IsValid()) return;

	DarkEditableTextBoxStyle = MakeShared<FEditableTextBoxStyle>(
		FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox"));

	const FSlateRoundedBoxBrush NormalBrush(
		FLinearColor(0.03f, 0.05f, 0.10f, 0.96f),
		4.0f,
		FLinearColor(0.25f, 0.62f, 0.98f, 0.95f),
		1.5f);
	const FSlateRoundedBoxBrush FocusedBrush(
		FLinearColor(0.04f, 0.07f, 0.14f, 0.98f),
		4.0f,
		FLinearColor(0.38f, 0.78f, 1.0f, 1.0f),
		1.8f);
	const FSlateRoundedBoxBrush ReadOnlyBrush(
		FLinearColor(0.025f, 0.035f, 0.065f, 0.92f),
		4.0f,
		FLinearColor(0.22f, 0.28f, 0.38f, 0.85f),
		1.2f);

	DarkEditableTextBoxStyle->SetBackgroundImageNormal(NormalBrush);
	DarkEditableTextBoxStyle->SetBackgroundImageHovered(FocusedBrush);
	DarkEditableTextBoxStyle->SetBackgroundImageFocused(FocusedBrush);
	DarkEditableTextBoxStyle->SetBackgroundImageReadOnly(ReadOnlyBrush);
	DarkEditableTextBoxStyle->SetPadding(FMargin(10.0f, 6.0f));

	FTextBlockStyle TextStyle = DarkEditableTextBoxStyle->TextStyle;
	TextStyle.SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 13));
	TextStyle.SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
	DarkEditableTextBoxStyle->SetTextStyle(TextStyle);
	DarkEditableTextBoxStyle->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 13));
	DarkEditableTextBoxStyle->SetForegroundColor(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
	DarkEditableTextBoxStyle->SetFocusedForegroundColor(FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f, 1.0f)));
	DarkEditableTextBoxStyle->SetReadOnlyForegroundColor(FSlateColor(FLinearColor(0.75f, 0.82f, 0.90f, 1.0f)));
}

bool UMNA_LevelControlCenterWidget::IsLocalViewerHost() const
{
	const AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(GetOwningPlayer());
	if (!PC) return true;
	if (PC->IsInDisconnectedStandaloneState()) return false;
	if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(PC))
	{
		return LobbyState->HasControllerManagePrivilege(PC, true);
	}
	return PC->HasAuthority();
}

bool UMNA_LevelControlCenterWidget::CanLocalViewerModifyGlobalSettings() const
{
	if (IsLocalViewerHost()) return true;
	return !UMNA_DeveloperSettings::GetActiveConfig().bRestrictSettingsChangesToHost;
}

FString UMNA_LevelControlCenterWidget::GetPrivilegeBannerText() const
{
	if (IsLocalViewerHost()) return TEXT("👑 房主（最高权限：可修改全部全局设置、房间规则与管控玩家权限）");
	if (!CanLocalViewerModifyGlobalSettings()) return TEXT("🔒 普通客户端玩家（只读模式：全局设置已受房主权限保护）");
	return TEXT("🔓 普通客户端玩家（当前房间允许客户端修改全局设置）");
}

void UMNA_LevelControlCenterWidget::SetStatusBannerMessage(const FString& InMessage)
{
	if (InMessage.IsEmpty()) return;
	StatusBannerMessage = InMessage;
	if (StatusBannerTextBlock.IsValid()) StatusBannerTextBlock->SetText(FText::FromString(StatusBannerMessage));
}

void UMNA_LevelControlCenterWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	DynamicTabContainer.Reset();
	StatusBannerTextBlock.Reset();
}

TSharedRef<SWidget> UMNA_LevelControlCenterWidget::RebuildWidget()
{
	InitDarkEditableTextBoxStyle();
	WorkingConfig = UMNA_DeveloperSettings::GetActiveConfig();
	bWorkingConfigDirty = false;
	SAssignNew(DynamicTabContainer, SVerticalBox);

	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);

	const FString TabTitles[8] = {
		TEXT("1. 身份与防伪令牌"),
		TEXT("2. 会话与准备大厅"),
		TEXT("3. 断线宽限保留"),
		TEXT("4. 3D 标点与投票"),
		TEXT("5. 聊天与商业审查"),
		TEXT("6. 存档与界面配置"),
		TEXT("7. 房主最高权限"),
		TEXT("8. 跳站传送与实测清单")
	};

	TSharedRef<SWrapBox> TabBar = SNew(SWrapBox)
		.UseAllottedSize(true)
		.InnerSlotPadding(FVector2D(6.0f, 6.0f));
	for (int32 TabIdx = 0; TabIdx < 8; ++TabIdx)
	{
		TabBar->AddSlot()
		[
			SNew(SButton)
			.ButtonColorAndOpacity_Lambda([WeakThis, TabIdx]()
			{
				if (!WeakThis.IsValid()) return FLinearColor(0.08f, 0.12f, 0.20f, 0.95f);
				return WeakThis->ActiveTabIndex == TabIdx
					? FLinearColor(0.14f, 0.58f, 0.95f, 1.0f)
					: FLinearColor(0.08f, 0.12f, 0.20f, 0.95f);
			})
			.OnClicked_Lambda([WeakThis, TabIdx]()
			{
				if (!WeakThis.IsValid()) return FReply::Handled();
				WeakThis->SetActiveTabIndex(TabIdx);
				return FReply::Handled();
			})
			.ContentPadding(FMargin(11.0f, 8.0f))
			[
				SNew(STextBlock)
				.Text(FText::FromString(TabTitles[TabIdx]))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
				.ColorAndOpacity(FLinearColor::White)
				.Justification(ETextJustify::Center)
			]
		];
	}

	auto MakePresetBtn = [WeakThis](const FString& Label, const FLinearColor& BtnColor, TFunction<FMNA_FeatureConfig()> Factory) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ButtonColorAndOpacity(BtnColor)
			.ContentPadding(FMargin(12.0f, 7.0f))
			.IsEnabled_Lambda([WeakThis]() { return WeakThis.IsValid() && WeakThis->CanLocalViewerModifyGlobalSettings(); })
			.OnClicked_Lambda([WeakThis, Label, Factory]()
			{
				if (!WeakThis.IsValid()) return FReply::Handled();
				WeakThis->ApplyPresetConfig(Factory(), Label);
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Text(FText::FromString(Label))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
				.ColorAndOpacity(FLinearColor::White)
			];
	};

	TSharedRef<SWidget> RootSlate =
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.015f, 0.025f, 0.045f, 0.96f))
		.Padding(FMargin(20.0f, 14.0f))
		.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&)
		{
			return FReply::Handled();
		})
		[
			SNew(SVerticalBox)

			// Top Header Bar (Title + Status + Responsive Action WrapBar)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("MULTINETARCH (MNA) — 全屏参数配置与多窗口实测导览中心")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
					.ColorAndOpacity(FLinearColor(0.30f, 0.86f, 1.0f, 1.0f))
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 3.0f, 0.0f, 8.0f)
				[
					SAssignNew(StatusBannerTextBlock, STextBlock)
					.Text(FText::FromString(StatusBannerMessage))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
					.ColorAndOpacity(FLinearColor(0.55f, 0.95f, 0.70f, 1.0f))
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SWrapBox)
					.UseAllottedSize(true)
					.InnerSlotPadding(FVector2D(6.0f, 6.0f))

					+ SWrapBox::Slot()
					[
						SNew(SButton)
						.ButtonColorAndOpacity(FLinearColor(0.72f, 0.50f, 0.08f, 1.0f))
						.ContentPadding(FMargin(12.0f, 8.0f))
						.OnClicked_Lambda([WeakThis]()
						{
							if (!WeakThis.IsValid()) return FReply::Handled();
							WeakThis->CommitWorkingConfigIfDirty();
							if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(WeakThis->GetOwningPlayer()))
							{
								PC->OpenHostAdminFromControlCenter();
							}
							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("[ 👑 房主最高权限管控面板 (H) ]")))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
							.ColorAndOpacity(FLinearColor::White)
						]
					]

					+ SWrapBox::Slot()
					[
						SNew(SButton)
						.ButtonColorAndOpacity(FLinearColor(0.14f, 0.62f, 0.42f, 1.0f))
						.ContentPadding(FMargin(12.0f, 8.0f))
						.OnClicked_Lambda([WeakThis]()
						{
							if (!WeakThis.IsValid()) return FReply::Handled();
							WeakThis->SetActiveTabIndex(7);
							WeakThis->SetStatusBannerMessage(TEXT("已切换至【第 8 页：跳站传送与多窗口真实联机完整测试清单】。"));
							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("跳站传送与实测清单")))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
							.ColorAndOpacity(FLinearColor::White)
						]
					]

					+ SWrapBox::Slot()
					[
						SNew(SButton)
						.ButtonColorAndOpacity(FLinearColor(0.75f, 0.45f, 0.12f, 1.0f))
						.ContentPadding(FMargin(12.0f, 8.0f))
						.IsEnabled_Lambda([WeakThis]() { return WeakThis.IsValid() && WeakThis->CanLocalViewerModifyGlobalSettings(); })
						.OnClicked_Lambda([WeakThis]()
						{
							if (!WeakThis.IsValid()) return FReply::Handled();
							WeakThis->ResetToDefaultConfig();
							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("全部恢复默认设置")))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
							.ColorAndOpacity(FLinearColor::White)
						]
					]

					+ SWrapBox::Slot()
					[
						SNew(SButton)
						.ButtonColorAndOpacity(FLinearColor(0.72f, 0.18f, 0.18f, 1.0f))
						.ContentPadding(FMargin(12.0f, 8.0f))
						.OnClicked_Lambda([WeakThis]()
						{
							if (!WeakThis.IsValid()) return FReply::Handled();
							WeakThis->CommitWorkingConfigIfDirty();
							if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(WeakThis->GetOwningPlayer()))
							{
								PC->SetControlCenterUIOpen(false);
							}
							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("关闭控制中心 [C / F1 / Esc]")))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
							.ColorAndOpacity(FLinearColor::White)
						]
					]
				]
			]

			// Prominent Privilege Role Banner (Host vs Read-Only Client)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor_Lambda([WeakThis]()
				{
					if (!WeakThis.IsValid()) return FLinearColor(0.08f, 0.10f, 0.15f, 0.95f);
					if (WeakThis->IsLocalViewerHost()) return FLinearColor(0.18f, 0.13f, 0.03f, 0.95f);
					return WeakThis->CanLocalViewerModifyGlobalSettings()
						? FLinearColor(0.06f, 0.18f, 0.12f, 0.95f)
						: FLinearColor(0.28f, 0.08f, 0.08f, 0.95f);
				})
				.Padding(FMargin(14.0f, 8.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text_Lambda([WeakThis]()
						{
							if (!WeakThis.IsValid()) return FText::GetEmpty();
							return FText::FromString(WeakThis->GetPrivilegeBannerText());
						})
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
						.AutoWrapText(true)
						.ColorAndOpacity_Lambda([WeakThis]()
						{
							if (!WeakThis.IsValid()) return FSlateColor(FLinearColor::White);
							if (WeakThis->IsLocalViewerHost()) return FSlateColor(FLinearColor(1.0f, 0.88f, 0.35f, 1.0f));
							return WeakThis->CanLocalViewerModifyGlobalSettings()
								? FSlateColor(FLinearColor(0.55f, 0.98f, 0.72f, 1.0f))
								: FSlateColor(FLinearColor(1.0f, 0.65f, 0.55f, 1.0f));
						})
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 3.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("提示：按 [H] 可随时调出【房主最高权限管控面板】（踢出 / 拉黑 / 禁言禁标点 / 房间规则）。")))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
						.ColorAndOpacity(FLinearColor(0.86f, 0.92f, 0.98f, 1.0f))
						.AutoWrapText(true)
					]
				]
			]

			// Built-in Preset Selector Bar (Responsive WrapBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SWrapBox)
				.UseAllottedSize(true)
				.InnerSlotPadding(FVector2D(6.0f, 6.0f))
				+ SWrapBox::Slot().VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("一键预设配置：")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(FLinearColor(0.75f, 0.85f, 0.98f, 1.0f))
				]
				+ SWrapBox::Slot()
				[
					MakePresetBtn(TEXT("1. 标准合作预设"), FLinearColor(0.12f, 0.42f, 0.72f, 1.0f), &FMNA_FeatureConfig::MakeDefaultPreset)
				]
				+ SWrapBox::Slot()
				[
					MakePresetBtn(TEXT("2. 大型派对房间预设"), FLinearColor(0.16f, 0.56f, 0.38f, 1.0f), &FMNA_FeatureConfig::MakeCoopCasualPreset)
				]
				+ SWrapBox::Slot()
				[
					MakePresetBtn(TEXT("3. 严格竞技预设"), FLinearColor(0.68f, 0.24f, 0.16f, 1.0f), &FMNA_FeatureConfig::MakeCompetitivePreset)
				]
				+ SWrapBox::Slot()
				[
					MakePresetBtn(TEXT("4. 极简局域网预设"), FLinearColor(0.32f, 0.36f, 0.44f, 1.0f), &FMNA_FeatureConfig::MakeMinimalPreset)
				]
			]

			// Tab Selector Bar (Responsive WrapBox for 720p / multi-PIE)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				TabBar
			]

			// Main Scrollable Content Area
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.03f, 0.05f, 0.09f, 0.95f))
				.Padding(FMargin(16.0f, 12.0f))
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()
					[
						DynamicTabContainer.ToSharedRef()
					]
				]
			]
		];

	RebuildTabContent();
	return RootSlate;
}

void UMNA_LevelControlCenterWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);
	RefreshFromActiveSettings();
}

FReply UMNA_LevelControlCenterWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::F1)
	{
		CommitWorkingConfigIfDirty();
		if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(GetOwningPlayer()))
		{
			PC->SetControlCenterUIOpen(false);
			return FReply::Handled();
		}
	}

	bool bEditingText = false;
	if (FSlateApplication::IsInitialized())
	{
		if (const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetKeyboardFocusedWidget())
		{
			bEditingText = Focused->GetTypeAsString().Contains(TEXT("EditableText"));
		}
	}

	if (!bEditingText && Key == EKeys::C)
	{
		CommitWorkingConfigIfDirty();
		if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(GetOwningPlayer()))
		{
			PC->SetControlCenterUIOpen(false);
			return FReply::Handled();
		}
	}
	if (!bEditingText && Key == EKeys::H)
	{
		CommitWorkingConfigIfDirty();
		if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(GetOwningPlayer()))
		{
			PC->OpenHostAdminFromControlCenter();
			return FReply::Handled();
		}
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UMNA_LevelControlCenterWidget::RefreshFromActiveSettings()
{
	// Only update WorkingConfig — live Slate attribute lambdas read it automatically without destroying active sliders
	WorkingConfig = UMNA_DeveloperSettings::GetActiveConfig();
	bWorkingConfigDirty = false;
}

void UMNA_LevelControlCenterWidget::SetActiveTabIndex(int32 NewTabIndex)
{
	CommitWorkingConfigIfDirty();
	ActiveTabIndex = FMath::Clamp(NewTabIndex, 0, 7);
	RebuildTabContent();
}

void UMNA_LevelControlCenterWidget::CommitWorkingConfigIfDirty()
{
	if (!bWorkingConfigDirty) return;
	bWorkingConfigDirty = false;
	ApplyWorkingConfigLive();
}

void UMNA_LevelControlCenterWidget::ApplyWorkingConfigLive()
{
	bWorkingConfigDirty = false;
	if (!CanLocalViewerModifyGlobalSettings())
	{
		WorkingConfig = UMNA_DeveloperSettings::GetActiveConfig();
		SetStatusBannerMessage(TEXT("🔒 权限不足：当前房间已开启房主权限保护，仅房主可修改全局设置！"));
		return;
	}

	AMNA_LevelPlayerController::SanitizeFeatureConfig(WorkingConfig);

	if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->ApplyLiveFeatureConfigOverride(WorkingConfig);
		SetStatusBannerMessage(PC->HasAuthority()
			? TEXT("实时已生效 — 已同步更新所有客户端与服务端窗口的 FMNA_FeatureConfig 配置。")
			: TEXT("已提交配置修改请求至服务器权威端，等待同步生效..."));
		return;
	}

	// Headless / automation test path without owning PlayerController
	UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(WorkingConfig);
	SetStatusBannerMessage(TEXT("实时已生效 — 已更新本地运行态 FMNA_FeatureConfig 配置。"));
}

void UMNA_LevelControlCenterWidget::ApplyPresetConfig(const FMNA_FeatureConfig& PresetConfig, const FString& PresetLabel)
{
	if (!CanLocalViewerModifyGlobalSettings())
	{
		SetStatusBannerMessage(TEXT("🔒 权限不足：仅房主可切换全局预设配置！"));
		return;
	}

	FMNA_FeatureConfig Merged = PresetConfig;
	if (const UMNA_DeveloperSettings* DevSettings = UMNA_DeveloperSettings::Get())
	{
		if (Merged.DefaultLobbyMapPath.IsEmpty()) Merged.DefaultLobbyMapPath = DevSettings->DefaultConfig.DefaultLobbyMapPath;
		if (Merged.DefaultGameMapPath.IsEmpty()) Merged.DefaultGameMapPath = DevSettings->DefaultConfig.DefaultGameMapPath;
		if (Merged.PlayGameModeClassPath.IsEmpty()) Merged.PlayGameModeClassPath = DevSettings->DefaultConfig.PlayGameModeClassPath;
	}
	WorkingConfig = Merged;
	bWorkingConfigDirty = false;
	ApplyWorkingConfigLive();
	SetStatusBannerMessage(FString::Printf(TEXT("已应用预设 [%s] — 配置已提交至服务端与全部联机客户端实时同步。"), *PresetLabel));
}

void UMNA_LevelControlCenterWidget::ResetToDefaultConfig()
{
	bWorkingConfigDirty = false;
	if (!CanLocalViewerModifyGlobalSettings())
	{
		SetStatusBannerMessage(TEXT("🔒 权限不足：仅房主可重置全局默认设置！"));
		return;
	}

	if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->ResetLiveFeatureConfigToDefault();
		if (PC->HasAuthority())
		{
			WorkingConfig = UMNA_DeveloperSettings::GetActiveConfig();
			SetStatusBannerMessage(TEXT("重置完成 — 已将全部配置恢复为 UMNA_DeveloperSettings 默认值。"));
		}
		else
		{
			SetStatusBannerMessage(TEXT("已提交恢复默认配置请求至服务器权威端，等待同步生效..."));
		}
		return;
	}

	// Headless / automation test path without owning PlayerController
	UMNA_DeveloperSettings::ClearRuntimeConfigOverride();
	WorkingConfig = UMNA_DeveloperSettings::GetActiveConfig();
	SetStatusBannerMessage(TEXT("重置完成 — 已将全部配置恢复为 UMNA_DeveloperSettings 默认值。"));
}

void UMNA_LevelControlCenterWidget::RebuildTabContent()
{
	if (!DynamicTabContainer.IsValid()) return;
	DynamicTabContainer->ClearChildren();

	TSharedRef<SVerticalBox> Box = DynamicTabContainer.ToSharedRef();
	switch (ActiveTabIndex)
	{
	case 0: BuildTab0_Identity(Box); break;
	case 1: BuildTab1_SessionAndLobby(Box); break;
	case 2: BuildTab2_ReconnectGrace(Box); break;
	case 3: BuildTab3_WorldPingAndVote(Box); break;
	case 4: BuildTab4_ChatAndModeration(Box); break;
	case 5: BuildTab5_PersistenceAndUI(Box); break;
	case 6: BuildTab6_HostAuthority(Box); break;
	case 7:
	default: BuildTab7_PlaytestGuideAndTeleport(Box); break;
	}
}

TSharedRef<SWidget> UMNA_LevelControlCenterWidget::MakeBooleanToggleRow(
	const FString& Label,
	const FString& Description,
	TFunction<bool()> Getter,
	TFunction<void(bool)> Setter)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);

	TSharedRef<SWidget> ToggleButton = SNew(SBox)
		.WidthOverride(116.0f)
		.HeightOverride(34.0f)
		[
			SNew(SButton)
			.IsEnabled_Lambda([WeakThis]() { return WeakThis.IsValid() && WeakThis->CanLocalViewerModifyGlobalSettings(); })
			.ButtonColorAndOpacity_Lambda([WeakThis, Getter]()
			{
				if (!WeakThis.IsValid()) return FLinearColor(0.24f, 0.28f, 0.34f, 1.0f);
				return Getter()
					? FLinearColor(0.12f, 0.58f, 0.30f, 1.0f)
					: FLinearColor(0.24f, 0.28f, 0.34f, 1.0f);
			})
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.OnClicked_Lambda([WeakThis, Getter, Setter]()
			{
				if (!WeakThis.IsValid()) return FReply::Handled();
				Setter(!Getter());
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Text_Lambda([WeakThis, Getter]()
				{
					if (!WeakThis.IsValid()) return FText::GetEmpty();
					return FText::FromString(Getter() ? TEXT("已开启") : TEXT("已关闭"));
				})
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
				.ColorAndOpacity(FLinearColor::White)
			]
		];

	return MakeSettingRowFrame(Label, Description, ToggleButton);
}

TSharedRef<SWidget> UMNA_LevelControlCenterWidget::MakeIntSliderRow(
	const FString& Label,
	const FString& Description,
	int32 MinVal,
	int32 MaxVal,
	TFunction<int32()> Getter,
	TFunction<void(int32)> Setter)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);
	TSharedRef<bool> bIsCapturing = MakeShared<bool>(false);

	TSharedRef<SWidget> SliderControl = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 10.0f, 0.0f)
		[
			SNew(SBox)
			.WidthOverride(220.0f)
			[
				SNew(SSlider)
				.IsEnabled_Lambda([WeakThis]() { return WeakThis.IsValid() && WeakThis->CanLocalViewerModifyGlobalSettings(); })
				.MinValue(static_cast<float>(MinVal))
				.MaxValue(static_cast<float>(MaxVal))
				.Value_Lambda([WeakThis, Getter]() { return WeakThis.IsValid() ? static_cast<float>(Getter()) : 0.0f; })
				.OnMouseCaptureBegin_Lambda([bIsCapturing]() { *bIsCapturing = true; })
				.OnControllerCaptureBegin_Lambda([bIsCapturing]() { *bIsCapturing = true; })
				.OnMouseCaptureEnd_Lambda([WeakThis, bIsCapturing]()
				{
					*bIsCapturing = false;
					if (!WeakThis.IsValid()) return;
					WeakThis->CommitWorkingConfigIfDirty();
				})
				.OnControllerCaptureEnd_Lambda([WeakThis, bIsCapturing]()
				{
					*bIsCapturing = false;
					if (!WeakThis.IsValid()) return;
					WeakThis->CommitWorkingConfigIfDirty();
				})
				.OnValueChanged_Lambda([WeakThis, Getter, Setter, bIsCapturing, MinVal, MaxVal](float NewVal)
				{
					if (!WeakThis.IsValid() || !WeakThis->CanLocalViewerModifyGlobalSettings()) return;
					const int32 RoundedVal = FMath::Clamp(FMath::RoundToInt(NewVal), MinVal, MaxVal);
					if (RoundedVal == Getter()) return;
					Setter(RoundedVal);
					WeakThis->bWorkingConfigDirty = true;
					if (!(*bIsCapturing)) WeakThis->CommitWorkingConfigIfDirty();
				})
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(76.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([WeakThis, Getter]()
				{
					if (!WeakThis.IsValid()) return FText::GetEmpty();
					return FText::FromString(FString::Printf(TEXT("%d"), Getter()));
				})
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
				.ColorAndOpacity(FLinearColor(0.40f, 0.95f, 1.0f, 1.0f))
				.Justification(ETextJustify::Right)
			]
		];

	return MakeSettingRowFrame(Label, Description, SliderControl);
}

TSharedRef<SWidget> UMNA_LevelControlCenterWidget::MakeFloatSliderRow(
	const FString& Label,
	const FString& Description,
	float MinVal,
	float MaxVal,
	TFunction<float()> Getter,
	TFunction<void(float)> Setter)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);
	TSharedRef<bool> bIsCapturing = MakeShared<bool>(false);

	TSharedRef<SWidget> SliderControl = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 10.0f, 0.0f)
		[
			SNew(SBox)
			.WidthOverride(220.0f)
			[
				SNew(SSlider)
				.IsEnabled_Lambda([WeakThis]() { return WeakThis.IsValid() && WeakThis->CanLocalViewerModifyGlobalSettings(); })
				.MinValue(MinVal)
				.MaxValue(MaxVal)
				.Value_Lambda([WeakThis, Getter]() { return WeakThis.IsValid() ? Getter() : 0.0f; })
				.OnMouseCaptureBegin_Lambda([bIsCapturing]() { *bIsCapturing = true; })
				.OnControllerCaptureBegin_Lambda([bIsCapturing]() { *bIsCapturing = true; })
				.OnMouseCaptureEnd_Lambda([WeakThis, bIsCapturing]()
				{
					*bIsCapturing = false;
					if (!WeakThis.IsValid()) return;
					WeakThis->CommitWorkingConfigIfDirty();
				})
				.OnControllerCaptureEnd_Lambda([WeakThis, bIsCapturing]()
				{
					*bIsCapturing = false;
					if (!WeakThis.IsValid()) return;
					WeakThis->CommitWorkingConfigIfDirty();
				})
				.OnValueChanged_Lambda([WeakThis, Getter, Setter, bIsCapturing, MinVal, MaxVal](float NewVal)
				{
					if (!WeakThis.IsValid() || !WeakThis->CanLocalViewerModifyGlobalSettings()) return;
					const float ClampedVal = FMath::Clamp(NewVal, MinVal, MaxVal);
					if (FMath::IsNearlyEqual(ClampedVal, Getter(), KINDA_SMALL_NUMBER)) return;
					Setter(ClampedVal);
					WeakThis->bWorkingConfigDirty = true;
					if (!(*bIsCapturing)) WeakThis->CommitWorkingConfigIfDirty();
				})
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(76.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([WeakThis, Getter]()
				{
					if (!WeakThis.IsValid()) return FText::GetEmpty();
					return FText::FromString(FString::Printf(TEXT("%.1f"), Getter()));
				})
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
				.ColorAndOpacity(FLinearColor(0.40f, 0.95f, 1.0f, 1.0f))
				.Justification(ETextJustify::Right)
			]
		];

	return MakeSettingRowFrame(Label, Description, SliderControl);
}

TSharedRef<SWidget> UMNA_LevelControlCenterWidget::MakeTextEditRow(
	const FString& Label,
	const FString& Description,
	TFunction<FString()> Getter,
	TFunction<void(const FString&)> Setter)
{
	InitDarkEditableTextBoxStyle();
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);
	// Retain the shared FEditableTextBoxStyle inside Slate delegates so SEditableTextBox never holds a dangling style pointer
	const TSharedPtr<FEditableTextBoxStyle> RetainedStyle = DarkEditableTextBoxStyle;

	TSharedRef<SWidget> EditControl = SNew(SBox)
		.WidthOverride(280.0f)
		[
			SNew(SEditableTextBox)
			.Style(RetainedStyle.Get())
			.IsEnabled_Lambda([WeakThis, RetainedStyle]() { return WeakThis.IsValid() && WeakThis->CanLocalViewerModifyGlobalSettings(); })
			.IsReadOnly_Lambda([WeakThis]() { return !WeakThis.IsValid() || !WeakThis->CanLocalViewerModifyGlobalSettings(); })
			.Text_Lambda([WeakThis, Getter]()
			{
				if (!WeakThis.IsValid()) return FText::GetEmpty();
				return FText::FromString(Getter());
			})
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
			.ForegroundColor(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)))
			.OnTextCommitted_Lambda([WeakThis, Setter](const FText& NewText, ETextCommit::Type)
			{
				if (!WeakThis.IsValid()) return;
				Setter(NewText.ToString());
			})
		];

	return MakeSettingRowFrame(Label, Description, EditControl);
}
