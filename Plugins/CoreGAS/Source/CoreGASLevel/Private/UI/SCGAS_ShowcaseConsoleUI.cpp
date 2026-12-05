// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "UI/SCGAS_ShowcaseConsoleUI.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Styling/CoreStyle.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

#include "Framework/CGAS_ShowcasePlayerController.h"
#include "Framework/CGAS_ShowcaseCharacter.h"
#include "Actors/CGAS_ShowcaseLevelArchitect.h"
#include "Actors/CGAS_ShowcaseDummy.h"
#include "Utils/CGAS_ShowcaseFontUtils.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"

static FSlateFontInfo GetConsoleFont(int32 Size = 10, bool bBold = false)
{
	const int32 BoostedSize = Size + 3;
	UFont* ChFont = FCGAS_ShowcaseFontUtils::GetChineseFont();
	if (ChFont) return FSlateFontInfo(ChFont, BoostedSize);
	return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", BoostedSize);
}

void SCGAS_ShowcaseConsoleUI::Construct(const FArguments& InArgs)
{
	OwnerPC = InArgs._PlayerController;

	ChildSlot
	[
		SNew(SOverlay)

		// 1. 全屏控制台主容器 (包含顶栏、左右抽屉与底栏)
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SVerticalBox)
			.Visibility(this, &SCGAS_ShowcaseConsoleUI::GetConsoleUIVisibility)

			// 顶栏 (Top Global Bar)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				BuildTopGlobalBar()
			]

			// 中间主体：左侧导航 + 中央透明视口 (60%~70%) + 右侧参数面板
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SHorizontalBox)

				// 左侧展区与机位导航抽屉 (Left Navigation Drawer)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					BuildLeftNavPanel()
				]

				// 中央实时透明 3D 视口 (Center Transparent Viewport)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(SSpacer)
				]

				// 右侧参数与操作面板 (Right Inspector Panel)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					BuildRightInspectorPanel()
				]
			]

			// 底栏：状态与说明 (Bottom Status Bar)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				BuildBottomStatusBar()
			]
		]

		// 2. 按住空格临时透视模式浮动提示 (Space Peek Banner)
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.f, 24.f, 0.f, 0.f))
		[
			SNew(SBorder)
			.BorderBackgroundColor(FLinearColor(0.02f, 0.05f, 0.12f, 0.90f))
			.Padding(FMargin(24.f, 10.f))
			.Visibility(this, &SCGAS_ShowcaseConsoleUI::GetSpacePeekBannerVisibility)
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(13, true))
				.ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.2f))
				.Text(FText::FromString(TEXT("【透视模式生效中】已临时隐藏控制台面板以观察 3D 场景 - 松开 [Space 空格键] 立即恢复")))
			]
		]
	];

	// [P2-36 Fix] 构造时仅初始化默认分页视图，不调用 SelectZone(0) 强制瞬移覆盖 PlayerStart
	ActiveZoneIndex = 0;
	bActiveZoneDummiesQueried = false;
	UpdateCachedActiveZoneDummies();
	RefreshInspectorPanel();

	// 监听建筑师操作执行与 QA 结果同步广播
	if (ACGAS_ShowcaseLevelArchitect* Arch = GetArchitect())
	{
		Arch->OnShowcaseActionExecuted.AddSP(this, &SCGAS_ShowcaseConsoleUI::OnArchitectActionExecuted);
		Arch->OnShowcaseQARecordsUpdated.AddSP(this, &SCGAS_ShowcaseConsoleUI::OnArchitectQARecordsUpdated);
	}
}

void SCGAS_ShowcaseConsoleUI::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	if (!CachedArchitect.IsValid())
	{
		if (ACGAS_ShowcaseLevelArchitect* Arch = GetArchitect())
		{
			if (!Arch->OnShowcaseActionExecuted.IsBoundToObject(this))
			{
				Arch->OnShowcaseActionExecuted.AddSP(this, &SCGAS_ShowcaseConsoleUI::OnArchitectActionExecuted);
			}
			if (!Arch->OnShowcaseQARecordsUpdated.IsBoundToObject(this))
			{
				Arch->OnShowcaseQARecordsUpdated.AddSP(this, &SCGAS_ShowcaseConsoleUI::OnArchitectQARecordsUpdated);
			}
		}
	}
}

FReply SCGAS_ShowcaseConsoleUI::OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();

	// 空格键预览按压：即使焦点位于内部子按钮，也能优先开启临时透视
	if (Key == EKeys::SpaceBar)
	{
		bSpacePeek = true;
		return FReply::Handled();
	}

	// Tab / Esc / Tilde 键预览拦截：防止 Slate 焦点导航消耗 Tab 键，确保顺畅关闭控制台
	if (Key == EKeys::Tab || Key == EKeys::Escape || Key == EKeys::Tilde)
	{
		if (OwnerPC.IsValid()) OwnerPC->HideConsoleUI();
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

FReply SCGAS_ShowcaseConsoleUI::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();

	if (Key == EKeys::SpaceBar)
	{
		bSpacePeek = true;
		return FReply::Handled();
	}

	if (Key == EKeys::Tab || Key == EKeys::Escape || Key == EKeys::Tilde)
	{
		if (OwnerPC.IsValid()) OwnerPC->HideConsoleUI();
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

FReply SCGAS_ShowcaseConsoleUI::OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::SpaceBar)
	{
		bSpacePeek = false;
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

void SCGAS_ShowcaseConsoleUI::OnFocusLost(const FFocusEvent& InFocusEvent)
{
	bSpacePeek = false;
	SCompoundWidget::OnFocusLost(InFocusEvent);
}

void SCGAS_ShowcaseConsoleUI::ResetPeekState()
{
	bSpacePeek = false;
}

void SCGAS_ShowcaseConsoleUI::SelectZone(int32 ZoneIndex)
{
	ActiveZoneIndex = ZoneIndex;
	bActiveZoneDummiesQueried = false;

	// 若勾选联动摄像机机位，则自动传送玩家至该展区最佳视角 (0..8)
	if (bSyncCameraOnSelect && OwnerPC.IsValid() && ZoneIndex >= 0 && ZoneIndex <= 8)
	{
		OwnerPC->TeleportToZone(ZoneIndex);
	}

	UpdateCachedActiveZoneDummies();
	RefreshInspectorPanel();
}

void SCGAS_ShowcaseConsoleUI::GetZoneGuideInfo(int32 ZoneIdx, FString& OutWho, FString& OutAction, FString& OutObserve)
{
	switch (ZoneIdx)
	{
	case 0:
		OutWho = TEXT("中央大厅：全局时钟与 24 项自动化测试中枢。");
		OutAction = TEXT("按 [1~7] 切展区，或点下方【运行 24 项 QA 测试】。");
		OutObserve = TEXT("正前方大屏与右侧面板实时输出 24 项测试结果。");
		break;
	case 1:
		OutWho = TEXT("2A(固定Keep)、2B(等比KeepRatio)、2C(补差FillDelta)、3号(移速)。");
		OutAction = TEXT("点【①上限翻倍(100->200)】和【④移速->900】。");
		OutObserve = TEXT("2A血量保持50，2B涨到100，2C涨到150；3号移速同步变900。");
		break;
	case 2:
		OutWho = TEXT("前排主受试体(100血+50盾)；后排重甲(0.5x)、破甲(-50甲=2x)、无敌兵。");
		OutAction = TEXT("依次点【①打30伤害】->【②打40伤害】，或左键射击后排破甲兵。");
		OutObserve = TEXT("①扣30盾不掉血；②碎20盾再扣20血；左键打破甲兵1枪扣50血(2倍)！");
		break;
	case 3:
		OutWho = TEXT("1号近靶(6m合法)、2号隔墙靶(墙后)、3号超远靶(22m超射程)。");
		OutAction = TEXT("点【②打1号近靶】、【③发穿墙/超距包】，按 [Q] 键治疗回血。");
		OutObserve = TEXT("1号合法扣25血(按Q回满)；2号和3号伪造包被服务端拦截不掉血。");
		break;
	case 4:
		OutWho = TEXT("3号村民测试 50~60 防抖死区；4号村民测试休眠20秒衰减结清。");
		OutAction = TEXT("依次点【①设45】->【②设55(死区)】->【③设65】；再点【④休眠结清】。");
		OutObserve = TEXT("45变饥饿 -> 升到55保持饥饿不闪 -> 升到65解除饥饿；4号先扣40衰减再扣15变45。");
		break;
	case 5:
		OutWho = TEXT("1号卫兵(80/100血=80%)、2号换职测试员、3号无血量平民。");
		OutAction = TEXT("点【①1号卫兵晋升/降级】、【②2号切换职业】、【③3号安全晋升】。");
		OutObserve = TEXT("1号晋升后精准保留 80/100 血；2号在农夫/哨兵间切换；3号获100兜底满血。");
		break;
	case 6:
		OutWho = TEXT("1号带+50临时Buff(125/150血)；2号旧版存档源(饱食35)；3号读档目标(饱食100)。");
		OutAction = TEXT("点【①1号纯净存档还原】，再点【③将2号存档读入3号】。");
		OutObserve = TEXT("1号剥离+50临时Buff还原为75血；3号饱食从100瞬间变为35并挂上饥饿标签！");
		break;
	case 7:
		OutWho = TEXT("左前对比整数vs平滑外推；右前8m/16m/29m三假人演示 LOD0/LOD1/LOD2。");
		OutAction = TEXT("观察假人头顶LOD与小数推演，或点【①生成100/500 NPC】->【④随机销毁20%】。");
		OutObserve = TEXT("走近远景假人可看它从💤LOD2变🟢LOD0；对比员B饱食度以两位小数60FPS丝滑下降。");
		break;
	case 8:
		OutWho = TEXT("CoreGAS 全量 24 项实机自动化回归测试引擎与巡检大屏。");
		OutAction = TEXT("点击下方【⭐ 运行 24 项实机 QA 自动化测试】按钮开始全面自动化巡检。");
		OutObserve = TEXT("绿色 [PASS] 代表实测值与预期完全吻合，黄色 [KNOWN BUG] 代表成功捕获已知审计边界问题。");
		break;
	default:
		OutWho = TEXT("当前展区技术演示与实时参数验证");
		OutAction = TEXT("点击下方操作按钮或在场景中与对应假人交互");
		OutObserve = TEXT("右侧遥测数据流与场景内 3D 浮空看板数据变化");
		break;
	}
}

void SCGAS_ShowcaseConsoleUI::RefreshInspectorPanel()
{
	if (!InspectorScrollBox.IsValid()) return;
	InspectorScrollBox->ClearChildren();
	bSpacePeek = false;

	TSharedRef<SVerticalBox> Container = SNew(SVerticalBox);
	InspectorScrollBox->AddSlot()
	[
		Container
	];

	FString WhoStr, ActionStr, ObserveStr;
	GetZoneGuideInfo(ActiveZoneIndex, WhoStr, ActionStr, ObserveStr);

	Container->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.f, 0.f, 0.f, 10.f))
	[
		SNew(SBorder)
		.BorderBackgroundColor(FLinearColor(0.04f, 0.12f, 0.22f, 0.95f))
		.Padding(FMargin(12.f, 8.f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(11, true))
				.ColorAndOpacity(FLinearColor(0.3f, 0.9f, 1.0f))
				.Text(FText::FromString(TEXT("【展区体验指南 · 3步上手】")))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 2.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(10, false))
				.ColorAndOpacity(FLinearColor(0.85f, 0.9f, 0.95f))
				.AutoWrapText(true)
				.Text(FText::FromString(FString::Printf(TEXT("👀 【受试目标】%s"), *WhoStr)))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 2.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(10, false))
				.ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.3f))
				.AutoWrapText(true)
				.Text(FText::FromString(FString::Printf(TEXT("🎮 【建议操作】%s"), *ActionStr)))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 2.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(10, false))
				.ColorAndOpacity(FLinearColor(0.4f, 1.0f, 0.5f))
				.AutoWrapText(true)
				.Text(FText::FromString(FString::Printf(TEXT("✅ 【预期效果】%s"), *ObserveStr)))
			]
		]
	];

	if (ActiveZoneIndex >= 1 && ActiveZoneIndex <= 7)
	{
		if (CachedActiveZoneDummies.IsEmpty()) UpdateCachedActiveZoneDummies();
		Container->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.f, 0.f, 0.f, 10.f))
		[
			BuildLiveZoneTelemetryCard()
		];
	}

	switch (ActiveZoneIndex)
	{
	case 0: BuildZone0Inspector(Container); break;
	case 1: BuildZone1Inspector(Container); break;
	case 2: BuildZone2Inspector(Container); break;
	case 3: BuildZone3Inspector(Container); break;
	case 4: BuildZone4Inspector(Container); break;
	case 5: BuildZone5Inspector(Container); break;
	case 6: BuildZone6Inspector(Container); break;
	case 7: BuildZone7Inspector(Container); break;
	case 8: BuildQAReportInspector(Container); break;
	default: break;
	}
}

void SCGAS_ShowcaseConsoleUI::SetActionFeedback(const FString& InFeedback)
{
	CurrentActionLog = InFeedback;
}

void SCGAS_ShowcaseConsoleUI::OnArchitectActionExecuted(const FString& Title, const FString& Details)
{
	SetActionFeedback(FString::Printf(TEXT("【%s】%s"), *Title, *Details));
}

void SCGAS_ShowcaseConsoleUI::OnArchitectQARecordsUpdated(const TArray<FCGAS_QATestRecord>& InRecords)
{
	(void)InRecords;
	if (ActiveZoneIndex == 8)
	{
		RefreshInspectorPanel();
	}
}

void SCGAS_ShowcaseConsoleUI::UpdateCachedActiveZoneDummies()
{
	CachedActiveZoneDummies.Reset();
	bActiveZoneDummiesQueried = true;
	if (!OwnerPC.IsValid() || !OwnerPC->GetWorld()) return;
	if (ActiveZoneIndex < 1 || ActiveZoneIndex > 7) return;

	const FString ZonePrefix = FString::Printf(TEXT("Dummy%d"), ActiveZoneIndex);
	TArray<AActor*> FoundDummies;
	UGameplayStatics::GetAllActorsOfClass(OwnerPC->GetWorld(), ACGAS_ShowcaseDummy::StaticClass(), FoundDummies);
	for (AActor* Act : FoundDummies)
	{
		if (ACGAS_ShowcaseDummy* Dummy = Cast<ACGAS_ShowcaseDummy>(Act))
		{
			const bool bMatchReplicatedTag = Dummy->DummyZoneTag.ToString().StartsWith(ZonePrefix);
			bool bMatchActorTag = false;
			for (const FName& DummyTag : Dummy->Tags)
			{
				if (DummyTag.ToString().StartsWith(ZonePrefix))
				{
					bMatchActorTag = true;
					break;
				}
			}
			if (bMatchReplicatedTag || bMatchActorTag)
			{
				CachedActiveZoneDummies.Add(Dummy);
			}
		}
	}
}

FText SCGAS_ShowcaseConsoleUI::GetActiveZoneLiveTelemetryText() const
{
	if (!OwnerPC.IsValid() || !OwnerPC->GetWorld()) return FText::GetEmpty();

	// [P2-36 Fix] 无假人展区不再每帧全图 GetAllActorsOfClass 扫描
	if (ActiveZoneIndex >= 1 && ActiveZoneIndex <= 7 && !bActiveZoneDummiesQueried)
	{
		const_cast<SCGAS_ShowcaseConsoleUI*>(this)->UpdateCachedActiveZoneDummies();
	}

	FString Combined;
	for (const TWeakObjectPtr<ACGAS_ShowcaseDummy>& DummyPtr : CachedActiveZoneDummies)
	{
		if (ACGAS_ShowcaseDummy* Dummy = DummyPtr.Get())
		{
			if (!Combined.IsEmpty()) Combined += TEXT("\n----------------------------------------\n");
			Combined += Dummy->BuildTelemetryString().TrimEnd();
		}
	}

	if (Combined.IsEmpty())
	{
		return FText::FromString(TEXT("当前分页为全局控制/报告视图（切换至 Zone 1~7 可在此实时监控对应展区受试体数据）"));
	}
	return FText::FromString(Combined);
}

TSharedRef<SWidget> SCGAS_ShowcaseConsoleUI::BuildLiveZoneTelemetryCard()
{
	return SNew(SBorder)
		.BorderBackgroundColor(FLinearColor(0.01f, 0.025f, 0.055f, 0.95f))
		.Padding(FMargin(10.f, 8.f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(9, true))
				.ColorAndOpacity(FLinearColor(0.3f, 1.0f, 0.6f))
				.Text(FText::FromString(TEXT("📊 【本展区受试体实时遥测监控 (60FPS 同步)】")))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(8, false))
				.ColorAndOpacity(FLinearColor(0.88f, 0.94f, 1.0f))
				.Text(this, &SCGAS_ShowcaseConsoleUI::GetActiveZoneLiveTelemetryText)
			]
		];
}

EVisibility SCGAS_ShowcaseConsoleUI::GetConsoleUIVisibility() const
{
	return bSpacePeek ? EVisibility::Hidden : EVisibility::Visible;
}

EVisibility SCGAS_ShowcaseConsoleUI::GetSpacePeekBannerVisibility() const
{
	return bSpacePeek ? EVisibility::Visible : EVisibility::Collapsed;
}

void SCGAS_ShowcaseConsoleUI::ExecuteShowcaseCommand(FName CommandId, float Param)
{
	if (!OwnerPC.IsValid()) return;
	// [P2-36 Fix] 统一走 Validate + 标准 Server RPC 入口，不再绕过 _Validate 直调 _Implementation
	if (!OwnerPC->Server_ExecuteShowcaseCommand_Validate(CommandId, Param)) return;
	OwnerPC->Server_ExecuteShowcaseCommand(CommandId, Param);
}

ACGAS_ShowcaseLevelArchitect* SCGAS_ShowcaseConsoleUI::GetArchitect() const
{
	if (CachedArchitect.IsValid()) return CachedArchitect.Get();
	if (OwnerPC.IsValid())
	{
		CachedArchitect = OwnerPC->GetShowcaseArchitect();
		return CachedArchitect.Get();
	}
	return nullptr;
}

FText SCGAS_ShowcaseConsoleUI::GetTopTelemetryText() const
{
	float Fps = 0.f;
	float Ms = 0.f;
	if (GEngine)
	{
		const float Delta = FApp::GetDeltaTime();
		Fps = (Delta > 0.0001f) ? (1.0f / Delta) : 60.0f;
		Ms = Delta * 1000.0f;
	}

	FString SimStateStr = TEXT("未加载");
	if (OwnerPC.IsValid() && OwnerPC->GetWorld())
	{
		if (USGAS_SimulationSubsystem* Sim = OwnerPC->GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			SimStateStr = FString::Printf(TEXT("SimTime: %.1fs | 流速: %.1fx (%s) | 活跃NPC: %d | 待唤醒事件: %d"),
				Sim->GetCurrentSimTime(),
				Sim->GetTimeDilation(),
				Sim->IsPaused() ? TEXT("已暂停") : TEXT("运行中"),
				Sim->GetRegisteredComponentCount(),
				Sim->GetScheduledEventCount());
		}
	}

	return FText::FromString(FString::Printf(TEXT("FPS: %.0f (%.1f ms)  |  %s"), Fps, Ms, *SimStateStr));
}

FText SCGAS_ShowcaseConsoleUI::GetActiveZoneTitle() const
{
	switch (ActiveZoneIndex)
	{
	case 0: return FText::FromString(TEXT("Zone 0: 中央总控与 QA 巡检大厅"));
	case 1: return FText::FromString(TEXT("Zone 1: 模块化属性集与上限缩放策略"));
	case 2: return FText::FromString(TEXT("Zone 2: 战斗伤害管线与生死闭环"));
	case 3: return FText::FromString(TEXT("Zone 3: 技能、Task 异步与反作弊"));
	case 4: return FText::FromString(TEXT("Zone 4: SimGAS 轻量模拟与迟滞防抖"));
	case 5: return FText::FromString(TEXT("Zone 5: 双后端动态晋升与 Schema V4"));
	case 6: return FText::FromString(TEXT("Zone 6: 跨后端持久化与自愈存档"));
	case 7: return FText::FromString(TEXT("Zone 7: 客户端平滑外推与高并发压测"));
	case 8: return FText::FromString(TEXT("⭐ 全量 24 项实机 QA 自动化回归报告"));
	default: return FText::FromString(TEXT("未知展区"));
	}
}

FText SCGAS_ShowcaseConsoleUI::GetActiveZoneSubtitle() const
{
	switch (ActiveZoneIndex)
	{
	case 0: return FText::FromString(TEXT("全局模拟时钟、昼夜流速、环境因子与 24 项巡检总控"));
	case 1: return FText::FromString(TEXT("Keep / KeepRatio / FillDelta 上限缩放三策略与 CMC 移速联动"));
	case 2: return FText::FromString(TEXT("护盾优先吸收、穿透扣血、暴击倍率、护甲减伤与生死事件"));
	case 3: return FText::FromString(TEXT("服务端 Trace 视野复核、超距伪造包拦截与升降阻挡墙"));
	case 4: return FText::FromString(TEXT("32 槽位超紧凑模拟、64-bit 原生位图标签与迟滞死区防抖"));
	case 5: return FText::FromString(TEXT("32 字节轻量 NPC 瞬时晋升 66Hz FullGAS 与缺省生命防暴毙"));
	case 6: return FText::FromString(TEXT("FullGAS 纯净 BaseValue 序列化与跨版本位图自愈重映射"));
	case 7: return FText::FromString(TEXT("60FPS 客户端平滑外推、三级 LOD 视距降频与混沌注销安全"));
	case 8: return FText::FromString(TEXT("端到端全量覆盖 24 项硬核实机断言，点击一键自动化执行"));
	default: return FText::GetEmpty();
	}
}

FText SCGAS_ShowcaseConsoleUI::GetActiveZoneDescription() const
{
	switch (ActiveZoneIndex)
	{
	case 0: return FText::FromString(TEXT("中央大厅是 CoreGAS 的全局调度中枢，可随时调整时间流速与模拟步进。"));
	case 1: return FText::FromString(TEXT("展示 VitalSet 属性集在 MaxHealth 改变时的三种自适应策略，以及 MovementSet 与 CMC 的实时双向绑定。"));
	case 2: return FText::FromString(TEXT("展示 ExecutionCalculation 伤害计算流程，护盾扣除优先，无敌免疫及生死事件分发。"));
	case 3: return FText::FromString(TEXT("演示服务端对客户端射击指令的权威射线追踪复核与反作弊边界判定。"));
	case 4: return FText::FromString(TEXT("展示纯 C++ 轻量级 SimGAS 核心，微秒级位运算匹配与属性阈值迟滞防抖。"));
	case 5: return FText::FromString(TEXT("展示生活体 NPC 按需动态挂载 ASC 与战斗技能，并在销毁时完整释放资源的晋升降级管线。"));
	case 6: return FText::FromString(TEXT("展示持久化系统，剔除临时 Buff 纯净保存 BaseValue，以及新老版本标签位图的自愈还原。"));
	case 7: return FText::FromString(TEXT("展示基于时间推导的高性能万人压测网格，结合视距 LOD 批处理与迭代中安全注销。"));
	case 8: return FText::FromString(TEXT("自动化巡检引擎执行 24 项实操断言，实时核验每个展台与底层计算的准确性。"));
	default: return FText::GetEmpty();
	}
}

FText SCGAS_ShowcaseConsoleUI::GetActionLogText() const
{
	return FText::FromString(FString::Printf(TEXT("[最新反馈] %s"), *CurrentActionLog));
}

FSlateColor SCGAS_ShowcaseConsoleUI::GetZoneTabColor(int32 ZoneIndex) const
{
	if (ActiveZoneIndex == ZoneIndex)
	{
		return FLinearColor(0.15f, 0.45f, 0.85f, 1.0f);
	}
	return FLinearColor(0.04f, 0.08f, 0.16f, 0.85f);
}

// ---------------------------------------------------------------------------
// 顶栏构建
// ---------------------------------------------------------------------------
TSharedRef<SWidget> SCGAS_ShowcaseConsoleUI::BuildTopGlobalBar()
{
	return SNew(SBorder)
	.BorderBackgroundColor(FLinearColor(0.012f, 0.024f, 0.055f, 0.96f))
	.Padding(FMargin(16.f, 8.f))
	[
		SNew(SHorizontalBox)

		// 标题 Logo
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Font(GetConsoleFont(13, true))
			.ColorAndOpacity(FLinearColor(0.2f, 0.9f, 1.0f))
			.Text(FText::FromString(TEXT("⚡ CoreGAS 演示关卡便携控制台")))
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(16.f, 0.f, 8.f, 0.f))
		[
			SNew(STextBlock)
			.Font(GetConsoleFont(9, false))
			.ColorAndOpacity(FLinearColor(0.7f, 0.8f, 0.9f))
			.Text(FText::FromString(TEXT("快捷预设:")))
		]

		// 预设按钮 1: 常速 1.0x
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(2.f, 0.f))
		[
			SNew(SButton)
			.OnClicked_Lambda([this]()
			{
				ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimDilation")), 1.0f);
				return FReply::Handled();
			})
			.ToolTipText(FText::FromString(TEXT("恢复 1.0x 标准流速并解除暂停")))
			[
				SNew(STextBlock).Font(GetConsoleFont(9, true)).Text(FText::FromString(TEXT("1.0x 常速"))).ColorAndOpacity(FLinearColor(0.3f, 1.0f, 0.5f))
			]
		]

		// 预设按钮 2: 高速 5.0x
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(2.f, 0.f))
		[
			SNew(SButton)
			.OnClicked_Lambda([this]()
			{
				ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimDilation")), 5.0f);
				return FReply::Handled();
			})
			.ToolTipText(FText::FromString(TEXT("加速模拟 5.0x 高速推导")))
			[
				SNew(STextBlock).Font(GetConsoleFont(9, true)).Text(FText::FromString(TEXT("5.0x 高速"))).ColorAndOpacity(FLinearColor(0.2f, 0.85f, 1.0f))
			]
		]

		// 预设按钮 3: 极速 20.0x
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(2.f, 0.f))
		[
			SNew(SButton)
			.OnClicked_Lambda([this]()
			{
				ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimDilation")), 20.0f);
				return FReply::Handled();
			})
			.ToolTipText(FText::FromString(TEXT("极速模拟 20.0x 极限推导")))
			[
				SNew(STextBlock).Font(GetConsoleFont(9, true)).Text(FText::FromString(TEXT("20.0x 极速"))).ColorAndOpacity(FLinearColor(1.0f, 0.7f, 0.2f))
			]
		]

		// 预设按钮 4: 暂停/恢复
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(2.f, 0.f))
		[
			SNew(SButton)
			.OnClicked_Lambda([this]()
			{
				ExecuteShowcaseCommand(FName(TEXT("Zone0_ToggleSimPause")));
				return FReply::Handled();
			})
			.ToolTipText(FText::FromString(TEXT("切换 SimGAS 全局时间暂停状态")))
			[
				SNew(STextBlock).Font(GetConsoleFont(9, true)).Text(FText::FromString(TEXT("暂停/恢复"))).ColorAndOpacity(FLinearColor(0.6f, 0.8f, 1.0f))
			]
		]

		// 预设按钮 5: 一键重置全场
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(8.f, 0.f, 2.f, 0.f))
		[
			SNew(SButton)
			.OnClicked_Lambda([this]()
			{
				ExecuteShowcaseCommand(FName(TEXT("ResetAllShowcaseEntities")));
				return FReply::Handled();
			})
			.ToolTipText(FText::FromString(TEXT("一键恢复所有受试假人默认生命/护盾/时钟，清理压测人群")))
			[
				SNew(STextBlock).Font(GetConsoleFont(9, true)).Text(FText::FromString(TEXT("重置全场"))).ColorAndOpacity(FLinearColor(1.0f, 0.4f, 0.3f))
			]
		]

		// 弹性占位
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			SNew(SSpacer)
		]

		// 按住空格提示
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.f, 0.f, 12.f, 0.f))
		[
			SNew(SBorder)
			.BorderBackgroundColor(FLinearColor(0.04f, 0.1f, 0.2f, 0.8f))
			.Padding(FMargin(8.f, 4.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(9, false))
				.ColorAndOpacity(FLinearColor(1.0f, 0.88f, 0.3f))
				.Text(FText::FromString(TEXT("[按住 Space 键临时透视场景]")))
			]
		]

		// 关闭按钮
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SButton)
			.OnClicked_Lambda([this]()
			{
				if (OwnerPC.IsValid()) OwnerPC->HideConsoleUI();
				return FReply::Handled();
			})
			.ToolTipText(FText::FromString(TEXT("关闭控制台并恢复漫游模式 (快捷键: Tab / Esc)")))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(10, true))
				.ColorAndOpacity(FLinearColor(1.0f, 0.3f, 0.3f))
				.Text(FText::FromString(TEXT("✕ 关闭 (Tab)")))
			]
		]
	];
}

// ---------------------------------------------------------------------------
// 左侧展区与机位导航
// ---------------------------------------------------------------------------
TSharedRef<SWidget> SCGAS_ShowcaseConsoleUI::BuildLeftNavPanel()
{
	TWeakPtr<SCGAS_ShowcaseConsoleUI> WeakSelf = SharedThis(this);
	auto MakeZoneButton = [WeakSelf](int32 ZoneIdx, const FString& Label, const FLinearColor& AccentColor) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
		.ButtonColorAndOpacity_Lambda([WeakSelf, ZoneIdx]()
		{
			if (TSharedPtr<SCGAS_ShowcaseConsoleUI> Pinned = WeakSelf.Pin()) return Pinned->GetZoneTabColor(ZoneIdx);
			return FSlateColor(FLinearColor(0.04f, 0.08f, 0.16f, 0.85f));
		})
		.OnClicked_Lambda([WeakSelf, ZoneIdx]()
		{
			if (TSharedPtr<SCGAS_ShowcaseConsoleUI> Pinned = WeakSelf.Pin()) Pinned->SelectZone(ZoneIdx);
			return FReply::Handled();
		})
		.ContentPadding(FMargin(10.f, 6.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.f, 0.f, 8.f, 0.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(10, true))
				.ColorAndOpacity(AccentColor)
				.Text(FText::FromString(TEXT("●")))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font_Lambda([WeakSelf, ZoneIdx]()
				{
					const bool bActive = WeakSelf.IsValid() && WeakSelf.Pin()->ActiveZoneIndex == ZoneIdx;
					return GetConsoleFont(10, bActive);
				})
				.ColorAndOpacity_Lambda([WeakSelf, ZoneIdx]()
				{
					const bool bActive = WeakSelf.IsValid() && WeakSelf.Pin()->ActiveZoneIndex == ZoneIdx;
					return FSlateColor(bActive ? FLinearColor::White : FLinearColor(0.85f, 0.9f, 0.95f));
				})
				.Text(FText::FromString(Label))
			]
		];
	};

	return SNew(SBox)
	.WidthOverride(340.f)
	[
		SNew(SBorder)
		.BorderBackgroundColor(FLinearColor(0.018f, 0.038f, 0.082f, 0.94f))
		.Padding(FMargin(12.f, 10.f))
		[
			SNew(SVerticalBox)

			// 展区选择区标题
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 6.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(11, true))
				.ColorAndOpacity(FLinearColor(0.2f, 0.85f, 1.0f))
				.Text(FText::FromString(TEXT("【展区功能导航】")))
			]

			// 自动移动机位/传送复选框
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return bSyncCameraOnSelect ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState) { bSyncCameraOnSelect = (NewState == ECheckBoxState::Checked); })
				[
					SNew(STextBlock)
					.Font(GetConsoleFont(9, false))
					.ColorAndOpacity(FLinearColor(0.85f, 0.9f, 0.95f))
					.Text(FText::FromString(TEXT("切换展区时自动移动角色机位")))
				]
			]

			// 展区列表 (Zone 0 ~ 7)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))[ MakeZoneButton(0, TEXT("Zone 0: 中央总控与 QA 巡检"), FLinearColor(0.2f, 0.85f, 1.0f)) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))[ MakeZoneButton(1, TEXT("Zone 1: 模块化属性集与上限策略"), FLinearColor(0.3f, 1.0f, 0.5f)) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))[ MakeZoneButton(2, TEXT("Zone 2: 战斗伤害管线与生死闭环"), FLinearColor(1.0f, 0.35f, 0.3f)) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))[ MakeZoneButton(3, TEXT("Zone 3: 技能、Task 与反作弊"), FLinearColor(1.0f, 0.85f, 0.25f)) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))[ MakeZoneButton(4, TEXT("Zone 4: SimGAS 轻量模拟与迟滞"), FLinearColor(1.0f, 0.55f, 0.15f)) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))[ MakeZoneButton(5, TEXT("Zone 5: 双后端动态晋升与热换表"), FLinearColor(0.4f, 0.75f, 1.0f)) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))[ MakeZoneButton(6, TEXT("Zone 6: 跨后端持久化与自愈存档"), FLinearColor(0.8f, 0.45f, 1.0f)) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))[ MakeZoneButton(7, TEXT("Zone 7: 外推预测与万人压测竞技场"), FLinearColor(1.0f, 0.3f, 0.8f)) ]

			// QA 自动化测试报告入口
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 6.f, 0.f, 2.f))
			[
				MakeZoneButton(8, TEXT("⭐ 24 项实机 QA 自动化测试报告"), FLinearColor(0.2f, 0.9f, 0.6f))
			]

			// 分割线
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 10.f))
			[
				SNew(SSeparator)
			]

			// 快速视角书签区
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 6.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(10, true))
				.ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.3f))
				.Text(FText::FromString(TEXT("【机位书签切换】")))
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))
			[
				SNew(SButton)
				.OnClicked_Lambda([this]()
				{
					if (OwnerPC.IsValid()) OwnerPC->TeleportCameraToView(ActiveZoneIndex, 0);
					return FReply::Handled();
				})
				.ContentPadding(FMargin(8.f, 4.f))
				[
					SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("🎥 展台正面对正特写 (最佳交互视角)")))
				]
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))
			[
				SNew(SButton)
				.OnClicked_Lambda([this]()
				{
					if (OwnerPC.IsValid()) OwnerPC->TeleportCameraToView(ActiveZoneIndex, 1);
					return FReply::Handled();
				})
				.ContentPadding(FMargin(8.f, 4.f))
				[
					SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("🔭 高空 45° 俯瞰全景 (全局态势)")))
				]
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f))
			[
				SNew(SButton)
				.OnClicked_Lambda([this]()
				{
					if (OwnerPC.IsValid()) OwnerPC->TeleportCameraToView(0, 0);
					return FReply::Handled();
				})
				.ContentPadding(FMargin(8.f, 4.f))
				[
					SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("🏛️ 返回中央迎宾总览大厅")))
				]
			]
		]
	];
}

// ---------------------------------------------------------------------------
// 右侧参数与操作面板
// ---------------------------------------------------------------------------
TSharedRef<SWidget> SCGAS_ShowcaseConsoleUI::BuildRightInspectorPanel()
{
	return SNew(SBox)
	.WidthOverride(540.f)
	[
		SNew(SBorder)
		.BorderBackgroundColor(FLinearColor(0.018f, 0.038f, 0.082f, 0.94f))
		.Padding(FMargin(14.f, 10.f))
		[
			SNew(SVerticalBox)

			// 展区主标题
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 2.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(12, true))
				.ColorAndOpacity(FLinearColor(0.2f, 0.85f, 1.0f))
				.Text(this, &SCGAS_ShowcaseConsoleUI::GetActiveZoneTitle)
			]

			// 展区副标题
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(9, false))
				.ColorAndOpacity(FLinearColor(0.7f, 0.8f, 0.9f))
				.Text(this, &SCGAS_ShowcaseConsoleUI::GetActiveZoneSubtitle)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
			[
				SNew(SSeparator)
			]

			// 动态滚动内容区
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(InspectorScrollBox, SScrollBox)
			]
		]
	];
}

// ---------------------------------------------------------------------------
// 底栏构建
// ---------------------------------------------------------------------------
TSharedRef<SWidget> SCGAS_ShowcaseConsoleUI::BuildBottomStatusBar()
{
	return SNew(SBorder)
	.BorderBackgroundColor(FLinearColor(0.012f, 0.024f, 0.055f, 0.96f))
	.Padding(FMargin(16.f, 6.f))
	[
		SNew(SVerticalBox)

		// 行 1: 性能指标与 SimGAS 状态
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.f, 0.f, 0.f, 3.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(9, true))
				.ColorAndOpacity(FLinearColor(0.2f, 0.9f, 1.0f))
				.Text(this, &SCGAS_ShowcaseConsoleUI::GetTopTelemetryText)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.HAlign(HAlign_Right)
			[
				SNew(STextBlock)
				.Font(GetConsoleFont(9, false))
				.ColorAndOpacity(FLinearColor(0.6f, 0.7f, 0.8f))
				.Text(this, &SCGAS_ShowcaseConsoleUI::GetActiveZoneDescription)
			]
		]

		// 行 2: 最新操作日志反馈
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(STextBlock)
			.Font(GetConsoleFont(9, true))
			.ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.25f))
			.Text(this, &SCGAS_ShowcaseConsoleUI::GetActionLogText)
		]
	];
}

// ---------------------------------------------------------------------------
// 辅助按钮生成器
// ---------------------------------------------------------------------------
static TSharedRef<SWidget> MakeActionButton(
	const FString& Label,
	const FString& Tooltip,
	const FLinearColor& ButtonColor,
	TFunction<void()> OnClick)
{
	return SNew(SButton)
	.OnClicked_Lambda([OnClick]()
	{
		if (OnClick) OnClick();
		return FReply::Handled();
	})
	.ToolTipText(FText::FromString(Tooltip))
	.ContentPadding(FMargin(12.f, 6.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.f, 0.f, 8.f, 0.f))
		[
			SNew(STextBlock)
			.Font(GetConsoleFont(10, true))
			.ColorAndOpacity(ButtonColor)
			.Text(FText::FromString(TEXT("▶")))
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Font(GetConsoleFont(10, true))
			.ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(Label))
		]
	];
}

static TSharedRef<SWidget> MakeApiHintBox(const FString& ApiHint)
{
	return SNew(SBorder)
	.BorderBackgroundColor(FLinearColor(0.015f, 0.03f, 0.06f, 0.9f))
	.Padding(FMargin(10.f, 6.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(FMargin(0.f, 0.f, 6.f, 0.f))
		[
			SNew(STextBlock).Font(GetConsoleFont(9, true)).ColorAndOpacity(FLinearColor(0.3f, 0.85f, 1.0f)).Text(FText::FromString(TEXT("💡 API:")))
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			SNew(STextBlock).Font(GetConsoleFont(9, false)).ColorAndOpacity(FLinearColor(0.8f, 0.85f, 0.9f)).Text(FText::FromString(ApiHint))
		]
	];
}

// ---------------------------------------------------------------------------
// Zone 0: 中央总控与 QA 巡检
// ---------------------------------------------------------------------------
void SCGAS_ShowcaseConsoleUI::BuildZone0Inspector(TSharedRef<SVerticalBox> Container)
{
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("SimTime 暂停 / 恢复"), TEXT("挂起或继续 SimGAS 模拟时钟"), FLinearColor(0.2f, 0.6f, 0.9f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone0_ToggleSimPause"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("时间膨胀: 5.0x 高速模拟"), TEXT("将全局模拟时钟加速至 5.0 倍流速"), FLinearColor(0.3f, 0.8f, 0.95f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimDilation")), 5.0f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("时间膨胀: 1.0x 标准常速"), TEXT("恢复全局模拟时钟为 1.0 倍常速并解除暂停"), FLinearColor(0.2f, 0.8f, 0.4f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimDilation")), 1.0f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("环境因子: 高温 40°C (2.0x 消耗)"), TEXT("注入温度因子 2.0x，加速 NPC 口渴与饱食消耗"), FLinearColor(0.95f, 0.45f, 0.15f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone0_SetTemperature")), 2.0f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("环境因子: 常温 20°C (1.0x 复位)"), TEXT("恢复常温 1.0x 因子"), FLinearColor(0.2f, 0.7f, 0.3f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone0_SetTemperature")), 1.0f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f, 0.f, 4.f))
	[
		MakeActionButton(TEXT("⭐ 运行 24 项实机 QA 自动化测试"), TEXT("即刻巡检全场并输出结构化断言报告"), FLinearColor(0.95f, 0.25f, 0.25f),
			[this]()
			{
				ExecuteShowcaseCommand(FName(TEXT("RunAllQATests")));
				SelectZone(8);
			})
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f))
	[
		MakeApiHintBox(TEXT("USGAS_SimulationSubsystem::SetPaused / SetTimeDilation / SetGlobalFactor"))
	];
}

// ---------------------------------------------------------------------------
// Zone 1: 模块化属性集与上限策略
// ---------------------------------------------------------------------------
void SCGAS_ShowcaseConsoleUI::BuildZone1Inspector(TSharedRef<SVerticalBox> Container)
{
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("MaxHealth: 100 -> 200 (上限翻倍)"), TEXT("Keep=50, Ratio=100, Fill=150"), FLinearColor(0.2f, 0.75f, 0.4f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_DoubleMaxHealth"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("MaxHealth: 200 -> 80 (上限缩减)"), TEXT("Keep=50, Ratio=40, Fill=80 (精准截断)"), FLinearColor(0.85f, 0.5f, 0.1f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_ReduceMaxHealth"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("SEC-04: 临时 Buff 防烘焙验证"), TEXT("验证移除临时 Buff 后 BaseValue 保持纯净无烘焙残留"), FLinearColor(0.9f, 0.3f, 0.2f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_CheckBuffBake"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("移速联动: +150% (600 -> 900)"), TEXT("Dummy 1C 移速提升，CharacterMovementComponent 自动同步"), FLinearColor(0.3f, 0.85f, 0.95f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_BoostMoveSpeed"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("移速复位: 600.0 常规速度"), TEXT("恢复基准移速"), FLinearColor(0.4f, 0.6f, 0.8f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_ResetMoveSpeed"))); })
	];

	// 快捷属性微调档位
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f, 0.f, 4.f))
	[
		SNew(STextBlock).Font(GetConsoleFont(9, true)).ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.3f)).Text(FText::FromString(TEXT("【受试体属性快速调节】")))
	];

	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 2.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
		[
			SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("生命值:")))
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyHealth")), 25.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("25"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyHealth")), 50.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("50"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyHealth")), 75.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("75"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyHealth")), 100.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("100"))) ]
			]
		]
	];

	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 2.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
		[
			SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("生命上限:")))
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyMaxHealth")), 80.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("80"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyMaxHealth")), 100.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("100"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyMaxHealth")), 200.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("200"))) ]
			]
		]
	];

	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 2.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
		[
			SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("移速:")))
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyMoveSpeed")), 0.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("0"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyMoveSpeed")), 300.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("300"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyMoveSpeed")), 600.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("600"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone1_SetDummyMoveSpeed")), 900.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("900"))) ]
			]
		]
	];

	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f))
	[
		MakeApiHintBox(TEXT("UCGAS_VitalSet::GetMaxHealthAttribute() / UCGAS_MovementSet"))
	];
}

// ---------------------------------------------------------------------------
// Zone 2: 战斗伤害管线与生死闭环
// ---------------------------------------------------------------------------
void SCGAS_ShowcaseConsoleUI::BuildZone2Inspector(TSharedRef<SVerticalBox> Container)
{
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("施加 30 伤害 (全额护盾吸收)"), TEXT("护盾 50->20, 生命保持 100, 零生命穿透"), FLinearColor(0.2f, 0.6f, 0.9f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_ApplyShieldAbsorbDamage"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("施加 40 伤害 (穿透扣减生命)"), TEXT("护盾 20->0 (吸收20), 穿透20扣血 -> 生命 80"), FLinearColor(0.9f, 0.4f, 0.1f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_ApplyPierceDamage"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("施加 100 暴击伤害 (Crit x2.0)"), TEXT("暴击触发毁灭性重创，生命 80->20"), FLinearColor(1.0f, 0.2f, 0.1f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_ApplyCritDamage"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("切换无敌状态 (State.Invincible)"), TEXT("为 Dummy 2B-4 注入或移除无敌标签，免疫所有伤害"), FLinearColor(0.9f, 0.7f, 0.1f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_ToggleInvincible"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("一键恢复受试体 (满血满护盾)"), TEXT("Dummy 2A 生命恢复 100，护盾恢复 50"), FLinearColor(0.2f, 0.8f, 0.4f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_ResetDummy2A"))); })
	];

	// 护盾与护甲调节
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f, 0.f, 4.f))
	[
		SNew(STextBlock).Font(GetConsoleFont(9, true)).ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.3f)).Text(FText::FromString(TEXT("【护盾与护甲快捷档位】")))
	];

	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 2.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
		[
			SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("护盾:")))
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_SetDummyShield")), 0.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("0 (空盾)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_SetDummyShield")), 50.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("50 (半盾)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_SetDummyShield")), 100.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("100 (超能盾)"))) ]
			]
		]
	];

	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 2.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
		[
			SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("护甲:")))
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_SetDummyArmor")), -50.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("-50 (破甲)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_SetDummyArmor")), 0.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("0 (无甲)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone2_SetDummyArmor")), 100.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("100 (重甲)"))) ]
			]
		]
	];

	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f))
	[
		MakeApiHintBox(TEXT("UCGAS_DamageExecutionCalculation / UCGAS_GameplayEffect_Damage"))
	];
}

// ---------------------------------------------------------------------------
// Zone 3: 技能、Task与反作弊
// ---------------------------------------------------------------------------
void SCGAS_ShowcaseConsoleUI::BuildZone3Inspector(TSharedRef<SVerticalBox> Container)
{
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("升降射线阻挡墙"), TEXT("切换近靶前的物理阻挡墙状态"), FLinearColor(0.85f, 0.6f, 0.2f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone3_ToggleBlockerWall"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("模拟合法命中近靶"), TEXT("服务端 Trace 视野与射程复核通过 [放行]"), FLinearColor(0.2f, 0.8f, 0.3f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone3_SimulateLegitHit"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("模拟穿墙/超距伪造网络包"), TEXT("服务端反作弊拦截：射线遮挡/射程超限 [拒绝伤害]"), FLinearColor(0.9f, 0.2f, 0.2f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone3_SimulateCheatPacket"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("触发自身治疗 (Q 键同款)"), TEXT("施加 UCGAS_GameplayEffect_Healing 恢复自身与前方假人 40 生命"), FLinearColor(0.3f, 0.9f, 0.6f),
			[this]()
			{
				if (!OwnerPC.IsValid()) return;
				if (!OwnerPC->HasAuthority()) OwnerPC->Server_PerformPlayerSkill(2, FHitResult());
				else if (ACGAS_ShowcaseCharacter* Char = Cast<ACGAS_ShowcaseCharacter>(OwnerPC->GetPawn())) Char->PerformSelfHeal();
			})
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f))
	[
		MakeApiHintBox(TEXT("UCGAS_WaitTargetDataWithTrace / ServerTraceValidation"))
	];
}

// ---------------------------------------------------------------------------
// Zone 4: SimGAS轻量模拟与迟滞防抖
// ---------------------------------------------------------------------------
void SCGAS_ShowcaseConsoleUI::BuildZone4Inspector(TSharedRef<SVerticalBox> Container)
{
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("① 设45 (<=50 触发饥饿)"), TEXT("3号村民饱食度设为 45，跌破阈值 50，触发饥饿标签与减速"), FLinearColor(0.85f, 0.4f, 0.15f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetSatiety")), 45.f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("② 设55 (50~60 死区防抖)"), TEXT("饱食度回升至 55，仍处于 50~60 防抖死区，保持饥饿状态不闪烁"), FLinearColor(0.95f, 0.7f, 0.1f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetSatiety")), 55.f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("③ 设65 (>60 解除饥饿)"), TEXT("饱食度升至 65，跨过上限阈值 60，正式解除饥饿状态"), FLinearColor(0.2f, 0.75f, 0.35f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetSatiety")), 65.f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("④ 4号休眠衰减结清"), TEXT("4号村民休眠 20 秒自然衰减结清：先扣除历史衰减(-40)，再扣 15 变为 45"), FLinearColor(0.3f, 0.65f, 0.95f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_TestSettleDecay")), 0.0f); })
	];

	// 快捷属性微调档位
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f, 0.f, 4.f))
	[
		SNew(STextBlock).Font(GetConsoleFont(9, true)).ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.3f)).Text(FText::FromString(TEXT("【SimGAS 模拟属性快速注入】")))
	];

	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 2.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
		[
			SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("饱食度:")))
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetSatiety")), 45.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("45 (饥饿)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetSatiety")), 55.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("55 (死区)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetSatiety")), 65.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("65 (饱足)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetSatiety")), 100.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("100 (满值)"))) ]
			]
		]
	];

	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 2.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
		[
			SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("精力值:")))
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetEnergy")), 20.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("20 (疲劳)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetEnergy")), 80.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("80 (良好)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetEnergy")), 100.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("100 (充沛)"))) ]
			]
		]
	];

	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 2.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
		[
			SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("心情值:")))
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetMood")), 30.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("30 (低落)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetMood")), 70.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("70 (平静)"))) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
			[
				SNew(SButton).OnClicked_Lambda([this]() { ExecuteShowcaseCommand(FName(TEXT("Zone4_SetMood")), 100.f); return FReply::Handled(); })
				[ SNew(STextBlock).Font(GetConsoleFont(9, false)).Text(FText::FromString(TEXT("100 (高涨)"))) ]
			]
		]
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f))
	[
		MakeApiHintBox(TEXT("FSGAS_TagMask (64-bit Bitmask) / USGAS_StatThresholdRuleSet"))
	];
}

// ---------------------------------------------------------------------------
// Zone 5: 双后端动态晋升与热换表
// ---------------------------------------------------------------------------
void SCGAS_ShowcaseConsoleUI::BuildZone5Inspector(TSharedRef<SVerticalBox> Container)
{
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("守卫动态晋升为 FullGAS"), TEXT("SimNPC 瞬间挂载 66Hz 完整 ASC、属性集与战斗技能"), FLinearColor(0.2f, 0.8f, 0.9f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone5_PromoteGuard"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("运行时换表热重载"), TEXT("ReinitializeNPC 热重载属性定义表，32 槽位与规则即时刷新"), FLinearColor(0.3f, 0.6f, 0.95f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone5_ReloadSchema"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("缺省生命安全补齐测试"), TEXT("未配置生命属性 NPC 晋升时兜底注入 100 MaxHealth，杜绝瞬死暴毙"), FLinearColor(0.85f, 0.45f, 0.2f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone5_TestFallbackHealth"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f))
	[
		MakeApiHintBox(TEXT("UCGAS_StateTreePromotionLibrary::PromoteNPCToGAS"))
	];
}

// ---------------------------------------------------------------------------
// Zone 6: 跨后端持久化与自愈存档
// ---------------------------------------------------------------------------
void SCGAS_ShowcaseConsoleUI::BuildZone6Inspector(TSharedRef<SVerticalBox> Container)
{
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("FullGAS 基础值纯净存档"), TEXT("序列化 BaseValue=75.0，剥离 2 层临时 Buff 杜绝存档污染"), FLinearColor(0.2f, 0.85f, 0.5f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone6_SaveFullGAS"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("SimGAS 状态紧凑存档"), TEXT("压缩写入 32 槽位定点数与标签位图，开销仅 64 字节"), FLinearColor(0.3f, 0.7f, 0.95f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone6_SaveSimGAS"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("V1 -> V2 跨版本自愈重映射读档"), TEXT("旧位图迁移至 V2 架构，废弃 Tag 平滑降级，死区状态无损自愈"), FLinearColor(0.85f, 0.45f, 0.2f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone6_LoadV1ToV2"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f))
	[
		MakeApiHintBox(TEXT("UCGAS_SaveGame / USGAS_SaveGame / TagRemapping"))
	];
}

// ---------------------------------------------------------------------------
// Zone 7: 外推预测与万人压测竞技场
// ---------------------------------------------------------------------------
void SCGAS_ShowcaseConsoleUI::BuildZone7Inspector(TSharedRef<SVerticalBox> Container)
{
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("生成 100 压测 NPC (基础并发)"), TEXT("分布于 LOD0~LOD2 视距轨道"), FLinearColor(0.2f, 0.8f, 0.4f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone7_SpawnCrowd")), 100.f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("生成 500 压测 NPC (中等负载)"), TEXT("切片调度推进，验证流畅性"), FLinearColor(0.85f, 0.65f, 0.15f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone7_SpawnCrowd")), 500.f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("生成 1,000 压测 NPC (中高并发)"), TEXT("1000 人阵列切片并发压测"), FLinearColor(0.95f, 0.55f, 0.15f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone7_SpawnCrowd")), 1000.f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("生成 2,000 压测 NPC (安全上限)"), TEXT("开启批处理平滑外推与 2000 上限保护"), FLinearColor(0.95f, 0.35f, 0.15f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone7_SpawnCrowd")), 2000.f); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("混沌注销 20% NPC (安全测试)"), TEXT("在切片迭代过程中注销 20% 实例，验证延迟队列与零野指针"), FLinearColor(0.9f, 0.2f, 0.5f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone7_ChaosUnregister"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
	[
		MakeActionButton(TEXT("清理全部压测人群"), TEXT("安全清空并回收所有压测 Actor"), FLinearColor(0.5f, 0.5f, 0.5f),
			[this]() { ExecuteShowcaseCommand(FName(TEXT("Zone7_ClearCrowd"))); })
	];
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f))
	[
		MakeApiHintBox(TEXT("FSGAS_ExtrapolatedStat / ACGAS_ShowcaseCrowdRig"))
	];
}

// ---------------------------------------------------------------------------
// ⭐ 全量 24 项实机 QA 自动化回归报告
// ---------------------------------------------------------------------------
void SCGAS_ShowcaseConsoleUI::BuildQAReportInspector(TSharedRef<SVerticalBox> Container)
{
	ACGAS_ShowcaseLevelArchitect* Arch = GetArchitect();
	static const TArray<FCGAS_QATestRecord> EmptyRecords;
	const TArray<FCGAS_QATestRecord>& Records = Arch ? Arch->GetLatestQARecords() : EmptyRecords;

	int32 Passed = 0, Bugs = 0, Failed = 0;
	for (const auto& R : Records)
	{
		if (R.bPassed) Passed++;
		else if (R.bIsKnownEngineOrPluginBug) Bugs++;
		else Failed++;
	}

	// 统计总览条与筛选按钮
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
	[
		SNew(SBorder)
		.BorderBackgroundColor(FLinearColor(0.04f, 0.08f, 0.16f, 0.95f))
		.Padding(FMargin(10.f, 8.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(QAFilterMode == 0 ? FLinearColor(0.2f, 0.6f, 1.0f) : FLinearColor(0.1f, 0.2f, 0.35f))
				.OnClicked_Lambda([this]() { QAFilterMode = 0; RefreshInspectorPanel(); return FReply::Handled(); })
				[
					SNew(STextBlock).Font(GetConsoleFont(9, true)).ColorAndOpacity(FLinearColor::White)
					.Text(FText::FromString(FString::Printf(TEXT("全部 (%d)"), Records.Num())))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(6.f, 0.f, 0.f, 0.f)).VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(QAFilterMode == 1 ? FLinearColor(0.2f, 0.8f, 0.4f) : FLinearColor(0.1f, 0.3f, 0.2f))
				.OnClicked_Lambda([this]() { QAFilterMode = 1; RefreshInspectorPanel(); return FReply::Handled(); })
				[
					SNew(STextBlock).Font(GetConsoleFont(9, true)).ColorAndOpacity(FLinearColor(0.3f, 1.0f, 0.5f))
					.Text(FText::FromString(FString::Printf(TEXT("通过: %d"), Passed)))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(6.f, 0.f, 0.f, 0.f)).VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(QAFilterMode == 2 ? FLinearColor(0.9f, 0.65f, 0.15f) : FLinearColor(0.35f, 0.25f, 0.1f))
				.OnClicked_Lambda([this]() { QAFilterMode = 2; RefreshInspectorPanel(); return FReply::Handled(); })
				[
					SNew(STextBlock).Font(GetConsoleFont(9, true)).ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.2f))
					.Text(FText::FromString(FString::Printf(TEXT("已知缺陷: %d"), Bugs)))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(6.f, 0.f, 0.f, 0.f)).VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(QAFilterMode == 3 ? FLinearColor(0.9f, 0.2f, 0.2f) : FLinearColor(0.35f, 0.1f, 0.1f))
				.OnClicked_Lambda([this]() { QAFilterMode = 3; RefreshInspectorPanel(); return FReply::Handled(); })
				[
					SNew(STextBlock).Font(GetConsoleFont(9, true)).ColorAndOpacity(FLinearColor(1.0f, 0.4f, 0.4f))
					.Text(FText::FromString(FString::Printf(TEXT("失败: %d"), Failed)))
				]
			]
		]
	];

	// 一键重新运行巡检
	Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
	[
		SNew(SButton)
		.OnClicked_Lambda([this]()
		{
			ExecuteShowcaseCommand(FName(TEXT("RunAllQATests")));
			// 本地权威端立即刷新；客户端由 Architect::OnRep_LatestQARecords -> OnArchitectQARecordsUpdated 异步刷新
			if (OwnerPC.IsValid() && OwnerPC->HasAuthority()) RefreshInspectorPanel();
			return FReply::Handled();
		})
		.ContentPadding(FMargin(12.f, 6.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 6.f, 0.f))
			[
				SNew(STextBlock).Font(GetConsoleFont(10, true)).ColorAndOpacity(FLinearColor(0.2f, 0.9f, 0.5f)).Text(FText::FromString(TEXT("🔄")))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Font(GetConsoleFont(10, true)).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(TEXT("一键重新执行全量 24 项实机 QA 自动化巡检")))
			]
		]
	];

	if (Records.Num() == 0)
	{
		Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 20.f))
		[
			SNew(STextBlock).Font(GetConsoleFont(10, false)).ColorAndOpacity(FLinearColor(0.7f, 0.8f, 0.9f))
			.Text(FText::FromString(TEXT("暂无测试记录，请点击上方按钮运行巡检。")))
		];
		return;
	}

	// 逐条展示卡片
	for (const FCGAS_QATestRecord& Rec : Records)
	{
		if (QAFilterMode == 1 && !Rec.bPassed) continue;
		if (QAFilterMode == 2 && (Rec.bPassed || !Rec.bIsKnownEngineOrPluginBug)) continue;
		if (QAFilterMode == 3 && (Rec.bPassed || Rec.bIsKnownEngineOrPluginBug)) continue;
		FLinearColor BadgeColor = Rec.bPassed ? FLinearColor(0.2f, 0.85f, 0.4f)
			: (Rec.bIsKnownEngineOrPluginBug ? FLinearColor(1.0f, 0.75f, 0.2f) : FLinearColor(0.95f, 0.25f, 0.25f));
		FString BadgeText = Rec.bPassed ? TEXT("PASS")
			: (Rec.bIsKnownEngineOrPluginBug ? TEXT("KNOWN BUG") : TEXT("FAIL"));

		Container->AddSlot().AutoHeight().Padding(FMargin(0.f, 3.f))
		[
			SNew(SBorder)
			.BorderBackgroundColor(FLinearColor(0.02f, 0.045f, 0.09f, 0.95f))
			.Padding(FMargin(10.f, 6.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 6.f, 0.f))
					[
						SNew(SBorder).BorderBackgroundColor(BadgeColor).Padding(FMargin(6.f, 2.f))
						[
							SNew(STextBlock).Font(GetConsoleFont(8, true)).ColorAndOpacity(FLinearColor::Black).Text(FText::FromString(BadgeText))
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
					[
						SNew(STextBlock).Font(GetConsoleFont(9, true)).ColorAndOpacity(FLinearColor(0.3f, 0.85f, 1.0f)).Text(FText::FromString(Rec.TestId))
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
					[
						SNew(STextBlock).Font(GetConsoleFont(9, true)).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Rec.Title))
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 4.f, 0.f, 1.f))
				[
					SNew(STextBlock).Font(GetConsoleFont(8, false)).ColorAndOpacity(FLinearColor(0.7f, 0.85f, 0.7f))
					.Text(FText::FromString(FString::Printf(TEXT("预期: %s"), *Rec.ExpectedDesc)))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 1.f, 0.f, 0.f))
				[
					SNew(STextBlock).Font(GetConsoleFont(8, false)).ColorAndOpacity(BadgeColor)
					.Text(FText::FromString(FString::Printf(TEXT("实测: %s"), *Rec.ActualDesc)))
				]
			]
		];
	}
}
