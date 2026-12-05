// Copyright @Xilan

#include "Solvers/NI_WidgetUtils.h"
#include "Components/Widget.h"
#include "Blueprint/SlateBlueprintLibrary.h"

int32 UNI_WidgetUtils::GetIndexFromPosition(const FIntPoint& Position, int32 Columns)
{
	return Position.X + Position.Y * Columns;
}

FIntPoint UNI_WidgetUtils::GetPositionFromIndex(const int32 Index, const int32 Columns)
{
	if (Index < 0 || Columns <= 0) return FIntPoint::ZeroValue;
	return FIntPoint(Index % Columns, Index / Columns);
}

FVector2D UNI_WidgetUtils::GetWidgetPosition(UWidget* Widget)
{
	if (!IsValid(Widget)) return FVector2D::ZeroVector;
	const FGeometry Geomrtry = Widget->GetCachedGeometry();

	FVector2D PixelPosition;
	FVector2D ViewportPosition;
	USlateBlueprintLibrary::LocalToViewport(Widget, Geomrtry, USlateBlueprintLibrary::GetLocalTopLeft(Geomrtry), PixelPosition, ViewportPosition);

	return ViewportPosition;
}

bool UNI_WidgetUtils::IsWithinBounds(const FVector2D& BoundaryPos, const FVector2D& WidgetSize, const FVector2D& MousePos)
{
	return MousePos.X >= BoundaryPos.X && MousePos.X <= BoundaryPos.X + WidgetSize.X
		&& MousePos.Y >= BoundaryPos.Y && MousePos.Y <= BoundaryPos.Y + WidgetSize.Y;
}

FVector2D UNI_WidgetUtils::GetWidgetSize(UWidget* Widget)
{
	if (!IsValid(Widget)) return FVector2D::ZeroVector;
	const FGeometry Geomrtry = Widget->GetCachedGeometry();
	return Geomrtry.GetLocalSize();
}

FVector2D UNI_WidgetUtils::GetClampedWidgetPosition(const FVector2D& Boundary, const FVector2D& WidgetSize, const FVector2D& MousePos)
{
	return FVector2D(
		FMath::Clamp(MousePos.X, 0.f, FMath::Max(0.f, Boundary.X - WidgetSize.X)),
		FMath::Clamp(MousePos.Y, 0.f, FMath::Max(0.f, Boundary.Y - WidgetSize.Y)));
}

int32 UNI_WidgetUtils::ComputeStackTextFontSize(int32 StackCount, float SlotWidth, int32 BaseFontSize)
{
	const int32 SafeMinFontSize = FMath::Clamp(BaseFontSize, 6, 96);
	const int32 ScaledBase = FMath::Clamp(FMath::RoundToInt(SlotWidth * 0.35f), SafeMinFontSize, 96);
	if (StackCount < 100) return ScaledBase;
	const FString CountStr = FString::FromInt(StackCount);
	const int32 DigitCount = FMath::Max(1, CountStr.Len());
	float DigitScale = 1.0f;
	if (DigitCount == 3) DigitScale = 0.85f;
	else if (DigitCount == 4) DigitScale = 0.72f;
	else if (DigitCount >= 5) DigitScale = 0.60f;
	return FMath::Clamp(FMath::RoundToInt(static_cast<float>(ScaledBase) * DigitScale), 8, 96);
}
