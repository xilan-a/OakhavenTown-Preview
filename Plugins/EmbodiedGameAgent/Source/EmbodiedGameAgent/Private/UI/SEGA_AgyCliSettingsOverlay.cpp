// Copyright Cooker Project. All Rights Reserved.

#include "UI/SEGA_AgyCliSettingsOverlay.h"

#include "HAL/PlatformMisc.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Styling/CoreStyle.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_PromptInspectorRecorder.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace EGA_LaunchSettingsUIInternal
{
	static FLinearColor ColorBackdrop() { return FLinearColor(0.02f, 0.03f, 0.05f, 0.78f); }
	static FLinearColor ColorCardBg() { return FLinearColor(0.07f, 0.09f, 0.13f, 0.97f); }
	static FLinearColor ColorSectionBg() { return FLinearColor(0.11f, 0.14f, 0.20f, 0.92f); }
	static FLinearColor ColorPingBg() { return FLinearColor(0.09f, 0.12f, 0.18f, 0.95f); }
	static FLinearColor ColorTabIdle() { return FLinearColor(0.15f, 0.19f, 0.27f, 1.0f); }
	static FLinearColor ColorTabSelected() { return FLinearColor(0.12f, 0.54f, 0.43f, 1.0f); }
	static FLinearColor ColorChipIdle() { return FLinearColor(0.16f, 0.20f, 0.29f, 1.0f); }
	static FLinearColor ColorChipSelected() { return FLinearColor(0.14f, 0.52f, 0.42f, 1.0f); }
	static FLinearColor ColorPrimaryBtn() { return FLinearColor(0.11f, 0.58f, 0.45f, 1.0f); }
	static FLinearColor ColorPingBtn() { return FLinearColor(0.16f, 0.42f, 0.72f, 1.0f); }
	static FLinearColor ColorSecondaryBtn() { return FLinearColor(0.20f, 0.25f, 0.35f, 1.0f); }
	static FLinearColor ColorTextPrimary() { return FLinearColor(0.95f, 0.97f, 1.0f, 1.0f); }
	static FLinearColor ColorTextMuted() { return FLinearColor(0.67f, 0.74f, 0.85f, 1.0f); }
	static FLinearColor ColorAccentOk() { return FLinearColor(0.32f, 0.92f, 0.65f, 1.0f); }
	static FLinearColor ColorAccentInfo() { return FLinearColor(0.45f, 0.86f, 1.0f, 1.0f); }
	static FLinearColor ColorAccentWarn() { return FLinearColor(0.98f, 0.76f, 0.28f, 1.0f); }
	static FLinearColor ColorAccentErr() { return FLinearColor(0.96f, 0.40f, 0.42f, 1.0f); }

	static FString FormatAgyAccountSummary(const FString& Email, const FString& TierName)
	{
		if (!Email.IsEmpty() && !TierName.IsEmpty()) return FString::Printf(TEXT("%s  [%s]"), *Email, *TierName);
		if (!Email.IsEmpty()) return Email;
		if (!TierName.IsEmpty()) return FString::Printf(TEXT("已认证 [%s]（邮箱识别中...）"), *TierName);
		return FString();
	}

	static FText FormatEffortLabel(const FString& EffortId)
	{
		if (EffortId.Equals(TEXT("low"), ESearchCase::IgnoreCase)) return FText::FromString(TEXT("Low · 极速推荐"));
		if (EffortId.Equals(TEXT("medium"), ESearchCase::IgnoreCase)) return FText::FromString(TEXT("Medium · 均衡"));
		if (EffortId.Equals(TEXT("high"), ESearchCase::IgnoreCase)) return FText::FromString(TEXT("High · 深度思考"));
		if (EffortId.Equals(TEXT("xhigh"), ESearchCase::IgnoreCase)) return FText::FromString(TEXT("XHigh · 极限思考"));
		return FText::FromString(EffortId);
	}

	static FText FormatSystem1ModeLabel(EEGA_System1BackendMode Mode)
	{
		switch (Mode)
		{
		case EEGA_System1BackendMode::AutoColabOrLocalRule:	return FText::FromString(TEXT("AutoColabOrLocalRule · 自动优先 Colab"));
		case EEGA_System1BackendMode::LocalHeuristicRule:	return FText::FromString(TEXT("LocalRuleOnly · 仅本地规则 (<1ms)"));
		case EEGA_System1BackendMode::ColabRemoteHttp:		return FText::FromString(TEXT("RemoteColabOnly · 仅远端 Colab HTTP"));
		default:											return FText::FromString(TEXT("AutoColabOrLocalRule"));
		}
	}

	static FString FormatModeShortName(EEGA_LLMBackendLaunchMode Mode)
	{
		switch (Mode)
		{
		case EEGA_LLMBackendLaunchMode::OfflineNoLLM:	return TEXT("无 LLM (离线仿真)");
		case EEGA_LLMBackendLaunchMode::LocalAgyCli:	return TEXT("本地 agy cli");
		case EEGA_LLMBackendLaunchMode::RemoteColab:	return TEXT("远端 Colab");
		case EEGA_LLMBackendLaunchMode::ApiKeyOpenAI:	return TEXT("APIKey (OpenAI 兼容)");
		default:										return TEXT("无 LLM");
		}
	}

	static int32 ModeToTabIndex(EEGA_LLMBackendLaunchMode Mode)
	{
		switch (Mode)
		{
		case EEGA_LLMBackendLaunchMode::OfflineNoLLM:	return 0;
		case EEGA_LLMBackendLaunchMode::LocalAgyCli:	return 1;
		case EEGA_LLMBackendLaunchMode::RemoteColab:	return 2;
		case EEGA_LLMBackendLaunchMode::ApiKeyOpenAI:	return 3;
		default:										return 0;
		}
	}
}

void SEGA_AgyCliSettingsOverlay::Construct(const FArguments& InArgs)
{
	BackendWeak = InArgs._BackendModule;
	InferencePoolWeak = InArgs._InferencePool;
	OnApplyConfiguration = InArgs._OnApplyConfiguration;
	OnEnsureAgyBackend = InArgs._OnEnsureAgyBackend;
	OnRequestClose = InArgs._OnRequestClose;
	bIsStartupLaunchMode = InArgs._IsStartupLaunchMode;
	bCanModifyServerBackend = InArgs._CanModifyServerBackend;
	ActiveBackendSummary = InArgs._ActiveBackendSummary;

	if (InArgs._InitialPreferences.IsSet())
	{
		Prefs = InArgs._InitialPreferences.GetValue();
	}
	else
	{
		Prefs = UEGA_AgyCliBackendModule::BuildDefaultLaunchPreferencesFromConfig(UEGA_DeveloperSettings::GetActiveConfig());
		UEGA_AgyCliBackendModule::LoadPlayerLLMLaunchPreferences(Prefs);
	}

	if (const UEGA_AgyCliBackendModule* Backend = BackendWeak.Get())
	{
		const FEGA_AgyCliConfigSnapshot Snap = Backend->GetLiveConfigSnapshot();
		if (Prefs.AgyModelId.IsEmpty() && !Snap.ActiveModelId.IsEmpty()) Prefs.AgyModelId = Snap.ActiveModelId;
		if (Prefs.AgyEffortLevel.IsEmpty() && !Snap.ActiveEffortLevel.IsEmpty()) Prefs.AgyEffortLevel = Snap.ActiveEffortLevel;
	}
	if (Prefs.AgyEffortLevel.IsEmpty()) Prefs.AgyEffortLevel = TEXT("low");

	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));
	const FString HeaderTitle = bIsStartupLaunchMode
		? TEXT("PIE 启动配置 — EGA 具身 NPC LLM 后端选择、参数与 Ping 测试")
		: TEXT("EGA 具身 NPC LLM 后端实时配置、参数调节与 Ping 测试");
	const FString CloseBtnLabel = bIsStartupLaunchMode ? TEXT("离线跳过 (Esc)") : TEXT("关闭 (F9 / Esc)");
	const FString PrimaryBtnLabel = bIsStartupLaunchMode ? TEXT("确认并进入体验 (Start / Apply)") : TEXT("应用并保存");

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(WhiteBrush)
		.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorBackdrop())
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(900.0f)
			.MaxDesiredHeight(740.0f)
			[
				SNew(SBorder)
				.BorderImage(WhiteBrush)
				.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorCardBg())
				.Padding(FMargin(22.0f, 18.0f))
				[
					SNew(SVerticalBox)

					// 1. Header Row
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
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
								.Text(FText::FromString(HeaderTitle))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
								.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(0.0f, 2.0f, 0.0f, 0.0f)
							[
								SAssignNew(ActiveBackendBadgeText, STextBlock)
								.Text(FText::FromString(ActiveBackendSummary.IsEmpty()
									? (bIsStartupLaunchMode
										? TEXT("小镇 NPC 自动推理已暂挂，请先选择后端或执行 Ping 测试，确认后再启动体验（随时按 F9 可再次调整）。")
										: TEXT("修改并应用后将实时切换后续 NPC 推理后端，非敏感偏好自动记住至 GameUserSettings.ini。"))
									: ActiveBackendSummary))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
								.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextMuted())
								.AutoWrapText(true)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(12.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(SButton)
							.ButtonColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorSecondaryBtn())
							.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleCloseClicked)
							.ContentPadding(FMargin(12.0f, 6.0f))
							[
								SNew(STextBlock)
								.Text(FText::FromString(CloseBtnLabel))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
								.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
							]
						]
					]

					// 2. 4-Mode Selector Tab Bar
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						BuildModeTabBar()
					]

					// 3. Live Ping Status Banner (always visible across all 4 modes)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						SNew(SBorder)
						.BorderImage(WhiteBrush)
						.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorPingBg())
						.Padding(FMargin(12.0f, 8.0f))
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							[
								SAssignNew(PingStatusText, STextBlock)
								.Text(FText::FromString(TEXT("Ping 状态：尚未测试 — 点击右侧「Ping 测试」可检测当前模式连通性、往返延迟 (ms) 与可用模型。")))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
								.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextMuted())
								.AutoWrapText(true)
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(12.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(SButton)
								.ButtonColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorPingBtn())
								.IsEnabled_Lambda([this]() { return !bPingInFlight; })
								.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandlePingClicked)
								.ContentPadding(FMargin(14.0f, 6.0f))
								[
									SAssignNew(PingButtonText, STextBlock)
									.Text(FText::FromString(TEXT("Ping 测试")))
									.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
									.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
								]
							]
						]
					]

					// 4. Scrollable Mode Content Switcher
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					.Padding(0.0f, 0.0f, 0.0f, 12.0f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SAssignNew(ModeWidgetSwitcher, SWidgetSwitcher)
							.WidgetIndex(EGA_LaunchSettingsUIInternal::ModeToTabIndex(Prefs.SelectedMode))
							+ SWidgetSwitcher::Slot()
							[
								BuildMode0OfflinePanel()
							]
							+ SWidgetSwitcher::Slot()
							[
								BuildMode1AgyCliPanel()
							]
							+ SWidgetSwitcher::Slot()
							[
								BuildMode2ColabPanel()
							]
							+ SWidgetSwitcher::Slot()
							[
								BuildMode3ApiKeyPanel()
							]
						]
					]

					// 5. Footer Feedback, Session Isolation Note & Action Row
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(0.0f, 0.0f, 0.0f, 3.0f)
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("会话已隔离 (antigravity-ega-ephemeral)，完整 Prompt 实时镜像至 Saved/EGA/PromptInspector/latest_session.md")))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
								.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorAccentOk())
								.AutoWrapText(true)
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SAssignNew(FeedbackText, STextBlock)
								.Text(FText::FromString(bCanModifyServerBackend
									? TEXT("非敏感配置（模式/URL/模型/思考强度/温度/Token/超时）自动保存至 GameUserSettings.ini，API Key 仅驻留内存绝不落盘。")
									: TEXT("联机客户端提示：LLM 推理后端由服务端/房主权威控制，本面板仅作查看。")))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
								.ColorAndOpacity(bCanModifyServerBackend
									? EGA_LaunchSettingsUIInternal::ColorTextMuted()
									: EGA_LaunchSettingsUIInternal::ColorAccentWarn())
								.AutoWrapText(true)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(10.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(SButton)
							.ButtonColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorSecondaryBtn())
							.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleOpenPromptLogsClicked)
							.ContentPadding(FMargin(12.0f, 8.0f))
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("查看 Prompt 日志目录")))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
								.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(8.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(SButton)
							.ButtonColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorPrimaryBtn())
							.IsEnabled_Lambda([this]() { return bCanModifyServerBackend; })
							.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleApplyAndSaveClicked)
							.ContentPadding(FMargin(18.0f, 8.0f))
							[
								SNew(STextBlock)
								.Text(FText::FromString(PrimaryBtnLabel))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
								.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
							]
						]
					]
				]
			]
		]
	];

	RefreshModeTabVisuals();
	RebuildColabSystem1Chips();
	RefreshEnvVarIndicator();
	RefreshFromBackend(/*bForceRebuildCatalog=*/true);
}

TSharedRef<SWidget> SEGA_AgyCliSettingsOverlay::BuildModeTabBar()
{
	struct FTabDef
	{
		EEGA_LLMBackendLaunchMode Mode;
		const TCHAR* Title;
		const TCHAR* SubTitle;
	};
	static const FTabDef Tabs[4] = {
		{ EEGA_LLMBackendLaunchMode::OfflineNoLLM,	TEXT("1. 无 LLM"),		TEXT("离线 ScenarioSim") },
		{ EEGA_LLMBackendLaunchMode::LocalAgyCli,	TEXT("2. 本地 agy cli"),	TEXT("常驻 ACP / 多模型") },
		{ EEGA_LLMBackendLaunchMode::RemoteColab,	TEXT("3. 远端 Colab"),	TEXT("免密钥隧道 + S1") },
		{ EEGA_LLMBackendLaunchMode::ApiKeyOpenAI,	TEXT("4. APIKey"),		TEXT("商用/自建 OpenAI") }
	};

	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 Idx = 0; Idx < 4; ++Idx)
	{
		const EEGA_LLMBackendLaunchMode Mode = Tabs[Idx].Mode;
		Row->AddSlot()
		.FillWidth(1.0f)
		.Padding(Idx == 0 ? 0.0f : 4.0f, 0.0f, Idx == 3 ? 0.0f : 4.0f, 0.0f)
		[
			SAssignNew(ModeTabButtons[Idx], SButton)
			.ButtonColorAndOpacity_Lambda([this, Mode]()
			{
				return Prefs.SelectedMode == Mode
					? EGA_LaunchSettingsUIInternal::ColorTabSelected()
					: EGA_LaunchSettingsUIInternal::ColorTabIdle();
			})
			.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleSelectModeTab, Mode)
			.ContentPadding(FMargin(10.0f, 8.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					SAssignNew(ModeTabTexts[Idx], STextBlock)
					.Text(FText::FromString(Tabs[Idx].Title))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 2.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Tabs[Idx].SubTitle))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextMuted())
				]
			]
		];
	}
	return Row;
}

TSharedRef<SWidget> SEGA_AgyCliSettingsOverlay::BuildMode0OfflinePanel()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));
	return SNew(SBorder)
		.BorderImage(WhiteBrush)
		.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorSectionBg())
		.Padding(FMargin(16.0f, 14.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("无 LLM 模式 — 离线场景仿真器 (UEGA_ScenarioSimBackendModule)")))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
				.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorAccentOk())
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("• 挂载内置 UEGA_ScenarioSimBackendModule，零外部网络请求、零本地 CLI 进程、零 API 消耗。")))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
				.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
				.AutoWrapText(true)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("• System 1 快思考分类自动锁定为本地启发式规则 (<1ms)，保留完整具身动作/表情/记忆/交互链路演示。")))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
				.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
				.AutoWrapText(true)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("• 适用场景：离线快速验证小镇场景布局、物品交互、AnimGen 动画与 UI 流程；体验中随时按 F9 无缝切换真实 LLM。")))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
				.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextMuted())
				.AutoWrapText(true)
			]
		];
}

TSharedRef<SWidget> SEGA_AgyCliSettingsOverlay::BuildMode1AgyCliPanel()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));
	return SNew(SVerticalBox)

		// Status & ACP metrics + Warmup/Cleanup actions
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorSectionBg())
			.Padding(FMargin(12.0f, 10.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 4.0f)
					[
						SAssignNew(AgyAccountBadgeText, STextBlock)
						.Text(FText::FromString(TEXT("当前登录账号: 预热 / Ping 后自动识别")))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
						.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorAccentInfo())
						.AutoWrapText(true)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(AgyStatusBadgeText, STextBlock)
						.Text(FText::FromString(TEXT("AGY CLI 状态读取中...")))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
						.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorAccentOk())
						.AutoWrapText(true)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 4.0f, 0.0f, 0.0f)
					[
						SAssignNew(AgyMetricsText, STextBlock)
						.Text(FText::FromString(TEXT("活跃会话: 0 | 已完成轮次: 0 | 已拦截 MCP/工具请求: 0 | 隔离目录: ~/.gemini/antigravity-ega-ephemeral")))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
						.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextMuted())
						.AutoWrapText(true)
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorSecondaryBtn())
					.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleWarmupClicked)
					.ContentPadding(FMargin(10.0f, 6.0f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("立即预热")))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
						.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorPingBtn())
					.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleRefreshAccountClicked)
					.ContentPadding(FMargin(10.0f, 6.0f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("刷新账号/重连 ACP")))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
						.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorSecondaryBtn())
					.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleCleanupClicked)
					.ContentPadding(FMargin(10.0f, 6.0f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("清理临时会话")))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
						.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
					]
				]
			]
		]

		// Persistent ACP checkbox
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorSectionBg())
			.Padding(FMargin(12.0f, 8.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SAssignNew(PersistentAcpCheckBox, SCheckBox)
					.IsChecked(Prefs.bAgyUsePersistentAcp ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
					.OnCheckStateChanged(this, &SEGA_AgyCliSettingsOverlay::HandlePersistentAcpCheckChanged)
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				.Padding(8.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("启用常驻 agy acp --stdio 多会话服务（bUsePersistentAcpServer：单进程预热后 ~22ms 开独立隔离 Session 并拦截 MCP/工具）")))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
					.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
					.AutoWrapText(true)
				]
			]
		]

		// Thought Effort Selector
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorSectionBg())
			.Padding(FMargin(12.0f, 10.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("思考强度 (Thought Level / Effort)")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
					.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(AgyEffortChipsWrapBox, SWrapBox)
					.UseAllottedSize(true)
					.InnerSlotPadding(FVector2D(8.0f, 6.0f))
				]
			]
		]

		// Account Model Selector + Custom Model Input
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorSectionBg())
			.Padding(FMargin(12.0f, 10.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("模型选择（点击 Ping 测试或「立即预热」动态读取本机账号全部可用模型，或手动输入）")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
					.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SAssignNew(AgyCustomModelTextBox, SEditableTextBox)
					.Text(FText::FromString(Prefs.AgyModelId))
					.HintText(FText::FromString(TEXT("留空 = 沿用本机 agy 默认模型，或点击下方账号模型按钮 / 手动输入模型 ID")))
					.OnTextCommitted(this, &SEGA_AgyCliSettingsOverlay::HandleAgyModelTextCommitted)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(AgyModelChipsWrapBox, SWrapBox)
					.UseAllottedSize(true)
					.InnerSlotPadding(FVector2D(8.0f, 6.0f))
				]
			]
		];
}

TSharedRef<SWidget> SEGA_AgyCliSettingsOverlay::BuildMode2ColabPanel()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));

	auto MakeLabeledRow = [](const TCHAR* Label, TSharedRef<SWidget> Control) -> TSharedRef<SWidget>
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.WidthOverride(210.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Label))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
					.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				Control
			];
	};

	return SNew(SVerticalBox)
		// Endpoint & Model
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorSectionBg())
			.Padding(FMargin(12.0f, 10.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					MakeLabeledRow(TEXT("Colab ApiBaseUrl"),
						SAssignNew(ColabUrlTextBox, SEditableTextBox)
						.Text(FText::FromString(Prefs.ColabApiBaseUrl))
						.HintText(FText::FromString(TEXT("例如：https://xxxx.trycloudflare.com/v1 或 ngrok 隧道 URL"))))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					MakeLabeledRow(TEXT("ModelName"),
						SAssignNew(ColabModelTextBox, SEditableTextBox)
						.Text(FText::FromString(Prefs.ColabModelName))
						.HintText(FText::FromString(TEXT("例如：Qwen/Qwen3.6-35B-A3B（Ping 后可一键填充返回模型）"))))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(ColabDiscoveredModelsWrapBox, SWrapBox)
					.UseAllottedSize(true)
					.InnerSlotPadding(FVector2D(6.0f, 4.0f))
				]
			]
		]

		// Flags + System1 Mode
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorSectionBg())
			.Padding(FMargin(12.0f, 10.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 8.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SAssignNew(ColabAllowEmptyKeyCheckBox, SCheckBox)
							.IsChecked(Prefs.bColabAllowEmptyApiKey ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
							.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { Prefs.bColabAllowEmptyApiKey = (State == ECheckBoxState::Checked); })
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("允许空 API Key (bAllowEmptyApiKey)")))
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
							.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
						]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 8.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SAssignNew(ColabNgrokHeaderCheckBox, SCheckBox)
							.IsChecked(Prefs.bColabInjectNgrokSkipWarningHeader ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
							.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { Prefs.bColabInjectNgrokSkipWarningHeader = (State == ECheckBoxState::Checked); })
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("注入 ngrok 跳过警告头")))
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
							.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
						]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SAssignNew(ColabStructuredJsonCheckBox, SCheckBox)
							.IsChecked(Prefs.bColabUseStructuredOutputsJsonSchema ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
							.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { Prefs.bColabUseStructuredOutputsJsonSchema = (State == ECheckBoxState::Checked); })
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("结构化 JSON Schema")))
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
							.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
						]
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 6.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("System 1 后端模式 (System1BackendMode)")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
					.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(ColabSystem1ChipsWrapBox, SWrapBox)
					.UseAllottedSize(true)
					.InnerSlotPadding(FVector2D(8.0f, 6.0f))
				]
			]
		]

		// Numeric sampling / token / timeout controls
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorSectionBg())
			.Padding(FMargin(12.0f, 10.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 10.0f, 0.0f)
					[
						MakeLabeledRow(TEXT("ActorTemperature (0~2)"),
							SAssignNew(ColabActorTempSpinBox, SSpinBox<float>)
							.MinValue(0.0f).MaxValue(2.0f).Delta(0.05f)
							.Value(Prefs.ColabActorTemperature)
							.OnValueChanged_Lambda([this](float V) { Prefs.ColabActorTemperature = FMath::Clamp(V, 0.0f, 2.0f); }))
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					[
						MakeLabeledRow(TEXT("MemoryTemperature (0~2)"),
							SAssignNew(ColabMemoryTempSpinBox, SSpinBox<float>)
							.MinValue(0.0f).MaxValue(2.0f).Delta(0.05f)
							.Value(Prefs.ColabMemoryTemperature)
							.OnValueChanged_Lambda([this](float V) { Prefs.ColabMemoryTemperature = FMath::Clamp(V, 0.0f, 2.0f); }))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 10.0f, 0.0f)
					[
						MakeLabeledRow(TEXT("MaxCompletionTokens"),
							SAssignNew(ColabMaxTokensSpinBox, SSpinBox<int32>)
							.MinValue(64).MaxValue(16384).Delta(64)
							.Value(Prefs.ColabMaxCompletionTokens)
							.OnValueChanged_Lambda([this](int32 V) { Prefs.ColabMaxCompletionTokens = FMath::Clamp(V, 64, 16384); }))
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					[
						MakeLabeledRow(TEXT("RequestTimeoutSeconds (s)"),
							SAssignNew(ColabTimeoutSpinBox, SSpinBox<float>)
							.MinValue(1.0f).MaxValue(180.0f).Delta(1.0f)
							.Value(Prefs.ColabRequestTimeoutSeconds)
							.OnValueChanged_Lambda([this](float V) { Prefs.ColabRequestTimeoutSeconds = FMath::Clamp(V, 1.0f, 180.0f); }))
					]
				]
			]
		];
}

TSharedRef<SWidget> SEGA_AgyCliSettingsOverlay::BuildMode3ApiKeyPanel()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));

	auto MakeLabeledRow = [](const TCHAR* Label, TSharedRef<SWidget> Control) -> TSharedRef<SWidget>
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.WidthOverride(210.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Label))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
					.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				Control
			];
	};

	return SNew(SVerticalBox)
		// Endpoint, Model, Transient Masked API Key, Optional Env Var
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorSectionBg())
			.Padding(FMargin(12.0f, 10.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					MakeLabeledRow(TEXT("ApiBaseUrl (OpenAI 兼容)"),
						SAssignNew(ApiKeyUrlTextBox, SEditableTextBox)
						.Text(FText::FromString(Prefs.ApiKeyBaseUrl))
						.HintText(FText::FromString(TEXT("例如：https://api.openai.com/v1 或 https://api.deepseek.com/v1"))))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					MakeLabeledRow(TEXT("ModelName"),
						SAssignNew(ApiKeyModelTextBox, SEditableTextBox)
						.Text(FText::FromString(Prefs.ApiKeyModelName))
						.HintText(FText::FromString(TEXT("例如：gpt-4o-mini / deepseek-chat（Ping 后可一键填充返回模型）"))))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SAssignNew(ApiKeyDiscoveredModelsWrapBox, SWrapBox)
					.UseAllottedSize(true)
					.InnerSlotPadding(FVector2D(6.0f, 4.0f))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					MakeLabeledRow(TEXT("瞬态 API Key (绝不落盘)"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						[
							SAssignNew(ApiKeySecretTextBox, SEditableTextBox)
							.IsPassword_Lambda([this]() { return !bShowApiKeyPlaintext; })
							.HintText(FText::FromString(TEXT("输入 API Key（仅绑定内存，绝不写入 .ini/磁盘；留空则尝试下方环境变量）")))
							.OnTextChanged_Lambda([this](const FText& NewText) { TransientApiKeyInput = NewText.ToString(); })
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(6.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(SButton)
							.ButtonColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorSecondaryBtn())
							.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleToggleShowApiKeyClicked)
							.ContentPadding(FMargin(10.0f, 4.0f))
							[
								SAssignNew(ApiKeyVisibilityBtnText, STextBlock)
								.Text(FText::FromString(TEXT("显示")))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
								.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
							]
						])
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(210.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("安全保障：API Key 仅经 SetRuntimeApiKeyOverrideForEndpoint 绑定至当前目标源内存，退出 PIE 自动销毁，绝不写入任何配置文件。")))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
					.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorAccentOk())
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					MakeLabeledRow(TEXT("可选环境变量名"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						[
							SAssignNew(ApiKeyEnvVarTextBox, SEditableTextBox)
							.Text(FText::FromString(Prefs.ApiKeyEnvVarName))
							.HintText(FText::FromString(TEXT("默认 EGA_LLM_API_KEY")))
							.OnTextCommitted_Lambda([this](const FText& NewText, ETextCommit::Type)
							{
								Prefs.ApiKeyEnvVarName = NewText.ToString().TrimStartAndEnd();
								RefreshEnvVarIndicator();
							})
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(8.0f, 0.0f, 0.0f, 0.0f)
						[
							SAssignNew(ApiKeyEnvVarStatusText, STextBlock)
							.Text(FText::FromString(TEXT("检测中...")))
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
							.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextMuted())
						])
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SAssignNew(ApiKeyStructuredJsonCheckBox, SCheckBox)
						.IsChecked(Prefs.bApiKeyUseStructuredOutputsJsonSchema ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { Prefs.bApiKeyUseStructuredOutputsJsonSchema = (State == ECheckBoxState::Checked); })
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("启用 OpenAI Structured Outputs (bUseStructuredOutputsJsonSchema)")))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
						.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
					]
				]
			]
		]

		// Numeric sampling / token / timeout controls
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(EGA_LaunchSettingsUIInternal::ColorSectionBg())
			.Padding(FMargin(12.0f, 10.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 10.0f, 0.0f)
					[
						MakeLabeledRow(TEXT("ActorTemperature (0~2)"),
							SAssignNew(ApiKeyActorTempSpinBox, SSpinBox<float>)
							.MinValue(0.0f).MaxValue(2.0f).Delta(0.05f)
							.Value(Prefs.ApiKeyActorTemperature)
							.OnValueChanged_Lambda([this](float V) { Prefs.ApiKeyActorTemperature = FMath::Clamp(V, 0.0f, 2.0f); }))
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					[
						MakeLabeledRow(TEXT("MemoryTemperature (0~2)"),
							SAssignNew(ApiKeyMemoryTempSpinBox, SSpinBox<float>)
							.MinValue(0.0f).MaxValue(2.0f).Delta(0.05f)
							.Value(Prefs.ApiKeyMemoryTemperature)
							.OnValueChanged_Lambda([this](float V) { Prefs.ApiKeyMemoryTemperature = FMath::Clamp(V, 0.0f, 2.0f); }))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 10.0f, 0.0f)
					[
						MakeLabeledRow(TEXT("MaxCompletionTokens"),
							SAssignNew(ApiKeyMaxTokensSpinBox, SSpinBox<int32>)
							.MinValue(64).MaxValue(16384).Delta(64)
							.Value(Prefs.ApiKeyMaxCompletionTokens)
							.OnValueChanged_Lambda([this](int32 V) { Prefs.ApiKeyMaxCompletionTokens = FMath::Clamp(V, 64, 16384); }))
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					[
						MakeLabeledRow(TEXT("RequestTimeoutSeconds (s)"),
							SAssignNew(ApiKeyTimeoutSpinBox, SSpinBox<float>)
							.MinValue(1.0f).MaxValue(180.0f).Delta(1.0f)
							.Value(Prefs.ApiKeyRequestTimeoutSeconds)
							.OnValueChanged_Lambda([this](float V) { Prefs.ApiKeyRequestTimeoutSeconds = FMath::Clamp(V, 1.0f, 180.0f); }))
					]
				]
			]
		];
}

FReply SEGA_AgyCliSettingsOverlay::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape || InKeyEvent.GetKey() == EKeys::F9) return HandleCloseClicked();
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

void SEGA_AgyCliSettingsOverlay::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if ((InCurrentTime - LastPollTimeSeconds) >= 0.4)
	{
		LastPollTimeSeconds = InCurrentTime;
		RefreshFromBackend(/*bForceRebuildCatalog=*/false);
	}
}

void SEGA_AgyCliSettingsOverlay::SelectLaunchMode(EEGA_LLMBackendLaunchMode NewMode)
{
	PullLatestEditableFieldsIntoPrefs();
	Prefs.SelectedMode = NewMode;
	if (ModeWidgetSwitcher.IsValid())
	{
		ModeWidgetSwitcher->SetActiveWidgetIndex(EGA_LaunchSettingsUIInternal::ModeToTabIndex(NewMode));
	}
	RefreshModeTabVisuals();
	if (NewMode == EEGA_LLMBackendLaunchMode::LocalAgyCli)
	{
		RefreshFromBackend(/*bForceRebuildCatalog=*/true);
	}
	else if (NewMode == EEGA_LLMBackendLaunchMode::ApiKeyOpenAI)
	{
		RefreshEnvVarIndicator();
	}
}

void SEGA_AgyCliSettingsOverlay::PullLatestEditableFieldsIntoPrefs()
{
	if (AgyCustomModelTextBox.IsValid()) Prefs.AgyModelId = AgyCustomModelTextBox->GetText().ToString().TrimStartAndEnd();
	if (PersistentAcpCheckBox.IsValid()) Prefs.bAgyUsePersistentAcp = PersistentAcpCheckBox->IsChecked();

	if (ColabUrlTextBox.IsValid()) Prefs.ColabApiBaseUrl = ColabUrlTextBox->GetText().ToString().TrimStartAndEnd();
	if (ColabModelTextBox.IsValid()) Prefs.ColabModelName = ColabModelTextBox->GetText().ToString().TrimStartAndEnd();
	if (ColabAllowEmptyKeyCheckBox.IsValid()) Prefs.bColabAllowEmptyApiKey = ColabAllowEmptyKeyCheckBox->IsChecked();
	if (ColabNgrokHeaderCheckBox.IsValid()) Prefs.bColabInjectNgrokSkipWarningHeader = ColabNgrokHeaderCheckBox->IsChecked();
	if (ColabStructuredJsonCheckBox.IsValid()) Prefs.bColabUseStructuredOutputsJsonSchema = ColabStructuredJsonCheckBox->IsChecked();
	if (ColabActorTempSpinBox.IsValid()) Prefs.ColabActorTemperature = FMath::Clamp(ColabActorTempSpinBox->GetValue(), 0.0f, 2.0f);
	if (ColabMemoryTempSpinBox.IsValid()) Prefs.ColabMemoryTemperature = FMath::Clamp(ColabMemoryTempSpinBox->GetValue(), 0.0f, 2.0f);
	if (ColabMaxTokensSpinBox.IsValid()) Prefs.ColabMaxCompletionTokens = FMath::Clamp(ColabMaxTokensSpinBox->GetValue(), 64, 16384);
	if (ColabTimeoutSpinBox.IsValid()) Prefs.ColabRequestTimeoutSeconds = FMath::Clamp(ColabTimeoutSpinBox->GetValue(), 1.0f, 180.0f);

	if (ApiKeyUrlTextBox.IsValid()) Prefs.ApiKeyBaseUrl = ApiKeyUrlTextBox->GetText().ToString().TrimStartAndEnd();
	if (ApiKeyModelTextBox.IsValid()) Prefs.ApiKeyModelName = ApiKeyModelTextBox->GetText().ToString().TrimStartAndEnd();
	if (ApiKeySecretTextBox.IsValid()) TransientApiKeyInput = ApiKeySecretTextBox->GetText().ToString();
	if (ApiKeyEnvVarTextBox.IsValid()) Prefs.ApiKeyEnvVarName = ApiKeyEnvVarTextBox->GetText().ToString().TrimStartAndEnd();
	if (ApiKeyStructuredJsonCheckBox.IsValid()) Prefs.bApiKeyUseStructuredOutputsJsonSchema = ApiKeyStructuredJsonCheckBox->IsChecked();
	if (ApiKeyActorTempSpinBox.IsValid()) Prefs.ApiKeyActorTemperature = FMath::Clamp(ApiKeyActorTempSpinBox->GetValue(), 0.0f, 2.0f);
	if (ApiKeyMemoryTempSpinBox.IsValid()) Prefs.ApiKeyMemoryTemperature = FMath::Clamp(ApiKeyMemoryTempSpinBox->GetValue(), 0.0f, 2.0f);
	if (ApiKeyMaxTokensSpinBox.IsValid()) Prefs.ApiKeyMaxCompletionTokens = FMath::Clamp(ApiKeyMaxTokensSpinBox->GetValue(), 64, 16384);
	if (ApiKeyTimeoutSpinBox.IsValid()) Prefs.ApiKeyRequestTimeoutSeconds = FMath::Clamp(ApiKeyTimeoutSpinBox->GetValue(), 1.0f, 180.0f);
}

void SEGA_AgyCliSettingsOverlay::RefreshModeTabVisuals()
{
	const int32 ActiveIdx = EGA_LaunchSettingsUIInternal::ModeToTabIndex(Prefs.SelectedMode);
	for (int32 Idx = 0; Idx < 4; ++Idx)
	{
		if (ModeTabTexts[Idx].IsValid())
		{
			ModeTabTexts[Idx]->SetFont(FCoreStyle::GetDefaultFontStyle(Idx == ActiveIdx ? "Bold" : "Regular", 11));
		}
	}
}

void SEGA_AgyCliSettingsOverlay::RefreshEnvVarIndicator()
{
	if (!ApiKeyEnvVarStatusText.IsValid()) return;
	const FString EnvName = Prefs.ApiKeyEnvVarName.TrimStartAndEnd().IsEmpty()
		? TEXT("EGA_LLM_API_KEY")
		: Prefs.ApiKeyEnvVarName.TrimStartAndEnd();
	const bool bEnvSet = !FPlatformMisc::GetEnvironmentVariable(*EnvName).TrimStartAndEnd().IsEmpty();
	ApiKeyEnvVarStatusText->SetText(FText::FromString(bEnvSet
		? TEXT("✓ 环境变量已设置")
		: TEXT("未检测到环境变量")));
	ApiKeyEnvVarStatusText->SetColorAndOpacity(bEnvSet
		? EGA_LaunchSettingsUIInternal::ColorAccentOk()
		: EGA_LaunchSettingsUIInternal::ColorTextMuted());
}

void SEGA_AgyCliSettingsOverlay::RefreshFromBackend(bool bForceRebuildCatalog)
{
	FEGA_AgyCliConfigSnapshot Snap;
	FString IsolatedDirLabel = TEXT("antigravity-ega-ephemeral");
	if (const UEGA_AgyCliBackendModule* Backend = BackendWeak.Get())
	{
		Snap = Backend->GetLiveConfigSnapshot();
		if (!Backend->IsolatedAcpAppDataDirName.TrimStartAndEnd().IsEmpty())
		{
			IsolatedDirLabel = Backend->IsolatedAcpAppDataDirName.TrimStartAndEnd();
		}
	}
	else
	{
		Snap.bPersistentAcpEnabled = Prefs.bAgyUsePersistentAcp;
		Snap.ActiveModelId = Prefs.AgyModelId;
		Snap.ActiveEffortLevel = Prefs.AgyEffortLevel;
		Snap.AvailableEffortLevels = { TEXT("low"), TEXT("medium"), TEXT("high"), TEXT("xhigh") };
		FString ResolvedExe;
		Snap.LastStatusText = UEGA_AgyCliBackendModule::ResolveAgyExecutableOnSystem(&ResolvedExe)
			? FString::Printf(TEXT("已检测到本机 agy.exe（点击「Ping 测试」或「立即预热」获取可用模型）"))
			: TEXT("未在本机 PATH 检测到 agy.exe");
	}

	const FString AccountSummary = EGA_LaunchSettingsUIInternal::FormatAgyAccountSummary(
		Snap.AuthenticatedAccountEmail,
		Snap.AuthenticatedTierName);
	if (AgyAccountBadgeText.IsValid())
	{
		AgyAccountBadgeText->SetText(FText::FromString(AccountSummary.IsEmpty()
			? TEXT("当前登录账号: 预热 / Ping 后自动识别")
			: FString::Printf(TEXT("当前登录账号: %s"), *AccountSummary)));
		AgyAccountBadgeText->SetColorAndOpacity(AccountSummary.IsEmpty()
			? EGA_LaunchSettingsUIInternal::ColorTextMuted()
			: EGA_LaunchSettingsUIInternal::ColorAccentInfo());
	}

	if (ActiveBackendBadgeText.IsValid())
	{
		const FString BaseHeader = ActiveBackendSummary.IsEmpty()
			? (bIsStartupLaunchMode
				? TEXT("小镇 NPC 自动推理已暂挂，请先选择后端或执行 Ping 测试，确认后再启动体验（随时按 F9 可再次调整）。")
				: TEXT("修改并应用后将实时切换后续 NPC 推理后端，非敏感偏好自动记住至 GameUserSettings.ini。"))
			: ActiveBackendSummary;
		ActiveBackendBadgeText->SetText(FText::FromString(
			(Prefs.SelectedMode == EEGA_LLMBackendLaunchMode::LocalAgyCli && !AccountSummary.IsEmpty())
				? FString::Printf(TEXT("%s  |  当前 AGY 账号: %s"), *BaseHeader, *AccountSummary)
				: BaseHeader));
	}

	if (AgyStatusBadgeText.IsValid())
	{
		const FString ModelLabel = Prefs.AgyModelId.IsEmpty() ? TEXT("<本机默认模型>") : Prefs.AgyModelId;
		AgyStatusBadgeText->SetText(FText::FromString(FString::Printf(
			TEXT("状态: %s  |  当前选择: %s (%s)"),
			*Snap.LastStatusText, *ModelLabel, *Prefs.AgyEffortLevel)));
		AgyStatusBadgeText->SetColorAndOpacity(
			Snap.bPersistentAcpReady
			? EGA_LaunchSettingsUIInternal::ColorAccentOk()
			: EGA_LaunchSettingsUIInternal::ColorAccentWarn());
	}

	if (AgyMetricsText.IsValid())
	{
		AgyMetricsText->SetText(FText::FromString(FString::Printf(
			TEXT("活跃会话: %d  |  已完成 ACP 轮次: %d  |  已拦截 MCP/工具请求: %d  |  隔离数据目录: ~/.gemini/%s"),
			Snap.ActiveSessionCount,
			Snap.TotalCompletedAcpTurns,
			Snap.DeniedToolPermissionCount,
			*IsolatedDirLabel)));
	}

	FString CatalogSig = Prefs.AgyModelId + TEXT("|");
	for (const FEGA_AgyCliModelOption& Opt : Snap.AvailableModels)
	{
		CatalogSig += Opt.ModelId + TEXT(",");
	}
	if (bForceRebuildCatalog || CatalogSig != LastRenderedCatalogSignature)
	{
		LastRenderedCatalogSignature = CatalogSig;
		RebuildAgyModelChips(Snap.AvailableModels);
	}

	FString EffortSig = Prefs.AgyEffortLevel + TEXT("|") + FString::Join(Snap.AvailableEffortLevels, TEXT(","));
	if (bForceRebuildCatalog || EffortSig != LastRenderedEffortSignature)
	{
		LastRenderedEffortSignature = EffortSig;
		RebuildAgyEffortChips(Snap.AvailableEffortLevels);
	}
}

void SEGA_AgyCliSettingsOverlay::RebuildAgyModelChips(const TArray<FEGA_AgyCliModelOption>& Models)
{
	if (!AgyModelChipsWrapBox.IsValid()) return;
	AgyModelChipsWrapBox->ClearChildren();

	auto AddChip = [this](const FString& ModelId, const FString& Label)
	{
		const bool bIsSelected = ModelId.Equals(Prefs.AgyModelId, ESearchCase::IgnoreCase);
		AgyModelChipsWrapBox->AddSlot()
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bIsSelected ? EGA_LaunchSettingsUIInternal::ColorChipSelected() : EGA_LaunchSettingsUIInternal::ColorChipIdle())
			.ContentPadding(FMargin(10.0f, 5.0f))
			.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleSelectAgyModelChip, ModelId)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Label))
				.Font(FCoreStyle::GetDefaultFontStyle(bIsSelected ? "Bold" : "Regular", 9))
				.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
			]
		];
	};

	AddChip(TEXT(""), TEXT("默认（沿用本机 agy 设置）"));
	if (Models.IsEmpty())
	{
		AgyModelChipsWrapBox->AddSlot()
		[
			SNew(STextBlock)
			.Text(FText::FromString(TEXT("（点击「Ping 测试」或「立即预热」后将自动列出当前账号可用模型，也可上方手动输入）")))
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
			.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextMuted())
		];
		return;
	}

	for (const FEGA_AgyCliModelOption& Opt : Models)
	{
		const FString Label = Opt.DisplayName.Equals(Opt.ModelId, ESearchCase::IgnoreCase)
			? Opt.ModelId
			: FString::Printf(TEXT("%s (%s)"), *Opt.DisplayName, *Opt.ModelId);
		AddChip(Opt.ModelId, Label);
	}
}

void SEGA_AgyCliSettingsOverlay::RebuildAgyEffortChips(const TArray<FString>& EffortLevels)
{
	if (!AgyEffortChipsWrapBox.IsValid()) return;
	AgyEffortChipsWrapBox->ClearChildren();

	const TArray<FString> EffectiveLevels = EffortLevels.IsEmpty()
		? TArray<FString>{ TEXT("low"), TEXT("medium"), TEXT("high"), TEXT("xhigh") }
		: EffortLevels;

	for (const FString& Level : EffectiveLevels)
	{
		const bool bIsSelected = Level.Equals(Prefs.AgyEffortLevel, ESearchCase::IgnoreCase);
		AgyEffortChipsWrapBox->AddSlot()
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bIsSelected ? EGA_LaunchSettingsUIInternal::ColorChipSelected() : EGA_LaunchSettingsUIInternal::ColorChipIdle())
			.ContentPadding(FMargin(12.0f, 5.0f))
			.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleSelectAgyEffortChip, Level)
			[
				SNew(STextBlock)
				.Text(EGA_LaunchSettingsUIInternal::FormatEffortLabel(Level))
				.Font(FCoreStyle::GetDefaultFontStyle(bIsSelected ? "Bold" : "Regular", 9))
				.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
			]
		];
	}
}

void SEGA_AgyCliSettingsOverlay::RebuildColabSystem1Chips()
{
	if (!ColabSystem1ChipsWrapBox.IsValid()) return;
	ColabSystem1ChipsWrapBox->ClearChildren();

	static const EEGA_System1BackendMode Modes[3] = {
		EEGA_System1BackendMode::AutoColabOrLocalRule,
		EEGA_System1BackendMode::LocalHeuristicRule,
		EEGA_System1BackendMode::ColabRemoteHttp
	};

	for (const EEGA_System1BackendMode Mode : Modes)
	{
		const bool bIsSelected = (Prefs.ColabSystem1BackendMode == Mode);
		ColabSystem1ChipsWrapBox->AddSlot()
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bIsSelected ? EGA_LaunchSettingsUIInternal::ColorChipSelected() : EGA_LaunchSettingsUIInternal::ColorChipIdle())
			.ContentPadding(FMargin(10.0f, 5.0f))
			.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleSelectColabSystem1Chip, Mode)
			[
				SNew(STextBlock)
				.Text(EGA_LaunchSettingsUIInternal::FormatSystem1ModeLabel(Mode))
				.Font(FCoreStyle::GetDefaultFontStyle(bIsSelected ? "Bold" : "Regular", 9))
				.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
			]
		];
	}
}

void SEGA_AgyCliSettingsOverlay::RebuildCloudDiscoveredModelChips(bool bForColabTab, const TArray<FString>& ModelIds)
{
	TSharedPtr<SWrapBox> TargetWrap = bForColabTab ? ColabDiscoveredModelsWrapBox : ApiKeyDiscoveredModelsWrapBox;
	if (!TargetWrap.IsValid()) return;
	TargetWrap->ClearChildren();

	if (ModelIds.IsEmpty()) return;

	TargetWrap->AddSlot()
	[
		SNew(STextBlock)
		.Text(FText::FromString(TEXT("Ping 发现模型（一键填充）:")))
		.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
		.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorAccentOk())
	];

	const FString CurrentModel = bForColabTab ? Prefs.ColabModelName : Prefs.ApiKeyModelName;
	const int32 DisplayLimit = FMath::Min(ModelIds.Num(), 16);
	for (int32 Idx = 0; Idx < DisplayLimit; ++Idx)
	{
		const FString& ModelId = ModelIds[Idx];
		const bool bSelected = ModelId.Equals(CurrentModel, ESearchCase::IgnoreCase);
		TargetWrap->AddSlot()
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bSelected ? EGA_LaunchSettingsUIInternal::ColorChipSelected() : EGA_LaunchSettingsUIInternal::ColorChipIdle())
			.ContentPadding(FMargin(8.0f, 3.0f))
			.OnClicked(this, &SEGA_AgyCliSettingsOverlay::HandleSelectDiscoveredCloudModel, bForColabTab, ModelId)
			[
				SNew(STextBlock)
				.Text(FText::FromString(ModelId))
				.Font(FCoreStyle::GetDefaultFontStyle(bSelected ? "Bold" : "Regular", 9))
				.ColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorTextPrimary())
			]
		];
	}
}

void SEGA_AgyCliSettingsOverlay::SetPingBanner(const FString& InMessage, const FLinearColor& InColor)
{
	LastPingSummary = InMessage;
	if (PingStatusText.IsValid())
	{
		PingStatusText->SetText(FText::FromString(InMessage));
		PingStatusText->SetColorAndOpacity(InColor);
	}
}

void SEGA_AgyCliSettingsOverlay::SetFeedbackBanner(const FString& InMessage, const FLinearColor& InColor)
{
	if (FeedbackText.IsValid())
	{
		FeedbackText->SetText(FText::FromString(InMessage));
		FeedbackText->SetColorAndOpacity(InColor);
	}
}

FReply SEGA_AgyCliSettingsOverlay::HandleSelectModeTab(EEGA_LLMBackendLaunchMode TargetMode)
{
	SelectLaunchMode(TargetMode);
	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleSelectAgyModelChip(FString ModelId)
{
	Prefs.AgyModelId = ModelId;
	if (AgyCustomModelTextBox.IsValid()) AgyCustomModelTextBox->SetText(FText::FromString(Prefs.AgyModelId));
	RefreshFromBackend(/*bForceRebuildCatalog=*/true);
	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleSelectAgyEffortChip(FString EffortId)
{
	Prefs.AgyEffortLevel = EffortId;
	RefreshFromBackend(/*bForceRebuildCatalog=*/true);
	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleSelectColabSystem1Chip(EEGA_System1BackendMode NewMode)
{
	Prefs.ColabSystem1BackendMode = NewMode;
	RebuildColabSystem1Chips();
	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleSelectDiscoveredCloudModel(bool bForColabTab, FString ModelId)
{
	if (bForColabTab)
	{
		Prefs.ColabModelName = ModelId;
		if (ColabModelTextBox.IsValid()) ColabModelTextBox->SetText(FText::FromString(ModelId));
		RebuildCloudDiscoveredModelChips(true, LastColabDiscoveredModels);
	}
	else
	{
		Prefs.ApiKeyModelName = ModelId;
		if (ApiKeyModelTextBox.IsValid()) ApiKeyModelTextBox->SetText(FText::FromString(ModelId));
		RebuildCloudDiscoveredModelChips(false, LastApiKeyDiscoveredModels);
	}
	SetFeedbackBanner(
		FString::Printf(TEXT("已将模型 '%s' 一键填充至 ModelName。"), *ModelId),
		EGA_LaunchSettingsUIInternal::ColorAccentOk());
	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleToggleShowApiKeyClicked()
{
	bShowApiKeyPlaintext = !bShowApiKeyPlaintext;
	if (ApiKeyVisibilityBtnText.IsValid())
	{
		ApiKeyVisibilityBtnText->SetText(FText::FromString(bShowApiKeyPlaintext ? TEXT("隐藏") : TEXT("显示")));
	}
	return FReply::Handled();
}

void SEGA_AgyCliSettingsOverlay::HandleAgyModelTextCommitted(const FText& NewText, ETextCommit::Type /*CommitType*/)
{
	Prefs.AgyModelId = NewText.ToString().TrimStartAndEnd();
	RefreshFromBackend(/*bForceRebuildCatalog=*/true);
}

void SEGA_AgyCliSettingsOverlay::HandlePersistentAcpCheckChanged(ECheckBoxState NewState)
{
	Prefs.bAgyUsePersistentAcp = (NewState == ECheckBoxState::Checked);
}

FReply SEGA_AgyCliSettingsOverlay::HandlePingClicked()
{
	PullLatestEditableFieldsIntoPrefs();
	const uint64 ThisGen = ++PingGeneration;

	// Mode 1: 无 LLM (Offline ScenarioSim) — instant 0 ms local check
	if (Prefs.SelectedMode == EEGA_LLMBackendLaunchMode::OfflineNoLLM)
	{
		bPingInFlight = false;
		if (PingButtonText.IsValid()) PingButtonText->SetText(FText::FromString(TEXT("Ping 测试")));
		const FEGA_AgyCliPingResult Res = UEGA_AgyCliBackendModule::BuildOfflineScenarioSimPingResult(true);
		SetPingBanner(
			FString::Printf(TEXT("[OK] %.1f ms | %s"), Res.LatencyMs, *Res.StatusDetail),
			EGA_LaunchSettingsUIInternal::ColorAccentOk());
		return FReply::Handled();
	}

	// Mode 2: 本地 agy cli — real async executable + persistent ACP handshake/session ping
	if (Prefs.SelectedMode == EEGA_LLMBackendLaunchMode::LocalAgyCli)
	{
		UEGA_AgyCliBackendModule* Backend = BackendWeak.Get();
		if (!IsValid(Backend) && OnEnsureAgyBackend.IsBound())
		{
			Backend = OnEnsureAgyBackend.Execute();
			BackendWeak = Backend;
		}
		if (!IsValid(Backend))
		{
			FString ResolvedExe;
			const bool bFound = UEGA_AgyCliBackendModule::ResolveAgyExecutableOnSystem(&ResolvedExe);
			SetPingBanner(
				bFound
					? FString::Printf(TEXT("[WARN] 检测到 %s，但当前上下文未挂载 AGY 后端实例"), *ResolvedExe)
					: TEXT("[FAIL] 未在本机 PATH 或默认目录找到 agy.exe"),
				bFound ? EGA_LaunchSettingsUIInternal::ColorAccentWarn() : EGA_LaunchSettingsUIInternal::ColorAccentErr());
			return FReply::Handled();
		}

		Backend->bUsePersistentAcpServer = Prefs.bAgyUsePersistentAcp;
		bPingInFlight = true;
		if (PingButtonText.IsValid()) PingButtonText->SetText(FText::FromString(TEXT("Ping 测试中...")));
		SetPingBanner(
			Prefs.bAgyUsePersistentAcp
				? TEXT("正在 Ping 本地 agy cli（常驻 ACP 握手与隔离会话探活中）...")
				: TEXT("正在 Ping 本地 agy cli（--version 探活中）..."),
			EGA_LaunchSettingsUIInternal::ColorAccentWarn());

		const TWeakPtr<SEGA_AgyCliSettingsOverlay> WeakSelf = SharedThis(this);
		Backend->PingAgyCliAsync(
			FOnEGAAgyCliPingCompleted::CreateLambda([WeakSelf, ThisGen](const FEGA_AgyCliPingResult& Res)
			{
				const TSharedPtr<SEGA_AgyCliSettingsOverlay> Self = WeakSelf.Pin();
				if (!Self.IsValid() || Self->PingGeneration != ThisGen) return;

				Self->bPingInFlight = false;
				if (Self->PingButtonText.IsValid()) Self->PingButtonText->SetText(FText::FromString(TEXT("Ping 测试")));

				if (Res.bSuccess)
				{
					const FString PingAccount = EGA_LaunchSettingsUIInternal::FormatAgyAccountSummary(
						Res.AuthenticatedAccountEmail,
						Res.AuthenticatedTierName);
					const FString AccountPrefix = PingAccount.IsEmpty()
						? FString()
						: FString::Printf(TEXT("账号: %s | "), *PingAccount);
					Self->SetPingBanner(
						FString::Printf(TEXT("[OK] 本地 agy cli 连通 | %.1f ms | %s发现模型: %d | %s"),
							Res.LatencyMs,
							*AccountPrefix,
							Res.DiscoveredModelCount,
							*Res.StatusDetail),
						EGA_LaunchSettingsUIInternal::ColorAccentOk());
				}
				else
				{
					Self->SetPingBanner(
						FString::Printf(TEXT("[FAIL] 本地 agy cli (%.1f ms) | %s"), Res.LatencyMs, *Res.StatusDetail),
						EGA_LaunchSettingsUIInternal::ColorAccentErr());
				}
				Self->RefreshFromBackend(/*bForceRebuildCatalog=*/true);
			}),
			15.0f);
		return FReply::Handled();
	}

	// Mode 3 & 4: 远端 Colab & APIKey (OpenAI 兼容) — real async ProbeCloudEndpointHealthAsync
	const bool bIsColab = (Prefs.SelectedMode == EEGA_LLMBackendLaunchMode::RemoteColab);
	const FString TargetUrl = bIsColab ? Prefs.ColabApiBaseUrl : Prefs.ApiKeyBaseUrl;
	if (TargetUrl.IsEmpty())
	{
		SetPingBanner(
			TEXT("[WARN] 请先填写有效的 ApiBaseUrl 再执行 Ping 测试。"),
			EGA_LaunchSettingsUIInternal::ColorAccentWarn());
		return FReply::Handled();
	}

	UEGA_InferencePoolSubsystem* Pool = InferencePoolWeak.Get();
	if (!IsValid(Pool))
	{
		SetPingBanner(
			TEXT("[FAIL] UEGA_InferencePoolSubsystem 不可用，无法发起 HTTP 探活。"),
			EGA_LaunchSettingsUIInternal::ColorAccentErr());
		return FReply::Handled();
	}

	const FEGA_FeatureConfig ProbeCfg = UEGA_AgyCliBackendModule::BuildFeatureConfigForLaunchPreferences(
		UEGA_DeveloperSettings::GetActiveConfig(),
		Prefs);

	// Bind transient credentials cleanly in memory only (NEVER persisted to disk/INI!)
	if (bIsColab)
	{
		Pool->SetRuntimeApiKeyOverrideForEndpoint(ProbeCfg.CloudEndpoint.ApiBaseUrl, FString());
	}
	else
	{
		const FString TrimmedKey = TransientApiKeyInput.TrimStartAndEnd();
		if (!TrimmedKey.IsEmpty())
		{
			Pool->SetRuntimeApiKeyOverrideForEndpoint(ProbeCfg.CloudEndpoint.ApiBaseUrl, TrimmedKey);
		}
		// When empty, keep existing origin-bound keys intact so mid-PIE F9 Ping preserves live session keys
		// while ResolveEffectiveApiKeyForUrl strictly prevents cross-origin credential leakage.
	}

	bPingInFlight = true;
	if (PingButtonText.IsValid()) PingButtonText->SetText(FText::FromString(TEXT("Ping 测试中...")));
	SetPingBanner(
		FString::Printf(TEXT("正在 Ping %s (%s)..."),
			bIsColab ? TEXT("远端 Colab") : TEXT("OpenAI 兼容接口"),
			*UEGA_InferencePoolSubsystem::BuildModelsUrl(ProbeCfg.CloudEndpoint.ApiBaseUrl)),
		EGA_LaunchSettingsUIInternal::ColorAccentWarn());

	const TWeakPtr<SEGA_AgyCliSettingsOverlay> WeakSelf = SharedThis(this);
	Pool->ProbeCloudEndpointHealthAsync(
		ProbeCfg,
		FOnEGAEndpointHealthProbed::CreateLambda([WeakSelf, ThisGen, bIsColab](const FEGA_EndpointHealthStatus& Status)
		{
			const TSharedPtr<SEGA_AgyCliSettingsOverlay> Self = WeakSelf.Pin();
			if (!Self.IsValid() || Self->PingGeneration != ThisGen) return;

			Self->bPingInFlight = false;
			if (Self->PingButtonText.IsValid()) Self->PingButtonText->SetText(FText::FromString(TEXT("Ping 测试")));

			if (bIsColab)
			{
				Self->LastColabDiscoveredModels = Status.AvailableSystem2ModelIds;
				Self->RebuildCloudDiscoveredModelChips(true, Self->LastColabDiscoveredModels);
			}
			else
			{
				Self->LastApiKeyDiscoveredModels = Status.AvailableSystem2ModelIds;
				Self->RebuildCloudDiscoveredModelChips(false, Self->LastApiKeyDiscoveredModels);
			}

			if (Status.bSystem2Healthy)
			{
				const FString FirstModel = Status.DiscoveredSystem2ModelId.IsEmpty()
					? TEXT("<未返回模型ID>")
					: Status.DiscoveredSystem2ModelId;
				if (bIsColab)
				{
					const FString S1Text = Status.bSystem1Healthy
						? FString::Printf(TEXT("S1 HTTP %d (%.0f ms, %s)"),
							Status.System1HttpStatusCode,
							Status.System1LatencyMs,
							Status.System1ModelId.IsEmpty() ? TEXT("Ready") : *Status.System1ModelId)
						: TEXT("S1 未部署（自动降级本地规则 <1ms）");
					Self->SetPingBanner(
						FString::Printf(TEXT("[OK] Colab HTTP %d | %.0f ms | 返回 %d 个模型（首选: %s）| %s"),
							Status.System2HttpStatusCode,
							Status.System2LatencyMs,
							Status.AvailableSystem2ModelIds.Num(),
							*FirstModel,
							*S1Text),
						EGA_LaunchSettingsUIInternal::ColorAccentOk());
				}
				else
				{
					Self->SetPingBanner(
						FString::Printf(TEXT("[OK] APIKey 端点 HTTP %d | %.0f ms | 返回 %d 个模型（首选: %s，可点击下方模型一键填充）"),
							Status.System2HttpStatusCode,
							Status.System2LatencyMs,
							Status.AvailableSystem2ModelIds.Num(),
							*FirstModel),
						EGA_LaunchSettingsUIInternal::ColorAccentOk());
				}
			}
			else
			{
				Self->SetPingBanner(
					FString::Printf(TEXT("[FAIL] HTTP %d | %.0f ms | %s"),
						Status.System2HttpStatusCode,
						Status.System2LatencyMs,
						Status.System2ErrorMessage.IsEmpty() ? TEXT("连接失败，请检查 URL / 密钥 / 网络") : *Status.System2ErrorMessage),
					EGA_LaunchSettingsUIInternal::ColorAccentErr());
			}
		}));

	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleApplyAndSaveClicked()
{
	if (!bCanModifyServerBackend) return FReply::Handled();
	const TSharedRef<SWidget> SelfKeepAlive = AsShared();
	PullLatestEditableFieldsIntoPrefs();

	if (OnApplyConfiguration.IsBound())
	{
		FString FeedbackMsg;
		const bool bApplied = OnApplyConfiguration.Execute(Prefs, TransientApiKeyInput, FeedbackMsg);
		SetFeedbackBanner(
			FeedbackMsg.IsEmpty()
				? (bApplied ? TEXT("配置已应用并保存。") : TEXT("应用配置失败，请检查参数。"))
				: FeedbackMsg,
			bApplied ? EGA_LaunchSettingsUIInternal::ColorAccentOk() : EGA_LaunchSettingsUIInternal::ColorAccentErr());
		if (bApplied)
		{
			ActiveBackendSummary = FString::Printf(
				TEXT("当前生效后端：%s"),
				*EGA_LaunchSettingsUIInternal::FormatModeShortName(Prefs.SelectedMode));
			if (ActiveBackendBadgeText.IsValid())
			{
				ActiveBackendBadgeText->SetText(FText::FromString(ActiveBackendSummary));
			}
			RefreshFromBackend(/*bForceRebuildCatalog=*/true);
		}
		return FReply::Handled();
	}

	// Standalone fallback when overlay is mounted without a TownDirector apply callback
	UEGA_AgyCliBackendModule::SavePlayerLLMLaunchPreferences(Prefs);
	if (Prefs.SelectedMode == EEGA_LLMBackendLaunchMode::LocalAgyCli)
	{
		if (UEGA_AgyCliBackendModule* Backend = BackendWeak.Get())
		{
			Backend->SetSelectedModelAndEffort(Prefs.AgyModelId, Prefs.AgyEffortLevel, /*bPersistToUserSettings=*/true);
			Backend->SetPersistentAcpModeEnabled(Prefs.bAgyUsePersistentAcp, /*bPersistToUserSettings=*/true);
		}
	}
	SetFeedbackBanner(
		FString::Printf(TEXT("已保存非敏感偏好（模式：%s）。"), *EGA_LaunchSettingsUIInternal::FormatModeShortName(Prefs.SelectedMode)),
		EGA_LaunchSettingsUIInternal::ColorAccentOk());
	RefreshFromBackend(/*bForceRebuildCatalog=*/true);
	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleWarmupClicked()
{
	UEGA_AgyCliBackendModule* Backend = BackendWeak.Get();
	if (!IsValid(Backend) && OnEnsureAgyBackend.IsBound())
	{
		Backend = OnEnsureAgyBackend.Execute();
		BackendWeak = Backend;
	}
	if (IsValid(Backend))
	{
		Backend->SetPersistentAcpModeEnabled(true, /*bPersistToUserSettings=*/false);
		Backend->WarmupPersistentAcpServerAsync();
		Prefs.bAgyUsePersistentAcp = true;
		if (PersistentAcpCheckBox.IsValid()) PersistentAcpCheckBox->SetIsChecked(ECheckBoxState::Checked);
		SetFeedbackBanner(
			TEXT("已触发常驻 agy acp 后台预热，完成后将自动刷新可用模型列表..."),
			EGA_LaunchSettingsUIInternal::ColorAccentWarn());
	}
	else
	{
		SetFeedbackBanner(
			TEXT("无法初始化本地 agy CLI 后端，请检查本机 agy.exe 安装。"),
			EGA_LaunchSettingsUIInternal::ColorAccentErr());
	}
	RefreshFromBackend(/*bForceRebuildCatalog=*/false);
	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleRefreshAccountClicked()
{
	UEGA_AgyCliBackendModule* Backend = BackendWeak.Get();
	if (!IsValid(Backend) && OnEnsureAgyBackend.IsBound())
	{
		Backend = OnEnsureAgyBackend.Execute();
		BackendWeak = Backend;
	}
	if (IsValid(Backend))
	{
		Backend->RestartPersistentAcpServerAsync();
		Prefs.bAgyUsePersistentAcp = true;
		LastRenderedCatalogSignature.Reset();
		if (PersistentAcpCheckBox.IsValid()) PersistentAcpCheckBox->SetIsChecked(ECheckBoxState::Checked);
		if (AgyAccountBadgeText.IsValid())
		{
			AgyAccountBadgeText->SetText(FText::FromString(TEXT("当前登录账号: 正在重启常驻 ACP 并读取最新登录账号与模型...")));
			AgyAccountBadgeText->SetColorAndOpacity(EGA_LaunchSettingsUIInternal::ColorAccentWarn());
		}
		SetFeedbackBanner(
			TEXT("已重启常驻 agy acp 并重新拉取当前登录账号与可用模型列表（约 1~3 秒自动刷新）..."),
			EGA_LaunchSettingsUIInternal::ColorAccentWarn());
	}
	else
	{
		SetFeedbackBanner(
			TEXT("无法初始化本地 agy CLI 后端，请检查本机 agy.exe 安装。"),
			EGA_LaunchSettingsUIInternal::ColorAccentErr());
	}
	RefreshFromBackend(/*bForceRebuildCatalog=*/true);
	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleCleanupClicked()
{
	int32 Count = 0;
	if (UEGA_AgyCliBackendModule* Backend = BackendWeak.Get())
	{
		Count = Backend->FlushTrackedEphemeralConversationsCleanup();
	}
	SetFeedbackBanner(
		FString::Printf(TEXT("已冲刷清理 %d 条临时 AGY 会话。"), Count),
		EGA_LaunchSettingsUIInternal::ColorAccentOk());
	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleOpenPromptLogsClicked()
{
	FEGA_PromptInspectorRecorder& Recorder = FEGA_PromptInspectorRecorder::Get();
	Recorder.OpenPromptInspectorFolderInOS();
	SetFeedbackBanner(
		FString::Printf(TEXT("已打开本地 Prompt 镜像目录：%s（编辑器菜单 Tools -> EGA Prompt & Session Inspector 可实时查看）"), *Recorder.GetPromptInspectorDirectory()),
		EGA_LaunchSettingsUIInternal::ColorAccentOk());
	return FReply::Handled();
}

FReply SEGA_AgyCliSettingsOverlay::HandleCloseClicked()
{
	const TSharedRef<SWidget> SelfKeepAlive = AsShared();
	OnRequestClose.ExecuteIfBound();
	return FReply::Handled();
}
