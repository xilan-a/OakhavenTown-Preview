// Copyright Cooker Project. All Rights Reserved.

#include "Modules/EGA_AgyCliBackendModule.h"

#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/ThreadSafeBool.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Subsystems/EGA_PromptInspectorRecorder.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_HardwareGuardSolver.h"
#include "Solvers/EGA_SchemaCompiler.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Templates/Atomic.h"
#include <atomic>

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/WindowsHWrapper.h"
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace EGA_AgyCliInternal
{
	static constexpr int32 MaxInlinePrintArgChars = 22000;
	static constexpr int32 MaxWin32ParamsChars = 28000;
	static constexpr int32 MaxDiagnosticTextChars = 2048;

	static FString DecodeUtf8SliceToFString(TConstArrayView<uint8> Utf8Bytes)
	{
		if (Utf8Bytes.IsEmpty()) return FString();
		const FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Utf8Bytes.GetData()), Utf8Bytes.Num());
		return FString(Converter.Length(), Converter.Get());
	}

	static FString StripMarkdownJsonCodeFences(const FString& RawText)
	{
		return UEGA_AgyCliBackendModule::StripMarkdownJsonCodeFences(RawText);
	}

	static void AppendStreamDiagnosticLine(FEGA_AgyCliStreamParseState& State, const FString& Line)
	{
		const FString Trimmed = Line.TrimStartAndEnd();
		if (Trimmed.IsEmpty() || State.DiagnosticErrorText.Len() >= MaxDiagnosticTextChars) return;
		if (!State.DiagnosticErrorText.IsEmpty()) State.DiagnosticErrorText += TEXT("\n");
		State.DiagnosticErrorText += Trimmed.Left(MaxDiagnosticTextChars - State.DiagnosticErrorText.Len());
	}

	static void AppendPrintTimeoutHintIfNeeded(FString& InOutErrorText)
	{
		if (InOutErrorText.Contains(TEXT("Scenario Simulator"), ESearchCase::IgnoreCase)) return;
		InOutErrorText += TEXT(" | Hint: Check network/proxy connectivity (HTTP_PROXY/HTTPS_PROXY or Windows System Proxy) and verify no host stdio MCP handshake stalled 'agy --print'. You can also switch backend or Scenario Simulator via F9.");
	}

	static FString SanitizeSimpleTokenFlag(const FString& RawToken)
	{
		FString Clean;
		Clean.Reserve(RawToken.Len());
		for (TCHAR Ch : RawToken.TrimStartAndEnd())
		{
			if (FChar::IsAlnum(Ch) || Ch == TEXT('-') || Ch == TEXT('_') || Ch == TEXT('.') || Ch == TEXT(':') || Ch == TEXT('/'))
			{
				Clean.AppendChar(Ch);
			}
		}
		return Clean;
	}

	static FString AssembleCombinedCliPrompt(
		const FEGA_LLMChatRequest& Request,
		bool bSchemaEnforcedViaFlag,
		bool bSpilledToTempFile)
	{
		TArray<FString> Sections;
		Sections.Reserve(4);

		Sections.Add(
			bSpilledToTempFile
			? TEXT("[AGY Non-Interactive Direct Inference Mode]:\n")
				TEXT("- After reading the prompt file, do NOT call external host/CLI tools (filesystem, shell, browser, subagent). Represent all in-game EGA tool calls strictly inside your structured JSON response.\n")
				TEXT("- Respond immediately in a single turn using ONLY the provided prompt context.\n")
				TEXT("- Output raw structured JSON (no ```json markdown code fences). For ActorStream, you may emit one concise <think>...</think> block immediately before the opening '{'.")
			: TEXT("[AGY Non-Interactive Direct Inference Mode]:\n")
				TEXT("- Do NOT call external host/CLI tools (filesystem, shell, browser, subagent). Represent all in-game EGA tool calls strictly inside your structured JSON response.\n")
				TEXT("- Respond immediately in a single turn using ONLY the provided prompt context.\n")
				TEXT("- Output raw structured JSON (no ```json markdown code fences). For ActorStream, you may emit one concise <think>...</think> block immediately before the opening '{'."));

		if (!Request.SystemPrompt.TrimStartAndEnd().IsEmpty())
		{
			Sections.Add(Request.SystemPrompt);
		}

		const bool bSystemPromptAlreadyDeclaresActorSchema =
			Request.SchemaName.Contains(TEXT("ActorStream"), ESearchCase::IgnoreCase)
			&& Request.SystemPrompt.Contains(TEXT("mcp_tool_call"), ESearchCase::IgnoreCase)
			&& Request.SystemPrompt.Contains(TEXT("face_emotion"), ESearchCase::IgnoreCase);

		if (!bSchemaEnforcedViaFlag
			&& !bSystemPromptAlreadyDeclaresActorSchema
			&& !Request.JsonSchemaString.TrimStartAndEnd().IsEmpty()
			&& !Request.SystemPrompt.Contains(TEXT("[Output JSON Schema]"), ESearchCase::IgnoreCase))
		{
			// Minify pretty-printed JSON schema so non-ActorStream requests never waste ~1.7KB of whitespace.
			FString CompactSchema;
			TSharedPtr<FJsonObject> SchemaObj;
			const TSharedRef<TJsonReader<>> SchemaReader = TJsonReaderFactory<>::Create(Request.JsonSchemaString);
			if (FJsonSerializer::Deserialize(SchemaReader, SchemaObj) && SchemaObj.IsValid())
			{
				const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> SchemaWriter =
					TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&CompactSchema);
				FJsonSerializer::Serialize(SchemaObj.ToSharedRef(), SchemaWriter);
			}
			const FString& EffectiveSchema = !CompactSchema.IsEmpty() ? CompactSchema : Request.JsonSchemaString;
			Sections.Add(FString::Printf(TEXT("[Target Output JSON Schema (%s)]:\n%s"), *Request.SchemaName, *EffectiveSchema));
		}

		if (!Request.UserPrompt.TrimStartAndEnd().IsEmpty())
		{
			Sections.Add(Request.UserPrompt);
		}

		return FString::Join(Sections, TEXT("\n\n"));
	}

	static FCriticalSection GLedgerFileMutex;

	struct FEGA_EphemeralConversationTracker
	{
		mutable FCriticalSection Mutex;
		TSet<FString> ObservedConversationIds;
		TSet<FString> CleanedConversationIds;

		void RecordObserved(const FString& ConversationId)
		{
			if (!UEGA_AgyCliBackendModule::IsValidConversationUuid(ConversationId)) return;
			FScopeLock Lock(&Mutex);
			ObservedConversationIds.Add(ConversationId);
		}

		void MarkCleaned(const FString& ConversationId)
		{
			if (!UEGA_AgyCliBackendModule::IsValidConversationUuid(ConversationId)) return;
			FScopeLock Lock(&Mutex);
			ObservedConversationIds.Add(ConversationId);
			CleanedConversationIds.Add(ConversationId);
		}

		TArray<FString> GetUncleanedSnapshot() const
		{
			FScopeLock Lock(&Mutex);
			TArray<FString> Result;
			for (const FString& Id : ObservedConversationIds)
			{
				if (!CleanedConversationIds.Contains(Id)) Result.Add(Id);
			}
			return Result;
		}

		TArray<FString> GetAllObservedSnapshot() const
		{
			FScopeLock Lock(&Mutex);
			return ObservedConversationIds.Array();
		}
	};

	static FString NormalizeServiceBaseUrl(const FString& RawAddress)
	{
		FString Trimmed = RawAddress.TrimStartAndEnd();
		if (Trimmed.IsEmpty()) return FString();
		if (!Trimmed.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase)
			&& !Trimmed.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
		{
			Trimmed = TEXT("http://") + Trimmed;
		}
		while (Trimmed.EndsWith(TEXT("/")))
		{
			Trimmed.LeftChopInline(1);
		}
		return Trimmed;
	}

	static void DispatchEphemeralConversationCleanup(
		const FString& ConversationId,
		const FString& InIsolatedProjectId,
		bool bCleanupDiskFallback,
		bool bRecordLedger,
		const FString& OptionalServiceAddrOverride,
		const FString& OptionalCsrfTokenOverride,
		bool bIgnoreEnvConversationService,
		const FString& OptionalAppDataDirOverride,
		const FString& OptionalLedgerPathOverride,
		TSharedPtr<FEGA_EphemeralConversationTracker, ESPMode::ThreadSafe> Tracker)
	{
		if (!UEGA_AgyCliBackendModule::IsValidConversationUuid(ConversationId)) return;
		if (Tracker.IsValid()) Tracker->RecordObserved(ConversationId);

		FString ServiceAddr = OptionalServiceAddrOverride.TrimStartAndEnd();
		FString CsrfToken = OptionalCsrfTokenOverride.TrimStartAndEnd();
		if (!bIgnoreEnvConversationService)
		{
			if (ServiceAddr.IsEmpty()) ServiceAddr = FPlatformMisc::GetEnvironmentVariable(TEXT("ANTIGRAVITY_LS_ADDRESS")).TrimStartAndEnd();
			if (CsrfToken.IsEmpty()) CsrfToken = FPlatformMisc::GetEnvironmentVariable(TEXT("ANTIGRAVITY_CSRF_TOKEN")).TrimStartAndEnd();
		}

		const FString CleanProject = SanitizeSimpleTokenFlag(InIsolatedProjectId);
		const FString BaseUrl = NormalizeServiceBaseUrl(ServiceAddr);

		if (!BaseUrl.IsEmpty() && !CsrfToken.IsEmpty() && !IsEngineExitRequested())
		{
			if (bRecordLedger)
			{
				UEGA_AgyCliBackendModule::AppendEphemeralConversationToLedger(
					ConversationId, CleanProject, TEXT("api_dispatched"), OptionalLedgerPathOverride);
			}

			const FString EndpointUrl = BaseUrl + TEXT("/product.v1.ConversationService/DeleteConversation");
			const FString RequestBody = FString::Printf(TEXT("{\"conversationId\":\"%s\"}"), *ConversationId);
			const FString CapturedConvId = ConversationId;
			const FString CapturedProject = CleanProject;
			const FString CapturedCsrf = CsrfToken;
			const FString CapturedAppData = OptionalAppDataDirOverride;
			const FString CapturedLedger = OptionalLedgerPathOverride;

			AsyncTask(ENamedThreads::GameThread,
				[EndpointUrl, RequestBody, CapturedConvId, CapturedProject, CapturedCsrf, bCleanupDiskFallback, bRecordLedger, CapturedAppData, CapturedLedger, Tracker]()
				{
					if (IsEngineExitRequested())
					{
						if (bCleanupDiskFallback)
						{
							UEGA_AgyCliBackendModule::DeleteEphemeralConversationArtifactsOnDisk(CapturedConvId, CapturedAppData);
						}
						return;
					}

					FHttpRequestRef HttpReq = FHttpModule::Get().CreateRequest();
					HttpReq->SetURL(EndpointUrl);
					HttpReq->SetVerb(TEXT("POST"));
					HttpReq->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
					HttpReq->SetHeader(TEXT("Connect-Protocol-Version"), TEXT("1"));
					HttpReq->SetHeader(TEXT("x-antigravity-csrf-token"), CapturedCsrf);
					HttpReq->SetTimeout(8.0f);
					HttpReq->SetContentAsString(RequestBody);

					HttpReq->OnProcessRequestComplete().BindLambda(
						[CapturedConvId, CapturedProject, bCleanupDiskFallback, bRecordLedger, CapturedAppData, CapturedLedger, Tracker](
							FHttpRequestPtr /*Req*/, FHttpResponsePtr Resp, bool bSucceeded)
						{
							const bool bHttpOk = bSucceeded && Resp.IsValid() && EHttpResponseCodes::IsOk(Resp->GetResponseCode());
							if (bHttpOk)
							{
								if (Tracker.IsValid()) Tracker->MarkCleaned(CapturedConvId);
								if (bRecordLedger)
								{
									UEGA_AgyCliBackendModule::AppendEphemeralConversationToLedger(
										CapturedConvId, CapturedProject, TEXT("api_deleted"), CapturedLedger);
								}
								// Remove any residual presence lock file left alongside server-side deletion
								const FString AppDataDir = UEGA_AgyCliBackendModule::ResolveAgyAppDataDirectory(CapturedAppData);
								if (!AppDataDir.IsEmpty())
								{
									const FString PresenceLock = FPaths::Combine(AppDataDir, TEXT("presence"), CapturedConvId + TEXT(".lock"));
									if (IFileManager::Get().FileExists(*PresenceLock))
									{
										IFileManager::Get().Delete(*PresenceLock, false, true, true);
									}
								}
								return;
							}

							if (bCleanupDiskFallback)
							{
								int32 DeletedCount = 0;
								const bool bDiskOk = UEGA_AgyCliBackendModule::DeleteEphemeralConversationArtifactsOnDisk(
									CapturedConvId, CapturedAppData, &DeletedCount);
								if (bDiskOk && Tracker.IsValid()) Tracker->MarkCleaned(CapturedConvId);
								if (bRecordLedger)
								{
									UEGA_AgyCliBackendModule::AppendEphemeralConversationToLedger(
										CapturedConvId, CapturedProject, DeletedCount > 0 ? TEXT("disk_fallback_cleaned") : TEXT("api_failed_pending"), CapturedLedger);
								}
							}
						});

					if (!HttpReq->ProcessRequest() && bCleanupDiskFallback)
					{
						int32 DeletedCount = 0;
						const bool bDiskOk = UEGA_AgyCliBackendModule::DeleteEphemeralConversationArtifactsOnDisk(
							CapturedConvId, CapturedAppData, &DeletedCount);
						if (bDiskOk && Tracker.IsValid()) Tracker->MarkCleaned(CapturedConvId);
					}
				});
			return;
		}

		if (bCleanupDiskFallback)
		{
			int32 DeletedCount = 0;
			const bool bDiskOk = UEGA_AgyCliBackendModule::DeleteEphemeralConversationArtifactsOnDisk(
				ConversationId, OptionalAppDataDirOverride, &DeletedCount);
			if (bDiskOk && Tracker.IsValid()) Tracker->MarkCleaned(ConversationId);
			if (bRecordLedger)
			{
				UEGA_AgyCliBackendModule::AppendEphemeralConversationToLedger(
					ConversationId, CleanProject, DeletedCount > 0 ? TEXT("disk_cleaned") : TEXT("pending_cleanup"), OptionalLedgerPathOverride);
			}
		}
		else if (bRecordLedger)
		{
			UEGA_AgyCliBackendModule::AppendEphemeralConversationToLedger(
				ConversationId, CleanProject, TEXT("pending_cleanup"), OptionalLedgerPathOverride);
		}
	}

	static FString BuildCliParamsString(
		bool bEffectiveStreamJson,
		const FString& NormalizedEffort,
		const FString& CleanModel,
		const FString& CreatedSchemaTempFile,
		const FString& EffectivePrintPrompt,
		const FString& CleanIsolatedProjectId = TEXT(""))
	{
		TArray<FString> CliFlags;
		CliFlags.Reserve(14);
		CliFlags.Add(TEXT("--disable-slash-commands"));

		if (!CleanIsolatedProjectId.IsEmpty())
		{
			CliFlags.Add(TEXT("--project"));
			CliFlags.Add(UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(CleanIsolatedProjectId));
		}

		CliFlags.Add(TEXT("--input-format"));
		CliFlags.Add(TEXT("text"));
		CliFlags.Add(TEXT("--output-format"));
		CliFlags.Add(bEffectiveStreamJson ? TEXT("stream-json") : TEXT("text"));

		if (!NormalizedEffort.IsEmpty())
		{
			CliFlags.Add(TEXT("--effort"));
			CliFlags.Add(NormalizedEffort);
		}

		if (!CleanModel.IsEmpty())
		{
			CliFlags.Add(TEXT("--model"));
			CliFlags.Add(UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(CleanModel));
		}

		if (!CreatedSchemaTempFile.IsEmpty())
		{
			CliFlags.Add(TEXT("--json-schema"));
			CliFlags.Add(UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(CreatedSchemaTempFile));
		}

		CliFlags.Add(TEXT("--print"));
		CliFlags.Add(UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(EffectivePrintPrompt));
		return FString::Join(CliFlags, TEXT(" "));
	}

	/**
	 * Dedicated cancellable stdin writer runnable so long UTF-8 payloads stream in parallel with stdout/stderr reads,
	 * eliminating bidirectional pipe deadlocks and surfacing incomplete/broken-pipe writes deterministically.
	 */
	class FStdinPipeWriterRunnable final : public FRunnable
	{
	public:
		TArray<uint8> PayloadUtf8Bytes;
		void* LocalStdinWritePipe = nullptr;
		FCriticalSection PipeCloseMutex;
		TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CancelToken;
		std::atomic<bool> bStopRequested{ false };
		std::atomic<bool> bFinished{ false };
		std::atomic<bool> bWriteFailed{ false };
		std::atomic<int32> BytesWrittenTotal{ 0 };

		explicit FStdinPipeWriterRunnable(const TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe>& InCancelToken)
			: CancelToken(InCancelToken)
		{
		}

		void RequestStop()
		{
			bStopRequested.store(true, std::memory_order_release);
		}

		void CloseWritePipeSafely()
		{
			FScopeLock Lock(&PipeCloseMutex);
			if (LocalStdinWritePipe)
			{
				FPlatformProcess::ClosePipe(nullptr, LocalStdinWritePipe);
				LocalStdinWritePipe = nullptr;
			}
		}

		virtual uint32 Run() override
		{
			ON_SCOPE_EXIT
			{
				CloseWritePipeSafely();
				bFinished.store(true, std::memory_order_release);
			};

			const int32 TotalBytes = PayloadUtf8Bytes.Num();
			int32 Offset = 0;
			constexpr int32 MaxChunkBytes = 4096;

			while (Offset < TotalBytes)
			{
				if (bStopRequested.load(std::memory_order_acquire) || CancelToken->load(std::memory_order_acquire))
				{
					bWriteFailed.store(true, std::memory_order_release);
					return 0;
				}

				const int32 ChunkLen = FMath::Min(MaxChunkBytes, TotalBytes - Offset);
				int32 WrittenNow = 0;
				const bool bOk = FPlatformProcess::WritePipe(
					LocalStdinWritePipe,
					PayloadUtf8Bytes.GetData() + Offset,
					ChunkLen,
					&WrittenNow);

				if (!bOk || WrittenNow <= 0)
				{
					bWriteFailed.store(true, std::memory_order_release);
					return 0;
				}

				Offset += WrittenNow;
				BytesWrittenTotal.store(Offset, std::memory_order_release);
			}

			return 0;
		}
	};

	class FAgyCliWorkerJob final : public FRunnable, public TSharedFromThis<FAgyCliWorkerJob, ESPMode::ThreadSafe>
	{
	public:
		FGuid RequestId;
		FEGA_LLMChatRequest ChatRequest;
		FString ResolvedExecutablePath;
		FString OptionalModelFlag;
		FString NormalizedEffort;
		FString IsolatedProjectId;
		float MinTimeoutFloorSeconds = 90.0f;
		bool bEnforceJsonSchema = false;
		bool bUseStreamJson = true;
		bool bAllowDangerousOversizedTempFile = false;
		bool bAutoCleanupEphemeralConversations = true;
		bool bCleanupDiskArtifactsWhenApiUnavailable = true;
		bool bRecordEphemeralLedger = true;
		TSharedPtr<FEGA_EphemeralConversationTracker, ESPMode::ThreadSafe> EphemeralTracker;
#if WITH_DEV_AUTOMATION_TESTS
		FString TestLeadingArgsPrefix;
		FString TestConversationServiceAddressOverride;
		FString TestConversationServiceCsrfOverride;
		FString TestAppDataDirOverride;
		FString TestLedgerPathOverride;
		bool bTestIgnoreEnvConversationService = false;
#endif
		FEGA_OnLLMStreamChunk OnChunk;
		FEGA_OnLLMRequestCompleted OnCompleted;

		FRunnableThread* WorkerThread = nullptr;
		TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CancelToken =
			MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false);

		virtual uint32 Run() override
		{
			ExecuteChildProcessAndStream();
			bIsFinished.Store(true);
			return 0;
		}

		virtual void Stop() override
		{
			RequestCancelAndTerminate();
		}

		bool IsJobFinished() const
		{
			return bIsFinished.Load();
		}

		bool WasCancelled() const
		{
			return CancelToken->load(std::memory_order_acquire);
		}

		void RequestCancelAndTerminate()
		{
			CancelToken->store(true, std::memory_order_release);
			FScopeLock Lock(&ProcessMutex);
			if (ActiveProcHandle.IsValid())
			{
				if (FPlatformProcess::IsProcRunning(ActiveProcHandle))
				{
					FPlatformProcess::TerminateProc(ActiveProcHandle, true);
				}
			}
		}

		void JoinAndDestroyThread()
		{
			if (!WorkerThread) return;
			WorkerThread->WaitForCompletion();
			delete WorkerThread;
			WorkerThread = nullptr;
		}

	private:
		void EmitUtf8Delta(FAnsiStringView Utf8Delta)
		{
			if (Utf8Delta.IsEmpty() || WasCancelled()) return;
			OnChunk.ExecuteIfBound(RequestId, Utf8Delta);
		}

		void EmitStringDeltaAsUtf8(const FString& TextDelta)
		{
			if (TextDelta.IsEmpty() || WasCancelled()) return;
			const FTCHARToUTF8 Utf8Conv(*TextDelta);
			EmitUtf8Delta(FAnsiStringView(Utf8Conv.Get(), Utf8Conv.Length()));
		}

		void CloseOpenThinkingTagIfNeeded()
		{
			FString CloseChunk;
			UEGA_AgyCliBackendModule::FlushStreamJsonThinkingCloseTag(StreamState, CloseChunk);
			EmitStringDeltaAsUtf8(CloseChunk);
		}

		void AppendDiagnosticLine(const FString& Line)
		{
			AppendStreamDiagnosticLine(StreamState, Line);
		}

		void ProcessSingleStreamJsonLine(const FString& RawLine)
		{
			FString OutChunkText;
			UEGA_AgyCliBackendModule::ConsumeStreamJsonLine(RawLine, StreamState, OutChunkText);
			if (EphemeralTracker.IsValid() && !StreamState.CapturedConversationId.IsEmpty())
			{
				EphemeralTracker->RecordObserved(StreamState.CapturedConversationId);
				FEGA_PromptInspectorRecorder::Get().UpdateAcpSessionIdForRequest(RequestId, StreamState.CapturedConversationId);
			}
			EmitStringDeltaAsUtf8(OutChunkText);
		}

		void ConsumeStderrBytes(TConstArrayView<uint8> IncomingBytes)
		{
			if (IncomingBytes.IsEmpty()) return;

			PendingStderrLineBytes.Append(IncomingBytes.GetData(), IncomingBytes.Num());
			int32 LineStart = 0;
			for (int32 Idx = 0; Idx < PendingStderrLineBytes.Num(); ++Idx)
			{
				if (PendingStderrLineBytes[Idx] != '\n') continue;

				int32 LineLen = Idx - LineStart;
				if (LineLen > 0 && PendingStderrLineBytes[LineStart + LineLen - 1] == '\r')
				{
					--LineLen;
				}

				if (LineLen > 0)
				{
					const TConstArrayView<uint8> SliceView(PendingStderrLineBytes.GetData() + LineStart, LineLen);
					AppendDiagnosticLine(DecodeUtf8SliceToFString(SliceView));
				}
				LineStart = Idx + 1;
			}

			if (LineStart > 0)
			{
				PendingStderrLineBytes.RemoveAt(0, LineStart, EAllowShrinking::No);
			}
		}

		void ConsumeStdoutBytes(TConstArrayView<uint8> IncomingBytes, bool bEffectiveStreamJson)
		{
			if (IncomingBytes.IsEmpty() || WasCancelled()) return;

			if (!bEffectiveStreamJson)
			{
				RawTextStdoutBytes.Append(IncomingBytes.GetData(), IncomingBytes.Num());
				EmitUtf8Delta(FAnsiStringView(reinterpret_cast<const ANSICHAR*>(IncomingBytes.GetData()), IncomingBytes.Num()));
				return;
			}

			PendingNdjsonLineBytes.Append(IncomingBytes.GetData(), IncomingBytes.Num());
			int32 LineStart = 0;
			for (int32 Idx = 0; Idx < PendingNdjsonLineBytes.Num(); ++Idx)
			{
				if (PendingNdjsonLineBytes[Idx] != '\n') continue;

				int32 LineLen = Idx - LineStart;
				if (LineLen > 0 && PendingNdjsonLineBytes[LineStart + LineLen - 1] == '\r')
				{
					--LineLen;
				}

				if (LineLen > 0)
				{
					const TConstArrayView<uint8> SliceView(PendingNdjsonLineBytes.GetData() + LineStart, LineLen);
					ProcessSingleStreamJsonLine(DecodeUtf8SliceToFString(SliceView));
				}
				LineStart = Idx + 1;
			}

			if (LineStart > 0)
			{
				PendingNdjsonLineBytes.RemoveAt(0, LineStart, EAllowShrinking::No);
			}
		}

		void DispatchCompletionOnGameThread(bool bSuccess, const FString& FinalPayloadOrError)
		{
			if (WasCancelled() || !OnCompleted.IsBound()) return;

			const FGuid CapturedId = RequestId;
			const FEGA_OnLLMRequestCompleted CapturedCompleted = OnCompleted;
			const FString CapturedPayload = FinalPayloadOrError;
			const TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CapturedCancelToken = CancelToken;

			if (IsInGameThread() || !FTaskGraphInterface::IsRunning())
			{
				if (CapturedCancelToken->load(std::memory_order_acquire)) return;
				CapturedCompleted.ExecuteIfBound(CapturedId, bSuccess, CapturedPayload);
				return;
			}

			AsyncTask(ENamedThreads::GameThread, [CapturedCancelToken, CapturedCompleted, CapturedId, bSuccess, CapturedPayload]()
			{
				if (CapturedCancelToken->load(std::memory_order_acquire)) return;
				CapturedCompleted.ExecuteIfBound(CapturedId, bSuccess, CapturedPayload);
			});
		}

		void ExecuteChildProcessAndStream()
		{
			if (WasCancelled()) return;

			const bool bEffectiveStreamJson = bUseStreamJson && ChatRequest.bStream;
			bool bUseSchemaFile = bEnforceJsonSchema && !ChatRequest.JsonSchemaString.TrimStartAndEnd().IsEmpty();
			const FString CleanModel = SanitizeSimpleTokenFlag(OptionalModelFlag);

			const FString TempRootDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("EGA/AgyTemp"));
			const FString GuidToken = RequestId.ToString(EGuidFormats::Digits);
			FString CreatedSchemaTempFile;
			bool bCreatedTempDir = false;

			ON_SCOPE_EXIT
			{
				if (!CreatedSchemaTempFile.IsEmpty())
				{
					IFileManager::Get().Delete(*CreatedSchemaTempFile, false, true, true);
				}
				if (bCreatedTempDir || IFileManager::Get().DirectoryExists(*TempRootDir))
				{
					TArray<FString> RemainingFiles;
					IFileManager::Get().FindFiles(RemainingFiles, *(TempRootDir / TEXT("*")), true, true);
					if (RemainingFiles.IsEmpty())
					{
						IFileManager::Get().DeleteDirectory(*TempRootDir, false, false);
					}
				}
			};

			if (bUseSchemaFile)
			{
				IFileManager::Get().MakeDirectory(*TempRootDir, true);
				bCreatedTempDir = true;
				CreatedSchemaTempFile = TempRootDir / FString::Printf(TEXT("schema_%s.json"), *GuidToken);
				const FTCHARToUTF8 SchemaUtf8(*ChatRequest.JsonSchemaString);
				const TConstArrayView<uint8> SchemaBytes(reinterpret_cast<const uint8*>(SchemaUtf8.Get()), SchemaUtf8.Length());
				if (!FFileHelper::SaveArrayToFile(SchemaBytes, *CreatedSchemaTempFile))
				{
					CreatedSchemaTempFile.Reset();
					bUseSchemaFile = false;
				}
			}

			FString StdinPromptPayload;
			FString FullParams = UEGA_AgyCliBackendModule::BuildSanctionedCliParams(
				ChatRequest,
				bEffectiveStreamJson,
				NormalizedEffort,
				CleanModel,
				CreatedSchemaTempFile,
				bAllowDangerousOversizedTempFile,
				StdinPromptPayload,
				IsolatedProjectId);
			{
				FEGA_PromptWireMetadata WireMeta;
				WireMeta.BackendName = TEXT("AgyCli (CLI Print)");
				WireMeta.ModelName = CleanModel;
				WireMeta.IsolationDirName = TEXT("antigravity-ega-ephemeral");
				WireMeta.bSessionIsolated = true;
				WireMeta.ExactWirePrompt = !StdinPromptPayload.IsEmpty()
					? StdinPromptPayload
					: EGA_AgyCliInternal::AssembleCombinedCliPrompt(ChatRequest, bUseSchemaFile, /*bSpilledToTempFile=*/false);
				FEGA_PromptInspectorRecorder::Get().StashWireMetadataForRequest(RequestId, WireMeta);
			}
#if WITH_DEV_AUTOMATION_TESTS
			if (!TestLeadingArgsPrefix.TrimStartAndEnd().IsEmpty())
			{
				FullParams = FString::Printf(TEXT("%s %s"), *TestLeadingArgsPrefix.TrimStartAndEnd(), *FullParams);
			}
#endif

			void* LocalStdoutReadPipe = nullptr;
			void* ChildStdoutWritePipe = nullptr;
			if (!FPlatformProcess::CreatePipe(LocalStdoutReadPipe, ChildStdoutWritePipe, false))
			{
				DispatchCompletionOnGameThread(false, TEXT("FPlatformProcess::CreatePipe failed for agy.exe stdout."));
				return;
			}

			void* LocalStderrReadPipe = nullptr;
			void* ChildStderrWritePipe = nullptr;
			if (!FPlatformProcess::CreatePipe(LocalStderrReadPipe, ChildStderrWritePipe, false))
			{
				FPlatformProcess::ClosePipe(LocalStdoutReadPipe, ChildStdoutWritePipe);
				DispatchCompletionOnGameThread(false, TEXT("FPlatformProcess::CreatePipe failed for agy.exe stderr."));
				return;
			}

			void* ChildStdinReadPipe = nullptr;
			void* LocalStdinWritePipe = nullptr;
			if (!FPlatformProcess::CreatePipe(ChildStdinReadPipe, LocalStdinWritePipe, true))
			{
				FPlatformProcess::ClosePipe(LocalStdoutReadPipe, ChildStdoutWritePipe);
				FPlatformProcess::ClosePipe(LocalStderrReadPipe, ChildStderrWritePipe);
				DispatchCompletionOnGameThread(false, TEXT("FPlatformProcess::CreatePipe failed for agy.exe stdin."));
				return;
			}

			TUniquePtr<FStdinPipeWriterRunnable> StdinWriterJob;
			FRunnableThread* StdinWriterThread = nullptr;
			bool bProcessClosedAndEphemeralCleaned = false;

			auto CloseProcessHandlesAndRunEphemeralCleanupOnce = [&]()
			{
				if (bProcessClosedAndEphemeralCleaned) return;
				bProcessClosedAndEphemeralCleaned = true;

				// Always terminate child BEFORE waiting on StdinWriterThread so any blocked WriteFile wakes immediately with BROKEN_PIPE!
				bool bTerminatedChild = false;
				{
					FScopeLock Lock(&ProcessMutex);
					if (ActiveProcHandle.IsValid() && FPlatformProcess::IsProcRunning(ActiveProcHandle))
					{
						FPlatformProcess::TerminateProc(ActiveProcHandle, true);
						bTerminatedChild = true;
					}
				}
				if (bTerminatedChild)
				{
					for (int32 WaitIdx = 0; WaitIdx < 30; ++WaitIdx)
					{
						bool bStillRunningCheck = false;
						{
							FScopeLock Lock(&ProcessMutex);
							bStillRunningCheck = ActiveProcHandle.IsValid() && FPlatformProcess::IsProcRunning(ActiveProcHandle);
						}
						if (!bStillRunningCheck) break;
						FPlatformProcess::SleepNoStats(0.01f);
					}
				}
				if (StdinWriterThread)
				{
					if (StdinWriterJob.IsValid()) StdinWriterJob->RequestStop();
					StdinWriterThread->WaitForCompletion();
					delete StdinWriterThread;
					StdinWriterThread = nullptr;
				}
				if (StdinWriterJob.IsValid())
				{
					StdinWriterJob->CloseWritePipeSafely();
					StdinWriterJob.Reset();
					LocalStdinWritePipe = nullptr;
				}
				if (LocalStdoutReadPipe || ChildStdoutWritePipe)
				{
					FPlatformProcess::ClosePipe(LocalStdoutReadPipe, ChildStdoutWritePipe);
					LocalStdoutReadPipe = nullptr;
					ChildStdoutWritePipe = nullptr;
				}
				if (LocalStderrReadPipe || ChildStderrWritePipe)
				{
					FPlatformProcess::ClosePipe(LocalStderrReadPipe, ChildStderrWritePipe);
					LocalStderrReadPipe = nullptr;
					ChildStderrWritePipe = nullptr;
				}
				if (ChildStdinReadPipe || LocalStdinWritePipe)
				{
					FPlatformProcess::ClosePipe(ChildStdinReadPipe, LocalStdinWritePipe);
					ChildStdinReadPipe = nullptr;
					LocalStdinWritePipe = nullptr;
				}
				{
					FScopeLock Lock(&ProcessMutex);
					if (ActiveProcHandle.IsValid())
					{
						FPlatformProcess::CloseProc(ActiveProcHandle);
					}
				}

				if (bAutoCleanupEphemeralConversations && !StreamState.CapturedConversationId.IsEmpty())
				{
#if WITH_DEV_AUTOMATION_TESTS
					const FString ServiceAddrOverride = TestConversationServiceAddressOverride;
					const FString CsrfOverride = TestConversationServiceCsrfOverride;
					const bool bIgnoreEnvService = bTestIgnoreEnvConversationService;
					const FString AppDataOverride = TestAppDataDirOverride;
					const FString LedgerOverride = TestLedgerPathOverride;
#else
					const FString ServiceAddrOverride;
					const FString CsrfOverride;
					const bool bIgnoreEnvService = false;
					const FString AppDataOverride;
					const FString LedgerOverride;
#endif
					DispatchEphemeralConversationCleanup(
						StreamState.CapturedConversationId,
						IsolatedProjectId,
						bCleanupDiskArtifactsWhenApiUnavailable,
						bRecordEphemeralLedger,
						ServiceAddrOverride,
						CsrfOverride,
						bIgnoreEnvService,
						AppDataOverride,
						LedgerOverride,
						EphemeralTracker);
				}
			};

			ON_SCOPE_EXIT
			{
				CloseProcessHandlesAndRunEphemeralCleanupOnce();
			};

			// Use a clean scratch working directory completely separate from the UE project root so agy.exe
			// never crawls Cooker.uproject / AGENTS.md / Source/ during stateless NPC inference turns.
			FString IsolatedWorkingDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("EGA/AgyScratchWorkspace"));
			if (!IFileManager::Get().MakeDirectory(*IsolatedWorkingDir, true))
			{
				IsolatedWorkingDir = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("EGA_AgyScratch"));
				IFileManager::Get().MakeDirectory(*IsolatedWorkingDir, true);
			}

			uint32 ChildProcId = 0;
			bool bLaunchHandleValid = false;
			{
				FScopeLock Lock(&ProcessMutex);
				if (WasCancelled()) return;

#if WITH_DEV_AUTOMATION_TESTS
				if (TestLeadingArgsPrefix.TrimStartAndEnd().IsEmpty())
				{
					UEGA_AgyCliBackendModule::EnsureWindowsSystemProxyInheritedForChildProcess();
				}
#else
				UEGA_AgyCliBackendModule::EnsureWindowsSystemProxyInheritedForChildProcess();
#endif

				ActiveProcHandle = FPlatformProcess::CreateProc(
					*ResolvedExecutablePath,
					*FullParams,
					false,
					true,
					true,
					&ChildProcId,
					-1,
					*IsolatedWorkingDir,
					ChildStdoutWritePipe,
					ChildStdinReadPipe,
					ChildStderrWritePipe);
				bLaunchHandleValid = ActiveProcHandle.IsValid();
			}

			// Immediately close ALL child-side pipe ends in parent regardless of launch success so EOF propagates cleanly.
			FPlatformProcess::ClosePipe(ChildStdinReadPipe, nullptr);
			ChildStdinReadPipe = nullptr;

			FPlatformProcess::ClosePipe(nullptr, ChildStdoutWritePipe);
			ChildStdoutWritePipe = nullptr;

			FPlatformProcess::ClosePipe(nullptr, ChildStderrWritePipe);
			ChildStderrWritePipe = nullptr;

			// Validate process handle BEFORE writing any stdin bytes!
			if (!bLaunchHandleValid)
			{
				FPlatformProcess::ClosePipe(nullptr, LocalStdinWritePipe);
				LocalStdinWritePipe = nullptr;
				DispatchCompletionOnGameThread(
					false,
					FString::Printf(TEXT("Failed to launch agy.exe process at '%s'."), *ResolvedExecutablePath));
				return;
			}

			if (WasCancelled())
			{
				FScopeLock Lock(&ProcessMutex);
				if (ActiveProcHandle.IsValid() && FPlatformProcess::IsProcRunning(ActiveProcHandle))
				{
					FPlatformProcess::TerminateProc(ActiveProcHandle, true);
				}
				return;
			}

			// Start unified deadline BEFORE stdin/stdout/stderr I/O begins!
			const double StartTimeSec = FPlatformTime::Seconds();
			const double FloorTimeoutSec = FMath::Clamp(static_cast<double>(MinTimeoutFloorSeconds), 0.5, 600.0);
			const double EffectiveTimeoutSec = (ChatRequest.TimeoutSeconds > 0.0f)
				? FMath::Max(FloorTimeoutSec, static_cast<double>(ChatRequest.TimeoutSeconds))
				: FloorTimeoutSec;

			int32 ExpectedStdinUtf8Bytes = 0;
			if (!StdinPromptPayload.IsEmpty() && LocalStdinWritePipe)
			{
				const FTCHARToUTF8 StdinUtf8(*StdinPromptPayload);
				ExpectedStdinUtf8Bytes = StdinUtf8.Length();
				StdinWriterJob = MakeUnique<FStdinPipeWriterRunnable>(CancelToken);
				StdinWriterJob->PayloadUtf8Bytes.Append(
					reinterpret_cast<const uint8*>(StdinUtf8.Get()),
					ExpectedStdinUtf8Bytes);
				StdinWriterJob->LocalStdinWritePipe = LocalStdinWritePipe;
				LocalStdinWritePipe = nullptr; // Ownership transferred to StdinWriterJob

				const FString StdinThreadName = FString::Printf(TEXT("EGA_CliStdin_%s"), *GuidToken.Left(8));
				StdinWriterThread = FRunnableThread::Create(
					StdinWriterJob.Get(),
					*StdinThreadName,
					0,
					TPri_BelowNormal);
				if (!StdinWriterThread)
				{
					StdinWriterJob->CloseWritePipeSafely();
					StdinWriterJob.Reset();
					DispatchCompletionOnGameThread(false, TEXT("Failed creating async stdin writer thread for CLI subprocess."));
					return;
				}
			}
			else
			{
				FPlatformProcess::ClosePipe(nullptr, LocalStdinWritePipe);
				LocalStdinWritePipe = nullptr;
			}

			bool bTimedOut = false;
			bool bStdinDeliveryFailed = false;
			TArray<uint8> PipeChunk;
			TArray<uint8> StderrChunk;

			while (true)
			{
				PipeChunk.Reset();
				const bool bReadBytes = FPlatformProcess::ReadPipeToArray(LocalStdoutReadPipe, PipeChunk);
				if (bReadBytes && !PipeChunk.IsEmpty())
				{
					ConsumeStdoutBytes(PipeChunk, bEffectiveStreamJson);
				}

				StderrChunk.Reset();
				const bool bReadErrBytes = FPlatformProcess::ReadPipeToArray(LocalStderrReadPipe, StderrChunk);
				if (bReadErrBytes && !StderrChunk.IsEmpty())
				{
					ConsumeStderrBytes(StderrChunk);
				}

				if (WasCancelled())
				{
					FScopeLock Lock(&ProcessMutex);
					if (ActiveProcHandle.IsValid() && FPlatformProcess::IsProcRunning(ActiveProcHandle))
					{
						FPlatformProcess::TerminateProc(ActiveProcHandle, true);
					}
					return;
				}

				if (StdinWriterJob.IsValid() && StdinWriterJob->bWriteFailed.load(std::memory_order_acquire))
				{
					bStdinDeliveryFailed = true;
					FScopeLock Lock(&ProcessMutex);
					if (ActiveProcHandle.IsValid() && FPlatformProcess::IsProcRunning(ActiveProcHandle))
					{
						FPlatformProcess::TerminateProc(ActiveProcHandle, true);
					}
					break;
				}

				if ((FPlatformTime::Seconds() - StartTimeSec) > EffectiveTimeoutSec)
				{
					bTimedOut = true;
					FScopeLock Lock(&ProcessMutex);
					if (ActiveProcHandle.IsValid() && FPlatformProcess::IsProcRunning(ActiveProcHandle))
					{
						FPlatformProcess::TerminateProc(ActiveProcHandle, true);
					}
					break;
				}

				bool bStillRunning = false;
				{
					FScopeLock Lock(&ProcessMutex);
					bStillRunning = ActiveProcHandle.IsValid() && FPlatformProcess::IsProcRunning(ActiveProcHandle);
				}

				if (!bStillRunning)
				{
					PipeChunk.Reset();
					while (FPlatformProcess::ReadPipeToArray(LocalStdoutReadPipe, PipeChunk) && !PipeChunk.IsEmpty())
					{
						ConsumeStdoutBytes(PipeChunk, bEffectiveStreamJson);
						PipeChunk.Reset();
					}
					StderrChunk.Reset();
					while (FPlatformProcess::ReadPipeToArray(LocalStderrReadPipe, StderrChunk) && !StderrChunk.IsEmpty())
					{
						ConsumeStderrBytes(StderrChunk);
						StderrChunk.Reset();
					}
					break;
				}

				if (!bReadBytes && !bReadErrBytes) FPlatformProcess::SleepNoStats(0.005f);
			}

			// Join stdin writer thread cleanly before evaluating final outcome so we know whether 100% of bytes were transmitted!
			if (StdinWriterThread)
			{
				if (bTimedOut || bStdinDeliveryFailed || WasCancelled())
				{
					if (StdinWriterJob.IsValid()) StdinWriterJob->RequestStop();
				}
				StdinWriterThread->WaitForCompletion();
				delete StdinWriterThread;
				StdinWriterThread = nullptr;
			}
			if (StdinWriterJob.IsValid())
			{
				const int32 WrittenTotal = StdinWriterJob->BytesWrittenTotal.load(std::memory_order_acquire);
				if (StdinWriterJob->bWriteFailed.load(std::memory_order_acquire) || WrittenTotal < ExpectedStdinUtf8Bytes)
				{
					bStdinDeliveryFailed = true;
				}
				StdinWriterJob->CloseWritePipeSafely();
			}

			if (WasCancelled()) return;

			if (!PendingStderrLineBytes.IsEmpty())
			{
				AppendDiagnosticLine(DecodeUtf8SliceToFString(PendingStderrLineBytes));
				PendingStderrLineBytes.Reset();
			}

			if (bTimedOut)
			{
				CloseProcessHandlesAndRunEphemeralCleanupOnce();
				FString TimeoutMsg = StreamState.DiagnosticErrorText.IsEmpty()
					? FString::Printf(TEXT("agy.exe request timed out after %.1f seconds."), EffectiveTimeoutSec)
					: FString::Printf(TEXT("agy.exe request timed out after %.1f seconds: %s"), EffectiveTimeoutSec, *StreamState.DiagnosticErrorText);
				EGA_AgyCliInternal::AppendPrintTimeoutHintIfNeeded(TimeoutMsg);
				DispatchCompletionOnGameThread(false, TimeoutMsg);
				return;
			}

			if (bStdinDeliveryFailed)
			{
				const int32 WrittenTotal = StdinWriterJob.IsValid()
					? StdinWriterJob->BytesWrittenTotal.load(std::memory_order_acquire)
					: 0;
				CloseProcessHandlesAndRunEphemeralCleanupOnce();
				const FString StdinErr = FString::Printf(
					TEXT("Failed delivering complete UTF-8 stdin prompt to CLI subprocess (wrote %d/%d bytes)."),
					WrittenTotal,
					ExpectedStdinUtf8Bytes);
				DispatchCompletionOnGameThread(false, StdinErr);
				return;
			}

			// Flush any trailing un-newline-terminated NDJSON line
			if (bEffectiveStreamJson && !PendingNdjsonLineBytes.IsEmpty())
			{
				ProcessSingleStreamJsonLine(DecodeUtf8SliceToFString(PendingNdjsonLineBytes));
				PendingNdjsonLineBytes.Reset();
			}
			CloseOpenThinkingTagIfNeeded();

			int32 ReturnCode = 0;
			{
				FScopeLock Lock(&ProcessMutex);
				if (ActiveProcHandle.IsValid())
				{
					FPlatformProcess::GetProcReturnCode(ActiveProcHandle, &ReturnCode);
				}
			}

			// Close child handles & trigger ephemeral cleanup BEFORE completion fires so handles are released and disk/API cleanup is already in motion!
			CloseProcessHandlesAndRunEphemeralCleanupOnce();

			FString FinalText = bEffectiveStreamJson
				? StripMarkdownJsonCodeFences(StreamState.AccumulatedModelOutput)
				: StripMarkdownJsonCodeFences(DecodeUtf8SliceToFString(RawTextStdoutBytes));

			const bool bProcessSucceeded = (ReturnCode == 0) && !StreamState.bSawResultErrorEvent && !FinalText.TrimStartAndEnd().IsEmpty();
			if (!bProcessSucceeded)
			{
				FString ErrMsg = !StreamState.DiagnosticErrorText.IsEmpty()
					? StreamState.DiagnosticErrorText
					: (!FinalText.TrimStartAndEnd().IsEmpty()
						? FinalText.TrimStartAndEnd()
						: FString::Printf(TEXT("agy.exe exited with code %d and empty structured response."), ReturnCode));
				if (ErrMsg.Contains(TEXT("print_timeout"), ESearchCase::IgnoreCase)
					|| ErrMsg.Contains(TEXT("print timeout"), ESearchCase::IgnoreCase)
					|| ErrMsg.Contains(TEXT("DEADLINE_EXCEEDED"), ESearchCase::IgnoreCase))
				{
					EGA_AgyCliInternal::AppendPrintTimeoutHintIfNeeded(ErrMsg);
				}
				DispatchCompletionOnGameThread(false, ErrMsg);
				return;
			}

			DispatchCompletionOnGameThread(true, FinalText);
		}

	private:
		FCriticalSection ProcessMutex;
		FProcHandle ActiveProcHandle;
		TAtomic<bool> bIsFinished{ false };

		TArray<uint8> PendingNdjsonLineBytes;
		TArray<uint8> PendingStderrLineBytes;
		TArray<uint8> RawTextStdoutBytes;
		FEGA_AgyCliStreamParseState StreamState;
	};

	static FString SanitizeAppDataSubdirName(const FString& RawDirName)
	{
		FString Clean;
		Clean.Reserve(RawDirName.Len());
		for (TCHAR Ch : RawDirName.TrimStartAndEnd())
		{
			if (FChar::IsAlnum(Ch) || Ch == TEXT('-') || Ch == TEXT('_'))
			{
				Clean.AppendChar(Ch);
			}
		}
		if (Clean.IsEmpty()) return TEXT("antigravity-ega-ephemeral");
		return Clean;
	}

	static FString NormalizeAcpEffortValue(const FString& RawEffort)
	{
		const FString Lower = RawEffort.TrimStartAndEnd().ToLower();
		if (Lower == TEXT("low") || Lower == TEXT("medium") || Lower == TEXT("high") || Lower == TEXT("xhigh")) return Lower;
		if (Lower == TEXT("max")) return TEXT("xhigh");
		return TEXT("low");
	}

	static FString SerializeCompactJsonObject(const TSharedRef<FJsonObject>& JsonObj)
	{
		FString Output;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
		FJsonSerializer::Serialize(JsonObj, Writer);
		return Output;
	}

	/**
	 * Single persistent hidden `agy.exe acp --stdio` multi-session JSON-RPC 2.0 server client.
	 *
	 * Launches ONE isolated ACP server (`--include-default-customizations=false --app-data-dir=<isolated>`)
	 * on a dedicated background worker thread. After one-time warmup, every NPC turn opens a brand-new
	 * isolated session (`session/new` ~22ms), applies the player's chosen model & thought_level, streams
	 * `agent_thought_chunk` / `agent_message_chunk` live to UE, automatically denies any `session/request_permission`
	 * tool/MCP call attempts at the protocol layer, closes the session (`session/close`), and cleans up the
	 * strictly UUID-validated session artifacts inside the isolated app-data folder.
	 */
	class FAgyPersistentAcpClient final : public FRunnable, public TSharedFromThis<FAgyPersistentAcpClient, ESPMode::ThreadSafe>
	{
	public:
		struct FAcpTurnSession
		{
			FGuid RequestId;
			FEGA_LLMChatRequest ChatRequest;
			FString DesiredModelId;
			FString DesiredEffortLevel;
			FEGA_OnLLMStreamChunk OnChunk;
			FEGA_OnLLMRequestCompleted OnCompleted;
			TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CancelToken =
				MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false);

			int64 SessionNewRpcId = 0;
			int64 PromptRpcId = 0;
			FString SessionId;
			FString AccumulatedOutput;
			bool bInsideThinkingTag = false;
			bool bCompletionDispatched = false;
			double DeadlineSeconds = 0.0;
		};

		struct FAcpPingRequest
		{
			double StartTimeSeconds = 0.0;
			double DeadlineSeconds = 0.0;
			int64 SessionNewRpcId = 0;
			FOnEGAAgyCliPingCompleted OnCompleted;
			bool bCompleted = false;
		};

		FString ResolvedExecutablePath;
		FString IsolatedAppDataDirName = TEXT("antigravity-ega-ephemeral");
		FString IsolatedProjectId = TEXT("EGA_Ephemeral_Runtime");
		float MinTimeoutFloorSeconds = 90.0f;
		bool bAutoCleanupEphemeralConversations = true;
		bool bCleanupDiskArtifactsWhenApiUnavailable = true;
		bool bRecordEphemeralLedger = true;
		bool bDenyAllToolPermissionRequests = true;
		bool bWarmupRequested = false;
		TSharedPtr<FEGA_EphemeralConversationTracker, ESPMode::ThreadSafe> EphemeralTracker;
#if WITH_DEV_AUTOMATION_TESTS
		FString TestLeadingArgsPrefix;
		FString TestAppDataDirOverride;
		FString TestLedgerPathOverride;
#endif

		FRunnableThread* WorkerThread = nullptr;

		bool IsAlive() const
		{
			return !bExited.load(std::memory_order_acquire) && !bStopRequested.load(std::memory_order_acquire);
		}

		bool IsReady() const
		{
			return bIsWarmupReady.load(std::memory_order_acquire) && IsAlive();
		}

		bool IsWarmingUp() const
		{
			return IsAlive() && !bIsWarmupReady.load(std::memory_order_acquire);
		}

		int32 GetActiveSessionCount() const
		{
			FScopeLock Lock(&StateMutex);
			return PendingQueue.Num() + SessionsById.Num() + SessionsByNewRpcId.Num();
		}

		void RequestWarmup()
		{
			bWarmupRequested = true;
		}

		void EnqueueTurn(const TSharedRef<FAcpTurnSession, ESPMode::ThreadSafe>& NewTurn)
		{
			FScopeLock Lock(&StateMutex);
			PendingQueue.Add(NewTurn);
			SessionsByRequestId.Add(NewTurn->RequestId, NewTurn);
		}

		void EnqueuePing(float TimeoutSeconds, FOnEGAAgyCliPingCompleted OnCompleted)
		{
			TSharedRef<FAcpPingRequest, ESPMode::ThreadSafe> Ping = MakeShared<FAcpPingRequest, ESPMode::ThreadSafe>();
			const double NowSec = FPlatformTime::Seconds();
			Ping->StartTimeSeconds = NowSec;
			Ping->DeadlineSeconds = NowSec + FMath::Clamp(static_cast<double>(TimeoutSeconds), 1.0, 120.0);
			Ping->OnCompleted = MoveTemp(OnCompleted);

			FScopeLock Lock(&StateMutex);
			PendingPings.Add(Ping);
		}

		bool CancelTurn(const FGuid& RequestId)
		{
			FScopeLock Lock(&StateMutex);
			if (const TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>* Found = SessionsByRequestId.Find(RequestId))
			{
				if (Found->IsValid())
				{
					(*Found)->CancelToken->store(true, std::memory_order_release);
					return true;
				}
			}
			return false;
		}

		void FillConfigSnapshot(FEGA_AgyCliConfigSnapshot& InOutSnapshot) const
		{
			FScopeLock Lock(&StateMutex);
			InOutSnapshot.bPersistentAcpRunning = IsAlive();
			InOutSnapshot.bPersistentAcpReady = IsReady();
			InOutSnapshot.bPersistentAcpWarmingUp = IsWarmingUp();
			InOutSnapshot.AvailableModels = CachedAvailableModels;
			InOutSnapshot.AvailableEffortLevels = CachedAvailableEffortLevels;
			InOutSnapshot.ActiveSessionCount = PendingQueue.Num() + SessionsById.Num() + SessionsByNewRpcId.Num();
			InOutSnapshot.TotalCompletedAcpTurns = TotalCompletedTurns.load(std::memory_order_acquire);
			InOutSnapshot.DeniedToolPermissionCount = DeniedToolPermissionCount.load(std::memory_order_acquire);
			InOutSnapshot.LastStatusText = LastStatusText;
			InOutSnapshot.AuthenticatedAccountEmail = CachedAuthenticatedAccountEmail;
			InOutSnapshot.AuthenticatedTierName = CachedAuthenticatedTierName;
		}

		void RequestStopAndJoin()
		{
			bStopRequested.store(true, std::memory_order_release);

			// Terminate persistent ACP process tree promptly if worker is waiting so shutdown is instant.
			{
				FScopeLock Lock(&ProcessMutex);
				if (PersistentProcHandle.IsValid() && FPlatformProcess::IsProcRunning(PersistentProcHandle))
				{
					FPlatformProcess::TerminateProc(PersistentProcHandle, /*bKillTree=*/true);
				}
			}

			if (WorkerThread)
			{
				WorkerThread->WaitForCompletion();
				delete WorkerThread;
				WorkerThread = nullptr;
			}
		}

		virtual void Stop() override
		{
			bStopRequested.store(true, std::memory_order_release);
		}

		virtual uint32 Run() override
		{
			ON_SCOPE_EXIT
			{
				bExited.store(true, std::memory_order_release);
			};
			RunAcpEventLoop();
			return 0;
		}

	private:
		void SetStatusText(const FString& InText)
		{
			FScopeLock Lock(&StateMutex);
			LastStatusText = InText;
		}

		void DispatchPingCompletionOnGameThread(
			const TSharedRef<FAcpPingRequest, ESPMode::ThreadSafe>& Ping,
			FEGA_AgyCliPingResult Result)
		{
			{
				FScopeLock Lock(&StateMutex);
				if (Ping->bCompleted) return;
				Ping->bCompleted = true;
			}
			if (IsInGameThread())
			{
				Ping->OnCompleted.ExecuteIfBound(Result);
				return;
			}
			AsyncTask(ENamedThreads::GameThread, [Ping, Result = MoveTemp(Result)]()
			{
				Ping->OnCompleted.ExecuteIfBound(Result);
			});
		}

		void DispatchTurnCompletionOnGameThread(
			const TSharedRef<FAcpTurnSession, ESPMode::ThreadSafe>& Turn,
			bool bSuccess,
			FString Payload)
		{
			if (Turn->bCompletionDispatched) return;
			Turn->bCompletionDispatched = true;
			if (Turn->CancelToken->load(std::memory_order_acquire)) return;

			if (bSuccess) TotalCompletedTurns.fetch_add(1, std::memory_order_relaxed);

			const FGuid CapturedId = Turn->RequestId;
			FEGA_OnLLMRequestCompleted CapturedCompleted = Turn->OnCompleted;
			TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CapturedCancel = Turn->CancelToken;
			AsyncTask(ENamedThreads::GameThread, [CapturedId, bSuccess, CapturedPayload = MoveTemp(Payload), CapturedCompleted = MoveTemp(CapturedCompleted), CapturedCancel]() mutable
			{
				if (CapturedCancel->load(std::memory_order_acquire)) return;
				CapturedCompleted.ExecuteIfBound(CapturedId, bSuccess, CapturedPayload);
			});
		}

		void EmitTurnStringDelta(const TSharedRef<FAcpTurnSession, ESPMode::ThreadSafe>& Turn, const FString& Delta)
		{
			if (Delta.IsEmpty() || Turn->CancelToken->load(std::memory_order_acquire)) return;
			const FTCHARToUTF8 Utf8Conv(*Delta);
			Turn->OnChunk.ExecuteIfBound(Turn->RequestId, FAnsiStringView(Utf8Conv.Get(), Utf8Conv.Length()));
		}

		bool WriteJsonRpcLine(void* StdinWritePipe, const TSharedRef<FJsonObject>& JsonObj)
		{
			if (!StdinWritePipe) return false;
			FString Line = SerializeCompactJsonObject(JsonObj);
			Line.AppendChar(TEXT('\n'));
			const FTCHARToUTF8 Utf8(*Line);
			const uint8* DataPtr = reinterpret_cast<const uint8*>(Utf8.Get());
			const int32 TotalLen = Utf8.Length();

			FScopeLock WriteLock(&WriteMutex);
			int32 Offset = 0;
			constexpr int32 ChunkSize = 4096;
			while (Offset < TotalLen)
			{
				if (bStopRequested.load(std::memory_order_acquire)) return false;
				const int32 ToWrite = FMath::Min(ChunkSize, TotalLen - Offset);
				int32 WrittenNow = 0;
				if (!FPlatformProcess::WritePipe(StdinWritePipe, DataPtr + Offset, ToWrite, &WrittenNow) || WrittenNow <= 0)
				{
					return false;
				}
				Offset += WrittenNow;
			}
			return true;
		}

		void UpdateCatalogFromConfigOptions(const TArray<TSharedPtr<FJsonValue>>& ConfigOptionsArray)
		{
			TArray<FEGA_AgyCliModelOption> ParsedModels;
			TArray<FString> ParsedEfforts;

			for (const TSharedPtr<FJsonValue>& OptVal : ConfigOptionsArray)
			{
				const TSharedPtr<FJsonObject>* OptObjPtr = nullptr;
				if (!OptVal.IsValid() || !OptVal->TryGetObject(OptObjPtr) || !OptObjPtr || !OptObjPtr->IsValid()) continue;
				const TSharedPtr<FJsonObject>& OptObj = *OptObjPtr;

				FString OptId;
				OptObj->TryGetStringField(TEXT("id"), OptId);
				const TArray<TSharedPtr<FJsonValue>>* ValuesArrPtr = nullptr;
				if (!OptObj->TryGetArrayField(TEXT("options"), ValuesArrPtr) || !ValuesArrPtr) continue;

				if (OptId.Equals(TEXT("model"), ESearchCase::IgnoreCase))
				{
					for (const TSharedPtr<FJsonValue>& EntryVal : *ValuesArrPtr)
					{
						const TSharedPtr<FJsonObject>* EntryObjPtr = nullptr;
						if (!EntryVal.IsValid() || !EntryVal->TryGetObject(EntryObjPtr) || !EntryObjPtr || !EntryObjPtr->IsValid()) continue;
						FEGA_AgyCliModelOption ModelOpt;
						(*EntryObjPtr)->TryGetStringField(TEXT("value"), ModelOpt.ModelId);
						(*EntryObjPtr)->TryGetStringField(TEXT("name"), ModelOpt.DisplayName);
						(*EntryObjPtr)->TryGetStringField(TEXT("description"), ModelOpt.Description);
						if (!ModelOpt.ModelId.IsEmpty())
						{
							if (ModelOpt.DisplayName.IsEmpty()) ModelOpt.DisplayName = ModelOpt.ModelId;
							ParsedModels.Add(MoveTemp(ModelOpt));
						}
					}
				}
				else if (OptId.Equals(TEXT("thought_level"), ESearchCase::IgnoreCase)
					|| OptId.Equals(TEXT("effort"), ESearchCase::IgnoreCase))
				{
					for (const TSharedPtr<FJsonValue>& EntryVal : *ValuesArrPtr)
					{
						const TSharedPtr<FJsonObject>* EntryObjPtr = nullptr;
						if (!EntryVal.IsValid() || !EntryVal->TryGetObject(EntryObjPtr) || !EntryObjPtr || !EntryObjPtr->IsValid()) continue;
						FString ValStr;
						if ((*EntryObjPtr)->TryGetStringField(TEXT("value"), ValStr) && !ValStr.IsEmpty())
						{
							ParsedEfforts.AddUnique(ValStr.ToLower());
						}
					}
				}
			}

			if (!ParsedModels.IsEmpty() || !ParsedEfforts.IsEmpty())
			{
				FScopeLock Lock(&StateMutex);
				if (!ParsedModels.IsEmpty()) CachedAvailableModels = MoveTemp(ParsedModels);
				if (!ParsedEfforts.IsEmpty()) CachedAvailableEffortLevels = MoveTemp(ParsedEfforts);
			}
		}

		void UpdateCatalogFromResultObject(const TSharedPtr<FJsonObject>& ResultObj)
		{
			if (!ResultObj.IsValid()) return;
			const TArray<TSharedPtr<FJsonValue>>* ConfigOptsPtr = nullptr;
			if (ResultObj->TryGetArrayField(TEXT("configOptions"), ConfigOptsPtr) && ConfigOptsPtr)
			{
				UpdateCatalogFromConfigOptions(*ConfigOptsPtr);
			}

			// Extract non-secret authenticated subscription tier from `result._meta.antigravity.tier.name`
			const TSharedPtr<FJsonObject>* MetaObjPtr = nullptr;
			if (ResultObj->TryGetObjectField(TEXT("_meta"), MetaObjPtr) && MetaObjPtr && MetaObjPtr->IsValid())
			{
				const TSharedPtr<FJsonObject>* AgyObjPtr = nullptr;
				if ((*MetaObjPtr)->TryGetObjectField(TEXT("antigravity"), AgyObjPtr) && AgyObjPtr && AgyObjPtr->IsValid())
				{
					FString ParsedTierName;
					const TSharedPtr<FJsonObject>* TierObjPtr = nullptr;
					if ((*AgyObjPtr)->TryGetObjectField(TEXT("tier"), TierObjPtr) && TierObjPtr && TierObjPtr->IsValid())
					{
						(*TierObjPtr)->TryGetStringField(TEXT("name"), ParsedTierName);
						ParsedTierName = ParsedTierName.TrimStartAndEnd();
					}

					FString ParsedMetaEmail;
#if WITH_DEV_AUTOMATION_TESTS
					if ((*AgyObjPtr)->TryGetStringField(TEXT("accountEmail"), ParsedMetaEmail))
					{
						ParsedMetaEmail = ParsedMetaEmail.TrimStartAndEnd();
					}
#endif
					if (!ParsedTierName.IsEmpty() || !ParsedMetaEmail.IsEmpty())
					{
						FScopeLock Lock(&StateMutex);
						if (!ParsedTierName.IsEmpty()) CachedAuthenticatedTierName = ParsedTierName;
						if (!ParsedMetaEmail.IsEmpty()) CachedAuthenticatedAccountEmail = ParsedMetaEmail;
					}
				}
			}
		}

		void RefreshAuthenticatedAccountFromLog()
		{
			if (SpawnedChildPid == 0 || ResolvedIsolatedAppDataDir.IsEmpty()) return;

			const FString LogDir = FPaths::Combine(ResolvedIsolatedAppDataDir, TEXT("log"));
			const FString SearchPattern = FPaths::Combine(LogDir, FString::Printf(TEXT("acp-server-*-%u.log"), SpawnedChildPid));
			TArray<FString> MatchingFiles;
			IFileManager::Get().FindFiles(MatchingFiles, *SearchPattern, true, false);
			if (MatchingFiles.IsEmpty()) return;

			MatchingFiles.Sort();
			for (int32 Idx = MatchingFiles.Num() - 1; Idx >= 0; --Idx)
			{
				const FString FullPath = FPaths::Combine(LogDir, MatchingFiles[Idx]);
				FString LogContent;
				if (!FFileHelper::LoadFileToString(LogContent, *FullPath, FFileHelper::EHashOptions::None, FILEREAD_AllowWrite)) continue;

				const FString ParsedEmail = UEGA_AgyCliBackendModule::ParseAuthenticatedEmailFromAcpLogText(LogContent);
				if (!ParsedEmail.IsEmpty())
				{
					FScopeLock Lock(&StateMutex);
					CachedAuthenticatedAccountEmail = ParsedEmail;
					return;
				}
			}
		}

		void SendSessionCancel(void* StdinWritePipe, const FString& SessionId)
		{
			if (SessionId.IsEmpty()) return;
			TSharedRef<FJsonObject> Notif = MakeShared<FJsonObject>();
			Notif->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
			Notif->SetStringField(TEXT("method"), TEXT("session/cancel"));
			TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
			Params->SetStringField(TEXT("sessionId"), SessionId);
			Notif->SetObjectField(TEXT("params"), Params);
			WriteJsonRpcLine(StdinWritePipe, Notif);
		}

		void SendSessionCloseAndScheduleCleanup(void* StdinWritePipe, const FString& SessionId)
		{
			if (SessionId.IsEmpty()) return;
			const int64 CloseId = NextRpcId++;
			TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
			Req->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
			Req->SetNumberField(TEXT("id"), static_cast<double>(CloseId));
			Req->SetStringField(TEXT("method"), TEXT("session/close"));
			TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
			Params->SetStringField(TEXT("sessionId"), SessionId);
			Req->SetObjectField(TEXT("params"), Params);
			if (WriteJsonRpcLine(StdinWritePipe, Req))
			{
				PendingDiskCleanupByCloseRpcId.Add(CloseId, SessionId);
			}
			else if (bAutoCleanupEphemeralConversations && UEGA_AgyCliBackendModule::IsValidConversationUuid(SessionId))
			{
				UEGA_AgyCliBackendModule::DeleteEphemeralConversationArtifactsOnDisk(SessionId, ResolvedIsolatedAppDataDir);
			}
		}

		void CleanupClosedSessionArtifacts(const FString& SessionId)
		{
			if (!bAutoCleanupEphemeralConversations || !UEGA_AgyCliBackendModule::IsValidConversationUuid(SessionId)) return;

			int32 DeletedCount = 0;
			const bool bCleaned = UEGA_AgyCliBackendModule::DeleteEphemeralConversationArtifactsOnDisk(
				SessionId, ResolvedIsolatedAppDataDir, &DeletedCount);
			if (bCleaned && EphemeralTracker.IsValid())
			{
				EphemeralTracker->MarkCleaned(SessionId);
			}
			if (bRecordEphemeralLedger)
			{
#if WITH_DEV_AUTOMATION_TESTS
				const FString LedgerOverride = TestLedgerPathOverride;
#else
				const FString LedgerOverride;
#endif
				UEGA_AgyCliBackendModule::AppendEphemeralConversationToLedger(
					SessionId,
					IsolatedProjectId,
					DeletedCount > 0 ? TEXT("acp_closed_disk_cleaned") : TEXT("acp_closed"),
					LedgerOverride);
			}
		}

		void HandleIncomingJsonLine(void* StdinWritePipe, const FString& ScratchDir, const FString& RawLine)
		{
			const FString Trimmed = RawLine.TrimStartAndEnd();
			if (Trimmed.IsEmpty() || !Trimmed.StartsWith(TEXT("{"))) return;

			TSharedPtr<FJsonObject> RootObj;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Trimmed);
			if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid()) return;

			FString MethodName;
			const bool bHasMethod = RootObj->TryGetStringField(TEXT("method"), MethodName);
			const TSharedPtr<FJsonValue> IdFieldVal = RootObj->TryGetField(TEXT("id"));
			const bool bHasId = IdFieldVal.IsValid() && IdFieldVal->Type != EJson::Null;

			// 1) Server-to-Client JSON-RPC Request (has both method and id)
			if (bHasMethod && bHasId)
			{
				if (MethodName.Equals(TEXT("session/request_permission"), ESearchCase::IgnoreCase) && bDenyAllToolPermissionRequests)
				{
					DeniedToolPermissionCount.fetch_add(1, std::memory_order_relaxed);
					FString RejectOptionId;
					const TSharedPtr<FJsonObject>* ParamsPtr = nullptr;
					if (RootObj->TryGetObjectField(TEXT("params"), ParamsPtr) && ParamsPtr && ParamsPtr->IsValid())
					{
						const TArray<TSharedPtr<FJsonValue>>* OptsPtr = nullptr;
						if ((*ParamsPtr)->TryGetArrayField(TEXT("options"), OptsPtr) && OptsPtr)
						{
							for (const TSharedPtr<FJsonValue>& OptVal : *OptsPtr)
							{
								const TSharedPtr<FJsonObject>* OptObjPtr = nullptr;
								if (!OptVal.IsValid() || !OptVal->TryGetObject(OptObjPtr) || !OptObjPtr || !OptObjPtr->IsValid()) continue;
								FString KindStr;
								FString OptIdStr;
								(*OptObjPtr)->TryGetStringField(TEXT("kind"), KindStr);
								(*OptObjPtr)->TryGetStringField(TEXT("optionId"), OptIdStr);
								if (KindStr.StartsWith(TEXT("reject"), ESearchCase::IgnoreCase) && !OptIdStr.IsEmpty())
								{
									RejectOptionId = OptIdStr;
									break;
								}
							}
						}
					}

					TSharedRef<FJsonObject> Resp = MakeShared<FJsonObject>();
					Resp->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
					Resp->SetField(TEXT("id"), IdFieldVal);
					TSharedRef<FJsonObject> OutcomeObj = MakeShared<FJsonObject>();
					if (!RejectOptionId.IsEmpty())
					{
						OutcomeObj->SetStringField(TEXT("outcome"), TEXT("selected"));
						OutcomeObj->SetStringField(TEXT("optionId"), RejectOptionId);
					}
					else
					{
						OutcomeObj->SetStringField(TEXT("outcome"), TEXT("cancelled"));
					}
					TSharedRef<FJsonObject> ResultObj = MakeShared<FJsonObject>();
					ResultObj->SetObjectField(TEXT("outcome"), OutcomeObj);
					Resp->SetObjectField(TEXT("result"), ResultObj);
					WriteJsonRpcLine(StdinWritePipe, Resp);
					return;
				}

				// Unknown server-to-client request: return MethodNotFound so the ACP server never stalls
				TSharedRef<FJsonObject> ErrResp = MakeShared<FJsonObject>();
				ErrResp->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
				ErrResp->SetField(TEXT("id"), IdFieldVal);
				TSharedRef<FJsonObject> ErrObj = MakeShared<FJsonObject>();
				ErrObj->SetNumberField(TEXT("code"), -32601);
				ErrObj->SetStringField(TEXT("message"), TEXT("Unsupported client method in EGA direct inference mode."));
				ErrResp->SetObjectField(TEXT("error"), ErrObj);
				WriteJsonRpcLine(StdinWritePipe, ErrResp);
				return;
			}

			// 2) Server Notification (has method, no id)
			if (bHasMethod && !bHasId)
			{
				if (!MethodName.Equals(TEXT("session/update"), ESearchCase::IgnoreCase)) return;
				const TSharedPtr<FJsonObject>* ParamsPtr = nullptr;
				if (!RootObj->TryGetObjectField(TEXT("params"), ParamsPtr) || !ParamsPtr || !ParamsPtr->IsValid()) return;

				FString SessionId;
				(*ParamsPtr)->TryGetStringField(TEXT("sessionId"), SessionId);
				const TSharedPtr<FJsonObject>* UpdateObjPtr = nullptr;
				if (!(*ParamsPtr)->TryGetObjectField(TEXT("update"), UpdateObjPtr) || !UpdateObjPtr || !UpdateObjPtr->IsValid()) return;
				const TSharedPtr<FJsonObject>& UpdateObj = *UpdateObjPtr;

				FString UpdateType;
				UpdateObj->TryGetStringField(TEXT("sessionUpdate"), UpdateType);

				if (UpdateType.Equals(TEXT("config_option_update"), ESearchCase::IgnoreCase))
				{
					const TArray<TSharedPtr<FJsonValue>>* OptsPtr = nullptr;
					if (UpdateObj->TryGetArrayField(TEXT("configOptions"), OptsPtr) && OptsPtr)
					{
						UpdateCatalogFromConfigOptions(*OptsPtr);
					}
					return;
				}

				TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe> Turn;
				{
					FScopeLock Lock(&StateMutex);
					if (const TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>* Found = SessionsById.Find(SessionId))
					{
						Turn = *Found;
					}
				}
				if (!Turn.IsValid() || Turn->CancelToken->load(std::memory_order_acquire)) return;

				const TSharedPtr<FJsonObject>* ContentObjPtr = nullptr;
				if (!UpdateObj->TryGetObjectField(TEXT("content"), ContentObjPtr) || !ContentObjPtr || !ContentObjPtr->IsValid()) return;
				FString ChunkText;
				if (!(*ContentObjPtr)->TryGetStringField(TEXT("text"), ChunkText) || ChunkText.IsEmpty()) return;

				if (UpdateType.Equals(TEXT("agent_thought_chunk"), ESearchCase::IgnoreCase))
				{
					FString ToEmit;
					if (!Turn->bInsideThinkingTag)
					{
						Turn->bInsideThinkingTag = true;
						ToEmit += TEXT("<think>");
					}
					ToEmit += ChunkText;
					Turn->AccumulatedOutput += ToEmit;
					EmitTurnStringDelta(Turn.ToSharedRef(), ToEmit);
				}
				else if (UpdateType.Equals(TEXT("agent_message_chunk"), ESearchCase::IgnoreCase))
				{
					FString ToEmit;
					if (Turn->bInsideThinkingTag)
					{
						Turn->bInsideThinkingTag = false;
						ToEmit += TEXT("</think>");
					}
					ToEmit += ChunkText;
					Turn->AccumulatedOutput += ToEmit;
					EmitTurnStringDelta(Turn.ToSharedRef(), ToEmit);
				}
				return;
			}

			// 3) JSON-RPC Response to one of our outgoing requests
			if (!bHasId) return;
			const int64 RespId = static_cast<int64>(IdFieldVal->AsNumber());

			const TSharedPtr<FJsonObject>* ErrorObjPtr = nullptr;
			const bool bHasError = RootObj->TryGetObjectField(TEXT("error"), ErrorObjPtr) && ErrorObjPtr && ErrorObjPtr->IsValid();
			FString ErrorMsg;
			if (bHasError)
			{
				(*ErrorObjPtr)->TryGetStringField(TEXT("message"), ErrorMsg);
				if (ErrorMsg.IsEmpty()) ErrorMsg = TEXT("Unknown ACP JSON-RPC error.");
			}

			const TSharedPtr<FJsonObject>* ResultObjPtr = nullptr;
			TSharedPtr<FJsonObject> ResultObj;
			if (RootObj->TryGetObjectField(TEXT("result"), ResultObjPtr) && ResultObjPtr && ResultObjPtr->IsValid())
			{
				ResultObj = *ResultObjPtr;
			}

			// 3a) Initialize response
			if (RespId == InitializeRpcId)
			{
				if (bHasError)
				{
					SetStatusText(FString::Printf(TEXT("ACP 初始化失败: %s"), *ErrorMsg));
					bFatalInitError = true;
					return;
				}
				bIsInitialized = true;
				SetStatusText(TEXT("常驻 ACP 已握手，正在预热首个会话..."));

				bool bShouldSendWarmup = false;
				{
					FScopeLock Lock(&StateMutex);
					bShouldSendWarmup = bWarmupRequested && PendingQueue.IsEmpty();
				}
				if (bShouldSendWarmup)
				{
					WarmupSessionNewRpcId = NextRpcId++;
					TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
					Req->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
					Req->SetNumberField(TEXT("id"), static_cast<double>(WarmupSessionNewRpcId));
					Req->SetStringField(TEXT("method"), TEXT("session/new"));
					TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
					Params->SetStringField(TEXT("cwd"), ScratchDir);
					Params->SetArrayField(TEXT("mcpServers"), TArray<TSharedPtr<FJsonValue>>());
					Req->SetObjectField(TEXT("params"), Params);
					WriteJsonRpcLine(StdinWritePipe, Req);
				}
				return;
			}

			// 3b) Warmup session/new response
			if (WarmupSessionNewRpcId != 0 && RespId == WarmupSessionNewRpcId)
			{
				WarmupSessionNewRpcId = 0;
				if (!bHasError && ResultObj.IsValid())
				{
					UpdateCatalogFromResultObject(ResultObj);
					RefreshAuthenticatedAccountFromLog();
					FString WarmupSid;
					ResultObj->TryGetStringField(TEXT("sessionId"), WarmupSid);
					if (EphemeralTracker.IsValid() && UEGA_AgyCliBackendModule::IsValidConversationUuid(WarmupSid))
					{
						EphemeralTracker->RecordObserved(WarmupSid);
					}
					bIsWarmupReady.store(true, std::memory_order_release);
					SetStatusText(TEXT("常驻 ACP 就绪 (~22ms/新会话)"));
					SendSessionCloseAndScheduleCleanup(StdinWritePipe, WarmupSid);
				}
				else
				{
					SetStatusText(FString::Printf(TEXT("ACP 预热失败: %s"), *ErrorMsg));
				}
				return;
			}

			// 3c) session/close response -> safe to delete disk artifacts now that SQLite handle is released!
			if (FString ClosedSid; PendingDiskCleanupByCloseRpcId.RemoveAndCopyValue(RespId, ClosedSid))
			{
				CleanupClosedSessionArtifacts(ClosedSid);
				return;
			}

			// 3c-2) Ping session/new response -> measure real latency, refresh catalog, close & clean up ephemeral ping UUID!
			TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe> FinishedPing;
			{
				FScopeLock Lock(&StateMutex);
				PingsByNewRpcId.RemoveAndCopyValue(RespId, FinishedPing);
			}
			if (FinishedPing.IsValid())
			{
				const double ElapsedMs = FMath::Max(0.1, (FPlatformTime::Seconds() - FinishedPing->StartTimeSeconds) * 1000.0);
				FEGA_AgyCliPingResult PingResult;
				PingResult.bExecutableFound = true;
				PingResult.ResolvedExecutablePath = ResolvedExecutablePath;
				PingResult.LatencyMs = ElapsedMs;

				if (!bHasError && ResultObj.IsValid())
				{
					UpdateCatalogFromResultObject(ResultObj);
					RefreshAuthenticatedAccountFromLog();
					FString PingSid;
					ResultObj->TryGetStringField(TEXT("sessionId"), PingSid);
					if (EphemeralTracker.IsValid() && UEGA_AgyCliBackendModule::IsValidConversationUuid(PingSid))
					{
						EphemeralTracker->RecordObserved(PingSid);
					}
					bIsWarmupReady.store(true, std::memory_order_release);
					SetStatusText(TEXT("常驻 ACP 就绪 (~22ms/新会话)"));
					SendSessionCloseAndScheduleCleanup(StdinWritePipe, PingSid);

					{
						FScopeLock Lock(&StateMutex);
						PingResult.AvailableModels = CachedAvailableModels;
						PingResult.AuthenticatedAccountEmail = CachedAuthenticatedAccountEmail;
						PingResult.AuthenticatedTierName = CachedAuthenticatedTierName;
					}
					PingResult.bSuccess = true;
					PingResult.bPersistentAcpReady = true;
					PingResult.DiscoveredModelCount = PingResult.AvailableModels.Num();
					PingResult.StatusDetail = FString::Printf(
						TEXT("常驻 agy acp 握手与会话创建成功（%.1f ms，发现 %d 个账号可用模型）"),
						ElapsedMs,
						PingResult.DiscoveredModelCount);
				}
				else
				{
					PingResult.bSuccess = false;
					PingResult.bPersistentAcpReady = IsReady();
					PingResult.StatusDetail = FString::Printf(TEXT("常驻 agy acp Ping 失败: %s"), *ErrorMsg);
				}

				DispatchPingCompletionOnGameThread(FinishedPing.ToSharedRef(), MoveTemp(PingResult));
				return;
			}

			// 3d) Turn session/new response
			TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe> NewTurn;
			{
				FScopeLock Lock(&StateMutex);
				SessionsByNewRpcId.RemoveAndCopyValue(RespId, NewTurn);
			}
			if (NewTurn.IsValid())
			{
				if (bHasError || !ResultObj.IsValid())
				{
					{
						FScopeLock Lock(&StateMutex);
						SessionsByRequestId.Remove(NewTurn->RequestId);
					}
					DispatchTurnCompletionOnGameThread(NewTurn.ToSharedRef(), false, FString::Printf(TEXT("agy acp session/new failed: %s"), *ErrorMsg));
					return;
				}

				UpdateCatalogFromResultObject(ResultObj);
				RefreshAuthenticatedAccountFromLog();
				bIsWarmupReady.store(true, std::memory_order_release);
				SetStatusText(TEXT("常驻 ACP 就绪 (~22ms/新会话)"));

				FString SessionId;
				ResultObj->TryGetStringField(TEXT("sessionId"), SessionId);
				if (SessionId.IsEmpty())
				{
					{
						FScopeLock Lock(&StateMutex);
						SessionsByRequestId.Remove(NewTurn->RequestId);
					}
					DispatchTurnCompletionOnGameThread(NewTurn.ToSharedRef(), false, TEXT("agy acp session/new returned empty sessionId."));
					return;
				}

				NewTurn->SessionId = SessionId;
				if (EphemeralTracker.IsValid() && UEGA_AgyCliBackendModule::IsValidConversationUuid(SessionId))
				{
					EphemeralTracker->RecordObserved(SessionId);
				}

				if (NewTurn->CancelToken->load(std::memory_order_acquire))
				{
					{
						FScopeLock Lock(&StateMutex);
						SessionsByRequestId.Remove(NewTurn->RequestId);
					}
					SendSessionCloseAndScheduleCleanup(StdinWritePipe, SessionId);
					return;
				}

				TArray<FEGA_AgyCliModelOption> ModelsSnapshot;
				{
					FScopeLock Lock(&StateMutex);
					ModelsSnapshot = CachedAvailableModels;
					SessionsById.Add(SessionId, NewTurn);
				}

				// Apply player-selected model & thought_level for THIS isolated session
				const FString ResolvedModelId = UEGA_AgyCliBackendModule::ResolveAcpBaseModelId(NewTurn->DesiredModelId, ModelsSnapshot);
				if (!ResolvedModelId.IsEmpty())
				{
					TSharedRef<FJsonObject> SetModelReq = MakeShared<FJsonObject>();
					SetModelReq->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
					SetModelReq->SetNumberField(TEXT("id"), static_cast<double>(NextRpcId++));
					SetModelReq->SetStringField(TEXT("method"), TEXT("session/set_config_option"));
					TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
					Params->SetStringField(TEXT("sessionId"), SessionId);
					Params->SetStringField(TEXT("configId"), TEXT("model"));
					Params->SetStringField(TEXT("value"), ResolvedModelId);
					SetModelReq->SetObjectField(TEXT("params"), Params);
					WriteJsonRpcLine(StdinWritePipe, SetModelReq);
				}

				const FString NormalizedEffort = NormalizeAcpEffortValue(NewTurn->DesiredEffortLevel);
				if (!NormalizedEffort.IsEmpty())
				{
					TSharedRef<FJsonObject> SetEffortReq = MakeShared<FJsonObject>();
					SetEffortReq->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
					SetEffortReq->SetNumberField(TEXT("id"), static_cast<double>(NextRpcId++));
					SetEffortReq->SetStringField(TEXT("method"), TEXT("session/set_config_option"));
					TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
					Params->SetStringField(TEXT("sessionId"), SessionId);
					Params->SetStringField(TEXT("configId"), TEXT("thought_level"));
					Params->SetStringField(TEXT("value"), NormalizedEffort);
					SetEffortReq->SetObjectField(TEXT("params"), Params);
					WriteJsonRpcLine(StdinWritePipe, SetEffortReq);
				}

				// Dispatch session/prompt with combined EGA prompt (preserving --app-data-dir=antigravity-ega-ephemeral isolation)
				const FString CombinedPrompt = AssembleCombinedCliPrompt(
					NewTurn->ChatRequest,
					/*bSchemaEnforcedViaFlag=*/false,
					/*bSpilledToTempFile=*/false);
				{
					FEGA_PromptWireMetadata WireMeta;
					WireMeta.BackendName = TEXT("AgyCli (Persistent ACP)");
					WireMeta.ModelName = !ResolvedModelId.IsEmpty() ? ResolvedModelId : NewTurn->DesiredModelId;
					{
						FScopeLock AccountLock(&StateMutex);
						WireMeta.AccountLabel = CachedAuthenticatedAccountEmail;
					}
					WireMeta.IsolatedAcpSessionId = SessionId;
					WireMeta.IsolationDirName = IsolatedAppDataDirName.IsEmpty() ? TEXT("antigravity-ega-ephemeral") : IsolatedAppDataDirName;
					WireMeta.bSessionIsolated = true;
					WireMeta.ExactWirePrompt = CombinedPrompt;
					FEGA_PromptInspectorRecorder::Get().StashWireMetadataForRequest(NewTurn->RequestId, WireMeta);
				}
				const int64 PromptRpcId = NextRpcId++;
				NewTurn->PromptRpcId = PromptRpcId;
				{
					FScopeLock Lock(&StateMutex);
					SessionsByPromptRpcId.Add(PromptRpcId, NewTurn);
				}

				TSharedRef<FJsonObject> PromptReq = MakeShared<FJsonObject>();
				PromptReq->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
				PromptReq->SetNumberField(TEXT("id"), static_cast<double>(PromptRpcId));
				PromptReq->SetStringField(TEXT("method"), TEXT("session/prompt"));
				TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
				Params->SetStringField(TEXT("sessionId"), SessionId);
				TSharedRef<FJsonObject> TextPart = MakeShared<FJsonObject>();
				TextPart->SetStringField(TEXT("type"), TEXT("text"));
				TextPart->SetStringField(TEXT("text"), CombinedPrompt);
				TArray<TSharedPtr<FJsonValue>> PromptParts;
				PromptParts.Add(MakeShared<FJsonValueObject>(TextPart));
				Params->SetArrayField(TEXT("prompt"), PromptParts);
				PromptReq->SetObjectField(TEXT("params"), Params);

				if (!WriteJsonRpcLine(StdinWritePipe, PromptReq))
				{
					{
						FScopeLock Lock(&StateMutex);
						SessionsByPromptRpcId.Remove(PromptRpcId);
						SessionsById.Remove(SessionId);
						SessionsByRequestId.Remove(NewTurn->RequestId);
					}
					DispatchTurnCompletionOnGameThread(NewTurn.ToSharedRef(), false, TEXT("Failed writing session/prompt to persistent agy acp server."));
				}
				return;
			}

			// 3e) Turn session/prompt response
			TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe> FinishedTurn;
			{
				FScopeLock Lock(&StateMutex);
				SessionsByPromptRpcId.RemoveAndCopyValue(RespId, FinishedTurn);
				if (FinishedTurn.IsValid())
				{
					SessionsById.Remove(FinishedTurn->SessionId);
					SessionsByRequestId.Remove(FinishedTurn->RequestId);
				}
			}
			if (FinishedTurn.IsValid())
			{
				if (FinishedTurn->bInsideThinkingTag)
				{
					FinishedTurn->bInsideThinkingTag = false;
					FinishedTurn->AccumulatedOutput += TEXT("</think>");
					EmitTurnStringDelta(FinishedTurn.ToSharedRef(), TEXT("</think>"));
				}

				const FString ClosedSessionId = FinishedTurn->SessionId;
				SendSessionCloseAndScheduleCleanup(StdinWritePipe, ClosedSessionId);

				if (bHasError)
				{
					DispatchTurnCompletionOnGameThread(FinishedTurn.ToSharedRef(), false, FString::Printf(TEXT("agy acp session/prompt error: %s"), *ErrorMsg));
					return;
				}

				const FString FinalText = StripMarkdownJsonCodeFences(FinishedTurn->AccumulatedOutput);
				if (FinalText.TrimStartAndEnd().IsEmpty())
				{
					DispatchTurnCompletionOnGameThread(FinishedTurn.ToSharedRef(), false, TEXT("agy acp session/prompt returned empty structured response."));
					return;
				}
				DispatchTurnCompletionOnGameThread(FinishedTurn.ToSharedRef(), true, FinalText);
			}
		}

		void FailAllOutstandingTurns(const FString& Reason)
		{
			TArray<TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>> AllTurns;
			TArray<TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>> AllPings;
			{
				FScopeLock Lock(&StateMutex);
				for (const TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>& QueuedTurn : PendingQueue)
				{
					if (QueuedTurn.IsValid()) AllTurns.AddUnique(QueuedTurn);
				}
				for (const TPair<FGuid, TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>>& Kvp : SessionsByRequestId)
				{
					if (Kvp.Value.IsValid()) AllTurns.AddUnique(Kvp.Value);
				}
				AllPings.Append(PendingPings);
				for (const TPair<int64, TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>>& Kvp : PingsByNewRpcId)
				{
					if (Kvp.Value.IsValid()) AllPings.Add(Kvp.Value);
				}
				PendingQueue.Reset();
				PendingPings.Reset();
				PingsByNewRpcId.Reset();
				SessionsByNewRpcId.Reset();
				SessionsByPromptRpcId.Reset();
				SessionsById.Reset();
				SessionsByRequestId.Reset();
			}
			for (const TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>& Turn : AllTurns)
			{
				if (Turn.IsValid()) DispatchTurnCompletionOnGameThread(Turn.ToSharedRef(), false, Reason);
			}
			for (const TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>& Ping : AllPings)
			{
				if (!Ping.IsValid()) continue;
				FEGA_AgyCliPingResult FailedPing;
				FailedPing.bSuccess = false;
				FailedPing.bExecutableFound = !ResolvedExecutablePath.IsEmpty();
				FailedPing.bPersistentAcpReady = false;
				FailedPing.LatencyMs = FMath::Max(0.0, (FPlatformTime::Seconds() - Ping->StartTimeSeconds) * 1000.0);
				FailedPing.ResolvedExecutablePath = ResolvedExecutablePath;
				FailedPing.StatusDetail = Reason;
				DispatchPingCompletionOnGameThread(Ping.ToSharedRef(), MoveTemp(FailedPing));
			}
		}

		void RunAcpEventLoop()
		{
			SetStatusText(TEXT("正在启动常驻 agy acp 服务..."));

#if WITH_DEV_AUTOMATION_TESTS
			ResolvedIsolatedAppDataDir = UEGA_AgyCliBackendModule::ResolveIsolatedAcpAppDataDirectory(
				IsolatedAppDataDirName, TestAppDataDirOverride);
#else
			ResolvedIsolatedAppDataDir = UEGA_AgyCliBackendModule::ResolveIsolatedAcpAppDataDirectory(
				IsolatedAppDataDirName);
#endif

			FString ScratchDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("EGA/AgyScratchWorkspace"));
			if (!IFileManager::Get().MakeDirectory(*ScratchDir, true))
			{
				ScratchDir = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("EGA_AgyScratch"));
				IFileManager::Get().MakeDirectory(*ScratchDir, true);
			}

			FString AcpParams = UEGA_AgyCliBackendModule::BuildSanctionedAcpServerParams(IsolatedAppDataDirName);
#if WITH_DEV_AUTOMATION_TESTS
			if (!TestLeadingArgsPrefix.TrimStartAndEnd().IsEmpty())
			{
				AcpParams = FString::Printf(TEXT("%s %s"), *TestLeadingArgsPrefix.TrimStartAndEnd(), *AcpParams);
			}
#endif

			void* LocalStdoutReadPipe = nullptr;
			void* ChildStdoutWritePipe = nullptr;
			if (!FPlatformProcess::CreatePipe(LocalStdoutReadPipe, ChildStdoutWritePipe, false))
			{
				SetStatusText(TEXT("创建 ACP stdout 管道失败"));
				FailAllOutstandingTurns(TEXT("Failed creating stdout pipe for persistent agy acp server."));
				return;
			}

			void* LocalStderrReadPipe = nullptr;
			void* ChildStderrWritePipe = nullptr;
			if (!FPlatformProcess::CreatePipe(LocalStderrReadPipe, ChildStderrWritePipe, false))
			{
				FPlatformProcess::ClosePipe(LocalStdoutReadPipe, ChildStdoutWritePipe);
				SetStatusText(TEXT("创建 ACP stderr 管道失败"));
				FailAllOutstandingTurns(TEXT("Failed creating stderr pipe for persistent agy acp server."));
				return;
			}

			void* ChildStdinReadPipe = nullptr;
			void* LocalStdinWritePipe = nullptr;
			if (!FPlatformProcess::CreatePipe(ChildStdinReadPipe, LocalStdinWritePipe, true))
			{
				FPlatformProcess::ClosePipe(LocalStdoutReadPipe, ChildStdoutWritePipe);
				FPlatformProcess::ClosePipe(LocalStderrReadPipe, ChildStderrWritePipe);
				SetStatusText(TEXT("创建 ACP stdin 管道失败"));
				FailAllOutstandingTurns(TEXT("Failed creating stdin pipe for persistent agy acp server."));
				return;
			}

			ON_SCOPE_EXIT
			{
				bool bTerminated = false;
				{
					FScopeLock Lock(&ProcessMutex);
					if (PersistentProcHandle.IsValid() && FPlatformProcess::IsProcRunning(PersistentProcHandle))
					{
						FPlatformProcess::TerminateProc(PersistentProcHandle, /*bKillTree=*/true);
						bTerminated = true;
					}
				}
				if (bTerminated)
				{
					for (int32 WaitIdx = 0; WaitIdx < 25; ++WaitIdx)
					{
						bool bStillRunning = false;
						{
							FScopeLock Lock(&ProcessMutex);
							bStillRunning = PersistentProcHandle.IsValid() && FPlatformProcess::IsProcRunning(PersistentProcHandle);
						}
						if (!bStillRunning) break;
						FPlatformProcess::SleepNoStats(0.01f);
					}
				}
				if (LocalStdoutReadPipe || ChildStdoutWritePipe) FPlatformProcess::ClosePipe(LocalStdoutReadPipe, ChildStdoutWritePipe);
				if (LocalStderrReadPipe || ChildStderrWritePipe) FPlatformProcess::ClosePipe(LocalStderrReadPipe, ChildStderrWritePipe);
				if (ChildStdinReadPipe || LocalStdinWritePipe) FPlatformProcess::ClosePipe(ChildStdinReadPipe, LocalStdinWritePipe);
				{
					FScopeLock Lock(&ProcessMutex);
					if (PersistentProcHandle.IsValid()) FPlatformProcess::CloseProc(PersistentProcHandle);
				}

				// Sweep any pending closed sessions after process tree exit so zero SQLite lock remains
				for (const TPair<int64, FString>& Kvp : PendingDiskCleanupByCloseRpcId)
				{
					CleanupClosedSessionArtifacts(Kvp.Value);
				}
				PendingDiskCleanupByCloseRpcId.Reset();
			};

			uint32 ChildPid = 0;
			bool bLaunchOk = false;
			{
				FScopeLock Lock(&ProcessMutex);
				if (bStopRequested.load(std::memory_order_acquire)) return;

#if WITH_DEV_AUTOMATION_TESTS
				if (TestLeadingArgsPrefix.TrimStartAndEnd().IsEmpty())
				{
					UEGA_AgyCliBackendModule::EnsureWindowsSystemProxyInheritedForChildProcess();
				}
#else
				UEGA_AgyCliBackendModule::EnsureWindowsSystemProxyInheritedForChildProcess();
#endif

				PersistentProcHandle = FPlatformProcess::CreateProc(
					*ResolvedExecutablePath,
					*AcpParams,
					false,
					true,
					true,
					&ChildPid,
					-1,
					*ScratchDir,
					ChildStdoutWritePipe,
					ChildStdinReadPipe,
					ChildStderrWritePipe);
				bLaunchOk = PersistentProcHandle.IsValid();
				if (bLaunchOk) SpawnedChildPid = ChildPid;
			}

			// Immediately close child-side pipe ends in parent
			FPlatformProcess::ClosePipe(ChildStdinReadPipe, nullptr);
			ChildStdinReadPipe = nullptr;
			FPlatformProcess::ClosePipe(nullptr, ChildStdoutWritePipe);
			ChildStdoutWritePipe = nullptr;
			FPlatformProcess::ClosePipe(nullptr, ChildStderrWritePipe);
			ChildStderrWritePipe = nullptr;

			if (!bLaunchOk)
			{
				SetStatusText(TEXT("启动常驻 agy acp 进程失败"));
				FailAllOutstandingTurns(FString::Printf(TEXT("Failed to launch persistent agy acp process at '%s'."), *ResolvedExecutablePath));
				return;
			}

			// Send ACP JSON-RPC initialize request
			InitializeRpcId = NextRpcId++;
			{
				TSharedRef<FJsonObject> InitReq = MakeShared<FJsonObject>();
				InitReq->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
				InitReq->SetNumberField(TEXT("id"), static_cast<double>(InitializeRpcId));
				InitReq->SetStringField(TEXT("method"), TEXT("initialize"));
				TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
				Params->SetNumberField(TEXT("protocolVersion"), 1);
				Params->SetObjectField(TEXT("clientCapabilities"), MakeShared<FJsonObject>());
				TSharedRef<FJsonObject> ClientInfo = MakeShared<FJsonObject>();
				ClientInfo->SetStringField(TEXT("name"), TEXT("CookerEGA"));
				ClientInfo->SetStringField(TEXT("version"), TEXT("1.0"));
				Params->SetObjectField(TEXT("clientInfo"), ClientInfo);
				InitReq->SetObjectField(TEXT("params"), Params);
				if (!WriteJsonRpcLine(LocalStdinWritePipe, InitReq))
				{
					SetStatusText(TEXT("发送 ACP initialize 失败"));
					FailAllOutstandingTurns(TEXT("Failed writing ACP initialize request."));
					return;
				}
			}

			TArray<uint8> PipeChunk;
			TArray<uint8> StderrChunk;
			TArray<uint8> PendingLineBytes;

			while (!bStopRequested.load(std::memory_order_acquire) && !bFatalInitError)
			{
				bool bDidWork = false;

				// Read & dispatch stdout JSON-RPC lines
				PipeChunk.Reset();
				if (FPlatformProcess::ReadPipeToArray(LocalStdoutReadPipe, PipeChunk) && !PipeChunk.IsEmpty())
				{
					bDidWork = true;
					for (uint8 Byte : PipeChunk)
					{
						if (Byte == '\n')
						{
							HandleIncomingJsonLine(LocalStdinWritePipe, ScratchDir, DecodeUtf8SliceToFString(PendingLineBytes));
							PendingLineBytes.Reset();
						}
						else if (Byte != '\r')
						{
							PendingLineBytes.Add(Byte);
						}
					}
				}

				// Drain stderr so stderr pipe never blocks child
				StderrChunk.Reset();
				if (FPlatformProcess::ReadPipeToArray(LocalStderrReadPipe, StderrChunk) && !StderrChunk.IsEmpty())
				{
					bDidWork = true;
				}

				// Dispatch any queued turns & pings once ACP server is initialized
				if (bIsInitialized)
				{
					TArray<TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>> PingsToLaunch;
					TArray<TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>> ReadyToLaunch;
					{
						FScopeLock Lock(&StateMutex);
						if (!PendingPings.IsEmpty())
						{
							PingsToLaunch = MoveTemp(PendingPings);
							PendingPings.Reset();
						}
						if (!PendingQueue.IsEmpty())
						{
							ReadyToLaunch = MoveTemp(PendingQueue);
							PendingQueue.Reset();
						}
					}

					for (const TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>& Ping : PingsToLaunch)
					{
						if (!Ping.IsValid()) continue;
						bDidWork = true;
						const int64 PingRpcId = NextRpcId++;
						Ping->SessionNewRpcId = PingRpcId;
						{
							FScopeLock Lock(&StateMutex);
							PingsByNewRpcId.Add(PingRpcId, Ping);
						}

						TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
						Req->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
						Req->SetNumberField(TEXT("id"), static_cast<double>(PingRpcId));
						Req->SetStringField(TEXT("method"), TEXT("session/new"));
						TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
						Params->SetStringField(TEXT("cwd"), ScratchDir);
						Params->SetArrayField(TEXT("mcpServers"), TArray<TSharedPtr<FJsonValue>>());
						Req->SetObjectField(TEXT("params"), Params);
						if (!WriteJsonRpcLine(LocalStdinWritePipe, Req))
						{
							{
								FScopeLock Lock(&StateMutex);
								PingsByNewRpcId.Remove(PingRpcId);
							}
							FEGA_AgyCliPingResult FailRes;
							FailRes.bSuccess = false;
							FailRes.bExecutableFound = true;
							FailRes.ResolvedExecutablePath = ResolvedExecutablePath;
							FailRes.LatencyMs = FMath::Max(0.0, (FPlatformTime::Seconds() - Ping->StartTimeSeconds) * 1000.0);
							FailRes.StatusDetail = TEXT("写入 ACP Ping session/new 失败");
							DispatchPingCompletionOnGameThread(Ping.ToSharedRef(), MoveTemp(FailRes));
						}
					}

					for (const TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>& Turn : ReadyToLaunch)
					{
						if (!Turn.IsValid()) continue;
						if (Turn->CancelToken->load(std::memory_order_acquire))
						{
							FScopeLock Lock(&StateMutex);
							SessionsByRequestId.Remove(Turn->RequestId);
							continue;
						}

						bDidWork = true;
						const double FloorTimeoutSec = FMath::Clamp(static_cast<double>(MinTimeoutFloorSeconds), 0.5, 600.0);
						const double EffectiveTimeoutSec = (Turn->ChatRequest.TimeoutSeconds > 0.0f)
							? FMath::Max(FloorTimeoutSec, static_cast<double>(Turn->ChatRequest.TimeoutSeconds))
							: FloorTimeoutSec;
						Turn->DeadlineSeconds = FPlatformTime::Seconds() + EffectiveTimeoutSec;

						const int64 NewRpcId = NextRpcId++;
						Turn->SessionNewRpcId = NewRpcId;
						{
							FScopeLock Lock(&StateMutex);
							SessionsByNewRpcId.Add(NewRpcId, Turn);
						}

						TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
						Req->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
						Req->SetNumberField(TEXT("id"), static_cast<double>(NewRpcId));
						Req->SetStringField(TEXT("method"), TEXT("session/new"));
						TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
						Params->SetStringField(TEXT("cwd"), ScratchDir);
						Params->SetArrayField(TEXT("mcpServers"), TArray<TSharedPtr<FJsonValue>>());
						Req->SetObjectField(TEXT("params"), Params);
						if (!WriteJsonRpcLine(LocalStdinWritePipe, Req))
						{
							{
								FScopeLock Lock(&StateMutex);
								SessionsByNewRpcId.Remove(NewRpcId);
								SessionsByRequestId.Remove(Turn->RequestId);
							}
							DispatchTurnCompletionOnGameThread(Turn.ToSharedRef(), false, TEXT("Failed writing session/new to persistent agy acp server."));
						}
					}
				}

				// Enforce per-session cancellation & timeout deadlines (including pending/in-flight pings)
				const double NowSec = FPlatformTime::Seconds();
				TArray<TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>> CancelledTurns;
				TArray<TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>> TimedOutTurns;
				TArray<TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>> TimedOutPings;
				{
					FScopeLock Lock(&StateMutex);
					for (int32 PingIdx = PendingPings.Num() - 1; PingIdx >= 0; --PingIdx)
					{
						const TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>& Ping = PendingPings[PingIdx];
						if (!Ping.IsValid())
						{
							PendingPings.RemoveAtSwap(PingIdx);
							continue;
						}
						if (Ping->DeadlineSeconds > 0.0 && NowSec > Ping->DeadlineSeconds)
						{
							TimedOutPings.Add(Ping);
							PendingPings.RemoveAtSwap(PingIdx);
						}
					}
					for (auto It = PingsByNewRpcId.CreateIterator(); It; ++It)
					{
						const TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>& Ping = It.Value();
						if (!Ping.IsValid())
						{
							It.RemoveCurrent();
							continue;
						}
						if (Ping->DeadlineSeconds > 0.0 && NowSec > Ping->DeadlineSeconds)
						{
							TimedOutPings.Add(Ping);
							It.RemoveCurrent();
						}
					}
					for (auto It = SessionsByRequestId.CreateIterator(); It; ++It)
					{
						const TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>& Turn = It.Value();
						if (!Turn.IsValid())
						{
							It.RemoveCurrent();
							continue;
						}
						if (Turn->CancelToken->load(std::memory_order_acquire))
						{
							CancelledTurns.Add(Turn);
							if (Turn->SessionNewRpcId != 0) SessionsByNewRpcId.Remove(Turn->SessionNewRpcId);
							if (Turn->PromptRpcId != 0) SessionsByPromptRpcId.Remove(Turn->PromptRpcId);
							if (!Turn->SessionId.IsEmpty()) SessionsById.Remove(Turn->SessionId);
							It.RemoveCurrent();
						}
						else if (Turn->DeadlineSeconds > 0.0 && NowSec > Turn->DeadlineSeconds)
						{
							TimedOutTurns.Add(Turn);
							if (Turn->SessionNewRpcId != 0) SessionsByNewRpcId.Remove(Turn->SessionNewRpcId);
							if (Turn->PromptRpcId != 0) SessionsByPromptRpcId.Remove(Turn->PromptRpcId);
							if (!Turn->SessionId.IsEmpty()) SessionsById.Remove(Turn->SessionId);
							It.RemoveCurrent();
						}
					}
				}

				for (const TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>& Turn : CancelledTurns)
				{
					if (!Turn->SessionId.IsEmpty())
					{
						SendSessionCancel(LocalStdinWritePipe, Turn->SessionId);
						SendSessionCloseAndScheduleCleanup(LocalStdinWritePipe, Turn->SessionId);
					}
				}
				for (const TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>& Turn : TimedOutTurns)
				{
					if (!Turn->SessionId.IsEmpty())
					{
						SendSessionCancel(LocalStdinWritePipe, Turn->SessionId);
						SendSessionCloseAndScheduleCleanup(LocalStdinWritePipe, Turn->SessionId);
					}
					DispatchTurnCompletionOnGameThread(
						Turn.ToSharedRef(),
						false,
						TEXT("Persistent agy acp session timed out waiting for completion. Hint: verify network/proxy connectivity (HTTP_PROXY/HTTPS_PROXY or Windows System Proxy) and local agy login status."));
				}
				for (const TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>& Ping : TimedOutPings)
				{
					if (!Ping.IsValid()) continue;
					FEGA_AgyCliPingResult TimeoutRes;
					TimeoutRes.bSuccess = false;
					TimeoutRes.bExecutableFound = true;
					TimeoutRes.bPersistentAcpReady = IsReady();
					TimeoutRes.LatencyMs = FMath::Max(0.0, (NowSec - Ping->StartTimeSeconds) * 1000.0);
					TimeoutRes.ResolvedExecutablePath = ResolvedExecutablePath;
					TimeoutRes.StatusDetail = TEXT("常驻 agy acp Ping 超时，请检查网络/系统代理连通性（HTTP_PROXY/HTTPS_PROXY 或 Windows 系统代理）以及本机 agy 登录状态后重试");
					DispatchPingCompletionOnGameThread(Ping.ToSharedRef(), MoveTemp(TimeoutRes));
				}

				// Check if persistent process exited unexpectedly
				bool bProcRunning = false;
				{
					FScopeLock Lock(&ProcessMutex);
					bProcRunning = PersistentProcHandle.IsValid() && FPlatformProcess::IsProcRunning(PersistentProcHandle);
				}
				if (!bProcRunning)
				{
					// Drain final stdout lines before exiting
					PipeChunk.Reset();
					while (FPlatformProcess::ReadPipeToArray(LocalStdoutReadPipe, PipeChunk) && !PipeChunk.IsEmpty())
					{
						for (uint8 Byte : PipeChunk)
						{
							if (Byte == '\n')
							{
								HandleIncomingJsonLine(LocalStdinWritePipe, ScratchDir, DecodeUtf8SliceToFString(PendingLineBytes));
								PendingLineBytes.Reset();
							}
							else if (Byte != '\r')
							{
								PendingLineBytes.Add(Byte);
							}
						}
						PipeChunk.Reset();
					}
					if (!PendingLineBytes.IsEmpty())
					{
						HandleIncomingJsonLine(LocalStdinWritePipe, ScratchDir, DecodeUtf8SliceToFString(PendingLineBytes));
						PendingLineBytes.Reset();
					}
					SetStatusText(TEXT("常驻 ACP 进程已退出（下次请求将自动重连）"));
					break;
				}

				if (!bDidWork) FPlatformProcess::SleepNoStats(0.005f);
			}

			FString ExitReason;
			if (bStopRequested.load(std::memory_order_acquire))
			{
				ExitReason = TEXT("Persistent agy acp server stopped.");
			}
			else if (bFatalInitError)
			{
				FScopeLock Lock(&StateMutex);
				ExitReason = !LastStatusText.IsEmpty()
					? FString::Printf(TEXT("Persistent agy acp server init failed: %s"), *LastStatusText)
					: TEXT("Persistent agy acp server init failed unexpectedly.");
			}
			else
			{
				int32 ExitCode = 0;
				bool bGotExitCode = false;
				{
					FScopeLock Lock(&ProcessMutex);
					if (PersistentProcHandle.IsValid())
					{
						bGotExitCode = FPlatformProcess::GetProcReturnCode(PersistentProcHandle, &ExitCode);
					}
				}
				ExitReason = bGotExitCode
					? FString::Printf(TEXT("Persistent agy acp server exited unexpectedly (exit code %d)."), ExitCode)
					: TEXT("Persistent agy acp server exited unexpectedly.");
			}
			FailAllOutstandingTurns(ExitReason);
		}

	private:
		mutable FCriticalSection StateMutex;
		FCriticalSection WriteMutex;
		FCriticalSection ProcessMutex;

		FProcHandle PersistentProcHandle;
		FString ResolvedIsolatedAppDataDir;
		uint32 SpawnedChildPid = 0;

		int64 NextRpcId = 1;
		int64 InitializeRpcId = 0;
		int64 WarmupSessionNewRpcId = 0;
		bool bIsInitialized = false;
		bool bFatalInitError = false;

		std::atomic<bool> bStopRequested{ false };
		std::atomic<bool> bExited{ false };
		std::atomic<bool> bIsWarmupReady{ false };
		std::atomic<int32> TotalCompletedTurns{ 0 };
		std::atomic<int32> DeniedToolPermissionCount{ 0 };

		TArray<TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>> PendingQueue;
		TArray<TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>> PendingPings;
		TMap<int64, TSharedPtr<FAcpPingRequest, ESPMode::ThreadSafe>> PingsByNewRpcId;
		TMap<int64, TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>> SessionsByNewRpcId;
		TMap<int64, TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>> SessionsByPromptRpcId;
		TMap<FString, TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>> SessionsById;
		TMap<FGuid, TSharedPtr<FAcpTurnSession, ESPMode::ThreadSafe>> SessionsByRequestId;
		TMap<int64, FString> PendingDiskCleanupByCloseRpcId;

		TArray<FEGA_AgyCliModelOption> CachedAvailableModels;
		TArray<FString> CachedAvailableEffortLevels = { TEXT("low"), TEXT("medium"), TEXT("high"), TEXT("xhigh") };
		FString CachedAuthenticatedAccountEmail;
		FString CachedAuthenticatedTierName;
		FString LastStatusText = TEXT("未启动");
	};
}

UEGA_AgyCliBackendModule::UEGA_AgyCliBackendModule()
	: EphemeralTracker(MakeShared<EGA_AgyCliInternal::FEGA_EphemeralConversationTracker, ESPMode::ThreadSafe>())
{
}

UEGA_AgyCliBackendModule::~UEGA_AgyCliBackendModule()
{
	ShutdownAndJoinAllWorkers();
}

void UEGA_AgyCliBackendModule::BeginDestroy()
{
	ShutdownAndJoinAllWorkers();
	Super::BeginDestroy();
}

FString UEGA_AgyCliBackendModule::BuildSanctionedAcpServerParams(const FString& InIsolatedAppDataDirName)
{
	const FString CleanDirName = EGA_AgyCliInternal::SanitizeAppDataSubdirName(InIsolatedAppDataDirName);
	return FString::Printf(
		TEXT("acp --stdio --include-default-customizations=false --app-data-dir=%s"),
		*QuoteWin32CommandLineArg(CleanDirName));
}

bool UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(
	const FString& RawProxyServer,
	FString& OutHttpProxy,
	FString& OutHttpsProxy)
{
	OutHttpProxy.Reset();
	OutHttpsProxy.Reset();

	const FString Trimmed = RawProxyServer.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	auto NormalizeSingleProxyEntry = [](const FString& InEntry, const TCHAR* DefaultScheme) -> FString
	{
		const FString Clean = InEntry.TrimStartAndEnd();
		if (Clean.IsEmpty()) return FString();

		for (int32 Idx = 0; Idx < Clean.Len(); ++Idx)
		{
			const TCHAR Ch = Clean[Idx];
			if (Ch <= 0x20 || Ch == TEXT(';') || Ch == TEXT('=')) return FString();
		}

		FString Scheme;
		FString Authority;
		if (Clean.Split(TEXT("://"), &Scheme, &Authority))
		{
			Scheme = Scheme.ToLower();
			if (Scheme == TEXT("socks")) Scheme = TEXT("socks5");
			const bool bAllowedScheme = (Scheme == TEXT("http") || Scheme == TEXT("https")
				|| Scheme == TEXT("socks5") || Scheme == TEXT("socks5h") || Scheme == TEXT("socks4"));
			if (!bAllowedScheme || Authority.IsEmpty()) return FString();
		}
		else
		{
			Scheme = DefaultScheme;
			Authority = Clean;
		}

		// Strip any trailing slash on authority (e.g. "http://127.0.0.1:7897/")
		while (Authority.EndsWith(TEXT("/"))) Authority.LeftChopInline(1, EAllowShrinking::No);
		if (Authority.IsEmpty()) return FString();

		// Validate host[:port] (supporting IPv6 bracketed "[::1]:7897" and optional userinfo@host:port)
		FString HostPort = Authority;
		int32 AtIdx = INDEX_NONE;
		if (HostPort.FindLastChar(TEXT('@'), AtIdx)) HostPort = HostPort.Mid(AtIdx + 1);
		if (HostPort.IsEmpty() || HostPort.StartsWith(TEXT(":"))) return FString();

		if (HostPort.StartsWith(TEXT("[")))
		{
			int32 CloseBracketIdx = INDEX_NONE;
			if (!HostPort.FindChar(TEXT(']'), CloseBracketIdx) || CloseBracketIdx <= 1) return FString();
			const FString Remainder = HostPort.Mid(CloseBracketIdx + 1);
			if (!Remainder.IsEmpty())
			{
				if (!Remainder.StartsWith(TEXT(":"))) return FString();
				const FString PortStr = Remainder.Mid(1);
				if (PortStr.IsEmpty() || !PortStr.IsNumeric()) return FString();
				const int32 PortNum = FCString::Atoi(*PortStr);
				if (PortNum < 1 || PortNum > 65535) return FString();
			}
		}
		else
		{
			int32 ColonIdx = INDEX_NONE;
			if (!HostPort.FindLastChar(TEXT(':'), ColonIdx)) return FString();
			const FString HostPart = HostPort.Left(ColonIdx);
			const FString PortStr = HostPort.Mid(ColonIdx + 1);
			if (HostPart.IsEmpty() || PortStr.IsEmpty() || !PortStr.IsNumeric()) return FString();
			const int32 PortNum = FCString::Atoi(*PortStr);
			if (PortNum < 1 || PortNum > 65535) return FString();
		}

		return FString::Printf(TEXT("%s://%s"), *Scheme, *Authority);
	};

	if (Trimmed.Contains(TEXT("=")))
	{
		TArray<FString> Entries;
		Trimmed.ParseIntoArray(Entries, TEXT(";"), true);

		FString ParsedHttp;
		FString ParsedHttps;
		FString ParsedSocks;

		for (const FString& RawEntry : Entries)
		{
			FString Key;
			FString Value;
			if (!RawEntry.Split(TEXT("="), &Key, &Value)) continue;
			Key = Key.TrimStartAndEnd().ToLower();
			Value = Value.TrimStartAndEnd();
			if (Key == TEXT("http"))
			{
				const FString Norm = NormalizeSingleProxyEntry(Value, TEXT("http"));
				if (!Norm.IsEmpty()) ParsedHttp = Norm;
			}
			else if (Key == TEXT("https"))
			{
				const FString Norm = NormalizeSingleProxyEntry(Value, TEXT("http"));
				if (!Norm.IsEmpty()) ParsedHttps = Norm;
			}
			else if (Key == TEXT("socks") || Key == TEXT("socks5") || Key == TEXT("socks5h"))
			{
				const FString Norm = NormalizeSingleProxyEntry(Value, TEXT("socks5"));
				if (!Norm.IsEmpty()) ParsedSocks = Norm;
			}
		}

		OutHttpProxy = !ParsedHttp.IsEmpty() ? ParsedHttp : ParsedSocks;
		OutHttpsProxy = !ParsedHttps.IsEmpty() ? ParsedHttps : ParsedSocks;
		return !OutHttpProxy.IsEmpty() || !OutHttpsProxy.IsEmpty();
	}

	const FString UnifiedProxy = NormalizeSingleProxyEntry(Trimmed, TEXT("http"));
	if (UnifiedProxy.IsEmpty()) return false;

	OutHttpProxy = UnifiedProxy;
	OutHttpsProxy = UnifiedProxy;
	return true;
}

bool UEGA_AgyCliBackendModule::EnsureWindowsSystemProxyInheritedForChildProcess()
{
#if PLATFORM_WINDOWS
	static FCriticalSection ProxyEnvMutex;
	FScopeLock Lock(&ProxyEnvMutex);

	const bool bHasHttpProxy = !FPlatformMisc::GetEnvironmentVariable(TEXT("HTTP_PROXY")).TrimStartAndEnd().IsEmpty()
		|| !FPlatformMisc::GetEnvironmentVariable(TEXT("http_proxy")).TrimStartAndEnd().IsEmpty();
	const bool bHasHttpsProxy = !FPlatformMisc::GetEnvironmentVariable(TEXT("HTTPS_PROXY")).TrimStartAndEnd().IsEmpty()
		|| !FPlatformMisc::GetEnvironmentVariable(TEXT("https_proxy")).TrimStartAndEnd().IsEmpty();
	if (bHasHttpProxy && bHasHttpsProxy) return false;

	static const WCHAR* InternetSettingsKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings";
	DWORD ProxyEnable = 0;
	DWORD ProxyEnableSize = sizeof(ProxyEnable);
	const LSTATUS EnableStatus = RegGetValueW(
		HKEY_CURRENT_USER,
		InternetSettingsKey,
		L"ProxyEnable",
		RRF_RT_REG_DWORD,
		nullptr,
		&ProxyEnable,
		&ProxyEnableSize);
	if (EnableStatus != ERROR_SUCCESS || ProxyEnable == 0) return false;

	WCHAR ProxyServerBuf[1024] = {};
	DWORD ProxyServerSize = sizeof(ProxyServerBuf);
	const LSTATUS ServerStatus = RegGetValueW(
		HKEY_CURRENT_USER,
		InternetSettingsKey,
		L"ProxyServer",
		RRF_RT_REG_SZ,
		nullptr,
		ProxyServerBuf,
		&ProxyServerSize);
	if (ServerStatus != ERROR_SUCCESS) return false;

	FString HttpProxy;
	FString HttpsProxy;
	if (!ParseWindowsProxyServerString(FString(ProxyServerBuf), HttpProxy, HttpsProxy)) return false;

	bool bAppliedAny = false;
	if (!bHasHttpProxy && !HttpProxy.IsEmpty())
	{
		FPlatformMisc::SetEnvironmentVar(TEXT("HTTP_PROXY"), *HttpProxy);
		bAppliedAny = true;
	}
	if (!bHasHttpsProxy && !HttpsProxy.IsEmpty())
	{
		FPlatformMisc::SetEnvironmentVar(TEXT("HTTPS_PROXY"), *HttpsProxy);
		bAppliedAny = true;
	}

	if (bAppliedAny)
	{
		const bool bHasNoProxy = !FPlatformMisc::GetEnvironmentVariable(TEXT("NO_PROXY")).TrimStartAndEnd().IsEmpty()
			|| !FPlatformMisc::GetEnvironmentVariable(TEXT("no_proxy")).TrimStartAndEnd().IsEmpty();
		if (!bHasNoProxy)
		{
			FPlatformMisc::SetEnvironmentVar(TEXT("NO_PROXY"), TEXT("127.0.0.1,localhost"));
		}
		UE_LOG(LogTemp, Display,
			TEXT("[EGA][AgyCLI] Inherited Windows system proxy for agy.exe child process (HTTP_PROXY='%s', HTTPS_PROXY='%s', NO_PROXY='%s')."),
			*FPlatformMisc::GetEnvironmentVariable(TEXT("HTTP_PROXY")),
			*FPlatformMisc::GetEnvironmentVariable(TEXT("HTTPS_PROXY")),
			*FPlatformMisc::GetEnvironmentVariable(TEXT("NO_PROXY")));
	}
	return bAppliedAny;
#else
	return false;
#endif
}

FString UEGA_AgyCliBackendModule::ResolveAcpBaseModelId(
	const FString& RequestedModelId,
	const TArray<FEGA_AgyCliModelOption>& AvailableModels)
{
	const FString Clean = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(RequestedModelId);
	if (Clean.IsEmpty()) return FString();

	if (AvailableModels.IsEmpty()) return Clean;

	for (const FEGA_AgyCliModelOption& Opt : AvailableModels)
	{
		if (Opt.ModelId.Equals(Clean, ESearchCase::IgnoreCase)) return Opt.ModelId;
	}

	// If player entered a --print style effort-suffixed ID (e.g. "gemini-3.8-flash-low"), strip suffix if base family exists.
	static const TCHAR* EffortSuffixes[] = { TEXT("-xhigh"), TEXT("-medium"), TEXT("-high"), TEXT("-low"), TEXT("-max") };
	for (const TCHAR* Suffix : EffortSuffixes)
	{
		if (Clean.EndsWith(Suffix, ESearchCase::IgnoreCase))
		{
			const FString Stripped = Clean.LeftChop(FCString::Strlen(Suffix));
			for (const FEGA_AgyCliModelOption& Opt : AvailableModels)
			{
				if (Opt.ModelId.Equals(Stripped, ESearchCase::IgnoreCase)) return Opt.ModelId;
			}
		}
	}

	return Clean;
}

FString UEGA_AgyCliBackendModule::ResolveIsolatedAcpAppDataDirectory(
	const FString& InIsolatedAppDataDirName,
	const FString& OptionalOverrideDir)
{
	const FString Override = OptionalOverrideDir.TrimStartAndEnd();
	if (!Override.IsEmpty())
	{
		FString Norm = Override;
		FPaths::NormalizeDirectoryName(Norm);
		return FPaths::ConvertRelativePathToFull(Norm);
	}

	FString UserHome = FPlatformMisc::GetEnvironmentVariable(TEXT("USERPROFILE")).TrimStartAndEnd();
	if (UserHome.IsEmpty()) UserHome = FPlatformMisc::GetEnvironmentVariable(TEXT("HOME")).TrimStartAndEnd();
	if (UserHome.IsEmpty()) return FString();

	const FString CleanDirName = EGA_AgyCliInternal::SanitizeAppDataSubdirName(InIsolatedAppDataDirName);
	FString FullPath = FPaths::Combine(UserHome, TEXT(".gemini"), CleanDirName);
	FPaths::NormalizeDirectoryName(FullPath);
	return FPaths::ConvertRelativePathToFull(FullPath);
}

void UEGA_AgyCliBackendModule::SavePlayerAgyCliPreferences(
	const FString& InModelId,
	const FString& InEffortLevel,
	bool bInUsePersistentAcp)
{
	if (!GConfig) return;
	static const TCHAR* PrefSection = TEXT("/Script/EmbodiedGameAgent.EGA_AgyCliPlayerPreferences");
	const FString CleanModel = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(InModelId);
	const FString CleanEffort = NormalizeSanctionedEffortLevel(InEffortLevel);
	GConfig->SetString(PrefSection, TEXT("SelectedModelId"), *CleanModel, GGameUserSettingsIni);
	GConfig->SetString(PrefSection, TEXT("SelectedEffortLevel"), *CleanEffort, GGameUserSettingsIni);
	GConfig->SetBool(PrefSection, TEXT("bUsePersistentAcpServer"), bInUsePersistentAcp, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

bool UEGA_AgyCliBackendModule::LoadPlayerAgyCliPreferences(
	FString& OutModelId,
	FString& OutEffortLevel,
	bool& bOutUsePersistentAcp)
{
	OutModelId.Reset();
	OutEffortLevel.Reset();
	bOutUsePersistentAcp = true;
	if (!GConfig) return false;

	static const TCHAR* PrefSection = TEXT("/Script/EmbodiedGameAgent.EGA_AgyCliPlayerPreferences");
	bool bAnyFound = false;
	if (GConfig->GetString(PrefSection, TEXT("SelectedModelId"), OutModelId, GGameUserSettingsIni))
	{
		OutModelId = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(OutModelId);
		bAnyFound = true;
	}
	if (GConfig->GetString(PrefSection, TEXT("SelectedEffortLevel"), OutEffortLevel, GGameUserSettingsIni))
	{
		OutEffortLevel = NormalizeSanctionedEffortLevel(OutEffortLevel);
		bAnyFound = true;
	}
	if (GConfig->GetBool(PrefSection, TEXT("bUsePersistentAcpServer"), bOutUsePersistentAcp, GGameUserSettingsIni))
	{
		bAnyFound = true;
	}
	return bAnyFound;
}

FEGA_AgyCliPingResult UEGA_AgyCliBackendModule::BuildOfflineScenarioSimPingResult(bool bScenarioSimReady)
{
	FEGA_AgyCliPingResult Result;
	Result.bSuccess = bScenarioSimReady;
	Result.bExecutableFound = false;
	Result.bPersistentAcpReady = false;
	Result.LatencyMs = 0.0;
	Result.DiscoveredModelCount = 0;
	Result.StatusDetail = bScenarioSimReady
		? TEXT("无 LLM 离线仿真 (ScenarioSim) 已就绪（0 ms，零外部网络与 CLI 调用）")
		: TEXT("离线 ScenarioSim 仿真模块未就绪");
	return Result;
}

FString UEGA_AgyCliBackendModule::LaunchModeToConfigString(EEGA_LLMBackendLaunchMode Mode)
{
	switch (Mode)
	{
	case EEGA_LLMBackendLaunchMode::OfflineNoLLM:	return TEXT("OfflineNoLLM");
	case EEGA_LLMBackendLaunchMode::LocalAgyCli:	return TEXT("LocalAgyCli");
	case EEGA_LLMBackendLaunchMode::RemoteColab:	return TEXT("RemoteColab");
	case EEGA_LLMBackendLaunchMode::ApiKeyOpenAI:	return TEXT("ApiKeyOpenAI");
	default:										return TEXT("OfflineNoLLM");
	}
}

bool UEGA_AgyCliBackendModule::ParseLaunchModeFromConfigString(const FString& InStr, EEGA_LLMBackendLaunchMode& OutMode)
{
	const FString Clean = InStr.TrimStartAndEnd();
	if (Clean.Equals(TEXT("OfflineNoLLM"), ESearchCase::IgnoreCase) || Clean.Equals(TEXT("NoLLM"), ESearchCase::IgnoreCase))
	{
		OutMode = EEGA_LLMBackendLaunchMode::OfflineNoLLM;
		return true;
	}
	if (Clean.Equals(TEXT("LocalAgyCli"), ESearchCase::IgnoreCase) || Clean.Equals(TEXT("AgyCli"), ESearchCase::IgnoreCase))
	{
		OutMode = EEGA_LLMBackendLaunchMode::LocalAgyCli;
		return true;
	}
	if (Clean.Equals(TEXT("RemoteColab"), ESearchCase::IgnoreCase) || Clean.Equals(TEXT("Colab"), ESearchCase::IgnoreCase))
	{
		OutMode = EEGA_LLMBackendLaunchMode::RemoteColab;
		return true;
	}
	if (Clean.Equals(TEXT("ApiKeyOpenAI"), ESearchCase::IgnoreCase) || Clean.Equals(TEXT("ApiKey"), ESearchCase::IgnoreCase))
	{
		OutMode = EEGA_LLMBackendLaunchMode::ApiKeyOpenAI;
		return true;
	}
	return false;
}

FString UEGA_AgyCliBackendModule::System1ModeToConfigString(EEGA_System1BackendMode Mode)
{
	switch (Mode)
	{
	case EEGA_System1BackendMode::AutoColabOrLocalRule:	return TEXT("AutoColabOrLocalRule");
	case EEGA_System1BackendMode::ColabRemoteHttp:		return TEXT("RemoteColabOnly");
	case EEGA_System1BackendMode::LocalHeuristicRule:	return TEXT("LocalRuleOnly");
	case EEGA_System1BackendMode::LocalNNEOnnxReserved:	return TEXT("LocalNNEOnnxReserved");
	default:											return TEXT("AutoColabOrLocalRule");
	}
}

bool UEGA_AgyCliBackendModule::ParseSystem1ModeFromConfigString(const FString& InStr, EEGA_System1BackendMode& OutMode)
{
	const FString Clean = InStr.TrimStartAndEnd();
	if (Clean.Equals(TEXT("AutoColabOrLocalRule"), ESearchCase::IgnoreCase))
	{
		OutMode = EEGA_System1BackendMode::AutoColabOrLocalRule;
		return true;
	}
	if (Clean.Equals(TEXT("RemoteColabOnly"), ESearchCase::IgnoreCase) || Clean.Equals(TEXT("ColabRemoteHttp"), ESearchCase::IgnoreCase))
	{
		OutMode = EEGA_System1BackendMode::ColabRemoteHttp;
		return true;
	}
	if (Clean.Equals(TEXT("LocalRuleOnly"), ESearchCase::IgnoreCase) || Clean.Equals(TEXT("LocalHeuristicRule"), ESearchCase::IgnoreCase))
	{
		OutMode = EEGA_System1BackendMode::LocalHeuristicRule;
		return true;
	}
	if (Clean.Equals(TEXT("LocalNNEOnnxReserved"), ESearchCase::IgnoreCase))
	{
		OutMode = EEGA_System1BackendMode::LocalNNEOnnxReserved;
		return true;
	}
	return false;
}

FEGA_PlayerLLMBackendPreferences UEGA_AgyCliBackendModule::BuildDefaultLaunchPreferencesFromConfig(const FEGA_FeatureConfig& BaseConfig)
{
	FEGA_PlayerLLMBackendPreferences Prefs;

	Prefs.AgyModelId = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(BaseConfig.CloudEndpoint.AgyCliOptionalModel);
	Prefs.AgyEffortLevel = BaseConfig.CloudEndpoint.AgyCliEffortLevel.TrimStartAndEnd().IsEmpty()
		? TEXT("low")
		: NormalizeSanctionedEffortLevel(BaseConfig.CloudEndpoint.AgyCliEffortLevel);
	Prefs.bAgyUsePersistentAcp = BaseConfig.CloudEndpoint.bUsePersistentAgyAcpServer;

	const FString TrimmedUrl = BaseConfig.CloudEndpoint.ApiBaseUrl.TrimStartAndEnd();
	const FString TrimmedModel = BaseConfig.CloudEndpoint.ModelName.TrimStartAndEnd();
	const FString TrimmedEnvVar = BaseConfig.CloudEndpoint.ApiKeyEnvVarName.TrimStartAndEnd();

	Prefs.ColabApiBaseUrl = BaseConfig.CloudEndpoint.bAllowEmptyApiKey ? TrimmedUrl : FString();
	Prefs.ColabModelName = TrimmedModel.IsEmpty() ? TEXT("Qwen/Qwen3.6-35B-A3B") : TrimmedModel;
	Prefs.bColabAllowEmptyApiKey = true;
	Prefs.bColabInjectNgrokSkipWarningHeader = BaseConfig.CloudEndpoint.bInjectNgrokSkipWarningHeader;
	Prefs.bColabUseStructuredOutputsJsonSchema = BaseConfig.CloudEndpoint.bUseStructuredOutputsJsonSchema;
	Prefs.ColabSystem1BackendMode = BaseConfig.SensoryAndAntiAbuse.System1BackendMode;
	Prefs.ColabActorTemperature = FMath::Clamp(BaseConfig.CloudEndpoint.ActorTemperature, 0.0f, 2.0f);
	Prefs.ColabMemoryTemperature = FMath::Clamp(BaseConfig.CloudEndpoint.MemoryTemperature, 0.0f, 2.0f);
	Prefs.ColabMaxCompletionTokens = FMath::Clamp(BaseConfig.CloudEndpoint.MaxCompletionTokens, 64, 16384);
	Prefs.ColabRequestTimeoutSeconds = FMath::Clamp(BaseConfig.CloudEndpoint.RequestTimeoutSeconds, 1.0f, 180.0f);

	Prefs.ApiKeyBaseUrl = !BaseConfig.CloudEndpoint.bAllowEmptyApiKey ? TrimmedUrl : FString();
	Prefs.ApiKeyModelName = (!BaseConfig.CloudEndpoint.bAllowEmptyApiKey && !TrimmedModel.IsEmpty())
		? TrimmedModel
		: TEXT("gpt-4o-mini");
	Prefs.ApiKeyEnvVarName = TrimmedEnvVar.IsEmpty() ? TEXT("EGA_LLM_API_KEY") : TrimmedEnvVar;
	Prefs.bApiKeyUseStructuredOutputsJsonSchema = BaseConfig.CloudEndpoint.bUseStructuredOutputsJsonSchema;
	Prefs.ApiKeyActorTemperature = FMath::Clamp(BaseConfig.CloudEndpoint.ActorTemperature, 0.0f, 2.0f);
	Prefs.ApiKeyMemoryTemperature = FMath::Clamp(BaseConfig.CloudEndpoint.MemoryTemperature, 0.0f, 2.0f);
	Prefs.ApiKeyMaxCompletionTokens = FMath::Clamp(BaseConfig.CloudEndpoint.MaxCompletionTokens, 64, 16384);
	Prefs.ApiKeyRequestTimeoutSeconds = FMath::Clamp(BaseConfig.CloudEndpoint.RequestTimeoutSeconds, 1.0f, 180.0f);

	if (BaseConfig.CloudEndpoint.bPreferLocalAgyCliBackend && IsSystemAgyCliInstalled())
	{
		Prefs.SelectedMode = EEGA_LLMBackendLaunchMode::LocalAgyCli;
	}
	else if (!TrimmedUrl.IsEmpty())
	{
		Prefs.SelectedMode = BaseConfig.CloudEndpoint.bAllowEmptyApiKey
			? EEGA_LLMBackendLaunchMode::RemoteColab
			: EEGA_LLMBackendLaunchMode::ApiKeyOpenAI;
	}
	else
	{
		Prefs.SelectedMode = EEGA_LLMBackendLaunchMode::OfflineNoLLM;
	}

	return Prefs;
}

FEGA_FeatureConfig UEGA_AgyCliBackendModule::BuildFeatureConfigForLaunchPreferences(
	const FEGA_FeatureConfig& BaseConfig,
	const FEGA_PlayerLLMBackendPreferences& Prefs)
{
	FEGA_FeatureConfig OutConfig = BaseConfig;
	OutConfig.CoreAndTier.bEnableEmergentAgentEngine = true;
	if (OutConfig.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree)
	{
		OutConfig.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
	}

	switch (Prefs.SelectedMode)
	{
	case EEGA_LLMBackendLaunchMode::OfflineNoLLM:
		OutConfig.CloudEndpoint.bPreferLocalAgyCliBackend = false;
		OutConfig.CloudEndpoint.ApiBaseUrl.Reset();
		OutConfig.SensoryAndAntiAbuse.System1BackendMode = EEGA_System1BackendMode::LocalHeuristicRule;
		OutConfig.SensoryAndAntiAbuse.System1EndpointUrlOverride.Reset();
		break;

	case EEGA_LLMBackendLaunchMode::LocalAgyCli:
		OutConfig.CloudEndpoint.bPreferLocalAgyCliBackend = true;
		OutConfig.CloudEndpoint.AgyCliOptionalModel = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(Prefs.AgyModelId);
		OutConfig.CloudEndpoint.AgyCliEffortLevel = NormalizeSanctionedEffortLevel(Prefs.AgyEffortLevel);
		OutConfig.CloudEndpoint.bUsePersistentAgyAcpServer = Prefs.bAgyUsePersistentAcp;
		OutConfig.CloudEndpoint.ApiBaseUrl.Reset();
		OutConfig.SensoryAndAntiAbuse.System1BackendMode = EEGA_System1BackendMode::LocalHeuristicRule;
		OutConfig.SensoryAndAntiAbuse.System1EndpointUrlOverride.Reset();
		break;

	case EEGA_LLMBackendLaunchMode::RemoteColab:
		OutConfig.CloudEndpoint.bPreferLocalAgyCliBackend = false;
		OutConfig.CloudEndpoint.ApiBaseUrl = Prefs.ColabApiBaseUrl.TrimStartAndEnd();
		OutConfig.CloudEndpoint.ModelName = Prefs.ColabModelName.TrimStartAndEnd();
		OutConfig.CloudEndpoint.bAllowEmptyApiKey = Prefs.bColabAllowEmptyApiKey;
		OutConfig.CloudEndpoint.bInjectNgrokSkipWarningHeader = Prefs.bColabInjectNgrokSkipWarningHeader;
		OutConfig.CloudEndpoint.bUseStructuredOutputsJsonSchema = Prefs.bColabUseStructuredOutputsJsonSchema;
		OutConfig.CloudEndpoint.ActorTemperature = FMath::Clamp(Prefs.ColabActorTemperature, 0.0f, 2.0f);
		OutConfig.CloudEndpoint.MemoryTemperature = FMath::Clamp(Prefs.ColabMemoryTemperature, 0.0f, 2.0f);
		OutConfig.CloudEndpoint.MaxCompletionTokens = FMath::Clamp(Prefs.ColabMaxCompletionTokens, 64, 16384);
		OutConfig.CloudEndpoint.RequestTimeoutSeconds = FMath::Clamp(Prefs.ColabRequestTimeoutSeconds, 1.0f, 180.0f);
		OutConfig.SensoryAndAntiAbuse.System1BackendMode = Prefs.ColabSystem1BackendMode;
		OutConfig.SensoryAndAntiAbuse.System1EndpointUrlOverride.Reset();
		break;

	case EEGA_LLMBackendLaunchMode::ApiKeyOpenAI:
		OutConfig.CloudEndpoint.bPreferLocalAgyCliBackend = false;
		OutConfig.CloudEndpoint.ApiBaseUrl = Prefs.ApiKeyBaseUrl.TrimStartAndEnd();
		OutConfig.CloudEndpoint.ModelName = Prefs.ApiKeyModelName.TrimStartAndEnd();
		OutConfig.CloudEndpoint.ApiKeyEnvVarName = Prefs.ApiKeyEnvVarName.TrimStartAndEnd().IsEmpty()
			? TEXT("EGA_LLM_API_KEY")
			: Prefs.ApiKeyEnvVarName.TrimStartAndEnd();
		OutConfig.CloudEndpoint.bAllowEmptyApiKey = false;
		OutConfig.CloudEndpoint.bInjectNgrokSkipWarningHeader = false;
		OutConfig.CloudEndpoint.bUseStructuredOutputsJsonSchema = Prefs.bApiKeyUseStructuredOutputsJsonSchema;
		OutConfig.CloudEndpoint.ActorTemperature = FMath::Clamp(Prefs.ApiKeyActorTemperature, 0.0f, 2.0f);
		OutConfig.CloudEndpoint.MemoryTemperature = FMath::Clamp(Prefs.ApiKeyMemoryTemperature, 0.0f, 2.0f);
		OutConfig.CloudEndpoint.MaxCompletionTokens = FMath::Clamp(Prefs.ApiKeyMaxCompletionTokens, 64, 16384);
		OutConfig.CloudEndpoint.RequestTimeoutSeconds = FMath::Clamp(Prefs.ApiKeyRequestTimeoutSeconds, 1.0f, 180.0f);
		OutConfig.SensoryAndAntiAbuse.System1BackendMode = EEGA_System1BackendMode::LocalHeuristicRule;
		OutConfig.SensoryAndAntiAbuse.System1EndpointUrlOverride.Reset();
		break;
	}

	return OutConfig;
}

bool UEGA_AgyCliBackendModule::ApplyTransientApiKeyPolicyForLaunchMode(
	UEGA_InferencePoolSubsystem* PoolSub,
	EEGA_LLMBackendLaunchMode TargetMode,
	const FString& TargetApiBaseUrl,
	const FString& OptionalTransientApiKey,
	bool bHasPreviousSelection,
	EEGA_LLMBackendLaunchMode PreviousMode,
	const FString& PreviousApiKeyBaseUrl)
{
	if (!IsValid(PoolSub)) return false;

	switch (TargetMode)
	{
	case EEGA_LLMBackendLaunchMode::OfflineNoLLM:
	case EEGA_LLMBackendLaunchMode::LocalAgyCli:
		PoolSub->ClearRuntimeApiKeyOverride();
		return false;

	case EEGA_LLMBackendLaunchMode::RemoteColab:
		// Explicitly bind empty credentials to Colab origin so commercial API keys / OS env keys never leak!
		PoolSub->SetRuntimeApiKeyOverrideForEndpoint(TargetApiBaseUrl, FString());
		return false;

	case EEGA_LLMBackendLaunchMode::ApiKeyOpenAI:
	{
		const FString TrimmedKey = OptionalTransientApiKey.TrimStartAndEnd();
		if (!TrimmedKey.IsEmpty())
		{
			PoolSub->SetRuntimeApiKeyOverrideForEndpoint(TargetApiBaseUrl, TrimmedKey);
			return false;
		}

		const FString NewOrigin = UEGA_InferencePoolSubsystem::NormalizeEndpointOrigin(TargetApiBaseUrl);
		const FString PrevOrigin = bHasPreviousSelection
			? UEGA_InferencePoolSubsystem::NormalizeEndpointOrigin(PreviousApiKeyBaseUrl)
			: FString();
		const bool bSameApiOrigin = bHasPreviousSelection
			&& PreviousMode == EEGA_LLMBackendLaunchMode::ApiKeyOpenAI
			&& !NewOrigin.IsEmpty()
			&& NewOrigin == PrevOrigin;
		if (bSameApiOrigin) return true;

		PoolSub->ClearRuntimeApiKeyOverride();
		return false;
	}
	}
	return false;
}

void UEGA_AgyCliBackendModule::SavePlayerLLMLaunchPreferences(
	const FEGA_PlayerLLMBackendPreferences& InPrefs,
	const FString& OptionalConfigFilename)
{
	if (!GConfig) return;
	const FString TrimmedCustom = OptionalConfigFilename.TrimStartAndEnd();
	const bool bUsingCustomFile = !TrimmedCustom.IsEmpty();
	const FString TargetIni = bUsingCustomFile
		? FConfigCacheIni::NormalizeConfigIniPath(TrimmedCustom)
		: GGameUserSettingsIni;

	if (bUsingCustomFile)
	{
		const FString ParentDir = FPaths::GetPath(TargetIni);
		if (!ParentDir.IsEmpty()) IFileManager::Get().MakeDirectory(*ParentDir, true);
	}
	if (!GConfig->Find(TargetIni))
	{
		FConfigFile NewConfigFile;
		NewConfigFile.Name = FName(*TargetIni);
		GConfig->Add(TargetIni, MoveTemp(NewConfigFile));
	}

	static const TCHAR* LaunchPrefSection = TEXT("/Script/EmbodiedGameAgent.EGA_LLMBackendLaunchPreferences");

	const FString CleanAgyModel = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(InPrefs.AgyModelId);
	const FString CleanAgyEffort = NormalizeSanctionedEffortLevel(InPrefs.AgyEffortLevel);
	const FString CleanEnvVar = InPrefs.ApiKeyEnvVarName.TrimStartAndEnd().IsEmpty()
		? TEXT("EGA_LLM_API_KEY")
		: InPrefs.ApiKeyEnvVarName.TrimStartAndEnd();

	GConfig->SetString(LaunchPrefSection, TEXT("SelectedMode"), *LaunchModeToConfigString(InPrefs.SelectedMode), TargetIni);
	GConfig->SetString(LaunchPrefSection, TEXT("AgyModelId"), *CleanAgyModel, TargetIni);
	GConfig->SetString(LaunchPrefSection, TEXT("AgyEffortLevel"), *CleanAgyEffort, TargetIni);
	GConfig->SetBool(LaunchPrefSection, TEXT("bAgyUsePersistentAcp"), InPrefs.bAgyUsePersistentAcp, TargetIni);

	GConfig->SetString(LaunchPrefSection, TEXT("ColabApiBaseUrl"), *InPrefs.ColabApiBaseUrl.TrimStartAndEnd(), TargetIni);
	GConfig->SetString(LaunchPrefSection, TEXT("ColabModelName"), *InPrefs.ColabModelName.TrimStartAndEnd(), TargetIni);
	GConfig->SetBool(LaunchPrefSection, TEXT("bColabAllowEmptyApiKey"), InPrefs.bColabAllowEmptyApiKey, TargetIni);
	GConfig->SetBool(LaunchPrefSection, TEXT("bColabInjectNgrokSkipWarningHeader"), InPrefs.bColabInjectNgrokSkipWarningHeader, TargetIni);
	GConfig->SetBool(LaunchPrefSection, TEXT("bColabUseStructuredOutputsJsonSchema"), InPrefs.bColabUseStructuredOutputsJsonSchema, TargetIni);
	GConfig->SetString(LaunchPrefSection, TEXT("ColabSystem1BackendMode"), *System1ModeToConfigString(InPrefs.ColabSystem1BackendMode), TargetIni);
	GConfig->SetFloat(LaunchPrefSection, TEXT("ColabActorTemperature"), FMath::Clamp(InPrefs.ColabActorTemperature, 0.0f, 2.0f), TargetIni);
	GConfig->SetFloat(LaunchPrefSection, TEXT("ColabMemoryTemperature"), FMath::Clamp(InPrefs.ColabMemoryTemperature, 0.0f, 2.0f), TargetIni);
	GConfig->SetInt(LaunchPrefSection, TEXT("ColabMaxCompletionTokens"), FMath::Clamp(InPrefs.ColabMaxCompletionTokens, 64, 16384), TargetIni);
	GConfig->SetFloat(LaunchPrefSection, TEXT("ColabRequestTimeoutSeconds"), FMath::Clamp(InPrefs.ColabRequestTimeoutSeconds, 1.0f, 180.0f), TargetIni);

	GConfig->SetString(LaunchPrefSection, TEXT("ApiKeyBaseUrl"), *InPrefs.ApiKeyBaseUrl.TrimStartAndEnd(), TargetIni);
	GConfig->SetString(LaunchPrefSection, TEXT("ApiKeyModelName"), *InPrefs.ApiKeyModelName.TrimStartAndEnd(), TargetIni);
	GConfig->SetString(LaunchPrefSection, TEXT("ApiKeyEnvVarName"), *CleanEnvVar, TargetIni);
	GConfig->SetBool(LaunchPrefSection, TEXT("bApiKeyUseStructuredOutputsJsonSchema"), InPrefs.bApiKeyUseStructuredOutputsJsonSchema, TargetIni);
	GConfig->SetFloat(LaunchPrefSection, TEXT("ApiKeyActorTemperature"), FMath::Clamp(InPrefs.ApiKeyActorTemperature, 0.0f, 2.0f), TargetIni);
	GConfig->SetFloat(LaunchPrefSection, TEXT("ApiKeyMemoryTemperature"), FMath::Clamp(InPrefs.ApiKeyMemoryTemperature, 0.0f, 2.0f), TargetIni);
	GConfig->SetInt(LaunchPrefSection, TEXT("ApiKeyMaxCompletionTokens"), FMath::Clamp(InPrefs.ApiKeyMaxCompletionTokens, 64, 16384), TargetIni);
	GConfig->SetFloat(LaunchPrefSection, TEXT("ApiKeyRequestTimeoutSeconds"), FMath::Clamp(InPrefs.ApiKeyRequestTimeoutSeconds, 1.0f, 180.0f), TargetIni);

	GConfig->Flush(false, TargetIni);

	if (OptionalConfigFilename.TrimStartAndEnd().IsEmpty())
	{
		SavePlayerAgyCliPreferences(CleanAgyModel, CleanAgyEffort, InPrefs.bAgyUsePersistentAcp);
	}
}

bool UEGA_AgyCliBackendModule::LoadPlayerLLMLaunchPreferences(
	FEGA_PlayerLLMBackendPreferences& InOutPrefs,
	const FString& OptionalConfigFilename)
{
	if (!GConfig) return false;
	const FString TrimmedCustom = OptionalConfigFilename.TrimStartAndEnd();
	const bool bUsingCustomFile = !TrimmedCustom.IsEmpty();
	const FString TargetIni = bUsingCustomFile
		? FConfigCacheIni::NormalizeConfigIniPath(TrimmedCustom)
		: GGameUserSettingsIni;
	if (bUsingCustomFile && IFileManager::Get().FileExists(*TargetIni))
	{
		GConfig->LoadFile(TargetIni);
	}

	static const TCHAR* LaunchPrefSection = TEXT("/Script/EmbodiedGameAgent.EGA_LLMBackendLaunchPreferences");
	bool bAnyFound = false;

	FString StrVal;
	if (GConfig->GetString(LaunchPrefSection, TEXT("SelectedMode"), StrVal, TargetIni))
	{
		EEGA_LLMBackendLaunchMode ParsedMode = InOutPrefs.SelectedMode;
		if (ParseLaunchModeFromConfigString(StrVal, ParsedMode)) InOutPrefs.SelectedMode = ParsedMode;
		bAnyFound = true;
	}
	if (GConfig->GetString(LaunchPrefSection, TEXT("AgyModelId"), StrVal, TargetIni))
	{
		InOutPrefs.AgyModelId = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(StrVal);
		bAnyFound = true;
	}
	if (GConfig->GetString(LaunchPrefSection, TEXT("AgyEffortLevel"), StrVal, TargetIni))
	{
		InOutPrefs.AgyEffortLevel = NormalizeSanctionedEffortLevel(StrVal);
		bAnyFound = true;
	}
	if (GConfig->GetBool(LaunchPrefSection, TEXT("bAgyUsePersistentAcp"), InOutPrefs.bAgyUsePersistentAcp, TargetIni)) bAnyFound = true;

	if (GConfig->GetString(LaunchPrefSection, TEXT("ColabApiBaseUrl"), StrVal, TargetIni))
	{
		InOutPrefs.ColabApiBaseUrl = StrVal.TrimStartAndEnd();
		bAnyFound = true;
	}
	if (GConfig->GetString(LaunchPrefSection, TEXT("ColabModelName"), StrVal, TargetIni))
	{
		InOutPrefs.ColabModelName = StrVal.TrimStartAndEnd();
		bAnyFound = true;
	}
	if (GConfig->GetBool(LaunchPrefSection, TEXT("bColabAllowEmptyApiKey"), InOutPrefs.bColabAllowEmptyApiKey, TargetIni)) bAnyFound = true;
	if (GConfig->GetBool(LaunchPrefSection, TEXT("bColabInjectNgrokSkipWarningHeader"), InOutPrefs.bColabInjectNgrokSkipWarningHeader, TargetIni)) bAnyFound = true;
	if (GConfig->GetBool(LaunchPrefSection, TEXT("bColabUseStructuredOutputsJsonSchema"), InOutPrefs.bColabUseStructuredOutputsJsonSchema, TargetIni)) bAnyFound = true;
	if (GConfig->GetString(LaunchPrefSection, TEXT("ColabSystem1BackendMode"), StrVal, TargetIni))
	{
		EEGA_System1BackendMode ParsedS1 = InOutPrefs.ColabSystem1BackendMode;
		if (ParseSystem1ModeFromConfigString(StrVal, ParsedS1)) InOutPrefs.ColabSystem1BackendMode = ParsedS1;
		bAnyFound = true;
	}
	if (GConfig->GetFloat(LaunchPrefSection, TEXT("ColabActorTemperature"), InOutPrefs.ColabActorTemperature, TargetIni))
	{
		InOutPrefs.ColabActorTemperature = FMath::Clamp(InOutPrefs.ColabActorTemperature, 0.0f, 2.0f);
		bAnyFound = true;
	}
	if (GConfig->GetFloat(LaunchPrefSection, TEXT("ColabMemoryTemperature"), InOutPrefs.ColabMemoryTemperature, TargetIni))
	{
		InOutPrefs.ColabMemoryTemperature = FMath::Clamp(InOutPrefs.ColabMemoryTemperature, 0.0f, 2.0f);
		bAnyFound = true;
	}
	if (GConfig->GetInt(LaunchPrefSection, TEXT("ColabMaxCompletionTokens"), InOutPrefs.ColabMaxCompletionTokens, TargetIni))
	{
		InOutPrefs.ColabMaxCompletionTokens = FMath::Clamp(InOutPrefs.ColabMaxCompletionTokens, 64, 16384);
		bAnyFound = true;
	}
	if (GConfig->GetFloat(LaunchPrefSection, TEXT("ColabRequestTimeoutSeconds"), InOutPrefs.ColabRequestTimeoutSeconds, TargetIni))
	{
		InOutPrefs.ColabRequestTimeoutSeconds = FMath::Clamp(InOutPrefs.ColabRequestTimeoutSeconds, 1.0f, 180.0f);
		bAnyFound = true;
	}

	if (GConfig->GetString(LaunchPrefSection, TEXT("ApiKeyBaseUrl"), StrVal, TargetIni))
	{
		InOutPrefs.ApiKeyBaseUrl = StrVal.TrimStartAndEnd();
		bAnyFound = true;
	}
	if (GConfig->GetString(LaunchPrefSection, TEXT("ApiKeyModelName"), StrVal, TargetIni))
	{
		InOutPrefs.ApiKeyModelName = StrVal.TrimStartAndEnd();
		bAnyFound = true;
	}
	if (GConfig->GetString(LaunchPrefSection, TEXT("ApiKeyEnvVarName"), StrVal, TargetIni))
	{
		const FString CleanEnv = StrVal.TrimStartAndEnd();
		InOutPrefs.ApiKeyEnvVarName = CleanEnv.IsEmpty() ? TEXT("EGA_LLM_API_KEY") : CleanEnv;
		bAnyFound = true;
	}
	if (GConfig->GetBool(LaunchPrefSection, TEXT("bApiKeyUseStructuredOutputsJsonSchema"), InOutPrefs.bApiKeyUseStructuredOutputsJsonSchema, TargetIni)) bAnyFound = true;
	if (GConfig->GetFloat(LaunchPrefSection, TEXT("ApiKeyActorTemperature"), InOutPrefs.ApiKeyActorTemperature, TargetIni))
	{
		InOutPrefs.ApiKeyActorTemperature = FMath::Clamp(InOutPrefs.ApiKeyActorTemperature, 0.0f, 2.0f);
		bAnyFound = true;
	}
	if (GConfig->GetFloat(LaunchPrefSection, TEXT("ApiKeyMemoryTemperature"), InOutPrefs.ApiKeyMemoryTemperature, TargetIni))
	{
		InOutPrefs.ApiKeyMemoryTemperature = FMath::Clamp(InOutPrefs.ApiKeyMemoryTemperature, 0.0f, 2.0f);
		bAnyFound = true;
	}
	if (GConfig->GetInt(LaunchPrefSection, TEXT("ApiKeyMaxCompletionTokens"), InOutPrefs.ApiKeyMaxCompletionTokens, TargetIni))
	{
		InOutPrefs.ApiKeyMaxCompletionTokens = FMath::Clamp(InOutPrefs.ApiKeyMaxCompletionTokens, 64, 16384);
		bAnyFound = true;
	}
	if (GConfig->GetFloat(LaunchPrefSection, TEXT("ApiKeyRequestTimeoutSeconds"), InOutPrefs.ApiKeyRequestTimeoutSeconds, TargetIni))
	{
		InOutPrefs.ApiKeyRequestTimeoutSeconds = FMath::Clamp(InOutPrefs.ApiKeyRequestTimeoutSeconds, 1.0f, 180.0f);
		bAnyFound = true;
	}

	if (!bAnyFound && !bUsingCustomFile)
	{
		FString LegacyModel;
		FString LegacyEffort;
		bool bLegacyPersistent = true;
		if (LoadPlayerAgyCliPreferences(LegacyModel, LegacyEffort, bLegacyPersistent))
		{
			InOutPrefs.AgyModelId = LegacyModel;
			if (!LegacyEffort.IsEmpty()) InOutPrefs.AgyEffortLevel = LegacyEffort;
			InOutPrefs.bAgyUsePersistentAcp = bLegacyPersistent;
			bAnyFound = true;
		}
	}

	return bAnyFound;
}

bool UEGA_AgyCliBackendModule::IsValidConversationUuid(const FString& CandidateId)
{
	if (CandidateId.Len() != 36) return false;
	for (int32 Idx = 0; Idx < 36; ++Idx)
	{
		const TCHAR Ch = CandidateId[Idx];
		if (Idx == 8 || Idx == 13 || Idx == 18 || Idx == 23)
		{
			if (Ch != TEXT('-')) return false;
		}
		else
		{
			const bool bIsHex = (Ch >= TEXT('0') && Ch <= TEXT('9'))
				|| (Ch >= TEXT('a') && Ch <= TEXT('f'))
				|| (Ch >= TEXT('A') && Ch <= TEXT('F'));
			if (!bIsHex) return false;
		}
	}
	return true;
}

FString UEGA_AgyCliBackendModule::ResolveAgyAppDataDirectory(const FString& OptionalOverrideDir)
{
	FString Candidate = OptionalOverrideDir.TrimStartAndEnd();
	if (Candidate.IsEmpty())
	{
		Candidate = FPlatformMisc::GetEnvironmentVariable(TEXT("ANTIGRAVITY_APP_DATA_DIR")).TrimStartAndEnd();
	}
	if (Candidate.IsEmpty())
	{
		FString UserHome = FPlatformMisc::GetEnvironmentVariable(TEXT("USERPROFILE")).TrimStartAndEnd();
		if (UserHome.IsEmpty()) UserHome = FPlatformMisc::GetEnvironmentVariable(TEXT("HOME")).TrimStartAndEnd();
		if (!UserHome.IsEmpty())
		{
			Candidate = FPaths::Combine(UserHome, TEXT(".gemini"), TEXT("antigravity-cli"));
		}
	}
	if (Candidate.IsEmpty()) return FString();
	FPaths::NormalizeDirectoryName(Candidate);
	return FPaths::ConvertRelativePathToFull(Candidate);
}

FString UEGA_AgyCliBackendModule::GetDefaultEphemeralLedgerPath()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("EGA/AgyTemp/ephemeral_conversations.jsonl"));
}

bool UEGA_AgyCliBackendModule::AppendEphemeralConversationToLedger(
	const FString& ConversationId,
	const FString& InIsolatedProjectId,
	const FString& CleanupStatus,
	const FString& OptionalLedgerPathOverride)
{
	if (!IsValidConversationUuid(ConversationId)) return false;

	const FString LedgerPath = OptionalLedgerPathOverride.TrimStartAndEnd().IsEmpty()
		? GetDefaultEphemeralLedgerPath()
		: FPaths::ConvertRelativePathToFull(OptionalLedgerPathOverride.TrimStartAndEnd());

	const FString CleanProject = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(InIsolatedProjectId);
	const FString CleanStatus = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(CleanupStatus);
	const FString UtcIso = FDateTime::UtcNow().ToIso8601();
	const FString Line = FString::Printf(
		TEXT("{\"conversation_id\":\"%s\",\"project\":\"%s\",\"status\":\"%s\",\"timestamp_utc\":\"%s\"}\n"),
		*ConversationId,
		*CleanProject,
		CleanStatus.IsEmpty() ? TEXT("recorded") : *CleanStatus,
		*UtcIso);

	FScopeLock Lock(&EGA_AgyCliInternal::GLedgerFileMutex);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(LedgerPath), true);
	return FFileHelper::SaveStringToFile(
		Line,
		*LedgerPath,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&IFileManager::Get(),
		FILEWRITE_Append);
}

bool UEGA_AgyCliBackendModule::DeleteEphemeralConversationArtifactsOnDisk(
	const FString& ConversationId,
	const FString& OptionalAppDataDirOverride,
	int32* OutDeletedArtifactCount)
{
	if (OutDeletedArtifactCount) *OutDeletedArtifactCount = 0;
	if (!IsValidConversationUuid(ConversationId)) return false;

	const FString AppDataDir = ResolveAgyAppDataDirectory(OptionalAppDataDirOverride);
	if (AppDataDir.IsEmpty() || !IFileManager::Get().DirectoryExists(*AppDataDir)) return false;

	// Strictly scoped to this validated 36-char UUID only — NEVER touches conversation_summaries.db or siblings!
	const FString BrainDir = FPaths::Combine(AppDataDir, TEXT("brain"), ConversationId);
	const FString ConvDb = FPaths::Combine(AppDataDir, TEXT("conversations"), ConversationId + TEXT(".db"));
	const TArray<FString> TargetFiles = {
		ConvDb,
		ConvDb + TEXT("-wal"),
		ConvDb + TEXT("-shm"),
		FPaths::Combine(AppDataDir, TEXT("presence"), ConversationId + TEXT(".lock"))
	};

	int32 DeletedCount = 0;
	bool bAllTargetsGone = true;

	for (int32 Attempt = 0; Attempt < 4; ++Attempt)
	{
		bAllTargetsGone = true;

		if (IFileManager::Get().DirectoryExists(*BrainDir))
		{
			if (IFileManager::Get().DeleteDirectory(*BrainDir, false, true))
			{
				++DeletedCount;
			}
			else if (IFileManager::Get().DirectoryExists(*BrainDir))
			{
				bAllTargetsGone = false;
			}
		}

		for (const FString& FilePath : TargetFiles)
		{
			if (!IFileManager::Get().FileExists(*FilePath)) continue;
			if (IFileManager::Get().Delete(*FilePath, false, true, true))
			{
				++DeletedCount;
			}
			else if (IFileManager::Get().FileExists(*FilePath))
			{
				bAllTargetsGone = false;
			}
		}

		if (bAllTargetsGone) break;
		FPlatformProcess::SleepNoStats(0.035f);
	}

	if (OutDeletedArtifactCount) *OutDeletedArtifactCount = DeletedCount;
	return bAllTargetsGone;
}

FString UEGA_AgyCliBackendModule::NormalizeSanctionedEffortLevel(const FString& InEffort)
{
	const FString Lower = InEffort.TrimStartAndEnd().ToLower();
	if (Lower == TEXT("low") || Lower == TEXT("medium") || Lower == TEXT("high") || Lower == TEXT("xhigh") || Lower == TEXT("max")) return Lower;
	return TEXT("medium");
}

FString UEGA_AgyCliBackendModule::StripMarkdownJsonCodeFences(const FString& RawText)
{
	const bool bHasJsonBrace = RawText.Contains(TEXT("{"));
	const bool bHasCodeFence = RawText.Contains(TEXT("```"));
	if (!bHasJsonBrace && !bHasCodeFence) return RawText;

	const bool bPreserveLeadingThink = RawText.Contains(TEXT("<think>"), ESearchCase::IgnoreCase);
	return FEGA_SchemaCompiler::ExtractCleanJsonObjectText(RawText, nullptr, bPreserveLeadingThink);
}

void UEGA_AgyCliBackendModule::FlushStreamJsonThinkingCloseTag(
	FEGA_AgyCliStreamParseState& InOutState,
	FString& OutTextToEmit)
{
	OutTextToEmit.Reset();
	if (!InOutState.bInsideStreamThinkingTag) return;
	InOutState.bInsideStreamThinkingTag = false;
	OutTextToEmit = TEXT("</think>");
	InOutState.AccumulatedModelOutput += OutTextToEmit;
}

bool UEGA_AgyCliBackendModule::ConsumeStreamJsonLine(
	const FString& RawLine,
	FEGA_AgyCliStreamParseState& InOutState,
	FString& OutTextToEmit)
{
	OutTextToEmit.Reset();
	const FString Trimmed = RawLine.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	if (!Trimmed.StartsWith(TEXT("{"), ESearchCase::CaseSensitive))
	{
		EGA_AgyCliInternal::AppendStreamDiagnosticLine(InOutState, Trimmed);
		return false;
	}

	TSharedPtr<FJsonObject> RootObj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Trimmed);
	if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid()) return false;

	auto TryCaptureConversationIdFromObject = [&InOutState](const TSharedPtr<FJsonObject>& Obj)
	{
		if (!InOutState.CapturedConversationId.IsEmpty() || !Obj.IsValid()) return;
		FString CandidateId;
		if (Obj->TryGetStringField(TEXT("conversation_id"), CandidateId)
			|| Obj->TryGetStringField(TEXT("conversationId"), CandidateId))
		{
			const FString TrimmedId = CandidateId.TrimStartAndEnd();
			if (UEGA_AgyCliBackendModule::IsValidConversationUuid(TrimmedId))
			{
				InOutState.CapturedConversationId = TrimmedId;
			}
		}
	};
	TryCaptureConversationIdFromObject(RootObj);

	FString EventType;
	if (!RootObj->TryGetStringField(TEXT("event"), EventType)) return false;

	if (EventType.Equals(TEXT("init"), ESearchCase::IgnoreCase))
	{
		const TSharedPtr<FJsonObject>* InitObjPtr = nullptr;
		if (RootObj->TryGetObjectField(TEXT("init"), InitObjPtr) && InitObjPtr && InitObjPtr->IsValid())
		{
			TryCaptureConversationIdFromObject(*InitObjPtr);
		}
		return true;
	}

	if (EventType.Equals(TEXT("error"), ESearchCase::IgnoreCase))
	{
		InOutState.bSawResultErrorEvent = true;
		FString ErrMsg;
		if (!RootObj->TryGetStringField(TEXT("error"), ErrMsg) || ErrMsg.IsEmpty())
		{
			RootObj->TryGetStringField(TEXT("message"), ErrMsg);
		}
		if (!ErrMsg.IsEmpty()) EGA_AgyCliInternal::AppendStreamDiagnosticLine(InOutState, ErrMsg);
		return true;
	}

	auto AppendThinkingChunk = [&InOutState, &OutTextToEmit](const FString& ThinkingDelta)
	{
		if (ThinkingDelta.IsEmpty()) return;
		if (!InOutState.bInsideStreamThinkingTag)
		{
			InOutState.bInsideStreamThinkingTag = true;
			OutTextToEmit += TEXT("<think>");
			InOutState.AccumulatedModelOutput += TEXT("<think>");
		}
		OutTextToEmit += ThinkingDelta;
		InOutState.AccumulatedModelOutput += ThinkingDelta;
	};

	auto AppendVisibleChunk = [&InOutState, &OutTextToEmit](const FString& VisibleDelta)
	{
		if (VisibleDelta.IsEmpty()) return;
		if (InOutState.bInsideStreamThinkingTag)
		{
			FString CloseChunk;
			FlushStreamJsonThinkingCloseTag(InOutState, CloseChunk);
			OutTextToEmit += CloseChunk;
		}
		InOutState.bEmittedAnyTextDelta = true;
		OutTextToEmit += VisibleDelta;
		InOutState.AccumulatedModelOutput += VisibleDelta;
	};

	if (EventType.Equals(TEXT("step_update"), ESearchCase::IgnoreCase))
	{
		const TSharedPtr<FJsonObject>* StepObjPtr = nullptr;
		if (!RootObj->TryGetObjectField(TEXT("step_update"), StepObjPtr) || !StepObjPtr || !StepObjPtr->IsValid()) return true;
		const TSharedPtr<FJsonObject>& StepObj = *StepObjPtr;
		TryCaptureConversationIdFromObject(StepObj);

		FString StepType;
		StepObj->TryGetStringField(TEXT("step_type"), StepType);
		const bool bIsModelTextStep = StepType.IsEmpty()
			|| StepType.Equals(TEXT("agent_response"), ESearchCase::IgnoreCase)
			|| StepType.Equals(TEXT("assistant"), ESearchCase::IgnoreCase)
			|| StepType.Equals(TEXT("thought"), ESearchCase::IgnoreCase)
			|| StepType.Equals(TEXT("thinking"), ESearchCase::IgnoreCase);
		if (!bIsModelTextStep) return true;

		FString ThinkingDelta;
		if (StepObj->TryGetStringField(TEXT("thinking_delta"), ThinkingDelta) && !ThinkingDelta.IsEmpty())
		{
			InOutState.LastCumulativeStepThinking += ThinkingDelta;
			AppendThinkingChunk(ThinkingDelta);
		}
		else
		{
			FString CumulativeThinking;
			if ((StepObj->TryGetStringField(TEXT("thinking"), CumulativeThinking)
				|| StepObj->TryGetStringField(TEXT("thought"), CumulativeThinking))
				&& CumulativeThinking.Len() > InOutState.LastCumulativeStepThinking.Len()
				&& CumulativeThinking.StartsWith(InOutState.LastCumulativeStepThinking, ESearchCase::CaseSensitive))
			{
				const FString Suffix = CumulativeThinking.Mid(InOutState.LastCumulativeStepThinking.Len());
				InOutState.LastCumulativeStepThinking = MoveTemp(CumulativeThinking);
				AppendThinkingChunk(Suffix);
			}
		}

		FString TextDelta;
		if (StepObj->TryGetStringField(TEXT("text_delta"), TextDelta) && !TextDelta.IsEmpty())
		{
			InOutState.LastCumulativeStepText += TextDelta;
			AppendVisibleChunk(TextDelta);
		}
		else
		{
			FString CumulativeText;
			if ((StepObj->TryGetStringField(TEXT("text"), CumulativeText)
				|| StepObj->TryGetStringField(TEXT("content"), CumulativeText))
				&& CumulativeText.Len() > InOutState.LastCumulativeStepText.Len()
				&& CumulativeText.StartsWith(InOutState.LastCumulativeStepText, ESearchCase::CaseSensitive))
			{
				const FString Suffix = CumulativeText.Mid(InOutState.LastCumulativeStepText.Len());
				InOutState.LastCumulativeStepText = MoveTemp(CumulativeText);
				AppendVisibleChunk(Suffix);
			}
		}
		return true;
	}

	if (EventType.Equals(TEXT("result"), ESearchCase::IgnoreCase))
	{
		if (InOutState.bInsideStreamThinkingTag)
		{
			FString CloseChunk;
			FlushStreamJsonThinkingCloseTag(InOutState, CloseChunk);
			OutTextToEmit += CloseChunk;
		}

		const TSharedPtr<FJsonObject>* ResultObjPtr = nullptr;
		if (!RootObj->TryGetObjectField(TEXT("result"), ResultObjPtr) || !ResultObjPtr || !ResultObjPtr->IsValid()) return true;
		const TSharedPtr<FJsonObject>& ResultObj = *ResultObjPtr;
		TryCaptureConversationIdFromObject(ResultObj);

		FString StatusStr;
		ResultObj->TryGetStringField(TEXT("status"), StatusStr);
		if (StatusStr.Equals(TEXT("ERROR"), ESearchCase::IgnoreCase))
		{
			InOutState.bSawResultErrorEvent = true;
			FString ErrField;
			ResultObj->TryGetStringField(TEXT("error"), ErrField);
			FString FinishedReason;
			ResultObj->TryGetStringField(TEXT("finished_reason"), FinishedReason);
			if (!ErrField.IsEmpty())
			{
				InOutState.DiagnosticErrorText = FinishedReason.IsEmpty()
					? ErrField
					: FString::Printf(TEXT("%s (finished_reason=%s)"), *ErrField, *FinishedReason);
			}
			else if (!FinishedReason.IsEmpty())
			{
				EGA_AgyCliInternal::AppendStreamDiagnosticLine(
					InOutState,
					FString::Printf(TEXT("agy.exe result ERROR (finished_reason=%s)"), *FinishedReason));
			}
			if (FinishedReason.Equals(TEXT("print_timeout"), ESearchCase::IgnoreCase)
				|| ErrField.Contains(TEXT("print_timeout"), ESearchCase::IgnoreCase)
				|| ErrField.Contains(TEXT("print timeout"), ESearchCase::IgnoreCase))
			{
				EGA_AgyCliInternal::AppendPrintTimeoutHintIfNeeded(InOutState.DiagnosticErrorText);
			}
			return true;
		}

		FString FinalResponse;
		if (ResultObj->TryGetStringField(TEXT("response"), FinalResponse) && !FinalResponse.IsEmpty())
		{
			const FString CleanedFinal = StripMarkdownJsonCodeFences(FinalResponse);
			if (!InOutState.bEmittedAnyTextDelta && !CleanedFinal.IsEmpty())
			{
				OutTextToEmit += CleanedFinal;
				InOutState.AccumulatedModelOutput += CleanedFinal;
				InOutState.bEmittedAnyTextDelta = true;
			}
		}
		return true;
	}

	return false;
}

FString UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(const FString& UnquotedArg)
{
	FString Quoted;
	Quoted.Reserve(UnquotedArg.Len() + 16);
	Quoted.AppendChar(TEXT('\"'));

	int32 ConsecutiveBackslashes = 0;
	for (TCHAR Ch : UnquotedArg)
	{
		if (Ch == TEXT('\0')) continue;

		if (Ch == TEXT('\\'))
		{
			++ConsecutiveBackslashes;
			continue;
		}

		if (Ch == TEXT('\"'))
		{
			for (int32 Count = 0; Count < (ConsecutiveBackslashes * 2) + 1; ++Count)
			{
				Quoted.AppendChar(TEXT('\\'));
			}
			Quoted.AppendChar(TEXT('\"'));
			ConsecutiveBackslashes = 0;
			continue;
		}

		for (int32 Count = 0; Count < ConsecutiveBackslashes; ++Count)
		{
			Quoted.AppendChar(TEXT('\\'));
		}
		ConsecutiveBackslashes = 0;
		Quoted.AppendChar(Ch);
	}

	for (int32 Count = 0; Count < ConsecutiveBackslashes * 2; ++Count)
	{
		Quoted.AppendChar(TEXT('\\'));
	}
	Quoted.AppendChar(TEXT('\"'));
	return Quoted;
}

FString UEGA_AgyCliBackendModule::BuildSanctionedCliParams(
	const FEGA_LLMChatRequest& ChatRequest,
	bool bUseStreamJson,
	const FString& InEffortLevel,
	const FString& InOptionalModelFlag,
	const FString& SchemaTempFilePath,
	bool /*bLegacyAllowDangerousPermissionsFlag*/,
	FString& OutStdinPromptPayload,
	const FString& InIsolatedProjectId)
{
	OutStdinPromptPayload.Reset();

	const FString NormalizedEffort = NormalizeSanctionedEffortLevel(InEffortLevel);
	const FString CleanModel = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(InOptionalModelFlag);
	const FString CleanProject = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(InIsolatedProjectId);
	const bool bUseSchemaFile = !SchemaTempFilePath.IsEmpty();

	const FString InlinePrompt = EGA_AgyCliInternal::AssembleCombinedCliPrompt(ChatRequest, bUseSchemaFile, /*bSpilledToTempFile=*/false);
	FString FullParams = EGA_AgyCliInternal::BuildCliParamsString(
		bUseStreamJson,
		NormalizedEffort,
		CleanModel,
		SchemaTempFilePath,
		InlinePrompt,
		CleanProject);

	const bool bNeedsPromptSpill =
		(InlinePrompt.Len() > EGA_AgyCliInternal::MaxInlinePrintArgChars)
		|| (FullParams.Len() > EGA_AgyCliInternal::MaxWin32ParamsChars);
	if (bNeedsPromptSpill)
	{
		// Unconditionally route oversized prompts through the cancellable, timeout-bounded stdin pipe.
		// NEVER emit `--dangerously-skip-permissions` under any prompt length or legacy config flag!
		OutStdinPromptPayload = InlinePrompt;
		const FString StdinDirective = TEXT("Respond immediately in one turn following all instructions in the UTF-8 prompt supplied on stdin without invoking any tools.");
		FullParams = EGA_AgyCliInternal::BuildCliParamsString(
			bUseStreamJson,
			NormalizedEffort,
			CleanModel,
			SchemaTempFilePath,
			StdinDirective,
			CleanProject);
	}

	return FullParams;
}

bool UEGA_AgyCliBackendModule::ResolveAgyExecutableOnSystem(
	FString* OutResolvedPath,
	const FString& CandidateExecutable)
{
	FString TrimmedCandidate = CandidateExecutable.TrimStartAndEnd();
	TrimmedCandidate.TrimQuotesInline();
	if (TrimmedCandidate.IsEmpty())
	{
		TrimmedCandidate = TEXT("agy.exe");
	}

	auto TryAcceptFile = [OutResolvedPath](const FString& TestPath) -> bool
	{
		if (TestPath.IsEmpty() || !IFileManager::Get().FileExists(*TestPath)) return false;
		if (OutResolvedPath) *OutResolvedPath = FPaths::ConvertRelativePathToFull(TestPath);
		return true;
	};

	const bool bHasDirectorySeparator = TrimmedCandidate.Contains(TEXT("/")) || TrimmedCandidate.Contains(TEXT("\\"));
	if (bHasDirectorySeparator || FPaths::IsRelative(TrimmedCandidate) == false)
	{
		if (TryAcceptFile(TrimmedCandidate)) return true;
#if PLATFORM_WINDOWS
		if (!TrimmedCandidate.EndsWith(TEXT(".exe"), ESearchCase::IgnoreCase) && TryAcceptFile(TrimmedCandidate + TEXT(".exe"))) return true;
#endif
		if (bHasDirectorySeparator) return false;
	}

	FString LeafExeName = FPaths::GetCleanFilename(TrimmedCandidate);
#if PLATFORM_WINDOWS
	if (!LeafExeName.EndsWith(TEXT(".exe"), ESearchCase::IgnoreCase))
	{
		LeafExeName += TEXT(".exe");
	}
	const TCHAR* PathDelimiter = TEXT(";");
#else
	const TCHAR* PathDelimiter = TEXT(":");
#endif

	const FString PathEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("PATH"));
	if (!PathEnv.IsEmpty())
	{
		TArray<FString> PathDirs;
		PathEnv.ParseIntoArray(PathDirs, PathDelimiter, true);
		for (FString& Dir : PathDirs)
		{
			Dir.TrimStartAndEndInline();
			Dir.TrimQuotesInline();
			if (Dir.IsEmpty()) continue;
			if (TryAcceptFile(FPaths::Combine(Dir, LeafExeName))) return true;
		}
	}

#if PLATFORM_WINDOWS
	if (LeafExeName.Equals(TEXT("agy.exe"), ESearchCase::IgnoreCase))
	{
		const FString LocalAppDataEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
		if (!LocalAppDataEnv.IsEmpty() && TryAcceptFile(FPaths::Combine(LocalAppDataEnv, TEXT("agy/bin/agy.exe")))) return true;

		const FString UserSettingsDir = FPlatformProcess::UserSettingsDir();
		if (!UserSettingsDir.IsEmpty() && TryAcceptFile(FPaths::Combine(UserSettingsDir, TEXT("agy/bin/agy.exe")))) return true;
	}
#endif

	const FString EngineBinDir = FPaths::GetPath(FString(FPlatformProcess::ExecutablePath()));
	if (!EngineBinDir.IsEmpty() && TryAcceptFile(FPaths::Combine(EngineBinDir, LeafExeName))) return true;

	return false;
}

bool UEGA_AgyCliBackendModule::IsSystemAgyCliInstalled()
{
	return ResolveAgyExecutableOnSystem(nullptr, TEXT("agy.exe"));
}

bool UEGA_AgyCliBackendModule::IsAgyCliAvailableOnSystem(FString* OutResolvedPath) const
{
	return ResolveAgyExecutableOnSystem(OutResolvedPath, AgyExecutablePath);
}

bool UEGA_AgyCliBackendModule::IsBackendAvailable() const
{
	const FEGA_FeatureConfig& Config = IsInGameThread()
		? UEGA_DeveloperSettings::GetActiveConfig()
		: GetDefault<UEGA_DeveloperSettings>()->DefaultConfig;
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine) return false;
	if (Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree) return false;
	return IsAgyCliAvailableOnSystem(nullptr);
}

bool UEGA_AgyCliBackendModule::ShouldRouteThroughPersistentAcp() const
{
	if (!bUsePersistentAcpServer) return false;
#if WITH_DEV_AUTOMATION_TESTS
	// Keep existing legacy --print subprocess tests routing through FAgyCliWorkerJob unless explicitly opting into ACP mode.
	if (!TestLeadingArgsPrefix.TrimStartAndEnd().IsEmpty() && !bTestForcePersistentAcpMode) return false;
#endif
	return true;
}

TSharedPtr<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe> UEGA_AgyCliBackendModule::EnsurePersistentAcpClientRunning(
	const FString& ResolvedExecutable,
	const FEGA_FeatureConfig& ConfigSnapshot,
	bool bRequestWarmupSession)
{
	FScopeLock Lock(&JobsMutex);
	if (PersistentAcpClient.IsValid() && PersistentAcpClient->IsAlive())
	{
		if (bRequestWarmupSession) PersistentAcpClient->RequestWarmup();
		return PersistentAcpClient;
	}

	if (PersistentAcpClient.IsValid())
	{
		TSharedPtr<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe> DeadClient = MoveTemp(PersistentAcpClient);
		PersistentAcpClient.Reset();
		// Join exited thread outside dead state
		DeadClient->RequestStopAndJoin();
	}

	if (!EphemeralTracker.IsValid())
	{
		EphemeralTracker = MakeShared<EGA_AgyCliInternal::FEGA_EphemeralConversationTracker, ESPMode::ThreadSafe>();
	}

	TSharedRef<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe> NewClient =
		MakeShared<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe>();
	NewClient->ResolvedExecutablePath = ResolvedExecutable;
	NewClient->IsolatedAppDataDirName = IsolatedAcpAppDataDirName;
	NewClient->IsolatedProjectId = IsolatedProjectId;
	NewClient->MinTimeoutFloorSeconds = MinCliTimeoutSeconds;
	NewClient->bAutoCleanupEphemeralConversations = bAutoCleanupEphemeralConversations;
	NewClient->bCleanupDiskArtifactsWhenApiUnavailable = bCleanupDiskArtifactsWhenApiUnavailable;
	NewClient->bRecordEphemeralLedger = bRecordEphemeralLedger;
	NewClient->bDenyAllToolPermissionRequests = bDenyAllAcpToolPermissionRequests;
	NewClient->bWarmupRequested = bRequestWarmupSession;
	NewClient->EphemeralTracker = EphemeralTracker;
#if WITH_DEV_AUTOMATION_TESTS
	NewClient->TestLeadingArgsPrefix = TestLeadingArgsPrefix;
	NewClient->TestAppDataDirOverride = TestAppDataDirOverride;
	NewClient->TestLedgerPathOverride = TestLedgerPathOverride;
#endif

	FRunnableThread* CreatedThread = FEGA_HardwareGuardSolver::CreateIsolatedWorkerThread(
		&NewClient.Get(),
		TEXT("EGA_AgyACP_Daemon"),
		ConfigSnapshot,
		0,
		TPri_BelowNormal);
	if (!CreatedThread) return nullptr;

	NewClient->WorkerThread = CreatedThread;
	PersistentAcpClient = NewClient;
	return PersistentAcpClient;
}

void UEGA_AgyCliBackendModule::ShutdownPersistentAcpClient()
{
	TSharedPtr<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe> ClientToStop;
	{
		FScopeLock Lock(&JobsMutex);
		ClientToStop = MoveTemp(PersistentAcpClient);
		PersistentAcpClient.Reset();
	}
	if (ClientToStop.IsValid())
	{
		ClientToStop->RequestStopAndJoin();
	}
}

FString UEGA_AgyCliBackendModule::ParseAuthenticatedEmailFromAcpLogText(const FString& LogText)
{
	if (LogText.IsEmpty()) return FString();

	auto IsValidEmailToken = [](const FString& Candidate) -> bool
	{
		if (Candidate.Len() < 5 || Candidate.Len() > 254) return false;
		int32 AtIdx = INDEX_NONE;
		if (!Candidate.FindChar(TEXT('@'), AtIdx) || AtIdx <= 0 || AtIdx >= Candidate.Len() - 3) return false;
		int32 SecondAt = INDEX_NONE;
		if (Candidate.FindLastChar(TEXT('@'), SecondAt) && SecondAt != AtIdx) return false;

		const FString Domain = Candidate.Mid(AtIdx + 1);
		int32 DotIdx = INDEX_NONE;
		if (!Domain.FindChar(TEXT('.'), DotIdx) || DotIdx <= 0 || Domain.EndsWith(TEXT("."))) return false;

		for (int32 Idx = 0; Idx < Candidate.Len(); ++Idx)
		{
			const TCHAR Ch = Candidate[Idx];
			if (Ch <= 0x20 || Ch == TEXT(',') || Ch == TEXT(';') || Ch == TEXT('"') || Ch == TEXT('\'')
				|| Ch == TEXT('<') || Ch == TEXT('>') || Ch == TEXT('(') || Ch == TEXT(')'))
			{
				return false;
			}
		}
		return true;
	};

	auto ExtractEmailTokenAt = [](const FString& Line, int32 StartIdx) -> FString
	{
		int32 EndIdx = StartIdx;
		while (EndIdx < Line.Len())
		{
			const TCHAR Ch = Line[EndIdx];
			if (Ch <= 0x20 || Ch == TEXT(',') || Ch == TEXT(';') || Ch == TEXT(')') || Ch == TEXT(']')
				|| Ch == TEXT('"') || Ch == TEXT('\''))
			{
				break;
			}
			++EndIdx;
		}
		FString Token = Line.Mid(StartIdx, EndIdx - StartIdx).TrimStartAndEnd();
		while (Token.EndsWith(TEXT("."))) Token.LeftChopInline(1, EAllowShrinking::No);
		return Token;
	};

	TArray<FString> Lines;
	LogText.ParseIntoArrayLines(Lines, true);

	FString LatestValidEmail;
	const FString OAuthPrefix = TEXT("OAuth: authenticated successfully as ");
	const FString ApplyAuthMarker = TEXT("applyAuthResult:");
	const FString EmailPrefix = TEXT("email=");

	for (const FString& Line : Lines)
	{
		const int32 OAuthPos = Line.Find(OAuthPrefix, ESearchCase::IgnoreCase);
		if (OAuthPos != INDEX_NONE)
		{
			const FString Candidate = ExtractEmailTokenAt(Line, OAuthPos + OAuthPrefix.Len());
			if (IsValidEmailToken(Candidate)) LatestValidEmail = Candidate;
			continue;
		}

		const int32 ApplyPos = Line.Find(ApplyAuthMarker, ESearchCase::IgnoreCase);
		if (ApplyPos != INDEX_NONE)
		{
			const int32 EmailPos = Line.Find(EmailPrefix, ESearchCase::IgnoreCase, ESearchDir::FromStart, ApplyPos + ApplyAuthMarker.Len());
			if (EmailPos != INDEX_NONE)
			{
				const FString Candidate = ExtractEmailTokenAt(Line, EmailPos + EmailPrefix.Len());
				if (IsValidEmailToken(Candidate)) LatestValidEmail = Candidate;
			}
		}
	}

	return LatestValidEmail;
}

void UEGA_AgyCliBackendModule::WarmupPersistentAcpServerAsync()
{
	if (!ShouldRouteThroughPersistentAcp()) return;

	const FEGA_FeatureConfig ConfigSnapshot = IsInGameThread()
		? UEGA_DeveloperSettings::GetActiveConfig()
		: GetDefault<UEGA_DeveloperSettings>()->DefaultConfig;
	if (!ConfigSnapshot.CoreAndTier.bEnableEmergentAgentEngine || ConfigSnapshot.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree) return;

	FString ResolvedExe;
	if (!IsAgyCliAvailableOnSystem(&ResolvedExe)) return;

	EnsurePersistentAcpClientRunning(ResolvedExe, ConfigSnapshot, /*bRequestWarmupSession=*/true);
}

void UEGA_AgyCliBackendModule::RestartPersistentAcpServerAsync()
{
	ShutdownPersistentAcpClient();
	bUsePersistentAcpServer = true;
	WarmupPersistentAcpServerAsync();
}

void UEGA_AgyCliBackendModule::PingAgyCliAsync(FOnEGAAgyCliPingCompleted OnCompleted, float TimeoutSeconds)
{
	auto DispatchOnGameThread = [](FOnEGAAgyCliPingCompleted Callback, FEGA_AgyCliPingResult Result)
	{
		if (IsInGameThread())
		{
			Callback.ExecuteIfBound(Result);
			return;
		}
		AsyncTask(ENamedThreads::GameThread, [Cb = MoveTemp(Callback), Res = MoveTemp(Result)]()
		{
			Cb.ExecuteIfBound(Res);
		});
	};

	FString ResolvedExe;
	if (!IsAgyCliAvailableOnSystem(&ResolvedExe))
	{
		FEGA_AgyCliPingResult MissingRes;
		MissingRes.bSuccess = false;
		MissingRes.bExecutableFound = false;
		MissingRes.bPersistentAcpReady = false;
		MissingRes.LatencyMs = 0.0;
		MissingRes.StatusDetail = FString::Printf(
			TEXT("未在本机 PATH 或默认目录找到可执行文件 '%s'"),
			*AgyExecutablePath);
		DispatchOnGameThread(MoveTemp(OnCompleted), MoveTemp(MissingRes));
		return;
	}

	const FEGA_FeatureConfig ConfigSnapshot = IsInGameThread()
		? UEGA_DeveloperSettings::GetActiveConfig()
		: GetDefault<UEGA_DeveloperSettings>()->DefaultConfig;

	if (ShouldRouteThroughPersistentAcp())
	{
		TSharedPtr<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe> AcpClient =
			EnsurePersistentAcpClientRunning(ResolvedExe, ConfigSnapshot, /*bRequestWarmupSession=*/false);
		if (!AcpClient.IsValid())
		{
			FEGA_AgyCliPingResult StartFail;
			StartFail.bSuccess = false;
			StartFail.bExecutableFound = true;
			StartFail.bPersistentAcpReady = false;
			StartFail.ResolvedExecutablePath = ResolvedExe;
			StartFail.StatusDetail = TEXT("无法启动常驻 agy acp 进程");
			DispatchOnGameThread(MoveTemp(OnCompleted), MoveTemp(StartFail));
			return;
		}
		AcpClient->EnqueuePing(TimeoutSeconds, MoveTemp(OnCompleted));
		return;
	}

	// Legacy per-turn `--print` mode probe: run lightweight `agy --version` off the GameThread with strict timeout.
	const double ClampedTimeout = FMath::Clamp(static_cast<double>(TimeoutSeconds), 1.0, 60.0);
	FString ProbeArgs = TEXT("--version");
#if WITH_DEV_AUTOMATION_TESTS
	if (!TestLeadingArgsPrefix.TrimStartAndEnd().IsEmpty())
	{
		ProbeArgs = FString::Printf(TEXT("%s --version"), *TestLeadingArgsPrefix.TrimStartAndEnd());
	}
#endif

	Async(EAsyncExecution::ThreadPool, [ResolvedExe, ProbeArgs, ClampedTimeout, Callback = MoveTemp(OnCompleted)]() mutable
	{
		const double StartSec = FPlatformTime::Seconds();
		FEGA_AgyCliPingResult Result;
		Result.bExecutableFound = true;
		Result.bPersistentAcpReady = false;
		Result.ResolvedExecutablePath = ResolvedExe;

		auto Finish = [Cb = MoveTemp(Callback)](FEGA_AgyCliPingResult FinalRes) mutable
		{
			AsyncTask(ENamedThreads::GameThread, [InnerCb = MoveTemp(Cb), Res = MoveTemp(FinalRes)]()
			{
				InnerCb.ExecuteIfBound(Res);
			});
		};

		void* ReadPipe = nullptr;
		void* WritePipe = nullptr;
		if (!FPlatformProcess::CreatePipe(ReadPipe, WritePipe, false))
		{
			Result.StatusDetail = TEXT("创建 agy CLI Ping 管道失败");
			Finish(MoveTemp(Result));
			return;
		}

		uint32 ChildPid = 0;
		FProcHandle ProcHandle = FPlatformProcess::CreateProc(
			*ResolvedExe,
			*ProbeArgs,
			false,
			true,
			true,
			&ChildPid,
			-1,
			nullptr,
			WritePipe,
			nullptr,
			WritePipe);
		FPlatformProcess::ClosePipe(nullptr, WritePipe);
		WritePipe = nullptr;

		if (!ProcHandle.IsValid())
		{
			FPlatformProcess::ClosePipe(ReadPipe, nullptr);
			Result.StatusDetail = FString::Printf(TEXT("启动 '%s --version' 失败"), *ResolvedExe);
			Finish(MoveTemp(Result));
			return;
		}

		FString CapturedOutput;
		bool bTimedOut = false;
		while (FPlatformProcess::IsProcRunning(ProcHandle))
		{
			const FString Chunk = FPlatformProcess::ReadPipe(ReadPipe);
			if (!Chunk.IsEmpty()) CapturedOutput += Chunk;
			if ((FPlatformTime::Seconds() - StartSec) > ClampedTimeout)
			{
				bTimedOut = true;
				FPlatformProcess::TerminateProc(ProcHandle, /*bKillTree=*/true);
				break;
			}
			FPlatformProcess::SleepNoStats(0.01f);
		}
		CapturedOutput += FPlatformProcess::ReadPipe(ReadPipe);
		FPlatformProcess::ClosePipe(ReadPipe, nullptr);

		int32 ReturnCode = -1;
		FPlatformProcess::GetProcReturnCode(ProcHandle, &ReturnCode);
		FPlatformProcess::CloseProc(ProcHandle);

		Result.LatencyMs = FMath::Max(0.1, (FPlatformTime::Seconds() - StartSec) * 1000.0);
		CapturedOutput = CapturedOutput.TrimStartAndEnd();
		CapturedOutput.LeftInline(160, EAllowShrinking::No);

		if (bTimedOut)
		{
			Result.bSuccess = false;
			Result.StatusDetail = FString::Printf(TEXT("agy CLI --version 探活超时 (%.0f ms)"), Result.LatencyMs);
		}
		else if (ReturnCode == 0)
		{
			Result.bSuccess = true;
			Result.StatusDetail = CapturedOutput.IsEmpty()
				? FString::Printf(TEXT("单次 --print 模式 CLI 响应正常 (%.1f ms)"), Result.LatencyMs)
				: FString::Printf(TEXT("单次 --print 模式就绪 (%s, %.1f ms)"), *CapturedOutput, Result.LatencyMs);
		}
		else
		{
			Result.bSuccess = false;
			Result.StatusDetail = FString::Printf(TEXT("agy CLI 返回错误码 %d: %s"), ReturnCode, *CapturedOutput);
		}

		Finish(MoveTemp(Result));
	});
}

bool UEGA_AgyCliBackendModule::IsPersistentAcpServerRunning() const
{
	FScopeLock Lock(&JobsMutex);
	return PersistentAcpClient.IsValid() && PersistentAcpClient->IsAlive();
}

bool UEGA_AgyCliBackendModule::IsPersistentAcpServerReady() const
{
	FScopeLock Lock(&JobsMutex);
	return PersistentAcpClient.IsValid() && PersistentAcpClient->IsReady();
}

bool UEGA_AgyCliBackendModule::SetSelectedModelAndEffort(
	const FString& InModelId,
	const FString& InEffortLevel,
	bool bPersistToUserSettings)
{
	OptionalModelFlag = EGA_AgyCliInternal::SanitizeSimpleTokenFlag(InModelId);
	if (!InEffortLevel.TrimStartAndEnd().IsEmpty())
	{
		EffortLevel = NormalizeSanctionedEffortLevel(InEffortLevel);
	}
	if (bPersistToUserSettings)
	{
		SavePlayerAgyCliPreferences(OptionalModelFlag, EffortLevel, bUsePersistentAcpServer);
	}
	return true;
}

void UEGA_AgyCliBackendModule::SetPersistentAcpModeEnabled(bool bEnablePersistentAcp, bool bPersistToUserSettings)
{
	const bool bChanged = (bUsePersistentAcpServer != bEnablePersistentAcp);
	bUsePersistentAcpServer = bEnablePersistentAcp;
	if (bPersistToUserSettings)
	{
		SavePlayerAgyCliPreferences(OptionalModelFlag, EffortLevel, bUsePersistentAcpServer);
	}
	if (!bEnablePersistentAcp)
	{
		ShutdownPersistentAcpClient();
	}
	else if (bChanged)
	{
		WarmupPersistentAcpServerAsync();
	}
}

FEGA_AgyCliConfigSnapshot UEGA_AgyCliBackendModule::GetLiveConfigSnapshot() const
{
	FEGA_AgyCliConfigSnapshot Snapshot;
	Snapshot.bPersistentAcpEnabled = bUsePersistentAcpServer;
	Snapshot.ActiveModelId = OptionalModelFlag;
	Snapshot.ActiveEffortLevel = NormalizeSanctionedEffortLevel(EffortLevel);
	Snapshot.AvailableEffortLevels = { TEXT("low"), TEXT("medium"), TEXT("high"), TEXT("xhigh") };
	Snapshot.LastStatusText = bUsePersistentAcpServer ? TEXT("待预热") : TEXT("单次 --print 模式");

	TSharedPtr<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe> ClientRef;
	{
		FScopeLock Lock(&JobsMutex);
		ClientRef = PersistentAcpClient;
	}
	if (ClientRef.IsValid())
	{
		ClientRef->FillConfigSnapshot(Snapshot);
	}
	return Snapshot;
}

int32 UEGA_AgyCliBackendModule::GetActiveProcessCount() const
{
	FScopeLock Lock(&JobsMutex);
	int32 RunningCount = 0;
	for (const TPair<FGuid, TSharedPtr<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe>>& Kvp : ActiveJobs)
	{
		if (Kvp.Value.IsValid() && !Kvp.Value->IsJobFinished() && !Kvp.Value->WasCancelled())
		{
			++RunningCount;
		}
	}
	if (PersistentAcpClient.IsValid() && PersistentAcpClient->IsAlive())
	{
		RunningCount += PersistentAcpClient->GetActiveSessionCount();
	}
	return RunningCount;
}

FGuid UEGA_AgyCliBackendModule::SubmitStreamingChatRequest(
	const FEGA_LLMChatRequest& Request,
	FEGA_OnLLMStreamChunk OnChunk,
	FEGA_OnLLMRequestCompleted OnCompleted)
{
	const FGuid EffectiveId = Request.RequestId.IsValid() ? Request.RequestId : FGuid::NewGuid();
	ReapFinishedWorkers();

	const FEGA_FeatureConfig ConfigSnapshot = IsInGameThread()
		? UEGA_DeveloperSettings::GetActiveConfig()
		: GetDefault<UEGA_DeveloperSettings>()->DefaultConfig;

	if (!ConfigSnapshot.CoreAndTier.bEnableEmergentAgentEngine || ConfigSnapshot.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree)
	{
		OnCompleted.ExecuteIfBound(EffectiveId, false, TEXT("UEGA_AgyCliBackendModule disabled by EmergentAgentEngine or Tier0 configuration."));
		return EffectiveId;
	}

	FString ResolvedExe;
	if (!IsAgyCliAvailableOnSystem(&ResolvedExe))
	{
		OnCompleted.ExecuteIfBound(
			EffectiveId,
			false,
			FString::Printf(TEXT("Sanctioned agy CLI executable '%s' was not found on PATH."), *AgyExecutablePath));
		return EffectiveId;
	}

	// Primary fast path: Persistent `agy.exe acp --stdio` multi-session daemon (~22ms per isolated session!)
	if (ShouldRouteThroughPersistentAcp())
	{
		if (TSharedPtr<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe> AcpClient =
			EnsurePersistentAcpClientRunning(ResolvedExe, ConfigSnapshot, /*bRequestWarmupSession=*/false))
		{
			TSharedRef<EGA_AgyCliInternal::FAgyPersistentAcpClient::FAcpTurnSession, ESPMode::ThreadSafe> NewTurn =
				MakeShared<EGA_AgyCliInternal::FAgyPersistentAcpClient::FAcpTurnSession, ESPMode::ThreadSafe>();
			NewTurn->RequestId = EffectiveId;
			NewTurn->ChatRequest = Request;
			NewTurn->ChatRequest.RequestId = EffectiveId;
			NewTurn->DesiredModelId = OptionalModelFlag;
			NewTurn->DesiredEffortLevel = NormalizeSanctionedEffortLevel(EffortLevel);
			NewTurn->OnChunk = MoveTemp(OnChunk);
			NewTurn->OnCompleted = MoveTemp(OnCompleted);
			AcpClient->EnqueueTurn(NewTurn);
			return EffectiveId;
		}
	}

	TSharedRef<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe> NewJob =
		MakeShared<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe>();
	NewJob->RequestId = EffectiveId;
	NewJob->ChatRequest = Request;
	NewJob->ChatRequest.RequestId = EffectiveId;
	NewJob->ResolvedExecutablePath = MoveTemp(ResolvedExe);
	NewJob->OptionalModelFlag = OptionalModelFlag;
	NewJob->NormalizedEffort = NormalizeSanctionedEffortLevel(EffortLevel);
	NewJob->IsolatedProjectId = IsolatedProjectId;
	NewJob->MinTimeoutFloorSeconds = MinCliTimeoutSeconds;
	NewJob->bEnforceJsonSchema = bEnforceJsonSchemaFlag;
	NewJob->bUseStreamJson = bUseStreamJsonOutputFormat;
	NewJob->bAllowDangerousOversizedTempFile = bAllowDangerousPermissionsForOversizedPrompts;
	NewJob->bAutoCleanupEphemeralConversations = bAutoCleanupEphemeralConversations;
	NewJob->bCleanupDiskArtifactsWhenApiUnavailable = bCleanupDiskArtifactsWhenApiUnavailable;
	NewJob->bRecordEphemeralLedger = bRecordEphemeralLedger;
	if (!EphemeralTracker.IsValid())
	{
		EphemeralTracker = MakeShared<EGA_AgyCliInternal::FEGA_EphemeralConversationTracker, ESPMode::ThreadSafe>();
	}
	NewJob->EphemeralTracker = EphemeralTracker;
#if WITH_DEV_AUTOMATION_TESTS
	NewJob->TestLeadingArgsPrefix = TestLeadingArgsPrefix;
	NewJob->TestConversationServiceAddressOverride = TestConversationServiceAddressOverride;
	NewJob->TestConversationServiceCsrfOverride = TestConversationServiceCsrfOverride;
	NewJob->TestAppDataDirOverride = TestAppDataDirOverride;
	NewJob->TestLedgerPathOverride = TestLedgerPathOverride;
	NewJob->bTestIgnoreEnvConversationService = bTestIgnoreEnvConversationService;
#endif
	NewJob->OnChunk = MoveTemp(OnChunk);
	NewJob->OnCompleted = MoveTemp(OnCompleted);

	const FString WorkerThreadName = FString::Printf(TEXT("EGA_AgyCLI_%s"), *EffectiveId.ToString(EGuidFormats::Digits).Left(8));
	FRunnableThread* CreatedThread = nullptr;
	{
		FScopeLock Lock(&JobsMutex);
		CreatedThread = FEGA_HardwareGuardSolver::CreateIsolatedWorkerThread(
			&NewJob.Get(),
			*WorkerThreadName,
			ConfigSnapshot,
			0,
			TPri_BelowNormal);

		if (CreatedThread)
		{
			NewJob->WorkerThread = CreatedThread;
			ActiveJobs.Add(EffectiveId, NewJob);
			AllLaunchedJobs.Add(NewJob);
		}
	}

	if (!CreatedThread)
	{
		NewJob->OnCompleted.ExecuteIfBound(EffectiveId, false, TEXT("FEGA_HardwareGuardSolver::CreateIsolatedWorkerThread failed for UEGA_AgyCliBackendModule."));
		return EffectiveId;
	}

	return EffectiveId;
}

bool UEGA_AgyCliBackendModule::CancelChatRequest(const FGuid& RequestId)
{
	if (!RequestId.IsValid()) return false;

	TSharedPtr<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe> AcpClientRef;
	TSharedPtr<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe> FoundJob;
	{
		FScopeLock Lock(&JobsMutex);
		AcpClientRef = PersistentAcpClient;
		ActiveJobs.RemoveAndCopyValue(RequestId, FoundJob);
	}

	bool bCancelledAny = false;
	if (AcpClientRef.IsValid() && AcpClientRef->CancelTurn(RequestId))
	{
		bCancelledAny = true;
	}
	if (FoundJob.IsValid())
	{
		FoundJob->RequestCancelAndTerminate();
		ReapFinishedWorkers();
		bCancelledAny = true;
	}

	return bCancelledAny;
}

void UEGA_AgyCliBackendModule::CancelAllActiveProcesses()
{
	ShutdownAndJoinAllWorkers();
}

int32 UEGA_AgyCliBackendModule::FlushTrackedEphemeralConversationsCleanup()
{
	if (!EphemeralTracker.IsValid()) return 0;

	const TArray<FString> UncleanedIds = EphemeralTracker->GetUncleanedSnapshot();
	if (UncleanedIds.IsEmpty()) return 0;

#if WITH_DEV_AUTOMATION_TESTS
	const FString ServiceAddrOverride = TestConversationServiceAddressOverride;
	const FString CsrfOverride = TestConversationServiceCsrfOverride;
	const bool bIgnoreEnvService = bTestIgnoreEnvConversationService;
	const FString AppDataOverride = ShouldRouteThroughPersistentAcp()
		? ResolveIsolatedAcpAppDataDirectory(IsolatedAcpAppDataDirName, TestAppDataDirOverride)
		: TestAppDataDirOverride;
	const FString LedgerOverride = TestLedgerPathOverride;
#else
	const FString ServiceAddrOverride;
	const FString CsrfOverride;
	const bool bIgnoreEnvService = false;
	const FString AppDataOverride = ShouldRouteThroughPersistentAcp()
		? ResolveIsolatedAcpAppDataDirectory(IsolatedAcpAppDataDirName)
		: FString();
	const FString LedgerOverride;
#endif

	for (const FString& ConvId : UncleanedIds)
	{
		if (ShouldRouteThroughPersistentAcp())
		{
			int32 DeletedCount = 0;
			if (DeleteEphemeralConversationArtifactsOnDisk(ConvId, AppDataOverride, &DeletedCount))
			{
				EphemeralTracker->MarkCleaned(ConvId);
			}
			continue;
		}
		EGA_AgyCliInternal::DispatchEphemeralConversationCleanup(
			ConvId,
			IsolatedProjectId,
			bCleanupDiskArtifactsWhenApiUnavailable,
			bRecordEphemeralLedger,
			ServiceAddrOverride,
			CsrfOverride,
			bIgnoreEnvService,
			AppDataOverride,
			LedgerOverride,
			EphemeralTracker);
	}
	return UncleanedIds.Num();
}

TArray<FString> UEGA_AgyCliBackendModule::GetTrackedEphemeralConversationIds() const
{
	if (!EphemeralTracker.IsValid()) return TArray<FString>();
	return EphemeralTracker->GetAllObservedSnapshot();
}

void UEGA_AgyCliBackendModule::ReapFinishedWorkers()
{
	TArray<TSharedPtr<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe>> FinishedToJoin;
	{
		FScopeLock Lock(&JobsMutex);
		for (int32 Idx = AllLaunchedJobs.Num() - 1; Idx >= 0; --Idx)
		{
			const TSharedPtr<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe>& Job = AllLaunchedJobs[Idx];
			if (!Job.IsValid() || Job->IsJobFinished())
			{
				if (Job.IsValid())
				{
					ActiveJobs.Remove(Job->RequestId);
					FinishedToJoin.Add(Job);
				}
				AllLaunchedJobs.RemoveAtSwap(Idx, EAllowShrinking::No);
			}
		}
	}

	for (const TSharedPtr<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe>& Job : FinishedToJoin)
	{
		if (Job.IsValid()) Job->JoinAndDestroyThread();
	}
}

void UEGA_AgyCliBackendModule::ShutdownAndJoinAllWorkers()
{
	ShutdownPersistentAcpClient();

	TArray<TSharedPtr<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe>> JobsSnapshot;
	{
		FScopeLock Lock(&JobsMutex);
		ActiveJobs.Reset();
		JobsSnapshot = MoveTemp(AllLaunchedJobs);
		AllLaunchedJobs.Reset();
	}

	for (const TSharedPtr<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe>& Job : JobsSnapshot)
	{
		if (Job.IsValid()) Job->RequestCancelAndTerminate();
	}

	for (const TSharedPtr<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe>& Job : JobsSnapshot)
	{
		if (Job.IsValid()) Job->JoinAndDestroyThread();
	}

	if (bAutoCleanupEphemeralConversations)
	{
		FlushTrackedEphemeralConversationsCleanup();
	}
}
