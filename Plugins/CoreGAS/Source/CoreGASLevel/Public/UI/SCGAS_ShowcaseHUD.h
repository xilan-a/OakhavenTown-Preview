// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Utils/CGAS_ShowcaseTypes.h"

class UCGAS_ViewModelBase;
class USGAS_SimulationSubsystem;
class ICGAS_AttributeSource;

class SCGAS_ShowcaseHUD : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCGAS_ShowcaseHUD) {}
		SLATE_ARGUMENT(TWeakObjectPtr<APlayerController>, PlayerController)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** 设置检视目标 Actor */
	void SetInspectedActor(AActor* InActor);

	/** 切换 QA 报告面板显示/隐藏 */
	void ToggleQAReport();

	/** 设置并刷新 24 项 QA 测试结果 */
	void SetQAResults(const TArray<FCGAS_QATestRecord>& InRecords, bool bAutoShow = true);

	/** 设置准星悬浮提示文本 */
	void SetCrosshairHint(const FText& InHintText);

private:
	TWeakObjectPtr<APlayerController> OwnerPC;
	TWeakObjectPtr<AActor> InspectedActor;
	TArray<FCGAS_QATestRecord> QARecords;

	bool bShowQAReport = false;
	FText CrosshairHintText;

	// UI 动态数据绑定函数
	FText GetTopTelemetryText() const;
	FText GetPlayerStatusText() const;
	FText GetInspectedTargetText() const;
	FText GetCrosshairHintText() const;
	EVisibility GetQAReportVisibility() const;
	EVisibility GetInspectedPanelVisibility() const;
	EVisibility GetCrosshairHintVisibility() const;
	FText GetActiveZoneWalkthroughText() const;
	FText GetLatestActionFeedbackText() const;
	EVisibility GetWalkthroughVisibility() const;

	TSharedPtr<class SVerticalBox> QAListBox;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FCGAS_M3Challenge_HUDTagQueryTest;
#endif
};
