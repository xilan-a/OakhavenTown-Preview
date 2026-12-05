// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Styling/ISlateStyle.h"

class FSlateStyleSet;
struct FSlateBrush;

/**
 * Centralised palette, brushes and icons for the SDQ graph editor.
 * All node / panel colours are fetched from here instead of being hard-coded in widgets.
 */
class FSDQ_EditorStyle
{
public:
	static void Initialize();
	static void Shutdown();

	static const ISlateStyle& Get();
	static FName GetStyleSetName();

	/** Semantic colour lookup, e.g. "SDQ.Accent.Dialogue". Returns magenta (and ensures) for unknown keys. */
	static FLinearColor GetColor(FName Key);

	/** Wire / pin colour by pin sub-category (Next / Option / Transition / Timeout). */
	static FLinearColor GetWireColor(FName PinSubCategory);

	/** Brush lookup in the SDQ style set (returns nullptr if the style is not initialised). */
	static const FSlateBrush* GetBrush(FName Key);

private:
	static TSharedPtr<FSlateStyleSet> StyleInstance;
};
