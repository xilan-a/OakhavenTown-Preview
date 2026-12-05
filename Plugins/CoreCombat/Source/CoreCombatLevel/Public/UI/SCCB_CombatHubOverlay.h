// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Widgets/SCompoundWidget.h"

class ACCB_ProvingGroundsPlayerController;
class ACCB_ProvingGroundsCharacter;
class UCCB_CombatComponent;
class UCCB_WeaponDefinition;

UENUM(BlueprintType)
enum class ECCB_HubPanelTab : uint8
{
	Armory = 0,      // 军械库选枪与详情面板
	Gunsmith = 1,    // 枪匠配件改装面板
	RulesConfig = 2  // 规则控制与调试面板
};

/**
 * 全屏二合一军械库 (Armory) 与枪匠改装台 (Gunsmith) Slate 界面
 */
class CORECOMBATLEVEL_API SCCB_CombatHubOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCCB_CombatHubOverlay) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ACCB_ProvingGroundsPlayerController>, OwningController)
		SLATE_ARGUMENT(ECCB_HubPanelTab, InitialTab)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SwitchToTab(ECCB_HubPanelTab NewTab);
	ECCB_HubPanelTab GetActiveTab() const { return ActiveTab; }
	void RefreshUI();

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	ACCB_ProvingGroundsCharacter* GetPlayerCharacter() const;
	UCCB_CombatComponent* GetCombatComponent() const;

	TSharedRef<SWidget> BuildTopHeaderBar();
	TSharedRef<SWidget> BuildArmoryContent();
	TSharedRef<SWidget> BuildGunsmithContent();
	TSharedRef<SWidget> BuildRulesConfigContent();

	TSharedRef<SWidget> MakeStatBarRow(const FString& Label, const FString& ValueText, float NormalizedProgress, const FLinearColor& BarColor);

private:
	TWeakObjectPtr<ACCB_ProvingGroundsPlayerController> OwningPC;
	ECCB_HubPanelTab ActiveTab = ECCB_HubPanelTab::Armory;

	// 军械库状态
	FName SelectedCategoryFilter = NAME_None; // NAME_None = 全部
	TWeakObjectPtr<UCCB_WeaponDefinition> SelectedWeaponInArmory;

	// 枪匠状态
	FGameplayTag SelectedGunsmithSlot;

	TWeakObjectPtr<UCCB_CombatComponent> CachedCombatComp;
	bool bHadValidCombatComp = false;
	int32 CachedRevision = -1;
	TWeakObjectPtr<UCCB_WeaponDefinition> CachedWeaponDef = nullptr;
	int32 CachedRejectionTotal = -1;

	TSharedPtr<SBox> ContentContainer;
};
