#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Solvers/SGAS_SimCore.h"
#include "Workbench/CGAS_CharacterEditorSectionProvider.h"
#include "Widgets/SCompoundWidget.h"

class FCGAS_CharacterClassInfoEditorToolkit;
class IDetailsView;
class SBox;
class SVerticalBox;
class SCGAS_CharacterViewport;
class UCGAS_CharacterClassInfo;
struct FSlateImageBrush;

enum class ECGAS_WorkbenchSectionState : uint8
{
	Ready,
	Incomplete,
	Warning,
	NotApplicable
};

struct FCGAS_WorkbenchSectionStatus
{
	ECGAS_WorkbenchSectionState State = ECGAS_WorkbenchSectionState::Ready;
	FText Summary;
};

class SCGAS_CharacterWorkbench final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCGAS_CharacterWorkbench) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UCGAS_CharacterClassInfo>, ClassInfo)
		SLATE_ARGUMENT(
			TWeakPtr<FCGAS_CharacterClassInfoEditorToolkit>, EditorToolkit)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments);
	virtual ~SCGAS_CharacterWorkbench() override;

	/** 获取指定运行模式下可见的全部工作台分区 ID 列表 (用于自动化测试与导航一致性校验) */
	static TArray<FName> GetVisibleSectionIdsForMode(ECGAS_CharacterRuntimeMode Mode, bool bSupportsPromotion = false, ECGAS_CharacterArchetypeMode ArchetypeMode = ECGAS_CharacterArchetypeMode::ConcreteCharacter);

	/** 安全解析当前角色要编辑的 FullProfile (FullGAS 模式返回 Info->Profile；SimulatedNPC 开启晋升时返回或按需实例化 Sim->PromotionFullProfile) */
	static UCGAS_FullProfile* ResolveEditableFullProfile(UCGAS_CharacterClassInfo* Info);

	/** 只读安全解析当前角色的 FullProfile (未开启晋升或未创建时返回 nullptr，绝不触发对象实例化) */
	static const UCGAS_FullProfile* ResolveFullProfileReadOnly(const UCGAS_CharacterClassInfo* Info);

	/** 执行模式切换与数据重置 (可跳过弹窗确认，供自动化测试或内部调用) */
	void SwitchRuntimeModeWithReset(ECGAS_CharacterRuntimeMode NewMode, bool bPromptConfirmation = true);

	/** 切换角色构建模式：具体角色 (ConcreteCharacter) vs 随机角色模板 (RandomTemplate) */
	void SwitchArchetypeMode(ECGAS_CharacterArchetypeMode NewArchetypeMode);

	/** 获取常驻 3D 预览视口控件 */
	TSharedPtr<SCGAS_CharacterViewport> GetCharacterViewport() const { return CharacterViewport; }

	/** 展开或折叠右侧常驻 3D 视口 */
	void SetViewportExpanded(bool bExpanded);
	bool IsViewportExpanded() const { return bViewportExpanded; }

	/** 激活指定的工作台导航分区 */
	void ActivateSection(FName SectionId);

	FName GetSelectedSectionId() const { return SelectedSectionId; }
	TSharedPtr<SWidget> GetActiveSectionContent() const;
	TArray<FName> GetAllAvailableSectionIds() const;
	void TriggerSectionContextRefresh();
	void TriggerSectionContextValidation();

	static const FName SectionId_PersonaBio;
	static const FName SectionId_PawnConfig;
	static const FName SectionId_RandomTemplate;
	static const FName SectionId_SimPreview;

private:
	void RebuildNavigation();
	void RefreshNavigationItems(bool bRebuildContent = false);
	void RequestDeferredRebuildNavigation();
	void RequestDeferredShowSelectedSection();
	void ForceRefreshActiveDetailsViews();
	void SyncSharedStatRegistryDetailsTarget();
	void RefreshAvatarCache() const;
	void ShowSelectedSection();
	void HandlePostUndoRedo();
	void HandleProfilePropertyChanged(const FPropertyChangedEvent& Event);
	void HandleSharedStatRegistryPropertyChanged(const FPropertyChangedEvent& Event);
	FReply SelectSection(FName SectionId);
	FReply AddCoreAttributeGroup(bool bHealth, bool bStamina);
	FReply HandleModeCardClicked(ECGAS_CharacterRuntimeMode NewMode);

	TSharedRef<SWidget> BuildHeroBanner();
	TSharedRef<SWidget> BuildLanguageSwitcherWidget();
	TSharedRef<SWidget> MakeLanguageMenuWidget();
	void HandleLanguageChanged();
	TSharedRef<SWidget> BuildGroupHeader(const FText& GroupTitle, const FName& IconName);
	TSharedRef<SWidget> BuildSectionNavItem(FName SectionId, const FText& Label, const FText& Description, const FCGAS_WorkbenchSectionStatus& Status);
	TSharedRef<SWidget> BuildSectionHeaderBanner(FName SectionId, const FText& Title, const FText& Description);
	TSharedRef<SWidget> BuildMissingProfilePlaceholder(bool bForFullProfile, bool bForPromotionProfile);
	FReply HandleInitializeMissingProfileClicked(bool bForFullProfile, bool bForPromotionProfile);
	FCGAS_WorkbenchSectionStatus GetSectionStatus(FName SectionId) const;

	TSharedRef<IDetailsView> CreateFilteredDetailsView(
		UObject* Object,
		const TSet<FName>& VisibleTopLevelProperties);
	TSharedRef<SWidget> BuildOverviewSection();
	TSharedRef<SWidget> BuildPersonaBioSection();
	TSharedRef<SWidget> BuildModeSwitcherWidget();
	TSharedRef<SWidget> BuildArchetypeModeSwitcherWidget();
	TSharedRef<SWidget> BuildPawnConfigSection();
	TSharedRef<SWidget> BuildRandomTemplateSection();
	TSharedRef<SWidget> BuildPresetTemplateCard();
	FReply HandleOpenPresetPickerDlg();
	void HandlePresetApplied();
	FReply HandleArchetypeCardClicked(ECGAS_CharacterArchetypeMode NewArchetypeMode);
	FReply HandleToggleViewportExpanded();
	TSharedRef<SWidget> BuildGASAttributesSection();
	TSharedRef<SWidget> BuildAbilitiesSection();
	TSharedRef<SWidget> BuildSimStatsSection();
	TSharedRef<SWidget> BuildSimTagsSection();
	TSharedRef<SWidget> BuildSimPreviewSection();
	TSharedRef<SWidget> BuildAdvancedSection();
	FReply HandleSimAdvanceClicked(float Seconds);
	FReply HandleSimResetClicked();
	void EnsurePreviewInitialized();
	void TrackEditingObject(UObject* Object) const;
	void UntrackEditingObject(UObject* Object) const;
	TSharedRef<SWidget> BuildValidationBanner();
	void RefreshValidation();
	FReply HandleToggleValidationDetails();
	FReply HandleOpenDiffViewer();
	void HandleAcceptBaseline();
	const UCGAS_CharacterClassInfo* GetBaselineSnapshot() const { return BaselineSnapshot.Get(); }

	FCGAS_CharacterEditorSectionContext MakeSectionContext();
	TSharedRef<SWidget> BuildCharacterTagRegistrationCard();
	FReply HandleAddAssociatedDataAssetClicked();
	bool IsAssetClassHandledByDedicatedProvider(TSubclassOf<UDataAsset> AssetClass) const;

	TWeakObjectPtr<UCGAS_CharacterClassInfo> ClassInfo;
	TWeakPtr<FCGAS_CharacterClassInfoEditorToolkit> EditorToolkit;
	FName SelectedSectionId = TEXT("Overview");
	TSharedPtr<SVerticalBox> NavigationBox;
	TSharedPtr<SBox> ContentBox;
	TSharedPtr<SBox> ViewportContainerBox;
	TSharedPtr<SCGAS_CharacterViewport> CharacterViewport;
	bool bViewportExpanded = true;
	FDelegateHandle PostUndoRedoHandle;
	FDelegateHandle LanguageChangedHandle;
	FDelegateHandle SectionsChangedHandle;

	TArray<TSharedRef<ICGAS_CharacterEditorSectionProvider>> ActiveProviders;
	TArray<TWeakPtr<IDetailsView>> ActiveDetailsViews;
	TWeakPtr<IDetailsView> SharedStatRegistryDetailsView;
	TWeakObjectPtr<class USGAS_StatRegistry> BoundSharedStatRegistry;
	ECGAS_CharacterRuntimeMode LastBuiltRuntimeMode = ECGAS_CharacterRuntimeMode::FullGAS;
	ECGAS_CharacterArchetypeMode LastBuiltArchetypeMode = ECGAS_CharacterArchetypeMode::ConcreteCharacter;
	TWeakObjectPtr<UObject> LastBuiltProfileObject;
	bool bPendingDeferredRebuildNav = false;
	bool bPendingDeferredShowSection = false;

	TStrongObjectPtr<UCGAS_CharacterClassInfo> BaselineSnapshot;
	bool bValidationExpanded = false;
	int32 CachedNumErrors = 0;
	int32 CachedNumWarnings = 0;
	TSharedPtr<SBorder> ValidationBannerBorder;
	TSharedPtr<STextBlock> ValidationStatusText;
	TSharedPtr<SVerticalBox> ValidationIssuesList;

	FSGAS_SimSnapshot PreviewCurrentState;
	FSGAS_SimSnapshot PreviewInitialState;
	float PreviewAccumulatedTime = 0.0f;
	float PreviewGlobalFactor = 1.0f;
	bool bPreviewInitialized = false;
	TArray<FString> PreviewEventHistory;

	mutable TWeakObjectPtr<UTexture2D> CachedAvatarTexture;
	mutable FSoftObjectPath CachedAvatarPath;
	mutable bool bAttemptedAvatarLoad = false;
	mutable TSharedPtr<FSlateImageBrush> CachedAvatarBrush;

	bool bIsRefreshingNavigation = false;
	bool bIsBuildingSection = false;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FCGAS_CharacterWorkbenchPreviewCustomStatTest;
	friend class FCGAS_CharacterWorkbenchViewportAndArchetypeSwitchTest;
	friend class FCGAS_CharacterWorkbenchPersonaAndNoCollapseTest;
#endif
};
