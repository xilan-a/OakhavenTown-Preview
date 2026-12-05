// Copyright @Xilan

#include "Data/SDQ_QuestAsset.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Types/SDQ_Tags.h"
#include "Misc/Crc.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace SDQQuestAssetPrivate
{
	FString StripPIEPrefixFromPath(FString Path)
	{
		const FString PieToken = TEXT("UEDPIE_");
		int32 SearchIdx = 0;
		while (true)
		{
			const int32 FoundIdx = Path.Find(PieToken, ESearchCase::CaseSensitive, ESearchDir::FromStart, SearchIdx);
			if (FoundIdx == INDEX_NONE) break;

			int32 Cursor = FoundIdx + PieToken.Len();
			while (Cursor < Path.Len() && FChar::IsDigit(Path[Cursor]))
			{
				++Cursor;
			}
			if (Cursor > FoundIdx + PieToken.Len() && Cursor < Path.Len() && Path[Cursor] == TEXT('_'))
			{
				Path.RemoveAt(FoundIdx, (Cursor - FoundIdx) + 1);
				SearchIdx = FoundIdx;
			}
			else
			{
				SearchIdx = FoundIdx + PieToken.Len();
			}
		}
		return Path;
	}

	FGuid MakeDeterministicGuid(const FString& Key)
	{
		return FGuid(
			FCrc::StrCrc32(*(TEXT("SDQ.Quest.A.") + Key)),
			FCrc::StrCrc32(*(TEXT("SDQ.Quest.B.") + Key)),
			FCrc::StrCrc32(*(TEXT("SDQ.Quest.C.") + Key)),
			FCrc::StrCrc32(*(TEXT("SDQ.Quest.D.") + Key)));
	}

	FString GetQuestLineRootPrefix(ESDQ_QuestLineType LineType)
	{
		const FGameplayTag RootTag = (LineType == ESDQ_QuestLineType::Main)
			? SDQ_Tags::Quest::MainRoot.GetTag()
			: SDQ_Tags::Quest::SideRoot.GetTag();
		if (RootTag.IsValid()) return RootTag.ToString();
		return (LineType == ESDQ_QuestLineType::Main) ? TEXT("Quest.Main") : TEXT("Quest.Side");
	}

	FGameplayTag TryBuildTagFromIdentifier(ESDQ_QuestLineType LineType, FString IdentifierStr)
	{
		if (IdentifierStr.StartsWith(TEXT("QA_"))) IdentifierStr = IdentifierStr.Mid(3);
		else if (IdentifierStr.StartsWith(TEXT("Quest_"))) IdentifierStr = IdentifierStr.Mid(6);
		if (IdentifierStr.IsEmpty()) return FGameplayTag();

		const FString Prefix = GetQuestLineRootPrefix(LineType);
		const FName TagName(*FString::Printf(TEXT("%s.%s"), *Prefix, *IdentifierStr));
		return FGameplayTag::RequestGameplayTag(TagName, false);
	}

#if WITH_EDITOR
	bool HasMandatoryObjectives(const FSDQ_QuestStageDef& Stage)
	{
		for (const TObjectPtr<USDQ_QuestObjective>& Objective : Stage.Objectives)
		{
			if (Objective && !Objective->bIsOptional) return true;
		}
		return false;
	}
#endif
}

#if WITH_EDITOR
USDQ_QuestAsset::FOnSyncQuestTags USDQ_QuestAsset::OnSyncQuestTagsDelegate;
#endif

USDQ_QuestAsset::USDQ_QuestAsset()
{
	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		QuestGuid = FGuid::NewGuid();
	}
}

FGameplayTag USDQ_QuestAsset::GetResolvedQuestTag() const
{
	if (!QuestIdentifier.IsNone())
	{
		const FGameplayTag DerivedTag = SDQQuestAssetPrivate::TryBuildTagFromIdentifier(
			QuestLineType,
			QuestIdentifier.ToString());
		if (DerivedTag.IsValid()) return DerivedTag;
	}

	if (QuestTag.IsValid()) return QuestTag;

	const FGameplayTag FallbackTag = SDQQuestAssetPrivate::TryBuildTagFromIdentifier(
		QuestLineType,
		GetName());
	if (FallbackTag.IsValid()) return FallbackTag;
	return FGameplayTag();
}

FPrimaryAssetId USDQ_QuestAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId("Quest", GetFName());
}

FGuid USDQ_QuestAsset::GetStableQuestGuid() const
{
	if (QuestGuid.IsValid()) return QuestGuid;
	return SDQQuestAssetPrivate::MakeDeterministicGuid(
		SDQQuestAssetPrivate::StripPIEPrefixFromPath(GetPathName()));
}

FGuid USDQ_QuestAsset::ResolveStageGuid(FGameplayTag StageTag) const
{
	if (const FSDQ_QuestStageDef* Stage = Stages.Find(StageTag))
	{
		if (Stage->StageGuid.IsValid()) return Stage->StageGuid;
		return SDQQuestAssetPrivate::MakeDeterministicGuid(
			SDQQuestAssetPrivate::StripPIEPrefixFromPath(GetPathName()) + TEXT(".Stage.") + StageTag.ToString());
	}
	return FGuid();
}

FGameplayTag USDQ_QuestAsset::ResolveStageTag(const FGuid& StageGuid) const
{
	if (!StageGuid.IsValid()) return FGameplayTag();
	for (const TPair<FGameplayTag, FSDQ_QuestStageDef>& Pair : Stages)
	{
		if (ResolveStageGuid(Pair.Key) == StageGuid) return Pair.Key;
	}
	return FGameplayTag();
}

const FSDQ_QuestStageDef* USDQ_QuestAsset::FindStageByGuid(const FGuid& StageGuid) const
{
	const FGameplayTag StageTag = ResolveStageTag(StageGuid);
	return StageTag.IsValid() ? Stages.Find(StageTag) : nullptr;
}

void USDQ_QuestAsset::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);
	if (DuplicateMode == EDuplicateMode::PIE) return;
	EnsureStableGuids(true);
}

void USDQ_QuestAsset::PostLoad()
{
	Super::PostLoad();

	const FGameplayTag ResolvedQuestTag = GetResolvedQuestTag();
	if (ResolvedQuestTag.IsValid() && (!QuestTag.IsValid() || QuestTag != ResolvedQuestTag))
	{
		QuestTag = ResolvedQuestTag;
	}

	if (!Stages.Contains(InitialStageTag))
	{
		for (const TPair<FGameplayTag, FSDQ_QuestStageDef>& Pair : Stages)
		{
			if (Pair.Key.IsValid())
			{
				InitialStageTag = Pair.Key;
				InitialStageGuid = ResolveStageGuid(Pair.Key);
				break;
			}
		}
	}
	else if (!InitialStageGuid.IsValid())
	{
		InitialStageGuid = ResolveStageGuid(InitialStageTag);
	}
}

void USDQ_QuestAsset::EnsureStableGuids(bool bRegenerateAll)
{
	if (bRegenerateAll || !QuestGuid.IsValid())
	{
		QuestGuid = FGuid::NewGuid();
	}

	for (TPair<FGameplayTag, FSDQ_QuestStageDef>& Pair : Stages)
	{
		FSDQ_QuestStageDef& Stage = Pair.Value;
		if (bRegenerateAll || !Stage.StageGuid.IsValid())
		{
			Stage.StageGuid = FGuid::NewGuid();
		}
		for (FSDQ_QuestTransition& Transition : Stage.Transitions)
		{
			if (bRegenerateAll || !Transition.TransitionGuid.IsValid())
			{
				Transition.TransitionGuid = FGuid::NewGuid();
			}
		}
	}

	InitialStageGuid = ResolveStageGuid(InitialStageTag);
	for (FSDQ_QuestTransition& Transition : GlobalTransitions)
	{
		if (bRegenerateAll || !Transition.TransitionGuid.IsValid())
		{
			Transition.TransitionGuid = FGuid::NewGuid();
		}
		Transition.TargetStageGuid = ResolveStageGuid(Transition.TargetStageTag);
	}
	for (TPair<FGameplayTag, FSDQ_QuestStageDef>& Pair : Stages)
	{
		FSDQ_QuestStageDef& Stage = Pair.Value;
		Stage.TimeoutStageGuid = ResolveStageGuid(Stage.TimeoutStageTag);
		for (FSDQ_QuestTransition& Transition : Stage.Transitions)
		{
			Transition.TargetStageGuid = ResolveStageGuid(Transition.TargetStageTag);
		}
	}
}

#if WITH_EDITOR
void USDQ_QuestAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	const FName PropertyName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;
	if (PropertyName == GET_MEMBER_NAME_CHECKED(USDQ_QuestAsset, QuestIdentifier) ||
		PropertyName == GET_MEMBER_NAME_CHECKED(USDQ_QuestAsset, QuestLineType))
	{
		const FGameplayTag ResolvedTag = GetResolvedQuestTag();
		if (ResolvedTag.IsValid()) QuestTag = ResolvedTag;
	}
}

EDataValidationResult USDQ_QuestAsset::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	auto Fail = [&Context, &Result](const FText& Message)
	{
		Context.AddError(Message);
		Result = EDataValidationResult::Invalid;
	};

	if (!QuestGuid.IsValid())
	{
		Fail(NSLOCTEXT("SDQValidation", "QuestMissingGuid", "任务资产缺少稳定 GUID，请在 SDQ 图编辑器中执行升级/修复。"));
	}
	const FGameplayTag ResolvedQuestTag = GetResolvedQuestTag();
	if (!ResolvedQuestTag.IsValid() && !QuestTag.IsValid())
	{
		Fail(NSLOCTEXT("SDQValidation", "QuestMissingTag", "任务资产缺少有效的 QuestTag。"));
	}
	if (Stages.IsEmpty())
	{
		Fail(NSLOCTEXT("SDQValidation", "QuestEmptyGraph", "任务图没有任何阶段。"));
		return Result;
	}
	if (!Stages.Contains(InitialStageTag))
	{
		Fail(NSLOCTEXT("SDQValidation", "QuestMissingInitial", "InitialStageTag 没有指向有效阶段。"));
	}

	TSet<FGuid> SeenStageGuids;
	for (const TPair<FGameplayTag, FSDQ_QuestStageDef>& Pair : Stages)
	{
		const FSDQ_QuestStageDef& Stage = Pair.Value;
		if (!Stage.StageGuid.IsValid() || SeenStageGuids.Contains(Stage.StageGuid))
		{
			Fail(FText::Format(NSLOCTEXT("SDQValidation", "QuestStageGuid", "阶段 {0} 缺少 GUID 或 GUID 重复。"), FText::FromString(Pair.Key.ToString())));
		}
		SeenStageGuids.Add(Stage.StageGuid);

		for (int32 ObjIdx = 0; ObjIdx < Stage.Objectives.Num(); ++ObjIdx)
		{
			if (!Stage.Objectives[ObjIdx])
			{
				Fail(FText::Format(NSLOCTEXT("SDQValidation", "QuestNullObjective", "阶段 {0} 的目标列表索引 {1} 为空（nullptr）。"), FText::FromString(Pair.Key.ToString()), FText::AsNumber(ObjIdx)));
			}
		}

		if (Stage.QuestStateIfReachingThisStage != ESDQ_QuestState::Active && !Stage.Transitions.IsEmpty())
		{
			Fail(FText::Format(NSLOCTEXT("SDQValidation", "QuestTerminalEdges", "终态阶段 {0} 不能再配置普通 Transition。"), FText::FromString(Pair.Key.ToString())));
		}
		if (Stage.TimeLimit < 0.f)
		{
			Fail(FText::Format(NSLOCTEXT("SDQValidation", "QuestNegativeTime", "阶段 {0} 的 TimeLimit 不能为负数。"), FText::FromString(Pair.Key.ToString())));
		}
		if (Stage.TimeLimit > 0.f && Stage.TimeoutStageTag.IsValid() && !Stages.Contains(Stage.TimeoutStageTag))
		{
			Fail(FText::Format(NSLOCTEXT("SDQValidation", "QuestTimeoutTarget", "阶段 {0} 的超时目标不存在。"), FText::FromString(Pair.Key.ToString())));
		}

		int32 UnconditionalCount = 0;
		TSet<FGuid> SeenTransitionGuids;
		for (const FSDQ_QuestTransition& Transition : Stage.Transitions)
		{
			if (!Transition.TransitionGuid.IsValid() || SeenTransitionGuids.Contains(Transition.TransitionGuid))
			{
				Fail(FText::Format(NSLOCTEXT("SDQValidation", "QuestTransitionGuid", "阶段 {0} 存在缺失或重复的 Transition GUID。"), FText::FromString(Pair.Key.ToString())));
			}
			SeenTransitionGuids.Add(Transition.TransitionGuid);
			if (Transition.TargetStageTag.IsValid())
			{
				if (!Stages.Contains(Transition.TargetStageTag))
				{
					Fail(FText::Format(NSLOCTEXT("SDQValidation", "QuestDanglingTransition", "阶段 {0} 存在无效 Transition 目标。"), FText::FromString(Pair.Key.ToString())));
				}
				if (Transition.TargetStageTag == Pair.Key)
				{
					Fail(FText::Format(NSLOCTEXT("SDQValidation", "QuestSelfLoopTransition", "阶段 {0} 存在指向自身的局部 Transition 自环。"), FText::FromString(Pair.Key.ToString())));
				}
				if (Transition.Conditions.IsEmpty())
				{
					++UnconditionalCount;
				}
			}
			else
			{
				Context.AddWarning(FText::Format(NSLOCTEXT("SDQValidation", "QuestUnconnectedTransition", "阶段 {0} 存在未连接目标的 Transition 分支。"), FText::FromString(Pair.Key.ToString())));
			}
			for (const FInstancedStruct& Condition : Transition.Conditions)
			{
				if (!Condition.IsValid())
				{
					Fail(FText::Format(NSLOCTEXT("SDQValidation", "QuestEmptyCondition", "阶段 {0} 的 Transition 包含空条件。"), FText::FromString(Pair.Key.ToString())));
				}
			}
		}
		if (UnconditionalCount > 1)
		{
			Context.AddWarning(FText::Format(NSLOCTEXT("SDQValidation", "QuestMultipleUnconditional", "阶段 {0} 有多个无条件有效出口，后续出口可能不可达。"), FText::FromString(Pair.Key.ToString())));
		}
	}

	TSet<FGuid> SeenGlobalTransitionGuids;
	for (const FSDQ_QuestTransition& Transition : GlobalTransitions)
	{
		if (!Transition.TransitionGuid.IsValid() || SeenGlobalTransitionGuids.Contains(Transition.TransitionGuid))
		{
			Fail(NSLOCTEXT("SDQValidation", "QuestGlobalTransitionGuid", "Global Transition 存在缺失或重复的 GUID。"));
		}
		SeenGlobalTransitionGuids.Add(Transition.TransitionGuid);

		if (!Stages.Contains(Transition.TargetStageTag))
		{
			Fail(NSLOCTEXT("SDQValidation", "QuestGlobalTarget", "Global Transition 存在无效目标阶段。"));
		}
		for (const FInstancedStruct& Condition : Transition.Conditions)
		{
			if (!Condition.IsValid())
			{
				Fail(NSLOCTEXT("SDQValidation", "QuestGlobalEmptyCondition", "Global Transition 包含空条件。"));
			}
		}
	}

	TSet<FGameplayTag> Resolved;
	TSet<FGameplayTag> Visiting;
	TFunction<bool(FGameplayTag)> HasUnconditionalCycle = [&](FGameplayTag StageTag)
	{
		if (Resolved.Contains(StageTag)) return false;
		if (Visiting.Contains(StageTag)) return true;

		const FSDQ_QuestStageDef* Stage = Stages.Find(StageTag);
		if (!Stage) return false;
		if (Stage->QuestStateIfReachingThisStage != ESDQ_QuestState::Active)
		{
			Resolved.Add(StageTag);
			return false;
		}

		Visiting.Add(StageTag);

		for (const FSDQ_QuestTransition& GlobalTransition : GlobalTransitions)
		{
			if (GlobalTransition.Conditions.IsEmpty()
				&& GlobalTransition.TargetStageTag.IsValid()
				&& GlobalTransition.TargetStageTag != StageTag
				&& HasUnconditionalCycle(GlobalTransition.TargetStageTag))
			{
				return true;
			}
		}

		const bool bHasMandatory = SDQQuestAssetPrivate::HasMandatoryObjectives(*Stage);
		for (const FSDQ_QuestTransition& Transition : Stage->Transitions)
		{
			const bool bHasObjectiveGuard = Transition.bRequireAllStageObjectivesComplete && bHasMandatory;
			if (!bHasObjectiveGuard
				&& Transition.Conditions.IsEmpty()
				&& Transition.TargetStageTag.IsValid()
				&& HasUnconditionalCycle(Transition.TargetStageTag))
			{
				return true;
			}
		}

		Visiting.Remove(StageTag);
		Resolved.Add(StageTag);
		return false;
	};
	for (const TPair<FGameplayTag, FSDQ_QuestStageDef>& Pair : Stages)
	{
		if (HasUnconditionalCycle(Pair.Key))
		{
			Fail(NSLOCTEXT("SDQValidation", "QuestUnconditionalCycle", "任务包含无需事件即可永久循环的无条件 Transition。"));
			break;
		}
	}

	if (Result == EDataValidationResult::NotValidated)
	{
		Result = EDataValidationResult::Valid;
	}
	return Result;
}
#endif
