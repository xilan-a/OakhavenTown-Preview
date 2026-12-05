// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "Utils/CGAS_ShowcaseFontUtils.h"
#include "Components/WidgetComponent.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

UFont* FCGAS_ShowcaseFontUtils::GetChineseFont()
{
	static TWeakObjectPtr<UFont> CachedFont;
	if (CachedFont.IsValid()) return CachedFont.Get();

	UFont* Loaded = LoadObject<UFont>(nullptr, TEXT("/CoreGAS/Utils/Font/NotoSansSC-Black_Font.NotoSansSC-Black_Font"));
	// 主中文字体缺失时不回退距离场字体 RobotoDistanceField（与 Slate Composite 不兼容），返回 nullptr 由调用方走 FCoreStyle 默认字体
	CachedFont = Loaded;
	return Loaded;
}

UMaterialInterface* FCGAS_ShowcaseFontUtils::GetTranslucentTextMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> CachedMat;
	if (CachedMat.IsValid()) return CachedMat.Get();

	UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultTextMaterialTranslucent.DefaultTextMaterialTranslucent"));
	CachedMat = Loaded;
	return Loaded;
}

void FCGAS_ShowcaseFontUtils::ApplyChineseFont(
	UTextRenderComponent* TextComp,
	float WorldSize,
	EHorizTextAligment HorizAlign,
	EVerticalTextAligment VertAlign)
{
	if (!TextComp) return;

	UFont* Font = GetChineseFont();
	if (Font) TextComp->SetFont(Font);

	if (UMaterialInterface* Mat = GetTranslucentTextMaterial()) TextComp->SetTextMaterial(Mat);

	const float EffectiveWorldSize = (WorldSize > 0.0f) ? WorldSize : (TextComp->WorldSize > 0.0f ? TextComp->WorldSize : 20.0f);
	TextComp->SetWorldSize(EffectiveWorldSize);
	TextComp->SetHorizontalAlignment(HorizAlign);
	TextComp->SetVerticalAlignment(VertAlign);

	if (!FSlateApplication::IsInitialized()) return;

	AActor* Owner = TextComp->GetOwner();
	if (!Owner) return;
	if (!Owner->GetWorld() || Owner->GetWorld()->bIsTearingDown) return;

	const FName TargetWidgetName = FName(*FString::Printf(TEXT("%s_3DWidget"), *TextComp->GetName()));
	UWidgetComponent* WidgetComp = nullptr;
	TArray<UWidgetComponent*> ExistingWidgets;
	Owner->GetComponents<UWidgetComponent>(ExistingWidgets);
	for (UWidgetComponent* Existing : ExistingWidgets)
	{
		if (Existing && (Existing->GetFName() == TargetWidgetName || Existing->ComponentHasTag(TargetWidgetName)))
		{
			WidgetComp = Existing;
			break;
		}
	}

	// 统一将 3D 画布水平锚点固定在中心 (Pivot.X = 0.5)，彻底避免 UE WidgetComponent -Y 轴引起的左右飞出屏幕错位
	FVector2D Pivot(0.5f, 0.5f);
	EHorizontalAlignment BoxHAlign = HAlign_Center;
	ETextJustify::Type Justify = ETextJustify::Center;

	if (HorizAlign == EHorizTextAligment::EHTA_Left)
	{
		BoxHAlign = HAlign_Fill;
		Justify = ETextJustify::Left;
	}
	else if (HorizAlign == EHorizTextAligment::EHTA_Right)
	{
		BoxHAlign = HAlign_Fill;
		Justify = ETextJustify::Right;
	}

	EVerticalAlignment BoxVAlign = VAlign_Center;
	if (VertAlign == EVerticalTextAligment::EVRTA_TextTop)
	{
		Pivot.Y = 0.0f;
		BoxVAlign = VAlign_Top;
	}
	else if (VertAlign == EVerticalTextAligment::EVRTA_TextBottom)
	{
		Pivot.Y = 1.0f;
		BoxVAlign = VAlign_Bottom;
	}

	// 根据所属 Actor 类型与组件特征自适应匹配最佳 3D 画布宽高与自动换行边界，彻底杜绝边界溢出
	float CanvasWidth = 1800.0f;
	float CanvasHeight = 900.0f;
	const FString CompName = TextComp->GetName();
	const FString OwnerClass = Owner->GetClass()->GetName();

	if (CompName.Contains(TEXT("LblComp")) || CompName.Contains(TEXT("Button")))
	{
		CanvasWidth = 450.0f;
		CanvasHeight = 120.0f;
	}
	else if (OwnerClass.Contains(TEXT("Dummy")) || CompName.Contains(TEXT("Overhead")))
	{
		CanvasWidth = 1000.0f;
		CanvasHeight = 700.0f;
	}
	else if (OwnerClass.Contains(TEXT("Console")) || CompName.Contains(TEXT("ScreenLog")))
	{
		CanvasWidth = 1200.0f;
		CanvasHeight = 650.0f;
	}
	else if (OwnerClass.Contains(TEXT("TelemetryWall")) || CompName.Contains(TEXT("ContentComp")))
	{
		CanvasWidth = 2400.0f;
		CanvasHeight = 1200.0f;
	}
	else if (OwnerClass.Contains(TEXT("Signboard")))
	{
		CanvasWidth = 1800.0f;
		CanvasHeight = 900.0f;
	}

	const float PaddingX = FMath::Clamp(CanvasWidth * 0.04f, 16.0f, 60.0f);
	const float WrapWidth = FMath::Max(200.0f, CanvasWidth - (PaddingX * 2.0f + 20.0f));
	const float BaseScale = (EffectiveWorldSize / 24.0f) * 0.34f;
	USceneComponent* AttachParent = TextComp->GetAttachParent() ? TextComp->GetAttachParent() : Owner->GetRootComponent();

	// 如果调用方原本为了左对齐偏移了 Y，自动归零到背板中心 Y=0，由内部 SBox 负责左对齐排版
	FVector FixedLoc = TextComp->GetRelativeLocation();
	if (HorizAlign == EHorizTextAligment::EHTA_Left && FMath::Abs(FixedLoc.Y) > 50.0f)
	{
		FixedLoc.Y = 0.0f;
		TextComp->SetRelativeLocation(FixedLoc);
	}

	if (!WidgetComp)
	{
		WidgetComp = NewObject<UWidgetComponent>(Owner, UWidgetComponent::StaticClass(), TargetWidgetName);
		if (WidgetComp)
		{
			WidgetComp->ComponentTags.AddUnique(FName(TEXT("ShowcaseFont3DWidget")));
			WidgetComp->ComponentTags.AddUnique(TargetWidgetName);
			WidgetComp->AttachToComponent(AttachParent, FAttachmentTransformRules::KeepRelativeTransform);
			WidgetComp->RegisterComponent();
		}
	}
	else if (!WidgetComp->IsRegistered())
	{
		WidgetComp->AttachToComponent(AttachParent, FAttachmentTransformRules::KeepRelativeTransform);
		WidgetComp->RegisterComponent();
	}

	if (WidgetComp)
	{
		WidgetComp->SetRelativeLocation(FixedLoc + FVector(2.5f, 0.0f, 0.0f));
		WidgetComp->SetRelativeRotation(TextComp->GetRelativeRotation());
		WidgetComp->SetWidgetSpace(EWidgetSpace::World);
		WidgetComp->SetTwoSided(false);
		WidgetComp->SetBlendMode(EWidgetBlendMode::Transparent);
		WidgetComp->SetTickWhenOffscreen(false);
		WidgetComp->SetDrawSize(FVector2D(CanvasWidth, CanvasHeight));
		WidgetComp->SetRelativeScale3D(FVector(BaseScale, BaseScale, BaseScale));
		WidgetComp->SetPivot(Pivot);

		static TWeakObjectPtr<UMaterialInterface> TranslucentMat;
		if (!TranslucentMat.IsValid()) TranslucentMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
		if (TranslucentMat.IsValid()) WidgetComp->SetMaterial(0, TranslucentMat.Get());

		if (!WidgetComp->GetSlateWidget().IsValid())
		{
			const int32 FontSize = (EffectiveWorldSize >= 26.0f) ? 48 : (EffectiveWorldSize >= 18.0f ? 38 : 30);
			FSlateFontInfo FontInfo = Font ? FSlateFontInfo(Font, FontSize) : FCoreStyle::GetDefaultFontStyle("Bold", FontSize);
			FontInfo.OutlineSettings = FFontOutlineSettings(2, FLinearColor(0.0f, 0.0f, 0.0f, 0.95f));

			TWeakObjectPtr<UTextRenderComponent> WeakComp(TextComp);
			const FText FallbackText = TextComp->Text;
			TSharedRef<SWidget> WrappedWidget =
				SNew(SBox)
				.WidthOverride(CanvasWidth)
				.HeightOverride(CanvasHeight)
				.HAlign(BoxHAlign)
				.VAlign(BoxVAlign)
				.Padding(FMargin(PaddingX, 8.0f))
				[
					SNew(STextBlock)
					.Text_Lambda([WeakComp, FallbackText]()
					{
						if (WeakComp.IsValid()) return WeakComp->Text;
						return FallbackText;
					})
					.Font(FontInfo)
					.ColorAndOpacity_Lambda([WeakComp]()
					{
						if (WeakComp.IsValid()) return FSlateColor(FLinearColor(WeakComp->TextRenderColor));
						return FSlateColor(FLinearColor::White);
					})
					.ShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.98f))
					.ShadowOffset(FVector2D(2.0f, 2.0f))
					.AutoWrapText(true)
					.WrapTextAt(WrapWidth)
					.Justification(Justify)
				];

			WidgetComp->SetSlateWidget(WrappedWidget);
		}
		WidgetComp->SetVisibility(true);
		WidgetComp->SetHiddenInGame(false);
		WidgetComp->RequestRenderUpdate();
	}

	TextComp->SetVisibility(false, false);
}

void FCGAS_ShowcaseFontUtils::DestroyChineseFontWidget(UTextRenderComponent* TextComp)
{
	if (!TextComp) return;
	AActor* Owner = TextComp->GetOwner();
	if (!Owner) return;

	const FName TargetWidgetName = FName(*FString::Printf(TEXT("%s_3DWidget"), *TextComp->GetName()));
	TArray<UWidgetComponent*> ExistingWidgets;
	Owner->GetComponents<UWidgetComponent>(ExistingWidgets);
	for (UWidgetComponent* Existing : ExistingWidgets)
	{
		if (Existing && (Existing->GetFName() == TargetWidgetName || Existing->ComponentHasTag(TargetWidgetName)))
		{
			Existing->DestroyComponent();
		}
	}
}
