// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/TextRenderComponent.h"
#include "Fonts/SlateFontInfo.h"
#include "Types/EGA_CoreTypes.h"

class UFont;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPrimitiveComponent;

/**
 * CJK Font, 3D Billboard Text, and Dynamic Material Tint utility for `EmbodiedGameAgentLevel`.
 *
 * Soft-loads mounted CJK font assets (`/CoreCombat/Utils/Font/NotoSansSC-Black*` or sibling plugins)
 * with zero hard C++ module dependencies, falling back gracefully to Engine `DroidSansFallback.ttf`,
 * `FCoreStyle::GetDefaultFontStyle`, and `/Engine/EngineFonts/RobotoDistanceField`.
 */
struct EMBODIEDGAMEAGENTLEVEL_API FEGA_LevelVisualUtils
{
	/** Returns a CJK-capable `FSlateFontInfo` for Slate overlays and 3D world widgets. */
	static FSlateFontInfo GetShowcaseSlateFont(int32 Size = 12);

	/** Returns a bold CJK-capable `FSlateFontInfo` for headers and badges. */
	static FSlateFontInfo GetShowcaseBoldSlateFont(int32 Size = 12);

	/** Returns a runtime composite `UFont*` backed by `NotoSansSC-Black` (if mounted) + `DroidSansFallback.ttf`. */
	static UFont* GetShowcaseRuntimeFont();

	/** Returns a valid `UFont*` suitable for `UTextRenderComponent` (soft-loading CJK or `RobotoDistanceField`). */
	static UFont* GetShowcaseTextRenderFont();

	/** Returns the engine translucent text material for `UTextRenderComponent`. */
	static UMaterialInterface* GetTranslucentTextMaterial();

	/**
	 * Configures `TextComp` and attaches a crisp 2-sided CJK `UWidgetComponent` when Slate rendering is active
	 * (safely skipping RHI widget creation under `-nullrhi` / commandlets).
	 */
	static void ApplyChinese3DText(
		UTextRenderComponent* TextComp,
		float WorldSize = -1.0f,
		EHorizTextAligment HorizAlign = EHorizTextAligment::EHTA_Center,
		EVerticalTextAligment VertAlign = EVerticalTextAligment::EVRTA_TextCenter);

	/**
	 * Applies a dynamic tint material onto `Comp` (resolving vector-parameter-capable engine/basic materials
	 * with `/Engine/BasicShapes/BasicShapeMaterial` fallback) and configures roughness + emissive boost.
	 */
	static UMaterialInstanceDynamic* ApplyDynamicTintMaterial(
		UPrimitiveComponent* Comp,
		const FLinearColor& Color,
		float Roughness = 0.65f,
		float EmissiveBoost = 0.0f);

	/** Maps `EEGA_FaceEmotion` onto distinct semantic showcase colors (e.g. Joy gold, Anger crimson, Fear violet). */
	static FLinearColor EmotionToTintColor(EEGA_FaceEmotion Emotion);

	/** Maps `EEGA_MicroLeakEmotion` onto high-contrast flash colors for the 0.35s subconscious micro-leak pulse. */
	static FLinearColor MicroLeakToTintColor(EEGA_MicroLeakEmotion LeakEmotion);

	/** Concise Chinese label for `EEGA_FaceEmotion` (2 chars, e.g. `平静`). */
	static FString EmotionToDisplayString(EEGA_FaceEmotion Emotion);

	/** Concise Chinese label for `EEGA_MicroLeakEmotion` (`无` when no leak). */
	static FString MicroLeakToDisplayString(EEGA_MicroLeakEmotion LeakEmotion);

	/** Concise Chinese label for `EEGA_GestureIntent`. */
	static FString GestureToDisplayString(EEGA_GestureIntent Gesture);

	/** Concise badge label for `EEGA_CognitiveLOD` (e.g. `LOD0 聚焦 <5m`). */
	static FString CognitiveLODToDisplayString(EEGA_CognitiveLOD CognitiveLOD);

	/** Minimal tag for `EEGA_CognitiveLOD` (`LOD0`..`LOD3` / `休眠`) for compact chips. */
	static FString CognitiveLODToShortTag(EEGA_CognitiveLOD CognitiveLOD);
};
