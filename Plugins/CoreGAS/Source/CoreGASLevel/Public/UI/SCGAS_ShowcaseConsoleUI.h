// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Utils/CGAS_ShowcaseTypes.h"

class ACGAS_ShowcasePlayerController;
class ACGAS_ShowcaseLevelArchitect;
class SVerticalBox;
class SScrollBox;

/**
 * CoreGAS 演示关卡便携式控制台 UI
 * 将 L_CoreGAS_Showcase 分散在各展区的操作控制台能力收敛为随时随地可呼出的全局界面。
 * 布局：顶部全局栏 + 左侧展区/机位导航 + 中央透明视口 + 右侧动态参数调试面板 + 底部状态信息栏。
 * 支持 Space 键按住临时透视 3D 场景，支持一键切换机位、触发测试演练、实时受试属性微调与实机 QA 自动化回归。
 */
class SCGAS_ShowcaseConsoleUI : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCGAS_ShowcaseConsoleUI) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ACGAS_ShowcasePlayerController>, PlayerController)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual FReply OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void OnFocusLost(const FFocusEvent& InFocusEvent) override;
	virtual bool SupportsKeyboardFocus() const override { return true; }

	/** 切换选择的展区 (0..7 为 Zone 0..7, 8 为全量 QA 自动化巡检) */
	void SelectZone(int32 ZoneIndex);

	/** 刷新右侧检视面板 */
	void RefreshInspectorPanel();

	/** 重置按住空格透视状态 */
	void ResetPeekState();

	/** 设置最新操作反馈提示 */
	void SetActionFeedback(const FString& InFeedback);

	/** 获取当前选中的展区索引 */
	int32 GetActiveZoneIndex() const { return ActiveZoneIndex; }

	/** 获取当前是否处于空格临时透视模式 */
	bool IsSpacePeekActive() const { return bSpacePeek; }

	/** 获取最新操作反馈提示 */
	const FString& GetCurrentActionLog() const { return CurrentActionLog; }

	/** 实时汇总当前选中展区受试假人的遥测数据 */
	FText GetActiveZoneLiveTelemetryText() const;

	/** 获取指定展区的3步上手指南文案 (Who, Action, Observe) */
	static void GetZoneGuideInfo(int32 ZoneIdx, FString& OutWho, FString& OutAction, FString& OutObserve);

private:
	TWeakObjectPtr<ACGAS_ShowcasePlayerController> OwnerPC;
	int32 ActiveZoneIndex = 0;
	bool bSyncCameraOnSelect = true;
	bool bSpacePeek = false;
	int32 QAFilterMode = 0; // 0: 全部, 1: 通过, 2: 已知缺陷, 3: 失败
	FString CurrentActionLog = TEXT("便携式控制台就绪 - 请选择展区或测试演练项");

	// Slate 动态挂载容器
	TSharedPtr<SScrollBox> InspectorScrollBox;

	// UI 动态绑定函数
	EVisibility GetConsoleUIVisibility() const;
	EVisibility GetSpacePeekBannerVisibility() const;
	FText GetTopTelemetryText() const;
	FText GetActiveZoneTitle() const;
	FText GetActiveZoneSubtitle() const;
	FText GetActiveZoneDescription() const;
	FText GetActionLogText() const;
	FSlateColor GetZoneTabColor(int32 ZoneIndex) const;

	// 面板构建
	TSharedRef<SWidget> BuildTopGlobalBar();
	TSharedRef<SWidget> BuildLeftNavPanel();
	TSharedRef<SWidget> BuildRightInspectorPanel();
	TSharedRef<SWidget> BuildBottomStatusBar();

	// 各展区动态控制台装配
	void BuildZone0Inspector(TSharedRef<SVerticalBox> Container);
	void BuildZone1Inspector(TSharedRef<SVerticalBox> Container);
	void BuildZone2Inspector(TSharedRef<SVerticalBox> Container);
	void BuildZone3Inspector(TSharedRef<SVerticalBox> Container);
	void BuildZone4Inspector(TSharedRef<SVerticalBox> Container);
	void BuildZone5Inspector(TSharedRef<SVerticalBox> Container);
	void BuildZone6Inspector(TSharedRef<SVerticalBox> Container);
	void BuildZone7Inspector(TSharedRef<SVerticalBox> Container);
	void BuildQAReportInspector(TSharedRef<SVerticalBox> Container);

	// 辅助方法
	void ExecuteShowcaseCommand(FName CommandId, float Param = 0.0f);
	void UpdateCachedActiveZoneDummies();
	TSharedRef<SWidget> BuildLiveZoneTelemetryCard();
	void OnArchitectActionExecuted(const FString& Title, const FString& Details);
	void OnArchitectQARecordsUpdated(const TArray<FCGAS_QATestRecord>& InRecords);
	ACGAS_ShowcaseLevelArchitect* GetArchitect() const;

	mutable TWeakObjectPtr<ACGAS_ShowcaseLevelArchitect> CachedArchitect;
	mutable bool bActiveZoneDummiesQueried = false;
	mutable TArray<TWeakObjectPtr<class ACGAS_ShowcaseDummy>> CachedActiveZoneDummies;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FCGAS_M3Challenge_ServerRPCAndRoutingTest;
	friend class FCGAS_M3Challenge_DummyResolutionTest;
#endif
};
