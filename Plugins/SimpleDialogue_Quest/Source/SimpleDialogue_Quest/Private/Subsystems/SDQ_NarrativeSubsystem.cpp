// Copyright @Xilan

#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_QuestAsset.h"
#include "SaveGame/SDQ_SaveGame.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "SimpleDialogue_Quest.h"
#include "UObject/Package.h"

namespace
{
	bool HasNarrativeAuthority(const UWorld* World, const AActor* ContextActor = nullptr)
	{
		if (ContextActor)
		{
			if (const UWorld* ActorWorld = ContextActor->GetWorld())
			{
				if (ActorWorld->GetNetMode() == NM_Client) return false;
				return ContextActor->HasAuthority();
			}
		}
		if (World) return World->GetNetMode() != NM_Client;
		// Allow headless unit tests constructed on a standalone GameInstance without a World.
		return true;
	}

	USDQ_PlayerQuestComponent* ResolvePlayerQuestComponentForPC(const APlayerController* PC)
	{
		if (!IsValid(PC)) return nullptr;
		if (USDQ_PlayerQuestComponent* PQC = PC->FindComponentByClass<USDQ_PlayerQuestComponent>()) return PQC;
		if (PC->PlayerState) return PC->PlayerState->FindComponentByClass<USDQ_PlayerQuestComponent>();
		return nullptr;
	}

	FString GetSDQPlayerSaveID(const APlayerController* PlayerController)
	{
		if (!PlayerController)
		{
			UE_LOG(LogSDQ, Warning, TEXT("GetSDQPlayerSaveID: null PlayerController, using fallback ID."));
			return TEXT("UnknownPlayer");
		}

		// Layer 1: Platform UniqueNetId (most stable: Steam/EOS/Console account)
		if (PlayerController->PlayerState)
		{
			const FUniqueNetIdRepl UniqueId = PlayerController->PlayerState->GetUniqueId();
			if (UniqueId.IsValid()) return UniqueId.ToString();
		}

		// Layer 2: Local player index (stable for local/split-screen)
		if (PlayerController->IsLocalController())
		{
			if (const ULocalPlayer* LP = PlayerController->GetLocalPlayer()) return FString::Printf(TEXT("LocalPlayer_%d"), LP->GetLocalPlayerIndex());
			return TEXT("LocalPlayer_0");
		}

		// Layer 3: Remote player without UniqueNetId: PlayerState PlayerId
		if (PlayerController->PlayerState)
		{
			UE_LOG(LogSDQ, Warning, TEXT("GetSDQPlayerSaveID: No UniqueNetId for remote player, using PlayerId %d. Save may not persist across sessions."),
				PlayerController->PlayerState->GetPlayerId());
			return FString::Printf(TEXT("PlayerId_%d"), PlayerController->PlayerState->GetPlayerId());
		}

		// Layer 4: Bare controller fallback (unsigned format)
		UE_LOG(LogSDQ, Warning, TEXT("GetSDQPlayerSaveID: All ID sources exhausted, using UObject UniqueID."));
		return FString::Printf(TEXT("ObjectId_%u"), PlayerController->GetUniqueID());
	}

	void AddSDQPlayerSaveIDCandidate(TArray<FString>& OutCandidates, const FString& Candidate)
	{
		if (!Candidate.IsEmpty()) OutCandidates.AddUnique(Candidate);
	}

	void BuildSDQPlayerSaveIDCandidates(
		const APlayerController* PlayerController,
		TArray<FString>& OutCandidates)
	{
		OutCandidates.Reset();
		if (!PlayerController)
		{
			AddSDQPlayerSaveIDCandidate(OutCandidates, TEXT("UnknownPlayer"));
			return;
		}

		// Strict Layer 1: Valid UniqueNetId NEVER downgrades to weak IDs (prevents cross-player save theft).
		if (PlayerController->PlayerState)
		{
			const FUniqueNetIdRepl UniqueId = PlayerController->PlayerState->GetUniqueId();
			if (UniqueId.IsValid())
			{
				AddSDQPlayerSaveIDCandidate(OutCandidates, UniqueId.ToString());
				return;
			}
		}

		// Strict Layer 2: Local controller matches ONLY its own LocalPlayer_<Index> (never appends LocalPlayer_0 for P2+).
		if (PlayerController->IsLocalController())
		{
			if (const ULocalPlayer* LP = PlayerController->GetLocalPlayer())
			{
				const int32 LocalIndex = LP->GetLocalPlayerIndex();
				AddSDQPlayerSaveIDCandidate(OutCandidates, FString::Printf(TEXT("LocalPlayer_%d"), LocalIndex));

				// Legacy single-player migration key only for index 0 when not in local split-screen.
				const UWorld* World = PlayerController->GetWorld();
				const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
				if (LocalIndex == 0 && (!GI || GI->GetNumLocalPlayers() <= 1))
				{
					AddSDQPlayerSaveIDCandidate(OutCandidates, TEXT("LocalPlayer"));
				}
			}
			else
			{
				AddSDQPlayerSaveIDCandidate(OutCandidates, TEXT("LocalPlayer_0"));
			}
			return;
		}

		// Strict Layer 3: Remote player without UniqueNetId matches ONLY PlayerId_<Id> (never collides on PlayerName/ObjectName).
		if (const APlayerState* PS = PlayerController->PlayerState)
		{
			AddSDQPlayerSaveIDCandidate(OutCandidates, FString::Printf(TEXT("PlayerId_%d"), PS->GetPlayerId()));
			return;
		}

		// Strict Layer 4: Bare test controller without LocalPlayer or PlayerState.
		AddSDQPlayerSaveIDCandidate(OutCandidates, FString::Printf(TEXT("ObjectId_%u"), PlayerController->GetUniqueID()));
	}

	const FSDQ_PlayerSaveData* FindSDQPlayerDataForController(
		const TMap<FString, FSDQ_PlayerSaveData>& PlayerQuestData,
		const APlayerController* PlayerController)
	{
		TArray<FString> CandidateIds;
		BuildSDQPlayerSaveIDCandidates(PlayerController, CandidateIds);
		for (const FString& CandidateId : CandidateIds)
		{
			if (const FSDQ_PlayerSaveData* PlayerData = PlayerQuestData.Find(CandidateId)) return PlayerData;
		}
		return nullptr;
	}

	void RestoreTrackedQuestFromPlayerData(
		USDQ_PlayerQuestComponent* PlayerQuestComponent,
		const FSDQ_PlayerSaveData* PlayerData,
		const USDQ_NarrativeSubsystem* Subsystem,
		USDQ_WorldQuestComponent* WorldQuestComponent)
	{
		if (!PlayerQuestComponent) return;
		if (!PlayerData)
		{
			PlayerQuestComponent->SetTrackedQuest(nullptr);
			PlayerQuestComponent->RestoreTrackedDynamicQuestGuid(FGuid());
			return;
		}

		if (PlayerData->TrackedDynamicQuestGuid.IsValid() && WorldQuestComponent)
		{
			const FSDQ_DynamicQuestEntry* DynamicEntry = WorldQuestComponent->FindDynamicQuestPtr(PlayerData->TrackedDynamicQuestGuid);
			if (DynamicEntry && DynamicEntry->IsActiveStatus())
			{
				PlayerQuestComponent->RestoreTrackedDynamicQuestGuid(PlayerData->TrackedDynamicQuestGuid);
				return;
			}
		}

		PlayerQuestComponent->RestoreTrackedDynamicQuestGuid(FGuid());

		USDQ_QuestAsset* TrackedQuestAsset = nullptr;
		if (PlayerData->TrackedQuestGuid.IsValid())
		{
			for (const FSDQ_QuestStateEntry& Entry : PlayerQuestComponent->GetActivePersonalQuests())
			{
				if (Entry.QuestGuid == PlayerData->TrackedQuestGuid)
				{
					TrackedQuestAsset = Entry.GetQuestAsset();
					if (TrackedQuestAsset) break;
				}
			}
			if (!TrackedQuestAsset && WorldQuestComponent)
			{
				for (const FSDQ_QuestStateEntry& Entry : WorldQuestComponent->ActiveQuests.Items)
				{
					if (Entry.QuestGuid == PlayerData->TrackedQuestGuid)
					{
						TrackedQuestAsset = Entry.GetQuestAsset();
						if (TrackedQuestAsset) break;
					}
				}
			}
			if (!TrackedQuestAsset && Subsystem)
			{
				TrackedQuestAsset = Subsystem->FindCachedQuestAssetByGuid(PlayerData->TrackedQuestGuid);
			}
		}

		if (!TrackedQuestAsset && !PlayerData->TrackedQuest.IsNull())
		{
			TrackedQuestAsset = PlayerData->TrackedQuest.LoadSynchronous();
		}

		const bool bIsActivePersonal = TrackedQuestAsset && PlayerQuestComponent->GetActiveQuestEntry(TrackedQuestAsset) != nullptr;
		const bool bIsActiveWorld = !bIsActivePersonal && TrackedQuestAsset && WorldQuestComponent && WorldQuestComponent->GetActiveQuestEntry(TrackedQuestAsset) != nullptr;
		if (bIsActivePersonal || bIsActiveWorld)
		{
			PlayerQuestComponent->SetTrackedQuest(TrackedQuestAsset);
		}
		else
		{
			PlayerQuestComponent->SetTrackedQuest(nullptr);
		}
	}

	void ForEachDialogueComponent(UWorld* World, TFunctionRef<void(USDQ_DialogueComponent&)> Callback)
	{
		if (!World) return;

		bool bVisitedRegisteredInWorld = false;
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				for (auto It = Subsystem->RegisteredDialogueComponents.CreateIterator(); It; ++It)
				{
					USDQ_DialogueComponent* Comp = It->Get();
					if (!IsValid(Comp))
					{
						It.RemoveCurrent();
						continue;
					}
					if (Comp->GetWorld() != World) continue;

					bVisitedRegisteredInWorld = true;
					Callback(*Comp);
				}
			}
		}

		if (bVisitedRegisteredInWorld) return;

		int32 FallbackFoundCount = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			TArray<USDQ_DialogueComponent*> DialogueComponents;
			It->GetComponents<USDQ_DialogueComponent>(DialogueComponents);
			for (USDQ_DialogueComponent* DialogueComponent : DialogueComponents)
			{
				if (!IsValid(DialogueComponent)) continue;
				++FallbackFoundCount;
				Callback(*DialogueComponent);
			}
		}

		if (FallbackFoundCount > 0)
		{
			UE_LOG(LogSDQ, Warning,
				TEXT("ForEachDialogueComponent: RegisteredDialogueComponents had no entries for world '%s'; fell back to TActorIterator (%d component(s))."),
				*World->GetName(),
				FallbackFoundCount);
		}
	}
}

void USDQ_NarrativeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	WorldCleanupDelegateHandle = FWorldDelegates::OnWorldCleanup.AddUObject(
		this,
		&USDQ_NarrativeSubsystem::HandleWorldCleanup);
}

void USDQ_NarrativeSubsystem::Deinitialize()
{
	if (WorldCleanupDelegateHandle.IsValid())
	{
		FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupDelegateHandle);
		WorldCleanupDelegateHandle.Reset();
	}

	ClearCachedNarrativeState();
	RegisteredDialogueComponents.Empty();
	CachedQuestAssetsByGuid.Empty();
	CachedDialogueAssetsByGuid.Empty();

	Super::Deinitialize();
}

void USDQ_NarrativeSubsystem::HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources)
{
	(void)bCleanupResources;

	for (auto It = RegisteredDialogueComponents.CreateIterator(); It; ++It)
	{
		USDQ_DialogueComponent* Comp = It->Get();
		if (!IsValid(Comp) || (World && Comp->GetWorld() == World))
		{
			It.RemoveCurrent();
		}
	}

	for (auto It = CachedQuestAssetsByGuid.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsValid()) It.RemoveCurrent();
	}
	for (auto It = CachedDialogueAssetsByGuid.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsValid()) It.RemoveCurrent();
	}

	if (bSessionEnded && World && World->GetGameInstance() == GetGameInstance())
	{
		ClearCachedNarrativeState();
	}
}

void USDQ_NarrativeSubsystem::BroadcastReachLocation(AActor* Instigator, AActor* Volume, FGameplayTag LocationTag)
{
	if (!HasNarrativeAuthority(GetWorld(), Instigator)) return;
	OnReachLocation.Broadcast(Instigator, Volume, LocationTag);
}

void USDQ_NarrativeSubsystem::BroadcastInteractNPC(AActor* Instigator, FGameplayTag NPCTag)
{
	if (!HasNarrativeAuthority(GetWorld(), Instigator)) return;
	OnInteractNPC.Broadcast(Instigator, NPCTag);
}

void USDQ_NarrativeSubsystem::BroadcastCollectItem(AActor* Instigator, FGameplayTag ItemTag, int32 Quantity)
{
	if (!HasNarrativeAuthority(GetWorld(), Instigator)) return;
	OnCollectItem.Broadcast(Instigator, ItemTag, Quantity);
}

void USDQ_NarrativeSubsystem::BroadcastNarrativeEvent(AActor* Instigator, FGameplayTag EventTag, FGameplayTag TargetTag, int32 Count)
{
	if (!HasNarrativeAuthority(GetWorld(), Instigator)) return;
	if (Count <= 0 || !EventTag.IsValid()) return;
	OnNarrativeGameplayEvent.Broadcast(Instigator, EventTag, TargetTag, Count);
}

bool USDQ_NarrativeSubsystem::GetCachedNPCDialogueState(FGameplayTag InNPCTag, TSet<FGuid>& OutPlayedDialogueGuids) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableCrossStreamNPCMemoryCache) return false;
	if (!InNPCTag.IsValid()) return false;
	if (const FSDQ_DialogueSaveData* FoundData = CachedNPCStates.Find(InNPCTag))
	{
		OutPlayedDialogueGuids = FoundData->PlayedDialogueGuids;
		return true;
	}
	return false;
}

void USDQ_NarrativeSubsystem::RecordNPCDialogueState(FGameplayTag InNPCTag, const TSet<FGuid>& InPlayedDialogueGuids)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableCrossStreamNPCMemoryCache) return;
	if (!InNPCTag.IsValid()) return;
	FSDQ_DialogueSaveData& State = CachedNPCStates.FindOrAdd(InNPCTag);
	State.PlayedDialogueGuids = State.PlayedDialogueGuids.Union(InPlayedDialogueGuids);
}

void USDQ_NarrativeSubsystem::SaveNarrativeState(USDQ_SaveGame* SaveObject, APlayerController* LocalPlayerPC)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNarrativePersistence) return;
	if (!SaveObject) return;

	UWorld* World = GetWorld();
	if (!World && LocalPlayerPC) World = LocalPlayerPC->GetWorld();
	if (!HasNarrativeAuthority(World, LocalPlayerPC))
	{
		UE_LOG(LogSDQ, Warning, TEXT("SaveNarrativeState rejected on non-authority."));
		return;
	}

	SaveObject->SaveVersion = ESDQSaveVersion::Latest;
	SaveObject->ActiveWorldQuests.Empty();
	SaveObject->CompletedWorldQuests.Empty();
	SaveObject->SharedWorldPlayedDialogueGuids.Empty();
	SaveObject->WorldNarrativeFlags.Reset();
	SaveObject->WorldNarrativeInts.Empty();
	SaveObject->PlayerQuestData.Empty();
	SaveObject->DialogueStateByNPC.Empty();

	if (!World) return;

	ForEachDialogueComponent(World, [this](USDQ_DialogueComponent& DialogueComponent)
	{
		if (!DialogueComponent.NPCTag.IsValid()) return;
		RecordNPCDialogueState(DialogueComponent.NPCTag, DialogueComponent.GetPlayedDialogueGuids());
	});

	for (const auto& Pair : CachedNPCStates)
	{
		FSDQ_DialogueSaveData& DialogueData = SaveObject->DialogueStateByNPC.FindOrAdd(Pair.Key);
		DialogueData.PlayedDialogueGuids = DialogueData.PlayedDialogueGuids.Union(Pair.Value.PlayedDialogueGuids);
	}

	// World Quests
	if (AGameStateBase* GS = World->GetGameState())
	{
		if (USDQ_WorldQuestComponent* WQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>())
		{
			WQC->CaptureQuestSaveData(
				SaveObject->ActiveWorldQuests,
				SaveObject->CompletedWorldQuests);
			WQC->CaptureDynamicQuestSaveData(SaveObject->DynamicQuests);
			SaveObject->SharedWorldPlayedDialogueGuids = WQC->GetPlayedDialogueGuids();
			SaveObject->WorldNarrativeFlags = WQC->GetNarrativeFlags();
			SaveObject->WorldNarrativeInts = WQC->GetNarrativeInts();
		}
	}

	// Personal Quests for all connected players (including explicit LocalPlayerPC)
	TArray<APlayerController*> PCsToSave;
	if (IsValid(LocalPlayerPC) && !LocalPlayerPC->IsActorBeingDestroyed())
	{
		PCsToSave.AddUnique(LocalPlayerPC);
	}
	for (FConstPlayerControllerIterator Iterator = World->GetPlayerControllerIterator(); Iterator; ++Iterator)
	{
		APlayerController* PC = Iterator->Get();
		if (!IsValid(PC) || PC->IsActorBeingDestroyed()) continue;
		PCsToSave.AddUnique(PC);
	}

	for (APlayerController* PC : PCsToSave)
	{
		USDQ_PlayerQuestComponent* PQC = ResolvePlayerQuestComponentForPC(PC);
		if (!PQC) continue;

		const FString PlayerID = GetSDQPlayerSaveID(PC);
		FSDQ_PlayerSaveData& PlayerData = SaveObject->PlayerQuestData.FindOrAdd(PlayerID);

		PQC->CaptureQuestSaveData(
			PlayerData.ActivePersonalQuests,
			PlayerData.CompletedPersonalQuests);
		PlayerData.TrackedQuest = PQC->TrackedQuest.Get();
		PlayerData.TrackedQuestGuid = PQC->GetTrackedQuestGuid().IsValid()
			? PQC->GetTrackedQuestGuid()
			: (PQC->TrackedQuest ? PQC->TrackedQuest->GetStableQuestGuid() : FGuid());
		PlayerData.TrackedDynamicQuestGuid = PQC->GetTrackedDynamicQuestGuid();
		PlayerData.NPCRelationships = PQC->GetAllRelationships();
		PlayerData.PlayedDialogueGuids = PQC->GetPlayedDialogueGuids();
		PlayerData.NarrativeFlags = PQC->GetNarrativeFlags();
		PlayerData.NarrativeInts = PQC->GetNarrativeInts();
		PlayerData.ReadOptionGuids = PQC->GetReadOptionGuids();
	}

	// Retain saved data for players who are currently offline
	for (const auto& Pair : CachedPlayerQuestData)
	{
		if (!SaveObject->PlayerQuestData.Contains(Pair.Key))
		{
			SaveObject->PlayerQuestData.Add(Pair.Key, Pair.Value);
		}
	}
	CachedPlayerQuestData = SaveObject->PlayerQuestData;
}

bool USDQ_NarrativeSubsystem::IsSaveDataCompatible(const USDQ_SaveGame* SaveObject) const
{
	return SaveObject && USDQ_SaveGame::IsVersionSupported(SaveObject->SaveVersion);
}

bool USDQ_NarrativeSubsystem::LoadNarrativeState(const USDQ_SaveGame* SaveObject, APlayerController* LocalPlayerPC, bool bLoadWorldState)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNarrativePersistence) return false;

	UWorld* World = GetWorld();
	if (!World && LocalPlayerPC) World = LocalPlayerPC->GetWorld();
	if (!HasNarrativeAuthority(World, LocalPlayerPC))
	{
		UE_LOG(LogSDQ, Warning, TEXT("LoadNarrativeState rejected on non-authority."));
		return false;
	}

	if (!IsSaveDataCompatible(SaveObject))
	{
		UE_LOG(LogSDQ, Warning,
			TEXT("LoadNarrativeState rejected incompatible SDQ save version %d (supported %d..%d). Existing state was not changed."),
			SaveObject ? SaveObject->SaveVersion : INDEX_NONE,
			static_cast<int32>(ESDQSaveVersion::CleanAuthoritativeClosure),
			static_cast<int32>(ESDQSaveVersion::Latest));
		return false;
	}

	// Migrate supported older save versions (e.g. v5 -> v6) on a transient copy without mutating caller's const SaveObject.
	USDQ_SaveGame* MigratedSaveCopy = nullptr;
	const USDQ_SaveGame* EffectiveSaveObject = SaveObject;
	if (SaveObject->SaveVersion < ESDQSaveVersion::Latest)
	{
		MigratedSaveCopy = DuplicateObject<USDQ_SaveGame>(SaveObject, GetTransientPackage());
		if (!MigratedSaveCopy || !MigratedSaveCopy->MigrateToLatestVersion())
		{
			UE_LOG(LogSDQ, Error, TEXT("LoadNarrativeState failed to migrate SDQ save version %d to latest."), SaveObject->SaveVersion);
			return false;
		}
		EffectiveSaveObject = MigratedSaveCopy;
	}
	SaveObject = EffectiveSaveObject;

	if (!World)
	{
		CachedPlayerQuestData = SaveObject->PlayerQuestData;
		if (bLoadWorldState) CachedNPCStates = SaveObject->DialogueStateByNPC;
		return true;
	}

	// Phase 0: Pre-validate authority on all target components before mutating any state.
	USDQ_WorldQuestComponent* WQC = nullptr;
	if (bLoadWorldState)
	{
		if (AGameStateBase* GS = World->GetGameState())
		{
			WQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>();
			if (WQC && (!WQC->GetOwner() || !WQC->GetOwner()->HasAuthority()))
			{
				UE_LOG(LogSDQ, Warning, TEXT("LoadNarrativeState aborted: WorldQuestComponent lacks authority."));
				return false;
			}
		}
	}

	TArray<APlayerController*> PCsToRestore;
	if (IsValid(LocalPlayerPC) && !LocalPlayerPC->IsActorBeingDestroyed())
	{
		PCsToRestore.AddUnique(LocalPlayerPC);
	}
	for (FConstPlayerControllerIterator Iterator = World->GetPlayerControllerIterator(); Iterator; ++Iterator)
	{
		APlayerController* PC = Iterator->Get();
		if (!IsValid(PC) || PC->IsActorBeingDestroyed()) continue;
		PCsToRestore.AddUnique(PC);
	}

	struct FPlayerRestoreTarget
	{
		APlayerController* PC = nullptr;
		USDQ_PlayerQuestComponent* PQC = nullptr;
		const FSDQ_PlayerSaveData* SavedData = nullptr;
		TArray<FSDQ_QuestStateEntry> BackupActive;
		TArray<FSDQ_CompletedQuest> BackupCompleted;
		TObjectPtr<USDQ_QuestAsset> BackupTrackedQuest = nullptr;
		FGuid BackupTrackedDynamicQuestGuid;
	};

	TArray<FPlayerRestoreTarget> Targets;
	Targets.Reserve(PCsToRestore.Num());
	for (APlayerController* PC : PCsToRestore)
	{
		USDQ_PlayerQuestComponent* PQC = ResolvePlayerQuestComponentForPC(PC);
		if (!PQC) continue;
		if (!PQC->GetOwner() || !PQC->GetOwner()->HasAuthority())
		{
			UE_LOG(LogSDQ, Warning, TEXT("LoadNarrativeState aborted: PlayerQuestComponent for %s lacks authority."), *PC->GetName());
			return false;
		}

		FPlayerRestoreTarget Target;
		Target.PC = PC;
		Target.PQC = PQC;
		Target.SavedData = FindSDQPlayerDataForController(SaveObject->PlayerQuestData, PC);
		PQC->CaptureQuestSaveData(Target.BackupActive, Target.BackupCompleted);
		Target.BackupTrackedQuest = PQC->TrackedQuest.Get();
		Target.BackupTrackedDynamicQuestGuid = PQC->GetTrackedDynamicQuestGuid();
		Targets.Add(MoveTemp(Target));
	}

	// Capture world quest rollback backup before mutating.
	TArray<FSDQ_QuestStateEntry> BackupWorldActive;
	TArray<FSDQ_CompletedQuest> BackupWorldCompleted;
	TArray<FSDQ_DynamicQuestEntry> BackupWorldDynamic;
	if (WQC)
	{
		WQC->CaptureQuestSaveData(BackupWorldActive, BackupWorldCompleted);
		WQC->CaptureDynamicQuestSaveData(BackupWorldDynamic);
	}

	// Phase 1: Transactional quest state restore (rolls back completely if any target fails).
	if (WQC)
	{
		if (!WQC->RestoreQuestSaveData(SaveObject->ActiveWorldQuests, SaveObject->CompletedWorldQuests)
			|| !WQC->RestoreDynamicQuestSaveData(SaveObject->DynamicQuests))
		{
			WQC->RestoreQuestSaveData(BackupWorldActive, BackupWorldCompleted);
			WQC->RestoreDynamicQuestSaveData(BackupWorldDynamic);
			UE_LOG(LogSDQ, Error, TEXT("LoadNarrativeState failed to restore world quest snapshot on authority. Existing state preserved."));
			return false;
		}
	}

	static const TArray<FSDQ_QuestStateEntry> EmptyActiveQuests;
	static const TArray<FSDQ_CompletedQuest> EmptyCompletedQuests;
	int32 RestoredPlayerCount = 0;
	for (FPlayerRestoreTarget& Target : Targets)
	{
		const TArray<FSDQ_QuestStateEntry>& ActiveToLoad = Target.SavedData ? Target.SavedData->ActivePersonalQuests : EmptyActiveQuests;
		const TArray<FSDQ_CompletedQuest>& CompletedToLoad = Target.SavedData ? Target.SavedData->CompletedPersonalQuests : EmptyCompletedQuests;

		if (!Target.PQC->RestoreQuestSaveData(ActiveToLoad, CompletedToLoad))
		{
			UE_LOG(LogSDQ, Error, TEXT("LoadNarrativeState failed to restore personal quest snapshot for %s. Rolling back."), *GetNameSafe(Target.PC));
			if (WQC)
			{
				WQC->RestoreQuestSaveData(BackupWorldActive, BackupWorldCompleted);
				WQC->RestoreDynamicQuestSaveData(BackupWorldDynamic);
			}
			for (int32 RollbackIdx = 0; RollbackIdx < RestoredPlayerCount; ++RollbackIdx)
			{
				Targets[RollbackIdx].PQC->RestoreQuestSaveData(Targets[RollbackIdx].BackupActive, Targets[RollbackIdx].BackupCompleted);
				Targets[RollbackIdx].PQC->SetTrackedQuest(Targets[RollbackIdx].BackupTrackedQuest);
				Targets[RollbackIdx].PQC->RestoreTrackedDynamicQuestGuid(Targets[RollbackIdx].BackupTrackedDynamicQuestGuid);
			}
			return false;
		}
		++RestoredPlayerCount;
	}

	// Phase 2: All quest snapshots committed cleanly -> apply caches, NPC dialogue memory, blackboards & relationships.
	CachedPlayerQuestData = SaveObject->PlayerQuestData;

	if (bLoadWorldState)
	{
		CachedNPCStates = SaveObject->DialogueStateByNPC;

		ForEachDialogueComponent(World, [SaveObject](USDQ_DialogueComponent& DialogueComponent)
		{
			if (!DialogueComponent.NPCTag.IsValid()) return;

			if (const FSDQ_DialogueSaveData* DialogueData = SaveObject->DialogueStateByNPC.Find(DialogueComponent.NPCTag))
			{
				DialogueComponent.SetPlayedDialogueGuids(DialogueData->PlayedDialogueGuids);
			}
			else
			{
				DialogueComponent.SetPlayedDialogueGuids(TSet<FGuid>());
			}
		});

		if (WQC)
		{
			WQC->RestorePlayedDialogueGuids(SaveObject->SharedWorldPlayedDialogueGuids);
			WQC->RestoreNarrativeFlags(SaveObject->WorldNarrativeFlags);
			WQC->RestoreNarrativeInts(SaveObject->WorldNarrativeInts);
		}
	}

	USDQ_WorldQuestComponent* WorldQCForTracking = WQC;
	if (!WorldQCForTracking)
	{
		if (AGameStateBase* GS = World->GetGameState())
		{
			WorldQCForTracking = GS->FindComponentByClass<USDQ_WorldQuestComponent>();
		}
	}

	for (FPlayerRestoreTarget& Target : Targets)
	{
		if (Target.SavedData)
		{
			Target.PQC->RestorePlayedDialogueGuids(Target.SavedData->PlayedDialogueGuids);
			Target.PQC->RestoreNarrativeFlags(Target.SavedData->NarrativeFlags);
			Target.PQC->RestoreNarrativeInts(Target.SavedData->NarrativeInts);
			Target.PQC->RestoreReadOptionGuids(Target.SavedData->ReadOptionGuids);
			Target.PQC->SetAllRelationships(Target.SavedData->NPCRelationships);
			RestoreTrackedQuestFromPlayerData(Target.PQC, Target.SavedData, this, WorldQCForTracking);
		}
		else
		{
			Target.PQC->RestorePlayedDialogueGuids(TArray<FGuid>());
			Target.PQC->RestoreNarrativeFlags(FGameplayTagContainer());
			Target.PQC->RestoreNarrativeInts(TArray<FSDQ_NarrativeIntEntry>());
			Target.PQC->RestoreReadOptionGuids(TArray<FGuid>());
			Target.PQC->SetAllRelationships(TMap<FGameplayTag, int32>());
			RestoreTrackedQuestFromPlayerData(Target.PQC, nullptr, this, WorldQCForTracking);
		}
	}

	return true;
}

bool USDQ_NarrativeSubsystem::RestorePlayerStateFromSavedData(APlayerController* PC)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNarrativePersistence) return false;
	if (!IsValid(PC)) return false;
	if (!HasNarrativeAuthority(PC->GetWorld(), PC))
	{
		UE_LOG(LogSDQ, Warning, TEXT("RestorePlayerStateFromSavedData rejected on non-authority."));
		return false;
	}

	USDQ_PlayerQuestComponent* PQC = ResolvePlayerQuestComponentForPC(PC);
	if (!PQC) return false;
	if (!PQC->GetOwner() || !PQC->GetOwner()->HasAuthority()) return false;

	const FSDQ_PlayerSaveData* PlayerData = FindSDQPlayerDataForController(CachedPlayerQuestData, PC);
	if (!PlayerData) return false;

	// Validate and restore quest snapshot FIRST to prevent partial dirty blackboard/relationship writes on failure.
	if (!PQC->RestoreQuestSaveData(
			PlayerData->ActivePersonalQuests,
			PlayerData->CompletedPersonalQuests))
	{
		UE_LOG(LogSDQ, Error, TEXT("RestorePlayerStateFromSavedData failed to restore personal quest snapshot for player controller %s."), *PC->GetName());
		return false;
	}

	PQC->RestorePlayedDialogueGuids(PlayerData->PlayedDialogueGuids);
	PQC->RestoreNarrativeFlags(PlayerData->NarrativeFlags);
	PQC->RestoreNarrativeInts(PlayerData->NarrativeInts);
	PQC->RestoreReadOptionGuids(PlayerData->ReadOptionGuids);
	PQC->SetAllRelationships(PlayerData->NPCRelationships);

	USDQ_WorldQuestComponent* WQC = nullptr;
	if (UWorld* World = PC->GetWorld())
	{
		if (AGameStateBase* GS = World->GetGameState())
		{
			WQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>();
		}
	}

	RestoreTrackedQuestFromPlayerData(PQC, PlayerData, this, WQC);
	return true;
}

void USDQ_NarrativeSubsystem::RegisterDialogueComponent(USDQ_DialogueComponent* Comp)
{
	if (!Comp) return;
	RegisteredDialogueComponents.Add(Comp);
}

void USDQ_NarrativeSubsystem::UnregisterDialogueComponent(USDQ_DialogueComponent* Comp)
{
	if (!Comp) return;
	RegisteredDialogueComponents.Remove(Comp);
}

void USDQ_NarrativeSubsystem::RegisterQuestAssetGuid(USDQ_QuestAsset* Asset)
{
	if (!IsValid(Asset)) return;
	const FGuid QuestGuid = Asset->GetStableQuestGuid();
	if (!QuestGuid.IsValid()) return;
	CachedQuestAssetsByGuid.Add(QuestGuid, Asset);
}

USDQ_QuestAsset* USDQ_NarrativeSubsystem::FindCachedQuestAssetByGuid(const FGuid& QuestGuid) const
{
	if (!QuestGuid.IsValid()) return nullptr;
	const TWeakObjectPtr<USDQ_QuestAsset>* Found = CachedQuestAssetsByGuid.Find(QuestGuid);
	if (!Found) return nullptr;

	USDQ_QuestAsset* Asset = Found->Get();
	if (!IsValid(Asset))
	{
		CachedQuestAssetsByGuid.Remove(QuestGuid);
		return nullptr;
	}
	return Asset;
}

void USDQ_NarrativeSubsystem::RegisterDialogueAssetGuid(USDQ_DialogueAsset* Asset)
{
	if (!IsValid(Asset)) return;
	const FGuid DialogueGuid = Asset->GetStableDialogueGuid();
	if (!DialogueGuid.IsValid()) return;
	CachedDialogueAssetsByGuid.Add(DialogueGuid, Asset);
}

USDQ_DialogueAsset* USDQ_NarrativeSubsystem::FindCachedDialogueAssetByGuid(const FGuid& DialogueGuid) const
{
	if (!DialogueGuid.IsValid()) return nullptr;
	const TWeakObjectPtr<USDQ_DialogueAsset>* Found = CachedDialogueAssetsByGuid.Find(DialogueGuid);
	if (!Found) return nullptr;

	USDQ_DialogueAsset* Asset = Found->Get();
	if (!IsValid(Asset))
	{
		CachedDialogueAssetsByGuid.Remove(DialogueGuid);
		return nullptr;
	}
	return Asset;
}

void USDQ_NarrativeSubsystem::ClearCachedNarrativeState()
{
	CachedNPCStates.Empty();
	CachedPlayerQuestData.Empty();
}
