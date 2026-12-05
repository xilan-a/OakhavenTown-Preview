// Copyright @Xilan

#include "Data/CCB_CombatRuleSet.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameplayTagAssetInterface.h"
#include "GenericTeamAgentInterface.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#include "Types/CCB_Tags.h"

namespace CCB_CombatRules
{
	static FGameplayTag GetTagTargetPlayer()
	{
		static const FGameplayTag Tag = CCB_Tags::Target_Player.GetTag();
		return Tag;
	}
	static FGameplayTag GetTagTargetAI()
	{
		static const FGameplayTag Tag = CCB_Tags::Target_AI.GetTag();
		return Tag;
	}
}

UCCB_CombatRuleSet::UCCB_CombatRuleSet()
{
	InvincibleTag = CCB_Tags::State_Invincible.GetTag();

	// Setup default target tuning
	VsPlayer.DamageScale = 1.0f;
	VsPlayer.HeadshotDamageScale = 1.5f;
	VsPlayer.FlinchScale = 1.0f;
	VsPlayer.bFriendlyFire = false;

	VsAI.DamageScale = 1.0f;
	VsAI.HeadshotDamageScale = 2.0f;
	VsAI.FlinchScale = 1.25f;
	VsAI.bFriendlyFire = false;
}

bool UCCB_CombatRuleSet::IsTargetPlayer(const AActor* TargetActor) const
{
	if (!TargetActor) return false;

	// Tag overrides have precedence
	if (const IGameplayTagAssetInterface* TagInterface = Cast<IGameplayTagAssetInterface>(TargetActor))
	{
		const FGameplayTag TagPlayer = CCB_CombatRules::GetTagTargetPlayer();
		if (TagPlayer.IsValid() && TagInterface->HasMatchingGameplayTag(TagPlayer)) return true;
		const FGameplayTag TagAI = CCB_CombatRules::GetTagTargetAI();
		if (TagAI.IsValid() && TagInterface->HasMatchingGameplayTag(TagAI)) return false;
	}

	if (const APawn* TargetPawn = Cast<APawn>(TargetActor))
	{
		if (TargetPawn->IsPlayerControlled() || TargetPawn->GetPlayerState() != nullptr) return true;
	}

	return false;
}

const FCCB_RulesetCombat& UCCB_CombatRuleSet::GetCombatRulesForTarget(const AActor* TargetActor) const
{
	if (IsTargetPlayer(TargetActor)) return VsPlayer;
	return VsAI;
}

bool UCCB_CombatRuleSet::CanDamage(const AActor* SourceActor, const AActor* TargetActor,
	FText& OutFailureReason) const
{
	FGameplayTag UnusedFailureTag;
	return CanDamage(SourceActor, TargetActor, OutFailureReason, UnusedFailureTag);
}

bool UCCB_CombatRuleSet::CanDamage(const AActor* SourceActor, const AActor* TargetActor,
	FText& OutFailureReason, FGameplayTag& OutFailureTag) const
{
	OutFailureTag = FGameplayTag::EmptyTag;

	if (!SourceActor || !TargetActor)
	{
		OutFailureReason = NSLOCTEXT("CoreCombat", "InvalidDamageActors", "Combat source and target must both be valid.");
		OutFailureTag = CCB_Tags::Failure_InvalidRequest.GetTag();
		return false;
	}

	if (SourceActor == TargetActor && !bAllowSelfDamage)
	{
		OutFailureReason = NSLOCTEXT("CoreCombat", "SelfDamageBlocked", "Self damage is disabled by the active combat rule set.");
		OutFailureTag = CCB_Tags::Failure_Validation.GetTag();
		return false;
	}

	if (InvincibleTag.IsValid())
	{
		if (const IGameplayTagAssetInterface* TagInterface = Cast<IGameplayTagAssetInterface>(TargetActor))
		{
			if (TagInterface->HasMatchingGameplayTag(InvincibleTag))
			{
				OutFailureReason = NSLOCTEXT("CoreCombat", "InvincibleTarget", "The target is invincible.");
				OutFailureTag = CCB_Tags::Failure_Validation.GetTag();
				return false;
			}
		}
	}

	const bool bSourcePlayer = IsTargetPlayer(SourceActor);
	const bool bTargetPlayer = IsTargetPlayer(TargetActor);
	const FCCB_RulesetCombat& Rules = GetCombatRulesForTarget(TargetActor);

	// 判定双方队伍关系，区分同队友伤与异队/自由混战 PvP 伤害 (DATA-24)
	bool bAreTeammates = false;
	auto ResolveTeamAgent = [](const AActor* InActor) -> const IGenericTeamAgentInterface*
	{
		if (!InActor) return nullptr;
		if (const IGenericTeamAgentInterface* DirectAgent = Cast<IGenericTeamAgentInterface>(InActor)) return DirectAgent;
		if (const APawn* Pawn = Cast<APawn>(InActor))
		{
			if (const IGenericTeamAgentInterface* CtrlAgent = Cast<IGenericTeamAgentInterface>(Pawn->GetController())) return CtrlAgent;
			if (const IGenericTeamAgentInterface* PSAgent = Cast<IGenericTeamAgentInterface>(Pawn->GetPlayerState())) return PSAgent;
		}
		return nullptr;
	};

	const IGenericTeamAgentInterface* SourceTeamAgent = ResolveTeamAgent(SourceActor);
	const IGenericTeamAgentInterface* TargetTeamAgent = ResolveTeamAgent(TargetActor);
	if (SourceTeamAgent && TargetTeamAgent)
	{
		const ETeamAttitude::Type Attitude = FGenericTeamId::GetAttitude(
			SourceTeamAgent->GetGenericTeamId(), TargetTeamAgent->GetGenericTeamId());
		if (Attitude == ETeamAttitude::Friendly)
		{
			bAreTeammates = true;
		}
		else if (Attitude == ETeamAttitude::Hostile)
		{
			bAreTeammates = false;
		}
		else
		{
			const FGenericTeamId SourceTeam = SourceTeamAgent->GetGenericTeamId();
			const FGenericTeamId TargetTeam = TargetTeamAgent->GetGenericTeamId();
			bAreTeammates = (SourceTeam != FGenericTeamId::NoTeam && SourceTeam == TargetTeam);
		}
	}
	else
	{
		// 未实现队伍接口时：FFA PvP 默认玩家互为敌对；仅当显式开启 bTreatPlayersWithoutTeamAsTeammates 时按合作队友处理
		bAreTeammates = (bSourcePlayer && bTargetPlayer) ? bTreatPlayersWithoutTeamAsTeammates : false;
	}

	if (bAreTeammates && !bAllowFriendlyFire && !Rules.bFriendlyFire)
	{
		OutFailureReason = NSLOCTEXT("CoreCombat", "FriendlyFireBlocked", "Friendly fire is disabled by the active combat rule set.");
		OutFailureTag = CCB_Tags::Failure_FriendlyFire.GetTag();
		return false;
	}

	if (bSourcePlayer && bTargetPlayer)
	{
		if (!bEnablePvP)
		{
			OutFailureReason = NSLOCTEXT("CoreCombat", "PvPDamageBlocked", "PvP damage is disabled by the active combat rule set.");
			OutFailureTag = CCB_Tags::Failure_Validation.GetTag();
			return false;
		}
	}
	else if (!bEnablePvE)
	{
		OutFailureReason = NSLOCTEXT("CoreCombat", "PvEDamageBlocked", "PvE damage is disabled by the active combat rule set.");
		OutFailureTag = CCB_Tags::Failure_Validation.GetTag();
		return false;
	}

	OutFailureReason = FText::GetEmpty();
	return true;
}

#if WITH_EDITOR
EDataValidationResult UCCB_CombatRuleSet::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);

	if (VsPlayer.DamageScale < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "NegativeVsPlayerDamageScale", "VsPlayer DamageScale must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}

	if (VsAI.DamageScale < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "NegativeVsAIDamageScale", "VsAI DamageScale must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}

	if (ValidationTolerances.BaseOriginToleranceCm < 0.0f ||
		ValidationTolerances.AimAngleToleranceDegrees < 0.0f ||
		ValidationTolerances.MaxRewindSeconds < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidTolerances", "Validation tolerances must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}

	if (Context.GetNumErrors() == 0)
	{
		Result = EDataValidationResult::Valid;
	}

	return Result;
}
#endif
