// Copyright @Cooker Dev

#include "Actors/C_CardGameTableActor.h"

#include "AIController.h"
#include "Actors/CB_EGATownNPCCharacter.h"
#include "AlphaBlend.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "BrainComponent.h"
#include "Components/BoxComponent.h"
#include "Components/C_CardGameSessionComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/CB_InteractionMotionComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "OakhavenTownModule.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "SmartObjectComponent.h"
#include "Solvers/C_CardGameDDZBotSolver.h"
#include "TimerManager.h"
#include "Types/C_OakhavenTags.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "OakhavenCardGameTable"

namespace OakhavenCardTableInternal
{
	static const FName GBuildingInventoryId(TEXT("BuildingBackpack"));
	static const FName GBuildingInventoryTag(TEXT("BuildingInventory"));
	static const TCHAR* GDefaultChairMeshPath = TEXT("/Game/StylizedIsland/Mesh/Props/SM_Stylized_Chair/SM_Stylized_Chair_mesh/SM_Stylized_Chair.SM_Stylized_Chair");
	// 优先使用原生 UEFN 坐姿 AS_Sit_02 / AS_Sit_01，其次兼容 GASP SK_Mannequin 与 Polyart SKEL_Mannequin 骨架
	static const TCHAR* GSitAnimFallbackPaths[] = {
		TEXT("/Game/AnimGenDataset/03_Precision_Montages_Interactions/01_Furniture_Sit_Sleep_Piano/AS_Sit_02.AS_Sit_02"),
		TEXT("/Game/AnimGenDataset/03_Precision_Montages_Interactions/01_Furniture_Sit_Sleep_Piano/AS_Sit_01.AS_Sit_01"),
		TEXT("/Game/FreeAnimationLibrary/Animations/Update_2/Chair/AS_Sit_02.AS_Sit_02"),
		TEXT("/Game/FreeAnimationLibrary/Animations/Update_2/Chair/AS_Sit_01.AS_Sit_01"),
		TEXT("/Game/ActorCore_Sample_Motions/Idle_walk_sit_Male_Motion/Male_Sit_talk_Anim.Male_Sit_talk_Anim"),
		TEXT("/Game/ActorCore_Sample_Motions/Idle_walk_sit_Female_Motion/Female_Sit_talk_Anim.Female_Sit_talk_Anim")
	};

	static APlayerController* ResolveCardPlayerPC(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (APlayerController* PC = Cast<APlayerController>(Actor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(Actor)) return Cast<APlayerController>(Pawn->GetController());
		if (const APlayerState* PS = Cast<APlayerState>(Actor)) return Cast<APlayerController>(PS->GetOwningController());
		return nullptr;
	}

	static void SendCardToast(AActor* Actor, const FText& Message)
	{
		APlayerController* PC = ResolveCardPlayerPC(Actor);
		if (!IsValid(PC)) return;
		if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
		{
			BridgePC->ReceiveBridgeInfoMessage(Message);
		}
	}

	static const TCHAR* GetPropMeshPath(EC_CardTablePropStyle Style)
	{
		switch (Style)
		{
		case EC_CardTablePropStyle::WoodenCrate:
			return TEXT("/Game/Stylized_Village/Assets/Props/Furniture/SM_Crate_01.SM_Crate_01");
		case EC_CardTablePropStyle::WoodenTable:
			return TEXT("/Game/StylizedIsland/Mesh/Props/SM_Table/SM_Stylized_Table_mesh/SM_Stylized_Table_A.SM_Stylized_Table_A");
		case EC_CardTablePropStyle::WoodenBarrel:
		default:
			return TEXT("/Game/StylizedIsland/Mesh/Props/SM_Barrel/SM_Stylized_Barrel_Mesh/_Stylized_Barrel._Stylized_Barrel");
		}
	}

	static int32 ComputeVisibleHandValue(const TArray<FMGC_PlayingCard>& Deck, const TArray<int32>& CardIds, bool& bOutSoft)
	{
		TArray<FMGC_PlayingCard> Cards;
		Cards.Reserve(CardIds.Num());
		for (int32 Id : CardIds)
		{
			if (Deck.IsValidIndex(Id)) Cards.Add(Deck[Id]);
		}
		return FMGC_BlackjackState::HandValue(Cards, bOutSoft);
	}
}

AC_CardGameTableActor::AC_CardGameTableActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	SetReplicatingMovement(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	TableBaseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TableBaseMesh"));
	TableBaseMesh->SetupAttachment(SceneRoot);
	TableBaseMesh->SetCollisionProfileName(TEXT("BlockAll"));

	// 三把内置 KCD2 木椅：Seat 0（主位 +X）、Seat 1（左对面）、Seat 2（右对面）
	PlayerChairMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerChairMesh"));
	PlayerChairMesh->SetupAttachment(SceneRoot);
	PlayerChairMesh->SetCollisionProfileName(TEXT("BlockAll"));
	PlayerChairMesh->SetRelativeLocation(FVector(96.0f, 0.0f, 0.0f));
	PlayerChairMesh->SetRelativeRotation(FRotator(0.0f, 180.0f + ChairForwardYawOffsetDeg, 0.0f));

	OpponentChairMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OpponentChairMesh"));
	OpponentChairMesh->SetupAttachment(SceneRoot);
	OpponentChairMesh->SetCollisionProfileName(TEXT("BlockAll"));
	OpponentChairMesh->SetRelativeLocation(FVector(-62.0f, 82.0f, 0.0f));
	OpponentChairMesh->SetRelativeRotation(FRotator(0.0f, -60.0f + ChairForwardYawOffsetDeg, 0.0f));

	ThirdChairMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ThirdChairMesh"));
	ThirdChairMesh->SetupAttachment(SceneRoot);
	ThirdChairMesh->SetCollisionProfileName(TEXT("BlockAll"));
	ThirdChairMesh->SetRelativeLocation(FVector(-62.0f, -82.0f, 0.0f));
	ThirdChairMesh->SetRelativeRotation(FRotator(0.0f, 60.0f + ChairForwardYawOffsetDeg, 0.0f));

	// 三席坐姿 / 起身 / KCD2 眼位锚点
	PlayerSeatAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("PlayerSeatAnchor"));
	PlayerSeatAnchor->SetupAttachment(SceneRoot);
	PlayerSeatAnchor->SetRelativeLocation(FVector(92.0f, 0.0f, 88.0f));
	PlayerSeatAnchor->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));

	PlayerStandAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("PlayerStandAnchor"));
	PlayerStandAnchor->SetupAttachment(SceneRoot);
	PlayerStandAnchor->SetRelativeLocation(FVector(120.0f, 110.0f, 92.0f));
	PlayerStandAnchor->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));

	OpponentSeatAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("OpponentSeatAnchor"));
	OpponentSeatAnchor->SetupAttachment(SceneRoot);
	OpponentSeatAnchor->SetRelativeLocation(FVector(-58.0f, 78.0f, 88.0f));
	OpponentSeatAnchor->SetRelativeRotation(FRotator(0.0f, -60.0f, 0.0f));

	OpponentStandAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("OpponentStandAnchor"));
	OpponentStandAnchor->SetupAttachment(SceneRoot);
	OpponentStandAnchor->SetRelativeLocation(FVector(-108.0f, 128.0f, 92.0f));
	OpponentStandAnchor->SetRelativeRotation(FRotator(0.0f, -60.0f, 0.0f));

	ThirdSeatAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("ThirdSeatAnchor"));
	ThirdSeatAnchor->SetupAttachment(SceneRoot);
	ThirdSeatAnchor->SetRelativeLocation(FVector(-58.0f, -78.0f, 88.0f));
	ThirdSeatAnchor->SetRelativeRotation(FRotator(0.0f, 60.0f, 0.0f));

	ThirdStandAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("ThirdStandAnchor"));
	ThirdStandAnchor->SetupAttachment(SceneRoot);
	ThirdStandAnchor->SetRelativeLocation(FVector(-108.0f, -128.0f, 92.0f));
	ThirdStandAnchor->SetRelativeRotation(FRotator(0.0f, 60.0f, 0.0f));

	PlayerCameraAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("PlayerCameraAnchor"));
	PlayerCameraAnchor->SetupAttachment(SceneRoot);
	PlayerCameraAnchor->SetRelativeLocation(FVector(80.0f, 0.0f, 138.0f));
	PlayerCameraAnchor->SetRelativeRotation(FRotator(-40.0f, 180.0f, 0.0f));

	OpponentCameraAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("OpponentCameraAnchor"));
	OpponentCameraAnchor->SetupAttachment(SceneRoot);
	OpponentCameraAnchor->SetRelativeLocation(FVector(-48.0f, 66.0f, 138.0f));
	OpponentCameraAnchor->SetRelativeRotation(FRotator(-40.0f, -60.0f, 0.0f));

	ThirdCameraAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("ThirdCameraAnchor"));
	ThirdCameraAnchor->SetupAttachment(SceneRoot);
	ThirdCameraAnchor->SetRelativeLocation(FVector(-48.0f, -66.0f, 138.0f));
	ThirdCameraAnchor->SetRelativeRotation(FRotator(-40.0f, 60.0f, 0.0f));

	CardSurfaceRoot = CreateDefaultSubobject<USceneComponent>(TEXT("CardSurfaceRoot"));
	CardSurfaceRoot->SetupAttachment(SceneRoot);
	CardSurfaceRoot->SetRelativeLocation(FVector(0.0f, 0.0f, 82.0f));

	DrawDeckMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DrawDeckMesh"));
	DrawDeckMesh->SetupAttachment(CardSurfaceRoot);
	DrawDeckMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DrawDeckMesh->SetRelativeLocation(FVector(0.0f, -24.0f, 1.4f));
	DrawDeckMesh->SetRelativeScale3D(FVector(0.15f, 0.105f, 0.028f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) DrawDeckMesh->SetStaticMesh(CubeFinder.Object);

	TableStatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TableStatusText"));
	TableStatusText->SetupAttachment(CardSurfaceRoot);
	TableStatusText->SetRelativeLocation(FVector(0.0f, 0.0f, 46.0f));
	TableStatusText->SetHorizontalAlignment(EHTA_Center);
	TableStatusText->SetVerticalAlignment(EVRTA_TextCenter);
	TableStatusText->SetWorldSize(10.0f);
	TableStatusText->SetTextRenderColor(FColor(244, 214, 138));
	TableStatusText->SetText(FText::GetEmpty());
	TableStatusText->SetVisibility(false);

	PrimaryInteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("PrimaryInteractionBox"));
	PrimaryInteractionBox->SetupAttachment(SceneRoot);
	PrimaryInteractionBox->InitBoxExtent(FVector(145.0f, 145.0f, 65.0f));
	PrimaryInteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, 65.0f));
	PrimaryInteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	PrimaryInteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	PrimaryInteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	PrimaryInteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	PrimaryInteractionBox->SetCanEverAffectNavigation(false);

	StandInteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("StandInteractionBox"));
	StandInteractionBox->SetupAttachment(CardSurfaceRoot);
	StandInteractionBox->InitBoxExtent(FVector(10.0f, 10.0f, 10.0f));
	StandInteractionBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	StandInteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	StandInteractionBox->SetCanEverAffectNavigation(false);

	PrimaryInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("PrimaryInteractable"));
	PrimaryInteractable->SetupAttachment(CardSurfaceRoot);
	PrimaryInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 28.0f));
	PrimaryInteractable->SetInteractionPriority(12);
	PrimaryInteractable->InteractableData.DisplayText = LOCTEXT("CardTableSitPrompt", "坐下牌桌（21点 / 斗地主）");
	PrimaryInteractable->InteractableData.TooltipText = LOCTEXT("CardTableSitTip", "坐到木椅上：2人解锁21点，3人解锁斗地主与自由挑对手");
	PrimaryInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	PrimaryInteractable->ActionTag = OakhavenTags::Action_CardGame;

	StandInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("StandInteractable"));
	StandInteractable->SetupAttachment(CardSurfaceRoot);
	StandInteractable->SetRelativeLocation(FVector(0.0f, 32.0f, 28.0f));
	StandInteractable->ActionTag = OakhavenTags::Action_CardGame;

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("CardGameTable");
	SmartObjectAffordance->DisplayName = LOCTEXT("CardTableSOName", "桌面卡牌桌");
	SmartObjectAffordance->InteractableTag = OakhavenTags::Interactable_CardTable;
	SmartObjectAffordance->SupportedActions = { TEXT("play_cards"), TEXT("sit"), TEXT("use") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Sitting;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = true;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	SmartObjectAffordance->SlotApproachOffset = FVector(-62.0f, 82.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, -60.0f, 0.0f);
	SmartObjectAffordance->DefaultUseDurationSeconds = 45.0f;

	ChairMeshAsset = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(OakhavenCardTableInternal::GDefaultChairMeshPath));
	CardBaseMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/0_Cooker/OakhavenTown/Materials/M_OakhavenPlayingCard.M_OakhavenPlayingCard")));

	EnsureSeatArraysInitialized();
}

void AC_CardGameTableActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedGameType);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedSeats);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedBlackjackPlayerSeat);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedBlackjackOpponentSeat);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedDDZState);
	DOREPLIFETIME(AC_CardGameTableActor, bMatchActive);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedPhase);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedSessionPhase);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedLastOutcome);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedTableCards);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedStatusBanner);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedOpponentName);
	DOREPLIFETIME(AC_CardGameTableActor, bReplicatedHasOpponent);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedRoundCounter);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedCurrentBet);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedLastNetGoldDelta);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedPlayerScore);
	DOREPLIFETIME(AC_CardGameTableActor, bReplicatedPlayerSoft);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedDealerVisibleScore);
	DOREPLIFETIME(AC_CardGameTableActor, bReplicatedDealerSoft);
	DOREPLIFETIME(AC_CardGameTableActor, bReplicatedCanDoubleDown);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedPlayerWins);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedOpponentWins);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedSeatedPlayerPawn);
	DOREPLIFETIME(AC_CardGameTableActor, ReplicatedSeatedOpponentActor);
}

void AC_CardGameTableActor::EnsureSeatArraysInitialized()
{
	if (ReplicatedSeats.Num() != MaxSeats)
	{
		ReplicatedSeats.SetNum(MaxSeats);
		for (int32 i = 0; i < MaxSeats; ++i)
		{
			ReplicatedSeats[i].SeatIndex = i;
		}
	}
}

void AC_CardGameTableActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	EnsureSeatArraysInitialized();
	ApplyPropStyleMeshAndSurface();
	if (!bMatchActive && ReplicatedTableCards.IsEmpty())
	{
		BuildDefaultShowcaseSpread();
	}
	RebuildTabletopCardsVisual();
	RebuildBetChipVisuals();
}

void AC_CardGameTableActor::BeginPlay()
{
	Super::BeginPlay();
	EnsureSeatArraysInitialized();
	ApplyPropStyleMeshAndSurface();

	if (IsValid(SmartObjectAffordance) && !TableId.IsNone())
	{
		SmartObjectAffordance->ObjectId = TableId;
	}

	if (IsValid(PrimaryInteractable))
	{
		PrimaryInteractable->OnInteract.AddUniqueDynamic(this, &AC_CardGameTableActor::HandlePrimaryInteract);
	}
	if (IsValid(StandInteractable))
	{
		StandInteractable->OnInteract.RemoveDynamic(this, &AC_CardGameTableActor::HandleStandInteract);
		if (HasAuthority()) StandInteractable->SetInteractionActiveAuthority(false);
		else StandInteractable->SetInteractionActiveLocalVisual(false);
	}

	if (HasAuthority() && !bMatchActive && ReplicatedTableCards.IsEmpty())
	{
		BuildDefaultShowcaseSpread();
	}

	RebuildTabletopCardsVisual();
	RebuildBetChipVisuals();
	RefreshPromptsAndStatusText();

	if (HasAuthority() && !PersistentSeatedNPCs.IsEmpty())
	{
		if (UWorld* World = GetWorld(); IsValid(World) && World->IsGameWorld())
		{
			World->GetTimerManager().SetTimer(
				PersistentSeatInitTimerHandle,
				this,
				&AC_CardGameTableActor::SeatPersistentNPCsOnAuthority,
				0.2f,
				false);
		}
	}
}

void AC_CardGameTableActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DealerRevealTimerHandle);
		World->GetTimerManager().ClearTimer(DDZBotTurnTimerHandle);
		World->GetTimerManager().ClearTimer(SeatPostureRetryTimerHandle);
		World->GetTimerManager().ClearTimer(PersistentSeatInitTimerHandle);
	}

	if (HasAuthority() && EscrowedBetAmount > 0)
	{
		RefundEscrowedGoldIfNeeded(LOCTEXT("CardTableDestroyedRefund", "牌桌关闭，已退还桌面筹码。"));
	}

	if (IsValid(PrimaryInteractable))
	{
		PrimaryInteractable->OnInteract.RemoveDynamic(this, &AC_CardGameTableActor::HandlePrimaryInteract);
	}

	Super::EndPlay(EndPlayReason);
}

void AC_CardGameTableActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TickCardAnimations(DeltaSeconds);
}

void AC_CardGameTableActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(OakhavenTags::Interactable_CardTable);
}

FString AC_CardGameTableActor::ResolveActorDisplayName(AActor* Actor, int32 SeatIndex) const
{
	if (!IsValid(Actor)) return FString();

	if (const APlayerController* PC = OakhavenCardTableInternal::ResolveCardPlayerPC(Actor))
	{
		if (const APlayerState* PS = PC->PlayerState)
		{
			const FString PlayerName = PS->GetPlayerName();
			if (!PlayerName.IsEmpty()) return PlayerName;
		}
		return FString::Printf(TEXT("玩家 %d"), SeatIndex + 1);
	}

	if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(Actor))
	{
		const FText Title = TownNPC->GetEffectiveDisplayTitle();
		if (!Title.IsEmpty()) return Title.ToString();
	}

	if (const UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>())
	{
		const FName NPCId = AgentComp->ResolveEffectiveNPCId();
		if (!NPCId.IsNone()) return NPCId.ToString();
	}

	const FString RawName = Actor->GetName();
	if (!RawName.StartsWith(TEXT("BP_"))) return RawName;
	return (SeatIndex == 1) ? TEXT("酒馆牌友 · 左席") : TEXT("酒馆牌友 · 右席");
}

APlayerController* AC_CardGameTableActor::GetSeatPlayerController(int32 SeatIndex) const
{
	if (SeatIndex < 0 || SeatIndex >= MaxSeats) return nullptr;
	if (APlayerController* CachedPC = SeatPlayerControllers[SeatIndex].Get()) return CachedPC;
	if (ReplicatedSeats.IsValidIndex(SeatIndex) && ReplicatedSeats[SeatIndex].OccupantKind == EC_CardTableSeatOccupantKind::Player)
	{
		return OakhavenCardTableInternal::ResolveCardPlayerPC(ReplicatedSeats[SeatIndex].OccupantActor.Get());
	}
	return nullptr;
}

int32 AC_CardGameTableActor::GetSeatIndexForActor(const AActor* Actor) const
{
	if (!IsValid(Actor)) return INDEX_NONE;
	const APlayerController* QueryPC = Cast<APlayerController>(Actor);
	const APawn* QueryPawn = QueryPC ? QueryPC->GetPawn() : Cast<APawn>(Actor);

	for (int32 i = 0; i < MaxSeats && i < ReplicatedSeats.Num(); ++i)
	{
		if (SeatPlayerControllers[i].Get() == QueryPC && QueryPC != nullptr) return i;
		if (ReplicatedSeats[i].OccupantActor.Get() == Actor) return i;
		if (QueryPawn != nullptr && ReplicatedSeats[i].OccupantActor.Get() == QueryPawn) return i;
	}
	return INDEX_NONE;
}

int32 AC_CardGameTableActor::GetOccupiedSeatCount() const
{
	int32 Count = 0;
	for (const FC_CardTableSeatState& Seat : ReplicatedSeats)
	{
		if (Seat.IsOccupied()) ++Count;
	}
	return Count;
}

void AC_CardGameTableActor::RefreshSeatSummaryAndCompatFields()
{
	EnsureSeatArraysInitialized();

	// 清理失效弱引用
	for (int32 i = 0; i < MaxSeats; ++i)
	{
		if (ReplicatedSeats[i].OccupantKind != EC_CardTableSeatOccupantKind::Empty && !IsValid(ReplicatedSeats[i].OccupantActor))
		{
			ReplicatedSeats[i].OccupantKind = EC_CardTableSeatOccupantKind::Empty;
			ReplicatedSeats[i].OccupantActor = nullptr;
			ReplicatedSeats[i].DisplayName.Reset();
			SeatPlayerControllers[i].Reset();
			SeatOccupantActors[i].Reset();
		}
	}

	// 确定 21 点主玩家席位（优先保留当前有效真人席位）
	if (!ReplicatedSeats.IsValidIndex(ReplicatedBlackjackPlayerSeat)
		|| ReplicatedSeats[ReplicatedBlackjackPlayerSeat].OccupantKind != EC_CardTableSeatOccupantKind::Player)
	{
		ReplicatedBlackjackPlayerSeat = INDEX_NONE;
		for (int32 i = 0; i < MaxSeats; ++i)
		{
			if (ReplicatedSeats[i].OccupantKind == EC_CardTableSeatOccupantKind::Player)
			{
				ReplicatedBlackjackPlayerSeat = i;
				break;
			}
		}
		if (ReplicatedBlackjackPlayerSeat == INDEX_NONE) ReplicatedBlackjackPlayerSeat = 0;
	}

	// 确定 21 点对手席位：若已选席位无效或空席，自动选首个其他已入座席位
	if (!ReplicatedSeats.IsValidIndex(ReplicatedBlackjackOpponentSeat)
		|| ReplicatedBlackjackOpponentSeat == ReplicatedBlackjackPlayerSeat
		|| !ReplicatedSeats[ReplicatedBlackjackOpponentSeat].IsOccupied())
	{
		ReplicatedBlackjackOpponentSeat = INDEX_NONE;
		for (int32 Offset = 1; Offset < MaxSeats; ++Offset)
		{
			const int32 Candidate = (ReplicatedBlackjackPlayerSeat + Offset) % MaxSeats;
			if (ReplicatedSeats[Candidate].IsOccupied())
			{
				ReplicatedBlackjackOpponentSeat = Candidate;
				break;
			}
		}
		if (ReplicatedBlackjackOpponentSeat == INDEX_NONE) ReplicatedBlackjackOpponentSeat = 1;
	}

	// 兼容旧字段（保证现有测试与单人查询完全无缝）
	const FC_CardTableSeatState& MainPlayerSeat = ReplicatedSeats[ReplicatedBlackjackPlayerSeat];
	SeatedPlayerPC = GetSeatPlayerController(ReplicatedBlackjackPlayerSeat);
	SeatedPlayer = (MainPlayerSeat.OccupantKind == EC_CardTableSeatOccupantKind::Player) ? MainPlayerSeat.OccupantActor.Get() : nullptr;
	ReplicatedSeatedPlayerPawn = Cast<APawn>(SeatedPlayer.Get());

	const FC_CardTableSeatState& OppSeat = ReplicatedSeats[ReplicatedBlackjackOpponentSeat];
	const bool bOppValid = (ReplicatedBlackjackOpponentSeat != ReplicatedBlackjackPlayerSeat) && OppSeat.IsOccupied();
	bReplicatedHasOpponent = bOppValid;
	ReplicatedSeatedOpponentActor = bOppValid ? OppSeat.OccupantActor.Get() : nullptr;
	ReplicatedOpponentName = bOppValid ? OppSeat.DisplayName : FString();
	SeatedNPC = (bOppValid && OppSeat.OccupantKind == EC_CardTableSeatOccupantKind::NPC) ? OppSeat.OccupantActor.Get() : nullptr;
	if (!SeatedNPC.IsValid())
	{
		for (int32 i = 0; i < MaxSeats; ++i)
		{
			if (ReplicatedSeats[i].OccupantKind == EC_CardTableSeatOccupantKind::NPC && ReplicatedSeats[i].IsOccupied())
			{
				SeatedNPC = ReplicatedSeats[i].OccupantActor.Get();
				break;
			}
		}
	}

	// 动态刷新 SmartObjectApproachOffset 指向下一个空闲对手椅，让第 2 名城镇居民也能自然走来入座
	if (IsValid(SmartObjectAffordance))
	{
		int32 NextNpcSeat = 1;
		if (ReplicatedSeats[1].IsOccupied() && !ReplicatedSeats[2].IsOccupied()) NextNpcSeat = 2;
		else if (!ReplicatedSeats[1].IsOccupied()) NextNpcSeat = 1;
		const FTransform LocalSeatTx = GetSeatWorldTransform(NextNpcSeat).GetRelativeTransform(GetActorTransform());
		SmartObjectAffordance->SlotApproachOffset = FVector(LocalSeatTx.GetLocation().X, LocalSeatTx.GetLocation().Y, 0.0f);
		SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, LocalSeatTx.GetRotation().Rotator().Yaw, 0.0f);
	}
}

void AC_CardGameTableActor::RefreshSessionPhaseAfterOccupancyChange()
{
	if (bMatchActive) return;

	bool bAnyHuman = false;
	for (const FC_CardTableSeatState& Seat : ReplicatedSeats)
	{
		if (Seat.OccupantKind == EC_CardTableSeatOccupantKind::Player && Seat.IsOccupied())
		{
			bAnyHuman = true;
			break;
		}
	}

	if (!bAnyHuman)
	{
		ReplicatedGameType = EC_CardGameType::Blackjack;
		ReplicatedSessionPhase = EC_CardTableSessionPhase::Idle;
		return;
	}

	const int32 OccupiedCount = GetOccupiedSeatCount();
	if (OccupiedCount < 2)
	{
		ReplicatedGameType = EC_CardGameType::Blackjack;
		ReplicatedSessionPhase = EC_CardTableSessionPhase::WaitingForOpponent;
		return;
	}

	// 不足 3 人时强制回退 21 点
	if (OccupiedCount < MaxSeats && ReplicatedGameType == EC_CardGameType::DouDiZhu)
	{
		ReplicatedGameType = EC_CardGameType::Blackjack;
	}

	if (ReplicatedSessionPhase == EC_CardTableSessionPhase::Idle
		|| ReplicatedSessionPhase == EC_CardTableSessionPhase::WaitingForOpponent)
	{
		ReplicatedSessionPhase = EC_CardTableSessionPhase::Betting;
	}
}

bool AC_CardGameTableActor::OccupyStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor)) return false;
	EnsureSeatArraysInitialized();

	const int32 ExistingSeat = GetSeatIndexForActor(WorkerActor);
	if (ExistingSeat != INDEX_NONE) return true;

	// NPC 优先占用 Seat 1（左对面）→ Seat 2（右对面）→ Seat 0
	const int32 PreferredOrder[MaxSeats] = { 1, 2, 0 };
	int32 TargetSeat = INDEX_NONE;
	for (int32 SeatIdx : PreferredOrder)
	{
		if (!ReplicatedSeats[SeatIdx].IsOccupied())
		{
			TargetSeat = SeatIdx;
			break;
		}
	}
	if (TargetSeat == INDEX_NONE) return false;

	const int32 PrevOccupiedCount = GetOccupiedSeatCount();
	ReplicatedSeats[TargetSeat].OccupantKind = EC_CardTableSeatOccupantKind::NPC;
	ReplicatedSeats[TargetSeat].OccupantActor = WorkerActor;
	ReplicatedSeats[TargetSeat].DisplayName = ResolveActorDisplayName(WorkerActor, TargetSeat);
	SeatOccupantActors[TargetSeat] = WorkerActor;
	SeatPlayerControllers[TargetSeat].Reset();

	RefreshSeatSummaryAndCompatFields();

	if (HasAuthority())
	{
		ApplyNPCSeatedPostureAtSeat(WorkerActor, TargetSeat, true);
		RefreshSessionPhaseAfterOccupancyChange();

		const int32 NewOccupiedCount = GetOccupiedSeatCount();
		if (PrevOccupiedCount < 2 && NewOccupiedCount >= 2 && SeatedPlayer.IsValid())
		{
			OakhavenCardTableInternal::SendCardToast(
				SeatedPlayer.Get(),
				FText::Format(LOCTEXT("OpponentSatDownToast", "{0} 已入座对面，现在可以押注玩 21 点！"),
					FText::FromString(ReplicatedSeats[TargetSeat].DisplayName)));
		}
		else if (PrevOccupiedCount < 3 && NewOccupiedCount >= 3 && SeatedPlayer.IsValid())
		{
			OakhavenCardTableInternal::SendCardToast(
				SeatedPlayer.Get(),
				FText::Format(LOCTEXT("ThirdSeatFullToast", "{0} 入座凑齐 3 人！现在可自由挑对手玩 21 点，或切换【斗地主】！"),
					FText::FromString(ReplicatedSeats[TargetSeat].DisplayName)));
		}

		RefreshPromptsAndStatusText();
		SyncSeatedVisualPostures();
		ForceNetUpdate();
		OnTableStateUpdated.Broadcast(this);
	}
	return true;
}

void AC_CardGameTableActor::VacateStation(AActor* WorkerActor)
{
	EnsureSeatArraysInitialized();
	int32 LeavingSeat = INDEX_NONE;
	if (IsValid(WorkerActor))
	{
		LeavingSeat = GetSeatIndexForActor(WorkerActor);
	}
	else
	{
		for (int32 i = MaxSeats - 1; i >= 0; --i)
		{
			if (ReplicatedSeats[i].OccupantKind == EC_CardTableSeatOccupantKind::NPC && ReplicatedSeats[i].IsOccupied())
			{
				LeavingSeat = i;
				break;
			}
		}
	}
	if (LeavingSeat == INDEX_NONE) return;

	AActor* LeavingNPC = ReplicatedSeats[LeavingSeat].OccupantActor.Get();
	// 常驻保持入座的测试/牌客 NPC 不可被外部 AI 调度逐出席位
	if (IsValid(LeavingNPC) && PersistentSeatedNPCs.Contains(LeavingNPC)) return;
	if (HasAuthority() && IsValid(LeavingNPC))
	{
		ApplyNPCSeatedPostureAtSeat(LeavingNPC, LeavingSeat, false);
	}

	const bool bWasBJTargetOpponent = (ReplicatedGameType == EC_CardGameType::Blackjack && LeavingSeat == ReplicatedBlackjackOpponentSeat);
	const bool bWasDDZActive = (ReplicatedGameType == EC_CardGameType::DouDiZhu && bMatchActive);

	ReplicatedSeats[LeavingSeat].OccupantKind = EC_CardTableSeatOccupantKind::Empty;
	ReplicatedSeats[LeavingSeat].OccupantActor = nullptr;
	ReplicatedSeats[LeavingSeat].DisplayName.Reset();
	ReplicatedSeats[LeavingSeat].RemainingCards = 0;
	ReplicatedSeats[LeavingSeat].LastBidScore = -1;
	ReplicatedSeats[LeavingSeat].bPassedLastTurn = false;
	ReplicatedSeats[LeavingSeat].bIsLandlord = false;
	SeatOccupantActors[LeavingSeat].Reset();
	SeatPlayerControllers[LeavingSeat].Reset();

	RefreshSeatSummaryAndCompatFields();

	if (HasAuthority())
	{
		if (bWasDDZActive)
		{
			AbortActiveDDZMatchDueToLeave(LOCTEXT("DDZNPCLeftAbort", "有牌友中途离席，本局斗地主已安全取消。"));
		}
		else if (bWasBJTargetOpponent && bMatchActive)
		{
			if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DealerRevealTimerHandle);
			if (EscrowedBetAmount > 0)
			{
				RefundEscrowedGoldIfNeeded(LOCTEXT("OpponentLeftRefund", "对面牌友中途离席，已退还本局押注金币。"));
			}
			bMatchActive = false;
			ReplicatedCurrentBet = 0;
			bReplicatedCanDoubleDown = false;
			RefreshSessionPhaseAfterOccupancyChange();
			if (!SeatedPlayer.IsValid()) BuildDefaultShowcaseSpread();
			RebuildTabletopCardsVisual();
			RebuildBetChipVisuals();
		}
		else
		{
			RefreshSessionPhaseAfterOccupancyChange();
		}

		RefreshPromptsAndStatusText();
		SyncSeatedVisualPostures();
		ForceNetUpdate();
		OnTableStateUpdated.Broadcast(this);
	}
}

bool AC_CardGameTableActor::BeginWorkPostureAtStation(AActor* WorkerActor)
{
	return OccupyStation(WorkerActor);
}

void AC_CardGameTableActor::EndWorkPostureAtStation(AActor* WorkerActor)
{
	VacateStation(WorkerActor);
}

bool AC_CardGameTableActor::IsStationOccupied() const
{
	// 只要 Seat 1 或 Seat 2 仍有空椅，即允许第 2 名城镇居民前来落座凑成 3 人桌
	if (ReplicatedSeats.Num() < MaxSeats) return false;
	return ReplicatedSeats[1].IsOccupied() && ReplicatedSeats[2].IsOccupied();
}

AActor* AC_CardGameTableActor::GetStationOccupantActor() const
{
	return ReplicatedSeatedOpponentActor.Get();
}

FTransform AC_CardGameTableActor::GetStationWorkTransform() const
{
	if (ReplicatedSeats.Num() >= MaxSeats && ReplicatedSeats[1].IsOccupied() && !ReplicatedSeats[2].IsOccupied())
	{
		return GetSeatWorldTransform(2);
	}
	return GetSeatWorldTransform(1);
}

FName AC_CardGameTableActor::GetStationAnchorId() const
{
	return TableId.IsNone() ? FName(TEXT("CardGameTable")) : TableId;
}

FGameplayTag AC_CardGameTableActor::GetInteractablePortTag() const
{
	return OakhavenTags::Interactable_CardTable;
}

FName AC_CardGameTableActor::GetInteractablePortId() const
{
	return TableId.IsNone() ? FName(TEXT("CardGameTable")) : TableId;
}

FVector AC_CardGameTableActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	return GetStationWorkTransform().GetLocation();
}

bool AC_CardGameTableActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
{
	if (IsValid(RequestingActor) && GetSeatIndexForActor(RequestingActor) != INDEX_NONE) return true;
	if (GetOccupiedSeatCount() >= MaxSeats)
	{
		OutBlockedReason = TEXT("牌桌三把椅子已坐满");
		return false;
	}
	return true;
}

bool AC_CardGameTableActor::ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason)
{
	if (!HasAuthority() || !IsValid(RequestingActor))
	{
		OutFailureReason = TEXT("无效请求");
		return false;
	}
	if (!OccupyStation(RequestingActor))
	{
		OutFailureReason = TEXT("三席已满，无法入座");
		return false;
	}
	return true;
}

void AC_CardGameTableActor::SetPropStyle(EC_CardTablePropStyle NewStyle)
{
	PropStyle = NewStyle;
	ApplyPropStyleMeshAndSurface();
	RebuildTabletopCardsVisual();
	RebuildBetChipVisuals();
}

FTransform AC_CardGameTableActor::GetSeatWorldTransform(int32 SeatIndex) const
{
	switch (SeatIndex)
	{
	case 0: return IsValid(PlayerSeatAnchor) ? PlayerSeatAnchor->GetComponentTransform() : GetActorTransform();
	case 1: return IsValid(OpponentSeatAnchor) ? OpponentSeatAnchor->GetComponentTransform() : GetActorTransform();
	case 2: return IsValid(ThirdSeatAnchor) ? ThirdSeatAnchor->GetComponentTransform() : GetActorTransform();
	default: return GetActorTransform();
	}
}

FTransform AC_CardGameTableActor::GetSeatStandUpWorldTransform(int32 SeatIndex) const
{
	switch (SeatIndex)
	{
	case 0: return IsValid(PlayerStandAnchor) ? PlayerStandAnchor->GetComponentTransform() : GetActorTransform();
	case 1: return IsValid(OpponentStandAnchor) ? OpponentStandAnchor->GetComponentTransform() : GetActorTransform();
	case 2: return IsValid(ThirdStandAnchor) ? ThirdStandAnchor->GetComponentTransform() : GetActorTransform();
	default: return GetActorTransform();
	}
}

FTransform AC_CardGameTableActor::ResolveBestSeatEntryWorldTransform(int32 SeatIndex, const AActor* RequestingPawn) const
{
	int32 IgnoredSideSign = 0;
	return ResolveBestSeatEntryWithSide(SeatIndex, RequestingPawn, IgnoredSideSign);
}

FTransform AC_CardGameTableActor::ResolveBestSeatEntryWithSide(int32 SeatIndex, const AActor* RequestingPawn, int32& OutSideSign) const
{
	OutSideSign = 0;
	const int32 ClampedSeat = FMath::Clamp(SeatIndex, 0, MaxSeats - 1);
	const UStaticMeshComponent* ChairMeshes[MaxSeats] = { PlayerChairMesh.Get(), OpponentChairMesh.Get(), ThirdChairMesh.Get() };
	const UStaticMeshComponent* ChairComp = ChairMeshes[ClampedSeat];
	const FTransform SeatWorldTx = GetSeatWorldTransform(ClampedSeat);
	const FVector SeatWorldLoc = SeatWorldTx.GetLocation();
	const FRotator FaceRot(0.0f, SeatWorldTx.GetRotation().Rotator().Yaw, 0.0f);

	const FVector TableWorldLoc = GetActorLocation();
	const FVector ChairWorldLoc = IsValid(ChairComp) ? ChairComp->GetComponentLocation() : SeatWorldLoc;
	FVector DirToCenter = (TableWorldLoc - ChairWorldLoc).GetSafeNormal2D();
	if (DirToCenter.IsNearlyZero()) DirToCenter = FaceRot.Vector().GetSafeNormal2D();
	if (DirToCenter.IsNearlyZero()) DirToCenter = FVector::ForwardVector;
	const FVector RightOfChair(-DirToCenter.Y, DirToCenter.X, 0.0f);

	float CapsuleRadius = 30.0f;
	float CapsuleHalfHeight = 88.0f;
	if (IsValid(RequestingPawn))
	{
		if (const UCapsuleComponent* Capsule = RequestingPawn->FindComponentByClass<UCapsuleComponent>())
		{
			CapsuleRadius = FMath::Max(22.0f, Capsule->GetScaledCapsuleRadius());
			CapsuleHalfHeight = FMath::Max(50.0f, Capsule->GetScaledCapsuleHalfHeight());
		}
	}

	// 全部候选点严格位于木椅前缘外侧（Fwd >= 28cm > 椅前缘 24cm，Side >= 70cm > 椅半宽+胶囊 64cm），彻底杜绝回退至椅背后方穿椅角！
	const float SafeSide = FMath::Max(SeatEntrySideOffsetCm, 70.0f);
	const float SafeFwd = FMath::Max(SeatEntryForwardOffsetCm, 28.0f);
	const FVector FrontRightXY = ChairWorldLoc + DirToCenter * SafeFwd + RightOfChair * SafeSide;
	const FVector FrontLeftXY = ChairWorldLoc + DirToCenter * SafeFwd - RightOfChair * SafeSide;
	const FVector FrontOuterRightXY = ChairWorldLoc + DirToCenter * (SafeFwd + 6.0f) + RightOfChair * (SafeSide + 14.0f);
	const FVector FrontOuterLeftXY = ChairWorldLoc + DirToCenter * (SafeFwd + 6.0f) - RightOfChair * (SafeSide + 14.0f);

	struct FCandidateEntry
	{
		FVector XY;
		int32 SideSign; // +1 = 椅右侧 (+RightOfChair -> SitEnterRight), -1 = 椅左侧 (-RightOfChair -> SitEnterLeft), 0 = 兜底
	};

	TArray<FCandidateEntry, TInlineAllocator<5>> Candidates;
	const bool bPreferLeft = IsValid(RequestingPawn)
		&& FVector::DistSquared2D(RequestingPawn->GetActorLocation(), FrontLeftXY)
			< FVector::DistSquared2D(RequestingPawn->GetActorLocation(), FrontRightXY);
	if (bPreferLeft)
	{
		Candidates.Add({ FrontLeftXY, -1 });
		Candidates.Add({ FrontRightXY, 1 });
		Candidates.Add({ FrontOuterLeftXY, -1 });
		Candidates.Add({ FrontOuterRightXY, 1 });
	}
	else
	{
		Candidates.Add({ FrontRightXY, 1 });
		Candidates.Add({ FrontLeftXY, -1 });
		Candidates.Add({ FrontOuterRightXY, 1 });
		Candidates.Add({ FrontOuterLeftXY, -1 });
	}
	Candidates.Add({ GetSeatStandUpWorldTransform(ClampedSeat).GetLocation(), 0 });

	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		OutSideSign = Candidates[0].SideSign;
		return FTransform(FaceRot, FVector(Candidates[0].XY.X, Candidates[0].XY.Y, SeatWorldLoc.Z));
	}

	FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(CardTableEntryGround), false, this);
	if (IsValid(RequestingPawn)) GroundParams.AddIgnoredActor(RequestingPawn);
	for (int32 i = 0; i < MaxSeats; ++i)
	{
		if (AActor* Occupant = SeatOccupantActors[i].Get(); IsValid(Occupant)) GroundParams.AddIgnoredActor(Occupant);
	}

	FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(CardTableEntryClearance), false);
	if (IsValid(RequestingPawn)) OverlapParams.AddIgnoredActor(RequestingPawn);
	const FCollisionShape TestCapsule = FCollisionShape::MakeCapsule(
		CapsuleRadius + 2.0f,
		FMath::Max(16.0f, CapsuleHalfHeight - 6.0f));

	FVector FallbackGrounded(Candidates[0].XY.X, Candidates[0].XY.Y, ChairWorldLoc.Z + CapsuleHalfHeight + 2.0f);
	int32 FallbackSideSign = Candidates[0].SideSign;
	bool bHaveFallback = false;

	for (const FCandidateEntry& Cand : Candidates)
	{
		const FVector& CandidateXY = Cand.XY;
		FVector CandidateLoc(CandidateXY.X, CandidateXY.Y, ChairWorldLoc.Z + CapsuleHalfHeight + 2.0f);
		FHitResult GroundHit;
		if (World->LineTraceSingleByChannel(
			GroundHit,
			FVector(CandidateXY.X, CandidateXY.Y, ChairWorldLoc.Z + 120.0f),
			FVector(CandidateXY.X, CandidateXY.Y, ChairWorldLoc.Z - 220.0f),
			ECC_WorldStatic,
			GroundParams) && GroundHit.bBlockingHit && GroundHit.ImpactNormal.Z > 0.65f)
		{
			CandidateLoc.Z = GroundHit.ImpactPoint.Z + CapsuleHalfHeight + 2.0f;
		}

		if (!bHaveFallback)
		{
			FallbackGrounded = CandidateLoc;
			FallbackSideSign = Cand.SideSign;
			bHaveFallback = true;
		}

		if (!World->OverlapBlockingTestByChannel(CandidateLoc, FQuat::Identity, ECC_Pawn, TestCapsule, OverlapParams))
		{
			OutSideSign = Cand.SideSign;
			return FTransform(FaceRot, CandidateLoc);
		}
	}

	OutSideSign = FallbackSideSign;
	return FTransform(FaceRot, FallbackGrounded);
}

FTransform AC_CardGameTableActor::GetSeatCameraEyeWorldTransform(int32 SeatIndex) const
{
	switch (SeatIndex)
	{
	case 0: return IsValid(PlayerCameraAnchor) ? PlayerCameraAnchor->GetComponentTransform() : GetActorTransform();
	case 1: return IsValid(OpponentCameraAnchor) ? OpponentCameraAnchor->GetComponentTransform() : GetActorTransform();
	case 2: return IsValid(ThirdCameraAnchor) ? ThirdCameraAnchor->GetComponentTransform() : GetActorTransform();
	default: return GetActorTransform();
	}
}

FVector AC_CardGameTableActor::GetTableSurfaceCenterWorldLocation() const
{
	if (IsValid(CardSurfaceRoot)) return CardSurfaceRoot->GetComponentLocation();
	return GetActorLocation() + FVector(0.0f, 0.0f, CachedSurfaceLocalZ);
}

FVector AC_CardGameTableActor::GetSeatFaceFocusWorldLocation(int32 SeatIndex) const
{
	if (ReplicatedSeats.IsValidIndex(SeatIndex) && IsValid(ReplicatedSeats[SeatIndex].OccupantActor))
	{
		AActor* Occupant = ReplicatedSeats[SeatIndex].OccupantActor.Get();
		if (const USkeletalMeshComponent* Skel = Occupant->FindComponentByClass<USkeletalMeshComponent>())
		{
			if (Skel->DoesSocketExist(TEXT("head"))) return Skel->GetSocketLocation(TEXT("head"));
		}
		return Occupant->GetActorLocation() + FVector(0.0f, 0.0f, 34.0f);
	}
	return GetSeatWorldTransform(FMath::Clamp(SeatIndex, 0, MaxSeats - 1)).GetLocation() + FVector(0.0f, 0.0f, 28.0f);
}

FVector AC_CardGameTableActor::GetOpponentFaceFocusWorldLocation() const
{
	return GetSeatFaceFocusWorldLocation(FMath::Clamp(ReplicatedBlackjackOpponentSeat, 1, 2));
}

void AC_CardGameTableActor::SetLocalSeatedViewActive(bool bLocalSeated)
{
	bLocalPlayerSeatedHere = bLocalSeated;
	RefreshPromptsAndStatusText();
}

UNI_InventoryBaseComponent* AC_CardGameTableActor::ResolvePlayerMainInventory(APlayerController* PlayerPC)
{
	if (!IsValid(PlayerPC)) return nullptr;

	TArray<UNI_InventoryBaseComponent*> Components;
	PlayerPC->GetComponents<UNI_InventoryBaseComponent>(Components);
	for (UNI_InventoryBaseComponent* Comp : Components)
	{
		if (!IsValid(Comp)) continue;
		if (Comp->GetPersistentInventoryId() == OakhavenCardTableInternal::GBuildingInventoryId) continue;
		if (Comp->ComponentHasTag(OakhavenCardTableInternal::GBuildingInventoryTag)) continue;
		if (Comp->GetName().Contains(TEXT("BuildingInventory"))) continue;
		return Comp;
	}

	if (APawn* Pawn = PlayerPC->GetPawn())
	{
		Components.Reset();
		Pawn->GetComponents<UNI_InventoryBaseComponent>(Components);
		for (UNI_InventoryBaseComponent* Comp : Components)
		{
			if (!IsValid(Comp)) continue;
			if (Comp->GetPersistentInventoryId() == OakhavenCardTableInternal::GBuildingInventoryId) continue;
			if (Comp->ComponentHasTag(OakhavenCardTableInternal::GBuildingInventoryTag)) continue;
			if (Comp->GetName().Contains(TEXT("BuildingInventory"))) continue;
			return Comp;
		}
	}

	return nullptr;
}

bool AC_CardGameTableActor::TrySeatPlayer(APlayerController* PlayerPC, FText& OutFailureReason)
{
	if (!HasAuthority() || !IsValid(PlayerPC))
	{
		OutFailureReason = LOCTEXT("SeatNoAuth", "当前无法入座牌桌。");
		return false;
	}

	EnsureSeatArraysInitialized();

	if (GetSeatIndexForActor(PlayerPC) != INDEX_NONE) return true;

	// 玩家优先占用 Seat 0 → Seat 1 → Seat 2（支持 1~3 名真人联机同桌）
	int32 TargetSeat = INDEX_NONE;
	for (int32 i = 0; i < MaxSeats; ++i)
	{
		if (!ReplicatedSeats[i].IsOccupied())
		{
			TargetSeat = i;
			break;
		}
	}
	if (TargetSeat == INDEX_NONE)
	{
		OutFailureReason = LOCTEXT("TableSeatsFull", "牌桌三把椅子均已坐满。");
		return false;
	}

	AActor* PawnOrPC = PlayerPC->GetPawn() ? static_cast<AActor*>(PlayerPC->GetPawn()) : static_cast<AActor*>(PlayerPC);
	ReplicatedSeats[TargetSeat].OccupantKind = EC_CardTableSeatOccupantKind::Player;
	ReplicatedSeats[TargetSeat].OccupantActor = PawnOrPC;
	ReplicatedSeats[TargetSeat].DisplayName = ResolveActorDisplayName(PlayerPC, TargetSeat);
	SeatPlayerControllers[TargetSeat] = PlayerPC;
	SeatOccupantActors[TargetSeat] = PawnOrPC;

	RefreshSeatSummaryAndCompatFields();
	RefreshSessionPhaseAfterOccupancyChange();

	RefreshPromptsAndStatusText();
	SyncSeatedVisualPostures();
	ForceNetUpdate();
	OnTableStateUpdated.Broadcast(this);
	return true;
}

bool AC_CardGameTableActor::TryLeaveTable(APlayerController* PlayerPC)
{
	if (!HasAuthority()) return false;
	EnsureSeatArraysInitialized();

	int32 LeavingSeat = IsValid(PlayerPC) ? GetSeatIndexForActor(PlayerPC) : ReplicatedBlackjackPlayerSeat;
	if (LeavingSeat == INDEX_NONE) return false;

	const bool bWasDDZActive = (ReplicatedGameType == EC_CardGameType::DouDiZhu && bMatchActive);
	const bool bWasBJPlayer = (ReplicatedGameType == EC_CardGameType::Blackjack && bMatchActive && LeavingSeat == ReplicatedBlackjackPlayerSeat);

	if (bWasBJPlayer)
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DealerRevealTimerHandle);
		// 严格写实防逃跑：21 点牌局进行中强行离桌视作弃牌认负，已押筹码归庄家
		if (EscrowedBetAmount > 0)
		{
			++ReplicatedOpponentWins;
			EscrowedBetAmount = 0;
		}
		bMatchActive = false;
		ReplicatedCurrentBet = 0;
		ReplicatedPlayerScore = 0;
		ReplicatedDealerVisibleScore = 0;
		bReplicatedCanDoubleDown = false;
		ReplicatedLastOutcome = EC_CardRoundOutcome::None;
		ReplicatedLastNetGoldDelta = 0;
	}

	// 清空该玩家席位并通知其私密手牌重置
	if (UC_CardGameSessionComponent* SessionComp = IsValid(PlayerPC) ? PlayerPC->FindComponentByClass<UC_CardGameSessionComponent>() : nullptr)
	{
		SessionComp->Client_SyncPrivateDDZHand(FC_DDZPrivateHandSnapshot());
	}

	ReplicatedSeats[LeavingSeat].OccupantKind = EC_CardTableSeatOccupantKind::Empty;
	ReplicatedSeats[LeavingSeat].OccupantActor = nullptr;
	ReplicatedSeats[LeavingSeat].DisplayName.Reset();
	ReplicatedSeats[LeavingSeat].RemainingCards = 0;
	ReplicatedSeats[LeavingSeat].LastBidScore = -1;
	ReplicatedSeats[LeavingSeat].bPassedLastTurn = false;
	ReplicatedSeats[LeavingSeat].bIsLandlord = false;
	SeatPlayerControllers[LeavingSeat].Reset();
	SeatOccupantActors[LeavingSeat].Reset();

	RefreshSeatSummaryAndCompatFields();

	if (bWasDDZActive)
	{
		AbortActiveDDZMatchDueToLeave(LOCTEXT("DDZPlayerLeftAbort", "有玩家离桌，本局斗地主已中止。"));
	}
	else
	{
		RefreshSessionPhaseAfterOccupancyChange();
		if (!bMatchActive && ReplicatedSessionPhase == EC_CardTableSessionPhase::Idle)
		{
			BuildDefaultShowcaseSpread();
		}
		RebuildTabletopCardsVisual();
		RebuildBetChipVisuals();
	}

	RefreshPromptsAndStatusText();
	SyncSeatedVisualPostures();
	ForceNetUpdate();
	OnTableStateUpdated.Broadcast(this);
	return true;
}

bool AC_CardGameTableActor::ServerSelectGameType(APlayerController* PlayerPC, EC_CardGameType NewGameType, FText& OutFailureReason)
{
	if (!HasAuthority() || !IsValid(PlayerPC))
	{
		OutFailureReason = LOCTEXT("SelectModeNoAuth", "服务端权限不足。");
		return false;
	}
	if (GetSeatIndexForActor(PlayerPC) == INDEX_NONE)
	{
		OutFailureReason = LOCTEXT("SelectModeNotSeated", "请先入座牌桌。");
		return false;
	}
	if (bMatchActive)
	{
		OutFailureReason = LOCTEXT("SelectModeInMatch", "当前牌局进行中，待本局结算后再切换玩法。");
		return false;
	}
	if (NewGameType == EC_CardGameType::DouDiZhu && !CanPlayDouDiZhu())
	{
		OutFailureReason = LOCTEXT("SelectDDZNeed3", "斗地主需要 3 人齐席入座（当前不足 3 人）。");
		return false;
	}
	if (NewGameType == EC_CardGameType::Blackjack && !CanPlayBlackjack())
	{
		OutFailureReason = LOCTEXT("SelectBJNeed2", "21 点需要至少 2 人入座。");
		return false;
	}

	ReplicatedGameType = NewGameType;
	ReplicatedLastOutcome = EC_CardRoundOutcome::None;
	ReplicatedLastNetGoldDelta = 0;
	ReplicatedCurrentBet = 0;
	ReplicatedStatusBanner.Reset();
	ReplicatedSessionPhase = EC_CardTableSessionPhase::Betting;

	if (NewGameType == EC_CardGameType::Blackjack)
	{
		DDZMode.Reset();
		ReplicatedDDZState = FC_DDZPublicSnapshot();
		PushPrivateDDZHandsToHumanSeats();
	}

	BuildDefaultShowcaseSpread();
	RebuildTabletopCardsVisual();
	RebuildBetChipVisuals();
	RefreshPromptsAndStatusText();
	ForceNetUpdate();
	OnTableStateUpdated.Broadcast(this);
	return true;
}

bool AC_CardGameTableActor::ServerSelectBlackjackOpponentSeat(APlayerController* PlayerPC, int32 TargetSeatIndex, FText& OutFailureReason)
{
	if (!HasAuthority() || !IsValid(PlayerPC))
	{
		OutFailureReason = LOCTEXT("PickOppNoAuth", "服务端权限不足。");
		return false;
	}
	const int32 CallerSeat = GetSeatIndexForActor(PlayerPC);
	if (CallerSeat == INDEX_NONE)
	{
		OutFailureReason = LOCTEXT("PickOppNotSeated", "请先入座牌桌。");
		return false;
	}
	if (bMatchActive)
	{
		OutFailureReason = LOCTEXT("PickOppInMatch", "牌局进行中无法更换对手。");
		return false;
	}
	if (!ReplicatedSeats.IsValidIndex(TargetSeatIndex) || TargetSeatIndex == CallerSeat || !ReplicatedSeats[TargetSeatIndex].IsOccupied())
	{
		OutFailureReason = LOCTEXT("PickOppInvalidSeat", "目标椅子尚未有人入座。");
		return false;
	}

	ReplicatedBlackjackPlayerSeat = CallerSeat;
	ReplicatedBlackjackOpponentSeat = TargetSeatIndex;
	RefreshSeatSummaryAndCompatFields();
	RefreshPromptsAndStatusText();
	ForceNetUpdate();
	OnTableStateUpdated.Broadcast(this);
	return true;
}

bool AC_CardGameTableActor::ServerPlaceBetAndDeal(APlayerController* PlayerPC, int32 BetAmount, FText& OutFailureReason)
{
	if (!HasAuthority() || !IsValid(PlayerPC))
	{
		OutFailureReason = LOCTEXT("BetNoAuth", "服务端权限不足。");
		return false;
	}
	const int32 CallerSeat = GetSeatIndexForActor(PlayerPC);
	if (CallerSeat == INDEX_NONE)
	{
		OutFailureReason = LOCTEXT("BetNotSeated", "请先入座牌桌。");
		return false;
	}
	if (!CanPlayBlackjack())
	{
		OutFailureReason = LOCTEXT("BetNoOpponentStrict", "对面椅子尚无城镇居民入座，请等待对手落座后再开局。");
		return false;
	}
	if (bMatchActive || (ReplicatedSessionPhase != EC_CardTableSessionPhase::Betting && ReplicatedSessionPhase != EC_CardTableSessionPhase::RoundOver))
	{
		OutFailureReason = LOCTEXT("BetWrongPhase", "当前阶段不可下注。");
		return false;
	}
	if (BetAmount <= 0 || !BetTiers.Contains(BetAmount))
	{
		OutFailureReason = LOCTEXT("BetInvalidTier", "请选择有效的筹码档位。");
		return false;
	}

	UNI_InventoryBaseComponent* MainInv = ResolvePlayerMainInventory(PlayerPC);
	if (!IsValid(MainInv) || MainInv->GetMoney() < BetAmount)
	{
		const int32 CurrentGold = IsValid(MainInv) ? MainInv->GetMoney() : 0;
		OutFailureReason = FText::Format(
			LOCTEXT("BetInsufficientGoldStrict", "金币不足（当前 {0} 金币，需要至少 {1} 金币）！"),
			FText::AsNumber(CurrentGold),
			FText::AsNumber(BetAmount));
		return false;
	}

	if (!MainInv->ConsumeMoney(BetAmount))
	{
		OutFailureReason = LOCTEXT("BetConsumeFailed", "扣除下注金币失败，请稍后重试。");
		return false;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DealerRevealTimerHandle);
		World->GetTimerManager().ClearTimer(DDZBotTurnTimerHandle);
	}

	ReplicatedGameType = EC_CardGameType::Blackjack;
	ReplicatedBlackjackPlayerSeat = CallerSeat;
	RefreshSeatSummaryAndCompatFields();

	EscrowedBetAmount = BetAmount;
	ReplicatedCurrentBet = BetAmount;
	ReplicatedLastNetGoldDelta = 0;
	ReplicatedLastOutcome = EC_CardRoundOutcome::None;
	DeckIndexToInstanceId.Reset();
	++ReplicatedRoundCounter;

	BlackjackRules = FMGC_BlackjackState();
	BlackjackRules.MinBet = FMath::Min(MinBet, BetAmount);
	const int32 Seed = static_cast<int32>(FPlatformTime::Cycles() ^ (GetUniqueID() * 2654435761u) ^ (ReplicatedRoundCounter * 97u));
	BlackjackRules.StartRound(1, 1, Seed);
	BlackjackRules.PlaceBet(0, BetAmount);

	if (BlackjackRules.Phase == EMGC_BJPhase::Over)
	{
		bMatchActive = false;
		ReplicatedSessionPhase = EC_CardTableSessionPhase::RoundOver;
		SettleEscrowedGoldAuthoritative();
		SyncReplicatedSnapshotFromRules();
		return true;
	}

	bMatchActive = true;
	ReplicatedSessionPhase = EC_CardTableSessionPhase::PlayerTurn;
	SyncReplicatedSnapshotFromRules();
	return true;
}

bool AC_CardGameTableActor::ServerPrepareNextRound(APlayerController* PlayerPC, FText& OutFailureReason)
{
	if (!HasAuthority() || !IsValid(PlayerPC) || GetSeatIndexForActor(PlayerPC) == INDEX_NONE)
	{
		OutFailureReason = LOCTEXT("PrepNotSeated", "当前未入座该牌桌。");
		return false;
	}
	if (bMatchActive)
	{
		OutFailureReason = LOCTEXT("PrepStillActive", "本局尚未结算。");
		return false;
	}

	ReplicatedCurrentBet = 0;
	ReplicatedLastNetGoldDelta = 0;
	ReplicatedLastOutcome = EC_CardRoundOutcome::None;
	ReplicatedPlayerScore = 0;
	ReplicatedDealerVisibleScore = 0;
	bReplicatedCanDoubleDown = false;
	ReplicatedStatusBanner.Reset();
	for (FC_CardTableSeatState& Seat : ReplicatedSeats)
	{
		Seat.RemainingCards = 0;
		Seat.LastBidScore = -1;
		Seat.bPassedLastTurn = false;
		Seat.bIsLandlord = false;
		Seat.LastNetGoldDelta = 0;
	}

	if (ReplicatedGameType == EC_CardGameType::DouDiZhu && !CanPlayDouDiZhu())
	{
		ReplicatedGameType = EC_CardGameType::Blackjack;
	}

	ReplicatedSessionPhase = CanPlayBlackjack()
		? EC_CardTableSessionPhase::Betting
		: EC_CardTableSessionPhase::WaitingForOpponent;

	DDZMode.Reset();
	ReplicatedDDZState = FC_DDZPublicSnapshot();
	PushPrivateDDZHandsToHumanSeats();
	BuildDefaultShowcaseSpread();
	RebuildTabletopCardsVisual();
	RebuildBetChipVisuals();
	RefreshPromptsAndStatusText();
	ForceNetUpdate();
	OnTableStateUpdated.Broadcast(this);
	return true;
}

bool AC_CardGameTableActor::StartNewMatchAgainstNPC(AActor* PlayerActor)
{
	APlayerController* PC = OakhavenCardTableInternal::ResolveCardPlayerPC(PlayerActor);
	if (!IsValid(PC)) return false;
	FText FailReason;
	if (GetSeatIndexForActor(PC) == INDEX_NONE && !TrySeatPlayer(PC, FailReason)) return false;
	const int32 DefaultBet = BetTiers.IsEmpty() ? FMath::Max(1, MinBet) : BetTiers[0];
	return ServerPlaceBetAndDeal(PC, DefaultBet, FailReason);
}

bool AC_CardGameTableActor::PlayerHit(AActor* PlayerActor)
{
	if (!HasAuthority() || !bMatchActive || ReplicatedGameType != EC_CardGameType::Blackjack) return false;
	if (ReplicatedSessionPhase != EC_CardTableSessionPhase::PlayerTurn) return false;
	if (BlackjackRules.Phase != EMGC_BJPhase::PlayerTurns) return false;
	if (IsValid(PlayerActor) && SeatedPlayer.IsValid() && SeatedPlayer.Get() != PlayerActor && SeatedPlayerPC.Get() != PlayerActor) return false;

	if (!BlackjackRules.Hit(0)) return false;

	if (BlackjackRules.Phase == EMGC_BJPhase::Over)
	{
		const bool bBusted = BlackjackRules.Players.IsValidIndex(0) && BlackjackRules.Players[0].bBust;
		if (bBusted || DealerRevealDelaySeconds <= KINDA_SMALL_NUMBER)
		{
			bMatchActive = false;
			ReplicatedSessionPhase = EC_CardTableSessionPhase::RoundOver;
			SettleEscrowedGoldAuthoritative();
			SyncReplicatedSnapshotFromRules();
		}
		else
		{
			ReplicatedSessionPhase = EC_CardTableSessionPhase::DealerTurn;
			SyncReplicatedSnapshotFromRules();
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().SetTimer(DealerRevealTimerHandle, this, &AC_CardGameTableActor::CompleteDealerTurnAndSettle, DealerRevealDelaySeconds, false);
			}
		}
		return true;
	}

	SyncReplicatedSnapshotFromRules();
	return true;
}

bool AC_CardGameTableActor::PlayerStand(AActor* PlayerActor)
{
	if (!HasAuthority() || !bMatchActive || ReplicatedGameType != EC_CardGameType::Blackjack) return false;
	if (ReplicatedSessionPhase != EC_CardTableSessionPhase::PlayerTurn) return false;
	if (BlackjackRules.Phase != EMGC_BJPhase::PlayerTurns) return false;
	if (IsValid(PlayerActor) && SeatedPlayer.IsValid() && SeatedPlayer.Get() != PlayerActor && SeatedPlayerPC.Get() != PlayerActor) return false;

	if (DealerRevealDelaySeconds <= KINDA_SMALL_NUMBER)
	{
		if (!BlackjackRules.Stand(0)) return false;
		bMatchActive = false;
		ReplicatedSessionPhase = EC_CardTableSessionPhase::RoundOver;
		SettleEscrowedGoldAuthoritative();
		SyncReplicatedSnapshotFromRules();
		return true;
	}

	BlackjackRules.bDealerRevealed = true;
	ReplicatedSessionPhase = EC_CardTableSessionPhase::DealerTurn;
	SyncReplicatedSnapshotFromRules();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(DealerRevealTimerHandle, this, &AC_CardGameTableActor::CompleteDealerTurnAndSettle, DealerRevealDelaySeconds, false);
	}
	return true;
}

bool AC_CardGameTableActor::PlayerDoubleDown(APlayerController* PlayerPC, FText& OutFailureReason)
{
	if (!HasAuthority() || !bMatchActive || ReplicatedGameType != EC_CardGameType::Blackjack || SeatedPlayerPC.Get() != PlayerPC)
	{
		OutFailureReason = LOCTEXT("DoubleInvalidState", "当前无法加倍。");
		return false;
	}
	if (ReplicatedSessionPhase != EC_CardTableSessionPhase::PlayerTurn || !BlackjackRules.Players.IsValidIndex(0))
	{
		OutFailureReason = LOCTEXT("DoubleWrongPhase", "当前阶段不可加倍。");
		return false;
	}

	const FMGC_BJPlayerView& PlayerView = BlackjackRules.Players[0];
	if (PlayerView.bDoubled || PlayerView.CardIds.Num() != 2)
	{
		OutFailureReason = LOCTEXT("DoubleOnlyFirstTwo", "仅在首两张手牌时允许双倍下注。");
		return false;
	}

	const int32 ExtraBet = PlayerView.Bet;
	UNI_InventoryBaseComponent* MainInv = ResolvePlayerMainInventory(PlayerPC);
	if (!IsValid(MainInv) || MainInv->GetMoney() < ExtraBet)
	{
		OutFailureReason = FText::Format(
			LOCTEXT("DoubleInsufficientGold", "金币不足，双倍下注需要额外 {0} 金币。"),
			FText::AsNumber(ExtraBet));
		return false;
	}

	if (!MainInv->ConsumeMoney(ExtraBet))
	{
		OutFailureReason = LOCTEXT("DoubleConsumeFailed", "扣除双倍金币失败。");
		return false;
	}

	if (!BlackjackRules.DoubleDown(0))
	{
		MainInv->AddMoney(ExtraBet);
		OutFailureReason = LOCTEXT("DoubleRuleRejected", "当前手牌不满足双倍下注条件。");
		return false;
	}

	EscrowedBetAmount += ExtraBet;
	ReplicatedCurrentBet = EscrowedBetAmount;

	if (BlackjackRules.Phase == EMGC_BJPhase::Over)
	{
		const bool bBusted = BlackjackRules.Players[0].bBust;
		if (bBusted || DealerRevealDelaySeconds <= KINDA_SMALL_NUMBER)
		{
			bMatchActive = false;
			ReplicatedSessionPhase = EC_CardTableSessionPhase::RoundOver;
			SettleEscrowedGoldAuthoritative();
			SyncReplicatedSnapshotFromRules();
		}
		else
		{
			ReplicatedSessionPhase = EC_CardTableSessionPhase::DealerTurn;
			SyncReplicatedSnapshotFromRules();
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().SetTimer(DealerRevealTimerHandle, this, &AC_CardGameTableActor::CompleteDealerTurnAndSettle, DealerRevealDelaySeconds, false);
			}
		}
		return true;
	}

	SyncReplicatedSnapshotFromRules();
	return true;
}

// ============================================================================
// 斗地主（3人 54张）服务端权威链路 + NPC 自动决策节拍 + Owner-Only 私密手牌
// ============================================================================

bool AC_CardGameTableActor::ServerStartDDZMatch(APlayerController* PlayerPC, int32 BaseStake, FText& OutFailureReason)
{
	if (!HasAuthority() || !IsValid(PlayerPC))
	{
		OutFailureReason = LOCTEXT("DDZStartNoAuth", "服务端权限不足。");
		return false;
	}
	if (GetSeatIndexForActor(PlayerPC) == INDEX_NONE)
	{
		OutFailureReason = LOCTEXT("DDZStartNotSeated", "请先入座牌桌。");
		return false;
	}
	if (!CanPlayDouDiZhu())
	{
		OutFailureReason = LOCTEXT("DDZStartNeed3", "斗地主需要 3 把椅子全部有人入座方可开局。");
		return false;
	}
	if (bMatchActive)
	{
		OutFailureReason = LOCTEXT("DDZStartBusy", "当前牌局进行中。");
		return false;
	}
	if (BaseStake <= 0 || (!DDZStakeTiers.IsEmpty() && !DDZStakeTiers.Contains(BaseStake)))
	{
		OutFailureReason = LOCTEXT("DDZStartBadStake", "请选择有效的斗地主底分档位。");
		return false;
	}

	// 严格写实金币门槛校验：每名入座真人玩家至少需携带 2 倍底分金币（地主基础赔付下限）
	const int32 MinRequiredGold = BaseStake * 2;
	for (int32 i = 0; i < MaxSeats; ++i)
	{
		if (ReplicatedSeats[i].OccupantKind != EC_CardTableSeatOccupantKind::Player) continue;
		APlayerController* HumanPC = GetSeatPlayerController(i);
		UNI_InventoryBaseComponent* MainInv = ResolvePlayerMainInventory(HumanPC);
		const int32 Gold = IsValid(MainInv) ? MainInv->GetMoney() : 0;
		if (!IsValid(MainInv) || Gold < MinRequiredGold)
		{
			OutFailureReason = FText::Format(
				LOCTEXT("DDZInsufficientGold", "{0} 行囊金币不足（当前 {1} 金，该底分至少需携带 {2} 金币）。"),
				FText::FromString(ReplicatedSeats[i].DisplayName),
				FText::AsNumber(Gold),
				FText::AsNumber(MinRequiredGold));
			return false;
		}
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DealerRevealTimerHandle);
		World->GetTimerManager().ClearTimer(DDZBotTurnTimerHandle);
	}

	ReplicatedGameType = EC_CardGameType::DouDiZhu;
	bMatchActive = true;
	ReplicatedCurrentBet = BaseStake;
	ReplicatedLastNetGoldDelta = 0;
	ReplicatedLastOutcome = EC_CardRoundOutcome::None;
	++ReplicatedRoundCounter;

	for (FC_CardTableSeatState& Seat : ReplicatedSeats)
	{
		Seat.LastNetGoldDelta = 0;
		Seat.LastBidScore = -1;
		Seat.bPassedLastTurn = false;
		Seat.bIsLandlord = false;
	}

	const int32 Seed = static_cast<int32>(FPlatformTime::Cycles() ^ (GetUniqueID() * 2654435761u) ^ (ReplicatedRoundCounter * 131u));
	DDZMode.StartRound(BaseStake, Seed);

	SyncDDZSnapshotAndPushPrivateHands();
	ScheduleDDZBotTurnIfNeeded();
	return true;
}

bool AC_CardGameTableActor::ServerDDZBid(APlayerController* PlayerPC, int32 BidScore, FText& OutFailureReason)
{
	if (!HasAuthority() || !IsValid(PlayerPC) || !bMatchActive || ReplicatedGameType != EC_CardGameType::DouDiZhu)
	{
		OutFailureReason = LOCTEXT("DDZBidInvalid", "当前不在斗地主叫分阶段。");
		return false;
	}
	const int32 CallerSeat = GetSeatIndexForActor(PlayerPC);
	if (CallerSeat == INDEX_NONE || DDZMode.Rules.CurrentPlayer != CallerSeat)
	{
		OutFailureReason = LOCTEXT("DDZBidNotTurn", "尚未轮到你叫分。");
		return false;
	}

	bool bRedealt = false;
	const int32 RedealSeed = static_cast<int32>(FPlatformTime::Cycles() ^ (ReplicatedRoundCounter * 199u) ^ (CallerSeat * 37u));
	if (!DDZMode.HandleBid(CallerSeat, BidScore, RedealSeed, ReplicatedSeats[CallerSeat].DisplayName, bRedealt))
	{
		OutFailureReason = LOCTEXT("DDZBidRejected", "叫分必须高于当前最高分，或选择不叫。");
		return false;
	}

	SyncDDZSnapshotAndPushPrivateHands();
	ScheduleDDZBotTurnIfNeeded();
	return true;
}

bool AC_CardGameTableActor::ServerDDZPlayCards(APlayerController* PlayerPC, const TArray<int32>& CardIds, FText& OutFailureReason)
{
	if (!HasAuthority() || !IsValid(PlayerPC) || !bMatchActive || ReplicatedGameType != EC_CardGameType::DouDiZhu)
	{
		OutFailureReason = LOCTEXT("DDZPlayInvalid", "当前不在斗地主出牌阶段。");
		return false;
	}
	const int32 CallerSeat = GetSeatIndexForActor(PlayerPC);
	if (CallerSeat == INDEX_NONE || !DDZMode.Rules.IsPlayersTurn(CallerSeat))
	{
		OutFailureReason = LOCTEXT("DDZPlayNotTurn", "尚未轮到你出牌。");
		return false;
	}
	if (CardIds.IsEmpty())
	{
		OutFailureReason = LOCTEXT("DDZPlayEmpty", "请先点击选中要打出的牌。");
		return false;
	}

	FMGC_DDZPlay Parsed;
	if (!DDZMode.HandlePlay(CallerSeat, CardIds, ReplicatedSeats[CallerSeat].DisplayName, Parsed))
	{
		OutFailureReason = LOCTEXT("DDZPlayIllegal", "所选牌型不合法或无法压过上家。");
		return false;
	}

	if (DDZMode.Rules.bOver)
	{
		bMatchActive = false;
		SettleDDZGoldAuthoritative();
	}

	SyncDDZSnapshotAndPushPrivateHands();
	if (bMatchActive) ScheduleDDZBotTurnIfNeeded();
	return true;
}

bool AC_CardGameTableActor::ServerDDZPass(APlayerController* PlayerPC, FText& OutFailureReason)
{
	if (!HasAuthority() || !IsValid(PlayerPC) || !bMatchActive || ReplicatedGameType != EC_CardGameType::DouDiZhu)
	{
		OutFailureReason = LOCTEXT("DDZPassInvalid", "当前无法过牌。");
		return false;
	}
	const int32 CallerSeat = GetSeatIndexForActor(PlayerPC);
	if (CallerSeat == INDEX_NONE || !DDZMode.Rules.IsPlayersTurn(CallerSeat))
	{
		OutFailureReason = LOCTEXT("DDZPassNotTurn", "尚未轮到你操作。");
		return false;
	}
	if (!DDZMode.HandlePass(CallerSeat, ReplicatedSeats[CallerSeat].DisplayName))
	{
		OutFailureReason = LOCTEXT("DDZPassMustLead", "当前由你自由领出，不能不出。");
		return false;
	}

	SyncDDZSnapshotAndPushPrivateHands();
	ScheduleDDZBotTurnIfNeeded();
	return true;
}

void AC_CardGameTableActor::SyncDDZSnapshotAndPushPrivateHands()
{
	DDZMode.BuildPublicSnapshot(ReplicatedDDZState, ReplicatedSeats);
	DDZMode.BuildTabletopCardSlots(ReplicatedTableCards);

	if (DDZMode.Rules.bOver)
	{
		ReplicatedSessionPhase = EC_CardTableSessionPhase::RoundOver;
		const int32 MainSeat = FMath::Clamp(ReplicatedBlackjackPlayerSeat, 0, MaxSeats - 1);
		const bool bMainWon = (DDZMode.Rules.WinnerPlayer == MainSeat)
			|| (MainSeat != DDZMode.Rules.Landlord && DDZMode.Rules.WinnerPlayer != DDZMode.Rules.Landlord);
		ReplicatedLastOutcome = bMainWon ? EC_CardRoundOutcome::Win : EC_CardRoundOutcome::Lose;
		ReplicatedLastNetGoldDelta = ReplicatedSeats.IsValidIndex(MainSeat) ? ReplicatedSeats[MainSeat].LastNetGoldDelta : 0;
	}
	else if (bMatchActive)
	{
		const int32 TurnSeat = ReplicatedDDZState.CurrentTurnSeat;
		const bool bHumanTurn = ReplicatedSeats.IsValidIndex(TurnSeat)
			&& ReplicatedSeats[TurnSeat].OccupantKind == EC_CardTableSeatOccupantKind::Player;
		ReplicatedSessionPhase = bHumanTurn ? EC_CardTableSessionPhase::PlayerTurn : EC_CardTableSessionPhase::DealerTurn;
	}

	ReplicatedStatusBanner = ReplicatedDDZState.LastActionSummary;
	ReplicatedCurrentBet = DDZMode.BaseStake * FMath::Max(1, DDZMode.Rules.Multiplier);

	PushPrivateDDZHandsToHumanSeats();
	RebuildTabletopCardsVisual();
	RebuildBetChipVisuals();
	RefreshPromptsAndStatusText();
	ForceNetUpdate();
	OnTableStateUpdated.Broadcast(this);
}

void AC_CardGameTableActor::PushPrivateDDZHandsToHumanSeats()
{
	if (!HasAuthority()) return;

	for (int32 i = 0; i < MaxSeats; ++i)
	{
		APlayerController* HumanPC = GetSeatPlayerController(i);
		if (!IsValid(HumanPC)) continue;
		UC_CardGameSessionComponent* SessionComp = HumanPC->FindComponentByClass<UC_CardGameSessionComponent>();
		if (!IsValid(SessionComp)) continue;

		FC_DDZPrivateHandSnapshot PrivateHand;
		if (ReplicatedGameType == EC_CardGameType::DouDiZhu && (bMatchActive || DDZMode.Rules.bOver))
		{
			DDZMode.BuildPrivateHandForSeat(i, ReplicatedRoundCounter, PrivateHand);
		}
		else
		{
			PrivateHand.LocalSeatIndex = i;
			PrivateHand.RoundCounter = ReplicatedRoundCounter;
		}
		SessionComp->Client_SyncPrivateDDZHand(PrivateHand);
	}
}

void AC_CardGameTableActor::ScheduleDDZBotTurnIfNeeded()
{
	if (!HasAuthority() || !bMatchActive || ReplicatedGameType != EC_CardGameType::DouDiZhu || DDZMode.Rules.bOver) return;

	const int32 TurnSeat = DDZMode.Rules.CurrentPlayer;
	if (!ReplicatedSeats.IsValidIndex(TurnSeat)) return;
	if (ReplicatedSeats[TurnSeat].OccupantKind != EC_CardTableSeatOccupantKind::NPC) return;

	if (DDZBotThinkDelaySeconds <= KINDA_SMALL_NUMBER)
	{
		ExecuteDDZBotTurn();
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(DDZBotTurnTimerHandle, this, &AC_CardGameTableActor::ExecuteDDZBotTurn, DDZBotThinkDelaySeconds, false);
	}
}

void AC_CardGameTableActor::ExecuteDDZBotTurn()
{
	if (!HasAuthority() || !bMatchActive || ReplicatedGameType != EC_CardGameType::DouDiZhu || DDZMode.Rules.bOver) return;

	const int32 TurnSeat = DDZMode.Rules.CurrentPlayer;
	if (!ReplicatedSeats.IsValidIndex(TurnSeat) || ReplicatedSeats[TurnSeat].OccupantKind != EC_CardTableSeatOccupantKind::NPC) return;

	const FString SeatName = ReplicatedSeats[TurnSeat].DisplayName;

	if (DDZMode.Rules.Phase == EMGC_DDZPhase::Bidding)
	{
		const int32 BotBid = FC_CardGameDDZBotSolver::EvaluateBotBidScore(DDZMode.Rules, TurnSeat);
		bool bRedealt = false;
		const int32 RedealSeed = static_cast<int32>(FPlatformTime::Cycles() ^ (ReplicatedRoundCounter * 211u) ^ (TurnSeat * 53u));
		DDZMode.HandleBid(TurnSeat, BotBid, RedealSeed, SeatName, bRedealt);
	}
	else if (DDZMode.Rules.Phase == EMGC_DDZPhase::Playing)
	{
		TArray<int32> BotCards;
		if (FC_CardGameDDZBotSolver::ChooseBotPlay(DDZMode.Rules, TurnSeat, BotCards))
		{
			FMGC_DDZPlay Parsed;
			if (!DDZMode.HandlePlay(TurnSeat, BotCards, SeatName, Parsed))
			{
				DDZMode.HandlePass(TurnSeat, SeatName);
			}
		}
		else
		{
			DDZMode.HandlePass(TurnSeat, SeatName);
		}

		if (DDZMode.Rules.bOver)
		{
			bMatchActive = false;
			SettleDDZGoldAuthoritative();
		}
	}

	SyncDDZSnapshotAndPushPrivateHands();
	if (bMatchActive) ScheduleDDZBotTurnIfNeeded();
}

void AC_CardGameTableActor::SettleDDZGoldAuthoritative()
{
	if (!HasAuthority() || !DDZMode.Rules.bOver) return;

	TArray<int32> GoldDeltas;
	DDZMode.ComputeGoldDeltas(GoldDeltas);

	for (int32 i = 0; i < MaxSeats && i < GoldDeltas.Num(); ++i)
	{
		int32 AppliedDelta = GoldDeltas[i];
		if (ReplicatedSeats[i].OccupantKind == EC_CardTableSeatOccupantKind::Player)
		{
			if (UNI_InventoryBaseComponent* MainInv = ResolvePlayerMainInventory(GetSeatPlayerController(i)))
			{
				if (AppliedDelta > 0)
				{
					MainInv->AddMoney(AppliedDelta);
				}
				else if (AppliedDelta < 0)
				{
					const int32 Loss = FMath::Min(MainInv->GetMoney(), -AppliedDelta);
					if (Loss > 0) MainInv->ConsumeMoney(Loss);
					AppliedDelta = -Loss;
				}
			}
		}

		ReplicatedSeats[i].LastNetGoldDelta = AppliedDelta;
		if (GoldDeltas[i] > 0) ++ReplicatedSeats[i].SessionWins;
		else if (GoldDeltas[i] < 0) ++ReplicatedSeats[i].SessionLosses;
	}

	const int32 MainSeat = FMath::Clamp(ReplicatedBlackjackPlayerSeat, 0, MaxSeats - 1);
	if (ReplicatedSeats.IsValidIndex(MainSeat))
	{
		ReplicatedPlayerWins = ReplicatedSeats[MainSeat].SessionWins;
		ReplicatedOpponentWins = ReplicatedSeats[MainSeat].SessionLosses;
	}
}

void AC_CardGameTableActor::AbortActiveDDZMatchDueToLeave(const FText& ReasonNotice)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DDZBotTurnTimerHandle);

	bMatchActive = false;
	DDZMode.Reset();
	ReplicatedDDZState = FC_DDZPublicSnapshot();
	ReplicatedCurrentBet = 0;
	ReplicatedLastOutcome = EC_CardRoundOutcome::None;
	ReplicatedLastNetGoldDelta = 0;
	ReplicatedStatusBanner = ReasonNotice.ToString();

	if (!CanPlayDouDiZhu()) ReplicatedGameType = EC_CardGameType::Blackjack;
	RefreshSessionPhaseAfterOccupancyChange();

	for (int32 i = 0; i < MaxSeats; ++i)
	{
		if (APlayerController* HumanPC = GetSeatPlayerController(i))
		{
			OakhavenCardTableInternal::SendCardToast(HumanPC, ReasonNotice);
		}
	}

	PushPrivateDDZHandsToHumanSeats();
	BuildDefaultShowcaseSpread();
	RebuildTabletopCardsVisual();
	RebuildBetChipVisuals();
}

bool AC_CardGameTableActor::BuildServerDDZPrivateHand(int32 SeatIndex, FC_DDZPrivateHandSnapshot& OutPrivate) const
{
	if (!HasAuthority() || ReplicatedGameType != EC_CardGameType::DouDiZhu) return false;
	DDZMode.BuildPrivateHandForSeat(SeatIndex, ReplicatedRoundCounter, OutPrivate);
	return true;
}

bool AC_CardGameTableActor::ComputeDDZHintCandidatesForLocalHand(
	int32 LocalSeatIndex,
	const FC_DDZPrivateHandSnapshot& PrivateHand,
	TArray<TArray<int32>>& OutCandidates) const
{
	OutCandidates.Reset();
	if (ReplicatedGameType != EC_CardGameType::DouDiZhu || PrivateHand.CardIds.IsEmpty()) return false;
	if (PrivateHand.CardIds.Num() != PrivateHand.Cards.Num()) return false;
	if (LocalSeatIndex < 0 || LocalSeatIndex >= MaxSeats) return false;

	// 仅基于本地 Owner-Only 私密手牌 + 桌面公开打出的上家明牌，构造无作弊局部状态供提示求解器使用
	FMGC_DDZState LocalState;
	LocalState.Deck.SetNum(54);
	LocalState.Hands.SetNum(MaxSeats);
	LocalState.Landlord = ReplicatedDDZState.LandlordSeat;
	LocalState.CurrentPlayer = LocalSeatIndex;
	LocalState.LastPlayer = ReplicatedDDZState.LastPlaySeat;
	LocalState.Phase = ReplicatedDDZState.Phase;

	for (int32 i = 0; i < PrivateHand.CardIds.Num(); ++i)
	{
		const int32 Id = PrivateHand.CardIds[i];
		if (!LocalState.Deck.IsValidIndex(Id)) continue;
		LocalState.Deck[Id] = PrivateHand.Cards[i];
		LocalState.Hands[LocalSeatIndex].Add(Id);
	}

	if (ReplicatedDDZState.LastPlaySeat >= 0 && ReplicatedDDZState.LastPlaySeat < MaxSeats && ReplicatedDDZState.LastPlaySeat != LocalSeatIndex)
	{
		const uint8 TargetZone = static_cast<uint8>(4 + ReplicatedDDZState.LastPlaySeat);
		TArray<FMGC_PlayingCard> LastPlayedCards;
		for (const FC_TabletopCardSlotState& Slot : ReplicatedTableCards)
		{
			if (Slot.ZoneIndex == TargetZone && Slot.bFaceUp)
			{
				LastPlayedCards.Add(Slot.Card);
			}
		}
		LocalState.LastPlay = FMGC_DDZState::ParsePlay(LastPlayedCards);
	}

	FC_CardGameDDZBotSolver::FindLegalPlayCandidates(LocalState, LocalSeatIndex, OutCandidates);
	return !OutCandidates.IsEmpty();
}

void AC_CardGameTableActor::CompleteDealerTurnAndSettle()
{
	if (!HasAuthority() || !bMatchActive || ReplicatedGameType != EC_CardGameType::Blackjack) return;

	if (BlackjackRules.Phase == EMGC_BJPhase::PlayerTurns)
	{
		BlackjackRules.Stand(0);
	}

	bMatchActive = false;
	ReplicatedSessionPhase = EC_CardTableSessionPhase::RoundOver;
	SettleEscrowedGoldAuthoritative();
	SyncReplicatedSnapshotFromRules();
}

void AC_CardGameTableActor::SettleEscrowedGoldAuthoritative()
{
	if (!HasAuthority() || !BlackjackRules.Players.IsValidIndex(0)) return;

	const FMGC_BJPlayerView& PlayerView = BlackjackRules.Players[0];
	const int32 PayoutDelta = PlayerView.Net;
	const int32 TotalBet = EscrowedBetAmount;
	EscrowedBetAmount = 0;

	if (PlayerView.bBust)
	{
		ReplicatedLastOutcome = EC_CardRoundOutcome::Bust;
		++ReplicatedOpponentWins;
	}
	else if (PlayerView.bBlackjack && PayoutDelta > TotalBet)
	{
		ReplicatedLastOutcome = EC_CardRoundOutcome::Blackjack;
		++ReplicatedPlayerWins;
	}
	else if (PayoutDelta > 0)
	{
		ReplicatedLastOutcome = EC_CardRoundOutcome::Win;
		++ReplicatedPlayerWins;
	}
	else if (PayoutDelta == 0)
	{
		ReplicatedLastOutcome = EC_CardRoundOutcome::Push;
	}
	else
	{
		ReplicatedLastOutcome = EC_CardRoundOutcome::Lose;
		++ReplicatedOpponentWins;
	}

	const int32 RefundPlusWinnings = FMath::Max(0, TotalBet + PayoutDelta);
	ReplicatedLastNetGoldDelta = RefundPlusWinnings - TotalBet;

	if (RefundPlusWinnings > 0)
	{
		if (UNI_InventoryBaseComponent* MainInv = ResolvePlayerMainInventory(SeatedPlayerPC.Get()))
		{
			MainInv->AddMoney(RefundPlusWinnings);
		}
	}
}

void AC_CardGameTableActor::RefundEscrowedGoldIfNeeded(const FText& ReasonNotice)
{
	if (!HasAuthority() || EscrowedBetAmount <= 0) return;

	const int32 RefundAmount = EscrowedBetAmount;
	EscrowedBetAmount = 0;

	if (UNI_InventoryBaseComponent* MainInv = ResolvePlayerMainInventory(SeatedPlayerPC.Get()))
	{
		MainInv->AddMoney(RefundAmount);
	}

	if (!ReasonNotice.IsEmpty())
	{
		OakhavenCardTableInternal::SendCardToast(SeatedPlayer.Get(), ReasonNotice);
	}
}

void AC_CardGameTableActor::OnRep_TableState()
{
	RebuildTabletopCardsVisual();
	RebuildBetChipVisuals();
	RefreshPromptsAndStatusText();
	SyncSeatedVisualPostures();
	OnTableStateUpdated.Broadcast(this);
}

void AC_CardGameTableActor::HandlePrimaryInteract(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal)
{
	if (!HasAuthority() || !IsValid(Interactor)) return;
	AActor* InteractorOwner = Interactor->GetOwner();
	APlayerController* PC = OakhavenCardTableInternal::ResolveCardPlayerPC(InteractorOwner);
	if (!IsValid(PC)) return;

	if (UC_CardGameSessionComponent* SessionComp = PC->FindComponentByClass<UC_CardGameSessionComponent>())
	{
		SessionComp->ServerEnterTableFromInteract(this);
		return;
	}

	FText FailReason;
	if (!TrySeatPlayer(PC, FailReason) && !FailReason.IsEmpty())
	{
		OakhavenCardTableInternal::SendCardToast(PC, FailReason);
	}
}

void AC_CardGameTableActor::HandleStandInteract(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal)
{
}

void AC_CardGameTableActor::ApplyPropStyleMeshAndSurface()
{
	// 自动迁移旧版地图序列化的 AS_Sit_02 偏移（30cm）及偏紧侧距（52/54cm）至无穿椅角清障值（Side=70cm, Fwd=28cm）
	if (FMath::IsNearlyEqual(SeatForwardOffsetCm, 30.0f, 0.5f)) SeatForwardOffsetCm = 22.0f;
	if (SeatEntrySideOffsetCm < 66.0f) SeatEntrySideOffsetCm = 70.0f;
	if (SeatEntryForwardOffsetCm < 24.0f) SeatEntryForwardOffsetCm = 28.0f;

	float TableHalfExtentX = 36.0f;
	float TableHalfExtentY = 36.0f;

	if (IsValid(TableBaseMesh))
	{
		if (UStaticMesh* LoadedMesh = LoadObject<UStaticMesh>(nullptr, OakhavenCardTableInternal::GetPropMeshPath(PropStyle)))
		{
			TableBaseMesh->SetStaticMesh(LoadedMesh);
			const FBox LocalBox = LoadedMesh->GetBoundingBox();
			CachedSurfaceLocalZ = FMath::Max(20.0f, LocalBox.Max.Z);
			TableHalfExtentX = FMath::Max(24.0f, LocalBox.GetExtent().X);
			TableHalfExtentY = FMath::Max(24.0f, LocalBox.GetExtent().Y);

			if (PropStyle == EC_CardTablePropStyle::WoodenTable && TableHalfExtentX > TableHalfExtentY * 1.15f)
			{
				TableBaseMesh->SetRelativeRotation(FRotator(0.0f, 90.0f, 0.0f));
				Swap(TableHalfExtentX, TableHalfExtentY);
			}
			else
			{
				TableBaseMesh->SetRelativeRotation(FRotator::ZeroRotator);
			}
		}
	}

	if (IsValid(CardSurfaceRoot))
	{
		CardSurfaceRoot->SetRelativeLocation(FVector(0.0f, 0.0f, CachedSurfaceLocalZ + 0.6f));
	}

	UStaticMesh* ChairMesh = ChairMeshAsset.LoadSynchronous();
	if (!IsValid(ChairMesh))
	{
		ChairMesh = LoadObject<UStaticMesh>(nullptr, OakhavenCardTableInternal::GDefaultChairMeshPath);
	}

	float ChairHalfDepth = 24.0f;
	float ChairBottomOffsetZ = 0.0f;
	float ChairSeatHeightZ = 45.0f;
	if (IsValid(ChairMesh))
	{
		const FBox ChairBox = ChairMesh->GetBoundingBox();
		ChairHalfDepth = FMath::Clamp(FMath::Max(ChairBox.GetExtent().X, ChairBox.GetExtent().Y), 18.0f, 34.0f);
		ChairBottomOffsetZ = -ChairBox.Min.Z;
		ChairSeatHeightZ = FMath::Clamp(ChairBox.GetSize().Z * 0.48f, 38.0f, 52.0f);
	}

	// 计算 3 把椅子的局部 XY 位置：
	// - 木桌（长方形）：Seat 0 居中一侧（+X），Seat 1（左对面）与 Seat 2（右对面）分列对侧左右两翼，面向桌心；
	// - 木桶/木箱（紧凑方形/圆形）：标准 120° 等边三角（0° / +120° / -120°），外扩净空保证膝盖零顶木桶且三椅互不碰腿！
	FVector2D ChairXY[MaxSeats];
	CachedChairOffsetX = TableHalfExtentX + ChairHalfDepth + WoodenTableChairClearanceCm;

	if (PropStyle == EC_CardTablePropStyle::WoodenTable)
	{
		const float WingOffsetY = FMath::Clamp(TableHalfExtentY * 0.72f, 76.0f, 92.0f);
		ChairXY[0] = FVector2D(CachedChairOffsetX, 0.0f);
		ChairXY[1] = FVector2D(-CachedChairOffsetX, WingOffsetY);
		ChairXY[2] = FVector2D(-CachedChairOffsetX, -WingOffsetY);
	}
	else
	{
		const float TriangleRadius = FMath::Max(
			FMath::Max(TableHalfExtentX, TableHalfExtentY) + ChairHalfDepth + BarrelChairClearanceCm,
			SeatForwardOffsetCm + 65.0f);
		CachedChairOffsetX = TriangleRadius;
		const float AnglesDeg[MaxSeats] = { 0.0f, 120.0f, -120.0f };
		for (int32 i = 0; i < MaxSeats; ++i)
		{
			const float Rad = FMath::DegreesToRadians(AnglesDeg[i]);
			ChairXY[i] = FVector2D(FMath::Cos(Rad) * TriangleRadius, FMath::Sin(Rad) * TriangleRadius);
		}
	}

	// 逐椅地形坡度贴地采样：仅检测真正的 ECC_WorldStatic 静态地形/地面，严格忽略 NPC/玩家 Pawn 胶囊体与桌体自身，杜绝椅子被入座 NPC 顶飞
	auto SampleChairGroundDeltaZ = [this](const FVector2D& LocalXY) -> float
	{
		UWorld* World = GetWorld();
		if (!IsValid(World)) return 0.0f;

		const FVector ChairWorldBase = GetActorTransform().TransformPosition(FVector(LocalXY.X, LocalXY.Y, 0.0f));
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CardTableChairGround), false, this);
		for (const TObjectPtr<AActor>& PersistentNPC : PersistentSeatedNPCs)
		{
			if (IsValid(PersistentNPC)) QueryParams.AddIgnoredActor(PersistentNPC.Get());
		}
		for (int32 SeatIdx = 0; SeatIdx < MaxSeats; ++SeatIdx)
		{
			if (AActor* Occupant = SeatOccupantActors[SeatIdx].Get(); IsValid(Occupant)) QueryParams.AddIgnoredActor(Occupant);
		}

		FCollisionObjectQueryParams ObjectParams;
		ObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);

		TArray<FHitResult> GroundHits;
		if (World->LineTraceMultiByObjectType(
			GroundHits,
			ChairWorldBase + FVector(0.0f, 0.0f, 50.0f),
			ChairWorldBase - FVector(0.0f, 0.0f, 120.0f),
			ObjectParams,
			QueryParams))
		{
			bool bFoundWalkable = false;
			float BestDeltaZ = 0.0f;
			float BestAbsDelta = FLT_MAX;
			for (const FHitResult& Hit : GroundHits)
			{
				if (!Hit.bBlockingHit) continue;
				if (Hit.ImpactNormal.Z < 0.65f) continue;
				if (AActor* HitActor = Hit.GetActor(); IsValid(HitActor) && HitActor->IsA<APawn>()) continue;

				const float CandidateDeltaZ = Hit.ImpactPoint.Z - ChairWorldBase.Z;
				if (CandidateDeltaZ < -45.0f || CandidateDeltaZ > 24.0f) continue;

				const float AbsDelta = FMath::Abs(CandidateDeltaZ);
				if (AbsDelta < BestAbsDelta)
				{
					BestAbsDelta = AbsDelta;
					BestDeltaZ = CandidateDeltaZ;
					bFoundWalkable = true;
				}
			}
			if (bFoundWalkable) return FMath::Clamp(BestDeltaZ, -35.0f, 20.0f);
		}
		return 0.0f;
	};

	UStaticMeshComponent* ChairMeshes[MaxSeats] = { PlayerChairMesh, OpponentChairMesh, ThirdChairMesh };
	USceneComponent* SeatAnchors[MaxSeats] = { PlayerSeatAnchor, OpponentSeatAnchor, ThirdSeatAnchor };
	USceneComponent* StandAnchors[MaxSeats] = { PlayerStandAnchor, OpponentStandAnchor, ThirdStandAnchor };
	USceneComponent* CameraAnchors[MaxSeats] = { PlayerCameraAnchor, OpponentCameraAnchor, ThirdCameraAnchor };

	const float SeatCapsuleZ = ChairSeatHeightZ + SeatCapsuleHeightOffsetCm;
	float MaxChairReachX = CachedChairOffsetX;
	float MaxChairReachY = TableHalfExtentY;

	for (int32 i = 0; i < MaxSeats; ++i)
	{
		const float GroundDeltaZ = SampleChairGroundDeltaZ(ChairXY[i]);
		const FVector2D DirToCenter = (-ChairXY[i]).GetSafeNormal();
		const FVector2D RightOfChair(-DirToCenter.Y, DirToCenter.X);
		const float FaceYaw = FMath::RadiansToDegrees(FMath::Atan2(DirToCenter.Y, DirToCenter.X));

		MaxChairReachX = FMath::Max(MaxChairReachX, FMath::Abs(ChairXY[i].X));
		MaxChairReachY = FMath::Max(MaxChairReachY, FMath::Abs(ChairXY[i].Y));

		if (IsValid(ChairMeshes[i]))
		{
			if (IsValid(ChairMesh)) ChairMeshes[i]->SetStaticMesh(ChairMesh);
			ChairMeshes[i]->SetRelativeLocation(FVector(ChairXY[i].X, ChairXY[i].Y, ChairBottomOffsetZ + GroundDeltaZ));
			ChairMeshes[i]->SetRelativeRotation(FRotator(0.0f, FaceYaw + ChairForwardYawOffsetDeg, 0.0f));
		}

		if (IsValid(SeatAnchors[i]))
		{
			// 精校坐姿 Socket：沿朝桌心方向前移 SeatForwardOffsetCm（30cm），使臀部稳坐椅面中前部、背部零穿入木靠背、膝盖净空木桶桌
			const FVector2D SeatPos = ChairXY[i] + DirToCenter * SeatForwardOffsetCm;
			SeatAnchors[i]->SetRelativeLocation(FVector(SeatPos.X, SeatPos.Y, SeatCapsuleZ + GroundDeltaZ));
			SeatAnchors[i]->SetRelativeRotation(FRotator(0.0f, FaceYaw, 0.0f));
		}

		if (IsValid(StandAnchors[i]))
		{
			// 默认起身/入口锚点设在椅子前侧开阔处（无椅背阻挡、无木桶碰撞），供平滑坐下/起身直线过渡
			const FVector2D StandPos = ChairXY[i] + DirToCenter * SeatEntryForwardOffsetCm + RightOfChair * SeatEntrySideOffsetCm;
			StandAnchors[i]->SetRelativeLocation(FVector(StandPos.X, StandPos.Y, 90.0f + GroundDeltaZ));
			StandAnchors[i]->SetRelativeRotation(FRotator(0.0f, FaceYaw, 0.0f));
		}

		if (IsValid(CameraAnchors[i]))
		{
			const FVector2D EyeXY = ChairXY[i] + DirToCenter * (SeatForwardOffsetCm + 4.0f);
			const float EyeZ = FMath::Max(CachedSurfaceLocalZ + 52.0f, ChairSeatHeightZ + GroundDeltaZ + 80.0f);
			CameraAnchors[i]->SetRelativeLocation(FVector(EyeXY.X, EyeXY.Y, EyeZ));
			CameraAnchors[i]->SetRelativeRotation(FRotator(-40.0f, FaceYaw, 0.0f));
		}
	}

	if (IsValid(SmartObjectAffordance))
	{
		const FVector2D Dir1 = (-ChairXY[1]).GetSafeNormal();
		const float Yaw1 = FMath::RadiansToDegrees(FMath::Atan2(Dir1.Y, Dir1.X));
		SmartObjectAffordance->SlotApproachOffset = FVector(ChairXY[1].X, ChairXY[1].Y, 0.0f);
		SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, Yaw1, 0.0f);
	}

	if (IsValid(PrimaryInteractionBox))
	{
		PrimaryInteractionBox->SetBoxExtent(FVector(
			MaxChairReachX + ChairHalfDepth + 16.0f,
			FMath::Max(MaxChairReachY + ChairHalfDepth + 16.0f, 88.0f),
			FMath::Max(CachedSurfaceLocalZ * 0.7f, 64.0f)));
		PrimaryInteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, FMath::Max(CachedSurfaceLocalZ * 0.65f, 58.0f)));
	}

	if (IsValid(DrawDeckMesh))
	{
		const float DeckOffsetY = (PropStyle == EC_CardTablePropStyle::WoodenTable) ? -42.0f : -23.0f;
		DrawDeckMesh->SetRelativeLocation(FVector(0.0f, DeckOffsetY, 1.4f));
		DrawDeckMesh->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
		DrawDeckMesh->SetRelativeScale3D(FVector(CardWorldSizeCm.Y * 0.01f, CardWorldSizeCm.X * 0.01f, 0.028f));

		if (UMaterialInterface* SolidMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			UMaterialInstanceDynamic* DeckMID = UMaterialInstanceDynamic::Create(SolidMat, this);
			if (IsValid(DeckMID))
			{
				DeckMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.42f, 0.05f, 0.06f, 1.0f));
				DrawDeckMesh->SetMaterial(0, DeckMID);
			}
		}
	}
}

void AC_CardGameTableActor::BuildDefaultShowcaseSpread()
{
	ReplicatedTableCards.Reset();

	const FMGC_PlayingCard ShowcaseCards[] = {
		{ EMGC_CardSuit::Spades, EMGC_CardRank::Ace },
		{ EMGC_CardSuit::Hearts, EMGC_CardRank::King },
		{ EMGC_CardSuit::Diamonds, EMGC_CardRank::Queen }
	};

	for (int32 i = 0; i < UE_ARRAY_COUNT(ShowcaseCards); ++i)
	{
		FC_TabletopCardSlotState Slot;
		Slot.CardInstanceId = -(i + 1);
		Slot.Card = ShowcaseCards[i];
		Slot.bFaceUp = true;
		Slot.ZoneIndex = 2;
		Slot.OrderIndex = static_cast<uint8>(i);
		ReplicatedTableCards.Add(Slot);
	}
}

void AC_CardGameTableActor::SyncReplicatedSnapshotFromRules()
{
	ReplicatedPhase = BlackjackRules.Phase;
	ReplicatedTableCards.Reset();

	auto ResolveInstanceId = [this](int32 DeckIdx) -> int32
	{
		if (int32* Existing = DeckIndexToInstanceId.Find(DeckIdx)) return *Existing;
		const int32 NewId = NextCardInstanceSerial++;
		DeckIndexToInstanceId.Add(DeckIdx, NewId);
		return NewId;
	};

	for (int32 i = 0; i < BlackjackRules.DealerIds.Num(); ++i)
	{
		const int32 CardId = BlackjackRules.DealerIds[i];
		if (!BlackjackRules.Deck.IsValidIndex(CardId)) continue;

		FC_TabletopCardSlotState Slot;
		Slot.CardInstanceId = ResolveInstanceId(CardId);
		Slot.Card = BlackjackRules.Deck[CardId];
		Slot.bFaceUp = (i == 0) || BlackjackRules.bDealerRevealed;
		Slot.ZoneIndex = 0;
		Slot.OrderIndex = static_cast<uint8>(i);
		ReplicatedTableCards.Add(Slot);
	}

	if (BlackjackRules.Players.IsValidIndex(0))
	{
		const FMGC_BJPlayerView& PlayerView = BlackjackRules.Players[0];
		for (int32 i = 0; i < PlayerView.CardIds.Num(); ++i)
		{
			const int32 CardId = PlayerView.CardIds[i];
			if (!BlackjackRules.Deck.IsValidIndex(CardId)) continue;

			FC_TabletopCardSlotState Slot;
			Slot.CardInstanceId = ResolveInstanceId(CardId);
			Slot.Card = BlackjackRules.Deck[CardId];
			Slot.bFaceUp = true;
			Slot.ZoneIndex = 1;
			Slot.OrderIndex = static_cast<uint8>(i);
			ReplicatedTableCards.Add(Slot);
		}

		bool bSoft = false;
		ReplicatedPlayerScore = OakhavenCardTableInternal::ComputeVisibleHandValue(BlackjackRules.Deck, PlayerView.CardIds, bSoft);
		bReplicatedPlayerSoft = bSoft;
		bReplicatedCanDoubleDown = (ReplicatedSessionPhase == EC_CardTableSessionPhase::PlayerTurn)
			&& !PlayerView.bDoubled
			&& (PlayerView.CardIds.Num() == 2);
	}
	else
	{
		ReplicatedPlayerScore = 0;
		bReplicatedPlayerSoft = false;
		bReplicatedCanDoubleDown = false;
	}

	TArray<int32> VisibleDealerIds;
	for (int32 i = 0; i < BlackjackRules.DealerIds.Num(); ++i)
	{
		if (i == 0 || BlackjackRules.bDealerRevealed) VisibleDealerIds.Add(BlackjackRules.DealerIds[i]);
	}
	bool bDealerSoft = false;
	ReplicatedDealerVisibleScore = OakhavenCardTableInternal::ComputeVisibleHandValue(BlackjackRules.Deck, VisibleDealerIds, bDealerSoft);
	bReplicatedDealerSoft = bDealerSoft;

	switch (ReplicatedSessionPhase)
	{
	case EC_CardTableSessionPhase::PlayerTurn:
		ReplicatedStatusBanner = FString::Printf(TEXT("你的点数 %d | 庄家明牌 %d"), ReplicatedPlayerScore, ReplicatedDealerVisibleScore);
		break;
	case EC_CardTableSessionPhase::DealerTurn:
		ReplicatedStatusBanner = TEXT("庄家揭开暗牌中……");
		break;
	case EC_CardTableSessionPhase::RoundOver:
		ReplicatedStatusBanner = FString::Printf(TEXT("结算：你 %d vs 庄家 %d"), ReplicatedPlayerScore, ReplicatedDealerVisibleScore);
		break;
	default:
		ReplicatedStatusBanner.Reset();
		break;
	}

	RebuildTabletopCardsVisual();
	RebuildBetChipVisuals();
	RefreshPromptsAndStatusText();
	ForceNetUpdate();
	OnTableStateUpdated.Broadcast(this);
}

FVector AC_CardGameTableActor::ComputeCardSlotLocalPosition(const FC_TabletopCardSlotState& Slot) const
{
	const float CardStepY = (PropStyle == EC_CardTablePropStyle::WoodenTable) ? 12.0f : 8.5f;

	// 21 点展牌与双行手牌
	if (Slot.ZoneIndex == 2)
	{
		const float FanOffset = static_cast<float>(Slot.OrderIndex) - 1.0f;
		return FVector(FanOffset * 2.5f, 8.0f + FanOffset * 7.5f, 0.3f + Slot.OrderIndex * 0.14f);
	}
	if (Slot.ZoneIndex == 0)
	{
		return FVector(-14.5f, -5.0f + Slot.OrderIndex * CardStepY, 0.35f + Slot.OrderIndex * 0.14f);
	}
	if (Slot.ZoneIndex == 1)
	{
		return FVector(14.5f, -5.0f + Slot.OrderIndex * CardStepY, 0.35f + Slot.OrderIndex * 0.14f);
	}

	// 斗地主 Zone 3: 三张地主底牌（置顶居中偏远端）
	if (Slot.ZoneIndex == 3)
	{
		const float Step = (PropStyle == EC_CardTablePropStyle::WoodenTable) ? 12.0f : 9.0f;
		const float Centered = (static_cast<float>(Slot.OrderIndex) - 1.0f) * Step;
		return FVector(-22.0f, Centered, 0.4f + Slot.OrderIndex * 0.12f);
	}

	// 斗地主 Zone 4/5/6: 席位 0/1/2 最新打出的公开牌型（按当前该区牌数动态居中扇排）
	int32 ZoneCount = 0;
	for (const FC_TabletopCardSlotState& Other : ReplicatedTableCards)
	{
		if (Other.ZoneIndex == Slot.ZoneIndex) ++ZoneCount;
	}
	const float DDZStep = (PropStyle == EC_CardTablePropStyle::WoodenTable)
		? FMath::Clamp(72.0f / FMath::Max(1, ZoneCount), 5.0f, 10.5f)
		: FMath::Clamp(40.0f / FMath::Max(1, ZoneCount), 3.2f, 6.8f);
	const float CenteredIdx = static_cast<float>(Slot.OrderIndex) - 0.5f * static_cast<float>(FMath::Max(1, ZoneCount) - 1);

	if (Slot.ZoneIndex == 4) // Seat 0 出牌区（正中偏前）
	{
		return FVector(11.0f, -CenteredIdx * DDZStep, 0.5f + Slot.OrderIndex * 0.14f);
	}
	if (Slot.ZoneIndex == 5) // Seat 1 左对面出牌区
	{
		const float BaseY = (PropStyle == EC_CardTablePropStyle::WoodenTable) ? 24.0f : 12.0f;
		return FVector(-4.5f, BaseY - CenteredIdx * (DDZStep * 0.78f), 0.5f + Slot.OrderIndex * 0.14f);
	}
	if (Slot.ZoneIndex == 6) // Seat 2 右对面出牌区
	{
		const float BaseY = (PropStyle == EC_CardTablePropStyle::WoodenTable) ? -24.0f : -12.0f;
		return FVector(-4.5f, BaseY - CenteredIdx * (DDZStep * 0.78f), 0.5f + Slot.OrderIndex * 0.14f);
	}

	return FVector(0.0f, 0.0f, 0.4f);
}

FRotator AC_CardGameTableActor::ComputeCardSlotLocalRotation(const FC_TabletopCardSlotState& Slot) const
{
	// BasicShapes/Plane 的 UV U(卡宽)沿 +X、V(卡高)沿 +Y，绕 Z 旋转 -90° 后卡面正向朝向 0 号位玩家且字号绝不侧躺/镜像
	if (Slot.ZoneIndex == 2)
	{
		const float FanOffset = static_cast<float>(Slot.OrderIndex) - 1.0f;
		return FRotator(0.0f, -90.0f + FanOffset * 14.0f, 0.0f);
	}
	if (Slot.ZoneIndex == 5) return FRotator(0.0f, -115.0f, 0.0f);
	if (Slot.ZoneIndex == 6) return FRotator(0.0f, -65.0f, 0.0f);
	return FRotator(0.0f, -90.0f, 0.0f);
}

void AC_CardGameTableActor::RebuildTabletopCardsVisual()
{
	if (!IsValid(CardSurfaceRoot)) return;

	TMap<int32, FC_AnimatedCardVisual> ExistingById;
	for (FC_AnimatedCardVisual& Anim : ActiveCardVisuals)
	{
		if (IsValid(Anim.MeshComp))
		{
			ExistingById.Add(Anim.CardInstanceId, Anim);
		}
	}

	TSet<int32> DesiredIds;
	DesiredIds.Reserve(ReplicatedTableCards.Num());
	for (const FC_TabletopCardSlotState& Slot : ReplicatedTableCards)
	{
		DesiredIds.Add(Slot.CardInstanceId);
	}

	for (auto It = ExistingById.CreateIterator(); It; ++It)
	{
		if (!DesiredIds.Contains(It->Key))
		{
			if (IsValid(It->Value.MeshComp))
			{
				It->Value.MeshComp->SetVisibility(false, true);
				It->Value.MeshComp->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
				It->Value.MeshComp->DestroyComponent();
			}
			It.RemoveCurrent();
		}
	}

	TSet<UStaticMeshComponent*> KeptCardComps;
	for (const TPair<int32, FC_AnimatedCardVisual>& Pair : ExistingById)
	{
		if (IsValid(Pair.Value.MeshComp)) KeptCardComps.Add(Pair.Value.MeshComp);
	}

	TArray<UStaticMeshComponent*> AllActorMeshes;
	GetComponents<UStaticMeshComponent>(AllActorMeshes);
	for (UStaticMeshComponent* MeshComp : AllActorMeshes)
	{
		if (!IsValid(MeshComp)) continue;
		if (MeshComp == TableBaseMesh || MeshComp == PlayerChairMesh || MeshComp == OpponentChairMesh || MeshComp == ThirdChairMesh || MeshComp == DrawDeckMesh) continue;
		if (KeptCardComps.Contains(MeshComp) || SpawnedChipMeshes.Contains(MeshComp)) continue;
		if (MeshComp->GetAttachParent() == CardSurfaceRoot || MeshComp->GetName().StartsWith(TEXT("TableCard")))
		{
			MeshComp->SetVisibility(false, true);
			MeshComp->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
			MeshComp->DestroyComponent();
		}
	}

	UTexture2D* BackTexture = LoadObject<UTexture2D>(nullptr, *ResolveFabCardBackTexturePath());
	const FVector DeckOrigin = IsValid(DrawDeckMesh) ? (DrawDeckMesh->GetRelativeLocation() + FVector(0.0f, 0.0f, 2.2f)) : FVector(0.0f, -22.0f, 3.0f);
	const bool bIsRuntimeWorld = GetWorld() && GetWorld()->IsGameWorld();

	TArray<FC_AnimatedCardVisual> NextVisuals;
	NextVisuals.Reserve(ReplicatedTableCards.Num());
	bool bNeedTick = false;

	for (int32 Idx = 0; Idx < ReplicatedTableCards.Num(); ++Idx)
	{
		const FC_TabletopCardSlotState& Slot = ReplicatedTableCards[Idx];
		const FVector TargetPos = ComputeCardSlotLocalPosition(Slot);
		const FRotator TargetRot = ComputeCardSlotLocalRotation(Slot);

		if (FC_AnimatedCardVisual* Existing = ExistingById.Find(Slot.CardInstanceId))
		{
			Existing->TargetPos = TargetPos;
			Existing->TargetRot = TargetRot;
			Existing->Card = Slot.Card;

			if (!Existing->bFaceUp && Slot.bFaceUp && bIsRuntimeWorld)
			{
				Existing->bFaceUp = true;
				Existing->FlipAlpha = 0.0f;
				Existing->bPendingTextureSwap = true;
				bNeedTick = true;
			}
			else if (Existing->bFaceUp != Slot.bFaceUp)
			{
				Existing->bFaceUp = Slot.bFaceUp;
				UTexture2D* Tex = Slot.bFaceUp ? LoadObject<UTexture2D>(nullptr, *ResolveFabCardFaceTexturePath(Slot.Card)) : BackTexture;
				ApplyCardTextureToMesh(Existing->MeshComp, IsValid(Tex) ? Tex : BackTexture);
			}

			if (Existing->DealAlpha < 1.0f || Existing->FlipAlpha < 1.0f) bNeedTick = true;
			NextVisuals.Add(*Existing);
			continue;
		}

		UTexture2D* TargetTex = Slot.bFaceUp
			? LoadObject<UTexture2D>(nullptr, *ResolveFabCardFaceTexturePath(Slot.Card))
			: BackTexture;
		if (!IsValid(TargetTex)) TargetTex = BackTexture;

		const bool bAnimateDeal = bIsRuntimeWorld && Slot.ZoneIndex != 2;
		FVector SpawnOrigin = DeckOrigin;
		if (bAnimateDeal && Slot.ZoneIndex == 4) SpawnOrigin = FVector(34.0f, 0.0f, 4.0f);
		else if (bAnimateDeal && Slot.ZoneIndex == 5) SpawnOrigin = FVector(-26.0f, 36.0f, 4.0f);
		else if (bAnimateDeal && Slot.ZoneIndex == 6) SpawnOrigin = FVector(-26.0f, -36.0f, 4.0f);

		const FVector SpawnPos = bAnimateDeal ? SpawnOrigin : TargetPos;
		const FRotator SpawnRot = bAnimateDeal ? FRotator(0.0f, 90.0f, 0.0f) : TargetRot;

		const FName CompName = MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), TEXT("TableCard"));
		UStaticMeshComponent* CardComp = CreateCardVisualMesh(SpawnPos, SpawnRot, TargetTex, CompName);
		if (!IsValid(CardComp)) continue;

		FC_AnimatedCardVisual Anim;
		Anim.CardInstanceId = Slot.CardInstanceId;
		Anim.MeshComp = CardComp;
		Anim.StartPos = SpawnPos;
		Anim.TargetPos = TargetPos;
		Anim.StartRot = SpawnRot;
		Anim.TargetRot = TargetRot;
		Anim.DealAlpha = bAnimateDeal ? 0.0f : 1.0f;
		Anim.FlipAlpha = 1.0f;
		Anim.bFaceUp = Slot.bFaceUp;
		Anim.Card = Slot.Card;
		if (bAnimateDeal) bNeedTick = true;
		NextVisuals.Add(Anim);
	}

	ActiveCardVisuals = MoveTemp(NextVisuals);
	SpawnedCardMeshes.Reset();
	for (const FC_AnimatedCardVisual& Anim : ActiveCardVisuals)
	{
		if (IsValid(Anim.MeshComp)) SpawnedCardMeshes.Add(Anim.MeshComp);
	}

	SetActorTickEnabled(bNeedTick);
}

void AC_CardGameTableActor::TickCardAnimations(float DeltaSeconds)
{
	bool bAnyActive = false;
	constexpr float DealDuration = 0.28f;
	constexpr float FlipDuration = 0.34f;

	for (FC_AnimatedCardVisual& Anim : ActiveCardVisuals)
	{
		if (!IsValid(Anim.MeshComp)) continue;

		if (Anim.DealAlpha < 1.0f)
		{
			Anim.DealAlpha = FMath::Min(1.0f, Anim.DealAlpha + DeltaSeconds / DealDuration);
			const float Ease = 1.0f - FMath::Pow(1.0f - Anim.DealAlpha, 3.0f);
			FVector Pos = FMath::Lerp(Anim.StartPos, Anim.TargetPos, Ease);
			Pos.Z += FMath::Sin(Anim.DealAlpha * PI) * 5.5f;
			const FRotator Rot = FMath::Lerp(Anim.StartRot, Anim.TargetRot, Ease);
			Anim.MeshComp->SetRelativeLocationAndRotation(Pos, Rot);
			if (Anim.DealAlpha < 1.0f) bAnyActive = true;
		}
		else if (Anim.FlipAlpha < 1.0f)
		{
			Anim.FlipAlpha = FMath::Min(1.0f, Anim.FlipAlpha + DeltaSeconds / FlipDuration);
			if (Anim.bPendingTextureSwap && Anim.FlipAlpha >= 0.5f)
			{
				Anim.bPendingTextureSwap = false;
				UTexture2D* FaceTex = LoadObject<UTexture2D>(nullptr, *ResolveFabCardFaceTexturePath(Anim.Card));
				if (IsValid(FaceTex)) ApplyCardTextureToMesh(Anim.MeshComp, FaceTex);
			}
			FVector Pos = Anim.TargetPos;
			Pos.Z += FMath::Sin(Anim.FlipAlpha * PI) * 4.5f;
			FRotator Rot = Anim.TargetRot;
			const float HalfArc = (Anim.FlipAlpha < 0.5f)
				? (Anim.FlipAlpha * 2.0f * 90.0f)
				: ((1.0f - Anim.FlipAlpha) * 2.0f * 90.0f);
			Rot.Roll += HalfArc;
			Anim.MeshComp->SetRelativeLocationAndRotation(Pos, Rot);
			if (Anim.FlipAlpha < 1.0f) bAnyActive = true;
		}
		else
		{
			Anim.MeshComp->SetRelativeLocationAndRotation(Anim.TargetPos, Anim.TargetRot);
		}
	}

	if (!bAnyActive) SetActorTickEnabled(false);
}

void AC_CardGameTableActor::RebuildBetChipVisuals()
{
	for (UStaticMeshComponent* OldChip : SpawnedChipMeshes)
	{
		if (IsValid(OldChip)) OldChip->DestroyComponent();
	}
	SpawnedChipMeshes.Reset();

	if (!IsValid(CardSurfaceRoot) || ReplicatedCurrentBet <= 0) return;

	UStaticMesh* CylMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (!IsValid(CylMesh)) return;

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	const int32 CoinCount = FMath::Clamp(FMath::CeilToInt(static_cast<float>(ReplicatedCurrentBet) / 15.0f), 1, 10);
	const float BaseY = (PropStyle == EC_CardTablePropStyle::WoodenTable) ? -29.0f : -13.0f;

	for (int32 i = 0; i < CoinCount; ++i)
	{
		const FName CoinName = MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), TEXT("BetCoin"));
		UStaticMeshComponent* CoinComp = NewObject<UStaticMeshComponent>(this, CoinName);
		if (!IsValid(CoinComp)) continue;
		CoinComp->SetFlags(RF_Transient);

		CoinComp->SetStaticMesh(CylMesh);
		CoinComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		CoinComp->SetCastShadow(false);
		CoinComp->SetupAttachment(CardSurfaceRoot);

		const float JitterX = ((i % 2 == 0) ? 0.35f : -0.35f);
		const float JitterY = ((i % 3 == 0) ? 0.3f : -0.25f);
		CoinComp->SetRelativeLocation(FVector(JitterX, BaseY + JitterY, 0.35f + i * 0.48f));
		CoinComp->SetRelativeScale3D(FVector(0.042f, 0.042f, 0.0045f));

		if (IsValid(BaseMat))
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, this);
			if (IsValid(MID))
			{
				MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.84f, 0.65f, 0.22f, 1.0f));
				CoinComp->SetMaterial(0, MID);
			}
		}

		CoinComp->RegisterComponent();
		SpawnedChipMeshes.Add(CoinComp);
	}
}

void AC_CardGameTableActor::ApplyCardTextureToMesh(UStaticMeshComponent* CardComp, UTexture2D* CardTexture)
{
	if (!IsValid(CardComp) || !IsValid(CardTexture)) return;
	if (UMaterialInstanceDynamic* ExistingMID = Cast<UMaterialInstanceDynamic>(CardComp->GetMaterial(0)))
	{
		ExistingMID->SetTextureParameterValue(TEXT("CardTexture"), CardTexture);
		return;
	}
	UMaterialInterface* BaseMat = CardBaseMaterial.LoadSynchronous();
	if (!IsValid(BaseMat)) return;
	if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, this))
	{
		MID->SetTextureParameterValue(TEXT("CardTexture"), CardTexture);
		CardComp->SetMaterial(0, MID);
	}
}

UStaticMeshComponent* AC_CardGameTableActor::CreateCardVisualMesh(
	const FVector& LocalPos,
	const FRotator& LocalRot,
	UTexture2D* CardTexture,
	const FName& CompName)
{
	UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (!IsValid(PlaneMesh)) return nullptr;

	UStaticMeshComponent* CardComp = NewObject<UStaticMeshComponent>(this, CompName);
	if (!IsValid(CardComp)) return nullptr;
	CardComp->SetFlags(RF_Transient);

	CardComp->SetStaticMesh(PlaneMesh);
	CardComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CardComp->SetCastShadow(false);
	CardComp->SetupAttachment(CardSurfaceRoot);
	CardComp->SetRelativeLocation(LocalPos);
	CardComp->SetRelativeRotation(LocalRot);
	// Plane 的 +X 为贴图 U（宽 242px → 10.5cm），+Y 为贴图 V（高 348px → 15.0cm），精确保持竖版扑克牌比例
	CardComp->SetRelativeScale3D(FVector(CardWorldSizeCm.Y * 0.01f, CardWorldSizeCm.X * 0.01f, 1.0f));

	ApplyCardTextureToMesh(CardComp, CardTexture);
	CardComp->RegisterComponent();
	return CardComp;
}

void AC_CardGameTableActor::ApplyNPCSeatedPostureAtSeat(AActor* NPCActor, int32 SeatIndex, bool bSit)
{
	if (!IsValid(NPCActor)) return;

	if (ACharacter* NPCChar = Cast<ACharacter>(NPCActor))
	{
		if (UCharacterMovementComponent* MoveComp = NPCChar->GetCharacterMovement())
		{
			if (bSit)
			{
				MoveComp->StopMovementImmediately();
				MoveComp->DisableMovement();
			}
			else if (MoveComp->MovementMode == MOVE_None)
			{
				MoveComp->SetMovementMode(MOVE_Walking);
			}
		}
	}

	if (bSit)
	{
		if (APawn* NPCPawn = Cast<APawn>(NPCActor)) NPCPawn->MoveIgnoreActorAdd(this);
		const FTransform SeatTx = GetSeatWorldTransform(SeatIndex);
		NPCActor->SetActorLocationAndRotation(SeatTx.GetLocation(), SeatTx.GetRotation().Rotator(), false, nullptr, ETeleportType::TeleportPhysics);
	}
	else
	{
		if (APawn* NPCPawn = Cast<APawn>(NPCActor)) NPCPawn->MoveIgnoreActorRemove(this);
		const FTransform StandTx = GetSeatStandUpWorldTransform(SeatIndex);
		FVector StandLoc = StandTx.GetLocation();
		const FRotator StandRot = StandTx.GetRotation().Rotator();
		if (UWorld* World = GetWorld()) World->FindTeleportSpot(NPCActor, StandLoc, StandRot);
		NPCActor->SetActorLocationAndRotation(StandLoc, StandRot, false, nullptr, ETeleportType::TeleportPhysics);
	}

	TArray<USkeletalMeshComponent*> SkelMeshes;
	NPCActor->GetComponents<USkeletalMeshComponent>(SkelMeshes);
	for (USkeletalMeshComponent* Skel : SkelMeshes)
	{
		if (!IsValid(Skel)) continue;
		Skel->bDisableClothSimulation = bSit ? 1 : 0;
		Skel->ClothBlendWeight = bSit ? 0.0f : 1.0f;
		Skel->ForceClothNextUpdateTeleportAndReset();
	}
}

void AC_CardGameTableActor::SyncSeatedVisualPostures()
{
	bool bSeatChanged = false;
	for (int32 i = 0; i < MaxSeats && i < ReplicatedSeats.Num(); ++i)
	{
		AActor* CurActor = ReplicatedSeats[i].IsOccupied() ? ReplicatedSeats[i].OccupantActor.Get() : nullptr;
		if (VisualSeatedSeatActors[i].Get() != CurActor)
		{
			if (AActor* PrevActor = VisualSeatedSeatActors[i].Get(); IsValid(PrevActor))
			{
				const UCB_InteractionMotionComponent* PrevMotion = UCB_InteractionMotionComponent::ResolveForActor(PrevActor);
				if (!IsValid(PrevMotion) || !PrevMotion->IsInFurnitureTransition())
				{
					ApplyActorSittingAnimation(PrevActor, false, i);
				}
			}
			VisualSeatedSeatActors[i] = CurActor;
			bSeatChanged = true;
		}
		if (IsValid(CurActor))
		{
			// 挂载 UCB_InteractionMotionComponent 的玩家由平滑坐起状态机在落座阶段精准触发 AM_C_Interact_SitChair，避免未到椅前就提前播坐姿
			const UCB_InteractionMotionComponent* CurMotion = UCB_InteractionMotionComponent::ResolveForActor(CurActor);
			if (!IsValid(CurMotion) || CurMotion->GetLockMode() == ECB_MotionLockMode::FurnitureSeated)
			{
				ApplyActorSittingAnimation(CurActor, true, i);
			}
		}
	}

	if (bSeatChanged)
	{
		ScheduleSeatedPostureEnsurePass();
	}
}

void AC_CardGameTableActor::ScheduleSeatedPostureEnsurePass()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || !World->IsGameWorld()) return;

	World->GetTimerManager().ClearTimer(SeatPostureRetryTimerHandle);
	World->GetTimerManager().SetTimer(
		SeatPostureRetryTimerHandle,
		FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			for (int32 i = 0; i < MaxSeats && i < ReplicatedSeats.Num(); ++i)
			{
				if (ReplicatedSeats[i].IsOccupied() && IsValid(ReplicatedSeats[i].OccupantActor))
				{
					AActor* Occupant = ReplicatedSeats[i].OccupantActor.Get();
					const UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(Occupant);
					if (!IsValid(MotionComp) || MotionComp->GetLockMode() == ECB_MotionLockMode::FurnitureSeated)
					{
						ApplyActorSittingAnimation(Occupant, true, i);
					}
				}
			}
		}),
		0.15f,
		false);
}

void AC_CardGameTableActor::SeatPersistentNPCsOnAuthority()
{
	if (!HasAuthority()) return;

	for (const TObjectPtr<AActor>& ResidentPtr : PersistentSeatedNPCs)
	{
		AActor* Resident = ResidentPtr.Get();
		if (!IsValid(Resident)) continue;
		if (GetSeatIndexForActor(Resident) != INDEX_NONE) continue;

		if (APawn* NPCPawn = Cast<APawn>(Resident))
		{
			if (AController* Ctrl = NPCPawn->GetController()) Ctrl->StopMovement();
			if (AAIController* AIC = Cast<AAIController>(NPCPawn->GetController()))
			{
				if (UBrainComponent* Brain = AIC->GetBrainComponent()) Brain->StopLogic(TEXT("CardTablePersistentSeat"));
			}
		}

		OccupyStation(Resident);
	}
}

void AC_CardGameTableActor::ApplyActorSittingAnimation(AActor* TargetActor, bool bSit, int32 SeatIndex) const
{
	if (!IsValid(TargetActor)) return;
	USkeletalMeshComponent* SkelMesh = nullptr;
	TInlineComponentArray<USkeletalMeshComponent*> SkeletalMeshes(TargetActor);
	for (USkeletalMeshComponent* Comp : SkeletalMeshes)
	{
		if (IsValid(Comp) && Comp->ComponentHasTag(TEXT("CookerVisualMesh")))
		{
			SkelMesh = Comp;
			break;
		}
	}
	if (!IsValid(SkelMesh))
	{
		if (const ACharacter* TargetChar = Cast<ACharacter>(TargetActor)) SkelMesh = TargetChar->GetMesh();
	}
	if (!IsValid(SkelMesh)) SkelMesh = TargetActor->FindComponentByClass<USkeletalMeshComponent>();
	if (!IsValid(SkelMesh)) return;

	if (!bSit)
	{
		if (SkelMesh->GetAnimationMode() == EAnimationMode::AnimationSingleNode)
		{
			SkelMesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		}
		if (UAnimInstance* AnimInst = SkelMesh->GetAnimInstance())
		{
			const USkeletalMesh* MeshAsset = SkelMesh->GetSkeletalMeshAsset();
			const USkeleton* TargetSkeleton = IsValid(MeshAsset) ? MeshAsset->GetSkeleton() : nullptr;
			UAnimMontage* StandUpMontage = LoadObject<UAnimMontage>(
				nullptr,
				TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_StandUp.AM_C_Interact_StandUp"));
			const USkeleton* StandSkel = IsValid(StandUpMontage) ? StandUpMontage->GetSkeleton() : nullptr;
			const bool bCanPlayStandUp = IsValid(StandSkel)
				&& ((StandSkel == TargetSkeleton) || (IsValid(MeshAsset) && StandSkel->IsCompatibleMesh(MeshAsset)));
			if (bCanPlayStandUp)
			{
				AnimInst->Montage_Play(StandUpMontage);
				return;
			}

			AnimInst->StopSlotAnimation(0.25f, TEXT("FullBody"));
			AnimInst->StopSlotAnimation(0.25f, TEXT("DefaultSlot"));
		}
		return;
	}

	// 确保入座角色即便处于画面边缘或禁用 AI 控制器也能立即刷新坐姿骨骼
	SkelMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	const USkeletalMesh* MeshAsset = SkelMesh->GetSkeletalMeshAsset();
	const USkeleton* TargetSkeleton = IsValid(MeshAsset) ? MeshAsset->GetSkeleton() : nullptr;

	// 优先播放包含平滑「落座过渡 -> 坐姿循环」的 UEFN 专用 SitChair 蒙太奇（杜绝瞬移跳帧）
	if (UAnimInstance* AnimInst = SkelMesh->GetAnimInstance())
	{
		if (UAnimMontage* SitChairMontage = LoadObject<UAnimMontage>(
			nullptr,
			TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_SitChair.AM_C_Interact_SitChair")))
		{
			const USkeleton* MontageSkel = SitChairMontage->GetSkeleton();
			const bool bMontageCompat = IsValid(MontageSkel)
				&& ((MontageSkel == TargetSkeleton) || (IsValid(MeshAsset) && MontageSkel->IsCompatibleMesh(MeshAsset)));
			if (bMontageCompat)
			{
				if (AnimInst->Montage_IsPlaying(SitChairMontage)) return;
				// NPC / 已就座兜底同步：若尚未播 SitChair，直接平滑混入 SitLoop（GASP 统一端坐循环，零瞬移跳帧）
				const bool bHasSitLoop = SitChairMontage->IsValidSectionName(TEXT("SitLoop"));
				FAlphaBlendArgs BlendArgs(0.35f);
				BlendArgs.BlendOption = EAlphaBlendOption::CubicInOut;
				const float PlayLen = bHasSitLoop
					? AnimInst->Montage_PlayWithBlendIn(SitChairMontage, BlendArgs, 1.0f)
					: AnimInst->Montage_Play(SitChairMontage);
				if (PlayLen > 0.0f)
				{
					if (bHasSitLoop) AnimInst->Montage_JumpToSection(TEXT("SitLoop"), SitChairMontage);
					return;
				}
			}
		}
	}

	// GASP 玩家与 Polyart NPC 动画蓝图均已在 IK / Control Rig 之后配置 FullBody 槽位，可干净接管全身坐姿不受脚部 IK 拉直
	const FName SitSlotName = (IsValid(TargetSkeleton) && TargetSkeleton->ContainsSlotName(TEXT("FullBody")))
		? FName(TEXT("FullBody"))
		: FName(TEXT("DefaultSlot"));

	const int32 PathCount = UE_ARRAY_COUNT(OakhavenCardTableInternal::GSitAnimFallbackPaths);
	// 席位间自然错开坐姿（Seat 0/2 优先微前倾打牌坐姿 AS_Sit_02，Seat 1 优先放松椅坐 AS_Sit_01）
	const int32 PreferredStart = (SeatIndex == 1 && PathCount >= 2) ? 1 : 0;

	for (int32 Offset = 0; Offset < PathCount; ++Offset)
	{
		const int32 Idx = (PreferredStart + Offset) % PathCount;
		UAnimSequence* SitSeq = LoadObject<UAnimSequence>(nullptr, OakhavenCardTableInternal::GSitAnimFallbackPaths[Idx]);
		if (!IsValid(SitSeq)) continue;

		const USkeleton* AnimSkeleton = SitSeq->GetSkeleton();
		if (!IsValid(AnimSkeleton)) continue;
		const bool bCompatible = (AnimSkeleton == TargetSkeleton)
			|| (IsValid(MeshAsset) && AnimSkeleton->IsCompatibleMesh(MeshAsset));
		if (!bCompatible) continue;

		if (UAnimInstance* AnimInst = SkelMesh->GetAnimInstance())
		{
			UAnimMontage* ActiveMontage = nullptr;
			if (AnimInst->IsPlayingSlotAnimation(SitSeq, SitSlotName, ActiveMontage)) return;

			if (IsValid(AnimInst->PlaySlotAnimationAsDynamicMontage(SitSeq, SitSlotName, 0.28f, 0.25f, 1.0f, 9999)))
			{
				return;
			}
		}

		// 兜底：若目标角色无 AnimInstance 或动态 Montage 返回空，直接以 SingleNode 循环播放坐姿序列确保绝不站立
		SkelMesh->PlayAnimation(SitSeq, true);
		return;
	}
}

void AC_CardGameTableActor::RefreshPromptsAndStatusText()
{
	if (IsValid(TableStatusText)) TableStatusText->SetVisibility(false);
	if (IsValid(StandInteractionBox)) StandInteractionBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	if (IsValid(PrimaryInteractable))
	{
		const int32 OccupiedCount = GetOccupiedSeatCount();
		FText Display;
		FText Tooltip;
		if (OccupiedCount >= MaxSeats && !bLocalPlayerSeatedHere)
		{
			Display = LOCTEXT("CardTableFullPrompt", "牌桌已坐满（3/3）");
			Tooltip = LOCTEXT("CardTableFullTip", "三把木椅均已有人入座");
		}
		else if (OccupiedCount >= 2)
		{
			Display = LOCTEXT("CardSit3ReadyPrompt", "坐下牌桌（21点 / 斗地主）");
			Tooltip = LOCTEXT("CardSit3ReadyTip", "已有两位牌友入座，坐下凑齐 3 人可玩斗地主或自由挑选对手玩 21 点");
		}
		else if (bReplicatedHasOpponent)
		{
			Display = FText::Format(LOCTEXT("CardSitWithOpponent", "坐下与 {0} 玩牌（21点）"), FText::FromString(ReplicatedOpponentName));
			Tooltip = FText::Format(LOCTEXT("CardSitReadyTip", "坐下即可押注 21 点（底注 {0} 金），凑齐 3 人可解锁斗地主"), FText::AsNumber(MinBet));
		}
		else
		{
			Display = LOCTEXT("CardSitWaitPrompt", "坐下牌桌（21点 / 斗地主）");
			Tooltip = LOCTEXT("CardSitWaitTip", "2 人入座解锁 21 点，3 人入座同时解锁斗地主与 21 点自由选对手");
		}

		if (HasAuthority())
		{
			PrimaryInteractable->SetDisplayText(Display);
			PrimaryInteractable->SetTooltipText(Tooltip);
		}
		else
		{
			PrimaryInteractable->InteractableData.DisplayText = Display;
			PrimaryInteractable->InteractableData.TooltipText = Tooltip;
		}
	}
}

FString AC_CardGameTableActor::ResolveFabCardFaceTexturePath(const FMGC_PlayingCard& Card)
{
	if (Card.Rank == EMGC_CardRank::SmallJoker)
	{
		return TEXT("/Game/0_Cooker/OakhavenTown/Textures/T_Oakhaven_SmallJoker.T_Oakhaven_SmallJoker");
	}
	if (Card.Rank == EMGC_CardRank::BigJoker)
	{
		return TEXT("/Game/0_Cooker/OakhavenTown/Textures/T_Oakhaven_BigJoker.T_Oakhaven_BigJoker");
	}

	const TCHAR* SuitStr = TEXT("Spades");
	switch (Card.Suit)
	{
	case EMGC_CardSuit::Clubs:    SuitStr = TEXT("Clubs"); break;
	case EMGC_CardSuit::Diamonds: SuitStr = TEXT("Diamonds"); break;
	case EMGC_CardSuit::Hearts:   SuitStr = TEXT("Hearts"); break;
	case EMGC_CardSuit::Spades:
	default:                      SuitStr = TEXT("Spades"); break;
	}

	const TCHAR* RankStr = TEXT("A");
	switch (Card.Rank)
	{
	case EMGC_CardRank::Ace:   RankStr = TEXT("A"); break;
	case EMGC_CardRank::Two:   RankStr = TEXT("2"); break;
	case EMGC_CardRank::Three: RankStr = TEXT("3"); break;
	case EMGC_CardRank::Four:  RankStr = TEXT("4"); break;
	case EMGC_CardRank::Five:  RankStr = TEXT("5"); break;
	case EMGC_CardRank::Six:   RankStr = TEXT("6"); break;
	case EMGC_CardRank::Seven: RankStr = TEXT("7"); break;
	case EMGC_CardRank::Eight: RankStr = TEXT("8"); break;
	case EMGC_CardRank::Nine:  RankStr = TEXT("9"); break;
	case EMGC_CardRank::Ten:   RankStr = TEXT("10"); break;
	case EMGC_CardRank::Jack:  RankStr = TEXT("J"); break;
	case EMGC_CardRank::Queen: RankStr = TEXT("Q"); break;
	case EMGC_CardRank::King:  RankStr = TEXT("K"); break;
	default:                   RankStr = TEXT("A"); break;
	}

	const FString AssetName = FString::Printf(TEXT("T_2ColorCards_Deck1_LowRes_%s%s_Diffuse"), SuitStr, RankStr);
	return FString::Printf(TEXT("/Game/CardDeck/2ColorCards/242X348/Deck1/%s.%s"), *AssetName, *AssetName);
}

FString AC_CardGameTableActor::ResolveFabCardBackTexturePath()
{
	return TEXT("/Game/CardDeck/Decks/242X348/T_BackRedGold_LowRes_Diffuse.T_BackRedGold_LowRes_Diffuse");
}

#if !UE_BUILD_SHIPPING
// 开发验收辅助指令：将下一位空闲城镇居民入座当前牌桌空椅（调用一次凑 2 人玩 21 点，调用两次凑齐 3 人玩斗地主与 21 点自由选对手）
static FAutoConsoleCommandWithWorldAndArgs GOakhavenCardTableSeatNearbyNPCCmd(
	TEXT("Oakhaven.CardTable.SeatNearbyNPC"),
	TEXT("Dev verification helper: seats the next available town NPC into an empty chair at the player's seated (or nearest) card table."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		UWorld* TargetWorld = World;
		if (GEngine)
		{
			for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
			{
				if (Ctx.WorldType == EWorldType::PIE && IsValid(Ctx.World()))
				{
					TargetWorld = Ctx.World();
					break;
				}
			}
		}
		if (!IsValid(TargetWorld)) return;

		APlayerController* FirstPC = TargetWorld->GetFirstPlayerController();
		APawn* PlayerPawn = IsValid(FirstPC) ? FirstPC->GetPawn() : nullptr;

		AC_CardGameTableActor* TargetTable = nullptr;
		float BestTableDistSq = FLT_MAX;
		for (TActorIterator<AC_CardGameTableActor> It(TargetWorld); It; ++It)
		{
			AC_CardGameTableActor* Table = *It;
			if (!IsValid(Table) || !Table->HasAuthority()) continue;
			if (IsValid(FirstPC) && Table->GetSeatIndexForActor(FirstPC) != INDEX_NONE)
			{
				TargetTable = Table;
				break;
			}
			const float DistSq = IsValid(PlayerPawn)
				? FVector::DistSquared(Table->GetActorLocation(), PlayerPawn->GetActorLocation())
				: 0.0f;
			if (DistSq < BestTableDistSq)
			{
				BestTableDistSq = DistSq;
				TargetTable = Table;
			}
		}

		if (!IsValid(TargetTable))
		{
			UE_LOG(LogOakhavenTown, Warning, TEXT("[CardTableCmd] No authoritative AC_CardGameTableActor found."));
			return;
		}
		if (TargetTable->GetOccupiedSeatCount() >= AC_CardGameTableActor::MaxSeats)
		{
			UE_LOG(LogOakhavenTown, Display, TEXT("[CardTableCmd] Table %s already has all 3 seats occupied."), *TargetTable->GetName());
			return;
		}

		AActor* BestNPC = nullptr;
		float BestNPCDistSq = FLT_MAX;
		bool bBestHasEGA = false;
		for (TActorIterator<ACharacter> It(TargetWorld); It; ++It)
		{
			ACharacter* Char = *It;
			if (!IsValid(Char) || Char == PlayerPawn || Char->IsPlayerControlled()) continue;
			if (TargetTable->GetSeatIndexForActor(Char) != INDEX_NONE) continue;
			const bool bHasEGA = (Char->FindComponentByClass<UEGA_AgentComponent>() != nullptr);
			const float DistSq = FVector::DistSquared(Char->GetActorLocation(), TargetTable->GetActorLocation());
			if ((bHasEGA && !bBestHasEGA) || (bHasEGA == bBestHasEGA && DistSq < BestNPCDistSq))
			{
				BestNPC = Char;
				BestNPCDistSq = DistSq;
				bBestHasEGA = bHasEGA;
			}
		}

		if (!IsValid(BestNPC))
		{
			const bool bSecondNpc = (TargetTable->GetOccupiedSeatCount() >= 2);
			const TCHAR* BPPath = bSecondNpc
				? TEXT("/Game/0_Cooker/OakhavenTown/Actors/NPC/BP_CB_EGATownNPC_Female.BP_CB_EGATownNPC_Female_C")
				: TEXT("/Game/0_Cooker/OakhavenTown/Actors/NPC/BP_CB_EGATownNPC_Male.BP_CB_EGATownNPC_Male_C");
			if (UClass* NPCClass = LoadClass<ACharacter>(nullptr, BPPath))
			{
				FActorSpawnParameters SpawnParams;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				BestNPC = TargetWorld->SpawnActor<ACharacter>(NPCClass, TargetTable->GetStationWorkTransform(), SpawnParams);
				if (ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(BestNPC))
				{
					TownNPC->DisplayTitle = FText::FromString(bSecondNpc ? TEXT("酒馆常客 · 玛拉") : TEXT("酒馆牌友 · 汤姆"));
				}
			}
		}

		if (!IsValid(BestNPC))
		{
			UE_LOG(LogOakhavenTown, Warning, TEXT("[CardTableCmd] Failed to find or spawn town NPC."));
			return;
		}

		if (APawn* NPCPawn = Cast<APawn>(BestNPC))
		{
			if (AController* NPCCtrl = NPCPawn->GetController()) NPCCtrl->StopMovement();
		}

		const bool bSeated = TargetTable->OccupyStation(BestNPC);
		UE_LOG(LogOakhavenTown, Display, TEXT("[CardTableCmd] OccupyStation(%s -> %s) = %s (Occupied=%d/3, CanBJ=%d, CanDDZ=%d)"),
			*BestNPC->GetName(),
			*TargetTable->GetName(),
			bSeated ? TEXT("OK") : TEXT("FAILED"),
			TargetTable->GetOccupiedSeatCount(),
			TargetTable->CanPlayBlackjack() ? 1 : 0,
			TargetTable->CanPlayDouDiZhu() ? 1 : 0);
	}));
#endif

#undef LOCTEXT_NAMESPACE
