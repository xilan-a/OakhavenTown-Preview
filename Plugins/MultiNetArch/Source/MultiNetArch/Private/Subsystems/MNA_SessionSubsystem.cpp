// Copyright Cooker Team. All Rights Reserved.

#include "Subsystems/MNA_SessionSubsystem.h"
#include "MultiNetArch.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Subsystems/MNA_IdentitySubsystem.h"
#include "Subsystems/MNA_SaveGameSubsystem.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Types/MNA_Tags.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"
#include "OnlineSessionSettings.h"
#include "Online/OnlineSessionNames.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Hash/Blake3.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Containers/StringConv.h"

namespace MNA_SessionKeys
{
	static const FName Key_ServerName(TEXT("SERVER_NAME"));
	static const FName Key_HostName(TEXT("MNA_HOST_NAME"));
	static const FName Key_HasPassword(TEXT("MNA_HAS_PWD"));
	static const FName Key_ModeTag(TEXT("MNA_MODE_TAG"));
	static const FName Key_CustomMeta(TEXT("MNA_CUSTOM_META"));

	static FString EscapeMetaToken(const FString& Raw)
	{
		FString Escaped = Raw;
		Escaped.ReplaceInline(TEXT("%"), TEXT("%25"));
		Escaped.ReplaceInline(TEXT(";"), TEXT("%3B"));
		Escaped.ReplaceInline(TEXT("="), TEXT("%3D"));
		return Escaped;
	}

	static FString UnescapeMetaToken(const FString& Escaped)
	{
		FString Raw = Escaped;
		Raw.ReplaceInline(TEXT("%3D"), TEXT("="));
		Raw.ReplaceInline(TEXT("%3B"), TEXT(";"));
		Raw.ReplaceInline(TEXT("%25"), TEXT("%"));
		return Raw;
	}

	static FString SerializeCustomMetadata(const TMap<FString, FString>& InMeta)
	{
		TArray<FString> Pairs;
		for (const TPair<FString, FString>& KVP : InMeta)
		{
			const FString CleanKey = KVP.Key.TrimStartAndEnd();
			if (CleanKey.IsEmpty()) continue;
			Pairs.Add(FString::Printf(TEXT("%s=%s"), *EscapeMetaToken(CleanKey), *EscapeMetaToken(KVP.Value)));
		}
		return FString::Join(Pairs, TEXT(";"));
	}

	static void ParseCustomMetadata(const FString& Serialized, TMap<FString, FString>& OutMeta)
	{
		OutMeta.Reset();
		if (Serialized.IsEmpty()) return;

		TArray<FString> Pairs;
		Serialized.ParseIntoArray(Pairs, TEXT(";"), true);
		for (const FString& Pair : Pairs)
		{
			FString KeyPart, ValPart;
			if (Pair.Split(TEXT("="), &KeyPart, &ValPart))
			{
				const FString UnescapedKey = UnescapeMetaToken(KeyPart).TrimStartAndEnd();
				if (!UnescapedKey.IsEmpty())
				{
					OutMeta.Add(UnescapedKey, UnescapeMetaToken(ValPart));
				}
			}
		}
	}

	static FString GenerateCsprngHex256()
	{
		const FString RawEntropy = FString::Printf(TEXT("%s%s"),
			*FGuid::NewGuid().ToString(EGuidFormats::Digits),
			*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		FTCHARToUTF8 Utf8(*RawEntropy);
		return LexToString(FBlake3::HashBuffer(Utf8.Get(), static_cast<uint64>(Utf8.Length())));
	}

	static FString ComputeSaltedBlake3Hex(const FString& Salt, const FString& Secret)
	{
		const FString Payload = FString::Printf(TEXT("MNA_v2:%s:%s"), *Salt, *Secret);
		FTCHARToUTF8 Utf8(*Payload);
		return LexToString(FBlake3::HashBuffer(Utf8.Get(), static_cast<uint64>(Utf8.Length())));
	}

	static bool ConstantTimeEquals(const FString& A, const FString& B)
	{
		const int32 LenA = A.Len();
		const int32 LenB = B.Len();
		const int32 MaxLen = FMath::Max(LenA, LenB);
		uint32 Diff = static_cast<uint32>(LenA ^ LenB);
		for (int32 i = 0; i < MaxLen; ++i)
		{
			const uint32 ChA = (i < LenA) ? static_cast<uint32>(A[i]) : 0u;
			const uint32 ChB = (i < LenB) ? static_cast<uint32>(B[i]) : 0u;
			Diff |= (ChA ^ ChB);
		}
		return Diff == 0u;
	}

	static int32 HexCharToNibble(TCHAR Ch)
	{
		if (Ch >= TEXT('0') && Ch <= TEXT('9')) return Ch - TEXT('0');
		if (Ch >= TEXT('a') && Ch <= TEXT('f')) return 10 + (Ch - TEXT('a'));
		if (Ch >= TEXT('A') && Ch <= TEXT('F')) return 10 + (Ch - TEXT('A'));
		return -1;
	}

	static FString UrlEncodeUtf8(const FString& Raw)
	{
		if (Raw.IsEmpty()) return FString();
		FTCHARToUTF8 Utf8(*Raw);
		const uint8* Bytes = reinterpret_cast<const uint8*>(Utf8.Get());
		const int32 ByteLen = Utf8.Length();

		FString Out;
		Out.Reserve(ByteLen * 3);
		for (int32 i = 0; i < ByteLen; ++i)
		{
			const uint8 B = Bytes[i];
			const bool bUnreserved =
				(B >= 'A' && B <= 'Z') ||
				(B >= 'a' && B <= 'z') ||
				(B >= '0' && B <= '9') ||
				B == '-' || B == '_' || B == '.' || B == '~';
			if (bUnreserved)
			{
				Out.AppendChar(static_cast<TCHAR>(B));
			}
			else
			{
				Out += FString::Printf(TEXT("%%%02X"), B);
			}
		}
		return Out;
	}

	static FString UrlDecodeUtf8(const FString& Encoded)
	{
		if (Encoded.IsEmpty()) return FString();

		TArray<uint8> DecodedBytes;
		DecodedBytes.Reserve(Encoded.Len() * 2);

		const int32 Len = Encoded.Len();
		for (int32 i = 0; i < Len; ++i)
		{
			const TCHAR Ch = Encoded[i];
			if (Ch == TEXT('%') && i + 2 < Len)
			{
				const int32 Hi = HexCharToNibble(Encoded[i + 1]);
				const int32 Lo = HexCharToNibble(Encoded[i + 2]);
				if (Hi >= 0 && Lo >= 0)
				{
					DecodedBytes.Add(static_cast<uint8>((Hi << 4) | Lo));
					i += 2;
					continue;
				}
			}
			else if (Ch == TEXT('+'))
			{
				DecodedBytes.Add(static_cast<uint8>(' '));
				continue;
			}

			TCHAR SingleChar[2] = { Ch, 0 };
			FTCHARToUTF8 Utf8(SingleChar);
			const uint8* Bytes = reinterpret_cast<const uint8*>(Utf8.Get());
			for (int32 b = 0; b < Utf8.Length(); ++b)
			{
				DecodedBytes.Add(Bytes[b]);
			}
		}

		if (DecodedBytes.Num() == 0) return FString();
		FUTF8ToTCHAR Converter(reinterpret_cast<const UTF8CHAR*>(DecodedBytes.GetData()), DecodedBytes.Num());
		return FString(Converter.Length(), Converter.Get());
	}

	static FString RedactSensitiveConnectOption(const FString& ConnectString, const FString& OptionKey)
	{
		FString Redacted = ConnectString;
		const FString Needle = FString::Printf(TEXT("?%s="), *OptionKey);
		int32 SearchStart = 0;
		while (true)
		{
			const int32 FoundIdx = Redacted.Find(Needle, ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchStart);
			if (FoundIdx == INDEX_NONE) break;

			const int32 ValStart = FoundIdx + Needle.Len();
			int32 ValEnd = ValStart;
			while (ValEnd < Redacted.Len() && Redacted[ValEnd] != TEXT('?') && Redacted[ValEnd] != TEXT('&'))
			{
				++ValEnd;
			}
			Redacted = Redacted.Left(ValStart) + TEXT("***") + Redacted.Mid(ValEnd);
			SearchStart = ValStart + 3;
		}
		return Redacted;
	}

	static FString SanitizeConnectStringForLog(const FString& ConnectString)
	{
		FString Clean = RedactSensitiveConnectOption(ConnectString, TEXT("MNAPwd"));
		Clean = RedactSensitiveConnectOption(Clean, TEXT("MNAToken"));
		return Clean;
	}
}

UMNA_SessionSubsystem::UMNA_SessionSubsystem()
{
}

UMNA_SessionSubsystem* UMNA_SessionSubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	if (const UGameInstance* DirectGI = Cast<UGameInstance>(WorldContextObject))
	{
		return DirectGI->GetSubsystem<UMNA_SessionSubsystem>();
	}
	const UWorld* World = WorldContextObject->GetWorld();
	if (!World || !World->GetGameInstance()) return nullptr;
	return World->GetGameInstance()->GetSubsystem<UMNA_SessionSubsystem>();
}

void UMNA_SessionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	UE_LOG(LogMNA, Log, TEXT("[MNA_Session] Initialized. Active OnlineSubsystem = %s"), *GetActiveOnlineSubsystemName());
}

void UMNA_SessionSubsystem::Deinitialize()
{
	if (IOnlineSessionPtr SessionInterface = GetSessionInterface())
	{
		if (CreateSessionCompleteHandle.IsValid())
		{
			SessionInterface->ClearOnCreateSessionCompleteDelegate_Handle(CreateSessionCompleteHandle);
			CreateSessionCompleteHandle.Reset();
		}
		if (FindSessionsCompleteHandle.IsValid())
		{
			SessionInterface->ClearOnFindSessionsCompleteDelegate_Handle(FindSessionsCompleteHandle);
			FindSessionsCompleteHandle.Reset();
		}
		if (JoinSessionsCompleteHandle.IsValid())
		{
			SessionInterface->ClearOnJoinSessionCompleteDelegate_Handle(JoinSessionsCompleteHandle);
			JoinSessionsCompleteHandle.Reset();
		}
		if (DestroySessionCompleteHandle.IsValid())
		{
			SessionInterface->ClearOnDestroySessionCompleteDelegate_Handle(DestroySessionCompleteHandle);
			DestroySessionCompleteHandle.Reset();
		}
	}
	IssuedReconnectTokens.Empty();
	ActivePasswordSalt.Empty();
	ActivePasswordDigest.Empty();
	PendingJoinPassword.Empty();
	Super::Deinitialize();
}

IOnlineSessionPtr UMNA_SessionSubsystem::GetSessionInterface() const
{
	return Online::GetSessionInterface(GetWorld());
}

FString UMNA_SessionSubsystem::GetActiveOnlineSubsystemName() const
{
	IOnlineSubsystem* OnlineSub = Online::GetSubsystem(GetWorld());
	return OnlineSub ? OnlineSub->GetSubsystemName().ToString() : TEXT("NONE");
}

FString UMNA_SessionSubsystem::ComputePasswordHash(const FString& RawPassword)
{
	const FString Trimmed = RawPassword.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return FString();
	return MNA_SessionKeys::ComputeSaltedBlake3Hex(TEXT("MNA_CompatUtility"), Trimmed);
}

void UMNA_SessionSubsystem::UpdateActivePasswordDigest(const FString& RawPassword)
{
	const FString Trimmed = RawPassword.TrimStartAndEnd();
	ActiveSessionParams.Password = Trimmed;
	if (Trimmed.IsEmpty())
	{
		ActivePasswordSalt.Empty();
		ActivePasswordDigest.Empty();
		return;
	}
	ActivePasswordSalt = MNA_SessionKeys::GenerateCsprngHex256();
	ActivePasswordDigest = MNA_SessionKeys::ComputeSaltedBlake3Hex(ActivePasswordSalt, Trimmed);
}

void UMNA_SessionSubsystem::SyncActiveSessionSettingsToOSS()
{
	IOnlineSessionPtr SessionInterface = GetSessionInterface();
	if (!SessionInterface.IsValid()) return;

	FNamedOnlineSession* NamedSession = SessionInterface->GetNamedSession(NAME_GameSession);
	if (!NamedSession) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	NamedSession->SessionSettings.NumPublicConnections = FMath::Max(1, PendingMaxPlayers);
	NamedSession->SessionSettings.bAllowJoinInProgress = !bIsMatchInProgress ||
		(Config.bEnableSpectatorSystem && Config.bHoldLateJoinersInSpectator);
	NamedSession->SessionSettings.Set(MNA_SessionKeys::Key_ServerName, ActiveSessionParams.RoomName, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	NamedSession->SessionSettings.Set(MNA_SessionKeys::Key_HasPassword, HasActivePassword(), EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	if (ActiveSessionParams.ModeTag.IsValid())
	{
		NamedSession->SessionSettings.Set(MNA_SessionKeys::Key_ModeTag, ActiveSessionParams.ModeTag.ToString(), EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	}
	SessionInterface->UpdateSession(NAME_GameSession, NamedSession->SessionSettings, true);
}

void UMNA_SessionSubsystem::SetLobbyMaxPlayers(int32 InMaxPlayers)
{
	PendingMaxPlayers = FMath::Max(1, InMaxPlayers);
	ActiveSessionParams.MaxPlayers = PendingMaxPlayers;
	SyncActiveSessionSettingsToOSS();
}

void UMNA_SessionSubsystem::SetActiveRoomPassword(const FString& RawPassword)
{
	UpdateActivePasswordDigest(RawPassword);
	SyncActiveSessionSettingsToOSS();
}

void UMNA_SessionSubsystem::SetPendingLobbySaveSlot(const FString& InSaveSlot)
{
	const FString Trimmed = InSaveSlot.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		PendingLobbySaveSlot.Empty();
		return;
	}
	PendingLobbySaveSlot = UMNA_IdentityLibrary::SanitizeSaveSlotName(Trimmed, TEXT("MNA_LobbySave"));
}

void UMNA_SessionSubsystem::CreateSessionInternal(const FMNA_SessionCreateParams& Params, bool bIsLobby)
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	FMNA_SessionCreateParams EffectiveParams = Params;
	if (EffectiveParams.MaxPlayers <= 0) EffectiveParams.MaxPlayers = Config.DefaultLobbyMaxPlayers;
	EffectiveParams.MaxPlayers = FMath::Max(1, EffectiveParams.MaxPlayers);

	if (bIsLobby)
	{
		if (EffectiveParams.LobbyMapPath.IsEmpty()) EffectiveParams.LobbyMapPath = Config.DefaultLobbyMapPath;
		if (EffectiveParams.GameMapPath.IsEmpty()) EffectiveParams.GameMapPath = Config.DefaultGameMapPath;
	}
	else
	{
		if (EffectiveParams.LobbyMapPath.IsEmpty()) EffectiveParams.LobbyMapPath = Config.DefaultGameMapPath;
		EffectiveParams.GameMapPath = EffectiveParams.LobbyMapPath;
	}

	if (!EffectiveParams.ModeTag.IsValid()) EffectiveParams.ModeTag = Config.DefaultLobbyModeTag;

	const FString HostNickname = UMNA_IdentityLibrary::GetContextualClientNickname(this);
	if (EffectiveParams.RoomName.IsEmpty())
	{
		EffectiveParams.RoomName = FString::Printf(TEXT("%s 的房间"), *HostNickname);
	}

	bJoinSessionAfterDestroy = false;
	PendingJoinResultIndex = INDEX_NONE;
	LobbyRegisteredMembers.Empty();
	BannedSessionPlayers.Empty();
	IssuedReconnectTokens.Empty();
	EndMatchUnlockRoster();

	bPendingHostIsLobby = bIsLobby;
	ActiveSessionParams = EffectiveParams;
	UpdateActivePasswordDigest(EffectiveParams.Password);
	PendingMaxPlayers = EffectiveParams.MaxPlayers;
	bPendingIsLAN = EffectiveParams.bIsLAN;
	PendingTravelMapPath = EffectiveParams.LobbyMapPath;
	PendingGameMapPath = bIsLobby ? EffectiveParams.GameMapPath : FString();

	IOnlineSessionPtr SessionInterface = GetSessionInterface();
	if (!SessionInterface.IsValid())
	{
		UE_LOG(LogMNA, Error, TEXT("[MNA_Session] CreateSessionInternal failed: SessionInterface is invalid."));
		OnCreateSessionCompleteEvent.Broadcast(false);
		return;
	}

	if (SessionInterface->GetNamedSession(NAME_GameSession) != nullptr)
	{
		bRecreateSessionAfterDestroy = true;
		DestroySession();
		return;
	}

	if (CreateSessionCompleteHandle.IsValid())
	{
		SessionInterface->ClearOnCreateSessionCompleteDelegate_Handle(CreateSessionCompleteHandle);
		CreateSessionCompleteHandle.Reset();
	}
	CreateSessionCompleteHandle = SessionInterface->AddOnCreateSessionCompleteDelegate_Handle(
		FOnCreateSessionCompleteDelegate::CreateUObject(this, &ThisClass::HandleCreateSessionComplete));

	FOnlineSessionSettings SessionSettings;
	IOnlineSubsystem* OnlineSub = Online::GetSubsystem(GetWorld());
	const bool bIsNullSub = (OnlineSub && OnlineSub->GetSubsystemName() == TEXT("NULL"));
	const bool bIsDedicatedServer = IsRunningDedicatedServer();

	SessionSettings.bIsDedicated = bIsDedicatedServer;
	SessionSettings.bIsLANMatch = EffectiveParams.bIsLAN || bIsNullSub;
	SessionSettings.NumPublicConnections = PendingMaxPlayers;
	SessionSettings.bAllowJoinInProgress = true;
	SessionSettings.bShouldAdvertise = true;
	SessionSettings.bUsesPresence = !bIsDedicatedServer;
	SessionSettings.bAllowJoinViaPresence = !bIsDedicatedServer;
	SessionSettings.bUseLobbiesIfAvailable = !bIsDedicatedServer;

	SessionSettings.Set(MNA_SessionKeys::Key_ServerName, EffectiveParams.RoomName, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	SessionSettings.Set(MNA_SessionKeys::Key_HostName, HostNickname, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	// Never advertise password hashes; advertise only boolean password presence flag
	SessionSettings.Set(MNA_SessionKeys::Key_HasPassword, HasActivePassword(), EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	if (EffectiveParams.ModeTag.IsValid())
	{
		SessionSettings.Set(MNA_SessionKeys::Key_ModeTag, EffectiveParams.ModeTag.ToString(), EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	}
	const FString SerializedMeta = MNA_SessionKeys::SerializeCustomMetadata(EffectiveParams.CustomMetadata);
	if (!SerializedMeta.IsEmpty())
	{
		SessionSettings.Set(MNA_SessionKeys::Key_CustomMeta, SerializedMeta, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	}

	bool bStarted = false;
	const ULocalPlayer* LocalPlayer = GetWorld() ? GetWorld()->GetFirstLocalPlayerFromController() : nullptr;
	if (LocalPlayer && LocalPlayer->GetPreferredUniqueNetId().IsValid())
	{
		bStarted = SessionInterface->CreateSession(*LocalPlayer->GetPreferredUniqueNetId(), NAME_GameSession, SessionSettings);
	}
	else
	{
		bStarted = SessionInterface->CreateSession(0, NAME_GameSession, SessionSettings);
	}

	if (!bStarted)
	{
		SessionInterface->ClearOnCreateSessionCompleteDelegate_Handle(CreateSessionCompleteHandle);
		CreateSessionCompleteHandle.Reset();
		UE_LOG(LogMNA, Error, TEXT("[MNA_Session] CreateSession call returned false immediately."));
		OnCreateSessionCompleteEvent.Broadcast(false);
	}
}

void UMNA_SessionSubsystem::HostSession(int32 MaxPlayers, bool bIsLAN, const FString& MapAssetPath)
{
	FMNA_SessionCreateParams Params;
	Params.MaxPlayers = MaxPlayers;
	Params.bIsLAN = bIsLAN;
	Params.LobbyMapPath = MapAssetPath;
	Params.GameMapPath = MapAssetPath;
	CreateSessionInternal(Params, false);
}

void UMNA_SessionSubsystem::HostLobby(int32 MaxPlayers, bool bIsLAN, const FString& LobbyMapAssetPath, const FString& GameMapAssetPath)
{
	FMNA_SessionCreateParams Params;
	Params.MaxPlayers = MaxPlayers;
	Params.bIsLAN = bIsLAN;
	Params.LobbyMapPath = LobbyMapAssetPath;
	Params.GameMapPath = GameMapAssetPath;
	CreateSessionInternal(Params, true);
}

void UMNA_SessionSubsystem::HostLobbyWithParams(const FMNA_SessionCreateParams& Params)
{
	CreateSessionInternal(Params, true);
}

bool UMNA_SessionSubsystem::StartLobbyGame(const FString& OverrideGameMapPath)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client)
	{
		UE_LOG(LogMNA, Warning, TEXT("[MNA_Session] StartLobbyGame can only be invoked by the server/host."));
		return false;
	}

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World);
	if (Config.bEnableLobbyReadyCheckGate && LobbyState && !LobbyState->AreAllLobbyPlayersReady())
	{
		UE_LOG(LogMNA, Warning, TEXT("[MNA_Session] StartLobbyGame blocked: Not all players are ready."));
		return false;
	}

	// Gather all current players' StableIds AND UniqueIds into the match whitelist
	TArray<FString> FinalRoster;
	if (AGameStateBase* GS = World->GetGameState())
	{
		for (APlayerState* PS : GS->PlayerArray)
		{
			if (!PS) continue;
			TArray<FString> Candidates;
			UMNA_IdentityLibrary::BuildPlayerStableIdCandidates(PS, Candidates);
			for (const FString& CandidateId : Candidates)
			{
				FinalRoster.AddUnique(CandidateId);
			}
		}
	}
	for (const FString& RegId : LobbyRegisteredMembers)
	{
		FinalRoster.AddUnique(RegId);
	}

	if (LobbyState && LobbyState->UsesInPlaceMatchTransition() && OverrideGameMapPath.IsEmpty())
	{
		if (Config.bEnableMatchRosterLock)
		{
			BeginMatchLockRoster(FinalRoster);
		}
		bPendingHostIsLobby = false;
		LobbyState->SetLobbyPhase_Authority(EMNA_LobbyPhase::InGame);
		if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(World))
		{
			ChatState->SendSystemAnnouncement_Authority(TEXT("[对局开始] 全员就绪，当前场景已进入对局阶段 (InGame)。"), true);
		}
		return true;
	}

	const FString TargetMap = !OverrideGameMapPath.IsEmpty()
		? OverrideGameMapPath
		: (!PendingGameMapPath.IsEmpty() ? PendingGameMapPath : Config.DefaultGameMapPath);
	if (TargetMap.IsEmpty())
	{
		UE_LOG(LogMNA, Warning, TEXT("[MNA_Session] StartLobbyGame failed: No target GameMapPath configured in MNA_DeveloperSettings."));
		return false;
	}

	if (LobbyState)
	{
		LobbyState->SetLobbyPhase_Authority(EMNA_LobbyPhase::Starting);
	}

	if (Config.bEnableMatchRosterLock)
	{
		BeginMatchLockRoster(FinalRoster);
	}
	bPendingHostIsLobby = false;

	FString TravelURL = FString::Printf(TEXT("%s?listen?MaxPlayers=%d"), *TargetMap, FMath::Max(1, PendingMaxPlayers));
	if (!Config.PlayGameModeClassPath.IsEmpty())
	{
		TravelURL += FString::Printf(TEXT("?game=%s"), *Config.PlayGameModeClassPath);
	}
	UE_LOG(LogMNA, Log, TEXT("[MNA_Session] StartLobbyGame -> ServerTravel(%s) with %d whitelisted IDs."), *TravelURL, FinalRoster.Num());
	World->ServerTravel(TravelURL, false);
	return true;
}

void UMNA_SessionSubsystem::FindSessions(int32 MaxSearchResults, bool bIsLAN)
{
	FMNA_SessionSearchFilter Filter;
	Filter.MaxSearchResults = MaxSearchResults;
	bHasActiveSearchFilter = false;
	FindSessionsWithFilter(Filter, bIsLAN);
}

void UMNA_SessionSubsystem::FindSessionsWithFilter(const FMNA_SessionSearchFilter& Filter, bool bIsLAN)
{
	IOnlineSessionPtr SessionInterface = GetSessionInterface();
	if (!SessionInterface.IsValid())
	{
		OnFindSessionsCompleteEvent.Broadcast(TArray<FMNA_SessionSearchResult>(), false);
		return;
	}

	ActiveSearchFilter = Filter;
	bHasActiveSearchFilter = true;

	if (FindSessionsCompleteHandle.IsValid())
	{
		SessionInterface->ClearOnFindSessionsCompleteDelegate_Handle(FindSessionsCompleteHandle);
		FindSessionsCompleteHandle.Reset();
	}
	FindSessionsCompleteHandle = SessionInterface->AddOnFindSessionsCompleteDelegate_Handle(
		FOnFindSessionsCompleteDelegate::CreateUObject(this, &ThisClass::HandleFindSessionsComplete));

	LastSessionSearch = MakeShareable(new FOnlineSessionSearch());
	LastSessionSearch->MaxSearchResults = FMath::Max(1, Filter.MaxSearchResults);
	IOnlineSubsystem* OnlineSub = Online::GetSubsystem(GetWorld());
	const bool bIsNullSub = (OnlineSub && OnlineSub->GetSubsystemName() == TEXT("NULL"));
	LastSessionSearch->bIsLanQuery = bIsLAN || bIsNullSub;
	LastSessionSearch->QuerySettings.Set(SEARCH_LOBBIES, true, EOnlineComparisonOp::Equals);

	bool bStarted = false;
	const ULocalPlayer* LocalPlayer = GetWorld() ? GetWorld()->GetFirstLocalPlayerFromController() : nullptr;
	if (LocalPlayer && LocalPlayer->GetPreferredUniqueNetId().IsValid())
	{
		bStarted = SessionInterface->FindSessions(*LocalPlayer->GetPreferredUniqueNetId(), LastSessionSearch.ToSharedRef());
	}
	else
	{
		bStarted = SessionInterface->FindSessions(0, LastSessionSearch.ToSharedRef());
	}

	if (!bStarted)
	{
		SessionInterface->ClearOnFindSessionsCompleteDelegate_Handle(FindSessionsCompleteHandle);
		FindSessionsCompleteHandle.Reset();
		UE_LOG(LogMNA, Error, TEXT("[MNA_Session] FindSessions call returned false immediately."));
		OnFindSessionsCompleteEvent.Broadcast(TArray<FMNA_SessionSearchResult>(), false);
	}
}

void UMNA_SessionSubsystem::JoinSessionByIndex(int32 ResultIndex)
{
	JoinSessionWithPassword(ResultIndex, FString());
}

void UMNA_SessionSubsystem::JoinSessionWithPassword(int32 ResultIndex, const FString& Password)
{
	IOnlineSessionPtr SessionInterface = GetSessionInterface();
	if (!SessionInterface.IsValid() || !LastSessionSearch.IsValid() || !LastSessionSearch->SearchResults.IsValidIndex(ResultIndex))
	{
		OnJoinSessionCompleteEvent.Broadcast(false);
		return;
	}

	const FOnlineSessionSearchResult& SearchResult = LastSessionSearch->SearchResults[ResultIndex];
	bool bSessionHasPwd = false;
	SearchResult.Session.SessionSettings.Get(MNA_SessionKeys::Key_HasPassword, bSessionHasPwd);

	const FString TrimmedPwd = Password.TrimStartAndEnd();
	if (bSessionHasPwd && TrimmedPwd.IsEmpty())
	{
		UE_LOG(LogMNA, Warning, TEXT("[MNA_Session] JoinSessionWithPassword rejected locally: Password is required."));
		OnJoinSessionCompleteEvent.Broadcast(false);
		return;
	}

	PendingJoinPassword = TrimmedPwd;

	// If a stale local NAME_GameSession still exists, destroy it asynchronously first to avoid SessionAlreadyExists
	if (SessionInterface->GetNamedSession(NAME_GameSession) != nullptr)
	{
		bRecreateSessionAfterDestroy = false;
		bJoinSessionAfterDestroy = true;
		PendingJoinResultIndex = ResultIndex;
		DestroySession();
		return;
	}

	JoinSessionInternal(ResultIndex);
}

void UMNA_SessionSubsystem::JoinSessionInternal(int32 ResultIndex)
{
	IOnlineSessionPtr SessionInterface = GetSessionInterface();
	if (!SessionInterface.IsValid() || !LastSessionSearch.IsValid() || !LastSessionSearch->SearchResults.IsValidIndex(ResultIndex))
	{
		PendingJoinPassword.Reset();
		OnJoinSessionCompleteEvent.Broadcast(false);
		return;
	}

	const FOnlineSessionSearchResult& SearchResult = LastSessionSearch->SearchResults[ResultIndex];

	if (JoinSessionsCompleteHandle.IsValid())
	{
		SessionInterface->ClearOnJoinSessionCompleteDelegate_Handle(JoinSessionsCompleteHandle);
		JoinSessionsCompleteHandle.Reset();
	}
	JoinSessionsCompleteHandle = SessionInterface->AddOnJoinSessionCompleteDelegate_Handle(
		FOnJoinSessionCompleteDelegate::CreateUObject(this, &ThisClass::HandleJoinSessionComplete));

	bool bStarted = false;
	const ULocalPlayer* LocalPlayer = GetWorld() ? GetWorld()->GetFirstLocalPlayerFromController() : nullptr;
	if (LocalPlayer && LocalPlayer->GetPreferredUniqueNetId().IsValid())
	{
		bStarted = SessionInterface->JoinSession(*LocalPlayer->GetPreferredUniqueNetId(), NAME_GameSession, SearchResult);
	}
	else
	{
		bStarted = SessionInterface->JoinSession(0, NAME_GameSession, SearchResult);
	}

	if (!bStarted)
	{
		SessionInterface->ClearOnJoinSessionCompleteDelegate_Handle(JoinSessionsCompleteHandle);
		JoinSessionsCompleteHandle.Reset();
		PendingJoinPassword.Reset();
		UE_LOG(LogMNA, Error, TEXT("[MNA_Session] JoinSession call returned false immediately."));
		OnJoinSessionCompleteEvent.Broadcast(false);
	}
}

void UMNA_SessionSubsystem::DestroySession()
{
	IOnlineSessionPtr SessionInterface = GetSessionInterface();
	if (!SessionInterface.IsValid())
	{
		const bool bWasRecreate = bRecreateSessionAfterDestroy;
		const bool bWasJoin = bJoinSessionAfterDestroy;
		bRecreateSessionAfterDestroy = false;
		bJoinSessionAfterDestroy = false;
		PendingJoinResultIndex = INDEX_NONE;
		PendingJoinPassword.Reset();
		OnDestroySessionCompleteEvent.Broadcast(false);
		if (bWasRecreate) OnCreateSessionCompleteEvent.Broadcast(false);
		if (bWasJoin) OnJoinSessionCompleteEvent.Broadcast(false);
		return;
	}

	if (DestroySessionCompleteHandle.IsValid())
	{
		SessionInterface->ClearOnDestroySessionCompleteDelegate_Handle(DestroySessionCompleteHandle);
		DestroySessionCompleteHandle.Reset();
	}
	DestroySessionCompleteHandle = SessionInterface->AddOnDestroySessionCompleteDelegate_Handle(
		FOnDestroySessionCompleteDelegate::CreateUObject(this, &ThisClass::HandleDestroySessionComplete));

	if (!SessionInterface->DestroySession(NAME_GameSession))
	{
		SessionInterface->ClearOnDestroySessionCompleteDelegate_Handle(DestroySessionCompleteHandle);
		DestroySessionCompleteHandle.Reset();
		const bool bWasRecreate = bRecreateSessionAfterDestroy;
		const bool bWasJoin = bJoinSessionAfterDestroy;
		bRecreateSessionAfterDestroy = false;
		bJoinSessionAfterDestroy = false;
		PendingJoinResultIndex = INDEX_NONE;
		PendingJoinPassword.Reset();
		UE_LOG(LogMNA, Error, TEXT("[MNA_Session] DestroySession call returned false immediately."));
		OnDestroySessionCompleteEvent.Broadcast(false);
		if (bWasRecreate) OnCreateSessionCompleteEvent.Broadcast(false);
		if (bWasJoin) OnJoinSessionCompleteEvent.Broadcast(false);
	}
}

void UMNA_SessionSubsystem::BeginMatchLockRoster(const TArray<FString>& InitialAllowedIds)
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableMatchRosterLock) return;

	bIsMatchInProgress = true;
	AllowedMatchPlayers.Empty();
	for (const FString& Id : InitialAllowedIds)
	{
		const FString Trimmed = Id.TrimStartAndEnd();
		if (!Trimmed.IsEmpty())
		{
			AllowedMatchPlayers.Add(Trimmed);
		}
	}
	SyncActiveSessionSettingsToOSS();
	UE_LOG(LogMNA, Log, TEXT("[MNA_Session] Roster locked with %d allowed identity keys."), AllowedMatchPlayers.Num());
}

void UMNA_SessionSubsystem::RegisterLobbyMember(const FString& PlayerId)
{
	const FString Trimmed = PlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return;
	LobbyRegisteredMembers.Add(Trimmed);
	if (bIsMatchInProgress && !BannedSessionPlayers.Contains(Trimmed))
	{
		AllowedMatchPlayers.Add(Trimmed);
	}
}

void UMNA_SessionSubsystem::UnregisterLobbyMember(const FString& PlayerId)
{
	const FString Trimmed = PlayerId.TrimStartAndEnd();
	if (!Trimmed.IsEmpty())
	{
		LobbyRegisteredMembers.Remove(Trimmed);
	}
}

void UMNA_SessionSubsystem::EndMatchUnlockRoster()
{
	bIsMatchInProgress = false;
	AllowedMatchPlayers.Empty();
	LobbyRegisteredMembers.Empty();
	BannedSessionPlayers.Empty();
	PlayerLastKnownNicknames.Empty();
	SyncActiveSessionSettingsToOSS();
	UE_LOG(LogMNA, Log, TEXT("[MNA_Session] Roster unlocked and cleared."));
}

FString UMNA_SessionSubsystem::IssueReconnectToken_Authority(const FString& StablePlayerId)
{
	const FString TrimmedId = StablePlayerId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return FString();

	const FString RawToken = MNA_SessionKeys::GenerateCsprngHex256();
	FMNA_IssuedTokenDigest Record;
	Record.Salt = MNA_SessionKeys::GenerateCsprngHex256();
	Record.Digest = MNA_SessionKeys::ComputeSaltedBlake3Hex(Record.Salt, RawToken);
	IssuedReconnectTokens.Add(TrimmedId, MoveTemp(Record));
	return RawToken;
}

bool UMNA_SessionSubsystem::VerifyReconnectToken_Authority(const FString& StablePlayerId, const FString& ProvidedToken) const
{
	const FString TrimmedId = StablePlayerId.TrimStartAndEnd();
	const FString TrimmedToken = ProvidedToken.TrimStartAndEnd();
	if (TrimmedId.IsEmpty() || TrimmedToken.IsEmpty()) return false;

	const FMNA_IssuedTokenDigest* StoredRecord = IssuedReconnectTokens.Find(TrimmedId);
	if (!StoredRecord || StoredRecord->Digest.IsEmpty()) return false;

	const FString CandidateDigest = MNA_SessionKeys::ComputeSaltedBlake3Hex(StoredRecord->Salt, TrimmedToken);
	return MNA_SessionKeys::ConstantTimeEquals(StoredRecord->Digest, CandidateDigest);
}

void UMNA_SessionSubsystem::RevokeReconnectToken_Authority(const FString& StablePlayerId)
{
	const FString TrimmedId = StablePlayerId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return;
	IssuedReconnectTokens.Remove(TrimmedId);
}

void UMNA_SessionSubsystem::BanFromCurrentSession(const FString& StablePlayerId, const FString& BanReason, bool bKickConnectedPlayers)
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableSessionBanEnforcement) return;

	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return;

	BannedSessionPlayers.Add(Trimmed);
	LobbyRegisteredMembers.Remove(Trimmed);
	AllowedMatchPlayers.Remove(Trimmed);
	RevokeReconnectToken_Authority(Trimmed);

	const FString EffectiveReasonStr = BanReason.TrimStartAndEnd().IsEmpty()
		? TEXT("已被移出并封禁于当前房间")
		: BanReason.TrimStartAndEnd();

	UWorld* World = GetWorld();
	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World);
	if (LobbyState)
	{
		LobbyState->ExpireDisconnectedPlayerPawn_Authority(Trimmed, true);
	}

	if (World && World->GetNetMode() != NM_Client && Config.bEnableSessionSavePersistence && Config.bPersistHostBans)
	{
		if (UMNA_SaveGameSubsystem* SaveSub = UMNA_SaveGameSubsystem::Get(this))
		{
			if (!SaveSub->IsPlayerBanned(Trimmed))
			{
				FMNA_HostBanRecord BanRec;
				BanRec.StablePlayerId = Trimmed;
				const FString KnownNick = GetPlayerLastKnownNickname(Trimmed);
				BanRec.Nickname = KnownNick.IsEmpty() ? UMNA_IdentityLibrary::FormatShortStableId(Trimmed, 8) : KnownNick;
				BanRec.Reason = EffectiveReasonStr;
				BanRec.BannedByNickname = TEXT("SessionAuthority");
				BanRec.BanTimestampUtc = FDateTime::UtcNow().ToIso8601();
				SaveSub->AddOrUpdateHostBanRecord(BanRec, true);
			}
		}
	}

	if (!bKickConnectedPlayers || !World || World->GetNetMode() == NM_Client) return;

	if (AGameStateBase* GS = World->GetGameState())
	{
		const FText ReasonText = FText::FromString(EffectiveReasonStr);
		for (int32 i = GS->PlayerArray.Num() - 1; i >= 0; --i)
		{
			APlayerState* PS = GS->PlayerArray[i];
			if (!IsValid(PS)) continue;
			if (LobbyState && LobbyState->IsPlayerLobbyHost(PS)) continue;

			TArray<FString> Candidates;
			UMNA_IdentityLibrary::BuildPlayerStableIdCandidates(PS, Candidates);
			if (!Candidates.Contains(Trimmed)) continue;

			if (APlayerController* TargetPC = Cast<APlayerController>(PS->GetOwner()))
			{
				if (TargetPC->IsLocalController()) continue;
				if (UMNA_ChatControllerComponent* ChatCtrl = TargetPC->FindComponentByClass<UMNA_ChatControllerComponent>())
				{
					ChatCtrl->ClientNotifyKickedFromLobby(ReasonText);
				}
				if (AGameModeBase* GM = World->GetAuthGameMode())
				{
					if (GM->GameSession)
					{
						GM->GameSession->KickPlayer(TargetPC, ReasonText);
					}
				}
			}
			else
			{
				GS->RemovePlayerState(PS);
				PS->Destroy();
				if (LobbyState)
				{
					LobbyState->EvaluateReadyStateChange_Authority();
					LobbyState->NotifyLobbyRosterUpdated();
				}
			}
		}
	}
}

void UMNA_SessionSubsystem::UnbanFromCurrentSession(const FString& PlayerId)
{
	const FString Trimmed = PlayerId.TrimStartAndEnd();
	if (!Trimmed.IsEmpty())
	{
		BannedSessionPlayers.Remove(Trimmed);
	}
}

bool UMNA_SessionSubsystem::IsAllowedMatchPlayer(const FString& PlayerId) const
{
	const FString Trimmed = PlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;
	return AllowedMatchPlayers.Contains(Trimmed);
}

bool UMNA_SessionSubsystem::IsPlayerBannedFromSession(const FString& PlayerId) const
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableSessionBanEnforcement) return false;
	const FString Trimmed = PlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;
	return BannedSessionPlayers.Contains(Trimmed);
}

TArray<FString> UMNA_SessionSubsystem::GetBannedPlayers() const
{
	return BannedSessionPlayers.Array();
}

void UMNA_SessionSubsystem::RecordPlayerKnownNickname(const FString& StableId, const FString& Nickname)
{
	const FString TrimmedId = StableId.TrimStartAndEnd();
	const FString TrimmedNick = Nickname.TrimStartAndEnd();
	if (TrimmedId.IsEmpty() || TrimmedNick.IsEmpty()) return;
	PlayerLastKnownNicknames.Add(TrimmedId, TrimmedNick);
}

FString UMNA_SessionSubsystem::GetPlayerLastKnownNickname(const FString& StableId) const
{
	const FString TrimmedId = StableId.TrimStartAndEnd();
	if (const FString* Found = PlayerLastKnownNicknames.Find(TrimmedId))
	{
		return *Found;
	}
	return FString();
}

void UMNA_SessionSubsystem::ExportSessionSaveData(FMNA_SessionSaveData& OutSaveData) const
{
	OutSaveData = FMNA_SessionSaveData();
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableSessionSavePersistence) return;

	OutSaveData.SaveVersion = UMNA_SaveGame::CurrentSaveVersion;
	OutSaveData.RoomDisplayName = ActiveSessionParams.RoomName;
	OutSaveData.MaxLobbyPlayers = PendingMaxPlayers;
	OutSaveData.LobbyModeTag = ActiveSessionParams.ModeTag;
	OutSaveData.BannedPlayerIds = BannedSessionPlayers.Array();
	OutSaveData.PlayerLastKnownNicknames = PlayerLastKnownNicknames;

	TSet<FString> CombinedWhitelist = AllowedMatchPlayers;
	for (const FString& RegId : LobbyRegisteredMembers)
	{
		CombinedWhitelist.Add(RegId);
	}

	if (const UWorld* World = GetWorld())
	{
		if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World))
		{
			OutSaveData.HostStableId = LobbyState->GetHostStableId();
			if (!LobbyState->GetRoomDisplayName().IsEmpty())
			{
				OutSaveData.RoomDisplayName = LobbyState->GetRoomDisplayName();
			}
			if (LobbyState->GetLobbyModeTag().IsValid())
			{
				OutSaveData.LobbyModeTag = LobbyState->GetLobbyModeTag();
			}
		}

		if (const AGameStateBase* GS = World->GetGameState())
		{
			for (const APlayerState* PS : GS->PlayerArray)
			{
				if (!PS) continue;
				const FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
				if (!StableId.IsEmpty())
				{
					CombinedWhitelist.Add(StableId);
					OutSaveData.PlayerLastKnownNicknames.Add(StableId, PS->GetPlayerName());
				}
			}
		}
	}

	OutSaveData.AllowedMatchPlayerIds = CombinedWhitelist.Array();
}

void UMNA_SessionSubsystem::ImportSessionSaveData(const FMNA_SessionSaveData& InSaveData)
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableSessionSavePersistence) return;

	if (InSaveData.MaxLobbyPlayers > 0)
	{
		PendingMaxPlayers = InSaveData.MaxLobbyPlayers;
		ActiveSessionParams.MaxPlayers = InSaveData.MaxLobbyPlayers;
	}
	if (!InSaveData.RoomDisplayName.IsEmpty())
	{
		ActiveSessionParams.RoomName = InSaveData.RoomDisplayName;
	}
	if (InSaveData.LobbyModeTag.IsValid())
	{
		ActiveSessionParams.ModeTag = InSaveData.LobbyModeTag;
	}

	BannedSessionPlayers.Empty();
	for (const FString& BannedId : InSaveData.BannedPlayerIds)
	{
		const FString Trimmed = BannedId.TrimStartAndEnd();
		if (!Trimmed.IsEmpty()) BannedSessionPlayers.Add(Trimmed);
	}

	PlayerLastKnownNicknames.Empty();
	for (const TPair<FString, FString>& Pair : InSaveData.PlayerLastKnownNicknames)
	{
		RecordPlayerKnownNickname(Pair.Key, Pair.Value);
	}

	const FString SavedHostId = InSaveData.HostStableId.TrimStartAndEnd();
	if (!SavedHostId.IsEmpty())
	{
		if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(GetWorld()))
		{
			if (LobbyState->GetOwner() && LobbyState->GetOwner()->HasAuthority())
			{
				LobbyState->SetHostStableId_Authority(SavedHostId);
			}
		}
	}

	if (InSaveData.AllowedMatchPlayerIds.Num() > 0)
	{
		BeginMatchLockRoster(InSaveData.AllowedMatchPlayerIds);
	}
	else
	{
		bIsMatchInProgress = false;
		AllowedMatchPlayers.Empty();
	}

	SyncActiveSessionSettingsToOSS();
}

UMNA_SaveGame* UMNA_SessionSubsystem::CreateSessionSaveObject() const
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableSessionSavePersistence) return nullptr;
	UMNA_SaveGame* SaveObj = Cast<UMNA_SaveGame>(UGameplayStatics::CreateSaveGameObject(UMNA_SaveGame::StaticClass()));
	if (!SaveObj) return nullptr;
	ExportSessionSaveData(SaveObj->SessionData);
	return SaveObj;
}

bool UMNA_SessionSubsystem::ApplySessionSaveObject(const UMNA_SaveGame* SaveObject)
{
	if (!IsValid(SaveObject)) return false;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableSessionSavePersistence) return false;
	ImportSessionSaveData(SaveObject->SessionData);
	return true;
}

bool UMNA_SessionSubsystem::IsPreLoginAllowed(const FString& UniqueIdString, const FString& OptionsString) const
{
	FString DummyError;
	return EvaluatePreLogin(UniqueIdString, OptionsString, DummyError);
}

bool UMNA_SessionSubsystem::EvaluatePreLogin(const FString& UniqueIdString, const FString& OptionsString, FString& OutErrorMessage) const
{
	OutErrorMessage.Empty();
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const FString TrimmedUniqueId = UniqueIdString.TrimStartAndEnd();
	const FString UrlStableId = UGameplayStatics::ParseOption(OptionsString, TEXT("StableId")).TrimStartAndEnd();
	const FString UrlToken = UGameplayStatics::ParseOption(OptionsString, TEXT("MNAToken")).TrimStartAndEnd();
	const FString RawUrlPwd = UGameplayStatics::ParseOption(OptionsString, TEXT("MNAPwd"));

	// 1. Check Session Ban List
	if (Config.bEnableSessionBanEnforcement &&
		((!TrimmedUniqueId.IsEmpty() && BannedSessionPlayers.Contains(TrimmedUniqueId)) ||
		(!UrlStableId.IsEmpty() && BannedSessionPlayers.Contains(UrlStableId))))
	{
		OutErrorMessage = TEXT("您已被房主移出该房间。");
		return false;
	}

	// 2. Verify URL StableId exclusively against server-issued high-entropy reconnect tokens (never trust offline CRC32)
	const bool bHasVerifiedUrlStableId = !UrlStableId.IsEmpty() &&
		(!Config.bEnableReconnectTokenVerification || VerifyReconnectToken_Authority(UrlStableId, UrlToken));

	if (Config.bEnableReconnectTokenVerification && !UrlStableId.IsEmpty() && !bHasVerifiedUrlStableId)
	{
		OutErrorMessage = TEXT("持久身份令牌校验失败 (Invalid Identity Token)。");
		return false;
	}

	// 3. Check Password when not in an active locked match (URL-decode & constant-time salted BLAKE3 digest comparison)
	if (!bIsMatchInProgress && HasActivePassword())
	{
		const bool bIsAlreadyRegistered = (!TrimmedUniqueId.IsEmpty() && LobbyRegisteredMembers.Contains(TrimmedUniqueId)) ||
			(bHasVerifiedUrlStableId && LobbyRegisteredMembers.Contains(UrlStableId));
		if (!bIsAlreadyRegistered)
		{
			const FString DecodedPwd = MNA_SessionKeys::UrlDecodeUtf8(RawUrlPwd).TrimStartAndEnd();
			const FString CandidateDigest = DecodedPwd.IsEmpty()
				? FString()
				: MNA_SessionKeys::ComputeSaltedBlake3Hex(ActivePasswordSalt, DecodedPwd);
			if (CandidateDigest.IsEmpty() || !MNA_SessionKeys::ConstantTimeEquals(ActivePasswordDigest, CandidateDigest))
			{
				OutErrorMessage = TEXT("房间密码错误。");
				return false;
			}
		}
	}

	const UWorld* World = GetWorld();
	const UMNA_LobbyStateComponent* LobbyState = World ? UMNA_LobbyStateComponent::Get(World) : nullptr;

	// 4. Evaluate match roster lock & late-join spectator policy before enforcing active-player capacity
	bool bWillJoinAsLateJoinSpectator = false;
	if (bIsMatchInProgress && Config.bEnableMatchRosterLock)
	{
		const bool bIsWhitelisted =
			(!TrimmedUniqueId.IsEmpty() && AllowedMatchPlayers.Contains(TrimmedUniqueId)) ||
			(bHasVerifiedUrlStableId && AllowedMatchPlayers.Contains(UrlStableId));

		if (!bIsWhitelisted)
		{
			bool bAllowLateJoinSpectator = false;
			if (Config.bEnableSpectatorSystem)
			{
				if (LobbyState)
				{
					if (LobbyState->GetRoomBaseSettings().bRoomLocked)
					{
						bAllowLateJoinSpectator = false;
					}
					else
					{
						// Delegates to LobbyState which resolves bRoomBaseSettingsCustomized vs global Config cleanly
						bAllowLateJoinSpectator = LobbyState->ShouldHoldLateJoinerInSpectator(TEXT(""));
					}
				}
				else
				{
					bAllowLateJoinSpectator = Config.bHoldLateJoinersInSpectator;
				}
			}

			if (!bAllowLateJoinSpectator)
			{
				OutErrorMessage = TEXT("对局已开始，仅限开局前在场玩家断线重连。");
				return false;
			}
			bWillJoinAsLateJoinSpectator = true;
		}
	}

	// 5. Enforce room max player capacity (exempting players holding a preserved grace slot and late-join spectators)
	if (PendingMaxPlayers > 0 && !bWillJoinAsLateJoinSpectator && World)
	{
		const bool bHoldsGraceSlot = LobbyState &&
			((bHasVerifiedUrlStableId && LobbyState->HasPendingReconnectPawn(UrlStableId)) ||
			(!TrimmedUniqueId.IsEmpty() && LobbyState->HasPendingReconnectPawn(TrimmedUniqueId)));

		if (!bHoldsGraceSlot)
		{
			int32 OccupiedSlots = LobbyState ? LobbyState->GetDisconnectedPawnRecords().Num() : 0;
			if (const AGameStateBase* GS = World->GetGameState())
			{
				for (const APlayerState* PS : GS->PlayerArray)
				{
					if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->IsOnlyASpectator()) continue;
					const FString ExistingId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
					if ((!TrimmedUniqueId.IsEmpty() && ExistingId == TrimmedUniqueId) ||
						(bHasVerifiedUrlStableId && ExistingId == UrlStableId))
					{
						continue;
					}
					++OccupiedSlots;
				}
			}
			if (OccupiedSlots >= PendingMaxPlayers)
			{
				OutErrorMessage = TEXT("房间人数已满。");
				return false;
			}
		}
	}

	return true;
}

bool UMNA_SessionSubsystem::KickPlayerFromLobby(APlayerController* RequestingHostPC, const FString& TargetStableId, const FText& KickReason)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return false;
	if (!RequestingHostPC) return false;

	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World);
	const bool bHasHostPrivilege = LobbyState
		? LobbyState->HasControllerHostPrivilege(RequestingHostPC)
		: (RequestingHostPC->HasAuthority() && RequestingHostPC->IsLocalController());
	if (!bHasHostPrivilege) return false;

	const FString TrimmedTarget = TargetStableId.TrimStartAndEnd();
	if (TrimmedTarget.IsEmpty()) return false;

	const FString HostStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(RequestingHostPC->PlayerState);
	if (TrimmedTarget == HostStableId) return false;

	AGameStateBase* GS = World->GetGameState();
	if (!GS) return false;

	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS)) continue;
		const FString PlayerId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
		if (PlayerId != TrimmedTarget) continue;

		APlayerController* TargetPC = Cast<APlayerController>(PS->GetOwner());
		if (TargetPC && (TargetPC == RequestingHostPC || TargetPC->IsLocalController())) return false;

		// Copy UniqueIdStr BEFORE any ban/kick/destroy call to eliminate UAF on controllerless PlayerState
		const FString UniqueIdStr = PS->GetUniqueId().IsValid() ? PS->GetUniqueId()->ToString().TrimStartAndEnd() : FString();
		const FText EffectiveReason = KickReason.IsEmpty() ? FText::FromString(TEXT("已被房主移出大厅")) : KickReason;
		const FString ReasonStr = EffectiveReason.ToString();

		// Record ban keys without triggering duplicate kicks; perform a single disconnect pass below
		BanFromCurrentSession(TrimmedTarget, ReasonStr, false);
		if (!UniqueIdStr.IsEmpty() && UniqueIdStr != TrimmedTarget)
		{
			BanFromCurrentSession(UniqueIdStr, ReasonStr, false);
		}

		if (IsValid(TargetPC))
		{
			if (UMNA_ChatControllerComponent* ChatCtrl = TargetPC->FindComponentByClass<UMNA_ChatControllerComponent>())
			{
				ChatCtrl->ClientNotifyKickedFromLobby(EffectiveReason);
			}
			if (AGameModeBase* GM = World->GetAuthGameMode())
			{
				if (GM->GameSession)
				{
					GM->GameSession->KickPlayer(TargetPC, EffectiveReason);
				}
			}
		}
		else if (IsValid(PS) && !PS->IsActorBeingDestroyed())
		{
			GS->RemovePlayerState(PS);
			PS->Destroy();
			if (LobbyState)
			{
				LobbyState->EvaluateReadyStateChange_Authority();
				LobbyState->NotifyLobbyRosterUpdated();
			}
		}
		return true;
	}
	return false;
}

bool UMNA_SessionSubsystem::TransferLobbyHost(APlayerController* RequestingHostPC, const FString& NewHostStableId)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return false;

	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World);
	if (!LobbyState) return false;

	if (RequestingHostPC && !LobbyState->HasControllerHostPrivilege(RequestingHostPC)) return false;

	const FString TrimmedNewHost = NewHostStableId.TrimStartAndEnd();
	if (TrimmedNewHost.IsEmpty()) return false;

	AGameStateBase* GS = World->GetGameState();
	if (!GS) return false;

	APlayerState* TargetHostPS = nullptr;
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!PS) continue;
		if (UMNA_IdentityLibrary::ResolvePlayerStableId(PS) == TrimmedNewHost)
		{
			TargetHostPS = PS;
			break;
		}
	}
	if (!TargetHostPS) return false;

	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!PS) continue;
		if (UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS))
		{
			LobbyComp->SetIsHost_Authority(PS == TargetHostPS);
		}
	}

	LobbyState->SetHostStableId_Authority(TrimmedNewHost);
	if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(World))
	{
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("房间主持权限已移交至 [%s]。"), *TargetHostPS->GetPlayerName()),
			false);
	}
	return true;
}

void UMNA_SessionSubsystem::HandleCreateSessionComplete(FName SessionName, bool bWasSuccessful)
{
	if (SessionName != NAME_GameSession) return;

	if (IOnlineSessionPtr SessionInterface = GetSessionInterface())
	{
		SessionInterface->ClearOnCreateSessionCompleteDelegate_Handle(CreateSessionCompleteHandle);
		CreateSessionCompleteHandle.Reset();
	}

	OnCreateSessionCompleteEvent.Broadcast(bWasSuccessful);
	if (!bWasSuccessful) return;

	if (UWorld* World = GetWorld())
	{
		if (PendingTravelMapPath.IsEmpty())
		{
			UE_LOG(LogMNA, Warning, TEXT("[MNA_Session] Session created without PendingTravelMapPath; staying in current map."));
			return;
		}
		const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
		FString TravelURL = FString::Printf(TEXT("%s?listen?MaxPlayers=%d"), *PendingTravelMapPath, FMath::Max(1, PendingMaxPlayers));
		// Only append PlayGameModeClassPath when hosting a direct gameplay session (not pre-game Lobby map)
		if (!bPendingHostIsLobby && !Config.PlayGameModeClassPath.IsEmpty())
		{
			TravelURL += FString::Printf(TEXT("?game=%s"), *Config.PlayGameModeClassPath);
		}
		UE_LOG(LogMNA, Log, TEXT("[MNA_Session] Session created -> ServerTravel(%s) [IsLobby=%d]"), *TravelURL, bPendingHostIsLobby ? 1 : 0);
		World->ServerTravel(TravelURL, false);
	}
}

void UMNA_SessionSubsystem::HandleFindSessionsComplete(bool bWasSuccessful)
{
	if (IOnlineSessionPtr SessionInterface = GetSessionInterface())
	{
		SessionInterface->ClearOnFindSessionsCompleteDelegate_Handle(FindSessionsCompleteHandle);
		FindSessionsCompleteHandle.Reset();
	}

	const FGameplayTag LobbyModeRootTag = MNA_Tags::Lobby_Mode_Standard.GetTag().RequestDirectParent();

	TArray<FMNA_SessionSearchResult> OutResults;
	if (bWasSuccessful && LastSessionSearch.IsValid())
	{
		for (int32 i = 0; i < LastSessionSearch->SearchResults.Num(); ++i)
		{
			const FOnlineSessionSearchResult& Raw = LastSessionSearch->SearchResults[i];
			if (!Raw.IsValid()) continue;

			FMNA_SessionSearchResult Item;
			Item.ResultIndex = i;
			Item.HostName = Raw.Session.OwningUserName;
			Item.MaxPlayers = Raw.Session.SessionSettings.NumPublicConnections;
			Item.CurrentPlayers = FMath::Max(0, Item.MaxPlayers - Raw.Session.NumOpenPublicConnections);
			Item.PingInMs = Raw.PingInMs;

			FString CustomServerName;
			if (Raw.Session.SessionSettings.Get(MNA_SessionKeys::Key_ServerName, CustomServerName))
			{
				Item.SessionName = CustomServerName;
			}
			else
			{
				Item.SessionName = FString::Printf(TEXT("%s 的房间"), *Item.HostName);
			}

			FString CustomHostName;
			if (Raw.Session.SessionSettings.Get(MNA_SessionKeys::Key_HostName, CustomHostName) && !CustomHostName.IsEmpty())
			{
				Item.HostName = CustomHostName;
			}

			bool bSessionHasPwd = false;
			if (Raw.Session.SessionSettings.Get(MNA_SessionKeys::Key_HasPassword, bSessionHasPwd))
			{
				Item.bHasPassword = bSessionHasPwd;
			}
			else
			{
				FString HasPwdStr;
				if (Raw.Session.SessionSettings.Get(MNA_SessionKeys::Key_HasPassword, HasPwdStr))
				{
					Item.bHasPassword = HasPwdStr.Equals(TEXT("1")) || HasPwdStr.Equals(TEXT("true"), ESearchCase::IgnoreCase);
				}
			}

			FString ModeTagStr;
			if (Raw.Session.SessionSettings.Get(MNA_SessionKeys::Key_ModeTag, ModeTagStr) && !ModeTagStr.IsEmpty())
			{
				const FGameplayTag CandidateTag = FGameplayTag::RequestGameplayTag(FName(*ModeTagStr), false);
				if (CandidateTag.IsValid() && (!LobbyModeRootTag.IsValid() || CandidateTag.MatchesTag(LobbyModeRootTag)))
				{
					Item.ModeTag = CandidateTag;
				}
			}

			FString CustomMetaStr;
			if (Raw.Session.SessionSettings.Get(MNA_SessionKeys::Key_CustomMeta, CustomMetaStr) && !CustomMetaStr.IsEmpty())
			{
				MNA_SessionKeys::ParseCustomMetadata(CustomMetaStr, Item.CustomMetadata);
			}

			// Apply client-side filter if active
			if (bHasActiveSearchFilter)
			{
				if (ActiveSearchFilter.bExcludeFull && Item.CurrentPlayers >= Item.MaxPlayers) continue;
				if (ActiveSearchFilter.bExcludePasswordProtected && Item.bHasPassword) continue;
				if (ActiveSearchFilter.RequiredModeTag.IsValid() && Item.ModeTag != ActiveSearchFilter.RequiredModeTag) continue;
				if (!ActiveSearchFilter.Keyword.IsEmpty())
				{
					const bool bMatchName = Item.SessionName.Contains(ActiveSearchFilter.Keyword, ESearchCase::IgnoreCase);
					const bool bMatchHost = Item.HostName.Contains(ActiveSearchFilter.Keyword, ESearchCase::IgnoreCase);
					if (!bMatchName && !bMatchHost) continue;
				}
			}

			OutResults.Add(Item);
		}
	}

	CachedSearchResults = OutResults;
	OnFindSessionsCompleteEvent.Broadcast(OutResults, bWasSuccessful);
}

void UMNA_SessionSubsystem::HandleJoinSessionComplete(FName SessionName, EOnJoinSessionCompleteResult::Type Result)
{
	if (SessionName != NAME_GameSession) return;

	IOnlineSessionPtr SessionInterface = GetSessionInterface();
	if (SessionInterface.IsValid())
	{
		SessionInterface->ClearOnJoinSessionCompleteDelegate_Handle(JoinSessionsCompleteHandle);
		JoinSessionsCompleteHandle.Reset();
	}

	const FString JoinPasswordCopy = PendingJoinPassword;
	PendingJoinPassword.Reset();

	const bool bSuccess = (Result == EOnJoinSessionCompleteResult::Success);
	OnJoinSessionCompleteEvent.Broadcast(bSuccess);
	if (!bSuccess || !SessionInterface.IsValid()) return;

	FString ConnectString;
	if (SessionInterface->GetResolvedConnectString(SessionName, ConnectString))
	{
		if (APlayerController* PC = GetGameInstance() ? GetGameInstance()->GetFirstLocalPlayerController() : nullptr)
		{
			// Append persistent identity & server-issued reconnect token options if cached
			if (UMNA_DeveloperSettings::GetActiveConfig().bEnablePersistentIdentity)
			{
				if (const UMNA_IdentitySubsystem* IdentitySub = UMNA_IdentitySubsystem::Get(this))
				{
					ConnectString += IdentitySub->BuildConnectIdentityOptions();
				}
			}
			if (!JoinPasswordCopy.IsEmpty())
			{
				ConnectString += FString::Printf(TEXT("?MNAPwd=%s"), *MNA_SessionKeys::UrlEncodeUtf8(JoinPasswordCopy));
			}
			UE_LOG(LogMNA, Log, TEXT("[MNA_Session] JoinSession -> ClientTravel(%s)"), *MNA_SessionKeys::SanitizeConnectStringForLog(ConnectString));
			PC->ClientTravel(ConnectString, ETravelType::TRAVEL_Absolute);
		}
	}
}

void UMNA_SessionSubsystem::HandleDestroySessionComplete(FName SessionName, bool bWasSuccessful)
{
	if (SessionName != NAME_GameSession) return;

	if (IOnlineSessionPtr SessionInterface = GetSessionInterface())
	{
		SessionInterface->ClearOnDestroySessionCompleteDelegate_Handle(DestroySessionCompleteHandle);
		DestroySessionCompleteHandle.Reset();
	}

	const bool bShouldRecreate = bRecreateSessionAfterDestroy;
	const bool bShouldJoin = bJoinSessionAfterDestroy;
	const int32 DeferredJoinIndex = PendingJoinResultIndex;
	bRecreateSessionAfterDestroy = false;
	bJoinSessionAfterDestroy = false;
	PendingJoinResultIndex = INDEX_NONE;

	IssuedReconnectTokens.Empty();
	EndMatchUnlockRoster();
	OnDestroySessionCompleteEvent.Broadcast(bWasSuccessful);

	if (bShouldRecreate)
	{
		if (bWasSuccessful)
		{
			CreateSessionInternal(ActiveSessionParams, bPendingHostIsLobby);
		}
		else
		{
			UE_LOG(LogMNA, Error, TEXT("[MNA_Session] Aborting deferred session recreation because DestroySession failed."));
			OnCreateSessionCompleteEvent.Broadcast(false);
		}
	}
	else if (bShouldJoin)
	{
		if (bWasSuccessful)
		{
			JoinSessionInternal(DeferredJoinIndex);
		}
		else
		{
			PendingJoinPassword.Reset();
			UE_LOG(LogMNA, Error, TEXT("[MNA_Session] Aborting deferred session join because DestroySession failed."));
			OnJoinSessionCompleteEvent.Broadcast(false);
		}
	}
}
