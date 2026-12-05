// Copyright Cooker Team. All Rights Reserved.

#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace MNA_LobbyVoting_Private
{
	constexpr int32 MaxVoteTopicTitleLength = 128;
	constexpr int32 MaxVoteTargetPayloadLength = 128;
	constexpr int32 MaxVoteInitiatorNicknameLength = 48;
	constexpr int32 MaxOverrideRequiredVoters = 64;
}

bool UMNA_LobbyStateComponent::IsPlayerEligibleVoter(const APlayerState* PlayerState)
{
	if (!IsValid(PlayerState) || PlayerState->IsActorBeingDestroyed() || PlayerState->IsOnlyASpectator()) return false;
	const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState);
	if (LobbyComp && LobbyComp->IsSpectating()) return false;
	return true;
}

int32 UMNA_LobbyStateComponent::CountEligibleVoters() const
{
	const AGameStateBase* GS = Cast<AGameStateBase>(GetOwner());
	if (!GS) return 1;

	int32 Count = 0;
	for (const APlayerState* PS : GS->PlayerArray)
	{
		if (IsPlayerEligibleVoter(PS)) ++Count;
	}
	return FMath::Max(1, Count);
}

void UMNA_LobbyStateComponent::GatherEligibleConnectedVoterIds(
	TArray<FString>& OutVoterIds,
	const APlayerState* ExcludedPlayerState) const
{
	OutVoterIds.Reset();
	const AGameStateBase* GS = Cast<AGameStateBase>(GetOwner());
	if (!GS) return;

	for (const APlayerState* PS : GS->PlayerArray)
	{
		if (PS == ExcludedPlayerState || !IsPlayerEligibleVoter(PS)) continue;
		const FString PlayerId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd();
		if (!PlayerId.IsEmpty()) OutVoterIds.AddUnique(PlayerId);
	}
}

bool UMNA_LobbyStateComponent::IsMandatoryVoteActive() const
{
	return ActiveVoteSession.bIsActive && ActiveVoteSession.bIsMandatoryBlocking;
}

bool UMNA_LobbyStateComponent::IsWorldPausedByMandatoryVote() const
{
	return bWorldPausedByMandatoryVote;
}

int32 UMNA_LobbyStateComponent::GetVoteRemainingSeconds() const
{
	if (!ActiveVoteSession.bIsActive || ActiveVoteSession.bNoTimeLimit) return 0;
	if (ActiveVoteSession.EndServerWorldTimeSeconds > 0.0)
	{
		const double ServerNow = GetServerWorldTimeSecondsSafe();
		if (ServerNow > 0.0) return FMath::Max(0, FMath::CeilToInt(ActiveVoteSession.EndServerWorldTimeSeconds - ServerNow));
	}
	return FMath::Max(0, ActiveVoteSession.RemainingSeconds);
}

void UMNA_LobbyStateComponent::ApplyMandatoryVotePause_Authority(const APlayerState* ExcludedPlayerState)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	UWorld* World = GetWorld();
	if (!World) return;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PC = It->Get())
		{
			UMNA_IdentityLibrary::EnableControllerFullTickWhenPaused(PC, true);
		}
	}

	APlayerState* PauserPS = nullptr;
	const AGameStateBase* GS = World->GetGameState() ? World->GetGameState() : Cast<AGameStateBase>(OwnerActor);
	if (GS)
	{
		for (APlayerState* PS : GS->PlayerArray)
		{
			if (IsValid(PS) && PS != ExcludedPlayerState && !PS->IsActorBeingDestroyed())
			{
				PauserPS = PS;
				break;
			}
		}
	}

	if (!PauserPS)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (APlayerController* PC = It->Get())
			{
				if (IsValid(PC->PlayerState) && PC->PlayerState != ExcludedPlayerState && !PC->PlayerState->IsActorBeingDestroyed())
				{
					PauserPS = PC->PlayerState;
					break;
				}
			}
		}
	}

	if (AWorldSettings* WS = World->GetWorldSettings())
	{
		World->PauseDelay = 0.0f;
		if (PauserPS && WS->GetPauserPlayerState() != PauserPS)
		{
			WS->SetPauserPlayerState(PauserPS);
			WS->ForceNetUpdate();
		}
		MandatoryVotePauserPS = PauserPS;
	}
}

void UMNA_LobbyStateComponent::ClearMandatoryVotePause_Authority()
{
	const bool bWasPausedByMandatoryVote = bWorldPausedByMandatoryVote || MandatoryVotePauserPS.IsValid();
	bWorldPausedByMandatoryVote = false;
	MandatoryVotePauserPS.Reset();
	LastPausedGraceWallTime = -1.0;
	PausedGraceAccumulatedSeconds = 0.0;

	if (!bWasPausedByMandatoryVote) return;

	AActor* OwnerActor = GetOwner();
	if (OwnerActor && OwnerActor->HasAuthority())
	{
		if (UWorld* World = GetWorld())
		{
			if (AWorldSettings* WS = World->GetWorldSettings())
			{
				if (WS->GetPauserPlayerState() != nullptr)
				{
					WS->SetPauserPlayerState(nullptr);
					WS->ForceNetUpdate();
				}
			}
		}

		if (!OwnerActor->IsActorBeingDestroyed())
		{
			if (ActiveDisconnectedRecords.Items.Num() > 0)
			{
				ActiveDisconnectedRecords.MarkArrayDirty();
				OnRep_ActiveDisconnectedRecords();
			}
			OwnerActor->ForceNetUpdate();
			OnRep_WorldPausedByMandatoryVote();
		}
	}
}

void UMNA_LobbyStateComponent::ReconcileActiveVoteRoster_Authority(
	const APlayerState* ExcludedPlayerState,
	const FString& ExplicitDisconnectedStableId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !ActiveVoteSession.bIsActive) return;

	TArray<FString> CurrentConnectedIds;
	GatherEligibleConnectedVoterIds(CurrentConnectedIds, ExcludedPlayerState);

	const FString TrimmedDisconnected = ExplicitDisconnectedStableId.TrimStartAndEnd();
	if (!TrimmedDisconnected.IsEmpty()) CurrentConnectedIds.Remove(TrimmedDisconnected);

	if (CurrentConnectedIds.Num() == 0)
	{
		ResolveVoteSession_Authority(EMNA_VoteResult::Cancelled);
		return;
	}

	const TArray<FString> PrevTrackedIds = TrackedMandatoryVoterIds;
	const TArray<FString> PrevYesIds = ActiveVoteSession.YesVoterIds;
	const TArray<FString> PrevNoIds = ActiveVoteSession.NoVoterIds;
	const int32 PrevRequiredCount = ActiveVoteSession.RequiredVoterCount;

	const bool bHoldGraceVoters = ActiveVoteSession.bIsMandatoryBlocking && !ActiveVoteSession.bAllowDisconnectShrink;
	if (!TrimmedDisconnected.IsEmpty() && !(bHoldGraceVoters && HasPendingReconnectPawn(TrimmedDisconnected)))
	{
		ActiveVoteSession.YesVoterIds.Remove(TrimmedDisconnected);
		ActiveVoteSession.NoVoterIds.Remove(TrimmedDisconnected);
	}

	TArray<FString> NextTrackedIds;
	NextTrackedIds.Reserve(CurrentConnectedIds.Num() + TrackedMandatoryVoterIds.Num());

	for (const FString& PreviouslyTracked : TrackedMandatoryVoterIds)
	{
		if (CurrentConnectedIds.Contains(PreviouslyTracked))
		{
			NextTrackedIds.AddUnique(PreviouslyTracked);
			continue;
		}
		if (bHoldGraceVoters && HasPendingReconnectPawn(PreviouslyTracked))
		{
			NextTrackedIds.AddUnique(PreviouslyTracked);
			continue;
		}

		ActiveVoteSession.YesVoterIds.Remove(PreviouslyTracked);
		ActiveVoteSession.NoVoterIds.Remove(PreviouslyTracked);
	}

	for (const FString& ConnectedId : CurrentConnectedIds)
	{
		NextTrackedIds.AddUnique(ConnectedId);
	}
	if (bHoldGraceVoters && !TrimmedDisconnected.IsEmpty() && HasPendingReconnectPawn(TrimmedDisconnected))
	{
		NextTrackedIds.AddUnique(TrimmedDisconnected);
	}

	if (TrackedMandatoryVoterIds.Num() > 0 || NextTrackedIds.Num() > 0)
	{
		TrackedMandatoryVoterIds = MoveTemp(NextTrackedIds);
		const int32 EffectivePoolCount = FMath::Max(1, TrackedMandatoryVoterIds.Num());
		if (bMandatoryUsedExplicitOverrideCount)
		{
			ActiveVoteSession.RequiredVoterCount = FMath::Max(1, FMath::Min(ActiveVoteSession.RequiredVoterCount, EffectivePoolCount));
		}
		else
		{
			ActiveVoteSession.RequiredVoterCount = EffectivePoolCount;
		}
	}

	if (ActiveVoteSession.bIsMandatoryBlocking && bWorldPausedByMandatoryVote)
	{
		if (UWorld* World = GetWorld())
		{
			if (AWorldSettings* WS = World->GetWorldSettings())
			{
				const APlayerState* CurrentPauser = WS->GetPauserPlayerState();
				if (!IsValid(CurrentPauser) || CurrentPauser == ExcludedPlayerState || CurrentPauser->IsActorBeingDestroyed())
				{
					ApplyMandatoryVotePause_Authority(ExcludedPlayerState);
				}
			}
		}
	}

	const bool bStateChanged = (PrevTrackedIds != TrackedMandatoryVoterIds) ||
		(PrevYesIds != ActiveVoteSession.YesVoterIds) ||
		(PrevNoIds != ActiveVoteSession.NoVoterIds) ||
		(PrevRequiredCount != ActiveVoteSession.RequiredVoterCount);

	if (bStateChanged)
	{
		OwnerActor->ForceNetUpdate();
		OnRep_ActiveVoteSession();
		EvaluateVoteResolution_Authority();
	}
}

void UMNA_LobbyStateComponent::MigrateVoterStableId_Authority(const FString& OldStableId, const FString& NewStableId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !ActiveVoteSession.bIsActive) return;

	const FString TrimmedOld = OldStableId.TrimStartAndEnd();
	const FString TrimmedNew = NewStableId.TrimStartAndEnd();
	if (TrimmedOld.IsEmpty() || TrimmedNew.IsEmpty() || TrimmedOld == TrimmedNew) return;

	auto ReplaceIdInArray = [&TrimmedOld, &TrimmedNew](TArray<FString>& TargetArray) -> bool
	{
		bool bModified = false;
		for (int32 i = TargetArray.Num() - 1; i >= 0; --i)
		{
			if (TargetArray[i] == TrimmedOld)
			{
				TargetArray.RemoveAt(i);
				bModified = true;
			}
		}
		if (bModified) TargetArray.AddUnique(TrimmedNew);
		return bModified;
	};

	bool bChanged = false;
	bChanged |= ReplaceIdInArray(TrackedMandatoryVoterIds);

	// Preserve strict mutual exclusion between YesVoterIds and NoVoterIds
	const bool bNewInYes = ActiveVoteSession.YesVoterIds.Contains(TrimmedNew);
	const bool bNewInNo = ActiveVoteSession.NoVoterIds.Contains(TrimmedNew);
	const bool bOldInYes = ActiveVoteSession.YesVoterIds.Remove(TrimmedOld) > 0;
	const bool bOldInNo = ActiveVoteSession.NoVoterIds.Remove(TrimmedOld) > 0;

	if (bOldInYes)
	{
		bChanged = true;
		if (!bNewInNo) ActiveVoteSession.YesVoterIds.AddUnique(TrimmedNew);
	}
	if (bOldInNo)
	{
		bChanged = true;
		if (!bNewInYes && !ActiveVoteSession.YesVoterIds.Contains(TrimmedNew))
		{
			ActiveVoteSession.NoVoterIds.AddUnique(TrimmedNew);
		}
	}

	if (ActiveVoteSession.InitiatorStableId == TrimmedOld)
	{
		ActiveVoteSession.InitiatorStableId = TrimmedNew;
		bChanged = true;
	}

	// Only migrate TargetPayload for KickPlayer votes (never corrupt MapTravel/Custom payloads)
	if (ActiveVoteSession.VoteType == EMNA_VoteType::KickPlayer && ActiveVoteSession.TargetPayload == TrimmedOld)
	{
		ActiveVoteSession.TargetPayload = TrimmedNew;
		bChanged = true;
	}

	if (bChanged)
	{
		OwnerActor->ForceNetUpdate();
		OnRep_ActiveVoteSession();
	}
}

bool UMNA_LobbyStateComponent::StartMandatoryVoteSession_Authority(
	EMNA_VoteType VoteType,
	const FString& TopicTitle,
	const FString& TargetPayload,
	const FString& InitiatorStableId,
	const FString& InitiatorNickname,
	int32 OverrideRequiredVoters)
{
	FMNA_MandatoryVoteOptions Options;
	Options.VoteType = VoteType;
	Options.TopicTitle = TopicTitle;
	Options.TargetPayload = TargetPayload;
	Options.InitiatorStableId = InitiatorStableId;
	Options.InitiatorNickname = InitiatorNickname;
	Options.OverrideRequiredVoters = OverrideRequiredVoters;
	return StartMandatoryVoteSessionWithOptions_Authority(Options);
}

bool UMNA_LobbyStateComponent::StartMandatoryVoteSessionWithOptions_Authority(const FMNA_MandatoryVoteOptions& Options)
{
	return StartMandatoryVoteSessionInternal_Authority(Options, Options.bAuthoritySystemInitiated);
}

bool UMNA_LobbyStateComponent::StartMandatoryVoteSession_System(const FMNA_MandatoryVoteOptions& Options)
{
	FMNA_MandatoryVoteOptions SystemOptions = Options;
	SystemOptions.bAuthoritySystemInitiated = true;
	return StartMandatoryVoteSessionInternal_Authority(SystemOptions, true);
}

bool UMNA_LobbyStateComponent::StartMandatoryVoteSessionInternal_Authority(
	const FMNA_MandatoryVoteOptions& Options,
	bool bIsTrustedSystemCall)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableCollectiveVoteSystem || !Config.bEnableMandatoryBlockingVote) return false;
	if (Options.VoteType == EMNA_VoteType::KickPlayer && !Config.bEnableVoteKick) return false;

	const FString TrimmedInitiator = Options.InitiatorStableId.TrimStartAndEnd();
	if (!bIsTrustedSystemCall)
	{
		if (TrimmedInitiator.IsEmpty()) return false;
		const APlayerState* InitiatorPS = FindConnectedPlayerStateByStableId(TrimmedInitiator);
		if (!InitiatorPS || !IsPlayerEligibleVoter(InitiatorPS)) return false;
		if (!CanPlayerInitiateVote(TrimmedInitiator)) return false;
		if (!IsStableIdManagePrivileged(TrimmedInitiator, false)) return false;
	}

	const FString TrimmedPayload = UMNA_IdentityLibrary::TruncateUtf16Safe(
		Options.TargetPayload.TrimStartAndEnd(),
		MNA_LobbyVoting_Private::MaxVoteTargetPayloadLength);
	if (Options.VoteType == EMNA_VoteType::KickPlayer)
	{
		if (TrimmedPayload.IsEmpty()) return false;
		if (!bIsTrustedSystemCall && TrimmedPayload == TrimmedInitiator) return false;
		if (IsStableIdLobbyHost(TrimmedPayload) || IsStableIdProtectedServerHost(TrimmedPayload)) return false;
		if (!FindConnectedPlayerStateByStableId(TrimmedPayload)) return false;
	}

	if (ActiveVoteSession.bIsActive)
	{
		if (Options.bPreemptNonMandatoryVote && !ActiveVoteSession.bIsMandatoryBlocking)
		{
			CancelVoteSession_Authority();
		}
		else return false;
	}
	if (ActiveVoteSession.bIsActive) return false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(VoteTimerHandle);
	}

	bMandatoryUsedExplicitOverrideCount = (Options.OverrideRequiredVoters > 0);
	GatherEligibleConnectedVoterIds(TrackedMandatoryVoterIds);

	const int32 MaxPossibleVoters = TrackedMandatoryVoterIds.Num() > 0
		? FMath::Min(MNA_LobbyVoting_Private::MaxOverrideRequiredVoters, TrackedMandatoryVoterIds.Num())
		: MNA_LobbyVoting_Private::MaxOverrideRequiredVoters;
	const int32 EligibleVoters = Options.OverrideRequiredVoters > 0
		? FMath::Clamp(Options.OverrideRequiredVoters, 1, FMath::Max(1, MaxPossibleVoters))
		: (TrackedMandatoryVoterIds.Num() > 0 ? TrackedMandatoryVoterIds.Num() : CountEligibleVoters());

	const FString SafeTopic = UMNA_IdentityLibrary::TruncateUtf16Safe(
		Options.TopicTitle.TrimStartAndEnd(),
		MNA_LobbyVoting_Private::MaxVoteTopicTitleLength);
	const FString SafeNickname = UMNA_IdentityLibrary::TruncateUtf16Safe(
		Options.InitiatorNickname.TrimStartAndEnd(),
		MNA_LobbyVoting_Private::MaxVoteInitiatorNicknameLength);

	const bool bActuallyPaused = Options.bPauseWorld && Config.bPauseWorldDuringMandatoryVote;

	ActiveVoteSession = FMNA_VoteSessionState();
	ActiveVoteSession.VoteId = NextVoteId++;
	ActiveVoteSession.bIsActive = true;
	ActiveVoteSession.bIsMandatoryBlocking = true;
	ActiveVoteSession.bNoTimeLimit = true;
	ActiveVoteSession.bPauseWorld = bActuallyPaused;
	ActiveVoteSession.bAllowDisconnectShrink = Options.bAllowDisconnectShrink;
	ActiveVoteSession.VoteType = Options.VoteType;
	ActiveVoteSession.TopicTitle = SafeTopic.IsEmpty()
		? ((Options.VoteType == EMNA_VoteType::ReadyCheck) ? TEXT("全员就位强制确认") : TEXT("是否同意执行当前团队决策？"))
		: SafeTopic;
	ActiveVoteSession.TargetPayload = TrimmedPayload;
	ActiveVoteSession.InitiatorStableId = TrimmedInitiator;
	ActiveVoteSession.InitiatorNickname = SafeNickname.IsEmpty() ? TEXT("系统") : SafeNickname;
	ActiveVoteSession.RemainingSeconds = 0;
	ActiveVoteSession.EndServerWorldTimeSeconds = 0.0;
	ActiveVoteSession.RequiredVoterCount = FMath::Max(1, EligibleVoters);
	ActiveVoteSession.YesVoterIds.Reset();
	ActiveVoteSession.NoVoterIds.Reset();
	ActiveVoteSession.LastResult = EMNA_VoteResult::None;

	if (bActuallyPaused)
	{
		bWorldPausedByMandatoryVote = true;
		ApplyMandatoryVotePause_Authority();
	}
	else
	{
		bWorldPausedByMandatoryVote = false;
	}

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		const FString PauseNote = bWorldPausedByMandatoryVote
			? TEXT("世界时间已暂停，无时间限制，请全员在弹窗中完成投票")
			: TEXT("无时间限制，请全员在弹窗中完成投票");
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("[强制表决] %s 发起了强制锁屏表决「%s」（%s）。"),
				*ActiveVoteSession.InitiatorNickname,
				*ActiveVoteSession.TopicTitle,
				*PauseNote),
			true);
	}

	UpdateComponentTickState();
	OwnerActor->ForceNetUpdate();
	OnRep_WorldPausedByMandatoryVote();
	OnRep_ActiveVoteSession();
	return true;
}

bool UMNA_LobbyStateComponent::StartVoteSession_Authority(
	EMNA_VoteType VoteType,
	const FString& TopicTitle,
	const FString& TargetPayload,
	const FString& InitiatorStableId,
	const FString& InitiatorNickname,
	int32 DurationSeconds,
	int32 OverrideRequiredVoters)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;
	if (ActiveVoteSession.bIsActive) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableCollectiveVoteSystem) return false;
	if (VoteType == EMNA_VoteType::KickPlayer && !Config.bEnableVoteKick) return false;

	const FString TrimmedInitiator = InitiatorStableId.TrimStartAndEnd();
	if (TrimmedInitiator.IsEmpty()) return false;

	const APlayerState* InitiatorPS = FindConnectedPlayerStateByStableId(TrimmedInitiator);
	if (!InitiatorPS || !IsPlayerEligibleVoter(InitiatorPS)) return false;
	if (!CanPlayerInitiateVote(TrimmedInitiator)) return false;

	const FString TrimmedPayload = UMNA_IdentityLibrary::TruncateUtf16Safe(
		TargetPayload.TrimStartAndEnd(),
		MNA_LobbyVoting_Private::MaxVoteTargetPayloadLength);
	if (VoteType == EMNA_VoteType::KickPlayer)
	{
		if (TrimmedPayload.IsEmpty() || TrimmedPayload == TrimmedInitiator) return false;
		if (IsStableIdLobbyHost(TrimmedPayload) || IsStableIdProtectedServerHost(TrimmedPayload)) return false;
		if (!FindConnectedPlayerStateByStableId(TrimmedPayload)) return false;
	}

	bMandatoryUsedExplicitOverrideCount = (OverrideRequiredVoters > 0);
	GatherEligibleConnectedVoterIds(TrackedMandatoryVoterIds);

	const int32 MaxPossibleVoters = TrackedMandatoryVoterIds.Num() > 0
		? FMath::Min(MNA_LobbyVoting_Private::MaxOverrideRequiredVoters, TrackedMandatoryVoterIds.Num())
		: MNA_LobbyVoting_Private::MaxOverrideRequiredVoters;
	const int32 EligibleVoters = OverrideRequiredVoters > 0
		? FMath::Clamp(OverrideRequiredVoters, 1, FMath::Max(1, MaxPossibleVoters))
		: CountEligibleVoters();

	const int32 BaseDuration = DurationSeconds > 0 ? DurationSeconds : Config.DefaultVoteDurationSeconds;
	const float VoteScale = FMath::IsFinite(Config.VoteDurationScale) ? FMath::Max(0.1f, Config.VoteDurationScale) : 1.0f;
	const int32 ScaledDuration = FMath::RoundToInt(static_cast<float>(BaseDuration) * VoteScale);
	const int32 ClampedDuration = FMath::Clamp(ScaledDuration, 3, 600);
	const double ServerNow = GetServerWorldTimeSecondsSafe();

	const FString SafeTopic = UMNA_IdentityLibrary::TruncateUtf16Safe(
		TopicTitle.TrimStartAndEnd(),
		MNA_LobbyVoting_Private::MaxVoteTopicTitleLength);
	const FString SafeNickname = UMNA_IdentityLibrary::TruncateUtf16Safe(
		InitiatorNickname.TrimStartAndEnd(),
		MNA_LobbyVoting_Private::MaxVoteInitiatorNicknameLength);

	ActiveVoteSession = FMNA_VoteSessionState();
	ActiveVoteSession.VoteId = NextVoteId++;
	ActiveVoteSession.bIsActive = true;
	ActiveVoteSession.bIsMandatoryBlocking = false;
	ActiveVoteSession.bNoTimeLimit = false;
	ActiveVoteSession.bPauseWorld = false;
	ActiveVoteSession.bAllowDisconnectShrink = true;
	ActiveVoteSession.VoteType = VoteType;
	ActiveVoteSession.TopicTitle = SafeTopic.IsEmpty() ? TEXT("全员就绪确认") : SafeTopic;
	ActiveVoteSession.TargetPayload = TrimmedPayload;
	ActiveVoteSession.InitiatorStableId = TrimmedInitiator;
	ActiveVoteSession.InitiatorNickname = SafeNickname.IsEmpty() ? TEXT("Player") : SafeNickname;
	ActiveVoteSession.RemainingSeconds = ClampedDuration;
	ActiveVoteSession.EndServerWorldTimeSeconds = (ServerNow > 0.0) ? (ServerNow + static_cast<double>(ClampedDuration)) : 0.0;
	ActiveVoteSession.RequiredVoterCount = FMath::Max(1, EligibleVoters);
	ActiveVoteSession.YesVoterIds.Add(TrimmedInitiator);
	ActiveVoteSession.LastResult = EMNA_VoteResult::None;

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("[发起投票] %s 发起了「%s」，请输入 /yes 同意 或 /no 反对（剩余 %d 秒）。"),
				*ActiveVoteSession.InitiatorNickname,
				*ActiveVoteSession.TopicTitle,
				ActiveVoteSession.RemainingSeconds),
			false);
	}

	UpdateComponentTickState();
	OwnerActor->ForceNetUpdate();
	OnRep_ActiveVoteSession();

	// Immediately evaluate in case RequiredVoterCount == 1
	EvaluateVoteResolution_Authority();

	if (ActiveVoteSession.bIsActive)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				VoteTimerHandle,
				this,
				&ThisClass::TickVoteTimer,
				1.0f,
				true);
		}
	}

	return true;
}

bool UMNA_LobbyStateComponent::CastVote_Authority(const FString& VoterStableId, bool bApprove)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableCollectiveVoteSystem) return false;
	if (!ActiveVoteSession.bIsActive) return false;

	const FString TrimmedVoter = VoterStableId.TrimStartAndEnd();
	if (TrimmedVoter.IsEmpty()) return false;

	// Enforce that voter is actually connected and eligible (blocks ghost ID & spectator voting)
	const APlayerState* VoterPS = FindConnectedPlayerStateByStableId(TrimmedVoter);
	if (!VoterPS || !IsPlayerEligibleVoter(VoterPS)) return false;

	if (ActiveVoteSession.YesVoterIds.Contains(TrimmedVoter) || ActiveVoteSession.NoVoterIds.Contains(TrimmedVoter)) return false;

	if (bApprove) ActiveVoteSession.YesVoterIds.Add(TrimmedVoter);
	else ActiveVoteSession.NoVoterIds.Add(TrimmedVoter);

	OwnerActor->ForceNetUpdate();
	OnRep_ActiveVoteSession();
	EvaluateVoteResolution_Authority();
	return true;
}

void UMNA_LobbyStateComponent::CancelVoteSession_Authority()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (!ActiveVoteSession.bIsActive) return;

	ResolveVoteSession_Authority(EMNA_VoteResult::Cancelled);
}

void UMNA_LobbyStateComponent::CancelActiveVote_Authority()
{
	CancelVoteSession_Authority();
}

void UMNA_LobbyStateComponent::EvaluateVoteResolution_Authority()
{
	if (!ActiveVoteSession.bIsActive) return;

	const int32 TotalRequired = FMath::Max(1, ActiveVoteSession.RequiredVoterCount);
	const int32 YesCount = ActiveVoteSession.YesVoterIds.Num();
	const int32 NoCount = ActiveVoteSession.NoVoterIds.Num();

	if (ActiveVoteSession.VoteType == EMNA_VoteType::ReadyCheck)
	{
		// Ready Check requires unanimous approval; any 'No' immediately fails the check
		if (NoCount > 0)
		{
			ResolveVoteSession_Authority(EMNA_VoteResult::Failed);
			return;
		}
		if (YesCount >= TotalRequired)
		{
			ResolveVoteSession_Authority(EMNA_VoteResult::Passed);
			return;
		}
	}
	else
	{
		// Majority vote (strictly > 50% Yes to pass)
		const int32 MajorityThreshold = (TotalRequired / 2) + 1;
		if (YesCount >= MajorityThreshold)
		{
			ResolveVoteSession_Authority(EMNA_VoteResult::Passed);
			return;
		}
		const int32 RemainingUndecided = FMath::Max(0, TotalRequired - YesCount - NoCount);
		if (YesCount + RemainingUndecided < MajorityThreshold)
		{
			ResolveVoteSession_Authority(EMNA_VoteResult::Failed);
			return;
		}
	}
}

void UMNA_LobbyStateComponent::HandleDisconnectedVoterGraceExpired_Authority(const FString& ExpiredStableId)
{
	if (!ActiveVoteSession.bIsActive) return;

	const FString TrimmedId = ExpiredStableId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return;

	if (ActiveVoteSession.bIsMandatoryBlocking &&
		!ActiveVoteSession.bAllowDisconnectShrink &&
		TrackedMandatoryVoterIds.Contains(TrimmedId))
	{
		ResolveVoteSession_Authority(EMNA_VoteResult::Cancelled);
		return;
	}

	if (TrackedMandatoryVoterIds.Contains(TrimmedId))
	{
		ReconcileActiveVoteRoster_Authority(nullptr, TrimmedId);
	}
}

void UMNA_LobbyStateComponent::ResolveVoteSession_Authority(EMNA_VoteResult FinalResult)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !ActiveVoteSession.bIsActive) return;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(VoteTimerHandle);
	}

	ActiveVoteSession.bIsActive = false;
	ActiveVoteSession.RemainingSeconds = 0;
	ActiveVoteSession.EndServerWorldTimeSeconds = 0.0;
	ActiveVoteSession.LastResult = FinalResult;
	TrackedMandatoryVoterIds.Reset();
	bMandatoryUsedExplicitOverrideCount = false;
	ClearMandatoryVotePause_Authority();

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		const FString ResultLabel = (FinalResult == EMNA_VoteResult::Passed)
			? TEXT("通过")
			: ((FinalResult == EMNA_VoteResult::Timeout)
				? TEXT("超时未通过")
				: ((FinalResult == EMNA_VoteResult::Cancelled) ? TEXT("已取消") : TEXT("未通过")));
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("[投票结果] 「%s」%s (赞成 %d / 反对 %d)。"),
				*ActiveVoteSession.TopicTitle,
				*ResultLabel,
				ActiveVoteSession.YesVoterIds.Num(),
				ActiveVoteSession.NoVoterIds.Num()),
			FinalResult == EMNA_VoteResult::Passed);
	}

	// Execute built-in side effect if KickPlayer vote passed (Host and ListenServer host are strictly immune)
	if (FinalResult == EMNA_VoteResult::Passed &&
		ActiveVoteSession.VoteType == EMNA_VoteType::KickPlayer &&
		!ActiveVoteSession.TargetPayload.IsEmpty() &&
		!IsStableIdLobbyHost(ActiveVoteSession.TargetPayload) &&
		!IsStableIdProtectedServerHost(ActiveVoteSession.TargetPayload))
	{
		const FString KickReasonStr = TEXT("已被房间全员投票移出");
		if (UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this))
		{
			SessionSub->BanFromCurrentSession(ActiveVoteSession.TargetPayload, KickReasonStr, false);
		}
		DisconnectKickedOrBannedPlayer_Authority(
			ActiveVoteSession.TargetPayload,
			FText::FromString(KickReasonStr));
	}

	LastResolvedVoteId = ActiveVoteSession.VoteId;
	UpdateComponentTickState();
	OwnerActor->ForceNetUpdate();
	OnRep_ActiveVoteSession();
	OnVoteSessionResolved.Broadcast(ActiveVoteSession, FinalResult);
}

void UMNA_LobbyStateComponent::TickVoteTimer()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;
	if (!ActiveVoteSession.bIsActive || ActiveVoteSession.bNoTimeLimit) return;

	const double ServerNow = GetServerWorldTimeSecondsSafe();
	const int32 NextRemaining = (ActiveVoteSession.EndServerWorldTimeSeconds > 0.0 && ServerNow > 0.0)
		? FMath::Max(0, FMath::CeilToInt(ActiveVoteSession.EndServerWorldTimeSeconds - ServerNow))
		: FMath::Max(0, ActiveVoteSession.RemainingSeconds - 1);

	const bool bChanged = (ActiveVoteSession.RemainingSeconds != NextRemaining);
	ActiveVoteSession.RemainingSeconds = NextRemaining;
	if (ActiveVoteSession.RemainingSeconds <= 0)
	{
		ResolveVoteSession_Authority(EMNA_VoteResult::Timeout);
		return;
	}

	// Clients derive live remaining time from EndServerWorldTimeSeconds; avoid 1Hz ForceNetUpdate()
	if (bChanged) OnRep_ActiveVoteSession();
}
