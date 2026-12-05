// Copyright @Xilan

#include "Workbench/Style/SDQ_EditorStyle.h"

#include "Interfaces/IPluginManager.h"
#include "Localization/SDQ_EditorLoc.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateTypes.h"
#include "Workbench/SDQ_EditorGraphSchema.h"
#include "Workbench/SGraphNode_SDQ.h"
#include "Workbench/Widgets/SDQ_NodeWidgetHelpers.h"

namespace SDQEditorStyleInternal
{
	static FLinearColor Hex(const TCHAR* InHex, float Alpha = 1.0f)
	{
		FLinearColor Color = FLinearColor::FromSRGBColor(FColor::FromHex(InHex));
		Color.A = Alpha;
		return Color;
	}

	static const TMap<FName, FLinearColor>& GetPalette()
	{
		static const TMap<FName, FLinearColor> Palette = []()
		{
			TMap<FName, FLinearColor> P;
			P.Add(TEXT("SDQ.Accent.Dialogue"), Hex(TEXT("3A9BFF")));
			P.Add(TEXT("SDQ.Accent.Quest"), Hex(TEXT("F2A93B")));
			P.Add(TEXT("SDQ.Accent.Terminal.Success"), Hex(TEXT("3FCB73")));
			P.Add(TEXT("SDQ.Accent.Terminal.Fail"), Hex(TEXT("E05555")));
			P.Add(TEXT("SDQ.Accent.Entry"), Hex(TEXT("2EA043")));
			P.Add(TEXT("SDQ.Accent.AutoSkip"), FLinearColor(0.4f, 0.9f, 1.0f, 1.0f));
			P.Add(TEXT("SDQ.Wire.Next"), Hex(TEXT("5BB8F5")));
			P.Add(TEXT("SDQ.Wire.Option"), Hex(TEXT("F2C14E")));
			P.Add(TEXT("SDQ.Wire.Transition"), Hex(TEXT("F28B3B")));
			P.Add(TEXT("SDQ.Wire.Timeout"), Hex(TEXT("E05555")));
			P.Add(TEXT("SDQ.Wire.Default"), Hex(TEXT("5BB8F5")));
			P.Add(TEXT("SDQ.Surface.0"), Hex(TEXT("15181D"), 0.96f));
			P.Add(TEXT("SDQ.Surface.1"), Hex(TEXT("1C2027"), 0.96f));
			P.Add(TEXT("SDQ.Surface.2"), Hex(TEXT("242A33"), 0.96f));
			P.Add(TEXT("SDQ.Text.Primary"), FLinearColor(1.0f, 1.0f, 1.0f, 0.95f));
			P.Add(TEXT("SDQ.Text.Secondary"), FLinearColor(1.0f, 1.0f, 1.0f, 0.72f));
			P.Add(TEXT("SDQ.Text.Muted"), FLinearColor(1.0f, 1.0f, 1.0f, 0.45f));
			P.Add(TEXT("SDQ.Tint.Dimmed"), FLinearColor(1.0f, 1.0f, 1.0f, 0.4f));
			P.Add(TEXT("SDQ.Icon.Delete"), FLinearColor(0.9f, 0.4f, 0.4f, 1.0f));
			P.Add(TEXT("SDQ.Severity.Error"), FLinearColor(1.0f, 0.4f, 0.4f, 1.0f));
			P.Add(TEXT("SDQ.Severity.Warning"), FLinearColor(1.0f, 0.8f, 0.3f, 1.0f));
			P.Add(TEXT("SDQ.Severity.Info"), FLinearColor(0.5f, 0.8f, 1.0f, 1.0f));
			P.Add(TEXT("SDQ.Chip.Action"), Hex(TEXT("1F5A37")));
			P.Add(TEXT("SDQ.Chip.Action.Text"), Hex(TEXT("86F0AE")));
			P.Add(TEXT("SDQ.Chip.Condition"), Hex(TEXT("1E4268")));
			P.Add(TEXT("SDQ.Chip.Condition.Text"), Hex(TEXT("8FCBFF")));
			P.Add(TEXT("SDQ.Chip.Failure"), Hex(TEXT("63252A")));
			P.Add(TEXT("SDQ.Chip.Failure.Text"), Hex(TEXT("FF9B9B")));
			P.Add(TEXT("SDQ.Chip.Neutral"), Hex(TEXT("2E3541")));
			P.Add(TEXT("SDQ.Chip.Neutral.Text"), Hex(TEXT("C9D2DE")));
			P.Add(TEXT("SDQ.Chip.Lock"), Hex(TEXT("5E4A1B")));
			P.Add(TEXT("SDQ.Chip.Lock.Text"), Hex(TEXT("FFD27A")));
			return P;
		}();
		return Palette;
	}
}

TSharedPtr<FSlateStyleSet> FSDQ_EditorStyle::StyleInstance;

FName FSDQ_EditorStyle::GetStyleSetName()
{
	static const FName StyleSetName(TEXT("SDQEditorStyle"));
	return StyleSetName;
}

void FSDQ_EditorStyle::Initialize()
{
	if (StyleInstance.IsValid()) return;

	StyleInstance = MakeShared<FSlateStyleSet>(GetStyleSetName());

	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("SimpleDialogue_Quest")))
	{
		StyleInstance->SetContentRoot(Plugin->GetBaseDir() / TEXT("Resources") / TEXT("Icons"));
	}

	const FVector2f Icon16(16.0f, 16.0f);
	StyleInstance->Set("SDQ.Icon.Action", new FSlateVectorImageBrush(StyleInstance->RootToContentDir(TEXT("SDQ_Action"), TEXT(".svg")), Icon16));
	StyleInstance->Set("SDQ.Icon.Timer", new FSlateVectorImageBrush(StyleInstance->RootToContentDir(TEXT("SDQ_Timer"), TEXT(".svg")), Icon16));
	StyleInstance->Set("SDQ.Icon.NPC", new FSlateVectorImageBrush(StyleInstance->RootToContentDir(TEXT("SDQ_NPC"), TEXT(".svg")), Icon16));
	StyleInstance->Set("SDQ.Icon.Quest", new FSlateVectorImageBrush(StyleInstance->RootToContentDir(TEXT("SDQ_Quest"), TEXT(".svg")), Icon16));

	// Tintable rounded boxes: use BorderBackgroundColor / ColorAndOpacity to colourise.
	StyleInstance->Set("SDQ.Brush.Card", new FSlateRoundedBoxBrush(FLinearColor::White, 4.0f));
	StyleInstance->Set("SDQ.Brush.Chip", new FSlateRoundedBoxBrush(FLinearColor::White, 9.0f));
	StyleInstance->Set("SDQ.Brush.Stripe", new FSlateColorBrush(FLinearColor::White));

	FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance);
}

void FSDQ_EditorStyle::Shutdown()
{
	SDQNodeUI::ClearSectionStates();
	SGraphNode_SDQ::ClearStructCaches();
	FSDQ_EditorLoc::Shutdown();

	if (!StyleInstance.IsValid()) return;

	FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance);
	ensure(StyleInstance.IsUnique());
	StyleInstance.Reset();
}

const ISlateStyle& FSDQ_EditorStyle::Get()
{
	check(StyleInstance.IsValid());
	return *StyleInstance;
}

FLinearColor FSDQ_EditorStyle::GetColor(FName Key)
{
	if (const FLinearColor* Found = SDQEditorStyleInternal::GetPalette().Find(Key)) return *Found;
	ensureMsgf(false, TEXT("Unknown SDQ palette key '%s'"), *Key.ToString());
	return FLinearColor(1.0f, 0.0f, 1.0f, 1.0f);
}

FLinearColor FSDQ_EditorStyle::GetWireColor(FName PinSubCategory)
{
	if (PinSubCategory == USDQ_EditorGraphSchema::PSC_Next) return GetColor(TEXT("SDQ.Wire.Next"));
	if (PinSubCategory == USDQ_EditorGraphSchema::PSC_Option) return GetColor(TEXT("SDQ.Wire.Option"));
	if (PinSubCategory == USDQ_EditorGraphSchema::PSC_Transition) return GetColor(TEXT("SDQ.Wire.Transition"));
	if (PinSubCategory == USDQ_EditorGraphSchema::PSC_Timeout) return GetColor(TEXT("SDQ.Wire.Timeout"));
	return GetColor(TEXT("SDQ.Wire.Default"));
}

const FSlateBrush* FSDQ_EditorStyle::GetBrush(FName Key)
{
	return StyleInstance.IsValid() ? StyleInstance->GetBrush(Key) : nullptr;
}
