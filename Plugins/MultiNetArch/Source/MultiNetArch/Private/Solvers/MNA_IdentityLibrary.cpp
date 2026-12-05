// Copyright Cooker Team. All Rights Reserved.

#include "Solvers/MNA_IdentityLibrary.h"
#include "MultiNetArch.h"
#include "Moderation/MNA_ChatModerationLibrary.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Subsystems/MNA_IdentitySubsystem.h"
#include "Ports/MNA_PlayerIdentityInterface.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Guid.h"
#include "Misc/Crc.h"
#include "UObject/UnrealType.h"

namespace MNA_IdentityInternal
{
	static const TCHAR* IdentitySection = TEXT("MultiNetArch.Identity");
	static const TCHAR* LegacyCookerSection = TEXT("CookerIdentity");
	static const TCHAR* GuidKey = TEXT("ClientPermanentGuid");
	static const TCHAR* NicknameKey = TEXT("ClientNickname");

	static bool TryNormalizePermanentGuid(const FString& RawCandidate, FString& OutNormalizedGuid)
	{
		OutNormalizedGuid.Reset();
		const FString Trimmed = RawCandidate.TrimStartAndEnd();
		if (UMNA_IdentityLibrary::IsValidHexGuid32(Trimmed))
		{
			OutNormalizedGuid = Trimmed.ToUpper();
			return true;
		}
		if (Trimmed.Len() == 36)
		{
			FGuid ParsedGuid;
			if (FGuid::Parse(Trimmed, ParsedGuid))
			{
				OutNormalizedGuid = ParsedGuid.ToString(EGuidFormats::Digits);
				return true;
			}
		}
		return false;
	}

	static bool IsWindowsReservedFilename(const FString& Name)
	{
		if (Name.IsEmpty()) return false;
		const FString Upper = Name.ToUpper();
		if (Upper == TEXT("CON") || Upper == TEXT("PRN") || Upper == TEXT("AUX") || Upper == TEXT("NUL")) return true;
		if (Upper.Len() == 4 && (Upper.StartsWith(TEXT("COM")) || Upper.StartsWith(TEXT("LPT"))))
		{
			const TCHAR Digit = Upper[3];
			if (Digit >= TEXT('1') && Digit <= TEXT('9')) return true;
		}
		return false;
	}

	static FString FilterSaveSlotChars(const FString& Input)
	{
		FString Filtered;
		Filtered.Reserve(FMath::Min(128, Input.Len()));
		for (TCHAR Ch : Input)
		{
			if (Filtered.Len() >= 128) break;
			const bool bAllowed =
				(Ch >= TEXT('A') && Ch <= TEXT('Z')) ||
				(Ch >= TEXT('a') && Ch <= TEXT('z')) ||
				(Ch >= TEXT('0') && Ch <= TEXT('9')) ||
				Ch == TEXT('_') ||
				Ch == TEXT('-');
			if (bAllowed)
			{
				Filtered.AppendChar(Ch);
			}
		}
		return Filtered;
	}
}

FString UMNA_IdentityLibrary::ResolvePlayerStableId(const APlayerState* PlayerState)
{
	TArray<FString> Candidates;
	BuildPlayerStableIdCandidates(PlayerState, Candidates);
	return Candidates.Num() > 0 ? Candidates[0] : FString();
}

FString UMNA_IdentityLibrary::ResolvePlayerStableId(const AController* Controller)
{
	TArray<FString> Candidates;
	BuildPlayerStableIdCandidates(Controller, Candidates);
	return Candidates.Num() > 0 ? Candidates[0] : FString();
}

FName UMNA_IdentityLibrary::ResolvePlayerStableIdName(const APlayerState* PlayerState)
{
	const FString Str = ResolvePlayerStableId(PlayerState);
	return Str.IsEmpty() ? NAME_None : FName(*Str);
}

FName UMNA_IdentityLibrary::ResolvePlayerStableIdName(const AController* Controller)
{
	const FString Str = ResolvePlayerStableId(Controller);
	return Str.IsEmpty() ? NAME_None : FName(*Str);
}

void UMNA_IdentityLibrary::BuildPlayerStableIdCandidates(const APlayerState* PlayerState, TArray<FString>& OutCandidates)
{
	OutCandidates.Reset();
	if (!IsValid(PlayerState)) return;

	auto AddCandidate = [&OutCandidates](const FString& InCandidate)
	{
		const FString Trimmed = InCandidate.TrimStartAndEnd();
		if (!Trimmed.IsEmpty())
		{
			OutCandidates.AddUnique(Trimmed);
		}
	};

	// 1. Replicated UMNA_PlayerIdentityComponent on PlayerState
	if (const UMNA_PlayerIdentityComponent* IdentityComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PlayerState))
	{
		AddCandidate(IdentityComp->GetStablePlayerId());
	}

	// 2. Optional IMNA_PlayerIdentityInterface
	if (const IMNA_PlayerIdentityInterface* IdentityInterface = Cast<IMNA_PlayerIdentityInterface>(PlayerState))
	{
		AddCandidate(IdentityInterface->GetMNAStablePlayerId());
	}

	// 3. Engine UniqueNetId
	const FUniqueNetIdRepl& UniqueId = PlayerState->GetUniqueId();
	if (UniqueId.IsValid())
	{
		AddCandidate(UniqueId->ToString());
	}

	// 4. Fallback PlayerName
	AddCandidate(PlayerState->GetPlayerName());
}

void UMNA_IdentityLibrary::BuildPlayerStableIdCandidates(const AController* Controller, TArray<FString>& OutCandidates)
{
	OutCandidates.Reset();
	if (!IsValid(Controller)) return;

	if (Controller->PlayerState)
	{
		BuildPlayerStableIdCandidates(Controller->PlayerState, OutCandidates);
	}

	if (UMNA_DeveloperSettings::GetActiveConfig().bEnablePersistentIdentity)
	{
		if (const APlayerController* PC = Cast<APlayerController>(Controller))
		{
			if (PC->IsLocalController())
			{
				const FString LocalGuid = GetOrCreateContextualClientPermanentGuid(PC);
				if (!LocalGuid.IsEmpty())
				{
					OutCandidates.AddUnique(LocalGuid);
				}
			}
		}
	}

	const FString CtrlName = Controller->GetName();
	if (!CtrlName.IsEmpty())
	{
		OutCandidates.AddUnique(CtrlName);
	}
}

void UMNA_IdentityLibrary::BuildPlayerStableIdNameCandidates(const APlayerState* PlayerState, TArray<FName>& OutCandidates)
{
	OutCandidates.Reset();
	TArray<FString> StrCandidates;
	BuildPlayerStableIdCandidates(PlayerState, StrCandidates);
	for (const FString& Str : StrCandidates)
	{
		if (!Str.IsEmpty())
		{
			OutCandidates.AddUnique(FName(*Str));
		}
	}
}

void UMNA_IdentityLibrary::BuildPlayerStableIdNameCandidates(const AController* Controller, TArray<FName>& OutCandidates)
{
	OutCandidates.Reset();
	TArray<FString> StrCandidates;
	BuildPlayerStableIdCandidates(Controller, StrCandidates);
	for (const FString& Str : StrCandidates)
	{
		if (!Str.IsEmpty())
		{
			OutCandidates.AddUnique(FName(*Str));
		}
	}
}

FString UMNA_IdentityLibrary::GetOrCreateLocalClientPermanentGuid()
{
	FString NormalizedGuid;
	if (GConfig)
	{
		FString SavedGuidStr;
		GConfig->GetString(MNA_IdentityInternal::IdentitySection, MNA_IdentityInternal::GuidKey, SavedGuidStr, GGameUserSettingsIni);
		SavedGuidStr.TrimStartAndEndInline();

		if (!SavedGuidStr.IsEmpty())
		{
			if (MNA_IdentityInternal::TryNormalizePermanentGuid(SavedGuidStr, NormalizedGuid))
			{
				if (NormalizedGuid != SavedGuidStr)
				{
					GConfig->SetString(MNA_IdentityInternal::IdentitySection, MNA_IdentityInternal::GuidKey, *NormalizedGuid, GGameUserSettingsIni);
					GConfig->Flush(false, GGameUserSettingsIni);
				}
			}
			else
			{
				UE_LOG(LogMNA, Warning, TEXT("[MNA_Identity] Invalid ClientPermanentGuid in INI rejected; regenerating a valid 32-hex GUID."));
			}
		}

		// Read-only backwards-compatible migration from legacy [CookerIdentity] (never dual-writes back)
		if (NormalizedGuid.IsEmpty())
		{
			FString LegacyGuidStr;
			GConfig->GetString(MNA_IdentityInternal::LegacyCookerSection, MNA_IdentityInternal::GuidKey, LegacyGuidStr, GGameUserSettingsIni);
			if (MNA_IdentityInternal::TryNormalizePermanentGuid(LegacyGuidStr, NormalizedGuid))
			{
				GConfig->SetString(MNA_IdentityInternal::IdentitySection, MNA_IdentityInternal::GuidKey, *NormalizedGuid, GGameUserSettingsIni);
				GConfig->Flush(false, GGameUserSettingsIni);
			}
		}
	}

	if (NormalizedGuid.IsEmpty())
	{
		NormalizedGuid = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		if (GConfig)
		{
			GConfig->SetString(MNA_IdentityInternal::IdentitySection, MNA_IdentityInternal::GuidKey, *NormalizedGuid, GGameUserSettingsIni);
			GConfig->Flush(false, GGameUserSettingsIni);
		}
	}

	return NormalizedGuid;
}

FString UMNA_IdentityLibrary::GetOrCreateContextualClientPermanentGuid(const UObject* WorldContextObject)
{
	if (const UMNA_IdentitySubsystem* IdentitySub = UMNA_IdentitySubsystem::Get(WorldContextObject))
	{
		return IdentitySub->GetContextualLocalPermanentGuid();
	}
	return GetOrCreateLocalClientPermanentGuid();
}

FString UMNA_IdentityLibrary::DeriveInstanceGuid(const FString& BaseGuid, int32 InstanceIndex)
{
	const FString Trimmed = BaseGuid.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || InstanceIndex <= 0) return Trimmed;

	const uint32 HashA = FCrc::StrCrc32(*FString::Printf(TEXT("%s_InstA_%d"), *Trimmed, InstanceIndex));
	const uint32 HashB = FCrc::StrCrc32(*FString::Printf(TEXT("%s_InstB_%d"), *Trimmed, InstanceIndex));
	const uint32 HashC = FCrc::StrCrc32(*FString::Printf(TEXT("%s_InstC_%d"), *Trimmed, InstanceIndex));
	const uint32 HashD = FCrc::StrCrc32(*FString::Printf(TEXT("%s_InstD_%d"), *Trimmed, InstanceIndex));
	const FGuid DerivedGuid(HashA, HashB, HashC, HashD);
	return DerivedGuid.ToString(EGuidFormats::Digits);
}

FString UMNA_IdentityLibrary::GetLocalClientNickname()
{
	FString Nickname;
	if (GConfig)
	{
		GConfig->GetString(MNA_IdentityInternal::IdentitySection, MNA_IdentityInternal::NicknameKey, Nickname, GGameUserSettingsIni);
		Nickname = SanitizePlayerNickname(Nickname);

		if (Nickname.IsEmpty())
		{
			GConfig->GetString(MNA_IdentityInternal::LegacyCookerSection, MNA_IdentityInternal::NicknameKey, Nickname, GGameUserSettingsIni);
			Nickname = SanitizePlayerNickname(Nickname);
			if (!Nickname.IsEmpty())
			{
				GConfig->SetString(MNA_IdentityInternal::IdentitySection, MNA_IdentityInternal::NicknameKey, *Nickname, GGameUserSettingsIni);
				GConfig->Flush(false, GGameUserSettingsIni);
			}
		}
	}

	if (Nickname.IsEmpty())
	{
		const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
		const FString Prefix = Config.DefaultNicknamePrefix.IsEmpty() ? TEXT("Player_") : Config.DefaultNicknamePrefix;
		const FString PermGuid = GetOrCreateLocalClientPermanentGuid();
		Nickname = SanitizePlayerNickname(FString::Printf(TEXT("%s%s"), *Prefix, *PermGuid.Left(4)));
		if (Nickname.IsEmpty())
		{
			Nickname = FString::Printf(TEXT("Player_%s"), *PermGuid.Left(4));
		}
		SetLocalClientNickname(Nickname);
	}

	return Nickname;
}

FString UMNA_IdentityLibrary::GetContextualClientNickname(const UObject* WorldContextObject)
{
	if (const UMNA_IdentitySubsystem* IdentitySub = UMNA_IdentitySubsystem::Get(WorldContextObject))
	{
		return IdentitySub->GetContextualLocalNickname();
	}
	return GetLocalClientNickname();
}

void UMNA_IdentityLibrary::SetLocalClientNickname(const FString& InNickname)
{
	const FString Trimmed = SanitizePlayerNickname(InNickname);
	if (Trimmed.IsEmpty()) return;

	if (GConfig)
	{
		GConfig->SetString(MNA_IdentityInternal::IdentitySection, MNA_IdentityInternal::NicknameKey, *Trimmed, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

FString UMNA_IdentityLibrary::SanitizePlayerNickname(const FString& RawNickname)
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableNicknameSanitization) return RawNickname.TrimStartAndEnd();

	FString Cleaned;
	Cleaned.Reserve(RawNickname.Len());
	for (TCHAR Ch : RawNickname)
	{
		if (FChar::IsControl(Ch) || Ch == TEXT('\r') || Ch == TEXT('\n') || Ch == TEXT('?') || Ch == TEXT('&') || Ch == TEXT('=')) continue;
		Cleaned.AppendChar(Ch);
	}
	Cleaned.TrimStartAndEndInline();

	const int32 MaxLen = FMath::Max(3, Config.MaxNicknameLength);
	if (Config.bApplyModerationToNicknames)
	{
		Cleaned = UMNA_ChatModerationLibrary::SanitizeNicknameForDisplay(Cleaned);
	}
	if (Cleaned.Len() > MaxLen)
	{
		Cleaned = TruncateUtf16Safe(Cleaned, MaxLen);
		Cleaned.TrimEndInline();
	}
	return Cleaned;
}

FString UMNA_IdentityLibrary::TruncateUtf16Safe(const FString& InText, int32 MaxCodeUnits)
{
	if (MaxCodeUnits <= 0 || InText.IsEmpty()) return FString();
	if (InText.Len() <= MaxCodeUnits) return InText;

	int32 CutLen = MaxCodeUnits;
	const uint16 TrailingUnit = static_cast<uint16>(InText[CutLen - 1]);
	if (TrailingUnit >= 0xD800u && TrailingUnit <= 0xDBFFu)
	{
		--CutLen;
	}
	return CutLen > 0 ? InText.Left(CutLen) : FString();
}

FString UMNA_IdentityLibrary::FormatShortStableId(const FString& InStableId, int32 PrefixLength)
{
	const FString Trimmed = InStableId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return FString();

	const int32 SafeLen = FMath::Max(1, PrefixLength);
	if (Trimmed.Len() <= SafeLen) return Trimmed;
	return TruncateUtf16Safe(Trimmed, SafeLen);
}

void UMNA_IdentityLibrary::EnableControllerFullTickWhenPaused(APlayerController* PC, bool bEnable)
{
	if (!IsValid(PC)) return;

	static FBoolProperty* FullTickProp = FindFProperty<FBoolProperty>(APlayerController::StaticClass(), TEXT("bShouldPerformFullTickWhenPaused"));
	if (FullTickProp)
	{
		FullTickProp->SetPropertyValue_InContainer(PC, bEnable);
	}
	if (bEnable)
	{
		PC->PrimaryActorTick.bTickEvenWhenPaused = true;
	}
}

FString UMNA_IdentityLibrary::SanitizeSaveSlotName(const FString& RawSlotName, const FString& FallbackSlotName)
{
	const FString SanitizedFallback = MNA_IdentityInternal::FilterSaveSlotChars(FallbackSlotName.TrimStartAndEnd());
	const FString TrimmedRaw = RawSlotName.TrimStartAndEnd();
	if (TrimmedRaw.IsEmpty()) return SanitizedFallback;

	// Explicitly reject path traversal / drive / directory separator patterns instead of stripping into a colliding name
	if (TrimmedRaw.Contains(TEXT("..")) ||
		TrimmedRaw.Contains(TEXT("/")) ||
		TrimmedRaw.Contains(TEXT("\\")) ||
		TrimmedRaw.Contains(TEXT(":")))
	{
		return SanitizedFallback;
	}

	const FString Filtered = MNA_IdentityInternal::FilterSaveSlotChars(TrimmedRaw);
	if (Filtered.IsEmpty() || MNA_IdentityInternal::IsWindowsReservedFilename(Filtered)) return SanitizedFallback;
	return Filtered;
}

bool UMNA_IdentityLibrary::IsValidHexGuid32(const FString& Candidate)
{
	if (Candidate.Len() != 32) return false;
	for (TCHAR Ch : Candidate)
	{
		const bool bIsHex =
			(Ch >= TEXT('0') && Ch <= TEXT('9')) ||
			(Ch >= TEXT('a') && Ch <= TEXT('f')) ||
			(Ch >= TEXT('A') && Ch <= TEXT('F'));
		if (!bIsHex) return false;
	}
	return true;
}
