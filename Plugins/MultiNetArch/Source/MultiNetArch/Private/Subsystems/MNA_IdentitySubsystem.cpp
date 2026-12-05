// Copyright Cooker Team. All Rights Reserved.

#include "Subsystems/MNA_IdentitySubsystem.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"

UMNA_IdentitySubsystem* UMNA_IdentitySubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	if (const UGameInstance* DirectGI = Cast<UGameInstance>(WorldContextObject))
	{
		return DirectGI->GetSubsystem<UMNA_IdentitySubsystem>();
	}
	const UWorld* World = WorldContextObject->GetWorld();
	if (!World || !World->GetGameInstance()) return nullptr;
	return World->GetGameInstance()->GetSubsystem<UMNA_IdentitySubsystem>();
}

void UMNA_IdentitySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	int32 CmdInstanceIdx = INDEX_NONE;
	if (FParse::Value(FCommandLine::Get(), TEXT("MNAInstanceId="), CmdInstanceIdx) && CmdInstanceIdx >= 0)
	{
		ExplicitInstanceIndex = CmdInstanceIdx;
	}
}

void UMNA_IdentitySubsystem::Deinitialize()
{
	CachedServerReconnectTokens.Empty();
	CachedInstanceNicknameOverride.Reset();
	Super::Deinitialize();
}

void UMNA_IdentitySubsystem::SetExplicitInstanceIndex(int32 InInstanceIndex)
{
	ExplicitInstanceIndex = InInstanceIndex;
}

int32 UMNA_IdentitySubsystem::ResolveActiveInstanceIndex() const
{
	if (ExplicitInstanceIndex != INDEX_NONE) return FMath::Max(0, ExplicitInstanceIndex);

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnablePersistentIdentity || !Config.bEnablePIEInstanceIdentityIsolation) return 0;

	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const FWorldContext* WorldContext = GI->GetWorldContext())
		{
			if (WorldContext->WorldType == EWorldType::PIE && WorldContext->PIEInstance >= 0)
			{
				// Allocate a dedicated non-overlapping range for Dedicated Server PIE instances
				// so Client 1 (PIEInstance == 1 -> shifted to 0) never collides with the Dedicated Server.
				if (WorldContext->RunAsDedicated) return 1000 + WorldContext->PIEInstance;

				bool bHasDedicatedServerAtZero = false;
				if (GEngine)
				{
					for (const FWorldContext& OtherCtx : GEngine->GetWorldContexts())
					{
						if (OtherCtx.WorldType == EWorldType::PIE && OtherCtx.PIEInstance == 0 && OtherCtx.RunAsDedicated)
						{
							bHasDedicatedServerAtZero = true;
							break;
						}
					}
				}
				return bHasDedicatedServerAtZero ? FMath::Max(0, WorldContext->PIEInstance - 1) : WorldContext->PIEInstance;
			}
		}
	}
	return 0;
}

FString UMNA_IdentitySubsystem::GetContextualLocalPermanentGuid() const
{
	const FString BaseGuid = UMNA_IdentityLibrary::GetOrCreateLocalClientPermanentGuid();
	const int32 InstanceIdx = ResolveActiveInstanceIndex();
	return InstanceIdx > 0 ? UMNA_IdentityLibrary::DeriveInstanceGuid(BaseGuid, InstanceIdx) : BaseGuid;
}

FString UMNA_IdentitySubsystem::GetContextualLocalNickname() const
{
	if (!CachedInstanceNicknameOverride.IsEmpty()) return CachedInstanceNicknameOverride;

	const FString BaseNick = UMNA_IdentityLibrary::GetLocalClientNickname();
	const int32 InstanceIdx = ResolveActiveInstanceIndex();
	if (InstanceIdx > 0)
	{
		return UMNA_IdentityLibrary::SanitizePlayerNickname(FString::Printf(TEXT("%s_%d"), *BaseNick, InstanceIdx));
	}
	return BaseNick;
}

void UMNA_IdentitySubsystem::SetContextualLocalNickname(const FString& InNickname)
{
	const FString Sanitized = UMNA_IdentityLibrary::SanitizePlayerNickname(InNickname);
	if (Sanitized.IsEmpty()) return;

	CachedInstanceNicknameOverride = Sanitized;
	if (ResolveActiveInstanceIndex() == 0)
	{
		UMNA_IdentityLibrary::SetLocalClientNickname(Sanitized);
	}
}

void UMNA_IdentitySubsystem::CacheServerReconnectToken(const FString& StablePlayerId, const FString& ReconnectToken)
{
	const FString TrimmedId = StablePlayerId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return;

	const FString TrimmedToken = ReconnectToken.TrimStartAndEnd();
	if (TrimmedToken.IsEmpty())
	{
		CachedServerReconnectTokens.Remove(TrimmedId);
		return;
	}
	CachedServerReconnectTokens.Add(TrimmedId, TrimmedToken);
}

FString UMNA_IdentitySubsystem::GetCachedServerReconnectToken(const FString& StablePlayerId) const
{
	const FString TrimmedId = StablePlayerId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return FString();

	if (const FString* Found = CachedServerReconnectTokens.Find(TrimmedId))
	{
		return *Found;
	}
	return FString();
}

void UMNA_IdentitySubsystem::ClearCachedServerReconnectToken()
{
	CachedServerReconnectTokens.Empty();
}

FString UMNA_IdentitySubsystem::BuildConnectIdentityOptions() const
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnablePersistentIdentity) return FString();

	const FString StableId = GetContextualLocalPermanentGuid();
	if (StableId.IsEmpty()) return FString();

	if (!Config.bEnableReconnectTokenVerification) return FString::Printf(TEXT("?StableId=%s"), *StableId);

	const FString ServerToken = GetCachedServerReconnectToken(StableId);
	if (!ServerToken.IsEmpty())
	{
		return FString::Printf(TEXT("?StableId=%s?MNAToken=%s"), *StableId, *ServerToken);
	}

	// No server-issued reconnect token cached yet (first-time join): do not attach an unauthenticated ?StableId=
	return FString();
}

FString UMNA_IdentitySubsystem::ComputeIdentityToken(const FString& StableId)
{
	const FString Trimmed = StableId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return FString();
	const FString Salted = FString::Printf(TEXT("MNA_AuthSalt_v1_%s"), *Trimmed);
	const uint32 HashValue = FCrc::StrCrc32(*Salted);
	return FString::Printf(TEXT("%08X"), HashValue);
}

bool UMNA_IdentitySubsystem::VerifyIdentityToken(const FString& StableId, const FString& Token)
{
	if (StableId.IsEmpty()) return false;
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableReconnectTokenVerification) return true;
	if (Token.IsEmpty()) return false;
	const FString Expected = ComputeIdentityToken(StableId);
	return Expected.Equals(Token.TrimStartAndEnd(), ESearchCase::IgnoreCase);
}
