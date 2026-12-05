// Copyright Epic Games, Inc. All Rights Reserved.

#include "Validation/CCB_TestInfrastructureTypes.h"
#include "Debug/CCB_NetDebugTypes.h"
#include "HAL/PlatformTime.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Sandbox/CCB_ShootingTargetActor.h"
#include "Serialization/BitWriter.h"
#include "Serialization/JsonWriter.h"
#include "Solvers/CCB_SpreadModel.h"
#include "Stubs/CCB_ScopedTestWorld.h"
#include "Subsystems/CCB_LagCompensationSubsystem.h"
#include "Types/CCB_CombatTypes.h"
#include "Types/CCB_Tags.h"

namespace
{
	double SanitizeFiniteMetric(float Value)
	{
		return FMath::IsFinite(Value) ? static_cast<double>(Value) : 0.0;
	}
}

FCCB_MatrixRunResult FCCB_NightlyMatrixRunner::RunScenario(const FCCB_NetworkMatrixScenario& Scenario, const FCCB_QualityBudget& Budget)
{
	FCCB_MatrixRunResult Result;
	Result.Scenario = Scenario;
	Result.TotalShots = FMath::Max(1, Scenario.ShotCount);

	// 实例化真实测试 UWorld、UCCB_LagCompensationSubsystem 与 ACCB_ShootingTargetActor
	FCCB_ScopedTestWorld TestWorld(TEXT("CCB_NightlyMatrixWorld"));
	if (!TestWorld)
	{
		Result.bPassBudget = false;
		Result.DetailMessage = TEXT("Failed to create test UWorld for NightlyMatrixRunner.");
		return Result;
	}

	UCCB_LagCompensationSubsystem* LagSubsystem = TestWorld->GetSubsystem<UCCB_LagCompensationSubsystem>();
	if (!LagSubsystem)
	{
		Result.bPassBudget = false;
		Result.DetailMessage = TEXT("Failed to obtain UCCB_LagCompensationSubsystem.");
		return Result;
	}

	const FVector ShooterOrigin(0.0, 0.0, 100.0);
	const FVector TargetBaseLocation(1500.0, 0.0, 100.0);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACCB_ShootingTargetActor* Target = TestWorld->SpawnActor<ACCB_ShootingTargetActor>(
		TargetBaseLocation, FRotator::ZeroRotator, SpawnParams);
	if (!Target)
	{
		Result.bPassBudget = false;
		Result.DetailMessage = TEXT("Failed to spawn ACCB_ShootingTargetActor.");
		return Result;
	}

	FCCB_TargetMovementConfig MoveCfg;
	MoveCfg.Mode = Scenario.TargetMovement;
	MoveCfg.Speed = 300.0f;
	MoveCfg.Distance = 400.0f;
	MoveCfg.AxisDirection = FVector(0.0f, 1.0f, 0.0f);
	MoveCfg.TurnInterval = 0.4f;
	MoveCfg.CycleDuration = 1.0f;
	MoveCfg.RandomSeed = Scenario.RandomSeed;

	Target->SetInitialSpawnLocation(TargetBaseLocation);
	Target->SetMovementConfig(MoveCfg);
	TestWorld->TimeSeconds = 1.0;
	LagSubsystem->RegisterTarget(Target, nullptr, ECCB_RewindPrecision::Full);

	// 按武器类别配置真实散布半角 (度)
	float SpreadHalfAngleDeg = 0.6f;
	if (Scenario.WeaponCategory == TEXT("Sniper")) SpreadHalfAngleDeg = 0.1f;
	else if (Scenario.WeaponCategory == TEXT("SMG")) SpreadHalfAngleDeg = 1.1f;
	else if (Scenario.WeaponCategory == TEXT("Shotgun")) SpreadHalfAngleDeg = 1.8f;

	FRandomStream Rng(Scenario.RandomSeed);

	int32 MispredictionCount = 0;
	int32 BothHeadshotCount = 0;
	double TotalServerRewindCpuUs = 0.0;
	int64 TotalWireBytes = 0;

	constexpr double ShotIntervalSec = 0.30; // 严格大于最大单程延迟以保证真实世界时钟严格单调推进
	constexpr double SubstepSec = 0.02;

	auto AdvanceWorldTo = [&](double TargetTimeSec)
	{
		while (TestWorld->TimeSeconds + SubstepSec < TargetTimeSec)
		{
			TestWorld->TimeSeconds += SubstepSec;
			Target->SetActorLocation(Target->EvaluatePositionAtTime(TestWorld->TimeSeconds - 1.0));
			LagSubsystem->Tick(static_cast<float>(SubstepSec));
		}
		const double Remaining = TargetTimeSec - TestWorld->TimeSeconds;
		if (Remaining > KINDA_SMALL_NUMBER)
		{
			TestWorld->TimeSeconds = TargetTimeSec;
			Target->SetActorLocation(Target->EvaluatePositionAtTime(TestWorld->TimeSeconds - 1.0));
			LagSubsystem->Tick(static_cast<float>(Remaining));
		}
	};

	FBitWriter WireWriter(512, true);

	for (int32 i = 0; i < Result.TotalShots; ++i)
	{
		const double ClientFireTime = 1.0 + static_cast<double>(i + 1) * ShotIntervalSec;
		AdvanceWorldTo(ClientFireTime);

		const FVector TargetPosAtFire = Target->GetActorLocation();
		// 瞄准目标上躯干/头部附近，使射线同时产生头部命中与躯干命中样本
		const FVector AimTargetPoint = TargetPosAtFire + FVector(0.0, (Rng.FRand() - 0.5) * 14.0, 35.0 + (Rng.FRand() - 0.5) * 35.0);
		const FVector BaseDir = (AimTargetPoint - ShooterOrigin).GetSafeNormal();
		const FVector ShotDir = FCCB_SpreadModel::ComputeSpreadDirection(BaseDir, SpreadHalfAngleDeg, static_cast<uint32>(Scenario.RandomSeed), i);
		const FVector RayEnd = ShooterOrigin + ShotDir * 5000.0;

		// 客户端本地命中评估 (调用真实 UCCB_LagCompensationSubsystem)
		FCCB_RewindHitResult ClientHit;
		AActor* ClientHitActor = nullptr;
		const bool bClientHit = LagSubsystem->QueryRewindHit(
			ClientFireTime, ShooterOrigin, RayEnd, 0.5f, ClientHit, ClientHitActor, nullptr, 0);
		const bool bClientHead = bClientHit && (ClientHit.HitLocation.Z >= TargetPosAtFire.Z + 45.0);

		if (bClientHit) Result.ClientHits++;
		if (bClientHead) Result.ClientHeadshots++;

		// 统计真实上行 FCCB_AttackRequest 线缆字节数
		FCCB_AttackRequest Req;
		Req.ClientSequence = static_cast<uint32>(i + 1);
		Req.FireSessionId = 1;
		Req.ShotIndexInSession = static_cast<uint32>(i);
		Req.ClientWorldTimeSeconds = ClientFireTime;
		Req.AimOrigin = ShooterOrigin;
		Req.AimDirection = ShotDir;

		const float CurrentLatencyMs = FMath::Max(10.0f, Scenario.LatencyMs + (Rng.FRand() - 0.5f) * Scenario.JitterMs * 2.0f);
		const double OneWayDelaySec = FMath::Clamp(static_cast<double>(CurrentLatencyMs) * 0.5 * 0.001, 0.005, 0.24);
		Req.ClientInterpDelayMs = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(OneWayDelaySec * 1000.0), 0, 255));

		WireWriter.Reset();
		bool bReqOk = false;
		Req.NetSerialize(WireWriter, nullptr, bReqOk);
		if (bReqOk) TotalWireBytes += WireWriter.GetNumBytes();

		// 模拟丢包
		if (Scenario.PacketLossRate > 0.0f && Rng.FRand() < Scenario.PacketLossRate)
		{
			Result.RejectionCount++;
			if (bClientHit) MispredictionCount++;
			continue;
		}

		// 推进真实服务器时钟与靶标移动至到达时刻，由真实 LagCompensationSubsystem 回溯校验
		const double ServerReceiveTime = ClientFireTime + OneWayDelaySec;
		AdvanceWorldTo(ServerReceiveTime);

		FCCB_RewindHitResult ServerHit;
		AActor* ServerHitActor = nullptr;
		const double RewindStart = FPlatformTime::Seconds();
		const bool bServerHit = LagSubsystem->QueryRewindHit(
			ServerReceiveTime, ShooterOrigin, RayEnd, 0.5f, ServerHit, ServerHitActor, nullptr, Req.ClientInterpDelayMs);
		const double RewindEnd = FPlatformTime::Seconds();
		TotalServerRewindCpuUs += (RewindEnd - RewindStart) * 1000000.0;

		const bool bServerHead = bServerHit && (ServerHit.HitLocation.Z >= TargetPosAtFire.Z + 45.0);

		if (bServerHit) Result.ServerHits++;
		if (bServerHead) Result.ServerHeadshots++;

		if (bClientHit && !bServerHit) MispredictionCount++;
		if (bClientHead && bServerHead) BothHeadshotCount++;

		// 统计真实下行 FCCB_CompactAttackPayload 线缆字节数
		FCCB_AttackResult AuthRes;
		AuthRes.FireSessionId = 1;
		AuthRes.ShotIndexInSession = static_cast<uint32>(i);
		AuthRes.bHasImpact = bServerHit;
		if (bServerHit)
		{
			FCCB_ValidatedHit VHit;
			VHit.HitResult.bBlockingHit = true;
			VHit.HitResult.ImpactPoint = ServerHit.HitLocation;
			VHit.HitResult.ImpactNormal = ServerHit.HitNormal;
			AuthRes.ValidatedHits.Add(VHit);
		}
		FCCB_CompactAttackPayload CompactPayload = FCCB_CompactAttackPayload::FromAttackResult(AuthRes, static_cast<uint32>(Scenario.RandomSeed + i));
		WireWriter.Reset();
		bool bPayloadOk = false;
		CompactPayload.NetSerialize(WireWriter, nullptr, bPayloadOk);
		if (bPayloadOk) TotalWireBytes += WireWriter.GetNumBytes();
	}

	LagSubsystem->UnregisterTarget(Target);

	const int32 EvaluatedServerShots = FMath::Max(1, Result.TotalShots - Result.RejectionCount);
	Result.MispredictionRate = (Result.ClientHits > 0) ? (static_cast<float>(MispredictionCount) / static_cast<float>(Result.ClientHits)) : 0.0f;
	Result.HeadshotConsistency = (Result.ClientHeadshots > 0) ? (static_cast<float>(BothHeadshotCount) / static_cast<float>(Result.ClientHeadshots)) : 1.0f;
	Result.AverageCpuMicroseconds = static_cast<float>(TotalServerRewindCpuUs / static_cast<double>(EvaluatedServerShots));
	const double AvgBytesPerShot = static_cast<double>(TotalWireBytes) / static_cast<double>(Result.TotalShots);
	Result.EstimatedBandwidthBps = static_cast<float>((AvgBytesPerShot * 8.0) / 0.1); // 折算至 600 RPM 持续射击带宽 (bps)

	Result.bPassBudget = true;
	if (Result.MispredictionRate > Budget.MaxMispredictionRate) Result.bPassBudget = false;
	if (Result.HeadshotConsistency < Budget.MinHeadshotConsistency) Result.bPassBudget = false;
	if (Result.AverageCpuMicroseconds > Budget.MaxCpuMicrosecondsPerShot) Result.bPassBudget = false;

	Result.DetailMessage = FString::Printf(
		TEXT("Shots=%d, ClientHits=%d, ServerHits=%d, MispredictionRate=%.3f (Limit<=%.3f), HeadshotConsistency=%.3f (Limit>=%.3f), AvgCpu=%.1fus, Bandwidth=%.0fbps, Pass=%s"),
		Result.TotalShots, Result.ClientHits, Result.ServerHits,
		Result.MispredictionRate, Budget.MaxMispredictionRate,
		Result.HeadshotConsistency, Budget.MinHeadshotConsistency,
		Result.AverageCpuMicroseconds, Result.EstimatedBandwidthBps,
		Result.bPassBudget ? TEXT("TRUE") : TEXT("FALSE"));

	return Result;
}

TArray<FCCB_MatrixRunResult> FCCB_NightlyMatrixRunner::RunStandardMatrixSuite(const FCCB_QualityBudget& Budget)
{
	TArray<FCCB_MatrixRunResult> Results;

	// 1. 基线场景：步枪，静止靶，100ms 延迟，0 抖动，0 丢包
	{
		FCCB_NetworkMatrixScenario S;
		S.WeaponCategory = TEXT("Rifle");
		S.TargetMovement = ECCB_TargetMovementMode::Static;
		S.LatencyMs = 100.0f;
		S.JitterMs = 0.0f;
		S.PacketLossRate = 0.0f;
		S.ShotCount = 150;
		S.RandomSeed = 101;
		Results.Add(RunScenario(S, Budget));
	}

	// 2. 匀速横移场景：步枪，匀速横移，100ms 延迟，±30ms 抖动，2% 丢包
	{
		FCCB_NetworkMatrixScenario S;
		S.WeaponCategory = TEXT("Rifle");
		S.TargetMovement = ECCB_TargetMovementMode::Linear;
		S.LatencyMs = 100.0f;
		S.JitterMs = 30.0f;
		S.PacketLossRate = 0.02f;
		S.ShotCount = 150;
		S.RandomSeed = 202;
		Results.Add(RunScenario(S, Budget));
	}

	// 3. 随机高频折返极端场景：冲锋枪，随机折返，200ms 延迟，±50ms 抖动，5% 丢包
	{
		FCCB_NetworkMatrixScenario S;
		S.WeaponCategory = TEXT("SMG");
		S.TargetMovement = ECCB_TargetMovementMode::RandomPatrol;
		S.LatencyMs = 200.0f;
		S.JitterMs = 50.0f;
		S.PacketLossRate = 0.05f;
		S.ShotCount = 150;
		S.RandomSeed = 303;
		Results.Add(RunScenario(S, Budget));
	}

	// 4. 高精度远距狙击场景：狙击枪，静止靶，200ms 延迟，0 抖动，0 丢包
	{
		FCCB_NetworkMatrixScenario S;
		S.WeaponCategory = TEXT("Sniper");
		S.TargetMovement = ECCB_TargetMovementMode::Static;
		S.LatencyMs = 200.0f;
		S.JitterMs = 0.0f;
		S.PacketLossRate = 0.0f;
		S.ShotCount = 100;
		S.RandomSeed = 404;
		Results.Add(RunScenario(S, Budget));
	}

	return Results;
}

FString FCCB_NightlyMatrixRunner::ExportResultsToJson(const TArray<FCCB_MatrixRunResult>& Results)
{
	FString Json;
	TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Json);

	Writer->WriteObjectStart();
	Writer->WriteArrayStart(TEXT("MatrixResults"));

	for (const FCCB_MatrixRunResult& R : Results)
	{
		Writer->WriteObjectStart();

		Writer->WriteObjectStart(TEXT("Scenario"));
		Writer->WriteValue(TEXT("Weapon"), R.Scenario.WeaponCategory.ToString());
		Writer->WriteValue(TEXT("LatencyMs"), SanitizeFiniteMetric(R.Scenario.LatencyMs));
		Writer->WriteValue(TEXT("JitterMs"), SanitizeFiniteMetric(R.Scenario.JitterMs));
		Writer->WriteValue(TEXT("PacketLossRate"), SanitizeFiniteMetric(R.Scenario.PacketLossRate));
		Writer->WriteValue(TEXT("TargetMovement"), static_cast<int32>(R.Scenario.TargetMovement));
		Writer->WriteObjectEnd();

		Writer->WriteValue(TEXT("TotalShots"), R.TotalShots);
		Writer->WriteValue(TEXT("ClientHits"), R.ClientHits);
		Writer->WriteValue(TEXT("ServerHits"), R.ServerHits);
		Writer->WriteValue(TEXT("MispredictionRate"), SanitizeFiniteMetric(R.MispredictionRate));
		Writer->WriteValue(TEXT("HeadshotConsistency"), SanitizeFiniteMetric(R.HeadshotConsistency));
		Writer->WriteValue(TEXT("AverageCpuMicroseconds"), SanitizeFiniteMetric(R.AverageCpuMicroseconds));
		Writer->WriteValue(TEXT("EstimatedBandwidthBps"), SanitizeFiniteMetric(R.EstimatedBandwidthBps));
		Writer->WriteValue(TEXT("PassBudget"), R.bPassBudget);

		Writer->WriteObjectEnd();
	}

	Writer->WriteArrayEnd();
	Writer->WriteObjectEnd();
	Writer->Close();

	return Json;
}

FCCB_SoakTestResult FCCB_NightlyMatrixRunner::RunSoakSimulation(int32 IterationCount, float StepDeltaSeconds, int32 Seed)
{
	FCCB_SoakTestResult Result;
	Result.Iterations = FMath::Max(100, IterationCount);
	Result.BufferCapacity = 128;

	const double SafeStep = (FMath::IsFinite(StepDeltaSeconds) && StepDeltaSeconds > 0.0f)
		? static_cast<double>(StepDeltaSeconds)
		: 0.016;

	FCCB_ShotRingBuffer RingBuffer(Result.BufferCapacity);
	FCCB_ClockSync ClockSync;
	FRandomStream Rng(Seed);

	constexpr double TrueServerOffsetSec = 42.375; // 模拟中途加入客户端与服务端之间的真实大时钟偏移
	double ClientLocalClock = 0.0;

	bool bInFlightPing = false;
	uint8 InFlightPingId = 0;
	double InFlightSendTime = 0.0;
	double InFlightPongArriveTime = 0.0;
	double InFlightServerTimeAtPing = 0.0;
	int32 CompletedPongs = 0;

	for (int32 i = 0; i < Result.Iterations; ++i)
	{
		ClientLocalClock += SafeStep;
		const double TrueServerClock = ClientLocalClock + TrueServerOffsetSec;

		// 驱动真实 FCCB_ClockSync Ping/Pong 状态机与滑窗最小 RTT 滤波
		uint8 NewPingId = 0;
		if (!bInFlightPing && ClockSync.ShouldSendPing(ClientLocalClock, NewPingId))
		{
			const double BaseHalfRtt = 0.020; // 40ms 基线 RTT
			const double UpJitter = Rng.FRandRange(0.0, 0.002);
			const double DownJitter = UpJitter + Rng.FRandRange(-0.0004, 0.0004); // 含微弱非对称抖动
			bInFlightPing = true;
			InFlightPingId = NewPingId;
			InFlightSendTime = ClientLocalClock;
			InFlightServerTimeAtPing = TrueServerClock + BaseHalfRtt + UpJitter;
			InFlightPongArriveTime = ClientLocalClock + (BaseHalfRtt + UpJitter) + (BaseHalfRtt + DownJitter);
		}

		if (bInFlightPing && ClientLocalClock >= InFlightPongArriveTime)
		{
			if (ClockSync.ProcessPong(InFlightPingId, InFlightSendTime, InFlightServerTimeAtPing, InFlightPongArriveTime))
			{
				++CompletedPongs;
			}
			bInFlightPing = false;
		}

		const double EstimatedServerTime = ClockSync.EstimateServerTime(ClientLocalClock, TrueServerClock);

		FCCB_ShotDebugRecord Record;
		Record.ShotId = i + 1;
		Record.ClientRequestTime = static_cast<float>(EstimatedServerTime);
		Record.ServerReceiveTime = static_cast<float>(TrueServerClock);
		Record.RttMs = static_cast<float>(ClockSync.GetSmoothedRTT() * 1000.0);
		Record.bServerHit = true;
		RingBuffer.AddRecord(Record);
	}

	const double FinalTrueServerTime = ClientLocalClock + TrueServerOffsetSec;
	const double FinalEstimatedServerTime = ClockSync.EstimateServerTime(ClientLocalClock, 0.0);
	Result.FinalClockDriftMs = static_cast<float>(FMath::Abs(FinalEstimatedServerTime - FinalTrueServerTime) * 1000.0);
	Result.OverwriteCycleCount = Result.Iterations / Result.BufferCapacity;
	Result.bSuccess = ClockSync.IsSynchronized()
		&& (CompletedPongs > 0)
		&& (Result.FinalClockDriftMs <= 1.0f)
		&& (RingBuffer.Num() == Result.BufferCapacity);

	Result.Summary = FString::Printf(
		TEXT("Iterations=%d, Cycles=%d, Pongs=%d, FinalClockDrift=%.4f ms (Limit<=1.0ms), BufferNum=%d, Success=%s"),
		Result.Iterations, Result.OverwriteCycleCount, CompletedPongs, Result.FinalClockDriftMs, RingBuffer.Num(),
		Result.bSuccess ? TEXT("TRUE") : TEXT("FALSE"));

	return Result;
}
