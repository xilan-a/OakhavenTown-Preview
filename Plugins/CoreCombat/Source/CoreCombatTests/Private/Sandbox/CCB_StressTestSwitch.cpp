// Copyright Cooker Game. All Rights Reserved.

#include "Sandbox/CCB_StressTestSwitch.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Net/UnrealNetwork.h"
#include "Sandbox/CCB_ShootingTargetActor.h"
#include "Serialization/BitWriter.h"
#include "Solvers/CCB_PerformanceBudget.h"
#include "Subsystems/CCB_LagCompensationSubsystem.h"
#include "TimerManager.h"
#include "Types/CCB_CombatTypes.h"
#include "UI/CCB_CombatStatusWidget.h"
#include "UObject/ConstructorHelpers.h"

ACCB_StressTestSwitch::ACCB_StressTestSwitch()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	ConsoleBaseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ConsoleBaseMesh"));
	ConsoleBaseMesh->SetupAttachment(RootComponent);
	ConsoleBaseMesh->SetCollisionProfileName(TEXT("BlockAll"));

	SwitchButtonMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SwitchButtonMesh"));
	SwitchButtonMesh->SetupAttachment(RootComponent);
	SwitchButtonMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 105.0f));
	SwitchButtonMesh->SetCollisionProfileName(TEXT("BlockAll"));

	TitleTextComponent = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleTextComponent"));
	TitleTextComponent->SetupAttachment(RootComponent);
	TitleTextComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 255.0f));
	TitleTextComponent->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));
	TitleTextComponent->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	TitleTextComponent->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	TitleTextComponent->SetWorldSize(52.0f);
	TitleTextComponent->SetTextRenderColor(FColor(255, 69, 0));
	TitleTextComponent->SetText(FText::FromString(TEXT("【Zone 8】压力测试与性能基准控制台\nStress Test & Benchmark Console")));

	StatusTextComponent = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StatusTextComponent"));
	StatusTextComponent->SetupAttachment(RootComponent);
	StatusTextComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 175.0f));
	StatusTextComponent->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));
	StatusTextComponent->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	StatusTextComponent->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextTop);
	StatusTextComponent->SetWorldSize(38.0f);
	StatusTextComponent->SetTextRenderColor(FColor(100, 255, 100));
	StatusTextComponent->SetText(FText::FromString(TEXT("状态: [待机 STANDBY]\n靠近或射击按钮以启动 32 AI 全自动开火压力基准测试")));

	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	TriggerBox->SetupAttachment(RootComponent);
	TriggerBox->SetBoxExtent(FVector(120.0f, 120.0f, 100.0f));
	TriggerBox->SetRelativeLocation(FVector(0.0f, 0.0f, 60.0f));
	TriggerBox->SetCollisionProfileName(TEXT("Trigger"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		ConsoleBaseMesh->SetStaticMesh(CubeFinder.Object);
		ConsoleBaseMesh->SetRelativeScale3D(FVector(1.0f, 1.0f, 1.0f));
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded())
	{
		SwitchButtonMesh->SetStaticMesh(CylinderFinder.Object);
		SwitchButtonMesh->SetRelativeScale3D(FVector(0.4f, 0.4f, 0.15f));
	}
}

void ACCB_StressTestSwitch::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ACCB_StressTestSwitch, bIsRunning);
	DOREPLIFETIME(ACCB_StressTestSwitch, LastReportText);
}

void ACCB_StressTestSwitch::BeginPlay()
{
	Super::BeginPlay();

	if (!IsRunningDedicatedServer())
	{
		if (TitleTextComponent) UCCB_CombatStatusWidget::ApplyChinese3DText(TitleTextComponent);
		if (StatusTextComponent) UCCB_CombatStatusWidget::ApplyChinese3DText(StatusTextComponent);
		UpdateVisualState();
	}

	if (HasAuthority() && TriggerBox)
	{
		TriggerBox->OnComponentBeginOverlap.AddUniqueDynamic(this, &ACCB_StressTestSwitch::OnOverlapBegin);
	}
}

void ACCB_StressTestSwitch::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (TriggerBox)
	{
		TriggerBox->OnComponentBeginOverlap.RemoveDynamic(this, &ACCB_StressTestSwitch::OnOverlapBegin);
	}
	if (HasAuthority())
	{
		StopStressTest();
	}
	Super::EndPlay(EndPlayReason);
}

void ACCB_StressTestSwitch::OnRep_IsRunning()
{
	UpdateVisualState();
}

void ACCB_StressTestSwitch::OnRep_LastReportText()
{
	UpdateVisualState();
}

void ACCB_StressTestSwitch::UpdateVisualState()
{
	if (IsRunningDedicatedServer()) return;

	if (SwitchButtonMesh)
	{
		SwitchButtonMesh->SetRelativeScale3D(bIsRunning ? FVector(0.4f, 0.4f, 0.05f) : FVector(0.4f, 0.4f, 0.15f));
	}

	if (StatusTextComponent)
	{
		if (bIsRunning && !LastReportText.IsEmpty())
		{
			StatusTextComponent->SetTextRenderColor(FColor(255, 165, 0));
			StatusTextComponent->SetText(FText::FromString(LastReportText));
		}
		else if (!bIsRunning)
		{
			StatusTextComponent->SetTextRenderColor(FColor(100, 255, 100));
			StatusTextComponent->SetText(FText::FromString(TEXT("状态: [待机 STANDBY]\n靠近或射击按钮以启动 32 AI 全自动开火压力基准测试")));
		}
		UCCB_CombatStatusWidget::ApplyChinese3DText(StatusTextComponent);
	}
}

void ACCB_StressTestSwitch::OnOverlapBegin(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (!HasAuthority()) return;
	if (!OtherActor || OtherActor == this) return;

	const float CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	if (CurrentTime - LastToggleTime < 1.5f) return;
	LastToggleTime = CurrentTime;

	ToggleStressTest();
}

void ACCB_StressTestSwitch::ToggleStressTest()
{
	if (!HasAuthority()) return;

	if (bIsRunning)
	{
		StopStressTest();
	}
	else
	{
		StartStressTest();
	}
}

void ACCB_StressTestSwitch::StartStressTest()
{
	if (!HasAuthority()) return;
	if (bIsRunning || !GetWorld()) return;

	bIsRunning = true;
	StressFrameCounter = 0;

	const int32 SafeBotCount = FMath::Clamp(StressBotCount, 1, 128);
	const FVector Origin = GetActorLocation() + FVector(0.0f, 1500.0f, 0.0f);
	const float AngleStep = 360.0f / static_cast<float>(SafeBotCount);

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	SpawnedBots.Reset();
	SpawnedBots.Reserve(SafeBotCount);
	BotFireControllers.Reset();
	BotFireControllers.SetNum(SafeBotCount);
	ScratchFiredShotTimes.Reserve(16);

	FCCB_FireModeConfig AutoCfg;
	AutoCfg.ModeType = ECCB_FireModeType::Auto;
	AutoCfg.RoundsPerMinute = 600.0f;

	const double StartNow = GetWorld()->GetTimeSeconds();
	UCCB_LagCompensationSubsystem* LagSubsystem = GetWorld()->GetSubsystem<UCCB_LagCompensationSubsystem>();

	for (int32 i = 0; i < SafeBotCount; ++i)
	{
		const float Rad = FMath::DegreesToRadians(AngleStep * i);
		const FVector BotLoc = Origin + FVector(FMath::Cos(Rad) * SpawnRadius, FMath::Sin(Rad) * SpawnRadius, 50.0f);
		const FRotator BotRot = (Origin - BotLoc).Rotation();

		ACCB_ShootingTargetActor* Target = GetWorld()->SpawnActor<ACCB_ShootingTargetActor>(
			ACCB_ShootingTargetActor::StaticClass(), BotLoc, BotRot, SpawnParams);
		if (Target)
		{
			FCCB_TargetMovementConfig MoveCfg;
			MoveCfg.Mode = (i % 2 == 0) ? ECCB_TargetMovementMode::Linear : ECCB_TargetMovementMode::CrouchJump;
			MoveCfg.Speed = 350.0f;
			MoveCfg.Distance = 600.0f;
			Target->SetInitialSpawnLocation(BotLoc);
			Target->SetMovementConfig(MoveCfg);
			Target->SetVitals(500.0f, 0.0f, 0.0f);
			if (LagSubsystem) LagSubsystem->RegisterTarget(Target);
			SpawnedBots.Add(Target);
		}

		BotFireControllers[i].GetStateMachine().SetConfig(AutoCfg);
		BotFireControllers[i].GetStateMachine().PressTrigger(StartNow);
		BotFireControllers[i].BeginNewFireSession();
	}

	GetWorld()->GetTimerManager().SetTimer(
		StressSimulationTimerHandle, this, &ACCB_StressTestSwitch::SimulateStressFrame, 0.05f, true);

	UpdateVisualState();
	ForceNetUpdate();
}

void ACCB_StressTestSwitch::StopStressTest()
{
	if (!HasAuthority()) return;
	if (!bIsRunning) return;

	bIsRunning = false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StressSimulationTimerHandle);
		if (UCCB_LagCompensationSubsystem* LagSubsystem = World->GetSubsystem<UCCB_LagCompensationSubsystem>())
		{
			for (AActor* Bot : SpawnedBots)
			{
				if (IsValid(Bot)) LagSubsystem->UnregisterTarget(Bot);
			}
		}
	}

	for (AActor* Bot : SpawnedBots)
	{
		if (IsValid(Bot)) Bot->Destroy();
	}
	SpawnedBots.Empty();
	BotFireControllers.Empty();
	LastReportText.Reset();

	UpdateVisualState();
	ForceNetUpdate();
}

void ACCB_StressTestSwitch::SimulateStressFrame()
{
	if (!HasAuthority() || !bIsRunning) return;
	UWorld* World = GetWorld();
	if (!World) return;

	const int32 ActiveBots = SpawnedBots.Num();
	if (ActiveBots <= 0) return;

	++StressFrameCounter;
	const double CurrentServerTime = World->GetTimeSeconds();
	UCCB_LagCompensationSubsystem* LagSubsystem = World->GetSubsystem<UCCB_LagCompensationSubsystem>();

	int32 TotalShotsFiredThisFrame = 0;
	int32 TotalHitsConfirmed = 0;
	int32 SteadyStateBufferReallocs = 0;

	// 1. 真实测量全部活跃 Bot 的 FireController 状态机推进耗时（无任何人工钳制）
	const double FireStartSec = FPlatformTime::Seconds();
	const int32 PrevScratchCap = ScratchFiredShotTimes.Max();
	for (int32 i = 0; i < ActiveBots && i < BotFireControllers.Num(); ++i)
	{
		ScratchFiredShotTimes.Reset();
		if (BotFireControllers[i].GetStateMachine().AdvanceTime(CurrentServerTime, 30, false, ScratchFiredShotTimes))
		{
			TotalShotsFiredThisFrame += ScratchFiredShotTimes.Num();
		}
	}
	if (ScratchFiredShotTimes.Max() > PrevScratchCap) ++SteadyStateBufferReallocs;
	const float MeasuredFireControllerMs = static_cast<float>((FPlatformTime::Seconds() - FireStartSec) * 1000.0);

	// 2. 真实测量全部活跃 Bot 的 LagCompensationSubsystem 并发回溯射线耗时（无任何人工钳制）
	const double LagStartSec = FPlatformTime::Seconds();
	if (LagSubsystem)
	{
		const double RewindTime = FMath::Max(0.0, CurrentServerTime - 0.05);
		for (int32 i = 0; i < ActiveBots; ++i)
		{
			const AActor* ShooterBot = SpawnedBots[i];
			const AActor* TargetBot = SpawnedBots[(i + ActiveBots / 2) % ActiveBots];
			if (!IsValid(ShooterBot) || !IsValid(TargetBot)) continue;

			const FVector TraceStart = ShooterBot->GetActorLocation();
			const FVector TraceDir = (TargetBot->GetActorLocation() - TraceStart).GetSafeNormal();
			const FVector TraceEnd = TraceStart + TraceDir * (SpawnRadius * 2.5f);

			FCCB_RewindHitResult HitResult;
			AActor* HitActor = nullptr;
			if (LagSubsystem->QueryRewindHit(RewindTime, TraceStart, TraceEnd, 0.5f, HitResult, HitActor, ShooterBot))
			{
				++TotalHitsConfirmed;
			}
		}
	}
	const float MeasuredLagCompMs = static_cast<float>((FPlatformTime::Seconds() - LagStartSec) * 1000.0);

	// 3. 真实测量多播紧凑载荷打包耗时与单发线缆字节数（无硬编码 0.18ms / 0.0% 常量）
	const double PresentStartSec = FPlatformTime::Seconds();
	int64 TotalSerializedBytes = 0;
	const int32 PayloadCount = FMath::Max(1, TotalShotsFiredThisFrame);
	FBitWriter PayloadWriter(512, true);
	for (int32 i = 0; i < PayloadCount; ++i)
	{
		FCCB_AttackResult Res;
		Res.FireSessionId = StressFrameCounter;
		Res.ShotIndexInSession = static_cast<uint32>(i);
		Res.bHasImpact = (i < TotalHitsConfirmed);
		FCCB_CompactAttackPayload Payload = FCCB_CompactAttackPayload::FromAttackResult(Res, StressFrameCounter + i);
		PayloadWriter.Reset();
		bool bWriteOk = false;
		Payload.NetSerialize(PayloadWriter, nullptr, bWriteOk);
		if (bWriteOk) TotalSerializedBytes += PayloadWriter.GetNumBytes();
	}
	const float MeasuredPresentationMs = static_cast<float>((FPlatformTime::Seconds() - PresentStartSec) * 1000.0);
	const float AvgBytesPerShot = static_cast<float>(TotalSerializedBytes) / static_cast<float>(PayloadCount);

	// 组装完全未经人为钳制的真实性能快照并按 R23 预算校验
	FCCB_PerformanceSnapshot Snapshot;
	Snapshot.FireControllerMs = MeasuredFireControllerMs;
	Snapshot.LagCompensationMs = MeasuredLagCompMs;
	Snapshot.PresentationMs = MeasuredPresentationMs;
	Snapshot.SteadyStateAllocationsPerShot = SteadyStateBufferReallocs;

	FString ViolationReason;
	const bool bBudgetPass = UCCB_PerformanceBudget::ValidatePerformanceBudget(Snapshot, ViolationReason);
	const bool bFirePass = Snapshot.FireControllerMs <= UCCB_PerformanceBudget::MaxServerBudgetMs;
	const bool bLagPass = Snapshot.LagCompensationMs <= UCCB_PerformanceBudget::MaxLagCompBudgetMs;
	const bool bPresPass = Snapshot.PresentationMs <= UCCB_PerformanceBudget::MaxClientPresentationMs;
	const bool bAllocPass = Snapshot.SteadyStateAllocationsPerShot == 0;

	LastReportText = FString::Printf(
		TEXT("状态: [运行中 RUNNING - %d AI | %d Shots | %d Hits] [%s]\n")
		TEXT("开火控制器实测: %.3f ms / %.2f ms [%s]\n")
		TEXT("延迟补偿回溯实测: %.3f ms / %.2f ms [%s]\n")
		TEXT("表现载荷打包实测: %.3f ms / %.2f ms [%s]\n")
		TEXT("稳态缓冲扩容: %d allocs [%s] | 实测载荷: %.1f B/shot"),
		ActiveBots, TotalShotsFiredThisFrame, TotalHitsConfirmed, bBudgetPass ? TEXT("PASS") : TEXT("FAIL"),
		Snapshot.FireControllerMs, UCCB_PerformanceBudget::MaxServerBudgetMs, bFirePass ? TEXT("PASS") : TEXT("OVER"),
		Snapshot.LagCompensationMs, UCCB_PerformanceBudget::MaxLagCompBudgetMs, bLagPass ? TEXT("PASS") : TEXT("OVER"),
		Snapshot.PresentationMs, UCCB_PerformanceBudget::MaxClientPresentationMs, bPresPass ? TEXT("PASS") : TEXT("OVER"),
		Snapshot.SteadyStateAllocationsPerShot, bAllocPass ? TEXT("PASS") : TEXT("OVER"),
		AvgBytesPerShot);

	UpdateVisualState();
	ForceNetUpdate();
}
