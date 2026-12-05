// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Debug/CCB_NetDebugTypes.h"

/**
 * 1. 环形发射缓冲容量与溢出覆盖测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_NetDebugRingBufferTest, "CoreCombat.NetDebug.RingBufferCapacityAndOverflow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_NetDebugRingBufferTest::RunTest(const FString& Parameters)
{
	FCCB_ShotRingBuffer RingBuffer(4);
	TestEqual(TEXT("Initial count is 0"), RingBuffer.Num(), 0);
	TestEqual(TEXT("Capacity is 4"), RingBuffer.Capacity(), 4);

	// 写入 6 条记录 (ShotId: 1..6)
	for (int64 i = 1; i <= 6; ++i)
	{
		FCCB_ShotDebugRecord Rec;
		Rec.ShotId = i;
		RingBuffer.AddRecord(Rec);
	}

	TestEqual(TEXT("Count clamped at capacity 4"), RingBuffer.Num(), 4);

	TArray<FCCB_ShotDebugRecord> Recent = RingBuffer.GetRecentRecords(4);
	TestEqual(TEXT("Fetched 4 recent records"), Recent.Num(), 4);

	// 最近记录应为 6, 5, 4, 3 (最旧的 1, 2 已被环绕覆盖)
	TestEqual(TEXT("Most recent is 6"), Recent[0].ShotId, (int64)6);
	TestEqual(TEXT("Second is 5"), Recent[1].ShotId, (int64)5);
	TestEqual(TEXT("Third is 4"), Recent[2].ShotId, (int64)4);
	TestEqual(TEXT("Fourth is 3"), Recent[3].ShotId, (int64)3);

	RingBuffer.Clear();
	TestEqual(TEXT("Cleared count is 0"), RingBuffer.Num(), 0);

	return true;
}

/**
 * 2. 遥测统计与滚动误判率测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_NetDebugTelemetryTest, "CoreCombat.NetDebug.TelemetryAndMisprediction", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_NetDebugTelemetryTest::RunTest(const FString& Parameters)
{
	FCCB_NetCombatTelemetry Telemetry;

	// 记录 8 次双端命中
	for (int32 i = 0; i < 8; ++i)
	{
		FCCB_ShotDebugRecord HitRec;
		HitRec.bClientPredictedHit = true;
		HitRec.bServerHit = true;
		Telemetry.RecordShot(HitRec);
	}

	// 记录 2 次客户端预测命中但服务器未命中 (Misprediction)
	for (int32 i = 0; i < 2; ++i)
	{
		FCCB_ShotDebugRecord MisRec;
		MisRec.bClientPredictedHit = true;
		MisRec.bServerHit = false;
		MisRec.RejectionReason = ECCB_ValidationRejectionReason::TimeError;
		Telemetry.RecordShot(MisRec);
	}

	TestEqual(TEXT("Total shots is 10"), Telemetry.TotalShots, 10);
	TestEqual(TEXT("Client predicted hits is 10"), Telemetry.ClientPredictedHits, 10);
	TestEqual(TEXT("Server confirmed hits is 8"), Telemetry.ServerConfirmedHits, 8);
	TestEqual(TEXT("Mispredictions count is 2"), Telemetry.MispredictionCount, 2);
	TestNearlyEqual(TEXT("Misprediction rate is 20%"), Telemetry.RollingMispredictionRate, 0.20f, 1e-4f);

	TestTrue(TEXT("Rejection histogram recorded TimeError"), Telemetry.RejectionHistogram.Contains(ECCB_ValidationRejectionReason::TimeError));
	TestEqual(TEXT("TimeError count is 2"), Telemetry.RejectionHistogram[ECCB_ValidationRejectionReason::TimeError], 2);

	return true;
}

/**
 * 3. 调试记录 JSON 导出测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_NetDebugJsonDumpTest, "CoreCombat.NetDebug.JsonDumpValidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_NetDebugJsonDumpTest::RunTest(const FString& Parameters)
{
	FCCB_ShotRingBuffer RingBuffer(10);
	FCCB_ShotDebugRecord Rec;
	Rec.ShotId = 1001;
	Rec.DiscrepancyCm = 4.25f;
	Rec.RewindDeltaMs = 85.5f;
	Rec.bServerHit = true;
	Rec.RejectionReason = ECCB_ValidationRejectionReason::None;
	RingBuffer.AddRecord(Rec);

	FString Json = RingBuffer.DumpToJson();
	TestTrue(TEXT("Contains TotalCount:1"), Json.Contains(TEXT("\"TotalCount\":1")));
	TestTrue(TEXT("Contains ShotId:1001"), Json.Contains(TEXT("\"ShotId\":1001")));
	TestTrue(TEXT("Contains DiscrepancyCm:4.25"), Json.Contains(TEXT("\"DiscrepancyCm\":4.25")));

	return true;
}

/**
 * 4. 人为注入 50ms 时钟偏差检测测试 (Gate-3 验收项)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_NetDebugClockDriftTest, "CoreCombat.NetDebug.ClockDriftDetection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_NetDebugClockDriftTest::RunTest(const FString& Parameters)
{
	FCCB_ShotDebugRecord NormalRecord;
	NormalRecord.RttMs = 60.0f; // 单向预期 30ms
	NormalRecord.ClientRequestTime = 10.000f;
	NormalRecord.ServerReceiveTime = 10.030f; // 实际单向 30ms -> 0ms 偏差

	float DetectedDriftMs = 0.0f;
	bool bDriftExceeded = FCCB_ShotReplayValidator::DetectClockDrift(NormalRecord, 20.0f, DetectedDriftMs);
	TestFalse(TEXT("Normal latency has no drift"), bDriftExceeded);
	TestNearlyEqual(TEXT("Detected drift is ~0ms"), DetectedDriftMs, 0.0f, 1e-3f);

	// 人为注入 50ms 时钟偏差 (ServerReceiveTime 相对延迟 80ms)
	FCCB_ShotDebugRecord ShiftedRecord = NormalRecord;
	ShiftedRecord.ServerReceiveTime = 10.080f; // 实际单向耗时 80ms -> 漂移 50ms

	bDriftExceeded = FCCB_ShotReplayValidator::DetectClockDrift(ShiftedRecord, 20.0f, DetectedDriftMs);
	TestTrue(TEXT("50ms clock shift accurately detected"), bDriftExceeded);
	TestNearlyEqual(TEXT("Detected drift equals exactly 50ms"), DetectedDriftMs, 50.0f, 1e-3f);

	return true;
}

/**
 * 5. Gate-3 终验关键项：发射记录确定性重放对账 (独立重算几何/时间/包围盒并拦截篡改)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_NetDebugReplayParityTest, "CoreCombat.NetDebug.DeterministicReplayParity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_NetDebugReplayParityTest::RunTest(const FString& Parameters)
{
	FCCB_ShotDebugRecord SourceRecord;
	SourceRecord.ShotId = 888;
	SourceRecord.ClientRequestTime = 5.0f;
	SourceRecord.ServerReceiveTime = 5.045f;
	SourceRecord.RewindTime = 5.015f;
	SourceRecord.RewindDeltaMs = 30.0f;
	SourceRecord.ClientHitPoint = FVector(100.0f, 50.0f, 20.0f);
	SourceRecord.ServerHitPoint = FVector(102.0f, 51.0f, 20.5f);
	SourceRecord.ServerRewindBox = FBox(FVector(80.0f, 30.0f, 0.0f), FVector(120.0f, 70.0f, 40.0f));
	SourceRecord.DiscrepancyCm = static_cast<float>(FVector::Dist(SourceRecord.ClientHitPoint, SourceRecord.ServerHitPoint));
	SourceRecord.bServerHit = true;
	SourceRecord.RejectionReason = ECCB_ValidationRejectionReason::None;

	// 1. 合法记录：独立重算两次完全确定性一致
	FCCB_ShotDebugRecord Replay1;
	const bool bSuccess1 = FCCB_ShotReplayValidator::ReplayShot(SourceRecord, Replay1);
	TestTrue(TEXT("First replay successful and valid"), bSuccess1);

	FCCB_ShotDebugRecord Replay2;
	const bool bSuccess2 = FCCB_ShotReplayValidator::ReplayShot(SourceRecord, Replay2);
	TestTrue(TEXT("Second replay successful and valid"), bSuccess2);

	TestEqual(TEXT("ShotId matches"), Replay1.ShotId, Replay2.ShotId);
	TestNearlyEqual(TEXT("DiscrepancyCm matches"), Replay1.DiscrepancyCm, Replay2.DiscrepancyCm, 1e-5f);
	TestNearlyEqual(TEXT("RewindDeltaMs matches"), Replay1.RewindDeltaMs, Replay2.RewindDeltaMs, 1e-5f);
	TestEqual(TEXT("RejectionReason matches"), Replay1.RejectionReason, Replay2.RejectionReason);
	TestEqual(TEXT("bServerHit matches"), Replay1.bServerHit, Replay2.bServerHit);

	// 2. 反例：篡改 DiscrepancyCm 或将命中点移出 ServerRewindBox 时，ReplayShot 必须报错返回 false
	FCCB_ShotDebugRecord TamperedDist = SourceRecord;
	TamperedDist.DiscrepancyCm = 999.0f;
	FCCB_ShotDebugRecord TamperedOut;
	TestFalse(TEXT("Tampered DiscrepancyCm must fail replay validation"), FCCB_ShotReplayValidator::ReplayShot(TamperedDist, TamperedOut));

	FCCB_ShotDebugRecord OutsideBox = SourceRecord;
	OutsideBox.ServerHitPoint = FVector(500.0f, 500.0f, 500.0f);
	OutsideBox.DiscrepancyCm = static_cast<float>(FVector::Dist(OutsideBox.ClientHitPoint, OutsideBox.ServerHitPoint));
	TestFalse(TEXT("Hit point outside ServerRewindBox must fail replay validation"), FCCB_ShotReplayValidator::ReplayShot(OutsideBox, TamperedOut));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
