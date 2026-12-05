// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "Actors/CGAS_ShowcaseZoneRigs.h"
#include "Net/UnrealNetwork.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

#include "Actors/SGAS_NPCPawn.h"
#include "Components/SGAS_NPCComponent.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Actors/CGAS_ShowcaseLevelArchitect.h"
#include "Utils/CGAS_ShowcaseFontUtils.h"
#include "Framework/CGAS_ShowcasePlayerController.h"

// ============================================================================
// ACGAS_ShowcaseTeleporter (快速传送门)
// ============================================================================
ACGAS_ShowcaseTeleporter::ACGAS_ShowcaseTeleporter()
{
	PrimaryActorTick.bCanEverTick = false;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMeshObj(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* CylinderMesh = CylinderMeshObj.Succeeded() ? CylinderMeshObj.Object : nullptr;

	PadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PadMesh"));
	PadMesh->SetupAttachment(RootScene);
	if (CylinderMesh) PadMesh->SetStaticMesh(CylinderMesh);
	PadMesh->SetRelativeScale3D(FVector(1.4f, 1.4f, 0.05f));
	PadMesh->SetRelativeLocation(FVector(0.f, 0.f, 2.5f));
	PadMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PadMesh->SetCollisionResponseToAllChannels(ECR_Block);

	PillarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PillarMesh"));
	PillarMesh->SetupAttachment(RootScene);
	if (CylinderMesh) PillarMesh->SetStaticMesh(CylinderMesh);
	PillarMesh->SetRelativeScale3D(FVector(0.15f, 0.15f, 1.2f));
	PillarMesh->SetRelativeLocation(FVector(70.f, 0.f, 60.f));
	PillarMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);

	LabelTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("LabelTextComp"));
	LabelTextComp->SetupAttachment(RootScene);
	LabelTextComp->SetRelativeLocation(FVector(70.f, 0.f, 135.f));
	LabelTextComp->SetRelativeRotation(FRotator::ZeroRotator);
	LabelTextComp->SetHorizontalAlignment(EHTA_Center);
	LabelTextComp->SetWorldSize(22.f);
	LabelTextComp->SetTextRenderColor(FColor::Cyan);

	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	TriggerBox->SetupAttachment(RootScene);
	TriggerBox->SetBoxExtent(FVector(70.f, 70.f, 100.f));
	TriggerBox->SetRelativeLocation(FVector(0.f, 0.f, 100.f));
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	GateLabel = FText::FromString(TEXT("传送门"));
}

void ACGAS_ShowcaseTeleporter::SetGateLabel(const FText& InLabel)
{
	GateLabel = InLabel;
	if (!LabelTextComp) return;
	LabelTextComp->SetText(GateLabel);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(LabelTextComp, 28.f, EHTA_Center, EVRTA_TextCenter);
}

void ACGAS_ShowcaseTeleporter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (LabelTextComp && !GateLabel.IsEmpty()) LabelTextComp->SetText(GateLabel);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(LabelTextComp, 28.f, EHTA_Center, EVRTA_TextCenter);
}

void ACGAS_ShowcaseTeleporter::BeginPlay()
{
	Super::BeginPlay();
	if (LabelTextComp && !GateLabel.IsEmpty()) LabelTextComp->SetText(GateLabel);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(LabelTextComp, 28.f, EHTA_Center, EVRTA_TextCenter);
	if (TriggerBox) TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &ACGAS_ShowcaseTeleporter::OnOverlapBegin);
}

void ACGAS_ShowcaseTeleporter::OnOverlapBegin(
	UPrimitiveComponent* OverlappedComp, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (!HasAuthority()) return;
	if (!OtherActor || OtherActor == this) return;
	if (APawn* Pawn = Cast<APawn>(OtherActor))
	{
		if (Pawn->IsPlayerControlled()) TeleportActor(Pawn);
	}
}

void ACGAS_ShowcaseTeleporter::TeleportActor(AActor* ActorToTeleport)
{
	if (!HasAuthority()) return;
	if (!ActorToTeleport) return;

	if (APawn* Pawn = Cast<APawn>(ActorToTeleport))
	{
		if (ACGAS_ShowcasePlayerController* ShowcasePC = Cast<ACGAS_ShowcasePlayerController>(Pawn->GetController()))
		{
			ShowcasePC->TeleportToZone(static_cast<int32>(TargetZone));
			return;
		}
	}

	if (DestinationLocation.IsNearlyZero()) return;

	ActorToTeleport->TeleportTo(DestinationLocation + FVector(0.f, 0.f, 90.f), DestinationRotation);
	if (APawn* Pawn = Cast<APawn>(ActorToTeleport))
	{
		if (APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
		{
			PC->SetControlRotation(DestinationRotation);
		}
	}
}

// ============================================================================
// ACGAS_ShowcaseTelemetryWall (3D 遥测展示墙)
// ============================================================================
ACGAS_ShowcaseTelemetryWall::ACGAS_ShowcaseTelemetryWall()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMeshObj(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* CubeMesh = CubeMeshObj.Succeeded() ? CubeMeshObj.Object : nullptr;

	WallBackboard = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WallBackboard"));
	WallBackboard->SetupAttachment(RootScene);
	if (CubeMesh) WallBackboard->SetStaticMesh(CubeMesh);
	WallBackboard->SetRelativeScale3D(FVector(0.08f, 8.5f, 4.6f));
	WallBackboard->SetRelativeLocation(FVector(0.f, 0.f, 230.f));
	WallBackboard->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	WallBackboard->SetCollisionResponseToAllChannels(ECR_Block);

	TitleComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleComp"));
	TitleComp->SetupAttachment(RootScene);
	TitleComp->SetRelativeLocation(FVector(8.f, 0.f, 420.f));
	TitleComp->SetRelativeRotation(FRotator::ZeroRotator);
	TitleComp->SetHorizontalAlignment(EHTA_Center);
	TitleComp->SetWorldSize(32.f);
	TitleComp->SetTextRenderColor(FColor::Yellow);

	ContentComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ContentComp"));
	ContentComp->SetupAttachment(RootScene);
	ContentComp->SetRelativeLocation(FVector(8.f, 0.f, 385.f));
	ContentComp->SetRelativeRotation(FRotator::ZeroRotator);
	ContentComp->SetHorizontalAlignment(EHTA_Left);
	ContentComp->SetWorldSize(16.f);
	ContentComp->SetTextRenderColor(FColor::White);

	WallTitle = FText::FromString(TEXT("全局遥测数据看板"));
}

void ACGAS_ShowcaseTelemetryWall::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ACGAS_ShowcaseTelemetryWall, WallTitle);
	DOREPLIFETIME(ACGAS_ShowcaseTelemetryWall, ReplicatedWallContent);
	DOREPLIFETIME(ACGAS_ShowcaseTelemetryWall, ReplicatedWallColor);
}

void ACGAS_ShowcaseTelemetryWall::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	TitleComp->SetRelativeLocation(FVector(8.f, 0.f, 420.f));
	ContentComp->SetRelativeLocation(FVector(8.f, 0.f, 385.f));
	if (!WallTitle.IsEmpty()) ApplyWallTitleVisual();
	if (!ReplicatedWallContent.IsEmpty() || (ContentComp && !ContentComp->Text.IsEmpty())) ApplyWallContentVisual();
}

void ACGAS_ShowcaseTelemetryWall::BeginPlay()
{
	Super::BeginPlay();
	TitleComp->SetRelativeLocation(FVector(8.f, 0.f, 420.f));
	ContentComp->SetRelativeLocation(FVector(8.f, 0.f, 385.f));
	if (!WallTitle.IsEmpty()) ApplyWallTitleVisual();
	if (!ReplicatedWallContent.IsEmpty() || (ContentComp && !ContentComp->Text.IsEmpty())) ApplyWallContentVisual();
}

void ACGAS_ShowcaseTelemetryWall::OnRep_WallTitle()
{
	ApplyWallTitleVisual();
}

void ACGAS_ShowcaseTelemetryWall::OnRep_WallContent()
{
	ApplyWallContentVisual();
}

void ACGAS_ShowcaseTelemetryWall::ApplyWallTitleVisual()
{
	if (!TitleComp) return;
	TitleComp->SetText(WallTitle);
	if (!bTitleWidgetInitialized)
	{
		FCGAS_ShowcaseFontUtils::ApplyChineseFont(TitleComp, 32.f, EHTA_Center, EVRTA_TextCenter);
		bTitleWidgetInitialized = true;
	}
}

void ACGAS_ShowcaseTelemetryWall::ApplyWallContentVisual()
{
	if (!ContentComp) return;
	if (!ReplicatedWallContent.IsEmpty())
	{
		ContentComp->SetText(FText::FromString(ReplicatedWallContent));
	}
	ContentComp->SetTextRenderColor(ReplicatedWallColor.ToFColor(true));
	if (!bContentWidgetInitialized)
	{
		FCGAS_ShowcaseFontUtils::ApplyChineseFont(ContentComp, 16.f, EHTA_Left, EVRTA_TextTop);
		bContentWidgetInitialized = true;
	}
}

void ACGAS_ShowcaseTelemetryWall::SetWallTitle(const FText& InTitle)
{
	if (!HasAuthority()) return;
	WallTitle = InTitle;
	ApplyWallTitleVisual();
}

void ACGAS_ShowcaseTelemetryWall::SetWallContent(const FString& InText, FLinearColor Color)
{
	if (!HasAuthority()) return;
	ReplicatedWallContent = InText;
	ReplicatedWallColor = Color;
	ApplyWallContentVisual();
}

// ============================================================================
// ACGAS_ShowcaseBlockerWall (Zone 3 防作弊阻挡墙)
// ============================================================================
ACGAS_ShowcaseBlockerWall::ACGAS_ShowcaseBlockerWall()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMeshObj(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* CubeMesh = CubeMeshObj.Succeeded() ? CubeMeshObj.Object : nullptr;

	WallMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WallMesh"));
	WallMesh->SetupAttachment(RootScene);
	if (CubeMesh) WallMesh->SetStaticMesh(CubeMesh);
	WallMesh->SetRelativeScale3D(FVector(0.4f, 4.0f, 2.8f));
	WallMesh->SetRelativeLocation(FVector(0.f, 0.f, 140.f));
	WallMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	WallMesh->SetCollisionResponseToAllChannels(ECR_Block);
}

void ACGAS_ShowcaseBlockerWall::BeginPlay()
{
	Super::BeginPlay();
	OnRep_IsRaised();
}

void ACGAS_ShowcaseBlockerWall::OnRep_IsRaised()
{
	if (!WallMesh) return;
	WallMesh->SetRelativeLocation(FVector(0.f, 0.f, bIsRaised ? 140.f : -300.f));
	WallMesh->SetCollisionEnabled(bIsRaised ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
}

void ACGAS_ShowcaseBlockerWall::SetRaised(bool bInRaised)
{
	if (!HasAuthority()) return;
	bIsRaised = bInRaised;
	OnRep_IsRaised();
}

void ACGAS_ShowcaseBlockerWall::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACGAS_ShowcaseBlockerWall, bIsRaised);
}

// ============================================================================
// ACGAS_ShowcaseCrowdRig (Zone 7 高并发压测装置)
// ============================================================================
ACGAS_ShowcaseCrowdRig::ACGAS_ShowcaseCrowdRig()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
}

void ACGAS_ShowcaseCrowdRig::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearCrowd();
	Super::EndPlay(EndPlayReason);
}

int32 ACGAS_ShowcaseCrowdRig::GetSpawnedCount() const
{
	int32 AliveCount = 0;
	for (const TWeakObjectPtr<AActor>& ActorPtr : SpawnedCrowd)
	{
		if (ActorPtr.IsValid()) ++AliveCount;
	}
	return AliveCount;
}

int32 ACGAS_ShowcaseCrowdRig::SpawnCrowd(int32 Count, float Spacing)
{
	if (!HasAuthority()) return 0;
	UWorld* World = GetWorld();
	if (!World) return 0;

	ClearCrowd();

	const int32 SafeCount = FMath::Clamp(Count, 0, MaxCrowdCount);
	if (SafeCount <= 0) return 0;

	const int32 Columns = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(static_cast<float>(SafeCount))));
	const FVector Origin = GetActorLocation();

	ACGAS_ShowcaseLevelArchitect* Arch = ACGAS_ShowcaseLevelArchitect::Get(this);
	USGAS_StatRegistry* DecayReg = Arch ? Arch->GetActiveDecayStatRegistry() : nullptr;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	int32 SpawnedCount = 0;
	for (int32 i = 0; i < SafeCount; ++i)
	{
		const int32 Row = i / Columns;
		const int32 Col = i % Columns;

		const FVector Loc = Origin + FVector(
			(Row - Columns * 0.5f) * Spacing,
			(Col - Columns * 0.5f) * Spacing,
			88.0f
		);

		ASGAS_NPCPawn* NPC = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), Loc, FRotator::ZeroRotator, SpawnParams);
		if (NPC)
		{
			NPC->Tags.AddUnique(FName(TEXT("CGAS_ShowcaseOwned")));
			if (DecayReg)
			{
				if (USGAS_NPCComponent* Comp = NPC->FindComponentByClass<USGAS_NPCComponent>())
				{
					Comp->StatRegistry = DecayReg;
					Comp->bAutoSimulate = true;
				}
			}
			SpawnedCrowd.Add(NPC);
			SpawnedCount++;
		}
	}
	return SpawnedCount;
}

int32 ACGAS_ShowcaseCrowdRig::ClearCrowd()
{
	if (!HasAuthority()) return 0;
	int32 Cleared = 0;
	for (TWeakObjectPtr<AActor>& ActorPtr : SpawnedCrowd)
	{
		if (ActorPtr.IsValid())
		{
			ActorPtr->Destroy();
			Cleared++;
		}
	}
	SpawnedCrowd.Empty();
	return Cleared;
}

void ACGAS_ShowcaseCrowdRig::TriggerMidIterationUnregisterChaosTest()
{
	if (!HasAuthority()) return;

	SpawnedCrowd.RemoveAll([](const TWeakObjectPtr<AActor>& Ptr) { return !Ptr.IsValid(); });
	if (SpawnedCrowd.IsEmpty()) return;

	const int32 NumToRemove = FMath::Max(1, SpawnedCrowd.Num() / 5);
	TArray<TWeakObjectPtr<AActor>> Victims;
	Victims.Reserve(NumToRemove);
	for (int32 i = 0; i < SpawnedCrowd.Num() && Victims.Num() < NumToRemove; ++i)
	{
		if (SpawnedCrowd[i].IsValid()) Victims.Add(SpawnedCrowd[i]);
	}

	bool bDestroyedInsideIteration = false;
	auto DestroyVictims = [&Victims, &bDestroyedInsideIteration]()
	{
		if (bDestroyedInsideIteration) return;
		bDestroyedInsideIteration = true;
		for (TWeakObjectPtr<AActor>& VictimPtr : Victims)
		{
			if (AActor* Victim = VictimPtr.Get())
			{
				if (USGAS_NPCComponent* Comp = Victim->FindComponentByClass<USGAS_NPCComponent>())
				{
					Comp->UnregisterComponent();
				}
				Victim->Destroy();
			}
		}
	};

	// [P1-48 Fix] 在 USGAS_SimulationSubsystem 迭代委托回调内部真实触发迭代中注销，验证延迟队列防迭代器失效
	UWorld* World = GetWorld();
	USGAS_SimulationSubsystem* SimSub = World ? World->GetSubsystem<USGAS_SimulationSubsystem>() : nullptr;
	USGAS_NPCComponent* TriggerComp = nullptr;
	FDelegateHandle ChaosHandle;

	if (SimSub)
	{
		for (const TWeakObjectPtr<AActor>& ActorPtr : SpawnedCrowd)
		{
			if (AActor* Act = ActorPtr.Get())
			{
				if (USGAS_NPCComponent* Comp = Act->FindComponentByClass<USGAS_NPCComponent>())
				{
					TriggerComp = Comp;
					break;
				}
			}
		}

		if (TriggerComp && TriggerComp->StatRegistry)
		{
			TriggerComp->bAutoSimulate = true;
			TriggerComp->SetSimLOD(ESGAS_SimLOD::LOD0_Near);
			ChaosHandle = TriggerComp->OnStatChangedNative.AddLambda(
				[&DestroyVictims](ESGAS_Stat, uint8, uint8)
				{
					DestroyVictims();
				});
			SimSub->TickSimulation(1.0f);
			if (IsValid(TriggerComp)) TriggerComp->OnStatChangedNative.Remove(ChaosHandle);
		}
	}

	if (!bDestroyedInsideIteration)
	{
		DestroyVictims();
	}

	SpawnedCrowd.RemoveAll([](const TWeakObjectPtr<AActor>& Ptr) { return !Ptr.IsValid(); });
}
