// Copyright Cooker Team. All Rights Reserved.

#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Subsystems/MNA_SaveGameSubsystem.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Misc/DateTime.h"
#include "Engine/World.h"

namespace MNA_LobbyAuthority_Private
{
	constexpr int32 MaxHostBanRecords = 256;
	constexpr int32 MaxPlayerPermissionRecords = 256;
	constexpr int32 MaxRecentlyKickedEntries = 256;
	constexpr double RecentlyKickedTtlSeconds = 60.0;
	constexpr int32 MaxStableIdLength = 128;
	constexpr int32 MaxNicknameLength = 48;
	constexpr int32 MaxBanReasonLength = 160;
	constexpr int32 MaxRoomNameLength = 48;
	constexpr double MaxMuteDurationSeconds = 86400.0;

	bool IsValidPrivilegeRole(EMNA_PlayerPrivilegeRole Role)
	{
		return Role == EMNA_PlayerPrivilegeRole::Host ||
			Role == EMNA_PlayerPrivilegeRole::Moderator ||
			Role == EMNA_PlayerPrivilegeRole::Member ||
			Role == EMNA_PlayerPrivilegeRole::Restricted;
	}

	bool IsDefaultUnrestrictedMemberRecord(const FMNA_PlayerPermissionRecord& Record, double ServerNow)
	{
		const bool bMuteActive = FMath::IsFinite(Record.ChatMutedUntilServerTime) && Record.ChatMutedUntilServerTime > ServerNow;
		return Record.Role == EMNA_PlayerPrivilegeRole::Member &&
			Record.bCanSendChat &&
			Record.bCanPlaceWorldPing &&
			Record.bCanInitiateVote &&
			Record.bCanToggleReady &&
			!bMuteActive;
	}
}

bool UMNA_LobbyStateComponent::IsStableIdLobbyHost(const FString& StablePlayerId) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;
	if (!HostStableId.IsEmpty()) return Trimmed == HostStableId;

	if (const AGameStateBase* GS = Cast<AGameStateBase>(GetOwner()))
	{
		for (const APlayerState* PS : GS->PlayerArray)
		{
			if (!IsValid(PS) || PS->IsActorBeingDestroyed()) continue;
			if (UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd() == Trimmed) return IsPlayerLobbyHost(PS);
		}
	}
	return false;
}

bool UMNA_LobbyStateComponent::IsPlayerNetworkServerHost(const FString& StablePlayerId) const
{
	return IsStableIdProtectedServerHost(StablePlayerId);
}

bool UMNA_LobbyStateComponent::IsStableIdProtectedServerHost(const FString& StablePlayerId) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	if (const APlayerState* PS = FindConnectedPlayerStateByStableId(Trimmed))
	{
		if (const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS))
		{
			if (LobbyComp->IsNetworkServerHost()) return true;
		}
		if (const APlayerController* OwningPC = Cast<APlayerController>(PS->GetOwningController()))
		{
			if (OwningPC->GetLocalPlayer() != nullptr) return true;
		}
	}

	if (const APlayerController* PC = FindConnectedPlayerControllerByStableId(Trimmed))
	{
		if (PC->GetLocalPlayer() != nullptr) return true;
	}

	return false;
}

bool UMNA_LobbyStateComponent::IsStableIdManagePrivileged(const FString& StablePlayerId, bool bRequireStrictHost) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;
	if (IsStableIdLobbyHost(Trimmed)) return true;
	if (bRequireStrictHost) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableHostAuthority || !Config.bAllowModeratorRole) return false;
	return GetEffectivePlayerPermission(Trimmed).Role == EMNA_PlayerPrivilegeRole::Moderator;
}

APlayerState* UMNA_LobbyStateComponent::FindConnectedPlayerStateByStableId(const FString& StablePlayerId) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return nullptr;

	if (const AGameStateBase* GS = Cast<AGameStateBase>(GetOwner()))
	{
		for (APlayerState* PS : GS->PlayerArray)
		{
			if (!IsValid(PS) || PS->IsActorBeingDestroyed()) continue;
			if (UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd() == Trimmed) return PS;
		}
	}
	return nullptr;
}

APlayerController* UMNA_LobbyStateComponent::FindConnectedPlayerControllerByStableId(const FString& StablePlayerId) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return nullptr;

	if (UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (!IsValid(PC) || PC->IsActorBeingDestroyed()) continue;
			if (UMNA_IdentityLibrary::ResolvePlayerStableId(PC).TrimStartAndEnd() == Trimmed) return PC;
		}
	}

	if (APlayerState* PS = FindConnectedPlayerStateByStableId(Trimmed))
	{
		if (APlayerController* OwningPC = Cast<APlayerController>(PS->GetOwningController())) return OwningPC;
		if (APlayerController* OwnerPC = Cast<APlayerController>(PS->GetOwner())) return OwnerPC;
	}
	return nullptr;
}

void UMNA_LobbyStateComponent::PruneExpiredRecentlyKickedOrBanned_Authority(double ServerNow)
{
	for (auto It = RecentlyKickedOrBannedTimestamps.CreateIterator(); It; ++It)
	{
		const double Age = ServerNow - It.Value();
		if (Age < 0.0 || Age >= MNA_LobbyAuthority_Private::RecentlyKickedTtlSeconds) It.RemoveCurrent();
	}
}

void UMNA_LobbyStateComponent::PruneOfflineDefaultPermissions_Authority()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (PlayerPermissions.Items.Num() == 0) return;

	const double ServerNow = GetServerWorldTimeSecondsSafe();
	bool bRemovedAny = false;
	for (int32 i = PlayerPermissions.Items.Num() - 1; i >= 0; --i)
	{
		const FMNA_PlayerPermissionRecord& Rec = PlayerPermissions.Items[i];
		if (!MNA_LobbyAuthority_Private::IsDefaultUnrestrictedMemberRecord(Rec, ServerNow)) continue;
		if (FindConnectedPlayerStateByStableId(Rec.StablePlayerId)) continue;
		if (HasPendingReconnectPawn(Rec.StablePlayerId)) continue;

		PlayerPermissions.Items.RemoveAt(i);
		bRemovedAny = true;
	}

	if (bRemovedAny)
	{
		PlayerPermissions.MarkArrayDirty();
		OwnerActor->ForceNetUpdate();
		OnRep_PlayerPermissions();
	}
}

void UMNA_LobbyStateComponent::NotifyHostBanRecordsChanged_Authority()
{
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	OnHostBanRecordsChanged_Authority.Broadcast(HostBanRecords);
	OnRep_HostBanRecords();
}

void UMNA_LobbyStateComponent::SetClientHostBanRecords_Local(const TArray<FMNA_HostBanRecord>& InBanRecords)
{
	const AActor* OwnerActor = GetOwner();
	if (OwnerActor && OwnerActor->HasAuthority()) return;

	HostBanRecords = InBanRecords;
	OnRep_HostBanRecords();
}

void UMNA_LobbyStateComponent::DisconnectKickedOrBannedPlayer_Authority(
	const FString& TargetStableId,
	const FText& KickReasonText)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const FString TrimmedTarget = TargetStableId.TrimStartAndEnd();
	if (TrimmedTarget.IsEmpty() || IsStableIdLobbyHost(TrimmedTarget) || IsStableIdProtectedServerHost(TrimmedTarget)) return;

	const double ServerNow = GetServerWorldTimeSecondsSafe();
	PruneExpiredRecentlyKickedOrBanned_Authority(ServerNow);
	if (RecentlyKickedOrBannedTimestamps.Num() >= MNA_LobbyAuthority_Private::MaxRecentlyKickedEntries)
	{
		FString OldestKey;
		double OldestTime = TNumericLimits<double>::Max();
		for (const TPair<FString, double>& Pair : RecentlyKickedOrBannedTimestamps)
		{
			if (Pair.Value < OldestTime)
			{
				OldestTime = Pair.Value;
				OldestKey = Pair.Key;
			}
		}
		if (!OldestKey.IsEmpty()) RecentlyKickedOrBannedTimestamps.Remove(OldestKey);
	}
	RecentlyKickedOrBannedTimestamps.Add(TrimmedTarget, ServerNow);

	ExpireDisconnectedPlayerPawn_Authority(TrimmedTarget, true);
	RemoveWorldPingBySender_Authority(TrimmedTarget);

	APlayerController* TargetPC = FindConnectedPlayerControllerByStableId(TrimmedTarget);
	APlayerState* TargetPS = FindConnectedPlayerStateByStableId(TrimmedTarget);
	const bool bIsLocalViewportController = TargetPC && (TargetPC->GetLocalPlayer() != nullptr);

	if (TargetPC) CleanupSpectatorCacheForController_Authority(TargetPC);
	ReassignSpectatorsWatchingStableId_Authority(TrimmedTarget, TargetPC);

	bool bKickedBySession = false;
	if (IsValid(TargetPC) && !bIsLocalViewportController)
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(TargetPC))
		{
			ChatCtrl->ClientNotifyKickedFromLobby(KickReasonText);
		}
		TargetPC->ClientReturnToMainMenuWithTextReason(KickReasonText);

		if (UWorld* World = GetWorld())
		{
			if (AGameModeBase* GM = World->GetAuthGameMode())
			{
				if (GM->GameSession) bKickedBySession = GM->GameSession->KickPlayer(TargetPC, KickReasonText);
			}
		}

		// Headless / standalone test safety ONLY when KickPlayer failed AND no real NetConnection exists
		if (!bKickedBySession && TargetPC->GetNetConnection() == nullptr && IsValid(TargetPC) && !TargetPC->IsActorBeingDestroyed())
		{
			APawn* OwnedPawn = TargetPC->GetPawn();
			TargetPC->UnPossess();
			if (IsValid(OwnedPawn) && !OwnedPawn->IsActorBeingDestroyed()) OwnedPawn->Destroy();
			TargetPC->Destroy();
		}
	}

	// Only force-remove PlayerState in headless/no-NetConnection fallback or when orphaned without a PC
	const bool bShouldForceDestroyPS = !bIsLocalViewportController &&
		IsValid(TargetPS) &&
		!TargetPS->IsActorBeingDestroyed() &&
		(!IsValid(TargetPC) || (!bKickedBySession && TargetPC->GetNetConnection() == nullptr));
	if (bShouldForceDestroyPS)
	{
		if (AGameStateBase* GS = Cast<AGameStateBase>(OwnerActor)) GS->RemovePlayerState(TargetPS);
		TargetPS->Destroy();
	}

	if (ActiveVoteSession.bIsActive)
	{
		ReconcileActiveVoteRoster_Authority(TargetPS, TrimmedTarget);
	}

	PruneOfflineDefaultPermissions_Authority();
	RefreshConnectedPlayersPermissions_Authority();
	EvaluateReadyStateChange_Authority();
	NotifyLobbyRosterUpdated();
}

void UMNA_LobbyStateComponent::LoadPersistedHostBansIfEnabled_Authority()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || bLoadedPersistedHostBans) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableSessionSavePersistence || !Config.bPersistHostBans) return;

	UMNA_SaveGameSubsystem* SaveSub = UMNA_SaveGameSubsystem::Get(this);
	if (!SaveSub) return;

	bLoadedPersistedHostBans = true;
	SaveSub->LoadHostAuthorityData();
	const TArray<FMNA_HostBanRecord>& PersistedBans = SaveSub->GetCachedHostBanRecords();
	if (PersistedBans.Num() == 0) return;

	bool bAddedAny = false;
	UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
	for (const FMNA_HostBanRecord& Entry : PersistedBans)
	{
		if (HostBanRecords.Num() >= MNA_LobbyAuthority_Private::MaxHostBanRecords) break;

		const FString TrimmedId = UMNA_IdentityLibrary::TruncateUtf16Safe(
			Entry.StablePlayerId.TrimStartAndEnd(),
			MNA_LobbyAuthority_Private::MaxStableIdLength);
		if (TrimmedId.IsEmpty() || IsStableIdLobbyHost(TrimmedId) || IsStableIdProtectedServerHost(TrimmedId)) continue;

		FMNA_HostBanRecord Sanitized = Entry;
		Sanitized.StablePlayerId = TrimmedId;
		Sanitized.Nickname = UMNA_IdentityLibrary::TruncateUtf16Safe(Entry.Nickname.TrimStartAndEnd(), MNA_LobbyAuthority_Private::MaxNicknameLength);
		Sanitized.Reason = UMNA_IdentityLibrary::TruncateUtf16Safe(Entry.Reason.TrimStartAndEnd(), MNA_LobbyAuthority_Private::MaxBanReasonLength);
		Sanitized.BannedByNickname = UMNA_IdentityLibrary::TruncateUtf16Safe(Entry.BannedByNickname.TrimStartAndEnd(), MNA_LobbyAuthority_Private::MaxNicknameLength);
		Sanitized.BannedUniqueNetId = UMNA_IdentityLibrary::TruncateUtf16Safe(Entry.BannedUniqueNetId.TrimStartAndEnd(), MNA_LobbyAuthority_Private::MaxStableIdLength);

		if (!IsPlayerBanned(TrimmedId))
		{
			HostBanRecords.Add(Sanitized);
			bAddedAny = true;
		}
		if (SessionSub)
		{
			SessionSub->BanFromCurrentSession(TrimmedId, Sanitized.Reason, false);
			if (!Sanitized.BannedUniqueNetId.IsEmpty() && Sanitized.BannedUniqueNetId != TrimmedId)
			{
				SessionSub->BanFromCurrentSession(Sanitized.BannedUniqueNetId, Sanitized.Reason, false);
			}
		}
	}

	if (bAddedAny) NotifyHostBanRecordsChanged_Authority();
}

void UMNA_LobbyStateComponent::PersistHostBansIfEnabled_Authority()
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableSessionSavePersistence || !Config.bPersistHostBans) return;

	if (UMNA_SaveGameSubsystem* SaveSub = UMNA_SaveGameSubsystem::Get(this))
	{
		SaveSub->SyncHostBanRecords(HostBanRecords, true);
	}
}

void UMNA_LobbyStateComponent::RefreshConnectedPlayersPermissions_Authority()
{
	AActor* OwnerActor = GetOwner();
	const AGameStateBase* GS = Cast<AGameStateBase>(OwnerActor);
	if (!OwnerActor || !OwnerActor->HasAuthority() || !GS) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	bool bModified = false;

	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->IsOnlyASpectator()) continue;

		const FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd();
		if (StableId.IsEmpty()) continue;

		FString Nickname;
		if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS))
		{
			Nickname = IdComp->GetVerifiedNickname();
		}
		if (Nickname.IsEmpty()) Nickname = PS->GetPlayerName();
		if (Nickname.IsEmpty()) Nickname = UMNA_IdentityLibrary::FormatShortStableId(StableId, 8);
		Nickname = UMNA_IdentityLibrary::TruncateUtf16Safe(Nickname.TrimStartAndEnd(), MNA_LobbyAuthority_Private::MaxNicknameLength);

		const bool bIsHost = IsPlayerLobbyHost(PS);
		int32 ExistingIndex = INDEX_NONE;
		for (int32 i = 0; i < PlayerPermissions.Items.Num(); ++i)
		{
			if (PlayerPermissions.Items[i].StablePlayerId == StableId)
			{
				ExistingIndex = i;
				break;
			}
		}

		if (ExistingIndex == INDEX_NONE)
		{
			if (PlayerPermissions.Items.Num() >= MNA_LobbyAuthority_Private::MaxPlayerPermissionRecords)
			{
				PruneOfflineDefaultPermissions_Authority();
			}
			if (PlayerPermissions.Items.Num() >= MNA_LobbyAuthority_Private::MaxPlayerPermissionRecords) continue;

			FMNA_PlayerPermissionRecord NewRecord;
			NewRecord.StablePlayerId = StableId;
			NewRecord.LastKnownNickname = Nickname;
			NewRecord.Role = bIsHost ? EMNA_PlayerPrivilegeRole::Host : EMNA_PlayerPrivilegeRole::Member;
			NewRecord.bCanSendChat = true;
			NewRecord.bCanPlaceWorldPing = true;
			NewRecord.bCanInitiateVote = true;
			NewRecord.bCanToggleReady = true;
			NewRecord.ChatMutedUntilServerTime = 0.0;
			ExistingIndex = PlayerPermissions.Items.Add(NewRecord);
			PlayerPermissions.MarkItemDirty(PlayerPermissions.Items[ExistingIndex]);
			bModified = true;
		}
		else
		{
			FMNA_PlayerPermissionRecord& Existing = PlayerPermissions.Items[ExistingIndex];
			bool bItemChanged = false;
			if (!Nickname.IsEmpty() && Existing.LastKnownNickname != Nickname)
			{
				Existing.LastKnownNickname = Nickname;
				bItemChanged = true;
			}

			if (bIsHost)
			{
				if (Existing.Role != EMNA_PlayerPrivilegeRole::Host ||
					!Existing.bCanSendChat ||
					!Existing.bCanPlaceWorldPing ||
					!Existing.bCanInitiateVote ||
					!Existing.bCanToggleReady ||
					Existing.ChatMutedUntilServerTime > 0.0)
				{
					Existing.Role = EMNA_PlayerPrivilegeRole::Host;
					Existing.bCanSendChat = true;
					Existing.bCanPlaceWorldPing = true;
					Existing.bCanInitiateVote = true;
					Existing.bCanToggleReady = true;
					Existing.ChatMutedUntilServerTime = 0.0;
					bItemChanged = true;
				}
			}
			else if (Existing.Role == EMNA_PlayerPrivilegeRole::Host)
			{
				Existing.Role = EMNA_PlayerPrivilegeRole::Member;
				bItemChanged = true;
			}
			else if (Existing.Role == EMNA_PlayerPrivilegeRole::Moderator && !Config.bAllowModeratorRole)
			{
				Existing.Role = EMNA_PlayerPrivilegeRole::Member;
				bItemChanged = true;
			}

			if (bItemChanged)
			{
				PlayerPermissions.MarkItemDirty(Existing);
				bModified = true;
			}
		}

		if (ExistingIndex != INDEX_NONE)
		{
			if (UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS))
			{
				LobbyComp->SetPrivilegeRole_Authority(PlayerPermissions.Items[ExistingIndex].Role);
			}
		}
	}

	if (bModified)
	{
		OwnerActor->ForceNetUpdate();
		OnRep_PlayerPermissions();
	}
}

FMNA_PlayerPermissionRecord UMNA_LobbyStateComponent::GetEffectivePlayerPermission(const FString& StablePlayerId) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	FMNA_PlayerPermissionRecord Result;
	Result.StablePlayerId = Trimmed;
	if (Trimmed.IsEmpty()) return Result;

	for (const FMNA_PlayerPermissionRecord& Record : PlayerPermissions.Items)
	{
		if (Record.StablePlayerId == Trimmed)
		{
			Result = Record;
			break;
		}
	}

	if (Result.LastKnownNickname.IsEmpty())
	{
		if (const APlayerState* PS = FindConnectedPlayerStateByStableId(Trimmed))
		{
			if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS))
			{
				Result.LastKnownNickname = IdComp->GetVerifiedNickname();
			}
			if (Result.LastKnownNickname.IsEmpty()) Result.LastKnownNickname = PS->GetPlayerName();
		}
	}

	if (IsStableIdLobbyHost(Trimmed))
	{
		Result.Role = EMNA_PlayerPrivilegeRole::Host;
		Result.bCanSendChat = true;
		Result.bCanPlaceWorldPing = true;
		Result.bCanInitiateVote = true;
		Result.bCanToggleReady = true;
		Result.ChatMutedUntilServerTime = 0.0;
		return Result;
	}

	if (!MNA_LobbyAuthority_Private::IsValidPrivilegeRole(Result.Role) || Result.Role == EMNA_PlayerPrivilegeRole::Host)
	{
		Result.Role = EMNA_PlayerPrivilegeRole::Member;
	}
	else if (Result.Role == EMNA_PlayerPrivilegeRole::Moderator && !UMNA_DeveloperSettings::GetActiveConfig().bAllowModeratorRole)
	{
		Result.Role = EMNA_PlayerPrivilegeRole::Member;
	}
	return Result;
}

bool UMNA_LobbyStateComponent::CanPlayerSendChat(const FString& StablePlayerId, float& OutRemainingMuteSeconds) const
{
	OutRemainingMuteSeconds = 0.0f;
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	// Fail-Closed: empty player ID is never permitted
	if (Trimmed.IsEmpty()) return false;
	if (IsStableIdLobbyHost(Trimmed)) return true;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableHostAuthority) return true;

	const FMNA_PlayerPermissionRecord Perm = GetEffectivePlayerPermission(Trimmed);
	const double CurrentTime = GetServerWorldTimeSecondsSafe();
	if (FMath::IsFinite(Perm.ChatMutedUntilServerTime) && Perm.ChatMutedUntilServerTime > CurrentTime)
	{
		OutRemainingMuteSeconds = static_cast<float>(Perm.ChatMutedUntilServerTime - CurrentTime);
		return false;
	}
	return Perm.bCanSendChat;
}

bool UMNA_LobbyStateComponent::CanPlayerPlaceWorldPing(const FString& StablePlayerId) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	// Fail-Closed: empty player ID is never permitted
	if (Trimmed.IsEmpty()) return false;
	if (IsStableIdLobbyHost(Trimmed)) return true;
	if (!RoomBaseSettings.bAllowWorldPing) return false;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableHostAuthority) return true;
	return GetEffectivePlayerPermission(Trimmed).bCanPlaceWorldPing;
}

bool UMNA_LobbyStateComponent::CanPlayerInitiateVote(const FString& StablePlayerId) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	// Fail-Closed: empty ID is rejected and no "SYSTEM" string backdoor exists
	if (Trimmed.IsEmpty()) return false;
	if (IsStableIdLobbyHost(Trimmed)) return true;
	if (!RoomBaseSettings.bAllowNonHostStartVote) return false;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableHostAuthority) return true;
	return GetEffectivePlayerPermission(Trimmed).bCanInitiateVote;
}

bool UMNA_LobbyStateComponent::CanPlayerToggleReady(const FString& StablePlayerId) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;
	if (IsStableIdLobbyHost(Trimmed)) return true;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableHostAuthority) return true;
	return GetEffectivePlayerPermission(Trimmed).bCanToggleReady;
}

bool UMNA_LobbyStateComponent::IsPlayerBanned(const FString& StablePlayerId, FString* OutReason) const
{
	if (OutReason) OutReason->Reset();
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;
	if (IsStableIdLobbyHost(Trimmed) || IsStableIdProtectedServerHost(Trimmed)) return false;

	for (const FMNA_HostBanRecord& Entry : HostBanRecords)
	{
		const bool bMatchesStableId = (Entry.StablePlayerId == Trimmed);
		const bool bMatchesUniqueId = !Entry.BannedUniqueNetId.IsEmpty() && (Entry.BannedUniqueNetId == Trimmed);
		if (bMatchesStableId || bMatchesUniqueId)
		{
			if (OutReason) *OutReason = Entry.Reason;
			return true;
		}
	}
	return false;
}

bool UMNA_LobbyStateComponent::K2_IsPlayerBanned(const FString& StablePlayerId, FString& OutReason) const
{
	return IsPlayerBanned(StablePlayerId, &OutReason);
}

bool UMNA_LobbyStateComponent::HasControllerManagePrivilege(const AController* Controller, bool bRequireStrictHost) const
{
	if (!IsValid(Controller)) return false;
	if (HasControllerHostPrivilege(Controller)) return true;
	if (bRequireStrictHost) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableHostAuthority || !Config.bAllowModeratorRole) return false;

	const FString CallerId = UMNA_IdentityLibrary::ResolvePlayerStableId(Controller).TrimStartAndEnd();
	if (CallerId.IsEmpty()) return false;
	return GetEffectivePlayerPermission(CallerId).Role == EMNA_PlayerPrivilegeRole::Moderator;
}

bool UMNA_LobbyStateComponent::HostKickPlayer_Authority(
	AController* RequestingController,
	const FString& TargetStableId,
	const FString& Reason)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableHostAuthority) return false;
	if (!HasControllerManagePrivilege(RequestingController, false)) return false;

	const FString TrimmedTarget = TargetStableId.TrimStartAndEnd();
	if (TrimmedTarget.IsEmpty()) return false;
	if (IsStableIdLobbyHost(TrimmedTarget) || IsStableIdProtectedServerHost(TrimmedTarget)) return false;

	const FString CallerStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(RequestingController).TrimStartAndEnd();
	if (!CallerStableId.IsEmpty() && CallerStableId == TrimmedTarget) return false;

	const bool bCallerIsStrictHost = HasControllerHostPrivilege(RequestingController);
	const FMNA_PlayerPermissionRecord TargetPerm = GetEffectivePlayerPermission(TrimmedTarget);
	if (!bCallerIsStrictHost && TargetPerm.Role == EMNA_PlayerPrivilegeRole::Moderator) return false;

	const APlayerState* ExistingTargetPS = FindConnectedPlayerStateByStableId(TrimmedTarget);
	const APlayerController* ExistingTargetPC = FindConnectedPlayerControllerByStableId(TrimmedTarget);
	const bool bHasGraceRecord = HasPendingReconnectPawn(TrimmedTarget);
	if (!ExistingTargetPS && !ExistingTargetPC && !bHasGraceRecord) return false;

	const FString TargetNickname = !TargetPerm.LastKnownNickname.IsEmpty()
		? TargetPerm.LastKnownNickname
		: UMNA_IdentityLibrary::FormatShortStableId(TrimmedTarget, 8);
	const FString SafeReason = UMNA_IdentityLibrary::TruncateUtf16Safe(Reason.TrimStartAndEnd(), MNA_LobbyAuthority_Private::MaxBanReasonLength);
	const FString EffectiveReason = SafeReason.IsEmpty() ? TEXT("已被房主移出房间") : SafeReason;

	DisconnectKickedOrBannedPlayer_Authority(TrimmedTarget, FText::FromString(EffectiveReason));

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("[房间管理] 玩家 %s 已被移出房间（原因：%s）。"), *TargetNickname, *EffectiveReason),
			true);
	}
	return true;
}

bool UMNA_LobbyStateComponent::HostBanPlayer_Authority(
	AController* RequestingController,
	const FString& TargetStableId,
	const FString& TargetNickname,
	const FString& Reason)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableHostAuthority) return false;
	// Persistent blacklist write is restricted strictly to the room Host (blocks Moderator tampering)
	if (!HasControllerManagePrivilege(RequestingController, true)) return false;

	const FString TrimmedTarget = UMNA_IdentityLibrary::TruncateUtf16Safe(
		TargetStableId.TrimStartAndEnd(),
		MNA_LobbyAuthority_Private::MaxStableIdLength);
	if (TrimmedTarget.IsEmpty()) return false;
	if (IsStableIdLobbyHost(TrimmedTarget) || IsStableIdProtectedServerHost(TrimmedTarget)) return false;

	const FString CallerStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(RequestingController).TrimStartAndEnd();
	if (!CallerStableId.IsEmpty() && CallerStableId == TrimmedTarget) return false;

	// Capture target UniqueNetId BEFORE kicking so ban also blocks platform UniqueNetId reconnect evasion
	FString LinkedUniqueNetId;
	if (const APlayerState* TargetPS = FindConnectedPlayerStateByStableId(TrimmedTarget))
	{
		if (TargetPS->GetUniqueId().IsValid())
		{
			LinkedUniqueNetId = UMNA_IdentityLibrary::TruncateUtf16Safe(
				TargetPS->GetUniqueId()->ToString().TrimStartAndEnd(),
				MNA_LobbyAuthority_Private::MaxStableIdLength);
		}
	}

	const FMNA_PlayerPermissionRecord TargetPerm = GetEffectivePlayerPermission(TrimmedTarget);
	FString EffectiveNickname = UMNA_IdentityLibrary::TruncateUtf16Safe(TargetNickname.TrimStartAndEnd(), MNA_LobbyAuthority_Private::MaxNicknameLength);
	if (EffectiveNickname.IsEmpty()) EffectiveNickname = TargetPerm.LastKnownNickname;
	if (EffectiveNickname.IsEmpty()) EffectiveNickname = UMNA_IdentityLibrary::FormatShortStableId(TrimmedTarget, 8);

	FString CallerNick = TEXT("房主");
	if (RequestingController && RequestingController->PlayerState)
	{
		CallerNick = RequestingController->PlayerState->GetPlayerName();
		if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(RequestingController))
		{
			if (!IdComp->GetVerifiedNickname().IsEmpty()) CallerNick = IdComp->GetVerifiedNickname();
		}
	}
	CallerNick = UMNA_IdentityLibrary::TruncateUtf16Safe(CallerNick.TrimStartAndEnd(), MNA_LobbyAuthority_Private::MaxNicknameLength);

	const FString SafeReason = UMNA_IdentityLibrary::TruncateUtf16Safe(Reason.TrimStartAndEnd(), MNA_LobbyAuthority_Private::MaxBanReasonLength);
	const FString EffectiveReason = SafeReason.IsEmpty() ? TEXT("违反房间规则，已被拉黑封禁") : SafeReason;

	FMNA_HostBanRecord BanRecord;
	BanRecord.StablePlayerId = TrimmedTarget;
	BanRecord.Nickname = EffectiveNickname;
	BanRecord.Reason = EffectiveReason;
	BanRecord.BannedByNickname = CallerNick;
	BanRecord.BanTimestampUtc = FDateTime::UtcNow().ToIso8601();
	BanRecord.BannedUniqueNetId = LinkedUniqueNetId;

	bool bUpdatedExisting = false;
	for (FMNA_HostBanRecord& Existing : HostBanRecords)
	{
		if (Existing.StablePlayerId == TrimmedTarget)
		{
			if (BanRecord.BannedUniqueNetId.IsEmpty()) BanRecord.BannedUniqueNetId = Existing.BannedUniqueNetId;
			Existing = BanRecord;
			bUpdatedExisting = true;
			break;
		}
	}
	if (!bUpdatedExisting)
	{
		if (HostBanRecords.Num() >= MNA_LobbyAuthority_Private::MaxHostBanRecords)
		{
			HostBanRecords.RemoveAt(0);
		}
		HostBanRecords.Add(BanRecord);
	}

	if (UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this))
	{
		SessionSub->BanFromCurrentSession(TrimmedTarget, EffectiveReason, false);
		if (!BanRecord.BannedUniqueNetId.IsEmpty() && BanRecord.BannedUniqueNetId != TrimmedTarget)
		{
			SessionSub->BanFromCurrentSession(BanRecord.BannedUniqueNetId, EffectiveReason, false);
		}
		SessionSub->RecordPlayerKnownNickname(TrimmedTarget, EffectiveNickname);
	}

	PersistHostBansIfEnabled_Authority();
	DisconnectKickedOrBannedPlayer_Authority(TrimmedTarget, FText::FromString(FString::Printf(TEXT("你已被拉黑封禁：%s"), *EffectiveReason)));
	NotifyHostBanRecordsChanged_Authority();

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("[黑名单封禁] 玩家 %s 已被加入房间黑名单并移出（原因：%s）。"), *EffectiveNickname, *EffectiveReason),
			true);
	}
	return true;
}

bool UMNA_LobbyStateComponent::HostUnbanPlayer_Authority(
	AController* RequestingController,
	const FString& TargetStableId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableHostAuthority) return false;
	// Persistent blacklist removal is restricted strictly to the room Host
	if (!HasControllerManagePrivilege(RequestingController, true)) return false;

	const FString TrimmedTarget = TargetStableId.TrimStartAndEnd();
	if (TrimmedTarget.IsEmpty()) return false;

	FString UnbannedNickname = UMNA_IdentityLibrary::FormatShortStableId(TrimmedTarget, 8);
	TArray<FString> LinkedUniqueIdsToUnban;
	int32 RemovedCount = 0;
	for (int32 i = HostBanRecords.Num() - 1; i >= 0; --i)
	{
		const bool bMatchStable = (HostBanRecords[i].StablePlayerId == TrimmedTarget);
		const bool bMatchUnique = !HostBanRecords[i].BannedUniqueNetId.IsEmpty() && (HostBanRecords[i].BannedUniqueNetId == TrimmedTarget);
		if (bMatchStable || bMatchUnique)
		{
			if (!HostBanRecords[i].Nickname.IsEmpty()) UnbannedNickname = HostBanRecords[i].Nickname;
			if (!HostBanRecords[i].BannedUniqueNetId.IsEmpty()) LinkedUniqueIdsToUnban.AddUnique(HostBanRecords[i].BannedUniqueNetId);
			if (!HostBanRecords[i].StablePlayerId.IsEmpty()) LinkedUniqueIdsToUnban.AddUnique(HostBanRecords[i].StablePlayerId);
			HostBanRecords.RemoveAt(i);
			++RemovedCount;
		}
	}

	RecentlyKickedOrBannedTimestamps.Remove(TrimmedTarget);

	bool bRemovedFromSessionBan = false;
	if (UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this))
	{
		bRemovedFromSessionBan = SessionSub->IsPlayerBannedFromSession(TrimmedTarget);
		SessionSub->UnbanFromCurrentSession(TrimmedTarget);
		for (const FString& LinkedId : LinkedUniqueIdsToUnban)
		{
			if (SessionSub->IsPlayerBannedFromSession(LinkedId)) bRemovedFromSessionBan = true;
			SessionSub->UnbanFromCurrentSession(LinkedId);
		}
	}

	bool bRemovedFromSave = false;
	if (Config.bEnableSessionSavePersistence && Config.bPersistHostBans)
	{
		if (UMNA_SaveGameSubsystem* SaveSub = UMNA_SaveGameSubsystem::Get(this))
		{
			bRemovedFromSave = SaveSub->RemoveHostBanRecord(TrimmedTarget, true);
		}
	}

	if (RemovedCount <= 0 && !bRemovedFromSave && !bRemovedFromSessionBan) return false;

	NotifyHostBanRecordsChanged_Authority();

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("[解除封禁] 已将玩家 %s 移出房间黑名单，允许其重新加入。"), *UnbannedNickname),
			false);
	}
	return true;
}

bool UMNA_LobbyStateComponent::HostSetPlayerPermissions_Authority(
	AController* RequestingController,
	const FMNA_PlayerPermissionRecord& UpdatedRecord)
{
	return ApplyPlayerPermissionsInternal_Authority(RequestingController, UpdatedRecord, false);
}

bool UMNA_LobbyStateComponent::ApplyPlayerPermissionsInternal_Authority(
	AController* RequestingController,
	const FMNA_PlayerPermissionRecord& UpdatedRecord,
	bool bAllowModifyMuteTimestamp)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableHostAuthority) return false;
	if (!HasControllerManagePrivilege(RequestingController, false)) return false;

	const FString TrimmedTarget = UMNA_IdentityLibrary::TruncateUtf16Safe(
		UpdatedRecord.StablePlayerId.TrimStartAndEnd(),
		MNA_LobbyAuthority_Private::MaxStableIdLength);
	if (TrimmedTarget.IsEmpty()) return false;
	if (IsStableIdLobbyHost(TrimmedTarget) || IsStableIdProtectedServerHost(TrimmedTarget)) return false;
	if (!FMath::IsFinite(UpdatedRecord.ChatMutedUntilServerTime)) return false;

	const bool bCallerIsStrictHost = HasControllerHostPrivilege(RequestingController);
	const FString CallerStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(RequestingController).TrimStartAndEnd();
	const FMNA_PlayerPermissionRecord ExistingPerm = GetEffectivePlayerPermission(TrimmedTarget);

	if (!bCallerIsStrictHost)
	{
		if (!CallerStableId.IsEmpty() && CallerStableId == TrimmedTarget) return false;
		if (ExistingPerm.Role == EMNA_PlayerPrivilegeRole::Moderator) return false;
		if (UpdatedRecord.Role == EMNA_PlayerPrivilegeRole::Moderator || UpdatedRecord.Role == EMNA_PlayerPrivilegeRole::Host) return false;
	}

	FMNA_PlayerPermissionRecord Sanitized;
	Sanitized.StablePlayerId = TrimmedTarget;
	Sanitized.LastKnownNickname = UMNA_IdentityLibrary::TruncateUtf16Safe(
		UpdatedRecord.LastKnownNickname.TrimStartAndEnd(),
		MNA_LobbyAuthority_Private::MaxNicknameLength);
	if (Sanitized.LastKnownNickname.IsEmpty()) Sanitized.LastKnownNickname = ExistingPerm.LastKnownNickname;

	Sanitized.Role = MNA_LobbyAuthority_Private::IsValidPrivilegeRole(UpdatedRecord.Role)
		? UpdatedRecord.Role
		: EMNA_PlayerPrivilegeRole::Member;
	if (Sanitized.Role == EMNA_PlayerPrivilegeRole::Host) Sanitized.Role = EMNA_PlayerPrivilegeRole::Member;
	if (Sanitized.Role == EMNA_PlayerPrivilegeRole::Moderator && !Config.bAllowModeratorRole) Sanitized.Role = EMNA_PlayerPrivilegeRole::Member;

	Sanitized.bCanSendChat = UpdatedRecord.bCanSendChat;
	Sanitized.bCanPlaceWorldPing = UpdatedRecord.bCanPlaceWorldPing;
	Sanitized.bCanInitiateVote = UpdatedRecord.bCanInitiateVote;
	Sanitized.bCanToggleReady = UpdatedRecord.bCanToggleReady;

	const double ServerNow = GetServerWorldTimeSecondsSafe();
	if (bAllowModifyMuteTimestamp)
	{
		if (UpdatedRecord.ChatMutedUntilServerTime <= 0.0)
		{
			Sanitized.ChatMutedUntilServerTime = 0.0;
		}
		else
		{
			const double MaxAllowedUntil = ServerNow + MNA_LobbyAuthority_Private::MaxMuteDurationSeconds;
			Sanitized.ChatMutedUntilServerTime = FMath::Clamp(UpdatedRecord.ChatMutedUntilServerTime, 0.0, MaxAllowedUntil);
		}
	}
	else
	{
		// External callers may only clear an active mute (<= 0) or preserve existing clamped timestamp; never inject arbitrary timestamps
		if (UpdatedRecord.ChatMutedUntilServerTime <= 0.0)
		{
			Sanitized.ChatMutedUntilServerTime = 0.0;
		}
		else
		{
			const double ExistingSafe = FMath::IsFinite(ExistingPerm.ChatMutedUntilServerTime) ? ExistingPerm.ChatMutedUntilServerTime : 0.0;
			Sanitized.ChatMutedUntilServerTime = FMath::Clamp(ExistingSafe, 0.0, ServerNow + MNA_LobbyAuthority_Private::MaxMuteDurationSeconds);
		}
	}

	if (!Sanitized.bCanSendChat || !Sanitized.bCanPlaceWorldPing || !Sanitized.bCanInitiateVote || !Sanitized.bCanToggleReady)
	{
		if (Sanitized.Role == EMNA_PlayerPrivilegeRole::Member) Sanitized.Role = EMNA_PlayerPrivilegeRole::Restricted;
	}
	else if (Sanitized.Role == EMNA_PlayerPrivilegeRole::Restricted)
	{
		Sanitized.Role = EMNA_PlayerPrivilegeRole::Member;
	}

	bool bFound = false;
	for (FMNA_PlayerPermissionRecord& Entry : PlayerPermissions.Items)
	{
		if (Entry.StablePlayerId == TrimmedTarget)
		{
			Entry.CopyPayloadFrom(Sanitized);
			PlayerPermissions.MarkItemDirty(Entry);
			bFound = true;
			break;
		}
	}
	if (!bFound)
	{
		if (PlayerPermissions.Items.Num() >= MNA_LobbyAuthority_Private::MaxPlayerPermissionRecords)
		{
			PruneOfflineDefaultPermissions_Authority();
		}
		if (PlayerPermissions.Items.Num() >= MNA_LobbyAuthority_Private::MaxPlayerPermissionRecords) return false;

		const int32 AddedIdx = PlayerPermissions.Items.Add(Sanitized);
		PlayerPermissions.MarkItemDirty(PlayerPermissions.Items[AddedIdx]);
	}

	if (APlayerState* TargetPS = FindConnectedPlayerStateByStableId(TrimmedTarget))
	{
		if (UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(TargetPS))
		{
			LobbyComp->SetPrivilegeRole_Authority(Sanitized.Role);
		}
	}

	if (!Sanitized.bCanPlaceWorldPing)
	{
		RemoveWorldPingBySender_Authority(TrimmedTarget);
	}

	OwnerActor->ForceNetUpdate();
	OnRep_PlayerPermissions();
	return true;
}

bool UMNA_LobbyStateComponent::HostMutePlayerChat_Authority(
	AController* RequestingController,
	const FString& TargetStableId,
	float DurationSeconds)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;
	if (!FMath::IsFinite(DurationSeconds)) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableHostAuthority) return false;
	if (!HasControllerManagePrivilege(RequestingController, false)) return false;

	const FString TrimmedTarget = TargetStableId.TrimStartAndEnd();
	if (TrimmedTarget.IsEmpty()) return false;
	if (IsStableIdLobbyHost(TrimmedTarget) || IsStableIdProtectedServerHost(TrimmedTarget)) return false;

	const bool bCallerIsStrictHost = HasControllerHostPrivilege(RequestingController);
	const FString CallerStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(RequestingController).TrimStartAndEnd();
	FMNA_PlayerPermissionRecord TargetPerm = GetEffectivePlayerPermission(TrimmedTarget);

	if (!bCallerIsStrictHost)
	{
		if (!CallerStableId.IsEmpty() && CallerStableId == TrimmedTarget) return false;
		if (TargetPerm.Role == EMNA_PlayerPrivilegeRole::Moderator) return false;
	}

	const double CurrentTime = GetServerWorldTimeSecondsSafe();
	if (DurationSeconds <= 0.0f)
	{
		TargetPerm.bCanSendChat = true;
		TargetPerm.ChatMutedUntilServerTime = 0.0;
	}
	else
	{
		const double ClampedDuration = FMath::Clamp(static_cast<double>(DurationSeconds), 1.0, MNA_LobbyAuthority_Private::MaxMuteDurationSeconds);
		TargetPerm.ChatMutedUntilServerTime = CurrentTime + ClampedDuration;
	}

	const bool bApplied = ApplyPlayerPermissionsInternal_Authority(RequestingController, TargetPerm, true);
	if (bApplied)
	{
		if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
		{
			const FString DisplayNick = TargetPerm.LastKnownNickname.IsEmpty()
				? UMNA_IdentityLibrary::FormatShortStableId(TrimmedTarget, 8)
				: TargetPerm.LastKnownNickname;
			if (DurationSeconds <= 0.0f)
			{
				ChatState->SendSystemAnnouncement_Authority(
					FString::Printf(TEXT("[房间管理] 已解除玩家 %s 的聊天禁言。"), *DisplayNick),
					false);
			}
			else
			{
				ChatState->SendSystemAnnouncement_Authority(
					FString::Printf(TEXT("[房间管理] 玩家 %s 已被禁言 %.0f 秒。"), *DisplayNick, FMath::Clamp(DurationSeconds, 1.0f, 86400.0f)),
					false);
			}
		}
	}
	return bApplied;
}

bool UMNA_LobbyStateComponent::HostUpdateRoomBaseSettings_Authority(
	AController* RequestingController,
	const FMNA_RoomBaseSettings& NewSettings)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;
	if (!FMath::IsFinite(NewSettings.ChatSlowModeSeconds) || !FMath::IsFinite(NewSettings.ReconnectGraceSeconds)) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableHostAuthority) return false;

	const bool bRequireStrictHost = Config.bRestrictSettingsChangesToHost || !Config.bAllowModeratorRole;
	if (!HasControllerManagePrivilege(RequestingController, bRequireStrictHost)) return false;

	FMNA_RoomBaseSettings Sanitized = NewSettings;
	Sanitized.RoomName = UMNA_IdentityLibrary::TruncateUtf16Safe(
		Sanitized.RoomName.TrimStartAndEnd(),
		MNA_LobbyAuthority_Private::MaxRoomNameLength);
	if (Sanitized.RoomName.IsEmpty()) Sanitized.RoomName = TEXT("MultiNetArch 联机房间");
	Sanitized.MaxPlayers = FMath::Clamp(Sanitized.MaxPlayers, 1, 64);
	Sanitized.ChatSlowModeSeconds = FMath::Clamp(Sanitized.ChatSlowModeSeconds, 0.0f, 60.0f);
	Sanitized.ReadyCountdownSeconds = FMath::Clamp(Sanitized.ReadyCountdownSeconds, 0, 30);
	Sanitized.ReconnectGraceSeconds = FMath::Clamp(Sanitized.ReconnectGraceSeconds, 0.0f, 600.0f);

	bRoomBaseSettingsCustomized = true;
	RoomBaseSettings = Sanitized;

	const bool bNameChanged = (RoomDisplayName != Sanitized.RoomName);
	RoomDisplayName = Sanitized.RoomName;

	if (UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this))
	{
		SessionSub->SetLobbyMaxPlayers(Sanitized.MaxPlayers);
	}

	if (!Sanitized.bAllowWorldPing) ClearAllWorldPings_Authority();

	OwnerActor->ForceNetUpdate();
	if (bNameChanged) OnRep_RoomDisplayName();
	OnRep_RoomBaseSettings();

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("[房间设置已更新] 房间名：「%s」 | 人数上限：%d | %s | 慢速发言：%.0f秒"),
				*Sanitized.RoomName,
				Sanitized.MaxPlayers,
				Sanitized.bRoomLocked ? TEXT("已锁房") : TEXT("开放加入"),
				Sanitized.ChatSlowModeSeconds),
			false);
	}
	return true;
}
