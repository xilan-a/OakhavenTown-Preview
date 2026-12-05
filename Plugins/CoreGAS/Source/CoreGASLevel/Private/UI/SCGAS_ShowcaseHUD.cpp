// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "UI/SCGAS_ShowcaseHUD.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Styling/CoreStyle.h"
#include "Styling/AppStyle.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Engine/Font.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Types/CGAS_Tags.h"
#include "Solvers/CGAS_AttributeLibrary.h"
#include "Ports/CGAS_AttributeSourceInterface.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Components/SGAS_NPCComponent.h"
#include "Utils/CGAS_ShowcaseFontUtils.h"
#include "Framework/CGAS_ShowcasePlayerController.h"
#include "Actors/CGAS_ShowcaseLevelArchitect.h"
#include "Actors/CGAS_ShowcaseDummy.h"
#include "UI/SCGAS_ShowcaseConsoleUI.h"

static FSlateFontInfo GetHudFont(int32 Size = 10, bool bBold = false)
{
	const int32 BoostedSize = Size + 3;
	UFont* ChFont = FCGAS_ShowcaseFontUtils::GetChineseFont();
	if (ChFont) return FSlateFontInfo(ChFont, BoostedSize);
	return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", BoostedSize);
}

void SCGAS_ShowcaseHUD::Construct(const FArguments& InArgs)
{
	OwnerPC = InArgs._PlayerController;

	ChildSlot
	[
		SNew(SOverlay)

		// 1. 顶部全局遥测横幅 (Top Telemetry Bar)
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Top)
		[
			SNew(SBorder)
			.BorderBackgroundColor(FLinearColor(0.02f, 0.05f, 0.12f, 0.88f))
			.Padding(FMargin(16.f, 8.f))
			[
				SNew(STextBlock)
				.Font(GetHudFont(11, true))
				.ColorAndOpacity(FLinearColor(0.2f, 0.9f, 1.0f))
				.Text(this, &SCGAS_ShowcaseHUD::GetTopTelemetryText)
			]
		]

		// 2. 屏幕准星与交互悬浮提示
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Font(GetHudFont(14, true))
				.ColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, 0.75f))
				.Text(FText::FromString(TEXT("⊕")))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.f, 8.f, 0.f, 0.f))
			[
				SNew(SBorder)
				.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.75f))
				.Visibility(this, &SCGAS_ShowcaseHUD::GetCrosshairHintVisibility)
				.Padding(FMargin(12.f, 5.f))
				[
					SNew(STextBlock)
					.Font(GetHudFont(11, true))
					.ColorAndOpacity(FLinearColor(1.0f, 0.88f, 0.25f))
					.Text(this, &SCGAS_ShowcaseHUD::GetCrosshairHintText)
				]
			]
		]

		// 3. 屏幕底部中央：常驻操作快捷键指南 (Permanent Key Guide)
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Bottom)
		.Padding(FMargin(0.f, 0.f, 0.f, 16.f))
		[
			SNew(SBorder)
			.BorderBackgroundColor(FLinearColor(0.02f, 0.04f, 0.09f, 0.90f))
			.Padding(FMargin(16.f, 6.f))
			[
				SNew(STextBlock)
				.Font(GetHudFont(10, true))
				.ColorAndOpacity(FLinearColor(0.85f, 0.95f, 1.0f))
				.Text(FText::FromString(TEXT("⚡ [Tab]控制台 | [0~8]切展区 | [左键/E]交互射击 | [右键]冲击波 | [Q]治疗 | [Shift]冲刺 | [R]24项QA | [空格]跳跃")))
			]
		]

		// 3.5 左上角常驻：当前展区【一步一步怎么做】实操任务单 (Walkthrough Guide)
		+ SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Top)
		.Padding(FMargin(20.f, 52.f, 0.f, 0.f))
		[
			SNew(SBox)
			.WidthOverride(480.f)
			.MaxDesiredHeight(220.f)
			.Visibility(this, &SCGAS_ShowcaseHUD::GetWalkthroughVisibility)
			[
				SNew(SBorder)
				.BorderBackgroundColor(FLinearColor(0.015f, 0.04f, 0.10f, 0.92f))
				.Padding(FMargin(14.f, 12.f))
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.f, 0.f, 0.f, 6.f))
						[
							SNew(STextBlock)
							.Font(GetHudFont(12, true))
							.ColorAndOpacity(FLinearColor(0.2f, 0.95f, 1.0f))
							.Text(FText::FromString(TEXT("📋 【当前展区实操步骤与预期结果指南】")))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
						[
							SNew(STextBlock)
							.Font(GetHudFont(10, false))
							.ColorAndOpacity(FLinearColor(0.92f, 0.96f, 1.0f))
							.AutoWrapText(true)
							.Text(this, &SCGAS_ShowcaseHUD::GetActiveZoneWalkthroughText)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.f, 2.f, 0.f, 0.f))
						[
							SNew(SBorder)
							.BorderBackgroundColor(FLinearColor(0.04f, 0.16f, 0.08f, 0.95f))
							.Padding(FMargin(10.f, 6.f))
							[
								SNew(STextBlock)
								.Font(GetHudFont(10, true))
								.ColorAndOpacity(FLinearColor(0.4f, 1.0f, 0.5f))
								.AutoWrapText(true)
								.Text(this, &SCGAS_ShowcaseHUD::GetLatestActionFeedbackText)
							]
						]
					]
				]
			]
		]

		// 4. 左下角玩家自身状态面板
		+ SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Bottom)
		.Padding(FMargin(24.f, 24.f))
		[
			SNew(SBorder)
			.BorderBackgroundColor(FLinearColor(0.04f, 0.08f, 0.16f, 0.88f))
			.Padding(FMargin(14.f, 10.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Font(GetHudFont(11, true))
					.ColorAndOpacity(FLinearColor(0.3f, 1.0f, 0.5f))
					.Text(this, &SCGAS_ShowcaseHUD::GetPlayerStatusText)
				]
			]
		]

		// 5. 右侧多态属性检视面板 (Polymorphic Attribute Inspector)
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		.Padding(FMargin(24.f, 0.f))
		[
			SNew(SBox)
			.WidthOverride(380.f)
			.Visibility(this, &SCGAS_ShowcaseHUD::GetInspectedPanelVisibility)
			[
				SNew(SBorder)
				.BorderBackgroundColor(FLinearColor(0.03f, 0.06f, 0.12f, 0.92f))
				.Padding(FMargin(14.f, 12.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Font(GetHudFont(12, true))
						.ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.3f))
						.Text(FText::FromString(TEXT("【目标多态属性检视器】")))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.f, 8.f, 0.f, 0.f))
					[
						SNew(STextBlock)
						.Font(GetHudFont(10, false))
						.ColorAndOpacity(FLinearColor::White)
						.Text(this, &SCGAS_ShowcaseHUD::GetInspectedTargetText)
					]
				]
			]
		]

		// 6. QA 自动化巡检结果弹窗面板 (可由按键 R 或操作台调出)
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(750.f)
			.HeightOverride(520.f)
			.Visibility(this, &SCGAS_ShowcaseHUD::GetQAReportVisibility)
			[
				SNew(SBorder)
				.BorderBackgroundColor(FLinearColor(0.02f, 0.04f, 0.08f, 0.95f))
				.Padding(FMargin(16.f, 14.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						[
							SNew(STextBlock)
							.Font(GetHudFont(14, true))
							.ColorAndOpacity(FLinearColor(0.2f, 0.85f, 1.0f))
							.Text(FText::FromString(TEXT("CoreGAS 实机 24 项 QA 自动化测试实时报告")))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SButton)
							.OnClicked_Lambda([this]()
							{
								ToggleQAReport();
								return FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Font(GetHudFont(10, true))
								.Text(FText::FromString(TEXT(" [关闭] ")))
							]
						]
					]
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					.Padding(FMargin(0.f, 10.f, 0.f, 0.f))
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SAssignNew(QAListBox, SVerticalBox)
						]
					]
				]
			]
		]
	];
}

void SCGAS_ShowcaseHUD::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
}

void SCGAS_ShowcaseHUD::SetInspectedActor(AActor* InActor)
{
	InspectedActor = InActor;
}

void SCGAS_ShowcaseHUD::ToggleQAReport()
{
	bShowQAReport = !bShowQAReport;
}

void SCGAS_ShowcaseHUD::SetCrosshairHint(const FText& InHintText)
{
	CrosshairHintText = InHintText;
}

void SCGAS_ShowcaseHUD::SetQAResults(const TArray<FCGAS_QATestRecord>& InRecords, bool bAutoShow)
{
	QARecords = InRecords;
	if (bAutoShow) bShowQAReport = true;

	if (!QAListBox.IsValid()) return;
	QAListBox->ClearChildren();

	for (const FCGAS_QATestRecord& Record : QARecords)
	{
		const FLinearColor StatusColor = Record.bPassed ?
			FLinearColor(0.2f, 0.9f, 0.3f) :
			(Record.bIsKnownEngineOrPluginBug ? FLinearColor(1.0f, 0.25f, 0.25f) : FLinearColor(0.95f, 0.5f, 0.1f));

		const FString StatusText = Record.bPassed ? TEXT("[ 通过 ]") :
			(Record.bIsKnownEngineOrPluginBug ? TEXT("[ 审计缺陷 ]") : TEXT("[ 失败 ]"));

		QAListBox->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.f, 3.f))
		[
			SNew(SBorder)
			.BorderBackgroundColor(FLinearColor(0.06f, 0.09f, 0.14f, 0.7f))
			.Padding(FMargin(8.f, 6.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(STextBlock)
						.Font(GetHudFont(10, true))
						.ColorAndOpacity(StatusColor)
						.Text(FText::FromString(StatusText))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(8.f, 0.f, 0.f, 0.f))
					[
						SNew(STextBlock)
						.Font(GetHudFont(10, true))
						.ColorAndOpacity(FLinearColor(0.4f, 0.8f, 1.0f))
						.Text(FText::FromString(FString::Printf(TEXT("%s | %s: %s"), *Record.TestId, *Record.ZoneName, *Record.Title)))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.f, 3.f, 0.f, 0.f))
				[
					SNew(STextBlock)
					.Font(GetHudFont(9, false))
					.ColorAndOpacity(FLinearColor(0.8f, 0.85f, 0.9f))
					.Text(FText::FromString(FString::Printf(TEXT("预期: %s\n实测: %s"), *Record.ExpectedDesc, *Record.ActualDesc)))
				]
			]
		];
	}
}

FText SCGAS_ShowcaseHUD::GetTopTelemetryText() const
{
	UWorld* World = OwnerPC.IsValid() ? OwnerPC->GetWorld() : nullptr;
	if (!World) return FText::FromString(TEXT("CoreGAS 演示实验室 | 就绪"));

	USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>();
	const float SimTime = SimSub ? SimSub->GetCurrentSimTime() : World->GetTimeSeconds();
	const float Dilation = SimSub ? SimSub->GetTimeDilation() : 1.0f;
	const int32 RegisteredNPCs = SimSub ? SimSub->GetRegisteredComponentCount() : 0;
	const int32 ScheduledEvents = SimSub ? SimSub->GetScheduledEventCount() : 0;
	const float TickMs = SimSub ? SimSub->GetLastFrameSimulationTimeMs() : 0.0f;

	return FText::FromString(FString::Printf(
		TEXT("【CoreGAS 演示总控】模拟时钟: %.2f秒 | 时间流速: %.1fx | 活跃NPC: %d | 待唤醒事件: %d | 切片耗时: %.3f ms"),
		SimTime, Dilation, RegisteredNPCs, ScheduledEvents, TickMs
	));
}

FText SCGAS_ShowcaseHUD::GetPlayerStatusText() const
{
	APlayerController* PC = OwnerPC.Get();
	if (!PC) return FText::GetEmpty();

	APawn* Pawn = PC->GetPawn();
	if (!Pawn) return FText::FromString(TEXT("玩家: 未生成角色"));

	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
	if (!ASC) return FText::FromString(TEXT("玩家: 无 ASC"));

	float Health = 0.f, MaxHealth = 100.f, Shield = 0.f, MaxShield = 0.f, Stamina = 0.f, MaxStamina = 100.f;
	if (const UCGAS_VitalSet* Vital = ASC->GetSet<UCGAS_VitalSet>())
	{
		Health = Vital->GetHealth();
		MaxHealth = Vital->GetMaxHealth();
		Shield = Vital->GetShield();
		MaxShield = Vital->GetMaxShield();
	}
	if (const UCGAS_ResourceSet* Res = ASC->GetSet<UCGAS_ResourceSet>())
	{
		Stamina = Res->GetStamina();
		MaxStamina = Res->GetMaxStamina();
	}

	return FText::FromString(FString::Printf(
		TEXT("玩家状态: 生命 [%.0f / %.0f]  护盾 [%.0f / %.0f]  耐力 [%.0f / %.0f]"),
		Health, MaxHealth, Shield, MaxShield, Stamina, MaxStamina
	));
}

FText SCGAS_ShowcaseHUD::GetInspectedTargetText() const
{
	AActor* Target = InspectedActor.Get();
	if (!Target) return FText::FromString(TEXT("未锁定检视目标 (将准星对准假人并按 F 锁定)"));

	FString OutStr = FString::Printf(TEXT("目标: %s\n类: %s\n\n"), *Target->GetName(), *Target->GetClass()->GetName());

	TScriptInterface<ICGAS_AttributeSource> SourceInterface = UCGAS_AttributeLibrary::FindAttributeSource(Target);
	ICGAS_AttributeSource* Source = SourceInterface.GetInterface();
	if (Source)
	{
		float Health = 0.f, MaxHealth = 0.f, Shield = 0.f, Armor = 0.f, MoveSpeed = 0.f;

		Source->GetAttributeValue(CGAS_Tags::Attribute::Vital::Health, Health);
		Source->GetAttributeValue(CGAS_Tags::Attribute::Vital::MaxHealth, MaxHealth);
		Source->GetAttributeValue(CGAS_Tags::Attribute::Vital::Shield, Shield);
		Source->GetAttributeValue(CGAS_Tags::Attribute::Combat::Armor, Armor);
		Source->GetAttributeValue(CGAS_Tags::Attribute::Movement::MoveSpeed, MoveSpeed);

		OutStr += FString::Printf(TEXT("生命: %.1f / %.1f\n护盾: %.1f\n护甲: %.1f\n移速: %.0f\n"),
			Health, MaxHealth, Shield, Armor, MoveSpeed);

		FString ActiveStates;
		if (Source->HasStateTag(CGAS_Tags::State::Dead)) ActiveStates += TEXT(" [💀 已死亡]");
		if (Source->HasStateTag(CGAS_Tags::State::Invincible)) ActiveStates += TEXT(" [🛡️ 无敌]");
		if (Source->HasStateTag(CGAS_Tags::Sim::State::Hungry)) ActiveStates += TEXT(" [🍖 饥饿]");
		if (!ActiveStates.IsEmpty())
		{
			OutStr += FString::Printf(TEXT("状态标签:%s\n"), *ActiveStates);
		}
		OutStr += TEXT("\n");
	}

	if (USGAS_NPCComponent* NPCComp = Target->FindComponentByClass<USGAS_NPCComponent>())
	{
		ESGAS_SimLOD DisplayLOD = NPCComp->GetSimLOD();
		if (const ACGAS_ShowcaseDummy* Dummy = Cast<ACGAS_ShowcaseDummy>(Target))
		{
			if (!Dummy->HasAuthority()) DisplayLOD = Dummy->CurrentLOD;
		}
		OutStr += FString::Printf(TEXT("SimGAS轻量模拟:\n饱食: %d | 活力: %d | 心情: %d\n掩码: 0x%016llX\nLOD等级: %s"),
			NPCComp->GetStat(ESGAS_Stat::Hunger),
			NPCComp->GetStat(ESGAS_Stat::Energy),
			NPCComp->GetStat(ESGAS_Stat::Mood),
			NPCComp->GetTagMask().Bits,
			(DisplayLOD == ESGAS_SimLOD::LOD0_Near) ? TEXT("LOD0 (近景 1Hz)") :
			((DisplayLOD == ESGAS_SimLOD::LOD1_Mid) ? TEXT("LOD1 (中景 1/3Hz)") : TEXT("LOD2 (远景 0Hz休眠)")));
	}

	return FText::FromString(OutStr);
}

FText SCGAS_ShowcaseHUD::GetCrosshairHintText() const
{
	return CrosshairHintText;
}

EVisibility SCGAS_ShowcaseHUD::GetCrosshairHintVisibility() const
{
	return CrosshairHintText.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
}

EVisibility SCGAS_ShowcaseHUD::GetQAReportVisibility() const
{
	return bShowQAReport ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SCGAS_ShowcaseHUD::GetInspectedPanelVisibility() const
{
	return InspectedActor.IsValid() ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SCGAS_ShowcaseHUD::GetWalkthroughVisibility() const
{
	if (const ACGAS_ShowcasePlayerController* ShowcasePC = Cast<ACGAS_ShowcasePlayerController>(OwnerPC.Get()))
	{
		if (ShowcasePC->IsConsoleUIOpen()) return EVisibility::Collapsed;
	}
	return EVisibility::Visible;
}

FText SCGAS_ShowcaseHUD::GetActiveZoneWalkthroughText() const
{
	int32 ZoneIdx = 0;
	if (const ACGAS_ShowcasePlayerController* ShowcasePC = Cast<ACGAS_ShowcasePlayerController>(OwnerPC.Get()))
	{
		ZoneIdx = ShowcasePC->GetCurrentZoneIndex();
	}

	FString WhoStr, ActionStr, ObserveStr;
	SCGAS_ShowcaseConsoleUI::GetZoneGuideInfo(ZoneIdx, WhoStr, ActionStr, ObserveStr);

	return FText::FromString(FString::Printf(
		TEXT("📍 Zone %d  ([0~8]切展区 | [Tab]打开控制台)\n"
			"▶ 操作: %s\n"
			"✅ 预期: %s"),
		ZoneIdx, *ActionStr, *ObserveStr));
}

FText SCGAS_ShowcaseHUD::GetLatestActionFeedbackText() const
{
	if (ACGAS_ShowcasePlayerController* ShowcasePC = Cast<ACGAS_ShowcasePlayerController>(OwnerPC.Get()))
	{
		if (ACGAS_ShowcaseLevelArchitect* Arch = ShowcasePC->GetShowcaseArchitect())
		{
			return FText::FromString(FString::Printf(TEXT("🔔 实测回显: %s"), *Arch->GetLastActionFeedback()));
		}
	}
	return FText::FromString(TEXT("🔔 实测回显: 尚未触发操作（请按 [Tab] 点击按钮，或对准前方操作台按钮按 [E/左键]）"));
}
