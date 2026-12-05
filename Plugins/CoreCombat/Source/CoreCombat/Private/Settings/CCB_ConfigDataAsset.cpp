// Copyright @Xilan

#include "Settings/CCB_ConfigDataAsset.h"
#include "UObject/Package.h"

UCCB_ConfigDataAsset* UCCB_ConfigDataAsset::MakeRealisticPreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UCCB_ConfigDataAsset* Asset = NewObject<UCCB_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = FText::FromString(TEXT("Realistic Hardcore Preset"));
	Asset->Config.DamageAndDefense.GlobalDamageScale = 1.25f;
	Asset->Config.DamageAndDefense.GlobalHeadshotScale = 1.5f;
	Asset->Config.BallisticsAndPenetration.bEnableBallisticSimulation = true;
	Asset->Config.BallisticsAndPenetration.bEnableBallisticGravityAndDrag = true;
	Asset->Config.BallisticsAndPenetration.bEnablePenetration = true;
	Asset->Config.BallisticsAndPenetration.bEnableRicochet = true;
	Asset->Config.SpreadAndRecoil.GlobalVerticalRecoilScale = 1.35f;
	Asset->Config.SpreadAndRecoil.GlobalHorizontalRecoilScale = 1.25f;
	Asset->Config.TacticalMechanics.bEnableSuppression = true;
	Asset->Config.TacticalMechanics.GlobalSuppressionScale = 1.4f;
	Asset->Config.PresentationAndFeel.GlobalCameraShakeScale = 1.2f;
	Asset->Config.PresentationAndFeel.GlobalScreenFXIntensity = 1.25f;
	return Asset;
}

UCCB_ConfigDataAsset* UCCB_ConfigDataAsset::MakeArcadePreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UCCB_ConfigDataAsset* Asset = NewObject<UCCB_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = FText::FromString(TEXT("Arcade Competitive Preset"));
	Asset->Config.DamageAndDefense.GlobalDamageScale = 1.0f;
	Asset->Config.DamageAndDefense.GlobalParryWindowScale = 1.35f;
	Asset->Config.BallisticsAndPenetration.bEnableBallisticGravityAndDrag = false;
	Asset->Config.SpreadAndRecoil.GlobalSpreadScale = 0.65f;
	Asset->Config.SpreadAndRecoil.GlobalVerticalRecoilScale = 0.7f;
	Asset->Config.SpreadAndRecoil.GlobalHorizontalRecoilScale = 0.6f;
	Asset->Config.TacticalMechanics.bEnableSuppression = false;
	Asset->Config.TacticalMechanics.GlobalAimAssistScale = 1.25f;
	Asset->Config.PresentationAndFeel.GlobalCameraShakeScale = 0.85f;
	Asset->Config.PresentationAndFeel.GlobalScreenFXIntensity = 0.85f;
	return Asset;
}

UCCB_ConfigDataAsset* UCCB_ConfigDataAsset::MakeMinimalPerformancePreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UCCB_ConfigDataAsset* Asset = NewObject<UCCB_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = FText::FromString(TEXT("Minimal Performance Preset"));
	Asset->Config.BallisticsAndPenetration.bEnableBallisticSimulation = false;
	Asset->Config.BallisticsAndPenetration.bEnableBallisticGravityAndDrag = false;
	Asset->Config.BallisticsAndPenetration.bEnablePenetration = false;
	Asset->Config.BallisticsAndPenetration.bEnableRicochet = false;
	Asset->Config.SpreadAndRecoil.bEnableGunKickSpring = false;
	Asset->Config.TacticalMechanics.bEnableSuppression = false;
	Asset->Config.PresentationAndFeel.bEnableBulletTracers = false;
	Asset->Config.PresentationAndFeel.bEnableViewModelSwayAndBob = false;
	Asset->Config.PresentationAndFeel.bEnableHitStop = false;
	Asset->Config.PresentationAndFeel.bEnableDynamicMuzzleLight = false;
	Asset->Config.PresentationAndFeel.bEnableShellEjection = false;
	Asset->Config.PresentationAndFeel.bEnableScreenPostProcessFX = false;
	return Asset;
}
