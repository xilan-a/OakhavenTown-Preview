// Copyright @Xilan

#include "Subsystems/CCB_RulesetSubsystem.h"
#include "CoreCombat.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

void UCCB_RulesetSubsystem::Deinitialize()
{
	WorldFeatureConfigOverride.Reset();
	ActiveRuleset = nullptr;
	FallbackDefaultRuleset = nullptr;
	Super::Deinitialize();
}

UCCB_RulesetSubsystem* UCCB_RulesetSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World) return nullptr;
	return World->GetSubsystem<UCCB_RulesetSubsystem>();
}

void UCCB_RulesetSubsystem::SetRuleset(UCCB_CombatRuleSet* NewRuleset)
{
	ActiveRuleset = NewRuleset;
}

UCCB_CombatRuleSet* UCCB_RulesetSubsystem::GetActiveRuleset() const
{
	if (ActiveRuleset) return ActiveRuleset;
	return GetOrCreateFallbackRuleset();
}

const FCCB_RulesetCombat& UCCB_RulesetSubsystem::GetCombatRulesForTarget(const AActor* TargetActor) const
{
	const UCCB_CombatRuleSet* Ruleset = GetActiveRuleset();
	if (Ruleset) return Ruleset->GetCombatRulesForTarget(TargetActor);

	static const FCCB_RulesetCombat StaticDefaultRules;
	return StaticDefaultRules;
}

const FCCB_ValidationTolerances& UCCB_RulesetSubsystem::GetValidationTolerances() const
{
	const UCCB_CombatRuleSet* Ruleset = GetActiveRuleset();
	if (Ruleset) return Ruleset->ValidationTolerances;

	static const FCCB_ValidationTolerances StaticDefaultTolerances;
	return StaticDefaultTolerances;
}

bool UCCB_RulesetSubsystem::ShouldServerReplayRecoil() const
{
	const UCCB_CombatRuleSet* Ruleset = GetActiveRuleset();
	if (Ruleset) return Ruleset->bServerRecoilReplay;
	return false;
}

void UCCB_RulesetSubsystem::SetWorldFeatureConfigOverride(const FCCB_FeatureConfig& InConfig)
{
	WorldFeatureConfigOverride = InConfig;
}

void UCCB_RulesetSubsystem::ClearWorldFeatureConfigOverride()
{
	WorldFeatureConfigOverride.Reset();
}

const FCCB_FeatureConfig* UCCB_RulesetSubsystem::GetWorldFeatureConfigOverride() const
{
	return WorldFeatureConfigOverride.IsSet() ? &WorldFeatureConfigOverride.GetValue() : nullptr;
}

UCCB_CombatRuleSet* UCCB_RulesetSubsystem::GetOrCreateFallbackRuleset() const
{
	if (!FallbackDefaultRuleset)
	{
		UE_LOG(LogCoreCombat, Warning, TEXT("[UCCB_RulesetSubsystem] No active combat ruleset assigned. Instantiating fallback default ruleset."));
		FallbackDefaultRuleset = NewObject<UCCB_CombatRuleSet>(const_cast<UCCB_RulesetSubsystem*>(this));
		FallbackDefaultRuleset->ValidationTolerances = UCCB_DeveloperSettings::GetActiveConfig().NetworkAndLagComp.ValidationTolerances;
	}
	return FallbackDefaultRuleset;
}
