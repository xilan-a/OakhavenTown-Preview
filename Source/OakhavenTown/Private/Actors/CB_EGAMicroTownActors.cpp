// Copyright @Cooker Dev

#include "Actors/CB_EGAMicroTownActors.h"

#include "Actors/CB_EGATownNPCCharacter.h"
#include "Actors/C_TownShowcasePlayerCharacter.h"
#include "Actors/GASPCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CB_EGAPlayerSessionComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "DrawDebugHelpers.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "EmbodiedGameAgent/CB_EGACombatEscalationComponent.h"
#include "EmbodiedGameAgent/CB_EGADomainToolsets.h"
#include "EmbodiedGameAgent/CB_EmbodiedAgentAdapters.h"
#include "Engine/DirectionalLight.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/C_TownShowcasePlayerController.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "MovementSet/GASPMoverComponent.h"
#include "Net/UnrealNetwork.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "SmartObjectComponent.h"
#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "TimerManager.h"
#include "Types/C_OakhavenTags.h"
#include "Types/EGA_Tags.h"
#include "Types/EGA_ToolsetTypes.h"
#include "Types/TagTypes.h"

namespace CB_MicroTownInternal
{
	static TMap<TWeakObjectPtr<UEGA_HarnessWorldSubsystem>, FDelegateHandle> BoundHarnessSmartObjectBuyHandles;

	static void PruneStaleHarnessBuyHandles()
	{
		for (auto It = BoundHarnessSmartObjectBuyHandles.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
	}

	static void EnsureHarnessSmartObjectBuyBound(UWorld* World)
	{
		PruneStaleHarnessBuyHandles();
		if (!IsValid(World) || World->GetNetMode() == NM_Client) return;
		UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
		if (!IsValid(Harness)) return;
		if (BoundHarnessSmartObjectBuyHandles.Contains(Harness)) return;

		const FDelegateHandle Handle = Harness->OnSmartObjectBuyRequestedNative.AddLambda(
			[](AActor* BuyerActor, AActor* TargetSmartObjectActor, int32 RequestedQuantity, bool& bOutHandled, FString& OutResultSummary)
			{
				if (bOutHandled || !IsValid(TargetSmartObjectActor)) return;
				ACB_EGAMicroTownSmartPropActor* SmartProp = Cast<ACB_EGAMicroTownSmartPropActor>(TargetSmartObjectActor);
				if (!IsValid(SmartProp) || !SmartProp->StockItemTag.IsValid()) return;

				int32 PurchasedQty = 0;
				int32 TotalCost = 0;
				FString Reason;
				if (SmartProp->TryPurchaseStockForNPCAuthoritative(BuyerActor, FMath::Max(1, RequestedQuantity), PurchasedQty, TotalCost, Reason))
				{
					bOutHandled = true;
					OutResultSummary = Reason;
				}
				else if (!Reason.IsEmpty())
				{
					OutResultSummary = Reason;
				}
			});
		BoundHarnessSmartObjectBuyHandles.Add(Harness, Handle);
	}

	struct FCrouchStealProbeResult
	{
		bool bShowcaseCrouching = false;
		bool bGASPStanceCrouch = false;
		bool bMoverCrouching = false;
		bool bCharIsCrouched = false;

		bool IsAnyCrouching() const
		{
			return bShowcaseCrouching || bGASPStanceCrouch || bMoverCrouching || bCharIsCrouched;
		}
	};

	static FCrouchStealProbeResult ProbeActorCrouchingForSteal(const AActor* Actor)
	{
		FCrouchStealProbeResult Result;
		if (!IsValid(Actor)) return Result;
		if (const AC_TownShowcasePlayerCharacter* ShowcaseChar = Cast<AC_TownShowcasePlayerCharacter>(Actor))
		{
			Result.bShowcaseCrouching = ShowcaseChar->IsShowcaseCrouching();
		}
		if (const AGASPCharacter* GASPChar = Cast<AGASPCharacter>(Actor))
		{
			Result.bGASPStanceCrouch = (GASPChar->GetStanceMode() == StanceTags::Crouching);
			if (const UGASPMoverComponent* MoverComp = GASPChar->GetMoverComponent())
			{
				Result.bMoverCrouching = MoverComp->IsCrouching();
			}
		}
		if (const ACharacter* CharActor = Cast<ACharacter>(Actor))
		{
			Result.bCharIsCrouched = CharActor->bIsCrouched;
		}
		return Result;
	}

	static bool IsActorCrouchingForSteal(const AActor* Actor)
	{
		return ProbeActorCrouchingForSteal(Actor).IsAnyCrouching();
	}

	static FString ResolveDiningVenueType(const FString& PropIdStr)
	{
		if (PropIdStr.Contains(TEXT("Tavern"), ESearchCase::IgnoreCase)) return TEXT("tavern");
		if (PropIdStr.Contains(TEXT("Home"), ESearchCase::IgnoreCase) || PropIdStr.Contains(TEXT("Cottage"), ESearchCase::IgnoreCase)) return TEXT("home");
		return TEXT("other");
	}
	struct FMicroTownDayPhase
	{
		float TimeHHMM = 730.0f;
		const TCHAR* ClockLabel = TEXT("07:30");
		const TCHAR* PhaseTitle = TEXT("清晨");
		const TCHAR* RoutineHint = TEXT("居民陆续起床吃早餐并前往工位");
	};

	static const TArray<FMicroTownDayPhase>& GetDailyPhases()
	{
		static const TArray<FMicroTownDayPhase> Phases = {
			{ 730.0f,  TEXT("07:30"), TEXT("清晨"), TEXT("居民陆续起床、吃早饭并准备开市") },
			{ 930.0f,  TEXT("09:30"), TEXT("上午"), TEXT("铁匠开炉、集市摆摊、守卫巡街、掌柜生火") },
			{ 1215.0f, TEXT("12:15"), TEXT("正午"), TEXT("镇民歇脚前往酒馆与广场餐桌共进午膳") },
			{ 1500.0f, TEXT("15:00"), TEXT("午后"), TEXT("午后劳作、集市交易与街坊闲谈") },
			{ 1830.0f, TEXT("18:30"), TEXT("黄昏"), TEXT("暮色降临，街灯渐亮，镇民聚在酒馆与广场晚聊") },
			{ 2130.0f, TEXT("21:30"), TEXT("夜晚"), TEXT("灯火柔和，居民陆续返回各自床铺休息就寝") }
		};
		return Phases;
	}

	static UUDSC_TimeWeatherComponent* ResolveTimeWeatherComponent(const UObject* WorldContext)
	{
		if (!IsValid(WorldContext)) return nullptr;
		if (UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(WorldContext))
		{
			if (UUDSC_TimeWeatherComponent* Comp = ControlSub->GetTimeWeatherComponent()) return Comp;
		}
		UWorld* World = WorldContext->GetWorld();
		AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		return IsValid(GS) ? GS->FindComponentByClass<UUDSC_TimeWeatherComponent>() : nullptr;
	}

	static FMicroTownDayPhase ResolveNextDayPhase(float CurrentHHMM, bool& bOutWrapsToNextDay)
	{
		const TArray<FMicroTownDayPhase>& Phases = GetDailyPhases();
		const int32 CurrentMin = UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(CurrentHHMM);
		for (const FMicroTownDayPhase& Phase : Phases)
		{
			if (UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(Phase.TimeHHMM) > CurrentMin + 15)
			{
				bOutWrapsToNextDay = false;
				return Phase;
			}
		}
		bOutWrapsToNextDay = true;
		return Phases[0];
	}

	static float ComputeNightLanternFactor(float UdsTime0To2400)
	{
		const float Wrapped = FMath::Fmod(FMath::Max(0.0f, UdsTime0To2400), 2400.0f);
		if (Wrapped >= 1900.0f || Wrapped <= 550.0f) return 1.0f;
		if (Wrapped > 1700.0f && Wrapped < 1900.0f) return FMath::SmoothStep(1700.0f, 1900.0f, Wrapped);
		if (Wrapped > 550.0f && Wrapped < 720.0f) return 1.0f - FMath::SmoothStep(550.0f, 720.0f, Wrapped);
		return 0.0f;
	}

	static FEGA_MCPToolParamDescriptor MakeParam(const TCHAR* Name, const TCHAR* Type, const TCHAR* Desc, bool bReq)
	{
		FEGA_MCPToolParamDescriptor Param;
		Param.ParamName = Name;
		Param.ParamType = Type;
		Param.Description = Desc;
		Param.bRequired = bReq;
		return Param;
	}

	static APlayerController* ResolveMicroTownInteractorPC(AActor* InteractorActor)
	{
		if (!IsValid(InteractorActor)) return nullptr;
		if (APlayerController* PC = Cast<APlayerController>(InteractorActor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(InteractorActor)) return Cast<APlayerController>(Pawn->GetController());
		if (const APlayerState* PS = Cast<APlayerState>(InteractorActor)) return Cast<APlayerController>(PS->GetOwningController());
		return nullptr;
	}

	static void SendMicroTownToast(APlayerController* PC, const FText& Message)
	{
		if (!IsValid(PC) || Message.IsEmpty()) return;
		if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
		{
			BridgePC->ReceiveBridgeInfoMessage(Message);
		}
	}

	static bool IsBuildingInventoryComponent(const UNI_InventoryBaseComponent* Comp)
	{
		if (!IsValid(Comp)) return false;
		static const FName BuildingInventoryId(TEXT("BuildingBackpack"));
		static const FName BuildingInventoryTag(TEXT("BuildingInventory"));
		if (Comp->GetPersistentInventoryId() == BuildingInventoryId) return true;
		if (Comp->ComponentHasTag(BuildingInventoryTag)) return true;
		return Comp->GetName().Contains(TEXT("BuildingInventory"));
	}

	static UNI_InventoryBaseComponent* FindMainInventoryOnActor(const AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		TArray<UNI_InventoryBaseComponent*> Comps;
		Actor->GetComponents<UNI_InventoryBaseComponent>(Comps);
		for (UNI_InventoryBaseComponent* Comp : Comps)
		{
			if (IsValid(Comp) && !IsBuildingInventoryComponent(Comp)) return Comp;
		}
		return nullptr;
	}

	static UNI_InventoryBaseComponent* ResolveMainInventoryComponent(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (APlayerController* PC = ResolveMicroTownInteractorPC(Actor))
		{
			if (UNI_InventoryBaseComponent* PCInv = FindMainInventoryOnActor(PC)) return PCInv;
			if (UNI_InventoryBaseComponent* PawnInv = FindMainInventoryOnActor(PC->GetPawn())) return PawnInv;
			if (UNI_InventoryBaseComponent* PSInv = FindMainInventoryOnActor(PC->PlayerState)) return PSInv;
		}
		if (UNI_InventoryBaseComponent* DirectInv = FindMainInventoryOnActor(Actor)) return DirectInv;
		if (const APawn* Pawn = Cast<APawn>(Actor))
		{
			if (UNI_InventoryBaseComponent* CtrlInv = FindMainInventoryOnActor(Pawn->GetController())) return CtrlInv;
			if (UNI_InventoryBaseComponent* PSInv = FindMainInventoryOnActor(Pawn->GetPlayerState())) return PSInv;
		}
		return nullptr;
	}

	static ACB_EGATownNPCCharacter* FindShopOwnerNPC(UWorld* World, FName OwnerShopNPCId)
	{
		if (!IsValid(World) || OwnerShopNPCId.IsNone()) return nullptr;
		if (const UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(World))
		{
			if (ACB_EGATownNPCCharacter* Found = Director->FindTownNPCById(OwnerShopNPCId)) return Found;
		}
		for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
		{
			ACB_EGATownNPCCharacter* ShopNPC = *It;
			if (!IsValid(ShopNPC)) continue;
			const UEGA_AgentComponent* AgentComp = ShopNPC->FindComponentByClass<UEGA_AgentComponent>();
			const FName EffectiveId = IsValid(AgentComp) ? AgentComp->ResolveEffectiveNPCId() : NAME_None;
			if (ShopNPC->NPCId == OwnerShopNPCId || EffectiveId == OwnerShopNPCId) return ShopNPC;
		}
		return nullptr;
	}

	static UNI_InventoryBaseComponent* FindShopOwnerInventory(UWorld* World, FName OwnerShopNPCId)
	{
		ACB_EGATownNPCCharacter* ShopNPC = FindShopOwnerNPC(World, OwnerShopNPCId);
		return IsValid(ShopNPC) ? ShopNPC->GetNPCInventoryComponent() : nullptr;
	}

	static double ResolveCurrentSimTimeHours(const UObject* WorldContext)
	{
		if (const UUDSC_TimeWeatherComponent* TimeComp = ResolveTimeWeatherComponent(WorldContext))
		{
			const FUDSC_TimeWeatherState State = TimeComp->GetTimeState();
			const int32 DayIndex = FMath::Max(1, State.Day);
			const double HoursInDay = static_cast<double>(UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(State.TimeOfDay)) / 60.0;
			return static_cast<double>(DayIndex - 1) * 24.0 + HoursInDay;
		}
		const UWorld* World = IsValid(WorldContext) ? WorldContext->GetWorld() : nullptr;
		return IsValid(World) ? (World->GetTimeSeconds() / 60.0) : 0.0;
	}

	static FName ResolveStationCallerEntityId(const AActor* Actor, FName ExplicitEntityId)
	{
		const bool bExplicitIsGenericPlayerAlias =
			ExplicitEntityId == FName(TEXT("Player"))
			|| ExplicitEntityId == FName(TEXT("Player_Default"))
			|| ExplicitEntityId == FName(TEXT("Player_Local"));
		if (!ExplicitEntityId.IsNone() && !bExplicitIsGenericPlayerAlias) return ExplicitEntityId;
		if (!IsValid(Actor)) return ExplicitEntityId;
		if (const UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>())
		{
			const FName EffId = AgentComp->ResolveEffectiveNPCId();
			if (!EffId.IsNone()) return EffId;
		}
		if (const APawn* Pawn = Cast<APawn>(Actor); IsValid(Pawn) && Pawn->IsPlayerControlled())
		{
			if (const APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
			{
				if (const UCB_EGAPlayerSessionComponent* SessionComp = PC->FindComponentByClass<UCB_EGAPlayerSessionComponent>())
				{
					const FName Canonical = SessionComp->ResolveCanonicalServerSubjectKey();
					if (!Canonical.IsNone()) return Canonical;
				}
				if (const APlayerState* PS = PC->PlayerState; IsValid(PS) && PS->GetPlayerId() > 0)
				{
					return FName(*FString::Printf(TEXT("Player_%d"), PS->GetPlayerId()));
				}
			}
			if (const APlayerState* PS = Pawn->GetPlayerState(); IsValid(PS) && PS->GetPlayerId() > 0)
			{
				return FName(*FString::Printf(TEXT("Player_%d"), PS->GetPlayerId()));
			}
			return !ExplicitEntityId.IsNone() ? ExplicitEntityId : FName(TEXT("Player_Default"));
		}
		if (const APlayerController* PC = Cast<APlayerController>(Actor))
		{
			if (const UCB_EGAPlayerSessionComponent* SessionComp = PC->FindComponentByClass<UCB_EGAPlayerSessionComponent>())
			{
				const FName Canonical = SessionComp->ResolveCanonicalServerSubjectKey();
				if (!Canonical.IsNone()) return Canonical;
			}
			if (const APlayerState* PS = PC->PlayerState; IsValid(PS) && PS->GetPlayerId() > 0)
			{
				return FName(*FString::Printf(TEXT("Player_%d"), PS->GetPlayerId()));
			}
			return !ExplicitEntityId.IsNone() ? ExplicitEntityId : FName(TEXT("Player_Default"));
		}
		return !ExplicitEntityId.IsNone() ? ExplicitEntityId : Actor->GetFName();
	}

	static bool IsPlayerControlledActor(const AActor* Actor)
	{
		if (!IsValid(Actor)) return false;
		if (Actor->IsA<APlayerController>()) return true;
		const APawn* Pawn = Cast<APawn>(Actor);
		return IsValid(Pawn) && Pawn->IsPlayerControlled();
	}

	static bool IsShopOwnerIncapacitatedOrClosed(
		UWorld* World,
		FName OwnerShopNPCId,
		const UEGA_SmartObjectAffordanceComponent* Affordance,
		bool& bOutOwnerDead,
		bool& bOutOwnerKnockedOut)
	{
		bOutOwnerDead = false;
		bOutOwnerKnockedOut = false;

		bool bClosedFlag = IsValid(Affordance) && Affordance->IsShopPermanentlyClosed();
		if (IsValid(World) && !OwnerShopNPCId.IsNone())
		{
			if (const UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(World))
			{
				if (Director->IsNPCOrShopPermanentlyHalted(OwnerShopNPCId))
				{
					bOutOwnerDead = true;
					return true;
				}
			}

			if (const ACB_EGATownNPCCharacter* OwnerNPC = FindShopOwnerNPC(World, OwnerShopNPCId))
			{
				if (OwnerNPC->IsPermanentlyDeceased())
				{
					bOutOwnerDead = true;
					return true;
				}
				if (const UCB_EGACombatEscalationComponent* CombatComp = OwnerNPC->GetCombatEscalationComponent())
				{
					if (CombatComp->IncapacitationState == EEGA_CombatIncapacitationState::PermanentlyDead)
					{
						bOutOwnerDead = true;
						return true;
					}
					if (CombatComp->IncapacitationState == EEGA_CombatIncapacitationState::KnockedOut)
					{
						bOutOwnerKnockedOut = true;
						return true;
					}
				}
			}
		}
		return bClosedFlag;
	}

	static bool HasAwakeWitnessForScavenge(UWorld* World, AActor* ConsumerActor, const FVector& PropLoc)
	{
		if (!IsValid(World) || !IsValid(ConsumerActor)) return false;
		for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
		{
			ACB_EGATownNPCCharacter* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == ConsumerActor || Candidate->IsPermanentlyDeceased()) continue;
			if (const UCB_EGACombatEscalationComponent* CombatComp = Candidate->GetCombatEscalationComponent())
			{
				if (CombatComp->IncapacitationState != EEGA_CombatIncapacitationState::Active) continue;
			}
			if (UCB_EGACombatEscalationComponent::CanActorWitnessTheft(Candidate, ConsumerActor, PropLoc, 1400.0f)) return true;
		}
		return false;
	}

	static bool IsNightTimeForDoorLock(const UObject* WorldContext)
	{
		const UUDSC_TimeWeatherComponent* TimeComp = ResolveTimeWeatherComponent(WorldContext);
		if (!IsValid(TimeComp)) return false;
		const float HourOfDay = FMath::Fmod(
			static_cast<float>(UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(TimeComp->GetTimeOfDay())) / 60.0f,
			24.0f);
		return HourOfDay >= 20.5f || HourOfDay < 6.0f;
	}
}

ACB_EGAMicroTownSmartPropActor::ACB_EGAMicroTownSmartPropActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	PropMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PropMeshComponent"));
	PropMeshComponent->SetupAttachment(SceneRoot);
	PropMeshComponent->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	PropMeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	PropMeshComponent->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	PropMeshComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(SceneRoot);
	InteractionBox->InitBoxExtent(FVector(75.0f, 75.0f, 75.0f));
	InteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, 75.0f));
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionBox->SetCanEverAffectNavigation(false);

	PropInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("PropInteractable"));
	PropInteractable->SetupAttachment(SceneRoot);
	PropInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 115.0f));
	PropInteractable->InteractableData.DisplayText = NSLOCTEXT("OakhavenTown", "MicroTownPropDefaultDisplay", "查看设施");
	PropInteractable->InteractableData.TooltipText = NSLOCTEXT("OakhavenTown", "MicroTownPropDefaultTooltip", "按 F 与微镇设施交互");
	PropInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	PropInteractable->InteractableData.DelayBetweenInteraction = 0.35f;
	PropInteractable->SetInteractionPriority(2);

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	AffordanceComponent = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("AffordanceComponent"));

	LabelTextComponent = CreateDefaultSubobject<UTextRenderComponent>(TEXT("LabelTextComponent"));
	LabelTextComponent->SetupAttachment(SceneRoot);
	LabelTextComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 155.0f));
	LabelTextComponent->SetHorizontalAlignment(EHTA_Center);
	LabelTextComponent->SetVerticalAlignment(EVRTA_TextCenter);
	LabelTextComponent->SetWorldSize(18.0f);
	LabelTextComponent->SetTextRenderColor(FColor(245, 224, 155));

	PropStockInventoryComponent = CreateDefaultSubobject<UNI_InventoryBaseComponent>(TEXT("PropStockInventoryComponent"));

	StockSlotMeshComponents.Reserve(MaxStockSlotMeshPool);
	for (int32 SlotIdx = 0; SlotIdx < MaxStockSlotMeshPool; ++SlotIdx)
	{
		const FName SlotCompName(*FString::Printf(TEXT("StockSlotMesh_%d"), SlotIdx));
		UStaticMeshComponent* SlotMeshComp = CreateDefaultSubobject<UStaticMeshComponent>(SlotCompName);
		SlotMeshComp->SetupAttachment(SceneRoot);
		SlotMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SlotMeshComp->SetGenerateOverlapEvents(false);
		SlotMeshComp->SetCanEverAffectNavigation(false);
		SlotMeshComp->SetVisibility(false, false);
		SlotMeshComp->SetHiddenInGame(true);
		StockSlotMeshComponents.Add(SlotMeshComp);
	}

	AutoNPCDoorSensorBox = CreateDefaultSubobject<UBoxComponent>(TEXT("AutoNPCDoorSensorBox"));
	AutoNPCDoorSensorBox->SetupAttachment(SceneRoot);
	AutoNPCDoorSensorBox->InitBoxExtent(FVector(110.0f, 110.0f, 100.0f));
	AutoNPCDoorSensorBox->SetRelativeLocation(FVector(0.0f, 0.0f, 100.0f));
	AutoNPCDoorSensorBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	AutoNPCDoorSensorBox->SetGenerateOverlapEvents(false);
	AutoNPCDoorSensorBox->SetCanEverAffectNavigation(false);
}

void ACB_EGAMicroTownSmartPropActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACB_EGAMicroTownSmartPropActor, bDoorSwungOpen);
	DOREPLIFETIME(ACB_EGAMicroTownSmartPropActor, bPropActivated);
	DOREPLIFETIME(ACB_EGAMicroTownSmartPropActor, PlayerInteractionCount);
	DOREPLIFETIME(ACB_EGAMicroTownSmartPropActor, MaxVisualStock);
	DOREPLIFETIME(ACB_EGAMicroTownSmartPropActor, VisualStockCount);
	DOREPLIFETIME(ACB_EGAMicroTownSmartPropActor, bStockSpoiled);
}

void ACB_EGAMicroTownSmartPropActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshPropGeometryAndInteractionBounds();
	ConfigureAutoNPCDoorSensor(/*bUpdateRuntimeBindings=*/false);
	SyncStockSlotMeshVisibility();
	RefreshInteractionPrompt();
	ApplyPropVisualState(/*bSnapDoorImmediate=*/true);
}

const FName ACB_EGAMicroTownSmartPropActor::DefaultTownNoticeBoardId(TEXT("TownNoticeBoard_01"));
const FName ACB_EGAMicroTownSmartPropActor::LegacyGuardWatchPostId(TEXT("GuardPost_Watch_01"));

bool ACB_EGAMicroTownSmartPropActor::IsTownNoticeBoardProp() const
{
	if (HasAnyFlags(RF_ClassDefaultObject)) return bIsTownNoticeBoard;

	const FName ObjId = IsValid(AffordanceComponent) ? AffordanceComponent->ObjectId : NAME_None;
	const FGameplayTag Tag = IsValid(AffordanceComponent) ? AffordanceComponent->InteractableTag : FGameplayTag();
	const FString ActorName = GetName();

	if (Tag == EGA_Tags::Interactable_NoticeBoard
		|| ObjId == DefaultTownNoticeBoardId
		|| ActorName.Contains(TEXT("TownNoticeBoard"), ESearchCase::IgnoreCase))
	{
		return true;
	}

	const bool bIsLegacyWatchPost = (ObjId == LegacyGuardWatchPostId)
		|| ActorName.Contains(TEXT("GuardPost_Watch_01"), ESearchCase::IgnoreCase);
	if (bIsLegacyWatchPost)
	{
		// Only act as a legacy Notice Board fallback when NO dedicated TownNoticeBoard_01 exists in this world;
		// otherwise preserve GuardPost_Watch_01 as Guard Roderick's claimable Work SmartObject!
		if (const UWorld* World = GetWorld(); IsValid(World))
		{
			for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(World); It; ++It)
			{
				const ACB_EGAMicroTownSmartPropActor* Other = *It;
				if (!IsValid(Other) || Other == this) continue;
				const UEGA_SmartObjectAffordanceComponent* OtherAff = Other->GetAffordanceComponent();
				const bool bOtherDedicated = (IsValid(OtherAff) && (OtherAff->InteractableTag == EGA_Tags::Interactable_NoticeBoard || OtherAff->ObjectId == DefaultTownNoticeBoardId))
					|| Other->GetName().Contains(TEXT("TownNoticeBoard"), ESearchCase::IgnoreCase);
				if (bOtherDedicated) return false;
			}
		}
		return true;
	}

	return bIsTownNoticeBoard;
}

FName ACB_EGAMicroTownSmartPropActor::GetTownNoticeBoardId() const
{
	if (!NoticeBoardId.IsNone()) return NoticeBoardId;
	return DefaultTownNoticeBoardId;
}

void ACB_EGAMicroTownSmartPropActor::ConfigureAsPublicTownNoticeBoard(FName InBoardId)
{
	bIsTownNoticeBoard = true;
	NoticeBoardId = InBoardId.IsNone() ? DefaultTownNoticeBoardId : InBoardId;
	if (OverheadLabelText.IsEmpty())
	{
		OverheadLabelText = NSLOCTEXT("OakhavenTown", "TownNoticeBoardDefaultLabel", "橡木镇公告与通缉栏");
	}
	if (IsValid(AffordanceComponent))
	{
		const bool bIsLegacyWatchPost = (AffordanceComponent->ObjectId == LegacyGuardWatchPostId);
		if (AffordanceComponent->ObjectId.IsNone()) AffordanceComponent->ObjectId = NoticeBoardId;
		if (!bIsLegacyWatchPost)
		{
			AffordanceComponent->InteractableTag = EGA_Tags::Interactable_NoticeBoard;
			AffordanceComponent->DisplayName = NSLOCTEXT("OakhavenTown", "TownNoticeBoardDefaultLabel", "橡木镇公告与通缉栏");
		}
		AffordanceComponent->OwnershipNorm = EEGA_OwnershipNorm::PublicFree;
		AffordanceComponent->OwnerEntityId = NAME_None;
		AffordanceComponent->RequiredKnowledgeTags.Reset();
		AffordanceComponent->bRequireSmartObjectSlotClaim = false;
		AffordanceComponent->SupportedActions.AddUnique(TEXT("read_board"));
		AffordanceComponent->SupportedActions.AddUnique(TEXT("post_quest"));
		AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_NoticeBoard);
	}
	PopulateSemanticAffordanceMetadata();
	RefreshInteractionPrompt();
}

bool ACB_EGAMicroTownSmartPropActor::OpenNoticeBoardForInteractor(AActor* InteractorActor)
{
	if (!IsValid(InteractorActor)) return false;
	AC_TownShowcasePlayerController* ShowcasePC = Cast<AC_TownShowcasePlayerController>(
		CB_MicroTownInternal::ResolveMicroTownInteractorPC(InteractorActor));
	if (!IsValid(ShowcasePC)) return false;

	ShowcasePC->Client_OpenNoticeBoardOverlay(GetTownNoticeBoardId());
	return true;
}

bool ACB_EGAMicroTownSmartPropActor::ExecuteAuthoritativeDoorOperation(
	AActor* CallerActor,
	FName CallerEntityId,
	FName Operation,
	FCB_EGADoorOperationResult& InOutResult)
{
	if (!HasAuthority() || !IsValid(AffordanceComponent)) return false;
	if (AffordanceComponent->InteractableTag != EGA_Tags::Interactable_Door) return false;

	const FString OpLower = Operation.ToString().TrimStartAndEnd().ToLower();
	const FName DoorObjId = AffordanceComponent->ObjectId.IsNone() ? GetFName() : AffordanceComponent->ObjectId;

	bool bIsAuthorized = DoorOwnerNPCId.IsNone();
	if (!bIsAuthorized && !CallerEntityId.IsNone() && CallerEntityId == DoorOwnerNPCId) bIsAuthorized = true;
	if (!bIsAuthorized && IsValid(CallerActor))
	{
		if (const APawn* CallerPawn = Cast<APawn>(CallerActor); IsValid(CallerPawn) && CallerPawn->IsPlayerControlled())
		{
			bIsAuthorized = true;
		}
		else if (const UEGA_AgentComponent* CallerAgent = CallerActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			const bool bIsTownGuard = CallerAgent->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard)
				|| (IsValid(CallerAgent->CharacterCard) && CallerAgent->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_TownGuard));
			if (CallerAgent->ResolveEffectiveNPCId() == DoorOwnerNPCId || bIsTownGuard)
			{
				bIsAuthorized = true;
			}
		}
	}

	InOutResult.bHandled = true;

	if (OpLower == TEXT("open") || OpLower.IsEmpty())
	{
		if (AffordanceComponent->bIsLocked && !bIsAuthorized)
		{
			InOutResult.bSucceeded = false;
			InOutResult.bIsOpen = false;
			InOutResult.bIsLocked = true;
			InOutResult.ErrorCode = TEXT("DoorLocked");
			InOutResult.Detail = FString::Printf(
				TEXT("Door '%s' is locked (owner=%s); unauthorized caller cannot open it."),
				*DoorObjId.ToString(),
				*DoorOwnerNPCId.ToString());
			return false;
		}

		if (AffordanceComponent->bIsLocked)
		{
			AffordanceComponent->SetLockedAuthoritative(false);
			bUnlockedForActiveVisit = true;
		}
		AffordanceComponent->SetOpenAuthoritative(true);
		bDoorSwungOpen = true;
		ApplyPropVisualState();
		RefreshInteractionPrompt();
		ForceNetUpdate();

		InOutResult.bSucceeded = true;
		InOutResult.bIsOpen = true;
		InOutResult.bIsLocked = false;
		InOutResult.Detail = FString::Printf(TEXT("Opened door '%s'."), *DoorObjId.ToString());
		return true;
	}

	if (OpLower == TEXT("close"))
	{
		AffordanceComponent->SetOpenAuthoritative(false);
		bDoorSwungOpen = false;
		ApplyPropVisualState();
		RefreshInteractionPrompt();
		ForceNetUpdate();

		InOutResult.bSucceeded = true;
		InOutResult.bIsOpen = false;
		InOutResult.bIsLocked = AffordanceComponent->bIsLocked;
		InOutResult.Detail = FString::Printf(TEXT("Closed door '%s'."), *DoorObjId.ToString());
		return true;
	}

	if (OpLower == TEXT("unlock") || OpLower == TEXT("lock"))
	{
		const bool bShouldLock = (OpLower == TEXT("lock"));
		if (!bIsAuthorized)
		{
			InOutResult.bSucceeded = false;
			InOutResult.bIsOpen = bDoorSwungOpen || AffordanceComponent->bIsOpen;
			InOutResult.bIsLocked = AffordanceComponent->bIsLocked;
			InOutResult.ErrorCode = TEXT("DoorLocked");
			InOutResult.Detail = FString::Printf(
				TEXT("Caller lacks key/authority to %s door '%s'."),
				bShouldLock ? TEXT("lock") : TEXT("unlock"),
				*DoorObjId.ToString());
			return false;
		}

		AffordanceComponent->SetLockedAuthoritative(bShouldLock);
		bUnlockedForActiveVisit = !bShouldLock;
		if (bShouldLock)
		{
			AffordanceComponent->SetOpenAuthoritative(false);
			bDoorSwungOpen = false;
		}
		ApplyPropVisualState();
		RefreshInteractionPrompt();
		ForceNetUpdate();

		InOutResult.bSucceeded = true;
		InOutResult.bIsOpen = bDoorSwungOpen || AffordanceComponent->bIsOpen;
		InOutResult.bIsLocked = bShouldLock;
		InOutResult.Detail = FString::Printf(
			TEXT("%s door '%s'."),
			bShouldLock ? TEXT("Locked") : TEXT("Unlocked"),
			*DoorObjId.ToString());
		return true;
	}

	InOutResult.bSucceeded = false;
	InOutResult.bIsOpen = bDoorSwungOpen || AffordanceComponent->bIsOpen;
	InOutResult.bIsLocked = AffordanceComponent->bIsLocked;
	InOutResult.ErrorCode = TEXT("UnsupportedDoorOperation");
	InOutResult.Detail = FString::Printf(TEXT("Unsupported door operation '%s'."), *Operation.ToString());
	return false;
}

void ACB_EGAMicroTownSmartPropActor::HandleOwnerShopInventoryChanged()
{
	if (!HasAuthority() || bSyncingVisibleStock) return;
	SyncVisibleStockFromOwnerNI();
}

void ACB_EGAMicroTownSmartPropActor::SyncVisibleStockFromOwnerNI()
{
	if (!HasAuthority() || bSyncingVisibleStock || !bEnableVisibleStock || OwnerShopNPCId.IsNone() || !StockItemTag.IsValid()) return;

	UNI_InventoryBaseComponent* OwnerInv = CB_MicroTownInternal::FindShopOwnerInventory(GetWorld(), OwnerShopNPCId);
	if (!IsValid(OwnerInv)) return;

	bool bOwnerDead = false;
	bool bOwnerKO = false;
	CB_MicroTownInternal::IsShopOwnerIncapacitatedOrClosed(
		GetWorld(), OwnerShopNPCId, AffordanceComponent, bOwnerDead, bOwnerKO);
	if (bOwnerDead || !OwnerInv->IsShopInventory()) return;

	TGuardValue<bool> SyncGuard(bSyncingVisibleStock, true);

	if (BoundOwnerShopInventory.Get() != OwnerInv)
	{
		if (UNI_InventoryBaseComponent* OldInv = BoundOwnerShopInventory.Get(); IsValid(OldInv))
		{
			OldInv->OnInventoryViewChanged.RemoveDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandleOwnerShopInventoryChanged);
		}
		BoundOwnerShopInventory = OwnerInv;
		OwnerInv->OnInventoryViewChanged.AddUniqueDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandleOwnerShopInventoryChanged);
	}

	const int32 RealOwnerQty = FMath::Max(0, OwnerInv->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact));
	const int32 NewVisualCount = (MaxVisualStock > 0) ? FMath::Clamp(RealOwnerQty, 0, MaxVisualStock) : RealOwnerQty;
	VisualStockCount = NewVisualCount;

	if (IsValid(PropStockInventoryComponent))
	{
		const int32 CurPropQty = PropStockInventoryComponent->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact);
		if (CurPropQty < NewVisualCount)
		{
			PropStockInventoryComponent->TryAddItemByTag(StockItemTag, NewVisualCount - CurPropQty);
		}
		else if (CurPropQty > NewVisualCount)
		{
			PropStockInventoryComponent->TryRemoveItemByTag(StockItemTag, CurPropQty - NewVisualCount, ENI_InventoryTagMatch::Exact);
		}
	}

	if (IsValid(AffordanceComponent))
	{
		const int32 TrackedMax = FMath::Max(FMath::Max(1, MaxVisualStock), RealOwnerQty);
		AffordanceComponent->SetTrackedStockAuthoritative(RealOwnerQty, TrackedMax);
	}

	SyncStockSlotMeshVisibility();
	RefreshInteractionPrompt();
	ForceNetUpdate();
}

FName ACB_EGAMicroTownSmartPropActor::GetStationObjectId() const
{
	if (IsValid(AffordanceComponent) && !AffordanceComponent->ObjectId.IsNone()) return AffordanceComponent->ObjectId;
	return GetFName();
}

FText ACB_EGAMicroTownSmartPropActor::GetStationDisplayName() const
{
	if (!OverheadLabelText.IsEmpty()) return OverheadLabelText;
	if (IsValid(AffordanceComponent) && !AffordanceComponent->DisplayName.IsEmpty()) return AffordanceComponent->DisplayName;
	return FText::FromName(GetStationObjectId());
}

FName ACB_EGAMicroTownSmartPropActor::GetStationOwnerEntityId() const
{
	if (IsValid(AffordanceComponent) && !AffordanceComponent->OwnerEntityId.IsNone()) return AffordanceComponent->OwnerEntityId;
	return OwnerShopNPCId;
}

void ACB_EGAMicroTownSmartPropActor::GetStationRecipes(TArray<FEGA_StationRecipeSpec>& OutRecipes) const
{
	if (!StationRecipes.IsEmpty())
	{
		OutRecipes = StationRecipes;
		return;
	}
	if (IsValid(AffordanceComponent))
	{
		OutRecipes = AffordanceComponent->StationRecipes;
		return;
	}
	OutRecipes.Reset();
}

bool ACB_EGAMicroTownSmartPropActor::CanActorExecuteStationRecipe(
	const AActor* Actor,
	FName ActorEntityId,
	FName RecipeId,
	FString& OutErrorCode,
	FString& OutBlockedReason) const
{
	OutErrorCode.Reset();
	OutBlockedReason.Reset();

	if (!IsValid(Actor))
	{
		OutErrorCode = TEXT("InvalidActor");
		OutBlockedReason = TEXT("操作者无效。");
		return false;
	}

	TArray<FEGA_StationRecipeSpec> Recipes;
	GetStationRecipes(Recipes);
	const FEGA_StationRecipeSpec* FoundRecipe = nullptr;
	for (const FEGA_StationRecipeSpec& Candidate : Recipes)
	{
		if (Candidate.RecipeId == RecipeId || Candidate.RecipeId.ToString().Equals(RecipeId.ToString(), ESearchCase::IgnoreCase))
		{
			FoundRecipe = &Candidate;
			break;
		}
	}
	if (!FoundRecipe && RecipeId.IsNone() && Recipes.Num() == 1) FoundRecipe = &Recipes[0];
	if (!FoundRecipe)
	{
		OutErrorCode = TEXT("UnknownRecipe");
		OutBlockedReason = FString::Printf(TEXT("工位未声明配方 '%s'。"), *RecipeId.ToString());
		return false;
	}

	constexpr float MaxStationOperateDistanceCm = 350.0f;
	const float DistCm = FVector::Dist(Actor->GetActorLocation(), GetActorLocation());
	if (DistCm > MaxStationOperateDistanceCm)
	{
		OutErrorCode = TEXT("TooFarFromStation");
		OutBlockedReason = FString::Printf(TEXT("距离工位过远（%.0fcm > 350cm），请先靠近工位。"), DistCm);
		return false;
	}

	if (IsValid(AffordanceComponent) && AffordanceComponent->IsOccupied())
	{
		const AActor* Occupant = AffordanceComponent->GetCurrentOccupantActor();
		if (IsValid(Occupant) && Occupant != Actor)
		{
			OutErrorCode = TEXT("StationOccupied");
			OutBlockedReason = TEXT("该工位正被他人占用，请稍候。");
			return false;
		}
	}

	const FName CallerId = CB_MicroTownInternal::ResolveStationCallerEntityId(Actor, ActorEntityId);
	const FName OwnerId = GetStationOwnerEntityId();
	const EEGA_OwnershipNorm Norm = IsValid(AffordanceComponent) ? AffordanceComponent->OwnershipNorm : EEGA_OwnershipNorm::PublicFree;
	if (FoundRecipe->bRequiresOwnerOrStandingAuthorization && !OwnerId.IsNone() && Norm != EEGA_OwnershipNorm::PublicFree)
	{
		bool bAuthorized = (!CallerId.IsNone() && CallerId == OwnerId);
		if (!bAuthorized && IsValid(AffordanceComponent) && !AffordanceComponent->RequiredKnowledgeTags.IsEmpty())
		{
			bAuthorized = AffordanceComponent->DoesActorHaveRequiredProfession(Actor);
		}
		if (!bAuthorized)
		{
			if (const UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(GetWorld()))
			{
				const double NowSimHours = CB_MicroTownInternal::ResolveCurrentSimTimeHours(this);
				const FName StationId = GetStationObjectId();
				bAuthorized = Harness->HasActiveStandingAuthorization(
					CallerId, OwnerId, StationId, FoundRecipe->RequiredVerb, NowSimHours);
			}
		}
		if (!bAuthorized)
		{
			OutErrorCode = TEXT("UnauthorizedStationOwnerRequired");
			OutBlockedReason = FString::Printf(
				TEXT("私人设施归属 %s，未获归属人或其签字的借用授权无法使用（可对话商谈借用契约）。"),
				*OwnerId.ToString());
			return false;
		}
	}

	const UNI_InventoryBaseComponent* CallerInv = CB_MicroTownInternal::ResolveMainInventoryComponent(const_cast<AActor*>(Actor));
	if (!IsValid(CallerInv))
	{
		OutErrorCode = TEXT("NoCallerInventory");
		OutBlockedReason = TEXT("未找到角色背包组件。");
		return false;
	}

	for (const FEGA_StationRecipeInput& Input : FoundRecipe->Inputs)
	{
		if (!Input.ItemTag.IsValid() || Input.Quantity <= 0) continue;
		const int32 OwnedQty = CallerInv->GetItemCountByTag(Input.ItemTag, ENI_InventoryTagMatch::Exact);
		if (OwnedQty < Input.Quantity)
		{
			const FText ItemLabel = OakhavenTags::GetItemDisplayName(Input.ItemTag);
			OutErrorCode = TEXT("InsufficientIngredients");
			OutBlockedReason = FString::Printf(
				TEXT("原料不足：需要 %s x%d（当前拥有 %d）。"),
				*(ItemLabel.IsEmpty() ? FText::FromName(Input.ItemTag.GetTagName()) : ItemLabel).ToString(),
				Input.Quantity,
				OwnedQty);
			return false;
		}
	}

	return true;
}

FEGA_StationExecutionResult ACB_EGAMicroTownSmartPropActor::ExecuteStationRecipeAuthoritative(
	AActor* Actor,
	FName ActorEntityId,
	FName RecipeId,
	int32 BatchCount)
{
	FEGA_StationExecutionResult Result;
	Result.RecipeId = RecipeId;

	if (!HasAuthority())
	{
		Result.ErrorCode = TEXT("NoServerAuthority");
		Result.Detail = TEXT("只能在服务端执行工位配方制作。");
		return Result;
	}

	const int32 SafeBatch = FMath::Clamp(BatchCount, 1, 10);
	FString ErrorCode;
	FString BlockedReason;
	if (!CanActorExecuteStationRecipe(Actor, ActorEntityId, RecipeId, ErrorCode, BlockedReason))
	{
		Result.ErrorCode = ErrorCode;
		Result.Detail = BlockedReason;
		return Result;
	}

	TArray<FEGA_StationRecipeSpec> Recipes;
	GetStationRecipes(Recipes);
	const FEGA_StationRecipeSpec* FoundRecipe = nullptr;
	for (const FEGA_StationRecipeSpec& Candidate : Recipes)
	{
		if (Candidate.RecipeId == RecipeId || Candidate.RecipeId.ToString().Equals(RecipeId.ToString(), ESearchCase::IgnoreCase))
		{
			FoundRecipe = &Candidate;
			break;
		}
	}
	if (!FoundRecipe && RecipeId.IsNone() && Recipes.Num() == 1) FoundRecipe = &Recipes[0];
	if (!FoundRecipe)
	{
		Result.ErrorCode = TEXT("UnknownRecipe");
		Result.Detail = TEXT("未找到指定配方。");
		return Result;
	}

	Result.RecipeId = FoundRecipe->RecipeId;
	Result.OutputItemTag = FoundRecipe->OutputItemTag;

	UNI_InventoryBaseComponent* CallerInv = CB_MicroTownInternal::ResolveMainInventoryComponent(Actor);
	if (!IsValid(CallerInv))
	{
		Result.ErrorCode = TEXT("NoCallerInventory");
		Result.Detail = TEXT("未找到角色背包组件。");
		return Result;
	}

	for (const FEGA_StationRecipeInput& Input : FoundRecipe->Inputs)
	{
		if (!Input.ItemTag.IsValid() || Input.Quantity <= 0) continue;
		const int32 NeededQty = Input.Quantity * SafeBatch;
		const int32 OwnedQty = CallerInv->GetItemCountByTag(Input.ItemTag, ENI_InventoryTagMatch::Exact);
		if (OwnedQty < NeededQty)
		{
			Result.ErrorCode = TEXT("InsufficientIngredients");
			Result.Detail = FString::Printf(TEXT("批量制作原料不足（需要 %d，拥有 %d）。"), NeededQty, OwnedQty);
			return Result;
		}
	}

	TArray<TPair<FGameplayTag, int32>> DeductedInputs;
	auto RollbackInputs = [&]()
	{
		for (const TPair<FGameplayTag, int32>& Pair : DeductedInputs)
		{
			CallerInv->TryAddItemByTag(Pair.Key, Pair.Value);
		}
	};

	for (const FEGA_StationRecipeInput& Input : FoundRecipe->Inputs)
	{
		if (!Input.ItemTag.IsValid() || Input.Quantity <= 0) continue;
		const int32 NeededQty = Input.Quantity * SafeBatch;
		const FNI_InventoryOperationResult RemRes = CallerInv->TryRemoveItemByTag(
			Input.ItemTag, NeededQty, ENI_InventoryTagMatch::Exact);
		if (RemRes.ChangedQuantity > 0)
		{
			DeductedInputs.Emplace(Input.ItemTag, RemRes.ChangedQuantity);
		}
		if (!RemRes.bSuccess || RemRes.ChangedQuantity < NeededQty || RemRes.RemainingQuantity > 0)
		{
			RollbackInputs();
			Result.ErrorCode = TEXT("FailedToConsumeIngredients");
			Result.Detail = TEXT("扣除制作原料失败，已完整回滚。");
			return Result;
		}
	}

	const int32 TotalOutputQty = FMath::Max(1, FoundRecipe->OutputQuantity) * SafeBatch;
	const int32 OutputCountBefore = CallerInv->GetItemCountByTag(FoundRecipe->OutputItemTag, ENI_InventoryTagMatch::Exact);
	const FNI_InventoryOperationResult AddRes = CallerInv->TryAddItemByTag(FoundRecipe->OutputItemTag, TotalOutputQty);
	if (!AddRes.bSuccess || AddRes.ChangedQuantity < TotalOutputQty || AddRes.RemainingQuantity > 0)
	{
		const int32 OutputCountAfter = CallerInv->GetItemCountByTag(FoundRecipe->OutputItemTag, ENI_InventoryTagMatch::Exact);
		const int32 PartiallyAddedQty = FMath::Max(AddRes.ChangedQuantity, FMath::Max(0, OutputCountAfter - OutputCountBefore));
		if (PartiallyAddedQty > 0)
		{
			CallerInv->TryRemoveItemByTag(FoundRecipe->OutputItemTag, PartiallyAddedQty, ENI_InventoryTagMatch::Exact);
		}
		RollbackInputs();
		Result.ErrorCode = TEXT("InventoryFullOrGrantFailed");
		Result.Detail = FString::Printf(
			TEXT("背包空间不足，无法完整收取成品（需要 %d，仅容纳 %d），已撤销部分产出并退回全部原料。"),
			TotalOutputQty,
			PartiallyAddedQty);
		return Result;
	}

	const FName CallerId = CB_MicroTownInternal::ResolveStationCallerEntityId(Actor, ActorEntityId);
	const FName OwnerId = GetStationOwnerEntityId();
	const FName StationId = GetStationObjectId();
	const double NowSimHours = CB_MicroTownInternal::ResolveCurrentSimTimeHours(this);

	bPropActivated = true;
	ApplyPropVisualState();
	RefreshInteractionPrompt();
	ForceNetUpdate();

	// Single-source authoritative CraftOutput receipt (Zero Double-Receipt Rule) + StandingAuthorization consumption.
	FGuid ReceiptGuid = FGuid::NewGuid();
	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(GetWorld()))
	{
		if (!OwnerId.IsNone() && CallerId != OwnerId)
		{
			FGuid ValidatedAuthId;
			if (Harness->HasActiveStandingAuthorization(
				CallerId, OwnerId, StationId, FoundRecipe->RequiredVerb, NowSimHours, &ValidatedAuthId)
				&& ValidatedAuthId.IsValid())
			{
				Harness->ConsumeStandingAuthorizationById(ValidatedAuthId);
			}
		}

		FEGA_WorldActionReceipt Receipt;
		Receipt.ReceiptId = ReceiptGuid;
		Receipt.Kind = EEGA_WorldReceiptKind::CraftOutput;
		Receipt.ActorEntityId = CallerId;
		Receipt.CounterpartyEntityId = OwnerId;
		Receipt.ObjectOrItemId = FoundRecipe->OutputItemTag.GetTagName();
		Receipt.Quantity = TotalOutputQty;
		Receipt.SimTimeHours = NowSimHours;
		Receipt.Summary = FString::Printf(
			TEXT("%s executed %s at %s -> %s x%d"),
			*CallerId.ToString(),
			*FoundRecipe->RecipeId.ToString(),
			*StationId.ToString(),
			*FoundRecipe->OutputItemTag.GetTagName().ToString(),
			TotalOutputQty);
		Harness->EmitWorldActionReceipt(Receipt);
	}

	const FText OutputLabel = OakhavenTags::GetItemDisplayName(FoundRecipe->OutputItemTag);
	Result.bSucceeded = true;
	Result.OutputQuantity = TotalOutputQty;
	Result.EmittedReceiptId = ReceiptGuid;
	Result.Detail = FString::Printf(
		TEXT("制作成功！在【%s】产出【%s】x%d，已放入背包并签发权威回执。"),
		*GetStationDisplayName().ToString(),
		*(OutputLabel.IsEmpty() ? FText::FromName(FoundRecipe->OutputItemTag.GetTagName()) : OutputLabel).ToString(),
		TotalOutputQty);

	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(GetWorld()))
	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("actor"), CallerId.ToString());
		Extra.Add(TEXT("station"), StationId.ToString());
		Extra.Add(TEXT("recipe"), FoundRecipe->RecipeId.ToString());
		Extra.Add(TEXT("output_tag"), FoundRecipe->OutputItemTag.GetTagName().ToString());
		Extra.Add(TEXT("output_qty"), FString::FromInt(TotalOutputQty));
		Extra.Add(TEXT("receipt_id"), ReceiptGuid.ToString(EGuidFormats::DigitsWithHyphens));
		TelemetrySub->EmitEvent(TEXT("station_execute_recipe"), StationId, Result.Detail, Extra);
	}

	return Result;
}

void ACB_EGAMicroTownSmartPropActor::ConfigureParameterizedStation(
	FName InToolsetId,
	FName InOwnerEntityId,
	bool bPrivateOwned,
	const TArray<FEGA_StationRecipeSpec>& InRecipes)
{
	StationRecipes = InRecipes;
	if (!IsValid(AffordanceComponent)) return;

	AffordanceComponent->StationRecipes = InRecipes;
	if (!InOwnerEntityId.IsNone()) AffordanceComponent->OwnerEntityId = InOwnerEntityId;
	AffordanceComponent->OwnershipNorm = bPrivateOwned
		? EEGA_OwnershipNorm::PrivateOwned
		: EEGA_OwnershipNorm::PublicFree;

	for (const FEGA_StationRecipeSpec& Recipe : InRecipes)
	{
		if (!Recipe.RequiredVerb.IsNone()) AffordanceComponent->SupportedActions.AddUnique(Recipe.RequiredVerb);
	}

	const FName EffectiveToolsetId = InToolsetId.IsNone() ? FName(TEXT("Station_Kitchen")) : InToolsetId;
	AffordanceComponent->StationToolsetId = EffectiveToolsetId;
	AffordanceComponent->StationToolsetMountRadiusCm = 350.0f;
	UCB_EGADomainToolsets::AttachParameterizedStationToolset(AffordanceComponent, EffectiveToolsetId);
}

void ACB_EGAMicroTownSmartPropActor::ConfigurePerishableStock(float InPerishAfterSimHours)
{
	bPerishableStock = true;
	PerishAfterSimHours = FMath::Max(0.5f, InPerishAfterSimHours);
	bStockSpoiled = false;
	PerishDeadlineSimHours = -1.0;
}

bool ACB_EGAMicroTownSmartPropActor::EvaluatePerishableSpoilageAuthoritative(double ExplicitSimHours)
{
	if (!HasAuthority() || !bPerishableStock || bStockSpoiled) return false;

	const double NowHours = (ExplicitSimHours >= 0.0)
		? ExplicitSimHours
		: CB_MicroTownInternal::ResolveCurrentSimTimeHours(this);
	if (PerishDeadlineSimHours <= 0.0)
	{
		PerishDeadlineSimHours = NowHours + static_cast<double>(FMath::Max(0.5f, PerishAfterSimHours));
		return false;
	}
	if (NowHours < PerishDeadlineSimHours) return false;

	bStockSpoiled = true;
	VisualStockCount = 0;
	if (IsValid(PropStockInventoryComponent) && StockItemTag.IsValid())
	{
		const int32 CurQty = PropStockInventoryComponent->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact);
		if (CurQty > 0) PropStockInventoryComponent->TryRemoveItemByTag(StockItemTag, CurQty, ENI_InventoryTagMatch::Exact);
	}
	if (IsValid(AffordanceComponent))
	{
		AffordanceComponent->SetTrackedStockAuthoritative(0, MaxVisualStock);
	}
	SyncStockSlotMeshVisibility();
	RefreshInteractionPrompt();
	ForceNetUpdate();
	return true;
}

float ACB_EGAMicroTownSmartPropActor::GetRemainingFreshnessSimHours() const
{
	if (!bPerishableStock || bStockSpoiled) return 0.0f;
	if (PerishDeadlineSimHours <= 0.0) return PerishAfterSimHours;
	const double NowHours = CB_MicroTownInternal::ResolveCurrentSimTimeHours(this);
	return static_cast<float>(FMath::Max(0.0, PerishDeadlineSimHours - NowHours));
}

void ACB_EGAMicroTownSmartPropActor::BeginPlay()
{
	Super::BeginPlay();

	RefreshPropGeometryAndInteractionBounds();

	if (IsValid(PropInteractable))
	{
		PropInteractable->OnInteract.AddUniqueDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandlePropInteracted);
	}

	if (IsValid(AffordanceComponent))
	{
		// Auto-hydrate default parameterized recipes for Tavern Stove / Forge Workbench so both rebaked & legacy maps work seamlessly.
		const FString ObjStr = AffordanceComponent->ObjectId.ToString();
		if (StationRecipes.IsEmpty() && !AffordanceComponent->StationRecipes.IsEmpty())
		{
			StationRecipes = AffordanceComponent->StationRecipes;
		}
		else if (StationRecipes.IsEmpty()
			&& ((AffordanceComponent->InteractableTag == EGA_Tags::Interactable_Stove && !ObjStr.Contains(TEXT("Bonfire"), ESearchCase::IgnoreCase))
				|| ObjStr.Contains(TEXT("Stove_HearthTavern"), ESearchCase::IgnoreCase)
				|| ObjStr.Contains(TEXT("Stove_Tavern"), ESearchCase::IgnoreCase)))
		{
			FEGA_StationRecipeSpec BakeBread;
			BakeBread.RecipeId = FName(TEXT("bake_rye_bread"));
			BakeBread.DisplayName = FText::FromString(TEXT("烤制黑麦面包"));
			BakeBread.RequiredVerb = FName(TEXT("bake"));
			FEGA_StationRecipeInput FlourIn;
			FlourIn.ItemTag = OakhavenTags::Item_Flour;
			FlourIn.Quantity = 1;
			BakeBread.Inputs.Add(FlourIn);
			BakeBread.OutputItemTag = OakhavenTags::Item_Food_Bread;
			BakeBread.OutputQuantity = 2;
			BakeBread.WorkDurationSeconds = 4.0f;
			BakeBread.bRequiresOwnerOrStandingAuthorization = true;
			BakeBread.DefaultRentalFeeCoins = 6;
			StationRecipes.Add(BakeBread);

			FEGA_StationRecipeSpec CookStew;
			CookStew.RecipeId = FName(TEXT("cook_hearty_stew"));
			CookStew.DisplayName = FText::FromString(TEXT("烹制酒馆热炖肉"));
			CookStew.RequiredVerb = FName(TEXT("cook"));
			FEGA_StationRecipeInput CheeseIn;
			CheeseIn.ItemTag = OakhavenTags::Item_Food_Cheese;
			CheeseIn.Quantity = 1;
			CookStew.Inputs.Add(CheeseIn);
			CookStew.OutputItemTag = OakhavenTags::Item_Food_HeartyStew;
			CookStew.OutputQuantity = 2;
			CookStew.WorkDurationSeconds = 5.0f;
			CookStew.bRequiresOwnerOrStandingAuthorization = true;
			CookStew.DefaultRentalFeeCoins = 8;
			StationRecipes.Add(CookStew);
		}
		else if (StationRecipes.IsEmpty()
			&& (AffordanceComponent->InteractableTag == EGA_Tags::Interactable_Workbench
				|| ObjStr.Contains(TEXT("Workbench_Forge"), ESearchCase::IgnoreCase)))
		{
			FEGA_StationRecipeSpec ForgeIngot;
			ForgeIngot.RecipeId = FName(TEXT("forge_iron_ingot"));
			ForgeIngot.DisplayName = FText::FromString(TEXT("锻造精铁锭"));
			ForgeIngot.RequiredVerb = FName(TEXT("forge"));
			FEGA_StationRecipeInput CoalIn;
			CoalIn.ItemTag = OakhavenTags::Item_Coal;
			CoalIn.Quantity = 1;
			ForgeIngot.Inputs.Add(CoalIn);
			ForgeIngot.OutputItemTag = OakhavenTags::Item_IronIngot;
			ForgeIngot.OutputQuantity = 1;
			ForgeIngot.WorkDurationSeconds = 5.0f;
			ForgeIngot.bRequiresOwnerOrStandingAuthorization = true;
			ForgeIngot.DefaultRentalFeeCoins = 10;
			StationRecipes.Add(ForgeIngot);
		}
		if (!StationRecipes.IsEmpty())
		{
			AffordanceComponent->StationRecipes = StationRecipes;
			for (const FEGA_StationRecipeSpec& Recipe : StationRecipes)
			{
				if (!Recipe.RequiredVerb.IsNone()) AffordanceComponent->SupportedActions.AddUnique(Recipe.RequiredVerb);
			}
		}

		PopulateSemanticAffordanceMetadata();

		AffordanceStateChangedHandle = AffordanceComponent->OnAffordanceStateChanged.AddUObject(
			this, &ACB_EGAMicroTownSmartPropActor::HandleAffordanceStateChanged);
		StationToolInvokedHandle = AffordanceComponent->OnStationToolInvokedNative.AddUObject(
			this, &ACB_EGAMicroTownSmartPropActor::HandleStationToolInvoked);

		if (HasAuthority())
		{
			if (!bEnableTimePeriodSkip)
			{
				AffordanceComponent->EnsureRuntimeSmartObjectRegistered();
			}
			bDoorSwungOpen = AffordanceComponent->bIsOpen;
		}
	}

	if (bEnableVisibleStock)
	{
		if (HasAuthority())
		{
			if (IsValid(PropStockInventoryComponent) && StockItemTag.IsValid() && VisualStockCount > 0)
			{
				if (PropStockInventoryComponent->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact) == 0)
				{
					PropStockInventoryComponent->TryAddItemByTag(StockItemTag, VisualStockCount);
				}
			}
			if (IsValid(AffordanceComponent))
			{
				AffordanceComponent->SetTrackedStockAuthoritative(VisualStockCount, MaxVisualStock);
			}
		}
		SyncStockSlotMeshVisibility();
		if (HasAuthority() && !OwnerShopNPCId.IsNone())
		{
			if (UWorld* World = GetWorld())
			{
				TWeakObjectPtr<ACB_EGAMicroTownSmartPropActor> WeakSelf(this);
				World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateLambda([WeakSelf]()
				{
					if (ACB_EGAMicroTownSmartPropActor* StrongSelf = WeakSelf.Get()) StrongSelf->SyncVisibleStockFromOwnerNI();
				}));
			}
		}
	}

	ConfigureAutoNPCDoorSensor(/*bUpdateRuntimeBindings=*/true);

	const bool bIsDoorProp = IsValid(AffordanceComponent) && AffordanceComponent->InteractableTag == EGA_Tags::Interactable_Door;
	if (HasAuthority() && bPerishableStock && PerishDeadlineSimHours <= 0.0)
	{
		PerishDeadlineSimHours = CB_MicroTownInternal::ResolveCurrentSimTimeHours(this)
			+ static_cast<double>(FMath::Max(0.5f, PerishAfterSimHours));
	}
	if (bEnableTimePeriodSkip || bIsDoorProp || bPerishableStock)
	{
		if (UUDSC_TimeWeatherComponent* TimeComp = CB_MicroTownInternal::ResolveTimeWeatherComponent(this))
		{
			BoundTimeWeatherComponent = TimeComp;
			TimeHourChangedHandle = TimeComp->OnHourChangedNative.AddUObject(
				this, &ACB_EGAMicroTownSmartPropActor::HandleObservedHourChanged);
		}
	}

	if (HasAuthority())
	{
		CB_MicroTownInternal::EnsureHarnessSmartObjectBuyBound(GetWorld());
	}

	RefreshInteractionPrompt();
	ApplyPropVisualState(/*bSnapDoorImmediate=*/true);
}

void ACB_EGAMicroTownSmartPropActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CB_MicroTownInternal::PruneStaleHarnessBuyHandles();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutoCloseDoorTimerHandle);
	}
	if (IsValid(AutoNPCDoorSensorBox))
	{
		AutoNPCDoorSensorBox->OnComponentBeginOverlap.RemoveDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandleAutoNPCDoorBeginOverlap);
		AutoNPCDoorSensorBox->OnComponentEndOverlap.RemoveDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandleAutoNPCDoorEndOverlap);
	}
	if (IsValid(PropInteractable))
	{
		PropInteractable->OnInteract.RemoveDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandlePropInteracted);
	}
	if (IsValid(AffordanceComponent) && AffordanceStateChangedHandle.IsValid())
	{
		AffordanceComponent->OnAffordanceStateChanged.Remove(AffordanceStateChangedHandle);
	}
	AffordanceStateChangedHandle.Reset();
	if (IsValid(AffordanceComponent) && StationToolInvokedHandle.IsValid())
	{
		AffordanceComponent->OnStationToolInvokedNative.Remove(StationToolInvokedHandle);
	}
	StationToolInvokedHandle.Reset();
	if (BoundTimeWeatherComponent.IsValid() && TimeHourChangedHandle.IsValid())
	{
		BoundTimeWeatherComponent->OnHourChangedNative.Remove(TimeHourChangedHandle);
	}
	TimeHourChangedHandle.Reset();
	BoundTimeWeatherComponent.Reset();
	if (UNI_InventoryBaseComponent* BoundInv = BoundOwnerShopInventory.Get(); IsValid(BoundInv))
	{
		BoundInv->OnInventoryViewChanged.RemoveDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandleOwnerShopInventoryChanged);
	}
	BoundOwnerShopInventory.Reset();
	Super::EndPlay(EndPlayReason);
}

void ACB_EGAMicroTownSmartPropActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const FGameplayTag Tag = IsValid(AffordanceComponent) ? AffordanceComponent->InteractableTag : FGameplayTag();
	if (!IsValid(PropMeshComponent) || Tag != EGA_Tags::Interactable_Door)
	{
		SetActorTickEnabled(false);
		return;
	}

	const bool bOpen = bDoorSwungOpen || (IsValid(AffordanceComponent) && AffordanceComponent->bIsOpen);
	const float TargetYaw = bOpen ? DoorOpenYawDegrees : 0.0f;
	CurrentDoorYawDeg = FMath::FInterpConstantTo(CurrentDoorYawDeg, TargetYaw, DeltaSeconds, 210.0f);
	PropMeshComponent->SetRelativeRotation(FRotator(0.0f, CurrentDoorYawDeg, 0.0f));

	if (FMath::IsNearlyEqual(CurrentDoorYawDeg, TargetYaw, 0.15f))
	{
		CurrentDoorYawDeg = TargetYaw;
		PropMeshComponent->SetRelativeRotation(FRotator(0.0f, CurrentDoorYawDeg, 0.0f));
		SetActorTickEnabled(false);
	}
}

void ACB_EGAMicroTownSmartPropActor::ConfigureSmartProp(
	FName InObjectId,
	const FText& InDisplayName,
	FGameplayTag InInteractableTag,
	const TArray<FName>& InSupportedActions,
	EEGA_NPCPosture InTargetPosture,
	bool bInRequireSlotClaim,
	UStaticMesh* InMeshAsset,
	const FVector& InMeshScale,
	const FVector& InApproachOffset)
{
	if (IsValid(AffordanceComponent))
	{
		AffordanceComponent->ObjectId = InObjectId;
		AffordanceComponent->DisplayName = InDisplayName;
		AffordanceComponent->InteractableTag = InInteractableTag;
		AffordanceComponent->SupportedActions = InSupportedActions;
		AffordanceComponent->TargetPosture = InTargetPosture;
		AffordanceComponent->bRequireSmartObjectSlotClaim = bInRequireSlotClaim;
		AffordanceComponent->SlotApproachOffset = InApproachOffset;
	}

	if (IsValid(PropMeshComponent))
	{
		if (IsValid(InMeshAsset)) PropMeshComponent->SetStaticMesh(InMeshAsset);
		PropMeshComponent->SetRelativeScale3D(InMeshScale);
	}

	OverheadLabelText = InDisplayName;
	PopulateSemanticAffordanceMetadata();
	RefreshPropGeometryAndInteractionBounds();
	ConfigureAutoNPCDoorSensor(/*bUpdateRuntimeBindings=*/HasActorBegunPlay());
	RefreshInteractionPrompt();
	ApplyPropVisualState(/*bSnapDoorImmediate=*/true);
}

void ACB_EGAMicroTownSmartPropActor::ConfigureVisibleStock(
	FName InItemId,
	FGameplayTag InItemTag,
	int32 InInitialStock,
	int32 InMaxStock,
	int32 InUnitPriceCoins,
	FName InOwnerShopNPCId,
	UStaticMesh* InItemMesh,
	const TArray<FVector>& InLocalOffsets,
	FVector InMeshScale)
{
	bEnableVisibleStock = true;
	StockItemId = InItemId;
	StockItemTag = InItemTag;
	MaxVisualStock = FMath::Max(0, InMaxStock);
	VisualStockCount = FMath::Clamp(InInitialStock, 0, MaxVisualStock);
	UnitPriceCoins = FMath::Max(0, InUnitPriceCoins);
	OwnerShopNPCId = InOwnerShopNPCId;
	StockSlotItemMesh = InItemMesh;
	StockSlotLocalOffsets = InLocalOffsets;
	StockSlotMeshScale = InMeshScale;

	if (!IsValid(InItemMesh) && IsValid(AffordanceComponent) && AffordanceComponent->InteractableTag == EGA_Tags::Interactable_FoodPickup)
	{
		bHideBasePropMeshWhenSoldOut = true;
	}

	if (HasAuthority() && IsValid(AffordanceComponent) && MaxVisualStock > 0)
	{
		AffordanceComponent->SetTrackedStockAuthoritative(VisualStockCount, MaxVisualStock);
	}

	if (HasActorBegunPlay() && HasAuthority())
	{
		if (IsValid(PropStockInventoryComponent) && StockItemTag.IsValid())
		{
			const int32 CurCount = PropStockInventoryComponent->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact);
			if (CurCount < VisualStockCount)
			{
				PropStockInventoryComponent->TryAddItemByTag(StockItemTag, VisualStockCount - CurCount);
			}
			else if (CurCount > VisualStockCount)
			{
				PropStockInventoryComponent->TryRemoveItemByTag(StockItemTag, CurCount - VisualStockCount, ENI_InventoryTagMatch::Exact);
			}
		}
		ForceNetUpdate();
	}

	SyncStockSlotMeshVisibility();
	PopulateSemanticAffordanceMetadata();
	RefreshInteractionPrompt();
}

void ACB_EGAMicroTownSmartPropActor::PopulateSemanticAffordanceMetadata()
{
	if (!IsValid(AffordanceComponent)) return;

	const FName ObjId = AffordanceComponent->ObjectId;
	const FString ObjStr = ObjId.ToString();
	const FGameplayTag Tag = AffordanceComponent->InteractableTag;

	// 1. Resolve logical OwnerEntityId from explicit shop/door owner or MicroTown naming convention.
	if (!OwnerShopNPCId.IsNone())
	{
		AffordanceComponent->OwnerEntityId = OwnerShopNPCId;
	}
	const bool bNoticeBoard = IsTownNoticeBoardProp();
	if (bNoticeBoard)
	{
		bIsTownNoticeBoard = true;
		if (NoticeBoardId.IsNone()) NoticeBoardId = DefaultTownNoticeBoardId;
		AffordanceComponent->OwnerEntityId = NAME_None;
		AffordanceComponent->OwnershipNorm = EEGA_OwnershipNorm::PublicFree;
		AffordanceComponent->RequiredKnowledgeTags.Reset();
		AffordanceComponent->bRequireSmartObjectSlotClaim = false;
		AffordanceComponent->SupportedActions.AddUnique(TEXT("read_board"));
		AffordanceComponent->SupportedActions.AddUnique(TEXT("post_quest"));
		AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_NoticeBoard);
		if (AffordanceComponent->ObjectId == LegacyGuardWatchPostId)
		{
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_WorkShift);
		}
	}
	else if (ObjId == LegacyGuardWatchPostId)
	{
		// Dedicated TownNoticeBoard_01 exists in this world: restore GuardPost_Watch_01 as Roderick's claimable Work SmartObject.
		bIsTownNoticeBoard = false;
		AffordanceComponent->OwnerEntityId = TEXT("NPC_MT_GuardRoderick");
		AffordanceComponent->bRequireSmartObjectSlotClaim = true;
	}
	else if (!DoorOwnerNPCId.IsNone())
	{
		AffordanceComponent->OwnerEntityId = DoorOwnerNPCId;
	}
	else if (AffordanceComponent->OwnerEntityId.IsNone())
	{
		if (ObjStr.Contains(TEXT("Orin"), ESearchCase::IgnoreCase) || ObjStr.Contains(TEXT("Forge"), ESearchCase::IgnoreCase))
		{
			AffordanceComponent->OwnerEntityId = TEXT("NPC_MT_BlacksmithOrin");
		}
		else if (ObjStr.Contains(TEXT("Garrick"), ESearchCase::IgnoreCase) || ObjStr.Contains(TEXT("MarketStall"), ESearchCase::IgnoreCase) || ObjStr.Contains(TEXT("Apple"), ESearchCase::IgnoreCase) || ObjStr.Contains(TEXT("Mill_Flour"), ESearchCase::IgnoreCase))
		{
			AffordanceComponent->OwnerEntityId = TEXT("NPC_MT_MerchantGarrick");
		}
		else if (ObjStr.Contains(TEXT("Tom"), ESearchCase::IgnoreCase) || ObjStr.Contains(TEXT("Tavern"), ESearchCase::IgnoreCase) || ObjStr.Contains(TEXT("Bread"), ESearchCase::IgnoreCase) || ObjStr.Contains(TEXT("Stove"), ESearchCase::IgnoreCase))
		{
			AffordanceComponent->OwnerEntityId = TEXT("NPC_MT_InnkeeperTom");
		}
		else if (ObjStr.Contains(TEXT("Nora"), ESearchCase::IgnoreCase))
		{
			AffordanceComponent->OwnerEntityId = TEXT("NPC_MT_ElderNora");
		}
		else if (ObjStr.Contains(TEXT("Roderick"), ESearchCase::IgnoreCase) || ObjStr.Contains(TEXT("Guard"), ESearchCase::IgnoreCase))
		{
			AffordanceComponent->OwnerEntityId = TEXT("NPC_MT_GuardRoderick");
		}
		else if (ObjStr.Contains(TEXT("Bram"), ESearchCase::IgnoreCase))
		{
			AffordanceComponent->OwnerEntityId = TEXT("NPC_MT_DrunkardBram");
		}
		else if (ObjStr.Contains(TEXT("Player"), ESearchCase::IgnoreCase))
		{
			AffordanceComponent->OwnerEntityId = TEXT("Player_Default");
		}
	}

	// 2. Declare OwnershipNorm cleanly from stock/clearance/owner state.
	const bool bIsMerchantGoods = (bEnableVisibleStock && !OwnerShopNPCId.IsNone())
		|| Tag == EGA_Tags::Interactable_MarketStall
		|| (Tag == EGA_Tags::Interactable_FoodPickup && !AffordanceComponent->OwnerEntityId.IsNone());
	if (bIsMerchantGoods)
	{
		AffordanceComponent->OwnershipNorm = EEGA_OwnershipNorm::MerchantStock;
	}
	else if (!AffordanceComponent->RequiredKnowledgeTags.IsEmpty())
	{
		AffordanceComponent->OwnershipNorm = EEGA_OwnershipNorm::RestrictedAuthority;
	}
	else if (!AffordanceComponent->OwnerEntityId.IsNone()
		&& (Tag == EGA_Tags::Interactable_Bed
			|| Tag == EGA_Tags::Interactable_Chest
			|| Tag == EGA_Tags::Interactable_Door
			|| (Tag == EGA_Tags::Interactable_Stove && !ObjStr.Contains(TEXT("Bonfire"), ESearchCase::IgnoreCase))
			|| !StationRecipes.IsEmpty()
			|| ObjStr.Contains(TEXT("Home"), ESearchCase::IgnoreCase)))
	{
		AffordanceComponent->OwnershipNorm = EEGA_OwnershipNorm::PrivateOwned;
	}
	else
	{
		AffordanceComponent->OwnershipNorm = EEGA_OwnershipNorm::PublicFree;
	}

	// 3. Populate worldview-agnostic SatisfiesNeedTags (strictly registered EGA.Goal.* native tags).
	if (AffordanceComponent->SatisfiesNeedTags.IsEmpty())
	{
		if (Tag == EGA_Tags::Interactable_FoodPickup || ObjStr.Contains(TEXT("Bread"), ESearchCase::IgnoreCase) || ObjStr.Contains(TEXT("Apple"), ESearchCase::IgnoreCase))
		{
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_EatFood);
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_BuySupplies);
		}
		else if (Tag == EGA_Tags::Interactable_MarketStall)
		{
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_BuySupplies);
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_RestockGoods);
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_WorkShift);
		}
		else if (Tag == EGA_Tags::Interactable_Bed)
		{
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_SleepRest);
		}
		else if (Tag == EGA_Tags::Interactable_DiningTable)
		{
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_EatFood);
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_Socialize);
		}
		else if (Tag == EGA_Tags::Interactable_Chair || ObjStr.Contains(TEXT("Bonfire"), ESearchCase::IgnoreCase))
		{
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_Socialize);
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_Idle);
		}
		else if (Tag == EGA_Tags::Interactable_WorkStation || Tag == EGA_Tags::Interactable_Workbench || Tag == EGA_Tags::Interactable_Anvil || Tag == EGA_Tags::Interactable_Stove)
		{
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_WorkShift);
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_RestockGoods);
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_FulfillCommitment);
		}
		else if (Tag == EGA_Tags::Interactable_Well)
		{
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_Socialize);
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_Idle);
		}
		else if (Tag == EGA_Tags::Interactable_Chest)
		{
			AffordanceComponent->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_RestockGoods);
		}
	}

	// 4. Populate lossless SemanticVerbs exposed to `search_world_affordances`.
	if (AffordanceComponent->SemanticVerbs.IsEmpty())
	{
		auto AddVerb = [&](FName VerbName, const FString& Outcome, bool bCrimeIfNonOwner, const FGameplayTagContainer& ReqTags = FGameplayTagContainer())
		{
			FEGA_AffordanceVerbSpec Spec;
			Spec.VerbName = VerbName;
			Spec.OutcomeSummary = Outcome;
			Spec.RequiredTags = ReqTags;
			Spec.bCountsAsCrimeIfNonOwner = bCrimeIfNonOwner;
			AffordanceComponent->SemanticVerbs.Add(MoveTemp(Spec));
		};

		if (bNoticeBoard)
		{
			AddVerb(TEXT("read_board"), TEXT("Inspect public town commissions, requests, and official guard wanted bounties."), false);
			AddVerb(TEXT("post_quest"), TEXT("Post a new public commission or official bounty onto the Town Notice Board."), false);
			if (AffordanceComponent->ObjectId == LegacyGuardWatchPostId)
			{
				AddVerb(TEXT("work"), TEXT("Perform guard watchpost patrol shift near the notice board."), false);
			}
		}
		else if (bIsMerchantGoods)
		{
			AddVerb(TEXT("buy"), FString::Printf(TEXT("Pay %dg to legally acquire stock from %s."), UnitPriceCoins, *AffordanceComponent->DisplayName.ToString()), false);
			AddVerb(TEXT("steal"), FString::Printf(TEXT("Take 1 item without paying (requires proximity <=350cm; witnessed taking is a crime).")), true);
			AddVerb(TEXT("restock"), TEXT("Proprietor restocks or manages merchandise pricing."), false, AffordanceComponent->RequiredKnowledgeTags);
		}
		else if (Tag == EGA_Tags::Interactable_Bed)
		{
			AddVerb(TEXT("sleep"), TEXT("Lie down and recover fatigue/energy."), AffordanceComponent->OwnershipNorm == EEGA_OwnershipNorm::PrivateOwned);
		}
		else if (Tag == EGA_Tags::Interactable_DiningTable || Tag == EGA_Tags::Interactable_Chair || ObjStr.Contains(TEXT("Bonfire"), ESearchCase::IgnoreCase))
		{
			AddVerb(TEXT("sit"), TEXT("Sit down to dine, rest, or converse with nearby villagers."), false);
		}
		else if (Tag == EGA_Tags::Interactable_WorkStation || Tag == EGA_Tags::Interactable_Workbench || Tag == EGA_Tags::Interactable_Anvil || Tag == EGA_Tags::Interactable_Stove)
		{
			AddVerb(TEXT("work"), TEXT("Perform skilled craft/cooking shift and fulfill open commissions."), false, AffordanceComponent->RequiredKnowledgeTags);
		}
		else if (Tag == EGA_Tags::Interactable_Well)
		{
			AddVerb(TEXT("draw_water"), TEXT("Draw fresh water or take a brief midday break."), false);
		}
		else if (Tag == EGA_Tags::Interactable_Door)
		{
			AddVerb(TEXT("open"), TEXT("Open or pass through doorway."), false);
			AddVerb(TEXT("close"), TEXT("Close doorway."), false);
		}
		else if (Tag == EGA_Tags::Interactable_Chest)
		{
			AddVerb(TEXT("open_container"), TEXT("Inspect or transfer stored supplies."), AffordanceComponent->OwnershipNorm == EEGA_OwnershipNorm::PrivateOwned);
		}
	}

	// Always keep merchant `buy` verb summary synchronized with the latest `UnitPriceCoins` (even when `SemanticVerbs`
	// was populated during `ConfigureSmartProp` before `ConfigureVisibleStock` set `UnitPriceCoins`!).
	if (bIsMerchantGoods && !bNoticeBoard)
	{
		const FString UpdatedBuyOutcome = FString::Printf(
			TEXT("Pay %dg to legally acquire stock from %s."),
			UnitPriceCoins,
			*AffordanceComponent->DisplayName.ToString());
		bool bFoundBuyVerb = false;
		for (FEGA_AffordanceVerbSpec& VerbSpec : AffordanceComponent->SemanticVerbs)
		{
			if (VerbSpec.VerbName == TEXT("buy"))
			{
				VerbSpec.OutcomeSummary = UpdatedBuyOutcome;
				VerbSpec.bCountsAsCrimeIfNonOwner = false;
				bFoundBuyVerb = true;
				break;
			}
		}
		if (!bFoundBuyVerb)
		{
			FEGA_AffordanceVerbSpec BuySpec;
			BuySpec.VerbName = TEXT("buy");
			BuySpec.OutcomeSummary = UpdatedBuyOutcome;
			BuySpec.bCountsAsCrimeIfNonOwner = false;
			AffordanceComponent->SemanticVerbs.Insert(MoveTemp(BuySpec), 0);
		}
	}

	if (bEnableVisibleStock && MaxVisualStock > 0 && HasAuthority())
	{
		AffordanceComponent->SetTrackedStockAuthoritative(VisualStockCount, MaxVisualStock);
	}

	ConfigureTier3StationToolsetMetadata();
}

void ACB_EGAMicroTownSmartPropActor::ConfigureTier3StationToolsetMetadata()
{
	if (!IsValid(AffordanceComponent)) return;
	if (!StationRecipes.IsEmpty() && AffordanceComponent->StationRecipes.IsEmpty())
	{
		AffordanceComponent->StationRecipes = StationRecipes;
	}
	if (!AffordanceComponent->StationToolsetId.IsNone() && !AffordanceComponent->StationTools.IsEmpty())
	{
		if (!StationRecipes.IsEmpty() || !AffordanceComponent->StationRecipes.IsEmpty())
		{
			UCB_EGADomainToolsets::AttachParameterizedStationToolset(
				AffordanceComponent,
				AffordanceComponent->StationToolsetId);
		}
		return;
	}

	const FGameplayTag Tag = AffordanceComponent->InteractableTag;
	const FString ObjStr = AffordanceComponent->ObjectId.ToString();

	auto MakeTool = [](const FString& Name, EEGA_ToolAccessMode Mode, const FString& Desc)
	{
		FEGA_ToolSchema Schema;
		Schema.ToolName = Name;
		Schema.AccessMode = Mode;
		Schema.Description = Desc;
		return Schema;
	};

	if (Tag == EGA_Tags::Interactable_MarketStall || ObjStr.Contains(TEXT("MarketStall"), ESearchCase::IgnoreCase))
	{
		AffordanceComponent->StationToolsetId = FName(TEXT("Station_MarketStall"));
		AffordanceComponent->StationToolsetSummary = TEXT("Market stall counter operations (mounted only while near/using stall)");
		AffordanceComponent->StationToolsetMountRadiusCm = 350.0f;
		AffordanceComponent->StationTools.Add(MakeTool(
			TEXT("station_inspect_stall_stock"),
			EEGA_ToolAccessMode::Read,
			TEXT("Read live displayed stock count and unit price on this market stall.")));
		AffordanceComponent->StationTools.Add(MakeTool(
			TEXT("station_restock_display"),
			EEGA_ToolAccessMode::Write,
			TEXT("Replenish displayed stall stock from proprietor supplies.")));
	}
	else if (Tag == EGA_Tags::Interactable_Workbench
		|| Tag == EGA_Tags::Interactable_Anvil
		|| ObjStr.Contains(TEXT("Forge"), ESearchCase::IgnoreCase))
	{
		AffordanceComponent->StationToolsetId = FName(TEXT("Station_ForgeAnvil"));
		AffordanceComponent->StationToolsetSummary = TEXT("Smithy forge/anvil workstation operations (mounted only while near/using forge)");
		AffordanceComponent->StationToolsetMountRadiusCm = 350.0f;
		AffordanceComponent->StationTools.Add(MakeTool(
			TEXT("station_check_forge_status"),
			EEGA_ToolAccessMode::Read,
			TEXT("Check forge availability, active craft occupancy, and hearth readiness.")));
		AffordanceComponent->StationTools.Add(MakeTool(
			TEXT("station_stoke_forge"),
			EEGA_ToolAccessMode::Execute,
			TEXT("Stoke the smithy hearth and prepare the anvil for forging work.")));
		if (!StationRecipes.IsEmpty())
		{
			UCB_EGADomainToolsets::AttachParameterizedStationToolset(AffordanceComponent, FName(TEXT("Station_ForgeAnvil")));
		}
	}
	else if ((Tag == EGA_Tags::Interactable_Stove && !ObjStr.Contains(TEXT("Bonfire"), ESearchCase::IgnoreCase))
		|| (ObjStr.Contains(TEXT("Tavern"), ESearchCase::IgnoreCase) && ObjStr.Contains(TEXT("Stove"), ESearchCase::IgnoreCase)))
	{
		AffordanceComponent->StationToolsetId = FName(TEXT("Station_Kitchen"));
		AffordanceComponent->StationToolsetSummary = TEXT("Tavern hearth cooking & baking station (owner or signed StandingAuthorization required)");
		AffordanceComponent->StationToolsetMountRadiusCm = 350.0f;
		UCB_EGADomainToolsets::AttachParameterizedStationToolset(AffordanceComponent, FName(TEXT("Station_Kitchen")));
	}
	else if (!StationRecipes.IsEmpty())
	{
		UCB_EGADomainToolsets::AttachParameterizedStationToolset(AffordanceComponent, FName(TEXT("Station_Kitchen")));
	}
}

void ACB_EGAMicroTownSmartPropActor::HandleStationToolInvoked(
	AActor* CallerActor,
	UEGA_SmartObjectAffordanceComponent* StationComponent,
	const FString& ToolName,
	const FString& /*ArgsJson*/,
	FEGA_ToolExecutionOutcome& InOutOutcome)
{
	if (!HasAuthority() || !IsValid(StationComponent) || StationComponent != AffordanceComponent) return;
	if (ToolName.Equals(TEXT("station_inspect_recipes"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("station_execute_recipe"), ESearchCase::IgnoreCase))
	{
		return;
	}

	if (!StationComponent->DoesActorHaveRequiredProfession(CallerActor))
	{
		InOutOutcome = FEGA_ToolExecutionOutcome::MakeError(
			TEXT("UnauthorizedStationTool"),
			TEXT("Caller lacks required profession/knowledge clearance for this station."));
		return;
	}

	const FString ObjId = StationComponent->ObjectId.IsNone() ? GetName() : StationComponent->ObjectId.ToString();
	if (ToolName.Equals(TEXT("station_inspect_stall_stock"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("station_check_forge_status"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("station_check_tavern_hearth"), ESearchCase::IgnoreCase))
	{
		const FString ResultJson = FString::Printf(
			TEXT("{\"ok\":true,\"tool\":\"%s\",\"station_id\":\"%s\",\"stock\":%d,\"max_stock\":%d,\"unit_price\":%d,\"occupied\":%s,\"shop_closed\":%s}"),
			*ToolName,
			*ObjId,
			VisualStockCount,
			MaxVisualStock,
			UnitPriceCoins,
			StationComponent->IsOccupied() ? TEXT("true") : TEXT("false"),
			StationComponent->IsShopPermanentlyClosed() ? TEXT("true") : TEXT("false"));
		InOutOutcome = FEGA_ToolExecutionOutcome::MakeSuccess(ResultJson, false);
		return;
	}

	const auto ResolveStationCallerEntityId = [](const AActor* InCaller) -> FName
	{
		if (!IsValid(InCaller)) return NAME_None;
		if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(InCaller))
		{
			if (!TownNPC->NPCId.IsNone()) return TownNPC->NPCId;
		}
		if (const UEGA_AgentComponent* AgentComp = InCaller->FindComponentByClass<UEGA_AgentComponent>())
		{
			const FName EffId = AgentComp->ResolveEffectiveNPCId();
			if (!EffId.IsNone()) return EffId;
		}
		return InCaller->GetFName();
	};

	const auto IsAuthorizedStationOperator = [&](bool bRequireMerchantOwner) -> bool
	{
		if (!IsValid(CallerActor)) return false;
		const FName EffectiveOwnerId = !OwnerShopNPCId.IsNone() ? OwnerShopNPCId : StationComponent->OwnerEntityId;
		const FName CallerId = ResolveStationCallerEntityId(CallerActor);
		if (!EffectiveOwnerId.IsNone())
		{
			return CallerId == EffectiveOwnerId;
		}
		if (bRequireMerchantOwner)
		{
			const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(CallerActor);
			return IsValid(TownNPC) && TownNPC->IsMerchantShopEnabled()
				&& StationComponent->GetCurrentOccupantActor() == CallerActor;
		}
		return StationComponent->GetCurrentOccupantActor() == CallerActor;
	};

	if (ToolName.Equals(TEXT("station_restock_display"), ESearchCase::IgnoreCase))
	{
		if (!IsAuthorizedStationOperator(/*bRequireMerchantOwner=*/true))
		{
			InOutOutcome = FEGA_ToolExecutionOutcome::MakeError(
				TEXT("UnauthorizedStationTool"),
				FString::Printf(TEXT("Only the stall owner may restock station '%s'."), *ObjId));
			return;
		}

		const bool bAdded = bEnableVisibleStock && TryAddStockAuthoritative(1, CallerActor);
		const FString ResultJson = FString::Printf(
			TEXT("{\"ok\":true,\"tool\":\"station_restock_display\",\"station_id\":\"%s\",\"restocked\":%s,\"stock\":%d,\"max_stock\":%d}"),
			*ObjId,
			bAdded ? TEXT("true") : TEXT("false"),
			VisualStockCount,
			MaxVisualStock);
		InOutOutcome = FEGA_ToolExecutionOutcome::MakeSuccess(ResultJson, true);
		return;
	}

	if (ToolName.Equals(TEXT("station_stoke_forge"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("station_prepare_tavern_fare"), ESearchCase::IgnoreCase))
	{
		if (!IsAuthorizedStationOperator(/*bRequireMerchantOwner=*/false))
		{
			InOutOutcome = FEGA_ToolExecutionOutcome::MakeError(
				TEXT("UnauthorizedStationTool"),
				FString::Printf(TEXT("Caller is not authorized to operate station '%s'."), *ObjId));
			return;
		}

		bPropActivated = true;
		ApplyPropVisualState(false);
		ForceNetUpdate();
		const FString ResultJson = FString::Printf(
			TEXT("{\"ok\":true,\"tool\":\"%s\",\"station_id\":\"%s\",\"activated\":true}"),
			*ToolName,
			*ObjId);
		InOutOutcome = FEGA_ToolExecutionOutcome::MakeSuccess(ResultJson, true);
	}
}

bool ACB_EGAMicroTownSmartPropActor::TryConsumeStockAuthoritative(
	int32 Quantity,
	AActor* ConsumerActor,
	bool bGrantToConsumerInventory,
	bool bIsTheft)
{
	if (!HasAuthority()) return false;
	if (!bEnableVisibleStock || Quantity <= 0 || VisualStockCount < Quantity) return false;

	TGuardValue<bool> SyncGuard(bSyncingVisibleStock, true);

	// Atomic consumer bag grant BEFORE decrementing prop stock (rolls back any partial add so stock & items stay conserved).
	if (bGrantToConsumerInventory && IsValid(ConsumerActor) && StockItemTag.IsValid())
	{
		if (UNI_InventoryBaseComponent* ConsumerInv = CB_MicroTownInternal::ResolveMainInventoryComponent(ConsumerActor))
		{
			const int32 CountBefore = ConsumerInv->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact);
			const FNI_InventoryOperationResult AddRes = ConsumerInv->TryAddItemByTag(StockItemTag, Quantity);
			if (!AddRes.bSuccess || AddRes.ChangedQuantity < Quantity || AddRes.RemainingQuantity > 0)
			{
				const int32 CountAfter = ConsumerInv->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact);
				const int32 PartialAdded = FMath::Max(AddRes.ChangedQuantity, FMath::Max(0, CountAfter - CountBefore));
				if (PartialAdded > 0)
				{
					ConsumerInv->TryRemoveItemByTag(StockItemTag, PartialAdded, ENI_InventoryTagMatch::Exact);
				}
				return false;
			}
		}
	}

	VisualStockCount = FMath::Max(0, VisualStockCount - Quantity);

	if (IsValid(PropStockInventoryComponent) && StockItemTag.IsValid())
	{
		PropStockInventoryComponent->TryRemoveItemByTag(StockItemTag, Quantity, ENI_InventoryTagMatch::Exact);
	}

	if (IsValid(AffordanceComponent))
	{
		AffordanceComponent->SetTrackedStockAuthoritative(VisualStockCount, MaxVisualStock);
	}

	SyncStockSlotMeshVisibility();
	RefreshInteractionPrompt();
	ForceNetUpdate();
	OnStockMutated.Broadcast(this, VisualStockCount, MaxVisualStock, ConsumerActor, bIsTheft);
	return true;
}

bool ACB_EGAMicroTownSmartPropActor::TryAddStockAuthoritative(int32 Quantity, AActor* ProducerActor)
{
	if (!HasAuthority()) return false;
	if (!bEnableVisibleStock || Quantity <= 0 || MaxVisualStock <= 0) return false;

	const int32 OldCount = VisualStockCount;
	const int32 NewCount = FMath::Clamp(VisualStockCount + Quantity, 0, MaxVisualStock);
	const int32 AddedDelta = NewCount - OldCount;
	if (AddedDelta <= 0) return false;

	VisualStockCount = NewCount;

	if (IsValid(PropStockInventoryComponent) && StockItemTag.IsValid())
	{
		PropStockInventoryComponent->TryAddItemByTag(StockItemTag, AddedDelta);
	}

	if (IsValid(AffordanceComponent))
	{
		AffordanceComponent->SetTrackedStockAuthoritative(VisualStockCount, MaxVisualStock);
	}

	SyncStockSlotMeshVisibility();
	RefreshInteractionPrompt();
	ForceNetUpdate();
	OnStockMutated.Broadcast(this, VisualStockCount, MaxVisualStock, ProducerActor, false);
	return true;
}

bool ACB_EGAMicroTownSmartPropActor::TryPurchaseStockForNPCAuthoritative(
	AActor* BuyerActor,
	int32 RequestedQuantity,
	int32& OutPurchasedQty,
	int32& OutTotalCost,
	FString& OutReason)
{
	OutPurchasedQty = 0;
	OutTotalCost = 0;
	OutReason.Reset();

	if (!HasAuthority())
	{
		OutReason = TEXT("NoServerAuthority");
		return false;
	}
	if (!IsValid(BuyerActor))
	{
		OutReason = TEXT("InvalidBuyerActor");
		return false;
	}
	if (RequestedQuantity <= 0)
	{
		OutReason = TEXT("InvalidQuantity");
		return false;
	}
	if (!StockItemTag.IsValid())
	{
		OutReason = TEXT("NoPurchasableItemTag");
		return false;
	}
	if (IsValid(AffordanceComponent) && AffordanceComponent->IsShopPermanentlyClosed())
	{
		OutReason = TEXT("ShopPermanentlyClosed");
		return false;
	}
	if (bPerishableStock)
	{
		EvaluatePerishableSpoilageAuthoritative();
		if (bStockSpoiled)
		{
			OutReason = TEXT("StockSpoiled");
			return false;
		}
	}

	UWorld* World = GetWorld();
	UCB_EGATownDirectorWorldSubsystem* Director = IsValid(World) ? UCB_EGATownDirectorWorldSubsystem::Get(World) : nullptr;
	if (!OwnerShopNPCId.IsNone() && IsValid(Director) && Director->IsNPCOrShopPermanentlyHalted(OwnerShopNPCId))
	{
		OutReason = TEXT("ShopPermanentlyClosed");
		return false;
	}

	ACB_EGATownNPCCharacter* OwnerNPC = nullptr;
	if (!OwnerShopNPCId.IsNone())
	{
		if (IsValid(Director)) OwnerNPC = Director->FindTownNPCById(OwnerShopNPCId);
		if (!IsValid(OwnerNPC) && IsValid(World))
		{
			for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
			{
				if (IsValid(*It) && (*It)->NPCId == OwnerShopNPCId)
				{
					OwnerNPC = *It;
					break;
				}
			}
		}
		if (IsValid(OwnerNPC) && OwnerNPC->IsPermanentlyDeceased())
		{
			OutReason = TEXT("ShopPermanentlyClosed");
			return false;
		}
	}

	UNI_InventoryBaseComponent* BuyerInv = CB_MicroTownInternal::ResolveMainInventoryComponent(BuyerActor);
	if (!IsValid(BuyerInv))
	{
		OutReason = TEXT("NoBuyerInventory");
		return false;
	}

	UNI_InventoryBaseComponent* OwnerInv = IsValid(OwnerNPC) ? OwnerNPC->GetNPCInventoryComponent() : nullptr;
	const int32 PropStockAvail = (bEnableVisibleStock && MaxVisualStock > 0) ? FMath::Max(0, VisualStockCount) : 0;
	const int32 OwnerStockAvail = IsValid(OwnerInv)
		? FMath::Max(0, OwnerInv->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact))
		: 0;
	// Authoritative NI stock: when a live Owner merchant inventory exists, NEVER exceed OwnerStockAvail (zero phantom minting!).
	const int32 TotalStockAvail = IsValid(OwnerInv)
		? OwnerStockAvail
		: ((bEnableVisibleStock && MaxVisualStock > 0) ? PropStockAvail : RequestedQuantity);
	if (TotalStockAvail <= 0)
	{
		if (IsValid(OwnerInv)) SyncVisibleStockFromOwnerNI();
		OutReason = TEXT("OutOfStock");
		return false;
	}

	const bool bIsPublicFreeCrate = OwnerShopNPCId.IsNone() && UnitPriceCoins <= 0;
	const float MarketMult = IsValid(Director) ? FMath::Max(0.25f, Director->GetCurrentMarketPriceMultiplier()) : 1.0f;
	const int32 BasePrice = (UnitPriceCoins > 0) ? UnitPriceCoins : 8;
	const int32 EffectiveUnitPrice = bIsPublicFreeCrate
		? 0
		: FMath::Max(1, FMath::RoundToInt(static_cast<float>(BasePrice) * MarketMult));

	const int32 BuyerCoins = FMath::Max(0, BuyerInv->GetMoney());
	const int32 AffordableQty = (EffectiveUnitPrice <= 0) ? RequestedQuantity : (BuyerCoins / EffectiveUnitPrice);
	if (AffordableQty <= 0)
	{
		OutReason = FString::Printf(TEXT("InsufficientBuyerFunds(have=%dg,unit=%dg)"), BuyerCoins, EffectiveUnitPrice);
		return false;
	}

	const int32 PurchaseQty = FMath::Min3(RequestedQuantity, TotalStockAvail, AffordableQty);
	const int32 TotalCost = PurchaseQty * EffectiveUnitPrice;
	if (PurchaseQty <= 0 || (TotalCost > 0 && !BuyerInv->ConsumeMoney(TotalCost)))
	{
		OutReason = TEXT("FailedToDebitBuyerWallet");
		return false;
	}

	// Grant real NI items into Buyer inventory first; undo any partial add BEFORE refunding coins if inventory lacks space.
	const int32 BuyerCountBefore = BuyerInv->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact);
	const FNI_InventoryOperationResult AddResult = BuyerInv->TryAddItemByTag(StockItemTag, PurchaseQty);
	if (!AddResult.bSuccess || AddResult.ChangedQuantity < PurchaseQty || AddResult.RemainingQuantity > 0)
	{
		const int32 BuyerCountAfter = BuyerInv->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact);
		const int32 PartiallyAddedQty = FMath::Max(AddResult.ChangedQuantity, FMath::Max(0, BuyerCountAfter - BuyerCountBefore));
		if (PartiallyAddedQty > 0)
		{
			BuyerInv->TryRemoveItemByTag(StockItemTag, PartiallyAddedQty, ENI_InventoryTagMatch::Exact);
		}
		if (TotalCost > 0) BuyerInv->AddMoney(TotalCost);
		OutReason = TEXT("BuyerInventoryFull");
		return false;
	}

	if (IsValid(OwnerInv))
	{
		OwnerInv->AddMoney(TotalCost);
		const int32 RemoveFromOwner = FMath::Min(PurchaseQty, OwnerInv->GetItemCountByTag(StockItemTag, ENI_InventoryTagMatch::Exact));
		if (RemoveFromOwner > 0)
		{
			OwnerInv->TryRemoveItemByTag(StockItemTag, RemoveFromOwner, ENI_InventoryTagMatch::Exact);
		}
		if (IsValid(OwnerNPC)) OwnerNPC->SyncSimGASFromCoreGASAndEGA();
		if (bEnableVisibleStock)
		{
			SyncVisibleStockFromOwnerNI();
			OnStockMutated.Broadcast(this, VisualStockCount, MaxVisualStock, BuyerActor, /*bIsTheft=*/false);
		}
	}
	else if (bEnableVisibleStock && MaxVisualStock > 0 && VisualStockCount > 0)
	{
		const int32 PropConsumeQty = FMath::Min(PurchaseQty, VisualStockCount);
		TryConsumeStockAuthoritative(PropConsumeQty, BuyerActor, /*bGrantToConsumerInventory=*/false, /*bIsTheft=*/false);
	}

	if (ACB_EGATownNPCCharacter* BuyerTownNPC = Cast<ACB_EGATownNPCCharacter>(BuyerActor))
	{
		BuyerTownNPC->SyncSimGASFromCoreGASAndEGA();
	}
	else if (UEGA_AgentComponent* BuyerAgent = BuyerActor->FindComponentByClass<UEGA_AgentComponent>())
	{
		BuyerAgent->VitalNeeds.GoldCoins = FMath::Max(0, BuyerInv->GetMoney());
	}

	OutPurchasedQty = PurchaseQty;
	OutTotalCost = TotalCost;
	OutReason = FString::Printf(
		TEXT("Purchased %dx %s for %dg (buyer_wallet=%dg)"),
		PurchaseQty,
		*StockItemTag.ToString(),
		TotalCost,
		BuyerInv->GetMoney());
	return true;
}

int32 ACB_EGAMicroTownSmartPropActor::GetVisibleStockSlotMeshCount() const
{
	int32 VisibleCount = 0;
	for (const TObjectPtr<UStaticMeshComponent>& SlotComp : StockSlotMeshComponents)
	{
		if (IsValid(SlotComp) && SlotComp->IsVisible() && !SlotComp->bHiddenInGame) ++VisibleCount;
	}
	return VisibleCount;
}

void ACB_EGAMicroTownSmartPropActor::SyncStockSlotMeshVisibility()
{
	UStaticMesh* SlotMeshAsset = StockSlotItemMesh.IsNull() ? nullptr : StockSlotItemMesh.LoadSynchronous();

	for (int32 SlotIdx = 0; SlotIdx < StockSlotMeshComponents.Num(); ++SlotIdx)
	{
		UStaticMeshComponent* SlotComp = StockSlotMeshComponents[SlotIdx];
		if (!IsValid(SlotComp)) continue;

		if (IsValid(SlotMeshAsset) && SlotComp->GetStaticMesh() != SlotMeshAsset)
		{
			SlotComp->SetStaticMesh(SlotMeshAsset);
		}

		const FVector SlotOffset = StockSlotLocalOffsets.IsValidIndex(SlotIdx)
			? StockSlotLocalOffsets[SlotIdx]
			: FVector(static_cast<float>((SlotIdx % 3) - 1) * 24.0f, static_cast<float>(SlotIdx / 3) * 24.0f, 80.0f);
		SlotComp->SetRelativeLocation(SlotOffset);
		SlotComp->SetRelativeScale3D(StockSlotMeshScale);
		SlotComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);

		const bool bShowSlot = bEnableVisibleStock && SlotIdx < VisualStockCount && SlotIdx < MaxVisualStock && IsValid(SlotMeshAsset);
		SlotComp->SetVisibility(bShowSlot, false);
		SlotComp->SetHiddenInGame(!bShowSlot);
	}

	if (bEnableVisibleStock && bHideBasePropMeshWhenSoldOut && IsValid(PropMeshComponent))
	{
		const bool bShowBase = VisualStockCount > 0;
		PropMeshComponent->SetVisibility(bShowBase, false);
		PropMeshComponent->SetHiddenInGame(!bShowBase);
	}
}

void ACB_EGAMicroTownSmartPropActor::OnRep_VisualStockCount()
{
	SyncStockSlotMeshVisibility();
	PopulateSemanticAffordanceMetadata();
	RefreshInteractionPrompt();
}

void ACB_EGAMicroTownSmartPropActor::ConfigureAutoNPCDoorSensor(bool bUpdateRuntimeBindings)
{
	if (!IsValid(AutoNPCDoorSensorBox)) return;

	const bool bIsDoorProp = IsValid(AffordanceComponent) && AffordanceComponent->InteractableTag == EGA_Tags::Interactable_Door;
	if (bIsDoorProp)
	{
		AutoNPCDoorSensorBox->SetCollisionProfileName(TEXT("OverlapOnlyPawn"));
		AutoNPCDoorSensorBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		AutoNPCDoorSensorBox->SetGenerateOverlapEvents(true);
		AutoNPCDoorSensorBox->SetCanEverAffectNavigation(false);
		if (bUpdateRuntimeBindings && HasAuthority())
		{
			AutoNPCDoorSensorBox->OnComponentBeginOverlap.AddUniqueDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandleAutoNPCDoorBeginOverlap);
			AutoNPCDoorSensorBox->OnComponentEndOverlap.AddUniqueDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandleAutoNPCDoorEndOverlap);
		}
	}
	else
	{
		AutoNPCDoorSensorBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		AutoNPCDoorSensorBox->SetGenerateOverlapEvents(false);
		AutoNPCDoorSensorBox->SetCanEverAffectNavigation(false);
		if (bUpdateRuntimeBindings && HasAuthority())
		{
			AutoNPCDoorSensorBox->OnComponentBeginOverlap.RemoveDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandleAutoNPCDoorBeginOverlap);
			AutoNPCDoorSensorBox->OnComponentEndOverlap.RemoveDynamic(this, &ACB_EGAMicroTownSmartPropActor::HandleAutoNPCDoorEndOverlap);
		}
	}
}

void ACB_EGAMicroTownSmartPropActor::HandleAutoNPCDoorBeginOverlap(
	UPrimitiveComponent* OverlappedComponent,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex,
	bool bFromSweep,
	const FHitResult& SweepResult)
{
	if (!HasAuthority() || !IsValid(OtherActor)) return;
	if (!IsValid(AffordanceComponent) || AffordanceComponent->InteractableTag != EGA_Tags::Interactable_Door) return;

	const ACharacter* EnteringChar = Cast<ACharacter>(OtherActor);
	if (!IsValid(EnteringChar) || EnteringChar->IsPlayerControlled()) return;

	const UEGA_AgentComponent* AgentComp = OtherActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return;

	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(AutoCloseDoorTimerHandle);

	const FName EnteringNPCId = AgentComp->ResolveEffectiveNPCId();
	LastAutoDoorNPCId = EnteringNPCId;

	const bool bCurrentlyOpen = bDoorSwungOpen || AffordanceComponent->bIsOpen;
	if (bCurrentlyOpen) return;

	if (!AffordanceComponent->bIsLocked)
	{
		AffordanceComponent->SetOpenAuthoritative(true);
		bDoorSwungOpen = true;
		ApplyPropVisualState();
		RefreshInteractionPrompt();
		ForceNetUpdate();
	}
	else if (!DoorOwnerNPCId.IsNone() && EnteringNPCId == DoorOwnerNPCId)
	{
		AffordanceComponent->SetLockedAuthoritative(false);
		AffordanceComponent->SetOpenAuthoritative(true);
		bDoorSwungOpen = true;
		ApplyPropVisualState();
		RefreshInteractionPrompt();
		ForceNetUpdate();
	}
}

void ACB_EGAMicroTownSmartPropActor::HandleAutoNPCDoorEndOverlap(
	UPrimitiveComponent* OverlappedComponent,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex)
{
	if (!HasAuthority() || !IsValid(OtherActor)) return;
	if (!IsValid(AffordanceComponent) || AffordanceComponent->InteractableTag != EGA_Tags::Interactable_Door) return;

	const ACharacter* ExitingChar = Cast<ACharacter>(OtherActor);
	if (!IsValid(ExitingChar) || ExitingChar->IsPlayerControlled()) return;

	const UEGA_AgentComponent* AgentComp = OtherActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return;

	LastAutoDoorNPCId = AgentComp->ResolveEffectiveNPCId();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutoCloseDoorTimerHandle);
		World->GetTimerManager().SetTimer(
			AutoCloseDoorTimerHandle,
			this,
			&ACB_EGAMicroTownSmartPropActor::TryAutoCloseDoorAfterNPCExit,
			2.2f,
			false);
	}
}

void ACB_EGAMicroTownSmartPropActor::TryAutoCloseDoorAfterNPCExit()
{
	if (!HasAuthority() || !IsValid(AutoNPCDoorSensorBox) || !IsValid(AffordanceComponent)) return;
	if (AffordanceComponent->InteractableTag != EGA_Tags::Interactable_Door) return;

	const bool bCurrentlyOpen = bDoorSwungOpen || AffordanceComponent->bIsOpen;
	if (!bCurrentlyOpen) return;

	TSet<AActor*> OverlappingPawns;
	AutoNPCDoorSensorBox->GetOverlappingActors(OverlappingPawns, APawn::StaticClass());
	for (const AActor* OverlappingActor : OverlappingPawns)
	{
		if (IsValid(OverlappingActor)) return;
	}

	AffordanceComponent->SetOpenAuthoritative(false);
	bDoorSwungOpen = false;

	bool bNearbyActiveErrandVisitor = false;
	if (UWorld* World = GetWorld())
	{
		const FVector DoorLoc = GetActorLocation();
		for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
		{
			const ACB_EGATownNPCCharacter* NearbyNPC = *It;
			if (!IsValid(NearbyNPC) || NearbyNPC->IsPermanentlyDeceased()) continue;
			const UEGA_AgentComponent* NearbyAgent = NearbyNPC->GetAgentComponent();
			if (!IsValid(NearbyAgent) || NearbyAgent->ResolveEffectiveNPCId() == DoorOwnerNPCId) continue;
			if (NearbyAgent->HasOpenAgentTasks() && FVector::DistSquared(NearbyNPC->GetActorLocation(), DoorLoc) <= FMath::Square(450.0f))
			{
				bNearbyActiveErrandVisitor = true;
				break;
			}
		}
	}

	if (!DoorOwnerNPCId.IsNone()
		&& LastAutoDoorNPCId == DoorOwnerNPCId
		&& !bUnlockedForActiveVisit
		&& !bNearbyActiveErrandVisitor
		&& CB_MicroTownInternal::IsNightTimeForDoorLock(this))
	{
		AffordanceComponent->SetLockedAuthoritative(true);
	}

	ApplyPropVisualState();
	RefreshInteractionPrompt();
	ForceNetUpdate();
}

void ACB_EGAMicroTownSmartPropActor::RefreshPropGeometryAndInteractionBounds()
{
	FVector LocalCenter(0.0f, 0.0f, 60.0f);
	FVector LocalHalfExtent(55.0f, 55.0f, 55.0f);
	float MeshTopZ = 120.0f;

	if (IsValid(PropMeshComponent))
	{
		// Ensure existing serialized level instances always respond on the EI interaction channel.
		PropMeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		PropMeshComponent->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
		PropMeshComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

		if (const UStaticMesh* MeshAsset = PropMeshComponent->GetStaticMesh())
		{
			const FBox LocalBox = MeshAsset->GetBoundingBox();
			if (LocalBox.IsValid)
			{
				const FVector Scale = PropMeshComponent->GetRelativeScale3D().GetAbs();
				const float ZOffset = bAutoGroundPropMeshToRoot ? (-LocalBox.Min.Z * Scale.Z) : PropMeshComponent->GetRelativeLocation().Z;
				if (bAutoGroundPropMeshToRoot)
				{
					PropMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, ZOffset));
				}

				const FVector ScaledMin(LocalBox.Min.X * Scale.X, LocalBox.Min.Y * Scale.Y, LocalBox.Min.Z * Scale.Z + ZOffset);
				const FVector ScaledMax(LocalBox.Max.X * Scale.X, LocalBox.Max.Y * Scale.Y, LocalBox.Max.Z * Scale.Z + ZOffset);
				LocalCenter = (ScaledMin + ScaledMax) * 0.5f;
				LocalHalfExtent = (ScaledMax - ScaledMin) * 0.5f;
				MeshTopZ = FMath::Max(ScaledMax.Z, 20.0f);
			}
		}
	}

	if (IsValid(InteractionBox))
	{
		const FVector PaddedExtent(
			FMath::Clamp(LocalHalfExtent.X + 30.0f, 60.0f, 220.0f),
			FMath::Clamp(LocalHalfExtent.Y + 30.0f, 60.0f, 220.0f),
			FMath::Clamp(LocalHalfExtent.Z + 24.0f, 60.0f, 180.0f));
		InteractionBox->SetBoxExtent(PaddedExtent, false);
		InteractionBox->SetRelativeLocation(FVector(LocalCenter.X, LocalCenter.Y, FMath::Max(LocalCenter.Z, PaddedExtent.Z * 0.65f)));
		InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
		InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
		InteractionBox->SetCanEverAffectNavigation(false);
	}

	if (IsValid(PropInteractable))
	{
		// Keep prompt & LoS anchor at comfortable eye/chest height so tall roofs or low food items stay easy to target.
		const float PromptZ = FMath::Clamp(MeshTopZ * 0.65f + 22.0f, 60.0f, 140.0f);
		PropInteractable->SetRelativeLocation(FVector(LocalCenter.X, LocalCenter.Y, PromptZ));
	}

	if (IsValid(AutoNPCDoorSensorBox))
	{
		AutoNPCDoorSensorBox->SetRelativeLocation(FVector(LocalCenter.X, LocalCenter.Y, 100.0f));
	}

	if (IsValid(LabelTextComponent))
	{
		const float LabelZ = FMath::Clamp(MeshTopZ + 32.0f, 72.0f, 300.0f);
		LabelTextComponent->SetRelativeLocation(FVector(LocalCenter.X, LocalCenter.Y, LabelZ));
		LabelTextComponent->SetVisibility(bShowOverheadLabel && !OverheadLabelText.IsEmpty());
		LabelTextComponent->SetText(OverheadLabelText);
	}
}

void ACB_EGAMicroTownSmartPropActor::RefreshInteractionPrompt()
{
	if (!IsValid(PropInteractable)) return;

	const FText PropName = !OverheadLabelText.IsEmpty()
		? OverheadLabelText
		: (IsValid(AffordanceComponent) && !AffordanceComponent->DisplayName.IsEmpty()
			? AffordanceComponent->DisplayName
			: NSLOCTEXT("OakhavenTown", "MicroTownPropFallbackName", "小镇设施"));

	const FGameplayTag Tag = IsValid(AffordanceComponent) ? AffordanceComponent->InteractableTag : FGameplayTag();
	const bool bLocked = IsValid(AffordanceComponent) && AffordanceComponent->bIsLocked;
	const bool bOpen = bDoorSwungOpen || (IsValid(AffordanceComponent) && AffordanceComponent->bIsOpen);
	const bool bOccupied = IsValid(AffordanceComponent) && AffordanceComponent->IsOccupied();

	FText DisplayText;
	FText TooltipText;

	if (bEnableTimePeriodSkip)
	{
		float CurrentHHMM = 730.0f;
		if (const UUDSC_TimeWeatherComponent* TimeComp = CB_MicroTownInternal::ResolveTimeWeatherComponent(this))
		{
			CurrentHHMM = TimeComp->GetTimeOfDay();
		}
		bool bWrapsToNextDay = false;
		const CB_MicroTownInternal::FMicroTownDayPhase NextPhase = CB_MicroTownInternal::ResolveNextDayPhase(CurrentHHMM, bWrapsToNextDay);
		DisplayText = bWrapsToNextDay
			? FText::Format(
				NSLOCTEXT("OakhavenTown", "MT_TimeSkipNextDay", "推进时段：次日{0} ({1})"),
				FText::FromString(NextPhase.PhaseTitle),
				FText::FromString(NextPhase.ClockLabel))
			: FText::Format(
				NSLOCTEXT("OakhavenTown", "MT_TimeSkipPhase", "推进时段：{0} ({1})"),
				FText::FromString(NextPhase.PhaseTitle),
				FText::FromString(NextPhase.ClockLabel));
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_TimeSkipTip", "按 F 快进昼夜时钟观察镇民作息与天色灯光（进屋睡床可直接睡至次日清晨）");
	}
	else if (IsTownNoticeBoardProp())
	{
		DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_NoticeBoardUse", "查看/张贴公告：{0}"), PropName);
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_NoticeBoardTip", "按 F 打开橡木镇公告与通缉栏（浏览悬赏通缉、承接镇民委托或张贴你的委托）");
	}
	else if (Tag == EGA_Tags::Interactable_Door)
	{
		if (bLocked)
		{
			DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_DoorUnlock", "解锁并打开：{0}"), PropName);
			TooltipText = NSLOCTEXT("OakhavenTown", "MT_DoorUnlockTip", "庭院木门当前已上锁，按 F 解锁并推开");
		}
		else if (bOpen)
		{
			DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_DoorClose", "关闭：{0}"), PropName);
			TooltipText = NSLOCTEXT("OakhavenTown", "MT_DoorCloseTip", "合上小屋庭院木门");
		}
		else
		{
			DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_DoorOpen", "推开：{0}"), PropName);
			TooltipText = NSLOCTEXT("OakhavenTown", "MT_DoorOpenTip", "推开木门进入庭院");
		}
	}
	else if (Tag == EGA_Tags::Interactable_Chair)
	{
		DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_ChairUse", "歇息：{0}"), PropName);
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_ChairTip", "在木椅旁稍作休憩并观察广场镇民");
	}
	else if (Tag == EGA_Tags::Interactable_DiningTable)
	{
		DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_TableUse", "查看/用膳：{0}"), PropName);
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_TableTip", "在餐桌旁歇息或查看桌上的餐点与酒水");
	}
	else if (Tag == EGA_Tags::Interactable_Stove)
	{
		if (!StationRecipes.IsEmpty())
		{
			DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_StoveCraft", "烹饪/烘焙：{0}"), PropName);
			TooltipText = NSLOCTEXT("OakhavenTown", "MT_StoveCraftTip", "按 F 打开同权工位配方面板（私人炉灶需归属或经对话获签字借用授权）");
		}
		else
		{
			DisplayText = bPropActivated
				? FText::Format(NSLOCTEXT("OakhavenTown", "MT_StoveSimmer", "调小炉火：{0}"), PropName)
				: FText::Format(NSLOCTEXT("OakhavenTown", "MT_StoveStoke", "添柴烤火：{0}"), PropName);
			TooltipText = NSLOCTEXT("OakhavenTown", "MT_StoveTip", "拨旺酒馆炉灶火候，烤火取暖");
		}
	}
	else if (Tag == EGA_Tags::Interactable_FoodPickup)
	{
		DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FoodUse", "品尝：{0}"), PropName);
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_FoodTip", "尝一口微镇现做的新鲜美食");
	}
	else if (Tag == EGA_Tags::Interactable_Bed)
	{
		DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_BedUse", "休整：{0}"), PropName);
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_BedTip", "整理床铺并小憩恢复精力");
	}
	else if (Tag == EGA_Tags::Interactable_MarketStall)
	{
		DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_MarketUse", "浏览：{0}"), PropName);
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_MarketTip", "查看集市货摊的新鲜果蔬与器物");
	}
	else if (Tag == EGA_Tags::Interactable_Workbench)
	{
		DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_ForgeUse", "查看：{0}"), PropName);
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_ForgeTip", "铁匠大师专职锻造台（可观摩打造工艺）");
	}
	else if (Tag == EGA_Tags::Interactable_WorkStation)
	{
		DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_WorkStationUse", "查看：{0}"), PropName);
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_WorkStationTip", "查看微镇居民的日常值守与手艺工位");
	}
	else if (Tag == EGA_Tags::Interactable_Well)
	{
		DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_WellUse", "打水：{0}"), PropName);
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_WellTip", "从微镇中心古井打一桶清凉井水");
	}
	else
	{
		DisplayText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_GenericUse", "使用：{0}"), PropName);
		TooltipText = NSLOCTEXT("OakhavenTown", "MT_GenericTip", "与微镇设施交互");
	}

	if (bOccupied)
	{
		TooltipText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_OccupiedSuffix", "{0}（当前有居民使用中）"), TooltipText);
	}

	FText StockSuffix;
	if (bEnableVisibleStock)
	{
		if (bPerishableStock && bStockSpoiled)
		{
			StockSuffix = NSLOCTEXT("OakhavenTown", "MT_StockSpoiledSuffix", " [已过期变质]");
			TooltipText = NSLOCTEXT("OakhavenTown", "MT_StockSpoiledTip", "这批临期食材已过期变质，无法再取用或烹制");
		}
		else if (IsSoldOutOrEmpty())
		{
			StockSuffix = NSLOCTEXT("OakhavenTown", "MT_StockEmptySuffix", " [已售罄/空盘]");
			TooltipText = NSLOCTEXT("OakhavenTown", "MT_StockEmptyTip", "当前已售罄/空盘，等待店主补货");
		}
		else
		{
			StockSuffix = bPerishableStock
				? FText::Format(
					NSLOCTEXT("OakhavenTown", "MT_StockPerishableSuffix", " (余量 {0}/{1} · 约{2}h后变质)"),
					FText::AsNumber(VisualStockCount),
					FText::AsNumber(MaxVisualStock),
					FText::AsNumber(FMath::CeilToInt(GetRemainingFreshnessSimHours())))
				: FText::Format(
					NSLOCTEXT("OakhavenTown", "MT_StockRemainingSuffix", " (余量 {0}/{1})"),
					FText::AsNumber(VisualStockCount),
					FText::AsNumber(MaxVisualStock));
			if (UnitPriceCoins > 0 && !OwnerShopNPCId.IsNone())
			{
				const FText StockItemName = StockItemTag.IsValid() ? OakhavenTags::GetItemDisplayName(StockItemTag) : PropName;
				const FText EffectiveItemName = StockItemName.IsEmpty() ? PropName : StockItemName;
				bool bOwnerDead = false;
				bool bOwnerKO = false;
				const bool bOwnerClosedOrDown = CB_MicroTownInternal::IsShopOwnerIncapacitatedOrClosed(
					GetWorld(), OwnerShopNPCId, AffordanceComponent, bOwnerDead, bOwnerKO);
				if (bOwnerClosedOrDown)
				{
					StockSuffix = FText::Format(
						NSLOCTEXT("OakhavenTown", "MT_StockClosedSuffix", "{0} [停业]"),
						StockSuffix);
					TooltipText = bOwnerDead
						? FText::Format(
							NSLOCTEXT("OakhavenTown", "MT_StockOwnerDeadTip", "{0}（店主已身亡/停业，按 F 可免费拿取【{1}】；旁人目击仍视为盗窃）"),
							TooltipText,
							EffectiveItemName)
						: FText::Format(
							NSLOCTEXT("OakhavenTown", "MT_StockOwnerClosedTip", "{0}（店主失能或停业中，按 F 可免费拿取【{1}】；旁人目击仍视为盗窃）"),
							TooltipText,
							EffectiveItemName);
				}
				else
				{
					const UNI_InventoryBaseComponent* ShopOwnerInv = CB_MicroTownInternal::FindShopOwnerInventory(GetWorld(), OwnerShopNPCId);
					if (IsValid(ShopOwnerInv) && ShopOwnerInv->IsShopInventory())
					{
						TooltipText = FText::Format(
							NSLOCTEXT("OakhavenTown", "MT_StockShopOpenTip", "{0}（按 F 打开店主商店选购；蹲下按 F 可顺手偷取【{1}】）"),
							TooltipText,
							EffectiveItemName);
					}
					else
					{
						TooltipText = FText::Format(
							NSLOCTEXT("OakhavenTown", "MT_StockPriceTip", "{0}（【{1}】单价 {2} 金币；蹲下拿取视为偷窃）"),
							TooltipText,
							EffectiveItemName,
							FText::AsNumber(UnitPriceCoins));
					}
				}
			}
		}

		DisplayText = FText::Format(
			NSLOCTEXT("OakhavenTown", "MT_DisplayWithStock", "{0}{1}"),
			DisplayText,
			StockSuffix);
	}

	if (IsValid(LabelTextComponent))
	{
		const FText BaseLabel = !OverheadLabelText.IsEmpty() ? OverheadLabelText : PropName;
		const FText FinalLabel = bEnableVisibleStock
			? FText::Format(NSLOCTEXT("OakhavenTown", "MT_LabelWithStock", "{0}{1}"), BaseLabel, StockSuffix)
			: OverheadLabelText;
		LabelTextComponent->SetVisibility(bShowOverheadLabel && !FinalLabel.IsEmpty());
		LabelTextComponent->SetText(FinalLabel);
	}

	if (HasAuthority())
	{
		PropInteractable->SetDisplayText(DisplayText);
		PropInteractable->SetTooltipText(TooltipText);
	}
	else
	{
		PropInteractable->InteractableData.DisplayText = DisplayText;
		PropInteractable->InteractableData.TooltipText = TooltipText;
	}
	PropInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
}

void ACB_EGAMicroTownSmartPropActor::ApplyPropVisualState(bool bSnapDoorImmediate)
{
	if (!IsValid(PropMeshComponent)) return;

	const FGameplayTag Tag = IsValid(AffordanceComponent) ? AffordanceComponent->InteractableTag : FGameplayTag();
	if (Tag == EGA_Tags::Interactable_Door)
	{
		const bool bOpen = bDoorSwungOpen || (IsValid(AffordanceComponent) && AffordanceComponent->bIsOpen);
		const float TargetYaw = bOpen ? DoorOpenYawDegrees : 0.0f;
		PropMeshComponent->SetCollisionResponseToChannel(ECC_Pawn, bOpen ? ECR_Ignore : ECR_Block);
		if (bSnapDoorImmediate || !HasActorBegunPlay())
		{
			CurrentDoorYawDeg = TargetYaw;
			PropMeshComponent->SetRelativeRotation(FRotator(0.0f, CurrentDoorYawDeg, 0.0f));
			SetActorTickEnabled(false);
		}
		else
		{
			SetActorTickEnabled(true);
		}
	}
}

void ACB_EGAMicroTownSmartPropActor::OnRep_PropVisualState()
{
	ApplyPropVisualState();
	RefreshInteractionPrompt();
}

void ACB_EGAMicroTownSmartPropActor::HandleAffordanceStateChanged()
{
	if (HasAuthority() && IsValid(AffordanceComponent))
	{
		bDoorSwungOpen = AffordanceComponent->bIsOpen;
	}
	ApplyPropVisualState();
	RefreshInteractionPrompt();
}

void ACB_EGAMicroTownSmartPropActor::HandleObservedHourChanged(int32 NewHour, const FUDSC_TimeWeatherState& State)
{
	if (HasAuthority() && IsValid(AffordanceComponent) && AffordanceComponent->InteractableTag == EGA_Tags::Interactable_Door)
	{
		if (NewHour >= 6 && NewHour < 22)
		{
			bUnlockedForActiveVisit = false;
			if (AffordanceComponent->bIsLocked)
			{
				AffordanceComponent->SetLockedAuthoritative(false);
			}
		}
	}
	if (HasAuthority() && bPerishableStock)
	{
		EvaluatePerishableSpoilageAuthoritative();
	}
	RefreshInteractionPrompt();
}

void ACB_EGAMicroTownSmartPropActor::HandlePropInteracted(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	if (bIsLocal || !HasAuthority() || !IsValid(Interactor)) return;

	APlayerController* PC = CB_MicroTownInternal::ResolveMicroTownInteractorPC(Interactor->GetOwner());
	APawn* InteractorPawn = IsValid(PC) ? static_cast<APawn*>(PC->GetPawn()) : Cast<APawn>(Interactor->GetOwner());
	AActor* ConsumerActor = IsValid(InteractorPawn) ? static_cast<AActor*>(InteractorPawn) : Interactor->GetOwner();

	const FText PropName = !OverheadLabelText.IsEmpty()
		? OverheadLabelText
		: (IsValid(AffordanceComponent) && !AffordanceComponent->DisplayName.IsEmpty()
			? AffordanceComponent->DisplayName
			: NSLOCTEXT("OakhavenTown", "MicroTownPropFallbackName", "小镇设施"));

	if (IsTownNoticeBoardProp())
	{
		if (OpenNoticeBoardForInteractor(ConsumerActor))
		{
			++PlayerInteractionCount;
			if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(GetWorld()))
			{
				TelemetrySub->EmitEvent(
					TEXT("notice_board_opened"),
					FName(TEXT("Player")),
					FString::Printf(TEXT("BoardId=%s Prop=%s"), *GetTownNoticeBoardId().ToString(), *GetName()));
			}
			ForceNetUpdate();
		}
		return;
	}

	if (bEnableVisibleStock)
	{
		if (bPerishableStock)
		{
			EvaluatePerishableSpoilageAuthoritative();
			if (bStockSpoiled)
			{
				CB_MicroTownInternal::SendMicroTownToast(
					PC,
					NSLOCTEXT("OakhavenTown", "MT_StockSpoiledToast", "[已变质] 这批临期食材已过期变质，无法再拿取。"));
				return;
			}
		}
		const CB_MicroTownInternal::FCrouchStealProbeResult CrouchProbe = CB_MicroTownInternal::ProbeActorCrouchingForSteal(ConsumerActor);
		const bool bIsCrouchingSteal = CrouchProbe.IsAnyCrouching();

		bool bOwnerDead = false;
		bool bOwnerKO = false;
		const bool bOwnerClosedOrDown = !OwnerShopNPCId.IsNone()
			&& CB_MicroTownInternal::IsShopOwnerIncapacitatedOrClosed(
				GetWorld(), OwnerShopNPCId, AffordanceComponent, bOwnerDead, bOwnerKO);

		// Standing F on an active shop-owned prop opens the merchant's native NI Shop UI; never open a dead/KO/closed merchant's paid shop!
		if (!bIsCrouchingSteal && !OwnerShopNPCId.IsNone() && !bOwnerClosedOrDown)
		{
			if (UNI_InventoryBaseComponent* ShopOwnerInv = CB_MicroTownInternal::FindShopOwnerInventory(GetWorld(), OwnerShopNPCId))
			{
				if (ShopOwnerInv->IsShopInventory() && ShopOwnerInv->OpenOrRefreshShopForCustomer(ConsumerActor))
				{
					++PlayerInteractionCount;
					FText ShopOwnerDisplayName = PropName;
					if (const ACB_EGATownNPCCharacter* OwnerNPC = Cast<ACB_EGATownNPCCharacter>(ShopOwnerInv->GetOwner()))
					{
						ShopOwnerDisplayName = OwnerNPC->GetEffectiveDisplayTitle();
					}
					const FText OpenShopFeedback = FText::Format(
						NSLOCTEXT("OakhavenTown", "MT_PropOpenedNativeShop", "已打开【{0}】的商店货架（蹲下按 F 可尝试顺手牵羊）。"),
						ShopOwnerDisplayName);
					CB_MicroTownInternal::SendMicroTownToast(PC, OpenShopFeedback);

					if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(GetWorld()))
					{
						const FName ObjId = IsValid(AffordanceComponent) ? AffordanceComponent->ObjectId : GetFName();
						TMap<FString, FString> Extra;
						Extra.Add(TEXT("owner_shop_npc"), OwnerShopNPCId.ToString());
						Extra.Add(TEXT("source"), TEXT("smart_prop"));
						Extra.Add(TEXT("shop_opened"), TEXT("true"));
						TelemetrySub->EmitGameplaySovereigntyEvent(
							OwnerShopNPCId,
							TEXT("shop_open"),
							TEXT("PropInteract"),
							ObjId.ToString(),
							true,
							OpenShopFeedback.ToString(),
							Extra);
						TelemetrySub->EmitEvent(TEXT("shop_open"), ObjId, OpenShopFeedback.ToString(), Extra);
					}
					return;
				}
			}
		}

		if (IsSoldOutOrEmpty() || VisualStockCount <= 0)
		{
			CB_MicroTownInternal::SendMicroTownToast(
				PC,
				NSLOCTEXT("OakhavenTown", "MT_StockSoldOutToast", "[已售罄/空盘] 这里已经空了。"));
			return;
		}

		++PlayerInteractionCount;
		FText StockFeedback;

		const FText ResolvedItemName = StockItemTag.IsValid() ? OakhavenTags::GetItemDisplayName(StockItemTag) : FText::GetEmpty();
		const FText ItemDisplayName = !ResolvedItemName.IsEmpty() ? ResolvedItemName : PropName;
		const bool bRequiresPayment = UnitPriceCoins > 0 && !OwnerShopNPCId.IsNone() && !bOwnerClosedOrDown;
		bool bWasTheft = false;
		int32 PaidGold = 0;

		if (bOwnerClosedOrDown)
		{
			// Dead/KO/closed merchant's prop NEVER deducts gold; free scavenging (0g) with live awake-witness crime detection.
			bWasTheft = true;
			PaidGold = 0;
			const bool bWitnessedScavenge = CB_MicroTownInternal::HasAwakeWitnessForScavenge(GetWorld(), ConsumerActor, GetActorLocation());
			if (!TryConsumeStockAuthoritative(1, ConsumerActor, /*bGrantToConsumerInventory=*/true, /*bIsTheft=*/true))
			{
				CB_MicroTownInternal::SendMicroTownToast(
					PC,
					NSLOCTEXT("OakhavenTown", "MT_StockBagFullToast", "[背包已满] 背包空间不足，无法拿取该物品。"));
				return;
			}
			StockFeedback = bOwnerDead
				? FText::Format(
					NSLOCTEXT("OakhavenTown", "MT_StockScavengedDeadOwner", "店主已身亡，你免费拿取了【{0}】（0 金币，余量 {1}/{2}；旁人目击仍会报警）。"),
					ItemDisplayName,
					FText::AsNumber(VisualStockCount),
					FText::AsNumber(MaxVisualStock))
				: FText::Format(
					NSLOCTEXT("OakhavenTown", "MT_StockScavengedClosedOwner", "店主失能或停业中，你免费拿取了【{0}】（0 金币，余量 {1}/{2}）。"),
					ItemDisplayName,
					FText::AsNumber(VisualStockCount),
					FText::AsNumber(MaxVisualStock));

			if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(GetWorld()))
			{
				const FName ObjId = IsValid(AffordanceComponent) ? AffordanceComponent->ObjectId : GetFName();
				TMap<FString, FString> LootExtra;
				LootExtra.Add(TEXT("source"), TEXT("dead_or_closed_shop_prop"));
				LootExtra.Add(TEXT("owner_dead"), bOwnerDead ? TEXT("true") : TEXT("false"));
				LootExtra.Add(TEXT("owner_ko"), bOwnerKO ? TEXT("true") : TEXT("false"));
				TelemetrySub->EmitGameplayCorpseLootEvent(
					OwnerShopNPCId,
					ObjId,
					0,
					0,
					bWitnessedScavenge,
					StockFeedback.ToString(),
					LootExtra);
			}
		}
		else if (bRequiresPayment)
		{
			UNI_InventoryBaseComponent* PlayerInv = CB_MicroTownInternal::ResolveMainInventoryComponent(ConsumerActor);
			const bool bCanAfford = !bIsCrouchingSteal && IsValid(PlayerInv) && PlayerInv->GetMoney() >= UnitPriceCoins;
			if (bCanAfford && PlayerInv->ConsumeMoney(UnitPriceCoins))
			{
				UNI_InventoryBaseComponent* ShopOwnerInv = CB_MicroTownInternal::FindShopOwnerInventory(GetWorld(), OwnerShopNPCId);
				if (!TryConsumeStockAuthoritative(1, ConsumerActor, /*bGrantToConsumerInventory=*/true, /*bIsTheft=*/false))
				{
					PlayerInv->AddMoney(UnitPriceCoins);
					CB_MicroTownInternal::SendMicroTownToast(
						PC,
						NSLOCTEXT("OakhavenTown", "MT_StockBuyBagFullToast", "[背包已满] 背包空间不足，已退回全部金币。"));
					return;
				}
				if (IsValid(ShopOwnerInv)) ShopOwnerInv->AddMoney(UnitPriceCoins);
				bWasTheft = false;
				PaidGold = UnitPriceCoins;
				StockFeedback = FText::Format(
					NSLOCTEXT("OakhavenTown", "MT_StockPurchased", "你支付 {0} 金币购买了【{1}】（余量 {2}/{3}）。"),
					FText::AsNumber(UnitPriceCoins),
					ItemDisplayName,
					FText::AsNumber(VisualStockCount),
					FText::AsNumber(MaxVisualStock));
			}
			else
			{
				bWasTheft = true;
				PaidGold = 0;
				if (!TryConsumeStockAuthoritative(1, ConsumerActor, /*bGrantToConsumerInventory=*/true, /*bIsTheft=*/true))
				{
					CB_MicroTownInternal::SendMicroTownToast(
						PC,
						NSLOCTEXT("OakhavenTown", "MT_StockBagFullToast", "[背包已满] 背包空间不足，无法拿取该物品。"));
					return;
				}
				StockFeedback = bIsCrouchingSteal
					? FText::Format(
						NSLOCTEXT("OakhavenTown", "MT_StockStolenCrouch", "你蹲身顺手拿走了【{0}】（未付款！余量 {1}/{2}）。"),
						ItemDisplayName,
						FText::AsNumber(VisualStockCount),
						FText::AsNumber(MaxVisualStock))
					: FText::Format(
						NSLOCTEXT("OakhavenTown", "MT_StockStolenNoCoins", "你金币不足（需 {0} 金币），直接拿走了【{1}】（未付款！余量 {2}/{3}）。"),
						FText::AsNumber(UnitPriceCoins),
						ItemDisplayName,
						FText::AsNumber(VisualStockCount),
						FText::AsNumber(MaxVisualStock));
			}
		}
		else
		{
			bWasTheft = false;
			PaidGold = 0;
			if (!TryConsumeStockAuthoritative(1, ConsumerActor, /*bGrantToConsumerInventory=*/true, /*bIsTheft=*/false))
			{
				CB_MicroTownInternal::SendMicroTownToast(
					PC,
					NSLOCTEXT("OakhavenTown", "MT_StockBagFullToast", "[背包已满] 背包空间不足，无法拿取该物品。"));
				return;
			}
			StockFeedback = FText::Format(
				NSLOCTEXT("OakhavenTown", "MT_StockTakenFree", "你拿取了一份【{0}】（余量 {1}/{2}）。"),
				ItemDisplayName,
				FText::AsNumber(VisualStockCount),
				FText::AsNumber(MaxVisualStock));
		}

		CB_MicroTownInternal::SendMicroTownToast(PC, StockFeedback);

		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(GetWorld()))
		{
			const FName ObjId = IsValid(AffordanceComponent) ? AffordanceComponent->ObjectId : GetFName();
			const FString ItemTagStr = StockItemTag.IsValid()
				? StockItemTag.ToString()
				: (!StockItemId.IsNone() ? StockItemId.ToString() : ObjId.ToString());
			TelemetrySub->EmitGameplayTheftAttempt(
				TEXT("smart_prop"),
				ObjId.ToString(),
				ItemTagStr,
				bWasTheft,
				CrouchProbe.bShowcaseCrouching,
				CrouchProbe.bGASPStanceCrouch,
				CrouchProbe.bMoverCrouching,
				CrouchProbe.bCharIsCrouched,
				PaidGold,
				GetActorLocation());

			const FGameplayTag StockPropTag = IsValid(AffordanceComponent) ? AffordanceComponent->InteractableTag : FGameplayTag();
			if (StockPropTag == EGA_Tags::Interactable_DiningTable || StockPropTag == EGA_Tags::Interactable_FoodPickup)
			{
				FString PhaseName = TEXT("Unknown");
				if (const UUDSC_TimeWeatherComponent* TimeComp = CB_MicroTownInternal::ResolveTimeWeatherComponent(this))
				{
					const float HourOfDay = FMath::Fmod(
						static_cast<float>(UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(TimeComp->GetTimeOfDay())) / 60.0f,
						24.0f);
					PhaseName = UCB_EGATownDirectorWorldSubsystem::DescribeDailyPhaseForHour(HourOfDay);
				}
				TelemetrySub->EmitGameplayDiningEvent(
					FName(TEXT("Player")),
					CB_MicroTownInternal::ResolveDiningVenueType(ObjId.ToString()),
					ObjId.ToString(),
					TEXT("Table_Home_Player"),
					TEXT("Table_Tavern_01"),
					-1.0f,
					-1.0f,
					PhaseName);
			}

			TMap<FString, FString> Extra;
			Extra.Add(TEXT("owner_shop_npc"), OwnerShopNPCId.ToString());
			Extra.Add(TEXT("unit_price"), FString::FromInt(UnitPriceCoins));
			Extra.Add(TEXT("stock_after"), FString::Printf(TEXT("%d/%d"), VisualStockCount, MaxVisualStock));
			Extra.Add(TEXT("is_theft"), bWasTheft ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(TEXT("player_prop_interact"), ObjId, StockFeedback.ToString(), Extra);
		}
		return;
	}

	if (!StationRecipes.IsEmpty())
	{
		if (AC_TownShowcasePlayerController* ShowcasePC = Cast<AC_TownShowcasePlayerController>(PC))
		{
			ShowcasePC->Client_OpenStationCraftOverlay(this);
			return;
		}
	}

	const FGameplayTag Tag = IsValid(AffordanceComponent) ? AffordanceComponent->InteractableTag : FGameplayTag();
	++PlayerInteractionCount;

	FText FeedbackText;
	if (bEnableTimePeriodSkip)
	{
		UUDSC_TimeWeatherComponent* TimeComp = CB_MicroTownInternal::ResolveTimeWeatherComponent(this);
		if (!IsValid(TimeComp))
		{
			FeedbackText = NSLOCTEXT("OakhavenTown", "MT_TimeSkipNoUDSC", "当前关卡未初始化 UDSC 时间系统，无法跳转时段。");
		}
		else
		{
			bool bWrapsToNextDay = false;
			const CB_MicroTownInternal::FMicroTownDayPhase NextPhase =
				CB_MicroTownInternal::ResolveNextDayPhase(TimeComp->GetTimeOfDay(), bWrapsToNextDay);
			if (bWrapsToNextDay)
			{
				TimeComp->ServerAdvanceToNextDay();
			}
			TimeComp->ServerSetTimeOfDay(NextPhase.TimeHHMM, /*bForceSync=*/true);

			if (UWorld* World = GetWorld())
			{
				for (TActorIterator<ACB_EGAMicroTownDirectorActor> It(World); It; ++It)
				{
					if (IsValid(*It)) (*It)->RefreshMicroTownLightingNow();
				}
			}

			FeedbackText = bWrapsToNextDay
				? FText::Format(
					NSLOCTEXT("OakhavenTown", "MT_FeedbackTimeSkipNextDay", "时光流转至次日【{0} {1}】——{2}。"),
					FText::FromString(NextPhase.PhaseTitle),
					FText::FromString(NextPhase.ClockLabel),
					FText::FromString(NextPhase.RoutineHint))
				: FText::Format(
					NSLOCTEXT("OakhavenTown", "MT_FeedbackTimeSkip", "已推进至【{0} {1}】——{2}。"),
					FText::FromString(NextPhase.PhaseTitle),
					FText::FromString(NextPhase.ClockLabel),
					FText::FromString(NextPhase.RoutineHint));

			if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(GetWorld()))
			{
				const float NextHourOfDay = FMath::Fmod(
					static_cast<float>(UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(NextPhase.TimeHHMM)) / 60.0f,
					24.0f);
				const FString PhaseName = UCB_EGATownDirectorWorldSubsystem::DescribeDailyPhaseForHour(NextHourOfDay);
				TelemetrySub->EmitEvent(TEXT("player_time_skip"), TEXT("TimeSkip_PlayerCottage_01"), FeedbackText.ToString());
				TelemetrySub->EmitGameplayPhaseEvent(
					TimeComp->GetTimeState().Day,
					NextHourOfDay,
					PhaseName,
					FString::Printf(TEXT("player_time_skip %s"), *FeedbackText.ToString()));
			}
		}
	}
	else if (Tag == EGA_Tags::Interactable_Door)
	{
		if (IsValid(AffordanceComponent))
		{
			if (AffordanceComponent->bIsLocked)
			{
				AffordanceComponent->SetLockedAuthoritative(false);
				AffordanceComponent->SetOpenAuthoritative(true);
				bDoorSwungOpen = true;
				FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackDoorUnlocked", "已解锁并推开【{0}】。"), PropName);
			}
			else
			{
				const bool bNextOpen = !AffordanceComponent->bIsOpen;
				AffordanceComponent->SetOpenAuthoritative(bNextOpen);
				bDoorSwungOpen = bNextOpen;
				FeedbackText = bNextOpen
					? FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackDoorOpen", "你推开了【{0}】。"), PropName)
					: FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackDoorClose", "你合上了【{0}】。"), PropName);
			}
		}
		else
		{
			bDoorSwungOpen = !bDoorSwungOpen;
			FeedbackText = bDoorSwungOpen
				? FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackDoorOpen", "你推开了【{0}】。"), PropName)
				: FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackDoorClose", "你合上了【{0}】。"), PropName);
		}
	}
	else if (Tag == EGA_Tags::Interactable_FoodPickup)
	{
		FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackFood", "你品尝了一口新鲜的【{0}】，香甜可口，精神焕发！"), PropName);
	}
	else if (Tag == EGA_Tags::Interactable_Stove)
	{
		bPropActivated = !bPropActivated;
		FeedbackText = bPropActivated
			? FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackStoveOn", "你往【{0}】添了柴火，炉火更旺，暖意融融。"), PropName)
			: FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackStoveOff", "你压低了【{0}】的火势，保持文火慢炖。"), PropName);
	}
	else if (Tag == EGA_Tags::Interactable_Well)
	{
		FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackWell", "你从【{0}】打起一桶清冽甘甜的井水，顿觉神清气爽！"), PropName);
	}
	else if (Tag == EGA_Tags::Interactable_MarketStall)
	{
		FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackMarket", "你浏览了【{0}】上的鲜果与货物，可以按 F 找旁边的行商加里克交谈议价！"), PropName);
	}
	else if (Tag == EGA_Tags::Interactable_Workbench)
	{
		FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackForge", "【{0}】为铁匠大师专职锻造台，炉火正旺，可与铁匠奥林交谈了解工艺！"), PropName);
	}
	else if (Tag == EGA_Tags::Interactable_WorkStation)
	{
		FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackWorkStation", "你查看了【{0}】，观察微镇居民的日常值守与手艺活计。"), PropName);
	}
	else if (Tag == EGA_Tags::Interactable_Bed)
	{
		if (IsValid(AffordanceComponent) && AffordanceComponent->IsOccupied())
		{
			FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackOccupied", "【{0}】正由微镇居民使用中，请稍候。"), PropName);
		}
		else
		{
			FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackBed", "你在【{0}】旁休整片刻，旅途的疲惫一扫而空。"), PropName);
		}
	}
	else if (Tag == EGA_Tags::Interactable_Chair || Tag == EGA_Tags::Interactable_DiningTable)
	{
		if (IsValid(AffordanceComponent) && AffordanceComponent->IsOccupied())
		{
			FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackOccupied", "【{0}】正由微镇居民使用中，请稍候。"), PropName);
		}
		else
		{
			FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackSeat", "你在【{0}】旁稍作歇息，静静观察微镇广场的日常烟火。"), PropName);
		}
	}
	else
	{
		FeedbackText = FText::Format(NSLOCTEXT("OakhavenTown", "MT_FeedbackGeneric", "你使用了【{0}】。"), PropName);
	}

	ApplyPropVisualState();
	RefreshInteractionPrompt();
	ForceNetUpdate();
	CB_MicroTownInternal::SendMicroTownToast(PC, FeedbackText);

	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(GetWorld()))
	{
		const FName ObjId = IsValid(AffordanceComponent) ? AffordanceComponent->ObjectId : GetFName();
		if (Tag == EGA_Tags::Interactable_Door)
		{
			TelemetrySub->EmitGameplayDoorEvent(ObjId.ToString(), FName(TEXT("Player")), TEXT("player_toggle"), bDoorSwungOpen, GetActorLocation());
		}
		else if (Tag == EGA_Tags::Interactable_FoodPickup || Tag == EGA_Tags::Interactable_DiningTable)
		{
			FString PhaseName = TEXT("Unknown");
			if (const UUDSC_TimeWeatherComponent* TimeComp = CB_MicroTownInternal::ResolveTimeWeatherComponent(this))
			{
				const float HourOfDay = FMath::Fmod(
					static_cast<float>(UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(TimeComp->GetTimeOfDay())) / 60.0f,
					24.0f);
				PhaseName = UCB_EGATownDirectorWorldSubsystem::DescribeDailyPhaseForHour(HourOfDay);
			}
			TelemetrySub->EmitGameplayDiningEvent(
				FName(TEXT("Player")),
				CB_MicroTownInternal::ResolveDiningVenueType(ObjId.ToString()),
				ObjId.ToString(),
				TEXT("Table_Home_Player"),
				TEXT("Table_Tavern_01"),
				-1.0f,
				-1.0f,
				PhaseName);
		}
		TelemetrySub->EmitEvent(TEXT("player_prop_interact"), ObjId, FeedbackText.ToString());
	}
}

ACB_EGAMicroTownDirectorActor::ACB_EGAMicroTownDirectorActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
}

void ACB_EGAMicroTownDirectorActor::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	// Visual UDS sky/weather & evening/night lantern lighting run on both standalone/listen-server and remote clients.
	if (World->IsGameWorld() && FApp::CanEverRender() && !GIsAutomationTesting)
	{
		if (bEnableUDSVisualSkyAndWeather)
		{
			EnsureMicroTownUDSVisualRig();
		}

		if (UUDSC_TimeWeatherComponent* TimeComp = CB_MicroTownInternal::ResolveTimeWeatherComponent(this))
		{
			BoundTimeWeatherComponent = TimeComp;
			TimeWeatherStateChangedHandle = TimeComp->OnTimeStateChangedNative.AddUObject(
				this, &ACB_EGAMicroTownDirectorActor::HandleTimeWeatherStateChanged);
		}

		RefreshMicroTownLightingNow();
		World->GetTimerManager().SetTimer(
			LightingSyncTimerHandle,
			this,
			&ACB_EGAMicroTownDirectorActor::RefreshMicroTownLightingNow,
			FMath::Clamp(LightingSyncIntervalSeconds, 0.1f, 5.0f),
			/*inbLoop=*/true);
	}

	if (!HasAuthority() || World->GetNetMode() == NM_Client) return;

	// MicroTown uses consecutive Gregorian daily progression (Day 1 -> Day 2 -> Day 3),
	// overriding the restaurant sparse event-calendar asset that skips non-event dates (Day 1 -> Day 9).
	if (UUDSC_TimeWeatherComponent* AuthTimeComp = CB_MicroTownInternal::ResolveTimeWeatherComponent(this);
		IsValid(AuthTimeComp) && AuthTimeComp->GetCalendarConfig() != nullptr)
	{
		AuthTimeComp->ServerSetCalendarConfig(nullptr, /*bRebuildScheduleNow=*/true);
	}

	if (UCCB_RulesetSubsystem* RulesetSub = UCCB_RulesetSubsystem::Get(World))
	{
		UCCB_CombatRuleSet* DefaultRules = LoadObject<UCCB_CombatRuleSet>(
			nullptr, TEXT("/CoreCombat/Data/Rules/DA_CCB_DefaultRules.DA_CCB_DefaultRules"));
		if (!IsValid(DefaultRules))
		{
			DefaultRules = NewObject<UCCB_CombatRuleSet>(RulesetSub);
		}
		if (IsValid(DefaultRules)) RulesetSub->SetRuleset(DefaultRules);
	}

	if (UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World);
		IsValid(MemSub) && !MemSub->IsSessionOpen())
	{
		MemSub->StartIsolatedSession();
	}

	UCB_EmbodiedAgentBridgeWiring::BindHostPortsToWorld(World);
	BootstrapMicroTownNPCs();

	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(World))
	{
		TelemetrySub->SetLiveTelemetryEnabled(true);
		TelemetrySub->EmitEvent(TEXT("micro_town_ready"), NAME_None, TEXT("L_EGA_MicroTown living town bootstrap completed"));
		TelemetrySub->ForceFlushWorldSnapshotNow(/*bAlsoAppendToJsonl=*/true);
	}

	World->GetTimerManager().SetTimer(
		AutonomyTimerHandle,
		this,
		&ACB_EGAMicroTownDirectorActor::TickMicroTownAutonomy,
		FMath::Clamp(AutonomyTickIntervalSeconds, 0.25f, 5.0f),
		/*inbLoop=*/true);

	if (bScheduleInitialTownBanter)
	{
		World->GetTimerManager().SetTimer(
			InitialBanterTimerHandle,
			this,
			&ACB_EGAMicroTownDirectorActor::TriggerInitialTownBanter,
			6.0f,
			/*inbLoop=*/false);
	}
}

void ACB_EGAMicroTownDirectorActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutonomyTimerHandle);
		World->GetTimerManager().ClearTimer(InitialBanterTimerHandle);
		World->GetTimerManager().ClearTimer(LightingSyncTimerHandle);
	}
	if (BoundTimeWeatherComponent.IsValid() && TimeWeatherStateChangedHandle.IsValid())
	{
		BoundTimeWeatherComponent->OnTimeStateChangedNative.Remove(TimeWeatherStateChangedHandle);
	}
	TimeWeatherStateChangedHandle.Reset();
	BoundTimeWeatherComponent.Reset();
	Super::EndPlay(EndPlayReason);
}

void ACB_EGAMicroTownDirectorActor::EnsureMicroTownUDSVisualRig()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || !FApp::CanEverRender() || GIsAutomationTesting) return;

	UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(World);
	if (!IsValid(ControlSub)) return;

	AActor* SkyActor = ControlSub->GetSkyActor(true);
	AActor* WeatherActor = ControlSub->GetWeatherActor(false);

	if (!IsValid(SkyActor) && FPackageName::DoesPackageExist(TEXT("/Game/UltraDynamicSky/Blueprints/Ultra_Dynamic_Sky")))
	{
		if (UClass* UDSSkyClass = StaticLoadClass(
			AActor::StaticClass(),
			nullptr,
			TEXT("/Game/UltraDynamicSky/Blueprints/Ultra_Dynamic_Sky.Ultra_Dynamic_Sky_C")))
		{
			AActor* SpawnedSky = World->SpawnActorDeferred<AActor>(
				UDSSkyClass,
				FTransform::Identity,
				nullptr,
				nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (IsValid(SpawnedSky))
			{
				SpawnedSky->SetReplicates(false);
				SpawnedSky->Tags.AddUnique(FName(TEXT("UDSC.Sky")));
				SpawnedSky->Tags.AddUnique(FName(TEXT("Ultra_Dynamic_Sky")));
				SpawnedSky->FinishSpawning(FTransform::Identity);
				SkyActor = SpawnedSky;
				SpawnedUDSSkyActor = SpawnedSky;
			}
		}
	}

	if (!IsValid(WeatherActor) && FPackageName::DoesPackageExist(TEXT("/Game/UltraDynamicSky/Blueprints/Ultra_Dynamic_Weather")))
	{
		if (UClass* UDWWeatherClass = StaticLoadClass(
			AActor::StaticClass(),
			nullptr,
			TEXT("/Game/UltraDynamicSky/Blueprints/Ultra_Dynamic_Weather.Ultra_Dynamic_Weather_C")))
		{
			AActor* SpawnedWeather = World->SpawnActorDeferred<AActor>(
				UDWWeatherClass,
				FTransform::Identity,
				nullptr,
				nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (IsValid(SpawnedWeather))
			{
				SpawnedWeather->SetReplicates(false);
				SpawnedWeather->Tags.AddUnique(FName(TEXT("UDSC.Weather")));
				SpawnedWeather->Tags.AddUnique(FName(TEXT("Ultra_Dynamic_Weather")));
				SpawnedWeather->FinishSpawning(FTransform::Identity);
				WeatherActor = SpawnedWeather;
				SpawnedUDWWeatherActor = SpawnedWeather;
			}
		}
	}

	if (IsValid(SkyActor)) ControlSub->SetSkyActor(SkyActor);
	if (IsValid(WeatherActor)) ControlSub->SetWeatherActor(WeatherActor);

	if (UUDSC_TimeWeatherComponent* TimeComp = CB_MicroTownInternal::ResolveTimeWeatherComponent(this))
	{
		const FUDSC_TimeWeatherState& State = TimeComp->GetState();
		ControlSub->SetSkyDate(State.Year, State.Month, State.Day);
		ControlSub->SetTimeOfDay(TimeComp->CalculateContinuousUDSTimeOfDay(), true);
		ControlSub->ConfigureSkyContinuousTime(
			TimeComp->ShouldAnimateUDSTimeOfDay(),
			State.FullDayRealSeconds,
			State.TimeSpeed);
	}
}

void ACB_EGAMicroTownDirectorActor::HandleTimeWeatherStateChanged(const FUDSC_TimeWeatherState& NewState)
{
	RefreshMicroTownLightingNow();
}

void ACB_EGAMicroTownDirectorActor::RefreshMicroTownLightingNow()
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(World);
	float UdsTime0To2400 = 800.0f;
	if (UUDSC_TimeWeatherComponent* TimeComp = CB_MicroTownInternal::ResolveTimeWeatherComponent(this))
	{
		if (!BoundTimeWeatherComponent.IsValid())
		{
			BoundTimeWeatherComponent = TimeComp;
			TimeWeatherStateChangedHandle = TimeComp->OnTimeStateChangedNative.AddUObject(
				this, &ACB_EGAMicroTownDirectorActor::HandleTimeWeatherStateChanged);
			if (IsValid(ControlSub) && IsValid(ControlSub->GetSkyActor(false)))
			{
				const FUDSC_TimeWeatherState& State = TimeComp->GetState();
				ControlSub->SetSkyDate(State.Year, State.Month, State.Day);
				ControlSub->SetTimeOfDay(TimeComp->CalculateContinuousUDSTimeOfDay(), true);
				ControlSub->ConfigureSkyContinuousTime(
					TimeComp->ShouldAnimateUDSTimeOfDay(),
					State.FullDayRealSeconds,
					State.TimeSpeed);
			}
		}
		UdsTime0To2400 = TimeComp->CalculateContinuousUDSTimeOfDay();
	}
	else if (IsValid(ControlSub))
	{
		UdsTime0To2400 = ControlSub->GetCurrentTimeOfDay();
	}

	const float NightFactor = CB_MicroTownInternal::ComputeNightLanternFactor(UdsTime0To2400);
	const bool bHasRealSky = IsValid(ControlSub) && IsValid(ControlSub->GetSkyActor(false));

	for (TActorIterator<APointLight> It(World); It; ++It)
	{
		APointLight* LightActor = *It;
		if (!IsValid(LightActor)) continue;
		UPointLightComponent* PLC = Cast<UPointLightComponent>(LightActor->GetLightComponent());
		if (!IsValid(PLC)) continue;

		if (LightActor->ActorHasTag(FName(TEXT("MicroTown_NightLantern"))))
		{
			const float TargetIntensity = FMath::Lerp(0.0f, 8500.0f, NightFactor);
			PLC->SetVisibility(TargetIntensity > 50.0f);
			PLC->SetIntensity(TargetIntensity);
		}
		else if (LightActor->ActorHasTag(FName(TEXT("MicroTown_WarmFire"))))
		{
			const float TargetIntensity = FMath::Lerp(2800.0f, 7600.0f, NightFactor);
			PLC->SetVisibility(true);
			PLC->SetIntensity(TargetIntensity);
		}
		else if (LightActor->ActorHasTag(FName(TEXT("MicroTown_InteriorLamp"))))
		{
			const float TargetIntensity = FMath::Lerp(2200.0f, 5200.0f, NightFactor);
			PLC->SetVisibility(true);
			PLC->SetIntensity(TargetIntensity);
		}
	}

	// Graceful fallback if Ultra_Dynamic_Sky is absent: rotate our level DirectionalLight smoothly across the day.
	if (!bHasRealSky)
	{
		const FRotator SunRot = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(UdsTime0To2400);
		for (TActorIterator<ADirectionalLight> It(World); It; ++It)
		{
			ADirectionalLight* SunActor = *It;
			if (!IsValid(SunActor) || !SunActor->ActorHasTag(FName(TEXT("MicroTown_FallbackSun")))) continue;
			SunActor->SetActorRotation(SunRot);
			if (UDirectionalLightComponent* DLC = Cast<UDirectionalLightComponent>(SunActor->GetLightComponent()))
			{
				const float DayStrength = 1.0f - NightFactor;
				DLC->SetIntensity(FMath::Lerp(0.45f, 9.0f, DayStrength));
				DLC->SetLightColor(FMath::Lerp(FLinearColor(0.32f, 0.44f, 0.72f), FLinearColor(1.0f, 0.94f, 0.84f), DayStrength));
			}
		}
	}
}

UEGA_SkillDataAsset* ACB_EGAMicroTownDirectorActor::ResolveOrBuildCore6UniversalSkill()
{
	UEGA_SkillDataAsset* Loaded = LoadObject<UEGA_SkillDataAsset>(
		nullptr,
		TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_UniversalEmbodied.DA_EGA_Skill_UniversalEmbodied"));
	if (IsValid(Loaded) && Loaded->ToolSignatures.Num() >= 6) return Loaded;

	UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(this);
	Skill->SkillTag = EGA_Tags::Skill_UniversalEmbodied;
	Skill->DisplayName = FText::FromString(TEXT("核心6原语具身技能"));
	Skill->SOPInstruction = TEXT("使用核心6原语(MoveTo/UseSmartObject/SetPostureOrEmote/TalkToNPC/ManipulateItem/ObserveOrWait)完成日常起居、饮食、劳作、巡逻与多轮社交。");

	auto AddTool = [&Skill](const TCHAR* Name, const TCHAR* Desc, FGameplayTag Tag, TArray<FEGA_MCPToolParamDescriptor> Params)
	{
		FEGA_MCPToolSignature Sig;
		Sig.ToolName = Name;
		Sig.Description = Desc;
		Sig.IntentEventTag = Tag;
		Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		Sig.bProactiveSpeakOnFailure = true;
		Sig.Parameters = MoveTemp(Params);
		Skill->ToolSignatures.Add(MoveTemp(Sig));
	};

	AddTool(TEXT("MoveTo"), TEXT("走/跑/潜行移动"), EGA_Tags::StateTreeEvent_Intent_MoveTo,
		{ CB_MicroTownInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("目标"), true), CB_MicroTownInternal::MakeParam(TEXT("gait"), TEXT("string"), TEXT("walk/run/sneak"), false) });
	AddTool(TEXT("UseSmartObject"), TEXT("操作家具与设施"), EGA_Tags::StateTreeEvent_Intent_UseSmartObject,
		{ CB_MicroTownInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("ObjectId"), true), CB_MicroTownInternal::MakeParam(TEXT("action"), TEXT("string"), TEXT("sit/sleep/open/close/lock/unlock/work/cook/warm_up/read/stand_up"), true) });
	AddTool(TEXT("SetPostureOrEmote"), TEXT("姿态与肢体表情"), EGA_Tags::StateTreeEvent_Intent_SetPosture,
		{ CB_MicroTownInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("standing/sitting/sleeping/crouching/working/leaning"), true) });
	AddTool(TEXT("TalkToNPC"), TEXT("多轮真实NPC互聊与邀约"), EGA_Tags::StateTreeEvent_Intent_TalkToNPC,
		{ CB_MicroTownInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("同伴NPCId"), true), CB_MicroTownInternal::MakeParam(TEXT("topic"), TEXT("string"), TEXT("话题"), false), CB_MicroTownInternal::MakeParam(TEXT("mode"), TEXT("string"), TEXT("chat/invite_follow/lead_way/request_help/confront"), false) });
	AddTool(TEXT("ManipulateItem"), TEXT("拾取放下吃喝递交物品"), EGA_Tags::StateTreeEvent_Intent_ManipulateItem,
		{ CB_MicroTownInternal::MakeParam(TEXT("action"), TEXT("string"), TEXT("pickup/drop/equip/stow/consume/give"), true), CB_MicroTownInternal::MakeParam(TEXT("item_id"), TEXT("string"), TEXT("物品ID"), true) });
	AddTool(TEXT("ObserveOrWait"), TEXT("观察巡逻等待偷听"), EGA_Tags::StateTreeEvent_Intent_ObserveOrWait,
		{ CB_MicroTownInternal::MakeParam(TEXT("mode"), TEXT("string"), TEXT("inspect/patrol/wait/eavesdrop"), true), CB_MicroTownInternal::MakeParam(TEXT("duration"), TEXT("number"), TEXT("秒数"), false) });

	RuntimeTransientAssets.Add(Skill);
	return Skill;
}

UEGA_SkillDataAsset* ACB_EGAMicroTownDirectorActor::ResolveOrBuildCommerceSkill()
{
	UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(this);
	Skill->SkillTag = EGA_Tags::Skill_Commerce;
	Skill->DisplayName = FText::FromString(TEXT("情境商业与工匠交易包"));
	Skill->SOPInstruction = TEXT("仅在真实库存、真实底价和真实委托条件下调用 OpenMerchantShop / NegotiateShopPrice / RevealBackroomStock / ManageCraftCommission / DirectTradeOrServe，严禁凭空造物或突破折扣底线。");

	auto AddCommerceTool = [&Skill](const TCHAR* Name, const TCHAR* Desc, TArray<FEGA_MCPToolParamDescriptor> Params)
	{
		FEGA_MCPToolSignature Sig;
		Sig.ToolName = Name;
		Sig.Description = Desc;
		Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Commerce;
		Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		Sig.bProactiveSpeakOnFailure = true;
		Sig.Parameters = MoveTemp(Params);
		Skill->ToolSignatures.Add(MoveTemp(Sig));
	};

	AddCommerceTool(TEXT("OpenMerchantShop"), TEXT("打开本人真实NI商店货架"), {});
	AddCommerceTool(TEXT("NegotiateShopPrice"), TEXT("按合理底价调整商店单价并刷新货架"), {
		CB_MicroTownInternal::MakeParam(TEXT("item_id"), TEXT("string"), TEXT("商品ID或名称"), true),
		CB_MicroTownInternal::MakeParam(TEXT("proposed_price"), TEXT("number"), TEXT("协商后金币单价"), true)
	});
	AddCommerceTool(TEXT("RevealBackroomStock"), TEXT("将后仓已有真货摆上商店货架"), {
		CB_MicroTownInternal::MakeParam(TEXT("item_id"), TEXT("string"), TEXT("后仓真货ID或名称"), true)
	});
	AddCommerceTool(TEXT("ManageCraftCommission"), TEXT("创建/查询/交付真实锻造定制委托"), {
		CB_MicroTownInternal::MakeParam(TEXT("action"), TEXT("string"), TEXT("create/check_status/deliver"), true),
		CB_MicroTownInternal::MakeParam(TEXT("item_id"), TEXT("string"), TEXT("定制物品ID"), false),
		CB_MicroTownInternal::MakeParam(TEXT("quoted_price"), TEXT("number"), TEXT("报价金币"), false)
	});
	AddCommerceTool(TEXT("DirectTradeOrServe"), TEXT("直接售出或端上本人真实库存货品"), {
		CB_MicroTownInternal::MakeParam(TEXT("item_id"), TEXT("string"), TEXT("货品ID或名称"), true),
		CB_MicroTownInternal::MakeParam(TEXT("quantity"), TEXT("number"), TEXT("数量"), false),
		CB_MicroTownInternal::MakeParam(TEXT("unit_price"), TEXT("number"), TEXT("单价金币"), false)
	});

	RuntimeTransientAssets.Add(Skill);
	return Skill;
}

UEGA_SkillDataAsset* ACB_EGAMicroTownDirectorActor::ResolveOrBuildCrisisSkill()
{
	UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(this);
	Skill->SkillTag = EGA_Tags::Skill_CrisisResponse;
	Skill->DisplayName = FText::FromString(TEXT("情境危机与私下契约包"));
	Skill->SOPInstruction = TEXT("面对冲突或收买契约时严格遵守自身道德准则：守卫与长者断然拒绝贿赂；贪财醉汉收足金币后可执行教训/威慑目标。");

	{
		FEGA_MCPToolSignature Sig;
		Sig.ToolName = TEXT("CrisisAction");
		Sig.Description = TEXT("危机应对(flee/hide/threaten/attack/restrain/alert_guard)");
		Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_CrisisAction;
		Sig.Parameters = { CB_MicroTownInternal::MakeParam(TEXT("action"), TEXT("string"), TEXT("flee/alert_guard/threaten"), true) };
		Skill->ToolSignatures.Add(MoveTemp(Sig));
	}
	{
		FEGA_MCPToolSignature BribeSig;
		BribeSig.ToolName = TEXT("AcceptBribeContract");
		BribeSig.Description = TEXT("接受或拒绝金币收买契约去教训或威慑指定NPC");
		BribeSig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_CrisisAction;
		BribeSig.bProactiveSpeakOnFailure = true;
		BribeSig.Parameters = {
			CB_MicroTownInternal::MakeParam(TEXT("target_npc_id"), TEXT("string"), TEXT("目标NPC名称或ID"), true),
			CB_MicroTownInternal::MakeParam(TEXT("contract_action"), TEXT("string"), TEXT("assault/intimidate"), true),
			CB_MicroTownInternal::MakeParam(TEXT("bribe_gold"), TEXT("number"), TEXT("收买金币数额"), true)
		};
		Skill->ToolSignatures.Add(MoveTemp(BribeSig));
	}

	RuntimeTransientAssets.Add(Skill);
	return Skill;
}

void ACB_EGAMicroTownDirectorActor::BootstrapMicroTownNPCs()
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	UEGA_SkillDataAsset* Core6Skill = ResolveOrBuildCore6UniversalSkill();
	UEGA_SkillDataAsset* CommerceSkill = ResolveOrBuildCommerceSkill();
	UEGA_SkillDataAsset* CrisisSkill = ResolveOrBuildCrisisSkill();

	int32 Index = 0;
	for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
	{
		ACB_EGATownNPCCharacter* TownNPC = *It;
		if (!IsValid(TownNPC)) continue;
		UEGA_AgentComponent* AgentComp = TownNPC->GetAgentComponent();
		if (!IsValid(AgentComp)) continue;

		if (IsValid(Core6Skill) && !AgentComp->InnateSkills.Contains(Core6Skill))
		{
			AgentComp->InnateSkills.Add(Core6Skill);
		}
		if (IsValid(CommerceSkill)) AgentComp->RegisterDynamicSkillCandidate(CommerceSkill);
		if (IsValid(CrisisSkill)) AgentComp->RegisterDynamicSkillCandidate(CrisisSkill);

		// Seed natural morning wake-up needs so villagers follow UDSC human daily phases cleanly instead of starving/collapsing at 08:00.
		switch (Index % 6)
		{
		case 0: // Innkeeper: fresh & social
			AgentComp->VitalNeeds = { 0.30f, 0.90f, 0.58f, 0.10f, 120 };
			break;
		case 1: // Drunkard: mild breakfast appetite
			AgentComp->VitalNeeds = { 0.48f, 0.78f, 0.45f, 0.18f, 18 };
			break;
		case 2: // Elder: calm morning pace
			AgentComp->VitalNeeds = { 0.32f, 0.76f, 0.60f, 0.20f, 65 };
			break;
		case 3: // Merchant: eager to greet customers
			AgentComp->VitalNeeds = { 0.28f, 0.88f, 0.42f, 0.12f, 210 };
			break;
		case 4: // TownGuard: alert morning patrol
			AgentComp->VitalNeeds = { 0.30f, 0.92f, 0.68f, 0.08f, 55 };
			break;
		case 5: // Blacksmith: rested & ready for the forge
		default:
			AgentComp->VitalNeeds = { 0.38f, 0.86f, 0.54f, 0.14f, 95 };
			break;
		}

		AgentComp->SyncAuthoritativeMotionStyle();
		++Index;
	}
}

void ACB_EGAMicroTownDirectorActor::TickMicroTownAutonomy()
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;
	const UCB_EGATownDirectorWorldSubsystem* TownDirector = UCB_EGATownDirectorWorldSubsystem::Get(World);
	if (IsValid(TownDirector) && TownDirector->IsAwaitingStartupBackendConfirmation()) return;
	if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(World))
	{
		HarnessSub->TickAutonomousWorldSimulation(FMath::Clamp(AutonomyTickIntervalSeconds, 0.25f, 5.0f));
	}
}

void ACB_EGAMicroTownDirectorActor::TriggerInitialTownBanter()
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;
	if (const UCB_EGATownDirectorWorldSubsystem* TownDirector = UCB_EGATownDirectorWorldSubsystem::Get(World);
		IsValid(TownDirector) && TownDirector->IsAwaitingStartupBackendConfirmation())
	{
		World->GetTimerManager().SetTimer(
			InitialBanterTimerHandle,
			this,
			&ACB_EGAMicroTownDirectorActor::TriggerInitialTownBanter,
			2.0f,
			/*inbLoop=*/false);
		return;
	}
	UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(World);
	if (!IsValid(HarnessSub)) return;

	TArray<ACB_EGATownNPCCharacter*> Villagers;
	for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
	{
		if (IsValid(*It)) Villagers.Add(*It);
	}
	if (Villagers.Num() < 2) return;

	// Pick the closest idle pair to open a real multi-turn conversation in the village square.
	HarnessSub->StartMultiTurnNPCDialogue(
		Villagers[0],
		Villagers[1],
		TEXT("今天清晨镇上集市刚到货，酒馆炉灶也生起火了"),
		TEXT("chat"),
		3);
}
