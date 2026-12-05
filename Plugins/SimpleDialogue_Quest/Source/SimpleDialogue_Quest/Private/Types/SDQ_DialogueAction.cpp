// Copyright @Xilan

#include "Types/SDQ_DialogueAction.h"

#include "Components/ActorComponent.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Interfaces/SDQ_NarrativeShopInterface.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "SimpleDialogue_Quest.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "TimerManager.h"

namespace
{
void SetActionFailure(FText& OutFailureReason, const TCHAR* Message)
{
	OutFailureReason = FText::FromString(Message);
}

void SetActionFailure(FText& OutFailureReason, const FText& Message)
{
	OutFailureReason = Message;
}

bool HasAuthorityForInventoryTarget(const FSDQ_NarrativeExecutionContext& Context, UObject* InvTarget)
{
	if (!IsValid(InvTarget)) return false;
	if (const AActor* OwnerActor = SDQ_DialogueResolvers::ResolveContextActor(InvTarget)) return OwnerActor->HasAuthority();
	return Context.bAuthority;
}

UObject* ResolveNarrativeShopTarget(AActor* ShopActor, FName PreferredComponentName, bool bRequireComponent)
{
	if (!IsValid(ShopActor)) return nullptr;

	if (!PreferredComponentName.IsNone())
	{
		for (UActorComponent* Comp : ShopActor->GetComponents())
		{
			if (!IsValid(Comp)) continue;
			if (Comp->GetFName() == PreferredComponentName &&
				Comp->GetClass()->ImplementsInterface(USDQ_NarrativeShopInterface::StaticClass()))
			{
				return Comp;
			}
		}
		if (bRequireComponent) return nullptr;
	}

	for (UActorComponent* Comp : ShopActor->GetComponents())
	{
		if (IsValid(Comp) && Comp->GetClass()->ImplementsInterface(USDQ_NarrativeShopInterface::StaticClass())) return Comp;
	}

	if (!bRequireComponent && ShopActor->GetClass()->ImplementsInterface(USDQ_NarrativeShopInterface::StaticClass())) return ShopActor;

	return nullptr;
}

bool IsPrerequisiteQuestSucceeded(
	const USDQ_QuestAsset* Prereq,
	const USDQ_PlayerQuestComponent* PQC,
	const USDQ_WorldQuestComponent* WQC)
{
	if (!IsValid(Prereq)) return true;
	if (IsValid(PQC) && PQC->GetQuestState(Prereq) == ESDQ_QuestState::Succeeded) return true;
	if (IsValid(WQC) && WQC->GetQuestState(Prereq) == ESDQ_QuestState::Succeeded) return true;
	return false;
}

struct FSDQ_ItemAccumKey
{
	UObject* InvTarget = nullptr;
	FGameplayTag ItemTag;

	bool operator==(const FSDQ_ItemAccumKey& Other) const
	{
		return InvTarget == Other.InvTarget && ItemTag == Other.ItemTag;
	}
};

uint32 GetTypeHash(const FSDQ_ItemAccumKey& Key)
{
	return HashCombine(GetTypeHash(Key.InvTarget), GetTypeHash(Key.ItemTag));
}

struct FSDQ_ItemAccumState
{
	int64 RunningNet = 0;
	int64 RequiredInitial = 0;
	int64 PeakPositive = 0;
};

struct FSDQ_MoneyAccumState
{
	int64 RunningDelta = 0;
	int64 RequiredInitial = 0;
};

enum class ESDQ_UndoOpKind : uint8
{
	GiveItem,
	RemoveItem,
	MoneyModifier
};

struct FSDQ_BatchUndoOp
{
	ESDQ_UndoOpKind Kind = ESDQ_UndoOpKind::GiveItem;
	TWeakObjectPtr<UObject> InvTarget;
	FGameplayTag ItemTag;
	int32 Count = 0;
	int64 MoneyDelta = 0;
};

void RollbackBatchUndoOps(const TArray<FSDQ_BatchUndoOp>& UndoLog)
{
	for (int32 Index = UndoLog.Num() - 1; Index >= 0; --Index)
	{
		const FSDQ_BatchUndoOp& Op = UndoLog[Index];
		UObject* InvTarget = Op.InvTarget.Get();
		if (!IsValid(InvTarget)) continue;

		switch (Op.Kind)
		{
		case ESDQ_UndoOpKind::GiveItem:
			ISDQ_NarrativeInventoryInterface::SafeRemoveItem(InvTarget, Op.ItemTag, Op.Count);
			break;
		case ESDQ_UndoOpKind::RemoveItem:
			ISDQ_NarrativeInventoryInterface::SafeAddItem(InvTarget, Op.ItemTag, Op.Count);
			break;
		case ESDQ_UndoOpKind::MoneyModifier:
			ISDQ_NarrativeInventoryInterface::SafeModifyMoney(InvTarget, -Op.MoneyDelta);
			break;
		}
	}
}

bool IsAuthorityDeductionAction(const FInstancedStruct& ActionStruct)
{
	if (ActionStruct.GetPtr<FSDQ_Action_RemoveItem>()) return true;
	if (const FSDQ_Action_MoneyModifier* MoneyAction = ActionStruct.GetPtr<FSDQ_Action_MoneyModifier>()) return MoneyAction->Amount < 0;
	return false;
}

bool PreflightCumulativeAuthorityResources(
	const TArray<FInstancedStruct>& Actions,
	const TArray<int32>& ExecutionOrder,
	const FSDQ_NarrativeExecutionContext& Context,
	FText& OutFailureReason)
{
	TMap<FSDQ_ItemAccumKey, FSDQ_ItemAccumState> ItemAccumMap;
	TMap<UObject*, FSDQ_MoneyAccumState> MoneyAccumMap;

	for (const int32 ActionIndex : ExecutionOrder)
	{
		const FInstancedStruct& ActionStruct = Actions[ActionIndex];
		const FSDQ_DialogueActionBase* Action = ActionStruct.GetPtr<FSDQ_DialogueActionBase>();
		if (!Action || Action->GetExecutionDomain() != ESDQ_ActionExecutionDomain::Authority) continue;
		if (Action->FailurePolicy != ESDQ_ActionFailurePolicy::AbortBatch) continue;

		if (const FSDQ_Action_GiveItem* GiveAction = ActionStruct.GetPtr<FSDQ_Action_GiveItem>())
		{
			UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, GiveAction->Target);
			UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj);
			const FGameplayTag Tag = GiveAction->GetResolvedItemTag();
			if (IsValid(InvTarget) && Tag.IsValid() && GiveAction->Count > 0)
			{
				FSDQ_ItemAccumState& State = ItemAccumMap.FindOrAdd({ InvTarget, Tag });
				State.RunningNet += static_cast<int64>(GiveAction->Count);
				if (State.RunningNet > State.PeakPositive) State.PeakPositive = State.RunningNet;
			}
		}
		else if (const FSDQ_Action_RemoveItem* RemoveAction = ActionStruct.GetPtr<FSDQ_Action_RemoveItem>())
		{
			UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, RemoveAction->Target);
			UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj);
			const FGameplayTag Tag = RemoveAction->GetResolvedItemTag();
			if (IsValid(InvTarget) && Tag.IsValid() && RemoveAction->Count > 0)
			{
				FSDQ_ItemAccumState& State = ItemAccumMap.FindOrAdd({ InvTarget, Tag });
				State.RunningNet -= static_cast<int64>(RemoveAction->Count);
				if (State.RunningNet < 0) State.RequiredInitial = FMath::Max(State.RequiredInitial, -State.RunningNet);
			}
		}
		else if (const FSDQ_Action_MoneyModifier* MoneyAction = ActionStruct.GetPtr<FSDQ_Action_MoneyModifier>())
		{
			UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, MoneyAction->Target);
			UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj);
			if (IsValid(InvTarget) && MoneyAction->Amount != 0)
			{
				FSDQ_MoneyAccumState& State = MoneyAccumMap.FindOrAdd(InvTarget);
				State.RunningDelta += static_cast<int64>(MoneyAction->Amount);
				if (State.RunningDelta < 0) State.RequiredInitial = FMath::Max(State.RequiredInitial, -State.RunningDelta);
			}
		}
	}

	for (const TPair<FSDQ_ItemAccumKey, FSDQ_ItemAccumState>& Pair : ItemAccumMap)
	{
		const FSDQ_ItemAccumKey& Key = Pair.Key;
		const FSDQ_ItemAccumState& State = Pair.Value;

		if (State.RequiredInitial > static_cast<int64>(MAX_int32) ||
			(State.RequiredInitial > 0 && !ISDQ_NarrativeInventoryInterface::SafeHasItem(Key.InvTarget, Key.ItemTag, static_cast<int32>(State.RequiredInitial))))
		{
			SetActionFailure(OutFailureReason, TEXT("同批动作累计所需物品数量不足。"));
			return false;
		}

		if (State.PeakPositive > static_cast<int64>(MAX_int32) ||
			(State.PeakPositive > 0 && !ISDQ_NarrativeInventoryInterface::SafeCanAddItem(Key.InvTarget, Key.ItemTag, static_cast<int32>(State.PeakPositive))))
		{
			SetActionFailure(OutFailureReason, TEXT("同批动作累计发放物品超出目标背包容量。"));
			return false;
		}
	}

	for (const TPair<UObject*, FSDQ_MoneyAccumState>& Pair : MoneyAccumMap)
	{
		if (Pair.Value.RequiredInitial > 0 && !ISDQ_NarrativeInventoryInterface::SafeHasMoney(Pair.Key, Pair.Value.RequiredInitial))
		{
			SetActionFailure(OutFailureReason, TEXT("同批动作累计所需金钱不足。"));
			return false;
		}
	}

	return true;
}

bool CanExecuteInventoryAction(
	const FSDQ_NarrativeExecutionContext& Context,
	ESDQ_InventoryTarget Target,
	FGameplayTag ItemTag,
	int32 Count,
	bool bIsGive,
	FText& OutFailureReason)
{
	UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, Target);
	UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj);
	if (!IsValid(InvTarget) || !ItemTag.IsValid() || Count <= 0)
	{
		SetActionFailure(OutFailureReason, TEXT("物品动作的目标、ItemTag 或数量无效。"));
		return false;
	}

	if (!HasAuthorityForInventoryTarget(Context, InvTarget))
	{
		SetActionFailure(OutFailureReason, TEXT("物品动作只能修改服务端权威背包。"));
		return false;
	}

	const bool bCanExecute = bIsGive
		? ISDQ_NarrativeInventoryInterface::SafeCanAddItem(InvTarget, ItemTag, Count)
		: ISDQ_NarrativeInventoryInterface::SafeHasItem(InvTarget, ItemTag, Count);

	if (!bCanExecute)
	{
		SetActionFailure(OutFailureReason, bIsGive ? TEXT("目标背包没有足够空间。") : TEXT("目标背包物品数量不足。"));
	}

	return bCanExecute;
}
}

bool FSDQ_DialogueActionBase::CanExecuteAction(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!SDQ_DialogueResolvers::ResolvePrimaryContextObject(Context))
	{
		SetActionFailure(OutFailureReason, TEXT("动作缺少有效执行上下文。"));
		return false;
	}
	return true;
}

bool FSDQ_DialogueActionBase::ExecuteActionWithContext(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	return CanExecuteAction(Context, OutFailureReason);
}

FSDQ_ActionBatchResult SDQ_ExecuteActionBatch(
	const TArray<FInstancedStruct>& Actions,
	const FSDQ_NarrativeExecutionContext& Context,
	ESDQ_ActionExecutionDomain Domain)
{
	FSDQ_ActionBatchResult Result;

	// Pass 1A: 逐条预检，确保所有 AbortBatch 动作均合法可执行
	for (int32 Index = 0; Index < Actions.Num(); ++Index)
	{
		const FInstancedStruct& ActionStruct = Actions[Index];
		const FSDQ_DialogueActionBase* Action = ActionStruct.GetPtr<FSDQ_DialogueActionBase>();
		if (!Action)
		{
			Result.bSucceeded = false;
			Result.FailureReason = NSLOCTEXT("SDQAction", "InvalidAction", "动作列表包含空或无效动作。");
			return Result;
		}
		if (Action->GetExecutionDomain() != Domain) continue;

		if (Action->FailurePolicy == ESDQ_ActionFailurePolicy::AbortBatch)
		{
			FText PreflightFailureReason;
			if (!Action->CanExecuteAction(Context, PreflightFailureReason))
			{
				Result.bSucceeded = false;
				Result.FailureReason = PreflightFailureReason;
				return Result;
			}
		}
	}

	// 构建执行顺序：权威域先扣后发（RemoveItem 与负向 MoneyModifier 优先执行，其余动作保持原始相对顺序）
	TArray<int32> ExecutionOrder;
	ExecutionOrder.Reserve(Actions.Num());
	if (Domain == ESDQ_ActionExecutionDomain::Authority)
	{
		for (int32 Index = 0; Index < Actions.Num(); ++Index)
		{
			const FSDQ_DialogueActionBase* Action = Actions[Index].GetPtr<FSDQ_DialogueActionBase>();
			if (Action && Action->GetExecutionDomain() == Domain && IsAuthorityDeductionAction(Actions[Index]))
			{
				ExecutionOrder.Add(Index);
			}
		}
		for (int32 Index = 0; Index < Actions.Num(); ++Index)
		{
			const FSDQ_DialogueActionBase* Action = Actions[Index].GetPtr<FSDQ_DialogueActionBase>();
			if (Action && Action->GetExecutionDomain() == Domain && !IsAuthorityDeductionAction(Actions[Index]))
			{
				ExecutionOrder.Add(Index);
			}
		}
	}
	else
	{
		for (int32 Index = 0; Index < Actions.Num(); ++Index)
		{
			const FSDQ_DialogueActionBase* Action = Actions[Index].GetPtr<FSDQ_DialogueActionBase>();
			if (Action && Action->GetExecutionDomain() == Domain)
			{
				ExecutionOrder.Add(Index);
			}
		}
	}

	// Pass 1B: 权威域同批资源累积预检（按与 Pass 2 一致的先扣后发顺序汇总 (InvTarget, ItemTag) 与金钱净增减与峰值需求）
	if (Domain == ESDQ_ActionExecutionDomain::Authority)
	{
		FText CumulativeFailureReason;
		if (!PreflightCumulativeAuthorityResources(Actions, ExecutionOrder, Context, CumulativeFailureReason))
		{
			Result.bSucceeded = false;
			Result.FailureReason = CumulativeFailureReason;
			return Result;
		}
	}

	// Pass 2: 正式执行并在 AbortBatch 运行期失败时对已执行的背包/金钱操作执行逆序补偿回滚
	TArray<FSDQ_BatchUndoOp> UndoLog;
	for (const int32 Index : ExecutionOrder)
	{
		const FInstancedStruct& ActionStruct = Actions[Index];
		const FSDQ_DialogueActionBase* Action = ActionStruct.GetPtr<FSDQ_DialogueActionBase>();
		if (!Action || Action->GetExecutionDomain() != Domain) continue;

		FText FailureReason;
		if (!Action->CanExecuteAction(Context, FailureReason) ||
			!Action->ExecuteActionWithContext(Context, FailureReason))
		{
			if (Action->FailurePolicy == ESDQ_ActionFailurePolicy::AbortBatch)
			{
				RollbackBatchUndoOps(UndoLog);
				Result.bSucceeded = false;
				Result.ExecutedCount = 0;
				Result.FailureReason = FailureReason;
				return Result;
			}
			++Result.SkippedCount;
			continue;
		}

		if (Domain == ESDQ_ActionExecutionDomain::Authority)
		{
			if (const FSDQ_Action_GiveItem* GiveAction = ActionStruct.GetPtr<FSDQ_Action_GiveItem>())
			{
				UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, GiveAction->Target);
				if (UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj); IsValid(InvTarget))
				{
					FSDQ_BatchUndoOp UndoOp;
					UndoOp.Kind = ESDQ_UndoOpKind::GiveItem;
					UndoOp.InvTarget = InvTarget;
					UndoOp.ItemTag = GiveAction->GetResolvedItemTag();
					UndoOp.Count = GiveAction->Count;
					UndoLog.Add(MoveTemp(UndoOp));
				}
			}
			else if (const FSDQ_Action_RemoveItem* RemoveAction = ActionStruct.GetPtr<FSDQ_Action_RemoveItem>())
			{
				UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, RemoveAction->Target);
				if (UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj); IsValid(InvTarget))
				{
					FSDQ_BatchUndoOp UndoOp;
					UndoOp.Kind = ESDQ_UndoOpKind::RemoveItem;
					UndoOp.InvTarget = InvTarget;
					UndoOp.ItemTag = RemoveAction->GetResolvedItemTag();
					UndoOp.Count = RemoveAction->Count;
					UndoLog.Add(MoveTemp(UndoOp));
				}
			}
			else if (const FSDQ_Action_MoneyModifier* MoneyAction = ActionStruct.GetPtr<FSDQ_Action_MoneyModifier>())
			{
				UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, MoneyAction->Target);
				if (UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj); IsValid(InvTarget))
				{
					FSDQ_BatchUndoOp UndoOp;
					UndoOp.Kind = ESDQ_UndoOpKind::MoneyModifier;
					UndoOp.InvTarget = InvTarget;
					UndoOp.MoneyDelta = static_cast<int64>(MoneyAction->Amount);
					UndoLog.Add(MoveTemp(UndoOp));
				}
			}
		}

		++Result.ExecutedCount;
	}

	return Result;
}

bool FSDQ_Action_PrintLog::ExecuteActionWithContext(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, Duration, TextColor, FString::Printf(TEXT("[Action PrintLog]: %s"), *MessageToPrint));
	}
	return true;
}

FGameplayTag FSDQ_Action_AddRelationship::GetResolvedNPCTag() const
{
	return IsValid(NPCDef) ? NPCDef->NPCTag : FGameplayTag();
}

bool FSDQ_Action_AddRelationship::CanExecuteAction(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	const FGameplayTag ResolvedTag = GetResolvedNPCTag();
	if (!ResolvedTag.IsValid() || !IsValid(PQC) || !IsValid(PQC->GetOwner()) || !PQC->GetOwner()->HasAuthority())
	{
		SetActionFailure(OutFailureReason, TEXT("好感度动作需要有效 NPC Tag 与服务端玩家任务组件。"));
		return false;
	}
	return true;
}

bool FSDQ_Action_AddRelationship::ExecuteActionWithContext(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;
	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;
	PQC->AddRelationship(GetResolvedNPCTag(), Amount);
	return true;
}

FGameplayTag FSDQ_Action_SetRelationship::GetResolvedNPCTag() const
{
	return IsValid(NPCDef) ? NPCDef->NPCTag : FGameplayTag();
}

bool FSDQ_Action_SetRelationship::CanExecuteAction(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	const FGameplayTag ResolvedTag = GetResolvedNPCTag();
	if (!ResolvedTag.IsValid() || !IsValid(PQC) || !IsValid(PQC->GetOwner()) || !PQC->GetOwner()->HasAuthority())
	{
		SetActionFailure(OutFailureReason, TEXT("好感度动作需要有效 NPC Tag 与服务端玩家任务组件。"));
		return false;
	}
	return true;
}

bool FSDQ_Action_SetRelationship::ExecuteActionWithContext(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;
	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;
	PQC->SetRelationship(GetResolvedNPCTag(), NewValue);
	return true;
}

FGameplayTag FSDQ_Action_GiveItem::GetResolvedItemTag() const
{
	return SDQ::ItemAssetHelpers::ResolveItemTag(ItemDef);
}

bool FSDQ_Action_GiveItem::CanExecuteAction(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	return CanExecuteInventoryAction(Context, Target, GetResolvedItemTag(), Count, true, OutFailureReason);
}

bool FSDQ_Action_GiveItem::ExecuteActionWithContext(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;

	UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, Target);
	UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj);
	const FGameplayTag ResolvedItemTag = GetResolvedItemTag();
	if (!ISDQ_NarrativeInventoryInterface::SafeAddItem(InvTarget, ResolvedItemTag, Count))
	{
		SetActionFailure(OutFailureReason, TEXT("向目标背包发放物品失败。"));
		return false;
	}

	if (Target == ESDQ_InventoryTarget::Player && IsValid(TargetObj))
	{
		if (UWorld* World = TargetObj->GetWorld())
		{
			if (UGameInstance* GI = World->GetGameInstance())
			{
				if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
				{
					AActor* InstigatorActor = SDQ_DialogueResolvers::ResolveContextActor(TargetObj);
					Subsystem->BroadcastCollectItem(InstigatorActor, ResolvedItemTag, Count);
				}
			}
		}
	}
	return true;
}

FGameplayTag FSDQ_Action_RemoveItem::GetResolvedItemTag() const
{
	return SDQ::ItemAssetHelpers::ResolveItemTag(ItemDef);
}

bool FSDQ_Action_RemoveItem::CanExecuteAction(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	return CanExecuteInventoryAction(Context, Target, GetResolvedItemTag(), Count, false, OutFailureReason);
}

bool FSDQ_Action_RemoveItem::ExecuteActionWithContext(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;

	UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, Target);
	UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj);
	if (!ISDQ_NarrativeInventoryInterface::SafeRemoveItem(InvTarget, GetResolvedItemTag(), Count))
	{
		SetActionFailure(OutFailureReason, TEXT("从目标背包移除物品失败。"));
		return false;
	}
	return true;
}

bool FSDQ_Action_MoneyModifier::CanExecuteAction(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, Target);
	UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj);
	if (Amount == 0 || !IsValid(InvTarget))
	{
		SetActionFailure(OutFailureReason, TEXT("金钱动作需要非零金额与有效的背包实现。"));
		return false;
	}

	if (!HasAuthorityForInventoryTarget(Context, InvTarget))
	{
		SetActionFailure(OutFailureReason, TEXT("金钱动作只能在服务端权威端执行。"));
		return false;
	}

	const int64 Delta64 = static_cast<int64>(Amount);
	if (Delta64 < 0 && !ISDQ_NarrativeInventoryInterface::SafeHasMoney(InvTarget, -Delta64))
	{
		SetActionFailure(OutFailureReason, TEXT("目标金钱不足。"));
		return false;
	}

	return true;
}

bool FSDQ_Action_MoneyModifier::ExecuteActionWithContext(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;

	UObject* TargetObj = SDQ_DialogueResolvers::ResolveInventoryTarget(Context, Target);
	UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(TargetObj);
	if (!ISDQ_NarrativeInventoryInterface::SafeModifyMoney(InvTarget, static_cast<int64>(Amount)))
	{
		SetActionFailure(OutFailureReason, TEXT("修改目标金钱失败。"));
		return false;
	}
	return true;
}

bool FSDQ_Action_StartQuest::CanExecuteAction(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!IsValid(QuestAsset) || !QuestAsset->Stages.Contains(QuestAsset->InitialStageTag))
	{
		SetActionFailure(OutFailureReason, TEXT("StartQuest 的任务或初始阶段无效。"));
		return false;
	}

	const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
	const USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	const USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);

	if (bIsGlobalQuest)
	{
		if (!Config.bEnableWorldQuests)
		{
			SetActionFailure(OutFailureReason, TEXT("世界任务系统当前已禁用。"));
			return false;
		}
		if (!IsValid(WQC) || !IsValid(WQC->GetOwner()) || !WQC->GetOwner()->HasAuthority())
		{
			SetActionFailure(OutFailureReason, TEXT("世界任务动作缺少服务端 WorldQuestComponent。"));
			return false;
		}

		const ESDQ_QuestState CurrentState = WQC->GetQuestState(QuestAsset);
		if (CurrentState == ESDQ_QuestState::Active)
		{
			SetActionFailure(OutFailureReason, TEXT("世界任务已在进行中。"));
			return false;
		}
		if (CurrentState == ESDQ_QuestState::Succeeded)
		{
			SetActionFailure(OutFailureReason, TEXT("世界任务已成功完成，无法重复接取。"));
			return false;
		}
	}
	else
	{
		if (!Config.bEnablePersonalQuests)
		{
			SetActionFailure(OutFailureReason, TEXT("个人任务系统当前已禁用。"));
			return false;
		}
		if (!IsValid(PQC) || !IsValid(PQC->GetOwner()) || !PQC->GetOwner()->HasAuthority())
		{
			SetActionFailure(OutFailureReason, TEXT("个人任务动作缺少服务端 PlayerQuestComponent。"));
			return false;
		}

		const ESDQ_QuestState CurrentState = PQC->GetQuestState(QuestAsset);
		if (CurrentState == ESDQ_QuestState::Active)
		{
			SetActionFailure(OutFailureReason, TEXT("任务已在进行中。"));
			return false;
		}
		if (CurrentState == ESDQ_QuestState::Succeeded)
		{
			SetActionFailure(OutFailureReason, TEXT("任务已成功完成，无法重复接取。"));
			return false;
		}
	}

	// 支持跨作用域前置任务检查（个人任务可依赖世界任务，反之亦然）
	for (const TObjectPtr<USDQ_QuestAsset>& Prereq : QuestAsset->PrerequisiteQuests)
	{
		if (IsValid(Prereq) && !IsPrerequisiteQuestSucceeded(Prereq, PQC, WQC))
		{
			SetActionFailure(OutFailureReason, FText::Format(
				NSLOCTEXT("SDQ_Narrative", "PrereqNotMet", "未完成前置任务：{0}"),
				!Prereq->QuestName.IsEmpty() ? Prereq->QuestName : FText::FromString(Prereq->GetName())));
			return false;
		}
	}

	return true;
}

bool FSDQ_Action_StartQuest::ExecuteActionWithContext(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;

	if (bIsGlobalQuest)
	{
		USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC)) return false;

		WQC->StartQuest(QuestAsset);
		if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context); IsValid(PQC))
		{
			PQC->SetTrackedQuest(QuestAsset);
		}
		return true;
	}

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;
	PQC->StartQuest(QuestAsset);
	return true;
}

bool FSDQ_Action_ChangeQuestStage::CanExecuteAction(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!IsValid(QuestAsset) || !NewStageTag.IsValid() || !QuestAsset->Stages.Contains(NewStageTag))
	{
		SetActionFailure(OutFailureReason, TEXT("ChangeQuestStage 的任务或目标阶段无效。"));
		return false;
	}

	if (bIsGlobalQuest)
	{
		USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC) || !IsValid(WQC->GetOwner()) || !WQC->GetOwner()->HasAuthority())
		{
			SetActionFailure(OutFailureReason, TEXT("世界任务阶段动作缺少服务端 WorldQuestComponent。"));
			return false;
		}
		if (!WQC->GetActiveQuestEntry(QuestAsset))
		{
			SetActionFailure(OutFailureReason, TEXT("目标世界任务当前未处于进行中状态。"));
			return false;
		}
		return true;
	}

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC) || !IsValid(PQC->GetOwner()) || !PQC->GetOwner()->HasAuthority())
	{
		SetActionFailure(OutFailureReason, TEXT("个人任务阶段动作缺少服务端 PlayerQuestComponent。"));
		return false;
	}
	if (!PQC->GetActiveQuestEntry(QuestAsset))
	{
		SetActionFailure(OutFailureReason, TEXT("目标个人任务当前未处于进行中状态。"));
		return false;
	}
	return true;
}

bool FSDQ_Action_ChangeQuestStage::ExecuteActionWithContext(
	const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;

	if (bIsGlobalQuest)
	{
		USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC)) return false;
		WQC->ChangeStage(QuestAsset, NewStageTag);
		return true;
	}

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;
	PQC->ChangeStage(QuestAsset, NewStageTag);
	return true;
}

bool FSDQ_Action_OpenShop::CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	AActor* ShopActor = IsValid(Context.Speaker)
		? Context.Speaker.Get()
		: SDQ_DialogueResolvers::ResolveContextActor(SDQ_DialogueResolvers::ResolveInventoryTarget(Context, ESDQ_InventoryTarget::NPC));
	AActor* Customer = IsValid(Context.Interactor)
		? Context.Interactor.Get()
		: SDQ_DialogueResolvers::ResolveContextActor(SDQ_DialogueResolvers::ResolveInventoryTarget(Context, ESDQ_InventoryTarget::Player));

	if (!IsValid(ShopActor) || !IsValid(Customer) || ShopActor == Customer)
	{
		SetActionFailure(OutFailureReason, TEXT("OpenShop 无法区分有效的 Shop 与 Customer。"));
		return false;
	}

	if (UObject* ShopObj = ResolveNarrativeShopTarget(ShopActor, ShopComponentName, bRequireShopComponent))
	{
		if (!ISDQ_NarrativeShopInterface::SafeCanOpenShop(ShopObj, Customer, ShopComponentName))
		{
			SetActionFailure(OutFailureReason, TEXT("目标商店当前拒绝向该顾客开放。"));
			return false;
		}
		return true;
	}

	if (!bRequireShopComponent && Customer->GetClass()->ImplementsInterface(USDQ_NarrativeShopInterface::StaticClass()))
	{
		if (!ISDQ_NarrativeShopInterface::SafeCanOpenShop(Customer, Customer, ShopComponentName))
		{
			SetActionFailure(OutFailureReason, TEXT("商店接口当前拒绝打开。"));
			return false;
		}
		return true;
	}

	SetActionFailure(OutFailureReason, TEXT("OpenShop 未找到符合条件的商店组件或接口实现。"));
	return false;
}

bool FSDQ_Action_OpenShop::ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;

	AActor* ShopActor = IsValid(Context.Speaker)
		? Context.Speaker.Get()
		: SDQ_DialogueResolvers::ResolveContextActor(SDQ_DialogueResolvers::ResolveInventoryTarget(Context, ESDQ_InventoryTarget::NPC));
	AActor* Customer = IsValid(Context.Interactor)
		? Context.Interactor.Get()
		: SDQ_DialogueResolvers::ResolveContextActor(SDQ_DialogueResolvers::ResolveInventoryTarget(Context, ESDQ_InventoryTarget::Player));
	if (!IsValid(ShopActor) || !IsValid(Customer) || ShopActor == Customer) return false;

	UWorld* World = ShopActor->GetWorld();
	if (!World) return false;

	TWeakObjectPtr<AActor> WeakShopActor = ShopActor;
	TWeakObjectPtr<AActor> WeakCustomer = Customer;
	TWeakObjectPtr<USDQ_DialogueComponent> WeakDialogueComponent = IsValid(Context.DialogueComponent)
		? Context.DialogueComponent.Get()
		: ShopActor->FindComponentByClass<USDQ_DialogueComponent>();
	const bool bShouldCloseDialogue = bCloseDialogueBeforeOpening;
	const bool bRequireComp = bRequireShopComponent;
	const FName TargetShopName = ShopComponentName;
	const FGuid ExpectedSessionGuid = Context.SessionGuid;

	World->GetTimerManager().SetTimerForNextTick(
		FTimerDelegate::CreateLambda(
			[WeakShopActor, WeakCustomer, WeakDialogueComponent, bShouldCloseDialogue, bRequireComp, TargetShopName, ExpectedSessionGuid]()
			{
				if (bShouldCloseDialogue && WeakDialogueComponent.IsValid())
				{
					USDQ_DialogueComponent* DialogueComp = WeakDialogueComponent.Get();
					const FGuid ActiveSessionGuid = DialogueComp->GetCurrentDialogueSessionGuid();
					const bool bSessionMatches = !ExpectedSessionGuid.IsValid() ||
						!ActiveSessionGuid.IsValid() ||
						ActiveSessionGuid == ExpectedSessionGuid;
					if (bSessionMatches && DialogueComp->HasActiveDialogue())
					{
						DialogueComp->EndDialogue();
					}
				}

				AActor* ResolvedShopActor = WeakShopActor.Get();
				AActor* ResolvedCustomer = WeakCustomer.Get();
				if (!IsValid(ResolvedShopActor) || !IsValid(ResolvedCustomer)) return;

				if (UObject* ShopObj = ResolveNarrativeShopTarget(ResolvedShopActor, TargetShopName, bRequireComp))
				{
					if (ISDQ_NarrativeShopInterface::SafeCanOpenShop(ShopObj, ResolvedCustomer, TargetShopName))
					{
						ISDQ_NarrativeShopInterface::SafeOpenShop(ShopObj, ResolvedCustomer, TargetShopName);
					}
					return;
				}

				if (!bRequireComp && ResolvedCustomer->GetClass()->ImplementsInterface(USDQ_NarrativeShopInterface::StaticClass()))
				{
					if (ISDQ_NarrativeShopInterface::SafeCanOpenShop(ResolvedCustomer, ResolvedCustomer, TargetShopName))
					{
						ISDQ_NarrativeShopInterface::SafeOpenShop(ResolvedCustomer, ResolvedCustomer, TargetShopName);
					}
				}
			}));
	return true;
}

bool FSDQ_Action_SetNarrativeFlag::CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNarrativeBlackboard)
	{
		SetActionFailure(OutFailureReason, TEXT("叙事黑板功能当前已禁用。"));
		return false;
	}
	if (!FlagTag.IsValid())
	{
		SetActionFailure(OutFailureReason, TEXT("NarrativeFlagTag 无效。"));
		return false;
	}

	if (Scope == ESDQ_QuestScope::World)
	{
		const USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC) || !IsValid(WQC->GetOwner()) || !WQC->GetOwner()->HasAuthority())
		{
			SetActionFailure(OutFailureReason, TEXT("设置世界黑板 Flag 缺少服务端 WorldQuestComponent。"));
			return false;
		}
		return true;
	}

	const USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC) || !IsValid(PQC->GetOwner()) || !PQC->GetOwner()->HasAuthority())
	{
		SetActionFailure(OutFailureReason, TEXT("设置玩家黑板 Flag 缺少服务端 PlayerQuestComponent。"));
		return false;
	}
	return true;
}

bool FSDQ_Action_SetNarrativeFlag::ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;

	if (Scope == ESDQ_QuestScope::World)
	{
		USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC)) return false;
		WQC->SetNarrativeFlag(FlagTag, bValue);
		return true;
	}

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;
	PQC->SetNarrativeFlag(FlagTag, bValue);
	return true;
}

bool FSDQ_Action_ModifyNarrativeInt::CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNarrativeBlackboard)
	{
		SetActionFailure(OutFailureReason, TEXT("叙事黑板功能当前已禁用。"));
		return false;
	}
	if (!IntTag.IsValid())
	{
		SetActionFailure(OutFailureReason, TEXT("NarrativeIntTag 无效。"));
		return false;
	}

	if (Scope == ESDQ_QuestScope::World)
	{
		const USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC) || !IsValid(WQC->GetOwner()) || !WQC->GetOwner()->HasAuthority())
		{
			SetActionFailure(OutFailureReason, TEXT("修改世界黑板整型数值缺少服务端 WorldQuestComponent。"));
			return false;
		}
		return true;
	}

	const USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC) || !IsValid(PQC->GetOwner()) || !PQC->GetOwner()->HasAuthority())
	{
		SetActionFailure(OutFailureReason, TEXT("修改玩家黑板整型数值缺少服务端 PlayerQuestComponent。"));
		return false;
	}
	return true;
}

bool FSDQ_Action_ModifyNarrativeInt::ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;

	if (Scope == ESDQ_QuestScope::World)
	{
		USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC)) return false;
		WQC->ModifyNarrativeInt(IntTag, Delta);
		return true;
	}

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;
	PQC->ModifyNarrativeInt(IntTag, Delta);
	return true;
}

bool FSDQ_Action_SetNarrativeInt::CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNarrativeBlackboard)
	{
		SetActionFailure(OutFailureReason, TEXT("叙事黑板功能当前已禁用。"));
		return false;
	}
	if (!IntTag.IsValid())
	{
		SetActionFailure(OutFailureReason, TEXT("NarrativeIntTag 无效。"));
		return false;
	}

	if (Scope == ESDQ_QuestScope::World)
	{
		const USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC) || !IsValid(WQC->GetOwner()) || !WQC->GetOwner()->HasAuthority())
		{
			SetActionFailure(OutFailureReason, TEXT("设置世界黑板整型数值缺少服务端 WorldQuestComponent。"));
			return false;
		}
		return true;
	}

	const USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC) || !IsValid(PQC->GetOwner()) || !PQC->GetOwner()->HasAuthority())
	{
		SetActionFailure(OutFailureReason, TEXT("设置玩家黑板整型数值缺少服务端 PlayerQuestComponent。"));
		return false;
	}
	return true;
}

bool FSDQ_Action_SetNarrativeInt::ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const
{
	if (!CanExecuteAction(Context, OutFailureReason)) return false;

	if (Scope == ESDQ_QuestScope::World)
	{
		USDQ_WorldQuestComponent* WQC = SDQ_DialogueResolvers::ResolveWorldQuestComponent(Context);
		if (!IsValid(WQC)) return false;
		WQC->SetNarrativeInt(IntTag, Value);
		return true;
	}

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Context);
	if (!IsValid(PQC)) return false;
	PQC->SetNarrativeInt(IntTag, Value);
	return true;
}
