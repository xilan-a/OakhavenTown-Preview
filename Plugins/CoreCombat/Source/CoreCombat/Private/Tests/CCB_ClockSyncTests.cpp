#include "Misc/AutomationTest.h"
#include "Types/CCB_CombatTypes.h"
#include "Components/CCB_CombatComponent.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ClockSyncWrapAroundTest,
	"CoreCombat.ClockSync.WrapAround",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ClockSyncWrapAroundTest::RunTest(const FString& Parameters)
{
	// 1. Basic conversions
	const double TestSeconds = 123.456;
	const uint32 Ms = CCB_SecondsToMs(TestSeconds);
	TestEqual(TEXT("Seconds to Ms"), Ms, 123456u);
	const double RecoveredSeconds = CCB_MsToSeconds(Ms);
	TestNearlyEqual(TEXT("Ms to Seconds"), RecoveredSeconds, 123.456, 1e-4);

	// 2. Simple delta
	TestEqual(TEXT("Delta simple positive"), CCB_TimeDeltaMs(1050, 1000), 50);
	TestEqual(TEXT("Delta simple negative"), CCB_TimeDeltaMs(1000, 1050), -50);
	TestEqual(TEXT("Delta identical"), CCB_TimeDeltaMs(5000, 5000), 0);

	// 3. Wrap-around boundary test near UINT32_MAX
	// TimeB is near max (e.g. 0xFFFFFFF0 = 4294967280), TimeA has wrapped to 10
	const uint32 TimeNearMax = 0xFFFFFFF0u;
	const uint32 TimeWrapped = 10u;
	// The true elapsed duration across the boundary is (UINT32_MAX - TimeNearMax + 1) + 10 = 16 + 10 = 26 ms
	const int32 DeltaAcrossBoundary = CCB_TimeDeltaMs(TimeWrapped, TimeNearMax);
	TestEqual(TEXT("Wrap around forward delta"), DeltaAcrossBoundary, 26);
	TestTrue(TEXT("Wrapped time is newer"), CCB_TimeIsNewer(TimeWrapped, TimeNearMax));
	TestFalse(TEXT("Wrapped time is not older"), CCB_TimeIsOlder(TimeWrapped, TimeNearMax));

	// Reverse direction across boundary
	const int32 DeltaReverseBoundary = CCB_TimeDeltaMs(TimeNearMax, TimeWrapped);
	TestEqual(TEXT("Wrap around reverse delta"), DeltaReverseBoundary, -26);
	TestTrue(TEXT("Near max time is older than wrapped"), CCB_TimeIsOlder(TimeNearMax, TimeWrapped));
	TestFalse(TEXT("Near max time is not newer than wrapped"), CCB_TimeIsNewer(TimeNearMax, TimeWrapped));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ClockSyncJitterAndDelayTest,
	"CoreCombat.ClockSync.JitterAndDelay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ClockSyncJitterAndDelayTest::RunTest(const FString& Parameters)
{
	FCCB_ClockSync ClockSync;
	ClockSync.Reset();
	TestFalse(TEXT("Initial sync state is false"), ClockSync.IsSynchronized());

	// True simulation parameters:
	// True server clock runs 1500.0 seconds ahead of client monotonic clock
	const double TrueServerOffset = 1500.0;
	// Base one-way trip delay = 40ms (Base RTT = 80ms)
	const double BaseOneWayDelay = 0.040;

	// Jitter sequence for 12 probes (ms added to one-way delays)
	const double OutboundJitter[] = { 0.005, 0.020, 0.001, 0.035, 0.002, 0.015, 0.040, 0.003, 0.025, 0.001, 0.010, 0.002 };
	const double InboundJitter[]  = { 0.008, 0.015, 0.002, 0.030, 0.001, 0.022, 0.035, 0.002, 0.020, 0.003, 0.012, 0.001 };
	const int32 ProbeCount = UE_ARRAY_COUNT(OutboundJitter);

	double CurrentClientTime = 100.0;

	for (int32 i = 0; i < ProbeCount; ++i)
	{
		uint8 PingId = 0;
		const bool bShouldSend = ClockSync.ShouldSendPing(CurrentClientTime, PingId);
		TestTrue(TEXT("Should send ping"), bShouldSend);

		const double T1 = CurrentClientTime;
		// Simulated network transit to server
		const double T2 = T1 + BaseOneWayDelay + OutboundJitter[i] + TrueServerOffset;
		// Server immediately replies (T2 == T3)
		const double T3 = T2;
		// Simulated network transit back to client
		const double T4 = T1 + BaseOneWayDelay + OutboundJitter[i] + BaseOneWayDelay + InboundJitter[i];

		const bool bSuccess = ClockSync.ProcessPong(PingId, T1, T3, T4);
		TestTrue(TEXT("ProcessPong should succeed"), bSuccess);

		// Advance local time for next probe (using margin to comfortably exceed interval)
		CurrentClientTime += (i + 1 < FCCB_ClockSync::InitialFastSampleTarget)
			? (FCCB_ClockSync::FastSampleInterval + 0.01)
			: (FCCB_ClockSync::RegularSampleInterval + 0.05);
	}

	TestTrue(TEXT("Clock is synchronized"), ClockSync.IsSynchronized());
	TestEqual(TEXT("Sample count saturated at MaxSampleCount"), ClockSync.GetSampleCount(), FCCB_ClockSync::MaxSampleCount);

	// The minimum RTT sample was selected from the window.
	// Best one-way jitter is around 1ms outbound + 2ms inbound = 3ms total jitter -> RTT = 83ms.
	// The estimation error must be within (MaxRTTJitter / 2 + 1ms)
	const double EstimatedServerTime = ClockSync.EstimateServerTime(CurrentClientTime);
	const double TrueServerTime = CurrentClientTime + TrueServerOffset;
	const double EstimationError = FMath::Abs(EstimatedServerTime - TrueServerTime);

	// Estimation error should be well under 5ms
	TestTrue(TEXT("Estimation error is tightly bounded (< 0.005s)"), EstimationError < 0.005);
	TestTrue(TEXT("Smoothed RTT is positive and realistic"), ClockSync.GetSmoothedRTT() > 0.080 && ClockSync.GetSmoothedRTT() < 0.160);
	TestTrue(TEXT("Uncertainty is positive and realistic"), ClockSync.GetClockSyncUncertainty() > 0.035 && ClockSync.GetClockSyncUncertainty() < 0.060);

	// Now inject a massive latency spike / stall probe (500ms RTT)
	// Min-RTT filter MUST discard this spike from affecting the offset!
	const double PreSpikeOffset = ClockSync.GetSmoothedOffset();
	{
		const uint8 SpikePingId = 99;
		const double SpikeT1 = CurrentClientTime;
		const double SpikeT3 = SpikeT1 + 0.250 + TrueServerOffset; // 250ms outbound
		const double SpikeT4 = SpikeT1 + 0.500; // 500ms total RTT
		ClockSync.RegisterPingSent(SpikePingId, SpikeT1);
		TestTrue(TEXT("Registered spike ping accepted by ProcessPong"), ClockSync.ProcessPong(SpikePingId, SpikeT1, SpikeT3, SpikeT4));
	}
	const double PostSpikeOffset = ClockSync.GetSmoothedOffset();
	const double OffsetDriftFromSpike = FMath::Abs(PostSpikeOffset - PreSpikeOffset);

	// The spike sample should NOT contaminate the best offset since its RTT (500ms) is far greater than the window minimum (~83ms)
	TestTrue(TEXT("Latency spike did not contaminate smoothed offset (< 0.001s drift)"), OffsetDriftFromSpike < 0.001);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ClockSyncLongRunSimulationTest,
	"CoreCombat.ClockSync.LongRunSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ClockSyncLongRunSimulationTest::RunTest(const FString& Parameters)
{
	FCCB_ClockSync ClockSync;
	ClockSync.Reset();

	// Simulate 48 hours of run time: 48 * 3600 = 172800.0 seconds
	const double StartLocalTime = 172800.0;
	const double TrueServerOffset = 86400.0; // Server is 24 hours offset
	const double FixedOneWayDelay = 0.030; // 30ms

	double LocalTime = StartLocalTime;
	for (int32 i = 0; i < 50; ++i)
	{
		uint8 PingId = 0;
		ClockSync.ShouldSendPing(LocalTime, PingId);

		const double T1 = LocalTime;
		const double T3 = T1 + FixedOneWayDelay + TrueServerOffset;
		const double T4 = T1 + FixedOneWayDelay * 2.0;

		ClockSync.ProcessPong(PingId, T1, T3, T4);
		LocalTime += 1.5;
	}

	TestTrue(TEXT("Synchronized after 48h simulation"), ClockSync.IsSynchronized());

	const double Estimated = ClockSync.EstimateServerTime(LocalTime);
	const double Expected = LocalTime + TrueServerOffset;
	const double AbsDiff = FMath::Abs(Estimated - Expected);

	// High precision double accuracy remains intact after 48h simulation (< 1e-4 seconds)
	TestTrue(TEXT("Double precision remains exact after 48h simulation (< 0.1ms error)"), AbsDiff < 1e-4);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_CombatComponentClockSyncFacadeTest,
	"CoreCombat.ClockSync.CombatComponentFacade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_CombatComponentClockSyncFacadeTest::RunTest(const FString& Parameters)
{
	UCCB_CombatComponent* Component = NewObject<UCCB_CombatComponent>(GetTransientPackage());
	if (!Component) return false;

	// Without world and authority, fallback should not crash and return 0.0
	const double FallbackTime = Component->GetSynchronizedServerTimeSeconds();
	TestEqual(TEXT("No world fallback time is 0.0"), FallbackTime, 0.0);

	// ClockSync accessor should be accessible
	FCCB_ClockSync& Sync = Component->GetClockSync();
	TestFalse(TEXT("Fresh component clock sync is not synchronized"), Sync.IsSynchronized());

	// Manually inject a synchronized state (must register matching ping before ProcessPong)
	Sync.RegisterPingSent(1, 10.0);
	TestTrue(TEXT("Registered ping accepted by ProcessPong"), Sync.ProcessPong(1, 10.0, 20.05, 10.1));
	TestTrue(TEXT("Component clock sync receives pong"), Sync.IsSynchronized());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
