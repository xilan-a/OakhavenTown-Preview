// Copyright @Xilan

#include "Solvers/SDQ_DialogueResolverHelpers.h"

#include "Components/ActorComponent.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

namespace SDQ_DialogueResolvers
{
	namespace
	{
		bool IsDialogueSpeakerNPC(const AActor* Actor)
		{
			if (!IsValid(Actor)) return false;
			if (!Actor->FindComponentByClass<USDQ_DialogueComponent>()) return false;
			if (Cast<APlayerState>(Actor) || Cast<APlayerController>(Actor)) return false;
			if (const APawn* Pawn = Cast<APawn>(Actor))
			{
				if (IsValid(Pawn->GetPlayerState()) || Cast<APlayerController>(Pawn->GetController())) return false;
			}
			return Actor->FindComponentByClass<USDQ_PlayerQuestComponent>() == nullptr;
		}

		AActor* ResolveDialogueComponentInteractor(const USDQ_DialogueComponent* DialogueComp)
		{
			if (!IsValid(DialogueComp)) return nullptr;
			if (AActor* ExclusiveInteractor = DialogueComp->GetExclusiveInteractor(); IsValid(ExclusiveInteractor)) return ExclusiveInteractor;
			if (AActor* CurrentInteractor = DialogueComp->GetCurrentInteractor(); IsValid(CurrentInteractor)) return CurrentInteractor;
			return nullptr;
		}

		APlayerState* ResolvePlayerStateDirect(UObject* ContextObject)
		{
			if (!IsValid(ContextObject)) return nullptr;

			if (APlayerState* PS = Cast<APlayerState>(ContextObject)) return PS;
			if (APawn* Pawn = Cast<APawn>(ContextObject))
			{
				if (APlayerState* PS = Pawn->GetPlayerState(); IsValid(PS)) return PS;
				if (AController* Controller = Pawn->GetController(); IsValid(Controller))
				{
					if (APlayerState* PS = Controller->GetPlayerState<APlayerState>(); IsValid(PS)) return PS;
				}
			}
			if (AController* PC = Cast<AController>(ContextObject))
			{
				if (APlayerState* PS = PC->GetPlayerState<APlayerState>(); IsValid(PS)) return PS;
			}
			if (UActorComponent* Comp = Cast<UActorComponent>(ContextObject))
			{
				if (AActor* Owner = Comp->GetOwner(); IsValid(Owner))
				{
					if (APlayerState* PS = Cast<APlayerState>(Owner)) return PS;
					if (APawn* Pawn = Cast<APawn>(Owner))
					{
						if (APlayerState* PS = Pawn->GetPlayerState(); IsValid(PS)) return PS;
						if (AController* Controller = Pawn->GetController(); IsValid(Controller))
						{
							if (APlayerState* PS = Controller->GetPlayerState<APlayerState>(); IsValid(PS)) return PS;
						}
					}
					if (AController* PC = Cast<AController>(Owner))
					{
						if (APlayerState* PS = PC->GetPlayerState<APlayerState>(); IsValid(PS)) return PS;
					}
				}
			}
			return nullptr;
		}

		USDQ_PlayerQuestComponent* ResolvePQCFromActor(AActor* Actor)
		{
			if (!IsValid(Actor)) return nullptr;
			if (USDQ_PlayerQuestComponent* PQC = Actor->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;

			if (APawn* Pawn = Cast<APawn>(Actor))
			{
				if (APlayerState* PS = Pawn->GetPlayerState(); IsValid(PS))
				{
					if (USDQ_PlayerQuestComponent* PQC = PS->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
				}
				if (AController* PC = Pawn->GetController(); IsValid(PC))
				{
					if (USDQ_PlayerQuestComponent* PQC = PC->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
					if (APlayerState* PS = PC->GetPlayerState<APlayerState>(); IsValid(PS))
					{
						if (USDQ_PlayerQuestComponent* PQC = PS->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
					}
				}
			}
			else if (AController* ControllerActor = Cast<AController>(Actor))
			{
				if (APlayerState* PS = ControllerActor->GetPlayerState<APlayerState>(); IsValid(PS))
				{
					if (USDQ_PlayerQuestComponent* PQC = PS->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
				}
				if (APawn* ControlledPawn = ControllerActor->GetPawn(); IsValid(ControlledPawn))
				{
					if (USDQ_PlayerQuestComponent* PQC = ControlledPawn->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
				}
			}
			else if (APlayerState* PlayerStateActor = Cast<APlayerState>(Actor))
			{
				if (APlayerController* OwnerPC = PlayerStateActor->GetPlayerController(); IsValid(OwnerPC))
				{
					if (USDQ_PlayerQuestComponent* PQC = OwnerPC->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
				}
				if (APawn* ControlledPawn = PlayerStateActor->GetPawn(); IsValid(ControlledPawn))
				{
					if (USDQ_PlayerQuestComponent* PQC = ControlledPawn->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
				}
			}
			return nullptr;
		}
	}

	AActor* ResolveContextActor(UObject* ContextObject)
	{
		if (!IsValid(ContextObject)) return nullptr;
		if (AActor* ContextActor = Cast<AActor>(ContextObject)) return ContextActor;
		if (const UActorComponent* ContextComponent = Cast<UActorComponent>(ContextObject)) return ContextComponent->GetOwner();
		return nullptr;
	}

	APlayerState* ResolvePlayerState(UObject* ContextObject)
	{
		if (!IsValid(ContextObject)) return nullptr;
		if (APlayerState* DirectPS = ResolvePlayerStateDirect(ContextObject)) return DirectPS;

		// 当 ContextObject 是拥有 USDQ_DialogueComponent 的 NPC 时，仅从显式独占/本地交互者定位玩家，
		// 严禁使用 GetFirstPlayerController 兜底。
		if (AActor* ContextActor = ResolveContextActor(ContextObject))
		{
			if (const USDQ_DialogueComponent* DialogueComp = ContextActor->FindComponentByClass<USDQ_DialogueComponent>())
			{
				if (AActor* Interactor = ResolveDialogueComponentInteractor(DialogueComp)) return ResolvePlayerStateDirect(Interactor);
			}
		}

		return nullptr;
	}

	USDQ_PlayerQuestComponent* ResolvePlayerQuestComponent(UObject* ContextObject)
	{
		if (!IsValid(ContextObject)) return nullptr;
		if (USDQ_PlayerQuestComponent* DirectPQC = Cast<USDQ_PlayerQuestComponent>(ContextObject)) return DirectPQC;

		if (APlayerState* PS = ResolvePlayerStateDirect(ContextObject))
		{
			if (USDQ_PlayerQuestComponent* PQC = PS->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
		}

		if (AActor* DirectActor = ResolveContextActor(ContextObject))
		{
			if (USDQ_PlayerQuestComponent* PQC = ResolvePQCFromActor(DirectActor)) return PQC;

			if (const USDQ_DialogueComponent* DialogueComp = DirectActor->FindComponentByClass<USDQ_DialogueComponent>())
			{
				if (AActor* Interactor = ResolveDialogueComponentInteractor(DialogueComp))
				{
					if (USDQ_PlayerQuestComponent* PQC = ResolvePQCFromActor(Interactor)) return PQC;
				}
			}
		}

		return nullptr;
	}

	USDQ_PlayerQuestComponent* ResolvePlayerQuestComponent(const FSDQ_NarrativeExecutionContext& Context)
	{
		if (IsValid(Context.PlayerQuestComponent)) return Context.PlayerQuestComponent.Get();
		if (IsValid(Context.PlayerState))
		{
			if (USDQ_PlayerQuestComponent* PQC = Context.PlayerState->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
		}
		if (IsValid(Context.Interactor))
		{
			if (USDQ_PlayerQuestComponent* PQC = ResolvePlayerQuestComponent(Context.Interactor.Get())) return PQC;
		}
		if (IsValid(Context.PlayerController))
		{
			if (USDQ_PlayerQuestComponent* PQC = ResolvePlayerQuestComponent(Context.PlayerController.Get())) return PQC;
		}
		return ResolvePlayerQuestComponent(ResolvePrimaryContextObject(Context));
	}

	USDQ_WorldQuestComponent* ResolveWorldQuestComponent(const FSDQ_NarrativeExecutionContext& Context)
	{
		if (IsValid(Context.WorldQuestComponent)) return Context.WorldQuestComponent.Get();
		if (const UWorld* World = ResolveWorld(Context))
		{
			if (const AGameStateBase* GS = World->GetGameState()) return GS->FindComponentByClass<USDQ_WorldQuestComponent>();
		}
		return nullptr;
	}

	UObject* ResolveNarrativeInventoryForActor(AActor* Actor, TSet<const AActor*>* Visited)
	{
		if (!IsValid(Actor)) return nullptr;
		TSet<const AActor*> LocalVisited;
		if (!Visited) Visited = &LocalVisited;
		if (Visited->Contains(Actor)) return nullptr;
		Visited->Add(Actor);

		// 1. Direct Actor implementation
		if (Actor->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return Actor;

		// 2. Component on Actor
		TInlineComponentArray<UActorComponent*> Components(Actor);
		for (UActorComponent* Comp : Components)
		{
			if (IsValid(Comp) && Comp->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return Comp;
		}

		// 3. Pawn -> Controller and PlayerState
		if (const APawn* Pawn = Cast<APawn>(Actor))
		{
			if (AController* Controller = Pawn->GetController())
			{
				if (UObject* Found = ResolveNarrativeInventoryForActor(Controller, Visited)) return Found;
			}
			if (APlayerState* PS = Pawn->GetPlayerState())
			{
				if (UObject* Found = ResolveNarrativeInventoryForActor(PS, Visited)) return Found;
			}
		}

		// 4. Controller -> Pawn and PlayerState
		if (const AController* Controller = Cast<AController>(Actor))
		{
			if (APawn* ControlledPawn = Controller->GetPawn())
			{
				if (UObject* Found = ResolveNarrativeInventoryForActor(ControlledPawn, Visited)) return Found;
			}
			if (APlayerState* PS = Controller->PlayerState)
			{
				if (UObject* Found = ResolveNarrativeInventoryForActor(PS, Visited)) return Found;
			}
		}

		// 5. PlayerState -> Pawn and PlayerController
		if (const APlayerState* PS = Cast<APlayerState>(Actor))
		{
			if (APawn* Pawn = PS->GetPawn())
			{
				if (UObject* Found = ResolveNarrativeInventoryForActor(Pawn, Visited)) return Found;
			}
			if (AController* Controller = PS->GetPlayerController())
			{
				if (UObject* Found = ResolveNarrativeInventoryForActor(Controller, Visited)) return Found;
			}
		}

		return nullptr;
	}

	UObject* ResolveNarrativeInventoryFromObject(UObject* Object)
	{
		if (!IsValid(Object)) return nullptr;
		if (Object->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return Object;
		if (const UActorComponent* ActorComponent = Cast<UActorComponent>(Object)) return ResolveNarrativeInventoryForActor(ActorComponent->GetOwner());
		return ResolveNarrativeInventoryForActor(Cast<AActor>(Object));
	}

	UObject* ResolvePrimaryContextObject(const FSDQ_NarrativeExecutionContext& Context)
	{
		if (IsValid(Context.Interactor)) return Context.Interactor.Get();
		if (IsValid(Context.PlayerState)) return Context.PlayerState.Get();
		if (IsValid(Context.PlayerController)) return Context.PlayerController.Get();
		if (IsValid(Context.PlayerQuestComponent)) return Context.PlayerQuestComponent.Get();
		if (IsValid(Context.WorldQuestComponent)) return Context.WorldQuestComponent.Get();
		if (IsValid(Context.DialogueComponent)) return Context.DialogueComponent.Get();
		if (IsValid(Context.Speaker)) return Context.Speaker.Get();
		return nullptr;
	}

	UWorld* ResolveWorld(const FSDQ_NarrativeExecutionContext& Context)
	{
		if (UObject* Obj = ResolvePrimaryContextObject(Context))
		{
			if (UWorld* World = Obj->GetWorld()) return World;
		}
		if (IsValid(Context.DialogueComponent))
		{
			if (UWorld* World = Context.DialogueComponent->GetWorld()) return World;
		}
		if (IsValid(Context.Speaker))
		{
			if (UWorld* World = Context.Speaker->GetWorld()) return World;
		}
		return nullptr;
	}

	FSDQ_NarrativeExecutionContext BuildExecutionContextFromObject(UObject* ContextObject)
	{
		FSDQ_NarrativeExecutionContext Context;
		if (!IsValid(ContextObject)) return Context;

		if (USDQ_DialogueComponent* DC = Cast<USDQ_DialogueComponent>(ContextObject))
		{
			AActor* Interactor = ResolveDialogueComponentInteractor(DC);
			return DC->BuildNarrativeExecutionContext(
				DC->GetCurrentDialogue(),
				DC->GetCurrentNodeGuid(),
				FGuid(),
				DC->GetCurrentDialogueSessionGuid(),
				Interactor);
		}

		if (USDQ_PlayerQuestComponent* PQC = Cast<USDQ_PlayerQuestComponent>(ContextObject))
		{
			Context.PlayerQuestComponent = PQC;
			Context.Interactor = PQC->GetOwner();
		}
		else
		{
			Context.PlayerQuestComponent = ResolvePlayerQuestComponent(ContextObject);
			Context.Interactor = ResolveContextActor(ContextObject);
		}

		Context.PlayerState = ResolvePlayerState(ContextObject);
		if (IsValid(Context.PlayerState))
		{
			Context.PlayerController = Context.PlayerState->GetPlayerController();
			if (!IsValid(Context.Interactor)) Context.Interactor = Context.PlayerState->GetPawn();
		}
		else if (APlayerController* PC = Cast<APlayerController>(ContextObject))
		{
			Context.PlayerController = PC;
			if (!IsValid(Context.Interactor)) Context.Interactor = PC->GetPawn();
		}

		if (const AActor* AuthorityActor = IsValid(Context.PlayerState) ? static_cast<const AActor*>(Context.PlayerState.Get()) : Context.Interactor.Get())
		{
			Context.bAuthority = AuthorityActor->HasAuthority();
		}

		if (const UWorld* World = ResolveWorld(Context))
		{
			if (const AGameStateBase* GS = World->GetGameState())
			{
				Context.WorldQuestComponent = GS->FindComponentByClass<USDQ_WorldQuestComponent>();
			}
		}

		return Context;
	}

	UObject* ResolveInventoryTarget(const FSDQ_NarrativeExecutionContext& Context, ESDQ_InventoryTarget Target)
	{
		if (Target == ESDQ_InventoryTarget::NPC)
		{
			if (IsValid(Context.Speaker)) return Context.Speaker.Get();
			if (IsValid(Context.DialogueComponent))
			{
				if (AActor* Owner = Context.DialogueComponent->GetOwner(); IsValid(Owner)) return Owner;
			}
			if (IsValid(Context.PlayerQuestComponent))
			{
				if (AActor* Speaker = Context.PlayerQuestComponent->GetActiveDialogueSpeaker(); IsValid(Speaker)) return Speaker;
			}
			// 严禁交叉回退到 Player
			return nullptr;
		}

		// Target == ESDQ_InventoryTarget::Player
		if (IsValid(Context.Interactor)) return Context.Interactor.Get();
		if (IsValid(Context.PlayerController))
		{
			if (APawn* Pawn = Context.PlayerController->GetPawn(); IsValid(Pawn)) return Pawn;
			return Context.PlayerController.Get();
		}
		if (IsValid(Context.PlayerState))
		{
			if (APawn* Pawn = Context.PlayerState->GetPawn(); IsValid(Pawn)) return Pawn;
			if (APlayerController* PC = Context.PlayerState->GetPlayerController(); IsValid(PC)) return PC;
			return Context.PlayerState.Get();
		}
		if (IsValid(Context.PlayerQuestComponent))
		{
			if (AActor* Owner = Context.PlayerQuestComponent->GetOwner(); IsValid(Owner)) return Owner;
		}
		// 严禁交叉回退到 NPC / Speaker
		return nullptr;
	}

	UObject* ResolveInventoryTarget(UObject* ContextObject, ESDQ_InventoryTarget Target)
	{
		if (!IsValid(ContextObject)) return nullptr;

		AActor* ContextActor = ResolveContextActor(ContextObject);
		if (Target == ESDQ_InventoryTarget::NPC)
		{
			if (IsValid(ContextActor) && ContextActor->FindComponentByClass<USDQ_DialogueComponent>()) return ContextActor;
			if (USDQ_PlayerQuestComponent* PQC = ResolvePlayerQuestComponent(ContextObject))
			{
				if (AActor* Speaker = PQC->GetActiveDialogueSpeaker(); IsValid(Speaker)) return Speaker;
			}
			// 严禁把 Player 当成 NPC 背包返回
			return nullptr;
		}

		// Target == ESDQ_InventoryTarget::Player
		if (IsDialogueSpeakerNPC(ContextActor))
		{
			if (const USDQ_DialogueComponent* DialogueComp = ContextActor->FindComponentByClass<USDQ_DialogueComponent>()) return ResolveDialogueComponentInteractor(DialogueComp);
			// 严禁把 NPC 当成 Player 背包返回
			return nullptr;
		}

		if (APlayerState* PS = ResolvePlayerStateDirect(ContextObject))
		{
			if (APawn* Pawn = PS->GetPawn(); IsValid(Pawn)) return Pawn;
			if (APlayerController* PC = PS->GetPlayerController(); IsValid(PC)) return PC;
			return PS;
		}

		if (USDQ_PlayerQuestComponent* PQC = ResolvePlayerQuestComponent(ContextObject))
		{
			if (AActor* Owner = PQC->GetOwner(); IsValid(Owner)) return Owner;
		}

		// 兼容无 PQC 的轻量测试对象（非 NPC Actor 且实现了背包接口）
		if (ContextObject->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return ContextObject;
		if (IsValid(ContextActor) && ResolveNarrativeInventoryForActor(ContextActor) != nullptr) return ContextActor;
		return nullptr;
	}
}
