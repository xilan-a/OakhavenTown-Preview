// Copyright Cooker Project. All Rights Reserved.

#include "Subsystems/EGA_PromptInspectorRecorder.h"

#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace EGA_PromptInspectorInternal
{
	static bool IsTokenChar(TCHAR Ch)
	{
		return FChar::IsAlnum(Ch) || Ch == TEXT('-') || Ch == TEXT('_') || Ch == TEXT('.') || Ch == TEXT('+') || Ch == TEXT('/') || Ch == TEXT('=');
	}

	static void RedactPrefixToken(FString& Text, const TCHAR* Prefix, int32 MinTokenLen, const TCHAR* Replacement)
	{
		if (Text.IsEmpty() || !Prefix) return;
		const int32 PrefixLen = FCString::Strlen(Prefix);
		if (PrefixLen <= 0) return;

		int32 SearchPos = 0;
		while (SearchPos < Text.Len())
		{
			const int32 FoundIdx = Text.Find(Prefix, ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchPos);
			if (FoundIdx == INDEX_NONE) break;

			int32 TokStart = FoundIdx + PrefixLen;
			int32 TokEnd = TokStart;
			while (TokEnd < Text.Len() && IsTokenChar(Text[TokEnd])) ++TokEnd;

			if ((TokEnd - TokStart) >= MinTokenLen)
			{
				const FString RepStr(Replacement);
				Text = Text.Left(FoundIdx) + RepStr + Text.Mid(TokEnd);
				SearchPos = FoundIdx + RepStr.Len();
			}
			else
			{
				SearchPos = TokStart;
			}
		}
	}

	static void RedactKeyedValue(FString& Text, const TCHAR* KeyLiteral)
	{
		if (Text.IsEmpty() || !KeyLiteral) return;
		const int32 KeyLen = FCString::Strlen(KeyLiteral);
		if (KeyLen <= 0) return;

		int32 SearchPos = 0;
		while (SearchPos < Text.Len())
		{
			const int32 KeyIdx = Text.Find(KeyLiteral, ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchPos);
			if (KeyIdx == INDEX_NONE) break;

			int32 Pos = KeyIdx + KeyLen;
			if (Pos < Text.Len() && (Text[Pos] == TEXT('"') || Text[Pos] == TEXT('\''))) ++Pos;
			while (Pos < Text.Len() && (Text[Pos] == TEXT(' ') || Text[Pos] == TEXT('\t'))) ++Pos;
			if (Pos >= Text.Len() || (Text[Pos] != TEXT(':') && Text[Pos] != TEXT('=')))
			{
				SearchPos = KeyIdx + KeyLen;
				continue;
			}
			++Pos;
			while (Pos < Text.Len() && (Text[Pos] == TEXT(' ') || Text[Pos] == TEXT('\t'))) ++Pos;
			if (Pos >= Text.Len()) break;

			int32 ValStart = Pos;
			int32 ValEnd = Pos;
			if (Text[Pos] == TEXT('"') || Text[Pos] == TEXT('\''))
			{
				const TCHAR Quote = Text[Pos];
				ValStart = Pos + 1;
				ValEnd = ValStart;
				while (ValEnd < Text.Len() && Text[ValEnd] != Quote && Text[ValEnd] != TEXT('\n') && Text[ValEnd] != TEXT('\r'))
				{
					if (Text[ValEnd] == TEXT('\\') && ValEnd + 1 < Text.Len()) ValEnd += 2;
					else ++ValEnd;
				}
			}
			else
			{
				while (ValEnd < Text.Len()
					&& !FChar::IsWhitespace(Text[ValEnd])
					&& Text[ValEnd] != TEXT(',')
					&& Text[ValEnd] != TEXT('}')
					&& Text[ValEnd] != TEXT(';')
					&& Text[ValEnd] != TEXT('"'))
				{
					++ValEnd;
				}
			}

			if (ValEnd > ValStart)
			{
				const FString CurrentVal = Text.Mid(ValStart, ValEnd - ValStart);
				if (!CurrentVal.Equals(TEXT("[REDACTED]"), ESearchCase::CaseSensitive))
				{
					const FString Redacted(TEXT("[REDACTED]"));
					Text = Text.Left(ValStart) + Redacted + Text.Mid(ValEnd);
					SearchPos = ValStart + Redacted.Len();
					continue;
				}
			}
			SearchPos = ValEnd;
		}
	}

	static FString NormalizeToCrlf(const FString& Input)
	{
		FString Normalized = Input;
		Normalized.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		Normalized.ReplaceInline(TEXT("\r"), TEXT("\n"));
		Normalized.ReplaceInline(TEXT("\n"), TEXT("\r\n"));
		return Normalized;
	}

	static void TryExtractSpeechAndToolFromStructuredJson(
		const FString& RawJson,
		FString& OutSpeech,
		FString& OutToolName,
		FString& OutToolArgsJson)
	{
		if (RawJson.IsEmpty()) return;
		TSharedPtr<FJsonObject> RootObj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJson);
		if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid()) return;

		if (OutSpeech.IsEmpty()) RootObj->TryGetStringField(TEXT("speech"), OutSpeech);

		const TSharedPtr<FJsonObject>* ToolObjPtr = nullptr;
		if (RootObj->TryGetObjectField(TEXT("mcp_tool_call"), ToolObjPtr) && ToolObjPtr && (*ToolObjPtr).IsValid())
		{
			const TSharedPtr<FJsonObject>& ToolObj = *ToolObjPtr;
			if (OutToolName.IsEmpty()) ToolObj->TryGetStringField(TEXT("tool_name"), OutToolName);
			if (OutToolArgsJson.IsEmpty())
			{
				FString CompactArgs;
				const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
					TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&CompactArgs);
				FJsonSerializer::Serialize(ToolObj.ToSharedRef(), Writer);
				OutToolArgsJson = MoveTemp(CompactArgs);
			}
		}
	}
}

FString FEGA_PromptInspectRecord::FormatFullSlotPrompt() const
{
	TArray<FString> Parts;
	if (!SystemPrompt.TrimStartAndEnd().IsEmpty())
	{
		Parts.Add(TEXT("=== [SYSTEM PROMPT] ==="));
		Parts.Add(SystemPrompt);
	}
	if (!UserPrompt.TrimStartAndEnd().IsEmpty())
	{
		Parts.Add(TEXT("=== [USER PROMPT / SLOTS 1-8] ==="));
		Parts.Add(UserPrompt);
	}
	return FString::Join(Parts, TEXT("\r\n\r\n"));
}

int32 FEGA_PromptInspectRecord::EstimatePromptChars() const
{
	return SystemPrompt.Len() + UserPrompt.Len();
}

int32 FEGA_PromptInspectRecord::EstimatePromptTokens() const
{
	const int32 TotalChars = EstimatePromptChars();
	if (TotalChars <= 0) return 0;
	return FMath::Max(1, FMath::CeilToInt(static_cast<float>(TotalChars) / 2.6f));
}

FEGA_PromptInspectorRecorder& FEGA_PromptInspectorRecorder::Get()
{
	static FEGA_PromptInspectorRecorder Instance;
	return Instance;
}

FOnEGAPromptRecordCaptured& FEGA_PromptInspectorRecorder::OnPromptRecordCaptured()
{
	return PromptRecordCapturedDelegate;
}

FString FEGA_PromptInspectorRecorder::GetPromptInspectorDirectory() const
{
	FScopeLock Lock(&DataMutex);
	if (!OutputDirOverride.IsEmpty()) return OutputDirOverride;
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("EGA"), TEXT("PromptInspector"));
}

FString FEGA_PromptInspectorRecorder::GetLatestSessionMarkdownPath() const
{
	return FPaths::Combine(GetPromptInspectorDirectory(), TEXT("latest_session.md"));
}

FString FEGA_PromptInspectorRecorder::GetLatestSessionJsonlPath() const
{
	return FPaths::Combine(GetPromptInspectorDirectory(), TEXT("latest_session.jsonl"));
}

FString FEGA_PromptInspectorRecorder::GetLatestByNpcDirectory() const
{
	return FPaths::Combine(GetPromptInspectorDirectory(), TEXT("latest_by_npc"));
}

void FEGA_PromptInspectorRecorder::SetOutputDirectoryOverrideForTesting(const FString& InOverrideDir)
{
	FScopeLock Lock(&DataMutex);
	OutputDirOverride = InOverrideDir.TrimStartAndEnd();
}

void FEGA_PromptInspectorRecorder::ClearInMemoryRecords()
{
	FScopeLock Lock(&DataMutex);
	InMemoryRecords.Reset();
	TurnCounter = 0;
}

void FEGA_PromptInspectorRecorder::GetInMemoryRecords(TArray<FEGA_PromptInspectRecord>& OutRecords) const
{
	FScopeLock Lock(&DataMutex);
	OutRecords = InMemoryRecords;
}

int32 FEGA_PromptInspectorRecorder::GetInMemoryRecordCount() const
{
	FScopeLock Lock(&DataMutex);
	return InMemoryRecords.Num();
}

FString FEGA_PromptInspectorRecorder::GetActiveSessionId() const
{
	FScopeLock Lock(&DataMutex);
	return ActiveSessionId;
}

void FEGA_PromptInspectorRecorder::StashWireMetadataForRequest(
	const FGuid& RequestId,
	const FEGA_PromptWireMetadata& Metadata)
{
	if (!RequestId.IsValid()) return;
	FScopeLock Lock(&DataMutex);
	if (StashedWireMetadataByRequest.Num() > 128)
	{
		StashedWireMetadataByRequest.Reset();
	}
	StashedWireMetadataByRequest.Add(RequestId, Metadata);
}

void FEGA_PromptInspectorRecorder::UpdateAcpSessionIdForRequest(
	const FGuid& RequestId,
	const FString& AcpSessionId)
{
	if (!RequestId.IsValid() || AcpSessionId.TrimStartAndEnd().IsEmpty()) return;
	FScopeLock Lock(&DataMutex);
	if (FEGA_PromptWireMetadata* Existing = StashedWireMetadataByRequest.Find(RequestId))
	{
		Existing->IsolatedAcpSessionId = AcpSessionId.TrimStartAndEnd();
	}
	else
	{
		FEGA_PromptWireMetadata Created;
		Created.IsolatedAcpSessionId = AcpSessionId.TrimStartAndEnd();
		StashedWireMetadataByRequest.Add(RequestId, MoveTemp(Created));
	}
}

bool FEGA_PromptInspectorRecorder::ConsumeWireMetadataForRequest(
	const FGuid& RequestId,
	FEGA_PromptWireMetadata& OutMetadata)
{
	if (!RequestId.IsValid()) return false;
	FScopeLock Lock(&DataMutex);
	return StashedWireMetadataByRequest.RemoveAndCopyValue(RequestId, OutMetadata);
}

void FEGA_PromptInspectorRecorder::EnsureOutputDirectoriesLocked(const FString& RootDir) const
{
	IFileManager::Get().MakeDirectory(*RootDir, true);
	IFileManager::Get().MakeDirectory(*FPaths::Combine(RootDir, TEXT("latest_by_npc")), true);
}

FString FEGA_PromptInspectorRecorder::SanitizeFilenameToken(const FString& RawToken)
{
	FString Cleaned = RawToken.TrimStartAndEnd();
	if (Cleaned.IsEmpty()) return TEXT("Unknown");

	FString Out;
	Out.Reserve(Cleaned.Len());
	for (const TCHAR Ch : Cleaned)
	{
		if (FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-') || Ch == TEXT('.'))
		{
			Out.AppendChar(Ch);
		}
		else
		{
			Out.AppendChar(TEXT('_'));
		}
	}
	if (Out.Len() > 80) Out = Out.Left(80);
	return Out.IsEmpty() ? TEXT("Unknown") : Out;
}

FString FEGA_PromptInspectorRecorder::SanitizeNoSecrets(const FString& Input)
{
	if (Input.IsEmpty()) return Input;

	FString Out = Input;
	EGA_PromptInspectorInternal::RedactPrefixToken(Out, TEXT("Bearer "), 8, TEXT("Bearer [REDACTED]"));
	EGA_PromptInspectorInternal::RedactPrefixToken(Out, TEXT("sk-"), 10, TEXT("[REDACTED_API_KEY]"));
	EGA_PromptInspectorInternal::RedactPrefixToken(Out, TEXT("sk_live_"), 10, TEXT("[REDACTED_API_KEY]"));
	EGA_PromptInspectorInternal::RedactPrefixToken(Out, TEXT("sk_test_"), 10, TEXT("[REDACTED_API_KEY]"));
	EGA_PromptInspectorInternal::RedactPrefixToken(Out, TEXT("AIza"), 12, TEXT("[REDACTED_API_KEY]"));
	EGA_PromptInspectorInternal::RedactPrefixToken(Out, TEXT("ya29."), 12, TEXT("[REDACTED_OAUTH_TOKEN]"));
	EGA_PromptInspectorInternal::RedactPrefixToken(Out, TEXT("ghp_"), 12, TEXT("[REDACTED_TOKEN]"));
	EGA_PromptInspectorInternal::RedactPrefixToken(Out, TEXT("gho_"), 12, TEXT("[REDACTED_TOKEN]"));

	static const TCHAR* SecretKeys[] = {
		TEXT("oauth_creds"),
		TEXT("access_token"),
		TEXT("refresh_token"),
		TEXT("id_token"),
		TEXT("api_key"),
		TEXT("apiKey"),
		TEXT("x-api-key"),
		TEXT("Authorization"),
		TEXT("Set-Cookie"),
		TEXT("Cookie")
	};
	for (const TCHAR* Key : SecretKeys)
	{
		EGA_PromptInspectorInternal::RedactKeyedValue(Out, Key);
	}
	return Out;
}

FString FEGA_PromptInspectorRecorder::FormatSessionHeaderMarkdown(
	const FString& SessionId,
	const FString& MapName,
	const FString& IsolationDirName)
{
	const FString SafeIso = IsolationDirName.IsEmpty() ? TEXT("antigravity-ega-ephemeral") : IsolationDirName;
	const FString SafeMap = MapName.IsEmpty() ? TEXT("(unknown map)") : MapName;
	const FString NowUtc = FDateTime::UtcNow().ToIso8601();

	return FString::Printf(
		TEXT("# EGA Isolated Prompt & Session Mirror\r\n\r\n")
		TEXT("- **Session ID**: `%s`\r\n")
		TEXT("- **Map**: `%s`\r\n")
		TEXT("- **Started (UTC)**: `%s`\r\n")
		TEXT("- **Session Isolation**: `ON (--app-data-dir=%s)` — Local mirror only; main Antigravity session history is untouched.\r\n")
		TEXT("- **Secret Redaction**: `ENABLED` (`oauth_creds`, bearer tokens, API keys & cookies stripped).\r\n\r\n")
		TEXT("---\r\n\r\n"),
		*SessionId,
		*SafeMap,
		*NowUtc,
		*SafeIso);
}

FString FEGA_PromptInspectorRecorder::FormatRecordAsMarkdownSection(const FEGA_PromptInspectRecord& Record)
{
	const FString NpcStr = Record.NPCId.IsNone() ? TEXT("Global") : Record.NPCId.ToString();
	const FString TaskStr = Record.TaskType.IsEmpty() ? TEXT("ActorStream") : Record.TaskType;
	const FString ModelStr = Record.ModelName.IsEmpty() ? TEXT("(default)") : Record.ModelName;
	const FString BackendStr = Record.BackendName.IsEmpty() ? TEXT("Unknown") : Record.BackendName;
	const FString ToolStr = Record.ParsedToolName.IsEmpty() ? TEXT("none") : Record.ParsedToolName;
	const FString IsoDir = Record.IsolationDirName.IsEmpty() ? TEXT("antigravity-ega-ephemeral") : Record.IsolationDirName;
	const FString AcpStr = Record.IsolatedAcpSessionId.IsEmpty() ? TEXT("(ephemeral/local)") : Record.IsolatedAcpSessionId;
	const FString StatusStr = Record.bSucceeded ? TEXT("OK") : FString::Printf(TEXT("FAIL (%s)"), *Record.ErrorMessage);

	FString Section;
	Section.Reserve(Record.SystemPrompt.Len() + Record.UserPrompt.Len() + Record.RawResponse.Len() + 1024);

	Section += FString::Printf(
		TEXT("## Turn #%d | %s | %s | %s | %.0fms (TTFT %.0fms) | Tool: %s\r\n\r\n"),
		Record.TurnNumber,
		*NpcStr,
		*TaskStr,
		*ModelStr,
		Record.TotalLatencyMs,
		Record.TTFTMs,
		*ToolStr);

	Section += FString::Printf(
		TEXT("> **Isolation**: `%s (%s)` | **ACP Session**: `%s` | **Backend**: `%s` | **Subject**: `%s` | **UTC**: `%s` | **Status**: `%s` | **Prompt Size**: `%d chars (~%d tok)`\r\n\r\n"),
		Record.bSessionIsolated ? TEXT("ON") : TEXT("OFF"),
		*IsoDir,
		*AcpStr,
		*BackendStr,
		Record.SubjectKey.IsNone() ? TEXT("None") : *Record.SubjectKey.ToString(),
		*Record.TimestampUtc,
		*StatusStr,
		Record.EstimatePromptChars(),
		Record.EstimatePromptTokens());

	if (!Record.AccountLabel.IsEmpty())
	{
		Section += FString::Printf(TEXT("> **Account**: `%s`\r\n\r\n"), *Record.AccountLabel);
	}

	if (!Record.SystemPrompt.TrimStartAndEnd().IsEmpty())
	{
		Section += TEXT("### System Prompt\r\n\r\n");
		Section += EGA_PromptInspectorInternal::NormalizeToCrlf(Record.SystemPrompt);
		Section += TEXT("\r\n\r\n");
	}

	if (!Record.UserPrompt.TrimStartAndEnd().IsEmpty())
	{
		Section += TEXT("### User Prompt (Slots 1-8)\r\n\r\n");
		Section += EGA_PromptInspectorInternal::NormalizeToCrlf(Record.UserPrompt);
		Section += TEXT("\r\n\r\n");
	}

	const FString CombinedStd = Record.SystemPrompt + TEXT("\n") + Record.UserPrompt;
	if (!Record.ExactWirePrompt.TrimStartAndEnd().IsEmpty()
		&& !Record.ExactWirePrompt.Equals(Record.UserPrompt, ESearchCase::CaseSensitive)
		&& !Record.ExactWirePrompt.Equals(CombinedStd, ESearchCase::CaseSensitive))
	{
		Section += TEXT("### Exact Wire Prompt\r\n\r\n");
		Section += EGA_PromptInspectorInternal::NormalizeToCrlf(Record.ExactWirePrompt);
		Section += TEXT("\r\n\r\n");
	}

	Section += TEXT("### LLM Response\r\n\r\n");
	if (!Record.ParsedSpeech.IsEmpty())
	{
		Section += FString::Printf(TEXT("- **Speech**: %s\r\n"), *Record.ParsedSpeech);
	}
	if (!Record.ParsedToolName.IsEmpty() && !Record.ParsedToolName.Equals(TEXT("none"), ESearchCase::IgnoreCase))
	{
		Section += FString::Printf(TEXT("- **MCP Tool**: `%s` `%s`\r\n"), *Record.ParsedToolName, *Record.ParsedToolArgsJson);
	}
	if (!Record.RawResponse.TrimStartAndEnd().IsEmpty())
	{
		Section += TEXT("\r\n```json\r\n");
		Section += EGA_PromptInspectorInternal::NormalizeToCrlf(Record.RawResponse);
		Section += TEXT("\r\n```\r\n");
	}
	else if (!Record.ErrorMessage.IsEmpty())
	{
		Section += FString::Printf(TEXT("\r\n> Error: %s\r\n"), *Record.ErrorMessage);
	}

	Section += TEXT("\r\n---\r\n\r\n");
	return Section;
}

FString FEGA_PromptInspectorRecorder::SerializeRecordToJsonlLine(const FEGA_PromptInspectRecord& Record)
{
	const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetNumberField(TEXT("turn_number"), Record.TurnNumber);
	Obj->SetStringField(TEXT("timestamp_utc"), Record.TimestampUtc);
	Obj->SetStringField(TEXT("session_id"), Record.SessionId);
	Obj->SetStringField(TEXT("backend_name"), Record.BackendName);
	Obj->SetStringField(TEXT("model_name"), Record.ModelName);
	Obj->SetStringField(TEXT("account_label"), Record.AccountLabel);
	Obj->SetStringField(TEXT("isolated_acp_session_id"), Record.IsolatedAcpSessionId);
	Obj->SetStringField(TEXT("isolation_dir_name"), Record.IsolationDirName);
	Obj->SetBoolField(TEXT("session_isolated"), Record.bSessionIsolated);
	Obj->SetStringField(TEXT("npc_id"), Record.NPCId.IsNone() ? FString() : Record.NPCId.ToString());
	Obj->SetStringField(TEXT("subject_key"), Record.SubjectKey.IsNone() ? FString() : Record.SubjectKey.ToString());
	Obj->SetStringField(TEXT("task_type"), Record.TaskType);
	Obj->SetStringField(TEXT("system_prompt"), Record.SystemPrompt);
	Obj->SetStringField(TEXT("user_prompt"), Record.UserPrompt);
	Obj->SetStringField(TEXT("exact_wire_prompt"), Record.ExactWirePrompt);
	Obj->SetStringField(TEXT("raw_response"), Record.RawResponse);
	Obj->SetStringField(TEXT("parsed_speech"), Record.ParsedSpeech);
	Obj->SetStringField(TEXT("parsed_tool_name"), Record.ParsedToolName);
	Obj->SetStringField(TEXT("parsed_tool_args_json"), Record.ParsedToolArgsJson);
	Obj->SetNumberField(TEXT("ttft_ms"), Record.TTFTMs);
	Obj->SetNumberField(TEXT("total_latency_ms"), Record.TotalLatencyMs);
	Obj->SetBoolField(TEXT("succeeded"), Record.bSucceeded);
	Obj->SetStringField(TEXT("error_message"), Record.ErrorMessage);

	FString OutJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutJson);
	FJsonSerializer::Serialize(Obj, Writer);
	return OutJson;
}

void FEGA_PromptInspectorRecorder::AppendUtf8StringToFile(const FString& FilePath, const FString& Content)
{
	if (FilePath.IsEmpty() || Content.IsEmpty()) return;
	FFileHelper::SaveStringToFile(
		Content,
		*FilePath,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&IFileManager::Get(),
		FILEWRITE_Append);
}

void FEGA_PromptInspectorRecorder::BeginNewSession(const FString& InSessionId, const FString& InMapName)
{
	FScopeLock Lock(&DataMutex);
	ActiveSessionId = InSessionId.TrimStartAndEnd();
	if (ActiveSessionId.IsEmpty())
	{
		ActiveSessionId = FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S"));
	}
	ActiveMapName = InMapName.TrimStartAndEnd();
	TurnCounter = 0;
	InMemoryRecords.Reset();

	const FString RootDir = !OutputDirOverride.IsEmpty()
		? OutputDirOverride
		: FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("EGA"), TEXT("PromptInspector"));
	EnsureOutputDirectoriesLocked(RootDir);

	// Clean previous session's `latest_by_npc/*.md` transcripts so each PIE session starts fresh.
	const FString ByNpcDir = FPaths::Combine(RootDir, TEXT("latest_by_npc"));
	TArray<FString> ExistingNpcFiles;
	IFileManager::Get().FindFiles(ExistingNpcFiles, *FPaths::Combine(ByNpcDir, TEXT("*.md")), true, false);
	for (const FString& NpcFile : ExistingNpcFiles)
	{
		IFileManager::Get().Delete(*FPaths::Combine(ByNpcDir, NpcFile), false, true, true);
	}

	const FString SafeSessionToken = SanitizeFilenameToken(ActiveSessionId);
	const FString HeaderMd = FormatSessionHeaderMarkdown(ActiveSessionId, ActiveMapName, TEXT("antigravity-ega-ephemeral"));
	const FString LatestMdPath = FPaths::Combine(RootDir, TEXT("latest_session.md"));
	const FString ArchiveMdPath = FPaths::Combine(RootDir, FString::Printf(TEXT("session_%s.md"), *SafeSessionToken));
	const FString LatestJsonlPath = FPaths::Combine(RootDir, TEXT("latest_session.jsonl"));
	const FString ArchiveJsonlPath = FPaths::Combine(RootDir, FString::Printf(TEXT("session_%s.jsonl"), *SafeSessionToken));

	FFileHelper::SaveStringToFile(HeaderMd, *LatestMdPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FFileHelper::SaveStringToFile(HeaderMd, *ArchiveMdPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FFileHelper::SaveStringToFile(FString(), *LatestJsonlPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FFileHelper::SaveStringToFile(FString(), *ArchiveJsonlPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void FEGA_PromptInspectorRecorder::RecordTurn(FEGA_PromptInspectRecord Record)
{
	FEGA_PromptInspectRecord CapturedForBroadcast;

	{
		FScopeLock Lock(&DataMutex);
		if (ActiveSessionId.IsEmpty())
		{
			ActiveSessionId = FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S"));
			const FString InitRoot = !OutputDirOverride.IsEmpty()
				? OutputDirOverride
				: FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("EGA"), TEXT("PromptInspector"));
			EnsureOutputDirectoriesLocked(InitRoot);
			const FString HeaderMd = FormatSessionHeaderMarkdown(ActiveSessionId, ActiveMapName, Record.IsolationDirName);
			FFileHelper::SaveStringToFile(HeaderMd, *FPaths::Combine(InitRoot, TEXT("latest_session.md")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			FFileHelper::SaveStringToFile(HeaderMd, *FPaths::Combine(InitRoot, FString::Printf(TEXT("session_%s.md"), *SanitizeFilenameToken(ActiveSessionId))), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		Record.TurnNumber = ++TurnCounter;
		if (Record.TimestampUtc.IsEmpty()) Record.TimestampUtc = FDateTime::UtcNow().ToIso8601();
		if (Record.SessionId.IsEmpty()) Record.SessionId = ActiveSessionId;
		if (Record.IsolationDirName.IsEmpty()) Record.IsolationDirName = TEXT("antigravity-ega-ephemeral");

		// Strict secret redaction on every text field before memory storage or disk mirroring.
		Record.SystemPrompt = SanitizeNoSecrets(Record.SystemPrompt);
		Record.UserPrompt = SanitizeNoSecrets(Record.UserPrompt);
		Record.ExactWirePrompt = SanitizeNoSecrets(Record.ExactWirePrompt);
		Record.RawResponse = SanitizeNoSecrets(Record.RawResponse);
		Record.ParsedSpeech = SanitizeNoSecrets(Record.ParsedSpeech);
		Record.ParsedToolName = SanitizeNoSecrets(Record.ParsedToolName);
		Record.ParsedToolArgsJson = SanitizeNoSecrets(Record.ParsedToolArgsJson);
		Record.ErrorMessage = SanitizeNoSecrets(Record.ErrorMessage);
		Record.AccountLabel = SanitizeNoSecrets(Record.AccountLabel);
		Record.IsolatedAcpSessionId = SanitizeNoSecrets(Record.IsolatedAcpSessionId);

		if (InMemoryRecords.Num() >= DefaultMaxInMemoryRecords)
		{
			InMemoryRecords.RemoveAt(0, InMemoryRecords.Num() - DefaultMaxInMemoryRecords + 1, EAllowShrinking::No);
		}
		InMemoryRecords.Add(Record);
		CapturedForBroadcast = Record;

		const FString RootDir = !OutputDirOverride.IsEmpty()
			? OutputDirOverride
			: FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("EGA"), TEXT("PromptInspector"));
		EnsureOutputDirectoriesLocked(RootDir);

		const FString SafeSessionToken = SanitizeFilenameToken(ActiveSessionId);
		const FString TurnMd = FormatRecordAsMarkdownSection(Record);
		const FString TurnJsonl = SerializeRecordToJsonlLine(Record) + TEXT("\r\n");

		AppendUtf8StringToFile(FPaths::Combine(RootDir, TEXT("latest_session.md")), TurnMd);
		AppendUtf8StringToFile(FPaths::Combine(RootDir, FString::Printf(TEXT("session_%s.md"), *SafeSessionToken)), TurnMd);
		AppendUtf8StringToFile(FPaths::Combine(RootDir, TEXT("latest_session.jsonl")), TurnJsonl);
		AppendUtf8StringToFile(FPaths::Combine(RootDir, FString::Printf(TEXT("session_%s.jsonl"), *SafeSessionToken)), TurnJsonl);

		const FString SafeNpcToken = SanitizeFilenameToken(Record.NPCId.IsNone() ? TEXT("Global") : Record.NPCId.ToString());
		const FString NpcMdPath = FPaths::Combine(RootDir, TEXT("latest_by_npc"), SafeNpcToken + TEXT(".md"));
		if (!IFileManager::Get().FileExists(*NpcMdPath))
		{
			const FString NpcHeader = FString::Printf(
				TEXT("# NPC Prompt Transcript: `%s`\r\n\r\n- **Session**: `%s`\r\n- **Isolation**: `ON (%s)`\r\n\r\n---\r\n\r\n"),
				Record.NPCId.IsNone() ? TEXT("Global") : *Record.NPCId.ToString(),
				*Record.SessionId,
				*Record.IsolationDirName);
			FFileHelper::SaveStringToFile(NpcHeader, *NpcMdPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
		AppendUtf8StringToFile(NpcMdPath, TurnMd);
	}

	if (IsInGameThread())
	{
		PromptRecordCapturedDelegate.Broadcast(CapturedForBroadcast);
	}
	else
	{
		AsyncTask(ENamedThreads::GameThread, [CapturedForBroadcast]()
		{
			FEGA_PromptInspectorRecorder::Get().OnPromptRecordCaptured().Broadcast(CapturedForBroadcast);
		});
	}
}

bool FEGA_PromptInspectorRecorder::LoadRecordsFromJsonlFile(
	const FString& FilePath,
	TArray<FEGA_PromptInspectRecord>& OutRecords)
{
	OutRecords.Reset();
	if (FilePath.IsEmpty() || !IFileManager::Get().FileExists(*FilePath)) return false;

	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *FilePath)) return false;

	int32 FallbackTurnCounter = 0;
	for (const FString& RawLine : Lines)
	{
		const FString Line = RawLine.TrimStartAndEnd();
		if (Line.IsEmpty()) continue;

		TSharedPtr<FJsonObject> Obj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Line);
		if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid()) continue;

		FEGA_PromptInspectRecord Rec;
		++FallbackTurnCounter;

		// Detect new PromptInspector JSONL vs legacy Saved/EGA/Telemetry/World_*.jsonl seamlessly.
		int32 ParsedTurnNum = 0;
		Rec.TurnNumber = Obj->TryGetNumberField(TEXT("turn_number"), ParsedTurnNum) && ParsedTurnNum > 0
			? ParsedTurnNum
			: FallbackTurnCounter;

		if (!Obj->TryGetStringField(TEXT("timestamp_utc"), Rec.TimestampUtc))
		{
			Obj->TryGetStringField(TEXT("recorded_utc"), Rec.TimestampUtc);
		}
		Obj->TryGetStringField(TEXT("session_id"), Rec.SessionId);
		if (!Obj->TryGetStringField(TEXT("backend_name"), Rec.BackendName))
		{
			Rec.BackendName = TEXT("TelemetryArchive");
		}
		Obj->TryGetStringField(TEXT("model_name"), Rec.ModelName);
		Obj->TryGetStringField(TEXT("account_label"), Rec.AccountLabel);
		Obj->TryGetStringField(TEXT("isolated_acp_session_id"), Rec.IsolatedAcpSessionId);
		if (!Obj->TryGetStringField(TEXT("isolation_dir_name"), Rec.IsolationDirName) || Rec.IsolationDirName.IsEmpty())
		{
			Rec.IsolationDirName = TEXT("antigravity-ega-ephemeral");
		}
		if (!Obj->TryGetBoolField(TEXT("session_isolated"), Rec.bSessionIsolated))
		{
			Rec.bSessionIsolated = true;
		}

		FString NpcStr;
		if (Obj->TryGetStringField(TEXT("npc_id"), NpcStr) && !NpcStr.IsEmpty()) Rec.NPCId = FName(*NpcStr);
		FString SubjectStr;
		if (Obj->TryGetStringField(TEXT("subject_key"), SubjectStr) && !SubjectStr.IsEmpty()) Rec.SubjectKey = FName(*SubjectStr);
		Obj->TryGetStringField(TEXT("task_type"), Rec.TaskType);

		if (!Obj->TryGetStringField(TEXT("system_prompt"), Rec.SystemPrompt))
		{
			Obj->TryGetStringField(TEXT("static_prefix_prompt"), Rec.SystemPrompt);
		}
		if (!Obj->TryGetStringField(TEXT("user_prompt"), Rec.UserPrompt))
		{
			Obj->TryGetStringField(TEXT("dynamic_suffix_prompt"), Rec.UserPrompt);
		}
		Obj->TryGetStringField(TEXT("exact_wire_prompt"), Rec.ExactWirePrompt);
		if (!Obj->TryGetStringField(TEXT("raw_response"), Rec.RawResponse))
		{
			Obj->TryGetStringField(TEXT("structured_output_json"), Rec.RawResponse);
		}
		Obj->TryGetStringField(TEXT("parsed_speech"), Rec.ParsedSpeech);
		Obj->TryGetStringField(TEXT("parsed_tool_name"), Rec.ParsedToolName);
		Obj->TryGetStringField(TEXT("parsed_tool_args_json"), Rec.ParsedToolArgsJson);

		if (Rec.ParsedSpeech.IsEmpty() || Rec.ParsedToolName.IsEmpty())
		{
			EGA_PromptInspectorInternal::TryExtractSpeechAndToolFromStructuredJson(
				Rec.RawResponse,
				Rec.ParsedSpeech,
				Rec.ParsedToolName,
				Rec.ParsedToolArgsJson);
		}

		double DoubleVal = 0.0;
		if (Obj->TryGetNumberField(TEXT("ttft_ms"), DoubleVal) || Obj->TryGetNumberField(TEXT("latency_ttft_ms"), DoubleVal))
		{
			Rec.TTFTMs = static_cast<float>(DoubleVal);
		}
		if (Obj->TryGetNumberField(TEXT("total_latency_ms"), DoubleVal) || Obj->TryGetNumberField(TEXT("latency_total_ms"), DoubleVal))
		{
			Rec.TotalLatencyMs = static_cast<float>(DoubleVal);
		}
		if (!Obj->TryGetBoolField(TEXT("succeeded"), Rec.bSucceeded))
		{
			Rec.bSucceeded = !Rec.RawResponse.IsEmpty();
		}
		Obj->TryGetStringField(TEXT("error_message"), Rec.ErrorMessage);

		Rec.SystemPrompt = SanitizeNoSecrets(Rec.SystemPrompt);
		Rec.UserPrompt = SanitizeNoSecrets(Rec.UserPrompt);
		Rec.ExactWirePrompt = SanitizeNoSecrets(Rec.ExactWirePrompt);
		Rec.RawResponse = SanitizeNoSecrets(Rec.RawResponse);
		Rec.ParsedSpeech = SanitizeNoSecrets(Rec.ParsedSpeech);

		OutRecords.Add(MoveTemp(Rec));
	}

	return true;
}

void FEGA_PromptInspectorRecorder::ListAvailableSessionJsonlFiles(TArray<FString>& OutFilePaths) const
{
	OutFilePaths.Reset();
	TArray<TPair<FDateTime, FString>> TimestampedFiles;

	const FString InspectorDir = GetPromptInspectorDirectory();
	TArray<FString> SessionFiles;
	IFileManager::Get().FindFiles(SessionFiles, *FPaths::Combine(InspectorDir, TEXT("session_*.jsonl")), true, false);
	for (const FString& FileName : SessionFiles)
	{
		const FString FullPath = FPaths::Combine(InspectorDir, FileName);
		TimestampedFiles.Emplace(IFileManager::Get().GetTimeStamp(*FullPath), FullPath);
	}

	const FString LatestPath = FPaths::Combine(InspectorDir, TEXT("latest_session.jsonl"));
	if (SessionFiles.IsEmpty() && IFileManager::Get().FileExists(*LatestPath))
	{
		TimestampedFiles.Emplace(IFileManager::Get().GetTimeStamp(*LatestPath), LatestPath);
	}

	bool bUseLegacyDir = false;
	{
		FScopeLock Lock(&DataMutex);
		bUseLegacyDir = OutputDirOverride.IsEmpty();
	}
	if (bUseLegacyDir)
	{
		const FString LegacyDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("EGA"), TEXT("Telemetry"));
		TArray<FString> LegacyFiles;
		IFileManager::Get().FindFiles(LegacyFiles, *FPaths::Combine(LegacyDir, TEXT("World_*.jsonl")), true, false);
		for (const FString& FileName : LegacyFiles)
		{
			const FString FullPath = FPaths::Combine(LegacyDir, FileName);
			TimestampedFiles.Emplace(IFileManager::Get().GetTimeStamp(*FullPath), FullPath);
		}
	}

	TimestampedFiles.Sort([](const TPair<FDateTime, FString>& A, const TPair<FDateTime, FString>& B)
	{
		return A.Key > B.Key;
	});

	OutFilePaths.Reserve(TimestampedFiles.Num());
	for (const TPair<FDateTime, FString>& Entry : TimestampedFiles)
	{
		OutFilePaths.Add(Entry.Value);
	}
}

void FEGA_PromptInspectorRecorder::OpenPromptInspectorFolderInOS() const
{
	const FString Dir = FPaths::ConvertRelativePathToFull(GetPromptInspectorDirectory());
	IFileManager::Get().MakeDirectory(*Dir, true);
	FPlatformProcess::ExploreFolder(*Dir);
}

void FEGA_PromptInspectorRecorder::OpenLatestMarkdownInOS() const
{
	const FString LatestMd = FPaths::ConvertRelativePathToFull(GetLatestSessionMarkdownPath());
	if (IFileManager::Get().FileExists(*LatestMd))
	{
		FPlatformProcess::LaunchFileInDefaultExternalApplication(*LatestMd);
		return;
	}
	OpenPromptInspectorFolderInOS();
}

static FAutoConsoleCommand GCmdEGAOpenPromptLogsFolder(
	TEXT("EGA.OpenPromptLogsFolder"),
	TEXT("Opens Saved/EGA/PromptInspector/ in the OS file explorer to inspect isolated NPC prompts and session Markdown mirrors."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		FEGA_PromptInspectorRecorder::Get().OpenPromptInspectorFolderInOS();
	}));
