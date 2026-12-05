// Copyright Cooker Team. All Rights Reserved.

#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Subsystems/MNA_IdentitySubsystem.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Subsystems/MNA_SaveGameSubsystem.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Controller.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/PlatformTime.h"
#include "Misc/PackageName.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Net/UnrealNetwork.h"

namespace MNA_LobbyCore_Private
{
	constexpr int32 MaxServerChatModerationEntries = 256;
	constexpr int32 MaxRecentMessagesPerModerationRecord = 32;
	constexpr int32 MaxRecentTimestampsPerModerationRecord = 64;
}

// --- FastArray Replication Bridge Callbacks ---

void FMNA_WorldPingArray::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters)
{
	if (IsValid(OwningLobbyComponent)) OwningLobbyComponent->HandleFastArrayWorldPingsReplicated();
}

void FMNA_DisconnectedPawnArray::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters)
{
	if (IsValid(OwningLobbyComponent)) OwningLobbyComponent->HandleFastArrayDisconnectedRecordsReplicated();
}

void FMNA_PlayerPermissionArray::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters)
{
	if (IsValid(OwningLobbyComponent)) OwningLobbyComponent->HandleFastArrayPlayerPermissionsReplicated();
}

// --- Core Lifecycle & Accessors ---

UMNA_LobbyStateComponent::UMNA_LobbyStateComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
	SetIsReplicatedByDefault(true);
	BindFastArrayOwners();
}

void UMNA_LobbyStateComponent::BindFastArrayOwners()
{
	ActiveWorldPings.OwningLobbyComponent = this;
	ActiveDisconnectedRecords.OwningLobbyComponent = this;
	PlayerPermissions.OwningLobbyComponent = this;
}

void UMNA_LobbyStateComponent::UpdateComponentTickState()
{
	const UWorld* World = GetWorld();
	const AActor* OwnerActor = GetOwner();
	const bool bHasAuthority = (OwnerActor != nullptr) && OwnerActor->HasAuthority();
	const bool bNeedsVisualPingTick = (!World || World->GetNetMode() != NM_DedicatedServer) &&
		(ActiveWorldPings.Items.Num() > 0 || SpawnedWorldPingActors.Num() > 0);
	const bool bNeedsAuthorityMonitorTick = bHasAuthority &&
		(ActiveVoteSession.bIsActive || ActiveDisconnectedRecords.Items.Num() > 0);

	const bool bShouldTick = bNeedsVisualPingTick || bNeedsAuthorityMonitorTick;
	if (IsComponentTickEnabled() != bShouldTick)
	{
		SetComponentTickEnabled(bShouldTick);
	}
}

UMNA_LobbyStateComponent* UMNA_LobbyStateComponent::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	if (const AGameStateBase* DirectGS = Cast<AGameStateBase>(WorldContextObject)) return DirectGS->FindComponentByClass<UMNA_LobbyStateComponent>();
	const UWorld* World = WorldContextObject->GetWorld();
	if (!World || !World->GetGameState()) return nullptr;
	return World->GetGameState()->FindComponentByClass<UMNA_LobbyStateComponent>();
}

double UMNA_LobbyStateComponent::GetServerWorldTimeSecondsSafe() const
{
	if (const AGameStateBase* DirectGS = Cast<AGameStateBase>(GetOwner()))
	{
		if (DirectGS->GetWorld()) return DirectGS->GetServerWorldTimeSeconds();
	}
	if (const UWorld* World = GetWorld())
	{
		if (const AGameStateBase* GS = World->GetGameState()) return GS->GetServerWorldTimeSeconds();
		return World->GetTimeSeconds();
	}
	return 0.0;
}

bool UMNA_LobbyStateComponent::IsWorldInLobbyMap(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return false;
	const FString CurrentLevelName = UGameplayStatics::GetCurrentLevelName(WorldContextObject, true);
	if (CurrentLevelName.IsEmpty()) return false;

	const FString ConfiguredLobbyPath = UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMapPath.TrimStartAndEnd();
	if (!ConfiguredLobbyPath.IsEmpty())
	{
		const FString ConfiguredShortName = FPackageName::GetShortName(ConfiguredLobbyPath);
		return !ConfiguredShortName.IsEmpty() && CurrentLevelName.Equals(ConfiguredShortName, ESearchCase::IgnoreCase);
	}

	return CurrentLevelName.Contains(TEXT("Lobby"), ESearchCase::IgnoreCase);
}

bool UMNA_LobbyStateComponent::HandleGameModePreLogin(
	const UObject* WorldContextObject,
	const FString& Options,
	const FString& Address,
	const FUniqueNetIdRepl& UniqueId,
	FString& InOutErrorMessage)
{
	if (!InOutErrorMessage.IsEmpty()) return false;

	const FString IncomingId = UniqueId.IsValid() ? UniqueId->ToString().TrimStartAndEnd() : FString();
	const FString RawOptionStableId = UGameplayStatics::ParseOption(Options, TEXT("StableId")).TrimStartAndEnd();
	const FString RawOptionToken = UGameplayStatics::ParseOption(Options, TEXT("MNAToken")).TrimStartAndEnd();

	const UMNA_SessionSubsystem* SessionSubsystem = UMNA_SessionSubsystem::Get(WorldContextObject);
	const bool bOptionTokenVerified = SessionSubsystem != nullptr &&
		!RawOptionStableId.IsEmpty() &&
		!RawOptionToken.IsEmpty() &&
		SessionSubsystem->VerifyReconnectToken_Authority(RawOptionStableId, RawOptionToken);
	const FString VerifiedOptionStableId = bOptionTokenVerified ? RawOptionStableId : FString();

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(WorldContextObject);
	const UMNA_SaveGameSubsystem* SaveSubsystem = UMNA_SaveGameSubsystem::Get(WorldContextObject);

	if (Config.bEnableHostAuthority || Config.bEnableSessionBanEnforcement)
	{
		auto CheckBannedId = [&](const FString& CandidateId, FString& OutBanReason) -> bool
		{
			if (CandidateId.IsEmpty()) return false;
			if (LobbyState && LobbyState->IsPlayerBanned(CandidateId, &OutBanReason)) return true;
			if (SaveSubsystem && Config.bEnableSessionSavePersistence && Config.bPersistHostBans && SaveSubsystem->IsPlayerBanned(CandidateId, &OutBanReason)) return true;
			return false;
		};

		FString BanReason;
		if (CheckBannedId(IncomingId, BanReason) || CheckBannedId(RawOptionStableId, BanReason))
		{
			InOutErrorMessage = BanReason.IsEmpty()
				? TEXT("你已被房主拉黑封禁，无法加入此房间。")
				: FString::Printf(TEXT("你已被房主拉黑封禁：%s"), *BanReason);
			return false;
		}
	}

	if (LobbyState)
	{
		const FString CurrentHostId = LobbyState->GetHostStableId();
		const bool bIsVerifiedHost = !CurrentHostId.IsEmpty() &&
			((!IncomingId.IsEmpty() && IncomingId == CurrentHostId) || (!VerifiedOptionStableId.IsEmpty() && VerifiedOptionStableId == CurrentHostId));
		const bool bHasGraceSlot = (!IncomingId.IsEmpty() && LobbyState->HasPendingReconnectPawn(IncomingId)) ||
			(!VerifiedOptionStableId.IsEmpty() && LobbyState->HasPendingReconnectPawn(VerifiedOptionStableId));
		const bool bExemptFromLockAndCap = bIsVerifiedHost || bHasGraceSlot;

		const FMNA_RoomBaseSettings& RoomSettings = LobbyState->GetRoomBaseSettings();
		if (!bExemptFromLockAndCap && RoomSettings.bRoomLocked)
		{
			InOutErrorMessage = TEXT("房间已被房主锁定，禁止新玩家加入。");
			return false;
		}

		if (!bExemptFromLockAndCap)
		{
			TSet<FString> CountedSlotIds;
			int32 OccupiedPlayerCount = 0;
			if (const AGameStateBase* GS = Cast<AGameStateBase>(LobbyState->GetOwner()))
			{
				for (const APlayerState* PS : GS->PlayerArray)
				{
					if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->IsOnlyASpectator()) continue;
					const FString ExistingId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd();
					if ((!IncomingId.IsEmpty() && ExistingId == IncomingId) || (!VerifiedOptionStableId.IsEmpty() && ExistingId == VerifiedOptionStableId)) continue;
					if (!ExistingId.IsEmpty()) CountedSlotIds.Add(ExistingId);
					++OccupiedPlayerCount;
				}
			}

			// Include active non-self reconnect grace placeholders in capacity count to prevent MaxPlayers overflow
			for (const FMNA_DisconnectedPawnRecord& GraceRec : LobbyState->GetDisconnectedPawnRecords())
			{
				const FString GraceId = GraceRec.StablePlayerId.TrimStartAndEnd();
				if (GraceId.IsEmpty()) continue;
				if ((!IncomingId.IsEmpty() && GraceId == IncomingId) || (!VerifiedOptionStableId.IsEmpty() && GraceId == VerifiedOptionStableId)) continue;
				if (CountedSlotIds.Contains(GraceId)) continue;
				CountedSlotIds.Add(GraceId);
				++OccupiedPlayerCount;
			}

			const int32 MaxAllowedPlayers = FMath::Max(1, RoomSettings.MaxPlayers);
			if (OccupiedPlayerCount >= MaxAllowedPlayers)
			{
				InOutErrorMessage = FString::Printf(TEXT("房间人数已满（上限 %d 人）。"), MaxAllowedPlayers);
				return false;
			}
		}
	}

	if (!SessionSubsystem) return true;

	FString RejectReason;
	if (!SessionSubsystem->EvaluatePreLogin(IncomingId, Options, RejectReason))
	{
		InOutErrorMessage = RejectReason.IsEmpty()
			? TEXT("Game already started; mid-game joining is disabled.")
			: RejectReason;
		return false;
	}
	return true;
}

void UMNA_LobbyStateComponent::OnRegister()
{
	Super::OnRegister();
	BindFastArrayOwners();
	BindWorldActorDestroyedDelegate();
	UpdateComponentTickState();
}

void UMNA_LobbyStateComponent::OnUnregister()
{
	UnbindWorldActorDestroyedDelegate();
	Super::OnUnregister();
}

void UMNA_LobbyStateComponent::BeginPlay()
{
	Super::BeginPlay();
	BindFastArrayOwners();
	BindWorldActorDestroyedDelegate();

	if (const AActor* OwnerActor = GetOwner())
	{
		if (OwnerActor->HasAuthority())
		{
			LoadPersistedHostBansIfEnabled_Authority();
		}
	}
	UpdateComponentTickState();
}

void UMNA_LobbyStateComponent::BindWorldActorDestroyedDelegate()
{
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	UWorld* World = GetWorld();
	if (!World) return;
	if (WorldActorDestroyedHandle.IsValid() && BoundDestroyDelegateWorld.Get() == World) return;

	UnbindWorldActorDestroyedDelegate();
	BoundDestroyDelegateWorld = World;
	WorldActorDestroyedHandle = World->AddOnActorDestroyedHandler(
		FOnActorDestroyed::FDelegate::CreateUObject(this, &ThisClass::HandleWorldActorDestroyed));
}

void UMNA_LobbyStateComponent::UnbindWorldActorDestroyedDelegate()
{
	if (WorldActorDestroyedHandle.IsValid())
	{
		if (UWorld* BoundWorld = BoundDestroyDelegateWorld.Get())
		{
			BoundWorld->RemoveOnActorDestroyedHandler(WorldActorDestroyedHandle);
		}
		WorldActorDestroyedHandle.Reset();
	}
	BoundDestroyDelegateWorld.Reset();
}

void UMNA_LobbyStateComponent::HandleWorldActorDestroyed(AActor* DestroyedActor)
{
	AActor* OwnerActor = GetOwner();
	UWorld* World = GetWorld();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !World || World->bIsTearingDown) return;

	APlayerController* ExitingPC = Cast<APlayerController>(DestroyedActor);
	if (!ExitingPC || ExitingPC->GetLocalPlayer() != nullptr) return;
	CleanupSpectatorCacheForController_Authority(ExitingPC);
	if (ExitingPC->GetPawn())
	{
		PreserveDisconnectedPlayerPawn_Authority(ExitingPC);
	}
}

void UMNA_LobbyStateComponent::IssueAndBroadcastReconnectToken_Authority(APlayerController* TargetPC, const FString& StablePlayerId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const FString TrimmedId = StablePlayerId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return;

	UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
	if (!SessionSub) return;

	const FString ReconnectToken = SessionSub->IssueReconnectToken_Authority(TrimmedId);
	if (ReconnectToken.IsEmpty()) return;

	if (IsValid(TargetPC) && TargetPC->IsLocalController())
	{
		if (UMNA_IdentitySubsystem* IdSub = UMNA_IdentitySubsystem::Get(this))
		{
			IdSub->CacheServerReconnectToken(TrimmedId, ReconnectToken);
		}
	}

	OnReconnectTokenIssued_Authority.Broadcast(TargetPC, TrimmedId, ReconnectToken);
}

void UMNA_LobbyStateComponent::HandleGameModeStartPlay_Authority()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	BindFastArrayOwners();
	BindWorldActorDestroyedDelegate();
	LoadPersistedHostBansIfEnabled_Authority();

	const UMNA_SessionSubsystem* SessionSubsystem = UMNA_SessionSubsystem::Get(this);
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const bool bIsLobbyMap = IsWorldInLobbyMap(this);

	if (!bRoomBaseSettingsCustomized)
	{
		RoomBaseSettings.ReadyCountdownSeconds = FMath::Clamp(Config.LobbyReadyCountdownSeconds, 0, 30);
		RoomBaseSettings.ReconnectGraceSeconds = FMath::Clamp(Config.ReconnectGracePeriodSeconds, 0.0f, 600.0f);
		RoomBaseSettings.bHoldLateJoinersInSpectator = Config.bHoldLateJoinersInSpectator;
		if (SessionSubsystem && SessionSubsystem->GetActiveSessionParams().MaxPlayers > 0)
		{
			RoomBaseSettings.MaxPlayers = FMath::Clamp(SessionSubsystem->GetActiveSessionParams().MaxPlayers, 1, 64);
		}
		if (!RoomDisplayName.IsEmpty())
		{
			RoomBaseSettings.RoomName = RoomDisplayName;
		}
	}

	FGameplayTag InitialModeTag = Config.DefaultLobbyModeTag;
	if (SessionSubsystem && SessionSubsystem->GetActiveSessionParams().ModeTag.IsValid())
	{
		InitialModeTag = SessionSubsystem->GetActiveSessionParams().ModeTag;
	}
	if (InitialModeTag.IsValid() && !LobbyModeTag.IsValid())
	{
		SetLobbyModeTag_Authority(InitialModeTag);
	}

	if (bIsLobbyMap || (SessionSubsystem && SessionSubsystem->IsHostPendingLobby() && !SessionSubsystem->IsMatchInProgress()))
	{
		SetLobbyPhase_Authority(EMNA_LobbyPhase::Lobby);
		if (SessionSubsystem && !SessionSubsystem->GetActiveRoomName().IsEmpty())
		{
			SetRoomDisplayName_Authority(SessionSubsystem->GetActiveRoomName());
		}
	}
	else
	{
		SetLobbyPhase_Authority(EMNA_LobbyPhase::InGame);
	}

	RefreshConnectedPlayersPermissions_Authority();
	UpdateComponentTickState();
}

void UMNA_LobbyStateComponent::HandleGameModePostLogin_Authority(APlayerController* NewPlayer)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !IsValid(NewPlayer)) return;

	UMNA_IdentityLibrary::EnableControllerFullTickWhenPaused(NewPlayer, true);
	BindWorldActorDestroyedDelegate();

	// Resolve and lock authoritative platform StablePlayerId FIRST before triggering local client identity handshake
	FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(NewPlayer).TrimStartAndEnd();
	if (UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(NewPlayer))
	{
		if (!StableId.IsEmpty()) IdComp->SetStablePlayerId_Authority(StableId);
	}

	if (NewPlayer->IsLocalController())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(NewPlayer))
		{
			ChatCtrl->SubmitLocalClientIdentity();
		}
		const FString PostSubmitId = UMNA_IdentityLibrary::ResolvePlayerStableId(NewPlayer).TrimStartAndEnd();
		if (!PostSubmitId.IsEmpty()) StableId = PostSubmitId;
	}

	UMNA_SessionSubsystem* SessionSubsystem = UMNA_SessionSubsystem::Get(this);
	const FString UniqueNetIdStr = (NewPlayer->PlayerState && NewPlayer->PlayerState->GetUniqueId().IsValid())
		? NewPlayer->PlayerState->GetUniqueId()->ToString().TrimStartAndEnd()
		: FString();

	// Re-check bans for non-local players on PostLogin
	if (NewPlayer->GetLocalPlayer() == nullptr)
	{
		FString BanReason;
		const bool bBanned = (!StableId.IsEmpty() && IsPlayerBanned(StableId, &BanReason)) ||
			(!UniqueNetIdStr.IsEmpty() && IsPlayerBanned(UniqueNetIdStr, &BanReason)) ||
			(SessionSubsystem && ((!StableId.IsEmpty() && SessionSubsystem->IsPlayerBannedFromSession(StableId)) ||
				(!UniqueNetIdStr.IsEmpty() && SessionSubsystem->IsPlayerBannedFromSession(UniqueNetIdStr))));
		if (bBanned)
		{
			const FText ReasonText = BanReason.IsEmpty()
				? FText::FromString(TEXT("你已被房主拉黑封禁，无法加入此房间。"))
				: FText::FromString(FString::Printf(TEXT("你已被房主拉黑封禁：%s"), *BanReason));
			DisconnectKickedOrBannedPlayer_Authority(!StableId.IsEmpty() ? StableId : UniqueNetIdStr, ReasonText);
			return;
		}
	}

	if (!StableId.IsEmpty())
	{
		RecentlyKickedOrBannedTimestamps.Remove(StableId);
		IssueAndBroadcastReconnectToken_Authority(NewPlayer, StableId);
	}

	const bool bWasOriginalMatchParticipant = (SessionSubsystem != nullptr) &&
		((!StableId.IsEmpty() && SessionSubsystem->IsAllowedMatchPlayer(StableId)) ||
		 (!UniqueNetIdStr.IsEmpty() && SessionSubsystem->IsAllowedMatchPlayer(UniqueNetIdStr)));

	bool bHoldNewPlayerInSpectator = false;

	if (NewPlayer->PlayerState)
	{
		const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
		const AGameStateBase* GS = Cast<AGameStateBase>(OwnerActor);
		const bool bIsStandaloneFirstOrLocalPlayer = (NewPlayer->GetNetMode() != NM_Standalone) ||
			(NewPlayer->GetLocalPlayer() != nullptr) ||
			(!GS || GS->PlayerArray.Num() <= 1 || GS->PlayerArray[0] == NewPlayer->PlayerState);
		const bool bIsDedicatedFirstHost = (OwnerActor->GetNetMode() == NM_DedicatedServer) &&
			HostStableId.IsEmpty() &&
			!NewPlayer->PlayerState->IsOnlyASpectator();
		const bool bIsListenHost = NewPlayer->IsLocalController() &&
			bIsStandaloneFirstOrLocalPlayer &&
			(HostStableId.IsEmpty() || HostStableId == StableId);
		const bool bIsHostPlayer = bIsListenHost || bIsDedicatedFirstHost || (!HostStableId.IsEmpty() && HostStableId == StableId);

		if (UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(NewPlayer->PlayerState))
		{
			LobbyComp->SetIsNetworkServerHost_Authority(NewPlayer->IsLocalController() && bIsStandaloneFirstOrLocalPlayer);
			LobbyComp->SetIsHost_Authority(bIsHostPlayer);
			LobbyComp->SetJoinOrderIndex_Authority(NextJoinOrderIndex++);
			LobbyComp->SetLobbyReady_Authority(bIsHostPlayer && Config.bHostImplicitlyReady);
		}

		if (bIsHostPlayer && !StableId.IsEmpty())
		{
			SetHostStableId_Authority(StableId);
		}

		bool bRestoredGracePawn = false;
		if (NewPlayer->GetLocalPlayer() == nullptr)
		{
			bRestoredGracePawn = TryRestoreDisconnectedPlayerPawn_Authority(NewPlayer);
		}

		bHoldNewPlayerInSpectator = !bIsHostPlayer &&
			!bRestoredGracePawn &&
			!bWasOriginalMatchParticipant &&
			ShouldHoldLateJoinerInSpectator(StableId);
	}

	if (bHoldNewPlayerInSpectator)
	{
		EnterPlayerSpectator_Authority(NewPlayer, true);
	}
	else if (SessionSubsystem)
	{
		if (!StableId.IsEmpty()) SessionSubsystem->RegisterLobbyMember(StableId);
		if (!UniqueNetIdStr.IsEmpty()) SessionSubsystem->RegisterLobbyMember(UniqueNetIdStr);
	}

	RefreshConnectedPlayersPermissions_Authority();

	if (IsMandatoryVoteActive())
	{
		if (!bMandatoryUsedExplicitOverrideCount) ReconcileActiveVoteRoster_Authority();
		if (bWorldPausedByMandatoryVote) ApplyMandatoryVotePause_Authority();
	}
	UpdateComponentTickState();
}

void UMNA_LobbyStateComponent::HandleGameModePreLogout_Authority(AController* Exiting)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !IsValid(Exiting)) return;

	// Prune stale weak keys before inserting
	for (auto It = PendingLogoutStableIds.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}

	const FString ResolvedStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(Exiting).TrimStartAndEnd();
	if (!ResolvedStableId.IsEmpty())
	{
		PendingLogoutStableIds.Add(Exiting, ResolvedStableId);
	}

	CleanupSpectatorCacheForController_Authority(Exiting);

	const APlayerController* ExitingPC = Cast<APlayerController>(Exiting);
	if (!ExitingPC || ExitingPC->GetLocalPlayer() == nullptr)
	{
		PreserveDisconnectedPlayerPawn_Authority(Exiting);
	}

	if (UMNA_SessionSubsystem* SessionSubsystem = UMNA_SessionSubsystem::Get(this))
	{
		if (!SessionSubsystem->IsMatchInProgress() && !ResolvedStableId.IsEmpty() && !HasPendingReconnectPawn(ResolvedStableId))
		{
			SessionSubsystem->UnregisterLobbyMember(ResolvedStableId);
		}
	}
}

void UMNA_LobbyStateComponent::HandleGameModePostLogout_Authority(AController* Exiting)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const APlayerState* ExitingPS = Exiting ? Exiting->PlayerState.Get() : nullptr;
	FString DisconnectedStableId;
	if (Exiting)
	{
		PendingLogoutStableIds.RemoveAndCopyValue(Exiting, DisconnectedStableId);
		CleanupSpectatorCacheForController_Authority(Exiting);
	}
	if (DisconnectedStableId.IsEmpty())
	{
		DisconnectedStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(Exiting).TrimStartAndEnd();
	}

	if (const AGameStateBase* GS = Cast<AGameStateBase>(OwnerActor))
	{
		bool bCurrentHostOnline = false;
		APlayerState* FallbackLocalServerPS = nullptr;
		APlayerState* FallbackEarliestPS = nullptr;
		int32 BestJoinOrder = TNumericLimits<int32>::Max();

		for (APlayerState* PS : GS->PlayerArray)
		{
			if (!IsValid(PS) || PS == ExitingPS || PS->IsActorBeingDestroyed() || PS->IsOnlyASpectator()) continue;

			const FString CandidateId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd();
			if (!HostStableId.IsEmpty() && CandidateId == HostStableId)
			{
				bCurrentHostOnline = true;
			}

			if (const AController* OwningCtrl = PS->GetOwningController())
			{
				if (OwningCtrl->IsLocalController()) FallbackLocalServerPS = PS;
			}

			const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
			const int32 JoinIdx = LobbyComp ? LobbyComp->GetJoinOrderIndex() : TNumericLimits<int32>::Max();
			if (!FallbackEarliestPS || JoinIdx < BestJoinOrder)
			{
				BestJoinOrder = JoinIdx;
				FallbackEarliestPS = PS;
			}
		}

		if (!bCurrentHostOnline)
		{
			APlayerState* NextHostPS = FallbackLocalServerPS ? FallbackLocalServerPS : FallbackEarliestPS;
			const FString NextHostId = NextHostPS ? UMNA_IdentityLibrary::ResolvePlayerStableId(NextHostPS).TrimStartAndEnd() : FString();
			SetHostStableId_Authority(NextHostId);
		}
	}

	if (ActiveVoteSession.bIsActive)
	{
		ReconcileActiveVoteRoster_Authority(ExitingPS, DisconnectedStableId);
	}
	else if (bWorldPausedByMandatoryVote)
	{
		TArray<FString> RemainingEligibleIds;
		GatherEligibleConnectedVoterIds(RemainingEligibleIds, ExitingPS);
		if (!DisconnectedStableId.IsEmpty()) RemainingEligibleIds.Remove(DisconnectedStableId);
		if (RemainingEligibleIds.Num() == 0) ClearMandatoryVotePause_Authority();
	}

	if (!DisconnectedStableId.IsEmpty())
	{
		ReassignSpectatorsWatchingStableId_Authority(DisconnectedStableId, Exiting);
	}

	PruneOfflineDefaultPermissions_Authority();
	RefreshConnectedPlayersPermissions_Authority();
	EvaluateReadyStateChange_Authority();
	NotifyLobbyRosterUpdated();
	UpdateComponentTickState();
}

void UMNA_LobbyStateComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (ActiveWorldPings.Items.Num() > 0 || SpawnedWorldPingActors.Num() > 0)
	{
		SyncSpawnedWorldPingActors();
	}

	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	UWorld* World = GetWorld();

	// Advance reconnect grace using real wall-clock time while World is paused (eliminates FTimerManager freeze deadlock)
	if (ActiveDisconnectedRecords.Items.Num() > 0 && World && World->IsPaused())
	{
		const double NowWall = FPlatformTime::Seconds();
		if (LastPausedGraceWallTime < 0.0)
		{
			LastPausedGraceWallTime = NowWall;
		}
		else
		{
			const double DeltaWall = FMath::Clamp(NowWall - LastPausedGraceWallTime, 0.0, 5.0);
			LastPausedGraceWallTime = NowWall;
			PausedGraceAccumulatedSeconds += DeltaWall;
			if (PausedGraceAccumulatedSeconds >= 1.0)
			{
				const int32 WholeSeconds = FMath::FloorToInt(PausedGraceAccumulatedSeconds);
				PausedGraceAccumulatedSeconds -= static_cast<double>(WholeSeconds);
				AdvanceReconnectGraceTime_Authority(static_cast<float>(WholeSeconds));
			}
		}
	}
	else
	{
		LastPausedGraceWallTime = -1.0;
		PausedGraceAccumulatedSeconds = 0.0;
	}

	if (!ActiveVoteSession.bIsActive)
	{
		UpdateComponentTickState();
		return;
	}

	if (TrackedMandatoryVoterIds.Num() > 0)
	{
		const bool bHoldGraceVoters = ActiveVoteSession.bIsMandatoryBlocking && !ActiveVoteSession.bAllowDisconnectShrink;
		TArray<FString> LiveVoterIds;
		GatherEligibleConnectedVoterIds(LiveVoterIds);
		for (const FString& TrackedId : TrackedMandatoryVoterIds)
		{
			if (LiveVoterIds.Contains(TrackedId)) continue;
			if (bHoldGraceVoters && HasPendingReconnectPawn(TrackedId)) continue;

			ReconcileActiveVoteRoster_Authority();
			if (!ActiveVoteSession.bIsActive) return;
			break;
		}
	}

	if (ActiveVoteSession.bIsMandatoryBlocking && bWorldPausedByMandatoryVote && World)
	{
		if (AWorldSettings* WS = World->GetWorldSettings())
		{
			if (!IsValid(WS->GetPauserPlayerState()) || WS->GetPauserPlayerState()->IsActorBeingDestroyed())
			{
				ApplyMandatoryVotePause_Authority();
			}
		}
	}
}

void UMNA_LobbyStateComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DestroySpawnedWorldPingActors();
	ClearMandatoryVotePause_Authority();
	UnbindWorldActorDestroyedDelegate();
	LastPreSpectatorTransforms.Empty();
	LastPreSpectatorPawnClasses.Empty();
	PendingLogoutStableIds.Empty();
	RecentlyKickedOrBannedTimestamps.Empty();
	LastWorldPingServerTimeByPlayer.Empty();
	PendingWorldPingCooldownGrants.Empty();
	ServerChatModerationStates.Empty();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CountdownTimerHandle);
		World->GetTimerManager().ClearTimer(WorldPingExpirationTimerHandle);
		World->GetTimerManager().ClearTimer(VoteTimerHandle);
		World->GetTimerManager().ClearTimer(ReconnectGraceTimerHandle);
	}
	SetComponentTickEnabled(false);
	Super::EndPlay(EndPlayReason);
}

// --- Lobby Phase, Host & Ready Countdown ---

int32 UMNA_LobbyStateComponent::GetRemainingCountdownSeconds() const
{
	if (LobbyPhase == EMNA_LobbyPhase::Countdown && CountdownEndServerTime > 0.0)
	{
		const double Now = GetServerWorldTimeSecondsSafe();
		if (Now > 0.0) return FMath::Max(0, FMath::CeilToInt(CountdownEndServerTime - Now));
	}
	return RemainingCountdownSeconds;
}

bool UMNA_LobbyStateComponent::IsPlayerLobbyHost(const APlayerState* PlayerState) const
{
	if (!IsValid(PlayerState)) return false;
	if (!HostStableId.IsEmpty())
	{
		const FString PlayerId = UMNA_IdentityLibrary::ResolvePlayerStableId(PlayerState).TrimStartAndEnd();
		if (!PlayerId.IsEmpty()) return PlayerId == HostStableId;
	}
	if (const UMNA_LobbyPlayerComponent* LobbyPlayerComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState))
	{
		if (LobbyPlayerComp->IsLobbyHost()) return true;
	}

	const AGameStateBase* GS = Cast<AGameStateBase>(GetOwner());
	if (GS)
	{
		for (const APlayerState* OtherPS : GS->PlayerArray)
		{
			if (!IsValid(OtherPS) || OtherPS == PlayerState) continue;
			if (const UMNA_LobbyPlayerComponent* OtherLobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(OtherPS))
			{
				if (OtherLobbyComp->IsLobbyHost()) return false;
			}
		}
	}

	if (HostStableId.IsEmpty() && PlayerState->HasAuthority())
	{
		if (const AController* OwningController = PlayerState->GetOwningController())
		{
			if (OwningController->IsLocalController())
			{
				const APlayerController* OwningPC = Cast<APlayerController>(OwningController);
				if (!OwningPC || OwningController->GetNetMode() != NM_Standalone || OwningPC->GetLocalPlayer() != nullptr) return true;
				if (!GS || GS->PlayerArray.Num() == 0 || GS->PlayerArray[0] == PlayerState) return true;
			}
		}
	}
	return false;
}

bool UMNA_LobbyStateComponent::HasControllerHostPrivilege(const AController* Controller) const
{
	if (!IsValid(Controller)) return false;
	if (Controller->PlayerState) return IsPlayerLobbyHost(Controller->PlayerState);
	if (Controller->HasAuthority() && Controller->IsLocalController() && HostStableId.IsEmpty())
	{
		const APlayerController* PC = Cast<APlayerController>(Controller);
		const AGameStateBase* GS = Cast<AGameStateBase>(GetOwner());
		if (!PC || Controller->GetNetMode() != NM_Standalone || PC->GetLocalPlayer() != nullptr || !GS || GS->PlayerArray.Num() == 0) return true;
	}
	return false;
}

int32 UMNA_LobbyStateComponent::CountEligibleLobbyPlayers() const
{
	const AGameStateBase* GS = Cast<AGameStateBase>(GetOwner());
	if (!GS) return 0;

	int32 Count = 0;
	for (const APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->IsOnlyASpectator()) continue;
		const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
		if (LobbyComp && LobbyComp->IsSpectating()) continue;
		++Count;
	}
	return Count;
}

bool UMNA_LobbyStateComponent::AreAllLobbyPlayersReady() const
{
	const AGameStateBase* GS = Cast<AGameStateBase>(GetOwner());
	if (!GS || GS->PlayerArray.Num() == 0) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const bool bHostImplicitReady = Config.bHostImplicitlyReady;

	int32 ValidPlayerCount = 0;
	for (const APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->IsOnlyASpectator()) continue;
		const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
		if (LobbyComp && LobbyComp->IsSpectating()) continue;
		++ValidPlayerCount;

		if (!Config.bEnableLobbyReadyCheckGate) continue;
		if (bHostImplicitReady && IsPlayerLobbyHost(PS)) continue;
		if (!LobbyComp || !LobbyComp->IsLobbyReady()) return false;
	}

	return ValidPlayerCount > 0;
}

void UMNA_LobbyStateComponent::SetLobbyPhase_Authority(EMNA_LobbyPhase NewPhase)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (LobbyPhase == NewPhase) return;

	LobbyPhase = NewPhase;
	if (LobbyPhase != EMNA_LobbyPhase::Countdown)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(CountdownTimerHandle);
		}
		if (RemainingCountdownSeconds != 0 || CountdownEndServerTime != 0.0)
		{
			RemainingCountdownSeconds = 0;
			CountdownEndServerTime = 0.0;
			OnRep_RemainingCountdownSeconds();
		}
	}

	OwnerActor->ForceNetUpdate();
	OnRep_LobbyPhase();
}

void UMNA_LobbyStateComponent::SetHostStableId_Authority(const FString& InHostStableId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const FString TrimmedHostId = InHostStableId.TrimStartAndEnd();
	const bool bChanged = (HostStableId != TrimmedHostId);
	HostStableId = TrimmedHostId;
	SyncLobbyHostFlags_Authority();

	if (bChanged)
	{
		OwnerActor->ForceNetUpdate();
		OnRep_HostStableId();
	}
}

void UMNA_LobbyStateComponent::SyncLobbyHostFlags_Authority()
{
	const AGameStateBase* GS = Cast<AGameStateBase>(GetOwner());
	if (!GS || !GS->HasAuthority()) return;

	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS)) continue;
		if (UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS))
		{
			const bool bShouldBeHost = !HostStableId.IsEmpty() &&
				(UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd() == HostStableId);
			LobbyComp->SetIsHost_Authority(bShouldBeHost);
		}
	}

	RefreshConnectedPlayersPermissions_Authority();
}

void UMNA_LobbyStateComponent::SetRoomDisplayName_Authority(const FString& InRoomName)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const FString SafeRoomName = UMNA_IdentityLibrary::TruncateUtf16Safe(InRoomName.TrimStartAndEnd(), 48);
	const bool bDisplayChanged = (RoomDisplayName != SafeRoomName);
	const bool bSettingsNameChanged = !SafeRoomName.IsEmpty() && (RoomBaseSettings.RoomName != SafeRoomName);
	if (!bDisplayChanged && !bSettingsNameChanged) return;

	RoomDisplayName = SafeRoomName;
	if (bSettingsNameChanged) RoomBaseSettings.RoomName = SafeRoomName;

	OwnerActor->ForceNetUpdate();
	if (bDisplayChanged) OnRep_RoomDisplayName();
	if (bSettingsNameChanged) OnRep_RoomBaseSettings();
}

void UMNA_LobbyStateComponent::SetLobbyModeTag_Authority(FGameplayTag InModeTag)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (LobbyModeTag == InModeTag) return;

	LobbyModeTag = InModeTag;
	OwnerActor->ForceNetUpdate();
	OnRep_LobbyModeTag();
}

void UMNA_LobbyStateComponent::SetUseInPlaceMatchTransition_Authority(bool bInUseInPlace)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (bUseInPlaceMatchTransition == bInUseInPlace) return;

	bUseInPlaceMatchTransition = bInUseInPlace;
	OwnerActor->ForceNetUpdate();
}

bool UMNA_LobbyStateComponent::StartReadyCountdown_Authority(int32 OverrideCountdownSeconds)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;
	if (LobbyPhase != EMNA_LobbyPhase::Lobby && LobbyPhase != EMNA_LobbyPhase::Countdown) return false;
	if (!AreAllLobbyPlayersReady()) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const int32 DefaultCountdown = bRoomBaseSettingsCustomized
		? RoomBaseSettings.ReadyCountdownSeconds
		: Config.LobbyReadyCountdownSeconds;
	const int32 BaseDuration = OverrideCountdownSeconds >= 0
		? OverrideCountdownSeconds
		: DefaultCountdown;
	const float Scale = FMath::IsFinite(Config.LobbyCountdownDurationScale) ? FMath::Max(0.f, Config.LobbyCountdownDurationScale) : 1.0f;
	const int32 Duration = FMath::Max(0, FMath::RoundToInt(static_cast<float>(BaseDuration) * Scale));

	if (Duration <= 0)
	{
		UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
		return SessionSub ? SessionSub->StartLobbyGame() : false;
	}

	RemainingCountdownSeconds = Duration;
	const double ServerNow = GetServerWorldTimeSecondsSafe();
	CountdownEndServerTime = (ServerNow > 0.0) ? (ServerNow + static_cast<double>(Duration)) : 0.0;
	LobbyPhase = EMNA_LobbyPhase::Countdown;
	OwnerActor->ForceNetUpdate();
	OnRep_LobbyPhase();
	OnRep_RemainingCountdownSeconds();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			CountdownTimerHandle,
			this,
			&ThisClass::TickCountdownTimer,
			1.0f,
			true);
	}
	return true;
}

void UMNA_LobbyStateComponent::CancelReadyCountdown_Authority()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (LobbyPhase != EMNA_LobbyPhase::Countdown) return;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CountdownTimerHandle);
	}
	RemainingCountdownSeconds = 0;
	CountdownEndServerTime = 0.0;
	LobbyPhase = EMNA_LobbyPhase::Lobby;
	OwnerActor->ForceNetUpdate();
	OnRep_RemainingCountdownSeconds();
	OnRep_LobbyPhase();
}

void UMNA_LobbyStateComponent::EvaluateReadyStateChange_Authority()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	if (LobbyPhase == EMNA_LobbyPhase::Countdown)
	{
		if (!AreAllLobbyPlayersReady()) CancelReadyCountdown_Authority();
		return;
	}

	if (LobbyPhase == EMNA_LobbyPhase::Lobby)
	{
		const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
		if (Config.bAutoStartCountdownWhenAllReady && CountEligibleLobbyPlayers() >= 2 && AreAllLobbyPlayersReady())
		{
			StartReadyCountdown_Authority();
		}
	}
}

void UMNA_LobbyStateComponent::TickCountdownTimer()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	if (!AreAllLobbyPlayersReady())
	{
		CancelReadyCountdown_Authority();
		return;
	}

	const int32 NextRemaining = (CountdownEndServerTime > 0.0 && GetServerWorldTimeSecondsSafe() > 0.0)
		? FMath::Max(0, FMath::CeilToInt(CountdownEndServerTime - GetServerWorldTimeSecondsSafe()))
		: FMath::Max(0, RemainingCountdownSeconds - 1);

	const bool bChanged = (RemainingCountdownSeconds != NextRemaining);
	RemainingCountdownSeconds = NextRemaining;

	// Avoid 1Hz ForceNetUpdate() because clients compute live countdown from CountdownEndServerTime
	if (bChanged) OnRep_RemainingCountdownSeconds();

	if (RemainingCountdownSeconds <= 0)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(CountdownTimerHandle);
		}
		UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
		const bool bStarted = SessionSub && SessionSub->StartLobbyGame();
		if (!bStarted && LobbyPhase == EMNA_LobbyPhase::Countdown)
		{
			CancelReadyCountdown_Authority();
		}
	}
}

void UMNA_LobbyStateComponent::NotifyLobbyRosterUpdated()
{
	OnLobbyRosterChanged.Broadcast();
}

// --- Server Authority Identity & Anti-Spam Persistence Helpers ---

bool UMNA_LobbyStateComponent::IsStableIdReservedOffline_Authority(const FString& StablePlayerId) const
{
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	if (!HostStableId.IsEmpty() && HostStableId == Trimmed) return true;
	if (HasPendingReconnectPawn(Trimmed)) return true;
	if (IsPlayerBanned(Trimmed)) return true;

	for (const FMNA_PlayerPermissionRecord& Record : PlayerPermissions.Items)
	{
		if (Record.StablePlayerId == Trimmed) return true;
	}

	if (const FMNA_ServerChatModerationRecord* ModRec = ServerChatModerationStates.Find(Trimmed))
	{
		const double ServerNow = GetServerWorldTimeSecondsSafe();
		if (FMath::IsFinite(ModRec->SpamState.AutoMuteUntilSeconds) && ModRec->SpamState.AutoMuteUntilSeconds > ServerNow) return true;
	}

	return false;
}

FMNA_ServerChatModerationRecord* UMNA_LobbyStateComponent::FindOrAddServerChatModerationState_Authority(const FString& StablePlayerId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return nullptr;

	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return nullptr;

	const double ServerNow = GetServerWorldTimeSecondsSafe();
	if (FMNA_ServerChatModerationRecord* Existing = ServerChatModerationStates.Find(Trimmed))
	{
		Existing->LastActivityServerTime = ServerNow;
		return Existing;
	}

	if (ServerChatModerationStates.Num() >= MNA_LobbyCore_Private::MaxServerChatModerationEntries)
	{
		FString EvictKey;
		double OldestTime = TNumericLimits<double>::Max();
		for (const TPair<FString, FMNA_ServerChatModerationRecord>& Pair : ServerChatModerationStates)
		{
			const bool bCurrentlyMuted = FMath::IsFinite(Pair.Value.SpamState.AutoMuteUntilSeconds) &&
				Pair.Value.SpamState.AutoMuteUntilSeconds > ServerNow;
			if (bCurrentlyMuted) continue;
			if (Pair.Value.LastActivityServerTime < OldestTime)
			{
				OldestTime = Pair.Value.LastActivityServerTime;
				EvictKey = Pair.Key;
			}
		}
		if (EvictKey.IsEmpty())
		{
			for (const TPair<FString, FMNA_ServerChatModerationRecord>& Pair : ServerChatModerationStates)
			{
				if (Pair.Value.LastActivityServerTime < OldestTime)
				{
					OldestTime = Pair.Value.LastActivityServerTime;
					EvictKey = Pair.Key;
				}
			}
		}
		if (!EvictKey.IsEmpty()) ServerChatModerationStates.Remove(EvictKey);
	}

	FMNA_ServerChatModerationRecord& Added = ServerChatModerationStates.Add(Trimmed);
	Added.LastActivityServerTime = ServerNow;
	return &Added;
}

bool UMNA_LobbyStateComponent::IsPlayerAutoMuted_Authority(
	const FString& StablePlayerId,
	double ServerNow,
	float& OutRemainingSeconds) const
{
	OutRemainingSeconds = 0.0f;
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	const FMNA_ServerChatModerationRecord* Found = ServerChatModerationStates.Find(Trimmed);
	if (!Found) return false;

	const double EffectiveNow = (FMath::IsFinite(ServerNow) && ServerNow > 0.0) ? ServerNow : GetServerWorldTimeSecondsSafe();
	const double MuteUntil = Found->SpamState.AutoMuteUntilSeconds;
	if (!FMath::IsFinite(MuteUntil) || MuteUntil <= EffectiveNow) return false;

	OutRemainingSeconds = static_cast<float>(MuteUntil - EffectiveNow);
	return true;
}

void UMNA_LobbyStateComponent::HandlePlayerIdentityUpdated_Authority(const FString& OldStableId, const FString& NewStableId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const FString TrimmedOld = OldStableId.TrimStartAndEnd();
	const FString TrimmedNew = NewStableId.TrimStartAndEnd();
	if (TrimmedNew.IsEmpty() || TrimmedOld == TrimmedNew) return;

	// 1. Re-check bans immediately on NewStableId (blocks post-login identity-swap ban evasion)
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
	const UMNA_SaveGameSubsystem* SaveSub = UMNA_SaveGameSubsystem::Get(this);

	FString BanReason;
	const bool bNewIdBanned = IsPlayerBanned(TrimmedNew, &BanReason) ||
		(SessionSub && SessionSub->IsPlayerBannedFromSession(TrimmedNew)) ||
		(SaveSub && Config.bEnableSessionSavePersistence && Config.bPersistHostBans && SaveSub->IsPlayerBanned(TrimmedNew, &BanReason));
	if (bNewIdBanned && !IsStableIdProtectedServerHost(TrimmedNew))
	{
		const FText KickReason = BanReason.IsEmpty()
			? FText::FromString(TEXT("你已被房主拉黑封禁，无法加入此房间。"))
			: FText::FromString(FString::Printf(TEXT("你已被房主拉黑封禁：%s"), *BanReason));
		DisconnectKickedOrBannedPlayer_Authority(TrimmedNew, KickReason);
		return;
	}

	// 2. Migrate HostStableId if the host's identity updated
	if (!TrimmedOld.IsEmpty() && HostStableId == TrimmedOld)
	{
		SetHostStableId_Authority(TrimmedNew);
	}

	// 3. Migrate PlayerPermissions preserving the stricter restriction set across Old and New records
	if (!TrimmedOld.IsEmpty())
	{
		int32 OldPermIdx = INDEX_NONE;
		int32 NewPermIdx = INDEX_NONE;
		for (int32 i = 0; i < PlayerPermissions.Items.Num(); ++i)
		{
			if (PlayerPermissions.Items[i].StablePlayerId == TrimmedOld) OldPermIdx = i;
			else if (PlayerPermissions.Items[i].StablePlayerId == TrimmedNew) NewPermIdx = i;
		}

		if (OldPermIdx != INDEX_NONE)
		{
			if (NewPermIdx == INDEX_NONE)
			{
				PlayerPermissions.Items[OldPermIdx].StablePlayerId = TrimmedNew;
				PlayerPermissions.MarkItemDirty(PlayerPermissions.Items[OldPermIdx]);
			}
			else
			{
				const FMNA_PlayerPermissionRecord OldRec = PlayerPermissions.Items[OldPermIdx];
				FMNA_PlayerPermissionRecord& TargetRec = PlayerPermissions.Items[NewPermIdx];
				TargetRec.bCanSendChat = TargetRec.bCanSendChat && OldRec.bCanSendChat;
				TargetRec.bCanPlaceWorldPing = TargetRec.bCanPlaceWorldPing && OldRec.bCanPlaceWorldPing;
				TargetRec.bCanInitiateVote = TargetRec.bCanInitiateVote && OldRec.bCanInitiateVote;
				TargetRec.bCanToggleReady = TargetRec.bCanToggleReady && OldRec.bCanToggleReady;
				const double SafeOldMute = FMath::IsFinite(OldRec.ChatMutedUntilServerTime) ? OldRec.ChatMutedUntilServerTime : 0.0;
				const double SafeNewMute = FMath::IsFinite(TargetRec.ChatMutedUntilServerTime) ? TargetRec.ChatMutedUntilServerTime : 0.0;
				TargetRec.ChatMutedUntilServerTime = FMath::Max(SafeNewMute, SafeOldMute);
				if (TargetRec.LastKnownNickname.IsEmpty()) TargetRec.LastKnownNickname = OldRec.LastKnownNickname;
				if (!IsStableIdLobbyHost(TrimmedNew))
				{
					if (!TargetRec.bCanSendChat || !TargetRec.bCanPlaceWorldPing || !TargetRec.bCanInitiateVote || !TargetRec.bCanToggleReady)
					{
						if (TargetRec.Role == EMNA_PlayerPrivilegeRole::Member) TargetRec.Role = EMNA_PlayerPrivilegeRole::Restricted;
					}
					else if (OldRec.Role == EMNA_PlayerPrivilegeRole::Restricted && TargetRec.Role == EMNA_PlayerPrivilegeRole::Member)
					{
						TargetRec.Role = EMNA_PlayerPrivilegeRole::Restricted;
					}
				}
				PlayerPermissions.Items.RemoveAt(OldPermIdx);
				PlayerPermissions.MarkArrayDirty();
			}
			OwnerActor->ForceNetUpdate();
			OnRep_PlayerPermissions();
		}
	}

	// 4. Migrate ActiveWorldPings & world ping cooldown tracking
	if (!TrimmedOld.IsEmpty())
	{
		bool bPingsChanged = false;
		for (FMNA_WorldPingItem& Ping : ActiveWorldPings.Items)
		{
			if (Ping.SenderStableId == TrimmedOld)
			{
				Ping.SenderStableId = TrimmedNew;
				ActiveWorldPings.MarkItemDirty(Ping);
				bPingsChanged = true;
			}
		}
		if (bPingsChanged)
		{
			OwnerActor->ForceNetUpdate();
			OnRep_ActiveWorldPings();
		}

		double OldPingTime = 0.0;
		if (LastWorldPingServerTimeByPlayer.RemoveAndCopyValue(TrimmedOld, OldPingTime))
		{
			double& DestPingTime = LastWorldPingServerTimeByPlayer.FindOrAdd(TrimmedNew);
			DestPingTime = FMath::Max(DestPingTime, OldPingTime);
		}
		double OldGrantTime = 0.0;
		if (PendingWorldPingCooldownGrants.RemoveAndCopyValue(TrimmedOld, OldGrantTime))
		{
			double& DestGrantTime = PendingWorldPingCooldownGrants.FindOrAdd(TrimmedNew);
			DestGrantTime = FMath::Max(DestGrantTime, OldGrantTime);
		}
	}

	// 5. Migrate SpectatedTargetStableId references across connected spectators
	if (!TrimmedOld.IsEmpty())
	{
		if (const AGameStateBase* GS = Cast<AGameStateBase>(OwnerActor))
		{
			for (APlayerState* PS : GS->PlayerArray)
			{
				if (!IsValid(PS) || PS->IsActorBeingDestroyed()) continue;
				UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
				if (LobbyComp && LobbyComp->IsSpectating() && LobbyComp->GetSpectatedTargetStableId() == TrimmedOld)
				{
					LobbyComp->SetSpectatorState_Authority(
						true,
						LobbyComp->IsWaitingForLateJoinDeploy(),
						TrimmedNew,
						LobbyComp->GetSpectatedTargetNickname());
				}
			}
		}
	}

	// 6. Migrate ServerChatModerationStates conservatively (prevents identity-change anti-spam reset)
	if (!TrimmedOld.IsEmpty())
	{
		FMNA_ServerChatModerationRecord OldModRec;
		if (ServerChatModerationStates.RemoveAndCopyValue(TrimmedOld, OldModRec))
		{
			if (FMNA_ServerChatModerationRecord* ExistingNew = ServerChatModerationStates.Find(TrimmedNew))
			{
				ExistingNew->LastActivityServerTime = FMath::Max(ExistingNew->LastActivityServerTime, OldModRec.LastActivityServerTime);
				ExistingNew->SpamState.StrikeCount = FMath::Max(ExistingNew->SpamState.StrikeCount, OldModRec.SpamState.StrikeCount);
				ExistingNew->SpamState.LastStrikeTimeSeconds = FMath::Max(ExistingNew->SpamState.LastStrikeTimeSeconds, OldModRec.SpamState.LastStrikeTimeSeconds);
				ExistingNew->SpamState.AutoMuteUntilSeconds = FMath::Max(ExistingNew->SpamState.AutoMuteUntilSeconds, OldModRec.SpamState.AutoMuteUntilSeconds);
				ExistingNew->SpamState.LastAcceptedSendTimeSeconds = FMath::Max(ExistingNew->SpamState.LastAcceptedSendTimeSeconds, OldModRec.SpamState.LastAcceptedSendTimeSeconds);
				for (double Ts : OldModRec.SpamState.RecentSendTimestamps)
				{
					if (ExistingNew->SpamState.RecentSendTimestamps.Num() >= MNA_LobbyCore_Private::MaxRecentTimestampsPerModerationRecord) break;
					ExistingNew->SpamState.RecentSendTimestamps.Add(Ts);
				}
				for (const FMNA_RecentNormalizedChatEntry& Entry : OldModRec.SpamState.RecentNormalizedMessages)
				{
					if (ExistingNew->SpamState.RecentNormalizedMessages.Num() >= MNA_LobbyCore_Private::MaxRecentMessagesPerModerationRecord) break;
					ExistingNew->SpamState.RecentNormalizedMessages.Add(Entry);
				}
			}
			else
			{
				ServerChatModerationStates.Add(TrimmedNew, MoveTemp(OldModRec));
			}
		}
	}

	// 7. Re-issue reconnect token for NewStableId (and revoke stale OldStableId token if unused)
	if (SessionSub)
	{
		if (!TrimmedOld.IsEmpty() && !FindConnectedPlayerStateByStableId(TrimmedOld) && !HasPendingReconnectPawn(TrimmedOld))
		{
			SessionSub->RevokeReconnectToken_Authority(TrimmedOld);
		}
		IssueAndBroadcastReconnectToken_Authority(FindConnectedPlayerControllerByStableId(TrimmedNew), TrimmedNew);
	}

	// 8. Migrate active vote state and reconcile roster
	MigrateVoterStableId_Authority(TrimmedOld, TrimmedNew);
	if (ActiveVoteSession.bIsActive && !bMandatoryUsedExplicitOverrideCount)
	{
		ReconcileActiveVoteRoster_Authority();
	}

	RefreshConnectedPlayersPermissions_Authority();
}

// --- Replication & OnRep Callbacks ---

void UMNA_LobbyStateComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMNA_LobbyStateComponent, LobbyPhase);
	DOREPLIFETIME(UMNA_LobbyStateComponent, HostStableId);
	DOREPLIFETIME(UMNA_LobbyStateComponent, RoomDisplayName);
	DOREPLIFETIME(UMNA_LobbyStateComponent, RemainingCountdownSeconds);
	DOREPLIFETIME(UMNA_LobbyStateComponent, CountdownEndServerTime);
	DOREPLIFETIME(UMNA_LobbyStateComponent, LobbyModeTag);
	DOREPLIFETIME(UMNA_LobbyStateComponent, bUseInPlaceMatchTransition);
	DOREPLIFETIME(UMNA_LobbyStateComponent, ActiveWorldPings);
	DOREPLIFETIME(UMNA_LobbyStateComponent, ActiveVoteSession);
	DOREPLIFETIME(UMNA_LobbyStateComponent, bWorldPausedByMandatoryVote);
	DOREPLIFETIME(UMNA_LobbyStateComponent, ActiveDisconnectedRecords);
	DOREPLIFETIME(UMNA_LobbyStateComponent, PlayerPermissions);
	DOREPLIFETIME(UMNA_LobbyStateComponent, RoomBaseSettings);
}

void UMNA_LobbyStateComponent::HandleFastArrayWorldPingsReplicated()
{
	OnRep_ActiveWorldPings();
}

void UMNA_LobbyStateComponent::HandleFastArrayDisconnectedRecordsReplicated()
{
	OnRep_ActiveDisconnectedRecords();
}

void UMNA_LobbyStateComponent::HandleFastArrayPlayerPermissionsReplicated()
{
	OnRep_PlayerPermissions();
}

void UMNA_LobbyStateComponent::OnRep_LobbyPhase()
{
	OnLobbyPhaseChanged.Broadcast(LobbyPhase);
	OnLobbyRosterChanged.Broadcast();
}

void UMNA_LobbyStateComponent::OnRep_HostStableId()
{
	OnLobbyRosterChanged.Broadcast();
}

void UMNA_LobbyStateComponent::OnRep_RoomDisplayName()
{
	OnLobbyRosterChanged.Broadcast();
}

void UMNA_LobbyStateComponent::OnRep_RemainingCountdownSeconds()
{
	OnLobbyCountdownChanged.Broadcast(GetRemainingCountdownSeconds());
	OnLobbyRosterChanged.Broadcast();
}

void UMNA_LobbyStateComponent::OnRep_CountdownEndServerTime()
{
	OnLobbyCountdownChanged.Broadcast(GetRemainingCountdownSeconds());
	OnLobbyRosterChanged.Broadcast();
}

void UMNA_LobbyStateComponent::OnRep_LobbyModeTag()
{
	OnLobbyRosterChanged.Broadcast();
}

void UMNA_LobbyStateComponent::OnRep_ActiveWorldPings()
{
	SyncSpawnedWorldPingActors();
	UpdateComponentTickState();
	OnWorldPingsChanged.Broadcast(ActiveWorldPings.Items);
}

void UMNA_LobbyStateComponent::OnRep_ActiveVoteSession()
{
	UpdateComponentTickState();
	OnVoteSessionUpdated.Broadcast(ActiveVoteSession);

	if (!ActiveVoteSession.bIsActive &&
		ActiveVoteSession.LastResult != EMNA_VoteResult::None &&
		ActiveVoteSession.VoteId > 0 &&
		ActiveVoteSession.VoteId != LastResolvedVoteId)
	{
		LastResolvedVoteId = ActiveVoteSession.VoteId;
		OnVoteSessionResolved.Broadcast(ActiveVoteSession, ActiveVoteSession.LastResult);
	}
}

void UMNA_LobbyStateComponent::OnRep_WorldPausedByMandatoryVote()
{
	UpdateComponentTickState();
	if (UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* LocalPC = It->Get();
			if (IsValid(LocalPC) && LocalPC->IsLocalController())
			{
				UMNA_IdentityLibrary::EnableControllerFullTickWhenPaused(LocalPC, bWorldPausedByMandatoryVote);
			}
		}
	}
	OnVoteSessionUpdated.Broadcast(ActiveVoteSession);
}

void UMNA_LobbyStateComponent::OnRep_ActiveDisconnectedRecords()
{
	UpdateComponentTickState();
	OnDisconnectedGraceChanged.Broadcast(ActiveDisconnectedRecords.Items);
	OnLobbyRosterChanged.Broadcast();
}

void UMNA_LobbyStateComponent::OnRep_PlayerPermissions()
{
	OnPlayerPermissionsChanged.Broadcast(PlayerPermissions.Items);
	OnLobbyRosterChanged.Broadcast();
}

void UMNA_LobbyStateComponent::OnRep_HostBanRecords()
{
	OnHostBanListChanged.Broadcast(HostBanRecords);
	OnLobbyRosterChanged.Broadcast();
}

void UMNA_LobbyStateComponent::OnRep_RoomBaseSettings()
{
	OnRoomBaseSettingsChanged.Broadcast(RoomBaseSettings);
	OnLobbyRosterChanged.Broadcast();
}
