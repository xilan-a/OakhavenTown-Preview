// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Settings/MNA_ConfigDataAsset.h"
#include "Styling/SlateTypes.h"
#include "MNA_LevelControlCenterWidget.generated.h"

class SWidget;
class SVerticalBox;
class STextBlock;

/**
 * Full-Screen Converged Settings & Multi-Window Playtest Guide Control Center UI for MultiNetArchLevel.
 * Can be toggled anytime via [C] or [F1] (or Station 0 Console 1). Automatically closes if a Mandatory Pause Vote begins.
 *
 * Converges all FMNA_FeatureConfig settings + 4 built-in presets + Host privilege guard into 8 Chinese tabs:
 * - Tab 0: 1. 身份与防伪令牌
 * - Tab 1: 2. 会话与准备大厅
 * - Tab 2: 3. 断线宽限保留
 * - Tab 3: 4. 3D 标点与投票
 * - Tab 4: 5. 聊天与商业审查
 * - Tab 5: 6. 存档与界面配置
 * - Tab 6: 7. 房主最高权限
 * - Tab 7: 8. 跳站传送与实测清单
 */
UCLASS()
class MULTINETARCHLEVEL_API UMNA_LevelControlCenterWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual void NativeConstruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	/** Sync WorkingConfig from UMNA_DeveloperSettings::GetActiveConfig() without destroying live Slate widgets */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase|UI")
	void RefreshFromActiveSettings();

	/** Update top status banner feedback message cleanly */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase|UI")
	void SetStatusBannerMessage(const FString& InMessage);

	/** Select which tab (0..7) is displayed */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase|UI")
	void SetActiveTabIndex(int32 NewTabIndex);

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase|UI")
	int32 GetActiveTabIndex() const { return ActiveTabIndex; }

	/** True when the owning viewer is the authoritative Lobby Host (or headless test widget without owning PC) */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase|UI")
	bool IsLocalViewerHost() const;

	/** True when the owning viewer is allowed to mutate global FMNA_FeatureConfig settings */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase|UI")
	bool CanLocalViewerModifyGlobalSettings() const;

	/** Returns the localized top privilege banner text for Host vs read-only Client */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase|UI")
	FString GetPrivilegeBannerText() const;

	/** Submit WorkingConfig to Server authority (or direct runtime override in headless tests) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase|UI")
	void ApplyWorkingConfigLive();

	/** Commit pending local slider/draft edits if dirty (triggered on slider capture end) */
	void CommitWorkingConfigIfDirty();

	/** Apply one of the 4 built-in FMNA_FeatureConfig presets */
	void ApplyPresetConfig(const FMNA_FeatureConfig& PresetConfig, const FString& PresetLabel);

	/** Reset all settings back to default UMNA_DeveloperSettings */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase|UI")
	void ResetToDefaultConfig();

private:
	void InitDarkEditableTextBoxStyle();
	void RebuildTabContent();
	void BuildTab0_Identity(TSharedRef<SVerticalBox> Container);
	void BuildTab1_SessionAndLobby(TSharedRef<SVerticalBox> Container);
	void BuildTab2_ReconnectGrace(TSharedRef<SVerticalBox> Container);
	void BuildTab3_WorldPingAndVote(TSharedRef<SVerticalBox> Container);
	void BuildTab4_ChatAndModeration(TSharedRef<SVerticalBox> Container);
	void BuildTab5_PersistenceAndUI(TSharedRef<SVerticalBox> Container);
	void BuildTab6_HostAuthority(TSharedRef<SVerticalBox> Container);
	void BuildTab7_PlaytestGuideAndTeleport(TSharedRef<SVerticalBox> Container);

	static TSharedRef<SWidget> MakeSettingRowFrame(
		const FString& Label,
		const FString& Description,
		TSharedRef<SWidget> RightControl);

	TSharedRef<SWidget> MakeBooleanToggleRow(
		const FString& Label,
		const FString& Description,
		TFunction<bool()> Getter,
		TFunction<void(bool)> Setter);

	TSharedRef<SWidget> MakeIntSliderRow(
		const FString& Label,
		const FString& Description,
		int32 MinVal,
		int32 MaxVal,
		TFunction<int32()> Getter,
		TFunction<void(int32)> Setter);

	TSharedRef<SWidget> MakeFloatSliderRow(
		const FString& Label,
		const FString& Description,
		float MinVal,
		float MaxVal,
		TFunction<float()> Getter,
		TFunction<void(float)> Setter);

	TSharedRef<SWidget> MakeTextEditRow(
		const FString& Label,
		const FString& Description,
		TFunction<FString()> Getter,
		TFunction<void(const FString&)> Setter);

	FMNA_FeatureConfig WorkingConfig;
	TSharedPtr<FEditableTextBoxStyle> DarkEditableTextBoxStyle;
	int32 ActiveTabIndex = 0;
	bool bWorkingConfigDirty = false;
	FString StatusBannerMessage = TEXT("就绪 — 房主在此处的参数修改会实时同步并立即作用于所有联机真实窗口。");

	TSharedPtr<SVerticalBox> DynamicTabContainer;
	TSharedPtr<STextBlock> StatusBannerTextBlock;
};
