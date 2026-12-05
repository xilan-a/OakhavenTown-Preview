// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "Types/CCB_CombatTypes.h"
#include "CCB_LevelDebugHUD.generated.h"

class ACCB_ExhibitionZoneActor;
class UCCB_CombatComponent;
class UCCB_WeaponDefinition;
class ACCB_ProvingGroundsCharacter;
class APawn;

/**
 * 演示与 QA 验证关卡专用屏幕 HUD (完全封装在 CoreCombatLevel 中)
 * 提供动态准星、命中反馈、武器弹药与状态条、交互提示与专项展区捉虫面板
 */
UCLASS()
class CORECOMBATLEVEL_API ACCB_LevelDebugHUD : public AHUD
{
	GENERATED_BODY()

public:
	ACCB_LevelDebugHUD();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void DrawHUD() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|DebugHUD")
	bool bShowDebugOverlay = true;

	UFUNCTION(BlueprintCallable, Category="CCB|DebugHUD")
	void ToggleDebugOverlay() { bShowDebugOverlay = !bShowDebugOverlay; }

	UFUNCTION(BlueprintCallable, Category="CCB|DebugHUD")
	void SetActiveZone(ACCB_ExhibitionZoneActor* InZone);

	/** 记录命中反馈 */
	void NotifyHitTarget();

	UFUNCTION()
	void HandleAttackImpact(const FCCB_AttackResult& Result);

private:
	TWeakObjectPtr<ACCB_ExhibitionZoneActor> ActiveZone;
	TWeakObjectPtr<UCCB_CombatComponent> BoundCombatComp;
	TWeakObjectPtr<APawn> CachedPawn;
	TWeakObjectPtr<UCCB_CombatComponent> CachedPawnCombatComp;
	TWeakObjectPtr<ACCB_ProvingGroundsCharacter> CachedPawnChar;
	TWeakObjectPtr<const UCCB_WeaponDefinition> CachedStatsWeapon;
	int32 CachedStatsRevision = INDEX_NONE;
	float CachedStatsDamage = 0.0f;
	float CachedStatsRPM = 0.0f;
	float CachedStatsBaseRecoilV = 1.0f;
	float CachedStatsBaseRecoilH = 0.5f;
	int32 CachedStatsMagDelta = 0;
	TArray<FString> CachedAttachSummaryLines;
	FString CachedInteractionPromptRaw;
	TArray<FString> CachedInteractionPromptLines;

	double LastHitTimeSeconds = -10.0;
	ECCB_HitFeedbackTier ActiveHitTier = ECCB_HitFeedbackTier::Normal;
	uint64 LastHitFrameCounter = 0;

	void DrawZoneHeader(float StartX, float StartY, float Width);
	void DrawChecklistPanel(float StartX, float StartY, float Width, float Height);
	void DrawTelemetryPanel(float StartX, float StartY, float Width, float Height, UCCB_CombatComponent* CombatComp);

	void DrawDynamicCrosshair(float CenterX, float CenterY, UCCB_CombatComponent* CombatComp);
	void DrawDirectionalDamageArcs(float CenterX, float CenterY, ACCB_ProvingGroundsCharacter* Char);
	void DrawWeaponAmmoHUD(float ScreenW, float ScreenH, UCCB_CombatComponent* CombatComp, ACCB_ProvingGroundsCharacter* Char);

	/** 右侧常驻武器参数面板（枪匠视角：伤害/射速/换弹/散布/配件） */
	void DrawWeaponStatsPanel(float ScreenW, float ScreenH, UCCB_CombatComponent* CombatComp, ACCB_ProvingGroundsCharacter* Char);
	void DrawPlayerStatusHUD(float ScreenW, float ScreenH, ACCB_ProvingGroundsCharacter* Char);
	void DrawInteractionPrompt(float CenterX, float CenterY, ACCB_ProvingGroundsCharacter* Char);
	void DrawControlsGuide(float ScreenW, float ScreenH, float UIScale);
};
