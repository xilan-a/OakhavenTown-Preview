// Copyright @Xilan

#include "UI/NI_ItemPopUp.h"
#include "Components/Button.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/SizeBox.h"
#include "Solvers/NI_FontUtils.h"

void UNI_ItemPopUp::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (Button_Split)
	{
		Button_Split->OnClicked.AddDynamic(this, &UNI_ItemPopUp::SplitButtonClicked);
	}
	if (Button_Drop)
	{
		Button_Drop->OnClicked.AddDynamic(this, &UNI_ItemPopUp::DropButtonClicked);
	}
	if (Button_Consume)
	{
		Button_Consume->OnClicked.AddDynamic(this, &UNI_ItemPopUp::ConsumeButtonClicked);
	}
	if (Button_Open)
	{
		if (Button_Consume) Button_Open->SetStyle(Button_Consume->GetStyle());
		UTextBlock* OpenText = Cast<UTextBlock>(Button_Open->GetChildAt(0));
		if (!OpenText) OpenText = Cast<UTextBlock>(GetWidgetFromName(TEXT("TextBlock_Open")));
		if (OpenText)
		{
			const FSlateFontInfo OpenFont = FNI_FontUtils::MakeFontInfo(13, TEXT("Bold"));
			if (OpenFont.HasValidFont()) OpenText->SetFont(OpenFont);
		}
		Button_Open->OnClicked.AddDynamic(this, &UNI_ItemPopUp::OpenButtonClicked);
		CollapseOpenButton();
	}
	if (Slider_Split)
	{
		Slider_Split->SetStepSize(1.0f);
		Slider_Split->OnValueChanged.AddDynamic(this, &UNI_ItemPopUp::SliderValueChanged);
		Slider_Split->OnMouseCaptureBegin.AddDynamic(this, &UNI_ItemPopUp::HandleSliderMouseCaptureBegin);
		Slider_Split->OnMouseCaptureEnd.AddDynamic(this, &UNI_ItemPopUp::HandleSliderMouseCaptureEnd);
	}
}

void UNI_ItemPopUp::NativeDestruct()
{
	bIsSliderCapturing = false;
	OnPopUpDestructed.Broadcast(this);
	Super::NativeDestruct();
}

void UNI_ItemPopUp::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);
	if (bIsSliderCapturing || (IsValid(Slider_Split) && Slider_Split->HasMouseCapture())) return;
	if (InMouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton)) return;
	RemoveFromParent();
}

int32 UNI_ItemPopUp::GetSplitAmount() const
{
	if (!IsValid(Slider_Split)) return 0;
	return FMath::RoundToInt(Slider_Split->GetValue());
}

void UNI_ItemPopUp::SplitButtonClicked()
{
	if (OnSplit.ExecuteIfBound(GetSplitAmount(), GridIndex))
	{
		RemoveFromParent();
	}
}

void UNI_ItemPopUp::DropButtonClicked()
{
	if (OnDrop.ExecuteIfBound(GridIndex))
	{
		RemoveFromParent();
	}
}

void UNI_ItemPopUp::ConsumeButtonClicked()
{
	if (OnConsume.ExecuteIfBound(GridIndex))
	{
		RemoveFromParent();
	}
}

void UNI_ItemPopUp::OpenButtonClicked()
{
	if (!OnOpen.ExecuteIfBound(GridIndex)) return;
	RemoveFromParent();
}

void UNI_ItemPopUp::SliderValueChanged(float Value)
{
	if (!IsValid(Text_SplitAmount)) return;
	Text_SplitAmount->SetText(FText::AsNumber(FMath::RoundToInt(Value)));
}

void UNI_ItemPopUp::HandleSliderMouseCaptureBegin()
{
	bIsSliderCapturing = true;
}

void UNI_ItemPopUp::HandleSliderMouseCaptureEnd()
{
	bIsSliderCapturing = false;
}

void UNI_ItemPopUp::CollapseSplitButton() const
{
	if (Button_Split)
	{
		Button_Split->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (Slider_Split)
	{
		Slider_Split->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (Text_SplitAmount)
	{
		Text_SplitAmount->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UNI_ItemPopUp::CollapseConsumeButton() const
{
	if (Button_Consume)
	{
		Button_Consume->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UNI_ItemPopUp::CollapseOpenButton() const
{
	if (!Button_Open) return;
	Button_Open->SetVisibility(ESlateVisibility::Collapsed);
}

void UNI_ItemPopUp::ShowSplitButton() const
{
	if (Button_Split)
	{
		Button_Split->SetVisibility(ESlateVisibility::Visible);
	}
	if (Slider_Split)
	{
		Slider_Split->SetVisibility(ESlateVisibility::Visible);
	}
	if (Text_SplitAmount)
	{
		Text_SplitAmount->SetVisibility(ESlateVisibility::Visible);
	}
}

void UNI_ItemPopUp::ShowConsumeButton() const
{
	if (Button_Consume)
	{
		Button_Consume->SetVisibility(ESlateVisibility::Visible);
	}
}

void UNI_ItemPopUp::ShowOpenButton() const
{
	if (!Button_Open) return;
	Button_Open->SetVisibility(ESlateVisibility::Visible);
}

void UNI_ItemPopUp::SetSliderParams(const float Max, const float Value) const
{
	const float SafeMax = FMath::Max(1.0f, FMath::RoundToFloat(Max));
	const float SafeValue = FMath::Clamp(FMath::RoundToFloat(Value), 1.0f, SafeMax);
	if (IsValid(Slider_Split))
	{
		Slider_Split->SetStepSize(1.0f);
		Slider_Split->SetMinValue(1.0f);
		Slider_Split->SetMaxValue(SafeMax);
		Slider_Split->SetValue(SafeValue);
	}
	if (IsValid(Text_SplitAmount))
	{
		Text_SplitAmount->SetText(FText::AsNumber(FMath::RoundToInt(SafeValue)));
	}
}

FVector2D UNI_ItemPopUp::GetBoxSize() const
{
	const FVector2D FallbackSize(160.0f, 120.0f);
	if (!SizeBox_Root) return FallbackSize;

	SizeBox_Root->ForceLayoutPrepass();
	FVector2D BoxSize = SizeBox_Root->GetDesiredSize();
	const float WidthOverride = SizeBox_Root->GetWidthOverride();
	const float HeightOverride = SizeBox_Root->GetHeightOverride();

	if (WidthOverride > KINDA_SMALL_NUMBER) BoxSize.X = FMath::Max(BoxSize.X, WidthOverride);
	if (HeightOverride > KINDA_SMALL_NUMBER) BoxSize.Y = FMath::Max(BoxSize.Y, HeightOverride);
	if (BoxSize.X <= KINDA_SMALL_NUMBER) BoxSize.X = FallbackSize.X;
	if (BoxSize.Y <= KINDA_SMALL_NUMBER) BoxSize.Y = FallbackSize.Y;

	return BoxSize;
}
