// Copyright @Cooker Dev

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/CB_EGAMicroTownActors.h"
#include "Actors/CB_EGATownNPCCharacter.h"
#include "Actors/C_SmartFurnitureActors.h"
#include "Components/BoxComponent.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "CoreCombat/CB_CombatBridgeComponent.h"
#include "EmbodiedGameAgent/CB_EGACombatEscalationComponent.h"
#include "EmbodiedGameAgent/CB_EGACommitmentMapSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/CB_GameplayTags.h"
#include "Types/C_OakhavenTags.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_Tags.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	static constexpr EAutomationTestFlags EGAV2IntegrationTestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	struct FEGAV2ScopedLivingWorldRig
	{
		TStrongObjectPtr<UGameInstance> GameInstance;
		UWorld* World = nullptr;
		UEGA_MemorySubsystem* MemorySub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		UCB_EGATownDirectorWorldSubsystem* TownDirector = nullptr;
		UCB_EGACommitmentMapSubsystem* CommitmentMapSub = nullptr;
		FString TempDbPath;
		TArray<TWeakObjectPtr<AActor>> SpawnedActors;

		bool Initialize(const TCHAR* TestTag)
		{
			if (!GEngine) return false;

			GameInstance.Reset(NewObject<UGameInstance>(GEngine));
			if (!GameInstance.IsValid()) return false;
			GameInstance->Init();

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			const FName UniqueWorldName(*FString::Printf(TEXT("EGAV2_%s_%s"), TestTag, *GuidToken));
			World = UWorld::CreateWorld(EWorldType::Game, false, UniqueWorldName, GetTransientPackage());
			if (!IsValid(World)) return false;

			World->SetGameInstance(GameInstance.Get());
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.OwningGameInstance = GameInstance.Get();
			WorldContext.SetCurrentWorld(World);

			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			if (AWorldSettings* WS = World->GetWorldSettings()) WS->NotifyBeginPlay();

			MemorySub = GameInstance->GetSubsystem<UEGA_MemorySubsystem>();
			PoolSub = GameInstance->GetSubsystem<UEGA_InferencePoolSubsystem>();
			HarnessSub = World->GetSubsystem<UEGA_HarnessWorldSubsystem>();
			TownDirector = World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>();
			CommitmentMapSub = World->GetSubsystem<UCB_EGACommitmentMapSubsystem>();
			if (!IsValid(MemorySub) || !IsValid(TownDirector)) return false;

			TempDbPath = FPaths::Combine(
				FPaths::ProjectSavedDir(),
				TEXT("EmbodiedGameAgent/TestRuns"),
				FString::Printf(TEXT("EGAV2_%s_%s.db"), TestTag, *GuidToken));
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(TempDbPath), true);
			if (!MemorySub->StartIsolatedSession(TempDbPath)) return false;

			if (IsValid(PoolSub))
			{
				PoolSub->CancelAllRequests();
				PoolSub->SetCustomLLMBackend(nullptr);
			}
			if (IsValid(HarnessSub)) HarnessSub->ClearAllNPCContextState();
			if (IsValid(CommitmentMapSub)) CommitmentMapSub->SetMemorySubsystemOverride(MemorySub);
			return true;
		}

		~FEGAV2ScopedLivingWorldRig()
		{
			for (TWeakObjectPtr<AActor>& WeakActor : SpawnedActors)
			{
				if (AActor* Actor = WeakActor.Get(); IsValid(Actor)) Actor->Destroy();
			}
			SpawnedActors.Reset();

			if (IsValid(PoolSub))
			{
				PoolSub->CancelAllRequests();
				PoolSub->SetCustomLLMBackend(nullptr);
			}
			if (IsValid(HarnessSub)) HarnessSub->ClearAllNPCContextState();
			if (IsValid(MemorySub)) MemorySub->CloseSession();

			if (IsValid(World))
			{
				if (GEngine) GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
				World = nullptr;
			}
			if (GameInstance.IsValid())
			{
				GameInstance->Shutdown();
				GameInstance.Reset();
			}

			if (!TempDbPath.IsEmpty())
			{
				IFileManager::Get().Delete(*TempDbPath, false, true, true);
				IFileManager::Get().Delete(*(TempDbPath + TEXT("-wal")), false, true, true);
				IFileManager::Get().Delete(*(TempDbPath + TEXT("-shm")), false, true, true);
			}
		}

		FEGAV2ScopedLivingWorldRig() = default;
		FEGAV2ScopedLivingWorldRig(const FEGAV2ScopedLivingWorldRig&) = delete;
		FEGAV2ScopedLivingWorldRig& operator=(const FEGAV2ScopedLivingWorldRig&) = delete;

		ACB_EGATownNPCCharacter* SpawnTownNPC(
			FName InNPCId,
			int32 InInitialMoneyCoins = 40,
			bool bInIsTownGuard = false,
			bool bInCanFightLethally = false,
			const FGameplayTagContainer& InKnowledgeTags = FGameplayTagContainer(),
			const FVector& Location = FVector::ZeroVector)
		{
			if (!IsValid(World)) return nullptr;
			const FTransform SpawnTM(FRotator::ZeroRotator, Location);
			ACB_EGATownNPCCharacter* NPC = World->SpawnActorDeferred<ACB_EGATownNPCCharacter>(
				ACB_EGATownNPCCharacter::StaticClass(),
				SpawnTM,
				nullptr,
				nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!IsValid(NPC)) return nullptr;

			NPC->NPCId = InNPCId;
			if (UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent()) AgentComp->NPCId = InNPCId;
			NPC->DisplayTitle = FText::FromName(InNPCId);
			NPC->InitialMoneyCoins = InInitialMoneyCoins;
			NPC->bRoleIsTownGuard = bInIsTownGuard;
			NPC->bRoleCanFightLethally = bInCanFightLethally;
			NPC->bUseAnimGenPresentation = false;
			if (!InKnowledgeTags.IsEmpty()) NPC->InitialKnowledgeTags.AppendTags(InKnowledgeTags);

			NPC->FinishSpawning(SpawnTM);
			if (!NPC->HasActorBegunPlay()) NPC->DispatchBeginPlay();
			SpawnedActors.Add(NPC);

			if (UNI_InventoryBaseComponent* Inv = NPC->GetNPCInventoryComponent())
			{
				Inv->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
				if (Inv->GetMoney() != InInitialMoneyCoins) Inv->SetMoney(InInitialMoneyCoins);
			}
			if (UCB_EGACombatEscalationComponent* Escalation = NPC->GetCombatEscalationComponent())
			{
				Escalation->SetMemorySubsystemOverride(MemorySub);
			}
			return NPC;
		}

		ACB_EGAMicroTownSmartPropActor* SpawnSmartProp(
			FName InObjectId,
			const FText& InDisplayName,
			FGameplayTag InInteractableTag,
			UStaticMesh* InBaseMesh,
			const FVector& Location = FVector::ZeroVector)
		{
			if (!IsValid(World)) return nullptr;
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ACB_EGAMicroTownSmartPropActor* Prop = World->SpawnActor<ACB_EGAMicroTownSmartPropActor>(
				ACB_EGAMicroTownSmartPropActor::StaticClass(),
				Location,
				FRotator::ZeroRotator,
				Params);
			if (!IsValid(Prop)) return nullptr;
			SpawnedActors.Add(Prop);

			if (IsValid(Prop->PropStockInventoryComponent))
			{
				Prop->PropStockInventoryComponent->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
			}

			Prop->ConfigureSmartProp(
				InObjectId,
				InDisplayName,
				InInteractableTag,
				TArray<FName>{ TEXT("use"), TEXT("buy") },
				EEGA_NPCPosture::Standing,
				false,
				InBaseMesh);
			return Prop;
		}

		AActor* SpawnDummyActorWithInventory(int32 InitialCoins, UNI_InventoryBaseComponent*& OutInventory, const FVector& Location = FVector::ZeroVector)
		{
			OutInventory = nullptr;
			if (!IsValid(World)) return nullptr;

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* DummyActor = World->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, Params);
			if (!IsValid(DummyActor)) return nullptr;
			SpawnedActors.Add(DummyActor);

			UNI_InventoryBaseComponent* InvComp = NewObject<UNI_InventoryBaseComponent>(DummyActor, TEXT("TestPlayerInventory"));
			if (!IsValid(InvComp)) return DummyActor;

			DummyActor->AddInstanceComponent(InvComp);
			InvComp->RegisterComponent();
			InvComp->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
			InvComp->SetAutoResolveTarget(true);
			InvComp->SetMoney(InitialCoins);
			OutInventory = InvComp;
			return DummyActor;
		}
	};

	UStaticMesh* LoadTestCubeMesh()
	{
		return LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	}

	TArray<FVector> MakeFourStockOffsets()
	{
		return TArray<FVector>{
			FVector(-30.0f, -15.0f, 82.0f),
			FVector(-10.0f, -15.0f, 82.0f),
			FVector(10.0f, -15.0f, 82.0f),
			FVector(30.0f, -15.0f, 82.0f)
		};
	}

	UBoxComponent* FindNamedBoxComponent(const AActor* Actor, FName TargetComponentName)
	{
		if (!IsValid(Actor)) return nullptr;
		TArray<UBoxComponent*> BoxComponents;
		Actor->GetComponents<UBoxComponent>(BoxComponents);
		for (UBoxComponent* Box : BoxComponents)
		{
			if (IsValid(Box) && Box->GetFName() == TargetComponentName) return Box;
		}
		return nullptr;
	}
}

// =================================================================================================
// 1. OakhavenTown.EGAV2.M1.VisibleStockHeldItemAndAutoDoor
// =================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGAV2M1VisibleStockHeldItemAndAutoDoorTest,
	"OakhavenTown.EGAV2.M1.VisibleStockHeldItemAndAutoDoor",
	EGAV2IntegrationTestFlags)

bool FEGAV2M1VisibleStockHeldItemAndAutoDoorTest::RunTest(const FString& Parameters)
{
	FEGAV2ScopedLivingWorldRig Rig;
	if (!TestTrue(TEXT("M1 rig initialized"), Rig.Initialize(TEXT("M1")))) return false;

	UStaticMesh* CubeMesh = LoadTestCubeMesh();
	if (!TestNotNull(TEXT("Loaded /Engine/BasicShapes/Cube.Cube"), CubeMesh)) return false;

	// 1. Visible stock smart prop: 3 bread loaves -> consume 3 -> sold out + prompt tag
	ACB_EGAMicroTownSmartPropActor* BreadProp = Rig.SpawnSmartProp(
		TEXT("Bread_Loaf"),
		FText::FromString(TEXT("酒馆烤面包")),
		EGA_Tags::Interactable_FoodPickup.GetTag(),
		CubeMesh,
		FVector(0.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("Spawned Bread_Loaf smart prop"), BreadProp)) return false;

	BreadProp->bHideBasePropMeshWhenSoldOut = true;
	BreadProp->ConfigureVisibleStock(
		TEXT("Bread_Loaf"),
		OakhavenTags::Item_Food_Bread.GetTag(),
		3,
		4,
		8,
		TEXT("NPC_MT_InnkeeperTom"),
		CubeMesh,
		MakeFourStockOffsets());

	TestEqual(TEXT("Initial VisualStockCount == 3"), BreadProp->GetVisualStockCount(), 3);
	TestEqual(TEXT("Initial VisibleStockSlotMeshCount == 3"), BreadProp->GetVisibleStockSlotMeshCount(), 3);
	TestFalse(TEXT("Prop is not sold out initially"), BreadProp->IsSoldOutOrEmpty());

	const bool bConsumedAll = BreadProp->TryConsumeStockAuthoritative(3, nullptr, false, false);
	TestTrue(TEXT("Consumed all 3 bread loaves authoritatively"), bConsumedAll);
	TestEqual(TEXT("VisualStockCount == 0 after consuming 3"), BreadProp->GetVisualStockCount(), 0);
	TestEqual(TEXT("VisibleStockSlotMeshCount == 0 after consuming 3"), BreadProp->GetVisibleStockSlotMeshCount(), 0);
	TestTrue(TEXT("IsSoldOutOrEmpty() == true after consuming 3"), BreadProp->IsSoldOutOrEmpty());
	if (TestNotNull(TEXT("PropMeshComponent exists"), BreadProp->GetPropMeshComponent()))
	{
		TestFalse(TEXT("Base PropMeshComponent hidden when sold out"), BreadProp->GetPropMeshComponent()->IsVisible());
	}

	UEGA_SmartObjectAffordanceComponent* Affordance = BreadProp->GetAffordanceComponent();
	if (TestNotNull(TEXT("AffordanceComponent exists on BreadProp"), Affordance))
	{
		const FString PromptDesc = Affordance->DescribeAffordanceForPrompt(nullptr, 120.0f);
		TestTrue(
			TEXT("DescribeAffordanceForPrompt reports sold-out marker (已售罄/空盘)"),
			PromptDesc.Contains(TEXT("已售罄/空盘")));
	}

	// 2. Town NPC held item visual sync across forge / cook / haul_flour / clear
	ACB_EGATownNPCCharacter* NPC = Rig.SpawnTownNPC(TEXT("NPC_MT_M1VisualTester"), 50, false, false, FGameplayTagContainer(), FVector(200.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("Spawned M1 visual test TownNPC"), NPC)) return false;

	UNI_HeldItemVisualComponent* HeldVisual = NPC->GetHeldItemVisualComponent();
	if (!TestNotNull(TEXT("HeldItemVisualComponent exists on TownNPC"), HeldVisual)) return false;

	NPC->SyncHeldItemVisualForActivity(TEXT("forge"));
	TestEqual(TEXT("Activity 'forge' equips Item_Hammer"), HeldVisual->GetHeldItemTag(), OakhavenTags::Item_Hammer.GetTag());

	NPC->SyncHeldItemVisualForActivity(TEXT("cook"));
	TestEqual(TEXT("Activity 'cook' equips Item_Weapon_FryingPan"), HeldVisual->GetHeldItemTag(), OakhavenTags::Item_Weapon_FryingPan.GetTag());

	NPC->SyncHeldItemVisualForActivity(TEXT("haul_flour"));
	TestEqual(TEXT("Activity 'haul_flour' equips Item_Flour"), HeldVisual->GetHeldItemTag(), OakhavenTags::Item_Flour.GetTag());

	NPC->SyncHeldItemVisualForActivity(NAME_None);
	TestFalse(TEXT("Activity NAME_None clears held item tag"), HeldVisual->GetHeldItemTag().IsValid());

	// 3. Smart house door: AutoNPCDoorSensorBox + authoritative open/close/lock/unlock
	FActorSpawnParameters DoorSpawnParams;
	DoorSpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AC_SmartDoorActor* HouseDoor = Rig.World->SpawnActor<AC_SmartDoorActor>(
		AC_SmartDoorActor::StaticClass(),
		FVector(400.0f, 0.0f, 0.0f),
		FRotator::ZeroRotator,
		DoorSpawnParams);
	if (!TestNotNull(TEXT("Spawned AC_SmartDoorActor"), HouseDoor)) return false;
	Rig.SpawnedActors.Add(HouseDoor);

	HouseDoor->ConfigureHouseDoor(
		TEXT("House_Tavern"),
		EC_SmartPropOwnership::Public,
		TEXT("NPC_MT_InnkeeperTom"),
		/*bInLocked=*/false,
		FGameplayTag::EmptyTag);

	UBoxComponent* SensorBox = FindNamedBoxComponent(HouseDoor, TEXT("AutoNPCDoorSensorBox"));
	TestNotNull(TEXT("AC_SmartDoorActor mounts AutoNPCDoorSensorBox"), SensorBox);
	TestFalse(TEXT("Configured house door starts unlocked"), HouseDoor->IsDoorLocked());
	TestFalse(TEXT("Configured house door starts closed"), HouseDoor->IsDoorOpen());

	HouseDoor->SetDoorOpenAuthoritative(true);
	TestTrue(TEXT("SetDoorOpenAuthoritative(true) opens door"), HouseDoor->IsDoorOpen());

	HouseDoor->SetDoorOpenAuthoritative(false);
	TestFalse(TEXT("SetDoorOpenAuthoritative(false) closes door"), HouseDoor->IsDoorOpen());

	HouseDoor->SetDoorLockedAuthoritative(true);
	TestTrue(TEXT("SetDoorLockedAuthoritative(true) locks door"), HouseDoor->IsDoorLocked());

	HouseDoor->SetDoorLockedAuthoritative(false);
	TestFalse(TEXT("SetDoorLockedAuthoritative(false) unlocks door"), HouseDoor->IsDoorLocked());

	return true;
}

// =================================================================================================
// 2. OakhavenTown.EGAV2.M2.ConflictQuickOption1SurrenderAndWalkAwayPenalty
// =================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGAV2M2ConflictQuickOption1SurrenderAndWalkAwayPenaltyTest,
	"OakhavenTown.EGAV2.M2.ConflictQuickOption1SurrenderAndWalkAwayPenalty",
	EGAV2IntegrationTestFlags)

bool FEGAV2M2ConflictQuickOption1SurrenderAndWalkAwayPenaltyTest::RunTest(const FString& Parameters)
{
	FEGAV2ScopedLivingWorldRig Rig;
	if (!TestTrue(TEXT("M2 rig initialized"), Rig.Initialize(TEXT("M2")))) return false;

	static const FName TomId(TEXT("NPC_MT_InnkeeperTom"));
	ACB_EGATownNPCCharacter* Tom = Rig.SpawnTownNPC(TomId, 100, false, false, FGameplayTagContainer(), FVector(0.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("Spawned Innkeeper Tom"), Tom)) return false;

	UCB_EGACombatEscalationComponent* CombatEscalation = Tom->GetCombatEscalationComponent();
	if (!TestNotNull(TEXT("Tom has UCB_EGACombatEscalationComponent"), CombatEscalation)) return false;

	UNI_InventoryBaseComponent* PlayerInv = nullptr;
	AActor* PlayerActor = Rig.SpawnDummyActorWithInventory(5, PlayerInv, FVector(120.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("Spawned dummy PlayerActor"), PlayerActor) || !TestNotNull(TEXT("Player inventory mounted"), PlayerInv)) return false;
	TestEqual(TEXT("Player starts with 5 coins"), PlayerInv->GetMoney(), 5);

	// 1. Escalate Tom to L1_VerbalWarning with 20-coin fine
	const bool bEscalatedL1 = CombatEscalation->RequestEscalateConflict(
		Tom,
		PlayerActor,
		EEGA_CombatEscalationLevel::L1_VerbalWarning,
		TEXT("StolenBread"),
		20);
	TestTrue(TEXT("Tom escalated to L1_VerbalWarning"), bEscalatedL1);
	TestEqual(TEXT("EscalationLevel == L1_VerbalWarning"), CombatEscalation->EscalationLevel, EEGA_CombatEscalationLevel::L1_VerbalWarning);
	TestEqual(TEXT("DemandedFineCoins == 20"), CombatEscalation->DemandedFineCoins, 20);

	// 2. Verify conflict quick reply options always put Emergency Surrender at slot #1
	TArray<FEGA_QuickReplyOption> Options;
	CombatEscalation->BuildConflictQuickReplyOptions(Options);
	if (TestEqual(TEXT("BuildConflictQuickReplyOptions yields 3 options"), Options.Num(), 3))
	{
		TestEqual(TEXT("Options[0].OptionId == Surrender"), Options[0].OptionId, FName(TEXT("Surrender")));
		TestTrue(TEXT("Options[0].bIsEmergencyOption == true"), Options[0].bIsEmergencyOption);
	}

	// 3. Player surrenders with 5 coins against 20-coin fine -> deduct 5 coins, record 15-coin unpaid debt
	FString SurrenderSummary;
	const bool bSurrenderAccepted = CombatEscalation->HandlePlayerSurrenderPlea(Tom, PlayerActor, SurrenderSummary);
	TestTrue(TEXT("HandlePlayerSurrenderPlea returned true"), bSurrenderAccepted);
	TestFalse(TEXT("Surrender summary is non-empty"), SurrenderSummary.IsEmpty());
	TestEqual(TEXT("EscalationLevel returned to Peaceful after surrender"), CombatEscalation->EscalationLevel, EEGA_CombatEscalationLevel::Peaceful);
	TestEqual(TEXT("Player's 5 coins deducted to 0"), PlayerInv->GetMoney(), 0);
	TestEqual(TEXT("Tom received the 5 deducted coins"), Tom->GetNPCInventoryComponent()->GetMoney(), 105);

	const FName PlayerSubjectKey = PlayerActor->GetFName();
	const TArray<FEGA_DebtLedgerRow> PlayerDebts = Rig.MemorySub->GetDebtsForDebtor(PlayerSubjectKey, true);
	bool bFound15CoinFineDebt = false;
	for (const FEGA_DebtLedgerRow& Debt : PlayerDebts)
	{
		if (Debt.CreditorId == TomId && Debt.AmountCoins == 15 && Debt.IsUnpaid())
		{
			bFound15CoinFineDebt = true;
			break;
		}
	}
	TestTrue(TEXT("Remaining 15 unpaid fine coins recorded in UEGA_MemorySubsystem debt ledger"), bFound15CoinFineDebt);

	// 4. Re-escalate to L1_VerbalWarning and walk away -> immediate L2_UnarmedBrawl + Respect drop
	FEGA_NPCSubjectRelationRow RelationBefore;
	const bool bHadRelationBefore = Rig.MemorySub->GetSubjectRelation(TomId, PlayerSubjectKey, RelationBefore);
	TestTrue(TEXT("Tom has relation row for player after surrender"), bHadRelationBefore);
	const float RespectBeforeWalkAway = RelationBefore.RespectScore;

	const bool bReEscalatedL1 = CombatEscalation->RequestEscalateConflict(
		Tom,
		PlayerActor,
		EEGA_CombatEscalationLevel::L1_VerbalWarning,
		TEXT("RepeatOffense"),
		20);
	TestTrue(TEXT("Tom re-escalated to L1_VerbalWarning"), bReEscalatedL1);

	CombatEscalation->NotifyTargetWalkedAwayDuringWarning(PlayerActor);
	TestEqual(
		TEXT("Walking away during L1 warning escalates immediately to L2_UnarmedBrawl"),
		CombatEscalation->EscalationLevel,
		EEGA_CombatEscalationLevel::L2_UnarmedBrawl);

	FEGA_NPCSubjectRelationRow RelationAfter;
	const bool bHasRelationAfter = Rig.MemorySub->GetSubjectRelation(TomId, PlayerSubjectKey, RelationAfter);
	TestTrue(TEXT("Tom relation row readable after rude walk-away"), bHasRelationAfter);
	TestTrue(
		TEXT("Rude walk-away drops RespectScore"),
		RelationAfter.RespectScore < RespectBeforeWalkAway);

	return true;
}

// =================================================================================================
// 3. OakhavenTown.EGAV2.M3.SupplyChainDebtBrawlAndGWMCommitments
// =================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGAV2M3SupplyChainDebtBrawlAndGWMCommitmentsTest,
	"OakhavenTown.EGAV2.M3.SupplyChainDebtBrawlAndGWMCommitments",
	EGAV2IntegrationTestFlags)

bool FEGAV2M3SupplyChainDebtBrawlAndGWMCommitmentsTest::RunTest(const FString& Parameters)
{
	FEGAV2ScopedLivingWorldRig Rig;
	if (!TestTrue(TEXT("M3 rig initialized"), Rig.Initialize(TEXT("M3")))) return false;

	UStaticMesh* CubeMesh = LoadTestCubeMesh();
	if (!TestNotNull(TEXT("Loaded /Engine/BasicShapes/Cube.Cube"), CubeMesh)) return false;

	static const FName TomId(TEXT("NPC_MT_InnkeeperTom"));
	static const FName GarrickId(TEXT("NPC_MT_MerchantGarrick"));
	static const FName OrinId(TEXT("NPC_MT_BlacksmithOrin"));
	static const FName BramId(TEXT("NPC_MT_WoodcutterBram"));

	FGameplayTagContainer OrinKnowledge;
	OrinKnowledge.AddTag(EGA_Tags::Knowledge_MasterCraftsman.GetTag());

	ACB_EGATownNPCCharacter* Tom = Rig.SpawnTownNPC(TomId, 120, false, false, FGameplayTagContainer(), FVector(0.0f, 0.0f, 0.0f));
	ACB_EGATownNPCCharacter* Garrick = Rig.SpawnTownNPC(GarrickId, 210, false, false, FGameplayTagContainer(), FVector(300.0f, 0.0f, 0.0f));
	ACB_EGATownNPCCharacter* Orin = Rig.SpawnTownNPC(OrinId, 90, false, true, OrinKnowledge, FVector(600.0f, 0.0f, 0.0f));
	ACB_EGATownNPCCharacter* Bram = Rig.SpawnTownNPC(BramId, 4, false, false, FGameplayTagContainer(), FVector(120.0f, 150.0f, 0.0f));

	if (!TestNotNull(TEXT("Spawned Tom"), Tom)
		|| !TestNotNull(TEXT("Spawned Garrick"), Garrick)
		|| !TestNotNull(TEXT("Spawned Orin"), Orin)
		|| !TestNotNull(TEXT("Spawned Bram"), Bram))
	{
		return false;
	}

	if (UNI_InventoryBaseComponent* OrinInv = Orin->GetNPCInventoryComponent())
	{
		OrinInv->TryAddItemByTag(OakhavenTags::Item_IronIngot.GetTag(), 2);
		OrinInv->TryAddItemByTag(OakhavenTags::Item_Coal.GetTag(), 2);
	}

	ACB_EGAMicroTownSmartPropActor* BreadProp = Rig.SpawnSmartProp(
		TEXT("Bread_Loaf"),
		FText::FromString(TEXT("酒馆面包盘")),
		EGA_Tags::Interactable_FoodPickup.GetTag(),
		CubeMesh,
		FVector(50.0f, 0.0f, 0.0f));
	ACB_EGAMicroTownSmartPropActor* MarketStall = Rig.SpawnSmartProp(
		TEXT("MarketStall_01"),
		FText::FromString(TEXT("市集货摊")),
		EGA_Tags::Interactable_MarketStall.GetTag(),
		CubeMesh,
		FVector(320.0f, 0.0f, 0.0f));
	ACB_EGAMicroTownSmartPropActor* ForgeWorkbench = Rig.SpawnSmartProp(
		TEXT("Workbench_Forge_01"),
		FText::FromString(TEXT("铁匠锻造台")),
		EGA_Tags::Interactable_Workbench.GetTag(),
		CubeMesh,
		FVector(620.0f, 0.0f, 0.0f));

	if (!TestNotNull(TEXT("Spawned Bread_Loaf"), BreadProp)
		|| !TestNotNull(TEXT("Spawned MarketStall_01"), MarketStall)
		|| !TestNotNull(TEXT("Spawned Workbench_Forge_01"), ForgeWorkbench))
	{
		return false;
	}

	const TArray<FVector> StockOffsets = MakeFourStockOffsets();
	BreadProp->ConfigureVisibleStock(TEXT("Bread_Loaf"), OakhavenTags::Item_Food_Bread.GetTag(), 2, 4, 8, TomId, CubeMesh, StockOffsets);
	MarketStall->ConfigureVisibleStock(TEXT("Flour_Sack"), OakhavenTags::Item_Flour.GetTag(), 1, 4, 10, GarrickId, CubeMesh, StockOffsets);
	ForgeWorkbench->OwnerShopNPCId = OrinId;

	TestEqual(TEXT("TownDirector finds Tom"), Rig.TownDirector->FindTownNPCById(TomId), Tom);
	TestEqual(TEXT("TownDirector finds Garrick"), Rig.TownDirector->FindTownNPCById(GarrickId), Garrick);
	TestEqual(TEXT("TownDirector finds Orin"), Rig.TownDirector->FindTownNPCById(OrinId), Orin);
	TestEqual(TEXT("TownDirector finds Bram"), Rig.TownDirector->FindTownNPCById(BramId), Bram);
	TestEqual(TEXT("TownDirector finds Bread_Loaf"), Rig.TownDirector->FindSmartPropByObjectId(TEXT("Bread_Loaf")), BreadProp);

	// 1. Rain delay: morning Heavy Rain at 8.0h blocks restock and raises price multiplier
	const bool bRainRestockOk = Rig.TownDirector->ProcessGarrickMorningRestock(1, 8.0f, TEXT("Heavy Rain"));
	TestFalse(TEXT("Heavy Rain at 08:00 delays Garrick morning restock"), bRainRestockOk);
	TestTrue(TEXT("bGarrickRestockDelayedByRain == true during rain delay"), Rig.TownDirector->IsGarrickRestockDelayedByRain());
	TestTrue(TEXT("CurrentMarketPriceMultiplier > 1.0 during rain delay"), Rig.TownDirector->GetCurrentMarketPriceMultiplier() > 1.0f);

	// 2. Zero conjuring check: with Bread_Loaf == 1, Tom == 0 Flour, and Garrick == 0 Flour, Tom cannot conjure bread
	TestTrue(TEXT("Consume 1 bread so Bread_Loaf stock drops to 1"), BreadProp->TryConsumeStockAuthoritative(1, nullptr, false, false));
	TestEqual(TEXT("Bread_Loaf stock is now 1"), BreadProp->GetVisualStockCount(), 1);
	TestEqual(TEXT("Tom starts with 0 Flour"), Tom->GetNPCInventoryComponent()->GetItemCountByTag(OakhavenTags::Item_Flour.GetTag()), 0);
	TestFalse(TEXT("Zero conjuring: Tom cooking cycle fails when neither Tom nor Garrick has Flour"), Rig.TownDirector->ProcessTomTavernCookingCycle());
	TestEqual(TEXT("Bread_Loaf stock stays at 1 when Flour is unavailable"), BreadProp->GetVisualStockCount(), 1);

	// Clear weather at 11.0h succeeds and stocks Garrick with real Flour
	const bool bClearRestockOk = Rig.TownDirector->ProcessGarrickMorningRestock(1, 11.0f, TEXT("Clear"));
	TestTrue(TEXT("Clear weather at 11:00 completes Garrick morning restock"), bClearRestockOk);
	TestFalse(TEXT("bGarrickRestockDelayedByRain cleared after restock"), Rig.TownDirector->IsGarrickRestockDelayedByRain());
	TestTrue(
		TEXT("Garrick now holds real Flour stock"),
		Garrick->GetNPCInventoryComponent()->GetItemCountByTag(OakhavenTags::Item_Flour.GetTag()) >= 2);

	// Cycle 1: Tom buys real Flour from Garrick (coins transfer Tom -> Garrick, Tom carries haul_flour)
	const int32 TomCoinsBeforePurchase = Tom->GetNPCInventoryComponent()->GetMoney();
	const int32 GarrickCoinsBeforePurchase = Garrick->GetNPCInventoryComponent()->GetMoney();
	const bool bPurchaseCycleOk = Rig.TownDirector->ProcessTomTavernCookingCycle();
	TestTrue(TEXT("Cooking cycle 1 executes real Flour purchase from Garrick"), bPurchaseCycleOk);
	TestTrue(TEXT("Tom coins decreased after buying Flour"), Tom->GetNPCInventoryComponent()->GetMoney() < TomCoinsBeforePurchase);
	TestTrue(TEXT("Garrick coins increased after selling Flour"), Garrick->GetNPCInventoryComponent()->GetMoney() > GarrickCoinsBeforePurchase);
	TestEqual(TEXT("Tom gained 2 Flour from Garrick"), Tom->GetNPCInventoryComponent()->GetItemCountByTag(OakhavenTags::Item_Flour.GetTag()), 2);
	TestEqual(TEXT("Tom carries haul_flour visual after purchase"), Tom->GetHeldItemVisualComponent()->GetHeldItemTag(), OakhavenTags::Item_Flour.GetTag());
	TestEqual(TEXT("Bread_Loaf stock still 1 before baking cycle"), BreadProp->GetVisualStockCount(), 1);

	// Cycle 2: Tom consumes 1 real Flour and adds +2 visible bread loaves
	const bool bBakeCycleOk = Rig.TownDirector->ProcessTomTavernCookingCycle();
	TestTrue(TEXT("Cooking cycle 2 bakes real bread from 1 Flour"), bBakeCycleOk);
	TestEqual(TEXT("Tom consumed 1 Flour (1 remaining)"), Tom->GetNPCInventoryComponent()->GetItemCountByTag(OakhavenTags::Item_Flour.GetTag()), 1);
	TestEqual(TEXT("Bread_Loaf stock increased by +2 (1 -> 3)"), BreadProp->GetVisualStockCount(), 3);
	TestEqual(TEXT("Tom equips frying pan while cooking"), Tom->GetHeldItemVisualComponent()->GetHeldItemTag(), OakhavenTags::Item_Weapon_FryingPan.GetTag());

	// 3. Broke Bram credit -> Day 2 overdue debt -> Tom escalates to L2_UnarmedBrawl against Bram
	TestEqual(TEXT("Bram is broke with 4 coins"), Bram->GetNPCInventoryComponent()->GetMoney(), 4);
	const bool bMealOnCreditOk = Rig.TownDirector->ProcessVillagerMealOrCredit(Bram, 1);
	TestTrue(TEXT("Broke Bram eats on tavern credit"), bMealOnCreditOk);
	TestEqual(TEXT("Bread_Loaf stock decremented to 2 after Bram meal"), BreadProp->GetVisualStockCount(), 2);

	const TArray<FEGA_DebtLedgerRow> BramDebtsDay1 = Rig.MemorySub->GetDebtsForDebtor(BramId, true);
	bool bHasOpenTabToTom = false;
	for (const FEGA_DebtLedgerRow& Debt : BramDebtsDay1)
	{
		if (Debt.DebtorId == BramId && Debt.CreditorId == TomId && Debt.Status == EEGA_DebtStatus::Open && Debt.DueDay == 2)
		{
			bHasOpenTabToTom = true;
			break;
		}
	}
	TestTrue(TEXT("Day 1 credit recorded open FEGA_DebtLedgerRow (Bram -> Tom)"), bHasOpenTabToTom);

	const int32 OverdueProcessed = Rig.TownDirector->ProcessOverdueDebtCollections(2);
	TestTrue(TEXT("Day 2 ProcessOverdueDebtCollections processed >= 1 overdue debt"), OverdueProcessed >= 1);

	const TArray<FEGA_DebtLedgerRow> BramDebtsDay2 = Rig.MemorySub->GetDebtsForDebtor(BramId, true);
	bool bHasOverdueTabToTom = false;
	for (const FEGA_DebtLedgerRow& Debt : BramDebtsDay2)
	{
		if (Debt.DebtorId == BramId && Debt.CreditorId == TomId && Debt.Status == EEGA_DebtStatus::Overdue)
		{
			bHasOverdueTabToTom = true;
			break;
		}
	}
	TestTrue(TEXT("Day 2 marks Bram's unpaid debt as Overdue"), bHasOverdueTabToTom);

	UCB_EGACombatEscalationComponent* TomCombat = Tom->GetCombatEscalationComponent();
	if (TestNotNull(TEXT("Tom CombatEscalation exists"), TomCombat))
	{
		TestEqual(TEXT("Overdue debt escalates Tom into L2_UnarmedBrawl"), TomCombat->EscalationLevel, EEGA_CombatEscalationLevel::L2_UnarmedBrawl);
		TestEqual(TEXT("Tom brawls specifically against Bram"), TomCombat->ActiveOpponentActor.Get(), static_cast<AActor*>(Bram));
	}

	// 4. Cross-Day Commitment for Orin (CraftOrder) -> GWM quest & tracking projection
	FEGA_CommitmentProposal CraftProposal;
	CraftProposal.PromisorId = OrinId;
	CraftProposal.PromiseeKey = FName(TEXT("Player_Local"));
	CraftProposal.Kind = EEGA_CommitmentKind::CraftOrder;
	CraftProposal.ItemId = FName(TEXT("Iron_Longsword"));
	CraftProposal.Quantity = 1;
	CraftProposal.AgreedPrice = 65;
	CraftProposal.LocationTag = EGA_Tags::Location_Blacksmith.GetTag();
	CraftProposal.DueDay = 2;
	CraftProposal.DueHour = 12.0f;
	CraftProposal.Notes = TEXT("次日正午铁匠铺交付精锻长剑");

	FString CommitmentId;
	FString RejectionReason;
	const bool bCommitmentCreated = Rig.TownDirector->CreateValidatedCommitment(CraftProposal, CommitmentId, RejectionReason);
	TestTrue(TEXT("CreateValidatedCommitment succeeds for Orin CraftOrder"), bCommitmentCreated);
	TestFalse(TEXT("Created CommitmentId is non-empty"), CommitmentId.IsEmpty());
	TestTrue(TEXT("RejectionReason is empty on success"), RejectionReason.IsEmpty());

	if (TestNotNull(TEXT("UCB_EGACommitmentMapSubsystem exists on game world"), Rig.CommitmentMapSub))
	{
		const TArray<FEGA_CommitmentRow> OpenCommitments = Rig.MemorySub->GetAllOpenCommitments();
		TArray<FGWM_QuestSourceData> QuestSources;
		TArray<FGWM_TrackingTarget> TrackingTargets;
		Rig.CommitmentMapSub->BuildCommitmentQuestSources(OpenCommitments, 1, 11.0f, QuestSources, TrackingTargets);

		bool bFoundProjectedQuestSource = false;
		for (const FGWM_QuestSourceData& Source : QuestSources)
		{
			if (Source.QuestTag == CookerBridgeTags::Quest_EGA_Commitment.GetTag() && Source.WorldLocations.Num() > 0)
			{
				bFoundProjectedQuestSource = true;
				break;
			}
		}
		TestTrue(TEXT("BuildCommitmentQuestSources produces FGWM_QuestSourceData with Quest_EGA_Commitment"), bFoundProjectedQuestSource);

		bool bFoundProjectedTrackingTarget = false;
		for (const FGWM_TrackingTarget& Target : TrackingTargets)
		{
			if (Target.TrackableId.ExternalId == FName(*CommitmentId)
				&& Target.TrackableId.SemanticTag == CookerBridgeTags::Quest_EGA_Commitment.GetTag()
				&& Target.bCanTrack)
			{
				bFoundProjectedTrackingTarget = true;
				break;
			}
		}
		TestTrue(TEXT("BuildCommitmentQuestSources produces matching FGWM_TrackingTarget"), bFoundProjectedTrackingTarget);
	}

	return true;
}

// =================================================================================================
// 4. OakhavenTown.EGAV2.M4.NonLethalL2KnockoutAndLethalL3PermanentDeath
// =================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGAV2M4NonLethalL2KnockoutAndLethalL3PermanentDeathTest,
	"OakhavenTown.EGAV2.M4.NonLethalL2KnockoutAndLethalL3PermanentDeath",
	EGAV2IntegrationTestFlags)

bool FEGAV2M4NonLethalL2KnockoutAndLethalL3PermanentDeathTest::RunTest(const FString& Parameters)
{
	FEGAV2ScopedLivingWorldRig Rig;
	if (!TestTrue(TEXT("M4 rig initialized"), Rig.Initialize(TEXT("M4")))) return false;

	UStaticMesh* CubeMesh = LoadTestCubeMesh();
	if (!TestNotNull(TEXT("Loaded /Engine/BasicShapes/Cube.Cube"), CubeMesh)) return false;

	static const FName TomId(TEXT("NPC_MT_InnkeeperTom"));
	static const FName RoderickId(TEXT("NPC_MT_GuardRoderick"));
	static const FName OrinId(TEXT("NPC_MT_BlacksmithOrin"));

	ACB_EGATownNPCCharacter* Tom = Rig.SpawnTownNPC(TomId, 120, /*bIsGuard=*/false, /*bCanFightLethally=*/false, FGameplayTagContainer(), FVector(0.0f, 0.0f, 0.0f));
	ACB_EGATownNPCCharacter* Roderick = Rig.SpawnTownNPC(RoderickId, 80, /*bIsGuard=*/true, /*bCanFightLethally=*/true, FGameplayTagContainer(), FVector(250.0f, 0.0f, 0.0f));
	ACB_EGATownNPCCharacter* Orin = Rig.SpawnTownNPC(OrinId, 90, /*bIsGuard=*/false, /*bCanFightLethally=*/true, FGameplayTagContainer(), FVector(500.0f, 0.0f, 0.0f));

	UNI_InventoryBaseComponent* AggressorInv = nullptr;
	AActor* AggressorActor = Rig.SpawnDummyActorWithInventory(50, AggressorInv, FVector(100.0f, 0.0f, 0.0f));

	if (!TestNotNull(TEXT("Spawned Tom (civilian shop owner)"), Tom)
		|| !TestNotNull(TEXT("Spawned Roderick (Town Guard)"), Roderick)
		|| !TestNotNull(TEXT("Spawned Orin (Blacksmith)"), Orin)
		|| !TestNotNull(TEXT("Spawned Aggressor actor"), AggressorActor))
	{
		return false;
	}

	// Give Tom real Flour so any post-death cooking cycle failure is strictly due to permanent death
	if (UNI_InventoryBaseComponent* TomInv = Tom->GetNPCInventoryComponent())
	{
		TomInv->TryAddItemByTag(OakhavenTags::Item_Flour.GetTag(), 2);
	}

	ACB_EGAMicroTownSmartPropActor* BreadProp = Rig.SpawnSmartProp(
		TEXT("Bread_Loaf"),
		FText::FromString(TEXT("酒馆面包盘")),
		EGA_Tags::Interactable_FoodPickup.GetTag(),
		CubeMesh,
		FVector(40.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("Spawned Bread_Loaf owned by Tom"), BreadProp)) return false;
	BreadProp->ConfigureVisibleStock(TEXT("Bread_Loaf"), OakhavenTags::Item_Food_Bread.GetTag(), 1, 4, 8, TomId, CubeMesh, MakeFourStockOffsets());

	// 1. Verify all 4 modular CGAS AttributeSets + CCB/CB/EGA combat components on TownNPC
	UAbilitySystemComponent* ASC = Tom->GetAbilitySystemComponent();
	if (!TestNotNull(TEXT("Tom mounts UCGAS_AbilitySystemComponent"), ASC)) return false;

	const UCGAS_VitalSet* VitalSet = ASC->GetSet<UCGAS_VitalSet>();
	const UCGAS_ResourceSet* ResourceSet = ASC->GetSet<UCGAS_ResourceSet>();
	const UCGAS_CombatSet* CombatSet = ASC->GetSet<UCGAS_CombatSet>();
	const UCGAS_MetaSet* MetaSet = ASC->GetSet<UCGAS_MetaSet>();

	TestNotNull(TEXT("CGAS VitalSet mounted on Tom"), VitalSet);
	TestNotNull(TEXT("CGAS ResourceSet mounted on Tom"), ResourceSet);
	TestNotNull(TEXT("CGAS CombatSet mounted on Tom"), CombatSet);
	TestNotNull(TEXT("CGAS MetaSet mounted on Tom"), MetaSet);
	TestNotNull(TEXT("UCCB_CombatComponent mounted on Tom"), Tom->GetCombatComponent());
	TestNotNull(TEXT("UCB_CombatBridgeComponent mounted on Tom"), Tom->GetCombatBridgeComponent());

	UCB_EGACombatEscalationComponent* TomCombat = Tom->GetCombatEscalationComponent();
	UEGA_AgentComponent* TomAgent = Tom->GetAgentComponent();
	if (!TestNotNull(TEXT("UCB_EGACombatEscalationComponent mounted on Tom"), TomCombat)
		|| !TestNotNull(TEXT("UEGA_AgentComponent mounted on Tom"), TomAgent)
		|| !VitalSet)
	{
		return false;
	}

	// 2. Non-Lethal L2 Brawl -> LLM suspended, 999 unarmed damage locks at >= 1 HP KnockedOut, wake up with Injured tag
	const bool bEscalatedL2 = TomCombat->RequestEscalateConflict(
		Tom,
		AggressorActor,
		EEGA_CombatEscalationLevel::L2_UnarmedBrawl,
		TEXT("TavernBrawl"),
		0);
	TestTrue(TEXT("Tom escalated to L2_UnarmedBrawl"), bEscalatedL2);
	TestTrue(TEXT("LLM inference suspended during L2 combat (0-token combat)"), TomAgent->IsCombatLLMInferenceSuspended());

	const bool bAppliedUnarmed = TomCombat->ApplyUnarmedDamageForTest(999.0f, AggressorActor);
	TestTrue(TEXT("ApplyUnarmedDamageForTest(999.0f) succeeded"), bAppliedUnarmed);
	TestTrue(TEXT("Non-lethal L2 protection clamps VitalSet Health >= 1.0f"), VitalSet->GetHealth() >= 1.0f);
	TestEqual(TEXT("Tom enters KnockedOut state in L2 brawl"), TomCombat->IncapacitationState, EEGA_CombatIncapacitationState::KnockedOut);
	TestFalse(TEXT("Tom is NOT permanently deceased after L2 knockout"), Tom->IsPermanentlyDeceased());

	TomCombat->ForceWakeUpFromKnockoutForTest();
	TestEqual(TEXT("Tom returns to Active state after knockout wakeup"), TomCombat->IncapacitationState, EEGA_CombatIncapacitationState::Active);
	TestTrue(
		TEXT("Tom retains AnimStyle_State_Injured after knockout wakeup"),
		TomAgent->ActiveStateTags.HasTag(EGA_Tags::AnimStyle_State_Injured.GetTag()));

	// 3. Lethal L3 Armed -> 999 lethal damage causes true permanent death, shop closure, halt, & locked murder memory
	const bool bEscalatedL3 = TomCombat->RequestEscalateConflict(
		Tom,
		AggressorActor,
		EEGA_CombatEscalationLevel::L3_LethalArmed,
		TEXT("ArmedAssault"),
		50);
	TestTrue(TEXT("Tom escalated to L3_LethalArmed"), bEscalatedL3);

	const bool bAppliedLethal = TomCombat->ApplyLethalDamageForTest(999.0f, AggressorActor);
	TestTrue(TEXT("ApplyLethalDamageForTest(999.0f) succeeded"), bAppliedLethal);
	TestEqual(TEXT("Tom enters PermanentlyDead state in L3"), TomCombat->IncapacitationState, EEGA_CombatIncapacitationState::PermanentlyDead);
	TestTrue(TEXT("Tom->IsPermanentlyDeceased() == true"), Tom->IsPermanentlyDeceased());

	if (TestNotNull(TEXT("Bread_Loaf AffordanceComponent exists"), BreadProp->GetAffordanceComponent()))
	{
		TestTrue(TEXT("Tom's Bread_Loaf shop permanently closed upon death"), BreadProp->GetAffordanceComponent()->IsShopPermanentlyClosed());
	}
	TestTrue(
		TEXT("TownDirector marks NPC_MT_InnkeeperTom permanently halted"),
		Rig.TownDirector->IsNPCOrShopPermanentlyHalted(TomId));
	TestFalse(
		TEXT("ProcessTomTavernCookingCycle returns false after Tom's permanent death"),
		Rig.TownDirector->ProcessTomTavernCookingCycle());

	// Verify living villager Roderick received permanent locked (>=95 importance) murder/grief memory
	TArray<FEGA_EpisodicMemorySlot> RoderickMemories;
	TestTrue(TEXT("Queried Roderick episodic memories"), Rig.MemorySub->GetEpisodicMemories(RoderickId, RoderickMemories));
	bool bFoundLockedMurderMemory = false;
	for (const FEGA_EpisodicMemorySlot& Slot : RoderickMemories)
	{
		if (Slot.bPermanentLocked
			&& Slot.InitialImportance >= 95.0f
			&& Slot.VerbTag == EGA_Tags::Verb_Murder.GetTag())
		{
			bFoundLockedMurderMemory = true;
			break;
		}
	}
	TestTrue(TEXT("Living villager Roderick received permanent locked (>=95 importance) murder memory"), bFoundLockedMurderMemory);
	if (TestNotNull(TEXT("Roderick AgentComponent exists"), Roderick->GetAgentComponent()))
	{
		TestTrue(
			TEXT("Roderick receives State_Bereaved tag after Tom's murder"),
			Roderick->GetAgentComponent()->ActiveStateTags.HasTag(EGA_Tags::State_Bereaved.GetTag()));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
