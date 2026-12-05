// Copyright @Xilan

#include "Components/SDQ_DialogueInteractionComponent.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"

USDQ_DialogueInteractionComponent::USDQ_DialogueInteractionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	SetRelativeLocation(FVector(0.f, 0.f, 200.f));
}

void USDQ_DialogueInteractionComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USDQ_DialogueInteractionComponent, bIsInteractionActive);
}

void USDQ_DialogueInteractionComponent::SetInteractionActive(bool bActive)
{
	if (AActor* Owner = GetOwner())
	{
		if (!Owner->HasAuthority()) return;
		if (bIsInteractionActive == bActive) return;
		bIsInteractionActive = bActive;
		Owner->ForceNetUpdate();
		return;
	}
	bIsInteractionActive = bActive;
}

bool USDQ_DialogueInteractionComponent::BeginAuthoritativeDialogueSessionForInteractor(AActor* Interactor)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem) return false;
	if (!bIsInteractionActive) return false;
	if (!IsValid(Interactor) || !GetOwner() || !GetOwner()->HasAuthority()) return false;

	USDQ_DialogueComponent* DialogueComponent = ResolveDialogueComponent();
	USDQ_PlayerQuestComponent* PlayerQuestComponent =
		SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Interactor);
	if (!IsValid(DialogueComponent) || !IsValid(PlayerQuestComponent)) return false;

	return PlayerQuestComponent->BeginAuthoritativeDialogueSession(DialogueComponent, Interactor);
}

void USDQ_DialogueInteractionComponent::TriggerDialogue(AActor* Interactor)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem) return;
	if (!IsValid(Interactor) || !bIsInteractionActive) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	if (!BeginAuthoritativeDialogueSessionForInteractor(Interactor)) return;

	OnDialogueInteracted.Broadcast(Interactor);
}

bool USDQ_DialogueInteractionComponent::SDQ_CanStartDialogue_Implementation(AActor* Interactor) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem) return false;
	if (!bIsInteractionActive) return false;
	const USDQ_DialogueComponent* DialogueComponent = ResolveDialogueComponent();
	return IsValid(DialogueComponent) && DialogueComponent->GetBestDialogue(Interactor) != nullptr;
}

void USDQ_DialogueInteractionComponent::SDQ_StartDialogue_Implementation(AActor* Interactor)
{
	TriggerDialogue(Interactor);
}

FText USDQ_DialogueInteractionComponent::SDQ_GetDialogueInteractionHint_Implementation(AActor* Interactor) const
{
	(void)Interactor;
	if (!DefaultInteractionText.IsEmpty()) return DefaultInteractionText;

	const FText& ConfiguredHint = USDQ_DeveloperSettings::GetActiveConfig().DefaultInteractionHintText;
	if (!ConfiguredHint.IsEmpty()) return ConfiguredHint;

	return NSLOCTEXT("SDQ_Narrative", "DefaultTalkHint", "Talk");
}

USDQ_DialogueComponent* USDQ_DialogueInteractionComponent::ResolveDialogueComponent() const
{
	if (const AActor* Owner = GetOwner()) return Owner->FindComponentByClass<USDQ_DialogueComponent>();
	return nullptr;
}
