// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Widgets/SNullWidget.h"

class SWidget;
class FDataValidationContext;

/** 工作台左侧导航分组 */
enum class ECGAS_WorkbenchNavGroup : uint8
{
	BaseDefinition,          // 基础定义 (角色概览、身份Tag、预设)
	FullGASSetup,            // 完整 GAS 配置 (属性集、初值、能力集)
	SimNPCSetup,             // 轻量 SimGAS 配置 (模拟属性、64位标签、规则集、离线推演沙盒)
	PresentationAndVisuals,  // 外观与表现 (模型、动画蓝图、挂载插槽、音效)
	AIAndBehavior,           // AI 与行为决策 (StateTree、感知、日程、动态晋升策略)
	GameplayExtensions,      // 玩法模块扩展 (背包与装备、商店、对话、任务、图鉴)
	AssociatedAssets,        // 动态关联 DataAsset (通用 + Add Associated DataAsset)
	SystemAndDiagnostics     // 系统与诊断 (网络复制、位图监控、包体依赖、全量原始属性)
};

/** 页面在角色运行模式下的可见性策略 */
enum class ECGAS_SectionVisibility : uint8
{
	Always,                  // FullGAS 与 SimulatedNPC 均显示 (如外观、背包、概览)
	FullGASOnly,             // 仅 FullGAS (或启用了 PromotionFullProfile 的 SimNPC) 显示
	SimNPCOnly               // 仅 SimulatedNPC 显示 (如 SimStats、SimTags、SimPreview)
};

enum class ECGAS_CharacterSectionState : uint8
{
	Ready,
	Incomplete,
	Warning,
	NotApplicable
};

struct COREGASEDITOR_API FCGAS_CharacterEditorSectionStatus
{
	ECGAS_CharacterSectionState State = ECGAS_CharacterSectionState::Ready;
	FText Summary;
};

/** 传递给每个工作台页面的上下文服务 */
struct COREGASEDITOR_API FCGAS_CharacterEditorSectionContext
{
	TWeakObjectPtr<UCGAS_CharacterClassInfo> ClassInfo;
	/** 将外部关联的 DataAsset 注册到 Toolkit，使 Ctrl+S 自动连带保存且防 GC */
	TFunction<void(UObject*)> TrackEditingObject;
	/** 移除外部对象的追踪 */
	TFunction<void(UObject*)> UntrackEditingObject;
	/** 请求刷新工作台导航栏状态摘要与当前页面 */
	TFunction<void()> RequestRefresh;
	/** 请求重新运行顶部实时校验横幅 (Validation Banner) */
	TFunction<void()> RequestValidation;
};

/**
 * 角色工作台模块化页面提供者接口 (对标 INI_ItemEditorSectionProvider)
 * 外部插件实现此接口并注册到 ICoreGASEditorModule 即可在角色工作台中注入专属配置页。
 */
class COREGASEDITOR_API ICGAS_CharacterEditorSectionProvider
{
public:
	virtual ~ICGAS_CharacterEditorSectionProvider() = default;

	virtual FName GetSectionId() const = 0;
	virtual FText GetDisplayName() const = 0;
	virtual FText GetDescription() const { return FText::GetEmpty(); }
	virtual FName GetIconBrushName() const { return TEXT("Icons.Details"); }
	virtual ECGAS_WorkbenchNavGroup GetNavGroup() const { return ECGAS_WorkbenchNavGroup::GameplayExtensions; }
	virtual ECGAS_SectionVisibility GetVisibilityMode() const { return ECGAS_SectionVisibility::Always; }
	virtual int32 GetSortOrder() const { return 100; }
	virtual TSubclassOf<UDataAsset> GetHandledAssetClass() const { return nullptr; }
	virtual void GetHandledAssetClasses(TArray<TSubclassOf<UDataAsset>>& OutClasses) const
	{
		if (TSubclassOf<UDataAsset> SingleClass = GetHandledAssetClass()) OutClasses.AddUnique(SingleClass);
	}

	/** 判断对于当前角色资产是否可见 */
	virtual bool IsVisibleForCharacter(const UCGAS_CharacterClassInfo* InClassInfo) const
	{
		if (!InClassInfo) return false;
		const ECGAS_SectionVisibility Vis = GetVisibilityMode();
		if (Vis == ECGAS_SectionVisibility::Always) return true;
		const ECGAS_CharacterRuntimeMode Mode = InClassInfo->GetRuntimeMode();
		if (Vis == ECGAS_SectionVisibility::FullGASOnly)
		{
			if (Mode == ECGAS_CharacterRuntimeMode::FullGAS) return true;
			// 若 SimNPC 开启了战斗晋升配置，也允许配置 FullGAS 页面
			if (const UCGAS_SimProfile* Sim = InClassInfo->GetSimProfile())
			{
				return Sim->bSupportsPromotionToFullGAS;
			}
			return false;
		}
		return Mode == ECGAS_CharacterRuntimeMode::SimulatedNPC;
	}

	virtual FCGAS_CharacterEditorSectionStatus GetStatus(const FCGAS_CharacterEditorSectionContext& Context) const = 0;
	virtual TSharedRef<SWidget> BuildSectionWidget(const FCGAS_CharacterEditorSectionContext& Context) = 0;

	/** 可选：参与工作台顶部 ValidationBanner 实时数据校验 */
	virtual void ValidateSection(const UCGAS_CharacterClassInfo* InClassInfo, FDataValidationContext& ValidationContext) const {}
};

namespace CGAS_CharacterEditorUI
{
	/** 构建标准的关联 DataAsset 内联编辑面板 (含资产选择器、作用域切换、一键新建 DA_<Char>_<Type> 及内联 DetailsView) */
	COREGASEDITOR_API TSharedRef<SWidget> MakeAssociatedDataAssetSectionWidget(
		const FCGAS_CharacterEditorSectionContext& Context,
		TSubclassOf<UDataAsset> AssetClass,
		int32 EntryIndex = INDEX_NONE);
}

/**
 * 外部插件编写关联 DA 专属 Section Provider 的便捷泛型基类模板
 */
template <typename TAssetClass>
class TCGAS_AssociatedAssetSectionProvider : public ICGAS_CharacterEditorSectionProvider
{
public:
	virtual FName GetSectionId() const override { return TAssetClass::StaticClass()->GetFName(); }
	virtual FText GetDisplayName() const override { return FText::FromName(TAssetClass::StaticClass()->GetFName()); }
	virtual TSharedRef<SWidget> BuildSectionWidget(const FCGAS_CharacterEditorSectionContext& Context) override
	{
		return CGAS_CharacterEditorUI::MakeAssociatedDataAssetSectionWidget(Context, TAssetClass::StaticClass(), INDEX_NONE);
	}

	virtual TSubclassOf<UDataAsset> GetHandledAssetClass() const override
	{
		return TAssetClass::StaticClass();
	}

	virtual FCGAS_CharacterEditorSectionStatus GetStatus(const FCGAS_CharacterEditorSectionContext& Context) const override
	{
		FCGAS_CharacterEditorSectionStatus Status;
		UCGAS_CharacterClassInfo* Info = Context.ClassInfo.Get();
		if (!Info)
		{
			Status.State = ECGAS_CharacterSectionState::Warning;
			Status.Summary = NSLOCTEXT("CGAS_Section", "InvalidAsset", "Invalid Character");
			return Status;
		}

		for (const FCGAS_AssociatedDataAssetEntry& Entry : Info->AssociatedDataAssets)
		{
			if (Entry.AssetClass && Entry.AssetClass->IsChildOf(TAssetClass::StaticClass()))
			{
				if (!Entry.AssociatedAsset.IsNull())
				{
					Status.State = ECGAS_CharacterSectionState::Ready;
					Status.Summary = FText::FromString(Entry.AssociatedAsset.GetAssetName());
					return Status;
				}
				continue;
			}
		}

		Status.State = ECGAS_CharacterSectionState::Incomplete;
		Status.Summary = NSLOCTEXT("CGAS_Section", "NotConfigured", "○ 未关联资产");
		return Status;
	}

	virtual void ValidateSection(const UCGAS_CharacterClassInfo* InClassInfo, FDataValidationContext& ValidationContext) const override
	{
		// 关联子 DA 校验已由 UCGAS_CharacterClassInfo::IsDataValid 统一级联负责，此处默认留空，供外部插件子类重写跨资产联合校验逻辑
	}
};
