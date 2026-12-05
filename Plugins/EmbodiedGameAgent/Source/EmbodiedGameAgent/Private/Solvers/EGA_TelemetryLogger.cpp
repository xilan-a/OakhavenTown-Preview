// Copyright Cooker Project. All Rights Reserved.

#include "Solvers/EGA_TelemetryLogger.h"

#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"

namespace EGA_TelemetryLoggerInternal
{
	using FCondensedJsonWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

	static FCriticalSection& GetGlobalTelemetryFileMutex()
	{
		static FCriticalSection GlobalMutex;
		return GlobalMutex;
	}

	static bool LoadUtf8LinesFromFile(const FString& FilePath, TArray<FString>& OutLines)
	{
		OutLines.Reset();
		TArray<uint8> RawBytes;
		if (!FFileHelper::LoadFileToArray(RawBytes, *FilePath, FILEREAD_Silent)) return false;
		if (RawBytes.Num() == 0) return true;

		int32 ByteOffset = 0;
		if (RawBytes.Num() >= 3 && RawBytes[0] == 0xEF && RawBytes[1] == 0xBB && RawBytes[2] == 0xBF)
		{
			ByteOffset = 3;
		}

		const int32 PayloadLen = RawBytes.Num() - ByteOffset;
		if (PayloadLen <= 0) return true;

		const FUTF8ToTCHAR Utf8Converter(reinterpret_cast<const ANSICHAR*>(RawBytes.GetData() + ByteOffset), PayloadLen);
		const FString DecodedContent(Utf8Converter.Length(), Utf8Converter.Get());

		TArray<FString> RawSplitLines;
		DecodedContent.ParseIntoArrayLines(RawSplitLines, true);
		for (FString& Line : RawSplitLines)
		{
			Line.TrimStartAndEndInline();
			if (!Line.IsEmpty())
			{
				OutLines.Add(MoveTemp(Line));
			}
		}
		return true;
	}
}

bool FEGA_TelemetryLogger::IsTelemetryEnabled()
{
	return IsTelemetryEnabled(UEGA_DeveloperSettings::GetActiveConfig());
}

bool FEGA_TelemetryLogger::IsTelemetryEnabled(const FEGA_FeatureConfig& Config)
{
	return Config.CoreAndTier.bEnableEmergentAgentEngine && Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger;
}

FString FEGA_TelemetryLogger::BuildDefaultJsonlFilePath(const FString& SessionName)
{
	const FString SafeSession = SessionName.IsEmpty() ? TEXT("DefaultSession") : FPaths::MakeValidFileName(SessionName);
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("EGA"), TEXT("Telemetry"), SafeSession + TEXT(".jsonl"));
}

FString FEGA_TelemetryLogger::TaskTypeToString(EEGA_TelemetryTaskType TaskType)
{
	switch (TaskType)
	{
	case EEGA_TelemetryTaskType::ActorStream:
		return TEXT("ActorStream");
	case EEGA_TelemetryTaskType::MemoryConsolidation:
		return TEXT("MemoryConsolidation");
	case EEGA_TelemetryTaskType::DirectorBatch:
		return TEXT("DirectorBatch");
	default:
		return TEXT("ActorStream");
	}
}

EEGA_TelemetryTaskType FEGA_TelemetryLogger::ParseTaskType(const FString& Value)
{
	if (Value.Equals(TEXT("MemoryConsolidation"), ESearchCase::IgnoreCase)) return EEGA_TelemetryTaskType::MemoryConsolidation;
	if (Value.Equals(TEXT("DirectorBatch"), ESearchCase::IgnoreCase)) return EEGA_TelemetryTaskType::DirectorBatch;
	return EEGA_TelemetryTaskType::ActorStream;
}

FString FEGA_TelemetryLogger::QualityLabelToString(EEGA_TelemetryQualityLabel Label)
{
	switch (Label)
	{
	case EEGA_TelemetryQualityLabel::GoodSample:
		return TEXT("GoodSample");
	case EEGA_TelemetryQualityLabel::BadSample:
		return TEXT("BadSample");
	case EEGA_TelemetryQualityLabel::Unlabeled:
	default:
		return TEXT("Unlabeled");
	}
}

EEGA_TelemetryQualityLabel FEGA_TelemetryLogger::ParseQualityLabel(const FString& Value)
{
	if (Value.Equals(TEXT("GoodSample"), ESearchCase::IgnoreCase)) return EEGA_TelemetryQualityLabel::GoodSample;
	if (Value.Equals(TEXT("BadSample"), ESearchCase::IgnoreCase)) return EEGA_TelemetryQualityLabel::BadSample;
	return EEGA_TelemetryQualityLabel::Unlabeled;
}

FString FEGA_TelemetryLogger::SerializeRecordToJsonLine(const FEGA_TelemetryRecord& Record)
{
	TSharedRef<FJsonObject> RootObj = MakeShared<FJsonObject>();

	const FGuid EffectiveGuid = Record.TurnId.IsValid() ? Record.TurnId : FGuid::NewGuid();
	const FDateTime EffectiveUtc = Record.RecordedUtc.GetTicks() > 0 ? Record.RecordedUtc : FDateTime::UtcNow();

	RootObj->SetStringField(TEXT("turn_id"), EffectiveGuid.ToString(EGuidFormats::DigitsWithHyphensLower));
	RootObj->SetStringField(TEXT("session_id"), Record.SessionId);
	RootObj->SetStringField(TEXT("npc_id"), Record.NPCId.IsNone() ? FString() : Record.NPCId.ToString());
	RootObj->SetStringField(TEXT("subject_key"), Record.SubjectKey.IsNone() ? FString() : Record.SubjectKey.ToString());
	RootObj->SetStringField(TEXT("task_type"), TaskTypeToString(Record.TaskType));
	RootObj->SetStringField(TEXT("static_prefix_prompt"), Record.StaticPrefixPrompt);
	RootObj->SetStringField(TEXT("dynamic_suffix_prompt"), Record.DynamicSuffixPrompt);
	RootObj->SetStringField(TEXT("extracted_think_trace"), Record.ExtractedThinkTrace);
	RootObj->SetStringField(TEXT("structured_output_json"), Record.StructuredOutputJson);
	RootObj->SetNumberField(TEXT("latency_ttft_ms"), Record.LatencyTTFTMs);
	RootObj->SetNumberField(TEXT("latency_total_ms"), Record.LatencyTotalMs);
	RootObj->SetStringField(TEXT("quality_label"), QualityLabelToString(Record.QualityLabel));
	RootObj->SetStringField(TEXT("recorded_utc"), EffectiveUtc.ToIso8601());

	const bool bHasSystem1DistillationData =
		Record.TaskType == EEGA_TelemetryTaskType::ActorStream
		|| !Record.System1SourceLabel.IsEmpty()
		|| !Record.System1PredictedEmotion.IsEmpty()
		|| !Record.System1PredictedIntentTag.IsEmpty()
		|| Record.System1JailbreakScore > 0.0f
		|| Record.System1OffenseScore > 0.0f
		|| Record.System1LatencyMs > 0.0f;
	if (bHasSystem1DistillationData)
	{
		RootObj->SetStringField(TEXT("system1_source_label"), Record.System1SourceLabel);
		RootObj->SetNumberField(TEXT("system1_jailbreak_score"), Record.System1JailbreakScore);
		RootObj->SetStringField(TEXT("system1_predicted_emotion"), Record.System1PredictedEmotion);
		RootObj->SetStringField(TEXT("system1_predicted_intent_tag"), Record.System1PredictedIntentTag);
		RootObj->SetNumberField(TEXT("system1_offense_score"), Record.System1OffenseScore);
		RootObj->SetNumberField(TEXT("system1_latency_ms"), Record.System1LatencyMs);
	}

	FString CompactJsonLine;
	const TSharedRef<EGA_TelemetryLoggerInternal::FCondensedJsonWriter> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&CompactJsonLine);
	FJsonSerializer::Serialize(RootObj, Writer);

	CompactJsonLine.ReplaceInline(TEXT("\r"), TEXT(""));
	CompactJsonLine.ReplaceInline(TEXT("\n"), TEXT(""));
	return CompactJsonLine;
}

bool FEGA_TelemetryLogger::DeserializeRecordFromJsonLine(const FString& JsonLine, FEGA_TelemetryRecord& OutRecord)
{
	if (JsonLine.IsEmpty()) return false;

	TSharedPtr<FJsonObject> RootObj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonLine);
	if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid()) return false;

	OutRecord = FEGA_TelemetryRecord();

	FString TurnIdStr;
	if (RootObj->TryGetStringField(TEXT("turn_id"), TurnIdStr) && !TurnIdStr.IsEmpty())
	{
		FGuid::Parse(TurnIdStr, OutRecord.TurnId);
	}

	RootObj->TryGetStringField(TEXT("session_id"), OutRecord.SessionId);

	FString NpcIdStr;
	if (RootObj->TryGetStringField(TEXT("npc_id"), NpcIdStr) && !NpcIdStr.IsEmpty())
	{
		OutRecord.NPCId = FName(*NpcIdStr);
	}

	FString SubjectKeyStr;
	if (RootObj->TryGetStringField(TEXT("subject_key"), SubjectKeyStr) && !SubjectKeyStr.IsEmpty())
	{
		OutRecord.SubjectKey = FName(*SubjectKeyStr);
	}

	FString TaskTypeStr;
	if (RootObj->TryGetStringField(TEXT("task_type"), TaskTypeStr))
	{
		OutRecord.TaskType = ParseTaskType(TaskTypeStr);
	}

	RootObj->TryGetStringField(TEXT("static_prefix_prompt"), OutRecord.StaticPrefixPrompt);
	RootObj->TryGetStringField(TEXT("dynamic_suffix_prompt"), OutRecord.DynamicSuffixPrompt);
	RootObj->TryGetStringField(TEXT("extracted_think_trace"), OutRecord.ExtractedThinkTrace);
	RootObj->TryGetStringField(TEXT("structured_output_json"), OutRecord.StructuredOutputJson);
	RootObj->TryGetNumberField(TEXT("latency_ttft_ms"), OutRecord.LatencyTTFTMs);
	RootObj->TryGetNumberField(TEXT("latency_total_ms"), OutRecord.LatencyTotalMs);

	FString QualityLabelStr;
	if (RootObj->TryGetStringField(TEXT("quality_label"), QualityLabelStr))
	{
		OutRecord.QualityLabel = ParseQualityLabel(QualityLabelStr);
	}

	FString RecordedUtcStr;
	if (RootObj->TryGetStringField(TEXT("recorded_utc"), RecordedUtcStr) && !RecordedUtcStr.IsEmpty())
	{
		FDateTime::ParseIso8601(*RecordedUtcStr, OutRecord.RecordedUtc);
	}

	RootObj->TryGetStringField(TEXT("system1_source_label"), OutRecord.System1SourceLabel);
	double System1Num = 0.0;
	if (RootObj->TryGetNumberField(TEXT("system1_jailbreak_score"), System1Num))
	{
		OutRecord.System1JailbreakScore = static_cast<float>(System1Num);
	}
	RootObj->TryGetStringField(TEXT("system1_predicted_emotion"), OutRecord.System1PredictedEmotion);
	RootObj->TryGetStringField(TEXT("system1_predicted_intent_tag"), OutRecord.System1PredictedIntentTag);
	if (RootObj->TryGetNumberField(TEXT("system1_offense_score"), System1Num))
	{
		OutRecord.System1OffenseScore = static_cast<float>(System1Num);
	}
	if (RootObj->TryGetNumberField(TEXT("system1_latency_ms"), System1Num))
	{
		OutRecord.System1LatencyMs = static_cast<float>(System1Num);
	}

	return true;
}

bool FEGA_TelemetryLogger::AppendRecord(const FEGA_TelemetryRecord& Record, const FString& TargetJsonlFilePath) const
{
	return AppendRecord(Record, TargetJsonlFilePath, UEGA_DeveloperSettings::GetActiveConfig());
}

bool FEGA_TelemetryLogger::AppendRecord(
	const FEGA_TelemetryRecord& Record,
	const FString& TargetJsonlFilePath,
	const FEGA_FeatureConfig& Config) const
{
	// Zero-Fake-Switch: MUST short-circuit BEFORE any directory creation or disk I/O!
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine || !Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger) return false;
	if (TargetJsonlFilePath.IsEmpty()) return false;

	const FString TerminatedLine = SerializeRecordToJsonLine(Record) + TEXT("\r\n");

	FScopeLock InstanceLock(&FileMutex);
	FScopeLock GlobalLock(&EGA_TelemetryLoggerInternal::GetGlobalTelemetryFileMutex());

	const FString ParentDir = FPaths::GetPath(TargetJsonlFilePath);
	if (!ParentDir.IsEmpty() && !IFileManager::Get().DirectoryExists(*ParentDir))
	{
		IFileManager::Get().MakeDirectory(*ParentDir, true);
	}

	return FFileHelper::SaveStringToFile(
		TerminatedLine,
		*TargetJsonlFilePath,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&IFileManager::Get(),
		FILEWRITE_Append);
}

bool FEGA_TelemetryLogger::UpdateTurnQualityLabel(
	const FGuid& TurnId,
	EEGA_TelemetryQualityLabel NewLabel,
	const FString& TargetJsonlFilePath) const
{
	if (!TurnId.IsValid() || TargetJsonlFilePath.IsEmpty()) return false;

	FScopeLock InstanceLock(&FileMutex);
	FScopeLock GlobalLock(&EGA_TelemetryLoggerInternal::GetGlobalTelemetryFileMutex());

	if (!IFileManager::Get().FileExists(*TargetJsonlFilePath)) return false;

	TArray<FString> ExistingLines;
	if (!EGA_TelemetryLoggerInternal::LoadUtf8LinesFromFile(TargetJsonlFilePath, ExistingLines)) return false;
	if (ExistingLines.Num() == 0) return false;

	bool bFoundAndUpdated = false;
	TArray<FString> RewrittenLines;
	RewrittenLines.Reserve(ExistingLines.Num());

	for (const FString& Line : ExistingLines)
	{
		FEGA_TelemetryRecord ParsedRecord;
		if (DeserializeRecordFromJsonLine(Line, ParsedRecord) && ParsedRecord.TurnId == TurnId)
		{
			ParsedRecord.QualityLabel = NewLabel;
			RewrittenLines.Add(SerializeRecordToJsonLine(ParsedRecord));
			bFoundAndUpdated = true;
		}
		else
		{
			RewrittenLines.Add(Line);
		}
	}

	if (!bFoundAndUpdated) return false;

	const FString RebuiltFilePayload = FString::Join(RewrittenLines, TEXT("\r\n")) + TEXT("\r\n");
	const FString TempJsonlPath = TargetJsonlFilePath + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(
		RebuiltFilePayload,
		*TempJsonlPath,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&IFileManager::Get(),
		FILEWRITE_None))
	{
		IFileManager::Get().Delete(*TempJsonlPath, false, true, true);
		return false;
	}

	if (!IFileManager::Get().Move(*TargetJsonlFilePath, *TempJsonlPath, true, true, false, true))
	{
		IFileManager::Get().Delete(*TempJsonlPath, false, true, true);
		return false;
	}
	return true;
}

bool FEGA_TelemetryLogger::ReadAllRecords(const FString& TargetJsonlFilePath, TArray<FEGA_TelemetryRecord>& OutRecords) const
{
	OutRecords.Reset();
	if (TargetJsonlFilePath.IsEmpty()) return false;

	FScopeLock InstanceLock(&FileMutex);
	FScopeLock GlobalLock(&EGA_TelemetryLoggerInternal::GetGlobalTelemetryFileMutex());

	if (!IFileManager::Get().FileExists(*TargetJsonlFilePath)) return false;

	TArray<FString> Lines;
	if (!EGA_TelemetryLoggerInternal::LoadUtf8LinesFromFile(TargetJsonlFilePath, Lines)) return false;

	OutRecords.Reserve(Lines.Num());
	for (const FString& Line : Lines)
	{
		FEGA_TelemetryRecord Parsed;
		if (!DeserializeRecordFromJsonLine(Line, Parsed)) return false;
		OutRecords.Add(MoveTemp(Parsed));
	}
	return true;
}
