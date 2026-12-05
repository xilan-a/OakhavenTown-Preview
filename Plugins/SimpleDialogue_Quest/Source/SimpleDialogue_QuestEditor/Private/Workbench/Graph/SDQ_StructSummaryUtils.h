// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Data/SDQ_QuestAsset.h"
#include "Localization/SDQ_EditorLoc.h"
#include "Solvers/SDQ_ItemAssetHelpers.h"
#include "StructUtils/InstancedStruct.h"
#include "Types/SDQ_DialogueAction.h"
#include "Types/SDQ_DialogueCondition.h"

namespace SDQ::StructSummary
{
	namespace Private
	{
		inline FString FormatCompareOp(ESDQ_CompareOp Op)
		{
			switch (Op)
			{
			case ESDQ_CompareOp::EqualTo: return TEXT("==");
			case ESDQ_CompareOp::NotEqualTo: return TEXT("!=");
			case ESDQ_CompareOp::GreaterThan: return TEXT(">");
			case ESDQ_CompareOp::GreaterThanOrEqualTo: return TEXT(">=");
			case ESDQ_CompareOp::LessThan: return TEXT("<");
			case ESDQ_CompareOp::LessThanOrEqualTo: return TEXT("<=");
			default: return TEXT("==");
			}
		}

		inline FText FormatItemName(const UPrimaryDataAsset* ItemDef)
		{
			if (!ItemDef) return SDQ_ED_LOC("Label_NoItem", "<Item>");
			const FText DisplayName = SDQ::ItemAssetHelpers::ResolveItemDisplayName(ItemDef);
			return !DisplayName.IsEmpty() ? DisplayName : FText::FromString(ItemDef->GetName());
		}

		inline FText FormatNPCName(const USDQ_NPCDefinition* NPCDef)
		{
			if (!NPCDef) return SDQ_ED_LOC("Label_NoNPC", "<NPC>");
			return !NPCDef->DisplayName.IsEmpty() ? NPCDef->DisplayName : FText::FromString(NPCDef->GetName());
		}

		inline FText FormatQuestName(const USDQ_QuestAsset* QuestAsset)
		{
			if (!QuestAsset) return SDQ_ED_LOC("Label_NoQuest", "<No Quest>");
			return !QuestAsset->QuestName.IsEmpty() ? QuestAsset->QuestName : FText::FromString(QuestAsset->GetName());
		}

		inline FText ApplyInversePrefix(const FSDQ_DialogueConditionBase* Cond, const FText& Body)
		{
			if (!Cond || !Cond->bInverseCondition) return Body;
			return FText::Format(SDQ_ED_LOC("Summary_NotPrefix", "[NOT] {0}"), Body);
		}
	}

	/**
	 * Slate-free human-readable summary of any SDQ Action or Condition FInstancedStruct.
	 * Shared by graph search, node chips, and dialogue preview without coupling graph logic to Slate widgets.
	 */
	inline FText GetStructDisplayName(const FInstancedStruct& Item)
	{
		const UScriptStruct* Struct = Item.GetScriptStruct();
		if (!Struct) return SDQ_ED_LOC("Label_EmptyStruct", "<Empty>");

		if (Struct == FSDQ_Action_GiveItem::StaticStruct())
		{
			if (const FSDQ_Action_GiveItem* Action = Item.GetPtr<FSDQ_Action_GiveItem>()) return FText::Format(SDQ_ED_LOC("Summary_GiveItem", "Give: {0} x{1}"), Private::FormatItemName(Action->ItemDef), FText::AsNumber(Action->Count));
		}
		else if (Struct == FSDQ_Action_RemoveItem::StaticStruct())
		{
			if (const FSDQ_Action_RemoveItem* Action = Item.GetPtr<FSDQ_Action_RemoveItem>()) return FText::Format(SDQ_ED_LOC("Summary_RemoveItem", "Take: {0} x{1}"), Private::FormatItemName(Action->ItemDef), FText::AsNumber(Action->Count));
		}
		else if (Struct == FSDQ_Action_MoneyModifier::StaticStruct())
		{
			if (const FSDQ_Action_MoneyModifier* Action = Item.GetPtr<FSDQ_Action_MoneyModifier>())
			{
				const FString Sign = Action->Amount >= 0 ? TEXT("+") : TEXT("");
				return FText::Format(SDQ_ED_LOC("Summary_MoneyModifier", "Money: {0}{1}"), FText::FromString(Sign), FText::AsNumber(Action->Amount));
			}
		}
		else if (Struct == FSDQ_Action_StartQuest::StaticStruct())
		{
			if (const FSDQ_Action_StartQuest* Action = Item.GetPtr<FSDQ_Action_StartQuest>()) return FText::Format(SDQ_ED_LOC("Summary_StartQuest", "Start: {0}"), Private::FormatQuestName(Action->QuestAsset));
		}
		else if (Struct == FSDQ_Action_ChangeQuestStage::StaticStruct())
		{
			if (const FSDQ_Action_ChangeQuestStage* Action = Item.GetPtr<FSDQ_Action_ChangeQuestStage>())
			{
				const FText StageText = Action->NewStageTag.IsValid()
					? FText::FromString(Action->NewStageTag.ToString())
					: SDQ_ED_LOC("Label_TargetStage", "<Target Stage>");
				return FText::Format(SDQ_ED_LOC("Summary_ChangeQuestStage", "Stage: {0} -> {1}"), Private::FormatQuestName(Action->QuestAsset), StageText);
			}
		}
		else if (Struct == FSDQ_Action_AddRelationship::StaticStruct())
		{
			if (const FSDQ_Action_AddRelationship* Action = Item.GetPtr<FSDQ_Action_AddRelationship>()) return FText::Format(SDQ_ED_LOC("Summary_AddAffection", "Affection: {0} ({1}{2})"), Private::FormatNPCName(Action->NPCDef), FText::FromString(Action->Amount >= 0 ? TEXT("+") : TEXT("")), FText::AsNumber(Action->Amount));
		}
		else if (Struct == FSDQ_Action_SetRelationship::StaticStruct())
		{
			if (const FSDQ_Action_SetRelationship* Action = Item.GetPtr<FSDQ_Action_SetRelationship>()) return FText::Format(SDQ_ED_LOC("Summary_SetAffection", "Affection: {0} (={1})"), Private::FormatNPCName(Action->NPCDef), FText::AsNumber(Action->NewValue));
		}
		else if (Struct == FSDQ_Action_SetNarrativeFlag::StaticStruct())
		{
			if (const FSDQ_Action_SetNarrativeFlag* Action = Item.GetPtr<FSDQ_Action_SetNarrativeFlag>())
			{
				const FString FlagStr = Action->FlagTag.IsValid() ? Action->FlagTag.ToString() : TEXT("<Flag>");
				return FText::Format(SDQ_ED_LOC("Summary_SetNarrativeFlag", "Flag: {0} = {1}"), FText::FromString(FlagStr), FText::FromString(Action->bValue ? TEXT("true") : TEXT("false")));
			}
		}
		else if (Struct == FSDQ_Action_ModifyNarrativeInt::StaticStruct())
		{
			if (const FSDQ_Action_ModifyNarrativeInt* Action = Item.GetPtr<FSDQ_Action_ModifyNarrativeInt>())
			{
				const FString IntStr = Action->IntTag.IsValid() ? Action->IntTag.ToString() : TEXT("<Int>");
				const FString Prefix = Action->Delta >= 0 ? TEXT("+") : TEXT("");
				return FText::Format(SDQ_ED_LOC("Summary_ModifyNarrativeInt", "Int: {0} ({1}{2})"), FText::FromString(IntStr), FText::FromString(Prefix), FText::AsNumber(Action->Delta));
			}
		}
		else if (Struct == FSDQ_Action_SetNarrativeInt::StaticStruct())
		{
			if (const FSDQ_Action_SetNarrativeInt* Action = Item.GetPtr<FSDQ_Action_SetNarrativeInt>())
			{
				const FString IntStr = Action->IntTag.IsValid() ? Action->IntTag.ToString() : TEXT("<Int>");
				return FText::Format(SDQ_ED_LOC("Summary_SetNarrativeInt", "Int: {0} = {1}"), FText::FromString(IntStr), FText::AsNumber(Action->Value));
			}
		}
		else if (Struct == FSDQ_Action_OpenShop::StaticStruct())
		{
			if (const FSDQ_Action_OpenShop* Action = Item.GetPtr<FSDQ_Action_OpenShop>())
			{
				const FString ShopName = Action->ShopComponentName.IsNone() ? TEXT("Default") : Action->ShopComponentName.ToString();
				return FText::Format(SDQ_ED_LOC("Summary_OpenShop", "Open Shop: {0}"), FText::FromString(ShopName));
			}
		}
		else if (Struct == FSDQ_Action_PrintLog::StaticStruct())
		{
			if (const FSDQ_Action_PrintLog* Action = Item.GetPtr<FSDQ_Action_PrintLog>()) return FText::Format(SDQ_ED_LOC("Summary_PrintLog", "Log: {0}"), FText::FromString(Action->MessageToPrint));
		}
		else if (Struct == FSDQ_Condition_HasItem::StaticStruct())
		{
			if (const FSDQ_Condition_HasItem* Cond = Item.GetPtr<FSDQ_Condition_HasItem>())
			{
				const FText Body = FText::Format(SDQ_ED_LOC("Summary_HasItem", "Has: {0} x{1}"), Private::FormatItemName(Cond->ItemDef), FText::AsNumber(Cond->RequiredCount));
				return Private::ApplyInversePrefix(Cond, Body);
			}
		}
		else if (Struct == FSDQ_Condition_HasMoney::StaticStruct())
		{
			if (const FSDQ_Condition_HasMoney* Cond = Item.GetPtr<FSDQ_Condition_HasMoney>())
			{
				const FText Body = FText::Format(SDQ_ED_LOC("Summary_HasMoney", "Money >= {0}"), FText::AsNumber(Cond->RequiredAmount));
				return Private::ApplyInversePrefix(Cond, Body);
			}
		}
		else if (Struct == FSDQ_Condition_QuestState::StaticStruct())
		{
			if (const FSDQ_Condition_QuestState* Cond = Item.GetPtr<FSDQ_Condition_QuestState>())
			{
				FText StateText;
				if (Cond->bCheckUnstarted)
				{
					StateText = StaticEnum<ESDQ_QuestState>()->GetDisplayNameTextByValue(static_cast<int64>(ESDQ_QuestState::Unstarted));
				}
				else if (Cond->bCheckEnded)
				{
					StateText = SDQ_ED_LOC("Summary_QuestEnded", "Ended");
				}
				else
				{
					StateText = StaticEnum<ESDQ_QuestState>()->GetDisplayNameTextByValue(static_cast<int64>(Cond->RequiredState));
					if (Cond->bCheckSpecificStage && Cond->RequiredStageTag.IsValid())
					{
						StateText = FText::Format(INVTEXT("{0}@{1}"), StateText, FText::FromString(Cond->RequiredStageTag.ToString()));
					}
				}
				const FText Body = FText::Format(SDQ_ED_LOC("Summary_QuestState", "Quest: {0} ({1})"), Private::FormatQuestName(Cond->QuestAsset), StateText);
				return Private::ApplyInversePrefix(Cond, Body);
			}
		}
		else if (Struct == FSDQ_Condition_StageObjectivesComplete::StaticStruct())
		{
			if (const FSDQ_Condition_StageObjectivesComplete* Cond = Item.GetPtr<FSDQ_Condition_StageObjectivesComplete>())
			{
				const FText Body = FText::Format(SDQ_ED_LOC("Summary_StageObjectivesComplete", "Stage Complete: {0}"), Private::FormatQuestName(Cond->QuestAsset));
				return Private::ApplyInversePrefix(Cond, Body);
			}
		}
		else if (Struct == FSDQ_Condition_Relationship::StaticStruct())
		{
			if (const FSDQ_Condition_Relationship* Cond = Item.GetPtr<FSDQ_Condition_Relationship>())
			{
				const FText Body = FText::Format(
					SDQ_ED_LOC("Summary_AffectionCond", "Affection: {0} {1} {2}"),
					Private::FormatNPCName(Cond->NPCDef),
					FText::FromString(Private::FormatCompareOp(Cond->CompareOp)),
					FText::AsNumber(Cond->RequiredValue));
				return Private::ApplyInversePrefix(Cond, Body);
			}
		}
		else if (Struct == FSDQ_Condition_HasNarrativeFlag::StaticStruct())
		{
			if (const FSDQ_Condition_HasNarrativeFlag* Cond = Item.GetPtr<FSDQ_Condition_HasNarrativeFlag>())
			{
				const FString FlagStr = Cond->FlagTag.IsValid() ? Cond->FlagTag.ToString() : TEXT("<Flag>");
				const FText Body = FText::Format(SDQ_ED_LOC("Summary_HasNarrativeFlag", "Has Flag: {0}"), FText::FromString(FlagStr));
				return Private::ApplyInversePrefix(Cond, Body);
			}
		}
		else if (Struct == FSDQ_Condition_NarrativeInt::StaticStruct())
		{
			if (const FSDQ_Condition_NarrativeInt* Cond = Item.GetPtr<FSDQ_Condition_NarrativeInt>())
			{
				const FString IntStr = Cond->IntTag.IsValid() ? Cond->IntTag.ToString() : TEXT("<Int>");
				const FText Body = FText::Format(
					SDQ_ED_LOC("Summary_NarrativeInt", "Int: {0} {1} {2}"),
					FText::FromString(IntStr),
					FText::FromString(Private::FormatCompareOp(Cond->CompareOp)),
					FText::AsNumber(Cond->RequiredValue));
				return Private::ApplyInversePrefix(Cond, Body);
			}
		}

		const FName StructKey = FName(*FString::Printf(TEXT("Struct_%s"), *Struct->GetName()));
		const FText DisplayName = FSDQ_EditorLoc::GetText(StructKey, Struct->GetDisplayNameText());
		const FText Resolved = DisplayName.IsEmpty() ? FText::FromName(Struct->GetFName()) : DisplayName;
		if (Struct->IsChildOf(FSDQ_DialogueConditionBase::StaticStruct())) return Private::ApplyInversePrefix(Item.GetPtr<FSDQ_DialogueConditionBase>(), Resolved);
		return Resolved;
	}
}
