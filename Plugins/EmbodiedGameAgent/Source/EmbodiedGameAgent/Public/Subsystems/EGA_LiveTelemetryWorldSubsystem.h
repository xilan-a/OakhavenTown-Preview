// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "HAL/CriticalSection.h"
#include "Misc/Guid.h"
#include "Subsystems/WorldSubsystem.h"
#include "TimerManager.h"
#include "Types/EGA_CoreTypes.h"
#include "EGA_LiveTelemetryWorldSubsystem.generated.h"

class IConsoleObject;
class UEGA_AgentComponent;
class UWorld;
struct FEGA_System1LiveDiagnosticSnapshot;

/** Decoupled payload broadcast when an owned item is stolen with zero witnesses (e.g., ground pickup). */
struct EMBODIEDGAMEAGENT_API FEGA_UnseenTheftReport
{
	FName OwnerNPCId = NAME_None;
	FName PropOrActorId = NAME_None;
	FGameplayTag ItemTag;
	FString ItemDisplayName;
	int32 MissingQuantity = 1;
	FVector WorldLocation = FVector::ZeroVector;
	FString SourceKind = TEXT("ground_pickup");
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEGAUnseenTheftReported, UWorld* /*World*/, const FEGA_UnseenTheftReport& /*Report*/);

/**
 * Real-time PIE Observability & Telemetry Stream WorldSubsystem.
 *
 * Designed so an external observer (human QA or AI verification watcher) can monitor every fine-grained
 * NPC state transition live while PIE is running without trying to visually track dozens of NPCs at once:
 *  - Appends immediately flushed single-line JSON events to `Saved/EGA/LivePIE/pie_live_latest.jsonl`
 *    and timestamped `Saved/EGA/LivePIE/pie_session_<SessionTag>.jsonl`.
 *  - Writes a 1Hz rolling full-town state snapshot to `Saved/EGA/LivePIE/pie_live_snapshot.json` covering
 *    all active NPCs (location, gait, posture, Cognitive LOD, vital needs, dual-axis MotionStyle, active tools <= 8,
 *    SmartObject occupation, active ActionPlan queue, facial/viseme state, last speech, memory counts),
 *    world clock/weather, AttentionFocusMode, KV slot usage, and active multi-turn NPC dialogues.
 *  - Exposes console command `EGA.DumpLiveSnapshot` for on-demand forced refresh from Editor/VibeUE MCP.
 */
UCLASS()
class EMBODIEDGAMEAGENT_API UEGA_LiveTelemetryWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UEGA_LiveTelemetryWorldSubsystem* Get(const UObject* WorldContextObject);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Returns the live JSONL stream path (`Saved/EGA/LivePIE/pie_live_latest.jsonl` by default). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|LiveTelemetry")
	FString GetLiveJsonlFilePath() const { return LiveLatestJsonlPath; }

	/** Returns the timestamped session archive JSONL path. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|LiveTelemetry")
	FString GetSessionJsonlFilePath() const { return SessionArchiveJsonlPath; }

	/** Returns the 1Hz rolling full-town JSON snapshot path (`Saved/EGA/LivePIE/pie_live_snapshot.json`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|LiveTelemetry")
	FString GetLiveSnapshotFilePath() const { return LiveSnapshotJsonPath; }

	/** Returns the latest human-readable gameplay logic audit report path (`pie_gameplay_report_latest.txt`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|LiveTelemetry")
	FString GetGameplayAuditReportTxtPath() const { return GameplayReportLatestTxtPath; }

	/** Returns the latest machine-readable gameplay logic audit report path (`pie_gameplay_report_latest.json`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|LiveTelemetry")
	FString GetGameplayAuditReportJsonPath() const { return GameplayReportLatestJsonPath; }

	/** Overrides output directory (used by headless unit tests to keep test files isolated in Saved/Temp). */
	void SetOutputDirectoryOverrideForTesting(const FString& InDirectoryPath);

	/** Enables or disables live disk streaming at runtime. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|LiveTelemetry")
	void SetLiveTelemetryEnabled(bool bInEnabled);

	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|LiveTelemetry")
	bool IsLiveTelemetryEnabled() const { return bLiveTelemetryEnabled; }

	/** Returns total structured telemetry events emitted during this session. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|LiveTelemetry")
	int32 GetTotalEmittedEventCount() const { return TotalEmittedEvents; }

	/** Returns the active session identifier string. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|LiveTelemetry")
	FString GetSessionId() const { return SessionId; }

	// --------------------------------------------------------------------------------------------
	// Structured Fine-Grained Event Emission API
	// --------------------------------------------------------------------------------------------

	void EmitEvent(
		FName EventType,
		FName NPCId,
		const FString& Summary,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>());

	void EmitSensoryAtom(FName NPCId, const FEGA_PhysicalEventAtom& Atom);

	void EmitSystem1Reflex(
		FName NPCId,
		const FEGA_System1LiveDiagnosticSnapshot& Snapshot,
		EEGA_VocalFillerKind TriggeredFiller);

	void EmitMotionStyleChanged(
		FName NPCId,
		const FEGA_ReplicatedMotionStyleState& StyleState,
		const FString& BackendName,
		int32 AnimGenLODLevel = 0,
		float EvalPeriodInFrames = 0.0f);

	void EmitTTSEvent(
		FName NPCId,
		FName SubType,
		EEGA_TTSTier Tier,
		const FString& Detail,
		float LatencyMs = 0.0f,
		int32 PayloadBytes = 0);

	void EmitActionEvent(
		FName NPCId,
		FName SubType,
		const FString& ActionName,
		const FString& Detail);

	void EmitNPCDialogueEvent(
		const FGuid& DialogueSessionId,
		FName SpeakerNPCId,
		FName ListenerNPCId,
		int32 TurnIndex,
		const FString& Topic,
		const FString& Utterance,
		bool bConversationEnded,
		const FString& EndOrGuardReason);

	void EmitAutonomousReflectionEvent(
		FName NPCId,
		const FString& Motivation,
		const FString& NeedsSummary,
		int32 PlannedStepCount,
		const FString& FirstStepSummary);

	void EmitAttentionModeSwitch(
		EEGA_AttentionFocusMode OldMode,
		EEGA_AttentionFocusMode NewMode,
		int32 PausedBackgroundJobs,
		int32 ActiveKVSlots);

	// --------------------------------------------------------------------------------------------
	// Gameplay Functional Logic Diagnostics API (JSONL + [EGA_GameplayDiag] + Audit Report)
	// --------------------------------------------------------------------------------------------

	void EmitGameplayPhaseEvent(
		int32 DayIndex,
		float HourOfDay,
		const FString& PhaseName,
		const FString& Detail);

	void EmitGameplayDecisionEvent(
		FName NPCId,
		const FString& Category,
		const FString& ChosenAction,
		const FString& TargetObjectId,
		const FString& Reason,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>());

	void EmitGameplayDiningEvent(
		FName NPCId,
		const FString& VenueType,
		const FString& ChosenTableId,
		const FString& HomeTableId,
		const FString& TavernTableId,
		float HungerBefore,
		float HungerAfter,
		const FString& PhaseName);

	void EmitGameplayEconomyEvent(
		FName NPCId,
		const FString& SubType,
		const FString& PropId,
		int32 VisualStock,
		int32 MaxStock,
		int32 NIGold,
		int32 VitalGold,
		const FString& Detail,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>());

	void EmitGameplayDoorEvent(
		const FString& DoorId,
		FName ActorId,
		const FString& Action,
		bool bIsOpen,
		const FVector& DoorLocation);

	void EmitGameplayNavEvent(
		FName NPCId,
		const FString& SubType,
		const FString& TargetObjectId,
		bool bIsIndoorTarget,
		float DistanceCm,
		const FString& ResultDetail);

	void EmitGameplayTheftAttempt(
		const FString& Source,
		const FString& PropId,
		const FString& ItemTag,
		bool bIsTheft,
		bool bCrouchShowcase,
		bool bCrouchGasp,
		bool bCrouchMover,
		bool bCrouchChar,
		int32 PaidGold,
		const FVector& Location);

	void EmitGameplayTheftWitnessEval(
		FName WitnessNPCId,
		bool bWitnessed,
		const FString& RejectReason,
		float DistanceCm,
		float FacingDot,
		bool bIsSleeping,
		const FString& LosHitActor,
		float EyeZ,
		float ThiefZ);

	void EmitGameplayCrimeEscalation(
		FName NPCId,
		FName OffenderId,
		const FString& OldLevel,
		const FString& NewLevel,
		const FString& Reason,
		int32 FineGold,
		bool bCalloutUIOpened,
		bool bOption1Available,
		float DistanceCm);

	void EmitGameplayAnomaly(
		const FString& AnomalyType,
		FName NPCId,
		const FString& Detail,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>());

	void EmitGameplaySovereigntyEvent(
		FName NPCId,
		const FString& Category,
		const FString& ToolName,
		const FString& TargetId,
		bool bApproved,
		const FString& Detail,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>());

	/** Global decoupled hook broadcast when an owned item is stolen unseen (0 witnesses) so host directors can log it. */
	static FOnEGAUnseenTheftReported& OnUnseenTheftReported();

	/** Records a SimGAS/CoreGAS combat event (`damage`, `retaliation`, `bystander_assist`, `ko_or_death`) for Section [8]. */
	void EmitGameplayCombatEvent(
		FName NPCId,
		const FString& EventKind,
		FName CounterpartId,
		float DamageAmount,
		float ResultingHealth,
		const FString& Detail,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>());

	/** Records an overnight unseen-theft ledger or dawn audit discovery event (`unseen_logged`, `dawn_discovered`) for Section [8]. */
	void EmitGameplayTheftAuditEvent(
		FName OwnerNPCId,
		const FString& EventKind,
		const FString& ItemIdOrName,
		int32 MissingQuantity,
		int32 DayIndex,
		const FString& Detail,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>());

	/** Records an autonomous NPC-driven emergent world event or PeerDialogue follow-up mutation for Section [9]. */
	void EmitGameplayEmergentEvent(
		FName InitiatorNPCId,
		const FString& EventCategory,
		const FString& ActionName,
		FName TargetNPCOrPropId,
		const FString& Detail,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>());

	/** Records a KCD2-style corpse loot / dead-merchant free-scavenge event (0g cost + carried coins + witness check) for Section [9]. */
	void EmitGameplayCorpseLootEvent(
		FName CorpseNPCId,
		FName PropOrSourceId,
		int32 LootedGoldCoins,
		int32 PaidGoldCost,
		bool bWitnessedCrime,
		const FString& Detail,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>());

	/** Forces an immediate full-world JSON snapshot dump to `pie_live_snapshot.json` and returns the serialized JSON. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|LiveTelemetry")
	FString ForceFlushWorldSnapshotNow(bool bAlsoAppendToJsonl = false);

	/** Writes `pie_gameplay_report_latest.txt` and `pie_gameplay_report_latest.json` (plus timestamped copies) and returns the TXT report. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|LiveTelemetry")
	FString DumpGameplayAuditReportNow();

private:
	struct FNPCActivityAuditBucket
	{
		int32 TotalSamples = 0;
		int32 WorkstationSamples = 0;
		int32 HomeTableSamples = 0;
		int32 TavernSamples = 0;
		int32 BedSamples = 0;
		int32 OtherSmartObjSamples = 0;
		int32 IdleSamples = 0;
		int32 MovingWhilePostureLockedSamples = 0;
		int32 MealsHome = 0;
		int32 MealsTavern = 0;
		int32 MealsOther = 0;
	};

	struct FEconomyAuditBucket
	{
		int32 CraftsProduced = 0;
		int32 CraftsSkippedFull = 0;
		int32 WholesaleSales = 0;
		int32 RestocksOk = 0;
		int32 RestocksFailed = 0;
		int32 ShortageBarks = 0;
		int32 MorningRestocks = 0;
		int32 WalletDesyncCount = 0;
		int32 LastVisualStock = -1;
		int32 LastMaxStock = -1;
		int32 LastNIGold = -1;
		int32 LastVitalGold = -1;
	};

	struct FGameplayAuditAccumulators
	{
		int32 TotalSnapshots = 0;
		int32 DaytimeSnapshots = 0;
		int32 DaytimeClumpedSnapshots = 0;
		int32 PeakCluster600cm = 0;
		double SumAvgInterNPCDistCm = 0.0;
		int32 AvgInterNPCDistSamples = 0;
		int32 TotalMovingWhilePostureLockedFrames = 0;

		TMap<FName, FNPCActivityAuditBucket> PerNPCActivity;
		TMap<FString, int32> DoorActionCounts;
		int32 TotalDoorEvents = 0;

		TMap<FString, int32> NavSubTypeCounts;
		int32 IndoorNavAttempts = 0;
		int32 IndoorNavSuccesses = 0;
		int32 IndoorNavFailures = 0;
		TArray<FString> NavStuckSamples;

		int32 MealTotal = 0;
		int32 MealHomeCount = 0;
		int32 MealTavernCount = 0;
		int32 MealOtherCount = 0;

		TMap<FName, FEconomyAuditBucket> PerNPCEconomy;

		int32 TheftAttemptsTotal = 0;
		int32 TheftResolvedCount = 0;
		int32 TheftPaidPurchaseCount = 0;
		int32 WitnessEvalsTotal = 0;
		int32 WitnessedOkCount = 0;
		TMap<FString, int32> WitnessRejectReasonCounts;
		int32 EscalatedL1Count = 0;
		int32 EscalatedL2Count = 0;
		int32 EscalatedL3Count = 0;
		int32 SurrenderResolvedCount = 0;
		int32 CalloutUIOpenedCount = 0;
		int32 Option1AvailableCount = 0;

		TMap<FString, int32> DecisionCategoryCounts;
		TArray<FString> PhaseTransitions;
		TMap<FString, int32> AnomalyCounts;
		TArray<FString> AnomalyDetails;
		TMap<FString, double> LastAnomalyWorldTimeByKey;

		// Section [7]: Emergent Shop, Commission & Bribe Sovereignty
		int32 SovereigntyTotal = 0;
		int32 SovereigntyApproved = 0;
		int32 SovereigntyRejected = 0;
		int32 ShopOpenCount = 0;
		int32 ShopNegotiationOk = 0;
		int32 ShopNegotiationRejected = 0;
		int32 BackroomRevealOk = 0;
		int32 BackroomRevealRejected = 0;
		int32 CommissionCreated = 0;
		int32 CommissionChecked = 0;
		int32 CommissionDelivered = 0;
		int32 BribeAccepted = 0;
		int32 BribeRefused = 0;
		int32 DirectTradeOk = 0;
		int32 InjectionBlockedCount = 0;
		TArray<FString> SovereigntySamples;

		// Section [8]: SimGAS Combat, Retaliation & Overnight Theft Audit
		int32 CombatEventsTotal = 0;
		int32 CombatDamageEvents = 0;
		double CombatDamageTotal = 0.0;
		int32 CombatRetaliationEvents = 0;
		int32 CombatBystanderAssistEvents = 0;
		int32 CombatKoOrDeathEvents = 0;
		TArray<FString> CombatSamples;

		int32 TheftAuditUnseenLogged = 0;
		int32 TheftAuditDawnDiscovered = 0;
		TArray<FString> TheftAuditSamples;

		// Section [9]: Calendar Rest Days, Corpse Loot & Autonomous Emergent World Events
		int32 EmergentEventsTotal = 0;
		TMap<FString, int32> EmergentCategoryCounts;
		int32 PeerFollowUpActionsExecuted = 0;
		int32 RestDayLeisureTransitions = 0;
		TArray<FString> EmergentEventSamples;

		int32 CorpseLootEventsTotal = 0;
		int32 CorpseLootGoldTotal = 0;
		int32 CorpseLootZeroCostCount = 0;
		int32 CorpseLootWitnessedCrimeCount = 0;
		TArray<FString> CorpseLootSamples;
	};

	void PrepareOutputPaths();
	void AppendJsonLineUnlocked(const FString& CompactJsonLine);
	void TickPeriodicSnapshot();
	FString BuildFullWorldSnapshotJson();
	void EmitGameplayAnomalyRateLimited(
		const FString& AnomalyType,
		FName NPCId,
		const FString& Detail,
		double MinIntervalSeconds = 6.0,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>());
	static FString EscapeJsonString(const FString& Input);

	mutable FCriticalSection WriteMutex;
	FString OutputDirectoryOverride;
	FString SessionId;
	FString LiveLatestJsonlPath;
	FString SessionArchiveJsonlPath;
	FString LiveSnapshotJsonPath;
	FString GameplayReportLatestTxtPath;
	FString GameplayReportLatestJsonPath;
	FString GameplayReportArchiveTxtPath;
	FString GameplayReportArchiveJsonPath;
	bool bLiveTelemetryEnabled = true;
	bool bSessionHeaderWritten = false;
	int32 TotalEmittedEvents = 0;
	int32 SnapshotCounter = 0;
	FTimerHandle SnapshotTimerHandle;
	IConsoleObject* DumpSnapshotConsoleCommand = nullptr;
	IConsoleObject* DumpGameplayReportConsoleCommand = nullptr;
	FGameplayAuditAccumulators AuditStats;
};
