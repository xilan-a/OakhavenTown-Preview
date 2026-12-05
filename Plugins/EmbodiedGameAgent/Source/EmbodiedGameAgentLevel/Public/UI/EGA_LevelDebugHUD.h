// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "EGA_LevelDebugHUD.generated.h"

class AEGA_ProvingGroundsCharacter;
class AEGA_SandboxArenaManager;
class AEGA_TavernNPCCharacter;
class UFont;

/** Per-frame screen-space layout metrics (DPI scale, Slate side-panel safe area, base font line height). */
struct FEGA_DebugHUDFrameLayout
{
	float ViewportScale = 1.0f;
	float UIScale = 1.0f;
	float SafeLeft = 0.0f;
	float SafeRight = 0.0f;
	float SafeTop = 0.0f;
	float SafeBottom = 0.0f;
	float FontLineHeight = 16.0f;
};

/**
 * Pure C++ 3D-to-2D World Projection Debug HUD for `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds`.
 *
 * Renders (all styling from `FEGA_UIStyle`, DPI-scaled to match the Slate `SEGA_BrainInspectorOverlay`):
 * 1. Overhead NPC cards (nearest `MaxOverheadCards`, far->near draw order, distance fade/scale, overlap nudging):
 *    name + emotion + LOD chip / colored StateTree state chip + action plan + queue depth /
 *    Fear-Respect-Disgust mini bars (+ ignored tag) / fading last speech bubble. Reads replicated snapshots only.
 * 2. Glowing parabolic 3D gossip arcs + traveling pulse beads when rumors propagate between NPCs.
 * 3. Subtle Cognitive LOD ring labels (`LOD0 · 5m 聚焦` / `LOD1 · 15m 批处理` / `LOD2 · 60m 符号层`).
 * 4. Center-screen key-chip interaction prompt (`[F]` + action + hint) and reticle dot.
 * 5. Top-center stacked toast notifications (max 3, tag header, word-wrapped, slide/fade) from `AEGA_SandboxArenaManager`.
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_LevelDebugHUD : public AHUD
{
	GENERATED_BODY()

public:
	AEGA_LevelDebugHUD();

	virtual void DrawHUD() override;

	/** Master toggle for 3D projected overhead cards, gossip arcs, and LOD ring markers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|DebugHUD")
	bool bShowWorldProjectionHUD = true;

	/** Maximum number of overhead NPC cards drawn at once (nearest first). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|DebugHUD", meta = (ClampMin = "1", ClampMax = "24"))
	int32 MaxOverheadCards = 6;

	/** Shows the Cognitive LOD ring labels around the town-square hub. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|DebugHUD")
	bool bShowLODRingLabels = true;

	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|DebugHUD")
	void ToggleWorldProjectionHUD() { bShowWorldProjectionHUD = !bShowWorldProjectionHUD; }

private:
	UFont* ResolveHUDFont() const;
	bool ProjectWorldPointOnScreen(const FVector& WorldPoint, FVector2D& OutScreenPos) const;
	FEGA_DebugHUDFrameLayout ComputeFrameLayout(UFont* ActiveFont) const;

	void DrawConcentricLODRingLabels(UFont* ActiveFont, const AEGA_ProvingGroundsCharacter* PlayerChar, const FEGA_DebugHUDFrameLayout& Layout);
	void DrawGlowingGossipArcs(UFont* ActiveFont, const AEGA_SandboxArenaManager* Arena, double WorldSeconds, const FEGA_DebugHUDFrameLayout& Layout);
	void DrawNPCOverheadCards(UFont* ActiveFont, const AEGA_ProvingGroundsCharacter* PlayerChar, double WorldSeconds, const FEGA_DebugHUDFrameLayout& Layout);
	void DrawCenterInteractionPrompt(UFont* ActiveFont, const AEGA_ProvingGroundsCharacter* PlayerChar, const FEGA_DebugHUDFrameLayout& Layout);
	void DrawToastNotifications(UFont* ActiveFont, const AEGA_SandboxArenaManager* Arena, double WorldSeconds, const FEGA_DebugHUDFrameLayout& Layout);
};
