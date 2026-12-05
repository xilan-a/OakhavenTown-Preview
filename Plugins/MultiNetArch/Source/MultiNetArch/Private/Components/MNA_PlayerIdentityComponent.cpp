// Copyright Cooker Team. All Rights Reserved.

#include "Components/MNA_PlayerIdentityComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Subsystems/MNA_IdentitySubsystem.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/GameStateBase.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

UMNA_PlayerIdentityComponent::UMNA_PlayerIdentityComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UMNA_PlayerIdentityComponent* UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(const AActor* Actor)
{
	if (!IsValid(Actor)) return nullptr;
	if (UMNA_PlayerIdentityComponent* DirectComp = Actor->FindComponentByClass<UMNA_PlayerIdentityComponent>()) return DirectComp;

	if (const AController* Controller = Cast<AController>(Actor))
	{
		if (Controller->PlayerState) return Controller->PlayerState->FindComponentByClass<UMNA_PlayerIdentityComponent>();
	}
	if (const APawn* Pawn = Cast<APawn>(Actor))
	{
		if (Pawn->GetPlayerState()) return Pawn->GetPlayerState()->FindComponentByClass<UMNA_PlayerIdentityComponent>();
	}
	return nullptr;
}

FMNA_PlayerIdentityData UMNA_PlayerIdentityComponent::GetIdentityData() const
{
	FMNA_PlayerIdentityData Data;
	Data.StablePlayerId = StablePlayerId;
	Data.VerifiedNickname = VerifiedNickname;
	Data.bIsVerified = bIdentityVerified;
	if (const APlayerState* PS = Cast<APlayerState>(GetOwner()))
	{
		const FUniqueNetIdRepl& UniqueId = PS->GetUniqueId();
		if (UniqueId.IsValid()) Data.PlatformUniqueNetId = UniqueId->ToString();

		const AController* OwningController = PS->GetOwningController();
		if (OwningController && OwningController->IsLocalController())
		{
			if (const UMNA_IdentitySubsystem* IdSub = UMNA_IdentitySubsystem::Get(this))
			{
				Data.InstanceIndex = IdSub->ResolveActiveInstanceIndex();
			}
		}
	}
	return Data;
}

void UMNA_PlayerIdentityComponent::SetStablePlayerId_Authority(const FString& InId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const FString TrimmedId = InId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty() || StablePlayerId == TrimmedId) return;

	// Once verified (via handshake or PreLogin token), StablePlayerId is permanently locked against overwrite
	if ((bIdentityVerified || bHasPreLoginVerifiedIdentity) && !StablePlayerId.IsEmpty()) return;

	const APlayerState* PS = Cast<APlayerState>(OwnerActor);
	const FString OldResolvedStableId = PS ? UMNA_IdentityLibrary::ResolvePlayerStableId(PS) : StablePlayerId;

	StablePlayerId = TrimmedId;
	OwnerActor->ForceNetUpdate();
	OnRep_StablePlayerId();

	const FString NewResolvedStableId = PS ? UMNA_IdentityLibrary::ResolvePlayerStableId(PS) : StablePlayerId;
	if (!OldResolvedStableId.IsEmpty() && !NewResolvedStableId.IsEmpty() && OldResolvedStableId != NewResolvedStableId)
	{
		if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
		{
			LobbyState->HandlePlayerIdentityUpdated_Authority(OldResolvedStableId, NewResolvedStableId);
		}
	}
}

void UMNA_PlayerIdentityComponent::SetPreLoginVerifiedIdentity_Authority(const FString& InVerifiedStableId)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	const FString TrimmedId = InVerifiedStableId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return;
	if (bHasPreLoginVerifiedIdentity && !StablePlayerId.IsEmpty()) return;

	const APlayerState* PS = Cast<APlayerState>(OwnerActor);
	const FString OldResolvedStableId = PS ? UMNA_IdentityLibrary::ResolvePlayerStableId(PS) : StablePlayerId;

	bHasPreLoginVerifiedIdentity = true;
	const bool bIdChanged = (StablePlayerId != TrimmedId);
	if (bIdChanged)
	{
		StablePlayerId = TrimmedId;
		OnRep_StablePlayerId();
	}

	const FString NewResolvedStableId = PS ? UMNA_IdentityLibrary::ResolvePlayerStableId(PS) : StablePlayerId;
	if (bIdChanged && !OldResolvedStableId.IsEmpty() && !NewResolvedStableId.IsEmpty() && OldResolvedStableId != NewResolvedStableId)
	{
		if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
		{
			LobbyState->HandlePlayerIdentityUpdated_Authority(OldResolvedStableId, NewResolvedStableId);
		}
	}

	OwnerActor->ForceNetUpdate();
}

void UMNA_PlayerIdentityComponent::ApplyClientIdentity_Authority(const FString& InClientGuid, const FString& InClientNickname)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return;

	APlayerState* PS = Cast<APlayerState>(OwnerActor);
	const FString OldResolvedStableId = PS ? UMNA_IdentityLibrary::ResolvePlayerStableId(PS) : StablePlayerId;
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const FString SanitizedGuid = InClientGuid.TrimStartAndEnd();

	const bool bHasValidOnlineId = PS && PS->GetUniqueId().IsValid() &&
		!PS->GetUniqueId().GetType().IsEqual(TEXT("NULL"), ENameCase::IgnoreCase);

	// One-time lock: once bIdentityVerified is true, StablePlayerId is permanently immutable.
	// When bHasValidOnlineId is true (Steam/EOS/etc.), NEVER accept client-supplied InClientGuid; always bind to platform UniqueNetId.
	if (!bIdentityVerified && !bHasPreLoginVerifiedIdentity)
	{
		if (bHasValidOnlineId)
		{
			const FString PlatformId = PS->GetUniqueId()->ToString().TrimStartAndEnd();
			if (!PlatformId.IsEmpty() && StablePlayerId != PlatformId)
			{
				StablePlayerId = PlatformId;
				OnRep_StablePlayerId();
			}
		}
		else if (Config.bEnablePersistentIdentity && !SanitizedGuid.IsEmpty())
		{
			if (StablePlayerId != SanitizedGuid)
			{
				StablePlayerId = SanitizedGuid;
				OnRep_StablePlayerId();
			}
		}
	}

	const FString SanitizedNick = UMNA_IdentityLibrary::SanitizePlayerNickname(InClientNickname);
	if (!SanitizedNick.IsEmpty() && (!bIdentityVerified || VerifiedNickname.IsEmpty()))
	{
		VerifiedNickname = SanitizedNick;
		if (PS) PS->SetPlayerName(SanitizedNick);
		OnRep_VerifiedNickname();
	}

	if (PS)
	{
		const FString NewResolvedStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
		if (!OldResolvedStableId.IsEmpty() && !NewResolvedStableId.IsEmpty() && OldResolvedStableId != NewResolvedStableId)
		{
			if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
			{
				LobbyState->HandlePlayerIdentityUpdated_Authority(OldResolvedStableId, NewResolvedStableId);
			}
		}
	}

	if (!bIdentityVerified)
	{
		bIdentityVerified = true;
		OnRep_IdentityVerified();
	}

	if (PS)
	{
		UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
		UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
		if (AController* OwningController = PS->GetOwningController())
		{
			const bool bIsDesignatedHost = (LobbyComp && LobbyComp->IsLobbyHost()) ||
				(OwningController->IsLocalController() && (!LobbyState || LobbyState->GetHostStableId().IsEmpty()));
			if (bIsDesignatedHost && !StablePlayerId.IsEmpty() && LobbyState)
			{
				LobbyState->SetHostStableId_Authority(StablePlayerId);
			}
		}
	}

	OwnerActor->ForceNetUpdate();
}

void UMNA_PlayerIdentityComponent::CopyPropertiesFrom_Authority(const UMNA_PlayerIdentityComponent* SourceComp)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->HasAuthority() || !SourceComp) return;

	if (!SourceComp->StablePlayerId.IsEmpty())
	{
		StablePlayerId = SourceComp->StablePlayerId;
		OnRep_StablePlayerId();
	}
	if (!SourceComp->VerifiedNickname.IsEmpty())
	{
		VerifiedNickname = SourceComp->VerifiedNickname;
		OnRep_VerifiedNickname();
	}
	bHasPreLoginVerifiedIdentity = SourceComp->bHasPreLoginVerifiedIdentity;
	if (bIdentityVerified != SourceComp->bIdentityVerified)
	{
		bIdentityVerified = SourceComp->bIdentityVerified;
		OnRep_IdentityVerified();
	}
	OwnerActor->ForceNetUpdate();
}

void UMNA_PlayerIdentityComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMNA_PlayerIdentityComponent, StablePlayerId);
	DOREPLIFETIME(UMNA_PlayerIdentityComponent, VerifiedNickname);
	DOREPLIFETIME(UMNA_PlayerIdentityComponent, bIdentityVerified);
	DOREPLIFETIME(UMNA_PlayerIdentityComponent, bHasPreLoginVerifiedIdentity);
}

void UMNA_PlayerIdentityComponent::OnRep_StablePlayerId()
{
	OnStableIdChanged.Broadcast(this, StablePlayerId);
	if (UWorld* World = GetWorld())
	{
		if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World))
		{
			LobbyState->NotifyLobbyRosterUpdated();
		}
	}
}

void UMNA_PlayerIdentityComponent::OnRep_VerifiedNickname()
{
	if (UWorld* World = GetWorld())
	{
		if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World))
		{
			LobbyState->NotifyLobbyRosterUpdated();
		}
	}
}

void UMNA_PlayerIdentityComponent::OnRep_IdentityVerified()
{
	if (bIdentityVerified)
	{
		OnIdentityVerified.Broadcast(this);
	}
}
