// Copyright Cooker Team. All Rights Reserved.

#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Ports/MNA_PlayerIdentityInterface.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Types/MNA_Tags.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

bool UMNA_LobbyStateComponent::HasPendingReconnectPawn(const FString& StablePlayerId) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	for (const FMNA_DisconnectedPawnRecord& Record : ActiveDisconnectedRecords.Items)
	{
		if (Record.StablePlayerId == Trimmed) return true;
	}
	return false;
}

bool UMNA_LobbyStateComponent::FindDisconnectedPawnRecord(const FString& StablePlayerId, FMNA_DisconnectedPawnRecord& OutRecord) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	for (const FMNA_DisconnectedPawnRecord& Record : ActiveDisconnectedRecords.Items)
	{
		if (Record.StablePlayerId == Trimmed)
		{
			OutRecord = Record;
			return true;
		}
	}
	return false;
}

int32 UMNA_LobbyStateComponent::GetRecordRemainingGraceSeconds(const FMNA_DisconnectedPawnRecord& Record) const
{
	const UWorld* World = GetWorld();
	if (Record.ExpirationServerTime > 0.0 && World && !World->IsPaused())
	{
		const double ServerNow = GetServerWorldTimeSecondsSafe();
		if (ServerNow > 0.0) return FMath::Max(0, FMath::CeilToInt(Record.ExpirationServerTime - ServerNow));
	}
	return FMath::Max(0, Record.RemainingGraceSeconds);
}

bool UMNA_LobbyStateComponent::PreserveDisconnectedPlayerPawn_Authority(
	AController* ExitingController,
	const FString& ExplicitStableId,
	float OverrideGraceSeconds)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !IsValid(ExitingController)) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableReconnectGracePeriod) return false;
	if (!FMath::IsFinite(OverrideGraceSeconds)) return false;

	const float DefaultGraceSeconds = bRoomBaseSettingsCustomized
		? RoomBaseSettings.ReconnectGraceSeconds
		: Config.ReconnectGracePeriodSeconds;
	const float BaseGraceSeconds = OverrideGraceSeconds >= 0.f
		? OverrideGraceSeconds
		: DefaultGraceSeconds;
	if (!FMath::IsFinite(BaseGraceSeconds)) return false;

	const float Scale = FMath::IsFinite(Config.ReconnectGraceDurationScale) ? FMath::Max(0.1f, Config.ReconnectGraceDurationScale) : 1.0f;
	const float GraceSeconds = BaseGraceSeconds * Scale;
	if (!FMath::IsFinite(GraceSeconds) || GraceSeconds <= 0.f) return false;

	APawn* Pawn = ExitingController->GetPawn();
	if (!IsValid(Pawn) || Pawn->IsActorBeingDestroyed()) return false;

	FString EffectiveStableId = ExplicitStableId.TrimStartAndEnd();
	if (EffectiveStableId.IsEmpty())
	{
		EffectiveStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(ExitingController).TrimStartAndEnd();
	}
	if (EffectiveStableId.IsEmpty()) return false;

	const double ServerNow = GetServerWorldTimeSecondsSafe();
	PruneExpiredRecentlyKickedOrBanned_Authority(ServerNow);
	if (RecentlyKickedOrBannedTimestamps.Contains(EffectiveStableId) || IsPlayerBanned(EffectiveStableId)) return false;

	UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
	if (SessionSub && SessionSub->IsPlayerBannedFromSession(EffectiveStableId)) return false;

	// Clean up any stale grace record for this player before storing the new one
	for (int32 i = ActiveDisconnectedRecords.Items.Num() - 1; i >= 0; --i)
	{
		if (ActiveDisconnectedRecords.Items[i].StablePlayerId == EffectiveStableId)
		{
			APawn* OldPawn = ActiveDisconnectedRecords.Items[i].PreservedPawn.Get();
			if (IsValid(OldPawn) && OldPawn != Pawn && !OldPawn->IsActorBeingDestroyed() && OldPawn->GetController() == nullptr)
			{
				OldPawn->Destroy();
			}
			ActiveDisconnectedRecords.Items.RemoveAt(i);
		}
	}
	ActiveReconnectSnapshots.Remove(EffectiveStableId);
	ActiveLobbyCompSaveGameBytes.Remove(EffectiveStableId);

	TArray<FString> EvictedIds;
	const int32 MaxRetained = FMath::Max(1, Config.MaxConcurrentDisconnectedPawns);
	while (ActiveDisconnectedRecords.Items.Num() >= MaxRetained)
	{
		const FString EvictedId = ActiveDisconnectedRecords.Items[0].StablePlayerId;
		APawn* OldestPawn = ActiveDisconnectedRecords.Items[0].PreservedPawn.Get();
		if (IsValid(OldestPawn) && OldestPawn != Pawn && !OldestPawn->IsActorBeingDestroyed() && OldestPawn->GetController() == nullptr)
		{
			OldestPawn->Destroy();
		}
		ActiveDisconnectedRecords.Items.RemoveAt(0);
		ActiveReconnectSnapshots.Remove(EvictedId);
		ActiveLobbyCompSaveGameBytes.Remove(EvictedId);
		if (!EvictedId.IsEmpty()) EvictedIds.Add(EvictedId);
	}

	FString Nickname;
	if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(ExitingController))
	{
		Nickname = IdComp->GetVerifiedNickname();
	}
	if (Nickname.IsEmpty() && ExitingController->PlayerState)
	{
		Nickname = ExitingController->PlayerState->GetPlayerName();
	}
	if (Nickname.IsEmpty())
	{
		Nickname = UMNA_IdentityLibrary::FormatShortStableId(EffectiveStableId, 8);
	}
	Nickname = UMNA_IdentityLibrary::TruncateUtf16Safe(Nickname.TrimStartAndEnd(), 48);

	const FTransform SavedTransform = Pawn->GetActorTransform();
	const FRotator SavedControlRot = ExitingController->GetControlRotation();

	// Capture gameplay state snapshot BEFORE UnPossess/PlayerState destruction
	if (Config.bEnableReconnectGameplaySnapshot)
	{
		FMNA_ReconnectPlayerSnapshot CapturedSnapshot;
		CapturedSnapshot.StablePlayerId = EffectiveStableId;
		CapturedSnapshot.PlayerNickname = Nickname;
		CapturedSnapshot.SavedTransform = SavedTransform;
		CapturedSnapshot.SavedControlRotation = SavedControlRot;

		if (APlayerState* ExitingPS = ExitingController->PlayerState)
		{
			CapturedSnapshot.SavedScore = ExitingPS->GetScore();
			if (Config.bAutoSerializePlayerStateOnReconnect)
			{
				SerializeObjectSaveGameProperties(ExitingPS, CapturedSnapshot.PlayerStateSaveGameBytes);
				if (UMNA_LobbyPlayerComponent* ExitingLobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(ExitingPS))
				{
					for (const TPair<FName, FString>& Pair : ExitingLobbyComp->SavedGameplayAttributes)
					{
						CapturedSnapshot.CustomKeyValues.Add(Pair.Key, Pair.Value);
					}
					TArray<uint8> LobbyCompBytes;
					SerializeObjectSaveGameProperties(ExitingLobbyComp, LobbyCompBytes);
					if (LobbyCompBytes.Num() > 0)
					{
						ActiveLobbyCompSaveGameBytes.Add(EffectiveStableId, MoveTemp(LobbyCompBytes));
					}
				}
			}
		}

		auto InvokeCaptureInterfaceOn = [&](UObject* CandidateObj)
		{
			if (!IsValid(CandidateObj)) return;
			if (IMNA_PlayerIdentityInterface* IdentityIntf = Cast<IMNA_PlayerIdentityInterface>(CandidateObj))
			{
				IdentityIntf->CaptureMNAReconnectSnapshot_Authority(ExitingController, Pawn, CapturedSnapshot);
			}
		};

		if (UWorld* CurWorld = GetWorld()) InvokeCaptureInterfaceOn(CurWorld->GetAuthGameMode());
		InvokeCaptureInterfaceOn(ExitingController);
		if (ExitingController->PlayerState != static_cast<UObject*>(ExitingController))
		{
			InvokeCaptureInterfaceOn(ExitingController->PlayerState);
		}
		InvokeCaptureInterfaceOn(Pawn);

		OnCaptureReconnectSnapshotNative.Broadcast(ExitingController, Pawn, CapturedSnapshot);
		ActiveReconnectSnapshots.Add(EffectiveStableId, MoveTemp(CapturedSnapshot));
	}

	if (UPawnMovementComponent* MoveComp = Pawn->GetMovementComponent())
	{
		MoveComp->StopMovementImmediately();
	}

	// Unpossess BEFORE APlayerController::PawnLeavingGame runs so the engine does not destroy Pawn on logout
	ExitingController->UnPossess();
	Pawn->SetOwner(nullptr);

	if (SessionSub)
	{
		SessionSub->RegisterLobbyMember(EffectiveStableId);
		SessionSub->RecordPlayerKnownNickname(EffectiveStableId, Nickname);
	}

	FMNA_DisconnectedPawnRecord NewRecord;
	NewRecord.StablePlayerId = EffectiveStableId;
	NewRecord.PlayerNickname = Nickname;
	NewRecord.PreservedPawn = Pawn;
	NewRecord.SavedTransform = SavedTransform;
	NewRecord.SavedControlRotation = SavedControlRot;
	NewRecord.DisconnectServerTime = ServerNow;
	NewRecord.ExpirationServerTime = ServerNow + static_cast<double>(GraceSeconds);
	NewRecord.RemainingGraceSeconds = FMath::Max(1, FMath::CeilToInt(GraceSeconds));

	ActiveDisconnectedRecords.Items.Add(NewRecord);
	ActiveDisconnectedRecords.MarkArrayDirty();
	UpdateComponentTickState();
	OwnerActor->ForceNetUpdate();
	OnRep_ActiveDisconnectedRecords();

	// Broadcast expiry and vote convergence for any records evicted due to capacity cap
	for (const FString& EvictedId : EvictedIds)
	{
		OnDisconnectedGraceExpired.Broadcast(EvictedId);
		HandleDisconnectedVoterGraceExpired_Authority(EvictedId);
	}

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("[断线保护] 玩家 %s 意外断线，其角色将在原地保留 %d 秒等待重连。"),
				*Nickname, NewRecord.RemainingGraceSeconds),
			false);
	}

	if (UWorld* World = GetWorld())
	{
		if (!World->GetTimerManager().IsTimerActive(ReconnectGraceTimerHandle))
		{
			World->GetTimerManager().SetTimer(
				ReconnectGraceTimerHandle,
				this,
				&ThisClass::TickReconnectGraceTimer,
				1.0f,
				true);
		}
	}

	return true;
}

bool UMNA_LobbyStateComponent::TryRestoreDisconnectedPlayerPawn_Authority(
	APlayerController* ReconnectingPC,
	const FString& ExplicitStableId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !IsValid(ReconnectingPC)) return false;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableReconnectGracePeriod) return false;
	if (ActiveDisconnectedRecords.Items.Num() == 0) return false;

	TArray<FString> CandidateIds;
	const FString TrimmedExplicit = ExplicitStableId.TrimStartAndEnd();
	if (!TrimmedExplicit.IsEmpty()) CandidateIds.AddUnique(TrimmedExplicit);

	TArray<FString> ControllerCandidates;
	UMNA_IdentityLibrary::BuildPlayerStableIdCandidates(ReconnectingPC, ControllerCandidates);
	for (const FString& Candidate : ControllerCandidates)
	{
		const FString TrimmedCand = Candidate.TrimStartAndEnd();
		if (!TrimmedCand.IsEmpty()) CandidateIds.AddUnique(TrimmedCand);
	}
	if (CandidateIds.Num() == 0) return false;

	// Pre-check bans before restoring any preserved pawn or snapshot
	const UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
	for (const FString& Candidate : CandidateIds)
	{
		if (IsPlayerBanned(Candidate) || (SessionSub && SessionSub->IsPlayerBannedFromSession(Candidate))) return false;
	}

	int32 FoundIndex = INDEX_NONE;
	for (int32 i = 0; i < ActiveDisconnectedRecords.Items.Num(); ++i)
	{
		if (CandidateIds.Contains(ActiveDisconnectedRecords.Items[i].StablePlayerId))
		{
			FoundIndex = i;
			break;
		}
	}
	if (FoundIndex == INDEX_NONE) return false;

	const FMNA_DisconnectedPawnRecord MatchedRecord = ActiveDisconnectedRecords.Items[FoundIndex];
	ActiveDisconnectedRecords.Items.RemoveAt(FoundIndex);
	ActiveDisconnectedRecords.MarkArrayDirty();

	UWorld* World = GetWorld();
	if (ActiveDisconnectedRecords.Items.Num() == 0 && World)
	{
		World->GetTimerManager().ClearTimer(ReconnectGraceTimerHandle);
	}

	APawn* PreservedPawn = MatchedRecord.PreservedPawn.Get();
	APawn* CurrentTempPawn = ReconnectingPC->GetPawn();
	APawn* RestoredPawn = nullptr;

	if (IsValid(PreservedPawn) && !PreservedPawn->IsActorBeingDestroyed())
	{
		if (IsValid(CurrentTempPawn) && CurrentTempPawn != PreservedPawn)
		{
			ReconnectingPC->UnPossess();
			CurrentTempPawn->Destroy();
		}

		if (ReconnectingPC->GetPawn() != PreservedPawn) ReconnectingPC->Possess(PreservedPawn);
		ReconnectingPC->SetControlRotation(MatchedRecord.SavedControlRotation);
		ReconnectingPC->ClientSetRotation(MatchedRecord.SavedControlRotation, true);
		RestoredPawn = PreservedPawn;
	}
	else if (IsValid(CurrentTempPawn) && !CurrentTempPawn->IsActorBeingDestroyed())
	{
		CurrentTempPawn->SetActorTransform(MatchedRecord.SavedTransform, false, nullptr, ETeleportType::TeleportPhysics);
		ReconnectingPC->SetControlRotation(MatchedRecord.SavedControlRotation);
		ReconnectingPC->ClientSetRotation(MatchedRecord.SavedControlRotation, true);
		RestoredPawn = CurrentTempPawn;
	}
	else if (World)
	{
		// Fallback respawn when PreservedPawn was externally destroyed and player has no temporary Pawn (e.g., spectating)
		if (AGameModeBase* GM = World->GetAuthGameMode())
		{
			GM->RestartPlayer(ReconnectingPC);
		}
		if (!IsValid(ReconnectingPC->GetPawn()))
		{
			UClass* FallbackClass = (World->GetAuthGameMode() && World->GetAuthGameMode()->DefaultPawnClass)
				? World->GetAuthGameMode()->DefaultPawnClass.Get()
				: ADefaultPawn::StaticClass();
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			if (APawn* SpawnedPawn = World->SpawnActor<APawn>(FallbackClass, MatchedRecord.SavedTransform, SpawnParams))
			{
				ReconnectingPC->Possess(SpawnedPawn);
			}
		}
		if (APawn* RespawnedPawn = ReconnectingPC->GetPawn(); IsValid(RespawnedPawn) && !RespawnedPawn->IsActorBeingDestroyed())
		{
			RespawnedPawn->SetActorTransform(MatchedRecord.SavedTransform, false, nullptr, ETeleportType::TeleportPhysics);
			ReconnectingPC->SetControlRotation(MatchedRecord.SavedControlRotation);
			ReconnectingPC->ClientSetRotation(MatchedRecord.SavedControlRotation, true);
			RestoredPawn = RespawnedPawn;
		}
	}

	if (!RestoredPawn)
	{
		ActiveReconnectSnapshots.Remove(MatchedRecord.StablePlayerId);
		ActiveLobbyCompSaveGameBytes.Remove(MatchedRecord.StablePlayerId);
		UpdateComponentTickState();
		OwnerActor->ForceNetUpdate();
		OnRep_ActiveDisconnectedRecords();
		OnDisconnectedGraceExpired.Broadcast(MatchedRecord.StablePlayerId);
		HandleDisconnectedVoterGraceExpired_Authority(MatchedRecord.StablePlayerId);
		return false;
	}

	if (UMNA_LobbyPlayerComponent* ReconnectedLobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(ReconnectingPC))
	{
		if (ReconnectedLobbyComp->IsSpectating())
		{
			ReconnectedLobbyComp->SetSpectatorState_Authority(false, false, TEXT(""), TEXT(""));
		}
	}

	FMNA_ReconnectPlayerSnapshot RestoredSnapshot;
	const bool bHadSnapshot = ActiveReconnectSnapshots.RemoveAndCopyValue(MatchedRecord.StablePlayerId, RestoredSnapshot);
	TArray<uint8> LobbyCompSavedBytes;
	const bool bHadLobbyCompBytes = ActiveLobbyCompSaveGameBytes.RemoveAndCopyValue(MatchedRecord.StablePlayerId, LobbyCompSavedBytes);

	const FMNA_FeatureConfig& ActiveConfig = UMNA_DeveloperSettings::GetActiveConfig();
	if (bHadSnapshot && ActiveConfig.bEnableReconnectGameplaySnapshot)
	{
		RestoredSnapshot.StateTags.AddTag(MNA_Tags::State_Reconnect_Restored);

		if (APlayerState* NewPS = ReconnectingPC->PlayerState)
		{
			NewPS->SetScore(RestoredSnapshot.SavedScore);
			if (ActiveConfig.bAutoSerializePlayerStateOnReconnect)
			{
				DeserializeObjectSaveGameProperties(NewPS, RestoredSnapshot.PlayerStateSaveGameBytes);
				if (UMNA_LobbyPlayerComponent* NewLobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(NewPS))
				{
					if (bHadLobbyCompBytes) DeserializeObjectSaveGameProperties(NewLobbyComp, LobbyCompSavedBytes);
					for (const TPair<FName, FString>& Pair : RestoredSnapshot.CustomKeyValues)
					{
						NewLobbyComp->SavedGameplayAttributes.Add(Pair.Key, Pair.Value);
					}
				}
			}
			NewPS->ForceNetUpdate();
		}

		auto InvokeRestoreInterfaceOn = [&](UObject* CandidateObj)
		{
			if (!IsValid(CandidateObj)) return;
			if (IMNA_PlayerIdentityInterface* IdentityIntf = Cast<IMNA_PlayerIdentityInterface>(CandidateObj))
			{
				IdentityIntf->RestoreMNAReconnectSnapshot_Authority(ReconnectingPC, RestoredPawn, RestoredSnapshot);
			}
		};

		if (World) InvokeRestoreInterfaceOn(World->GetAuthGameMode());
		InvokeRestoreInterfaceOn(ReconnectingPC);
		if (ReconnectingPC->PlayerState != static_cast<UObject*>(ReconnectingPC))
		{
			InvokeRestoreInterfaceOn(ReconnectingPC->PlayerState);
		}
		InvokeRestoreInterfaceOn(RestoredPawn);

		OnRestoreReconnectSnapshotNative.Broadcast(ReconnectingPC, RestoredPawn, RestoredSnapshot);
	}

	ReconnectingPC->SetViewTarget(RestoredPawn);
	if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(ReconnectingPC))
	{
		ChatCtrl->ClientSyncSpectatorViewTarget(RestoredPawn, 0.1f);
	}

	UpdateComponentTickState();
	OwnerActor->ForceNetUpdate();
	OnRep_ActiveDisconnectedRecords();
	OnDisconnectedGraceRestored.Broadcast(MatchedRecord.StablePlayerId, RestoredPawn);
	if (bHadSnapshot && ActiveConfig.bEnableReconnectGameplaySnapshot)
	{
		OnReconnectSnapshotRestored.Broadcast(MatchedRecord.StablePlayerId, RestoredSnapshot);
	}

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("[断线重连] 玩家 %s 已重连并原地恢复原角色控制！"), *MatchedRecord.PlayerNickname),
			false);
	}

	if (ActiveVoteSession.bIsActive && !bMandatoryUsedExplicitOverrideCount)
	{
		ReconcileActiveVoteRoster_Authority();
	}

	return true;
}

bool UMNA_LobbyStateComponent::ExpireDisconnectedPlayerPawn_Authority(const FString& StablePlayerId, bool bDestroyPreservedPawn)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	int32 FoundIndex = INDEX_NONE;
	for (int32 i = 0; i < ActiveDisconnectedRecords.Items.Num(); ++i)
	{
		if (ActiveDisconnectedRecords.Items[i].StablePlayerId == Trimmed)
		{
			FoundIndex = i;
			break;
		}
	}
	if (FoundIndex == INDEX_NONE) return false;

	const FMNA_DisconnectedPawnRecord ExpiredRecord = ActiveDisconnectedRecords.Items[FoundIndex];
	ActiveDisconnectedRecords.Items.RemoveAt(FoundIndex);
	ActiveDisconnectedRecords.MarkArrayDirty();
	ActiveReconnectSnapshots.Remove(ExpiredRecord.StablePlayerId);
	ActiveLobbyCompSaveGameBytes.Remove(ExpiredRecord.StablePlayerId);

	if (bDestroyPreservedPawn)
	{
		if (APawn* ExpiredPawn = ExpiredRecord.PreservedPawn.Get())
		{
			if (IsValid(ExpiredPawn) && !ExpiredPawn->IsActorBeingDestroyed() && ExpiredPawn->GetController() == nullptr)
			{
				ExpiredPawn->Destroy();
			}
		}
	}

	if (ActiveDisconnectedRecords.Items.Num() == 0)
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ReconnectGraceTimerHandle);
	}

	UpdateComponentTickState();
	OwnerActor->ForceNetUpdate();
	OnRep_ActiveDisconnectedRecords();
	OnDisconnectedGraceExpired.Broadcast(ExpiredRecord.StablePlayerId);
	HandleDisconnectedVoterGraceExpired_Authority(ExpiredRecord.StablePlayerId);
	return true;
}

void UMNA_LobbyStateComponent::ClearAllDisconnectedPawns_Authority(bool bDestroyPreservedPawns)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (ActiveDisconnectedRecords.Items.Num() == 0) return;

	TArray<FString> ClearedIds;
	ClearedIds.Reserve(ActiveDisconnectedRecords.Items.Num());
	for (const FMNA_DisconnectedPawnRecord& Record : ActiveDisconnectedRecords.Items)
	{
		ClearedIds.Add(Record.StablePlayerId);
	}

	if (bDestroyPreservedPawns)
	{
		for (const FMNA_DisconnectedPawnRecord& Record : ActiveDisconnectedRecords.Items)
		{
			if (APawn* Pawn = Record.PreservedPawn.Get())
			{
				if (IsValid(Pawn) && !Pawn->IsActorBeingDestroyed() && Pawn->GetController() == nullptr)
				{
					Pawn->Destroy();
				}
			}
		}
	}

	ActiveDisconnectedRecords.Items.Empty();
	ActiveDisconnectedRecords.MarkArrayDirty();
	ActiveReconnectSnapshots.Empty();
	ActiveLobbyCompSaveGameBytes.Empty();
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ReconnectGraceTimerHandle);

	UpdateComponentTickState();
	OwnerActor->ForceNetUpdate();
	OnRep_ActiveDisconnectedRecords();

	for (const FString& ClearedId : ClearedIds)
	{
		if (!ActiveVoteSession.bIsActive) break;
		HandleDisconnectedVoterGraceExpired_Authority(ClearedId);
	}
}

void UMNA_LobbyStateComponent::AdvanceReconnectGraceTime_Authority(float DeltaSeconds)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (ActiveDisconnectedRecords.Items.Num() == 0 || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.f) return;

	const int32 WholeSecondsDelta = FMath::Max(1, FMath::RoundToInt(DeltaSeconds));
	UWorld* World = GetWorld();
	const bool bWorldPaused = (World != nullptr) && World->IsPaused();
	TArray<FMNA_DisconnectedPawnRecord> NewlyExpired;

	for (int32 i = ActiveDisconnectedRecords.Items.Num() - 1; i >= 0; --i)
	{
		FMNA_DisconnectedPawnRecord& Record = ActiveDisconnectedRecords.Items[i];
		Record.RemainingGraceSeconds = FMath::Max(0, Record.RemainingGraceSeconds - WholeSecondsDelta);
		if (bWorldPaused && Record.ExpirationServerTime > 0.0)
		{
			Record.ExpirationServerTime = FMath::Max(Record.DisconnectServerTime, Record.ExpirationServerTime - static_cast<double>(WholeSecondsDelta));
		}

		const bool bPawnMissing = !Record.PreservedPawn.IsValid() || Record.PreservedPawn->IsActorBeingDestroyed();
		if (Record.RemainingGraceSeconds <= 0 || bPawnMissing)
		{
			NewlyExpired.Add(Record);
			ActiveDisconnectedRecords.Items.RemoveAt(i);
		}
	}

	if (ActiveDisconnectedRecords.Items.Num() == 0 && World)
	{
		World->GetTimerManager().ClearTimer(ReconnectGraceTimerHandle);
	}

	for (const FMNA_DisconnectedPawnRecord& Expired : NewlyExpired)
	{
		ActiveReconnectSnapshots.Remove(Expired.StablePlayerId);
		ActiveLobbyCompSaveGameBytes.Remove(Expired.StablePlayerId);
		if (APawn* ExpiredPawn = Expired.PreservedPawn.Get())
		{
			if (IsValid(ExpiredPawn) && !ExpiredPawn->IsActorBeingDestroyed() && ExpiredPawn->GetController() == nullptr)
			{
				ExpiredPawn->Destroy();
			}
		}

		if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
		{
			ChatState->SendSystemAnnouncement_Authority(
				FString::Printf(TEXT("[断线超时] 玩家 %s 未在宽限期内重连，其保留角色已离场。"), *Expired.PlayerNickname),
				false);
		}

		OnDisconnectedGraceExpired.Broadcast(Expired.StablePlayerId);
		HandleDisconnectedVoterGraceExpired_Authority(Expired.StablePlayerId);
	}

	// Only push delta/ForceNetUpdate when records actually expired (clients compute live countdown from ExpirationServerTime)
	if (NewlyExpired.Num() > 0)
	{
		ActiveDisconnectedRecords.MarkArrayDirty();
		UpdateComponentTickState();
		OwnerActor->ForceNetUpdate();
		OnRep_ActiveDisconnectedRecords();
	}
}

void UMNA_LobbyStateComponent::TickReconnectGraceTimer()
{
	AdvanceReconnectGraceTime_Authority(1.0f);
}

void UMNA_LobbyStateComponent::SerializeObjectSaveGameProperties(UObject* SourceObject, TArray<uint8>& OutBytes)
{
	OutBytes.Reset();
	if (!IsValid(SourceObject)) return;

	FMemoryWriter MemWriter(OutBytes, true);
	FObjectAndNameAsStringProxyArchive Ar(MemWriter, false);
	Ar.ArIsSaveGame = true;
	Ar.ArNoDelta = true;
	SourceObject->Serialize(Ar);
}

bool UMNA_LobbyStateComponent::DeserializeObjectSaveGameProperties(UObject* TargetObject, const TArray<uint8>& InBytes)
{
	if (!IsValid(TargetObject) || InBytes.Num() == 0) return false;

	FMemoryReader MemReader(InBytes, true);
	FObjectAndNameAsStringProxyArchive Ar(MemReader, true);
	Ar.ArIsSaveGame = true;
	Ar.ArNoDelta = true;
	TargetObject->Serialize(Ar);
	return !MemReader.IsError();
}

bool UMNA_LobbyStateComponent::FindReconnectPlayerSnapshot(const FString& StablePlayerId, FMNA_ReconnectPlayerSnapshot& OutSnapshot) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;
	const FMNA_ReconnectPlayerSnapshot* Found = ActiveReconnectSnapshots.Find(Trimmed);
	if (!Found) return false;
	OutSnapshot = *Found;
	return true;
}

bool UMNA_LobbyStateComponent::SetReconnectSnapshotCustomValue_Authority(const FString& StablePlayerId, FName Key, const FString& Value)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || Key.IsNone()) return false;
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	FMNA_ReconnectPlayerSnapshot* Found = ActiveReconnectSnapshots.Find(Trimmed);
	if (!Found) return false;
	Found->CustomKeyValues.Add(Key, Value);
	return true;
}
