// Copyright @Cooker Dev

#include "Components/CB_EGADialogueInteractableComponent.h"

#include "Actors/CB_EGATownNPCCharacter.h"
#include "Components/CB_EGAPlayerSessionComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "DrawDebugHelpers.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/OC_CodexNetworkComponent.h"
#include "EmbodiedGameAgent/CB_EGACombatEscalationComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "Settings/CB_DeveloperSettings.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"

namespace
{
	APlayerController* ResolveEGADialoguePC(AActor* InteractorActor)
	{
		if (!IsValid(InteractorActor)) return nullptr;
		if (APlayerController* PC = Cast<APlayerController>(InteractorActor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(InteractorActor)) return Cast<APlayerController>(Pawn->GetController());
		return nullptr;
	}

	bool IsSameDialoguePlayer(AActor* ActorA, AActor* ActorB)
	{
		if (!IsValid(ActorA) || !IsValid(ActorB)) return false;
		if (ActorA == ActorB) return true;
		const APlayerController* PCA = ResolveEGADialoguePC(ActorA);
		const APlayerController* PCB = ResolveEGADialoguePC(ActorB);
		return IsValid(PCA) && PCA == PCB;
	}
}

UCB_EGADialogueInteractableComponent::UCB_EGADialogueInteractableComponent()
{
	bAllowConcurrentInteractors = false;
	InteractPromptText = NSLOCTEXT("OakhavenTown", "EGADialoguePrompt", "交谈");
	BusyFeedbackText = NSLOCTEXT("OakhavenTown", "EGADialogueBusy", "对方正在与他人交谈，请稍后再试。");

	InteractableData.DisplayText = InteractPromptText;
	InteractableData.TooltipText = NSLOCTEXT("OakhavenTown", "EGADialogueTooltip", "与 EGA 城镇居民实时自由对话");
	InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	InteractableData.DelayBetweenInteraction = 0.4f;
}

void UCB_EGADialogueInteractableComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UCB_EGADialogueInteractableComponent, bDialogueOccupied);
	DOREPLIFETIME(UCB_EGADialogueInteractableComponent, ReplicatedDialogueInterlocutor);
}

void UCB_EGADialogueInteractableComponent::BeginPlay()
{
	Super::BeginPlay();

	if (GetOwner() && GetOwner()->HasAuthority() && !InteractPromptText.IsEmpty())
	{
		SetDisplayText(InteractPromptText);
	}
	InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	OnInteract.AddUniqueDynamic(this, &UCB_EGADialogueInteractableComponent::HandleInteracted);
}

void UCB_EGADialogueInteractableComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	OnInteract.RemoveDynamic(this, &UCB_EGADialogueInteractableComponent::HandleInteracted);
	Super::EndPlay(EndPlayReason);
}

void UCB_EGADialogueInteractableComponent::SetDialogueOccupancyAuthority(bool bOccupied, AActor* InterlocutorActor)
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return;

	const bool bEffectiveOccupied = bOccupied && IsValid(InterlocutorActor);
	AActor* EffectiveActor = bEffectiveOccupied ? InterlocutorActor : nullptr;
	if (bDialogueOccupied == bEffectiveOccupied && ReplicatedDialogueInterlocutor.Get() == EffectiveActor) return;

	bDialogueOccupied = bEffectiveOccupied;
	ReplicatedDialogueInterlocutor = EffectiveActor;
	OwnerActor->ForceNetUpdate();
	OnRep_DialogueOccupancy();
}

void UCB_EGADialogueInteractableComponent::OnRep_DialogueOccupancy()
{
	OnUpdateWidgetInfo.Broadcast(this);
}

bool UCB_EGADialogueInteractableComponent::CanInteract_Implementation(UEI_InteractorComponent* Interactor) const
{
	return QueryCanInteract_Implementation(Interactor).bCanInteract;
}

FEI_InteractionQueryResult UCB_EGADialogueInteractableComponent::QueryCanInteract_Implementation(UEI_InteractorComponent* Interactor) const
{
	FEI_InteractionQueryResult Result = Super::QueryCanInteract_Implementation(Interactor);
	if (!Result.bCanInteract) return Result;

	if (!UCB_DeveloperSettings::GetActiveConfig().bEnableBridge_EmbodiedGameAgent ||
		!IsValid(Interactor) ||
		!IsValid(Interactor->GetOwner()))
	{
		Result.bCanInteract = false;
		return Result;
	}

	AActor* OwnerActor = GetOwner();
	const UEGA_AgentComponent* AgentComp = IsValid(OwnerActor) ? OwnerActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;
	if (!IsValid(AgentComp))
	{
		Result.bCanInteract = false;
		return Result;
	}

	// KCD2-style corpse / unconscious body looting: keep F interaction enabled (never blocks on dialogue occupancy).
	const EEGA_CombatIncapacitationState IncapState = AgentComp->GetIncapacitationState();
	if (IncapState == EEGA_CombatIncapacitationState::PermanentlyDead
		|| IncapState == EEGA_CombatIncapacitationState::KnockedOut)
	{
		return Result;
	}

	AActor* QueryActor = Interactor->GetOwner();
	AActor* ActivePartner = nullptr;
	bool bOccupied = false;

	if (OwnerActor->HasAuthority() && AgentComp->IsInActiveDialogue())
	{
		ActivePartner = AgentComp->GetDialogueInterlocutorActor();
		bOccupied = IsValid(ActivePartner);
	}
	else if (bDialogueOccupied)
	{
		ActivePartner = ReplicatedDialogueInterlocutor.Get();
		bOccupied = true;
	}

	if (bOccupied && (!IsValid(ActivePartner) || !IsSameDialoguePlayer(ActivePartner, QueryActor)))
	{
		Result.bCanInteract = false;
		Result.DenyReasonText = BusyFeedbackText;
		return Result;
	}

	return Result;
}

void UCB_EGADialogueInteractableComponent::HandleInteracted(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	if (bIsLocal || !IsValid(Interactor)) return;

	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return;

	AActor* InteractorActor = Interactor->GetOwner();
	APlayerController* PC = ResolveEGADialoguePC(InteractorActor);
	if (!IsValid(PC)) return;

	UCB_EGAPlayerSessionComponent* SessionComp = PC->FindComponentByClass<UCB_EGAPlayerSessionComponent>();
	AActor* EffectiveInterlocutor = IsValid(SessionComp)
		? SessionComp->ResolveInitiatorPawnOrActor()
		: InteractorActor;

	UEGA_AgentComponent* AgentComp = OwnerActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return;

	// KCD2-style corpse / unconscious body looting: never open dialogue on dead/KO body; loot coins & open free NI container.
	const EEGA_CombatIncapacitationState IncapState = AgentComp->GetIncapacitationState();
	if (IncapState == EEGA_CombatIncapacitationState::PermanentlyDead
		|| IncapState == EEGA_CombatIncapacitationState::KnockedOut)
	{
		if (ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(OwnerActor))
		{
			int32 LootedCoins = 0;
			bool bWitnessedCrime = false;
			TownNPC->LootCorpseOrUnconsciousBody(EffectiveInterlocutor, LootedCoins, bWitnessedCrime);
			return;
		}

		if (UNI_InventoryBaseComponent* TargetInv = OwnerActor->FindComponentByClass<UNI_InventoryBaseComponent>())
		{
			if (TargetInv->IsShopInventory()) TargetInv->SetShopInventoryEnabled(false);
			TargetInv->SetAllowExternalInteraction(true);
			if (UNI_InventoryBaseComponent* PlayerMainInv = UNI_InventoryStatics::GetInventoryComponent(PC))
			{
				PlayerMainInv->TryBeginInventoryInteraction(OwnerActor);
			}
		}
		return;
	}

	// 服务端二次权威并发校验：禁止新玩家抢占他人活跃会话
	if (AgentComp->IsInActiveDialogue())
	{
		AActor* ActivePartner = AgentComp->GetDialogueInterlocutorActor();
		if (IsValid(ActivePartner))
		{
			if (!IsSameDialoguePlayer(ActivePartner, EffectiveInterlocutor))
			{
				if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
				{
					BridgePC->ReceiveBridgeInfoMessage(BusyFeedbackText);
				}
				return;
			}
		}
		else
		{
			// 清理已销毁/掉线的陈旧会话占用
			AgentComp->ClearActiveDialogueSession(nullptr);
			SetDialogueOccupancyAuthority(false, nullptr);
		}
	}

	// 1. 解锁 OmniCodex 图鉴条目（按玩家 COND_OwnerOnly 同步）
	if (UOC_CodexNetworkComponent* CodexNet = PC->FindComponentByClass<UOC_CodexNetworkComponent>())
	{
		CodexNet->NotifyActorInteracted(OwnerActor);
	}

	// 2. 推进 SimpleDialogue_Quest 中的 TalkToNPC 任务目标
	if (NarrativeNPCTag.IsValid())
	{
		if (const UWorld* World = GetWorld())
		{
			if (UGameInstance* GI = World->GetGameInstance())
			{
				if (USDQ_NarrativeSubsystem* NarrativeSub = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
				{
					NarrativeSub->BroadcastInteractNPC(EffectiveInterlocutor, NarrativeNPCTag);
				}
			}
		}
	}

	// 3. 在 NPC 侧激活焦点对话会话、复制占用状态并通知客户端弹出 EGA 流式对话 UI
	if (IsValid(SessionComp))
	{
		SessionComp->NotifyServerDialogueSessionStarted(OwnerActor);
	}

	const FName CanonicalSubject = IsValid(SessionComp)
		? SessionComp->ResolveCanonicalServerSubjectKey()
		: FName(TEXT("Player_Default"));
	const FName EffectiveSubject = AgentComp->ResolveEffectiveDialogueSubjectKey(CanonicalSubject, EffectiveInterlocutor);
	AgentComp->SetActiveDialogueSession(EffectiveInterlocutor, EffectiveSubject);
	SetDialogueOccupancyAuthority(true, EffectiveInterlocutor);

	if (IsValid(SessionComp))
	{
		bool bIsSeriousWarning = false;
		FString OpeningLine;
		if (const UCB_EGACombatEscalationComponent* CombatEscalationComp =
			OwnerActor->FindComponentByClass<UCB_EGACombatEscalationComponent>())
		{
			const EEGA_CombatEscalationLevel Level = CombatEscalationComp->GetCombatEscalationLevel(OwnerActor);
			bIsSeriousWarning = (Level == EEGA_CombatEscalationLevel::L1_VerbalWarning
				|| Level == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
				|| Level == EEGA_CombatEscalationLevel::L3_LethalArmed);

			if (Level == EEGA_CombatEscalationLevel::L1_VerbalWarning)
			{
				OpeningLine = (CombatEscalationComp->DemandedFineCoins > 0)
					? FString::Printf(TEXT("站住别走！先把这笔 %d 金币的罚金账算清楚！"), CombatEscalationComp->DemandedFineCoins)
					: TEXT("站住！话还没说完，别想就这么一走了之！");
			}
			else if (Level == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
				|| Level == EEGA_CombatEscalationLevel::L3_LethalArmed)
			{
				OpeningLine = TEXT("住手！你想现在投降认罚，还是继续打下去？！");
			}
		}

		SessionComp->Client_OpenNonBlockingDialogueWithNPC(OwnerActor, OpeningLine, bIsSeriousWarning);
	}
}
