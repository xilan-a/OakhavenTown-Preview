// Copyright @Xilan. Showcase Level & QA Testbed Font Utilities.

#include "Utils/GWM_LevelFontUtils.h"
#include "Components/WidgetComponent.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "UObject/UObjectThreadContext.h"

namespace GWM_LevelFontUtilsInternal
{
	static const FName TagLevelFont3DWidget(TEXT("LevelFont3DWidget"));
	static constexpr float DefaultMaxWrapWidth = 1200.0f;

	static TSoftObjectPtr<UFont>& GetConfiguredRuntimeFontAsset()
	{
		static TSoftObjectPtr<UFont> ConfiguredAsset(FSoftObjectPath(TEXT("/GeneralWorldMap/GeneralWorldMapLevel/Font/NotoSansSC-Black_Font.NotoSansSC-Black_Font")));
		return ConfiguredAsset;
	}

	static TWeakObjectPtr<UFont> CachedRuntimeSlateFont;
	static bool bHasAttemptedRuntimeFontLoad = false;

	static TWeakObjectPtr<UFont> CachedOfflineSDFFont;
	static bool bHasAttemptedOfflineFontLoad = false;

	static TWeakObjectPtr<UMaterialInterface> CachedTranslucentTextMat;
	static bool bHasAttemptedTextMatLoad = false;

	static TWeakObjectPtr<UMaterialInterface> CachedWidget3DTranslucentMat;
	static bool bHasAttemptedWidgetMatLoad = false;

	static bool IsInObjectConstruction()
	{
		return FUObjectThreadContext::Get().IsInConstructor > 0;
	}

	static bool IsDedicatedServerContext(const UWorld* World)
	{
		if (IsRunningDedicatedServer()) return true;
		if (World && World->IsNetMode(NM_DedicatedServer)) return true;
		return false;
	}

	static UWidgetComponent* FindAttached3DWidget(const UTextRenderComponent* TextComp)
	{
		if (!TextComp) return nullptr;

		for (USceneComponent* Child : TextComp->GetAttachChildren())
		{
			if (UWidgetComponent* ExistingWidget = Cast<UWidgetComponent>(Child))
			{
				if (ExistingWidget->ComponentHasTag(TagLevelFont3DWidget)) return ExistingWidget;
			}
		}
		return nullptr;
	}
}

void FGWM_LevelFontUtils::SetRuntimeChineseFontAsset(const TSoftObjectPtr<UFont>& InFontAsset)
{
	GWM_LevelFontUtilsInternal::GetConfiguredRuntimeFontAsset() = InFontAsset;
	GWM_LevelFontUtilsInternal::CachedRuntimeSlateFont.Reset();
	GWM_LevelFontUtilsInternal::bHasAttemptedRuntimeFontLoad = false;
}

UFont* FGWM_LevelFontUtils::GetRuntimeSlateChineseFont()
{
	if (GWM_LevelFontUtilsInternal::CachedRuntimeSlateFont.IsValid()) return GWM_LevelFontUtilsInternal::CachedRuntimeSlateFont.Get();
	if (GWM_LevelFontUtilsInternal::bHasAttemptedRuntimeFontLoad) return nullptr;
	if (GWM_LevelFontUtilsInternal::IsInObjectConstruction()) return nullptr;
	if (IsRunningDedicatedServer()) return nullptr;

	GWM_LevelFontUtilsInternal::bHasAttemptedRuntimeFontLoad = true;

	const TSoftObjectPtr<UFont>& ConfiguredFont = GWM_LevelFontUtilsInternal::GetConfiguredRuntimeFontAsset();
	UFont* Loaded = ConfiguredFont.IsNull() ? nullptr : ConfiguredFont.LoadSynchronous();
	if (Loaded && Loaded->FontCacheType == EFontCacheType::Runtime)
	{
		GWM_LevelFontUtilsInternal::CachedRuntimeSlateFont = Loaded;
		return Loaded;
	}

	return nullptr;
}

UFont* FGWM_LevelFontUtils::GetOfflineTextRenderFont()
{
	if (GWM_LevelFontUtilsInternal::CachedOfflineSDFFont.IsValid()) return GWM_LevelFontUtilsInternal::CachedOfflineSDFFont.Get();
	if (GWM_LevelFontUtilsInternal::bHasAttemptedOfflineFontLoad) return nullptr;
	if (GWM_LevelFontUtilsInternal::IsInObjectConstruction()) return nullptr;
	if (IsRunningDedicatedServer()) return nullptr;

	GWM_LevelFontUtilsInternal::bHasAttemptedOfflineFontLoad = true;

	UFont* Loaded = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField"));
	if (Loaded && Loaded->FontCacheType == EFontCacheType::Offline)
	{
		GWM_LevelFontUtilsInternal::CachedOfflineSDFFont = Loaded;
		return Loaded;
	}

	return nullptr;
}

UFont* FGWM_LevelFontUtils::GetSharedChineseFont()
{
	return GetRuntimeSlateChineseFont();
}

UMaterialInterface* FGWM_LevelFontUtils::GetTranslucentTextMaterial()
{
	if (GWM_LevelFontUtilsInternal::CachedTranslucentTextMat.IsValid()) return GWM_LevelFontUtilsInternal::CachedTranslucentTextMat.Get();
	if (GWM_LevelFontUtilsInternal::bHasAttemptedTextMatLoad) return nullptr;
	if (GWM_LevelFontUtilsInternal::IsInObjectConstruction()) return nullptr;
	if (IsRunningDedicatedServer()) return nullptr;

	GWM_LevelFontUtilsInternal::bHasAttemptedTextMatLoad = true;

	UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultTextMaterialTranslucent.DefaultTextMaterialTranslucent"));
	GWM_LevelFontUtilsInternal::CachedTranslucentTextMat = Loaded;
	return Loaded;
}

UMaterialInterface* FGWM_LevelFontUtils::GetWidget3DTranslucentMaterial()
{
	if (GWM_LevelFontUtilsInternal::CachedWidget3DTranslucentMat.IsValid()) return GWM_LevelFontUtilsInternal::CachedWidget3DTranslucentMat.Get();
	if (GWM_LevelFontUtilsInternal::bHasAttemptedWidgetMatLoad) return nullptr;
	if (GWM_LevelFontUtilsInternal::IsInObjectConstruction()) return nullptr;
	if (IsRunningDedicatedServer()) return nullptr;

	GWM_LevelFontUtilsInternal::bHasAttemptedWidgetMatLoad = true;

	UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
	GWM_LevelFontUtilsInternal::CachedWidget3DTranslucentMat = Loaded;
	return Loaded;
}

void FGWM_LevelFontUtils::ConfigureTextLabel(
	UTextRenderComponent* TextComp,
	float WorldSize,
	EHorizTextAligment HorizAlign,
	const FColor& Color,
	EVerticalTextAligment VertAlign)
{
	if (!TextComp) return;

	TextComp->SetWorldSize(WorldSize);
	TextComp->SetHorizontalAlignment(HorizAlign);
	TextComp->SetVerticalAlignment(VertAlign);
	TextComp->SetTextRenderColor(Color);

	// 严禁在构造期、CDO/Archetype 或 DedicatedServer 上触发运行期 LoadObject
	if (GWM_LevelFontUtilsInternal::IsInObjectConstruction()) return;
	if (TextComp->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) return;
	if (GWM_LevelFontUtilsInternal::IsDedicatedServerContext(TextComp->GetWorld())) return;

	if (UFont* OfflineFont = GetOfflineTextRenderFont()) TextComp->SetFont(OfflineFont);
	if (UMaterialInterface* Mat = GetTranslucentTextMaterial()) TextComp->SetTextMaterial(Mat);
}

void FGWM_LevelFontUtils::ApplyChineseFont(
	UTextRenderComponent* TextComp,
	float WorldSize,
	EHorizTextAligment HorizAlign,
	const FColor& Color,
	EVerticalTextAligment VertAlign)
{
	if (!TextComp) return;

	ConfigureTextLabel(TextComp, WorldSize, HorizAlign, Color, VertAlign);

	if (GWM_LevelFontUtilsInternal::IsInObjectConstruction()) return;
	if (TextComp->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) return;

	UWorld* World = TextComp->GetWorld();
	if (GWM_LevelFontUtilsInternal::IsDedicatedServerContext(World)) return;
	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer()) return;

	AActor* Owner = TextComp->GetOwner();
	if (!Owner || Owner->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) return;

	UWidgetComponent* WidgetComp = GWM_LevelFontUtilsInternal::FindAttached3DWidget(TextComp);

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

	const float EffectiveWorldSize = (WorldSize > 0.0f) ? WorldSize : (TextComp->WorldSize > 0.0f ? TextComp->WorldSize : 20.0f);
	const int32 FontSize = (EffectiveWorldSize >= 24.0f) ? 44 : 26;
	const float BaseScale = (EffectiveWorldSize / static_cast<float>(FontSize)) * 0.36f;

	if (!WidgetComp)
	{
		const FName WidgetName = MakeUniqueObjectName(Owner, UWidgetComponent::StaticClass(), FName(*FString::Printf(TEXT("%s_3DWidget"), *TextComp->GetName())));
		WidgetComp = NewObject<UWidgetComponent>(Owner, UWidgetComponent::StaticClass(), WidgetName);
		if (WidgetComp)
		{
			WidgetComp->ComponentTags.AddUnique(GWM_LevelFontUtilsInternal::TagLevelFont3DWidget);
			WidgetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			WidgetComp->SetCollisionResponseToAllChannels(ECR_Ignore);
			WidgetComp->SetGenerateOverlapEvents(false);
			WidgetComp->SetWidgetSpace(EWidgetSpace::World);
			WidgetComp->SetTwoSided(true);
			WidgetComp->SetBlendMode(EWidgetBlendMode::Transparent);
			WidgetComp->SetManuallyRedraw(true);
			WidgetComp->SetTickWhenOffscreen(false);
			WidgetComp->SetTickMode(ETickMode::Disabled);
			WidgetComp->SetDrawAtDesiredSize(true);
			Owner->AddInstanceComponent(WidgetComp);
			WidgetComp->AttachToComponent(TextComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			WidgetComp->SetRelativeLocation(FVector(2.0f, 0.0f, 0.0f));
			WidgetComp->SetRelativeRotation(FRotator::ZeroRotator);
			WidgetComp->RegisterComponent();
		}
	}

	if (WidgetComp)
	{
		const float MaxWrapWidth = GWM_LevelFontUtilsInternal::DefaultMaxWrapWidth;
		WidgetComp->SetManuallyRedraw(true);
		WidgetComp->SetTickWhenOffscreen(false);
		WidgetComp->SetTickMode(ETickMode::Disabled);
		WidgetComp->SetDrawAtDesiredSize(true);
		WidgetComp->SetDrawSize(FVector2D(MaxWrapWidth, 256.0f));
		WidgetComp->SetRelativeScale3D(FVector(BaseScale, BaseScale, BaseScale));
		WidgetComp->SetPivot(Pivot);
		WidgetComp->SetBlendMode(EWidgetBlendMode::Transparent);

		if (UMaterialInterface* WidgetTranslucentMat = GetWidget3DTranslucentMaterial())
		{
			WidgetComp->SetMaterial(0, WidgetTranslucentMat);
		}

		// 仅使用验证通过的 Runtime Slate 字体，绝不将离线 SDF 字体喂给 STextBlock
		UFont* RuntimeFont = GetRuntimeSlateChineseFont();
		FSlateFontInfo FontInfo = RuntimeFont ? FSlateFontInfo(RuntimeFont, FontSize) : FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), FontSize);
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
			.WrapTextAt(MaxWrapWidth - 12.0f)
			.AutoWrapText(false)
			.Justification(Justify);

		TSharedRef<SWidget> RootWidget = SNew(SBox)
			.HAlign(HAlign_Fill)
			.VAlign(SlateVAlign)
			.Padding(FMargin(6.0f, 4.0f))
			.MaxDesiredWidth(MaxWrapWidth)
			[
				TextBlock
			];

		WidgetComp->SetSlateWidget(RootWidget);
		WidgetComp->SetVisibility(true);
		WidgetComp->RequestRenderUpdate();
	}

	TextComp->SetVisibility(false);
}

void FGWM_LevelFontUtils::RequestTextRedraw(UTextRenderComponent* TextComp)
{
	if (!TextComp) return;
	if (UWidgetComponent* WidgetComp = GWM_LevelFontUtilsInternal::FindAttached3DWidget(TextComp))
	{
		WidgetComp->RequestRenderUpdate();
	}
}

void FGWM_LevelFontUtils::SetChineseText(UTextRenderComponent* TextComp, const FText& NewText)
{
	if (!TextComp) return;
	TextComp->SetText(NewText);
	RequestTextRedraw(TextComp);
}
