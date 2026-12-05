// Copyright Cooker Team. All Rights Reserved.

#include "Components/MNA_ChatControllerComponent.h"
#include "MultiNetArch.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Types/MNA_Tags.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Subsystems/MNA_IdentitySubsystem.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Subsystems/MNA_SaveGameSubsystem.h"
#include "UI/MNA_ChatWidget.h"
#include "UI/MNA_LobbyHUDWidget.h"
#include "UI/MNA_ScoreboardWidget.h"
#include "UI/MNA_MandatoryVoteWidget.h"
#include "UI/MNA_HostAdminWidget.h"
#include "UI/MNA_WorldPingOverlayWidget.h"
#include "UI/MNA_PingRadialWheelWidget.h"
#include "UI/MNA_SpectatorHUDWidget.h"
#include "UI/MNA_NetHealthWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"
#include "TimerManager.h"
#include "CollisionQueryParams.h"

namespace MNA_ChatController_Private
{
	static const FName Layer_HostAdmin(TEXT("HostAdmin"));
	static const FName Layer_LobbyCursor(TEXT("LobbyCursor"));
	static const FName Layer_MandatoryVote(TEXT("MandatoryVote"));

	static constexpr int32 MaxRpcStableIdLen = 128;
	static constexpr int32 MaxRpcNicknameLen = 128;
	static constexpr int32 MaxRpcTokenLen = 256;
	static constexpr int32 MaxRpcReasonLen = 256;
	static constexpr int32 MaxRpcMapPathLen = 256;
	static constexpr int32 MaxRpcTopicLen = 256;
	static constexpr int32 MaxRpcPayloadLen = 256;
	static constexpr int32 MaxRpcChatMessageLen = 1024;
	static constexpr int32 MaxHostBanSyncRecords = 256;

	static constexpr double LobbyReadyCooldownSeconds = 0.30;
	static constexpr double SpectateToggleCooldownSeconds = 1.00;
	static constexpr double SpectatorCycleCooldownSeconds = 0.15;
	static constexpr double VoteStartCooldownSeconds = 5.00;
	static constexpr double BanSyncRequestCooldownSeconds = 0.50;

	bool IsValidOnlineStatusEnum(EMNA_PlayerOnlineStatus Status)
	{
		return static_cast<uint8>(Status) <= static_cast<uint8>(EMNA_PlayerOnlineStatus::Spectating);
	}

	bool IsValidPingTypeEnum(EMNA_PingType PingType)
	{
		return static_cast<uint8>(PingType) <= static_cast<uint8>(EMNA_PingType::Acknowledge);
	}

	bool IsValidVoteTypeEnum(EMNA_VoteType VoteType)
	{
		return static_cast<uint8>(VoteType) <= static_cast<uint8>(EMNA_VoteType::Custom);
	}

	bool IsValidNetSimPresetEnum(EMNA_NetSimPreset Preset)
	{
		return static_cast<uint8>(Preset) <= static_cast<uint8>(EMNA_NetSimPreset::SeverePacketLoss);
	}

	bool IsValidPrivilegeRoleEnum(EMNA_PlayerPrivilegeRole Role)
	{
		return static_cast<uint8>(Role) <= static_cast<uint8>(EMNA_PlayerPrivilegeRole::Restricted);
	}

	bool TryParseStrictFiniteFloat(const FString& RawToken, float& OutValue)
	{
		const FString Trimmed = RawToken.TrimStartAndEnd();
		if (Trimmed.IsEmpty()) return false;

		bool bHasDigit = false;
		bool bHasDot = false;
		for (int32 i = 0; i < Trimmed.Len(); ++i)
		{
			const TCHAR Ch = Trimmed[i];
			if (Ch >= TEXT('0') && Ch <= TEXT('9'))
			{
				bHasDigit = true;
				continue;
			}
			if (Ch == TEXT('.') && !bHasDot)
			{
				bHasDot = true;
				continue;
			}
			if ((Ch == TEXT('+') || Ch == TEXT('-')) && i == 0) continue;
			return false;
		}
		if (!bHasDigit) return false;

		float Parsed = 0.0f;
		if (!LexTryParseString(Parsed, *Trimmed)) return false;
		if (!FMath::IsFinite(Parsed)) return false;
		OutValue = Parsed;
		return true;
	}

	bool TryParseStrictInt32(const FString& RawToken, int32& OutValue)
	{
		const FString Trimmed = RawToken.TrimStartAndEnd();
		if (Trimmed.IsEmpty()) return false;

		bool bHasDigit = false;
		for (int32 i = 0; i < Trimmed.Len(); ++i)
		{
			const TCHAR Ch = Trimmed[i];
			if (Ch >= TEXT('0') && Ch <= TEXT('9'))
			{
				bHasDigit = true;
				continue;
			}
			if ((Ch == TEXT('+') || Ch == TEXT('-')) && i == 0) continue;
			return false;
		}
		if (!bHasDigit) return false;

		int32 Parsed = 0;
		if (!LexTryParseString(Parsed, *Trimmed)) return false;
		OutValue = Parsed;
		return true;
	}

	FString StripSurroundingQuotes(const FString& RawToken)
	{
		FString Trimmed = RawToken.TrimStartAndEnd();
		if (Trimmed.Len() >= 2 && Trimmed[0] == TEXT('"') && Trimmed[Trimmed.Len() - 1] == TEXT('"'))
		{
			Trimmed = Trimmed.Mid(1, Trimmed.Len() - 2).TrimStartAndEnd();
		}
		return Trimmed;
	}

	FString SanitizeSingleLineTopicBasic(const FString& RawText, int32 MaxCodeUnits)
	{
		const FString SafeBase = UMNA_ChatModerationLibrary::StripUnsafeInvisibleChars(RawText);
		FString Cleaned;
		Cleaned.Reserve(SafeBase.Len());
		for (TCHAR Ch : SafeBase)
		{
			if (Ch == TEXT('\r') || Ch == TEXT('\n') || Ch == TEXT('\t'))
			{
				Cleaned.AppendChar(TEXT(' '));
				continue;
			}
			if (FChar::IsControl(Ch)) continue;
			Cleaned.AppendChar(Ch);
		}
		Cleaned.TrimStartAndEndInline();
		return UMNA_IdentityLibrary::TruncateUtf16Safe(Cleaned, MaxCodeUnits);
	}

	FString ResolvePlayerDisplayNickname(const APlayerState* PS, bool bSanitizeForDisplay)
	{
		if (!IsValid(PS)) return TEXT("Player");

		FString RawName;
		if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS))
		{
			RawName = IdComp->GetVerifiedNickname();
		}
		if (RawName.IsEmpty()) RawName = PS->GetPlayerName();
		if (RawName.IsEmpty()) RawName = TEXT("Player");

		if (bSanitizeForDisplay)
		{
			const FString Clean = UMNA_ChatModerationLibrary::SanitizeNicknameForDisplay(RawName);
			return Clean.IsEmpty() ? TEXT("Player") : Clean;
		}
		const FString Stripped = UMNA_ChatModerationLibrary::StripUnsafeInvisibleChars(RawName).TrimStartAndEnd();
		return Stripped.IsEmpty() ? TEXT("Player") : Stripped;
	}
}

UMNA_ChatControllerComponent::UMNA_ChatControllerComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
	SetIsReplicatedByDefault(true);
}

UMNA_ChatControllerComponent* UMNA_ChatControllerComponent::FindChatControllerComponent(const AActor* Actor)
{
	if (!IsValid(Actor)) return nullptr;
	if (UMNA_ChatControllerComponent* Direct = Actor->FindComponentByClass<UMNA_ChatControllerComponent>()) return Direct;
	if (const APawn* Pawn = Cast<APawn>(Actor))
	{
		if (Pawn->GetController()) return Pawn->GetController()->FindComponentByClass<UMNA_ChatControllerComponent>();
	}
	return nullptr;
}

UMNA_LobbyStateComponent* UMNA_ChatControllerComponent::GetCachedLobbyState() const
{
	if (UMNA_LobbyStateComponent* Cached = CachedLobbyState.Get()) return Cached;
	UMNA_LobbyStateComponent* Found = UMNA_LobbyStateComponent::Get(this);
	if (Found) CachedLobbyState = Found;
	return Found;
}

double UMNA_ChatControllerComponent::GetServerAuthorityTimeSeconds() const
{
	if (const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		const double ServerTime = LobbyState->GetServerWorldTimeSecondsSafe();
		if (FMath::IsFinite(ServerTime) && ServerTime > 0.0) return ServerTime;
	}
	if (const UWorld* World = GetWorld())
	{
		const double WorldTime = World->GetTimeSeconds();
		if (FMath::IsFinite(WorldTime) && WorldTime > 0.0) return WorldTime;
		const double RealTime = World->GetRealTimeSeconds();
		if (FMath::IsFinite(RealTime) && RealTime > 0.0) return RealTime;
	}
	return FPlatformTime::Seconds();
}

FMNA_ChatSpamState& UMNA_ChatControllerComponent::ResolveServerChatSpamState_Authority(const FString& SenderStableId)
{
	if (UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		if (FMNA_ServerChatModerationRecord* ModRec = LobbyState->FindOrAddServerChatModerationState_Authority(SenderStableId))
		{
			return ModRec->SpamState;
		}
	}
	return FallbackServerChatSpamState;
}

bool UMNA_ChatControllerComponent::CheckSenderNotMuted_Authority(
	const FString& SenderStableId,
	double ServerNow,
	const TCHAR* ActionLabel)
{
	const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();

	if (LobbyState)
	{
		float HostMuteRemaining = 0.0f;
		if (!LobbyState->CanPlayerSendChat(SenderStableId, HostMuteRemaining))
		{
			if (HostMuteRemaining > 0.05f)
			{
				SendFeedbackToClient(FString::Printf(
					TEXT("【权限受限】你已被房主禁言（剩余 %.0f 秒），当前不可%s。"),
					FMath::CeilToFloat(HostMuteRemaining),
					ActionLabel));
			}
			else
			{
				SendFeedbackToClient(FString::Printf(
					TEXT("【权限受限】你已被房主限制发言权限，当前不可%s。"),
					ActionLabel));
			}
			return false;
		}
	}

	if (Config.bEnableSpamAutoMute)
	{
		float AutoMuteRemaining = 0.0f;
		bool bAutoMuted = false;
		if (LobbyState)
		{
			bAutoMuted = LobbyState->IsPlayerAutoMuted_Authority(SenderStableId, ServerNow, AutoMuteRemaining);
		}
		else if (FMath::IsFinite(FallbackServerChatSpamState.AutoMuteUntilSeconds) &&
			FallbackServerChatSpamState.AutoMuteUntilSeconds > ServerNow)
		{
			bAutoMuted = true;
			AutoMuteRemaining = static_cast<float>(FallbackServerChatSpamState.AutoMuteUntilSeconds - ServerNow);
		}

		if (bAutoMuted && AutoMuteRemaining > 0.05f)
		{
			SendFeedbackToClient(FString::Printf(
				TEXT("【防刷屏禁言】你当前处于自动禁言中（剩余 %.0f 秒），暂时无法%s。"),
				FMath::CeilToFloat(AutoMuteRemaining),
				ActionLabel));
			return false;
		}
	}

	return true;
}

void UMNA_ChatControllerComponent::OnRegister()
{
	Super::OnRegister();
	if (APlayerController* PC = Cast<APlayerController>(GetOwner()))
	{
		UMNA_IdentityLibrary::EnableControllerFullTickWhenPaused(PC, true);
	}
}

void UMNA_ChatControllerComponent::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController() || IsRunningDedicatedServer())
	{
		SetComponentTickEnabled(false);
	}

	if (PC)
	{
		UMNA_IdentityLibrary::EnableControllerFullTickWhenPaused(PC, true);
	}

	TryBindVoteLobbyState();

	if (PC && PC->HasAuthority())
	{
		PushHostBanRecordsIfAuthorized_Authority();
	}

	if (PC && PC->IsLocalController() && !IsRunningDedicatedServer())
	{
		if (UMNA_DeveloperSettings::GetActiveConfig().bEnablePersistentIdentity && IsValid(PC->PlayerState))
		{
			SubmitLocalClientIdentity();
		}
		TryBindLocalSpectatorDelegate();
		SyncCoreOverlayWidgets();
		SyncMandatoryVoteModalUI(true);
	}
}

void UMNA_ChatControllerComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController() || IsRunningDedicatedServer()) return;

	// Retry local identity handshake once replicated PlayerState arrives (and bind spectator state delegate)
	if (IsValid(PC->PlayerState) && LastIdentitySubmittedPlayerState.Get() != PC->PlayerState)
	{
		if (UMNA_DeveloperSettings::GetActiveConfig().bEnablePersistentIdentity)
		{
			SubmitLocalClientIdentity();
		}
		else
		{
			LastIdentitySubmittedPlayerState = PC->PlayerState;
		}
		TryBindLocalSpectatorDelegate();
	}

	if (!BoundVoteLobbyState.IsValid())
	{
		TryBindVoteLobbyState();
	}

	// Event-driven mandatory vote modal: only reconcile on state divergence (never calls RefreshVoteDisplay() every frame)
	const bool bShouldShowMandatory = ShouldShowMandatoryVoteModal();
	const bool bCurrentlyActiveMandatory = IsValid(ActiveMandatoryVoteWidget) || bLastNotifiedMandatoryModalActive || bAppliedMandatoryVoteInputLock;
	if (bShouldShowMandatory != bCurrentlyActiveMandatory)
	{
		SyncMandatoryVoteModalUI(false);
	}

	OverlaySyncAccumulator += DeltaTime;
	if (OverlaySyncAccumulator >= 0.5f)
	{
		OverlaySyncAccumulator = 0.0f;
		SyncCoreOverlayWidgets();
	}
}

void UMNA_ChatControllerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindVoteLobbyState();
	UnbindLocalSpectatorDelegate();
	DestroyCoreOverlayWidgets();

	if (IsValid(ActiveMandatoryVoteWidget))
	{
		ActiveMandatoryVoteWidget->RemoveFromParent();
		ActiveMandatoryVoteWidget = nullptr;
	}
	bAppliedMandatoryVoteInputLock = false;
	if (bLastNotifiedMandatoryModalActive)
	{
		bLastNotifiedMandatoryModalActive = false;
		OnMandatoryVoteModalStateChangedNative.Broadcast(false);
	}

	HideHostAdminPanel();
	if (IsValid(HostAdminWidgetInstance))
	{
		HostAdminWidgetInstance->RemoveFromParent();
		HostAdminWidgetInstance = nullptr;
	}

	HideLobbyHUD();
	DestroyScoreboardWidget();

	if (IsValid(ActiveChatWidget))
	{
		if (ActiveChatWidget->IsChatInputOpen()) ActiveChatWidget->CloseChatInput();
		ActiveChatWidget->RemoveFromParent();
		ActiveChatWidget = nullptr;
	}

	RestoreAllUIInputLocksOnEndPlay();
	Super::EndPlay(EndPlayReason);
}

// ============================================================================
// Persistent Identity Handshake & Reconnect Token Delivery (MNA-P0-02)
// ============================================================================

void UMNA_ChatControllerComponent::SubmitLocalClientIdentity()
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnablePersistentIdentity) return;

	if (const APlayerController* PC = Cast<APlayerController>(GetOwner()))
	{
		if (IsValid(PC->PlayerState)) LastIdentitySubmittedPlayerState = PC->PlayerState;
	}

	const FString LocalGuid = UMNA_IdentityLibrary::GetOrCreateContextualClientPermanentGuid(this);
	const FString LocalNick = UMNA_IdentityLibrary::GetContextualClientNickname(this);

	FString CachedReconnectToken;
	if (const UMNA_IdentitySubsystem* IdSub = UMNA_IdentitySubsystem::Get(this))
	{
		CachedReconnectToken = IdSub->GetCachedServerReconnectToken(LocalGuid);
	}

	if (!CachedReconnectToken.IsEmpty())
	{
		ServerRegisterClientIdentityWithToken(LocalGuid, LocalNick, CachedReconnectToken);
	}
	else
	{
		ServerRegisterClientIdentity(LocalGuid, LocalNick);
	}
}

bool UMNA_ChatControllerComponent::ServerRegisterClientIdentity_Validate(
	const FString& ClientPermanentGuid,
	const FString& ClientNickname)
{
	return ClientPermanentGuid.Len() <= MNA_ChatController_Private::MaxRpcStableIdLen &&
		ClientNickname.Len() <= MNA_ChatController_Private::MaxRpcNicknameLen;
}

void UMNA_ChatControllerComponent::ServerRegisterClientIdentity_Implementation(
	const FString& ClientPermanentGuid,
	const FString& ClientNickname)
{
	HandleServerRegisterClientIdentity_Authority(ClientPermanentGuid, ClientNickname, FString());
}

bool UMNA_ChatControllerComponent::ServerRegisterClientIdentityWithToken_Validate(
	const FString& ClientPermanentGuid,
	const FString& ClientNickname,
	const FString& ReconnectToken)
{
	return ClientPermanentGuid.Len() <= MNA_ChatController_Private::MaxRpcStableIdLen &&
		ClientNickname.Len() <= MNA_ChatController_Private::MaxRpcNicknameLen &&
		ReconnectToken.Len() <= MNA_ChatController_Private::MaxRpcTokenLen;
}

void UMNA_ChatControllerComponent::ServerRegisterClientIdentityWithToken_Implementation(
	const FString& ClientPermanentGuid,
	const FString& ClientNickname,
	const FString& ReconnectToken)
{
	HandleServerRegisterClientIdentity_Authority(ClientPermanentGuid, ClientNickname, ReconnectToken);
}

void UMNA_ChatControllerComponent::DisconnectBannedPlayer_Authority(APlayerController* PC, const FString& BanReason)
{
	if (!IsValid(PC) || !PC->HasAuthority() || PC->GetLocalPlayer() != nullptr) return;

	const FText ReasonText = BanReason.IsEmpty()
		? FText::FromString(TEXT("你已被房主拉黑封禁，无法加入此房间。"))
		: FText::FromString(FString::Printf(TEXT("你已被房主拉黑封禁：%s"), *BanReason));

	ClientNotifyKickedFromLobby(ReasonText);
	PC->ClientReturnToMainMenuWithTextReason(ReasonText);

	bool bKickedBySession = false;
	if (UWorld* World = GetWorld())
	{
		if (AGameModeBase* GM = World->GetAuthGameMode())
		{
			if (GM->GameSession) bKickedBySession = GM->GameSession->KickPlayer(PC, ReasonText);
		}
	}

	if (!bKickedBySession && PC->GetNetConnection() == nullptr && IsValid(PC) && !PC->IsActorBeingDestroyed())
	{
		APawn* OwnedPawn = PC->GetPawn();
		PC->UnPossess();
		if (IsValid(OwnedPawn) && !OwnedPawn->IsActorBeingDestroyed()) OwnedPawn->Destroy();

		APlayerState* TargetPS = PC->PlayerState;
		if (IsValid(TargetPS) && !TargetPS->IsActorBeingDestroyed())
		{
			if (AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr)
			{
				GS->RemovePlayerState(TargetPS);
			}
			TargetPS->Destroy();
		}
		PC->Destroy();
	}
}

void UMNA_ChatControllerComponent::HandleServerRegisterClientIdentity_Authority(
	const FString& ClientPermanentGuid,
	const FString& ClientNickname,
	const FString& ProvidedReconnectToken)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;

	// One-time handshake lock: prevent repeated identity swaps to wash mutes or hijack offline identities
	if (bIdentityHandshakeCompleted) return;

	TryBindVoteLobbyState();

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
	const UMNA_SaveGameSubsystem* SaveSub = UMNA_SaveGameSubsystem::Get(this);
	UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PC->PlayerState);

	FString SanitizedGuid;
	SanitizedGuid.Reserve(FMath::Min(MNA_ChatController_Private::MaxRpcStableIdLen, ClientPermanentGuid.Len()));
	for (TCHAR Ch : ClientPermanentGuid.TrimStartAndEnd())
	{
		if (SanitizedGuid.Len() >= MNA_ChatController_Private::MaxRpcStableIdLen) break;
		if (FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-'))
		{
			SanitizedGuid.AppendChar(Ch);
		}
	}

	const bool bHasValidOnlineId = PC->PlayerState->GetUniqueId().IsValid() &&
		!PC->PlayerState->GetUniqueId().GetType().IsEqual(TEXT("NULL"), ENameCase::IgnoreCase);
	const bool bHadPreLoginVerifiedId = (IdComp != nullptr) && IdComp->HasPreLoginVerifiedIdentity();
	const bool bHadLockedVerifiedId = (IdComp != nullptr) && IdComp->IsIdentityVerified() && !IdComp->GetStablePlayerId().IsEmpty();
	const FString OldResolvedStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PC->PlayerState).TrimStartAndEnd();
	const FString TrimmedToken = ProvidedReconnectToken.TrimStartAndEnd();
	const bool bVerifiedByToken = !SanitizedGuid.IsEmpty() &&
		!TrimmedToken.IsEmpty() &&
		SessionSub != nullptr &&
		SessionSub->VerifyReconnectToken_Authority(SanitizedGuid, TrimmedToken);

	auto IsIdBanned = [&](const FString& CandidateId, FString& OutReason) -> bool
	{
		OutReason.Reset();
		if (CandidateId.IsEmpty()) return false;
		if (LobbyState && LobbyState->IsPlayerBanned(CandidateId, &OutReason)) return true;
		if (SessionSub && SessionSub->IsPlayerBannedFromSession(CandidateId)) return true;
		if (SaveSub && Config.bEnableSessionSavePersistence && Config.bPersistHostBans && SaveSub->IsPlayerBanned(CandidateId, &OutReason)) return true;
		return false;
	};

	auto IsOnlineOtherPlayerId = [&](const FString& CandidateId) -> bool
	{
		if (CandidateId.IsEmpty()) return false;
		const UWorld* World = GetWorld();
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		if (!GS) return false;
		for (const APlayerState* OtherPS : GS->PlayerArray)
		{
			if (!IsValid(OtherPS) || OtherPS == PC->PlayerState) continue;
			if (UMNA_IdentityLibrary::ResolvePlayerStableId(OtherPS).TrimStartAndEnd().Equals(CandidateId, ESearchCase::IgnoreCase)) return true;
		}
		return false;
	};

	auto IsReservedOfflineId = [&](const FString& CandidateId) -> bool
	{
		if (CandidateId.IsEmpty()) return false;
		if (LobbyState && LobbyState->IsStableIdReservedOffline_Authority(CandidateId)) return true;
		if (SessionSub && SessionSub->IsMatchInProgress() && SessionSub->IsAllowedMatchPlayer(CandidateId)) return true;
		return false;
	};

	// Pre-check ban on client-reported GUID so banned clients cannot evade via collision derivation
	if (!bHasValidOnlineId && !bHadPreLoginVerifiedId && !bHadLockedVerifiedId && !SanitizedGuid.IsEmpty())
	{
		FString PreBanReason;
		if (IsIdBanned(SanitizedGuid, PreBanReason) &&
			PC->GetLocalPlayer() == nullptr &&
			(!LobbyState || !LobbyState->IsPlayerNetworkServerHost(SanitizedGuid)))
		{
			bIdentityHandshakeCompleted = true;
			DisconnectBannedPlayer_Authority(PC, PreBanReason);
			return;
		}
	}

	FString EffectiveGuid = SanitizedGuid;
	if (bHadPreLoginVerifiedId || bHadLockedVerifiedId)
	{
		EffectiveGuid = IdComp->GetStablePlayerId().TrimStartAndEnd();
	}
	else if (bHasValidOnlineId)
	{
		EffectiveGuid = PC->PlayerState->GetUniqueId()->ToString().TrimStartAndEnd();
	}
	else if (!EffectiveGuid.IsEmpty())
	{
		const bool bMatchesExistingOwnId = !OldResolvedStableId.IsEmpty() && OldResolvedStableId.Equals(EffectiveGuid, ESearchCase::IgnoreCase);
		const bool bOnlineCollision = IsOnlineOtherPlayerId(EffectiveGuid);
		const bool bOfflineReserved = IsReservedOfflineId(EffectiveGuid);
		const bool bAuthorizedOfflineClaim = PC->IsLocalController() || bVerifiedByToken || bMatchesExistingOwnId;

		if (bOnlineCollision || (bOfflineReserved && !bAuthorizedOfflineClaim))
		{
			UE_LOG(LogMNA, Warning,
				TEXT("[MNA Identity] Client identity claim '%s' rejected (%s); deriving isolated non-colliding ID."),
				*EffectiveGuid,
				bOnlineCollision ? TEXT("online collision") : TEXT("offline reserved without verified token"));

			FString DerivedGuid;
			const int32 BaseSeed = FMath::Max(1, PC->PlayerState->GetPlayerId() + 1);
			for (int32 Attempt = 0; Attempt < 16; ++Attempt)
			{
				const FString Candidate = UMNA_IdentityLibrary::DeriveInstanceGuid(EffectiveGuid, BaseSeed + Attempt);
				if (!Candidate.IsEmpty() && !IsOnlineOtherPlayerId(Candidate) && !IsReservedOfflineId(Candidate))
				{
					DerivedGuid = Candidate;
					break;
				}
			}
			if (DerivedGuid.IsEmpty())
			{
				DerivedGuid = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			}
			EffectiveGuid = DerivedGuid;
		}
	}

	if (IdComp)
	{
		IdComp->ApplyClientIdentity_Authority(EffectiveGuid, ClientNickname);
	}
	else
	{
		const FString SanitizedNick = UMNA_IdentityLibrary::SanitizePlayerNickname(ClientNickname);
		if (!SanitizedNick.IsEmpty())
		{
			PC->PlayerState->SetPlayerName(SanitizedNick);
		}
	}

	// Guard against PlayerController/PlayerState destruction triggered during ApplyClientIdentity_Authority ban kick
	if (!IsValid(PC) || PC->IsActorBeingDestroyed() || !IsValid(PC->PlayerState) || PC->PlayerState->IsActorBeingDestroyed()) return;

	const FString ResolvedStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PC->PlayerState).TrimStartAndEnd();
	const FString PlatformUniqueId = PC->PlayerState->GetUniqueId().IsValid()
		? PC->PlayerState->GetUniqueId()->ToString().TrimStartAndEnd()
		: FString();

	// Re-check bans after final StableId resolution
	if (PC->GetLocalPlayer() == nullptr && (!LobbyState || !LobbyState->IsPlayerNetworkServerHost(ResolvedStableId)))
	{
		FString PostBanReason;
		if (IsIdBanned(ResolvedStableId, PostBanReason) || IsIdBanned(PlatformUniqueId, PostBanReason))
		{
			bIdentityHandshakeCompleted = true;
			DisconnectBannedPlayer_Authority(PC, PostBanReason);
			return;
		}
	}

	bIdentityHandshakeCompleted = true;

	const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState);
	const bool bWaitingForLateJoinDeploy = (LobbyComp != nullptr) && LobbyComp->IsWaitingForLateJoinDeploy();

	if (SessionSub && !ResolvedStableId.IsEmpty())
	{
		SessionSub->RecordPlayerKnownNickname(ResolvedStableId, PC->PlayerState->GetPlayerName());
		if (!SessionSub->IsMatchInProgress() && !bWaitingForLateJoinDeploy)
		{
			SessionSub->RegisterLobbyMember(ResolvedStableId);
		}
	}

	if (LobbyState)
	{
		// IdComp->ApplyClientIdentity_Authority already calls HandlePlayerIdentityUpdated_Authority when IdComp exists
		if (!IdComp && !OldResolvedStableId.IsEmpty() && !ResolvedStableId.IsEmpty() && OldResolvedStableId != ResolvedStableId)
		{
			LobbyState->HandlePlayerIdentityUpdated_Authority(OldResolvedStableId, ResolvedStableId);
			if (!IsValid(PC) || PC->IsActorBeingDestroyed() || !IsValid(PC->PlayerState) || PC->PlayerState->IsActorBeingDestroyed()) return;
		}

		const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
		const bool bStandalonePrimary = (PC->GetNetMode() != NM_Standalone) ||
			(PC->GetLocalPlayer() != nullptr) ||
			(!GS || GS->PlayerArray.Num() <= 1 || GS->PlayerArray[0] == PC->PlayerState);
		const bool bShouldOwnHost = (LobbyComp && LobbyComp->IsLobbyHost()) ||
			(PC->IsLocalController() && bStandalonePrimary && LobbyState->GetHostStableId().IsEmpty());
		if (bShouldOwnHost && !ResolvedStableId.IsEmpty())
		{
			LobbyState->SetHostStableId_Authority(ResolvedStableId);
		}

		// Only restore preserved grace pawn for verified/authorized reconnecting identities; never bypass late-join spectator hold
		const bool bCanRestoreGracePawn = PC->IsLocalController() || bHasValidOnlineId || bHadPreLoginVerifiedId || bVerifiedByToken;
		if (!ResolvedStableId.IsEmpty() && bCanRestoreGracePawn && !bWaitingForLateJoinDeploy)
		{
			LobbyState->TryRestoreDisconnectedPlayerPawn_Authority(PC, ResolvedStableId);
		}

		LobbyState->RefreshConnectedPlayersPermissions_Authority();
		PushHostBanRecordsIfAuthorized_Authority();
	}

	// Ensure the authenticated client receives a server-issued CSPRNG reconnect token if not already delivered
	if (!bSentReconnectTokenToClient && SessionSub && !ResolvedStableId.IsEmpty())
	{
		const FString IssuedToken = SessionSub->IssueReconnectToken_Authority(ResolvedStableId);
		if (!IssuedToken.IsEmpty())
		{
			bSentReconnectTokenToClient = true;
			if (PC->IsLocalController())
			{
				if (UMNA_IdentitySubsystem* IdSub = UMNA_IdentitySubsystem::Get(this))
				{
					IdSub->CacheServerReconnectToken(ResolvedStableId, IssuedToken);
				}
			}
			ClientReceiveReconnectToken(ResolvedStableId, IssuedToken);
		}
	}

	OnClientIdentityRegisteredOnServer.Broadcast(PC);
}

void UMNA_ChatControllerComponent::HandleServerReconnectTokenIssued(
	APlayerController* TargetPC,
	const FString& StablePlayerId,
	const FString& ReconnectToken)
{
	APlayerController* OwnerPC = Cast<APlayerController>(GetOwner());
	if (!OwnerPC || !OwnerPC->HasAuthority() || OwnerPC != TargetPC) return;
	if (StablePlayerId.IsEmpty() || ReconnectToken.IsEmpty()) return;

	bSentReconnectTokenToClient = true;
	ClientReceiveReconnectToken(StablePlayerId, ReconnectToken);
}

void UMNA_ChatControllerComponent::ClientReceiveReconnectToken_Implementation(
	const FString& StableId,
	const FString& ReconnectToken)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return;
	if (StableId.IsEmpty() || ReconnectToken.IsEmpty()) return;

	if (UMNA_IdentitySubsystem* IdSub = UMNA_IdentitySubsystem::Get(this))
	{
		IdSub->CacheServerReconnectToken(StableId, ReconnectToken);
	}
}

// ============================================================================
// Lobby Ready, Start, Kick, Online Status & Host Transfer RPCs
// ============================================================================

bool UMNA_ChatControllerComponent::ServerSetLobbyReady_Validate(bool bReady)
{
	return true;
}

void UMNA_ChatControllerComponent::ServerSetLobbyReady_Implementation(bool bReady)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;

	const double NowSeconds = GetServerAuthorityTimeSeconds();
	const double Elapsed = NowSeconds - LastLobbyReadyToggleServerTime;
	if (Elapsed >= 0.0 && Elapsed < MNA_ChatController_Private::LobbyReadyCooldownSeconds) return;
	LastLobbyReadyToggleServerTime = NowSeconds;

	if (const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		const FString SenderId = UMNA_IdentityLibrary::ResolvePlayerStableId(PC->PlayerState);
		if (!LobbyState->CanPlayerToggleReady(SenderId))
		{
			SendFeedbackToClient(TEXT("【权限受限】房主已限制你的准备状态切换权限。"));
			return;
		}
	}

	if (UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState))
	{
		LobbyComp->SetLobbyReady_Authority(bReady);
	}
}

bool UMNA_ChatControllerComponent::ServerRequestToggleLobbyStart_Validate(const FString& OverrideGameMapPath)
{
	return OverrideGameMapPath.Len() <= MNA_ChatController_Private::MaxRpcMapPathLen;
}

void UMNA_ChatControllerComponent::ServerRequestToggleLobbyStart_Implementation(const FString& OverrideGameMapPath)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	const bool bHasHostPrivilege = LobbyState
		? LobbyState->HasControllerHostPrivilege(PC)
		: PC->IsLocalController();
	if (!bHasHostPrivilege)
	{
		SendFeedbackToClient(TEXT("仅房主可以启动或取消开局倒计时。"));
		return;
	}

	if (LobbyState && LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::Countdown)
	{
		LobbyState->CancelReadyCountdown_Authority();
		return;
	}

	const FString TrimmedOverride = OverrideGameMapPath.TrimStartAndEnd();
	if (LobbyState && TrimmedOverride.IsEmpty() && LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::Lobby)
	{
		if (!LobbyState->StartReadyCountdown_Authority())
		{
			SendFeedbackToClient(TEXT("无法开始游戏：请等待房间内所有玩家准备就绪。"));
		}
		return;
	}

	if (UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this))
	{
		if (!SessionSub->StartLobbyGame(TrimmedOverride))
		{
			SendFeedbackToClient(TEXT("无法开始游戏：请检查全员准备状态或目标关卡配置。"));
		}
	}
}

bool UMNA_ChatControllerComponent::ServerKickLobbyPlayer_Validate(const FString& TargetStableId)
{
	return TargetStableId.Len() <= MNA_ChatController_Private::MaxRpcStableIdLen;
}

void UMNA_ChatControllerComponent::ServerKickLobbyPlayer_Implementation(const FString& TargetStableId)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	if (UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		if (!LobbyState->HostKickPlayer_Authority(PC, TargetStableId, TEXT("已被房主移出大厅")))
		{
			SendFeedbackToClient(TEXT("【权限不足】仅房主或协管员可将普通玩家移出房间。"));
		}
		return;
	}

	// Fail-Closed when LobbyState is unavailable
	if (!PC->IsLocalController())
	{
		SendFeedbackToClient(TEXT("【权限不足】仅房主可将玩家移出房间。"));
		return;
	}

	if (UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this))
	{
		SessionSub->KickPlayerFromLobby(PC, TargetStableId, FText::FromString(TEXT("已被房主移出大厅")));
	}
}

bool UMNA_ChatControllerComponent::ServerSetOnlineStatus_Validate(EMNA_PlayerOnlineStatus NewStatus)
{
	return MNA_ChatController_Private::IsValidOnlineStatusEnum(NewStatus);
}

void UMNA_ChatControllerComponent::ServerSetOnlineStatus_Implementation(EMNA_PlayerOnlineStatus NewStatus)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;
	if (NewStatus != EMNA_PlayerOnlineStatus::Online && NewStatus != EMNA_PlayerOnlineStatus::AFK) return;

	const double NowSeconds = GetServerAuthorityTimeSeconds();
	if (!TryConsumeRateLimitToken(NowSeconds))
	{
		SendFeedbackToClient(TEXT("状态切换过于频繁，请稍后再试。"));
		return;
	}

	const FString SenderId = UMNA_IdentityLibrary::ResolvePlayerStableId(PC->PlayerState);
	if (!CheckSenderNotMuted_Authority(SenderId, NowSeconds, TEXT("切换暂离状态"))) return;

	SetOnlineStatusInternal_Authority(NewStatus);
}

void UMNA_ChatControllerComponent::SetOnlineStatusInternal_Authority(EMNA_PlayerOnlineStatus NewStatus)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;
	if (NewStatus != EMNA_PlayerOnlineStatus::Online && NewStatus != EMNA_PlayerOnlineStatus::AFK) return;
	if (NewStatus == EMNA_PlayerOnlineStatus::AFK && !UMNA_DeveloperSettings::GetActiveConfig().bEnableAFKStatusToggle) return;

	if (UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState))
	{
		const EMNA_PlayerOnlineStatus OldStatus = LobbyComp->GetOnlineStatus();
		if (OldStatus == NewStatus) return;

		LobbyComp->SetOnlineStatus_Authority(NewStatus);

		if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
		{
			const FString SenderId = UMNA_IdentityLibrary::ResolvePlayerStableId(PC->PlayerState);
			const FString SafeName = MNA_ChatController_Private::ResolvePlayerDisplayNickname(
				PC->PlayerState,
				UMNA_DeveloperSettings::GetActiveConfig().bApplyModerationToNicknames);

			if (NewStatus == EMNA_PlayerOnlineStatus::AFK)
			{
				// Attach real SenderStableId so /block filters AFK notices from blocked players
				ChatState->BroadcastChatMessage_Authority(
					SenderId,
					TEXT("系统"),
					FString::Printf(TEXT("%s 已暂离 (AFK)。"), *SafeName),
					EMNA_ChatMessageType::System,
					MNA_Tags::Chat_Channel_System,
					true);
			}
			else if (OldStatus == EMNA_PlayerOnlineStatus::AFK)
			{
				ChatState->BroadcastChatMessage_Authority(
					SenderId,
					TEXT("系统"),
					FString::Printf(TEXT("%s 已回到游戏。"), *SafeName),
					EMNA_ChatMessageType::System,
					MNA_Tags::Chat_Channel_System,
					true);
			}
		}
	}
}

bool UMNA_ChatControllerComponent::ServerTransferHost_Validate(const FString& NewHostStableId)
{
	return NewHostStableId.Len() <= MNA_ChatController_Private::MaxRpcStableIdLen;
}

void UMNA_ChatControllerComponent::ServerTransferHost_Implementation(const FString& NewHostStableId)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	const bool bHasStrictHost = LobbyState
		? LobbyState->HasControllerHostPrivilege(PC)
		: PC->IsLocalController();
	if (!bHasStrictHost)
	{
		const FString FailMsg = TEXT("【权限受限】仅当前房主可以移交房主权限。");
		SendFeedbackToClient(FailMsg);
		ClientNotifyHostAdminActionResult(false, TEXT("TransferHost"), FailMsg);
		return;
	}

	const FString TrimmedTarget = NewHostStableId.TrimStartAndEnd();
	bool bTransferred = false;
	if (UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this))
	{
		bTransferred = SessionSub->TransferLobbyHost(PC, TrimmedTarget);
	}
	else if (LobbyState)
	{
		const APlayerState* TargetPS = FindPlayerStateByNameOrStableId(TrimmedTarget);
		if (TargetPS && TargetPS != PC->PlayerState)
		{
			LobbyState->SetHostStableId_Authority(UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPS));
			bTransferred = true;
		}
	}

	if (bTransferred)
	{
		const FString SuccessMsg = TEXT("已成功移交房主权限。");
		ClientNotifyHostAdminActionResult(true, TEXT("TransferHost"), SuccessMsg);
		PushHostBanRecordsIfAuthorized_Authority();
		if (LobbyState) PushHostBanRecordsToPlayerByStableId_Authority(LobbyState->GetHostStableId());
	}
	else
	{
		const FString FailMsg = TEXT("移交房主权限失败，请检查目标玩家是否在线。");
		SendFeedbackToClient(FailMsg);
		ClientNotifyHostAdminActionResult(false, TEXT("TransferHost"), FailMsg);
	}
}

// ============================================================================
// Host Authority Privacy-Scoped Blacklist Push & Admin RPCs (MNA-P2-04 / MNA-P1-34)
// ============================================================================

void UMNA_ChatControllerComponent::RequestSyncHostBanRecords()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC) return;

	if (PC->HasAuthority())
	{
		PushHostBanRecordsIfAuthorized_Authority();
	}
	else
	{
		ServerRequestSyncHostBanRecords();
	}
}

bool UMNA_ChatControllerComponent::ServerRequestSyncHostBanRecords_Validate()
{
	return true;
}

void UMNA_ChatControllerComponent::ServerRequestSyncHostBanRecords_Implementation()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	TryBindVoteLobbyState();

	if (!PC->IsLocalController())
	{
		const double NowSeconds = GetServerAuthorityTimeSeconds();
		const double Elapsed = NowSeconds - LastBanSyncRequestServerTime;
		if (Elapsed >= 0.0 && Elapsed < MNA_ChatController_Private::BanSyncRequestCooldownSeconds) return;
		LastBanSyncRequestServerTime = NowSeconds;
	}

	PushHostBanRecordsIfAuthorized_Authority();
}

void UMNA_ChatControllerComponent::PushHostBanRecordsIfAuthorized_Authority()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (LobbyState && LobbyState->HasControllerManagePrivilege(PC, false))
	{
		const TArray<FMNA_HostBanRecord>& SourceRecords = LobbyState->GetHostBanRecords();
		TArray<FMNA_HostBanRecord> BoundedRecords;
		const int32 Count = FMath::Min(SourceRecords.Num(), MNA_ChatController_Private::MaxHostBanSyncRecords);
		BoundedRecords.Reserve(Count);
		for (int32 i = 0; i < Count; ++i)
		{
			BoundedRecords.Add(SourceRecords[i]);
		}
		bLastSyncedNonEmptyHostBans = (BoundedRecords.Num() > 0);
		ClientSyncHostBanRecords(BoundedRecords);
		return;
	}

	if (bLastSyncedNonEmptyHostBans || CachedHostBanRecords.Num() > 0)
	{
		bLastSyncedNonEmptyHostBans = false;
		ClientSyncHostBanRecords(TArray<FMNA_HostBanRecord>());
	}
}

void UMNA_ChatControllerComponent::PushHostBanRecordsToPlayerByStableId_Authority(const FString& TargetStableId)
{
	if (TargetStableId.TrimStartAndEnd().IsEmpty()) return;
	if (APlayerController* TargetPC = FindPlayerControllerByNameOrStableId(TargetStableId))
	{
		if (UMNA_ChatControllerComponent* TargetCtrl = FindChatControllerComponent(TargetPC))
		{
			TargetCtrl->PushHostBanRecordsIfAuthorized_Authority();
		}
	}
}

void UMNA_ChatControllerComponent::HandleServerHostBanRecordsChanged(const TArray<FMNA_HostBanRecord>& BanRecords)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (LobbyState && LobbyState->HasControllerManagePrivilege(PC, false))
	{
		TArray<FMNA_HostBanRecord> BoundedRecords;
		const int32 Count = FMath::Min(BanRecords.Num(), MNA_ChatController_Private::MaxHostBanSyncRecords);
		BoundedRecords.Reserve(Count);
		for (int32 i = 0; i < Count; ++i)
		{
			BoundedRecords.Add(BanRecords[i]);
		}
		bLastSyncedNonEmptyHostBans = (BoundedRecords.Num() > 0);
		ClientSyncHostBanRecords(BoundedRecords);
	}
	else if (bLastSyncedNonEmptyHostBans)
	{
		bLastSyncedNonEmptyHostBans = false;
		ClientSyncHostBanRecords(TArray<FMNA_HostBanRecord>());
	}
}

void UMNA_ChatControllerComponent::ClientSyncHostBanRecords_Implementation(const TArray<FMNA_HostBanRecord>& BanRecords)
{
	CachedHostBanRecords = BanRecords;
	if (UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		LobbyState->SetClientHostBanRecords_Local(CachedHostBanRecords);
	}
	OnHostBanRecordsSynced.Broadcast(CachedHostBanRecords);
}

void UMNA_ChatControllerComponent::ClientNotifyHostAdminActionResult_Implementation(
	bool bSuccess,
	const FString& ActionTag,
	const FString& FeedbackMessage)
{
	OnHostAdminActionFeedback.Broadcast(bSuccess, ActionTag, FeedbackMessage);
}

bool UMNA_ChatControllerComponent::ServerHostKickPlayer_Validate(const FString& TargetStableId, const FString& Reason)
{
	return TargetStableId.Len() <= MNA_ChatController_Private::MaxRpcStableIdLen &&
		Reason.Len() <= MNA_ChatController_Private::MaxRpcReasonLen;
}

void UMNA_ChatControllerComponent::ServerHostKickPlayer_Implementation(const FString& TargetStableId, const FString& Reason)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	TryBindVoteLobbyState();

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (LobbyState && LobbyState->HostKickPlayer_Authority(PC, TargetStableId, Reason))
	{
		ClientNotifyHostAdminActionResult(true, TEXT("KickPlayer"), TEXT("已将目标玩家移出房间。"));
		return;
	}

	const FString FailMsg = TEXT("【操作被拒绝】仅房主（或协管员）可移出普通玩家，且不可移出房主、宿主机或自己。");
	SendFeedbackToClient(FailMsg);
	ClientNotifyHostAdminActionResult(false, TEXT("KickPlayer"), FailMsg);
}

bool UMNA_ChatControllerComponent::ServerHostBanPlayer_Validate(
	const FString& TargetStableId,
	const FString& TargetNickname,
	const FString& Reason)
{
	return TargetStableId.Len() <= MNA_ChatController_Private::MaxRpcStableIdLen &&
		TargetNickname.Len() <= MNA_ChatController_Private::MaxRpcNicknameLen &&
		Reason.Len() <= MNA_ChatController_Private::MaxRpcReasonLen;
}

void UMNA_ChatControllerComponent::ServerHostBanPlayer_Implementation(
	const FString& TargetStableId,
	const FString& TargetNickname,
	const FString& Reason)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	TryBindVoteLobbyState();

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (LobbyState && LobbyState->HostBanPlayer_Authority(PC, TargetStableId, TargetNickname, Reason))
	{
		ClientNotifyHostAdminActionResult(true, TEXT("BanPlayer"), TEXT("已将目标玩家加入房间黑名单并移出。"));
		return;
	}

	const FString FailMsg = TEXT("【操作被拒绝】仅房主可拉黑封禁普通玩家，且不可封禁房主、宿主机或自己。");
	SendFeedbackToClient(FailMsg);
	ClientNotifyHostAdminActionResult(false, TEXT("BanPlayer"), FailMsg);
}

bool UMNA_ChatControllerComponent::ServerHostUnbanPlayer_Validate(const FString& TargetStableId)
{
	return TargetStableId.Len() <= MNA_ChatController_Private::MaxRpcStableIdLen;
}

void UMNA_ChatControllerComponent::ServerHostUnbanPlayer_Implementation(const FString& TargetStableId)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	TryBindVoteLobbyState();

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (LobbyState && LobbyState->HostUnbanPlayer_Authority(PC, TargetStableId))
	{
		ClientNotifyHostAdminActionResult(true, TEXT("UnbanPlayer"), TEXT("已解除目标玩家的房间黑名单封禁。"));
		return;
	}

	const FString FailMsg = TEXT("【操作被拒绝】解除黑名单封禁失败（仅房主可执行，或未找到该封禁记录）。");
	SendFeedbackToClient(FailMsg);
	ClientNotifyHostAdminActionResult(false, TEXT("UnbanPlayer"), FailMsg);
}

bool UMNA_ChatControllerComponent::ServerHostSetPlayerPermissions_Validate(const FMNA_PlayerPermissionRecord& UpdatedRecord)
{
	return UpdatedRecord.StablePlayerId.Len() <= MNA_ChatController_Private::MaxRpcStableIdLen &&
		UpdatedRecord.LastKnownNickname.Len() <= MNA_ChatController_Private::MaxRpcNicknameLen &&
		FMath::IsFinite(UpdatedRecord.ChatMutedUntilServerTime) &&
		MNA_ChatController_Private::IsValidPrivilegeRoleEnum(UpdatedRecord.Role);
}

void UMNA_ChatControllerComponent::ServerHostSetPlayerPermissions_Implementation(const FMNA_PlayerPermissionRecord& UpdatedRecord)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	TryBindVoteLobbyState();

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (LobbyState && LobbyState->HostSetPlayerPermissions_Authority(PC, UpdatedRecord))
	{
		PushHostBanRecordsToPlayerByStableId_Authority(UpdatedRecord.StablePlayerId);
		ClientNotifyHostAdminActionResult(true, TEXT("SetPlayerPermissions"), TEXT("已更新玩家房间权限。"));
		return;
	}

	const FString FailMsg = TEXT("【操作被拒绝】修改玩家权限失败（仅房主或协管员可执行，且房主与宿主机权限不可被限制）。");
	SendFeedbackToClient(FailMsg);
	ClientNotifyHostAdminActionResult(false, TEXT("SetPlayerPermissions"), FailMsg);
}

bool UMNA_ChatControllerComponent::ServerHostMutePlayerChat_Validate(const FString& TargetStableId, float DurationSeconds)
{
	return TargetStableId.Len() <= MNA_ChatController_Private::MaxRpcStableIdLen &&
		FMath::IsFinite(DurationSeconds) &&
		DurationSeconds >= -1.0f &&
		DurationSeconds <= 86400.0f;
}

void UMNA_ChatControllerComponent::ServerHostMutePlayerChat_Implementation(const FString& TargetStableId, float DurationSeconds)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	TryBindVoteLobbyState();

	if (!FMath::IsFinite(DurationSeconds))
	{
		const FString FailMsg = TEXT("【操作被拒绝】禁言时长参数无效。");
		SendFeedbackToClient(FailMsg);
		ClientNotifyHostAdminActionResult(false, TEXT("MutePlayerChat"), FailMsg);
		return;
	}

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (LobbyState && LobbyState->HostMutePlayerChat_Authority(PC, TargetStableId, DurationSeconds))
	{
		const FString SuccessMsg = (DurationSeconds <= 0.0f)
			? TEXT("已解除目标玩家的聊天禁言。")
			: FString::Printf(TEXT("已将目标玩家禁言 %.0f 秒。"), FMath::Clamp(DurationSeconds, 1.0f, 86400.0f));
		ClientNotifyHostAdminActionResult(true, TEXT("MutePlayerChat"), SuccessMsg);
		return;
	}

	const FString FailMsg = TEXT("【操作被拒绝】禁言/解禁失败（仅房主或协管员可执行，且房主与宿主机不可被禁言）。");
	SendFeedbackToClient(FailMsg);
	ClientNotifyHostAdminActionResult(false, TEXT("MutePlayerChat"), FailMsg);
}

bool UMNA_ChatControllerComponent::ServerHostUpdateRoomBaseSettings_Validate(const FMNA_RoomBaseSettings& NewSettings)
{
	return NewSettings.RoomName.Len() <= MNA_ChatController_Private::MaxRpcNicknameLen &&
		FMath::IsFinite(NewSettings.ChatSlowModeSeconds) &&
		FMath::IsFinite(NewSettings.ReconnectGraceSeconds);
}

void UMNA_ChatControllerComponent::ServerHostUpdateRoomBaseSettings_Implementation(const FMNA_RoomBaseSettings& NewSettings)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	TryBindVoteLobbyState();

	if (!FMath::IsFinite(NewSettings.ChatSlowModeSeconds) || !FMath::IsFinite(NewSettings.ReconnectGraceSeconds))
	{
		const FString FailMsg = TEXT("【操作被拒绝】房间设置包含非法数值参数。");
		SendFeedbackToClient(FailMsg);
		ClientNotifyHostAdminActionResult(false, TEXT("UpdateRoomBaseSettings"), FailMsg);
		return;
	}

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (LobbyState && LobbyState->HostUpdateRoomBaseSettings_Authority(PC, NewSettings))
	{
		ClientNotifyHostAdminActionResult(true, TEXT("UpdateRoomBaseSettings"), TEXT("房间基础设置已由服务端权威同步生效。"));
		return;
	}

	const FString FailMsg = TEXT("【操作被拒绝】仅房主有权修改房间基础设置。");
	SendFeedbackToClient(FailMsg);
	ClientNotifyHostAdminActionResult(false, TEXT("UpdateRoomBaseSettings"), FailMsg);
}

// ============================================================================
// 3D Tactical World Ping (MNA-P1-16 / MNA-P2-09)
// ============================================================================

bool UMNA_ChatControllerComponent::RequestWorldPingFromView(EMNA_PingType PingType, float MaxTraceDistance)
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableWorldPingSystem) return false;
	if (const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		if (LobbyState->IsMandatoryVoteActive()) return false;
	}

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC) return false;

	UWorld* World = GetWorld();
	if (!World) return false;

	FVector ViewLocation = FVector::ZeroVector;
	FRotator ViewRotation = FRotator::ZeroRotator;
	PC->GetPlayerViewPoint(ViewLocation, ViewRotation);

	const float SafeMaxArg = (FMath::IsFinite(MaxTraceDistance) && MaxTraceDistance > 0.f) ? MaxTraceDistance : Config.WorldPingMaxTraceDistance;
	const float DesiredMax = FMath::Min(SafeMaxArg, Config.WorldPingMaxTraceDistance);
	const float ClampedDist = FMath::Clamp(DesiredMax, 500.f, 50000.f);
	const FVector TraceEnd = ViewLocation + (ViewRotation.Vector() * ClampedDist);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MNA_WorldPingTrace), false);
	if (APawn* Pawn = PC->GetPawn())
	{
		QueryParams.AddIgnoredActor(Pawn);
	}

	FHitResult HitResult;
	const bool bHit = World->LineTraceSingleByChannel(HitResult, ViewLocation, TraceEnd, ECC_Visibility, QueryParams);
	const FVector PingLocation = bHit ? HitResult.ImpactPoint : TraceEnd;
	const FVector PingNormal = (bHit && !HitResult.ImpactNormal.ContainsNaN() && !HitResult.ImpactNormal.IsNearlyZero())
		? HitResult.ImpactNormal.GetSafeNormal()
		: FVector::UpVector;
	AActor* HitActor = (bHit && IsValid(HitResult.GetActor()) && HitResult.GetActor()->GetIsReplicated())
		? HitResult.GetActor()
		: nullptr;

	ServerRequestWorldPing(PingType, PingLocation, PingNormal, HitActor);
	return true;
}

bool UMNA_ChatControllerComponent::ServerRequestWorldPing_Validate(
	EMNA_PingType PingType,
	FVector_NetQuantize WorldLocation,
	FVector_NetQuantizeNormal SurfaceNormal,
	AActor* TargetActor)
{
	if (!MNA_ChatController_Private::IsValidPingTypeEnum(PingType)) return false;
	if (WorldLocation.ContainsNaN() || SurfaceNormal.ContainsNaN()) return false;
	if (!FMath::IsFinite(WorldLocation.X) || !FMath::IsFinite(WorldLocation.Y) || !FMath::IsFinite(WorldLocation.Z)) return false;
	if (!FMath::IsFinite(SurfaceNormal.X) || !FMath::IsFinite(SurfaceNormal.Y) || !FMath::IsFinite(SurfaceNormal.Z)) return false;
	return true;
}

void UMNA_ChatControllerComponent::ServerRequestWorldPing_Implementation(
	EMNA_PingType PingType,
	FVector_NetQuantize WorldLocation,
	FVector_NetQuantizeNormal SurfaceNormal,
	AActor* TargetActor)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;
	if (!MNA_ChatController_Private::IsValidPingTypeEnum(PingType)) return;
	if (WorldLocation.ContainsNaN() || SurfaceNormal.ContainsNaN()) return;
	if (!FMath::IsFinite(WorldLocation.X) || !FMath::IsFinite(WorldLocation.Y) || !FMath::IsFinite(WorldLocation.Z)) return;
	if (!FMath::IsFinite(SurfaceNormal.X) || !FMath::IsFinite(SurfaceNormal.Y) || !FMath::IsFinite(SurfaceNormal.Z)) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableWorldPingSystem)
	{
		SendFeedbackToClient(TEXT("当前房间已禁用 3D 战术标记功能。"));
		return;
	}

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (!LobbyState) return;

	const double NowSeconds = GetServerAuthorityTimeSeconds();
	if (!TryConsumeRateLimitToken(NowSeconds))
	{
		SendFeedbackToClient(TEXT("标记过于频繁，请稍后再试。"));
		return;
	}

	const FString SenderId = UMNA_IdentityLibrary::ResolvePlayerStableId(PC->PlayerState);
	if (!LobbyState->CanPlayerPlaceWorldPing(SenderId))
	{
		SendFeedbackToClient(TEXT("【权限受限】房主已禁止你使用 3D 战术标点。"));
		return;
	}
	if (!CheckSenderNotMuted_Authority(SenderId, NowSeconds, TEXT("发布 3D 标记"))) return;

	FVector ViewLoc = FVector::ZeroVector;
	FRotator ViewRot = FRotator::ZeroRotator;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	if (ViewLoc.IsNearlyZero())
	{
		if (const APawn* OwnedPawn = PC->GetPawn()) ViewLoc = OwnedPawn->GetActorLocation();
		else if (const AActor* ViewTarget = PC->GetViewTarget(); IsValid(ViewTarget) && ViewTarget != PC) ViewLoc = ViewTarget->GetActorLocation();
	}
	if (ViewLoc.ContainsNaN()) return;
	const float SafeTraceConfig = FMath::IsFinite(Config.WorldPingMaxTraceDistance) ? Config.WorldPingMaxTraceDistance : 10000.f;
	const float MaxAllowedDist = FMath::Clamp(SafeTraceConfig, 500.f, 50000.f) + 800.f;
	if (FVector::DistSquared(ViewLoc, FVector(WorldLocation)) > FMath::Square(MaxAllowedDist))
	{
		SendFeedbackToClient(TEXT("标记目标超出最大有效距离。"));
		return;
	}

	float RemainingCooldown = 0.0f;
	if (!LobbyState->CheckAndConsumeWorldPingCooldown_Authority(SenderId, NowSeconds, LobbyState->GetWorldPingCooldownSeconds(), RemainingCooldown))
	{
		SendFeedbackToClient(FString::Printf(TEXT("标记冷却中，请 %.1f 秒后再试。"), FMath::Max(0.1f, RemainingCooldown)));
		return;
	}

	AActor* ReplicatedTarget = (IsValid(TargetActor) && TargetActor->GetIsReplicated()) ? TargetActor : nullptr;
	const FVector SafeNormal = SurfaceNormal.IsNearlyZero() ? FVector::UpVector : FVector(SurfaceNormal).GetSafeNormal();
	const FString SenderName = MNA_ChatController_Private::ResolvePlayerDisplayNickname(
		PC->PlayerState,
		Config.bApplyModerationToNicknames);

	const int32 PingId = LobbyState->AddWorldPing_Authority(
		SenderId,
		SenderName,
		PingType,
		WorldLocation,
		SafeNormal,
		ReplicatedTarget,
		Config.DefaultWorldPingDurationSeconds);

	if (PingId > 0)
	{
		if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
		{
			const FString TypeLabel = UMNA_LobbyStateComponent::GetPingTypeDisplayName(PingType);
			const FString TargetSuffix = IsValid(ReplicatedTarget)
				? FString::Printf(TEXT(" -> [%s]"), *UMNA_IdentityLibrary::TruncateUtf16Safe(ReplicatedTarget->GetName(), 48))
				: FString::Printf(TEXT(" (%.0f, %.0f, %.0f)"), WorldLocation.X, WorldLocation.Y, WorldLocation.Z);
			// Attach real SenderStableId so /block filters world ping notices from blocked players
			ChatState->BroadcastChatMessage_Authority(
				SenderId,
				TEXT("系统"),
				FString::Printf(TEXT("[%s] %s 发布了标记%s"), *TypeLabel, *SenderName, *TargetSuffix),
				EMNA_ChatMessageType::System,
				MNA_Tags::Chat_Channel_System,
				true);
		}
	}
}

// ============================================================================
// Collective & Mandatory Voting RPCs (MNA-P1-19 / MNA-P1-22 / MNA-P2-09)
// ============================================================================

bool UMNA_ChatControllerComponent::ServerStartVote_Validate(
	EMNA_VoteType VoteType,
	const FString& TopicTitle,
	const FString& TargetPayload)
{
	return MNA_ChatController_Private::IsValidVoteTypeEnum(VoteType) &&
		TopicTitle.Len() <= MNA_ChatController_Private::MaxRpcTopicLen &&
		TargetPayload.Len() <= MNA_ChatController_Private::MaxRpcPayloadLen;
}

void UMNA_ChatControllerComponent::ServerStartVote_Implementation(
	EMNA_VoteType VoteType,
	const FString& TopicTitle,
	const FString& TargetPayload)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;

	const double NowSeconds = GetServerAuthorityTimeSeconds();
	if (!TryConsumeRateLimitToken(NowSeconds))
	{
		SendFeedbackToClient(TEXT("发起投票过于频繁，请稍后再试。"));
		return;
	}

	StartVoteInternal_Authority(VoteType, TopicTitle, TargetPayload);
}

bool UMNA_ChatControllerComponent::ServerStartMandatoryVote_Validate(
	EMNA_VoteType VoteType,
	const FString& TopicTitle,
	const FString& TargetPayload)
{
	return MNA_ChatController_Private::IsValidVoteTypeEnum(VoteType) &&
		TopicTitle.Len() <= MNA_ChatController_Private::MaxRpcTopicLen &&
		TargetPayload.Len() <= MNA_ChatController_Private::MaxRpcPayloadLen;
}

void UMNA_ChatControllerComponent::ServerStartMandatoryVote_Implementation(
	EMNA_VoteType VoteType,
	const FString& TopicTitle,
	const FString& TargetPayload)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;

	const double NowSeconds = GetServerAuthorityTimeSeconds();
	if (!TryConsumeRateLimitToken(NowSeconds))
	{
		SendFeedbackToClient(TEXT("发起投票过于频繁，请稍后再试。"));
		return;
	}

	StartMandatoryVoteInternal_Authority(VoteType, TopicTitle, TargetPayload);
}

bool UMNA_ChatControllerComponent::SanitizeVoteTopicOrNotifyClient_Authority(
	const FString& RawTopic,
	const FString& DefaultTopic,
	FString& OutCleanTopic)
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	FString Working = UMNA_IdentityLibrary::TruncateUtf16Safe(RawTopic.TrimStartAndEnd(), 64);
	if (Working.IsEmpty())
	{
		OutCleanTopic = DefaultTopic;
		return true;
	}

	if (Config.bEnableCharsetWhitelist)
	{
		FString BadChar;
		if (UMNA_ChatModerationLibrary::ContainsDisallowedCharacters(Working, BadChar))
		{
			SendFeedbackToClient(FString::Printf(TEXT("【系统拦截】投票标题仅允许输入中文、英文、数字及 Emoji，包含不支持的字符「%s」。"), *BadChar));
			return false;
		}
	}

	if (Config.bBlockChatUrls && UMNA_ChatModerationLibrary::ContainsUrl(Working))
	{
		SendFeedbackToClient(TEXT("【系统拦截】投票标题禁止包含网址或外部链接！"));
		return false;
	}

	if (Config.bEnableProfanityFilter)
	{
		if (Config.bRejectMessagesWithSensitiveWords && UMNA_ChatModerationLibrary::ContainsSensitiveWords(Working))
		{
			SendFeedbackToClient(TEXT("【系统拦截】投票标题包含违规敏感词汇，已被拦截！"));
			return false;
		}
		int32 HitCount = 0;
		Working = UMNA_ChatModerationLibrary::MaskSensitiveWords(Working, HitCount);
	}

	OutCleanTopic = MNA_ChatController_Private::SanitizeSingleLineTopicBasic(Working, 64);
	if (OutCleanTopic.IsEmpty())
	{
		OutCleanTopic = DefaultTopic;
	}
	return true;
}

void UMNA_ChatControllerComponent::StartVoteInternal_Authority(
	EMNA_VoteType VoteType,
	const FString& TopicTitle,
	const FString& TargetPayload)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableCollectiveVoteSystem)
	{
		SendFeedbackToClient(TEXT("当前房间已禁用多人投票系统。"));
		return;
	}
	if (VoteType == EMNA_VoteType::KickPlayer && !Config.bEnableVoteKick)
	{
		SendFeedbackToClient(TEXT("当前房间已禁用投票踢人功能。"));
		return;
	}

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (!LobbyState) return;

	const FString InitiatorId = UMNA_IdentityLibrary::ResolvePlayerStableId(PC->PlayerState);
	const double NowSeconds = GetServerAuthorityTimeSeconds();
	if (!CheckSenderNotMuted_Authority(InitiatorId, NowSeconds, TEXT("发起投票"))) return;

	if (!LobbyState->CanPlayerInitiateVote(InitiatorId))
	{
		SendFeedbackToClient(TEXT("【权限受限】房主已禁止你发起投票，或当前房间仅允许房主发起投票。"));
		return;
	}

	if (!LobbyState->HasControllerHostPrivilege(PC))
	{
		const double Elapsed = NowSeconds - LastVoteStartServerTime;
		if (Elapsed >= 0.0 && Elapsed < MNA_ChatController_Private::VoteStartCooldownSeconds)
		{
			SendFeedbackToClient(FString::Printf(
				TEXT("发起投票冷却中，请 %.0f 秒后再试。"),
				FMath::CeilToFloat(static_cast<float>(MNA_ChatController_Private::VoteStartCooldownSeconds - Elapsed))));
			return;
		}
	}

	FString EffectivePayload = UMNA_IdentityLibrary::TruncateUtf16Safe(TargetPayload.TrimStartAndEnd(), 128);
	if (VoteType == EMNA_VoteType::KickPlayer)
	{
		bool bAmbiguous = false;
		const APlayerState* TargetPS = FindPlayerStateByNameOrStableId(EffectivePayload, &bAmbiguous);
		if (bAmbiguous)
		{
			SendFeedbackToClient(TEXT("匹配到多名同名在线玩家，请改用唯一 StablePlayerId 发起投票移出。"));
			return;
		}
		if (!TargetPS || TargetPS == PC->PlayerState)
		{
			SendFeedbackToClient(TEXT("投票移出目标不存在、已离线或为自身。"));
			return;
		}
		const FString TargetStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPS);
		if (LobbyState->IsPlayerLobbyHost(TargetPS) ||
			LobbyState->IsPlayerNetworkServerHost(TargetStableId) ||
			(!LobbyState->GetHostStableId().IsEmpty() && TargetStableId == LobbyState->GetHostStableId()))
		{
			SendFeedbackToClient(TEXT("【权限保护】房主与宿主机拥有房间最高权限，不可对其发起投票踢人！"));
			return;
		}
		if (!TargetStableId.IsEmpty()) EffectivePayload = TargetStableId;
	}

	if (LobbyState->IsVoteInProgress())
	{
		SendFeedbackToClient(TEXT("当前已有进行中的投票，请等待其结束后再发起。"));
		return;
	}

	FString CleanTitle;
	if (!SanitizeVoteTopicOrNotifyClient_Authority(TopicTitle, TEXT("全员就绪确认"), CleanTitle)) return;

	const FString InitiatorName = MNA_ChatController_Private::ResolvePlayerDisplayNickname(
		PC->PlayerState,
		Config.bApplyModerationToNicknames);
	if (LobbyState->StartVoteSession_Authority(VoteType, CleanTitle, EffectivePayload, InitiatorId, InitiatorName, Config.DefaultVoteDurationSeconds, 0))
	{
		LastVoteStartServerTime = NowSeconds;
	}
	else
	{
		SendFeedbackToClient(TEXT("无法发起投票（观战者不可发起投票或当前不满足发起条件）。"));
	}
}

void UMNA_ChatControllerComponent::StartMandatoryVoteInternal_Authority(
	EMNA_VoteType VoteType,
	const FString& TopicTitle,
	const FString& TargetPayload)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableCollectiveVoteSystem)
	{
		SendFeedbackToClient(TEXT("当前房间已禁用多人投票系统。"));
		return;
	}
	if (!Config.bEnableMandatoryBlockingVote)
	{
		SendFeedbackToClient(TEXT("当前房间已禁用强制锁屏暂停投票。"));
		return;
	}
	if (VoteType == EMNA_VoteType::KickPlayer && !Config.bEnableVoteKick)
	{
		SendFeedbackToClient(TEXT("当前房间已禁用投票踢人功能。"));
		return;
	}

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (!LobbyState) return;

	const FString InitiatorId = UMNA_IdentityLibrary::ResolvePlayerStableId(PC->PlayerState);
	const double NowSeconds = GetServerAuthorityTimeSeconds();
	if (!CheckSenderNotMuted_Authority(InitiatorId, NowSeconds, TEXT("发起强制投票"))) return;

	if (!LobbyState->CanPlayerInitiateVote(InitiatorId))
	{
		SendFeedbackToClient(TEXT("【权限受限】房主已禁止你发起投票，或当前房间仅允许房主发起投票。"));
		return;
	}

	if (!LobbyState->HasControllerHostPrivilege(PC))
	{
		const double Elapsed = NowSeconds - LastVoteStartServerTime;
		if (Elapsed >= 0.0 && Elapsed < MNA_ChatController_Private::VoteStartCooldownSeconds)
		{
			SendFeedbackToClient(FString::Printf(
				TEXT("发起投票冷却中，请 %.0f 秒后再试。"),
				FMath::CeilToFloat(static_cast<float>(MNA_ChatController_Private::VoteStartCooldownSeconds - Elapsed))));
			return;
		}
	}

	FString EffectivePayload = UMNA_IdentityLibrary::TruncateUtf16Safe(TargetPayload.TrimStartAndEnd(), 128);
	if (VoteType == EMNA_VoteType::KickPlayer)
	{
		bool bAmbiguous = false;
		const APlayerState* TargetPS = FindPlayerStateByNameOrStableId(EffectivePayload, &bAmbiguous);
		if (bAmbiguous)
		{
			SendFeedbackToClient(TEXT("匹配到多名同名在线玩家，请改用唯一 StablePlayerId 发起投票移出。"));
			return;
		}
		if (!TargetPS || TargetPS == PC->PlayerState)
		{
			SendFeedbackToClient(TEXT("投票移出目标不存在、已离线或为自身。"));
			return;
		}
		const FString TargetStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPS);
		if (LobbyState->IsPlayerLobbyHost(TargetPS) ||
			LobbyState->IsPlayerNetworkServerHost(TargetStableId) ||
			(!LobbyState->GetHostStableId().IsEmpty() && TargetStableId == LobbyState->GetHostStableId()))
		{
			SendFeedbackToClient(TEXT("【权限保护】房主与宿主机拥有房间最高权限，不可对其发起投票踢人！"));
			return;
		}
		if (!TargetStableId.IsEmpty()) EffectivePayload = TargetStableId;
	}

	if (LobbyState->IsVoteInProgress())
	{
		SendFeedbackToClient(TEXT("当前已有进行中的投票，请等待其结束后再发起。"));
		return;
	}

	const FString DefaultTitle = (VoteType == EMNA_VoteType::ReadyCheck)
		? TEXT("全员就位强制确认")
		: TEXT("是否同意执行当前团队决策？");
	FString CleanTitle;
	if (!SanitizeVoteTopicOrNotifyClient_Authority(TopicTitle, DefaultTitle, CleanTitle)) return;

	const FString InitiatorName = MNA_ChatController_Private::ResolvePlayerDisplayNickname(
		PC->PlayerState,
		Config.bApplyModerationToNicknames);
	if (LobbyState->StartMandatoryVoteSession_Authority(VoteType, CleanTitle, EffectivePayload, InitiatorId, InitiatorName, 0))
	{
		LastVoteStartServerTime = NowSeconds;
	}
	else
	{
		SendFeedbackToClient(TEXT("无法发起强制暂停投票（仅房主或协管员可发起强制锁屏投票）。"));
	}
}

bool UMNA_ChatControllerComponent::ServerCastVote_Validate(bool bApprove)
{
	return true;
}

void UMNA_ChatControllerComponent::ServerCastVote_Implementation(bool bApprove)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableCollectiveVoteSystem) return;

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (!LobbyState || !LobbyState->IsVoteInProgress())
	{
		SendFeedbackToClient(TEXT("当前没有进行中的投票。"));
		return;
	}

	const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState);
	if (PC->PlayerState->IsOnlyASpectator() || (LobbyComp && LobbyComp->IsSpectating()))
	{
		SendFeedbackToClient(TEXT("观战状态下不参与本轮投票。"));
		return;
	}

	const FString VoterId = UMNA_IdentityLibrary::ResolvePlayerStableId(PC->PlayerState);
	if (!LobbyState->CastVote_Authority(VoterId, bApprove))
	{
		SendFeedbackToClient(TEXT("您已经在本轮投票中投过票了。"));
	}
}

// ============================================================================
// Chat Pipeline, Rate Limiting & Slash Commands (MNA-P1-18/19/22, MNA-P0-03, MNA-P2-09/13)
// ============================================================================

void UMNA_ChatControllerComponent::SendChatOrCommand(const FString& RawMessage, FGameplayTag ChannelTag)
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableChatSystem) return;

	FString Trimmed = RawMessage;
	Trimmed.TrimStartAndEndInline();
	if (Trimmed.IsEmpty()) return;

	if (Config.bEnableSlashCommands)
	{
		// Local-only slash commands handled immediately on client without network round-trip
		if (Trimmed.Equals(TEXT("/clear"), ESearchCase::IgnoreCase))
		{
			if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
			{
				ChatState->RequestClearLocalChatHistory();
			}
			return;
		}
		if (Trimmed.Equals(TEXT("/help"), ESearchCase::IgnoreCase))
		{
			if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
			{
				FMNA_ChatMessageItem HelpItem;
				HelpItem.SequenceId = 0;
				HelpItem.ChannelTag = MNA_Tags::Chat_Channel_System;
				HelpItem.SenderStableId = TEXT("SYSTEM");
				HelpItem.SenderNickname = TEXT("指令帮助");
				HelpItem.MessageContent = TEXT("可用指令: /help, /clear, /admin (房主面板), /w <昵称> <内容>, /roll [上限], /ping [danger|item|help|ack], /spectate (切换观战), /specnext /specprev (切换队友视角), /deploy (房主部署观战玩家), /netsim <off|mild|high|severe> (弱网模拟), /afk, /readycheck [标题], /vote <议题>, /mreadycheck [标题], /mvote [议题], /votekick <昵称>, /yes /no | 房主管理: /kick, /ban, /unban, /mute, /unmute, /slowmode, /host | 本地屏蔽: /block /unblock（含空格昵称支持双引号包裹）");
				HelpItem.Timestamp = FDateTime::UtcNow();
				HelpItem.MessageType = EMNA_ChatMessageType::CommandFeedback;
				ChatState->PushLocalChatMessage(HelpItem);
			}
			return;
		}
		if (Trimmed.Equals(TEXT("/admin"), ESearchCase::IgnoreCase))
		{
			CloseChatInput();
			ToggleHostAdminPanel();
			return;
		}
		if (Trimmed.Equals(TEXT("/netsim"), ESearchCase::IgnoreCase) || Trimmed.StartsWith(TEXT("/netsim "), ESearchCase::IgnoreCase))
		{
			const FString PresetArg = Trimmed.Mid(7).TrimStartAndEnd();
			EMNA_NetSimPreset ParsedPreset = EMNA_NetSimPreset::Off;
			if (!PresetArg.IsEmpty() && UMNA_NetDiagnosticsLibrary::TryParseNetSimPresetToken(PresetArg, ParsedPreset))
			{
				RequestApplyNetSimulationPreset(ParsedPreset);
			}
			else if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
			{
				FMNA_ChatMessageItem UsageMsg;
				UsageMsg.ChannelTag = MNA_Tags::Chat_Channel_System;
				UsageMsg.SenderNickname = TEXT("网络诊断");
				UsageMsg.MessageContent = TEXT("用法: /netsim <off | mild | high | severe>（一键切换正常网络 / 轻度波动 / 高延迟 / 恶劣弱网模拟）");
				UsageMsg.Timestamp = FDateTime::UtcNow();
				UsageMsg.MessageType = EMNA_ChatMessageType::CommandFeedback;
				ChatState->PushLocalChatMessage(UsageMsg);
			}
			return;
		}
		if (Trimmed.Equals(TEXT("/ping"), ESearchCase::IgnoreCase) || Trimmed.StartsWith(TEXT("/ping "), ESearchCase::IgnoreCase))
		{
			const FString Arg = Trimmed.Mid(5).TrimStartAndEnd();
			EMNA_PingType PingType = EMNA_PingType::Location;
			if (Arg.Equals(TEXT("danger"), ESearchCase::IgnoreCase)) PingType = EMNA_PingType::Danger;
			else if (Arg.Equals(TEXT("item"), ESearchCase::IgnoreCase)) PingType = EMNA_PingType::Item;
			else if (Arg.Equals(TEXT("help"), ESearchCase::IgnoreCase)) PingType = EMNA_PingType::Help;
			else if (Arg.Equals(TEXT("ack"), ESearchCase::IgnoreCase)) PingType = EMNA_PingType::Acknowledge;
			RequestWorldPingFromView(PingType);
			return;
		}
		if (Trimmed.Equals(TEXT("/block"), ESearchCase::IgnoreCase) ||
			Trimmed.StartsWith(TEXT("/block "), ESearchCase::IgnoreCase) ||
			Trimmed.Equals(TEXT("/unblock"), ESearchCase::IgnoreCase) ||
			Trimmed.StartsWith(TEXT("/unblock "), ESearchCase::IgnoreCase))
		{
			const bool bMute = Trimmed.StartsWith(TEXT("/block"), ESearchCase::IgnoreCase) && !Trimmed.StartsWith(TEXT("/unblock"), ESearchCase::IgnoreCase);
			const FString TargetName = MNA_ChatController_Private::StripSurroundingQuotes(Trimmed.Mid(bMute ? 6 : 8));
			UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this);
			if (!ChatState) return;

			auto PushLocalFeedback = [ChatState](const FString& Msg)
			{
				FMNA_ChatMessageItem Feedback;
				Feedback.ChannelTag = MNA_Tags::Chat_Channel_System;
				Feedback.SenderNickname = TEXT("系统");
				Feedback.MessageContent = Msg;
				Feedback.Timestamp = FDateTime::UtcNow();
				Feedback.MessageType = EMNA_ChatMessageType::CommandFeedback;
				ChatState->PushLocalChatMessage(Feedback);
			};

			if (TargetName.IsEmpty())
			{
				PushLocalFeedback(bMute ? TEXT("用法: /block <玩家昵称或StableId>") : TEXT("用法: /unblock <玩家昵称或StableId>"));
				return;
			}

			const APlayerController* OwningPC = Cast<APlayerController>(GetOwner());
			const FString LocalSelfId = OwningPC ? UMNA_IdentityLibrary::ResolvePlayerStableId(OwningPC->PlayerState) : FString();

			FString MatchedId;
			FString MatchedDisplay = TargetName;
			bool bAmbiguous = false;
			if (const APlayerState* MatchedPS = FindPlayerStateByNameOrStableId(TargetName, &bAmbiguous))
			{
				MatchedId = UMNA_IdentityLibrary::ResolvePlayerStableId(MatchedPS);
				MatchedDisplay = MNA_ChatController_Private::ResolvePlayerDisplayNickname(MatchedPS, false);
			}
			else if (bAmbiguous)
			{
				PushLocalFeedback(FString::Printf(TEXT("存在多名同名在线玩家 [%s]，请改用其唯一 StableId。"), *TargetName));
				return;
			}

			if (!bMute && MatchedId.IsEmpty())
			{
				MatchedId = ChatState->FindMutedStableIdByNicknameOrId(TargetName);
			}

			if (MatchedId.IsEmpty())
			{
				PushLocalFeedback(FString::Printf(TEXT("未找到目标玩家: %s"), *TargetName));
				return;
			}
			if (bMute && !LocalSelfId.IsEmpty() && MatchedId.Equals(LocalSelfId, ESearchCase::IgnoreCase))
			{
				PushLocalFeedback(TEXT("不能屏蔽自己。"));
				return;
			}

			if (bMute) ChatState->MutePlayerByStableId(MatchedId, MatchedDisplay);
			else ChatState->UnmutePlayerByStableId(MatchedId);
			ChatState->SaveMuteListToClientProfile();

			PushLocalFeedback(FString::Printf(TEXT("已%s玩家 [%s]（已保存至本地偏好）"), bMute ? TEXT("屏蔽") : TEXT("解除屏蔽"), *MatchedDisplay));
			return;
		}
	}

	FGameplayTag EffectiveChannel = ChannelTag;
	if (!EffectiveChannel.IsValid() || !UMNA_ChatStateComponent::IsPlayerSendableChannelTag(EffectiveChannel))
	{
		EffectiveChannel = (Config.DefaultChatChannelTag.IsValid() && UMNA_ChatStateComponent::IsPlayerSendableChannelTag(Config.DefaultChatChannelTag))
			? Config.DefaultChatChannelTag
			: MNA_Tags::Chat_Channel_Global;
	}

	ServerSendChatMessage(Trimmed, EffectiveChannel);
}

bool UMNA_ChatControllerComponent::ServerSendChatMessage_Validate(const FString& RawMessage, FGameplayTag ChannelTag)
{
	return RawMessage.Len() <= MNA_ChatController_Private::MaxRpcChatMessageLen &&
		UMNA_ChatStateComponent::IsPlayerSendableChannelTag(ChannelTag);
}

bool UMNA_ChatControllerComponent::EvaluateChatSendPermissionAndModeration_Authority(
	const FString& RawContent,
	FString& OutSanitizedContent,
	bool bConsumeRateLimitToken)
{
	OutSanitizedContent.Reset();
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return false;

	const double NowSeconds = GetServerAuthorityTimeSeconds();

	// Consume token-bucket FIRST before mute feedback & AC moderation so rate-limited bursts never dirty anti-spam state or burn AC CPU
	if (bConsumeRateLimitToken && !TryConsumeRateLimitToken(NowSeconds))
	{
		SendFeedbackToClient(TEXT("发言过于频繁，请稍后再试。"));
		return false;
	}

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	const APlayerState* PS = PC->PlayerState;
	const FString SenderId = PS ? UMNA_IdentityLibrary::ResolvePlayerStableId(PS) : FString();

	if (LobbyState)
	{
		float RemainingMuteSecs = 0.0f;
		if (!LobbyState->CanPlayerSendChat(SenderId, RemainingMuteSecs))
		{
			if (RemainingMuteSecs > 0.05f)
			{
				SendFeedbackToClient(FString::Printf(TEXT("【权限受限】你已被房主限制发言权限（剩余禁言 %.0f 秒）。"), FMath::CeilToFloat(RemainingMuteSecs)));
			}
			else
			{
				SendFeedbackToClient(TEXT("【权限受限】你已被房主限制发言权限（当前不可发送聊天消息）。"));
			}
			return false;
		}
	}

	const bool bHostIsSender = LobbyState && LobbyState->HasControllerHostPrivilege(PC);
	const float RoomSlowModeSeconds = (!bHostIsSender && LobbyState)
		? LobbyState->GetRoomBaseSettings().ChatSlowModeSeconds
		: 0.0f;

	FMNA_ChatSpamState& SpamState = ResolveServerChatSpamState_Authority(SenderId);
	const FMNA_ChatModerationResult ModResult = UMNA_ChatModerationLibrary::ModerateChatMessage(
		RawContent,
		Config,
		SpamState,
		NowSeconds,
		RoomSlowModeSeconds,
		this);

	if (!ModResult.IsAllowed())
	{
		SendFeedbackToClient(ModResult.FeedbackText.IsEmpty()
			? TEXT("【系统拦截】消息未通过商业级内容与防刷屏审查。")
			: ModResult.FeedbackText);
		return false;
	}

	OutSanitizedContent = ModResult.SanitizedText;
	if (OutSanitizedContent.IsEmpty()) return false;

	if (ModResult.Verdict == EMNA_ChatModerationVerdict::AllowedMasked && !ModResult.FeedbackText.IsEmpty())
	{
		SendFeedbackToClient(ModResult.FeedbackText);
	}
	return true;
}

void UMNA_ChatControllerComponent::ServerSendChatMessage_Implementation(const FString& RawMessage, FGameplayTag ChannelTag)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableChatSystem) return;

	FString Trimmed = RawMessage;
	Trimmed.TrimStartAndEndInline();
	if (Trimmed.IsEmpty()) return;

	if (Config.bEnableSlashCommands && Trimmed.StartsWith(TEXT("/")))
	{
		const bool bIsWhisperCmd = Trimmed.Equals(TEXT("/w"), ESearchCase::IgnoreCase) ||
			Trimmed.StartsWith(TEXT("/w "), ESearchCase::IgnoreCase);
		if (!bIsWhisperCmd)
		{
			const double CmdNowSeconds = GetServerAuthorityTimeSeconds();
			if (!TryConsumeRateLimitToken(CmdNowSeconds))
			{
				SendFeedbackToClient(TEXT("指令操作过于频繁，请稍后再试。"));
				return;
			}
		}
		if (TryExecuteServerSlashCommand(Trimmed)) return;
	}

	// Enforce player-sendable channel tag whitelist (MNA-P1-18)
	if (ChannelTag.IsValid() && !UMNA_ChatStateComponent::IsPlayerSendableChannelTag(ChannelTag))
	{
		UE_LOG(LogMNA, Warning, TEXT("[MNA Chat] Rejecting non-player channel tag '%s' in ServerSendChatMessage."), *ChannelTag.ToString());
		SendFeedbackToClient(TEXT("【系统拦截】目标聊天频道不允许玩家直接发送消息。"));
		return;
	}

	FGameplayTag EffectiveChannel = ChannelTag;
	if (!EffectiveChannel.IsValid())
	{
		EffectiveChannel = (Config.DefaultChatChannelTag.IsValid() && UMNA_ChatStateComponent::IsPlayerSendableChannelTag(Config.DefaultChatChannelTag))
			? Config.DefaultChatChannelTag
			: MNA_Tags::Chat_Channel_Global;
	}

	FString SanitizedMessage;
	if (!EvaluateChatSendPermissionAndModeration_Authority(Trimmed, SanitizedMessage, true)) return;

	UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this);
	if (!ChatState) return;

	const APlayerState* PS = PC->PlayerState;
	const FString SenderId = PS ? UMNA_IdentityLibrary::ResolvePlayerStableId(PS) : TEXT("UNKNOWN");
	const FString SenderName = MNA_ChatController_Private::ResolvePlayerDisplayNickname(PS, Config.bApplyModerationToNicknames);
	const EMNA_ChatMessageType MsgType = (EffectiveChannel == MNA_Tags::Chat_Channel_Party)
		? EMNA_ChatMessageType::Party
		: EMNA_ChatMessageType::Player;

	// Pass bAlreadyModerated=true to avoid redundant second AC automaton scan (MNA-P1-22)
	ChatState->BroadcastChatMessage_Authority(SenderId, SenderName, SanitizedMessage, MsgType, EffectiveChannel, true);
}

bool UMNA_ChatControllerComponent::TryConsumeRateLimitToken(double CurrentTimeSeconds)
{
	if (!FMath::IsFinite(CurrentTimeSeconds)) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableChatRateLimiting) return true;

	const double BurstCap = FMath::Max(1, Config.ChatRateLimitBurstCapacity);
	const double RefillRate = FMath::Max(0.1f, Config.ChatRateLimitRefillRatePerSecond);

	if (AvailableRateTokens < 0.0)
	{
		AvailableRateTokens = BurstCap;
		LastTokenRefillTimestamp = CurrentTimeSeconds;
	}
	else
	{
		if (CurrentTimeSeconds < LastTokenRefillTimestamp)
		{
			LastTokenRefillTimestamp = CurrentTimeSeconds;
		}
		const double Elapsed = FMath::Max(0.0, CurrentTimeSeconds - LastTokenRefillTimestamp);
		AvailableRateTokens = FMath::Min(BurstCap, AvailableRateTokens + Elapsed * RefillRate);
		LastTokenRefillTimestamp = CurrentTimeSeconds;
	}

	if (AvailableRateTokens < 1.0) return false;

	AvailableRateTokens -= 1.0;
	return true;
}

bool UMNA_ChatControllerComponent::ParseTargetTokenAndRemainder(
	const FString& RawArgs,
	FString& OutTargetToken,
	FString& OutRemainder,
	bool bIncludeBanRecords) const
{
	OutTargetToken.Reset();
	OutRemainder.Reset();

	const FString Trimmed = RawArgs.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	// 1. Quoted target token: "Player Name With Spaces" remainder...
	if (Trimmed[0] == TEXT('"'))
	{
		const int32 EndQuoteIdx = Trimmed.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1);
		if (EndQuoteIdx != INDEX_NONE)
		{
			OutTargetToken = Trimmed.Mid(1, EndQuoteIdx - 1).TrimStartAndEnd();
			OutRemainder = Trimmed.Mid(EndQuoteIdx + 1).TrimStartAndEnd();
			return !OutTargetToken.IsEmpty();
		}
	}

	// 2. Longest matching online player name / VerifiedNickname / StableId at whitespace boundary
	TArray<FString> Candidates;
	if (const UWorld* World = GetWorld())
	{
		if (const AGameStateBase* GS = World->GetGameState())
		{
			for (const APlayerState* PS : GS->PlayerArray)
			{
				if (!IsValid(PS)) continue;
				const FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd();
				const FString PlayerName = PS->GetPlayerName().TrimStartAndEnd();
				if (!StableId.IsEmpty()) Candidates.AddUnique(StableId);
				if (!PlayerName.IsEmpty()) Candidates.AddUnique(PlayerName);
				if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS))
				{
					const FString VerifiedNick = IdComp->GetVerifiedNickname().TrimStartAndEnd();
					if (!VerifiedNick.IsEmpty()) Candidates.AddUnique(VerifiedNick);
				}
			}
		}
	}

	if (bIncludeBanRecords)
	{
		if (const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
		{
			for (const FMNA_HostBanRecord& Entry : LobbyState->GetHostBanRecords())
			{
				if (!Entry.StablePlayerId.IsEmpty()) Candidates.AddUnique(Entry.StablePlayerId);
				if (!Entry.Nickname.IsEmpty()) Candidates.AddUnique(Entry.Nickname);
			}
		}
	}

	int32 BestMatchLen = 0;
	for (const FString& Candidate : Candidates)
	{
		const int32 CandLen = Candidate.Len();
		if (CandLen <= BestMatchLen || CandLen > Trimmed.Len()) continue;
		if (!Trimmed.StartsWith(Candidate, ESearchCase::IgnoreCase)) continue;
		if (CandLen < Trimmed.Len() && !FChar::IsWhitespace(Trimmed[CandLen])) continue;
		BestMatchLen = CandLen;
	}

	if (BestMatchLen > 0)
	{
		OutTargetToken = Trimmed.Left(BestMatchLen).TrimStartAndEnd();
		OutRemainder = Trimmed.Mid(BestMatchLen).TrimStartAndEnd();
		return !OutTargetToken.IsEmpty();
	}

	// 3. Fallback standard first-whitespace split
	if (Trimmed.Split(TEXT(" "), &OutTargetToken, &OutRemainder))
	{
		OutTargetToken.TrimStartAndEndInline();
		OutRemainder.TrimStartAndEndInline();
	}
	else
	{
		OutTargetToken = Trimmed;
	}
	return !OutTargetToken.IsEmpty();
}

bool UMNA_ChatControllerComponent::TryExecuteServerSlashCommand(const FString& TrimmedCommandLine)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableSlashCommands) return false;

	const APlayerState* SenderPS = PC->PlayerState;
	const FString SenderId = SenderPS ? UMNA_IdentityLibrary::ResolvePlayerStableId(SenderPS) : TEXT("UNKNOWN");
	const FString SenderName = MNA_ChatController_Private::ResolvePlayerDisplayNickname(SenderPS, Config.bApplyModerationToNicknames);
	const double NowSeconds = GetServerAuthorityTimeSeconds();

	// /roll [Max] -> authoritative 1-Max roll broadcast to room
	if (TrimmedCommandLine.Equals(TEXT("/roll"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/roll "), ESearchCase::IgnoreCase))
	{
		if (!Config.bEnableRollCommand)
		{
			SendFeedbackToClient(TEXT("当前房间已禁用 /roll 指令。"));
			return true;
		}
		if (!CheckSenderNotMuted_Authority(SenderId, NowSeconds, TEXT("使用 /roll"))) return true;

		int32 MaxRoll = 100;
		const FString MaxArg = TrimmedCommandLine.Mid(5).TrimStartAndEnd();
		if (!MaxArg.IsEmpty())
		{
			int32 ParsedMax = 100;
			if (!MNA_ChatController_Private::TryParseStrictInt32(MaxArg, ParsedMax) || ParsedMax < 2)
			{
				SendFeedbackToClient(TEXT("用法: /roll [大于等于2的整数上限，如 /roll 100]"));
				return true;
			}
			MaxRoll = FMath::Clamp(ParsedMax, 2, 10000);
		}
		const int32 RollValue = FMath::RandRange(1, MaxRoll);
		if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
		{
			const FString SafeRollName = UMNA_ChatModerationLibrary::SanitizeNicknameForDisplay(SenderName);
			ChatState->BroadcastChatMessage_Authority(
				SenderId,
				TEXT("系统"),
				FString::Printf(TEXT("%s 掷出了 %d 点 (1-%d)"), *(SafeRollName.IsEmpty() ? TEXT("Player") : SafeRollName), RollValue, MaxRoll),
				EMNA_ChatMessageType::System,
				MNA_Tags::Chat_Channel_System,
				true);
		}
		return true;
	}

	// /w <TargetName> <Message> -> private whisper routed only to sender and recipient
	if (TrimmedCommandLine.Equals(TEXT("/w"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/w "), ESearchCase::IgnoreCase))
	{
		if (!Config.bEnableWhisperCommand)
		{
			if (!TryConsumeRateLimitToken(NowSeconds))
			{
				SendFeedbackToClient(TEXT("指令操作过于频繁，请稍后再试。"));
				return true;
			}
			SendFeedbackToClient(TEXT("当前房间已禁用私聊密语 (/w)。"));
			return true;
		}

		const FString Remainder = TrimmedCommandLine.Len() > 2 ? TrimmedCommandLine.Mid(2).TrimStartAndEnd() : FString();
		FString TargetToken;
		FString WhisperRawBody;
		if (!ParseTargetTokenAndRemainder(Remainder, TargetToken, WhisperRawBody, false) || WhisperRawBody.IsEmpty())
		{
			// Cover /w missing args with rate limit token so repeated invalid /w cannot flood feedback RPCs (MNA-P1-19)
			if (!TryConsumeRateLimitToken(NowSeconds))
			{
				SendFeedbackToClient(TEXT("指令操作过于频繁，请稍后再试。"));
				return true;
			}
			SendFeedbackToClient(TEXT("用法: /w <玩家昵称或StableId> <私聊内容>（含空格昵称请用双引号包裹）"));
			return true;
		}

		// Verify online target BEFORE consuming rate limit token and running moderation (MNA-P2-13)
		bool bAmbiguousTarget = false;
		APlayerController* TargetPC = FindPlayerControllerByNameOrStableId(TargetToken, &bAmbiguousTarget);
		if (bAmbiguousTarget)
		{
			SendFeedbackToClient(FString::Printf(TEXT("存在多名同名在线玩家 [%s]，为防止私聊误发，请改用目标的唯一 StableId。"), *TargetToken));
			return true;
		}
		if (!TargetPC || !TargetPC->PlayerState)
		{
			SendFeedbackToClient(FString::Printf(TEXT("未找到在线玩家: %s"), *TargetToken));
			return true;
		}

		FString WhisperBody;
		if (!EvaluateChatSendPermissionAndModeration_Authority(WhisperRawBody, WhisperBody, true)) return true;

		const FString TargetDisplayName = MNA_ChatController_Private::ResolvePlayerDisplayNickname(
			TargetPC->PlayerState,
			Config.bApplyModerationToNicknames);

		FMNA_ChatMessageItem WhisperItem;
		WhisperItem.SequenceId = 0;
		WhisperItem.ChannelTag = MNA_Tags::Chat_Channel_Whisper;
		WhisperItem.SenderStableId = SenderId;
		WhisperItem.SenderNickname = FString::Printf(TEXT("%s -> %s"), *SenderName, *TargetDisplayName);
		WhisperItem.RecipientStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPC->PlayerState);
		WhisperItem.MessageContent = WhisperBody;
		WhisperItem.Timestamp = FDateTime::UtcNow();
		WhisperItem.MessageType = EMNA_ChatMessageType::Whisper;

		ClientReceivePrivateChatMessage(WhisperItem);
		if (TargetPC != PC)
		{
			if (UMNA_ChatControllerComponent* TargetChatCtrl = FindChatControllerComponent(TargetPC))
			{
				TargetChatCtrl->ClientReceivePrivateChatMessage(WhisperItem);
			}
		}
		return true;
	}

	// /kick <TargetNameOrId> [Reason] -> Host/Moderator kick command
	if (TrimmedCommandLine.Equals(TEXT("/kick"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/kick "), ESearchCase::IgnoreCase))
	{
		const FString Args = TrimmedCommandLine.Mid(5).TrimStartAndEnd();
		FString TargetToken;
		FString KickReason;
		if (!ParseTargetTokenAndRemainder(Args, TargetToken, KickReason, false))
		{
			SendFeedbackToClient(TEXT("用法: /kick <玩家昵称或StableId> [原因]"));
			return true;
		}

		UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
		if (LobbyState)
		{
			if (!LobbyState->HasControllerManagePrivilege(PC, false))
			{
				SendFeedbackToClient(TEXT("【权限不足】仅房主或协管员可执行 /kick 指令（普通玩家可使用 /votekick 发起投票）。"));
				return true;
			}

			bool bAmbiguous = false;
			APlayerState* TargetPS = FindPlayerStateByNameOrStableId(TargetToken, &bAmbiguous);
			if (bAmbiguous)
			{
				SendFeedbackToClient(FString::Printf(TEXT("存在多名同名在线玩家 [%s]，请改用其唯一 StableId 执行 /kick。"), *TargetToken));
				return true;
			}
			const FString TargetStableId = TargetPS ? UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPS) : TargetToken;
			const FString TargetDisplayName = TargetPS ? MNA_ChatController_Private::ResolvePlayerDisplayNickname(TargetPS, false) : TargetToken;
			if (LobbyState->HostKickPlayer_Authority(PC, TargetStableId, KickReason))
			{
				SendFeedbackToClient(FString::Printf(TEXT("已将玩家 [%s] 移出房间。"), *TargetDisplayName));
			}
			else
			{
				SendFeedbackToClient(FString::Printf(TEXT("无法移出目标玩家 [%s]（不可移出房主、宿主机、协管员或自身，或未找到该玩家）。"), *TargetDisplayName));
			}
			return true;
		}

		// Fail-Closed when LobbyState == nullptr
		if (!PC->IsLocalController())
		{
			SendFeedbackToClient(TEXT("【权限不足】仅房主可执行 /kick 指令。"));
			return true;
		}

		bool bAmbiguous = false;
		APlayerState* TargetPS = FindPlayerStateByNameOrStableId(TargetToken, &bAmbiguous);
		if (bAmbiguous || !TargetPS || TargetPS == PC->PlayerState)
		{
			SendFeedbackToClient(FString::Printf(TEXT("无法移出目标玩家: %s"), *TargetToken));
			return true;
		}
		if (UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this))
		{
			SessionSub->KickPlayerFromLobby(PC, UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPS), FText::FromString(TEXT("已被房主移出大厅")));
		}
		return true;
	}

	// /ban <TargetNameOrId> [Reason] -> Strict Host blacklist ban command
	if (TrimmedCommandLine.Equals(TEXT("/ban"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/ban "), ESearchCase::IgnoreCase))
	{
		const FString Args = TrimmedCommandLine.Mid(4).TrimStartAndEnd();
		FString TargetToken;
		FString BanReason;
		if (!ParseTargetTokenAndRemainder(Args, TargetToken, BanReason, false))
		{
			SendFeedbackToClient(TEXT("用法: /ban <玩家昵称或StableId> [原因]"));
			return true;
		}

		UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
		if (!LobbyState || !LobbyState->HasControllerManagePrivilege(PC, true))
		{
			SendFeedbackToClient(TEXT("【权限不足】仅房主可执行 /ban 拉黑封禁指令。"));
			return true;
		}

		bool bAmbiguous = false;
		APlayerState* TargetPS = FindPlayerStateByNameOrStableId(TargetToken, &bAmbiguous);
		if (bAmbiguous)
		{
			SendFeedbackToClient(FString::Printf(TEXT("存在多名同名在线玩家 [%s]，请改用其唯一 StableId 执行 /ban。"), *TargetToken));
			return true;
		}
		const FString TargetStableId = TargetPS ? UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPS) : TargetToken;
		const FString TargetNickname = TargetPS ? MNA_ChatController_Private::ResolvePlayerDisplayNickname(TargetPS, false) : TargetToken;
		if (LobbyState->HostBanPlayer_Authority(PC, TargetStableId, TargetNickname, BanReason))
		{
			SendFeedbackToClient(FString::Printf(TEXT("已将玩家 [%s] 加入黑名单并移出房间。"), *TargetNickname));
		}
		else
		{
			SendFeedbackToClient(FString::Printf(TEXT("拉黑封禁 [%s] 失败（不可封禁房主、宿主机或自身）。"), *TargetNickname));
		}
		return true;
	}

	// /unban <TargetNameOrStableId> -> Fail-Closed strict Host unban command (MNA-P0-03)
	if (TrimmedCommandLine.Equals(TEXT("/unban"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/unban "), ESearchCase::IgnoreCase))
	{
		const FString TargetToken = MNA_ChatController_Private::StripSurroundingQuotes(TrimmedCommandLine.Mid(6));
		if (TargetToken.IsEmpty())
		{
			SendFeedbackToClient(TEXT("用法: /unban <玩家昵称或StableId>"));
			return true;
		}

		UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
		if (LobbyState)
		{
			if (!LobbyState->HasControllerManagePrivilege(PC, true))
			{
				SendFeedbackToClient(TEXT("【权限不足】仅房主可执行 /unban 解除黑名单指令。"));
				return true;
			}

			FString ResolvedBanId = TargetToken;
			for (const FMNA_HostBanRecord& Entry : LobbyState->GetHostBanRecords())
			{
				if (Entry.StablePlayerId.Equals(TargetToken, ESearchCase::IgnoreCase) ||
					Entry.Nickname.Equals(TargetToken, ESearchCase::IgnoreCase))
				{
					ResolvedBanId = Entry.StablePlayerId;
					break;
				}
			}

			if (LobbyState->HostUnbanPlayer_Authority(PC, ResolvedBanId))
			{
				SendFeedbackToClient(FString::Printf(TEXT("已解除玩家 [%s] 的房间黑名单封禁。"), *TargetToken));
			}
			else
			{
				SendFeedbackToClient(FString::Printf(TEXT("未找到玩家 [%s] 的封禁记录。"), *TargetToken));
			}
			return true;
		}

		// Fail-Closed when LobbyState == nullptr: only ListenServer local host is authorized
		if (!PC->IsLocalController())
		{
			SendFeedbackToClient(TEXT("【权限不足】当前场景无大厅权威组件，仅宿主机房主可执行 /unban 指令。"));
			return true;
		}

		if (UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this))
		{
			SessionSub->UnbanFromCurrentSession(TargetToken);
			SendFeedbackToClient(FString::Printf(TEXT("已解除玩家 [%s] 的房间封禁。"), *TargetToken));
		}
		return true;
	}

	// /mute <TargetNameOrId> [Seconds] & /unmute <TargetNameOrId> -> Host/Moderator chat mute command
	if (TrimmedCommandLine.Equals(TEXT("/mute"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/mute "), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.Equals(TEXT("/unmute"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/unmute "), ESearchCase::IgnoreCase))
	{
		const bool bIsUnmute = TrimmedCommandLine.StartsWith(TEXT("/unmute"), ESearchCase::IgnoreCase);
		const FString Args = TrimmedCommandLine.Mid(bIsUnmute ? 7 : 5).TrimStartAndEnd();
		if (Args.IsEmpty())
		{
			SendFeedbackToClient(bIsUnmute ? TEXT("用法: /unmute <玩家昵称或StableId>") : TEXT("用法: /mute <玩家昵称或StableId> [禁言秒数]"));
			return true;
		}

		UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
		if (!LobbyState || !LobbyState->HasControllerManagePrivilege(PC, false))
		{
			SendFeedbackToClient(TEXT("【权限不足】仅房主或协管员可执行全服禁言 (/mute /unmute)；如需个人本地屏蔽请使用 /block。"));
			return true;
		}

		FString TargetToken;
		FString DurationToken;
		if (bIsUnmute)
		{
			TargetToken = MNA_ChatController_Private::StripSurroundingQuotes(Args);
		}
		else if (!ParseTargetTokenAndRemainder(Args, TargetToken, DurationToken, false))
		{
			SendFeedbackToClient(TEXT("用法: /mute <玩家昵称或StableId> [禁言秒数]"));
			return true;
		}

		bool bAmbiguous = false;
		APlayerState* TargetPS = FindPlayerStateByNameOrStableId(TargetToken, &bAmbiguous);
		if (bAmbiguous)
		{
			SendFeedbackToClient(FString::Printf(TEXT("存在多名同名在线玩家 [%s]，请改用其唯一 StableId。"), *TargetToken));
			return true;
		}

		const FString TargetStableId = TargetPS ? UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPS) : TargetToken;
		float MuteSeconds = 0.0f;
		if (!bIsUnmute)
		{
			if (!DurationToken.IsEmpty())
			{
				float ParsedDuration = 0.0f;
				if (!MNA_ChatController_Private::TryParseStrictFiniteFloat(DurationToken, ParsedDuration) || ParsedDuration <= 0.0f)
				{
					SendFeedbackToClient(TEXT("参数错误：禁言秒数必须为大于 0 的有限数字（如 /mute 玩家名 60）。"));
					return true;
				}
				MuteSeconds = FMath::Clamp(ParsedDuration, 1.0f, 86400.0f);
			}
			else
			{
				const float SafeDefault = FMath::IsFinite(Config.DefaultHostMuteSeconds) ? Config.DefaultHostMuteSeconds : 300.0f;
				MuteSeconds = FMath::Clamp(SafeDefault, 10.0f, 86400.0f);
			}
		}

		if (LobbyState->HostMutePlayerChat_Authority(PC, TargetStableId, MuteSeconds))
		{
			SendFeedbackToClient(bIsUnmute
				? FString::Printf(TEXT("已解除玩家 [%s] 的聊天禁言。"), *TargetToken)
				: FString::Printf(TEXT("已将玩家 [%s] 禁言 %.0f 秒。"), *TargetToken, MuteSeconds));
		}
		else
		{
			SendFeedbackToClient(FString::Printf(TEXT("无法对 [%s] 执行禁言/解禁（不可禁言房主、宿主机或自身）。"), *TargetToken));
		}
		return true;
	}

	// /slowmode <Seconds> -> Host room chat slow-mode setting (strict finite number check, MNA-P2-13)
	if (TrimmedCommandLine.Equals(TEXT("/slowmode"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/slowmode "), ESearchCase::IgnoreCase))
	{
		const FString Arg = TrimmedCommandLine.Mid(9).TrimStartAndEnd();
		if (Arg.IsEmpty())
		{
			SendFeedbackToClient(TEXT("用法: /slowmode <间隔秒数，0为关闭慢速模式>"));
			return true;
		}

		float ParsedSlowSeconds = 0.0f;
		if (!MNA_ChatController_Private::TryParseStrictFiniteFloat(Arg, ParsedSlowSeconds) || ParsedSlowSeconds < 0.0f)
		{
			SendFeedbackToClient(TEXT("参数错误：慢速发言间隔必须为大于等于 0 的有限数字（如 /slowmode 3，0 为关闭）。"));
			return true;
		}

		UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
		if (!LobbyState)
		{
			SendFeedbackToClient(TEXT("【操作被拒绝】当前场景无大厅权威组件，无法修改房间慢速模式。"));
			return true;
		}

		FMNA_RoomBaseSettings UpdatedSettings = LobbyState->GetRoomBaseSettings();
		UpdatedSettings.ChatSlowModeSeconds = FMath::Clamp(ParsedSlowSeconds, 0.0f, 60.0f);
		if (!LobbyState->HostUpdateRoomBaseSettings_Authority(PC, UpdatedSettings))
		{
			SendFeedbackToClient(TEXT("【权限不足】仅房主可执行 /slowmode 修改房间聊天慢速间隔。"));
		}
		return true;
	}

	// /host <TargetName> -> Host transfer command
	if (TrimmedCommandLine.StartsWith(TEXT("/host "), ESearchCase::IgnoreCase))
	{
		const FString TargetToken = MNA_ChatController_Private::StripSurroundingQuotes(TrimmedCommandLine.Mid(6));
		if (TargetToken.IsEmpty())
		{
			SendFeedbackToClient(TEXT("用法: /host <玩家昵称或StableId>"));
			return true;
		}

		const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
		const bool bHasStrictHost = LobbyState ? LobbyState->HasControllerHostPrivilege(PC) : PC->IsLocalController();
		if (!bHasStrictHost)
		{
			SendFeedbackToClient(TEXT("移交房主权限失败（仅当前房主可执行）。"));
			return true;
		}

		bool bAmbiguous = false;
		APlayerState* TargetPS = FindPlayerStateByNameOrStableId(TargetToken, &bAmbiguous);
		if (bAmbiguous)
		{
			SendFeedbackToClient(FString::Printf(TEXT("存在多名同名在线玩家 [%s]，请改用其唯一 StableId 执行 /host。"), *TargetToken));
			return true;
		}
		if (!TargetPS)
		{
			SendFeedbackToClient(FString::Printf(TEXT("未找到目标玩家: %s"), *TargetToken));
			return true;
		}
		const FString TargetStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPS);
		ServerTransferHost_Implementation(TargetStableId);
		return true;
	}

	// /afk -> Toggle AFK status
	if (TrimmedCommandLine.Equals(TEXT("/afk"), ESearchCase::IgnoreCase))
	{
		if (!Config.bEnableAFKStatusToggle)
		{
			SendFeedbackToClient(TEXT("当前房间已禁用暂离 (/afk) 状态切换。"));
			return true;
		}
		if (!CheckSenderNotMuted_Authority(SenderId, NowSeconds, TEXT("使用 /afk"))) return true;

		if (UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState))
		{
			const EMNA_PlayerOnlineStatus NextStatus = LobbyComp->IsPlayerAFK()
				? EMNA_PlayerOnlineStatus::Online
				: EMNA_PlayerOnlineStatus::AFK;
			SetOnlineStatusInternal_Authority(NextStatus);
		}
		return true;
	}

	// /mreadycheck [Title] or /mready [Title] -> Start a mandatory pause blocking unanimous Ready Check vote
	if (TrimmedCommandLine.Equals(TEXT("/mreadycheck"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/mreadycheck "), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.Equals(TEXT("/mready"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/mready "), ESearchCase::IgnoreCase))
	{
		if (!Config.bEnableCollectiveVoteSystem || !Config.bEnableMandatoryBlockingVote)
		{
			SendFeedbackToClient(TEXT("当前房间已禁用强制锁屏暂停投票。"));
			return true;
		}
		const bool bLongCommand = TrimmedCommandLine.StartsWith(TEXT("/mreadycheck"), ESearchCase::IgnoreCase);
		const FString CustomTitle = TrimmedCommandLine.Mid(bLongCommand ? 12 : 7).TrimStartAndEnd();
		const FString EffectiveTitle = CustomTitle.IsEmpty() ? TEXT("全员就位强制确认") : CustomTitle;
		StartMandatoryVoteInternal_Authority(EMNA_VoteType::ReadyCheck, EffectiveTitle, FString());
		return true;
	}

	// /mvote [Topic] -> Start a mandatory pause blocking majority proposal vote
	if (TrimmedCommandLine.Equals(TEXT("/mvote"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/mvote "), ESearchCase::IgnoreCase))
	{
		if (!Config.bEnableCollectiveVoteSystem || !Config.bEnableMandatoryBlockingVote)
		{
			SendFeedbackToClient(TEXT("当前房间已禁用强制锁屏暂停投票。"));
			return true;
		}
		const FString CustomTopic = TrimmedCommandLine.Mid(6).TrimStartAndEnd();
		const FString EffectiveTopic = CustomTopic.IsEmpty() ? TEXT("是否同意执行当前团队决策？") : CustomTopic;
		StartMandatoryVoteInternal_Authority(EMNA_VoteType::Custom, EffectiveTopic, FString());
		return true;
	}

	// /readycheck [Title] -> Start a multiplayer Ready Check vote
	if (TrimmedCommandLine.Equals(TEXT("/readycheck"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/readycheck "), ESearchCase::IgnoreCase))
	{
		if (!Config.bEnableCollectiveVoteSystem)
		{
			SendFeedbackToClient(TEXT("当前房间已禁用多人投票系统。"));
			return true;
		}
		const FString CustomTitle = TrimmedCommandLine.Mid(11).TrimStartAndEnd();
		const FString EffectiveTitle = CustomTitle.IsEmpty() ? TEXT("全员就绪确认") : CustomTitle;
		StartVoteInternal_Authority(EMNA_VoteType::ReadyCheck, EffectiveTitle, FString());
		return true;
	}

	// /vote <Topic> -> Start a custom collective proposal vote
	if (TrimmedCommandLine.StartsWith(TEXT("/vote "), ESearchCase::IgnoreCase))
	{
		if (!Config.bEnableCollectiveVoteSystem)
		{
			SendFeedbackToClient(TEXT("当前房间已禁用多人投票系统。"));
			return true;
		}
		const FString CustomTopic = TrimmedCommandLine.Mid(6).TrimStartAndEnd();
		if (CustomTopic.IsEmpty())
		{
			SendFeedbackToClient(TEXT("用法: /vote <提案内容>"));
			return true;
		}
		StartVoteInternal_Authority(EMNA_VoteType::Custom, CustomTopic, FString());
		return true;
	}

	// /votekick <TargetName> -> Start a democratic KickPlayer vote
	if (TrimmedCommandLine.StartsWith(TEXT("/votekick "), ESearchCase::IgnoreCase))
	{
		if (!Config.bEnableCollectiveVoteSystem || !Config.bEnableVoteKick)
		{
			SendFeedbackToClient(TEXT("当前房间已禁用投票踢人 (/votekick)。"));
			return true;
		}
		const FString TargetToken = MNA_ChatController_Private::StripSurroundingQuotes(TrimmedCommandLine.Mid(10));
		bool bAmbiguous = false;
		APlayerState* TargetPS = FindPlayerStateByNameOrStableId(TargetToken, &bAmbiguous);
		const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
		if (bAmbiguous)
		{
			SendFeedbackToClient(FString::Printf(TEXT("存在多名同名在线玩家 [%s]，请改用其唯一 StableId 执行 /votekick。"), *TargetToken));
			return true;
		}
		if (!TargetPS || TargetPS == PC->PlayerState ||
			(LobbyState && (LobbyState->IsPlayerLobbyHost(TargetPS) || LobbyState->IsPlayerNetworkServerHost(UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPS)))))
		{
			SendFeedbackToClient(FString::Printf(TEXT("无法对目标玩家发起投票移出: %s"), *TargetToken));
			return true;
		}
		const FString TargetStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(TargetPS);
		const FString SafeTargetName = MNA_ChatController_Private::ResolvePlayerDisplayNickname(TargetPS, Config.bApplyModerationToNicknames);
		const FString VoteTitle = FString::Printf(TEXT("投票移出玩家 [%s]"), *SafeTargetName);
		StartVoteInternal_Authority(EMNA_VoteType::KickPlayer, VoteTitle, TargetStableId);
		return true;
	}

	// /yes or /no -> Cast vote on active vote session
	if (TrimmedCommandLine.Equals(TEXT("/yes"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.Equals(TEXT("/no"), ESearchCase::IgnoreCase))
	{
		const bool bApprove = TrimmedCommandLine.Equals(TEXT("/yes"), ESearchCase::IgnoreCase);
		ServerCastVote_Implementation(bApprove);
		return true;
	}

	// /spectate -> Toggle voluntary spectator mode
	if (TrimmedCommandLine.Equals(TEXT("/spectate"), ESearchCase::IgnoreCase))
	{
		if (!Config.bEnableSpectatorSystem)
		{
			SendFeedbackToClient(TEXT("当前房间已禁用多人观战系统。"));
			return true;
		}
		UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState);
		const bool bCurrentlySpectating = LobbyComp && LobbyComp->IsSpectating();
		ServerRequestSetSpectating_Implementation(!bCurrentlySpectating);
		return true;
	}

	// /specnext or /specprev -> Cycle spectator teammate camera target
	if (TrimmedCommandLine.Equals(TEXT("/specnext"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.Equals(TEXT("/specprev"), ESearchCase::IgnoreCase))
	{
		const int32 Dir = TrimmedCommandLine.Equals(TEXT("/specnext"), ESearchCase::IgnoreCase) ? 1 : -1;
		ServerCycleSpectatorTarget_Implementation(Dir);
		return true;
	}

	// /deploy -> Host/Moderator deploys waiting late-join spectators
	if (TrimmedCommandLine.Equals(TEXT("/deploy"), ESearchCase::IgnoreCase))
	{
		ServerHostDeployWaitingSpectators_Implementation();
		return true;
	}

	// /netsim <off|mild|high|severe> -> Server-side weak-network simulation preset
	if (TrimmedCommandLine.Equals(TEXT("/netsim"), ESearchCase::IgnoreCase) ||
		TrimmedCommandLine.StartsWith(TEXT("/netsim "), ESearchCase::IgnoreCase))
	{
		const FString Token = TrimmedCommandLine.Mid(7).TrimStartAndEnd();
		EMNA_NetSimPreset Preset = EMNA_NetSimPreset::Off;
		if (!Token.IsEmpty() && UMNA_NetDiagnosticsLibrary::TryParseNetSimPresetToken(Token, Preset))
		{
			ServerRequestApplyNetSimPreset_Implementation(Preset);
		}
		else
		{
			SendFeedbackToClient(TEXT("用法: /netsim <off | mild | high | severe>"));
		}
		return true;
	}

	// Prevent mistyped slash commands (e.g. "/unknown") from leaking into public chat
	if (TrimmedCommandLine.StartsWith(TEXT("/")))
	{
		SendFeedbackToClient(TEXT("未知或格式有误的指令，请输入 /help 查看可用指令列表。"));
		return true;
	}

	return false;
}

void UMNA_ChatControllerComponent::SendFeedbackToClient(const FString& FeedbackText)
{
	FMNA_ChatMessageItem FeedbackItem;
	FeedbackItem.SequenceId = 0;
	FeedbackItem.ChannelTag = MNA_Tags::Chat_Channel_System;
	FeedbackItem.SenderStableId = TEXT("SYSTEM");
	FeedbackItem.SenderNickname = TEXT("系统");
	FeedbackItem.MessageContent = FeedbackText;
	FeedbackItem.Timestamp = FDateTime::UtcNow();
	FeedbackItem.MessageType = EMNA_ChatMessageType::CommandFeedback;
	ClientReceivePrivateChatMessage(FeedbackItem);
}

APlayerController* UMNA_ChatControllerComponent::FindPlayerControllerByNameOrStableId(
	const FString& TargetToken,
	bool* OutAmbiguous) const
{
	if (OutAmbiguous) *OutAmbiguous = false;
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FString Trimmed = MNA_ChatController_Private::StripSurroundingQuotes(TargetToken);
	if (Trimmed.IsEmpty()) return nullptr;

	// Pass 1: exact StablePlayerId match (guaranteed unique)
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* CandidatePC = It->Get();
		if (!IsValid(CandidatePC) || !IsValid(CandidatePC->PlayerState)) continue;

		const FString CandidateStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(CandidatePC->PlayerState).TrimStartAndEnd();
		if (CandidateStableId.Equals(Trimmed, ESearchCase::IgnoreCase)) return CandidatePC;
	}

	// Pass 2: nickname / VerifiedNickname match with duplicate-name ambiguity detection
	APlayerController* MatchedPC = nullptr;
	int32 MatchCount = 0;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* CandidatePC = It->Get();
		if (!IsValid(CandidatePC) || !IsValid(CandidatePC->PlayerState)) continue;

		const FString CandidateName = CandidatePC->PlayerState->GetPlayerName().TrimStartAndEnd();
		FString VerifiedNick;
		if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(CandidatePC->PlayerState))
		{
			VerifiedNick = IdComp->GetVerifiedNickname().TrimStartAndEnd();
		}

		if (CandidateName.Equals(Trimmed, ESearchCase::IgnoreCase) ||
			(!VerifiedNick.IsEmpty() && VerifiedNick.Equals(Trimmed, ESearchCase::IgnoreCase)))
		{
			MatchedPC = CandidatePC;
			++MatchCount;
		}
	}

	if (MatchCount > 1)
	{
		if (OutAmbiguous) *OutAmbiguous = true;
		return nullptr;
	}
	return MatchedPC;
}

APlayerState* UMNA_ChatControllerComponent::FindPlayerStateByNameOrStableId(
	const FString& TargetToken,
	bool* OutAmbiguous) const
{
	if (OutAmbiguous) *OutAmbiguous = false;
	UWorld* World = GetWorld();
	if (!World) return nullptr;
	AGameStateBase* GS = World->GetGameState();
	if (!GS) return nullptr;

	const FString Trimmed = MNA_ChatController_Private::StripSurroundingQuotes(TargetToken);
	if (Trimmed.IsEmpty()) return nullptr;

	// Pass 1: exact StablePlayerId match (guaranteed unique)
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS)) continue;
		const FString CandidateStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS).TrimStartAndEnd();
		if (CandidateStableId.Equals(Trimmed, ESearchCase::IgnoreCase)) return PS;
	}

	// Pass 2: nickname / VerifiedNickname match with duplicate-name ambiguity detection
	APlayerState* MatchedPS = nullptr;
	int32 MatchCount = 0;
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS)) continue;
		const FString CandidateName = PS->GetPlayerName().TrimStartAndEnd();
		FString VerifiedNick;
		if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS))
		{
			VerifiedNick = IdComp->GetVerifiedNickname().TrimStartAndEnd();
		}

		if (CandidateName.Equals(Trimmed, ESearchCase::IgnoreCase) ||
			(!VerifiedNick.IsEmpty() && VerifiedNick.Equals(Trimmed, ESearchCase::IgnoreCase)))
		{
			MatchedPS = PS;
			++MatchCount;
		}
	}

	if (MatchCount > 1)
	{
		if (OutAmbiguous) *OutAmbiguous = true;
		return nullptr;
	}
	return MatchedPS;
}

void UMNA_ChatControllerComponent::ClientReceivePrivateChatMessage_Implementation(const FMNA_ChatMessageItem& PrivateMessage)
{
	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		ChatState->PushLocalChatMessage(PrivateMessage);
	}
}

void UMNA_ChatControllerComponent::ClientNotifyKickedFromLobby_Implementation(const FText& KickReason)
{
	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		FMNA_ChatMessageItem KickMsg;
		KickMsg.ChannelTag = MNA_Tags::Chat_Channel_System;
		KickMsg.SenderStableId = TEXT("SYSTEM");
		KickMsg.SenderNickname = TEXT("系统通知");
		KickMsg.MessageContent = KickReason.ToString();
		KickMsg.Timestamp = FDateTime::UtcNow();
		KickMsg.MessageType = EMNA_ChatMessageType::System;
		ChatState->PushLocalChatMessage(KickMsg);
	}
}

// ============================================================================
// Unified UI Input Mode Stack Arbiter (MNA-P3-06 / MNA-P2-11 / MNA-P1-29 / MNA-P1-30)
// ============================================================================

void UMNA_ChatControllerComponent::PushUIInputLayer(
	FName LayerName,
	bool bUIOnly,
	bool bShowCursor,
	bool bIgnoreLook,
	bool bIgnoreMove)
{
	PushUIInputLayerInternal(LayerName, bUIOnly, bShowCursor, bIgnoreLook, bIgnoreMove, nullptr);
}

void UMNA_ChatControllerComponent::PushUIInputLayerInternal(
	FName LayerName,
	bool bUIOnly,
	bool bShowCursor,
	bool bIgnoreLook,
	bool bIgnoreMove,
	UUserWidget* OptionalFocusWidget)
{
	if (LayerName.IsNone()) return;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController() || IsRunningDedicatedServer()) return;

	// Move updated layer to the top of the stack so most recently activated panel owns focus
	UIInputLayerStack.RemoveAll([LayerName](const FMNA_UIInputLayerEntry& Entry)
	{
		return Entry.LayerName == LayerName;
	});

	FMNA_UIInputLayerEntry NewEntry;
	NewEntry.LayerName = LayerName;
	NewEntry.bUIOnly = bUIOnly;
	NewEntry.bShowCursor = bShowCursor;
	NewEntry.bIgnoreLook = bIgnoreLook;
	NewEntry.bIgnoreMove = bIgnoreMove;
	NewEntry.FocusWidget = OptionalFocusWidget;
	UIInputLayerStack.Add(NewEntry);

	ApplyEffectiveUIInputState();
}

void UMNA_ChatControllerComponent::PopUIInputLayer(FName LayerName)
{
	if (LayerName.IsNone()) return;

	const int32 RemovedCount = UIInputLayerStack.RemoveAll([LayerName](const FMNA_UIInputLayerEntry& Entry)
	{
		return Entry.LayerName == LayerName;
	});
	if (RemovedCount <= 0) return;

	ApplyEffectiveUIInputState();
}

bool UMNA_ChatControllerComponent::HasActiveUIInputLayer(FName LayerName) const
{
	if (LayerName.IsNone()) return false;
	for (const FMNA_UIInputLayerEntry& Entry : UIInputLayerStack)
	{
		if (Entry.LayerName == LayerName) return true;
	}
	return false;
}

void UMNA_ChatControllerComponent::ApplyEffectiveUIInputState()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController() || IsRunningDedicatedServer()) return;

	bool bAnyUIOnly = false;
	bool bAnyShowCursor = false;
	bool bAnyIgnoreLook = false;
	bool bAnyIgnoreMove = false;
	UUserWidget* TopUIOnlyFocus = nullptr;
	UUserWidget* TopAnyFocus = nullptr;

	for (const FMNA_UIInputLayerEntry& Entry : UIInputLayerStack)
	{
		bAnyUIOnly |= Entry.bUIOnly;
		bAnyShowCursor |= Entry.bShowCursor;
		bAnyIgnoreLook |= Entry.bIgnoreLook;
		bAnyIgnoreMove |= Entry.bIgnoreMove;
		if (UUserWidget* FocusWidget = Entry.FocusWidget.Get())
		{
			TopAnyFocus = FocusWidget;
			if (Entry.bUIOnly) TopUIOnlyFocus = FocusWidget;
		}
	}

	// Apply IgnoreMoveInput / IgnoreLookInput strictly on state transitions to keep UE refcounts balanced
	if (bAnyIgnoreMove != bInputStackAppliedIgnoreMove)
	{
		PC->SetIgnoreMoveInput(bAnyIgnoreMove);
		bInputStackAppliedIgnoreMove = bAnyIgnoreMove;
	}
	if (bAnyIgnoreLook != bInputStackAppliedIgnoreLook)
	{
		PC->SetIgnoreLookInput(bAnyIgnoreLook);
		bInputStackAppliedIgnoreLook = bAnyIgnoreLook;
	}

	// Do not overwrite cursor or input mode while an external controller owns mandatory vote modal input
	if (bManageMandatoryVoteInputExternally && bLastNotifiedMandatoryModalActive) return;

	if (UIInputLayerStack.Num() == 0)
	{
		if (PC->GetLocalPlayer()) PC->SetInputMode(FInputModeGameOnly());
		PC->SetShowMouseCursor(false);
		return;
	}

	UUserWidget* EffectiveFocusWidget = bAnyUIOnly ? (TopUIOnlyFocus ? TopUIOnlyFocus : TopAnyFocus) : TopAnyFocus;
	if (PC->GetLocalPlayer())
	{
		if (bAnyUIOnly)
		{
			FInputModeUIOnly InputMode;
			if (IsValid(EffectiveFocusWidget)) InputMode.SetWidgetToFocus(EffectiveFocusWidget->TakeWidget());
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			PC->SetInputMode(InputMode);
		}
		else
		{
			FInputModeGameAndUI InputMode;
			InputMode.SetHideCursorDuringCapture(false);
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			if (IsValid(EffectiveFocusWidget)) InputMode.SetWidgetToFocus(EffectiveFocusWidget->TakeWidget());
			PC->SetInputMode(InputMode);
		}
	}
	PC->SetShowMouseCursor(bAnyShowCursor);
}

void UMNA_ChatControllerComponent::RestoreAllUIInputLocksOnEndPlay()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	const bool bHadActiveLayers = UIInputLayerStack.Num() > 0;
	UIInputLayerStack.Reset();

	if (!IsValid(PC))
	{
		bInputStackAppliedIgnoreMove = false;
		bInputStackAppliedIgnoreLook = false;
		return;
	}

	if (bInputStackAppliedIgnoreMove)
	{
		PC->SetIgnoreMoveInput(false);
		bInputStackAppliedIgnoreMove = false;
	}
	if (bInputStackAppliedIgnoreLook)
	{
		PC->SetIgnoreLookInput(false);
		bInputStackAppliedIgnoreLook = false;
	}

	if (bHadActiveLayers && PC->IsLocalController() && !IsRunningDedicatedServer())
	{
		if (PC->GetLocalPlayer()) PC->SetInputMode(FInputModeGameOnly());
		PC->SetShowMouseCursor(false);
	}
}

// ============================================================================
// Local Chat, Lobby HUD, Scoreboard, Host Admin & Mandatory Vote UI Management
// ============================================================================

void UMNA_ChatControllerComponent::RegisterChatWidget(UMNA_ChatWidget* InChatWidget)
{
	if (ActiveChatWidget == InChatWidget) return;

	if (IsValid(ActiveChatWidget))
	{
		if (ActiveChatWidget->IsChatInputOpen()) ActiveChatWidget->CloseChatInput();
		ActiveChatWidget->RemoveFromParent();
	}
	ActiveChatWidget = InChatWidget;
}

UMNA_ChatWidget* UMNA_ChatControllerComponent::EnsureChatWidgetCreated(TSubclassOf<UMNA_ChatWidget> OverrideClass)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return nullptr;
	if (IsValid(ActiveChatWidget)) return ActiveChatWidget;

	TArray<UUserWidget*> FoundWidgets;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(GetWorld(), FoundWidgets, UMNA_ChatWidget::StaticClass(), false);
	for (UUserWidget* CandidateWidget : FoundWidgets)
	{
		if (UMNA_ChatWidget* FoundChat = Cast<UMNA_ChatWidget>(CandidateWidget))
		{
			if (IsValid(FoundChat) && FoundChat->GetOwningPlayer() == PC)
			{
				ActiveChatWidget = FoundChat;
				return ActiveChatWidget;
			}
		}
	}

	TSubclassOf<UMNA_ChatWidget> ClassToSpawn = OverrideClass ? OverrideClass : ChatWidgetClass;
	if (!ClassToSpawn || ClassToSpawn->HasAnyClassFlags(CLASS_Abstract))
	{
		ClassToSpawn = UMNA_DefaultChatWidget::StaticClass();
	}

	if (ClassToSpawn && !ClassToSpawn->HasAnyClassFlags(CLASS_Abstract))
	{
		if (UMNA_ChatWidget* SpawnedWidget = CreateWidget<UMNA_ChatWidget>(PC, ClassToSpawn))
		{
			SpawnedWidget->AddToViewport(50);
			ActiveChatWidget = SpawnedWidget;
		}
	}
	return ActiveChatWidget;
}

void UMNA_ChatControllerComponent::ToggleChatInput()
{
	if (const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		if (LobbyState->IsMandatoryVoteActive())
		{
			CloseChatInput();
			return;
		}
	}
	if (IsChatInputActive()) CloseChatInput();
	else OpenChatInput();
}

void UMNA_ChatControllerComponent::OpenChatInput()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return;
	if (const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		if (LobbyState->IsMandatoryVoteActive()) return;
	}

	if (!IsValid(ActiveChatWidget))
	{
		EnsureChatWidgetCreated();
	}

	if (IsValid(ActiveChatWidget))
	{
		ActiveChatWidget->OpenChatInput();
	}
}

void UMNA_ChatControllerComponent::CloseChatInput()
{
	if (IsValid(ActiveChatWidget))
	{
		ActiveChatWidget->CloseChatInput();
	}
}

bool UMNA_ChatControllerComponent::IsChatInputActive() const
{
	return IsValid(ActiveChatWidget) && ActiveChatWidget->IsChatInputOpen();
}

UMNA_LobbyHUDWidget* UMNA_ChatControllerComponent::ShowLobbyHUD(TSubclassOf<UMNA_LobbyHUDWidget> OverrideClass)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return nullptr;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableLobbyHUD) return nullptr;

	TSubclassOf<UMNA_LobbyHUDWidget> ClassToSpawn = OverrideClass ? OverrideClass : LobbyHUDWidgetClass;
	if (!ClassToSpawn) ClassToSpawn = UMNA_LobbyHUDWidget::StaticClass();

	if (!IsValid(LobbyHUDWidgetInstance) && ClassToSpawn)
	{
		LobbyHUDWidgetInstance = CreateWidget<UMNA_LobbyHUDWidget>(PC, ClassToSpawn);
	}

	if (IsValid(LobbyHUDWidgetInstance) && !LobbyHUDWidgetInstance->IsInViewport())
	{
		LobbyHUDWidgetInstance->AddToViewport(50);
	}

	bLobbyCursorActive = false;
	PopUIInputLayer(MNA_ChatController_Private::Layer_LobbyCursor);

	const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	const bool bMandatoryActive = (LobbyState && LobbyState->IsMandatoryVoteActive()) ||
		bAppliedMandatoryVoteInputLock ||
		(bManageMandatoryVoteInputExternally && bLastNotifiedMandatoryModalActive);

	if (!bMandatoryActive)
	{
		if (APawn* ControlledPawn = PC->GetPawn())
		{
			PC->SetViewTarget(ControlledPawn);
			ControlledPawn->EnableInput(PC);
		}
		if (UIInputLayerStack.IsEmpty())
		{
			if (!bInputStackAppliedIgnoreMove) PC->SetIgnoreMoveInput(false);
			if (!bInputStackAppliedIgnoreLook) PC->SetIgnoreLookInput(false);
			if (PC->GetLocalPlayer()) PC->SetInputMode(FInputModeGameOnly());
			PC->SetShowMouseCursor(false);
		}
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			APlayerController* OwnerPC = Cast<APlayerController>(GetOwner());
			if (!OwnerPC || !OwnerPC->IsLocalController()) return;
			if (const UMNA_LobbyStateComponent* CurLobbyState = GetCachedLobbyState())
			{
				if (CurLobbyState->IsMandatoryVoteActive()) return;
			}
			if (bAppliedMandatoryVoteInputLock || (bManageMandatoryVoteInputExternally && bLastNotifiedMandatoryModalActive)) return;
			if (!UIInputLayerStack.IsEmpty()) return;

			if (APawn* ControlledPawn = OwnerPC->GetPawn())
			{
				OwnerPC->SetViewTarget(ControlledPawn);
				ControlledPawn->EnableInput(OwnerPC);
			}
			if (!bInputStackAppliedIgnoreMove) OwnerPC->SetIgnoreMoveInput(false);
			if (!bInputStackAppliedIgnoreLook) OwnerPC->SetIgnoreLookInput(false);
		}));
	}

	return LobbyHUDWidgetInstance;
}

void UMNA_ChatControllerComponent::HideLobbyHUD()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return;

	if (IsValid(LobbyHUDWidgetInstance))
	{
		LobbyHUDWidgetInstance->RemoveFromParent();
		LobbyHUDWidgetInstance = nullptr;
	}
	bLobbyCursorActive = false;
	PopUIInputLayer(MNA_ChatController_Private::Layer_LobbyCursor);
}

bool UMNA_ChatControllerComponent::IsLobbyHUDOpen() const
{
	return IsValid(LobbyHUDWidgetInstance) && LobbyHUDWidgetInstance->IsInViewport();
}

bool UMNA_ChatControllerComponent::IsLobbyLevel() const
{
	return UMNA_LobbyStateComponent::IsWorldInLobbyMap(this);
}

void UMNA_ChatControllerComponent::ToggleLobbyCursor()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return;
	if (const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		if (LobbyState->IsMandatoryVoteActive()) return;
	}
	if (IsHostAdminPanelOpen()) return;
	if (!IsLobbyLevel() && !IsLobbyHUDOpen()) return;

	bLobbyCursorActive = !bLobbyCursorActive;
	if (bLobbyCursorActive)
	{
		PushUIInputLayerInternal(
			MNA_ChatController_Private::Layer_LobbyCursor,
			false,
			true,
			false,
			false,
			LobbyHUDWidgetInstance);
	}
	else
	{
		PopUIInputLayer(MNA_ChatController_Private::Layer_LobbyCursor);
	}
}

UMNA_ScoreboardWidget* UMNA_ChatControllerComponent::ShowScoreboard(TSubclassOf<UMNA_ScoreboardWidget> OverrideClass)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return nullptr;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableScoreboardUI) return nullptr;
	if (const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		if (LobbyState->IsMandatoryVoteActive()) return nullptr;
	}

	TSubclassOf<UMNA_ScoreboardWidget> ClassToSpawn = OverrideClass ? OverrideClass : ScoreboardWidgetClass;
	if (!ClassToSpawn) ClassToSpawn = UMNA_ScoreboardWidget::StaticClass();

	if (!IsValid(ScoreboardWidgetInstance) && ClassToSpawn)
	{
		ScoreboardWidgetInstance = CreateWidget<UMNA_ScoreboardWidget>(PC, ClassToSpawn);
	}

	if (IsValid(ScoreboardWidgetInstance))
	{
		if (!ScoreboardWidgetInstance->IsInViewport())
		{
			ScoreboardWidgetInstance->AddToViewport(85);
		}
		ScoreboardWidgetInstance->ShowScoreboard();
	}
	return ScoreboardWidgetInstance;
}

void UMNA_ChatControllerComponent::HideScoreboard()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return;
	if (IsValid(ScoreboardWidgetInstance))
	{
		ScoreboardWidgetInstance->HideScoreboard();
	}
}

void UMNA_ChatControllerComponent::DestroyScoreboardWidget()
{
	if (IsValid(ScoreboardWidgetInstance))
	{
		ScoreboardWidgetInstance->RemoveFromParent();
		ScoreboardWidgetInstance = nullptr;
	}
}

bool UMNA_ChatControllerComponent::IsScoreboardOpen() const
{
	return IsValid(ScoreboardWidgetInstance) && ScoreboardWidgetInstance->IsScoreboardVisible();
}

UMNA_HostAdminWidget* UMNA_ChatControllerComponent::ShowHostAdminPanel(TSubclassOf<UMNA_HostAdminWidget> OverrideClass)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return nullptr;
	if (const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		if (LobbyState->IsMandatoryVoteActive()) return nullptr;
	}

	TSubclassOf<UMNA_HostAdminWidget> ClassToSpawn = OverrideClass ? OverrideClass : HostAdminWidgetClass;
	if (!ClassToSpawn || ClassToSpawn->HasAnyClassFlags(CLASS_Abstract))
	{
		ClassToSpawn = UMNA_HostAdminWidget::StaticClass();
	}

	if (!IsValid(HostAdminWidgetInstance) && ClassToSpawn)
	{
		HostAdminWidgetInstance = CreateWidget<UMNA_HostAdminWidget>(PC, ClassToSpawn);
	}

	if (IsValid(HostAdminWidgetInstance))
	{
		if (!HostAdminWidgetInstance->IsInViewport())
		{
			HostAdminWidgetInstance->AddToViewport(120);
		}
		HostAdminWidgetInstance->SetVisibility(ESlateVisibility::Visible);
		RequestSyncHostBanRecords();
		HostAdminWidgetInstance->RefreshAdminDisplay();

		if (!bManageHostAdminInputExternally)
		{
			PushUIInputLayerInternal(
				MNA_ChatController_Private::Layer_HostAdmin,
				false,
				true,
				false,
				false,
				HostAdminWidgetInstance);
		}
		OnHostAdminPanelStateChangedNative.Broadcast(true);
	}

	return HostAdminWidgetInstance;
}

void UMNA_ChatControllerComponent::HideHostAdminPanel()
{
	const bool bWasOpen = IsHostAdminPanelOpen();
	if (IsValid(HostAdminWidgetInstance) && HostAdminWidgetInstance->IsInViewport())
	{
		HostAdminWidgetInstance->RemoveFromParent();
	}
	if (!bManageHostAdminInputExternally || HasActiveUIInputLayer(MNA_ChatController_Private::Layer_HostAdmin))
	{
		PopUIInputLayer(MNA_ChatController_Private::Layer_HostAdmin);
	}
	if (bWasOpen)
	{
		OnHostAdminPanelStateChangedNative.Broadcast(false);
	}
}

void UMNA_ChatControllerComponent::ToggleHostAdminPanel()
{
	if (IsHostAdminPanelOpen()) HideHostAdminPanel();
	else ShowHostAdminPanel();
}

bool UMNA_ChatControllerComponent::IsHostAdminPanelOpen() const
{
	if (!IsValid(HostAdminWidgetInstance) || !HostAdminWidgetInstance->IsInViewport()) return false;
	const ESlateVisibility Vis = HostAdminWidgetInstance->GetVisibility();
	return Vis != ESlateVisibility::Collapsed && Vis != ESlateVisibility::Hidden;
}

UMNA_MandatoryVoteWidget* UMNA_ChatControllerComponent::GetActiveMandatoryVoteWidget() const
{
	return ActiveMandatoryVoteWidget;
}

void UMNA_ChatControllerComponent::TryBindVoteLobbyState()
{
	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (!LobbyState) return;

	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const bool bNeedAuthorityBindings = PC && PC->HasAuthority();
	const bool bNeedLocalBindings = PC && PC->IsLocalController() && !IsRunningDedicatedServer();

	if (BoundVoteLobbyState.Get() == LobbyState &&
		(!bNeedAuthorityBindings || bBoundAuthorityLobbyDelegates) &&
		(!bNeedLocalBindings || bBoundLocalLobbyDelegates))
	{
		return;
	}

	if (BoundVoteLobbyState.Get() != LobbyState)
	{
		UnbindVoteLobbyState();
		BoundVoteLobbyState = LobbyState;
	}

	if (bNeedAuthorityBindings && !bBoundAuthorityLobbyDelegates)
	{
		HostBanRecordsChangedHandle = LobbyState->OnHostBanRecordsChanged_Authority.AddUObject(
			this,
			&ThisClass::HandleServerHostBanRecordsChanged);
		ReconnectTokenIssuedHandle = LobbyState->OnReconnectTokenIssued_Authority.AddUObject(
			this,
			&ThisClass::HandleServerReconnectTokenIssued);
		bBoundAuthorityLobbyDelegates = true;
	}

	if (bNeedLocalBindings && !bBoundLocalLobbyDelegates)
	{
		LobbyState->OnVoteSessionUpdated.AddDynamic(this, &ThisClass::HandleLobbyVoteSessionUpdated);
		LobbyState->OnLobbyRosterChanged.AddDynamic(this, &ThisClass::HandleVoteLobbyRosterChanged);
		LobbyState->OnLobbyPhaseChanged.AddDynamic(this, &ThisClass::HandleLobbyPhaseChanged);
		bBoundLocalLobbyDelegates = true;
		HandleLobbyPhaseChanged(LobbyState->GetLobbyPhase());
		SyncMandatoryVoteModalUI(false);
	}
}

void UMNA_ChatControllerComponent::UnbindVoteLobbyState()
{
	if (UMNA_LobbyStateComponent* LobbyState = BoundVoteLobbyState.Get())
	{
		if (bBoundAuthorityLobbyDelegates)
		{
			if (HostBanRecordsChangedHandle.IsValid()) LobbyState->OnHostBanRecordsChanged_Authority.Remove(HostBanRecordsChangedHandle);
			if (ReconnectTokenIssuedHandle.IsValid()) LobbyState->OnReconnectTokenIssued_Authority.Remove(ReconnectTokenIssuedHandle);
		}
		if (bBoundLocalLobbyDelegates)
		{
			LobbyState->OnVoteSessionUpdated.RemoveDynamic(this, &ThisClass::HandleLobbyVoteSessionUpdated);
			LobbyState->OnLobbyRosterChanged.RemoveDynamic(this, &ThisClass::HandleVoteLobbyRosterChanged);
			LobbyState->OnLobbyPhaseChanged.RemoveDynamic(this, &ThisClass::HandleLobbyPhaseChanged);
		}
	}
	HostBanRecordsChangedHandle.Reset();
	ReconnectTokenIssuedHandle.Reset();
	bBoundAuthorityLobbyDelegates = false;
	bBoundLocalLobbyDelegates = false;
	BoundVoteLobbyState.Reset();
}

void UMNA_ChatControllerComponent::TryBindLocalSpectatorDelegate()
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController() || IsRunningDedicatedServer() || !IsValid(PC->PlayerState)) return;

	UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState);
	if (!LobbyComp) return;
	if (BoundLocalLobbyPlayerComp.Get() == LobbyComp) return;

	UnbindLocalSpectatorDelegate();
	BoundLocalLobbyPlayerComp = LobbyComp;
	LobbyComp->OnSpectatorStateChanged.AddDynamic(this, &ThisClass::HandleLocalSpectatorStateChanged);
}

void UMNA_ChatControllerComponent::UnbindLocalSpectatorDelegate()
{
	if (UMNA_LobbyPlayerComponent* LobbyComp = BoundLocalLobbyPlayerComp.Get())
	{
		LobbyComp->OnSpectatorStateChanged.RemoveDynamic(this, &ThisClass::HandleLocalSpectatorStateChanged);
	}
	BoundLocalLobbyPlayerComp.Reset();
}

void UMNA_ChatControllerComponent::HandleLobbyVoteSessionUpdated(const FMNA_VoteSessionState& VoteState)
{
	SyncMandatoryVoteModalUI(true);
}

void UMNA_ChatControllerComponent::HandleVoteLobbyRosterChanged()
{
	SyncMandatoryVoteModalUI(true);
}

void UMNA_ChatControllerComponent::HandleLobbyPhaseChanged(EMNA_LobbyPhase NewPhase)
{
	if (NewPhase == EMNA_LobbyPhase::Starting ||
		NewPhase == EMNA_LobbyPhase::InGame ||
		(NewPhase == EMNA_LobbyPhase::None && !IsLobbyLevel()))
	{
		if (IsLobbyHUDOpen() || bLobbyCursorActive)
		{
			HideLobbyHUD();
		}
	}
}

void UMNA_ChatControllerComponent::HandleLocalSpectatorStateChanged(UMNA_LobbyPlayerComponent* PlayerComp, bool bIsSpectating)
{
	SyncMandatoryVoteModalUI(true);
}

bool UMNA_ChatControllerComponent::ShouldShowMandatoryVoteModal() const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return false;

	const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (!LobbyState || !LobbyState->IsMandatoryVoteActive()) return false;

	const APlayerState* PS = PC->PlayerState;
	if (PS)
	{
		if (PS->IsOnlyASpectator()) return false;
		const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
		if (LobbyComp && LobbyComp->IsSpectating()) return false;
	}
	return true;
}

void UMNA_ChatControllerComponent::SyncMandatoryVoteModalUI(bool bRefreshExistingWidget)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController() || IsRunningDedicatedServer() || !PC->GetLocalPlayer()) return;

	const bool bShouldShowModal = ShouldShowMandatoryVoteModal();

	if (bShouldShowModal)
	{
		UMNA_IdentityLibrary::EnableControllerFullTickWhenPaused(PC, true);

		bool bCreatedOrAdded = false;
		if (!IsValid(ActiveMandatoryVoteWidget))
		{
			TSubclassOf<UMNA_MandatoryVoteWidget> ClassToSpawn = MandatoryVoteWidgetClass;
			if (!ClassToSpawn || ClassToSpawn->HasAnyClassFlags(CLASS_Abstract))
			{
				ClassToSpawn = UMNA_MandatoryVoteWidget::StaticClass();
			}
			ActiveMandatoryVoteWidget = CreateWidget<UMNA_MandatoryVoteWidget>(PC, ClassToSpawn);
			bCreatedOrAdded = true;
		}

		if (IsValid(ActiveMandatoryVoteWidget))
		{
			if (UWorld* World = GetWorld(); World && World->GetGameViewport() && !ActiveMandatoryVoteWidget->IsInViewport())
			{
				ActiveMandatoryVoteWidget->AddToViewport(500);
				bCreatedOrAdded = true;
			}
			if (bCreatedOrAdded || bRefreshExistingWidget)
			{
				ActiveMandatoryVoteWidget->RefreshVoteDisplay();
			}
		}

		// Set state flags and push MandatoryVote input layer BEFORE closing sub-panels so popping sub-panels never flashes GameOnly (MNA-P2-11)
		const bool bShouldBroadcastOpen = !bLastNotifiedMandatoryModalActive;
		bLastNotifiedMandatoryModalActive = true;

		if (!bManageMandatoryVoteInputExternally && !bAppliedMandatoryVoteInputLock)
		{
			bAppliedMandatoryVoteInputLock = true;
			PushUIInputLayerInternal(
				MNA_ChatController_Private::Layer_MandatoryVote,
				true,
				true,
				true,
				true,
				ActiveMandatoryVoteWidget);
		}

		if (IsValid(ActiveChatWidget) && ActiveChatWidget->IsChatInputOpen())
		{
			ActiveChatWidget->CloseChatInput();
		}
		if (IsScoreboardOpen())
		{
			HideScoreboard();
		}
		if (IsHostAdminPanelOpen())
		{
			HideHostAdminPanel();
		}
		if (IsPingRadialWheelOpen())
		{
			CancelPingRadialWheel();
		}

		if (bShouldBroadcastOpen)
		{
			OnMandatoryVoteModalStateChangedNative.Broadcast(true);
		}
		return;
	}

	if (IsValid(ActiveMandatoryVoteWidget))
	{
		ActiveMandatoryVoteWidget->RemoveFromParent();
		ActiveMandatoryVoteWidget = nullptr;
	}

	const bool bShouldBroadcastClose = bLastNotifiedMandatoryModalActive;
	bLastNotifiedMandatoryModalActive = false;

	if (bAppliedMandatoryVoteInputLock)
	{
		bAppliedMandatoryVoteInputLock = false;
		PopUIInputLayer(MNA_ChatController_Private::Layer_MandatoryVote);
	}

	if (bShouldBroadcastClose)
	{
		OnMandatoryVoteModalStateChangedNative.Broadcast(false);
	}
}

void UMNA_ChatControllerComponent::SyncCoreOverlayWidgets()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController() || IsRunningDedicatedServer() || !PC->GetLocalPlayer()) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();

	if (Config.bEnableWorldPingSystem && Config.bEnableWorldPingOffScreenIndicator)
	{
		if (!IsValid(WorldPingOverlayWidgetInstance))
		{
			WorldPingOverlayWidgetInstance = CreateWidget<UMNA_WorldPingOverlayWidget>(PC, UMNA_WorldPingOverlayWidget::StaticClass());
		}
		if (IsValid(WorldPingOverlayWidgetInstance) && !WorldPingOverlayWidgetInstance->IsInViewport())
		{
			WorldPingOverlayWidgetInstance->AddToViewport(35);
		}
	}
	else if (IsValid(WorldPingOverlayWidgetInstance) && WorldPingOverlayWidgetInstance->IsInViewport())
	{
		WorldPingOverlayWidgetInstance->RemoveFromParent();
	}

	if (Config.bEnableWorldPingSystem && Config.bEnableWorldPingRadialWheel)
	{
		if (!IsValid(PingRadialWheelWidgetInstance))
		{
			PingRadialWheelWidgetInstance = CreateWidget<UMNA_PingRadialWheelWidget>(PC, UMNA_PingRadialWheelWidget::StaticClass());
		}
		if (IsValid(PingRadialWheelWidgetInstance) && !PingRadialWheelWidgetInstance->IsInViewport())
		{
			PingRadialWheelWidgetInstance->AddToViewport(95);
		}
	}
	else if (IsValid(PingRadialWheelWidgetInstance))
	{
		PingRadialWheelWidgetInstance->CancelWheel();
		if (PingRadialWheelWidgetInstance->IsInViewport())
		{
			PingRadialWheelWidgetInstance->RemoveFromParent();
		}
	}

	if (Config.bEnableSpectatorSystem)
	{
		if (!IsValid(SpectatorHUDWidgetInstance))
		{
			SpectatorHUDWidgetInstance = CreateWidget<UMNA_SpectatorHUDWidget>(PC, UMNA_SpectatorHUDWidget::StaticClass());
		}
		if (IsValid(SpectatorHUDWidgetInstance) && !SpectatorHUDWidgetInstance->IsInViewport())
		{
			SpectatorHUDWidgetInstance->AddToViewport(65);
		}
	}
	else if (IsValid(SpectatorHUDWidgetInstance) && SpectatorHUDWidgetInstance->IsInViewport())
	{
		SpectatorHUDWidgetInstance->RemoveFromParent();
	}

	if (Config.bEnableNetHealthIndicator)
	{
		bool bNeedsImmediateRefresh = false;
		if (!IsValid(NetHealthWidgetInstance))
		{
			NetHealthWidgetInstance = CreateWidget<UMNA_NetHealthWidget>(PC, UMNA_NetHealthWidget::StaticClass());
			bNeedsImmediateRefresh = true;
		}
		if (IsValid(NetHealthWidgetInstance) && !NetHealthWidgetInstance->IsInViewport())
		{
			NetHealthWidgetInstance->AddToViewport(75);
			bNeedsImmediateRefresh = true;
		}
		if (bNeedsImmediateRefresh && IsValid(NetHealthWidgetInstance))
		{
			NetHealthWidgetInstance->RefreshNetHealthNow();
		}
	}
	else if (IsValid(NetHealthWidgetInstance) && NetHealthWidgetInstance->IsInViewport())
	{
		NetHealthWidgetInstance->RemoveFromParent();
	}
}

void UMNA_ChatControllerComponent::RegisterNetHealthWidget(UMNA_NetHealthWidget* InNetHealthWidget)
{
	if (NetHealthWidgetInstance != InNetHealthWidget && IsValid(NetHealthWidgetInstance))
	{
		NetHealthWidgetInstance->RemoveFromParent();
	}
	NetHealthWidgetInstance = InNetHealthWidget;
	if (IsValid(NetHealthWidgetInstance))
	{
		NetHealthWidgetInstance->RefreshNetHealthNow();
	}
}

void UMNA_ChatControllerComponent::RefreshNetHealthOverlay(bool bForceSampleNow)
{
	SyncCoreOverlayWidgets();
	if (!IsValid(NetHealthWidgetInstance)) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableNetHealthIndicator)
	{
		NetHealthWidgetInstance->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	if (bForceSampleNow)
	{
		NetHealthWidgetInstance->RefreshNetHealthNow();
	}
}

void UMNA_ChatControllerComponent::DestroyCoreOverlayWidgets()
{
	if (IsValid(PingRadialWheelWidgetInstance))
	{
		PingRadialWheelWidgetInstance->CancelWheel();
		PingRadialWheelWidgetInstance->RemoveFromParent();
		PingRadialWheelWidgetInstance = nullptr;
	}
	if (IsValid(WorldPingOverlayWidgetInstance))
	{
		WorldPingOverlayWidgetInstance->RemoveFromParent();
		WorldPingOverlayWidgetInstance = nullptr;
	}
	if (IsValid(SpectatorHUDWidgetInstance))
	{
		SpectatorHUDWidgetInstance->RemoveFromParent();
		SpectatorHUDWidgetInstance = nullptr;
	}
	if (IsValid(NetHealthWidgetInstance))
	{
		NetHealthWidgetInstance->RemoveFromParent();
		NetHealthWidgetInstance = nullptr;
	}
}

// ============================================================================
// Ping Radial Wheel, Spectator Controls & Weak-Network Simulation (MNA-P0-03 / MNA-P1-19)
// ============================================================================

void UMNA_ChatControllerComponent::OpenPingRadialWheel()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return;
	if (IsChatInputActive() || IsHostAdminPanelOpen()) return;
	if (const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState())
	{
		if (LobbyState->IsMandatoryVoteActive()) return;
	}

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableWorldPingSystem || !Config.bEnableWorldPingRadialWheel) return;

	SyncCoreOverlayWidgets();
	if (!IsValid(PingRadialWheelWidgetInstance))
	{
		PingRadialWheelWidgetInstance = CreateWidget<UMNA_PingRadialWheelWidget>(PC, UMNA_PingRadialWheelWidget::StaticClass());
		if (IsValid(PingRadialWheelWidgetInstance) && PC->GetLocalPlayer())
		{
			PingRadialWheelWidgetInstance->AddToViewport(95);
		}
	}

	if (IsValid(PingRadialWheelWidgetInstance))
	{
		PingRadialWheelWidgetInstance->OpenWheel(PC);
	}
}

bool UMNA_ChatControllerComponent::CloseAndCommitPingRadialWheel()
{
	if (!IsValid(PingRadialWheelWidgetInstance) || !PingRadialWheelWidgetInstance->IsWheelOpen()) return false;

	EMNA_PingType CommittedType = EMNA_PingType::Location;
	if (!PingRadialWheelWidgetInstance->CommitAndCloseWheel(CommittedType)) return false;
	return RequestWorldPingFromView(CommittedType);
}

void UMNA_ChatControllerComponent::CancelPingRadialWheel()
{
	if (IsValid(PingRadialWheelWidgetInstance))
	{
		PingRadialWheelWidgetInstance->CancelWheel();
	}
}

bool UMNA_ChatControllerComponent::IsPingRadialWheelOpen() const
{
	return IsValid(PingRadialWheelWidgetInstance) && PingRadialWheelWidgetInstance->IsWheelOpen();
}

void UMNA_ChatControllerComponent::RequestSetSpectating(bool bEnterSpectator)
{
	ServerRequestSetSpectating(bEnterSpectator);
}

void UMNA_ChatControllerComponent::ToggleSpectating()
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const UMNA_LobbyPlayerComponent* LobbyComp = PC ? UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState) : nullptr;
	const bool bCurrentlySpectating = LobbyComp && LobbyComp->IsSpectating();
	ServerRequestSetSpectating(!bCurrentlySpectating);
}

void UMNA_ChatControllerComponent::RequestCycleSpectatorTarget(int32 Direction)
{
	ServerCycleSpectatorTarget(Direction >= 0 ? 1 : -1);
}

void UMNA_ChatControllerComponent::RequestHostDeployWaitingSpectators()
{
	ServerHostDeployWaitingSpectators();
}

bool UMNA_ChatControllerComponent::ServerRequestSetSpectating_Validate(bool bEnterSpectator)
{
	return true;
}

void UMNA_ChatControllerComponent::ServerRequestSetSpectating_Implementation(bool bEnterSpectator)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority() || !PC->PlayerState) return;

	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableSpectatorSystem)
	{
		SendFeedbackToClient(TEXT("当前房间已禁用多人观战系统。"));
		return;
	}

	const double NowSeconds = GetServerAuthorityTimeSeconds();
	const double Elapsed = NowSeconds - LastSpectateToggleServerTime;
	if (Elapsed >= 0.0 && Elapsed < MNA_ChatController_Private::SpectateToggleCooldownSeconds)
	{
		SendFeedbackToClient(TEXT("观战状态切换过于频繁，请稍后再试。"));
		return;
	}
	LastSpectateToggleServerTime = NowSeconds;

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (!LobbyState) return;

	if (bEnterSpectator)
	{
		LobbyState->EnterPlayerSpectator_Authority(PC, false);
	}
	else
	{
		const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState);
		if (LobbyComp && LobbyComp->IsWaitingForLateJoinDeploy() && !LobbyState->HasControllerManagePrivilege(PC, false))
		{
			SendFeedbackToClient(TEXT("【观战席等待中】你是中途加入玩家，需等待房主点击部署或输入 /deploy 后方可上场。"));
			return;
		}
		LobbyState->ExitPlayerSpectatorAndSpawn_Authority(PC, LobbyState->HasControllerManagePrivilege(PC, false));
	}
}

bool UMNA_ChatControllerComponent::ServerCycleSpectatorTarget_Validate(int32 Direction)
{
	return Direction >= -10 && Direction <= 10;
}

void UMNA_ChatControllerComponent::ServerCycleSpectatorTarget_Implementation(int32 Direction)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	const double NowSeconds = GetServerAuthorityTimeSeconds();
	const double Elapsed = NowSeconds - LastSpectatorCycleServerTime;
	if (Elapsed >= 0.0 && Elapsed < MNA_ChatController_Private::SpectatorCycleCooldownSeconds) return;
	LastSpectatorCycleServerTime = NowSeconds;

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (!LobbyState) return;

	const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PC->PlayerState);
	if (!LobbyComp || !LobbyComp->IsSpectating())
	{
		SendFeedbackToClient(TEXT("当前未处于观战状态，输入 /spectate 或按 [B] 可进入观战。"));
		return;
	}

	if (!LobbyState->CyclePlayerSpectatorTarget_Authority(PC, Direction >= 0 ? 1 : -1))
	{
		SendFeedbackToClient(TEXT("当前没有可切换视角的在场存活队友。"));
	}
}

bool UMNA_ChatControllerComponent::ServerHostDeployWaitingSpectators_Validate()
{
	return true;
}

void UMNA_ChatControllerComponent::ServerHostDeployWaitingSpectators_Implementation()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	TryBindVoteLobbyState();

	UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	if (!LobbyState || !LobbyState->HasControllerManagePrivilege(PC, false))
	{
		const FString FailMsg = TEXT("【权限不足】仅房主或协管员可将观战席等待玩家部署上场。");
		SendFeedbackToClient(FailMsg);
		ClientNotifyHostAdminActionResult(false, TEXT("DeployWaitingSpectators"), FailMsg);
		return;
	}

	const int32 DeployedCount = LobbyState->DeployWaitingSpectators_Authority(PC);
	if (DeployedCount <= 0)
	{
		const FString EmptyMsg = TEXT("当前观战席没有等待部署的中途加入玩家。");
		SendFeedbackToClient(EmptyMsg);
		ClientNotifyHostAdminActionResult(false, TEXT("DeployWaitingSpectators"), EmptyMsg);
		return;
	}

	ClientNotifyHostAdminActionResult(
		true,
		TEXT("DeployWaitingSpectators"),
		FString::Printf(TEXT("已将 %d 名观战席玩家部署上场。"), DeployedCount));
}

void UMNA_ChatControllerComponent::ClientSyncSpectatorViewTarget_Implementation(AActor* NewViewTarget, float BlendTime)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController() || !IsValid(NewViewTarget)) return;
	const float SafeBlend = FMath::IsFinite(BlendTime) ? FMath::Clamp(BlendTime, 0.0f, 5.0f) : 0.0f;
	PC->SetViewTargetWithBlend(NewViewTarget, SafeBlend);
}

void UMNA_ChatControllerComponent::RequestApplyNetSimulationPreset(EMNA_NetSimPreset Preset)
{
#if UE_BUILD_SHIPPING
	return;
#else
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	const bool bAppliedLocal = UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(this, Preset);
	RefreshNetHealthOverlay(true);

	if (PC && !PC->HasAuthority())
	{
		ServerRequestApplyNetSimPreset(Preset);
	}

	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
	{
		FMNA_ChatMessageItem Feedback;
		Feedback.ChannelTag = MNA_Tags::Chat_Channel_System;
		Feedback.SenderNickname = TEXT("网络诊断");
		Feedback.MessageContent = bAppliedLocal
			? FString::Printf(TEXT("已切换网络模拟预设：%s"), *UMNA_NetDiagnosticsLibrary::GetNetSimulationPresetDisplayName(Preset))
			: FString::Printf(TEXT("当前运行模式未挂载 NetDriver（仅联机客户端/ListenServer 生效），已请求预设：%s"), *UMNA_NetDiagnosticsLibrary::GetNetSimulationPresetDisplayName(Preset));
		Feedback.Timestamp = FDateTime::UtcNow();
		Feedback.MessageType = EMNA_ChatMessageType::CommandFeedback;
		ChatState->PushLocalChatMessage(Feedback);
	}
#endif
}

bool UMNA_ChatControllerComponent::ServerRequestApplyNetSimPreset_Validate(EMNA_NetSimPreset Preset)
{
	return MNA_ChatController_Private::IsValidNetSimPresetEnum(Preset);
}

void UMNA_ChatControllerComponent::ServerRequestApplyNetSimPreset_Implementation(EMNA_NetSimPreset Preset)
{
#if UE_BUILD_SHIPPING
	SendFeedbackToClient(TEXT("【操作被拒绝】正式发布版本已禁用服务端弱网模拟调试接口。"));
	return;
#else
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->HasAuthority()) return;

	// Fail-Closed & strict Host privilege required (MNA-P0-03)
	const UMNA_LobbyStateComponent* LobbyState = GetCachedLobbyState();
	const bool bAuthorizedStrictHost = LobbyState
		? LobbyState->HasControllerManagePrivilege(PC, true)
		: PC->IsLocalController();
	if (!bAuthorizedStrictHost)
	{
		SendFeedbackToClient(TEXT("【权限不足】仅房主可切换服务端网络模拟预设。"));
		return;
	}

	if (UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(this, Preset))
	{
		SendFeedbackToClient(FString::Printf(TEXT("[服务端网络模拟] 已切换至：%s"), *UMNA_NetDiagnosticsLibrary::GetNetSimulationPresetDisplayName(Preset)));
	}
#endif
}
