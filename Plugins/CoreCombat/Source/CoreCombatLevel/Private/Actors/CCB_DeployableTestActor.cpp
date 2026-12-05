// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_DeployableTestActor.h"
#include "Types/CCB_Tags.h"
#include "Solvers/CCB_DeployableSolvers.h"
#include "Utils/CCB_LevelFontUtils.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "Ports/CCB_PortResolver.h"
#include "Ports/CCB_PortB_Damage.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"

ACCB_DeployableTestActor::ACCB_DeployableTestActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	ArmingTimeSeconds = 1.5f;
	ConfiguredArmingTimeSeconds = ArmingTimeSeconds;
	LifespanSeconds = 0.0f;
	MaxAllowedPerOwner = 3;
	DeployableTypeTag = CCB_Tags::Deployable_Claymore.GetTag();

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	DeployableVisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DeployableVisualMesh"));
	DeployableVisualMesh->SetupAttachment(RootComponent);

	bIsArmed = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylFinder.Succeeded())
	{
		DeployableVisualMesh->SetStaticMesh(CylFinder.Object);
	}
	DeployableVisualMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 10.0f));
	DeployableVisualMesh->SetRelativeScale3D(FVector(0.5f, 0.5f, 0.2f));
	DeployableVisualMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	DeployableVisualMesh->SetCollisionObjectType(ECC_WorldDynamic);
	DeployableVisualMesh->SetCollisionResponseToAllChannels(ECR_Block);
	DeployableVisualMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	StatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StatusText"));
	StatusText->SetupAttachment(RootComponent);
	StatusText->SetRelativeLocation(FVector(0.0f, 0.0f, 105.0f));
	StatusText->SetRelativeRotation(FRotator::ZeroRotator);
	StatusText->SetHorizontalAlignment(EHTA_Center);
	StatusText->SetWorldSize(52.0f);
	StatusText->SetTextRenderColor(FColor(255, 215, 60));
	StatusText->SetText(FText::FromString(TEXT("【阔剑地雷部署物】\n状态: 布防启动中 ARMING")));
}

void ACCB_DeployableTestActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACCB_DeployableTestActor, bIsDetonated);
}

void ACCB_DeployableTestActor::OnRep_IsDetonated()
{
	RefreshStatusText();
	if (bIsDetonated && GetWorld() && GetWorld()->GetNetMode() != NM_DedicatedServer)
	{
		DrawDebugSphere(GetWorld(), GetActorLocation(), 300.0f, 16, FColor::Orange, false, 2.0f, 0, 3.0f);
	}
}

void ACCB_DeployableTestActor::OnRep_IsArmed()
{
	Super::OnRep_IsArmed();
	RefreshStatusText();
}

void ACCB_DeployableTestActor::BeginPlay()
{
	Super::BeginPlay();

	ConfiguredArmingTimeSeconds = ArmingTimeSeconds;
	if (!IsRunningDedicatedServer())
	{
		FCCB_LevelFontUtils::ApplyChineseFont(StatusText);
	}
	RefreshStatusText();
}

bool ACCB_DeployableTestActor::RequestDisarm(AActor* InInstigator)
{
	if (!HasAuthority()) return false;

	if (bIsDetonated)
	{
		// 已引爆状态下按 [F] 重置复位并重新布防，方便反复测试
		bIsDetonated = false;
		bManuallyDisarmed = false;
		ArmingTimeSeconds = ConfiguredArmingTimeSeconds;
		bIsArmed = true;
		if (IntegrityComponent) IntegrityComponent->ResetIntegrity();
	}
	else
	{
		bIsArmed = !bIsArmed;
		bManuallyDisarmed = !bIsArmed;
		ArmingTimeSeconds = bManuallyDisarmed ? 1e9f : ConfiguredArmingTimeSeconds;
	}
	ForceNetUpdate();
	OnDeployableInteraction.Broadcast(bIsArmed ? FName(TEXT("Armed")) : FName(TEXT("Disarmed")), InInstigator);
	RefreshStatusText();
	return true;
}

bool ACCB_DeployableTestActor::RequestRetrieve(AActor* InInstigator)
{
	if (!HasAuthority()) return false;
	return Super::RequestRetrieve(InInstigator);
}

bool ACCB_DeployableTestActor::RequestHack(AActor* InInstigator, uint8 NewTeamId)
{
	if (!HasAuthority()) return false;
	const bool bHacked = Super::RequestHack(InInstigator, NewTeamId);
	if (bHacked)
	{
		ForceNetUpdate();
		RefreshStatusText();
	}
	return bHacked;
}

void ACCB_DeployableTestActor::TriggerDetonation(AActor* InInstigator)
{
	if (!HasAuthority() || bIsDetonated) return;

	bIsDetonated = true;
	bIsArmed = false;
	bManuallyDisarmed = false;
	ArmingTimeSeconds = 1e9f;

	UWorld* World = GetWorld();
	if (World && World->GetNetMode() != NM_DedicatedServer)
	{
		DrawDebugSphere(World, GetActorLocation(), 300.0f, 16, FColor::Orange, false, 2.0f, 0, 3.0f);
	}

	if (World)
	{
		const FVector Epicenter = GetActorLocation();
		TArray<FOverlapResult> Overlaps;
		FCollisionShape BlastSphere = FCollisionShape::MakeSphere(350.0f);
		FCollisionQueryParams QueryParams(TEXT("ClaymoreBlast"), false, this);
		World->OverlapMultiByChannel(Overlaps, Epicenter, FQuat::Identity, ECC_Pawn, BlastSphere, QueryParams);

		AController* InstigatorController = nullptr;
		if (APawn* InstigatorPawn = Cast<APawn>(OwnerActor.Get() ? OwnerActor.Get() : InInstigator))
		{
			InstigatorController = InstigatorPawn->GetController();
		}

		TSet<AActor*> DamagedActors;
		for (const FOverlapResult& Overlap : Overlaps)
		{
			AActor* Target = Overlap.GetActor();
			if (!Target || Target == this || DamagedActors.Contains(Target)) continue;
			DamagedActors.Add(Target);

			if (ICCB_DamageReceiver* Receiver = FCCB_PortResolver::ResolveDamageReceiver(Target))
			{
				FCCB_DamagePacket Packet;
				Packet.Amount = 120.0f;
				Packet.Instigator = InInstigator ? InInstigator : this;
				Packet.Causer = this;
				Packet.RepresentativeHit.Location = Target->GetActorLocation();
				Packet.RepresentativeHit.ImpactPoint = Target->GetActorLocation();
				Packet.RepresentativeHit.Normal = (Target->GetActorLocation() - Epicenter).GetSafeNormal();
				Receiver->ReceiveDamage(Packet);
			}
			else
			{
				Target->TakeDamage(120.0f, FDamageEvent(), InstigatorController, this);
			}
		}
	}

	ForceNetUpdate();
	RefreshStatusText();
	OnDeployableDetonated.Broadcast(InInstigator);
}

void ACCB_DeployableTestActor::Tick(float DeltaSeconds)
{
	const bool bWasArmed = bIsArmed;
	if (HasAuthority())
	{
		Super::Tick(DeltaSeconds);
		if (IsActorBeingDestroyed()) return;
		// 基类在布防完成后可能关闭 Tick，阔剑测试地雷需保持 Tick 驱动近距扇区扫描
		if (!IsActorTickEnabled()) SetActorTickEnabled(true);
	}
	else
	{
		AActor::Tick(DeltaSeconds);
	}

	if (!bWasArmed && bIsArmed)
	{
		RefreshStatusText();
	}

	UWorld* World = GetWorld();
	if (bIsArmed && !bIsDetonated && World)
	{
		const FVector MineLoc = GetActorLocation();
		const FVector MineFwd = GetActorForwardVector();
		const float TriggerRange = 200.0f;
		const float HalfAngleDeg = 45.0f;

		if (World->GetNetMode() != NM_DedicatedServer)
		{
			// 绘制 200cm 45° 扇区红线预警（仅非专用服务器）
			const FRotator LeftRot(0.0f, -HalfAngleDeg, 0.0f);
			const FRotator RightRot(0.0f, HalfAngleDeg, 0.0f);
			const FVector LeftDir = LeftRot.RotateVector(MineFwd);
			const FVector RightDir = RightRot.RotateVector(MineFwd);
			DrawDebugLine(World, MineLoc, MineLoc + LeftDir * TriggerRange, FColor::Red, false, -1.0f, 0, 1.5f);
			DrawDebugLine(World, MineLoc, MineLoc + RightDir * TriggerRange, FColor::Red, false, -1.0f, 0, 1.5f);
			DrawDebugLine(World, MineLoc + LeftDir * TriggerRange, MineLoc + MineFwd * TriggerRange, FColor::Red, false, -1.0f, 0, 1.0f);
			DrawDebugLine(World, MineLoc + RightDir * TriggerRange, MineLoc + MineFwd * TriggerRange, FColor::Red, false, -1.0f, 0, 1.0f);
		}

		if (HasAuthority())
		{
			const bool bEmpDisabled = IntegrityComponent ? IntegrityComponent->bIsDisabled : false;
			for (TActorIterator<APawn> It(World); It; ++It)
			{
				APawn* Pawn = *It;
				if (!IsValid(Pawn) || Pawn == OwnerActor.Get()) continue;
				const FVector TargetLoc = Pawn->GetActorLocation();
				const IGenericTeamAgentInterface* TeamAgent = Cast<IGenericTeamAgentInterface>(Pawn);
				const uint8 TargetTeam = TeamAgent ? TeamAgent->GetGenericTeamId().GetId() : 255;
				const uint8 MineTeam = TeamId.GetId();
				if (UCCB_DeployableSolvers::CheckClaymoreTrigger(MineLoc, MineFwd, TriggerRange, HalfAngleDeg, TargetLoc, TargetTeam, MineTeam, bIsArmed, bEmpDisabled))
				{
					TriggerDetonation(Pawn);
					break;
				}
			}
		}
	}
}

void ACCB_DeployableTestActor::RefreshStatusText()
{
	if (!StatusText) return;

	const FString StateStr = bIsDetonated ? TEXT("已引爆 DETONATED") : (bIsArmed ? TEXT("布防就绪 ARMED") : TEXT("已拆除/待命 DISARMED"));
	const FString TeamStr = FString::Printf(TEXT("Team %d"), TeamId.GetId());

	StatusText->SetText(FText::FromString(FString::Printf(
		TEXT("【战术部署物: 阔剑地雷】\n状态: %s | 队伍: %s\n按 [F] 拆除 / 射击触发引爆"),
		*StateStr, *TeamStr)));
	FCCB_LevelFontUtils::ApplyChineseFont(StatusText);
}
