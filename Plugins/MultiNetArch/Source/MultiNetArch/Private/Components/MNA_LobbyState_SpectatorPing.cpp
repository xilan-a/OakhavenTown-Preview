// Copyright Cooker Team. All Rights Reserved.

#include "Components/MNA_LobbyStateComponent.h"
#include "Actors/MNA_WorldPingActor.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "HAL/PlatformTime.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace MNA_LobbySpectatorPing_Private
{
	constexpr int32 MaxPingCooldownTrackedPlayers = 256;
	constexpr int32 MaxPingSenderNicknameLength = 48;
	constexpr int32 MaxPingTargetLabelLength = 64;
	constexpr double CooldownGrantMatchWindowSeconds = 0.25;

	// Matches UMNA_ChatControllerComponent::GetServerAuthorityTimeSeconds() so pre-granted RPC cooldown
	// timestamps remain in the same clock domain even before the world ticks past t = 0.
	double ResolvePingCooldownClockSeconds(const UMNA_LobbyStateComponent* LobbyState, const UWorld* World)
	{
		if (LobbyState)
		{
			const double ServerTime = LobbyState->GetServerWorldTimeSecondsSafe();
			if (FMath::IsFinite(ServerTime) && ServerTime > 0.0) return ServerTime;
		}
		if (World)
		{
			const double WorldTime = World->GetTimeSeconds();
			if (FMath::IsFinite(WorldTime) && WorldTime > 0.0) return WorldTime;
			const double RealTime = World->GetRealTimeSeconds();
			if (FMath::IsFinite(RealTime) && RealTime > 0.0) return RealTime;
		}
		return FPlatformTime::Seconds();
	}
}

// --- 3D Tactical World Ping System ---

FString UMNA_LobbyStateComponent::GetPingTypeDisplayName(EMNA_PingType PingType)
{
	switch (PingType)
	{
	case EMNA_PingType::Danger:      return TEXT("危险警报");
	case EMNA_PingType::Item:        return TEXT("物资标记");
	case EMNA_PingType::Help:        return TEXT("请求支援");
	case EMNA_PingType::Acknowledge: return TEXT("收到确认");
	case EMNA_PingType::Location:
	default:                         return TEXT("位置标记");
	}
}

FString UMNA_LobbyStateComponent::GetPingTypeAsciiLabel(EMNA_PingType PingType)
{
	switch (PingType)
	{
	case EMNA_PingType::Danger:      return TEXT("DANGER");
	case EMNA_PingType::Item:        return TEXT("ITEM");
	case EMNA_PingType::Help:        return TEXT("HELP");
	case EMNA_PingType::Acknowledge: return TEXT("ACK");
	case EMNA_PingType::Location:
	default:                         return TEXT("LOC");
	}
}

void UMNA_LobbyStateComponent::SetWorldPingCooldownSeconds_Authority(float InCooldownSeconds)
{
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (!FMath::IsFinite(InCooldownSeconds)) return;
	WorldPingCooldownSeconds = FMath::Clamp(InCooldownSeconds, 0.0f, 30.0f);
}

bool UMNA_LobbyStateComponent::CheckAndConsumeWorldPingCooldown_Authority(
	const FString& StablePlayerId,
	double ServerNow,
	float CooldownSeconds,
	float& OutRemainingSeconds)
{
	OutRemainingSeconds = 0.0f;
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	const FString TrimmedId = StablePlayerId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return false;
	if (!FMath::IsFinite(ServerNow) || !FMath::IsFinite(CooldownSeconds)) return false;

	const double EffectiveCooldown = FMath::Clamp(static_cast<double>(CooldownSeconds), 0.0, 30.0);
	const double EffectiveNow = (ServerNow > 0.0)
		? ServerNow
		: MNA_LobbySpectatorPing_Private::ResolvePingCooldownClockSeconds(this, GetWorld());

	if (const double* LastPingTime = LastWorldPingServerTimeByPlayer.Find(TrimmedId))
	{
		const double Elapsed = EffectiveNow - *LastPingTime;
		if (EffectiveCooldown > 0.0 && Elapsed >= 0.0 && Elapsed < EffectiveCooldown)
		{
			OutRemainingSeconds = static_cast<float>(EffectiveCooldown - Elapsed);
			return false;
		}
	}

	if (LastWorldPingServerTimeByPlayer.Num() >= MNA_LobbySpectatorPing_Private::MaxPingCooldownTrackedPlayers &&
		!LastWorldPingServerTimeByPlayer.Contains(TrimmedId))
	{
		FString OldestKey;
		double OldestTime = TNumericLimits<double>::Max();
		for (const TPair<FString, double>& Pair : LastWorldPingServerTimeByPlayer)
		{
			if (Pair.Value < OldestTime)
			{
				OldestTime = Pair.Value;
				OldestKey = Pair.Key;
			}
		}
		if (!OldestKey.IsEmpty()) LastWorldPingServerTimeByPlayer.Remove(OldestKey);
	}

	LastWorldPingServerTimeByPlayer.Add(TrimmedId, EffectiveNow);
	PendingWorldPingCooldownGrants.Add(TrimmedId, EffectiveNow);
	return true;
}

int32 UMNA_LobbyStateComponent::AddWorldPing_Authority(
	const FString& SenderStableId,
	const FString& SenderNickname,
	EMNA_PingType PingType,
	const FVector& WorldLocation,
	const FVector& SurfaceNormal,
	AActor* TargetActor,
	float DurationSeconds)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return 0;
	if (WorldLocation.ContainsNaN() || SurfaceNormal.ContainsNaN()) return 0;
	if (!FMath::IsFinite(DurationSeconds)) return 0;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableWorldPingSystem) return 0;

	const FString TrimmedSenderId = SenderStableId.TrimStartAndEnd();
	if (TrimmedSenderId.IsEmpty()) return 0;
	if (!CanPlayerPlaceWorldPing(TrimmedSenderId)) return 0;

	UWorld* World = GetWorld();
	const double PingWorldNow = World ? GetServerWorldTimeSecondsSafe() : FPlatformTime::Seconds();
	const double CooldownNow = MNA_LobbySpectatorPing_Private::ResolvePingCooldownClockSeconds(this, World);

	// Avoid double-consuming cooldown if caller (e.g. ServerRequestWorldPing) already invoked CheckAndConsumeWorldPingCooldown_Authority
	bool bConsumedPreGrant = false;
	if (const double* GrantTime = PendingWorldPingCooldownGrants.Find(TrimmedSenderId))
	{
		if (FMath::Abs(CooldownNow - *GrantTime) <= MNA_LobbySpectatorPing_Private::CooldownGrantMatchWindowSeconds)
		{
			bConsumedPreGrant = true;
		}
		PendingWorldPingCooldownGrants.Remove(TrimmedSenderId);
	}

	if (!bConsumedPreGrant && WorldPingCooldownSeconds > 0.0f)
	{
		float DummyRemaining = 0.0f;
		if (!CheckAndConsumeWorldPingCooldown_Authority(TrimmedSenderId, CooldownNow, WorldPingCooldownSeconds, DummyRemaining)) return 0;
		PendingWorldPingCooldownGrants.Remove(TrimmedSenderId);
	}

	const float BaseDuration = DurationSeconds > 0.f ? DurationSeconds : Config.DefaultWorldPingDurationSeconds;
	const float SafeScale = FMath::IsFinite(Config.WorldPingDurationScale) ? FMath::Max(0.1f, Config.WorldPingDurationScale) : 1.0f;
	const float EffectiveDuration = FMath::Clamp(BaseDuration * SafeScale, 0.5f, 300.f);

	const FString SafeNickname = UMNA_IdentityLibrary::TruncateUtf16Safe(
		SenderNickname.TrimStartAndEnd(),
		MNA_LobbySpectatorPing_Private::MaxPingSenderNicknameLength);
	const FString SafeTargetLabel = IsValid(TargetActor)
		? UMNA_IdentityLibrary::TruncateUtf16Safe(TargetActor->GetName(), MNA_LobbySpectatorPing_Private::MaxPingTargetLabelLength)
		: FString();

	const FVector SafeNormal = SurfaceNormal.IsNearlyZero() ? FVector::UpVector : SurfaceNormal.GetSafeNormal();

	FMNA_WorldPingItem NewPing;
	NewPing.PingId = NextPingId++;
	NewPing.SenderStableId = TrimmedSenderId;
	NewPing.SenderNickname = SafeNickname.IsEmpty() ? TEXT("Player") : SafeNickname;
	NewPing.PingType = PingType;
	NewPing.WorldLocation = WorldLocation;
	NewPing.SurfaceNormal = SafeNormal;
	NewPing.TargetActor = TargetActor;
	NewPing.TargetLabel = SafeTargetLabel;
	NewPing.ServerTimestamp = PingWorldNow;
	NewPing.ExpiresServerTime = PingWorldNow + static_cast<double>(EffectiveDuration);
	NewPing.DurationSeconds = EffectiveDuration;

	// Update existing same-sender ping in-place to preserve FastArray ReplicationID and minimize replication churn
	int32 ExistingSenderIdx = INDEX_NONE;
	for (int32 i = 0; i < ActiveWorldPings.Items.Num(); ++i)
	{
		if (ActiveWorldPings.Items[i].SenderStableId == TrimmedSenderId)
		{
			ExistingSenderIdx = i;
			break;
		}
	}

	if (ExistingSenderIdx != INDEX_NONE)
	{
		ActiveWorldPings.Items[ExistingSenderIdx].CopyPayloadFrom(NewPing);
		ActiveWorldPings.MarkItemDirty(ActiveWorldPings.Items[ExistingSenderIdx]);
	}
	else
	{
		const int32 MaxPings = FMath::Max(1, Config.MaxActiveWorldPings);
		bool bEvicted = false;
		while (ActiveWorldPings.Items.Num() >= MaxPings)
		{
			ActiveWorldPings.Items.RemoveAt(0);
			bEvicted = true;
		}
		const int32 AddedIdx = ActiveWorldPings.Items.Add(NewPing);
		if (bEvicted) ActiveWorldPings.MarkArrayDirty();
		else ActiveWorldPings.MarkItemDirty(ActiveWorldPings.Items[AddedIdx]);
	}

	UpdateComponentTickState();
	OwnerActor->ForceNetUpdate();
	OnRep_ActiveWorldPings();

	if (World && !World->GetTimerManager().IsTimerActive(WorldPingExpirationTimerHandle))
	{
		World->GetTimerManager().SetTimer(
			WorldPingExpirationTimerHandle,
			this,
			&ThisClass::TickWorldPingExpiration,
			1.0f,
			true);
	}

	return NewPing.PingId;
}

bool UMNA_LobbyStateComponent::RemoveWorldPingBySender_Authority(const FString& SenderStableId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	const FString TrimmedSenderId = SenderStableId.TrimStartAndEnd();
	if (TrimmedSenderId.IsEmpty()) return false;

	const int32 RemovedCount = ActiveWorldPings.Items.RemoveAll([&TrimmedSenderId](const FMNA_WorldPingItem& Item)
	{
		return Item.SenderStableId == TrimmedSenderId;
	});

	if (RemovedCount <= 0) return false;

	ActiveWorldPings.MarkArrayDirty();
	if (ActiveWorldPings.Items.Num() == 0)
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(WorldPingExpirationTimerHandle);
	}

	UpdateComponentTickState();
	OwnerActor->ForceNetUpdate();
	OnRep_ActiveWorldPings();
	return true;
}

void UMNA_LobbyStateComponent::ClearAllWorldPings_Authority()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (ActiveWorldPings.Items.Num() == 0) return;

	ActiveWorldPings.Items.Empty();
	ActiveWorldPings.MarkArrayDirty();
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(WorldPingExpirationTimerHandle);

	UpdateComponentTickState();
	OwnerActor->ForceNetUpdate();
	OnRep_ActiveWorldPings();
}

void UMNA_LobbyStateComponent::TickWorldPingExpiration()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	UWorld* World = GetWorld();
	if (!World) return;

	const double CurrentTime = GetServerWorldTimeSecondsSafe();
	const int32 RemovedCount = ActiveWorldPings.Items.RemoveAll([CurrentTime](const FMNA_WorldPingItem& Item)
	{
		const double ExpiryTime = Item.ExpiresServerTime > 0.0
			? Item.ExpiresServerTime
			: (Item.ServerTimestamp + static_cast<double>(Item.DurationSeconds));
		return CurrentTime >= ExpiryTime;
	});

	if (ActiveWorldPings.Items.Num() == 0)
	{
		World->GetTimerManager().ClearTimer(WorldPingExpirationTimerHandle);
	}

	if (RemovedCount > 0)
	{
		ActiveWorldPings.MarkArrayDirty();
		UpdateComponentTickState();
		OwnerActor->ForceNetUpdate();
		OnRep_ActiveWorldPings();
	}
}

void UMNA_LobbyStateComponent::DestroySpawnedWorldPingActors()
{
	for (int32 i = SpawnedWorldPingActors.Num() - 1; i >= 0; --i)
	{
		AMNA_WorldPingActor* Beacon = SpawnedWorldPingActors[i];
		if (IsValid(Beacon) && !Beacon->IsActorBeingDestroyed()) Beacon->Destroy();
	}
	SpawnedWorldPingActors.Empty();
	UpdateComponentTickState();
}

void UMNA_LobbyStateComponent::SyncSpawnedWorldPingActors()
{
	for (int32 i = SpawnedWorldPingActors.Num() - 1; i >= 0; --i)
	{
		if (!IsValid(SpawnedWorldPingActors[i]) || SpawnedWorldPingActors[i]->IsActorBeingDestroyed())
		{
			SpawnedWorldPingActors.RemoveAtSwap(i);
		}
	}

	UWorld* World = GetWorld();
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!World || World->bIsTearingDown || World->GetNetMode() == NM_DedicatedServer ||
		!Config.bEnableWorldPingSystem || !Config.bAutoSpawnWorldPingActors || ActiveWorldPings.Items.Num() == 0)
	{
		if (SpawnedWorldPingActors.Num() > 0) DestroySpawnedWorldPingActors();
		return;
	}

	TSet<int32> ValidPingIds;
	TSet<FString> ValidSenderIds;
	ValidPingIds.Reserve(ActiveWorldPings.Items.Num());
	ValidSenderIds.Reserve(ActiveWorldPings.Items.Num());
	for (const FMNA_WorldPingItem& Item : ActiveWorldPings.Items)
	{
		ValidPingIds.Add(Item.PingId);
		if (!Item.SenderStableId.IsEmpty()) ValidSenderIds.Add(Item.SenderStableId);
	}

	// Retain beacons matching either an active PingId OR an active SenderStableId for seamless reuse
	for (int32 i = SpawnedWorldPingActors.Num() - 1; i >= 0; --i)
	{
		AMNA_WorldPingActor* Existing = SpawnedWorldPingActors[i];
		const bool bMatchesId = ValidPingIds.Contains(Existing->GetTrackedPingId());
		const bool bMatchesSender = !Existing->GetTrackedSenderStableId().IsEmpty() && ValidSenderIds.Contains(Existing->GetTrackedSenderStableId());
		if (!bMatchesId && !bMatchesSender)
		{
			Existing->Destroy();
			SpawnedWorldPingActors.RemoveAtSwap(i);
		}
	}

	const double CurrentServerTime = GetServerWorldTimeSecondsSafe();
	TSet<AMNA_WorldPingActor*> ClaimedActors;
	ClaimedActors.Reserve(ActiveWorldPings.Items.Num());

	for (const FMNA_WorldPingItem& Item : ActiveWorldPings.Items)
	{
		AMNA_WorldPingActor* MatchedActor = nullptr;
		for (AMNA_WorldPingActor* Candidate : SpawnedWorldPingActors)
		{
			if (!IsValid(Candidate) || ClaimedActors.Contains(Candidate)) continue;
			if (Candidate->GetTrackedPingId() == Item.PingId)
			{
				MatchedActor = Candidate;
				break;
			}
		}

		// Reuse same-sender beacon actor when player repositions their ping instead of destroying/respawning Actor + MIDs + RenderTarget
		if (!MatchedActor && !Item.SenderStableId.IsEmpty())
		{
			for (AMNA_WorldPingActor* Candidate : SpawnedWorldPingActors)
			{
				if (!IsValid(Candidate) || ClaimedActors.Contains(Candidate)) continue;
				if (Candidate->GetTrackedSenderStableId() == Item.SenderStableId)
				{
					MatchedActor = Candidate;
					break;
				}
			}
		}

		if (!MatchedActor)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			SpawnParams.ObjectFlags |= RF_Transient;
			MatchedActor = World->SpawnActor<AMNA_WorldPingActor>(
				AMNA_WorldPingActor::StaticClass(),
				FVector(Item.WorldLocation),
				FRotator::ZeroRotator,
				SpawnParams);
			if (MatchedActor) SpawnedWorldPingActors.Add(MatchedActor);
		}

		if (MatchedActor)
		{
			ClaimedActors.Add(MatchedActor);
			MatchedActor->UpdateFromPingItemAndStyle(Item, Config.ResolveWorldPingStyle(Item.PingType), CurrentServerTime);
		}
	}

	// Clean up any duplicate unclaimed beacon actors
	for (int32 i = SpawnedWorldPingActors.Num() - 1; i >= 0; --i)
	{
		AMNA_WorldPingActor* Beacon = SpawnedWorldPingActors[i];
		if (!ClaimedActors.Contains(Beacon))
		{
			if (IsValid(Beacon) && !Beacon->IsActorBeingDestroyed()) Beacon->Destroy();
			SpawnedWorldPingActors.RemoveAtSwap(i);
		}
	}
}

// --- Spectator Mode, Teammate View Cycling & Late-Join Spectator Holding ---

bool UMNA_LobbyStateComponent::ShouldHoldLateJoinerInSpectator(const FString& CandidateStableId) const
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableSpectatorSystem) return false;

	// Respect explicit host room customization so disabling late-join hold overrides global config=true
	const bool bHoldEnabled = bRoomBaseSettingsCustomized
		? RoomBaseSettings.bHoldLateJoinersInSpectator
		: Config.bHoldLateJoinersInSpectator;
	if (!bHoldEnabled) return false;

	const UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
	const bool bMatchActive = (LobbyPhase == EMNA_LobbyPhase::InGame) || (SessionSub && SessionSub->IsMatchInProgress());
	if (!bMatchActive) return false;

	const FString Trimmed = CandidateStableId.TrimStartAndEnd();
	if (!Trimmed.IsEmpty())
	{
		if (IsStableIdLobbyHost(Trimmed)) return false;
		if (HasPendingReconnectPawn(Trimmed)) return false;
		if (SessionSub && SessionSub->IsAllowedMatchPlayer(Trimmed)) return false;
	}
	return true;
}

void UMNA_LobbyStateComponent::ReassignSpectatorsWatchingStableId_Authority(
	const FString& TargetStableId,
	const AController* ExcludedController)
{
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const FString TrimmedTarget = TargetStableId.TrimStartAndEnd();
	if (TrimmedTarget.IsEmpty()) return;

	UWorld* World = GetWorld();
	if (!World) return;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* OtherPC = It->Get();
		if (!IsValid(OtherPC) || OtherPC == ExcludedController) continue;
		const UMNA_LobbyPlayerComponent* SpecComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(OtherPC);
		if (SpecComp && SpecComp->IsSpectating() && SpecComp->GetSpectatedTargetStableId() == TrimmedTarget)
		{
			CyclePlayerSpectatorTarget_Authority(OtherPC, 1);
		}
	}
}

void UMNA_LobbyStateComponent::CleanupSpectatorCacheForController_Authority(const AController* ExitingController)
{
	if (ExitingController)
	{
		LastPreSpectatorTransforms.Remove(const_cast<AController*>(ExitingController));
		LastPreSpectatorPawnClasses.Remove(const_cast<AController*>(ExitingController));
	}

	for (auto It = LastPreSpectatorTransforms.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = LastPreSpectatorPawnClasses.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !It.Value().IsValid()) It.RemoveCurrent();
	}
}

bool UMNA_LobbyStateComponent::EnterPlayerSpectator_Authority(APlayerController* TargetPC, bool bLateJoinHold)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !IsValid(TargetPC) || !TargetPC->PlayerState) return false;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableSpectatorSystem) return false;

	UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(TargetPC->PlayerState);
	if (!LobbyComp) return false;

	if (APawn* CurrentPawn = TargetPC->GetPawn())
	{
		if (IsValid(CurrentPawn) && !CurrentPawn->IsActorBeingDestroyed())
		{
			LastPreSpectatorTransforms.Add(TargetPC, CurrentPawn->GetActorTransform());
			LastPreSpectatorPawnClasses.Add(TargetPC, CurrentPawn->GetClass());
			TargetPC->UnPossess();
			CurrentPawn->Destroy();
		}
	}

	LobbyComp->SetSpectatorState_Authority(true, bLateJoinHold, TEXT(""), TEXT(""));
	CyclePlayerSpectatorTarget_Authority(TargetPC, 1);

	// Reassign any other spectators who were watching this player before they entered spectator mode
	const FString TargetStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPC).TrimStartAndEnd();
	if (!TargetStableId.IsEmpty())
	{
		ReassignSpectatorsWatchingStableId_Authority(TargetStableId, TargetPC);
	}

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		FString Nickname = TargetPC->PlayerState->GetPlayerName();
		if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(TargetPC))
		{
			if (!IdComp->GetVerifiedNickname().IsEmpty()) Nickname = IdComp->GetVerifiedNickname();
		}
		if (Nickname.IsEmpty()) Nickname = TEXT("Player");

		ChatState->SendSystemAnnouncement_Authority(
			bLateJoinHold
				? FString::Printf(TEXT("[观战等待] 玩家 %s 中途加入，已进入观战席等待房主部署上场。"), *Nickname)
				: FString::Printf(TEXT("[观战模式] 玩家 %s 已进入观战视角。"), *Nickname),
			false);
	}

	if (ActiveVoteSession.bIsActive && !bMandatoryUsedExplicitOverrideCount)
	{
		ReconcileActiveVoteRoster_Authority();
	}
	EvaluateReadyStateChange_Authority();
	NotifyLobbyRosterUpdated();
	return true;
}

bool UMNA_LobbyStateComponent::CyclePlayerSpectatorTarget_Authority(APlayerController* SpectatorPC, int32 Direction)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !IsValid(SpectatorPC) || !SpectatorPC->PlayerState) return false;

	UMNA_LobbyPlayerComponent* SpecComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(SpectatorPC->PlayerState);
	if (!SpecComp || !SpecComp->IsSpectating()) return false;

	const AGameStateBase* GS = Cast<AGameStateBase>(OwnerActor);
	if (!GS) return false;

	struct FTeammateViewCandidate
	{
		FString StableId;
		FString Nickname;
		APawn* Pawn = nullptr;
	};
	TArray<FTeammateViewCandidate> Candidates;

	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS) || PS == SpectatorPC->PlayerState || PS->IsActorBeingDestroyed() || PS->IsOnlyASpectator()) continue;
		const UMNA_LobbyPlayerComponent* OtherComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
		if (OtherComp && OtherComp->IsSpectating()) continue;

		APawn* CandidatePawn = PS->GetPawn();
		if (!IsValid(CandidatePawn))
		{
			if (AController* OwningCtrl = PS->GetOwningController()) CandidatePawn = OwningCtrl->GetPawn();
		}
		if (!IsValid(CandidatePawn) || CandidatePawn->IsActorBeingDestroyed()) continue;

		FString ResolvedId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd();
		if (ResolvedId.IsEmpty()) ResolvedId = PS->GetName();

		FString ResolvedNick;
		if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS))
		{
			ResolvedNick = IdComp->GetVerifiedNickname();
		}
		if (ResolvedNick.IsEmpty()) ResolvedNick = PS->GetPlayerName();
		if (ResolvedNick.IsEmpty()) ResolvedNick = UMNA_IdentityLibrary::FormatShortStableId(ResolvedId, 8);

		FTeammateViewCandidate Entry;
		Entry.StableId = ResolvedId;
		Entry.Nickname = ResolvedNick;
		Entry.Pawn = CandidatePawn;
		Candidates.Add(Entry);
	}

	if (Candidates.Num() == 0)
	{
		SpecComp->SetSpectatorState_Authority(true, SpecComp->IsWaitingForLateJoinDeploy(), TEXT(""), TEXT(""));
		SpectatorPC->SetViewTarget(SpectatorPC);
		if (!SpectatorPC->IsLocalController() && SpectatorPC->GetNetConnection() != nullptr)
		{
			if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(SpectatorPC))
			{
				ChatCtrl->ClientSyncSpectatorViewTarget(SpectatorPC, 0.15f);
			}
		}
		return false;
	}

	int32 CurrentIdx = INDEX_NONE;
	const FString& CurrentTargetId = SpecComp->GetSpectatedTargetStableId();
	for (int32 i = 0; i < Candidates.Num(); ++i)
	{
		if (Candidates[i].StableId == CurrentTargetId)
		{
			CurrentIdx = i;
			break;
		}
	}

	int32 NextIdx = 0;
	if (CurrentIdx == INDEX_NONE)
	{
		NextIdx = (Direction >= 0) ? 0 : (Candidates.Num() - 1);
	}
	else if (Direction == 0)
	{
		NextIdx = CurrentIdx;
	}
	else
	{
		const int32 Step = (Direction > 0) ? 1 : -1;
		NextIdx = (CurrentIdx + Step + Candidates.Num()) % Candidates.Num();
	}

	const FTeammateViewCandidate& Selected = Candidates[NextIdx];
	SpecComp->SetSpectatorState_Authority(true, SpecComp->IsWaitingForLateJoinDeploy(), Selected.StableId, Selected.Nickname);
	const bool bHasRealViewerEndpoint = (SpectatorPC->GetLocalPlayer() != nullptr) || (SpectatorPC->GetNetConnection() != nullptr);
	const float EffectiveBlendTime = bHasRealViewerEndpoint ? 0.2f : 0.0f;
	SpectatorPC->SetViewTargetWithBlend(Selected.Pawn, EffectiveBlendTime);
	if (!SpectatorPC->IsLocalController() && SpectatorPC->GetNetConnection() != nullptr)
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(SpectatorPC))
		{
			ChatCtrl->ClientSyncSpectatorViewTarget(Selected.Pawn, 0.2f);
		}
	}
	return true;
}

bool UMNA_LobbyStateComponent::ExitPlayerSpectatorAndSpawn_Authority(APlayerController* TargetPC, bool bAllowExitLateJoinHold)
{
	AActor* OwnerActor = GetOwner();
	UWorld* World = GetWorld();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !World || !IsValid(TargetPC) || !TargetPC->PlayerState) return false;

	UMNA_LobbyPlayerComponent* SpecComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(TargetPC->PlayerState);
	if (!SpecComp || !SpecComp->IsSpectating()) return false;
	if (SpecComp->IsWaitingForLateJoinDeploy() && !bAllowExitLateJoinHold) return false;

	// Spawn and possess a valid playable Pawn FIRST before clearing spectator state (prevents softlock on spawn failure)
	if (AGameModeBase* GM = World->GetAuthGameMode())
	{
		GM->RestartPlayer(TargetPC);
	}

	if (!IsValid(TargetPC->GetPawn()))
	{
		FTransform SpawnTransform = FTransform::Identity;
		if (const FTransform* SavedTransform = LastPreSpectatorTransforms.Find(TargetPC))
		{
			SpawnTransform = *SavedTransform;
		}
		else if (const AGameStateBase* GS = Cast<AGameStateBase>(OwnerActor))
		{
			for (const APlayerState* OtherPS : GS->PlayerArray)
			{
				if (IsValid(OtherPS) && OtherPS != TargetPC->PlayerState && IsValid(OtherPS->GetPawn()))
				{
					SpawnTransform = OtherPS->GetPawn()->GetActorTransform();
					SpawnTransform.AddToTranslation(FVector(-180.0f, 120.0f, 0.0f));
					break;
				}
			}
		}

		UClass* FallbackPawnClass = nullptr;
		if (const TWeakObjectPtr<UClass>* SavedClassPtr = LastPreSpectatorPawnClasses.Find(TargetPC))
		{
			UClass* CandidateClass = SavedClassPtr->Get();
			if (IsValid(CandidateClass) && CandidateClass->IsChildOf(APawn::StaticClass()))
			{
				FallbackPawnClass = CandidateClass;
			}
		}
		if (!FallbackPawnClass && World->GetAuthGameMode() && World->GetAuthGameMode()->DefaultPawnClass)
		{
			FallbackPawnClass = World->GetAuthGameMode()->DefaultPawnClass.Get();
		}
		if (!FallbackPawnClass) FallbackPawnClass = ADefaultPawn::StaticClass();

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		if (APawn* SpawnedPawn = World->SpawnActor<APawn>(FallbackPawnClass, SpawnTransform, SpawnParams))
		{
			TargetPC->Possess(SpawnedPawn);
		}
	}

	APawn* ActivePawn = TargetPC->GetPawn();
	if (!IsValid(ActivePawn) || ActivePawn->IsActorBeingDestroyed()) return false;

	// Only clear spectator state and pre-spectator cache AFTER Pawn spawn & possession succeeded
	SpecComp->SetSpectatorState_Authority(false, false, TEXT(""), TEXT(""));
	LastPreSpectatorTransforms.Remove(TargetPC);
	LastPreSpectatorPawnClasses.Remove(TargetPC);

	if (UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this))
	{
		const FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPC).TrimStartAndEnd();
		if (!StableId.IsEmpty()) SessionSub->RegisterLobbyMember(StableId);
		if (TargetPC->PlayerState->GetUniqueId().IsValid())
		{
			SessionSub->RegisterLobbyMember(TargetPC->PlayerState->GetUniqueId()->ToString().TrimStartAndEnd());
		}
	}

	TargetPC->SetViewTarget(ActivePawn);
	if (!TargetPC->IsLocalController() && TargetPC->GetNetConnection() != nullptr)
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(TargetPC))
		{
			ChatCtrl->ClientSyncSpectatorViewTarget(ActivePawn, 0.15f);
		}
	}

	if (ActiveVoteSession.bIsActive && !bMandatoryUsedExplicitOverrideCount)
	{
		ReconcileActiveVoteRoster_Authority();
	}
	EvaluateReadyStateChange_Authority();
	NotifyLobbyRosterUpdated();
	return true;
}

int32 UMNA_LobbyStateComponent::DeployWaitingSpectators_Authority(AController* RequestingController)
{
	AActor* OwnerActor = GetOwner();
	UWorld* World = GetWorld();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !World) return 0;
	if (RequestingController != nullptr && !HasControllerManagePrivilege(RequestingController, false)) return 0;

	int32 DeployedCount = 0;
	TArray<APlayerController*> TargetControllers;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PC = It->Get()) TargetControllers.AddUnique(PC);
	}
	if (const AGameStateBase* GS = Cast<AGameStateBase>(OwnerActor))
	{
		for (APlayerState* PS : GS->PlayerArray)
		{
			if (!IsValid(PS)) continue;
			if (APlayerController* OwningPC = Cast<APlayerController>(PS->GetOwningController())) TargetControllers.AddUnique(OwningPC);
			else if (APlayerController* OwnerPC = Cast<APlayerController>(PS->GetOwner())) TargetControllers.AddUnique(OwnerPC);
		}
	}

	for (APlayerController* PC : TargetControllers)
	{
		if (!IsValid(PC) || !PC->PlayerState) continue;
		const UMNA_LobbyPlayerComponent* SpecComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState);
		if (SpecComp && SpecComp->IsSpectating() && SpecComp->IsWaitingForLateJoinDeploy())
		{
			if (ExitPlayerSpectatorAndSpawn_Authority(PC, true)) ++DeployedCount;
		}
	}

	if (DeployedCount > 0)
	{
		if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
		{
			ChatState->SendSystemAnnouncement_Authority(
				FString::Printf(TEXT("[观战部署] 房主已将 %d 名观战席玩家部署上场！"), DeployedCount),
				true);
		}
	}
	return DeployedCount;
}

int32 UMNA_LobbyStateComponent::GetWaitingSpectatorCount() const
{
	const AGameStateBase* GS = Cast<AGameStateBase>(GetOwner());
	if (!GS) return 0;

	int32 WaitingCount = 0;
	for (const APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS) || PS->IsActorBeingDestroyed()) continue;
		const UMNA_LobbyPlayerComponent* SpecComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
		if (SpecComp && SpecComp->IsSpectating() && SpecComp->IsWaitingForLateJoinDeploy()) ++WaitingCount;
	}
	return WaitingCount;
}
