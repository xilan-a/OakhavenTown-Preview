// Copyright Vinipi Studios 2024. All rights reserved.

#include "UI/EI_PromptUserWidget.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Data/EI_InteractionKey.h"
#include "Settings/EI_InteractionSettings.h"
#include "CommonActionWidget.h"
#include "EnhancedInputSubsystems.h"
#include "InputCoreTypes.h"
#include "InputAction.h"
#include "Components/TextBlock.h"
#include "Components/ProgressBar.h"
#include "Components/Widget.h"
#include "Engine/Font.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

#define LOCTEXT_NAMESPACE "EI_PromptUserWidget"

namespace EIPromptFontInternal
{
	static UFont* ResolveConfiguredFallbackChineseFont()
	{
		if (IsRunningDedicatedServer()) return nullptr;

		const TSoftObjectPtr<UFont>& ConfiguredFont = UEI_InteractionSettings::GetActiveConfig().FallbackChineseFont;
		if (ConfiguredFont.IsNull()) return nullptr;

		static FSoftObjectPath CachedFontPath;
		static TWeakObjectPtr<UFont> CachedFont;
		static bool bAttemptedLoad = false;

		const FSoftObjectPath DesiredPath = ConfiguredFont.ToSoftObjectPath();
		if (CachedFontPath != DesiredPath)
		{
			CachedFontPath = DesiredPath;
			CachedFont.Reset();
			bAttemptedLoad = false;
		}

		if (CachedFont.IsValid()) return CachedFont.Get();
		if (bAttemptedLoad) return nullptr;

		bAttemptedLoad = true;
		UFont* LoadedFont = ConfiguredFont.LoadSynchronous();
		CachedFont = LoadedFont;
		return LoadedFont;
	}

	static void ApplyFallbackChineseFontIfUnset(UTextBlock* TextBlock, int32 DefaultSize)
	{
		if (IsRunningDedicatedServer() || !IsValid(TextBlock)) return;

		FSlateFontInfo FontInfo = TextBlock->GetFont();
		// 仅当 TextBlock 未配置有效字体时才应用兜底字体，且严禁运行期修改磁盘 UFont 资产，完整保留原有排版属性
		if (FontInfo.FontObject != nullptr || FontInfo.CompositeFont.IsValid()) return;

		UFont* FallbackFont = ResolveConfiguredFallbackChineseFont();
		if (!IsValid(FallbackFont)) return;

		FontInfo.FontObject = FallbackFont;
		if (FontInfo.Size <= 0.f) FontInfo.Size = static_cast<float>(DefaultSize);
		TextBlock->SetFont(FontInfo);
	}

	static UEI_InteractorComponent* ResolveOwningInteractor(const UUserWidget* Widget)
	{
		if (!IsValid(Widget)) return nullptr;

		// 优先严格使用 GetOwningPlayer()（严禁回退 GetFirstPlayerController 破坏分屏隔离）
		if (APlayerController* PC = Widget->GetOwningPlayer())
		{
			if (UEI_InteractorComponent* PCInteractor = PC->FindComponentByClass<UEI_InteractorComponent>()) return PCInteractor;
			if (APawn* Pawn = PC->GetPawn())
			{
				if (UEI_InteractorComponent* PawnInteractor = Pawn->FindComponentByClass<UEI_InteractorComponent>()) return PawnInteractor;
			}
		}

		if (UEI_InteractorComponent* OuterInteractor = Widget->GetTypedOuter<UEI_InteractorComponent>()) return OuterInteractor;
		if (APawn* OuterPawn = Widget->GetTypedOuter<APawn>())
		{
			if (UEI_InteractorComponent* PawnInteractor = OuterPawn->FindComponentByClass<UEI_InteractorComponent>()) return PawnInteractor;
		}
		if (APlayerController* OuterPC = Widget->GetTypedOuter<APlayerController>())
		{
			if (UEI_InteractorComponent* PCInteractor = OuterPC->FindComponentByClass<UEI_InteractorComponent>()) return PCInteractor;
			if (APawn* Pawn = OuterPC->GetPawn())
			{
				if (UEI_InteractorComponent* PawnInteractor = Pawn->FindComponentByClass<UEI_InteractorComponent>()) return PawnInteractor;
			}
		}
		return nullptr;
	}

	static FText ResolveFallbackHintTextForAction(const UUserWidget* Widget, const UInputAction* InputAction, const FText& DefaultHintText)
	{
		if (IsValid(Widget) && IsValid(InputAction))
		{
			if (APlayerController* PC = Widget->GetOwningPlayer())
			{
				if (PC->IsLocalController())
				{
					if (ULocalPlayer* LP = PC->GetLocalPlayer())
					{
						if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
						{
							const TArray<FKey> MappedKeys = Subsystem->QueryKeysMappedToAction(InputAction);
							if (MappedKeys.Num() > 0 && MappedKeys[0].IsValid())
							{
								return MappedKeys[0].GetDisplayName(false);
							}
						}
					}
				}
			}
		}
		return DefaultHintText;
	}
}

UEI_PromptUserWidget::UEI_PromptUserWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, DefaultFallbackHintText(LOCTEXT("DefaultFallbackKeyHint", "E"))
{
}

void UEI_PromptUserWidget::InitializeReferences_Implementation(UEI_InteractableComponent* InteractableComponent)
{
	if (!IsValid(InteractableComponent)) return;

	// 先解绑旧目标并更新 BoundInteractableComponent，再刷新文本/按键/模式，避免 SetInteractionMode 读到旧目标状态
	if (BoundInteractableComponent.IsValid() && BoundInteractableComponent.Get() != InteractableComponent)
	{
		BoundInteractableComponent->OnInteractionPercentageUpdated.RemoveDynamic(this, &UEI_PromptUserWidget::HandlePercentageUpdated);
		BoundInteractableComponent->OnUpdateWidgetInfo.RemoveDynamic(this, &UEI_PromptUserWidget::HandleWidgetInfoUpdated);
	}

	BoundInteractableComponent = InteractableComponent;
	bIsCurrentlyLocked = false;
	CachedDenyReason = FText::GetEmpty();

	InteractableComponent->OnInteractionPercentageUpdated.RemoveDynamic(this, &UEI_PromptUserWidget::HandlePercentageUpdated);
	InteractableComponent->OnInteractionPercentageUpdated.AddDynamic(this, &UEI_PromptUserWidget::HandlePercentageUpdated);
	InteractableComponent->OnUpdateWidgetInfo.RemoveDynamic(this, &UEI_PromptUserWidget::HandleWidgetInfoUpdated);
	InteractableComponent->OnUpdateWidgetInfo.AddDynamic(this, &UEI_PromptUserWidget::HandleWidgetInfoUpdated);

	RefreshTextDisplay(InteractableComponent);
	RefreshKeyDisplay(InteractableComponent);
	SetInteractionMode(InteractableComponent->GetInteractionType());
	SetInteractionProgress(InteractableComponent->GetNormalizedProgress());
}

void UEI_PromptUserWidget::HandleWidgetInfoUpdated(UEI_InteractableComponent* Interactable)
{
	if (!IsValid(Interactable)) return;
	if (BoundInteractableComponent.IsValid() && BoundInteractableComponent.Get() != Interactable) return;

	RefreshTextDisplay(Interactable);
	RefreshKeyDisplay(Interactable);
	SetInteractionMode(Interactable->GetInteractionType());
}

void UEI_PromptUserWidget::HandlePercentageUpdated(float Percentage, UEI_InteractableComponent* Interactable)
{
	if (BoundInteractableComponent.IsValid() && IsValid(Interactable) && BoundInteractableComponent.Get() != Interactable) return;

	SetInteractionProgress(Percentage);
	if (Background && BoundInteractableComponent.IsValid())
	{
		const EEI_InteractionType CurrentType = BoundInteractableComponent->GetInteractionType();
		if (CurrentType == EEI_InteractionType::EIT_PressAndHold)
		{
			const ESlateVisibility BackgroundVisibility = (Percentage > 0.f || BoundInteractableComponent->GetNormalizedProgress() > 0.f)
				? ESlateVisibility::HitTestInvisible
				: ESlateVisibility::Collapsed;
			Background->SetVisibility(BackgroundVisibility);
		}
	}
}

void UEI_PromptUserWidget::NativeDestruct()
{
	if (BoundInteractableComponent.IsValid())
	{
		BoundInteractableComponent->OnInteractionPercentageUpdated.RemoveDynamic(this, &UEI_PromptUserWidget::HandlePercentageUpdated);
		BoundInteractableComponent->OnUpdateWidgetInfo.RemoveDynamic(this, &UEI_PromptUserWidget::HandleWidgetInfoUpdated);
		BoundInteractableComponent.Reset();
	}
	bIsCurrentlyLocked = false;
	CachedDenyReason = FText::GetEmpty();
	CachedInteractionOptions.Reset();
	Super::NativeDestruct();
}

void UEI_PromptUserWidget::UpdateLockState_Implementation(bool bIsLocked, const FText& DenyReason)
{
	bIsCurrentlyLocked = bIsLocked;
	CachedDenyReason = bIsLocked ? DenyReason : FText::GetEmpty();

	if (bIsLocked && !DenyReason.IsEmpty() && Tooltip)
	{
		EIPromptFontInternal::ApplyFallbackChineseFontIfUnset(Tooltip, 12);
		Tooltip->SetText(DenyReason);
		Tooltip->SetVisibility(ESlateVisibility::HitTestInvisible);
		return;
	}

	if (BoundInteractableComponent.IsValid())
	{
		RefreshTextDisplay(BoundInteractableComponent.Get());
	}
}

void UEI_PromptUserWidget::UpdateTimedWindowParameters_Implementation(float WindowStart, float WindowEnd, float SweetSpotStart, float SweetSpotEnd)
{
	CachedTimedWindowStart = FMath::Clamp(WindowStart, 0.f, 1.f);
	CachedTimedWindowEnd = FMath::Clamp(FMath::Max(CachedTimedWindowStart, WindowEnd), 0.f, 1.f);
	CachedTimedSweetSpotStart = FMath::Clamp(SweetSpotStart, CachedTimedWindowStart, CachedTimedWindowEnd);
	CachedTimedSweetSpotEnd = FMath::Clamp(FMath::Max(CachedTimedSweetSpotStart, SweetSpotEnd), CachedTimedWindowStart, CachedTimedWindowEnd);

	if (BoundInteractableComponent.IsValid() && BoundInteractableComponent->GetInteractionType() == EEI_InteractionType::EIT_TimedWindow)
	{
		SetInteractionMode(EEI_InteractionType::EIT_TimedWindow);
	}
}

void UEI_PromptUserWidget::UpdateInteractionOptions_Implementation(const TArray<FEI_InteractionOption>& Options)
{
	CachedInteractionOptions = Options;

	if (BoundInteractableComponent.IsValid())
	{
		RefreshTextDisplay(BoundInteractableComponent.Get());
		SetInteractionMode(BoundInteractableComponent->GetInteractionType());
	}
}

void UEI_PromptUserWidget::SetInteractionProgress(float InPercent)
{
	if (ProgressBar) ProgressBar->SetPercent(FMath::Clamp(InPercent, 0.f, 1.f));
}

void UEI_PromptUserWidget::SetInteractionMode(EEI_InteractionType InteractionType)
{
	if (!Background) return;
	const bool bShowBackground = (InteractionType != EEI_InteractionType::EIT_Press) &&
		(InteractionType != EEI_InteractionType::EIT_PressAndHold || (BoundInteractableComponent.IsValid() && BoundInteractableComponent->GetNormalizedProgress() > 0.f));
	const ESlateVisibility BackgroundVisibility = bShowBackground
		? ESlateVisibility::HitTestInvisible
		: ESlateVisibility::Collapsed;
	Background->SetVisibility(BackgroundVisibility);
}

void UEI_PromptUserWidget::RefreshKeyDisplay(UEI_InteractableComponent* InteractableComponent)
{
	if (IsRunningDedicatedServer() || !IsValid(InteractableComponent)) return;

	if (KeyPanel)
	{
		KeyPanel->SetVisibility(ESlateVisibility::HitTestInvisible);
		KeyPanel->SetRenderOpacity(1.f);
	}

	UEI_InteractionKey* InteractionKey = InteractableComponent->GetResolvedInteractionKey();
	if (!IsValid(InteractionKey))
	{
		if (const UEI_InteractionSettings* Settings = UEI_InteractionSettings::Get())
		{
			InteractionKey = Settings->LoadDefaultInteractionKey();
		}
	}

	UInputAction* InputAction = IsValid(InteractionKey) ? InteractionKey->GetInputAction() : nullptr;

	// 严禁在 UI 层创建或泄露 DynamicIMC；改为委托 InteractorComponent 单例管理并在 EndPlay 卸载
	if (UEI_InteractionSettings::GetActiveConfig().bEnableDynamicDefaultKeyMapping && IsValid(InputAction))
	{
		if (UEI_InteractorComponent* OwningInteractor = EIPromptFontInternal::ResolveOwningInteractor(this))
		{
			OwningInteractor->EnsureFallbackInputMappingForAction(InputAction);
		}
	}

	bool bHasValidShortcutIcon = false;
	if (Shortcut)
	{
		Shortcut->SetRenderOpacity(1.f);

		if (IsValid(InputAction) && Shortcut->GetEnhancedInputAction() != InputAction)
		{
			Shortcut->SetEnhancedInputAction(InputAction);
		}

		const FSlateBrush IconBrush = Shortcut->GetIcon();
		bHasValidShortcutIcon = IsValid(InputAction)
			&& IconBrush.DrawAs != ESlateBrushDrawType::NoDrawType
			&& IconBrush.GetResourceObject() != nullptr;
		Shortcut->SetVisibility(bHasValidShortcutIcon ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	// 当 Shortcut 图标有效显示时自动折叠 Hint，避免图标与兜底文本叠层
	if (Hint)
	{
		if (bHasValidShortcutIcon)
		{
			Hint->SetVisibility(ESlateVisibility::Collapsed);
		}
		else
		{
			Hint->SetVisibility(ESlateVisibility::HitTestInvisible);
			Hint->SetRenderOpacity(1.f);
			if (UTextBlock* HintText = Cast<UTextBlock>(Hint))
			{
				EIPromptFontInternal::ApplyFallbackChineseFontIfUnset(HintText, 14);
				HintText->SetText(EIPromptFontInternal::ResolveFallbackHintTextForAction(this, InputAction, DefaultFallbackHintText));
			}
		}
	}
}

void UEI_PromptUserWidget::RefreshTextDisplay(UEI_InteractableComponent* InteractableComponent)
{
	if (IsRunningDedicatedServer() || !IsValid(InteractableComponent)) return;

	const FEI_InteractableData& Data = InteractableComponent->GetInteractableData();
	const FText EffectiveDisplayText = InteractableComponent->GetEffectiveDisplayText();
	FText EffectiveTooltipText = (bIsCurrentlyLocked && !CachedDenyReason.IsEmpty())
		? CachedDenyReason
		: Data.TooltipText;

	// 多动作交互模式（InteractionOptions 非空且未锁定）：动态展示全部可选模式并高亮当前滚轮选中项
	if (!bIsCurrentlyLocked && UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions && Data.InteractionOptions.Num() > 0)
	{
		const FGameplayTag ActiveTag = InteractableComponent->GetActiveInteractionOptionTag();
		const bool bPrimaryActive = !ActiveTag.IsValid() || !Data.FindOptionByTag(ActiveTag);

		TArray<FString> OptionLabels;
		OptionLabels.Reserve(Data.InteractionOptions.Num() + 1);

		const FString PrimaryLabel = Data.DisplayText.IsEmpty() ? TEXT("交互") : Data.DisplayText.ToString();
		OptionLabels.Add(bPrimaryActive ? FString::Printf(TEXT("[▶ %s]"), *PrimaryLabel) : PrimaryLabel);

		for (const FEI_InteractionOption& Opt : Data.InteractionOptions)
		{
			const FString OptLabel = Opt.DisplayText.IsEmpty() ? Opt.OptionTag.ToString() : Opt.DisplayText.ToString();
			const bool bOptActive = !bPrimaryActive && Opt.OptionTag == ActiveTag;
			OptionLabels.Add(bOptActive ? FString::Printf(TEXT("[▶ %s]"), *OptLabel) : OptLabel);
		}

		const FString SwitchBar = FString::Join(OptionLabels, TEXT("  |  "));
		EffectiveTooltipText = FText::Format(
			LOCTEXT("MultiOptionSwitchTooltip", "{0}  （滚轮切换）"),
			FText::FromString(SwitchBar));
	}

	if (DisplayText)
	{
		EIPromptFontInternal::ApplyFallbackChineseFontIfUnset(DisplayText, 16);
		DisplayText->SetText(EffectiveDisplayText);
	}
	if (TextBorder)
	{
		TextBorder->SetVisibility(EffectiveDisplayText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (Tooltip)
	{
		EIPromptFontInternal::ApplyFallbackChineseFontIfUnset(Tooltip, 12);
		Tooltip->SetText(EffectiveTooltipText);
		Tooltip->SetVisibility(EffectiveTooltipText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

#undef LOCTEXT_NAMESPACE
