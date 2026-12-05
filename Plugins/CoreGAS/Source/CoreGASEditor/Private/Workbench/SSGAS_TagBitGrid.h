// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class USGAS_TagRegistry;

/**
 * 64 位 SimTag 位掩码占用网格 Slate 控件 (P2 / 原草案 WP4.3)
 * 以 8x8 网格可视化展示 0~63 位的占用、空闲、互斥组与冲突状态
 */
class SSGAS_TagBitGrid : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSGAS_TagBitGrid)
		: _Registry(nullptr)
	{}
		SLATE_ARGUMENT(USGAS_TagRegistry*, Registry)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SSGAS_TagBitGrid() override;

	/** 强制重新刷新网格内容 */
	void RefreshGrid();

private:
	void HandleObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& PropertyChangedEvent);

	TWeakObjectPtr<USGAS_TagRegistry> RegistryPtr;
	FDelegateHandle ObjectPropertyChangedHandle;

	TSharedPtr<class SGridPanel> GridPanel;
	TSharedPtr<class STextBlock> StatsTextBlock;

	TSharedRef<SWidget> BuildCell(uint8 BitIndex);
	void UpdateStatsText();
};
