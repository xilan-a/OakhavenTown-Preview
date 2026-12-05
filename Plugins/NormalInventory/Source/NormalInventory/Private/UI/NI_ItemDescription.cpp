// Copyright @Xilan

#include "UI/NI_ItemDescription.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Solvers/NI_FontUtils.h"
#include "Solvers/NI_InventoryIconLoader.h"
#include "Styling/CoreStyle.h"
#include "Types/NI_ItemFragment.h"

void UNI_CompositeBase::Collapse()
{
	SetVisibility(ESlateVisibility::Collapsed);
}

void UNI_CompositeBase::Expand()
{
	SetVisibility(ESlateVisibility::Visible);
}

void UNI_Composite::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Children.Reset();
	if (!IsValid(WidgetTree)) return;

	WidgetTree->ForEachWidget([this](UWidget* Widget) {
		if (UNI_CompositeBase* Composite = Cast<UNI_CompositeBase>(Widget); IsValid(Composite) && Composite != this)
		{
			Children.Add(Composite);
			Composite->Collapse();
		}
	});
}

void UNI_Composite::Collapse()
{
	for (auto& Child : Children)
	{
		if (IsValid(Child)) Child->Collapse();
	}
}

void UNI_Composite::ApplyFunction(FuncType Function)
{
	for (auto& Child : Children)
	{
		if (IsValid(Child)) Child->ApplyFunction(Function);
	}
}

void UNI_Leaf::ApplyFunction(FuncType Function)
{
	Function(this);
}

void UNI_Leaf_Image::SetImageBrush(const FSlateBrush& Brush)
{
	if (!IsValid(Image_Icon)) return;

	FSlateBrush SizedBrush = Brush;
	if (!DesiredImageSize.IsNearlyZero())
	{
		SizedBrush.ImageSize = DesiredImageSize;
	}
	Image_Icon->SetBrush(SizedBrush);
}

void UNI_Leaf_Image::SetImage(UTexture2D* Texture)
{
	if (!IsValid(Image_Icon)) return;

	const FVector2D IconSize = !DesiredImageSize.IsNearlyZero()
		? DesiredImageSize
		: (!Image_Icon->GetBrush().ImageSize.IsNearlyZero() ? Image_Icon->GetBrush().ImageSize : FVector2D(64.0f, 64.0f));

	if (!IsValid(Texture))
	{
		NI_InventoryIconLoader::ApplyIconBrushAsync(this, nullptr, IconSize);
		return;
	}

	FNI_ImageFragment TempImageFragment;
	TempImageFragment.SetIcon(Texture);
	NI_InventoryIconLoader::ApplyIconBrushAsync(this, &TempImageFragment, IconSize);
}

void UNI_Leaf_Image::SetImage(const TSoftObjectPtr<UTexture2D>& Texture)
{
	if (!IsValid(Image_Icon)) return;

	const FVector2D IconSize = !DesiredImageSize.IsNearlyZero()
		? DesiredImageSize
		: (!Image_Icon->GetBrush().ImageSize.IsNearlyZero() ? Image_Icon->GetBrush().ImageSize : FVector2D(64.0f, 64.0f));

	if (Texture.IsNull())
	{
		NI_InventoryIconLoader::ApplyIconBrushAsync(this, nullptr, IconSize);
		return;
	}

	FNI_ImageFragment TempImageFragment;
	TempImageFragment.SetIcon(Texture);
	NI_InventoryIconLoader::ApplyIconBrushAsync(this, &TempImageFragment, IconSize);
}

void UNI_Leaf_Image::SetBoxSize(const FVector2D& Size)
{
	DesiredImageSize = Size;
	if (IsValid(SizeBox_Icon))
	{
		SizeBox_Icon->SetWidthOverride(Size.X);
		SizeBox_Icon->SetHeightOverride(Size.Y);
	}
}

void UNI_Leaf_Image::SetImageSize(const FVector2D& Size)
{
	DesiredImageSize = Size;
	if (IsValid(Image_Icon))
	{
		Image_Icon->SetDesiredSizeOverride(Size);
		FSlateBrush Brush = Image_Icon->GetBrush();
		Brush.ImageSize = Size;
		Image_Icon->SetBrush(Brush);
	}
}

FVector2D UNI_Leaf_Image::GetImageSize() const
{
	return IsValid(Image_Icon) ? Image_Icon->GetDesiredSize() : FVector2D::ZeroVector;
}

void UNI_Leaf_LabeledValue::NativePreConstruct()
{
	Super::NativePreConstruct();

	auto ApplyLeafFont = [](UTextBlock* TextBlock, int32 DesiredSize)
	{
		if (!IsValid(TextBlock)) return;
		const int32 ClampedSize = FMath::Max(1, DesiredSize);
		const FSlateFontInfo ExistingFont = TextBlock->GetFont();
		FSlateFontInfo FontInfo = FNI_FontUtils::MakeFontInfo(ClampedSize, TEXT("Regular"));
		if (FontInfo.HasValidFont())
		{
			FontInfo.OutlineSettings = ExistingFont.OutlineSettings;
		}
		else
		{
			FontInfo = ExistingFont;
			if (!FontInfo.HasValidFont()) FontInfo = FCoreStyle::GetDefaultFontStyle("Regular", ClampedSize);
			FontInfo.Size = ClampedSize;
		}
		TextBlock->SetFont(FontInfo);
	};

	ApplyLeafFont(Text_Label, FontSize_Label);
	ApplyLeafFont(Text_Value, FontSize_Value);
}

void UNI_Leaf_LabeledValue::SetText_Label(const FText& Text, bool bCollapse) const
{
	if (!IsValid(Text_Label)) return;

	Text_Label->SetVisibility(
		bCollapse ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	if (!bCollapse)
	{
		Text_Label->SetText(Text);
	}
}

void UNI_Leaf_LabeledValue::SetText_Value(const FText& Text, bool bCollapse) const
{
	if (!IsValid(Text_Value)) return;

	Text_Value->SetVisibility(
		bCollapse ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	if (!bCollapse)
	{
		Text_Value->SetText(Text);
	}
}

void UNI_Leaf_Text::NativePreConstruct()
{
	Super::NativePreConstruct();

	if (!IsValid(Text_LeafText)) return;

	const int32 ClampedSize = FMath::Max(1, FontSize);
	const FSlateFontInfo ExistingFont = Text_LeafText->GetFont();
	FSlateFontInfo FontInfo = FNI_FontUtils::MakeFontInfo(ClampedSize, TEXT("Regular"));
	if (FontInfo.HasValidFont())
	{
		FontInfo.OutlineSettings = ExistingFont.OutlineSettings;
	}
	else
	{
		FontInfo = ExistingFont;
		if (!FontInfo.HasValidFont()) FontInfo = FCoreStyle::GetDefaultFontStyle("Regular", ClampedSize);
		FontInfo.Size = ClampedSize;
	}
	Text_LeafText->SetFont(FontInfo);
}

void UNI_Leaf_Text::SetText(const FText& Text) const
{
	if (IsValid(Text_LeafText))
	{
		Text_LeafText->SetText(Text);
	}
}

FVector2D UNI_ItemDescription::GetBoxSize() const
{
	return IsValid(SizeBox) ? SizeBox->GetDesiredSize() : FVector2D::ZeroVector;
}

void UNI_ItemDescription::ResetDescription()
{
	Collapse();
}
