// Copyright @Xilan

#include "Types/SDQ_NarrativeTypes.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"

namespace
{
	void ResolvePlayerContextFromController(
		const APlayerController* PC,
		FString& OutPlayerName,
		AActor*& OutInventoryActor)
	{
		if (!PC) return;
		if (PC->PlayerState) OutPlayerName = PC->PlayerState->GetPlayerName();

		if (APawn* Pawn = PC->GetPawn())
		{
			OutInventoryActor = Pawn;
		}
		else if (PC->PlayerState)
		{
			OutInventoryActor = PC->PlayerState;
		}
		else
		{
			OutInventoryActor = const_cast<APlayerController*>(PC);
		}
	}

	void ResolvePlayerContextFromActor(
		AActor* Actor,
		FString& OutPlayerName,
		AActor*& OutInventoryActor)
	{
		if (!IsValid(Actor)) return;
		OutInventoryActor = Actor;

		if (const APawn* Pawn = Cast<APawn>(Actor))
		{
			if (const APlayerState* PS = Pawn->GetPlayerState())
			{
				OutPlayerName = PS->GetPlayerName();
			}
			else if (const APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
			{
				if (PC->PlayerState) OutPlayerName = PC->PlayerState->GetPlayerName();
			}
		}
		else if (const APlayerController* PC = Cast<APlayerController>(Actor))
		{
			ResolvePlayerContextFromController(PC, OutPlayerName, OutInventoryActor);
		}
		else if (const APlayerState* PS = Cast<APlayerState>(Actor))
		{
			OutPlayerName = PS->GetPlayerName();
			OutInventoryActor = PS->GetPawn() ? static_cast<AActor*>(PS->GetPawn()) : const_cast<APlayerState*>(PS);
		}
	}
}

FText SDQ::FormatNarrativeTokens(
	const FText& InText,
	const UObject* ContextObject,
	const AActor* SpeakerActor,
	const FText& InSpeakerDisplayName)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNarrativeTokenFormatting) return InText;
	if (InText.IsEmpty()) return InText;

	const FString RawString = InText.ToString();
	if (!RawString.Contains(TEXT("{"))) return InText;

	FString PlayerName = TEXT("Player");
	AActor* InteractorActor = nullptr;
	if (ContextObject)
	{
		if (const APlayerController* PC = Cast<APlayerController>(ContextObject))
		{
			ResolvePlayerContextFromController(PC, PlayerName, InteractorActor);
		}
		else if (const APawn* Pawn = Cast<APawn>(ContextObject))
		{
			ResolvePlayerContextFromActor(const_cast<APawn*>(Pawn), PlayerName, InteractorActor);
		}
		else if (const APlayerState* PS = Cast<APlayerState>(ContextObject))
		{
			ResolvePlayerContextFromActor(const_cast<APlayerState*>(PS), PlayerName, InteractorActor);
		}
		else if (const USDQ_PlayerQuestComponent* PQC = Cast<USDQ_PlayerQuestComponent>(ContextObject))
		{
			ResolvePlayerContextFromActor(PQC->GetOwner(), PlayerName, InteractorActor);
		}
		else if (const USDQ_DialogueComponent* DC = Cast<USDQ_DialogueComponent>(ContextObject))
		{
			if (AActor* Interactor = DC->GetCurrentInteractor())
			{
				ResolvePlayerContextFromActor(Interactor, PlayerName, InteractorActor);
			}
			else if (const UWorld* World = DC->GetWorld())
			{
				// Restricted client-only single-local-player fallback (never uses GetFirstPlayerController on server/split-screen).
				if (World->GetNetMode() == NM_Client)
				{
					if (const UGameInstance* GI = World->GetGameInstance())
					{
						if (GI->GetNumLocalPlayers() == 1)
						{
							if (const ULocalPlayer* LP = GI->GetFirstGamePlayer())
							{
								ResolvePlayerContextFromController(
									LP->GetPlayerController(const_cast<UWorld*>(World)),
									PlayerName,
									InteractorActor);
							}
						}
					}
				}
			}
			if (!SpeakerActor) SpeakerActor = DC->GetOwner();
		}
	}
	if (PlayerName.IsEmpty()) PlayerName = TEXT("Player");

	FString SpeakerName = TEXT("NPC");
	if (!InSpeakerDisplayName.IsEmpty())
	{
		SpeakerName = InSpeakerDisplayName.ToString();
	}
	else if (SpeakerActor)
	{
		bool bResolvedName = false;
		if (const FProperty* Prop = SpeakerActor->GetClass()->FindPropertyByName(TEXT("DisplayName")))
		{
			if (const FTextProperty* TextProp = CastField<FTextProperty>(Prop))
			{
				const FText Val = TextProp->GetPropertyValue_InContainer(SpeakerActor);
				if (!Val.IsEmpty())
				{
					SpeakerName = Val.ToString();
					bResolvedName = true;
				}
			}
			else if (const FStrProperty* StrProp = CastField<FStrProperty>(Prop))
			{
				const FString Val = StrProp->GetPropertyValue_InContainer(SpeakerActor);
				if (!Val.IsEmpty())
				{
					SpeakerName = Val;
					bResolvedName = true;
				}
			}
		}

		if (!bResolvedName)
		{
#if WITH_EDITOR
			SpeakerName = SpeakerActor->GetActorLabel();
#else
			SpeakerName = SpeakerActor->GetHumanReadableName();
#endif
		}
	}

	int64 PlayerGold = 0;
	if (InteractorActor)
	{
		UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(InteractorActor);
		PlayerGold = ISDQ_NarrativeInventoryInterface::SafeGetMoney(InvTarget ? InvTarget : InteractorActor);
	}

	const FTextFormat TextFormat(InText);
	if (!TextFormat.IsValid()) return InText;

	const FText GoldText = FText::FromString(FString::Printf(TEXT("%lld"), PlayerGold));
	FFormatNamedArguments NamedArgs;
	NamedArgs.Add(TEXT("PlayerName"), FText::FromString(PlayerName));
	NamedArgs.Add(TEXT("SpeakerName"), FText::FromString(SpeakerName));
	NamedArgs.Add(TEXT("PlayerGold"), GoldText);
	NamedArgs.Add(TEXT("Gold"), GoldText);

	return FText::Format(TextFormat, NamedArgs);
}
