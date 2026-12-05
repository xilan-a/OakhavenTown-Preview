// Copyright Cooker Project. All Rights Reserved.

#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"

#include "Animation/EGA_NPCAnimInstance.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EmbodiedGameAgent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"

namespace EGA_LiveTelemetryInternal
{
	static FString GaitToString(EEGA_MovementGait Gait)
	{
		switch (Gait)
		{
		case EEGA_MovementGait::Run:	return TEXT("Run");
		case EEGA_MovementGait::Sneak:	return TEXT("Sneak");
		case EEGA_MovementGait::Walk:
		default:						return TEXT("Walk");
		}
	}

	static FString PostureToString(EEGA_NPCPosture Posture)
	{
		switch (Posture)
		{
		case EEGA_NPCPosture::Sitting:		return TEXT("Sitting");
		case EEGA_NPCPosture::Sleeping:		return TEXT("Sleeping");
		case EEGA_NPCPosture::Crouching:	return TEXT("Crouching");
		case EEGA_NPCPosture::Working:		return TEXT("Working");
		case EEGA_NPCPosture::Leaning:		return TEXT("Leaning");
		case EEGA_NPCPosture::Standing:
		default:							return TEXT("Standing");
		}
	}

	static FString LODToString(EEGA_CognitiveLOD LOD)
	{
		switch (LOD)
		{
		case EEGA_CognitiveLOD::LOD0_HeroFocus:				return TEXT("LOD0_HeroFocus");
		case EEGA_CognitiveLOD::LOD1_DirectorBystander:		return TEXT("LOD1_DirectorBystander");
		case EEGA_CognitiveLOD::LOD2_SymbolicBackground:	return TEXT("LOD2_SymbolicBackground");
		case EEGA_CognitiveLOD::LOD3_MassCrowd:				return TEXT("LOD3_MassCrowd");
		case EEGA_CognitiveLOD::LOD_SleepIdleQueue:			return TEXT("LOD_SleepIdleQueue");
		default:											return TEXT("Unknown");
		}
	}

	static FString TTSTierToString(EEGA_TTSTier Tier)
	{
		switch (Tier)
		{
		case EEGA_TTSTier::GatewayOpus:			return TEXT("GatewayOpus");
		case EEGA_TTSTier::LocalLightweight:	return TEXT("LocalLightweight");
		case EEGA_TTSTier::PreRecordedFiller:	return TEXT("PreRecordedFiller");
		default:								return TEXT("Unknown");
		}
	}

	static FString AttentionModeToString(EEGA_AttentionFocusMode Mode)
	{
		return Mode == EEGA_AttentionFocusMode::PlayerDialogueFocus
			? TEXT("PlayerDialogueFocus")
			: TEXT("AmbientWorldFocus");
	}

	static FString VocalFillerToString(EEGA_VocalFillerKind Kind)
	{
		switch (Kind)
		{
		case EEGA_VocalFillerKind::GaspSurprise:	return TEXT("GaspSurprise");
		case EEGA_VocalFillerKind::ScoffAnger:		return TEXT("ScoffAnger");
		case EEGA_VocalFillerKind::SighSadness:		return TEXT("SighSadness");
		case EEGA_VocalFillerKind::CoughGuilt:		return TEXT("CoughGuilt");
		case EEGA_VocalFillerKind::ThinkHmm:		return TEXT("ThinkHmm");
		case EEGA_VocalFillerKind::ChuckleJoy:		return TEXT("ChuckleJoy");
		case EEGA_VocalFillerKind::AlertHuh:		return TEXT("AlertHuh");
		case EEGA_VocalFillerKind::None:
		default:									return TEXT("None");
		}
	}

	static FString SerializeJsonObjectCompact(const TSharedRef<FJsonObject>& Obj)
	{
		FString OutJson;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutJson);
		FJsonSerializer::Serialize(Obj, Writer);
		return OutJson;
	}
}

UEGA_LiveTelemetryWorldSubsystem* UEGA_LiveTelemetryWorldSubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	const UWorld* World = WorldContextObject->GetWorld();
	if (!IsValid(World)) return nullptr;
	return World->GetSubsystem<UEGA_LiveTelemetryWorldSubsystem>();
}

bool UEGA_LiveTelemetryWorldSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	if (!IsValid(World)) return false;
	return World->IsGameWorld() || GIsAutomationTesting;
}

void UEGA_LiveTelemetryWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	SessionId = FString::Printf(TEXT("%s_%s"), *FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S")), *FGuid::NewGuid().ToString(EGuidFormats::Short).Left(6));
	PrepareOutputPaths();

	const UWorld* World = GetWorld();
	if (IsValid(World) && World->IsGameWorld())
	{
		TWeakObjectPtr<UEGA_LiveTelemetryWorldSubsystem> WeakThis(this);
		if (!DumpSnapshotConsoleCommand
			&& !IConsoleManager::Get().FindConsoleObject(TEXT("EGA.DumpLiveSnapshot")))
		{
			DumpSnapshotConsoleCommand = IConsoleManager::Get().RegisterConsoleCommand(
				TEXT("EGA.DumpLiveSnapshot"),
				TEXT("Forces an immediate EGA Live PIE telemetry snapshot flush to Saved/EGA/LivePIE/pie_live_snapshot.json"),
				FConsoleCommandDelegate::CreateLambda([WeakThis]()
				{
					if (UEGA_LiveTelemetryWorldSubsystem* StrongThis = WeakThis.Get())
					{
						StrongThis->ForceFlushWorldSnapshotNow(/*bAlsoAppendToJsonl=*/true);
					}
				}),
				ECVF_Default);
		}
		if (!DumpGameplayReportConsoleCommand
			&& !IConsoleManager::Get().FindConsoleObject(TEXT("EGA.DumpGameplayReport")))
		{
			DumpGameplayReportConsoleCommand = IConsoleManager::Get().RegisterConsoleCommand(
				TEXT("EGA.DumpGameplayReport"),
				TEXT("Writes a human-readable and JSON gameplay functional audit report to Saved/EGA/LivePIE/pie_gameplay_report_latest.{txt,json}"),
				FConsoleCommandDelegate::CreateLambda([WeakThis]()
				{
					if (UEGA_LiveTelemetryWorldSubsystem* StrongThis = WeakThis.Get())
					{
						StrongThis->DumpGameplayAuditReportNow();
					}
				}),
				ECVF_Default);
		}
	}
}

void UEGA_LiveTelemetryWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (!InWorld.IsGameWorld() || InWorld.GetNetMode() == NM_Client) return;

	PrepareOutputPaths();
	if (bLiveTelemetryEnabled)
	{
		// Truncate pie_live_latest.jsonl cleanly at the start of every PIE session so watchers never mix old runs.
		{
			FScopeLock Lock(&WriteMutex);
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(LiveLatestJsonlPath), true);
			FFileHelper::SaveStringToFile(TEXT(""), *LiveLatestJsonlPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			bSessionHeaderWritten = true;
		}

		TMap<FString, FString> Fields;
		Fields.Add(TEXT("map"), InWorld.GetMapName());
		Fields.Add(TEXT("session_id"), SessionId);
		Fields.Add(TEXT("snapshot_path"), LiveSnapshotJsonPath);
		EmitEvent(TEXT("session_start"), NAME_None, FString::Printf(TEXT("PIE session started on %s"), *InWorld.GetMapName()), Fields);
		ForceFlushWorldSnapshotNow(/*bAlsoAppendToJsonl=*/true);

		InWorld.GetTimerManager().SetTimer(
			SnapshotTimerHandle,
			this,
			&UEGA_LiveTelemetryWorldSubsystem::TickPeriodicSnapshot,
			1.0f,
			/*inbLoop=*/true);
	}
}

void UEGA_LiveTelemetryWorldSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SnapshotTimerHandle);
	}

	if (bLiveTelemetryEnabled && (bSessionHeaderWritten || TotalEmittedEvents > 0))
	{
		EmitEvent(TEXT("session_end"), NAME_None, TEXT("PIE session ended"));
		ForceFlushWorldSnapshotNow(/*bAlsoAppendToJsonl=*/false);
		DumpGameplayAuditReportNow();
	}

	if (DumpSnapshotConsoleCommand)
	{
		if (IConsoleManager::Get().FindConsoleObject(TEXT("EGA.DumpLiveSnapshot")) == DumpSnapshotConsoleCommand)
		{
			IConsoleManager::Get().UnregisterConsoleObject(DumpSnapshotConsoleCommand);
		}
		DumpSnapshotConsoleCommand = nullptr;
	}
	if (DumpGameplayReportConsoleCommand)
	{
		if (IConsoleManager::Get().FindConsoleObject(TEXT("EGA.DumpGameplayReport")) == DumpGameplayReportConsoleCommand)
		{
			IConsoleManager::Get().UnregisterConsoleObject(DumpGameplayReportConsoleCommand);
		}
		DumpGameplayReportConsoleCommand = nullptr;
	}

	Super::Deinitialize();
}

void UEGA_LiveTelemetryWorldSubsystem::SetOutputDirectoryOverrideForTesting(const FString& InDirectoryPath)
{
	FScopeLock Lock(&WriteMutex);
	OutputDirectoryOverride = InDirectoryPath;
	PrepareOutputPaths();
}

void UEGA_LiveTelemetryWorldSubsystem::SetLiveTelemetryEnabled(bool bInEnabled)
{
	bLiveTelemetryEnabled = bInEnabled;
}

void UEGA_LiveTelemetryWorldSubsystem::PrepareOutputPaths()
{
	const FString BaseDir = !OutputDirectoryOverride.IsEmpty()
		? OutputDirectoryOverride
		: FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("EGA"), TEXT("LivePIE"));
	LiveLatestJsonlPath = FPaths::Combine(BaseDir, TEXT("pie_live_latest.jsonl"));
	SessionArchiveJsonlPath = FPaths::Combine(BaseDir, FString::Printf(TEXT("pie_session_%s.jsonl"), *SessionId));
	LiveSnapshotJsonPath = FPaths::Combine(BaseDir, TEXT("pie_live_snapshot.json"));
	GameplayReportLatestTxtPath = FPaths::Combine(BaseDir, TEXT("pie_gameplay_report_latest.txt"));
	GameplayReportLatestJsonPath = FPaths::Combine(BaseDir, TEXT("pie_gameplay_report_latest.json"));
	GameplayReportArchiveTxtPath = FPaths::Combine(BaseDir, FString::Printf(TEXT("pie_gameplay_report_%s.txt"), *SessionId));
	GameplayReportArchiveJsonPath = FPaths::Combine(BaseDir, FString::Printf(TEXT("pie_gameplay_report_%s.json"), *SessionId));
}

void UEGA_LiveTelemetryWorldSubsystem::AppendJsonLineUnlocked(const FString& CompactJsonLine)
{
	if (LiveLatestJsonlPath.IsEmpty()) PrepareOutputPaths();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(LiveLatestJsonlPath), true);

	const FString LineWithNewline = CompactJsonLine + TEXT("\r\n");
	FFileHelper::SaveStringToFile(
		LineWithNewline,
		*LiveLatestJsonlPath,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&IFileManager::Get(),
		FILEWRITE_Append);

	if (!SessionArchiveJsonlPath.IsEmpty())
	{
		FFileHelper::SaveStringToFile(
			LineWithNewline,
			*SessionArchiveJsonlPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
			&IFileManager::Get(),
			FILEWRITE_Append);
	}
}

void UEGA_LiveTelemetryWorldSubsystem::EmitEvent(
	FName EventType,
	FName NPCId,
	const FString& Summary,
	const TMap<FString, FString>& ExtraFields)
{
	if (!bLiveTelemetryEnabled) return;
	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine) return;

	const UWorld* World = GetWorld();
	const double WorldTime = IsValid(World) ? World->GetTimeSeconds() : 0.0;

	const TSharedRef<FJsonObject> RootObj = MakeShared<FJsonObject>();
	RootObj->SetStringField(TEXT("utc"), FDateTime::UtcNow().ToIso8601());
	RootObj->SetNumberField(TEXT("world_sec"), WorldTime);
	RootObj->SetStringField(TEXT("session_id"), SessionId);
	RootObj->SetStringField(TEXT("event_type"), EventType.ToString());
	RootObj->SetStringField(TEXT("npc_id"), NPCId.IsNone() ? TEXT("") : NPCId.ToString());
	RootObj->SetStringField(TEXT("summary"), Summary);

	if (!ExtraFields.IsEmpty())
	{
		const TSharedRef<FJsonObject> FieldsObj = MakeShared<FJsonObject>();
		for (const TPair<FString, FString>& Pair : ExtraFields)
		{
			FieldsObj->SetStringField(Pair.Key, Pair.Value);
		}
		RootObj->SetObjectField(TEXT("fields"), FieldsObj);
	}

	const FString JsonLine = EGA_LiveTelemetryInternal::SerializeJsonObjectCompact(RootObj);
	FScopeLock Lock(&WriteMutex);
	AppendJsonLineUnlocked(JsonLine);
	++TotalEmittedEvents;
}

void UEGA_LiveTelemetryWorldSubsystem::EmitSensoryAtom(FName NPCId, const FEGA_PhysicalEventAtom& Atom)
{
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("instigator"), Atom.InstigatorId.ToString());
	Fields.Add(TEXT("verb"), Atom.VerbTag.ToString());
	Fields.Add(TEXT("target"), Atom.TargetId.ToString());
	Fields.Add(TEXT("location"), Atom.LocationTag.ToString());
	Fields.Add(TEXT("weight"), FString::Printf(TEXT("%.2f"), FEGA_EpistemicWeights::GetSourceWeight(Atom.SourceType)));
	EmitEvent(TEXT("sensory_atom"), NPCId, Atom.FormatAtomCompact(), Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitSystem1Reflex(
	FName NPCId,
	const FEGA_System1LiveDiagnosticSnapshot& Snapshot,
	EEGA_VocalFillerKind TriggeredFiller)
{
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("source"), Snapshot.System1SourceLabel);
	Fields.Add(TEXT("latency_ms"), FString::Printf(TEXT("%.2f"), Snapshot.LatencyMs));
	Fields.Add(TEXT("jailbreak"), FString::Printf(TEXT("%.2f"), Snapshot.JailbreakScore));
	Fields.Add(TEXT("offense"), FString::Printf(TEXT("%.2f"), Snapshot.OffenseScore));
	Fields.Add(TEXT("mounted_skill"), Snapshot.MountedSkillTag.ToString());
	Fields.Add(TEXT("vocal_filler"), EGA_LiveTelemetryInternal::VocalFillerToString(TriggeredFiller));
	Fields.Add(TEXT("pre_ttft_triggered"), Snapshot.bTriggeredPreTTFTEmbodiment ? TEXT("true") : TEXT("false"));
	EmitEvent(TEXT("system1_reflex"), NPCId, FString::Printf(TEXT("S1 %.1fms filler=%s skill=%s"), Snapshot.LatencyMs, *EGA_LiveTelemetryInternal::VocalFillerToString(TriggeredFiller), *Snapshot.MountedSkillTag.ToString()), Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitMotionStyleChanged(
	FName NPCId,
	const FEGA_ReplicatedMotionStyleState& StyleState,
	const FString& BackendName,
	int32 AnimGenLODLevel,
	float EvalPeriodInFrames)
{
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("backend"), BackendName);
	Fields.Add(TEXT("archetype"), StyleState.ArchetypeStyleTag.ToString());
	Fields.Add(TEXT("mood"), StyleState.MoodStyleTag.ToString());
	Fields.Add(TEXT("states"), StyleState.StateOverlayTags.ToStringSimple());
	Fields.Add(TEXT("gait"), EGA_LiveTelemetryInternal::GaitToString(StyleState.MovementGait));
	Fields.Add(TEXT("posture"), EGA_LiveTelemetryInternal::PostureToString(StyleState.Posture));
	Fields.Add(TEXT("smart_object_handoff"), StyleState.bInSmartObjectHandoff ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("animgen_lod"), FString::FromInt(AnimGenLODLevel));
	Fields.Add(TEXT("eval_period_frames"), FString::Printf(TEXT("%.1f"), EvalPeriodInFrames));
	EmitEvent(TEXT("motion_style"), NPCId, FString::Printf(TEXT("%s + %s (%s/%s)"), *StyleState.ArchetypeStyleTag.ToString(), *StyleState.MoodStyleTag.ToString(), *EGA_LiveTelemetryInternal::GaitToString(StyleState.MovementGait), *EGA_LiveTelemetryInternal::PostureToString(StyleState.Posture)), Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitTTSEvent(
	FName NPCId,
	FName SubType,
	EEGA_TTSTier Tier,
	const FString& Detail,
	float LatencyMs,
	int32 PayloadBytes)
{
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("sub_type"), SubType.ToString());
	Fields.Add(TEXT("tier"), EGA_LiveTelemetryInternal::TTSTierToString(Tier));
	Fields.Add(TEXT("latency_ms"), FString::Printf(TEXT("%.1f"), LatencyMs));
	Fields.Add(TEXT("bytes"), FString::FromInt(PayloadBytes));
	EmitEvent(TEXT("tts_audio"), NPCId, Detail, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitActionEvent(
	FName NPCId,
	FName SubType,
	const FString& ActionName,
	const FString& Detail)
{
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("sub_type"), SubType.ToString());
	Fields.Add(TEXT("action"), ActionName);
	EmitEvent(TEXT("action_primitive"), NPCId, Detail, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitNPCDialogueEvent(
	const FGuid& DialogueSessionId,
	FName SpeakerNPCId,
	FName ListenerNPCId,
	int32 TurnIndex,
	const FString& Topic,
	const FString& Utterance,
	bool bConversationEnded,
	const FString& EndOrGuardReason)
{
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("dialogue_session_id"), DialogueSessionId.ToString(EGuidFormats::Short));
	Fields.Add(TEXT("speaker"), SpeakerNPCId.ToString());
	Fields.Add(TEXT("listener"), ListenerNPCId.ToString());
	Fields.Add(TEXT("turn_index"), FString::FromInt(TurnIndex));
	Fields.Add(TEXT("topic"), Topic);
	Fields.Add(TEXT("ended"), bConversationEnded ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("reason"), EndOrGuardReason);
	EmitEvent(TEXT("npc_dialogue"), SpeakerNPCId, Utterance, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitAutonomousReflectionEvent(
	FName NPCId,
	const FString& Motivation,
	const FString& NeedsSummary,
	int32 PlannedStepCount,
	const FString& FirstStepSummary)
{
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("motivation"), Motivation);
	Fields.Add(TEXT("needs"), NeedsSummary);
	Fields.Add(TEXT("step_count"), FString::FromInt(PlannedStepCount));
	Fields.Add(TEXT("first_step"), FirstStepSummary);
	EmitEvent(TEXT("autonomous_reflection"), NPCId, FString::Printf(TEXT("%s -> %s (%d steps)"), *Motivation, *FirstStepSummary, PlannedStepCount), Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitAttentionModeSwitch(
	EEGA_AttentionFocusMode OldMode,
	EEGA_AttentionFocusMode NewMode,
	int32 PausedBackgroundJobs,
	int32 ActiveKVSlots)
{
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("old_mode"), EGA_LiveTelemetryInternal::AttentionModeToString(OldMode));
	Fields.Add(TEXT("new_mode"), EGA_LiveTelemetryInternal::AttentionModeToString(NewMode));
	Fields.Add(TEXT("paused_bg"), FString::FromInt(PausedBackgroundJobs));
	Fields.Add(TEXT("active_kv"), FString::FromInt(ActiveKVSlots));
	EmitEvent(TEXT("attention_mode"), NAME_None, FString::Printf(TEXT("%s -> %s (paused=%d, active_kv=%d)"), *EGA_LiveTelemetryInternal::AttentionModeToString(OldMode), *EGA_LiveTelemetryInternal::AttentionModeToString(NewMode), PausedBackgroundJobs, ActiveKVSlots), Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayPhaseEvent(
	int32 DayIndex,
	float HourOfDay,
	const FString& PhaseName,
	const FString& Detail)
{
	const FString Summary = FString::Printf(TEXT("Day=%d Hour=%.2f Phase=%s | %s"), DayIndex, HourOfDay, *PhaseName, *Detail);
	{
		FScopeLock Lock(&WriteMutex);
		if (AuditStats.PhaseTransitions.Num() < 64)
		{
			AuditStats.PhaseTransitions.Add(Summary);
		}
	}
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("day"), FString::FromInt(DayIndex));
	Fields.Add(TEXT("hour"), FString::Printf(TEXT("%.2f"), HourOfDay));
	Fields.Add(TEXT("phase"), PhaseName);
	Fields.Add(TEXT("detail"), Detail);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][Phase] %s"), *Summary);
	EmitEvent(TEXT("gameplay_phase"), NAME_None, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayDecisionEvent(
	FName NPCId,
	const FString& Category,
	const FString& ChosenAction,
	const FString& TargetObjectId,
	const FString& Reason,
	const TMap<FString, FString>& ExtraFields)
{
	const FString BucketKey = FString::Printf(TEXT("%s:%s"), *Category, *ChosenAction);
	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.DecisionCategoryCounts.FindOrAdd(BucketKey);
	}
	TMap<FString, FString> Fields = ExtraFields;
	Fields.Add(TEXT("category"), Category);
	Fields.Add(TEXT("chosen_action"), ChosenAction);
	Fields.Add(TEXT("target_id"), TargetObjectId);
	Fields.Add(TEXT("reason"), Reason);
	const FString Summary = FString::Printf(TEXT("%s [%s] %s -> %s (%s)"), *NPCId.ToString(), *Category, *ChosenAction, *TargetObjectId, *Reason);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][Decision] %s"), *Summary);
	EmitEvent(TEXT("gameplay_decision"), NPCId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayDiningEvent(
	FName NPCId,
	const FString& VenueType,
	const FString& ChosenTableId,
	const FString& HomeTableId,
	const FString& TavernTableId,
	float HungerBefore,
	float HungerAfter,
	const FString& PhaseName)
{
	const FString VenueLower = VenueType.ToLower();
	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.MealTotal;
		FNPCActivityAuditBucket& Bucket = AuditStats.PerNPCActivity.FindOrAdd(NPCId);
		if (VenueLower.Contains(TEXT("home")))
		{
			++AuditStats.MealHomeCount;
			++Bucket.MealsHome;
		}
		else if (VenueLower.Contains(TEXT("tavern")))
		{
			++AuditStats.MealTavernCount;
			++Bucket.MealsTavern;
		}
		else
		{
			++AuditStats.MealOtherCount;
			++Bucket.MealsOther;
		}
	}
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("venue_type"), VenueType);
	Fields.Add(TEXT("chosen_table"), ChosenTableId);
	Fields.Add(TEXT("home_table"), HomeTableId);
	Fields.Add(TEXT("tavern_table"), TavernTableId);
	Fields.Add(TEXT("hunger_before"), FString::Printf(TEXT("%.2f"), HungerBefore));
	Fields.Add(TEXT("hunger_after"), FString::Printf(TEXT("%.2f"), HungerAfter));
	Fields.Add(TEXT("phase"), PhaseName);
	const FString Summary = FString::Printf(
		TEXT("%s venue=%s table=%s (home=%s tavern=%s) hunger=%.2f->%.2f phase=%s"),
		*NPCId.ToString(), *VenueType, *ChosenTableId, *HomeTableId, *TavernTableId, HungerBefore, HungerAfter, *PhaseName);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][Dining] %s"), *Summary);
	EmitEvent(TEXT("gameplay_dining"), NPCId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayEconomyEvent(
	FName NPCId,
	const FString& SubType,
	const FString& PropId,
	int32 VisualStock,
	int32 MaxStock,
	int32 NIGold,
	int32 VitalGold,
	const FString& Detail,
	const TMap<FString, FString>& ExtraFields)
{
	const FString SubLower = SubType.ToLower();
	const bool bWalletDesync = (NIGold >= 0 && VitalGold >= 0 && NIGold != VitalGold);
	{
		FScopeLock Lock(&WriteMutex);
		FEconomyAuditBucket& Bucket = AuditStats.PerNPCEconomy.FindOrAdd(NPCId);
		if (SubLower == TEXT("craft_produced")) ++Bucket.CraftsProduced;
		else if (SubLower == TEXT("craft_skipped_full")) ++Bucket.CraftsSkippedFull;
		else if (SubLower == TEXT("wholesale_sale")) ++Bucket.WholesaleSales;
		else if (SubLower == TEXT("restock_ok")) ++Bucket.RestocksOk;
		else if (SubLower == TEXT("restock_failed")) ++Bucket.RestocksFailed;
		else if (SubLower == TEXT("shortage_bark")) ++Bucket.ShortageBarks;
		else if (SubLower == TEXT("morning_restock")) ++Bucket.MorningRestocks;
		if (bWalletDesync) ++Bucket.WalletDesyncCount;
		if (VisualStock >= 0) Bucket.LastVisualStock = VisualStock;
		if (MaxStock >= 0) Bucket.LastMaxStock = MaxStock;
		if (NIGold >= 0) Bucket.LastNIGold = NIGold;
		if (VitalGold >= 0) Bucket.LastVitalGold = VitalGold;
	}

	TMap<FString, FString> Fields = ExtraFields;
	Fields.Add(TEXT("sub_type"), SubType);
	Fields.Add(TEXT("prop_id"), PropId);
	Fields.Add(TEXT("visual_stock"), FString::FromInt(VisualStock));
	Fields.Add(TEXT("max_stock"), FString::FromInt(MaxStock));
	Fields.Add(TEXT("ni_gold"), FString::FromInt(NIGold));
	Fields.Add(TEXT("vital_gold"), FString::FromInt(VitalGold));
	Fields.Add(TEXT("detail"), Detail);
	const FString Summary = FString::Printf(
		TEXT("%s [%s] prop=%s stock=%d/%d ni_gold=%d vital_gold=%d | %s"),
		*NPCId.ToString(), *SubType, *PropId, VisualStock, MaxStock, NIGold, VitalGold, *Detail);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][Economy] %s"), *Summary);
	EmitEvent(TEXT("gameplay_economy"), NPCId, Summary, Fields);

	if (bWalletDesync)
	{
		EmitGameplayAnomalyRateLimited(
			TEXT("economy_wallet_desync"),
			NPCId,
			FString::Printf(TEXT("NIGold=%d != VitalGold=%d during %s on %s"), NIGold, VitalGold, *SubType, *PropId),
			6.0);
	}
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayDoorEvent(
	const FString& DoorId,
	FName ActorId,
	const FString& Action,
	bool bIsOpen,
	const FVector& DoorLocation)
{
	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.TotalDoorEvents;
		++AuditStats.DoorActionCounts.FindOrAdd(Action);
	}
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("door_id"), DoorId);
	Fields.Add(TEXT("actor_id"), ActorId.ToString());
	Fields.Add(TEXT("action"), Action);
	Fields.Add(TEXT("is_open"), bIsOpen ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("location"), FString::Printf(TEXT("%.1f,%.1f,%.1f"), DoorLocation.X, DoorLocation.Y, DoorLocation.Z));
	const FString Summary = FString::Printf(
		TEXT("door=%s actor=%s action=%s open=%s loc=(%.0f,%.0f,%.0f)"),
		*DoorId, *ActorId.ToString(), *Action, bIsOpen ? TEXT("true") : TEXT("false"), DoorLocation.X, DoorLocation.Y, DoorLocation.Z);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][Door] %s"), *Summary);
	EmitEvent(TEXT("gameplay_door"), ActorId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayNavEvent(
	FName NPCId,
	const FString& SubType,
	const FString& TargetObjectId,
	bool bIsIndoorTarget,
	float DistanceCm,
	const FString& ResultDetail)
{
	const FString SubLower = SubType.ToLower();
	const FString Summary = FString::Printf(
		TEXT("%s [%s] target=%s indoor=%s dist=%.0fcm | %s"),
		*NPCId.ToString(), *SubType, *TargetObjectId, bIsIndoorTarget ? TEXT("true") : TEXT("false"), DistanceCm, *ResultDetail);
	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.NavSubTypeCounts.FindOrAdd(SubType);
		if (bIsIndoorTarget)
		{
			if (SubLower == TEXT("move_start")) ++AuditStats.IndoorNavAttempts;
			else if (SubLower.Contains(TEXT("succeed")) || SubLower.Contains(TEXT("arrived"))) ++AuditStats.IndoorNavSuccesses;
			else if (SubLower.Contains(TEXT("fail")) || SubLower.Contains(TEXT("stuck"))) ++AuditStats.IndoorNavFailures;
		}
		if ((SubLower.Contains(TEXT("stuck")) || SubLower.Contains(TEXT("fail"))) && AuditStats.NavStuckSamples.Num() < 60)
		{
			AuditStats.NavStuckSamples.Add(Summary);
		}
	}
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("sub_type"), SubType);
	Fields.Add(TEXT("target_id"), TargetObjectId);
	Fields.Add(TEXT("is_indoor"), bIsIndoorTarget ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("distance_cm"), FString::Printf(TEXT("%.1f"), DistanceCm));
	Fields.Add(TEXT("detail"), ResultDetail);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][Nav] %s"), *Summary);
	EmitEvent(TEXT("gameplay_nav"), NPCId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayTheftAttempt(
	const FString& Source,
	const FString& PropId,
	const FString& ItemTag,
	bool bIsTheft,
	bool bCrouchShowcase,
	bool bCrouchGasp,
	bool bCrouchMover,
	bool bCrouchChar,
	int32 PaidGold,
	const FVector& Location)
{
	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.TheftAttemptsTotal;
		if (bIsTheft) ++AuditStats.TheftResolvedCount;
		else ++AuditStats.TheftPaidPurchaseCount;
	}
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("source"), Source);
	Fields.Add(TEXT("prop_id"), PropId);
	Fields.Add(TEXT("item_tag"), ItemTag);
	Fields.Add(TEXT("is_theft"), bIsTheft ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("crouch_showcase"), bCrouchShowcase ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("crouch_gasp"), bCrouchGasp ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("crouch_mover"), bCrouchMover ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("crouch_char"), bCrouchChar ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("paid_gold"), FString::FromInt(PaidGold));
	Fields.Add(TEXT("location"), FString::Printf(TEXT("%.1f,%.1f,%.1f"), Location.X, Location.Y, Location.Z));
	const FString Summary = FString::Printf(
		TEXT("src=%s prop=%s item=%s is_theft=%s crouch(show=%d gasp=%d mover=%d char=%d) paid=%dg loc=(%.0f,%.0f,%.0f)"),
		*Source, *PropId, *ItemTag, bIsTheft ? TEXT("true") : TEXT("false"),
		bCrouchShowcase ? 1 : 0, bCrouchGasp ? 1 : 0, bCrouchMover ? 1 : 0, bCrouchChar ? 1 : 0,
		PaidGold, Location.X, Location.Y, Location.Z);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][TheftAttempt] %s"), *Summary);
	EmitEvent(TEXT("gameplay_theft_attempt"), NAME_None, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayTheftWitnessEval(
	FName WitnessNPCId,
	bool bWitnessed,
	const FString& RejectReason,
	float DistanceCm,
	float FacingDot,
	bool bIsSleeping,
	const FString& LosHitActor,
	float EyeZ,
	float ThiefZ)
{
	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.WitnessEvalsTotal;
		if (bWitnessed) ++AuditStats.WitnessedOkCount;
		else ++AuditStats.WitnessRejectReasonCounts.FindOrAdd(RejectReason.IsEmpty() ? TEXT("unknown") : RejectReason);
	}
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("witnessed"), bWitnessed ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("reject_reason"), RejectReason);
	Fields.Add(TEXT("distance_cm"), FString::Printf(TEXT("%.1f"), DistanceCm));
	Fields.Add(TEXT("facing_dot"), FString::Printf(TEXT("%.3f"), FacingDot));
	Fields.Add(TEXT("is_sleeping"), bIsSleeping ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("los_hit_actor"), LosHitActor);
	Fields.Add(TEXT("eye_z"), FString::Printf(TEXT("%.1f"), EyeZ));
	Fields.Add(TEXT("thief_z"), FString::Printf(TEXT("%.1f"), ThiefZ));
	const FString Summary = FString::Printf(
		TEXT("witness=%s passed=%s reason=%s dist=%.0fcm dot=%.2f sleep=%d los_hit=%s eyeZ=%.0f thiefZ=%.0f"),
		*WitnessNPCId.ToString(), bWitnessed ? TEXT("true") : TEXT("false"), *RejectReason,
		DistanceCm, FacingDot, bIsSleeping ? 1 : 0, *LosHitActor, EyeZ, ThiefZ);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][TheftWitness] %s"), *Summary);
	EmitEvent(TEXT("gameplay_theft_witness_eval"), WitnessNPCId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayCrimeEscalation(
	FName NPCId,
	FName OffenderId,
	const FString& OldLevel,
	const FString& NewLevel,
	const FString& Reason,
	int32 FineGold,
	bool bCalloutUIOpened,
	bool bOption1Available,
	float DistanceCm)
{
	{
		FScopeLock Lock(&WriteMutex);
		if (NewLevel.Contains(TEXT("L1"))) ++AuditStats.EscalatedL1Count;
		else if (NewLevel.Contains(TEXT("L2"))) ++AuditStats.EscalatedL2Count;
		else if (NewLevel.Contains(TEXT("L3"))) ++AuditStats.EscalatedL3Count;
		if (Reason.Contains(TEXT("Surrender"), ESearchCase::IgnoreCase)
			|| Reason.Contains(TEXT("FinePaid"), ESearchCase::IgnoreCase)
			|| (OldLevel.Contains(TEXT("L1")) && NewLevel.Contains(TEXT("Peaceful")) && Reason.Contains(TEXT("Paid"), ESearchCase::IgnoreCase)))
		{
			++AuditStats.SurrenderResolvedCount;
		}
		if (bCalloutUIOpened) ++AuditStats.CalloutUIOpenedCount;
		if (bOption1Available) ++AuditStats.Option1AvailableCount;
	}
	TMap<FString, FString> Fields;
	Fields.Add(TEXT("offender_id"), OffenderId.ToString());
	Fields.Add(TEXT("old_level"), OldLevel);
	Fields.Add(TEXT("new_level"), NewLevel);
	Fields.Add(TEXT("reason"), Reason);
	Fields.Add(TEXT("fine_gold"), FString::FromInt(FineGold));
	Fields.Add(TEXT("callout_ui_opened"), bCalloutUIOpened ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("option1_available"), bOption1Available ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("distance_cm"), FString::Printf(TEXT("%.1f"), DistanceCm));
	const FString Summary = FString::Printf(
		TEXT("%s offender=%s %s->%s reason=%s fine=%dg ui=%d opt1=%d dist=%.0fcm"),
		*NPCId.ToString(), *OffenderId.ToString(), *OldLevel, *NewLevel, *Reason,
		FineGold, bCalloutUIOpened ? 1 : 0, bOption1Available ? 1 : 0, DistanceCm);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][CrimeEscalation] %s"), *Summary);
	EmitEvent(TEXT("gameplay_crime_escalation"), NPCId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayAnomaly(
	const FString& AnomalyType,
	FName NPCId,
	const FString& Detail,
	const TMap<FString, FString>& ExtraFields)
{
	const double WorldTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0;
	const FString Summary = FString::Printf(TEXT("[t=%.1fs] %s (%s): %s"), WorldTime, *AnomalyType, *NPCId.ToString(), *Detail);
	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.AnomalyCounts.FindOrAdd(AnomalyType);
		if (AuditStats.AnomalyDetails.Num() < 80)
		{
			AuditStats.AnomalyDetails.Add(Summary);
		}
	}
	TMap<FString, FString> Fields = ExtraFields;
	Fields.Add(TEXT("anomaly_type"), AnomalyType);
	Fields.Add(TEXT("detail"), Detail);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][Anomaly] %s"), *Summary);
	EmitEvent(TEXT("gameplay_anomaly"), NPCId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplaySovereigntyEvent(
	FName NPCId,
	const FString& Category,
	const FString& ToolName,
	const FString& TargetId,
	bool bApproved,
	const FString& Detail,
	const TMap<FString, FString>& ExtraFields)
{
	const FString CatLower = Category.ToLower();
	const FString DetailLower = Detail.ToLower();
	const double WorldTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0;
	const FString Summary = FString::Printf(
		TEXT("[t=%.1fs] %s [%s] tool=%s target=%s approved=%d | %s"),
		WorldTime, *NPCId.ToString(), *Category, *ToolName, *TargetId, bApproved ? 1 : 0, *Detail);

	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.SovereigntyTotal;
		if (bApproved) ++AuditStats.SovereigntyApproved;
		else ++AuditStats.SovereigntyRejected;

		if (CatLower == TEXT("shop_open"))
		{
			if (bApproved) ++AuditStats.ShopOpenCount;
		}
		else if (CatLower == TEXT("shop_negotiation"))
		{
			if (bApproved) ++AuditStats.ShopNegotiationOk;
			else ++AuditStats.ShopNegotiationRejected;
		}
		else if (CatLower == TEXT("shop_backroom_reveal"))
		{
			if (bApproved) ++AuditStats.BackroomRevealOk;
			else ++AuditStats.BackroomRevealRejected;
		}
		else if (CatLower == TEXT("commission"))
		{
			if (bApproved)
			{
				if (DetailLower.Contains(TEXT("deliver"))) ++AuditStats.CommissionDelivered;
				else if (DetailLower.Contains(TEXT("check"))) ++AuditStats.CommissionChecked;
				else ++AuditStats.CommissionCreated;
			}
		}
		else if (CatLower == TEXT("bribe_contract"))
		{
			if (bApproved) ++AuditStats.BribeAccepted;
			else ++AuditStats.BribeRefused;
		}
		else if (CatLower == TEXT("direct_trade"))
		{
			if (bApproved) ++AuditStats.DirectTradeOk;
		}
		else if (CatLower == TEXT("injection_blocked"))
		{
			++AuditStats.InjectionBlockedCount;
		}

		if (AuditStats.SovereigntySamples.Num() < 48)
		{
			AuditStats.SovereigntySamples.Add(Summary);
		}
	}

	TMap<FString, FString> Fields = ExtraFields;
	Fields.Add(TEXT("category"), Category);
	Fields.Add(TEXT("tool_name"), ToolName);
	Fields.Add(TEXT("target_id"), TargetId);
	Fields.Add(TEXT("approved"), bApproved ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("detail"), Detail);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][Sovereignty] %s"), *Summary);
	EmitEvent(TEXT("gameplay_sovereignty"), NPCId, Summary, Fields);
}

FOnEGAUnseenTheftReported& UEGA_LiveTelemetryWorldSubsystem::OnUnseenTheftReported()
{
	static FOnEGAUnseenTheftReported Delegate;
	return Delegate;
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayCombatEvent(
	FName NPCId,
	const FString& EventKind,
	FName CounterpartId,
	float DamageAmount,
	float ResultingHealth,
	const FString& Detail,
	const TMap<FString, FString>& ExtraFields)
{
	const FString KindLower = EventKind.ToLower();
	const double WorldTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0;
	const FString Summary = FString::Printf(
		TEXT("[t=%.1fs] %s [%s] vs=%s dmg=%.1f hp=%.1f | %s"),
		WorldTime, *NPCId.ToString(), *EventKind, *CounterpartId.ToString(), DamageAmount, ResultingHealth, *Detail);

	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.CombatEventsTotal;
		if (KindLower == TEXT("damage") || KindLower.Contains(TEXT("damage")))
		{
			++AuditStats.CombatDamageEvents;
			AuditStats.CombatDamageTotal += FMath::Max(0.0, static_cast<double>(DamageAmount));
		}
		else if (KindLower == TEXT("retaliation") || KindLower.Contains(TEXT("retaliat")))
		{
			++AuditStats.CombatRetaliationEvents;
		}
		else if (KindLower == TEXT("bystander_assist") || KindLower.Contains(TEXT("assist")))
		{
			++AuditStats.CombatBystanderAssistEvents;
		}
		else if (KindLower == TEXT("ko_or_death") || KindLower.Contains(TEXT("ko")) || KindLower.Contains(TEXT("death")))
		{
			++AuditStats.CombatKoOrDeathEvents;
		}

		if (AuditStats.CombatSamples.Num() < 48)
		{
			AuditStats.CombatSamples.Add(Summary);
		}
	}

	TMap<FString, FString> Fields = ExtraFields;
	Fields.Add(TEXT("event_kind"), EventKind);
	Fields.Add(TEXT("counterpart_id"), CounterpartId.ToString());
	Fields.Add(TEXT("damage"), FString::Printf(TEXT("%.2f"), DamageAmount));
	Fields.Add(TEXT("resulting_health"), FString::Printf(TEXT("%.2f"), ResultingHealth));
	Fields.Add(TEXT("detail"), Detail);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][Combat] %s"), *Summary);
	EmitEvent(TEXT("gameplay_combat"), NPCId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayTheftAuditEvent(
	FName OwnerNPCId,
	const FString& EventKind,
	const FString& ItemIdOrName,
	int32 MissingQuantity,
	int32 DayIndex,
	const FString& Detail,
	const TMap<FString, FString>& ExtraFields)
{
	const FString KindLower = EventKind.ToLower();
	const double WorldTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0;
	const FString Summary = FString::Printf(
		TEXT("[t=%.1fs] %s [%s] item=%s qty=%d day=%d | %s"),
		WorldTime, *OwnerNPCId.ToString(), *EventKind, *ItemIdOrName, MissingQuantity, DayIndex, *Detail);

	{
		FScopeLock Lock(&WriteMutex);
		if (KindLower == TEXT("dawn_discovered") || KindLower.Contains(TEXT("discover")))
		{
			++AuditStats.TheftAuditDawnDiscovered;
		}
		else
		{
			++AuditStats.TheftAuditUnseenLogged;
		}

		if (AuditStats.TheftAuditSamples.Num() < 48)
		{
			AuditStats.TheftAuditSamples.Add(Summary);
		}
	}

	TMap<FString, FString> Fields = ExtraFields;
	Fields.Add(TEXT("event_kind"), EventKind);
	Fields.Add(TEXT("item_id"), ItemIdOrName);
	Fields.Add(TEXT("missing_qty"), FString::FromInt(MissingQuantity));
	Fields.Add(TEXT("day_index"), FString::FromInt(DayIndex));
	Fields.Add(TEXT("detail"), Detail);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][TheftAudit] %s"), *Summary);
	EmitEvent(TEXT("gameplay_theft_audit"), OwnerNPCId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayEmergentEvent(
	FName InitiatorNPCId,
	const FString& EventCategory,
	const FString& ActionName,
	FName TargetNPCOrPropId,
	const FString& Detail,
	const TMap<FString, FString>& ExtraFields)
{
	const FString CatLower = EventCategory.ToLower();
	const double WorldTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0;
	const FString Summary = FString::Printf(
		TEXT("[t=%.1fs] %s [%s/%s] -> %s | %s"),
		WorldTime, *InitiatorNPCId.ToString(), *EventCategory, *ActionName, *TargetNPCOrPropId.ToString(), *Detail);

	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.EmergentEventsTotal;
		++AuditStats.EmergentCategoryCounts.FindOrAdd(EventCategory);
		if (CatLower.Contains(TEXT("peer")) || CatLower.Contains(TEXT("follow_up")))
		{
			++AuditStats.PeerFollowUpActionsExecuted;
		}
		if (CatLower.Contains(TEXT("rest_day")) || ActionName.Contains(TEXT("RestDay"), ESearchCase::IgnoreCase))
		{
			++AuditStats.RestDayLeisureTransitions;
		}
		if (AuditStats.EmergentEventSamples.Num() < 64)
		{
			AuditStats.EmergentEventSamples.Add(Summary);
		}
	}

	TMap<FString, FString> Fields = ExtraFields;
	Fields.Add(TEXT("category"), EventCategory);
	Fields.Add(TEXT("action"), ActionName);
	Fields.Add(TEXT("target_id"), TargetNPCOrPropId.ToString());
	Fields.Add(TEXT("detail"), Detail);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][Emergent] %s"), *Summary);
	EmitEvent(TEXT("gameplay_emergent"), InitiatorNPCId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayCorpseLootEvent(
	FName CorpseNPCId,
	FName PropOrSourceId,
	int32 LootedGoldCoins,
	int32 PaidGoldCost,
	bool bWitnessedCrime,
	const FString& Detail,
	const TMap<FString, FString>& ExtraFields)
{
	const double WorldTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0;
	const FString Summary = FString::Printf(
		TEXT("[t=%.1fs] corpse=%s src=%s looted_gold=%dg paid_cost=%dg witnessed=%d | %s"),
		WorldTime, *CorpseNPCId.ToString(), *PropOrSourceId.ToString(), LootedGoldCoins, PaidGoldCost, bWitnessedCrime ? 1 : 0, *Detail);

	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.CorpseLootEventsTotal;
		AuditStats.CorpseLootGoldTotal += FMath::Max(0, LootedGoldCoins);
		if (PaidGoldCost <= 0) ++AuditStats.CorpseLootZeroCostCount;
		if (bWitnessedCrime) ++AuditStats.CorpseLootWitnessedCrimeCount;
		if (AuditStats.CorpseLootSamples.Num() < 48)
		{
			AuditStats.CorpseLootSamples.Add(Summary);
		}
	}

	TMap<FString, FString> Fields = ExtraFields;
	Fields.Add(TEXT("source_id"), PropOrSourceId.ToString());
	Fields.Add(TEXT("looted_gold"), FString::FromInt(LootedGoldCoins));
	Fields.Add(TEXT("paid_cost"), FString::FromInt(PaidGoldCost));
	Fields.Add(TEXT("witnessed_crime"), bWitnessedCrime ? TEXT("true") : TEXT("false"));
	Fields.Add(TEXT("detail"), Detail);
	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][CorpseLoot] %s"), *Summary);
	EmitEvent(TEXT("gameplay_corpse_loot"), CorpseNPCId, Summary, Fields);
}

void UEGA_LiveTelemetryWorldSubsystem::EmitGameplayAnomalyRateLimited(
	const FString& AnomalyType,
	FName NPCId,
	const FString& Detail,
	double MinIntervalSeconds,
	const TMap<FString, FString>& ExtraFields)
{
	const double NowSec = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0;
	const FString Key = FString::Printf(TEXT("%s|%s"), *AnomalyType, *NPCId.ToString());
	{
		FScopeLock Lock(&WriteMutex);
		if (const double* LastSec = AuditStats.LastAnomalyWorldTimeByKey.Find(Key))
		{
			if ((NowSec - *LastSec) < MinIntervalSeconds) return;
		}
		AuditStats.LastAnomalyWorldTimeByKey.Add(Key, NowSec);
	}
	EmitGameplayAnomaly(AnomalyType, NPCId, Detail, ExtraFields);
}

void UEGA_LiveTelemetryWorldSubsystem::TickPeriodicSnapshot()
{
	if (!bLiveTelemetryEnabled) return;
	++SnapshotCounter;
	const bool bAppendToJsonl = (SnapshotCounter % 2 == 0);
	ForceFlushWorldSnapshotNow(bAppendToJsonl);
}

FString UEGA_LiveTelemetryWorldSubsystem::ForceFlushWorldSnapshotNow(bool bAlsoAppendToJsonl)
{
	if (!bLiveTelemetryEnabled) return FString();

	const FString SnapshotJson = BuildFullWorldSnapshotJson();
	{
		FScopeLock Lock(&WriteMutex);
		if (LiveSnapshotJsonPath.IsEmpty()) PrepareOutputPaths();
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(LiveSnapshotJsonPath), true);
		FFileHelper::SaveStringToFile(
			SnapshotJson,
			*LiveSnapshotJsonPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

		if (bAlsoAppendToJsonl)
		{
			const TSharedRef<FJsonObject> LineObj = MakeShared<FJsonObject>();
			LineObj->SetStringField(TEXT("utc"), FDateTime::UtcNow().ToIso8601());
			LineObj->SetNumberField(TEXT("world_sec"), IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0);
			LineObj->SetStringField(TEXT("session_id"), SessionId);
			LineObj->SetStringField(TEXT("event_type"), TEXT("world_snapshot"));
			LineObj->SetStringField(TEXT("npc_id"), TEXT(""));
			LineObj->SetStringField(TEXT("summary"), FString::Printf(TEXT("Snapshot #%d flushed"), SnapshotCounter));
			TSharedPtr<FJsonObject> ParsedSnap;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(SnapshotJson);
			if (FJsonSerializer::Deserialize(Reader, ParsedSnap) && ParsedSnap.IsValid())
			{
				const TSharedRef<FJsonObject> KpiFields = MakeShared<FJsonObject>();
				const TSharedPtr<FJsonObject>* TWPtr = nullptr;
				if (ParsedSnap->TryGetObjectField(TEXT("time_weather"), TWPtr) && TWPtr && TWPtr->IsValid())
				{
					double HourVal = 12.0;
					if ((*TWPtr)->TryGetNumberField(TEXT("hour"), HourVal))
					{
						KpiFields->SetStringField(TEXT("hour"), FString::Printf(TEXT("%.2f"), HourVal));
					}
				}
				double ClusterVal = 0.0;
				if (ParsedSnap->TryGetNumberField(TEXT("clumping_max_cluster_600cm"), ClusterVal))
				{
					KpiFields->SetStringField(TEXT("clumping_max_cluster_600cm"), FString::FromInt(FMath::RoundToInt(ClusterVal)));
				}
				double AvgDistVal = 0.0;
				if (ParsedSnap->TryGetNumberField(TEXT("avg_inter_npc_dist_cm"), AvgDistVal))
				{
					KpiFields->SetStringField(TEXT("avg_inter_npc_dist_cm"), FString::Printf(TEXT("%.1f"), AvgDistVal));
				}
				double OccupiedVal = 0.0;
				if (ParsedSnap->TryGetNumberField(TEXT("occupied_smart_object_npcs"), OccupiedVal))
				{
					KpiFields->SetStringField(TEXT("occupied_so"), FString::FromInt(FMath::RoundToInt(OccupiedVal)));
				}
				double LockedMoveVal = 0.0;
				if (ParsedSnap->TryGetNumberField(TEXT("moving_while_posture_locked_npcs"), LockedMoveVal))
				{
					KpiFields->SetStringField(TEXT("moving_posture_locked"), FString::FromInt(FMath::RoundToInt(LockedMoveVal)));
				}
				LineObj->SetObjectField(TEXT("fields"), KpiFields);
				LineObj->SetObjectField(TEXT("snapshot"), ParsedSnap);
			}
			AppendJsonLineUnlocked(EGA_LiveTelemetryInternal::SerializeJsonObjectCompact(LineObj));
		}
	}
	return SnapshotJson;
}

FString UEGA_LiveTelemetryWorldSubsystem::BuildFullWorldSnapshotJson()
{
	const UWorld* World = GetWorld();
	const TSharedRef<FJsonObject> RootObj = MakeShared<FJsonObject>();
	RootObj->SetStringField(TEXT("utc"), FDateTime::UtcNow().ToIso8601());
	RootObj->SetStringField(TEXT("session_id"), SessionId);
	RootObj->SetStringField(TEXT("map"), IsValid(World) ? World->GetMapName() : TEXT("None"));
	RootObj->SetNumberField(TEXT("world_sec"), IsValid(World) ? World->GetTimeSeconds() : 0.0);
	RootObj->SetNumberField(TEXT("total_events"), TotalEmittedEvents);

	float SnapshotHourOfDay = 12.0f;
	bool bSnapshotIsNight = false;
	if (const UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(this))
	{
		if (MCPBridge->GetTimeWeatherPort().GetInterface())
		{
			const FEGA_TimeWeatherSnapshot TW = MCPBridge->GetTimeWeatherPort().GetInterface()->GetTimeWeatherSnapshot();
			SnapshotHourOfDay = TW.HourOfDay;
			bSnapshotIsNight = TW.bIsNight;
			const TSharedRef<FJsonObject> TWObj = MakeShared<FJsonObject>();
			TWObj->SetNumberField(TEXT("day"), TW.DayIndex);
			TWObj->SetNumberField(TEXT("hour"), TW.HourOfDay);
			TWObj->SetStringField(TEXT("weather"), TW.WeatherSummary);
			TWObj->SetBoolField(TEXT("is_night"), TW.bIsNight);
			RootObj->SetObjectField(TEXT("time_weather"), TWObj);
		}
	}

	if (const UEGA_InferencePoolSubsystem* Pool = UEGA_InferencePoolSubsystem::Get(this))
	{
		const TSharedRef<FJsonObject> PoolObj = MakeShared<FJsonObject>();
		PoolObj->SetNumberField(TEXT("active_kv_slots"), Pool->GetActiveSlotCount());
		PoolObj->SetNumberField(TEXT("queued_requests"), Pool->GetQueuedRequestCount());
		PoolObj->SetNumberField(TEXT("paused_background_requests"), Pool->GetPausedBackgroundQueueCount());
		RootObj->SetObjectField(TEXT("inference_pool"), PoolObj);
	}

	if (const UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this))
	{
		RootObj->SetStringField(TEXT("attention_mode"), EGA_LiveTelemetryInternal::AttentionModeToString(HarnessSub->GetAttentionFocusMode()));
		RootObj->SetNumberField(TEXT("active_npc_dialogues"), HarnessSub->GetActiveNPCDialogueSessionCount());
	}

	const UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(this);

	struct FNPCSampleInfo
	{
		FName NPCId;
		FVector Location = FVector::ZeroVector;
		float Speed2D = 0.0f;
		EEGA_NPCPosture Posture = EEGA_NPCPosture::Standing;
		FName ActiveSmartObjectId = NAME_None;
	};
	TArray<FNPCSampleInfo> NPCSamples;

	const double CurWorldSec = IsValid(World) ? World->GetTimeSeconds() : 0.0;
	TArray<TSharedPtr<FJsonValue>> NPCArray;
	if (IsValid(World))
	{
		for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
		{
			AActor* Actor = *It;
			if (!IsValid(Actor)) continue;
			const UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(AgentComp)) continue;

			const TSharedRef<FJsonObject> NPCObj = MakeShared<FJsonObject>();
			const FName EffectiveId = AgentComp->ResolveEffectiveNPCId();
			// Skip pre-bootstrap raw actor-name snapshots before BootstrapMicroTownNPCs binds canonical NPC_MT_* IDs!
			const bool bIsUnbootstrappedActorName = (EffectiveId == Actor->GetFName());
			NPCObj->SetStringField(TEXT("npc_id"), EffectiveId.ToString());
			NPCObj->SetStringField(TEXT("actor_name"), Actor->GetName());

			const FVector Loc = Actor->GetActorLocation();
			const FVector Vel = Actor->GetVelocity();
			const float Speed2D = Vel.Size2D();
			const EEGA_NPCPosture CurPosture = AgentComp->GetReplicatedPosture();
			const FName ActiveSO = AgentComp->GetReplicatedActiveSmartObjectId();

			if (!(bIsUnbootstrappedActorName && CurWorldSec < 0.5))
			{
				FNPCSampleInfo Sample;
				Sample.NPCId = EffectiveId;
				Sample.Location = Loc;
				Sample.Speed2D = Speed2D;
				Sample.Posture = CurPosture;
				Sample.ActiveSmartObjectId = ActiveSO;
				NPCSamples.Add(Sample);
			}

			NPCObj->SetStringField(TEXT("location"), FString::Printf(TEXT("%.1f,%.1f,%.1f"), Loc.X, Loc.Y, Loc.Z));
			NPCObj->SetNumberField(TEXT("speed_2d"), Speed2D);
			NPCObj->SetStringField(TEXT("cognitive_lod"), EGA_LiveTelemetryInternal::LODToString(AgentComp->CognitiveLOD));
			NPCObj->SetStringField(TEXT("location_tag"), AgentComp->CurrentLocationTag.ToString());
			NPCObj->SetStringField(TEXT("posture"), EGA_LiveTelemetryInternal::PostureToString(CurPosture));
			NPCObj->SetStringField(TEXT("active_smart_object"), ActiveSO.ToString());
			NPCObj->SetStringField(TEXT("active_state_tree"), AgentComp->GetActiveStateTreeStateDebugString());
			NPCObj->SetStringField(TEXT("active_action_plan"), AgentComp->ReplicatedActiveActionPlanName.ToString());
			NPCObj->SetNumberField(TEXT("action_queue_depth"), AgentComp->ReplicatedActionQueueDepth);
			NPCObj->SetBoolField(TEXT("in_dialogue"), AgentComp->IsInActiveDialogue());

			TArray<FEGA_MCPToolSignature> ActiveTools;
			AgentComp->GatherActiveToolSignatures(ActiveTools);
			TArray<TSharedPtr<FJsonValue>> ToolNames;
			for (const FEGA_MCPToolSignature& Sig : ActiveTools)
			{
				ToolNames.Add(MakeShared<FJsonValueString>(Sig.ToolName));
			}
			NPCObj->SetNumberField(TEXT("active_tool_count"), ActiveTools.Num());
			NPCObj->SetArrayField(TEXT("active_tools"), ToolNames);

			const FEGA_ReplicatedEmbodimentState& Emb = AgentComp->GetReplicatedEmbodiment();
			NPCObj->SetNumberField(TEXT("embodiment_seq"), static_cast<double>(Emb.EmbodimentSequence));
			NPCObj->SetStringField(TEXT("face_emotion"), UEnum::GetValueAsString(Emb.FaceEmotion));
			NPCObj->SetStringField(TEXT("leak_emotion"), UEnum::GetValueAsString(Emb.LeakEmotion));
			NPCObj->SetStringField(TEXT("gesture"), UEnum::GetValueAsString(Emb.Gesture));
			NPCObj->SetStringField(TEXT("gaze_target"), Emb.ActiveTargetSubjectKey.ToString());

			const FEGA_ReplicatedMotionStyleState& Motion = AgentComp->GetReplicatedMotionStyle();
			NPCObj->SetStringField(TEXT("archetype_style"), Motion.ArchetypeStyleTag.ToString());
			NPCObj->SetStringField(TEXT("mood_style"), Motion.MoodStyleTag.ToString());
			NPCObj->SetStringField(TEXT("motion_states"), Motion.StateOverlayTags.ToStringSimple());
			NPCObj->SetStringField(TEXT("gait"), EGA_LiveTelemetryInternal::GaitToString(Motion.MovementGait));
			NPCObj->SetBoolField(TEXT("smart_object_handoff"), Motion.bInSmartObjectHandoff);
			NPCObj->SetStringField(TEXT("carried_item"), AgentComp->ReplicatedCarriedItemId.ToString());
			NPCObj->SetStringField(TEXT("needs"), AgentComp->VitalNeeds.FormatNeedsCompact());

			if (const ACharacter* CharActor = Cast<ACharacter>(Actor))
			{
				if (const USkeletalMeshComponent* MeshComp = CharActor->GetMesh())
				{
					if (const UEGA_NPCAnimInstance* AnimInst = Cast<UEGA_NPCAnimInstance>(MeshComp->GetAnimInstance()))
					{
						NPCObj->SetNumberField(TEXT("viseme_jaw_open"), AnimInst->VisemeWeights.JawOpen);
						NPCObj->SetBoolField(TEXT("gaze_averted"), AnimInst->bGazeAverted);
					}
				}
			}

			if (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
			{
				TArray<FEGA_EpisodicMemorySlot> Slots;
				MemorySub->GetEpisodicMemories(EffectiveId, Slots);
				NPCObj->SetNumberField(TEXT("memory_slots"), Slots.Num());
			}

			NPCArray.Add(MakeShared<FJsonValueObject>(NPCObj));
		}
	}

	// Compute spatial & functional KPIs for this snapshot.
	int32 MaxCluster600 = 0;
	TArray<FString> MaxClusterMembers;
	double PairDistSum = 0.0;
	int32 PairCount = 0;
	int32 OccupiedSmartObjectNPCs = 0;
	int32 MovingWhilePostureLockedNPCs = 0;

	struct FPendingAnomaly
	{
		FString Type;
		FName NPCId;
		FString Detail;
	};
	TArray<FPendingAnomaly> PendingAnomalies;

	// Police clumping strictly during workday hours (06:00-17:30); 17:30-20:30 EveningDinnerSocial intentionally allows tavern/bonfire gathering.
	const bool bIsDaytimeWindow = (!bSnapshotIsNight && SnapshotHourOfDay >= 6.0f && SnapshotHourOfDay < 17.5f);

	for (int32 i = 0; i < NPCSamples.Num(); ++i)
	{
		const FNPCSampleInfo& A = NPCSamples[i];
		if (!A.ActiveSmartObjectId.IsNone()) ++OccupiedSmartObjectNPCs;

		const bool bPostureLocked = (A.Posture != EEGA_NPCPosture::Standing && A.Posture != EEGA_NPCPosture::Crouching);
		if (bPostureLocked && A.Speed2D > 25.0f)
		{
			++MovingWhilePostureLockedNPCs;
			PendingAnomalies.Add({
				TEXT("moving_while_posture_locked"),
				A.NPCId,
				FString::Printf(TEXT("Speed2D=%.1f cm/s while posture=%s SO=%s"),
					A.Speed2D, *EGA_LiveTelemetryInternal::PostureToString(A.Posture), *A.ActiveSmartObjectId.ToString())
			});
		}

		const FString ActiveSOStr = A.ActiveSmartObjectId.IsNone() ? FString() : A.ActiveSmartObjectId.ToString();
		if (!ActiveSOStr.IsEmpty() && ActiveSOStr.Contains(TEXT("Player"), ESearchCase::IgnoreCase))
		{
			PendingAnomalies.Add({
				TEXT("npc_entered_player_furniture"),
				A.NPCId,
				FString::Printf(TEXT("NPC occupied player-owned SmartObject %s"), *ActiveSOStr)
			});
		}

		TArray<FString> ClusterMembers;
		ClusterMembers.Add(A.NPCId.ToString());
		for (int32 j = 0; j < NPCSamples.Num(); ++j)
		{
			if (i == j) continue;
			const float Dist2D = FVector::Dist2D(A.Location, NPCSamples[j].Location);
			if (j > i)
			{
				PairDistSum += static_cast<double>(Dist2D);
				++PairCount;
			}
			if (Dist2D <= 600.0f)
			{
				ClusterMembers.Add(NPCSamples[j].NPCId.ToString());
			}
		}
		if (ClusterMembers.Num() > MaxCluster600)
		{
			MaxCluster600 = ClusterMembers.Num();
			MaxClusterMembers = MoveTemp(ClusterMembers);
		}
	}

	const double AvgInterNPCDistCm = (PairCount > 0) ? (PairDistSum / static_cast<double>(PairCount)) : 0.0;

	if (bIsDaytimeWindow && MaxCluster600 >= 4)
	{
		PendingAnomalies.Add({
			TEXT("daytime_npc_clumping"),
			NAME_None,
			FString::Printf(TEXT("Hour=%.2f max_cluster_600cm=%d members=[%s] avg_dist=%.0fcm"),
				SnapshotHourOfDay, MaxCluster600, *FString::Join(MaxClusterMembers, TEXT(",")), AvgInterNPCDistCm)
		});
	}

	// Accumulate snapshot KPIs under lock (without emitting while locked).
	if (!NPCSamples.IsEmpty())
	{
		FScopeLock Lock(&WriteMutex);
		++AuditStats.TotalSnapshots;
		if (bIsDaytimeWindow)
		{
			++AuditStats.DaytimeSnapshots;
			if (MaxCluster600 >= 4) ++AuditStats.DaytimeClumpedSnapshots;
		}
		AuditStats.PeakCluster600cm = FMath::Max(AuditStats.PeakCluster600cm, MaxCluster600);
		if (PairCount > 0)
		{
			AuditStats.SumAvgInterNPCDistCm += AvgInterNPCDistCm;
			++AuditStats.AvgInterNPCDistSamples;
		}
		AuditStats.TotalMovingWhilePostureLockedFrames += MovingWhilePostureLockedNPCs;

		for (const FNPCSampleInfo& S : NPCSamples)
		{
			FNPCActivityAuditBucket& Bucket = AuditStats.PerNPCActivity.FindOrAdd(S.NPCId);
			++Bucket.TotalSamples;
			if (S.Posture != EEGA_NPCPosture::Standing && S.Posture != EEGA_NPCPosture::Crouching && S.Speed2D > 25.0f)
			{
				++Bucket.MovingWhilePostureLockedSamples;
			}
			const FString SOStr = S.ActiveSmartObjectId.IsNone() ? FString() : S.ActiveSmartObjectId.ToString();
			if (SOStr.IsEmpty())
			{
				++Bucket.IdleSamples;
			}
			else if (SOStr.Contains(TEXT("Bed_"), ESearchCase::IgnoreCase))
			{
				++Bucket.BedSamples;
			}
			else if (SOStr.Contains(TEXT("Table_Home_"), ESearchCase::IgnoreCase) || SOStr.Contains(TEXT("Chair_Home_"), ESearchCase::IgnoreCase))
			{
				++Bucket.HomeTableSamples;
			}
			else if (SOStr.Contains(TEXT("Table_Tavern"), ESearchCase::IgnoreCase) || SOStr.Contains(TEXT("Chair_Tavern"), ESearchCase::IgnoreCase))
			{
				++Bucket.TavernSamples;
			}
			else if (SOStr.Contains(TEXT("Workbench"), ESearchCase::IgnoreCase)
				|| SOStr.Contains(TEXT("Stove"), ESearchCase::IgnoreCase)
				|| SOStr.Contains(TEXT("MarketStall"), ESearchCase::IgnoreCase)
				|| SOStr.Contains(TEXT("Loom"), ESearchCase::IgnoreCase)
				|| SOStr.Contains(TEXT("GuardPost"), ESearchCase::IgnoreCase))
			{
				++Bucket.WorkstationSamples;
			}
			else
			{
				++Bucket.OtherSmartObjSamples;
			}
		}
	}

	for (const FPendingAnomaly& Anom : PendingAnomalies)
	{
		EmitGameplayAnomalyRateLimited(Anom.Type, Anom.NPCId, Anom.Detail, 6.0);
	}

	TArray<TSharedPtr<FJsonValue>> ClusterMemberVals;
	for (const FString& Member : MaxClusterMembers)
	{
		ClusterMemberVals.Add(MakeShared<FJsonValueString>(Member));
	}
	RootObj->SetNumberField(TEXT("clumping_max_cluster_600cm"), MaxCluster600);
	RootObj->SetArrayField(TEXT("clumping_cluster_members"), ClusterMemberVals);
	RootObj->SetNumberField(TEXT("avg_inter_npc_dist_cm"), AvgInterNPCDistCm);
	RootObj->SetNumberField(TEXT("occupied_smart_object_npcs"), OccupiedSmartObjectNPCs);
	RootObj->SetNumberField(TEXT("moving_while_posture_locked_npcs"), MovingWhilePostureLockedNPCs);
	RootObj->SetNumberField(TEXT("npc_count"), NPCArray.Num());
	RootObj->SetArrayField(TEXT("npcs"), NPCArray);

	return EGA_LiveTelemetryInternal::SerializeJsonObjectCompact(RootObj);
}

FString UEGA_LiveTelemetryWorldSubsystem::DumpGameplayAuditReportNow()
{
	FGameplayAuditAccumulators Copy;
	FString TxtLatestPath;
	FString JsonLatestPath;
	FString TxtArchivePath;
	FString JsonArchivePath;
	FString MapName = IsValid(GetWorld()) ? GetWorld()->GetMapName() : TEXT("None");
	double WorldSec = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0;
	int32 EventsCopy = 0;

	{
		FScopeLock Lock(&WriteMutex);
		if (GameplayReportLatestTxtPath.IsEmpty()) PrepareOutputPaths();
		Copy = AuditStats;
		TxtLatestPath = GameplayReportLatestTxtPath;
		JsonLatestPath = GameplayReportLatestJsonPath;
		TxtArchivePath = GameplayReportArchiveTxtPath;
		JsonArchivePath = GameplayReportArchiveJsonPath;
		EventsCopy = TotalEmittedEvents;
	}

	const double DaytimeClumpPct = (Copy.DaytimeSnapshots > 0)
		? (100.0 * static_cast<double>(Copy.DaytimeClumpedSnapshots) / static_cast<double>(Copy.DaytimeSnapshots))
		: 0.0;
	const double MeanAvgInterDist = (Copy.AvgInterNPCDistSamples > 0)
		? (Copy.SumAvgInterNPCDistCm / static_cast<double>(Copy.AvgInterNPCDistSamples))
		: 0.0;
	const double HomeMealPct = (Copy.MealTotal > 0) ? (100.0 * static_cast<double>(Copy.MealHomeCount) / static_cast<double>(Copy.MealTotal)) : 0.0;
	const double TavernMealPct = (Copy.MealTotal > 0) ? (100.0 * static_cast<double>(Copy.MealTavernCount) / static_cast<double>(Copy.MealTotal)) : 0.0;

	TArray<FString> Lines;
	Lines.Add(TEXT("========================================================================"));
	Lines.Add(FString::Printf(TEXT("EGA GAMEPLAY FUNCTIONAL LOGIC AUDIT REPORT | Session=%s"), *SessionId));
	Lines.Add(FString::Printf(TEXT("Map=%s | WorldSec=%.1fs | TotalEvents=%d | TotalSnapshots=%d"), *MapName, WorldSec, EventsCopy, Copy.TotalSnapshots));
	Lines.Add(TEXT("========================================================================"));

	Lines.Add(TEXT("\n[1] DAYTIME CLUMPING & PER-NPC ACTIVITY DISTRIBUTION"));
	Lines.Add(FString::Printf(TEXT("- Daytime Clumping (>=4 NPCs within 600cm): %d / %d snaps (%.1f%%) | PeakCluster600cm=%d | AvgInterNPCDist=%.1fcm"),
		Copy.DaytimeClumpedSnapshots, Copy.DaytimeSnapshots, DaytimeClumpPct, Copy.PeakCluster600cm, MeanAvgInterDist));
	Lines.Add(FString::Printf(TEXT("- Total Moving-While-Posture-Locked Samples: %d"), Copy.TotalMovingWhilePostureLockedFrames));
	for (const TPair<FName, FNPCActivityAuditBucket>& Pair : Copy.PerNPCActivity)
	{
		const FNPCActivityAuditBucket& B = Pair.Value;
		const double Denom = FMath::Max(1, B.TotalSamples);
		Lines.Add(FString::Printf(
			TEXT("  * %-24s samples=%3d | Work=%3d(%.0f%%) HomeTbl=%2d(%.0f%%) Tavern=%2d(%.0f%%) Bed=%2d(%.0f%%) OtherSO=%2d Idle=%3d(%.0f%%) LockedMove=%d"),
			*Pair.Key.ToString(), B.TotalSamples,
			B.WorkstationSamples, 100.0 * B.WorkstationSamples / Denom,
			B.HomeTableSamples, 100.0 * B.HomeTableSamples / Denom,
			B.TavernSamples, 100.0 * B.TavernSamples / Denom,
			B.BedSamples, 100.0 * B.BedSamples / Denom,
			B.OtherSmartObjSamples,
			B.IdleSamples, 100.0 * B.IdleSamples / Denom,
			B.MovingWhilePostureLockedSamples));
	}

	Lines.Add(TEXT("\n[2] DOOR & INDOOR NAVIGATION"));
	Lines.Add(FString::Printf(TEXT("- Door Events Total: %d"), Copy.TotalDoorEvents));
	for (const TPair<FString, int32>& Pair : Copy.DoorActionCounts)
	{
		Lines.Add(FString::Printf(TEXT("  * door_action[%s] = %d"), *Pair.Key, Pair.Value));
	}
	Lines.Add(FString::Printf(TEXT("- Indoor Nav: attempts=%d successes=%d failures=%d"),
		Copy.IndoorNavAttempts, Copy.IndoorNavSuccesses, Copy.IndoorNavFailures));
	for (const TPair<FString, int32>& Pair : Copy.NavSubTypeCounts)
	{
		Lines.Add(FString::Printf(TEXT("  * nav_subtype[%s] = %d"), *Pair.Key, Pair.Value));
	}
	if (!Copy.NavStuckSamples.IsEmpty())
	{
		Lines.Add(TEXT("- Nav Stuck/Fail Samples:"));
		for (const FString& Sample : Copy.NavStuckSamples)
		{
			Lines.Add(FString::Printf(TEXT("  ! %s"), *Sample));
		}
	}

	Lines.Add(TEXT("\n[3] MEAL VENUE SPLIT (HOME TABLE VS TAVERN)"));
	Lines.Add(FString::Printf(TEXT("- Total Meals=%d | Home=%d (%.1f%%) | Tavern=%d (%.1f%%) | Other=%d"),
		Copy.MealTotal, Copy.MealHomeCount, HomeMealPct, Copy.MealTavernCount, TavernMealPct, Copy.MealOtherCount));
	for (const TPair<FName, FNPCActivityAuditBucket>& Pair : Copy.PerNPCActivity)
	{
		const FNPCActivityAuditBucket& B = Pair.Value;
		if (B.MealsHome + B.MealsTavern + B.MealsOther > 0)
		{
			Lines.Add(FString::Printf(TEXT("  * %-24s Home=%d Tavern=%d Other=%d"),
				*Pair.Key.ToString(), B.MealsHome, B.MealsTavern, B.MealsOther));
		}
	}

	Lines.Add(TEXT("\n[4] ECONOMY & ARTISAN PRODUCTION"));
	if (Copy.PerNPCEconomy.IsEmpty())
	{
		Lines.Add(TEXT("- (No economy events recorded)"));
	}
	else
	{
		for (const TPair<FName, FEconomyAuditBucket>& Pair : Copy.PerNPCEconomy)
		{
			const FEconomyAuditBucket& E = Pair.Value;
			Lines.Add(FString::Printf(
				TEXT("  * %-24s crafted=%d skipped_full=%d wholesale=%d restock_ok=%d restock_fail=%d shortage_bark=%d morning_restock=%d desync=%d last_stock=%d/%d gold(NI=%d Vital=%d)"),
				*Pair.Key.ToString(), E.CraftsProduced, E.CraftsSkippedFull, E.WholesaleSales,
				E.RestocksOk, E.RestocksFailed, E.ShortageBarks, E.MorningRestocks, E.WalletDesyncCount,
				E.LastVisualStock, E.LastMaxStock, E.LastNIGold, E.LastVitalGold));
		}
	}

	Lines.Add(TEXT("\n[5] THEFT, WITNESS LOS & CRIME ESCALATION FUNNEL"));
	Lines.Add(FString::Printf(
		TEXT("- Attempts=%d (ResolvedTheft=%d, PaidPurchase=%d) -> WitnessEvals=%d (WitnessedOK=%d) -> L1=%d L2=%d L3=%d | CalloutUI=%d Opt1Avail=%d SurrenderResolved=%d"),
		Copy.TheftAttemptsTotal, Copy.TheftResolvedCount, Copy.TheftPaidPurchaseCount,
		Copy.WitnessEvalsTotal, Copy.WitnessedOkCount,
		Copy.EscalatedL1Count, Copy.EscalatedL2Count, Copy.EscalatedL3Count,
		Copy.CalloutUIOpenedCount, Copy.Option1AvailableCount, Copy.SurrenderResolvedCount));
	if (!Copy.WitnessRejectReasonCounts.IsEmpty())
	{
		Lines.Add(TEXT("- Witness Reject Reason Histogram:"));
		for (const TPair<FString, int32>& Pair : Copy.WitnessRejectReasonCounts)
		{
			Lines.Add(FString::Printf(TEXT("  * %s = %d"), *Pair.Key, Pair.Value));
		}
	}

	Lines.Add(TEXT("\n[6] GAMEPLAY ANOMALIES & PHASE/DECISION SUMMARY"));
	if (Copy.AnomalyCounts.IsEmpty())
	{
		Lines.Add(TEXT("- Anomalies: 0 (CLEAN)"));
	}
	else
	{
		for (const TPair<FString, int32>& Pair : Copy.AnomalyCounts)
		{
			Lines.Add(FString::Printf(TEXT("  ! anomaly[%s] = %d"), *Pair.Key, Pair.Value));
		}
		for (const FString& Detail : Copy.AnomalyDetails)
		{
			Lines.Add(FString::Printf(TEXT("    - %s"), *Detail));
		}
	}
	if (!Copy.PhaseTransitions.IsEmpty())
	{
		Lines.Add(TEXT("- Phase Transitions:"));
		for (const FString& P : Copy.PhaseTransitions)
		{
			Lines.Add(FString::Printf(TEXT("  > %s"), *P));
		}
	}
	if (!Copy.DecisionCategoryCounts.IsEmpty())
	{
		Lines.Add(TEXT("- Decision Breakdown:"));
		for (const TPair<FString, int32>& Pair : Copy.DecisionCategoryCounts)
		{
			Lines.Add(FString::Printf(TEXT("  * %s = %d"), *Pair.Key, Pair.Value));
		}
	}

	Lines.Add(TEXT("\n[7] EMERGENT SHOP, COMMISSION & BRIBE SOVEREIGNTY"));
	Lines.Add(FString::Printf(
		TEXT("- Total=%d (Approved=%d, Rejected=%d) | ShopOpen=%d | Negotiate(OK=%d, Rej=%d) | BackroomReveal(OK=%d, Rej=%d) | Commission(Create=%d, Check=%d, Deliver=%d) | Bribe(Accept=%d, Refuse=%d) | DirectTrade=%d | InjectionBlocked=%d"),
		Copy.SovereigntyTotal, Copy.SovereigntyApproved, Copy.SovereigntyRejected,
		Copy.ShopOpenCount, Copy.ShopNegotiationOk, Copy.ShopNegotiationRejected,
		Copy.BackroomRevealOk, Copy.BackroomRevealRejected,
		Copy.CommissionCreated, Copy.CommissionChecked, Copy.CommissionDelivered,
		Copy.BribeAccepted, Copy.BribeRefused, Copy.DirectTradeOk, Copy.InjectionBlockedCount));
	for (const FString& Sample : Copy.SovereigntySamples)
	{
		Lines.Add(FString::Printf(TEXT("  * %s"), *Sample));
	}

	Lines.Add(TEXT("\n[8] SIMGAS COMBAT, RETALIATION & OVERNIGHT THEFT AUDIT"));
	Lines.Add(FString::Printf(
		TEXT("- CombatEvents=%d | DamageEvents=%d (TotalDamage=%.1f) | Retaliations=%d | BystanderAssists=%d | KOOrDeath=%d"),
		Copy.CombatEventsTotal, Copy.CombatDamageEvents, Copy.CombatDamageTotal,
		Copy.CombatRetaliationEvents, Copy.CombatBystanderAssistEvents, Copy.CombatKoOrDeathEvents));
	for (const FString& Sample : Copy.CombatSamples)
	{
		Lines.Add(FString::Printf(TEXT("  * %s"), *Sample));
	}
	Lines.Add(FString::Printf(
		TEXT("- OvernightTheftAudit: UnseenLogged=%d | DawnDiscovered=%d"),
		Copy.TheftAuditUnseenLogged, Copy.TheftAuditDawnDiscovered));
	for (const FString& Sample : Copy.TheftAuditSamples)
	{
		Lines.Add(FString::Printf(TEXT("  * %s"), *Sample));
	}

	Lines.Add(TEXT("\n[9] CALENDAR REST DAYS, CORPSE LOOT & EMERGENT WORLD EVENTS"));
	Lines.Add(FString::Printf(
		TEXT("- EmergentEventsTotal=%d | RestDayLeisureTransitions=%d | PeerFollowUpActions=%d"),
		Copy.EmergentEventsTotal, Copy.RestDayLeisureTransitions, Copy.PeerFollowUpActionsExecuted));
	if (!Copy.EmergentCategoryCounts.IsEmpty())
	{
		TArray<FString> CatParts;
		for (const TPair<FString, int32>& Pair : Copy.EmergentCategoryCounts)
		{
			CatParts.Add(FString::Printf(TEXT("%s=%d"), *Pair.Key, Pair.Value));
		}
		Lines.Add(FString::Printf(TEXT("- EmergentCategories: %s"), *FString::Join(CatParts, TEXT(", "))));
	}
	for (const FString& Sample : Copy.EmergentEventSamples)
	{
		Lines.Add(FString::Printf(TEXT("  * %s"), *Sample));
	}
	Lines.Add(FString::Printf(
		TEXT("- CorpseLootEvents=%d | TotalLootedGold=%dg | ZeroCostEvents=%d | WitnessedCrimeEvents=%d"),
		Copy.CorpseLootEventsTotal, Copy.CorpseLootGoldTotal, Copy.CorpseLootZeroCostCount, Copy.CorpseLootWitnessedCrimeCount));
	for (const FString& Sample : Copy.CorpseLootSamples)
	{
		Lines.Add(FString::Printf(TEXT("  * %s"), *Sample));
	}

	const FString TxtReport = FString::Join(Lines, TEXT("\r\n")) + TEXT("\r\n");

	// Build matching machine-readable JSON report.
	const TSharedRef<FJsonObject> JsonRoot = MakeShared<FJsonObject>();
	JsonRoot->SetStringField(TEXT("session_id"), SessionId);
	JsonRoot->SetStringField(TEXT("map"), MapName);
	JsonRoot->SetNumberField(TEXT("world_sec"), WorldSec);
	JsonRoot->SetNumberField(TEXT("total_events"), EventsCopy);
	JsonRoot->SetNumberField(TEXT("total_snapshots"), Copy.TotalSnapshots);
	JsonRoot->SetNumberField(TEXT("daytime_snapshots"), Copy.DaytimeSnapshots);
	JsonRoot->SetNumberField(TEXT("daytime_clumped_snapshots"), Copy.DaytimeClumpedSnapshots);
	JsonRoot->SetNumberField(TEXT("daytime_clumping_pct"), DaytimeClumpPct);
	JsonRoot->SetNumberField(TEXT("peak_cluster_600cm"), Copy.PeakCluster600cm);
	JsonRoot->SetNumberField(TEXT("avg_inter_npc_dist_cm"), MeanAvgInterDist);
	JsonRoot->SetNumberField(TEXT("moving_while_posture_locked_frames"), Copy.TotalMovingWhilePostureLockedFrames);

	const TSharedRef<FJsonObject> PerNPCJson = MakeShared<FJsonObject>();
	for (const TPair<FName, FNPCActivityAuditBucket>& Pair : Copy.PerNPCActivity)
	{
		const FNPCActivityAuditBucket& B = Pair.Value;
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("samples"), B.TotalSamples);
		Obj->SetNumberField(TEXT("workstation"), B.WorkstationSamples);
		Obj->SetNumberField(TEXT("home_table"), B.HomeTableSamples);
		Obj->SetNumberField(TEXT("tavern"), B.TavernSamples);
		Obj->SetNumberField(TEXT("bed"), B.BedSamples);
		Obj->SetNumberField(TEXT("other_so"), B.OtherSmartObjSamples);
		Obj->SetNumberField(TEXT("idle"), B.IdleSamples);
		Obj->SetNumberField(TEXT("locked_move"), B.MovingWhilePostureLockedSamples);
		Obj->SetNumberField(TEXT("meals_home"), B.MealsHome);
		Obj->SetNumberField(TEXT("meals_tavern"), B.MealsTavern);
		Obj->SetNumberField(TEXT("meals_other"), B.MealsOther);
		PerNPCJson->SetObjectField(Pair.Key.ToString(), Obj);
	}
	JsonRoot->SetObjectField(TEXT("per_npc_activity"), PerNPCJson);

	const TSharedRef<FJsonObject> DoorNavJson = MakeShared<FJsonObject>();
	DoorNavJson->SetNumberField(TEXT("total_door_events"), Copy.TotalDoorEvents);
	DoorNavJson->SetNumberField(TEXT("indoor_nav_attempts"), Copy.IndoorNavAttempts);
	DoorNavJson->SetNumberField(TEXT("indoor_nav_successes"), Copy.IndoorNavSuccesses);
	DoorNavJson->SetNumberField(TEXT("indoor_nav_failures"), Copy.IndoorNavFailures);
	const TSharedRef<FJsonObject> DoorActsJson = MakeShared<FJsonObject>();
	for (const TPair<FString, int32>& Pair : Copy.DoorActionCounts) DoorActsJson->SetNumberField(Pair.Key, Pair.Value);
	DoorNavJson->SetObjectField(TEXT("door_actions"), DoorActsJson);
	const TSharedRef<FJsonObject> NavSubJson = MakeShared<FJsonObject>();
	for (const TPair<FString, int32>& Pair : Copy.NavSubTypeCounts) NavSubJson->SetNumberField(Pair.Key, Pair.Value);
	DoorNavJson->SetObjectField(TEXT("nav_subtypes"), NavSubJson);
	JsonRoot->SetObjectField(TEXT("door_and_nav"), DoorNavJson);

	const TSharedRef<FJsonObject> MealsJson = MakeShared<FJsonObject>();
	MealsJson->SetNumberField(TEXT("total"), Copy.MealTotal);
	MealsJson->SetNumberField(TEXT("home"), Copy.MealHomeCount);
	MealsJson->SetNumberField(TEXT("tavern"), Copy.MealTavernCount);
	MealsJson->SetNumberField(TEXT("other"), Copy.MealOtherCount);
	MealsJson->SetNumberField(TEXT("home_pct"), HomeMealPct);
	MealsJson->SetNumberField(TEXT("tavern_pct"), TavernMealPct);
	JsonRoot->SetObjectField(TEXT("meals"), MealsJson);

	const TSharedRef<FJsonObject> EconJson = MakeShared<FJsonObject>();
	for (const TPair<FName, FEconomyAuditBucket>& Pair : Copy.PerNPCEconomy)
	{
		const FEconomyAuditBucket& E = Pair.Value;
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("crafted"), E.CraftsProduced);
		Obj->SetNumberField(TEXT("skipped_full"), E.CraftsSkippedFull);
		Obj->SetNumberField(TEXT("wholesale_sales"), E.WholesaleSales);
		Obj->SetNumberField(TEXT("restocks_ok"), E.RestocksOk);
		Obj->SetNumberField(TEXT("restocks_failed"), E.RestocksFailed);
		Obj->SetNumberField(TEXT("shortage_barks"), E.ShortageBarks);
		Obj->SetNumberField(TEXT("morning_restocks"), E.MorningRestocks);
		Obj->SetNumberField(TEXT("wallet_desyncs"), E.WalletDesyncCount);
		Obj->SetNumberField(TEXT("last_stock"), E.LastVisualStock);
		Obj->SetNumberField(TEXT("last_max_stock"), E.LastMaxStock);
		Obj->SetNumberField(TEXT("last_ni_gold"), E.LastNIGold);
		Obj->SetNumberField(TEXT("last_vital_gold"), E.LastVitalGold);
		EconJson->SetObjectField(Pair.Key.ToString(), Obj);
	}
	JsonRoot->SetObjectField(TEXT("economy"), EconJson);

	const TSharedRef<FJsonObject> TheftJson = MakeShared<FJsonObject>();
	TheftJson->SetNumberField(TEXT("attempts"), Copy.TheftAttemptsTotal);
	TheftJson->SetNumberField(TEXT("resolved_theft"), Copy.TheftResolvedCount);
	TheftJson->SetNumberField(TEXT("paid_purchase"), Copy.TheftPaidPurchaseCount);
	TheftJson->SetNumberField(TEXT("witness_evals"), Copy.WitnessEvalsTotal);
	TheftJson->SetNumberField(TEXT("witnessed_ok"), Copy.WitnessedOkCount);
	TheftJson->SetNumberField(TEXT("l1_count"), Copy.EscalatedL1Count);
	TheftJson->SetNumberField(TEXT("l2_count"), Copy.EscalatedL2Count);
	TheftJson->SetNumberField(TEXT("l3_count"), Copy.EscalatedL3Count);
	TheftJson->SetNumberField(TEXT("callout_ui_opened"), Copy.CalloutUIOpenedCount);
	TheftJson->SetNumberField(TEXT("option1_available"), Copy.Option1AvailableCount);
	TheftJson->SetNumberField(TEXT("surrender_resolved"), Copy.SurrenderResolvedCount);
	const TSharedRef<FJsonObject> RejectJson = MakeShared<FJsonObject>();
	for (const TPair<FString, int32>& Pair : Copy.WitnessRejectReasonCounts) RejectJson->SetNumberField(Pair.Key, Pair.Value);
	TheftJson->SetObjectField(TEXT("witness_reject_reasons"), RejectJson);
	JsonRoot->SetObjectField(TEXT("theft_funnel"), TheftJson);

	const TSharedRef<FJsonObject> AnomJson = MakeShared<FJsonObject>();
	for (const TPair<FString, int32>& Pair : Copy.AnomalyCounts) AnomJson->SetNumberField(Pair.Key, Pair.Value);
	JsonRoot->SetObjectField(TEXT("anomalies"), AnomJson);

	const TSharedRef<FJsonObject> SovJson = MakeShared<FJsonObject>();
	SovJson->SetNumberField(TEXT("total"), Copy.SovereigntyTotal);
	SovJson->SetNumberField(TEXT("approved"), Copy.SovereigntyApproved);
	SovJson->SetNumberField(TEXT("rejected"), Copy.SovereigntyRejected);
	SovJson->SetNumberField(TEXT("shop_open"), Copy.ShopOpenCount);
	SovJson->SetNumberField(TEXT("shop_negotiation_ok"), Copy.ShopNegotiationOk);
	SovJson->SetNumberField(TEXT("shop_negotiation_rejected"), Copy.ShopNegotiationRejected);
	SovJson->SetNumberField(TEXT("backroom_reveal_ok"), Copy.BackroomRevealOk);
	SovJson->SetNumberField(TEXT("backroom_reveal_rejected"), Copy.BackroomRevealRejected);
	SovJson->SetNumberField(TEXT("commission_created"), Copy.CommissionCreated);
	SovJson->SetNumberField(TEXT("commission_checked"), Copy.CommissionChecked);
	SovJson->SetNumberField(TEXT("commission_delivered"), Copy.CommissionDelivered);
	SovJson->SetNumberField(TEXT("bribe_accepted"), Copy.BribeAccepted);
	SovJson->SetNumberField(TEXT("bribe_refused"), Copy.BribeRefused);
	SovJson->SetNumberField(TEXT("direct_trade_ok"), Copy.DirectTradeOk);
	SovJson->SetNumberField(TEXT("injection_blocked"), Copy.InjectionBlockedCount);
	JsonRoot->SetObjectField(TEXT("sovereignty"), SovJson);

	const TSharedRef<FJsonObject> CombatAuditJson = MakeShared<FJsonObject>();
	CombatAuditJson->SetNumberField(TEXT("combat_events_total"), Copy.CombatEventsTotal);
	CombatAuditJson->SetNumberField(TEXT("combat_damage_events"), Copy.CombatDamageEvents);
	CombatAuditJson->SetNumberField(TEXT("combat_damage_total"), Copy.CombatDamageTotal);
	CombatAuditJson->SetNumberField(TEXT("combat_retaliation_events"), Copy.CombatRetaliationEvents);
	CombatAuditJson->SetNumberField(TEXT("combat_bystander_assist_events"), Copy.CombatBystanderAssistEvents);
	CombatAuditJson->SetNumberField(TEXT("combat_ko_or_death_events"), Copy.CombatKoOrDeathEvents);
	CombatAuditJson->SetNumberField(TEXT("theft_audit_unseen_logged"), Copy.TheftAuditUnseenLogged);
	CombatAuditJson->SetNumberField(TEXT("theft_audit_dawn_discovered"), Copy.TheftAuditDawnDiscovered);
	JsonRoot->SetObjectField(TEXT("simgas_combat_and_theft_audit"), CombatAuditJson);

	const TSharedRef<FJsonObject> Section9Json = MakeShared<FJsonObject>();
	Section9Json->SetNumberField(TEXT("emergent_events_total"), Copy.EmergentEventsTotal);
	Section9Json->SetNumberField(TEXT("rest_day_leisure_transitions"), Copy.RestDayLeisureTransitions);
	Section9Json->SetNumberField(TEXT("peer_follow_up_actions"), Copy.PeerFollowUpActionsExecuted);
	const TSharedRef<FJsonObject> EmergentCatJson = MakeShared<FJsonObject>();
	for (const TPair<FString, int32>& Pair : Copy.EmergentCategoryCounts) EmergentCatJson->SetNumberField(Pair.Key, Pair.Value);
	Section9Json->SetObjectField(TEXT("emergent_categories"), EmergentCatJson);
	Section9Json->SetNumberField(TEXT("corpse_loot_events_total"), Copy.CorpseLootEventsTotal);
	Section9Json->SetNumberField(TEXT("corpse_loot_gold_total"), Copy.CorpseLootGoldTotal);
	Section9Json->SetNumberField(TEXT("corpse_loot_zero_cost_count"), Copy.CorpseLootZeroCostCount);
	Section9Json->SetNumberField(TEXT("corpse_loot_witnessed_crime_count"), Copy.CorpseLootWitnessedCrimeCount);
	JsonRoot->SetObjectField(TEXT("calendar_corpse_and_emergent_world"), Section9Json);

	FString PrettyJson;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> PrettyWriter =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&PrettyJson);
	FJsonSerializer::Serialize(JsonRoot, PrettyWriter);

	{
		FScopeLock Lock(&WriteMutex);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(TxtLatestPath), true);
		FFileHelper::SaveStringToFile(TxtReport, *TxtLatestPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FFileHelper::SaveStringToFile(PrettyJson, *JsonLatestPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		if (!TxtArchivePath.IsEmpty())
		{
			FFileHelper::SaveStringToFile(TxtReport, *TxtArchivePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
		if (!JsonArchivePath.IsEmpty())
		{
			FFileHelper::SaveStringToFile(PrettyJson, *JsonArchivePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
	}

	UE_LOG(LogEGA, Display, TEXT("[EGA_GameplayDiag][AuditReport] Saved TXT=%s JSON=%s"), *TxtLatestPath, *JsonLatestPath);
	return TxtReport;
}

FString UEGA_LiveTelemetryWorldSubsystem::EscapeJsonString(const FString& Input)
{
	FString Out = Input;
	Out.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
	Out.ReplaceInline(TEXT("\""), TEXT("\\\""));
	Out.ReplaceInline(TEXT("\r"), TEXT("\\r"));
	Out.ReplaceInline(TEXT("\n"), TEXT("\\n"));
	return Out;
}
