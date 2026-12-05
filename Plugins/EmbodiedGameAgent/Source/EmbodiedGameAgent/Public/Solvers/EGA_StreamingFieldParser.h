// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Containers/StringView.h"
#include "Types/EGA_OutputContracts.h"

/** Fired immediately as each pre-speech field (Subtext, FaceEmotion, LeakEmotion, Gesture, McpToolCall) finishes parsing. */
DECLARE_DELEGATE_ThreeParams(
	FEGA_OnEarlyFieldReady,
	FName /*CanonicalFieldName*/,
	const FString& /*RawFieldValue*/,
	const FEGA_ActorStreamOutput& /*PartialOutput*/);

/** Fired once as soon as the pre-speech embodiment header (Subtext, FaceEmotion, LeakEmotion, Gesture) is ready — BEFORE Speech streams. */
DECLARE_DELEGATE_OneParam(
	FEGA_OnPreSpeechEmbodimentReady,
	const FEGA_ActorStreamOutput& /*EmbodimentSnapshot*/);

/** Fired incrementally for each punctuation-terminated sentence chunk inside Speech (plus trailing flush at end of Speech). */
DECLARE_DELEGATE_ThreeParams(
	FEGA_OnSpeechSentenceChunk,
	const FString& /*SentenceChunk*/,
	int32 /*SentenceIndex*/,
	bool /*bIsFinalFlush*/);

/**
 * Stateful, zero-regex-backtracking incremental UTF-8 JSON & <think> stream parser for FEGA_ActorStreamOutput (Master TDD v3.0 §4.5, §7.2 & §7.3).
 *
 * Guarantees:
 * 1. Arbitrary byte-boundary safety: buffers incomplete 2/3/4-byte UTF-8 sequences cleanly (even at 1 byte per chunk on Chinese text).
 * 2. Strips leading <think>...</think> reasoning blocks even when open/close tags are split mid-tag across chunks.
 * 3. Dispatches OnEarlyFieldReady and OnPreSpeechEmbodimentReady within the first ~15 tokens before Speech finishes (or even starts) streaming.
 * 4. Incrementally unescapes JSON escapes (\n, \", \\, \uXXXX) inside Speech and slices sentences immediately on Chinese/English punctuation.
 */
class EMBODIEDGAMEAGENT_API FEGA_StreamingFieldParser
{
public:
	FEGA_StreamingFieldParser();

	/** Resets all internal byte buffers, state machine phases, and accumulated output for reuse on a new turn. */
	void Reset();

	/** Feeds an arbitrary raw UTF-8 byte slice from TCP / SSE / local token sampler. */
	void PushBytes(TConstArrayView<uint8> Chunk);

	/** Convenience UTF-8 string view overload matching FEGA_OnLLMStreamChunk. */
	void PushUtf8Chunk(FAnsiStringView Chunk);

	/** Flushes any trailing un-punctuated Speech fragment when the stream closes. */
	void FinishStream();

	/** Returns the live, incrementally populated FEGA_ActorStreamOutput snapshot. */
	const FEGA_ActorStreamOutput& GetCurrentOutput() const { return CurrentOutput; }

	/** Returns stripped <think>...</think> reasoning text (kept strictly quarantined from Speech & UI). */
	const FString& GetStrippedReasoning() const { return StrippedReasoningText; }

	/** True once OnPreSpeechEmbodimentReady has fired for this turn. */
	bool HasDispatchedPreSpeechEmbodiment() const { return bPreSpeechEmbodimentDispatched; }

	/** True once the root JSON object closing '}' has been consumed. */
	bool IsJsonRootCompleted() const { return Phase == EParserPhase::Completed; }

	/** True when at least one canonical FEGA_ActorStreamOutput field was parsed inside the root JSON object. */
	bool HasParsedAnyRecognizedField() const { return ParsedRecognizedFieldCount > 0; }

	/** Total number of Speech sentence chunks emitted so far. */
	int32 GetEmittedSentenceCount() const { return EmittedSentenceCount; }

	/** Returns optional 1..3 dynamic player follow-up suggestions parsed from `"suggested_options": [...]`. */
	const TArray<FString>& GetSuggestedPlayerOptions() const { return ParsedSuggestedPlayerOptions; }

	/** Parses optional `"suggested_options": [...]` from a completed ActorStream JSON payload (sanitized & capped). */
	static bool ExtractSuggestedPlayerOptionsFromJson(
		const FString& RawJson,
		TArray<FString>& OutOptions,
		int32 MaxOptions = 3);

	/** Parses optional `"b_end_conversation"` / `"end_conversation"` boolean from a completed ActorStream JSON payload. */
	static bool ExtractEndConversationFlagFromJson(const FString& RawJson);

	/** Returns true for Chinese (，。？！；) and English (,.?!;) sentence boundary punctuation. */
	static bool IsSentenceBoundaryPunctuation(TCHAR Ch);

public:
	FEGA_OnEarlyFieldReady OnEarlyFieldReady;
	FEGA_OnPreSpeechEmbodimentReady OnPreSpeechEmbodimentReady;
	FEGA_OnSpeechSentenceChunk OnSpeechSentenceChunk;

private:
	enum class EParserPhase : uint8
	{
		PreJsonPrologue,
		InsideThinkBlock,
		TopLevelWaitKey,
		TopLevelReadKey,
		TopLevelWaitColon,
		TopLevelWaitValueStart,
		TopLevelReadScalarStringValue,
		TopLevelReadSpeechStringValue,
		TopLevelReadStructuredValue,
		TopLevelReadBareLiteralValue,
		Completed
	};

	void ConsumeDecodedCodepoint(uint32 Codepoint);
	void ConsumeChar(TCHAR Ch);

	void ResetJsonStringUnescaper();
	void FeedJsonStringChar(TCHAR Ch, TCHAR& OutDecodedChar, bool& bOutHasChar, bool& bOutClosedQuote);

	void ApplyCompletedStringField(const FString& RawKey, const FString& DecodedValue);
	void ApplyCompletedStructuredField(const FString& RawKey, const FString& RawJsonValue);
	void ApplyCompletedBareLiteralField(const FString& RawKey, const FString& RawLiteral);
	void MaybeDispatchPreSpeechEmbodiment(bool bForceIfNotYetDispatched);
	void FlushPendingSpeechSentence(bool bIsFinalFlush);

private:
	// UTF-8 multi-byte boundary buffer
	TArray<uint8, TInlineAllocator<4>> PendingUtf8Bytes;
	int32 ExpectedUtf8Length = 0;

	// Parser state machine
	EParserPhase Phase = EParserPhase::PreJsonPrologue;
	FString PrologueBuffer;
	FString ThinkAccumulator;
	FString StrippedReasoningText;

	// Current top-level field state
	FString CurrentKeyBuffer;
	FString CurrentValueBuffer;
	FString CurrentSpeechSentenceBuffer;

	// JSON string unescaper state
	bool bJsonInEscape = false;
	bool bJsonInUnicodeHex = false;
	int32 JsonUnicodeHexDigitsRead = 0;
	uint32 JsonUnicodeAccumulator = 0;
	uint16 PendingHighSurrogate = 0;

	// Nested object/array tracking for McpToolCall
	int32 StructuredNestingDepth = 0;
	bool bStructuredInQuotes = false;
	bool bStructuredEscapeNext = false;

	// Output & callback tracking
	FEGA_ActorStreamOutput CurrentOutput;
	TArray<FString> ParsedSuggestedPlayerOptions;
	bool bSawFaceEmotion = false;
	bool bSawLeakEmotion = false;
	bool bSawGesture = false;
	bool bPreSpeechEmbodimentDispatched = false;
	int32 ParsedRecognizedFieldCount = 0;
	int32 EmittedSentenceCount = 0;
};
