// Copyright Cooker Game. All Rights Reserved.

#include "UI/CCB_LevelDebugHUD.h"
#include "Audio/CCB_ProceduralFeelAudioBank.h"
#include "Components/CCB_CombatFeelComponent.h"
#include "Components/CCB_SuppressionComponent.h"
#include "Framework/CCB_ProvingGroundsCharacter.h"
#include "Framework/CCB_ProvingGroundsPlayerController.h"
#include "Actors/CCB_ExhibitionZoneActor.h"
#include "Components/CCB_CombatComponent.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Data/CCB_AttackDefinition.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Ports/CCB_PortB_Damage.h"
#include "Types/CCB_Tags.h"
#include "Framework/CCB_ProvingGroundsResourceProvider.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "CanvasItem.h"
#include "Utils/CCB_LevelFontUtils.h"

static UFont* GetDebugHUDTextFont()
{
	UFont* Font = FCCB_LevelFontUtils::GetChineseFont();
	return Font ? Font : (GEngine ? GEngine->GetSmallFont() : nullptr);
}

static UFont* GetDebugHUDLargeFont()
{
	if (GEngine && GEngine->GetLargeFont()) return GEngine->GetLargeFont();
	return GetDebugHUDTextFont();
}

static UFont* GetDebugHUDSmallFont()
{
	if (GEngine && GEngine->GetSmallFont()) return GEngine->GetSmallFont();
	return GetDebugHUDTextFont();
}

ACCB_LevelDebugHUD::ACCB_LevelDebugHUD()
{
	bShowDebugOverlay = true;
	LastHitTimeSeconds = -10.0;
	ActiveHitTier = ECCB_HitFeedbackTier::Normal;
}

void ACCB_LevelDebugHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UCCB_CombatComponent* OldComp = BoundCombatComp.Get())
	{
		OldComp->OnAttackImpact.RemoveDynamic(this, &ACCB_LevelDebugHUD::HandleAttackImpact);
	}
	BoundCombatComp.Reset();
	CachedPawn.Reset();
	CachedPawnCombatComp.Reset();
	CachedPawnChar.Reset();
	CachedStatsWeapon.Reset();
	Super::EndPlay(EndPlayReason);
}

void ACCB_LevelDebugHUD::SetActiveZone(ACCB_ExhibitionZoneActor* InZone)
{
	ActiveZone = InZone;
}

void ACCB_LevelDebugHUD::NotifyHitTarget()
{
	UWorld* World = GetWorld();
	if (World) LastHitTimeSeconds = World->GetTimeSeconds();
}

void ACCB_LevelDebugHUD::HandleAttackImpact(const FCCB_AttackResult& Result)
{
	ECCB_HitFeedbackTier Tier = Result.GetHighestHitFeedbackTier();
	if (Tier == ECCB_HitFeedbackTier::Environment)
	{
		for (const FCCB_ValidatedHit& Hit : Result.ValidatedHits)
		{
			if (!Hit.TargetActor) continue;
			if (Cast<APawn>(Hit.TargetActor)
				|| Hit.TargetActor->GetClass()->ImplementsInterface(UCCB_DamageReceiver::StaticClass())
				|| Hit.HitRegionTag.IsValid())
			{
				Tier = Hit.bCriticalHit ? ECCB_HitFeedbackTier::Headshot : ECCB_HitFeedbackTier::Normal;
				break;
			}
		}
	}

	// 命中纯环境墙面/地面不弹准星 X，仅对有效战斗目标展示 COD 四级命中确认
	if (Tier == ECCB_HitFeedbackTier::None || Tier == ECCB_HitFeedbackTier::Environment) return;

	const bool bSameFrame = (LastHitFrameCounter == GFrameCounter);
	if (bSameFrame && static_cast<uint8>(Tier) <= static_cast<uint8>(ActiveHitTier)) return;

	LastHitFrameCounter = GFrameCounter;
	ActiveHitTier = Tier;
	NotifyHitTarget();

	const UCCB_FeelProfile* FeelProfile = nullptr;
	if (UCCB_CombatComponent* Combat = BoundCombatComp.Get())
	{
		if (const UCCB_WeaponDefinition* Wep = Combat->GetWeaponDefinition()) FeelProfile = Wep->GetResolvedFeelProfile();
	}
	UCCB_ProceduralFeelAudioBank::PlayHitConfirmation2D(this, Tier, FeelProfile);
}

void ACCB_LevelDebugHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas) return;

	APlayerController* PC = GetOwningPlayerController();
	if (!PC) return;
	const ACCB_ProvingGroundsPlayerController* PGPC = Cast<ACCB_ProvingGroundsPlayerController>(PC);
	if (PGPC && PGPC->IsCombatHubUIOpen()) return;
	APawn* Pawn = PC->GetPawn();
	if (Pawn != CachedPawn.Get())
	{
		CachedPawn = Pawn;
		CachedPawnChar = Cast<ACCB_ProvingGroundsCharacter>(Pawn);
		CachedPawnCombatComp = CachedPawnChar.IsValid()
			? CachedPawnChar->CombatComponent.Get()
			: (Pawn ? Pawn->FindComponentByClass<UCCB_CombatComponent>() : nullptr);
		CachedStatsWeapon.Reset();
		CachedStatsRevision = INDEX_NONE;
	}
	UCCB_CombatComponent* CombatComp = CachedPawnCombatComp.Get();
	ACCB_ProvingGroundsCharacter* Char = CachedPawnChar.Get();

	// 动态绑定（兼容角色重生/切换 Pawn）
	if (CombatComp != BoundCombatComp.Get())
	{
		if (UCCB_CombatComponent* OldComp = BoundCombatComp.Get())
		{
			OldComp->OnAttackImpact.RemoveDynamic(this, &ACCB_LevelDebugHUD::HandleAttackImpact);
		}
		BoundCombatComp = CombatComp;
		if (CombatComp) CombatComp->OnAttackImpact.AddUniqueDynamic(this, &ACCB_LevelDebugHUD::HandleAttackImpact);
	}

	const float ScreenW = Canvas->ClipX;
	const float ScreenH = Canvas->ClipY;
	const float CenterX = ScreenW * 0.5f;
	const float CenterY = ScreenH * 0.5f;
	const float UIScale = FMath::Clamp(FMath::Min(ScreenW / 1920.0f, ScreenH / 1080.0f), 0.65f, 1.25f);

	// 0. 环绕准星的受击来向圆弧指示器
	DrawDirectionalDamageArcs(CenterX, CenterY, Char);

	// 1. 屏幕中心动态准星与 COD 四级命中反馈 (始终显示)
	DrawDynamicCrosshair(CenterX, CenterY, CombatComp);

	// 2. 交互提示浮窗 (当视线聚焦在可交互物体时显示)
	DrawInteractionPrompt(CenterX, CenterY, Char);

	// 3. 底部右侧武器与弹药仪表盘
	DrawWeaponAmmoHUD(ScreenW, ScreenH, CombatComp, Char);

	// 3.5 右侧武器参数面板（枪匠 UI：实时数值与配件状态）
	DrawWeaponStatsPanel(ScreenW, ScreenH, CombatComp, Char);

	// 4. 底部左侧角色生命/护盾/体力仪表盘
	DrawPlayerStatusHUD(ScreenW, ScreenH, Char);

	// 5. 底部常驻按键指引横条（自适应视口宽度，不与左下/右下仪表盘重叠）
	DrawControlsGuide(ScreenW, ScreenH, UIScale);

	// 6. Tab 键切换的 QA 专项调试看板 (顶部横幅、左侧清单、右侧遥测)
	if (bShowDebugOverlay)
	{
		const float MarginX = 50.0f * UIScale;
		const float HeaderW = FMath::Max(320.0f, ScreenW - MarginX * 2.0f);
		const float SidePanelW = FMath::Min(440.0f, (ScreenW - MarginX * 2.0f) * 0.36f);
		DrawZoneHeader(MarginX, 24.0f * UIScale, HeaderW);
		DrawChecklistPanel(MarginX, 98.0f * UIScale, FMath::Min(480.0f, SidePanelW + 40.0f), 270.0f);
		DrawTelemetryPanel(ScreenW - SidePanelW - 24.0f * UIScale, 98.0f * UIScale, SidePanelW, 185.0f, CombatComp);
	}
}

void ACCB_LevelDebugHUD::DrawDirectionalDamageArcs(float CenterX, float CenterY, ACCB_ProvingGroundsCharacter* Char)
{
	if (!Char || !Char->CombatFeelComponent) return;
	const TArray<FCCB_DirectionalDamageEntry>& Entries = Char->CombatFeelComponent->GetActiveDamageIndicators();
	if (Entries.IsEmpty()) return;

	const APlayerController* PC = GetOwningPlayerController();
	const FRotator ViewRot = (PC && PC->PlayerCameraManager)
		? PC->PlayerCameraManager->GetCameraRotation()
		: Char->GetControlRotation();
	const FVector ViewerLoc = Char->GetActorLocation();

	for (const FCCB_DirectionalDamageEntry& Entry : Entries)
	{
		const float RemAlpha = Entry.GetRemainingAlpha();
		if (RemAlpha <= 0.01f) continue;

		const float AzimuthDeg = UCCB_CombatFeelComponent::ComputeDamageAzimuthDegrees(ViewerLoc, ViewRot, Entry.WorldOrigin);
		const float CenterRad = FMath::DegreesToRadians(AzimuthDeg);
		const float HalfSpanRad = FMath::DegreesToRadians(24.0f + 10.0f * Entry.NormalizedIntensity);
		const float Radius = 114.0f + (1.0f - RemAlpha) * 8.0f;

		const FLinearColor BaseCol = Entry.bShieldBroken
			? FLinearColor(0.25f, 0.95f, 1.0f, RemAlpha * 0.95f)
			: (Entry.bArmorAbsorbed
				? FLinearColor(0.15f, 0.78f, 1.0f, RemAlpha * 0.88f)
				: FLinearColor(1.0f, 0.14f, 0.12f, RemAlpha * 0.92f));

		constexpr int32 Segments = 10;
		for (int32 s = 0; s < Segments; ++s)
		{
			const float T0 = -1.0f + (2.0f * s) / Segments;
			const float T1 = -1.0f + (2.0f * (s + 1)) / Segments;
			const float A0 = CenterRad + T0 * HalfSpanRad;
			const float A1 = CenterRad + T1 * HalfSpanRad;
			const float Taper = 1.0f - 0.6f * FMath::Abs((T0 + T1) * 0.5f);

			const FVector2D P0(CenterX + FMath::Sin(A0) * Radius, CenterY - FMath::Cos(A0) * Radius);
			const FVector2D P1(CenterX + FMath::Sin(A1) * Radius, CenterY - FMath::Cos(A1) * Radius);
			FLinearColor SegCol = BaseCol;
			SegCol.A *= Taper;
			DrawLine(P0.X, P0.Y, P1.X, P1.Y, SegCol, (Entry.bShieldBroken ? 5.0f : 3.8f) * Taper + 1.2f);
		}

		// 指向伤害来源的锐利外尖角
		const FVector2D Dir2D(FMath::Sin(CenterRad), -FMath::Cos(CenterRad));
		const FVector2D Perp2D(-Dir2D.Y, Dir2D.X);
		const FVector2D Tip = FVector2D(CenterX, CenterY) + Dir2D * (Radius + 11.0f);
		const FVector2D BaseL = FVector2D(CenterX, CenterY) + Dir2D * (Radius + 2.0f) - Perp2D * 6.5f;
		const FVector2D BaseR = FVector2D(CenterX, CenterY) + Dir2D * (Radius + 2.0f) + Perp2D * 6.5f;
		DrawLine(BaseL.X, BaseL.Y, Tip.X, Tip.Y, BaseCol, 2.4f);
		DrawLine(BaseR.X, BaseR.Y, Tip.X, Tip.Y, BaseCol, 2.4f);
	}
}

void ACCB_LevelDebugHUD::DrawDynamicCrosshair(float CenterX, float CenterY, UCCB_CombatComponent* CombatComp)
{
	const ACCB_ProvingGroundsPlayerController* PGPC = Cast<ACCB_ProvingGroundsPlayerController>(GetOwningPlayerController());
	const bool bIsHardcore = (PGPC && PGPC->GetRulesState().RuleSetMode == ECCB_CombatRuleSetMode::Hardcore);

	// 硬核写实模式 (Hardcore): 隐藏准星，但保留命中反馈
	if (!bIsHardcore)
	{
		const float SpreadDegrees = CombatComp ? CombatComp->GetCurrentSpreadHalfAngleDegrees() : 1.0f;
		const float AimAlpha = CombatComp ? FMath::Clamp(CombatComp->GetAimAlpha(), 0.0f, 1.0f) : 0.0f;
		const bool bSprinting = CombatComp && CombatComp->IsOwnerSprinting();

		// 1. 中心光学红点 / 基准点（ADS 越深越凝练明亮）
		const FLinearColor HipDot(1.0f, 1.0f, 1.0f, bSprinting ? 0.35f : 0.80f);
		const FLinearColor AdsDot(1.0f, 0.22f, 0.18f, 0.96f);
		const FLinearColor DotColor = FMath::Lerp(HipDot, AdsDot, AimAlpha);
		DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, DotColor.A * 0.55f), CenterX - 2.5f, CenterY - 2.5f, 5.0f, 5.0f);
		DrawRect(DotColor, CenterX - 1.5f, CenterY - 1.5f, 3.0f, 3.0f);

		// 2. 外圈四向动态扩圈准星：随 AimAlpha 平滑向内收束并淡出，过渡到纯净 ADS 红点
		const float HipFade = FMath::Clamp(1.0f - AimAlpha * 1.15f, 0.0f, 1.0f) * (bSprinting ? 0.35f : 1.0f);
		if (HipFade > 0.02f)
		{
			const float BaseGap = FMath::Clamp(7.0f + SpreadDegrees * 5.8f, 6.0f, 56.0f);
			const float Gap = FMath::Lerp(BaseGap, 3.5f, AimAlpha);
			const float LineLen = FMath::Lerp(11.0f, 5.0f, AimAlpha);
			const float LineThick = 2.0f;
			const FLinearColor ShadowCol(0.0f, 0.0f, 0.0f, 0.45f * HipFade);
			const FLinearColor CrossColor(0.94f, 0.98f, 1.0f, 0.82f * HipFade);

			DrawRect(ShadowCol, CenterX - LineThick * 0.5f - 1.0f, CenterY - Gap - LineLen - 1.0f, LineThick + 2.0f, LineLen + 2.0f);
			DrawRect(ShadowCol, CenterX - LineThick * 0.5f - 1.0f, CenterY + Gap - 1.0f, LineThick + 2.0f, LineLen + 2.0f);
			DrawRect(ShadowCol, CenterX - Gap - LineLen - 1.0f, CenterY - LineThick * 0.5f - 1.0f, LineLen + 2.0f, LineThick + 2.0f);
			DrawRect(ShadowCol, CenterX + Gap - 1.0f, CenterY - LineThick * 0.5f - 1.0f, LineLen + 2.0f, LineThick + 2.0f);

			DrawRect(CrossColor, CenterX - LineThick * 0.5f, CenterY - Gap - LineLen, LineThick, LineLen);
			DrawRect(CrossColor, CenterX - LineThick * 0.5f, CenterY + Gap, LineThick, LineLen);
			DrawRect(CrossColor, CenterX - Gap - LineLen, CenterY - LineThick * 0.5f, LineLen, LineThick);
			DrawRect(CrossColor, CenterX + Gap, CenterY - LineThick * 0.5f, LineLen, LineThick);
		}

		// 3. 完全进入 ADS 后的精细光学辅助微刻度
		if (AimAlpha > 0.65f)
		{
			const float AdsGuideAlpha = FMath::Clamp((AimAlpha - 0.65f) / 0.35f, 0.0f, 1.0f) * 0.55f;
			const FLinearColor GuideCol(0.85f, 0.96f, 1.0f, AdsGuideAlpha);
			DrawRect(GuideCol, CenterX - 9.0f, CenterY - 0.5f, 4.5f, 1.0f);
			DrawRect(GuideCol, CenterX + 4.5f, CenterY - 0.5f, 4.5f, 1.0f);
			DrawRect(GuideCol, CenterX - 0.5f, CenterY + 4.5f, 1.0f, 4.5f);
		}
	}

	// 4. COD 四级动态命中标记 (Normal / ArmorHit / ArmorBroken / Headshot / KillConfirm)
	UWorld* World = GetWorld();
	if (!World) return;

	float HoldDuration = 0.22f;
	if (ActiveHitTier == ECCB_HitFeedbackTier::KillConfirm) HoldDuration = 0.38f;
	else if (ActiveHitTier == ECCB_HitFeedbackTier::ArmorBroken || ActiveHitTier == ECCB_HitFeedbackTier::Headshot) HoldDuration = 0.30f;

	const double TimeSinceHit = World->GetTimeSeconds() - LastHitTimeSeconds;
	if (TimeSinceHit < 0.0 || TimeSinceHit >= HoldDuration) return;

	const float NormT = static_cast<float>(TimeSinceHit / HoldDuration);
	const float Alpha = FMath::Pow(1.0f - NormT, 0.65f);
	const float PopBounce = (TimeSinceHit < 0.055) ? FMath::Lerp(1.38f, 1.0f, static_cast<float>(TimeSinceHit / 0.055)) : 1.0f;

	FLinearColor PrimaryHitCol(1.0f, 1.0f, 1.0f, Alpha);
	float InnerDist = 5.5f * PopBounce;
	float OuterDist = 13.5f * PopBounce;
	float Thickness = 2.0f;

	if (ActiveHitTier == ECCB_HitFeedbackTier::ArmorHit || ActiveHitTier == ECCB_HitFeedbackTier::ArmorBroken)
	{
		PrimaryHitCol = FLinearColor(0.18f, 0.88f, 1.0f, Alpha);
		Thickness = (ActiveHitTier == ECCB_HitFeedbackTier::ArmorBroken) ? 2.6f : 2.2f;
		if (ActiveHitTier == ECCB_HitFeedbackTier::ArmorBroken)
		{
			InnerDist += NormT * 4.5f;
			OuterDist += NormT * 7.0f;
		}
	}
	else if (ActiveHitTier == ECCB_HitFeedbackTier::Headshot)
	{
		PrimaryHitCol = FLinearColor(1.0f, 0.24f, 0.16f, Alpha);
		Thickness = 2.4f;
		OuterDist = 15.0f * PopBounce;
	}
	else if (ActiveHitTier == ECCB_HitFeedbackTier::KillConfirm)
	{
		PrimaryHitCol = FLinearColor(1.0f, 0.12f, 0.12f, Alpha);
		Thickness = 2.9f;
		InnerDist = (6.0f + NormT * 6.5f) * PopBounce;
		OuterDist = (16.5f + NormT * 7.5f) * PopBounce;
	}

	auto DrawDiagonalX = [&](float InR, float OutR, const FLinearColor& Col, float Thick)
	{
		const FLinearColor Shadow(0.0f, 0.0f, 0.0f, Col.A * 0.55f);
		DrawLine(CenterX - InR, CenterY - InR, CenterX - OutR, CenterY - OutR, Shadow, Thick + 1.4f);
		DrawLine(CenterX + InR, CenterY - InR, CenterX + OutR, CenterY - OutR, Shadow, Thick + 1.4f);
		DrawLine(CenterX - InR, CenterY + InR, CenterX - OutR, CenterY + OutR, Shadow, Thick + 1.4f);
		DrawLine(CenterX + InR, CenterY + InR, CenterX + OutR, CenterY + OutR, Shadow, Thick + 1.4f);

		DrawLine(CenterX - InR, CenterY - InR, CenterX - OutR, CenterY - OutR, Col, Thick);
		DrawLine(CenterX + InR, CenterY - InR, CenterX + OutR, CenterY - OutR, Col, Thick);
		DrawLine(CenterX - InR, CenterY + InR, CenterX - OutR, CenterY + OutR, Col, Thick);
		DrawLine(CenterX + InR, CenterY + InR, CenterX + OutR, CenterY + OutR, Col, Thick);
	};

	DrawDiagonalX(InnerDist, OuterDist, PrimaryHitCol, Thickness);

	// 爆头专属：内层金色双折线 (Double-Chevron)
	if (ActiveHitTier == ECCB_HitFeedbackTier::Headshot || ActiveHitTier == ECCB_HitFeedbackTier::KillConfirm)
	{
		const FLinearColor AccentCol = (ActiveHitTier == ECCB_HitFeedbackTier::Headshot)
			? FLinearColor(1.0f, 0.84f, 0.22f, Alpha)
			: FLinearColor(1.0f, 0.45f, 0.35f, Alpha * 0.85f);
		DrawDiagonalX(InnerDist + 3.2f, OuterDist - 2.0f, AccentCol, 1.5f);
	}

	// 护甲命中 / 破甲专属：右下角 COD 战术插板小徽标
	if (ActiveHitTier == ECCB_HitFeedbackTier::ArmorHit || ActiveHitTier == ECCB_HitFeedbackTier::ArmorBroken)
	{
		const float BadgeX = CenterX + 20.0f;
		const float BadgeY = CenterY + 14.0f;
		const bool bBroken = (ActiveHitTier == ECCB_HitFeedbackTier::ArmorBroken);
		const float SplitOffset = bBroken ? (1.5f + NormT * 3.5f) : 0.0f;
		const FLinearColor PlateCol(0.20f, 0.90f, 1.0f, Alpha);

		DrawRect(FLinearColor(0.0f, 0.05f, 0.1f, Alpha * 0.7f), BadgeX - 1.0f, BadgeY - 1.0f, 11.0f + SplitOffset, 13.0f);
		DrawRect(PlateCol, BadgeX - SplitOffset * 0.5f, BadgeY, 4.2f, 11.0f);
		DrawRect(PlateCol, BadgeX + 5.0f + SplitOffset * 0.5f, BadgeY, 4.2f, 11.0f);
		if (bBroken)
		{
			DrawLine(BadgeX + 4.5f, BadgeY - 2.0f, BadgeX + 4.5f, BadgeY + 13.0f, FLinearColor(1.0f, 0.95f, 0.6f, Alpha), 1.6f);
		}
	}
}

void ACCB_LevelDebugHUD::DrawWeaponAmmoHUD(float ScreenW, float ScreenH, UCCB_CombatComponent* CombatComp, ACCB_ProvingGroundsCharacter* Char)
{
	const float BoxW = 290.0f;
	const float BoxH = 90.0f;
	const float StartX = ScreenW - BoxW - 40.0f;
	const float StartY = ScreenH - BoxH - 45.0f;

	// 背景底板与装饰顶边
	FCanvasTileItem Bg(FVector2D(StartX, StartY), FVector2D(BoxW, BoxH), FLinearColor(0.02f, 0.03f, 0.06f, 0.85f));
	Bg.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Bg);
	DrawRect(FLinearColor(0.0f, 0.8f, 1.0f, 0.9f), StartX, StartY, BoxW, 3.0f);

	const UCCB_WeaponDefinition* Weapon = CombatComp ? CombatComp->GetWeaponDefinition() : nullptr;
	FString WeaponName = Weapon ? (Weapon->DisplayName.IsEmpty() ? Weapon->GetName() : Weapon->DisplayName.ToString()) : TEXT("空手 / UNARMED");

	if (CombatComp && Weapon && Weapon->Archetype && Weapon->Archetype->SupportedFireModes.Num() > 1)
	{
		const FGameplayTag ModeTag = CombatComp->GetCurrentFireModeTag();
		FString ModeStr = TEXT("[全自动]");
		if (ModeTag.MatchesTag(CCB_Tags::FireMode_Burst)) ModeStr = TEXT("[三连发]");
		else if (ModeTag.MatchesTag(CCB_Tags::FireMode_Semi)) ModeStr = TEXT("[半自动]");
		WeaponName += FString::Printf(TEXT(" %s"), *ModeStr);
	}

	if (Char && Char->bIsBipodDeployed)
	{
		WeaponName += TEXT(" 【已架枪 DEPLOYED】");
	}

	UFont* TextFont = GetDebugHUDTextFont();
	UFont* LargeFont = GetDebugHUDLargeFont();

	// 武器名称与开火模式
	if (TextFont)
	{
		Canvas->SetDrawColor(FColor(255, 215, 0));
		Canvas->DrawText(TextFont, WeaponName, StartX + 15.0f, StartY + 10.0f, 1.05f, 1.05f);
	}

	// 读取弹药数据
	UCCB_ProvingGroundsResourceProvider* Provider = Char ? Char->GetResourceProvider() : nullptr;
	const bool bHasMag = Provider && Provider->WeaponResourceSnapshot.bHasMagazine;
	const int32 Mag = bHasMag ? Provider->WeaponResourceSnapshot.MagazineRounds : 0;
	const int32 Res = bHasMag ? Provider->WeaponResourceSnapshot.ReserveRounds : 0;

	if (bHasMag)
	{
		if (LargeFont)
		{
			const FString AmmoNumStr = FString::Printf(TEXT("%d / %d"), Mag, Res);
			const FColor AmmoColor = (Mag <= 0) ? FColor(255, 60, 60) : FColor::White;
			Canvas->SetDrawColor(AmmoColor);
			Canvas->DrawText(LargeFont, AmmoNumStr, StartX + 15.0f, StartY + 36.0f, 1.1f, 1.1f);
		}
	}
	else if (TextFont)
	{
		Canvas->SetDrawColor(FColor(100, 255, 150));
		Canvas->DrawText(TextFont, TEXT("近战武器 [MELEE]"), StartX + 15.0f, StartY + 38.0f);
	}

	// 动作状态指示
	const ECCB_WeaponActionState ActionState = CombatComp ? CombatComp->GetWeaponActionState() : ECCB_WeaponActionState::Ready;
	FString StatusHint;
	FColor StatusColor = FColor(180, 200, 220);

	if (ActionState == ECCB_WeaponActionState::Reloading)
	{
		StatusHint = TEXT("● 正在换弹中... (RELOADING)");
		StatusColor = FColor(255, 200, 50);
	}
	else if (bHasMag && Mag <= 0)
	{
		StatusHint = TEXT("▲ 弹药耗尽！按 [R] 换弹");
		StatusColor = FColor(255, 50, 50);
	}
	else
	{
		StatusHint = TEXT("左键射击 | 右键瞄准 | [Q] 格挡/招架 | [R] 换弹");
	}

	if (TextFont)
	{
		Canvas->SetDrawColor(StatusColor);
		Canvas->DrawText(TextFont, StatusHint, StartX + 15.0f, StartY + 68.0f);
	}

	// 重机枪过热进度条指示
	if (Char && (Char->HeatState.CurrentHeat > 0.0f || Char->HeatState.bIsOverheated))
	{
		const float HeatRatio = FMath::Clamp(Char->HeatState.CurrentHeat / FMath::Max(Char->HeatConfig.OverheatThreshold, 0.1f), 0.0f, 1.0f);
		const float HeatBarW = BoxW - 30.0f;
		const float HeatBarH = 5.0f;
		const float HeatBarX = StartX + 15.0f;
		const float HeatBarY = StartY + BoxH - 8.0f;

		DrawRect(FLinearColor(0.2f, 0.2f, 0.2f, 0.8f), HeatBarX, HeatBarY, HeatBarW, HeatBarH);
		const FLinearColor HeatColor = Char->HeatState.bIsOverheated ? FLinearColor(1.0f, 0.1f, 0.1f, 1.0f) : FLinearColor(1.0f, 0.6f, 0.1f, 0.9f);
		DrawRect(HeatColor, HeatBarX, HeatBarY, HeatBarW * HeatRatio, HeatBarH);
	}
}

void ACCB_LevelDebugHUD::DrawWeaponStatsPanel(float ScreenW, float ScreenH, UCCB_CombatComponent* CombatComp, ACCB_ProvingGroundsCharacter* Char)
{
	if (!CombatComp) return;
	UCCB_WeaponDefinition* Weapon = CombatComp->GetWeaponDefinition();
	if (!Weapon) return;

	const FCCB_WeaponHandlingConfiguration& Handling = CombatComp->GetResolvedHandlingConfiguration();
	const int32 CurrentRev = CombatComp->GetWeaponPublicState().Revision;

	// 按 (Weapon, Revision) 缓存静态武器参数与配件摘要，消除每帧重复反射与字符串分配
	if (Weapon != CachedStatsWeapon.Get() || CurrentRev != CachedStatsRevision)
	{
		CachedStatsWeapon = Weapon;
		CachedStatsRevision = CurrentRev;
		CachedStatsDamage = 0.0f;
		CachedStatsRPM = 0.0f;
		CachedStatsBaseRecoilV = 1.0f;
		CachedStatsBaseRecoilH = 0.5f;

		for (const FCCB_AttackBinding& Binding : Weapon->AttackBindings)
		{
			if (UCCB_AttackDefinition* Candidate = Binding.AttackDefinition)
			{
				CachedStatsDamage = Candidate->BaseDamage;
				CachedStatsRPM = Candidate->CooldownSeconds > 0.008f ? 60.0f / Candidate->CooldownSeconds : 0.0f;
				for (UCCB_PresentationModuleBase* PresMod : Candidate->PresentationModules)
				{
					if (const UCCB_CameraRecoilPresentationModule* RecoilMod = Cast<UCCB_CameraRecoilPresentationModule>(PresMod))
					{
						CachedStatsBaseRecoilV = (RecoilMod->VerticalRecoilMinDegrees + RecoilMod->VerticalRecoilMaxDegrees) * 0.5f;
						CachedStatsBaseRecoilH = FMath::Max(FMath::Abs(RecoilMod->HorizontalRecoilMinDegrees), FMath::Abs(RecoilMod->HorizontalRecoilMaxDegrees));
						break;
					}
				}
				break;
			}
		}
		CachedStatsMagDelta = CombatComp->GetAttachmentMagazineCapacityDelta();
		CachedAttachSummaryLines = CombatComp->GetAttachmentDisplaySummary();
	}

	int32 MagRounds = 0, MagCap = 0, Reserve = 0;
	if (Char && Char->GetResourceProvider())
	{
		const FCCB_WeaponResourceSnapshot& Snap = Char->GetResourceProvider()->WeaponResourceSnapshot;
		MagRounds = Snap.MagazineRounds;
		MagCap = Snap.MagazineCapacity;
		Reserve = Snap.ReserveRounds;
	}

	const float Damage = CachedStatsDamage;
	const float RPM = CachedStatsRPM;
	const int32 MagDelta = CachedStatsMagDelta;
	const float EffectiveRecoilV = CachedStatsBaseRecoilV * Handling.RecoilControlMultiplier;
	const float EffectiveRecoilH = CachedStatsBaseRecoilH * Handling.RecoilStabilizationMultiplier;

	const float BoxW = 440.0f;
	const float LineH = 22.0f;
	const TArray<FString>& AttachLines = CachedAttachSummaryLines;
	const int32 LineCount = 8 + FMath::Max(AttachLines.Num(), 1);
	const float BoxH = LineCount * LineH + 24.0f;
	const float StartX = ScreenW - BoxW - 24.0f;
	const float MinTopY = bShowDebugOverlay ? 300.0f : 105.0f;
	const float MaxBottomY = FMath::Max(MinTopY, ScreenH - 145.0f - BoxH);
	const float StartY = FMath::Clamp((ScreenH - BoxH) * 0.5f, MinTopY, MaxBottomY);

	FCanvasTileItem Bg(FVector2D(StartX, StartY), FVector2D(BoxW, BoxH), FLinearColor(0.01f, 0.02f, 0.05f, 0.80f));
	Bg.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Bg);
	DrawRect(FLinearColor(1.0f, 0.75f, 0.15f, 0.9f), StartX, StartY, BoxW, 2.0f);

	UFont* TextFont = GetDebugHUDTextFont();
	float Y = StartY + 14.0f;
	auto Line = [&](const FString& Text, const FColor& Color)
	{
		if (TextFont)
		{
			Canvas->SetDrawColor(Color);
			Canvas->DrawText(TextFont, Text, StartX + 16.0f, Y);
		}
		Y += LineH;
	};

	Line(FString::Printf(TEXT("\u3010%s\u3011"), *Weapon->GetName()), FColor(255, 215, 0));
	Line(FString::Printf(TEXT("\u4f24\u5bb3 %.0f  |  \u5c04\u901f %.0f \u53d1/\u5206"), Damage, RPM), FColor::White);
	Line(FString::Printf(TEXT("\u5f39\u5333 %d/%d%s  \u5907\u5f39 %d"),
		MagRounds, MagCap, MagDelta > 0 ? *FString::Printf(TEXT(" (+%d)"), MagDelta) : TEXT(""), Reserve), FColor::White);
	Line(FString::Printf(TEXT("\u6362\u5f39 \u6218\u672f %.2fs / \u7a7a\u5339 %.2fs"),
		Handling.TacticalReloadSeconds, Handling.EmptyReloadSeconds), FColor(190, 225, 245));
	Line(FString::Printf(TEXT("\u5f00\u9558 %.2fs / \u6536 %.2fs  FOV %.0f\u00b0"),
		Handling.AimInSeconds, Handling.AimOutSeconds, Handling.AimedFieldOfViewDegrees), FColor(190, 225, 245));
	Line(FString::Printf(TEXT("\u5f53\u524d\u6269\u6563: %.2f\u00b0 (%s)  |  \u7784\u51c6\u6269\u6563: %.2f\u00b0  |  \u8170\u5c04\u6269\u6563: %.2f\u00b0"),
		CombatComp->GetCurrentSpreadHalfAngleDegrees(),
		CombatComp->IsAiming() ? TEXT("\u7784\u51c6") : TEXT("\u8170\u5c04"),
		Handling.AimedSpreadDegrees, Handling.HipSpreadDegrees), FColor(140, 255, 170));
	Line(FString::Printf(TEXT("\u6709\u6548\u540e\u5750: \u7eb5 %.2f\u00b0 / \u6a2a %.2f\u00b0  |  \u7784\u51c6\u8fc7\u6e21: %.2fs"),
		EffectiveRecoilV, EffectiveRecoilH, Handling.AimInSeconds), FColor(190, 225, 245));

	Line(TEXT("--- \u914d\u4ef6 ---"), FColor(120, 200, 255));
	if (AttachLines.IsEmpty())
	{
		Line(TEXT("\u65e0\uff08\u6309 [J] \u6216\u4e2d\u592e\u67aa\u5320\u53f0 [F] \u6539\u88c5\uff09"), FColor(160, 160, 160));
	}
	else
	{
		for (const FString& AttachLine : AttachLines)
		{
			Line(AttachLine, FColor(140, 255, 170));
		}
	}
}

void ACCB_LevelDebugHUD::DrawPlayerStatusHUD(float ScreenW, float ScreenH, ACCB_ProvingGroundsCharacter* Char)
{
	(void)ScreenW;
	const float BoxW = 290.0f;
	const float BoxH = 118.0f;
	const float StartX = 40.0f;
	const float StartY = ScreenH - BoxH - 45.0f;

	// 背景底板
	FCanvasTileItem Bg(FVector2D(StartX, StartY), FVector2D(BoxW, BoxH), FLinearColor(0.02f, 0.03f, 0.06f, 0.85f));
	Bg.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Bg);
	DrawRect(FLinearColor(0.2f, 1.0f, 0.4f, 0.9f), StartX, StartY, BoxW, 3.0f);

	const float Health = Char ? Char->CurrentHealth : 100.0f;
	const float MaxHealth = Char ? Char->MaxHealth : 100.0f;
	const float Shield = Char ? Char->CurrentShield : 50.0f;
	const float MaxShield = Char ? Char->MaxShield : 50.0f;
	const float Stamina = Char ? Char->CurrentStamina : 100.0f;
	const float MaxStamina = Char ? Char->MaxStamina : 100.0f;

	const float BarW = BoxW - 90.0f;
	const float BarH = 10.0f;
	UFont* SmallFont = GetDebugHUDSmallFont();

	// 1. 生命值条 (绿色)
	Canvas->SetDrawColor(FColor::White);
	if (SmallFont) Canvas->DrawText(SmallFont, TEXT("HP:"), StartX + 15.0f, StartY + 14.0f);
	DrawRect(FLinearColor(0.15f, 0.15f, 0.15f, 0.9f), StartX + 70.0f, StartY + 16.0f, BarW, BarH);
	const float HealthRatio = FMath::Clamp(Health / FMath::Max(MaxHealth, 1.0f), 0.0f, 1.0f);
	DrawRect(FLinearColor(0.1f, 0.9f, 0.2f, 0.95f), StartX + 70.0f, StartY + 16.0f, BarW * HealthRatio, BarH);

	// 2. 护盾条 (青色)
	if (SmallFont) Canvas->DrawText(SmallFont, TEXT("SHIELD:"), StartX + 15.0f, StartY + 38.0f);
	DrawRect(FLinearColor(0.15f, 0.15f, 0.15f, 0.9f), StartX + 70.0f, StartY + 40.0f, BarW, BarH);
	const float ShieldRatio = FMath::Clamp(Shield / FMath::Max(MaxShield, 1.0f), 0.0f, 1.0f);
	DrawRect(FLinearColor(0.0f, 0.8f, 1.0f, 0.95f), StartX + 70.0f, StartY + 40.0f, BarW * ShieldRatio, BarH);

	// 3. 耐力条 (黄色)
	if (SmallFont) Canvas->DrawText(SmallFont, TEXT("STAMINA:"), StartX + 15.0f, StartY + 62.0f);
	DrawRect(FLinearColor(0.15f, 0.15f, 0.15f, 0.9f), StartX + 70.0f, StartY + 64.0f, BarW, BarH);
	const float StaminaRatio = FMath::Clamp(Stamina / FMath::Max(MaxStamina, 1.0f), 0.0f, 1.0f);
	DrawRect(FLinearColor(1.0f, 0.8f, 0.1f, 0.95f), StartX + 70.0f, StartY + 64.0f, BarW * StaminaRatio, BarH);

	// 4. 近失压制条 (橙红)：被子弹掠过头部的累积压制强度，超过阈值即"被压制"
	const float Suppression = (Char && Char->SuppressionComponent)
		? Char->SuppressionComponent->GetSuppressionAlpha() : 0.0f;
	if (SmallFont) Canvas->DrawText(SmallFont, TEXT("SUPPRESS:"), StartX + 15.0f, StartY + 86.0f);
	DrawRect(FLinearColor(0.15f, 0.15f, 0.15f, 0.9f), StartX + 90.0f, StartY + 88.0f, BarW - 20.0f, BarH);
	DrawRect(FLinearColor(1.0f, 0.35f, 0.1f, 0.95f), StartX + 90.0f, StartY + 88.0f,
		(BarW - 20.0f) * FMath::Clamp(Suppression, 0.0f, 1.0f), BarH);
}

void ACCB_LevelDebugHUD::DrawInteractionPrompt(float CenterX, float CenterY, ACCB_ProvingGroundsCharacter* Char)
{
	if (!Char) return;
	const FString Prompt = Char->GetInteractionPromptText().ToString();
	if (Prompt.IsEmpty()) return;

	if (Prompt != CachedInteractionPromptRaw)
	{
		CachedInteractionPromptRaw = Prompt;
		CachedInteractionPromptLines.Reset();
		Prompt.ParseIntoArrayLines(CachedInteractionPromptLines, false);
	}
	const TArray<FString>& Lines = CachedInteractionPromptLines;
	if (Lines.IsEmpty()) return;

	UFont* TextFont = GetDebugHUDTextFont();
	const float LineHeight = 26.0f;
	const float BoxW = 560.0f;
	const float BoxH = Lines.Num() * LineHeight + 26.0f;
	const float StartX = CenterX - BoxW * 0.5f;
	const float StartY = CenterY + 110.0f;

	FCanvasTileItem Bg(FVector2D(StartX, StartY), FVector2D(BoxW, BoxH), FLinearColor(0.01f, 0.02f, 0.05f, 0.88f));
	Bg.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Bg);

	DrawRect(FLinearColor(0.0f, 0.9f, 1.0f, 0.9f), StartX, StartY, BoxW, 2.0f);
	DrawRect(FLinearColor(0.0f, 0.9f, 1.0f, 0.9f), StartX, StartY + BoxH - 2.0f, BoxW, 2.0f);

	float CurrentY = StartY + 13.0f;
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		if (TextFont)
		{
			if (i == 0)
			{
				Canvas->SetDrawColor(FColor(255, 230, 80));
				Canvas->DrawText(TextFont, Lines[i], StartX + 20.0f, CurrentY, 1.12f, 1.12f);
			}
			else
			{
				Canvas->SetDrawColor(FColor(190, 225, 245));
				Canvas->DrawText(TextFont, Lines[i], StartX + 20.0f, CurrentY, 1.0f, 1.0f);
			}
		}
		CurrentY += LineHeight;
	}
}

void ACCB_LevelDebugHUD::DrawControlsGuide(float ScreenW, float ScreenH, float UIScale)
{
	UFont* TextFont = GetDebugHUDTextFont();
	const FString Line1 = TEXT("【移动】[WASD] 移动 [Shift] 冲刺 [Ctrl/C] 蹲伏 [Space] 跳 [V] 视角 [X] 切肩");
	const FString Line2 = TEXT("【战斗】[左键] 射击 [右键] 瞄准 [Alt] 屏息 [R] 换弹 [B] 模式 [Q] 格挡 [1-4] 切枪");
	const FString Line3 = TEXT("【界面】[K] 军械库 [J] 枪匠 [L] 规则 [F/E] 交互 [G/H] 医疗 [Tab] 展区清单");

	// 安全区：避开左下状态面板 (x=40..330) 与右下弹药面板 (x=ScreenW-330..ScreenW-40)
	const float SafeLeft = 346.0f;
	const float SafeRight = ScreenW - 346.0f;
	const float AvailWidth = SafeRight - SafeLeft;
	const bool bFitsBetweenSides = (AvailWidth >= 560.0f);

	const float TextScale = bFitsBetweenSides
		? FMath::Clamp(AvailWidth / 960.0f, 0.68f, 0.95f)
		: FMath::Clamp(UIScale * 0.85f, 0.65f, 0.90f);
	const float LineStep = 20.0f * TextScale;
	const float BoxW = bFitsBetweenSides ? FMath::Min(AvailWidth - 16.0f, 980.0f) : FMath::Min(ScreenW - 80.0f, 820.0f);
	const float BoxH = LineStep * 3.0f + 14.0f;
	const float StartX = (ScreenW - BoxW) * 0.5f;
	// 若 720p 等窄视口放不下中间横条，上移至左右仪表盘上方避免遮挡重叠
	const float StartY = bFitsBetweenSides ? (ScreenH - BoxH - 18.0f) : (ScreenH - 175.0f - BoxH);

	FCanvasTileItem Bg(FVector2D(StartX, StartY - 4.0f), FVector2D(BoxW, BoxH), FLinearColor(0.01f, 0.02f, 0.05f, 0.72f));
	Bg.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Bg);

	if (TextFont)
	{
		Canvas->SetDrawColor(FColor(180, 210, 240));
		Canvas->DrawText(TextFont, Line1, StartX + 10.0f, StartY + 2.0f, TextScale, TextScale);
		Canvas->DrawText(TextFont, Line2, StartX + 10.0f, StartY + 2.0f + LineStep, TextScale, TextScale);
		Canvas->SetDrawColor(FColor(150, 235, 180));
		Canvas->DrawText(TextFont, Line3, StartX + 10.0f, StartY + 2.0f + LineStep * 2.0f, TextScale, TextScale);
	}
}

void ACCB_LevelDebugHUD::DrawZoneHeader(float StartX, float StartY, float Width)
{
	FCanvasTileItem Background(FVector2D(StartX, StartY), FVector2D(Width, 65.0f), FLinearColor(0.02f, 0.04f, 0.08f, 0.85f));
	Background.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Background);

	UFont* TextFont = GetDebugHUDTextFont();
	if (!TextFont) return;

	const FString ZoneNameStr = ActiveZone.IsValid()
		? ActiveZone->ZoneTitle.ToString()
		: TEXT("中央军械与枪匠总控大厅 (Central Hub)");

	const FString HeaderStr = FString::Printf(TEXT("★ CoreCombat 3A 验证体系 | 当前展区: %s"), *ZoneNameStr);

	Canvas->SetDrawColor(FColor(255, 215, 0));
	Canvas->DrawText(TextFont, HeaderStr, StartX + 20.0f, StartY + 12.0f, 1.15f, 1.15f);

	const FString DescStr = ActiveZone.IsValid()
		? ActiveZone->ZoneDescription.ToString()
		: TEXT("出生点 / [K] 军械库自由配枪 / [J] 枪匠随时改装 / 规则总控台。靠近各实验翼自动激活专项捉虫看板。");

	Canvas->SetDrawColor(FColor(200, 220, 240));
	Canvas->DrawText(TextFont, DescStr, StartX + 22.0f, StartY + 40.0f);
}

void ACCB_LevelDebugHUD::DrawChecklistPanel(float StartX, float StartY, float Width, float Height)
{
	FCanvasTileItem Background(FVector2D(StartX, StartY), FVector2D(Width, Height), FLinearColor(0.01f, 0.02f, 0.05f, 0.80f));
	Background.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Background);

	UFont* TextFont = GetDebugHUDTextFont();
	if (!TextFont) return;

	Canvas->SetDrawColor(FColor(0, 230, 255));
	Canvas->DrawText(TextFont, TEXT("▶ 专项 QA 捉虫测试要点清单 (Checklist):"), StartX + 15.0f, StartY + 12.0f, 1.05f, 1.05f);

	float CurrentY = StartY + 40.0f;
	if (ActiveZone.IsValid() && ActiveZone->TestChecklist.Num() > 0)
	{
		for (int32 i = 0; i < ActiveZone->TestChecklist.Num(); ++i)
		{
			Canvas->SetDrawColor(FColor::White);
			const FString ItemStr = FString::Printf(TEXT("[#%d] %s"), i + 1, *ActiveZone->TestChecklist[i]);
			Canvas->DrawText(TextFont, ItemStr, StartX + 15.0f, CurrentY);
			CurrentY += 22.0f;
		}
	}
	else
	{
		Canvas->SetDrawColor(FColor(180, 180, 180));
		Canvas->DrawText(TextFont, TEXT("• 走近各实验室入口以展开对应实验台测试指导"), StartX + 15.0f, CurrentY);
		CurrentY += 24.0f;
		Canvas->DrawText(TextFont, TEXT("• [Lab 1] 100m 弹道、散布与 TTK 对账道 (正北)"), StartX + 15.0f, CurrentY);
		CurrentY += 22.0f;
		Canvas->DrawText(TextFont, TEXT("• [Lab 2] 材质穿透与可变角跳弹室 (东北)"), StartX + 15.0f, CurrentY);
		CurrentY += 22.0f;
		Canvas->DrawText(TextFont, TEXT("• [Lab 3] 开火模式与过热两脚架室 (正东)"), StartX + 15.0f, CurrentY);
		CurrentY += 22.0f;
		Canvas->DrawText(TextFont, TEXT("• [Lab 4] 动作状态机打断与移动道 (东南)"), StartX + 15.0f, CurrentY);
		CurrentY += 22.0f;
		Canvas->DrawText(TextFont, TEXT("• [Lab 5] 近战连招、招架与微步道场 (正南)"), StartX + 15.0f, CurrentY);
		CurrentY += 22.0f;
		Canvas->DrawText(TextFont, TEXT("• [Lab 6] 战术投掷物与部署物沙盒 (西南)"), StartX + 15.0f, CurrentY);
		CurrentY += 22.0f;
		Canvas->DrawText(TextFont, TEXT("• [Lab 7] 网络延迟骨骼回溯与反作弊 (正西)"), StartX + 15.0f, CurrentY);
		CurrentY += 22.0f;
		Canvas->DrawText(TextFont, TEXT("• [Lab 8] PvP、DBNO 倒地与 GAS 对账 (西北)"), StartX + 15.0f, CurrentY);
	}
}

void ACCB_LevelDebugHUD::DrawTelemetryPanel(float StartX, float StartY, float Width, float Height, UCCB_CombatComponent* CombatComp)
{
	FCanvasTileItem Background(FVector2D(StartX, StartY), FVector2D(Width, Height), FLinearColor(0.01f, 0.02f, 0.05f, 0.80f));
	Background.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Background);

	UFont* TextFont = GetDebugHUDTextFont();
	if (!TextFont) return;

	Canvas->SetDrawColor(FColor(50, 255, 120));
	Canvas->DrawText(TextFont, TEXT("▶ 实时战斗与武器 Telemetry 遥测:"), StartX + 15.0f, StartY + 12.0f, 1.05f, 1.05f);

	if (!CombatComp)
	{
		Canvas->SetDrawColor(FColor::Silver);
		Canvas->DrawText(TextFont, TEXT("无有效 CombatComponent"), StartX + 15.0f, StartY + 45.0f);
		return;
	}

	float CurrentY = StartY + 40.0f;

	const UCCB_WeaponDefinition* WeaponDef = CombatComp->GetWeaponDefinition();
	const FString WeaponName = WeaponDef ? WeaponDef->WeaponTag.ToString() : TEXT("未装配武器");
	const int32 Revision = CombatComp->GetWeaponPublicState().Revision;
	const FCCB_WeaponHandlingConfiguration& Handling = CombatComp->GetResolvedHandlingConfiguration();

	Canvas->SetDrawColor(FColor::White);
	Canvas->DrawText(TextFont, FString::Printf(TEXT("武器资产: %s (Rev %d)"), *WeaponName, Revision), StartX + 15.0f, CurrentY);
	CurrentY += 22.0f;

	Canvas->DrawText(TextFont,
		FString::Printf(TEXT("操控参数: AimIn: %.2fs | Reload: %.2fs"), Handling.AimInSeconds, Handling.TacticalReloadSeconds),
		StartX + 15.0f, CurrentY);
	CurrentY += 22.0f;

	Canvas->DrawText(TextFont,
		FString::Printf(TEXT("实时散布: Hip: %.2f° | ADS: %.2f°"), Handling.HipSpreadDegrees, Handling.AimedSpreadDegrees),
		StartX + 15.0f, CurrentY);
	CurrentY += 22.0f;

	const bool bGuarding = CombatComp->IsGuarding();
	const double GuardTime = CombatComp->GetGuardStartTimeSeconds();
	Canvas->DrawText(TextFont,
		FString::Printf(TEXT("防御状态: %s (举盾时刻: %.2f)"), bGuarding ? TEXT("GUARDING [举盾中]") : TEXT("OFF [未举盾]"), GuardTime),
		StartX + 15.0f, CurrentY);
	CurrentY += 22.0f;

	const float RTTMs = CombatComp->GetAuthoritativeRTT() * 1000.0f;
	Canvas->DrawText(TextFont,
		FString::Printf(TEXT("网络延迟: RTT: %.1f ms | 权威时钟: %.2fs"), RTTMs, CombatComp->GetSynchronizedServerTimeSeconds()),
		StartX + 15.0f, CurrentY);
	CurrentY += 22.0f;

	const int32 TimeErr = CombatComp->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError);
	const int32 OrigErr = CombatComp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError);
	const int32 AngleErr = CombatComp->GetRejectionCount(ECCB_ValidationRejectionReason::AngleError);
	const int32 RateErr = CombatComp->GetRejectionCount(ECCB_ValidationRejectionReason::FireRateError);
	const int32 RevErr = CombatComp->GetRejectionCount(ECCB_ValidationRejectionReason::RevisionMismatch);

	Canvas->SetDrawColor(FColor(255, 180, 50));
	Canvas->DrawText(TextFont,
		FString::Printf(TEXT("反作弊拦截: Time:%d Orig:%d Ang:%d Rate:%d Rev:%d"), TimeErr, OrigErr, AngleErr, RateErr, RevErr),
		StartX + 15.0f, CurrentY);
}
