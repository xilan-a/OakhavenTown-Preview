#include "UI/CCB_CombatStatusWidget.h"

#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	TStrongObjectPtr<UFont> GCachedTransientChineseFont;
	TWeakObjectPtr<UFont> GCachedAssetChineseFont;
	TWeakObjectPtr<UMaterialInterface> GCachedWidgetTranslucentMat;
	bool bGAttemptedChineseFontLoad = false;

	bool HasValidDefaultTypeface(const UFont* Font)
	{
		if (!Font || Font->FontCacheType != EFontCacheType::Runtime) return false;
		const FCompositeFont& Composite = Font->GetInternalCompositeFont();
		if (Composite.DefaultTypeface.Fonts.IsEmpty()) return false;
		const FFontData& PrimaryFont = Composite.DefaultTypeface.Fonts[0].Font;
		if (PrimaryFont.GetFontFaceAsset() != nullptr) return true;
		const FString& Filename = PrimaryFont.GetFontFilename();
		return !Filename.IsEmpty() && FPaths::FileExists(Filename);
	}
}

void UCCB_CombatStatusWidget::CleanupCachedResources()
{
	GCachedTransientChineseFont.Reset();
	GCachedAssetChineseFont.Reset();
	GCachedWidgetTranslucentMat.Reset();
	bGAttemptedChineseFontLoad = false;
}

UFont* UCCB_CombatStatusWidget::GetChineseFont()
{
	if (GCachedAssetChineseFont.IsValid()) return GCachedAssetChineseFont.Get();
	if (GCachedTransientChineseFont.IsValid()) return GCachedTransientChineseFont.Get();

	if (!bGAttemptedChineseFontLoad)
	{
		bGAttemptedChineseFontLoad = true;
		// 仅加载 CoreCombat 自包含中文字体，严禁跨插件探测或原地篡改引擎 Roboto 资产
		if (UFont* PluginFont = LoadObject<UFont>(nullptr, TEXT("/CoreCombat/Utils/Font/NotoSansSC-Black_Font.NotoSansSC-Black_Font")))
		{
			if (HasValidDefaultTypeface(PluginFont))
			{
				GCachedAssetChineseFont = PluginFont;
				return PluginFont;
			}
		}
	}

	// 构造独占的临时 Runtime UFont（绝不修改共享资产，且在 ShutdownModule 中安全释放）
	UFont* TransientFont = NewObject<UFont>(GetTransientPackage(), NAME_None, RF_Transient);
	if (!TransientFont) return nullptr;

	TransientFont->FontCacheType = EFontCacheType::Runtime;
	TransientFont->LegacyFontSize = 11;

	FCompositeFont& MutableComposite = TransientFont->GetMutableInternalCompositeFont();
	if (UFontFace* PluginFace = LoadObject<UFontFace>(nullptr, TEXT("/CoreCombat/Utils/Font/NotoSansSC-Black.NotoSansSC-Black")))
	{
		MutableComposite.DefaultTypeface.Fonts.Reset();
		for (const TCHAR* FaceName : { TEXT("Default"), TEXT("Regular"), TEXT("Bold") })
		{
			FTypefaceEntry& Entry = MutableComposite.DefaultTypeface.Fonts.AddDefaulted_GetRef();
			Entry.Name = FName(FaceName);
			Entry.Font = FFontData(PluginFace);
		}
	}

	FString FallbackTtfPath = FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansFallback.ttf");
	if (!FPaths::FileExists(FallbackTtfPath))
	{
		FallbackTtfPath = FPaths::EngineContentDir() / TEXT("Slate/Fonts/Roboto-Regular.ttf");
	}
	if (FPaths::FileExists(FallbackTtfPath))
	{
		if (MutableComposite.DefaultTypeface.Fonts.IsEmpty())
		{
			for (const TCHAR* FaceName : { TEXT("Default"), TEXT("Regular"), TEXT("Bold") })
			{
				FTypefaceEntry& Entry = MutableComposite.DefaultTypeface.Fonts.AddDefaulted_GetRef();
				Entry.Name = FName(FaceName);
				Entry.Font = FFontData(FallbackTtfPath, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
			}
		}

		MutableComposite.FallbackTypeface.Typeface.Fonts.Reset();
		FTypefaceEntry& FallbackEntry = MutableComposite.FallbackTypeface.Typeface.Fonts.AddDefaulted_GetRef();
		FallbackEntry.Name = TEXT("Default");
		FallbackEntry.Font = FFontData(FallbackTtfPath, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
	}

	GCachedTransientChineseFont.Reset(TransientFont);
	return TransientFont;
}

void UCCB_CombatStatusWidget::ApplyChinese3DText(UTextRenderComponent* TextComp, float WorldSize)
{
	if (!TextComp) return;
	if (IsRunningDedicatedServer()) return;

	const float EffectiveWorldSize = (WorldSize > 0.0f) ? WorldSize : (TextComp->WorldSize > 0.0f ? TextComp->WorldSize : 26.0f);
	TextComp->SetWorldSize(EffectiveWorldSize);

	if (!FSlateApplication::IsInitialized()) return;

	AActor* Owner = TextComp->GetOwner();
	if (!Owner) return;

	UWidgetComponent* WidgetComp = nullptr;
	for (USceneComponent* Child : TextComp->GetAttachChildren())
	{
		if (UWidgetComponent* ExistingWidget = Cast<UWidgetComponent>(Child))
		{
			if (ExistingWidget->ComponentHasTag(FName(TEXT("LevelFont3DWidget"))))
			{
				WidgetComp = ExistingWidget;
				break;
			}
		}
	}

	const EHorizTextAligment HorizAlign = TextComp->HorizontalAlignment;
	const EVerticalTextAligment VertAlign = TextComp->VerticalAlignment;

	FVector2D Pivot(0.5f, 0.5f);
	ETextJustify::Type Justify = ETextJustify::Center;
	if (HorizAlign == EHorizTextAligment::EHTA_Left)
	{
		Pivot.X = 0.0f;
		Justify = ETextJustify::Left;
	}
	else if (HorizAlign == EHorizTextAligment::EHTA_Right)
	{
		Pivot.X = 1.0f;
		Justify = ETextJustify::Right;
	}

	EVerticalAlignment SlateVAlign = VAlign_Center;
	if (VertAlign == EVerticalTextAligment::EVRTA_TextTop)
	{
		Pivot.Y = 0.0f;
		SlateVAlign = VAlign_Top;
	}
	else if (VertAlign == EVerticalTextAligment::EVRTA_TextBottom)
	{
		Pivot.Y = 1.0f;
		SlateVAlign = VAlign_Bottom;
	}

	const int32 FontSize = (EffectiveWorldSize >= 90.0f) ? 52 : 44;
	const float BaseScale = (EffectiveWorldSize / static_cast<float>(FontSize)) * 0.40f;

	const bool bNewlyCreated = (WidgetComp == nullptr);
	if (!WidgetComp)
	{
		const FName WidgetName = MakeUniqueObjectName(Owner, UWidgetComponent::StaticClass(), FName(*FString::Printf(TEXT("%s_3DWidget"), *TextComp->GetName())));
		WidgetComp = NewObject<UWidgetComponent>(Owner, UWidgetComponent::StaticClass(), WidgetName);
		if (WidgetComp)
		{
			WidgetComp->ComponentTags.AddUnique(FName(TEXT("LevelFont3DWidget")));
			WidgetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			WidgetComp->SetCollisionResponseToAllChannels(ECR_Ignore);
			WidgetComp->SetGenerateOverlapEvents(false);
			WidgetComp->SetWidgetSpace(EWidgetSpace::World);
			WidgetComp->SetTwoSided(true);
			WidgetComp->SetDrawSize(FVector2D(1800.0f, 750.0f));
			WidgetComp->SetBlendMode(EWidgetBlendMode::Transparent);
			WidgetComp->SetTickWhenOffscreen(true);
			WidgetComp->AttachToComponent(TextComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			WidgetComp->SetRelativeLocation(FVector(2.0f, 0.0f, 0.0f));
			WidgetComp->SetRelativeRotation(FRotator::ZeroRotator);
			WidgetComp->RegisterComponent();
		}
	}

	if (WidgetComp)
	{
		WidgetComp->SetRelativeScale3D(FVector(BaseScale, BaseScale, BaseScale));
		WidgetComp->SetPivot(Pivot);

		if (!GCachedWidgetTranslucentMat.IsValid())
		{
			GCachedWidgetTranslucentMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
		}
		if (GCachedWidgetTranslucentMat.IsValid() && WidgetComp->GetMaterial(0) != GCachedWidgetTranslucentMat.Get())
		{
			WidgetComp->SetMaterial(0, GCachedWidgetTranslucentMat.Get());
		}

		// 已有绑定 Lambda 的 Slate 控件时仅请求刷新，严禁每次受击/变色重复重建 STextBlock
		if (bNewlyCreated || !WidgetComp->GetSlateWidget().IsValid())
		{
			UFont* Font = GetChineseFont();
			FSlateFontInfo FontInfo = Font ? FSlateFontInfo(Font, FontSize) : FCoreStyle::GetDefaultFontStyle("Bold", FontSize);
			FontInfo.OutlineSettings = FFontOutlineSettings(2, FLinearColor(0.0f, 0.0f, 0.0f, 0.95f));

			TWeakObjectPtr<UTextRenderComponent> WeakComp(TextComp);
			TSharedRef<STextBlock> TextBlock = SNew(STextBlock)
				.Text_Lambda([WeakComp]()
				{
					if (WeakComp.IsValid()) return WeakComp->Text;
					return FText::GetEmpty();
				})
				.Font(FontInfo)
				.ColorAndOpacity_Lambda([WeakComp]()
				{
					if (WeakComp.IsValid()) return FSlateColor(FLinearColor(WeakComp->TextRenderColor));
					return FSlateColor(FLinearColor::White);
				})
				.ShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.95f))
				.ShadowOffset(FVector2D(2.0f, 2.0f))
				.AutoWrapText(true)
				.Justification(Justify);

			TSharedRef<SWidget> RootWidget = SNew(SBox)
				.HAlign(HAlign_Fill)
				.VAlign(SlateVAlign)
				[
					TextBlock
				];

			WidgetComp->SetSlateWidget(RootWidget);
		}

		WidgetComp->SetVisibility(true);
		WidgetComp->SetHiddenInGame(false);
		WidgetComp->RequestRenderUpdate();
	}

	TextComp->SetHiddenInGame(true);
	TextComp->SetVisibility(false);
}

void UCCB_CombatStatusWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UFont* Font = GetChineseFont())
	{
		if (HealthText) HealthText->SetFont(FSlateFontInfo(Font, 11));
		if (DamageText) DamageText->SetFont(FSlateFontInfo(Font, 13));
	}
	RefreshHealthDisplay();
	RefreshDamageDisplay();
}

void UCCB_CombatStatusWidget::SetHealth(
	const float CurrentHealth,
	const float MaxHealth)
{
	CachedCurrentHealth = FMath::Max(CurrentHealth, 0.0f);
	CachedMaxHealth = FMath::Max(MaxHealth, 0.0f);
	RefreshHealthDisplay();
}

void UCCB_CombatStatusWidget::SetPoise(
	const float CurrentPoise,
	const float MaxPoise,
	const bool bBroken)
{
	CachedCurrentPoise = FMath::Max(CurrentPoise, 0.0f);
	CachedMaxPoise = FMath::Max(MaxPoise, 0.0f);
	bCachedPoiseBroken = bBroken;
	RefreshHealthDisplay();
}

void UCCB_CombatStatusWidget::ShowDamage(const float Damage)
{
	CachedDamage = FMath::Max(Damage, 0.0f);
	bDamageVisible = true;
	RefreshDamageDisplay();
}

void UCCB_CombatStatusWidget::HideDamage()
{
	bDamageVisible = false;
	RefreshDamageDisplay();
}

void UCCB_CombatStatusWidget::RefreshHealthDisplay()
{
	const float HealthPercent = CachedMaxHealth > KINDA_SMALL_NUMBER
		? FMath::Clamp(CachedCurrentHealth / CachedMaxHealth, 0.0f, 1.0f)
		: 0.0f;
	if (HealthBar)
	{
		HealthBar->SetPercent(HealthPercent);
		HealthBar->SetFillColorAndOpacity(FLinearColor::LerpUsingHSV(
			FLinearColor(0.85f, 0.03f, 0.02f, 1.0f),
			FLinearColor(0.05f, 0.85f, 0.12f, 1.0f),
			HealthPercent));
	}
	if (HealthText)
	{
		if (CachedMaxPoise > 0.0f)
		{
			const FString BrokenSuffix = bCachedPoiseBroken ? TEXT(" 【破防硬直!】") : TEXT("");
			HealthText->SetText(FText::FromString(FString::Printf(
				TEXT("HP %d/%d | 韧性 %d/%d%s"),
				FMath::RoundToInt(CachedCurrentHealth),
				FMath::RoundToInt(CachedMaxHealth),
				FMath::RoundToInt(CachedCurrentPoise),
				FMath::RoundToInt(CachedMaxPoise),
				*BrokenSuffix)));
		}
		else
		{
			HealthText->SetText(FText::Format(
				NSLOCTEXT("CCB_CombatStatusWidget", "HealthFormat", "HP {0} / {1}"),
				FText::AsNumber(FMath::RoundToInt(CachedCurrentHealth)),
				FText::AsNumber(FMath::RoundToInt(CachedMaxHealth))));
		}
	}
}

void UCCB_CombatStatusWidget::RefreshDamageDisplay()
{
	if (!DamageText) return;

	DamageText->SetVisibility(
		bDamageVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (bDamageVisible)
	{
		DamageText->SetText(FText::Format(
			NSLOCTEXT("CCB_CombatStatusWidget", "DamageFormat", "-{0}"),
			FText::AsNumber(FMath::RoundToInt(CachedDamage))));
	}
}
