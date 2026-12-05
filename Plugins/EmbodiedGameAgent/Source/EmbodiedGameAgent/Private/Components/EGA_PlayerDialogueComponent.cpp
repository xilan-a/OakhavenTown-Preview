// Copyright Cooker Project. All Rights Reserved.

#include "Components/EGA_PlayerDialogueComponent.h"

#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "Solvers/EGA_InputSanitizer.h"
#include "Solvers/EGA_TelemetryLogger.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"

UEGA_PlayerDialogueComponent::UEGA_PlayerDialogueComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UEGA_PlayerDialogueComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UEGA_PlayerDialogueComponent, PrivateSessionState, COND_OwnerOnly);
}

bool UEGA_PlayerDialogueComponent::HasDialogueAuthority() const
{
	if (AuthorityOverrideForTesting.IsSet()) return AuthorityOverrideForTesting.GetValue();

	const UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_Client) return false;

	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor) return World != nullptr;
	return OwnerActor->HasAuthority();
}

void UEGA_PlayerDialogueComponent::SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride)
{
	AuthorityOverrideForTesting = InAuthorityOverride;
}

void UEGA_PlayerDialogueComponent::SetServerCanonicalSubjectKey(FName InServerSubjectKey)
{
	if (!HasDialogueAuthority()) return;
	ServerCanonicalSubjectKeyOverride = InServerSubjectKey;
}

FName UEGA_PlayerDialogueComponent::ResolveCanonicalServerSubjectKey() const
{
	if (!ServerCanonicalSubjectKeyOverride.IsNone()) return ServerCanonicalSubjectKeyOverride;

	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor) return FName(TEXT("Player_Default"));

	const APlayerState* ResolvedPlayerState = nullptr;
	if (const APlayerController* PC = Cast<APlayerController>(OwnerActor))
	{
		ResolvedPlayerState = PC->PlayerState;
	}
	else if (const APawn* Pawn = Cast<APawn>(OwnerActor))
	{
		ResolvedPlayerState = Pawn->GetPlayerState();
	}
	else if (const APlayerState* DirectPS = Cast<APlayerState>(OwnerActor))
	{
		ResolvedPlayerState = DirectPS;
	}

	if (IsValid(ResolvedPlayerState))
	{
		const int32 PlayerNumericId = ResolvedPlayerState->GetPlayerId();
		if (PlayerNumericId != 0) return FName(*FString::Printf(TEXT("Player_%d"), PlayerNumericId));

		const FString PlayerName = ResolvedPlayerState->GetPlayerName().TrimStartAndEnd();
		if (!PlayerName.IsEmpty()) return FName(*FString::Printf(TEXT("Player_%s"), *PlayerName));

		return ResolvedPlayerState->GetFName();
	}

	return OwnerActor->GetFName();
}

AActor* UEGA_PlayerDialogueComponent::ResolveInitiatorPawnOrActor() const
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor) return nullptr;

	if (const APlayerController* PC = Cast<APlayerController>(OwnerActor))
	{
		APawn* ControlledPawn = PC->GetPawn();
		if (IsValid(ControlledPawn)) return ControlledPawn;
	}
	else if (const APlayerState* DirectPS = Cast<APlayerState>(OwnerActor))
	{
		APawn* ControlledPawn = DirectPS->GetPawn();
		if (IsValid(ControlledPawn)) return ControlledPawn;
	}

	return OwnerActor;
}

bool UEGA_PlayerDialogueComponent::RequestSendDialogueToNPC(AActor* TargetNPC, const FString& RawPlayerInput)
{
	LastLocalPreCheckWarning.Reset();
	if (!IsValid(TargetNPC))
	{
		LastLocalPreCheckWarning = TEXT("Invalid target NPC actor.");
		return false;
	}

	const TArray<FString> EmptyClientHistory;
	const FEGA_InputSanitizeResult PreCheck = FEGA_InputSanitizer::SanitizePlayerInput(RawPlayerInput, EmptyClientHistory);
	if (!PreCheck.bAllowLLMCall && !PreCheck.bTriggerStaticFallbackDialogue)
	{
		LastLocalPreCheckWarning = PreCheck.LocalFallbackBark.IsEmpty()
			? TEXT("Input rejected by local anti-spam sanitizer.")
			: PreCheck.LocalFallbackBark;
		return false;
	}

	LastClientTargetNPCActor = TargetNPC;
	Server_SubmitDialogueToNPC(TargetNPC, RawPlayerInput);
	return true;
}

bool UEGA_PlayerDialogueComponent::Server_SubmitDialogueToNPC_Validate(AActor* /*TargetNPC*/, const FString& RawPlayerInput)
{
	return RawPlayerInput.Len() <= MaxPlayerInputChars;
}

void UEGA_PlayerDialogueComponent::Server_SubmitDialogueToNPC_Implementation(AActor* TargetNPC, const FString& RawPlayerInput)
{
	if (!HasDialogueAuthority() || !IsValid(TargetNPC)) return;
	if (RawPlayerInput.Len() > MaxPlayerInputChars) return;

	UEGA_AgentComponent* AgentComp = TargetNPC->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return;

	// Reject dialogue targeting dehydrated LOD3 crowd NPCs (server-authoritative guard)
	if (AgentComp->CognitiveLOD == EEGA_CognitiveLOD::LOD3_MassCrowd) return;

	const FName CanonicalSubjectKey = ResolveCanonicalServerSubjectKey();
	AActor* InitiatorActor = ResolveInitiatorPawnOrActor();

	// Enforce server-authoritative spatial proximity when both initiator and target exist in-world
	if (MaxDialogueInteractDistanceCm > 0.0f && IsValid(InitiatorActor) && InitiatorActor != TargetNPC)
	{
		const double MaxDistSq = FMath::Square(static_cast<double>(MaxDialogueInteractDistanceCm));
		if (FVector::DistSquared(InitiatorActor->GetActorLocation(), TargetNPC->GetActorLocation()) > MaxDistSq) return;
	}

	const FName TargetNPCId = AgentComp->ResolveEffectiveNPCId();

	// EGA v5.0.2 [P1-1]: Never allow a stale or secondary player submission to hijack an NPC currently talking to another player!
	if (AgentComp->IsInActiveDialogue())
	{
		const AActor* CurrentPartner = AgentComp->GetDialogueInterlocutorActor();
		if (IsValid(CurrentPartner) && IsValid(InitiatorActor) && CurrentPartner != InitiatorActor)
		{
			ApplyServerDialogueTurnOutcome(
				PrivateSessionState.ActiveNPCId,
				FGuid(),
				EEGA_SovereigntyVerdict::RejectedUnauthorizedTool,
				0.0f,
				false,
				TEXT("对方正在与他人交谈，请稍候。"));
			return;
		}
	}

	// Auto-trigger departure consolidation if switching TargetNPC from a previous active NPC session!
	if (AActor* PreviousNPC = ActiveDialogueNPCActor.Get(); IsValid(PreviousNPC) && PreviousNPC != TargetNPC)
	{
		if (UEGA_AgentComponent* PreviousAgentComp = PreviousNPC->FindComponentByClass<UEGA_AgentComponent>())
		{
			if (PreviousAgentComp->ResolveEffectiveNPCId() != TargetNPCId)
			{
				PreviousAgentComp->EndServerPlayerDialogue(CanonicalSubjectKey, InitiatorActor, nullptr);
			}
		}
	}
	else if (!PrivateSessionState.ActiveNPCId.IsNone() && PrivateSessionState.ActiveNPCId != TargetNPCId)
	{
		if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this))
		{
			const FName EffectiveSubjectKey =
				UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentityFromActor(InitiatorActor, CanonicalSubjectKey).PerceivedSubjectKey;
			HarnessSub->EndPlayerDialogueSession(PrivateSessionState.ActiveNPCId, EffectiveSubjectKey);
		}
	}

	ActiveDialogueNPCActor = TargetNPC;
	AgentComp->HandleServerPlayerDialogue(CanonicalSubjectKey, RawPlayerInput, InitiatorActor, this, nullptr);
}

bool UEGA_PlayerDialogueComponent::RequestEndDialogueWithNPC(AActor* TargetNPC)
{
	AActor* EffectiveTarget = IsValid(TargetNPC) ? TargetNPC : LastClientTargetNPCActor.Get();
	if (!IsValid(EffectiveTarget))
	{
		EffectiveTarget = ActiveDialogueNPCActor.Get();
	}
	if (!IsValid(EffectiveTarget) && PrivateSessionState.ActiveNPCId.IsNone()) return false;

	LastClientTargetNPCActor.Reset();
	Server_EndDialogueWithNPC(EffectiveTarget);
	return true;
}

bool UEGA_PlayerDialogueComponent::Server_EndDialogueWithNPC_Validate(AActor* /*TargetNPC*/)
{
	return true;
}

void UEGA_PlayerDialogueComponent::Server_EndDialogueWithNPC_Implementation(AActor* TargetNPC)
{
	if (!HasDialogueAuthority()) return;

	AActor* EffectiveTarget = IsValid(TargetNPC) ? TargetNPC : ActiveDialogueNPCActor.Get();
	const FName CanonicalSubjectKey = ResolveCanonicalServerSubjectKey();
	AActor* InitiatorActor = ResolveInitiatorPawnOrActor();

	// Cross-player isolation: refuse to close an NPC session that belongs to a different player!
	if (IsValid(TargetNPC) && TargetNPC != ActiveDialogueNPCActor.Get())
	{
		const UEGA_AgentComponent* TargetAgent = TargetNPC->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(TargetAgent) || TargetAgent->GetDialogueInterlocutorActor() != InitiatorActor) return;
	}

	FName EndedNPCId = NAME_None;
	if (IsValid(EffectiveTarget))
	{
		if (UEGA_AgentComponent* AgentComp = EffectiveTarget->FindComponentByClass<UEGA_AgentComponent>())
		{
			EndedNPCId = AgentComp->ResolveEffectiveNPCId();
			AgentComp->EndServerPlayerDialogue(CanonicalSubjectKey, InitiatorActor, nullptr);
		}
	}
	else if (!PrivateSessionState.ActiveNPCId.IsNone())
	{
		EndedNPCId = PrivateSessionState.ActiveNPCId;
		if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this))
		{
			const FName EffectiveSubjectKey =
				UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentityFromActor(InitiatorActor, CanonicalSubjectKey).PerceivedSubjectKey;
			HarnessSub->EndPlayerDialogueSession(EndedNPCId, EffectiveSubjectKey);
		}
	}

	if (!IsValid(TargetNPC)
		|| TargetNPC == ActiveDialogueNPCActor.Get()
		|| (!EndedNPCId.IsNone() && EndedNPCId == PrivateSessionState.ActiveNPCId))
	{
		ActiveDialogueNPCActor.Reset();
		PrivateSessionState.ActiveNPCId = NAME_None;
		if (AActor* OwnerActor = GetOwner())
		{
			OwnerActor->ForceNetUpdate();
		}
		OnRep_PrivateSessionState();
	}
}

bool UEGA_PlayerDialogueComponent::Server_MarkLastTurnQuality_Validate(bool /*bGoodSample*/)
{
	return true;
}

void UEGA_PlayerDialogueComponent::Server_MarkLastTurnQuality_Implementation(bool bGoodSample)
{
	if (!HasDialogueAuthority() || !PrivateSessionState.LastTurnId.IsValid()) return;

	UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this);
	if (!HarnessSub) return;

	const EEGA_TelemetryQualityLabel TargetLabel = bGoodSample
		? EEGA_TelemetryQualityLabel::GoodSample
		: EEGA_TelemetryQualityLabel::BadSample;
	HarnessSub->MarkTurnTelemetryQuality(PrivateSessionState.LastTurnId, TargetLabel);
}

void UEGA_PlayerDialogueComponent::ApplyServerDialogueTurnOutcome(
	FName InActiveNPCId,
	const FGuid& InTurnId,
	EEGA_SovereigntyVerdict InToolVerdict,
	float InClampedUnitPrice,
	bool bInQuarantined,
	const FString& InStatusMessage)
{
	if (!HasDialogueAuthority()) return;

	PrivateSessionState.ActiveNPCId = InActiveNPCId;
	if (InTurnId.IsValid())
	{
		PrivateSessionState.LastTurnId = InTurnId;
	}
	PrivateSessionState.LastToolVerdict = InToolVerdict;
	PrivateSessionState.LastClampedUnitPrice = InClampedUnitPrice;
	PrivateSessionState.bIsQuarantinedByActiveNPC = bInQuarantined;
	PrivateSessionState.LastRejectionOrStatusMessage = InStatusMessage;

	if (AActor* OwnerActor = GetOwner())
	{
		OwnerActor->ForceNetUpdate();
	}

	OnRep_PrivateSessionState();
}

void UEGA_PlayerDialogueComponent::OnRep_PrivateSessionState()
{
	OnPrivateSessionUpdated.Broadcast(PrivateSessionState);
}
