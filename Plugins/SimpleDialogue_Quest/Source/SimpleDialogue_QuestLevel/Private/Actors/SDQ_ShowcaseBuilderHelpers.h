// Copyright @Xilan

#pragma once

#include "Actors/SDQ_ShowcaseLevelBuilder.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_ItemDefinition.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/Crc.h"

namespace SDQ_ShowcaseBuilderUtils
{
	inline FGuid MakeDeterministicGuid(const FString& Key)
	{
		return FGuid(
			FCrc::StrCrc32(*(TEXT("SDQ.Showcase.A.") + Key)),
			FCrc::StrCrc32(*(TEXT("SDQ.Showcase.B.") + Key)),
			FCrc::StrCrc32(*(TEXT("SDQ.Showcase.C.") + Key)),
			FCrc::StrCrc32(*(TEXT("SDQ.Showcase.D.") + Key)));
	}

	inline void FinalizeDialogueGuids(USDQ_DialogueAsset* DA, const FString& AssetKey)
	{
		if (!DA) return;
		DA->DialogueGuid = MakeDeterministicGuid(TEXT("DA_") + AssetKey);

		for (TPair<FName, FSDQ_DialogueNode>& Pair : DA->GraphNodes)
		{
			Pair.Value.NodeGuid = MakeDeterministicGuid(DA->DialogueGuid.ToString() + TEXT(".Node.") + Pair.Key.ToString());
			int32 OptIdx = 0;
			for (FSDQ_DialogueOption& Opt : Pair.Value.Options)
			{
				Opt.OptionGuid = MakeDeterministicGuid(Pair.Value.NodeGuid.ToString() + TEXT(".Opt.") + FString::FromInt(OptIdx));
				++OptIdx;
			}
		}

		DA->InvalidateGuidCache();

		for (TPair<FName, FSDQ_DialogueNode>& Pair : DA->GraphNodes)
		{
			Pair.Value.NextNodeGuid = DA->ResolveNodeGuid(Pair.Value.NextNodeID);
			for (FSDQ_DialogueOption& Opt : Pair.Value.Options)
			{
				Opt.NextNodeGuid = DA->ResolveNodeGuid(Opt.NextNodeID);
			}
		}

		int32 EntryIdx = 0;
		for (FSDQ_DialogueEntryPoint& Entry : DA->ConditionalStartNodes)
		{
			Entry.EntryGuid = MakeDeterministicGuid(DA->DialogueGuid.ToString() + TEXT(".Entry.") + FString::FromInt(EntryIdx));
			Entry.StartNodeGuid = DA->ResolveNodeGuid(Entry.StartNodeID);
			++EntryIdx;
		}

		DA->InvalidateGuidCache();
	}

	inline void FinalizeQuestGuids(USDQ_QuestAsset* QA, const FString& QuestKey)
	{
		if (!QA) return;
		QA->QuestGuid = MakeDeterministicGuid(TEXT("QA_") + QuestKey);

		for (TPair<FGameplayTag, FSDQ_QuestStageDef>& Pair : QA->Stages)
		{
			Pair.Value.StageGuid = MakeDeterministicGuid(QA->QuestGuid.ToString() + TEXT(".Stage.") + Pair.Key.ToString());
			int32 TransIdx = 0;
			for (FSDQ_QuestTransition& T : Pair.Value.Transitions)
			{
				T.TransitionGuid = MakeDeterministicGuid(Pair.Value.StageGuid.ToString() + TEXT(".Trans.") + FString::FromInt(TransIdx) + TEXT(".") + T.TargetStageTag.ToString());
				++TransIdx;
			}
		}

		QA->InitialStageGuid = QA->ResolveStageGuid(QA->InitialStageTag);

		int32 GlobalTransIdx = 0;
		for (FSDQ_QuestTransition& T : QA->GlobalTransitions)
		{
			T.TransitionGuid = MakeDeterministicGuid(QA->QuestGuid.ToString() + TEXT(".GlobalTrans.") + FString::FromInt(GlobalTransIdx) + TEXT(".") + T.TargetStageTag.ToString());
			T.TargetStageGuid = QA->ResolveStageGuid(T.TargetStageTag);
			++GlobalTransIdx;
		}

		for (TPair<FGameplayTag, FSDQ_QuestStageDef>& Pair : QA->Stages)
		{
			Pair.Value.TimeoutStageGuid = QA->ResolveStageGuid(Pair.Value.TimeoutStageTag);
			for (FSDQ_QuestTransition& T : Pair.Value.Transitions)
			{
				T.TargetStageGuid = QA->ResolveStageGuid(T.TargetStageTag);
			}
		}
	}

	inline USDQ_QuestAsset* GetOrCreateQuestAsset(UObject* Outer, const FName& AssetName)
	{
		USDQ_QuestAsset* Asset = FindObject<USDQ_QuestAsset>(Outer, *AssetName.ToString());
		if (!Asset) Asset = NewObject<USDQ_QuestAsset>(Outer, AssetName);
		Asset->Stages.Empty();
		Asset->GlobalTransitions.Empty();
		Asset->GlobalFailureConditions.Empty();
		Asset->PrerequisiteQuests.Empty();
		Asset->ItemRewards.Empty();
		Asset->QuestIdentifier = NAME_None;
		Asset->QuestTag = FGameplayTag();
		Asset->InitialStageTag = FGameplayTag();
		Asset->InitialStageGuid.Invalidate();
		Asset->QuestGuid.Invalidate();
		return Asset;
	}

	inline USDQ_DialogueAsset* GetOrCreateDialogueAsset(UObject* Outer, const FName& AssetName)
	{
		USDQ_DialogueAsset* Asset = FindObject<USDQ_DialogueAsset>(Outer, *AssetName.ToString());
		if (!Asset) Asset = NewObject<USDQ_DialogueAsset>(Outer, AssetName);
		Asset->GraphNodes.Empty();
		Asset->ConditionalStartNodes.Empty();
		Asset->AvailabilityConditions.Empty();
		Asset->RandomStartNodeIDs.Empty();
		Asset->Priority = 0;
		Asset->bPlayOnce = false;
		Asset->bRandomizeStartNode = false;
		Asset->PresentationMode = ESDQ_DialoguePresentationMode::Blocking;
		Asset->MemoryScope = ESDQ_DialogueMemoryScope::PerPlayer;
		Asset->DialogueType = ESDQ_DialogueType::Daily;
		Asset->NonBlockingBreakDistance = 800.f;
		Asset->NonBlockingResumeDistance = 650.f;
		Asset->NonBlockingAutoAdvanceDelay = 2.0f;
		Asset->NonBlockingMaxOptions = 3;
		Asset->NonBlockingResumeText = FText::GetEmpty();
		Asset->StartNodeID = NAME_None;
		Asset->DialogueGuid.Invalidate();
		Asset->InvalidateGuidCache();
		return Asset;
	}

	inline USDQ_NPCDefinition* GetOrCreateNPCDef(UObject* Outer, const FName& AssetName, FGameplayTag InNPCTag, const FText& InDisplayName)
	{
		USDQ_NPCDefinition* Def = FindObject<USDQ_NPCDefinition>(Outer, *AssetName.ToString());
		if (!Def) Def = NewObject<USDQ_NPCDefinition>(Outer, AssetName);
		Def->NPCTag = InNPCTag;
		Def->DisplayName = InDisplayName;
		return Def;
	}

	inline USDQ_ItemDefinition* GetOrCreateItemDef(UObject* Outer, const FName& AssetName, FGameplayTag InItemTag, const FText& InDisplayName)
	{
		USDQ_ItemDefinition* Def = FindObject<USDQ_ItemDefinition>(Outer, *AssetName.ToString());
		if (!Def) Def = NewObject<USDQ_ItemDefinition>(Outer, AssetName);
		Def->ItemTag = InItemTag;
		Def->DisplayName = InDisplayName;
		return Def;
	}
}

template<typename T>
T* ASDQ_ShowcaseLevelBuilder::GetOrSpawnActor(UWorld* World, const FVector& Loc, const FRotator& Rot, const FActorSpawnParameters& P)
{
	if (!World) return nullptr;
	for (TActorIterator<T> It(World); It; ++It)
	{
		if (FVector::DistSquaredXY(It->GetActorLocation(), Loc) < 1600.f)
		{
			if (World->GetNetMode() != NM_Client)
			{
				It->SetActorLocationAndRotation(Loc, Rot);
			}
			SpawnedActors.AddUnique(*It);
			return *It;
		}
	}
	if (World->GetNetMode() == NM_Client) return nullptr;
	T* NewActor = World->SpawnActor<T>(Loc, Rot, P);
	if (NewActor) SpawnedActors.AddUnique(NewActor);
	return NewActor;
}

template<typename T>
T* ASDQ_ShowcaseLevelBuilder::GetOrSpawnLocalVisualActor(UWorld* World, const FVector& Loc, const FRotator& Rot, const FActorSpawnParameters& P)
{
	if (!World) return nullptr;
	for (TActorIterator<T> It(World); It; ++It)
	{
		if (FVector::DistSquaredXY(It->GetActorLocation(), Loc) < 1600.f)
		{
			if (World->GetNetMode() != NM_Client || !It->GetIsReplicated())
			{
				It->SetActorLocationAndRotation(Loc, Rot);
			}
			SpawnedActors.AddUnique(*It);
			return *It;
		}
	}
	T* NewActor = World->SpawnActor<T>(Loc, Rot, P);
	if (NewActor) SpawnedActors.AddUnique(NewActor);
	return NewActor;
}
