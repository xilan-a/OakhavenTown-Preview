// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/CGAS_CharacterInitializer.h"
#include "Widgets/SCompoundWidget.h"

class UCGAS_CharacterClassInfo;
class SCGAS_CharacterViewportInternal;

/**
 * CoreGAS 角色工作台常驻 3D 预览视口 (对标蓝图编辑器 Viewport + 随机模板实时抽样预览)
 */
class SCGAS_CharacterViewport final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCGAS_CharacterViewport) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UCGAS_CharacterClassInfo>, ClassInfo)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** 根据当前 ClassInfo 与预览种子刷新 3D 视口组件与底部摘要面板 */
	void RefreshPreview();

	/** 生成一个新的随机种子并立即刷新 3D 预览与属性抽样摘要 */
	int32 RollRandomPreviewSeed();

	/** 指定特定种子刷新预览 */
	void SetPreviewSeed(int32 InSeed);

	/** 获取当前预览使用的随机种子 */
	int32 GetCurrentPreviewSeed() const { return CurrentPreviewSeed; }

	/** 获取最近一次确定性求值的角色快照数据 */
	const FCGAS_ResolvedCharacterData& GetLastResolvedData() const { return LastResolvedData; }

	/** 切换碰撞体线框显示状态 */
	void SetShowCollisionWireframe(bool bShow);
	bool IsShowingCollisionWireframe() const { return bShowCollisionWireframe; }

	/** 重置 3D 视口相机聚焦到角色中心 */
	void FocusViewportOnCharacter();

private:
	FReply HandleFocusCameraClicked();
	FReply HandleToggleCollisionClicked();
	FReply HandleToggleAnimPlayClicked();
	FReply HandleRollRandomSeedClicked();

	FText GetSummaryTitleText() const;
	FText GetSummaryDetailsText() const;

	TWeakObjectPtr<UCGAS_CharacterClassInfo> ClassInfo;
	int32 CurrentPreviewSeed = 1337;
	bool bShowCollisionWireframe = true;
	bool bPlayPreviewAnimation = true;
	FCGAS_ResolvedCharacterData LastResolvedData;

	TSharedPtr<SCGAS_CharacterViewportInternal> ViewportWidget;
};
