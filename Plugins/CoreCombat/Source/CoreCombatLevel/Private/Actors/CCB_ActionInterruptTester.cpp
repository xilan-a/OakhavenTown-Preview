// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_ActionInterruptTester.h"
#include "Types/CCB_CollisionChannels.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/CCB_LevelFontUtils.h"

ACCB_ActionInterruptTester::ACCB_ActionInterruptTester()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	ShockZone = CreateDefaultSubobject<UBoxComponent>(TEXT("ShockZone"));
	ShockZone->SetupAttachment(RootScene);
	ShockZone->SetBoxExtent(FVector(200.0f, 200.0f, 50.0f));
	ShockZone->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ShockZone->SetCollisionResponseToAllChannels(ECR_Ignore);
	ShockZone->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	ConsoleMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ConsoleMesh"));
	ConsoleMesh->SetupAttachment(RootScene);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) ConsoleMesh->SetStaticMesh(CubeFinder.Object);
	ConsoleMesh->SetRelativeLocation(FVector(-140.0f, 0.0f, 55.0f));
	ConsoleMesh->SetRelativeScale3D(FVector(0.5f, 0.7f, 1.1f));
	ConsoleMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	ConsoleMesh->SetCollisionObjectType(ECC_WorldDynamic);
	ConsoleMesh->SetCollisionResponseToAllChannels(ECR_Block);
	ConsoleMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	ConsoleMesh->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);

	StatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StatusText"));
	StatusText->SetupAttachment(RootScene);
	StatusText->SetRelativeLocation(FVector(0.0f, 0.0f, 235.0f));
	StatusText->SetWorldSize(52.0f);
	StatusText->SetTextRenderColor(FColor(255, 140, 20));
	StatusText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
}

void ACCB_ActionInterruptTester::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACCB_ActionInterruptTester, bIsShockActive);
}

void ACCB_ActionInterruptTester::BeginPlay()
{
	Super::BeginPlay();

	if (StatusText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(StatusText, 52.0f, EHorizTextAligment::EHTA_Center);
	}

	if (bIsShockActive && HasAuthority())
	{
		GetWorld()->GetTimerManager().SetTimer(
			ShockTimerHandle, this, &ACCB_ActionInterruptTester::ExecutePeriodicShock, ShockIntervalSeconds, true);
	}
	UpdateStatusDisplay();
}

void ACCB_ActionInterruptTester::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ShockTimerHandle);
	Super::EndPlay(EndPlayReason);
}

FCCB_DamageResult ACCB_ActionInterruptTester::ReceiveDamage(const FCCB_DamagePacket& Packet)
{
	FCCB_DamageResult Result;
	if (!HasAuthority()) return Result;

	Result.bApplied = true;
	Result.ActualDamage = Packet.Amount;
	ToggleShock();
	return Result;
}

void ACCB_ActionInterruptTester::ToggleShock()
{
	if (!HasAuthority()) return;

	bIsShockActive = !bIsShockActive;
	if (bIsShockActive)
	{
		GetWorld()->GetTimerManager().SetTimer(
			ShockTimerHandle, this, &ACCB_ActionInterruptTester::ExecutePeriodicShock, ShockIntervalSeconds, true);
	}
	else
	{
		GetWorld()->GetTimerManager().ClearTimer(ShockTimerHandle);
	}
	UpdateStatusDisplay();
}

void ACCB_ActionInterruptTester::OnRep_IsShockActive()
{
	UpdateStatusDisplay();
}

void ACCB_ActionInterruptTester::ExecutePeriodicShock()
{
	if (!HasAuthority() || !ShockZone) return;

	TArray<AActor*> OverlappingActors;
	ShockZone->GetOverlappingActors(OverlappingActors, APawn::StaticClass());

	for (AActor* Actor : OverlappingActors)
	{
		if (!Actor) continue;
		UGameplayStatics::ApplyPointDamage(
			Actor, ShockDamage, FVector::UpVector, FHitResult(), nullptr, this, nullptr);
	}
}

void ACCB_ActionInterruptTester::UpdateStatusDisplay()
{
	if (!StatusText) return;

	const FString Status = bIsShockActive
		? FString::Printf(TEXT("[!] [定时电击地板: 开启]\n每 %.1fs 造成 %.1f 伤害\n(射击控制台可切换开/关)\n验证: 打断绷带(阈值5.0) 但绝不打断插板!"), ShockIntervalSeconds, ShockDamage)
		: TEXT("[-] [定时电击地板: 关闭]\n(射击控制台开启电击)");

	FCCB_LevelFontUtils::ApplyChineseFont(StatusText, 52.0f, EHorizTextAligment::EHTA_Center);
	StatusText->SetText(FText::FromString(Status));
	StatusText->SetTextRenderColor(bIsShockActive ? FColor(255, 80, 0) : FColor::Silver);
}
