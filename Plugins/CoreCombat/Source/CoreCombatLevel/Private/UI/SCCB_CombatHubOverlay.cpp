// Copyright Cooker Game. All Rights Reserved.

#include "UI/SCCB_CombatHubOverlay.h"
#include "Framework/CCB_ProvingGroundsPlayerController.h"
#include "Framework/CCB_ProvingGroundsCharacter.h"
#include "Components/CCB_CombatComponent.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Data/CCB_WeaponArchetype.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_AttachmentDefinition.h"
#include "Data/CCB_HitboxProfile.h"
#include "Solvers/CCB_AttachmentRules.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Types/CCB_Tags.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Solvers/CCB_SimulationLibrary.h"
#include "Utils/CCB_ProvingGroundsCatalog.h"
#include "Utils/CCB_LevelFontUtils.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SBoxPanel.h"
#include "Styling/CoreStyle.h"

namespace
{
	FSlateFontInfo MakeHubFont(int32 Size)
	{
		if (UFont* ChineseFont = FCCB_LevelFontUtils::GetChineseFont())
		{
			return FSlateFontInfo(ChineseFont, Size);
		}
		return FCoreStyle::GetDefaultFontStyle("Bold", Size);
	}
}

void SCCB_CombatHubOverlay::Construct(const FArguments& InArgs)
{
	OwningPC = InArgs._OwningController;
	ActiveTab = InArgs._InitialTab;

	FCCB_ProvingGroundsCatalog::EnsureInitialized();
	const auto& Slots = FCCB_ProvingGroundsCatalog::GetStandardAttachmentSlots();
	if (Slots.Num() > 0) SelectedGunsmithSlot = Slots[0].Key;

	if (UCCB_CombatComponent* Comp = GetCombatComponent())
	{
		CachedCombatComp = Comp;
		bHadValidCombatComp = true;
		SelectedWeaponInArmory = Comp->GetWeaponDefinition();
		CachedWeaponDef = SelectedWeaponInArmory;
		CachedRevision = Comp->GetWeaponPublicState().Revision;
	}
	else
	{
		CachedCombatComp.Reset();
		bHadValidCombatComp = false;
	}
	if (!SelectedWeaponInArmory.IsValid() && FCCB_ProvingGroundsCatalog::GetAllWeapons().Num() > 0)
	{
		SelectedWeaponInArmory = FCCB_ProvingGroundsCatalog::GetAllWeapons()[0].WeaponDef;
	}

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.01f, 0.015f, 0.03f, 0.94f))
		.Padding(FMargin(48.0f, 32.0f))
		[
			SNew(SVerticalBox)

			// 顶部导航栏
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 16.0f)
			[
				BuildTopHeaderBar()
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 16.0f)
			[
				SNew(SSeparator)
			]

			// 主体内容区
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(ContentContainer, SBox)
			]
		]
	];

	RefreshUI();
}

void SCCB_CombatHubOverlay::SwitchToTab(ECCB_HubPanelTab NewTab)
{
	ActiveTab = NewTab;
	RefreshUI();
}

void SCCB_CombatHubOverlay::RefreshUI()
{
	if (!ContentContainer.IsValid()) return;

	if (ActiveTab == ECCB_HubPanelTab::Armory)
	{
		ContentContainer->SetContent(BuildArmoryContent());
	}
	else if (ActiveTab == ECCB_HubPanelTab::Gunsmith)
	{
		ContentContainer->SetContent(BuildGunsmithContent());
	}
	else
	{
		ContentContainer->SetContent(BuildRulesConfigContent());
	}
}

FReply SCCB_CombatHubOverlay::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape)
	{
		if (OwningPC.IsValid()) OwningPC->CloseCombatHubUI();
		return FReply::Handled();
	}
	if (Key == EKeys::K)
	{
		if (ActiveTab == ECCB_HubPanelTab::Armory && OwningPC.IsValid())
		{
			OwningPC->CloseCombatHubUI();
		}
		else
		{
			SwitchToTab(ECCB_HubPanelTab::Armory);
		}
		return FReply::Handled();
	}
	if (Key == EKeys::J)
	{
		if (ActiveTab == ECCB_HubPanelTab::Gunsmith && OwningPC.IsValid())
		{
			OwningPC->CloseCombatHubUI();
		}
		else
		{
			SwitchToTab(ECCB_HubPanelTab::Gunsmith);
		}
		return FReply::Handled();
	}
	if (Key == EKeys::L)
	{
		if (ActiveTab == ECCB_HubPanelTab::RulesConfig && OwningPC.IsValid())
		{
			OwningPC->CloseCombatHubUI();
		}
		else
		{
			SwitchToTab(ECCB_HubPanelTab::RulesConfig);
		}
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

void SCCB_CombatHubOverlay::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	UCCB_CombatComponent* Comp = GetCombatComponent();
	const bool bNowValid = IsValid(Comp);
	if (bNowValid != bHadValidCombatComp || Comp != CachedCombatComp.Get())
	{
		CachedCombatComp = Comp;
		bHadValidCombatComp = bNowValid;
		CachedRevision = bNowValid ? Comp->GetWeaponPublicState().Revision : -1;
		CachedWeaponDef = bNowValid ? Comp->GetWeaponDefinition() : nullptr;
		CachedRejectionTotal = -1;
		RefreshUI();
		return;
	}

	if (bNowValid)
	{
		const int32 CurrentRev = Comp->GetWeaponPublicState().Revision;
		UCCB_WeaponDefinition* CurWeapon = Comp->GetWeaponDefinition();
		const int32 TotalRejections = Comp->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError)
			+ Comp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError)
			+ Comp->GetRejectionCount(ECCB_ValidationRejectionReason::AngleError)
			+ Comp->GetRejectionCount(ECCB_ValidationRejectionReason::FireRateError)
			+ Comp->GetRejectionCount(ECCB_ValidationRejectionReason::RevisionMismatch);

		if (CurrentRev != CachedRevision || CurWeapon != CachedWeaponDef.Get() || TotalRejections != CachedRejectionTotal)
		{
			CachedRevision = CurrentRev;
			CachedWeaponDef = CurWeapon;
			CachedRejectionTotal = TotalRejections;
			RefreshUI();
		}
	}
}

ACCB_ProvingGroundsCharacter* SCCB_CombatHubOverlay::GetPlayerCharacter() const
{
	return OwningPC.IsValid() ? Cast<ACCB_ProvingGroundsCharacter>(OwningPC->GetPawn()) : nullptr;
}

UCCB_CombatComponent* SCCB_CombatHubOverlay::GetCombatComponent() const
{
	ACCB_ProvingGroundsCharacter* Char = GetPlayerCharacter();
	return Char ? Char->CombatComponent.Get() : nullptr;
}

TSharedRef<SWidget> SCCB_CombatHubOverlay::BuildTopHeaderBar()
{
	return SNew(SHorizontalBox)

		// 页签 1：军械库
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.0f, 0.0f, 16.0f, 0.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity_Lambda([this]()
			{
				return ActiveTab == ECCB_HubPanelTab::Armory
					? FLinearColor(0.05f, 0.55f, 0.95f, 1.0f)
					: FLinearColor(0.12f, 0.15f, 0.22f, 1.0f);
			})
			.ContentPadding(FMargin(24.0f, 10.0f))
			.OnClicked_Lambda([this]()
			{
				SwitchToTab(ECCB_HubPanelTab::Armory);
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(MakeHubFont(18))
				.ColorAndOpacity(FLinearColor::White)
				.Text(FText::FromString(TEXT("【 军械库选枪与详情 (K) 】")))
			]
		]

		// 页签 2：枪匠改装
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.0f, 0.0f, 16.0f, 0.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity_Lambda([this]()
			{
				return ActiveTab == ECCB_HubPanelTab::Gunsmith
					? FLinearColor(0.90f, 0.55f, 0.05f, 1.0f)
					: FLinearColor(0.12f, 0.15f, 0.22f, 1.0f);
			})
			.ContentPadding(FMargin(24.0f, 10.0f))
			.OnClicked_Lambda([this]()
			{
				SwitchToTab(ECCB_HubPanelTab::Gunsmith);
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(MakeHubFont(18))
				.ColorAndOpacity(FLinearColor::White)
				.Text(FText::FromString(TEXT("【 枪匠配件改装台 (J) 】")))
			]
		]

		// 页签 3：规则与调试设置
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.0f, 0.0f, 24.0f, 0.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity_Lambda([this]()
			{
				return ActiveTab == ECCB_HubPanelTab::RulesConfig
					? FLinearColor(0.15f, 0.75f, 0.45f, 1.0f)
					: FLinearColor(0.12f, 0.15f, 0.22f, 1.0f);
			})
			.ContentPadding(FMargin(24.0f, 10.0f))
			.OnClicked_Lambda([this]()
			{
				SwitchToTab(ECCB_HubPanelTab::RulesConfig);
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(MakeHubFont(18))
				.ColorAndOpacity(FLinearColor::White)
				.Text(FText::FromString(TEXT("【 规则与调试设置 (L) 】")))
			]
		]

		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Font(MakeHubFont(14))
			.ColorAndOpacity(FLinearColor(0.7f, 0.8f, 0.9f))
			.Text_Lambda([this]()
			{
				UCCB_CombatComponent* Comp = GetCombatComponent();
				UCCB_WeaponDefinition* CurWep = Comp ? Comp->GetWeaponDefinition() : nullptr;
				const FString WepName = CurWep ? CurWep->GetName() : TEXT("未装备");
				const int32 Rev = Comp ? Comp->GetWeaponPublicState().Revision : 0;
				return FText::FromString(FString::Printf(TEXT("当前手持武器: %s  |  配置版本 Revision: #%d"), *WepName, Rev));
			})
		]

		// 关闭按钮
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(SButton)
			.ButtonColorAndOpacity(FLinearColor(0.65f, 0.15f, 0.15f, 1.0f))
			.ContentPadding(FMargin(20.0f, 10.0f))
			.OnClicked_Lambda([this]()
			{
				if (OwningPC.IsValid()) OwningPC->CloseCombatHubUI();
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(MakeHubFont(16))
				.ColorAndOpacity(FLinearColor::White)
				.Text(FText::FromString(TEXT("关闭 [ESC]")))
			]
		];
}

// ================================================================================================
// 面板一：军械库选枪与武器详情
// ================================================================================================
TSharedRef<SWidget> SCCB_CombatHubOverlay::BuildArmoryContent()
{
	UCCB_CombatComponent* CombatComp = GetCombatComponent();
	UCCB_WeaponDefinition* EquippedWeapon = CombatComp ? CombatComp->GetWeaponDefinition() : nullptr;
	if (!SelectedWeaponInArmory.IsValid()) SelectedWeaponInArmory = EquippedWeapon;

	UCCB_WeaponDefinition* PreviewWeapon = SelectedWeaponInArmory.Get();
	const auto& AllWeapons = FCCB_ProvingGroundsCatalog::GetAllWeapons();

	// 1. 左侧分类按钮 + 武器滚动列表
	TSharedRef<SHorizontalBox> FilterRow = SNew(SHorizontalBox);
	const TPair<FName, FString> Filters[] = {
		{ NAME_None, TEXT("全部") },
		{ TEXT("Firearm"), TEXT("自动/手枪") },
		{ TEXT("ShotgunSniper"), TEXT("霰弹/狙击") },
		{ TEXT("HeavyThrown"), TEXT("重武/投掷") },
		{ TEXT("Melee"), TEXT("近战") }
	};
	for (const auto& F : Filters)
	{
		const FName FilterKey = F.Key;
		FilterRow->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(SelectedCategoryFilter == FilterKey
				? FLinearColor(0.0f, 0.6f, 0.9f, 1.0f)
				: FLinearColor(0.15f, 0.18f, 0.24f, 1.0f))
			.OnClicked_Lambda([this, FilterKey]()
			{
				SelectedCategoryFilter = FilterKey;
				RefreshUI();
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(MakeHubFont(12)).Text(FText::FromString(F.Value))
			]
		];
	}

	TSharedRef<SScrollBox> WeaponListScroll = SNew(SScrollBox);
	for (const FCCB_WeaponCatalogEntry& Entry : AllWeapons)
	{
		if (!Entry.WeaponDef) continue;
		if (!SelectedCategoryFilter.IsNone() && Entry.CategoryGroup != SelectedCategoryFilter) continue;

		const bool bIsSelected = (Entry.WeaponDef == PreviewWeapon);
		const bool bIsEquipped = (Entry.WeaponDef == EquippedWeapon);
		TWeakObjectPtr<UCCB_WeaponDefinition> WeakEntryWep = Entry.WeaponDef;

		WeaponListScroll->AddSlot().Padding(0.0f, 3.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bIsSelected
				? FLinearColor(0.08f, 0.45f, 0.80f, 1.0f)
				: FLinearColor(0.08f, 0.10f, 0.15f, 0.9f))
			.ContentPadding(FMargin(14.0f, 10.0f))
			.OnClicked_Lambda([this, WeakEntryWep]()
			{
				if (WeakEntryWep.IsValid())
				{
					SelectedWeaponInArmory = WeakEntryWep;
					RefreshUI();
				}
				return FReply::Handled();
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock)
					.Font(MakeHubFont(15))
					.ColorAndOpacity(bIsEquipped ? FLinearColor(1.0f, 0.85f, 0.2f) : FLinearColor::White)
					.Text(FText::FromString(FString::Printf(TEXT("%s %s"),
						bIsEquipped ? TEXT("● [当前手持]") : TEXT("○"),
						*Entry.DisplayName.ToString())))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.Font(MakeHubFont(11))
					.ColorAndOpacity(FLinearColor(0.65f, 0.75f, 0.85f))
					.Text(FText::FromString(Entry.WeaponDef->WeaponTag.ToString()))
				]
			]
		];
	}

	// 2. 中间与右侧：选中武器的详细属性与操作
	TSharedRef<SVerticalBox> CenterBox = SNew(SVerticalBox);
	TSharedRef<SVerticalBox> RightStatsBox = SNew(SVerticalBox);

	if (PreviewWeapon)
	{
		const FCCB_WeaponCatalogEntry* FoundCatalogEntry = AllWeapons.FindByPredicate(
			[PreviewWeapon](const FCCB_WeaponCatalogEntry& E) { return E.WeaponDef == PreviewWeapon; });

		const FString TitleStr = FoundCatalogEntry ? FoundCatalogEntry->DisplayName.ToString() : PreviewWeapon->GetName();
		const FString DescStr = FoundCatalogEntry ? FoundCatalogEntry->Description.ToString() : TEXT("");

		const FCCB_WeaponHandlingConfiguration Handling = PreviewWeapon->GetResolvedHandlingConfiguration();
		const UCCB_AttackDefinition* PrimaryAttack = PreviewWeapon->AttackBindings.Num() > 0
			? PreviewWeapon->AttackBindings[0].AttackDefinition.Get()
			: nullptr;

		const float BaseDmg = PrimaryAttack ? PrimaryAttack->BaseDamage : 0.0f;
		const float Cooldown = PrimaryAttack ? PrimaryAttack->CooldownSeconds : 0.1f;
		const float RPM = Cooldown > 0.005f ? (60.0f / Cooldown) : 0.0f;

		// 计算 Sim_TTK (100HP 标准无甲 & 50甲重装场景)：完整填入真实武器伤害/射速/弹丸数/爆头倍率
		FCCB_TTKWeaponStats SimStats;
		SimStats.WeaponName = PreviewWeapon->GetFName();
		SimStats.BaseDamage = BaseDmg;
		SimStats.RoundsPerMinute = RPM;
		SimStats.PelletsPerShot = 1;
		SimStats.HeadshotMultiplier = 2.0f;
		if (PrimaryAttack)
		{
			if (const UCCB_ShotgunTargetingModule* ShotgunMod = Cast<UCCB_ShotgunTargetingModule>(PrimaryAttack->TargetingModule))
			{
				SimStats.PelletsPerShot = FMath::Max(1, ShotgunMod->PelletCount);
			}
			if (const UCCB_HitscanTargetingModule* HitscanMod = Cast<UCCB_HitscanTargetingModule>(PrimaryAttack->TargetingModule))
			{
				if (const UCCB_HitboxProfile* Profile = HitscanMod->HitboxProfile.Get())
				{
					for (const FCCB_HitRegionRule& Rule : Profile->RegionRules)
					{
						if (CCB_Tags::IsHeadHitRegion(Rule.HitRegionTag))
						{
							SimStats.HeadshotMultiplier = Rule.DamageMultiplier;
							break;
						}
					}
				}
			}
		}

		int32 ResolvedMag = 30;
		if (PreviewWeapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_SniperRifle)) ResolvedMag = 5;
		else if (PreviewWeapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_Shotgun)) ResolvedMag = 8;
		else if (PreviewWeapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_LightPistol)) ResolvedMag = 15;
		else if (PreviewWeapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_Pistol)) ResolvedMag = 15;
		else if (PreviewWeapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_HeavyMachineGun)) ResolvedMag = 100;
		else if (PreviewWeapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_RocketLauncher)) ResolvedMag = 1;
		else if (PreviewWeapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_SubmachineGun)) ResolvedMag = 30;
		else if (PreviewWeapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_Melee)) ResolvedMag = 999;
		else if (PreviewWeapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_Thrown)) ResolvedMag = 1;
		SimStats.MagazineCapacity = ResolvedMag;
		SimStats.ReloadTimeSeconds = Handling.TacticalReloadSeconds;

		FCCB_TargetScenario UnarmoredTarget;
		UnarmoredTarget.Health = 100.0f;
		UnarmoredTarget.Armor = 0.0f;
		const FCCB_SimTTKResult TTK10m = UCCB_SimulationLibrary::Sim_TTK(SimStats, UnarmoredTarget, 10.0f);

		FCCB_TargetScenario ArmoredTarget;
		ArmoredTarget.Health = 100.0f;
		ArmoredTarget.Armor = 50.0f;
		const FCCB_SimTTKResult TTK25mArmor = UCCB_SimulationLibrary::Sim_TTK(SimStats, ArmoredTarget, 25.0f);

		// 组装中间栏（操作与机制说明）
		CenterBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(22)).ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.2f))
			.Text(FText::FromString(TitleStr))
		];
		CenterBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 14.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(14)).ColorAndOpacity(FLinearColor(0.8f, 0.9f, 1.0f))
			.AutoWrapText(true)
			.Text(FText::FromString(DescStr))
		];
		CenterBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(13)).ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(FString::Printf(TEXT("• 武器标识 Tag: %s"), *PreviewWeapon->WeaponTag.ToString())))
		];
		CenterBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(13)).ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(FString::Printf(TEXT("• 装填方式: %s  |  手部挂点: %s"),
				Handling.ReloadStyle == ECCB_ReloadStyle::PerRound ? TEXT("单发逐颗装填 (PerRound)") : TEXT("整体弹匣装填 (Magazine)"),
				*PreviewWeapon->AttachSocket.ToString())))
		];
		CenterBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 20.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(13)).ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(FString::Printf(TEXT("• 支持开镜瞄准: %s  |  支持长按连发: %s"),
				PreviewWeapon->AimConfiguration.bCanAim ? TEXT("是") : TEXT("否"),
				(PrimaryAttack && PrimaryAttack->bSupportsHeldInput) ? TEXT("是") : TEXT("否"))))
		];

		TWeakObjectPtr<UCCB_WeaponDefinition> WeakPreviewWeapon = PreviewWeapon;

		// 立即装备按钮
		CenterBox->AddSlot().AutoHeight().Padding(0.0f, 8.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(FLinearColor(0.1f, 0.70f, 0.30f, 1.0f))
			.ContentPadding(FMargin(24.0f, 14.0f))
			.HAlign(HAlign_Center)
			.OnClicked_Lambda([this, WeakPreviewWeapon]()
			{
				UCCB_WeaponDefinition* Wep = WeakPreviewWeapon.Get();
				ACCB_ProvingGroundsCharacter* Char = GetPlayerCharacter();
				if (IsValid(Char) && IsValid(Wep))
				{
					Char->EquipWeaponFromArmory(Wep, -1);
					RefreshUI();
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(MakeHubFont(17)).ColorAndOpacity(FLinearColor::White)
				.Text(FText::FromString(TEXT("★ 立即装备此武器 (Equip Now)")))
			]
		];

		// 绑定到快捷栏 1~4
		CenterBox->AddSlot().AutoHeight().Padding(0.0f, 16.0f, 0.0f, 6.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(14)).ColorAndOpacity(FLinearColor(0.7f, 0.85f, 1.0f))
			.Text(FText::FromString(TEXT("或绑定至数字键快捷栏并立即装备：")))
		];

		TSharedRef<SHorizontalBox> SlotBtns = SNew(SHorizontalBox);
		for (int32 SlotIdx = 0; SlotIdx < 4; ++SlotIdx)
		{
			SlotBtns->AddSlot().FillWidth(1.0f).Padding(4.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(FLinearColor(0.16f, 0.24f, 0.38f, 1.0f))
				.ContentPadding(FMargin(8.0f, 10.0f))
				.HAlign(HAlign_Center)
				.OnClicked_Lambda([this, WeakPreviewWeapon, SlotIdx]()
				{
					UCCB_WeaponDefinition* Wep = WeakPreviewWeapon.Get();
					ACCB_ProvingGroundsCharacter* Char = GetPlayerCharacter();
					if (IsValid(Char) && IsValid(Wep))
					{
						Char->EquipWeaponFromArmory(Wep, SlotIdx);
						RefreshUI();
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(MakeHubFont(13)).ColorAndOpacity(FLinearColor::White)
					.Text(FText::FromString(FString::Printf(TEXT("快捷键 [%d]"), SlotIdx + 1)))
				]
			];
		}
		CenterBox->AddSlot().AutoHeight()[ SlotBtns ];

		// 跳转枪匠按钮
		CenterBox->AddSlot().AutoHeight().Padding(0.0f, 20.0f, 0.0f, 0.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(FLinearColor(0.85f, 0.50f, 0.05f, 1.0f))
			.ContentPadding(FMargin(20.0f, 12.0f))
			.HAlign(HAlign_Center)
			.OnClicked_Lambda([this, WeakPreviewWeapon]()
			{
				UCCB_WeaponDefinition* Wep = WeakPreviewWeapon.Get();
				ACCB_ProvingGroundsCharacter* Char = GetPlayerCharacter();
				if (IsValid(Char) && IsValid(Wep))
				{
					Char->EquipWeaponFromArmory(Wep, -1);
				}
				SwitchToTab(ECCB_HubPanelTab::Gunsmith);
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(MakeHubFont(15)).ColorAndOpacity(FLinearColor::White)
				.Text(FText::FromString(TEXT("装备并进入【枪匠配件改装台 (J)】 ->")))
			]
		];

		// 组装右侧栏（详细数值进度条与 TTK）
		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(18)).ColorAndOpacity(FLinearColor(0.2f, 0.9f, 1.0f))
			.Text(FText::FromString(TEXT("▶ 武器基准战斗参数面板")))
		];

		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			MakeStatBarRow(TEXT("单发基础伤害"), FString::Printf(TEXT("%.1f"), BaseDmg), BaseDmg / 150.0f, FLinearColor(1.0f, 0.35f, 0.2f))
		];
		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			MakeStatBarRow(TEXT("理论射速 (RPM)"), FString::Printf(TEXT("%.0f 发/分"), RPM), RPM / 1000.0f, FLinearColor(1.0f, 0.75f, 0.15f))
		];
		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			MakeStatBarRow(TEXT("开镜耗时 (ADS)"), FString::Printf(TEXT("%.2f 秒"), Handling.AimInSeconds), 1.0f - (Handling.AimInSeconds / 0.6f), FLinearColor(0.2f, 0.85f, 0.4f))
		];
		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			MakeStatBarRow(TEXT("战术换弹耗时"), FString::Printf(TEXT("%.2f 秒"), Handling.TacticalReloadSeconds), 1.0f - (Handling.TacticalReloadSeconds / 5.0f), FLinearColor(0.2f, 0.85f, 0.4f))
		];
		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			MakeStatBarRow(TEXT("腰射散布半角"), FString::Printf(TEXT("%.2f°"), Handling.HipSpreadDegrees), 1.0f - (Handling.HipSpreadDegrees / 6.0f), FLinearColor(0.3f, 0.75f, 1.0f))
		];
		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			MakeStatBarRow(TEXT("瞄准散布半角"), FString::Printf(TEXT("%.2f°"), Handling.AimedSpreadDegrees), 1.0f - (Handling.AimedSpreadDegrees / 2.5f), FLinearColor(0.3f, 0.75f, 1.0f))
		];
		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			MakeStatBarRow(TEXT("携行移速倍率"), FString::Printf(TEXT("%.0f%%"), Handling.MovementSpeedMultiplier * 100.0f), Handling.MovementSpeedMultiplier, FLinearColor(0.6f, 0.5f, 1.0f))
		];

		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 16.0f, 0.0f, 6.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(16)).ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.3f))
			.Text(FText::FromString(TEXT("▶ Sim_TTK 离线仿真评估结果:")))
		];
		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 3.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(13)).ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(FString::Printf(TEXT("• 10m 标准无甲 (100HP): 理论 TTK = %.2fs (%d 发致死 | DPS: %.0f)"),
				TTK10m.TheoreticalTTK, TTK10m.ShotsToKill, TTK10m.RawDPS)))
		];
		RightStatsBox->AddSlot().AutoHeight().Padding(0.0f, 3.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(13)).ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(FString::Printf(TEXT("• 25m 重甲目标 (100HP+50甲): 理论 TTK = %.2fs (%d 发致死)"),
				TTK25mArmor.TheoreticalTTK, TTK25mArmor.ShotsToKill)))
		];
	}

	return SNew(SHorizontalBox)
		// 左列：武器列表
		+ SHorizontalBox::Slot().FillWidth(0.30f).Padding(0.0f, 0.0f, 16.0f, 0.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)[ FilterRow ]
			+ SVerticalBox::Slot().FillHeight(1.0f)[ WeaponListScroll ]
		]
		// 中列：武器概述与操作
		+ SHorizontalBox::Slot().FillWidth(0.35f).Padding(16.0f, 0.0f)
		[
			CenterBox
		]
		// 右列：详细数值与 TTK
		+ SHorizontalBox::Slot().FillWidth(0.35f).Padding(16.0f, 0.0f, 0.0f, 0.0f)
		[
			RightStatsBox
		];
}

// ================================================================================================
// 面板二：枪匠配件改装台
// ================================================================================================
TSharedRef<SWidget> SCCB_CombatHubOverlay::BuildGunsmithContent()
{
	UCCB_CombatComponent* CombatComp = GetCombatComponent();
	UCCB_WeaponDefinition* CurWeapon = CombatComp ? CombatComp->GetWeaponDefinition() : nullptr;

	if (!CombatComp || !CurWeapon)
	{
		return SNew(SBox)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock).Font(MakeHubFont(20)).ColorAndOpacity(FLinearColor::Yellow)
				.Text(FText::FromString(TEXT("请先在【军械库】中装备一把武器后再进行配件改装。")))
			];
	}

	// 收集当前已装备的所有配件定义（供 FCCB_AttachmentRules::CheckCompatibility 检查互斥）
	TArray<const UCCB_AttachmentDefinition*> CurrentEquippedDefs;
	for (const FCCB_WeaponAttachmentState& State : CombatComp->GetWeaponPublicState().Attachments)
	{
		for (UCCB_AttachmentDefinition* Def : FCCB_ProvingGroundsCatalog::GetAllAttachments())
		{
			if (Def && Def->GetPrimaryAssetId() == State.AttachmentId)
			{
				CurrentEquippedDefs.Add(Def);
			}
		}
	}

	// 1. 左列：6 大改装槽位列表 + 一键清空
	TSharedRef<SVerticalBox> SlotsBox = SNew(SVerticalBox);
	SlotsBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
	[
		SNew(STextBlock).Font(MakeHubFont(18)).ColorAndOpacity(FLinearColor(0.2f, 0.9f, 1.0f))
		.Text(FText::FromString(TEXT("1. 选择武器改装槽位")))
	];

	for (const auto& SlotPair : FCCB_ProvingGroundsCatalog::GetStandardAttachmentSlots())
	{
		const FGameplayTag SlotTag = SlotPair.Key;
		const FText SlotLabel = SlotPair.Value;
		const bool bSlotSelected = (SelectedGunsmithSlot == SlotTag);

		FPrimaryAssetId EquippedId;
		const bool bHasEquipped = CombatComp->GetWeaponPublicState().FindAttachment(SlotTag, EquippedId) && EquippedId.IsValid();
		FString EquippedName = TEXT("○ 未安装");
		if (bHasEquipped)
		{
			for (UCCB_AttachmentDefinition* Def : FCCB_ProvingGroundsCatalog::GetAllAttachments())
			{
				if (Def && Def->GetPrimaryAssetId() == EquippedId)
				{
					EquippedName = FString::Printf(TEXT("● %s"), *Def->DisplayName.ToString());
					break;
				}
			}
		}

		SlotsBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bSlotSelected
				? FLinearColor(0.85f, 0.50f, 0.05f, 1.0f)
				: FLinearColor(0.10f, 0.13f, 0.18f, 0.9f))
			.ContentPadding(FMargin(14.0f, 12.0f))
			.OnClicked_Lambda([this, SlotTag]()
			{
				SelectedGunsmithSlot = SlotTag;
				RefreshUI();
				return FReply::Handled();
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Font(MakeHubFont(15)).ColorAndOpacity(FLinearColor::White).Text(SlotLabel)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock).Font(MakeHubFont(12))
					.ColorAndOpacity(bHasEquipped ? FLinearColor(0.3f, 1.0f, 0.5f) : FLinearColor(0.6f, 0.6f, 0.6f))
					.Text(FText::FromString(EquippedName))
				]
			]
		];
	}

	// 一键卸下所有配件（动态获取存活组件，严禁悬空 UObject* 捕获）
	SlotsBox->AddSlot().AutoHeight().Padding(0.0f, 20.0f, 0.0f, 0.0f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(FLinearColor(0.55f, 0.18f, 0.18f, 1.0f))
		.ContentPadding(FMargin(14.0f, 10.0f))
		.HAlign(HAlign_Center)
		.OnClicked_Lambda([this]()
		{
			UCCB_CombatComponent* LiveComp = GetCombatComponent();
			if (IsValid(LiveComp))
			{
				for (const auto& SlotPair : FCCB_ProvingGroundsCatalog::GetStandardAttachmentSlots())
				{
					LiveComp->RequestSetAttachment(SlotPair.Key, FPrimaryAssetId());
				}
				if (ACCB_ProvingGroundsCharacter* Char = GetPlayerCharacter(); IsValid(Char))
				{
					Char->ApplyAttachmentMagazineDelta();
				}
			}
			RefreshUI();
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Font(MakeHubFont(14)).ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(TEXT("✖ 一键卸下全部配件 (Strip All)")))
		]
	];

	// 2. 中列：当前槽位可选配件列表 + 兼容性实时预检
	TSharedRef<SVerticalBox> CandidatesBox = SNew(SVerticalBox);
	CandidatesBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
	[
		SNew(STextBlock).Font(MakeHubFont(18)).ColorAndOpacity(FLinearColor(0.2f, 0.9f, 1.0f))
		.Text(FText::FromString(FString::Printf(TEXT("2. 槽位可选配件 (%s)"), *SelectedGunsmithSlot.ToString())))
	];

	// 卸下当前槽位按钮
	CandidatesBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(FLinearColor(0.18f, 0.20f, 0.25f, 1.0f))
		.ContentPadding(FMargin(14.0f, 10.0f))
		.OnClicked_Lambda([this]()
		{
			UCCB_CombatComponent* LiveComp = GetCombatComponent();
			if (IsValid(LiveComp))
			{
				LiveComp->RequestSetAttachment(SelectedGunsmithSlot, FPrimaryAssetId());
				if (ACCB_ProvingGroundsCharacter* Char = GetPlayerCharacter(); IsValid(Char))
				{
					Char->ApplyAttachmentMagazineDelta();
				}
			}
			RefreshUI();
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Font(MakeHubFont(14)).ColorAndOpacity(FLinearColor(0.85f, 0.85f, 0.85f))
			.Text(FText::FromString(TEXT("○ 卸下此槽位配件 (Empty / Standard)")))
		]
	];

	FPrimaryAssetId CurrentSlotAttachmentId;
	CombatComp->GetWeaponPublicState().FindAttachment(SelectedGunsmithSlot, CurrentSlotAttachmentId);

	for (UCCB_AttachmentDefinition* AttachDef : FCCB_ProvingGroundsCatalog::GetAttachmentsForSlot(SelectedGunsmithSlot))
	{
		if (!AttachDef) continue;
		const FPrimaryAssetId CandidateId = AttachDef->GetPrimaryAssetId();
		const bool bIsInstalled = (CandidateId == CurrentSlotAttachmentId);

		// 调用纯逻辑规则检验兼容性
		const FCCB_AttachmentCompatibilityResult Compat = FCCB_AttachmentRules::CheckCompatibility(
			CurWeapon->Archetype, AttachDef, CurrentEquippedDefs, SelectedGunsmithSlot);

		CandidatesBox->AddSlot().AutoHeight().Padding(0.0f, 5.0f)
		[
			SNew(SButton)
			.IsEnabled(Compat.bCompatible)
			.ButtonColorAndOpacity(bIsInstalled
				? FLinearColor(0.10f, 0.60f, 0.28f, 1.0f)
				: FLinearColor(0.10f, 0.14f, 0.22f, 1.0f))
			.ContentPadding(FMargin(16.0f, 12.0f))
			.OnClicked_Lambda([this, CandidateId]()
			{
				UCCB_CombatComponent* LiveComp = GetCombatComponent();
				if (IsValid(LiveComp))
				{
					LiveComp->RequestSetAttachment(SelectedGunsmithSlot, CandidateId);
					if (ACCB_ProvingGroundsCharacter* Char = GetPlayerCharacter(); IsValid(Char))
					{
						Char->ApplyAttachmentMagazineDelta();
					}
				}
				RefreshUI();
				return FReply::Handled();
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Font(MakeHubFont(15))
					.ColorAndOpacity(bIsInstalled ? FLinearColor(1.0f, 0.9f, 0.2f) : FLinearColor::White)
					.Text(FText::FromString(FString::Printf(TEXT("%s %s"),
						bIsInstalled ? TEXT("● [已安装]") : TEXT("○ [点击安装]"),
						*AttachDef->DisplayName.ToString())))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock).Font(MakeHubFont(11))
					.ColorAndOpacity(Compat.bCompatible ? FLinearColor(0.65f, 0.85f, 1.0f) : FLinearColor(1.0f, 0.3f, 0.3f))
					.Text(FText::FromString(Compat.bCompatible
						? FString::Printf(TEXT("AssetId: %s | 兼容性检查: 通过"), *CandidateId.ToString())
						: FString::Printf(TEXT("✖ 不兼容: %s"), *Compat.FailureReason)))
				]
			]
		];
	}

	// 3. 右列：裸枪基准 vs 当前已解析属性对比
	const FCCB_WeaponHandlingConfiguration BaseHandling = CurWeapon->GetResolvedHandlingConfiguration();
	const FCCB_WeaponHandlingConfiguration ModHandling = CombatComp->GetResolvedHandlingConfiguration();
	const int32 MagDelta = CombatComp->GetAttachmentMagazineCapacityDelta();

	TSharedRef<SVerticalBox> CompareBox = SNew(SVerticalBox);
	CompareBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
	[
		SNew(STextBlock).Font(MakeHubFont(18)).ColorAndOpacity(FLinearColor(0.2f, 0.9f, 1.0f))
		.Text(FText::FromString(TEXT("3. 裸枪基准 vs 改装后实时属性对账")))
	];

	auto AddCompareRow = [&CompareBox](const TCHAR* Name, float BaseVal, float ModVal, const TCHAR* Unit, bool bLowerIsBetter)
	{
		const float Diff = ModVal - BaseVal;
		const bool bChanged = !FMath::IsNearlyZero(Diff, 0.001f);
		const bool bImproved = bLowerIsBetter ? (Diff < 0.0f) : (Diff > 0.0f);
		const FLinearColor Color = !bChanged
			? FLinearColor::White
			: (bImproved ? FLinearColor(0.2f, 1.0f, 0.4f) : FLinearColor(1.0f, 0.35f, 0.35f));

		const FString TextStr = FString::Printf(TEXT("%s:  %.2f%s  ->  %.2f%s  (%s%.2f%s)"),
			Name, BaseVal, Unit, ModVal, Unit, (Diff >= 0.0f ? TEXT("+") : TEXT("")), Diff, Unit);

		CompareBox->AddSlot().AutoHeight().Padding(0.0f, 6.0f)
		[
			SNew(STextBlock).Font(MakeHubFont(14)).ColorAndOpacity(Color).Text(FText::FromString(TextStr))
		];
	};

	AddCompareRow(TEXT("开镜耗时 (AimIn)"), BaseHandling.AimInSeconds, ModHandling.AimInSeconds, TEXT("s"), true);
	AddCompareRow(TEXT("战术换弹 (TacticalReload)"), BaseHandling.TacticalReloadSeconds, ModHandling.TacticalReloadSeconds, TEXT("s"), true);
	AddCompareRow(TEXT("空仓换弹 (EmptyReload)"), BaseHandling.EmptyReloadSeconds, ModHandling.EmptyReloadSeconds, TEXT("s"), true);
	AddCompareRow(TEXT("瞄准视场角 (AimFOV)"), BaseHandling.AimedFieldOfViewDegrees, ModHandling.AimedFieldOfViewDegrees, TEXT("°"), false);
	AddCompareRow(TEXT("瞄准散布 (AimSpread)"), BaseHandling.AimedSpreadDegrees, ModHandling.AimedSpreadDegrees, TEXT("°"), true);
	AddCompareRow(TEXT("腰射散布 (HipSpread)"), BaseHandling.HipSpreadDegrees, ModHandling.HipSpreadDegrees, TEXT("°"), true);
	AddCompareRow(TEXT("携行移速倍率 (HipMove)"), BaseHandling.MovementSpeedMultiplier, ModHandling.MovementSpeedMultiplier, TEXT("x"), false);
	AddCompareRow(TEXT("开镜移速倍率 (AdsMove)"), BaseHandling.AimingMovementSpeedMultiplier, ModHandling.AimingMovementSpeedMultiplier, TEXT("x"), false);

	CompareBox->AddSlot().AutoHeight().Padding(0.0f, 12.0f)
	[
		SNew(STextBlock).Font(MakeHubFont(15))
		.ColorAndOpacity(MagDelta > 0 ? FLinearColor(0.2f, 1.0f, 0.4f) : (MagDelta < 0 ? FLinearColor(1.0f, 0.4f, 0.4f) : FLinearColor::White))
		.Text(FText::FromString(FString::Printf(TEXT("弹匣容量修正增量: %s%d 发"), MagDelta >= 0 ? TEXT("+") : TEXT(""), MagDelta)))
	];

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(0.28f).Padding(0.0f, 0.0f, 16.0f, 0.0f)[ SlotsBox ]
		+ SHorizontalBox::Slot().FillWidth(0.36f).Padding(16.0f, 0.0f)[ CandidatesBox ]
		+ SHorizontalBox::Slot().FillWidth(0.36f).Padding(16.0f, 0.0f, 0.0f, 0.0f)[ CompareBox ];
}

TSharedRef<SWidget> SCCB_CombatHubOverlay::MakeStatBarRow(
	const FString& Label, const FString& ValueText, float NormalizedProgress, const FLinearColor& BarColor)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(STextBlock).Font(MakeHubFont(13)).ColorAndOpacity(FLinearColor(0.85f, 0.9f, 0.95f)).Text(FText::FromString(Label))
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(STextBlock).Font(MakeHubFont(13)).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(ValueText))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f, 0.0f, 4.0f)
		[
			SNew(SBox).HeightOverride(8.0f)
			[
				SNew(SProgressBar)
				.Percent(FMath::Clamp(NormalizedProgress, 0.02f, 1.0f))
				.FillColorAndOpacity(BarColor)
			]
		];
}

// ================================================================================================
// 面板三：规则控制与网络调试 (Rules & Debug Configuration)
// ================================================================================================
TSharedRef<SWidget> SCCB_CombatHubOverlay::BuildRulesConfigContent()
{
	const FCCB_LevelRulesState RulesState = OwningPC.IsValid() ? OwningPC->GetRulesState() : FCCB_LevelRulesState();

	int32 TimeErrors = 0, OriginErrors = 0, AngleErrors = 0, RateErrors = 0, RevErrors = 0;
	if (UCCB_CombatComponent* Comp = GetCombatComponent())
	{
		TimeErrors = Comp->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError);
		OriginErrors = Comp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError);
		AngleErrors = Comp->GetRejectionCount(ECCB_ValidationRejectionReason::AngleError);
		RateErrors = Comp->GetRejectionCount(ECCB_ValidationRejectionReason::FireRateError);
		RevErrors = Comp->GetRejectionCount(ECCB_ValidationRejectionReason::RevisionMismatch);
	}

	auto MakeSectionHeader = [](const FString& Title, const FLinearColor& AccentColor) -> TSharedRef<SWidget>
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock)
				.Font(MakeHubFont(17))
				.ColorAndOpacity(AccentColor)
				.Text(FText::FromString(Title))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(SSeparator)
			];
	};

	// 1. 战斗规则卡片
	TSharedRef<SVerticalBox> RulesCard = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeSectionHeader(TEXT("【 1. 战斗规则模式 (Combat Ruleset) 】"), FLinearColor(0.2f, 0.85f, 1.0f))
		];

	struct FRulesetOption
	{
		ECCB_CombatRuleSetMode Mode;
		FString Name;
		FString Desc;
	};
	const FRulesetOption RulesetOpts[] = {
		{ ECCB_CombatRuleSetMode::Competitive, TEXT("★ 标准竞技 (Competitive)"), TEXT("标准 PvP 竞技 | 友伤免疫 | 1.0x 伤害与后坐 | 0ms 延迟") },
		{ ECCB_CombatRuleSetMode::Hardcore,    TEXT("☠ 硬核写实 (Hardcore)"),    TEXT("PvP 友伤全开 | 2.0x 致命伤害与爆头 | 1.8x 高后坐 | 2.0x 硬直") },
		{ ECCB_CombatRuleSetMode::Arcade,      TEXT("⚡ 极简街机 (Arcade)"),      TEXT("极速压枪 | 0.15x 极低后坐 | 1.5x 辅助瞄准 | 激光枪低散布") },
		{ ECCB_CombatRuleSetMode::MeleeOnly,   TEXT("⚔ 近战格斗 (MeleeOnly)"),   TEXT("近战搏击 | 1.5x 近战伤害 | 招架停顿放大 | 自动配近战武器") }
	};

	for (const auto& Opt : RulesetOpts)
	{
		const bool bIsActive = (RulesState.RuleSetMode == Opt.Mode);
		RulesCard->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(bIsActive ? FLinearColor(0.05f, 0.55f, 0.95f, 1.0f) : FLinearColor(0.10f, 0.12f, 0.18f, 1.0f))
				.ContentPadding(FMargin(16.0f, 10.0f))
				.OnClicked_Lambda([this, Opt]()
				{
					if (OwningPC.IsValid()) OwningPC->ServerSetCombatRuleSetMode(Opt.Mode);
					return FReply::Handled();
				})
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock)
						.Font(MakeHubFont(15))
						.ColorAndOpacity(bIsActive ? FLinearColor::White : FLinearColor(0.85f, 0.85f, 0.85f))
						.Text(FText::FromString(Opt.Name))
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Font(MakeHubFont(12))
						.ColorAndOpacity(bIsActive ? FLinearColor(0.85f, 0.95f, 1.0f) : FLinearColor(0.6f, 0.65f, 0.7f))
						.Text(FText::FromString(Opt.Desc))
					]
				]
			];
	}

	// 2. 网络故障模拟卡片
	TSharedRef<SVerticalBox> NetCard = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeSectionHeader(TEXT("【 2. 网络故障模拟与反作弊 (Network Fault & QA) 】"), FLinearColor(1.0f, 0.65f, 0.1f))
		];

	struct FNetOption
	{
		ECCB_NetFaultMode Mode;
		FString Name;
		FString Desc;
	};
	const FNetOption NetOpts[] = {
		{ ECCB_NetFaultMode::Normal,      TEXT("● 正常网络 (Normal)"),      TEXT("0ms RTT 延迟 | 0% 丢包 | 0ms 抖动 | 本地回放即时对账") },
		{ ECCB_NetFaultMode::HighLatency, TEXT("▲ 高延迟 (+150ms RTT)"),    TEXT("模拟 150ms 跨国延迟，检验服务端历史回溯与前向补偿 (Rewind)") },
		{ ECCB_NetFaultMode::PacketLoss,  TEXT("▼ 丢包模拟 (10% Loss)"),    TEXT("模拟 10% 丢包率，检验客户端序列号确认与连续开火重发") },
		{ ECCB_NetFaultMode::Jitter,      TEXT("◆ 延迟抖动 (50ms Jitter)"),  TEXT("50ms 随机波动，检验时钟同步滑动窗口平滑滤波与防拉扯") },
		{ ECCB_NetFaultMode::OutOfOrder,  TEXT("§ 乱序包模拟 (20% Order)"),  TEXT("20% 乱序到达，检验序列号过滤、过期包丢弃与防作弊校验") }
	};

	for (const auto& Opt : NetOpts)
	{
		const bool bIsActive = (RulesState.NetFaultMode == Opt.Mode);
		NetCard->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(bIsActive ? FLinearColor(0.85f, 0.45f, 0.05f, 1.0f) : FLinearColor(0.10f, 0.12f, 0.18f, 1.0f))
				.ContentPadding(FMargin(14.0f, 8.0f))
				.OnClicked_Lambda([this, Opt]()
				{
					if (OwningPC.IsValid()) OwningPC->ServerSetNetFaultMode(Opt.Mode);
					return FReply::Handled();
				})
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock)
						.Font(MakeHubFont(14))
						.ColorAndOpacity(bIsActive ? FLinearColor::White : FLinearColor(0.85f, 0.85f, 0.85f))
						.Text(FText::FromString(Opt.Name))
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Font(MakeHubFont(12))
						.ColorAndOpacity(bIsActive ? FLinearColor(1.0f, 0.95f, 0.85f) : FLinearColor(0.6f, 0.65f, 0.7f))
						.Text(FText::FromString(Opt.Desc))
					]
				]
			];
	}

	// 注入作弊与拦截测试
	NetCard->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 10.0f, 0.0f, 6.0f)
		[
			SNew(STextBlock)
			.Font(MakeHubFont(14))
			.ColorAndOpacity(FLinearColor(1.0f, 0.8f, 0.3f))
			.Text(FText::FromString(TEXT("反作弊故障单发注入测试 (工位 7-2 映射):")))
		];

	TSharedRef<SHorizontalBox> CheatRow1 = SNew(SHorizontalBox);
	CheatRow1->AddSlot().FillWidth(1.0f).Padding(0.0f, 0.0f, 4.0f, 0.0f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(FLinearColor(0.4f, 0.12f, 0.12f, 1.0f))
		.ContentPadding(FMargin(6.0f, 6.0f))
		.OnClicked_Lambda([this]()
		{
			if (OwningPC.IsValid()) OwningPC->ServerExecuteNetFaultAction(ECCB_NetFaultAction::InjectFutureTimestamp);
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Font(MakeHubFont(12)).Text(FText::FromString(TEXT("+300s未来戳(TimeError)")))
		]
	];
	CheatRow1->AddSlot().FillWidth(1.0f).Padding(4.0f, 0.0f, 4.0f, 0.0f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(FLinearColor(0.4f, 0.12f, 0.12f, 1.0f))
		.ContentPadding(FMargin(6.0f, 6.0f))
		.OnClicked_Lambda([this]()
		{
			if (OwningPC.IsValid()) OwningPC->ServerExecuteNetFaultAction(ECCB_NetFaultAction::InjectOriginOffsetCheat);
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Font(MakeHubFont(12)).Text(FText::FromString(TEXT("+4m瞬移(OriginError)")))
		]
	];
	CheatRow1->AddSlot().FillWidth(1.0f).Padding(4.0f, 0.0f, 0.0f, 0.0f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(FLinearColor(0.4f, 0.12f, 0.12f, 1.0f))
		.ContentPadding(FMargin(6.0f, 6.0f))
		.OnClicked_Lambda([this]()
		{
			if (OwningPC.IsValid()) OwningPC->ServerExecuteNetFaultAction(ECCB_NetFaultAction::InjectSilentAimAngle);
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Font(MakeHubFont(12)).Text(FText::FromString(TEXT("180°自瞄(AngleError)")))
		]
	];
	NetCard->AddSlot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 4.0f)[ CheatRow1 ];

	TSharedRef<SHorizontalBox> CheatRow2 = SNew(SHorizontalBox);
	CheatRow2->AddSlot().FillWidth(1.0f).Padding(0.0f, 0.0f, 4.0f, 0.0f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(FLinearColor(0.4f, 0.12f, 0.12f, 1.0f))
		.ContentPadding(FMargin(6.0f, 6.0f))
		.OnClicked_Lambda([this]()
		{
			if (OwningPC.IsValid()) OwningPC->ServerExecuteNetFaultAction(ECCB_NetFaultAction::InjectSpeedHackBurst);
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Font(MakeHubFont(12)).Text(FText::FromString(TEXT("超速连发(RateError)")))
		]
	];
	CheatRow2->AddSlot().FillWidth(1.0f).Padding(4.0f, 0.0f, 4.0f, 0.0f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(FLinearColor(0.4f, 0.12f, 0.12f, 1.0f))
		.ContentPadding(FMargin(6.0f, 6.0f))
		.OnClicked_Lambda([this]()
		{
			if (OwningPC.IsValid()) OwningPC->ServerExecuteNetFaultAction(ECCB_NetFaultAction::InjectStaleRevision);
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Font(MakeHubFont(12)).Text(FText::FromString(TEXT("版本篡改(RevMismatch)")))
		]
	];
	CheatRow2->AddSlot().FillWidth(1.0f).Padding(4.0f, 0.0f, 0.0f, 0.0f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(FLinearColor(0.2f, 0.25f, 0.35f, 1.0f))
		.ContentPadding(FMargin(6.0f, 6.0f))
		.OnClicked_Lambda([this]()
		{
			if (OwningPC.IsValid()) OwningPC->ServerExecuteNetFaultAction(ECCB_NetFaultAction::ResetRejectionCounters);
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Font(MakeHubFont(12)).Text(FText::FromString(TEXT("清零拦截计数器")))
		]
	];
	NetCard->AddSlot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 8.0f)[ CheatRow2 ];

	// 拦截计数看板
	const FString TelemetryStr = FString::Printf(
		TEXT("实时反作弊拦截看板: TimeErr:%d | OriginErr:%d | AngleErr:%d | RateErr:%d | RevMismatch:%d"),
		TimeErrors, OriginErrors, AngleErrors, RateErrors, RevErrors);
	NetCard->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.04f, 0.06f, 0.10f, 0.85f))
			.Padding(FMargin(10.0f, 6.0f))
			[
				SNew(STextBlock)
				.Font(MakeHubFont(12))
				.ColorAndOpacity(FLinearColor(0.6f, 0.95f, 0.8f))
				.Text(FText::FromString(TelemetryStr))
			]
		];

	// 3. 弹道与后坐力设置
	TSharedRef<SVerticalBox> BallisticsCard = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeSectionHeader(TEXT("【 3. 弹道模型与后坐力控制 (Ballistics & Recoil) 】"), FLinearColor(0.3f, 0.95f, 0.5f))
		];

	auto MakeToggleRow = [this](const FString& Title, const FString& Desc, bool bState, TFunction<void()> OnToggle) -> TSharedRef<SWidget>
	{
		return SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.04f, 0.06f, 0.10f, 0.85f))
			.Padding(FMargin(14.0f, 10.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock)
						.Font(MakeHubFont(15))
						.ColorAndOpacity(FLinearColor::White)
						.Text(FText::FromString(Title))
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Font(MakeHubFont(12))
						.ColorAndOpacity(FLinearColor(0.65f, 0.7f, 0.75f))
						.Text(FText::FromString(Desc))
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(12.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonColorAndOpacity(bState ? FLinearColor(0.1f, 0.65f, 0.35f, 1.0f) : FLinearColor(0.25f, 0.28f, 0.35f, 1.0f))
					.ContentPadding(FMargin(18.0f, 8.0f))
					.OnClicked_Lambda([OnToggle]()
					{
						OnToggle();
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Font(MakeHubFont(14))
						.ColorAndOpacity(FLinearColor::White)
						.Text(FText::FromString(bState ? TEXT("● 开启 (ON)") : TEXT("○ 关闭 (OFF)")))
					]
				]
			];
	};

	BallisticsCard->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
	[
		MakeToggleRow(
			TEXT("物理真实弹道模式 (Physical Ballistics)"),
			TEXT("开启后手持武器切换为物理弹道步枪 (450m/s 有限弹速 + 重力下坠与阻力)；关闭为 Hitscan 即时射线"),
			RulesState.bPhysicalBallistics,
			[this, RulesState]() { if (OwningPC.IsValid()) OwningPC->ServerSetBallisticsMode(!RulesState.bPhysicalBallistics); })
	];

	BallisticsCard->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
	[
		MakeToggleRow(
			TEXT("全场弹道曳光与轨迹绘制 (Trajectory Draw)"),
			TEXT("服务器权威组播绘制全场射击实心物理弹道线与落点标记 (用于弹道下坠与跳弹肉眼观测)"),
			RulesState.bTrajectoryDraw,
			[this, RulesState]() { if (OwningPC.IsValid()) OwningPC->ServerSetTrajectoryDraw(!RulesState.bTrajectoryDraw); })
	];

	// 弹道轨迹留存时间多档位切换按钮 (1s / 3s / 8s / 15s) — 通过 Server RPC 权威同步，严禁直接写全局静态变量
	TSharedRef<SHorizontalBox> TrajectoryDurationRow = SNew(SHorizontalBox);
	const float Durations[4] = { 1.0f, 3.0f, 8.0f, 15.0f };
	const TCHAR* DurationLabels[4] = { TEXT("1秒"), TEXT("3秒"), TEXT("8秒"), TEXT("15秒") };

	for (int32 i = 0; i < 4; ++i)
	{
		const float Dur = Durations[i];
		const FText Label = FText::FromString(DurationLabels[i]);
		TrajectoryDurationRow->AddSlot().FillWidth(1.0f).Padding(i == 0 ? 0.0f : 4.0f, 0.0f, i == 3 ? 0.0f : 4.0f, 0.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity_Lambda([this, Dur]()
			{
				const float ActiveDur = OwningPC.IsValid() ? OwningPC->GetRulesState().TrajectoryDuration : 1.5f;
				return FMath::IsNearlyEqual(ActiveDur, Dur, 0.1f)
					? FLinearColor(0.1f, 0.65f, 0.35f, 1.0f)
					: FLinearColor(0.2f, 0.25f, 0.35f, 1.0f);
			})
			.ContentPadding(FMargin(6.0f, 4.0f))
			.OnClicked_Lambda([this, Dur]()
			{
				if (OwningPC.IsValid()) OwningPC->ServerSetTrajectoryDuration(Dur);
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(MakeHubFont(12))
				.ColorAndOpacity(FLinearColor::White)
				.Text(Label)
			]
		];
	}

	BallisticsCard->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.04f, 0.06f, 0.10f, 0.85f))
		.Padding(FMargin(14.0f, 8.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
			[
				SNew(STextBlock)
				.Font(MakeHubFont(13))
				.ColorAndOpacity(FLinearColor(0.7f, 0.85f, 0.95f))
				.Text(FText::FromString(FString::Printf(TEXT("弹道轨迹留存时间 (当前: %.1f 秒)"),
					RulesState.TrajectoryDuration)))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				TrajectoryDurationRow
			]
		]
	];

	BallisticsCard->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
	[
		MakeToggleRow(
			TEXT("后坐力补偿控制 (Recoil Compensation)"),
			TEXT("开启玩家反向压枪位移抵扣 (AccumulateUserCounterRecoil)；关闭将无法手动抵消镜头后坐抬升"),
			RulesState.bRecoilCompensation,
			[this, RulesState]() { if (OwningPC.IsValid()) OwningPC->ServerSetRecoilCompensation(!RulesState.bRecoilCompensation); })
	];

	// 4. 便捷调试与假人控制卡片
	TSharedRef<SVerticalBox> CheatsCard = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeSectionHeader(TEXT("【 4. 训练调试与假人控制 (Training & Cheats) 】"), FLinearColor(0.85f, 0.4f, 1.0f))
		];

	CheatsCard->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
	[
		MakeToggleRow(
			TEXT("无限弹药开关 (Infinite Ammo)"),
			TEXT("服务器权威资源拦截，射击不扣减当前弹匣子弹与备弹，免去手动频繁换弹"),
			RulesState.bInfiniteAmmo,
			[this, RulesState]() { if (OwningPC.IsValid()) OwningPC->ServerSetInfiniteAmmo(!RulesState.bInfiniteAmmo); })
	];

	CheatsCard->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
	[
		MakeToggleRow(
			TEXT("无后坐力模式 (Zero Recoil)"),
			TEXT("武器后坐力系数归零且视角镜头无抬升震颤 (激光枪体验，方便精准测量远距离散布)"),
			RulesState.bZeroRecoil,
			[this, RulesState]() { if (OwningPC.IsValid()) OwningPC->ServerSetZeroRecoil(!RulesState.bZeroRecoil); })
	];

	// 假人批量管理卡片
	TSharedRef<SBorder> DummyControlBox = SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.04f, 0.06f, 0.10f, 0.85f))
		.Padding(FMargin(14.0f, 10.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock)
				.Font(MakeHubFont(15))
				.ColorAndOpacity(FLinearColor::White)
				.Text(FText::FromString(TEXT("靶场假人一键批量控制 (Dummy Management)")))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonColorAndOpacity(FLinearColor(0.12f, 0.55f, 0.35f, 1.0f))
					.ContentPadding(FMargin(12.0f, 8.0f))
					.OnClicked_Lambda([this]()
					{
						if (OwningPC.IsValid()) OwningPC->ServerResetAllDummies();
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Font(MakeHubFont(13))
						.ColorAndOpacity(FLinearColor::White)
						.Text(FText::FromString(TEXT("▶ 一键满血复活全场假人")))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(6.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonColorAndOpacity(FLinearColor(0.65f, 0.15f, 0.15f, 1.0f))
					.ContentPadding(FMargin(12.0f, 8.0f))
					.OnClicked_Lambda([this]()
					{
						if (OwningPC.IsValid()) OwningPC->ServerSetDummyHealthPreset(0.0f, 0.0f);
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Font(MakeHubFont(13))
						.ColorAndOpacity(FLinearColor::White)
						.Text(FText::FromString(TEXT("✕ 一键清空/击杀假人")))
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonColorAndOpacity(FLinearColor(0.18f, 0.22f, 0.32f, 1.0f))
					.ContentPadding(FMargin(8.0f, 6.0f))
					.OnClicked_Lambda([this]()
					{
						if (OwningPC.IsValid()) OwningPC->ServerSetDummyHealthPreset(100.0f, 0.0f);
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(MakeHubFont(12)).Text(FText::FromString(TEXT("轻型 (100HP 无甲)")))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(4.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonColorAndOpacity(FLinearColor(0.18f, 0.22f, 0.32f, 1.0f))
					.ContentPadding(FMargin(8.0f, 6.0f))
					.OnClicked_Lambda([this]()
					{
						if (OwningPC.IsValid()) OwningPC->ServerSetDummyHealthPreset(100.0f, 50.0f);
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(MakeHubFont(12)).Text(FText::FromString(TEXT("中型 (100HP + 50甲)")))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(4.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonColorAndOpacity(FLinearColor(0.18f, 0.22f, 0.32f, 1.0f))
					.ContentPadding(FMargin(8.0f, 6.0f))
					.OnClicked_Lambda([this]()
					{
						if (OwningPC.IsValid()) OwningPC->ServerSetDummyHealthPreset(100.0f, 150.0f);
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(MakeHubFont(12)).Text(FText::FromString(TEXT("重型 (100HP + 150甲)")))
					]
				]
			]
		];

	CheatsCard->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[ DummyControlBox ];

	// 5. COD 枪械使用体感与视听表现卡片（按 World 隔离写入 UCCB_RulesetSubsystem，绝不污染其他 PIE 世界）
	const FCCB_FeatureConfig ActiveFeatureCfg = UCCB_DeveloperSettings::GetActiveConfigForWorld(OwningPC.Get());
	const FCCB_PresentationAndFeelFeatureConfig& FeelCfg = ActiveFeatureCfg.PresentationAndFeel;

	auto MutateFeelConfig = [this](TFunction<void(FCCB_PresentationAndFeelFeatureConfig&)> Mutator)
	{
		FCCB_FeatureConfig NextCfg = UCCB_DeveloperSettings::GetActiveConfigForWorld(OwningPC.Get());
		Mutator(NextCfg.PresentationAndFeel);
		if (UCCB_RulesetSubsystem* RulesSub = UCCB_RulesetSubsystem::Get(OwningPC.Get()))
		{
			RulesSub->SetWorldFeatureConfigOverride(NextCfg);
		}
		else
		{
			UCCB_DeveloperSettings::SetRuntimeFeatureConfigOverride(NextCfg);
		}
		RefreshUI();
	};

	TSharedRef<SVerticalBox> FeelLeftCol = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeSectionHeader(TEXT("【 5A. COD 镜头抖动与屏幕效果 (Camera & Screen Feel) 】"), FLinearColor(1.0f, 0.72f, 0.18f))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			MakeToggleRow(
				TEXT("二阶弹簧镜头抖动与动态越肩机位 (Camera Shake & TPS Stance)"),
				TEXT("开火镜头旋转/平移阻尼弹簧、Roll 扭转、FOV Kick、落地沉降及 [X] 左右切肩动态越肩过渡"),
				FeelCfg.bEnableCameraShakeAndKick,
				[MutateFeelConfig]() { MutateFeelConfig([](FCCB_PresentationAndFeelFeatureConfig& C) { C.bEnableCameraShakeAndKick = !C.bEnableCameraShakeAndKick; }); })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			MakeToggleRow(
				TEXT("屏幕后处理战斗视觉脉冲 (Screen Post-Process FX)"),
				TEXT("ADS 边缘聚焦暗角、单发边缘色差冲击、近失压制失焦去饱和、受击来向与残血脉动"),
				FeelCfg.bEnableScreenPostProcessFX,
				[MutateFeelConfig]() { MutateFeelConfig([](FCCB_PresentationAndFeelFeatureConfig& C) { C.bEnableScreenPostProcessFX = !C.bEnableScreenPostProcessFX; }); })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			MakeToggleRow(
				TEXT("枪口瞬态动态点光源 (Dynamic Muzzle Light)"),
				TEXT("开火瞬间 38ms 暖琥珀色动态补光点亮枪身与周边掩体（装消音器自动抑制）"),
				FeelCfg.bEnableDynamicMuzzleLight,
				[MutateFeelConfig]() { MutateFeelConfig([](FCCB_PresentationAndFeelFeatureConfig& C) { C.bEnableDynamicMuzzleLight = !C.bEnableDynamicMuzzleLight; }); })
		];

	TSharedRef<SHorizontalBox> FeelScaleRow = SNew(SHorizontalBox);
	const float ScalePresets[3] = { 0.5f, 1.0f, 1.5f };
	const TCHAR* ScaleLabels[3] = { TEXT("竞技清爽 (0.5x)"), TEXT("标准 COD (1.0x)"), TEXT("电影超强 (1.5x)") };
	for (int32 i = 0; i < 3; ++i)
	{
		const float PresetVal = ScalePresets[i];
		const FText BtnLabel = FText::FromString(ScaleLabels[i]);
		const bool bSelectedScale = FMath::IsNearlyEqual(FeelCfg.GlobalCameraShakeScale, PresetVal, 0.08f);
		FeelScaleRow->AddSlot().FillWidth(1.0f).Padding(i == 0 ? 0.0f : 4.0f, 0.0f, i == 2 ? 0.0f : 4.0f, 0.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bSelectedScale ? FLinearColor(0.85f, 0.50f, 0.08f, 1.0f) : FLinearColor(0.20f, 0.25f, 0.35f, 1.0f))
			.ContentPadding(FMargin(8.0f, 6.0f))
			.HAlign(HAlign_Center)
			.OnClicked_Lambda([MutateFeelConfig, PresetVal]()
			{
				MutateFeelConfig([PresetVal](FCCB_PresentationAndFeelFeatureConfig& C)
				{
					C.GlobalCameraShakeScale = PresetVal;
					C.GlobalScreenFXIntensity = PresetVal;
				});
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(MakeHubFont(12)).ColorAndOpacity(FLinearColor::White).Text(BtnLabel)
			]
		];
	}
	FeelLeftCol->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[ FeelScaleRow ];

	TSharedRef<SVerticalBox> FeelRightCol = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeSectionHeader(TEXT("【 5B. 分层音效、抛壳与曳光弹 (Audio & Ballistic VFX) 】"), FLinearColor(0.25f, 0.88f, 1.0f))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			MakeToggleRow(
				TEXT("无视差高速发光曳光弹 (Luminous Bullet Tracers)"),
				TEXT("从真实枪口插槽高速飞向落点的发光曳光弹束，配合受击材质火花与弹孔贴花"),
				FeelCfg.bEnableBulletTracers,
				[MutateFeelConfig]() { MutateFeelConfig([](FCCB_PresentationAndFeelFeatureConfig& C) { C.bEnableBulletTracers = !C.bEnableBulletTracers; }); })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			MakeToggleRow(
				TEXT("黄铜弹壳物理旋转抛射与落地弹跳 (Brass Shell Ejection)"),
				TEXT("机匣右侧高速翻滚抛壳，与地面碰撞回弹并触发金属弹壳清脆叮当声"),
				FeelCfg.bEnableShellEjection,
				[MutateFeelConfig]() { MutateFeelConfig([](FCCB_PresentationAndFeelFeatureConfig& C) { C.bEnableShellEjection = !C.bEnableShellEjection; }); })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			MakeToggleRow(
				TEXT("多口径分层枪声与 COD 四级命中确认音 (Layered & Hitmarker Audio)"),
				TEXT("近景瞬态+机匣机械层+远景尾音+消音器切换+拔插弹匣拉栓声+四级 2D 命中确认音效"),
				FeelCfg.bEnableLayeredWeaponAudio && FeelCfg.bEnableHitConfirmationAudio,
				[MutateFeelConfig]()
				{
					MutateFeelConfig([](FCCB_PresentationAndFeelFeatureConfig& C)
					{
						const bool bNext = !(C.bEnableLayeredWeaponAudio && C.bEnableHitConfirmationAudio);
						C.bEnableLayeredWeaponAudio = bNext;
						C.bEnableHitConfirmationAudio = bNext;
					});
				})
		];

	// 最终双列布局组装
	return SNew(SScrollBox)
		+ SScrollBox::Slot()
		.Padding(0.0f, 0.0f, 0.0f, 16.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(0.5f)
			.Padding(0.0f, 0.0f, 16.0f, 0.0f)
			[
				RulesCard
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.5f)
			.Padding(16.0f, 0.0f, 0.0f, 0.0f)
			[
				NetCard
			]
		]
		+ SScrollBox::Slot()
		.Padding(0.0f, 8.0f, 0.0f, 16.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(0.5f)
			.Padding(0.0f, 0.0f, 16.0f, 0.0f)
			[
				BallisticsCard
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.5f)
			.Padding(16.0f, 0.0f, 0.0f, 0.0f)
			[
				CheatsCard
			]
		]
		+ SScrollBox::Slot()
		.Padding(0.0f, 8.0f, 0.0f, 16.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(0.5f)
			.Padding(0.0f, 0.0f, 16.0f, 0.0f)
			[
				FeelLeftCol
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.5f)
			.Padding(16.0f, 0.0f, 0.0f, 0.0f)
			[
				FeelRightCol
			]
		];
}

