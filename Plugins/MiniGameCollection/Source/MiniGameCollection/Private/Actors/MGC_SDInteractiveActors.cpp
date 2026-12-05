// Copyright @Cooker Dev

#include "Actors/MGC_SDInteractiveActors.h"
#include "Settings/MGC_MinigameSettings.h"

#include "Actors/MGC_SDGameState.h"
#include "Actors/MGC_SDPlayerState.h"
#include "Components/ActorComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UnrealType.h"

namespace
{
	void SDSetupInteractableMesh(UStaticMeshComponent* Mesh, TEnumAsByte<ECollisionChannel>& InOutChannel)
	{
		if (InOutChannel == ECC_Visibility) InOutChannel = UMGC_MinigameSettings::ResolveInteractableTraceChannel();
		if (!Mesh) return;
		Mesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		Mesh->SetCollisionResponseToChannel(InOutChannel, ECR_Block);
	}

	int32 SDResolveInteractorSeat(UActorComponent* Interactor)
	{
		const APawn* Pawn = Interactor ? Cast<APawn>(Interactor->GetOwner()) : nullptr;
		const AController* Controller = Pawn ? Pawn->GetController() : nullptr;
		const AMGC_SDPlayerState* PS = Controller ? Cast<AMGC_SDPlayerState>(Controller->PlayerState) : nullptr;
		return (PS && PS->IsSeated()) ? PS->SeatIndex : INDEX_NONE;
	}

	void SDApplyTintColor(UStaticMeshComponent* Mesh, const FLinearColor& Color)
	{
		if (Mesh && Mesh->GetStaticMesh())
		{
			if (UMaterialInstanceDynamic* Mid = Mesh->CreateAndSetMaterialInstanceDynamic(0))
			{
				Mid->SetVectorParameterValue(TEXT("Color"), Color);
			}
		}
	}

	int32 SDCountEligibleVoters(const AMGC_SDGameState* GS)
	{
		int32 Count = 0;
		if (!GS) return Count;
		for (APlayerState* PS : GS->PlayerArray)
		{
			const AMGC_SDPlayerState* SDPS = Cast<AMGC_SDPlayerState>(PS);
			if (SDPS && SDPS->IsSeated() && !SDPS->bGhost && !SDPS->bDisconnected) ++Count;
		}
		return Count;
	}
}

// ---------------- AMGC_SDTaskStation ----------------

AMGC_SDTaskStation::AMGC_SDTaskStation()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));

	StationMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StationMesh"));
	SetRootComponent(StationMesh);
	SDSetupInteractableMesh(StationMesh, InteractionTraceChannel);
	if (CubeMesh.Succeeded()) StationMesh->SetStaticMesh(CubeMesh.Object);
	StationMesh->SetWorldScale3D(FVector(1.2f));

	TaskLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TaskLabel"));
	TaskLabel->SetupAttachment(StationMesh);
	TaskLabel->SetRelativeLocation(FVector(0.f, 0.f, 110.f));
	TaskLabel->SetHorizontalAlignment(EHTA_Center);
	TaskLabel->SetTextRenderColor(FColor::White);
	TaskLabel->SetWorldSize(24.f);

	UClass* InteractableClass = UMGC_MinigameSettings::ResolveEIInteractableClass();
	Interaction = Cast<USceneComponent>(
		CreateDefaultSubobject(
			TEXT("Interaction"),
			USceneComponent::StaticClass(),
			InteractableClass ? InteractableClass : USceneComponent::StaticClass(),
			/*bIsRequired=*/true,
			/*bIsTransient=*/false));
	if (Interaction)
	{
		Interaction->SetupAttachment(StationMesh);
		Interaction->SetRelativeLocation(FVector(0.f, 0.f, 150.f));
		UMGC_MinigameSettings::ConfigureEIInteractable(Interaction, FText::FromString(TEXT("长按完成任务")), /*EIT_Hold*/ 1, HoldSeconds);
	}
}

void AMGC_SDTaskStation::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	UMGC_MinigameSettings::UpgradeEIInteractableIfNeeded(this, Interaction, StationMesh, FVector(0.f, 0.f, 150.f), FText::FromString(TEXT("长按完成任务")), /*EIT_Hold*/ 1, HoldSeconds);
}

void AMGC_SDTaskStation::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMGC_SDTaskStation, TaskId);
	DOREPLIFETIME(AMGC_SDTaskStation, HoldSeconds);
}

void AMGC_SDTaskStation::BeginPlay()
{
	Super::BeginPlay();
	UMGC_MinigameSettings::BindEIOnInteractDelegate(this, Interaction, TEXT("HandleInteract"));
	RefreshLabelText();
}

void AMGC_SDTaskStation::SetTaskId(int32 InTaskId)
{
	TaskId = InTaskId;
	OnRep_TaskInfo();
}

void AMGC_SDTaskStation::OnRep_TaskInfo()
{
	RefreshLabelText();
	if (Interaction)
	{
		if (UFunction* DurFunc = Interaction->FindFunction(TEXT("SetInteractionDuration")))
		{
			struct FDurParms { float NewDuration; };
			FDurParms Parms{ HoldSeconds };
			Interaction->ProcessEvent(DurFunc, &Parms);
		}
	}
}

void AMGC_SDTaskStation::RefreshLabelText()
{
	if (TaskLabel) TaskLabel->SetText(FText::FromString(FString::Printf(TEXT("TASK #%d"), TaskId)));
}

void AMGC_SDTaskStation::HandleInteract(UActorComponent* Interactor, USceneComponent*, bool bIsLocal)
{
	if (bIsLocal || !HasAuthority()) return;
	const int32 SeatIndex = SDResolveInteractorSeat(Interactor);
	if (SeatIndex == INDEX_NONE) return;
	OnStationCompleted.Broadcast(this, SeatIndex);
}

// ---------------- AMGC_SDCorpseActor ----------------

AMGC_SDCorpseActor::AMGC_SDCorpseActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));

	CorpseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CorpseMesh"));
	SetRootComponent(CorpseMesh);
	SDSetupInteractableMesh(CorpseMesh, InteractionTraceChannel);
	if (CylinderMesh.Succeeded()) CorpseMesh->SetStaticMesh(CylinderMesh.Object);
	CorpseMesh->SetWorldScale3D(FVector(0.9f, 0.9f, 0.4f));
	CorpseMesh->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));

	UClass* InteractableClass = UMGC_MinigameSettings::ResolveEIInteractableClass();
	Interaction = Cast<USceneComponent>(
		CreateDefaultSubobject(
			TEXT("Interaction"),
			USceneComponent::StaticClass(),
			InteractableClass ? InteractableClass : USceneComponent::StaticClass(),
			/*bIsRequired=*/true,
			/*bIsTransient=*/false));
	if (Interaction)
	{
		Interaction->SetupAttachment(CorpseMesh);
		Interaction->SetRelativeLocation(FVector(0.f, 0.f, 100.f));
		UMGC_MinigameSettings::ConfigureEIInteractable(Interaction, FText::FromString(TEXT("报告尸体")), /*EIT_Press*/ 0, 0.f);
	}
}

void AMGC_SDCorpseActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	UMGC_MinigameSettings::UpgradeEIInteractableIfNeeded(this, Interaction, CorpseMesh, FVector(0.f, 0.f, 100.f), FText::FromString(TEXT("报告尸体")), /*EIT_Press*/ 0, 0.f);
}

void AMGC_SDCorpseActor::BeginPlay()
{
	Super::BeginPlay();
	UMGC_MinigameSettings::BindEIOnInteractDelegate(this, Interaction, TEXT("HandleInteract"));
	SDApplyTintColor(CorpseMesh, FLinearColor(0.55f, 0.1f, 0.08f));
}

void AMGC_SDCorpseActor::HandleInteract(UActorComponent* Interactor, USceneComponent*, bool bIsLocal)
{
	if (bIsLocal || !HasAuthority()) return;
	const int32 ReporterSeat = SDResolveInteractorSeat(Interactor);
	if (ReporterSeat == INDEX_NONE) return;
	OnCorpseReported.Broadcast(ReporterSeat, VictimSeat);
}

// ---------------- AMGC_SDEmergencyButton ----------------

AMGC_SDEmergencyButton::AMGC_SDEmergencyButton()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));

	BaseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BaseMesh"));
	SetRootComponent(BaseMesh);
	SDSetupInteractableMesh(BaseMesh, InteractionTraceChannel);
	if (CylinderMesh.Succeeded()) BaseMesh->SetStaticMesh(CylinderMesh.Object);
	BaseMesh->SetWorldScale3D(FVector(1.2f, 1.2f, 0.25f));

	ButtonMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ButtonMesh"));
	ButtonMesh->SetupAttachment(BaseMesh);
	if (CylinderMesh.Succeeded()) ButtonMesh->SetStaticMesh(CylinderMesh.Object);
	ButtonMesh->SetRelativeLocation(FVector(0.f, 0.f, 35.f));
	ButtonMesh->SetRelativeScale3D(FVector(0.4f, 0.4f, 0.3f));
	ButtonMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	StatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StatusText"));
	StatusText->SetupAttachment(BaseMesh);
	StatusText->SetRelativeLocation(FVector(0.f, 0.f, 220.f));
	StatusText->SetHorizontalAlignment(EHTA_Center);
	StatusText->SetVerticalAlignment(EVRTA_TextCenter);
	StatusText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	StatusText->SetTextRenderColor(FColor::White);
	StatusText->SetWorldSize(26.f);

	UClass* InteractableClass = UMGC_MinigameSettings::ResolveEIInteractableClass();
	Interaction = Cast<USceneComponent>(
		CreateDefaultSubobject(
			TEXT("Interaction"),
			USceneComponent::StaticClass(),
			InteractableClass ? InteractableClass : USceneComponent::StaticClass(),
			/*bIsRequired=*/true,
			/*bIsTransient=*/false));
	if (Interaction)
	{
		Interaction->SetupAttachment(BaseMesh);
		Interaction->SetRelativeLocation(FVector(0.f, 0.f, 120.f));
		UMGC_MinigameSettings::ConfigureEIInteractable(Interaction, FText::FromString(TEXT("召开紧急会议")), /*EIT_Press*/ 0, 0.f);
	}
}

void AMGC_SDEmergencyButton::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	UMGC_MinigameSettings::UpgradeEIInteractableIfNeeded(this, Interaction, BaseMesh, FVector(0.f, 0.f, 120.f), FText::FromString(TEXT("召开紧急会议")), /*EIT_Press*/ 0, 0.f);
}

void AMGC_SDEmergencyButton::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	EnsureStatusDelegatesBound();
}

void AMGC_SDEmergencyButton::BeginPlay()
{
	Super::BeginPlay();
	UMGC_MinigameSettings::BindEIOnInteractDelegate(this, Interaction, TEXT("HandleInteract"));
	SDApplyTintColor(ButtonMesh, FLinearColor(0.85f, 0.12f, 0.1f));
	EnsureStatusDelegatesBound();
}

void AMGC_SDEmergencyButton::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bStatusDelegatesBound)
	{
		if (const UWorld* World = GetWorld())
		{
			if (AMGC_SDGameState* GS = World->GetGameState<AMGC_SDGameState>())
			{
				GS->OnSDPhaseChangedDyn.RemoveAll(this);
				GS->OnTaskProgressChangedDyn.RemoveAll(this);
				GS->OnVotesCastChangedDyn.RemoveAll(this);
			}
		}
		bStatusDelegatesBound = false;
	}
	Super::EndPlay(EndPlayReason);
}

void AMGC_SDEmergencyButton::HandleInteract(UActorComponent* Interactor, USceneComponent*, bool bIsLocal)
{
	if (bIsLocal || !HasAuthority()) return;
	const int32 SeatIndex = SDResolveInteractorSeat(Interactor);
	if (SeatIndex == INDEX_NONE) return;
	OnEmergencyButtonPressed.Broadcast(SeatIndex);
}

void AMGC_SDEmergencyButton::EnsureStatusDelegatesBound()
{
	if (bStatusDelegatesBound) return;
	UWorld* World = GetWorld();
	AMGC_SDGameState* GS = World ? World->GetGameState<AMGC_SDGameState>() : nullptr;
	if (!GS) return;
	GS->OnSDPhaseChangedDyn.AddUniqueDynamic(this, &AMGC_SDEmergencyButton::HandleStatusPhaseChanged);
	GS->OnTaskProgressChangedDyn.AddUniqueDynamic(this, &AMGC_SDEmergencyButton::HandleStatusTaskProgressChanged);
	GS->OnVotesCastChangedDyn.AddUniqueDynamic(this, &AMGC_SDEmergencyButton::HandleStatusVotesCastChanged);
	bStatusDelegatesBound = true;
	SetActorTickEnabled(false);
	RefreshStatusText();
}

void AMGC_SDEmergencyButton::HandleStatusPhaseChanged(EMGC_SDPhase /*NewPhase*/)
{
	RefreshStatusText();
}

void AMGC_SDEmergencyButton::HandleStatusTaskProgressChanged(int32 /*Progress*/, int32 /*Total*/)
{
	RefreshStatusText();
}

void AMGC_SDEmergencyButton::HandleStatusVotesCastChanged(int32 /*VotesCast*/)
{
	RefreshStatusText();
}

void AMGC_SDEmergencyButton::RefreshStatusText()
{
	if (!StatusText) return;
	const UWorld* World = GetWorld();
	const AMGC_SDGameState* GS = World ? World->GetGameState<AMGC_SDGameState>() : nullptr;
	if (!GS) return;

	FString Text = FString::Printf(TEXT("TASKS %d/%d"), GS->GetTaskProgress(), GS->GetTaskTotal());
	if (GS->GetSDPhase() == EMGC_SDPhase::Voting)
	{
		Text += FString::Printf(TEXT("\nVOTE 1-8 / P=SKIP (%d/%d VOTED)"),
			GS->GetVotesCast(), SDCountEligibleVoters(GS));
	}
	StatusText->SetText(FText::FromString(Text));
}

// ---------------- AMGC_SDReactorStation ----------------

AMGC_SDReactorStation::AMGC_SDReactorStation()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));

	ReactorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ReactorMesh"));
	SetRootComponent(ReactorMesh);
	SDSetupInteractableMesh(ReactorMesh, InteractionTraceChannel);
	if (CubeMesh.Succeeded()) ReactorMesh->SetStaticMesh(CubeMesh.Object);
	ReactorMesh->SetWorldScale3D(FVector(1.5f));

	UClass* InteractableClass = UMGC_MinigameSettings::ResolveEIInteractableClass();
	Interaction = Cast<USceneComponent>(
		CreateDefaultSubobject(
			TEXT("Interaction"),
			USceneComponent::StaticClass(),
			InteractableClass ? InteractableClass : USceneComponent::StaticClass(),
			/*bIsRequired=*/true,
			/*bIsTransient=*/false));
	if (Interaction)
	{
		Interaction->SetupAttachment(ReactorMesh);
		Interaction->SetRelativeLocation(FVector(0.f, 0.f, 170.f));
		UMGC_MinigameSettings::ConfigureEIInteractable(Interaction, FText::FromString(TEXT("长按修复反应堆")), /*EIT_Hold*/ 1, 2.5f);
	}
}

void AMGC_SDReactorStation::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	UMGC_MinigameSettings::UpgradeEIInteractableIfNeeded(this, Interaction, ReactorMesh, FVector(0.f, 0.f, 170.f), FText::FromString(TEXT("长按修复反应堆")), /*EIT_Hold*/ 1, 2.5f);
}

void AMGC_SDReactorStation::BeginPlay()
{
	Super::BeginPlay();
	UMGC_MinigameSettings::BindEIOnInteractDelegate(this, Interaction, TEXT("HandleInteract"));
	SDApplyTintColor(ReactorMesh, FLinearColor(0.45f, 0.05f, 0.05f));
}

void AMGC_SDReactorStation::HandleInteract(UActorComponent* Interactor, USceneComponent*, bool bIsLocal)
{
	if (bIsLocal || !HasAuthority()) return;
	const int32 SeatIndex = SDResolveInteractorSeat(Interactor);
	if (SeatIndex == INDEX_NONE) return;
	OnReactorFixAttempted.Broadcast(SeatIndex);
}
