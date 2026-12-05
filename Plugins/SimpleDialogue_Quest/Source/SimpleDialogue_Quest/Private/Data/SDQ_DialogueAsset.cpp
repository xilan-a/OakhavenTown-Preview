// Copyright @Xilan

#include "Data/SDQ_DialogueAsset.h"

#include "Engine/World.h"
#include "Misc/Crc.h"
#include "Types/SDQ_Tags.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace SDQDialogueAssetPrivate
{
	FString GetCanonicalAssetPath(const USDQ_DialogueAsset* Asset)
	{
		if (!IsValid(Asset)) return FString();
		return UWorld::RemovePIEPrefix(Asset->GetPathName());
	}

	FGuid MakeDeterministicGuid(const FString& Key)
	{
		return FGuid(
			FCrc::StrCrc32(*(TEXT("SDQ.A.") + Key)),
			FCrc::StrCrc32(*(TEXT("SDQ.B.") + Key)),
			FCrc::StrCrc32(*(TEXT("SDQ.C.") + Key)),
			FCrc::StrCrc32(*(TEXT("SDQ.D.") + Key)));
	}
}

#if WITH_EDITOR
USDQ_DialogueAsset::FOnSyncDialogueTags USDQ_DialogueAsset::OnSyncDialogueTagsDelegate;
USDQ_DialogueAsset::FOnGetEditorDialogueNodeIDs USDQ_DialogueAsset::OnGetEditorDialogueNodeIDsDelegate;
#endif

USDQ_DialogueAsset::USDQ_DialogueAsset()
{
	if (!HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject | RF_NeedLoad))
	{
		DialogueGuid = FGuid::NewGuid();
	}
}

FPrimaryAssetId USDQ_DialogueAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId("Dialogue", GetFName());
}

void USDQ_DialogueAsset::PostLoad()
{
	Super::PostLoad();
	InvalidateGuidCache();
}

void USDQ_DialogueAsset::InvalidateGuidCache() const
{
	CachedNodeGuidToID.Reset();
	CachedGraphNodeCount = INDEX_NONE;
	bNodeGuidCacheDirty = true;
}

void USDQ_DialogueAsset::EnsureNodeGuidCache() const
{
	CachedNodeGuidToID.Reset();
	CachedNodeGuidToID.Reserve(GraphNodes.Num());
	for (const TPair<FName, FSDQ_DialogueNode>& Pair : GraphNodes)
	{
		const FGuid NodeGuid = ResolveNodeGuid(Pair.Key);
		if (NodeGuid.IsValid() && !CachedNodeGuidToID.Contains(NodeGuid))
		{
			CachedNodeGuidToID.Add(NodeGuid, Pair.Key);
		}
	}
	CachedGraphNodeCount = GraphNodes.Num();
	bNodeGuidCacheDirty = false;
}

FString USDQ_DialogueAsset::GetDialogueTypePrefix() const
{
	FGameplayTag PrefixTag;
	switch (DialogueType)
	{
	case ESDQ_DialogueType::Daily: PrefixTag = SDQ_Tags::Dialogue::Daily.GetTag(); break;
	case ESDQ_DialogueType::Quest: PrefixTag = SDQ_Tags::Dialogue::Quest.GetTag(); break;
	case ESDQ_DialogueType::Function: PrefixTag = SDQ_Tags::Dialogue::Function.GetTag(); break;
	default: PrefixTag = SDQ_Tags::Dialogue::Daily.GetTag(); break;
	}
	return PrefixTag.ToString();
}

FGameplayTag USDQ_DialogueAsset::GetResolvedDialogueTag() const
{
	if (!DialogueIdentifier.IsNone())
	{
		const FString Prefix = GetDialogueTypePrefix();
		if (Prefix.IsEmpty()) return FGameplayTag();
		const FName FullTagName(*FString::Printf(TEXT("%s.%s"), *Prefix, *DialogueIdentifier.ToString()));
		return FGameplayTag::RequestGameplayTag(FullTagName, false);
	}
	if (DialogueTag.IsValid()) return DialogueTag;
	return FGameplayTag();
}

TArray<FName> USDQ_DialogueAsset::GetValidDialogueNodeIDs() const
{
#if WITH_EDITOR
	if (OnGetEditorDialogueNodeIDsDelegate.IsBound())
	{
		const TArray<FName> EditorNodes = OnGetEditorDialogueNodeIDsDelegate.Execute(this);
		if (!EditorNodes.IsEmpty()) return EditorNodes;
	}
#endif

	TArray<FName> NodeIDs;
	GraphNodes.GenerateKeyArray(NodeIDs);
	NodeIDs.Sort([](const FName& A, const FName& B) { return A.ToString() < B.ToString(); });
	return NodeIDs;
}

FGuid USDQ_DialogueAsset::GetStableDialogueGuid() const
{
	if (DialogueGuid.IsValid()) return DialogueGuid;
	return SDQDialogueAssetPrivate::MakeDeterministicGuid(SDQDialogueAssetPrivate::GetCanonicalAssetPath(this));
}

FGuid USDQ_DialogueAsset::ResolveNodeGuid(FName NodeID) const
{
	if (const FSDQ_DialogueNode* Node = GraphNodes.Find(NodeID))
	{
		if (Node->NodeGuid.IsValid()) return Node->NodeGuid;
		return SDQDialogueAssetPrivate::MakeDeterministicGuid(
			SDQDialogueAssetPrivate::GetCanonicalAssetPath(this) + TEXT(".Node.") + NodeID.ToString());
	}
	return FGuid();
}

FName USDQ_DialogueAsset::ResolveNodeID(const FGuid& NodeGuid) const
{
	if (!NodeGuid.IsValid()) return NAME_None;

	if (bNodeGuidCacheDirty || CachedGraphNodeCount != GraphNodes.Num())
	{
		EnsureNodeGuidCache();
	}

	if (const FName* CachedID = CachedNodeGuidToID.Find(NodeGuid))
	{
		if (GraphNodes.Contains(*CachedID) && ResolveNodeGuid(*CachedID) == NodeGuid) return *CachedID;

		EnsureNodeGuidCache();
		if (const FName* RebuiltID = CachedNodeGuidToID.Find(NodeGuid)) return *RebuiltID;
	}

	return NAME_None;
}

const FSDQ_DialogueNode* USDQ_DialogueAsset::FindNodeByGuid(const FGuid& NodeGuid) const
{
	const FName NodeID = ResolveNodeID(NodeGuid);
	return NodeID.IsNone() ? nullptr : GraphNodes.Find(NodeID);
}

FGuid USDQ_DialogueAsset::ResolveOptionGuid(FName NodeID, int32 OptionIndex) const
{
	const FSDQ_DialogueNode* Node = GraphNodes.Find(NodeID);
	if (!Node || !Node->Options.IsValidIndex(OptionIndex)) return FGuid();

	const FSDQ_DialogueOption& Option = Node->Options[OptionIndex];
	if (Option.OptionGuid.IsValid()) return Option.OptionGuid;
	return SDQDialogueAssetPrivate::MakeDeterministicGuid(
		SDQDialogueAssetPrivate::GetCanonicalAssetPath(this) + TEXT(".Node.") + NodeID.ToString() + TEXT(".Option.") + FString::FromInt(OptionIndex));
}

int32 USDQ_DialogueAsset::ResolveOptionIndex(FName NodeID, const FGuid& OptionGuid) const
{
	const FSDQ_DialogueNode* Node = GraphNodes.Find(NodeID);
	if (!Node || !OptionGuid.IsValid()) return INDEX_NONE;

	for (int32 Index = 0; Index < Node->Options.Num(); ++Index)
	{
		if (ResolveOptionGuid(NodeID, Index) == OptionGuid) return Index;
	}
	return INDEX_NONE;
}

void USDQ_DialogueAsset::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);
	if (DuplicateMode != EDuplicateMode::PIE) EnsureStableGuids(true);
	InvalidateGuidCache();
}

void USDQ_DialogueAsset::EnsureStableGuids(bool bRegenerateAll)
{
	if (bRegenerateAll || !DialogueGuid.IsValid())
	{
		DialogueGuid = FGuid::NewGuid();
	}

	TSet<FGuid> SeenNodeGuids;
	for (TPair<FName, FSDQ_DialogueNode>& Pair : GraphNodes)
	{
		FSDQ_DialogueNode& Node = Pair.Value;
		if (bRegenerateAll || !Node.NodeGuid.IsValid() || SeenNodeGuids.Contains(Node.NodeGuid))
		{
			Node.NodeGuid = FGuid::NewGuid();
		}
		SeenNodeGuids.Add(Node.NodeGuid);

		TSet<FGuid> SeenOptionGuids;
		for (FSDQ_DialogueOption& Option : Node.Options)
		{
			if (bRegenerateAll || !Option.OptionGuid.IsValid() || SeenOptionGuids.Contains(Option.OptionGuid))
			{
				Option.OptionGuid = FGuid::NewGuid();
			}
			SeenOptionGuids.Add(Option.OptionGuid);
		}
	}

	InvalidateGuidCache();

	for (TPair<FName, FSDQ_DialogueNode>& Pair : GraphNodes)
	{
		FSDQ_DialogueNode& Node = Pair.Value;
		Node.NextNodeGuid = ResolveNodeGuid(Node.NextNodeID);
		for (FSDQ_DialogueOption& Option : Node.Options)
		{
			Option.NextNodeGuid = ResolveNodeGuid(Option.NextNodeID);
		}
	}

	for (FSDQ_DialogueEntryPoint& Entry : ConditionalStartNodes)
	{
		if (bRegenerateAll || !Entry.EntryGuid.IsValid())
		{
			Entry.EntryGuid = FGuid::NewGuid();
		}
		Entry.StartNodeGuid = ResolveNodeGuid(Entry.StartNodeID);
	}

	InvalidateGuidCache();
}

#if WITH_EDITOR
void USDQ_DialogueAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	EnsureStableGuids(false);
	const FName PropertyName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;
	if (PropertyName == GET_MEMBER_NAME_CHECKED(USDQ_DialogueAsset, DialogueIdentifier) ||
		PropertyName == GET_MEMBER_NAME_CHECKED(USDQ_DialogueAsset, DialogueType))
	{
		DialogueTag = DialogueIdentifier.IsNone() ? FGameplayTag() : GetResolvedDialogueTag();
	}
	InvalidateGuidCache();
}

EDataValidationResult USDQ_DialogueAsset::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	auto Fail = [&Context, &Result](const FText& Message)
	{
		Context.AddError(Message);
		Result = EDataValidationResult::Invalid;
	};
	auto Warn = [&Context](const FText& Message)
	{
		Context.AddWarning(Message);
	};

	if (!DialogueGuid.IsValid())
	{
		Fail(NSLOCTEXT("SDQValidation", "DialogueMissingGuid", "对话资产缺少稳定 GUID，请在 SDQ 图编辑器中执行升级/修复。"));
	}

	for (const FInstancedStruct& Condition : AvailabilityConditions)
	{
		if (!Condition.IsValid())
		{
			Fail(NSLOCTEXT("SDQValidation", "DialogueEmptyAvailabilityCondition", "对话资产的可用条件 (AvailabilityConditions) 包含空项。"));
		}
	}

	if (GraphNodes.IsEmpty())
	{
		Fail(NSLOCTEXT("SDQValidation", "DialogueEmptyGraph", "对话图没有任何节点。"));
		return Result;
	}
	if (!bRandomizeStartNode && !GraphNodes.Contains(StartNodeID))
	{
		Fail(NSLOCTEXT("SDQValidation", "DialogueMissingStart", "默认入口没有指向有效节点。"));
	}
	if (bRandomizeStartNode && RandomStartNodeIDs.IsEmpty())
	{
		Fail(NSLOCTEXT("SDQValidation", "DialogueEmptyRandom", "已启用随机入口，但随机入口列表为空。"));
	}
	if (PresentationMode == ESDQ_DialoguePresentationMode::NonBlocking)
	{
		if (NonBlockingResumeDistance > NonBlockingBreakDistance)
		{
			Fail(NSLOCTEXT("SDQValidation", "DialogueDistance", "非阻塞对话恢复距离不能大于中断距离。"));
		}
		if (NonBlockingMaxOptions < 1 || NonBlockingMaxOptions > 3)
		{
			Fail(NSLOCTEXT("SDQValidation", "DialogueOptionLimit", "非阻塞对话选项上限必须在 1 到 3 之间。"));
		}
	}

	TSet<FGuid> SeenNodeGuids;
	bool bHasMarkPlayedNode = false;
	for (const TPair<FName, FSDQ_DialogueNode>& Pair : GraphNodes)
	{
		const FSDQ_DialogueNode& Node = Pair.Value;
		if (Node.bMarkAssetAsPlayed) bHasMarkPlayedNode = true;

		if (!Node.NodeGuid.IsValid() || SeenNodeGuids.Contains(Node.NodeGuid))
		{
			Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueNodeGuid", "节点 {0} 缺少 GUID 或 GUID 重复。"), FText::FromName(Pair.Key)));
		}
		SeenNodeGuids.Add(Node.NodeGuid);

		if (!Node.NextNodeID.IsNone() && !GraphNodes.Contains(Node.NextNodeID))
		{
			Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueDanglingContinue", "节点 {0} 的 Continue 目标不存在。"), FText::FromName(Pair.Key)));
		}
		if (Node.NextNodeGuid.IsValid())
		{
			const FName ResolvedNextID = ResolveNodeID(Node.NextNodeGuid);
			if (ResolvedNextID.IsNone())
			{
				Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueDanglingContinueGuid", "节点 {0} 的 Continue 目标 GUID 不存在。"), FText::FromName(Pair.Key)));
			}
			else if (!Node.NextNodeID.IsNone() && ResolvedNextID != Node.NextNodeID)
			{
				Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueContinueGuidMismatch", "节点 {0} 的 NextNodeGuid 与 NextNodeID 指向不一致。"), FText::FromName(Pair.Key)));
			}
		}

		for (const FInstancedStruct& Action : Node.OnEnterActions)
		{
			if (!Action.IsValid())
			{
				Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueEmptyEnterAction", "节点 {0} 的进入动作 (OnEnterActions) 包含空项。"), FText::FromName(Pair.Key)));
			}
		}

		TSet<FGuid> SeenOptionGuids;
		for (const FSDQ_DialogueOption& Option : Node.Options)
		{
			if (!Option.OptionGuid.IsValid() || SeenOptionGuids.Contains(Option.OptionGuid))
			{
				Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueOptionGuid", "节点 {0} 存在缺失或重复的 Option GUID。"), FText::FromName(Pair.Key)));
			}
			SeenOptionGuids.Add(Option.OptionGuid);

			if (!Option.NextNodeID.IsNone() && !GraphNodes.Contains(Option.NextNodeID))
			{
				Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueDanglingOption", "节点 {0} 的选项目标不存在。"), FText::FromName(Pair.Key)));
			}
			if (Option.NextNodeGuid.IsValid())
			{
				const FName ResolvedOptNextID = ResolveNodeID(Option.NextNodeGuid);
				if (ResolvedOptNextID.IsNone())
				{
					Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueDanglingOptionGuid", "节点 {0} 的选项目标 GUID 不存在。"), FText::FromName(Pair.Key)));
				}
				else if (!Option.NextNodeID.IsNone() && ResolvedOptNextID != Option.NextNodeID)
				{
					Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueOptionGuidMismatch", "节点 {0} 的选项 NextNodeGuid 与 NextNodeID 指向不一致。"), FText::FromName(Pair.Key)));
				}
			}

			for (const FInstancedStruct& Condition : Option.ShowConditions)
			{
				if (!Condition.IsValid())
				{
					Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueEmptyOptionCondition", "节点 {0} 的选项包含空显示条件。"), FText::FromName(Pair.Key)));
				}
			}
			for (const FInstancedStruct& Condition : Option.EnableConditions)
			{
				if (!Condition.IsValid())
				{
					Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueEmptyOptionEnableCondition", "节点 {0} 的选项包含空启用条件。"), FText::FromName(Pair.Key)));
				}
			}
			for (const FInstancedStruct& Action : Option.OnSelectActions)
			{
				if (!Action.IsValid())
				{
					Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueEmptyOptionAction", "节点 {0} 的选项包含空选择动作。"), FText::FromName(Pair.Key)));
				}
			}
		}
	}

	for (const FName RandomStart : RandomStartNodeIDs)
	{
		if (!GraphNodes.Contains(RandomStart))
		{
			Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueRandomMissing", "随机入口 {0} 不存在。"), FText::FromName(RandomStart)));
		}
	}
	for (const FSDQ_DialogueEntryPoint& Entry : ConditionalStartNodes)
	{
		if (!Entry.StartNodeID.IsNone() && !GraphNodes.Contains(Entry.StartNodeID))
		{
			Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueConditionalMissing", "条件入口 {0} 不存在。"), FText::FromName(Entry.StartNodeID)));
		}
		if (Entry.StartNodeGuid.IsValid())
		{
			const FName ResolvedStartID = ResolveNodeID(Entry.StartNodeGuid);
			if (ResolvedStartID.IsNone())
			{
				Fail(NSLOCTEXT("SDQValidation", "DialogueConditionalMissingGuid", "条件入口的 StartNodeGuid 不存在。"));
			}
			else if (!Entry.StartNodeID.IsNone() && ResolvedStartID != Entry.StartNodeID)
			{
				Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueConditionalGuidMismatch", "条件入口 {0} 的 StartNodeGuid 与 StartNodeID 指向不一致。"), FText::FromName(Entry.StartNodeID)));
			}
		}
		else if (Entry.StartNodeID.IsNone())
		{
			Fail(NSLOCTEXT("SDQValidation", "DialogueConditionalEmptyTarget", "条件入口未配置有效的目标起始节点。"));
		}

		for (const FInstancedStruct& Condition : Entry.Conditions)
		{
			if (!Condition.IsValid())
			{
				Fail(FText::Format(NSLOCTEXT("SDQValidation", "DialogueEmptyEntryCondition", "条件入口 {0} 包含空条件。"), FText::FromName(Entry.StartNodeID)));
			}
		}
	}

	auto ResolveAutoSkipNextNodeID = [this](const FSDQ_DialogueNode& Node) -> FName
	{
		if (Node.NextNodeGuid.IsValid())
		{
			const FName ResolvedByGuid = ResolveNodeID(Node.NextNodeGuid);
			if (!ResolvedByGuid.IsNone()) return ResolvedByGuid;
		}
		return Node.NextNodeID;
	};

	TSet<FName> AutoSkipResolved;
	bool bHasAutoSkipCycle = false;
	for (const TPair<FName, FSDQ_DialogueNode>& Pair : GraphNodes)
	{
		if (AutoSkipResolved.Contains(Pair.Key)) continue;

		TSet<FName> VisitingPath;
		TArray<FName> PathOrder;
		FName CursorID = Pair.Key;
		while (!CursorID.IsNone())
		{
			if (AutoSkipResolved.Contains(CursorID)) break;
			if (VisitingPath.Contains(CursorID))
			{
				bHasAutoSkipCycle = true;
				break;
			}

			const FSDQ_DialogueNode* Node = GraphNodes.Find(CursorID);
			if (!Node || !Node->bAutoSkip)
			{
				AutoSkipResolved.Add(CursorID);
				break;
			}

			VisitingPath.Add(CursorID);
			PathOrder.Add(CursorID);
			CursorID = ResolveAutoSkipNextNodeID(*Node);
		}

		if (bHasAutoSkipCycle)
		{
			Fail(NSLOCTEXT("SDQValidation", "DialogueAutoSkipCycle", "对话包含无需玩家输入即可永久循环的 Auto-Skip 路径。"));
			break;
		}

		for (const FName VisitedID : PathOrder)
		{
			AutoSkipResolved.Add(VisitedID);
		}
	}

	if (Result == EDataValidationResult::NotValidated)
	{
		Result = EDataValidationResult::Valid;
	}
	if (ConditionalStartNodes.Num() > 0 && bRandomizeStartNode)
	{
		Warn(NSLOCTEXT("SDQValidation", "DialogueConditionalIgnored", "随机入口启用时，条件入口不会参与当前入口选择。"));
	}
	if (bPlayOnce && !bHasMarkPlayedNode)
	{
		Warn(NSLOCTEXT("SDQValidation", "DialoguePlayOnceNoMarkNode", "已启用 bPlayOnce，但对话图中没有任何节点勾选 bMarkAssetAsPlayed，可能导致该对话永不被标记为已播放。"));
	}
	return Result;
}
#endif
