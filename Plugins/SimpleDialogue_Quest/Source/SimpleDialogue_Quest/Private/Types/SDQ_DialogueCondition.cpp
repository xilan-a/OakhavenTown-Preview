// Copyright @Xilan

#include "Types/SDQ_DialogueCondition.h"

#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Data/SDQ_QuestAsset.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Modules/SDQ_QuestObjective.h"
#include "SimpleDialogue_Quest.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Types/SDQ_QuestTypes.h"

namespace
{
bool CompareIntValues(int32 CurrentValue, int32 RequiredValue, ESDQ_CompareOp Op)
{
	switch (Op)
	{
	case ESDQ_CompareOp::EqualTo:				return CurrentValue == RequiredValue;
	case ESDQ_CompareOp::NotEqualTo:			return CurrentValue != RequiredValue;
	case ESDQ_CompareOp::GreaterThan:			return CurrentValue > RequiredValue;
	case ESDQ_CompareOp::GreaterThanOrEqualTo:	return CurrentValue >= RequiredValue;
	case ESDQ_CompareOp::LessThan:				return CurrentValue < RequiredValue;
	case ESDQ_CompareOp::LessThanOrEqualTo:		return CurrentValue <= RequiredValue;
	default:									return false;
	}
}

bool AreEntryStageObjectivesComplete(const FSDQ_QuestStateEntry* Entry)
{
	if (!Entry || Entry->ActiveObjectives.IsEmpty()) return false;

	int32 MandatoryCount = 0;
	bool bAllMandatoryCompleted = true;
	bool bAnyCompleted = false;

	for (const USDQ_QuestObjective* Obj : Entry->ActiveObjectives)
	{
		if (!IsValid(Obj)) continue;
		if (Obj->IsCompleted()) bAnyCompleted = true;
		if (!Obj->IsOptional())
		{
			++MandatoryCount;
			if (!Obj->IsCompleted()) bAllMandatoryCompleted = false;
		}
	}

	return (MandatoryCount > 0) ? bAllMandatoryCompleted : bAnyCompleted;
}

bool CheckInventoryInterface(UObject* TargetObj, FGameplayTag ItemTag, int32 RequiredCount)
{
	if (!IsValid(TargetObj) || !ItemTag.IsValid() || RequiredCount <= 0) return false;
	UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj);
	if (!IsValid(InvTarget)) return false;
	return ISDQ_NarrativeInventoryInterface::SafeHasItem(InvTarget, ItemTag, RequiredCount);
}

bool CheckMoney(UObject* TargetObj, int32 RequiredAmount)
{
	if (!IsValid(TargetObj) || RequiredAmount < 0) return false;
	UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj);
	if (!IsValid(InvTarget)) return false;
	return ISDQ_NarrativeInventoryInterface::SafeHasMoney(InvTarget, static_cast<int64>(RequiredAmount));
}
}

bool FSDQ_DialogueConditionBase::IsSatisfied(const FSDQ_NarrativeExecutionContext& Context) const
{
	if (!IsConfigurationValid())
	{
		UE_LOG(LogSDQ, Warning,
			TEXT("SDQ_DialogueCondition: Invalid condition configuration (bInverseCondition=%s); failing closed without inversion."),
			bInverseCondition ? TEXT("true") : TEXT("false"));
		return false;
	}

	const bool bResult = EvaluateConditionWithContext(Context);
	return bInverseCondition ? !bResult : bResult;
}

FGameplayTag FSDQ_Condition_Relationship::GetResolvedNPCTag() const
{
	return IsValid(NPCDef) ? NPCDef->NPCTag : FGameplayTag();
}

bool FSDQ_Condition_Relationship::IsConfigurationValid() const
{
	return GetResolvedNPCTag().IsValid();
}

bool FSDQ_Condition_Relationship::EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const
{
	const FGameplayTag ResolvedNPCTag = GetResolvedNPCTag();
	if (!ResolvedNPCTag.IsValid()) return false;

	const USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;

	return CompareIntValues(PQC->GetRelationship(ResolvedNPCTag), RequiredValue, CompareOp);
}

FSDQ_Condition_QuestState::FSDQ_Condition_QuestState()
	: QuestAsset(nullptr)
	, bCheckUnstarted(false)
	, bCheckEnded(false)
	, RequiredState(ESDQ_QuestState::Active)
	, bCheckSpecificStage(false)
{
}

bool FSDQ_Condition_QuestState::IsConfigurationValid() const
{
	if (!IsValid(QuestAsset)) return false;
	if (!bCheckUnstarted && !bCheckEnded &&
		RequiredState == ESDQ_QuestState::Active &&
		bCheckSpecificStage && !RequiredStageTag.IsValid())
	{
		return false;
	}
	return true;
}

bool FSDQ_Condition_QuestState::EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const
{
	if (!IsValid(QuestAsset)) return false;

	ESDQ_QuestState CurrentState = ESDQ_QuestState::Unstarted;
	FGameplayTag CurrentStageTag = FGameplayTag::EmptyTag;

	if (Scope == ESDQ_QuestScope::World)
	{
		const USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC)) return false;

		CurrentState = WQC->GetQuestState(QuestAsset);
		CurrentStageTag = WQC->GetQuestStageTag(QuestAsset);
	}
	else
	{
		const USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
		if (!IsValid(PQC)) return false;

		CurrentState = PQC->GetQuestState(QuestAsset);
		CurrentStageTag = PQC->GetQuestStageTag(QuestAsset);
	}

	const bool bIsActive = (CurrentState == ESDQ_QuestState::Active);
	const bool bIsCompleted = (CurrentState == ESDQ_QuestState::Succeeded);
	const bool bIsFailed = (CurrentState == ESDQ_QuestState::Failed);
	const bool bIsUnstarted = (CurrentState == ESDQ_QuestState::Unstarted);

	if (bCheckUnstarted) return bIsUnstarted;
	if (bCheckEnded) return bIsCompleted || bIsFailed;

	switch (RequiredState)
	{
	case ESDQ_QuestState::Unstarted:
		return bIsUnstarted;
	case ESDQ_QuestState::Active:
		if (!bIsActive) return false;
		if (bCheckSpecificStage)
		{
			if (!RequiredStageTag.IsValid()) return false;
			return CurrentStageTag == RequiredStageTag;
		}
		return true;
	case ESDQ_QuestState::Succeeded:
		return bIsCompleted;
	case ESDQ_QuestState::Failed:
		return bIsFailed;
	default:
		return false;
	}
}

FGameplayTag FSDQ_Condition_HasItem::GetResolvedItemTag() const
{
	return SDQ::ItemAssetHelpers::ResolveItemTag(ItemDef);
}

bool FSDQ_Condition_HasItem::IsConfigurationValid() const
{
	return GetResolvedItemTag().IsValid() && RequiredCount > 0;
}

bool FSDQ_Condition_HasItem::EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const
{
	UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, Target);
	return CheckInventoryInterface(TargetObj, GetResolvedItemTag(), RequiredCount);
}

bool FSDQ_Condition_HasMoney::IsConfigurationValid() const
{
	return RequiredAmount >= 0;
}

bool FSDQ_Condition_HasMoney::EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const
{
	UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, Target);
	return CheckMoney(TargetObj, RequiredAmount);
}

bool FSDQ_Condition_StageObjectivesComplete::IsConfigurationValid() const
{
	return IsValid(QuestAsset);
}

bool FSDQ_Condition_StageObjectivesComplete::EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const
{
	if (!IsValid(QuestAsset)) return false;

	if (Scope == ESDQ_QuestScope::World)
	{
		USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC)) return false;
		return AreEntryStageObjectivesComplete(WQC->GetActiveQuestEntry(QuestAsset.Get()));
	}

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;
	return AreEntryStageObjectivesComplete(PQC->GetActiveQuestEntry(QuestAsset.Get()));
}

bool FSDQ_Condition_HasNarrativeFlag::IsConfigurationValid() const
{
	return FlagTag.IsValid();
}

bool FSDQ_Condition_HasNarrativeFlag::EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const
{
	if (!FlagTag.IsValid()) return false;

	if (Scope == ESDQ_QuestScope::World)
	{
		const USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC)) return false;
		return WQC->HasNarrativeFlag(FlagTag);
	}

	const USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;
	return PQC->HasNarrativeFlag(FlagTag);
}

bool FSDQ_Condition_NarrativeInt::IsConfigurationValid() const
{
	return IntTag.IsValid();
}

bool FSDQ_Condition_NarrativeInt::EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const
{
	if (!IntTag.IsValid()) return false;

	if (Scope == ESDQ_QuestScope::World)
	{
		const USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC)) return false;
		return CompareIntValues(WQC->GetNarrativeInt(IntTag), RequiredValue, CompareOp);
	}

	const USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;
	return CompareIntValues(PQC->GetNarrativeInt(IntTag), RequiredValue, CompareOp);
}
