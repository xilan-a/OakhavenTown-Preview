// Copyright Cooker Project. All Rights Reserved.

#include "Subsystems/EGA_InferencePoolSubsystem.h"

#include "Async/Async.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EmbodiedGameAgent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/DateTime.h"
#include "Misc/ScopeLock.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_SchemaCompiler.h"
#include "Subsystems/EGA_PromptInspectorRecorder.h"

namespace EGA_InferencePoolInternal
{
	using FCompactJsonWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

	static TWeakObjectPtr<UWorld> GLastPromptInspectorSessionWorld;

	static FString TaskKindToInspectorString(EEGA_InferenceTaskKind Kind)
	{
		switch (Kind)
		{
		case EEGA_InferenceTaskKind::ActorStream: return TEXT("ActorStream");
		case EEGA_InferenceTaskKind::DirectorBatch: return TEXT("DirectorBatch");
		case EEGA_InferenceTaskKind::MemoryConsolidation: return TEXT("MemoryConsolidation");
		case EEGA_InferenceTaskKind::AutonomousPlan: return TEXT("AutonomousPlan");
		case EEGA_InferenceTaskKind::PeerDialogueTurn: return TEXT("PeerDialogue");
		case EEGA_InferenceTaskKind::ReActStep: return TEXT("ReActStep");
		default: return TEXT("Unknown");
		}
	}

	static void EnsurePromptInspectorSessionForWorld(UWorld* World)
	{
		if (!IsValid(World)) return;
		if (World->WorldType != EWorldType::PIE && World->WorldType != EWorldType::Game) return;
		if (GLastPromptInspectorSessionWorld.Get() == World) return;

		FString CleanMap = World->GetMapName();
		CleanMap.RemoveFromStart(World->StreamingLevelsPrefix);
		if (CleanMap.IsEmpty() || CleanMap.Equals(TEXT("Untitled"), ESearchCase::IgnoreCase)) return;

		GLastPromptInspectorSessionWorld = World;
		const FString SessionId = FString::Printf(TEXT("%s_%s"), *CleanMap, *FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S")));
		FEGA_PromptInspectorRecorder::Get().BeginNewSession(SessionId, CleanMap);
	}

	static bool IsAsciiSpace(uint8 Byte)
	{
		return Byte == ' ' || Byte == '\t' || Byte == '\r' || Byte == '\n';
	}

	static void SkipJsonWhitespaceBytes(TConstArrayView<uint8> Bytes, int32& InOutPos)
	{
		while (InOutPos < Bytes.Num() && IsAsciiSpace(Bytes[InOutPos]))
		{
			++InOutPos;
		}
	}

	static int32 ParseHexByteNibble(uint8 Byte)
	{
		if (Byte >= '0' && Byte <= '9') return static_cast<int32>(Byte - '0');
		if (Byte >= 'a' && Byte <= 'f') return 10 + static_cast<int32>(Byte - 'a');
		if (Byte >= 'A' && Byte <= 'F') return 10 + static_cast<int32>(Byte - 'A');
		return -1;
	}

	static void AppendCodepointAsUtf8(uint32 Codepoint, TArray<uint8>& OutUtf8)
	{
		if (Codepoint <= 0x7Fu)
		{
			OutUtf8.Add(static_cast<uint8>(Codepoint));
		}
		else if (Codepoint <= 0x7FFu)
		{
			OutUtf8.Add(static_cast<uint8>(0xC0u | ((Codepoint >> 6) & 0x1Fu)));
			OutUtf8.Add(static_cast<uint8>(0x80u | (Codepoint & 0x3Fu)));
		}
		else if (Codepoint <= 0xFFFFu)
		{
			OutUtf8.Add(static_cast<uint8>(0xE0u | ((Codepoint >> 12) & 0x0Fu)));
			OutUtf8.Add(static_cast<uint8>(0x80u | ((Codepoint >> 6) & 0x3Fu)));
			OutUtf8.Add(static_cast<uint8>(0x80u | (Codepoint & 0x3Fu)));
		}
		else if (Codepoint <= 0x10FFFFu)
		{
			OutUtf8.Add(static_cast<uint8>(0xF0u | ((Codepoint >> 18) & 0x07u)));
			OutUtf8.Add(static_cast<uint8>(0x80u | ((Codepoint >> 12) & 0x3Fu)));
			OutUtf8.Add(static_cast<uint8>(0x80u | ((Codepoint >> 6) & 0x3Fu)));
			OutUtf8.Add(static_cast<uint8>(0x80u | (Codepoint & 0x3Fu)));
		}
		else
		{
			AppendCodepointAsUtf8(0xFFFDu, OutUtf8);
		}
	}

	static bool ReadFourHexDigits(TConstArrayView<uint8> Bytes, int32& InOutPos, uint32& OutValue)
	{
		if (InOutPos + 4 > Bytes.Num()) return false;
		uint32 Acc = 0;
		for (int32 Index = 0; Index < 4; ++Index)
		{
			const int32 Nibble = ParseHexByteNibble(Bytes[InOutPos + Index]);
			if (Nibble < 0) return false;
			Acc = (Acc << 4) | static_cast<uint32>(Nibble);
		}
		InOutPos += 4;
		OutValue = Acc;
		return true;
	}

	/**
	 * Reads a JSON string literal at the raw UTF-8 byte level:
	 * - Unescapes RFC 8259 escapes (\", \\, \/, \b, \f, \n, \r, \t, \uXXXX + UTF-16 surrogate pairs) into UTF-8 bytes.
	 * - Copies raw non-escaped bytes (including split multi-byte UTF-8 Chinese lead/continuation bytes >= 0x80)
	 *   verbatim without premature FUTF8ToTCHAR U+FFFD replacement!
	 */
	static bool ReadJsonStringUnescapedUtf8(TConstArrayView<uint8> Bytes, int32& InOutPos, TArray<uint8>& OutUtf8)
	{
		SkipJsonWhitespaceBytes(Bytes, InOutPos);
		if (InOutPos >= Bytes.Num() || Bytes[InOutPos] != '"') return false;
		++InOutPos;

		while (InOutPos < Bytes.Num())
		{
			const uint8 Byte = Bytes[InOutPos++];
			if (Byte == '"') return true;

			if (Byte != '\\')
			{
				OutUtf8.Add(Byte);
				continue;
			}

			if (InOutPos >= Bytes.Num()) return false;
			const uint8 Esc = Bytes[InOutPos++];
			switch (Esc)
			{
			case '"': OutUtf8.Add('"'); break;
			case '\\': OutUtf8.Add('\\'); break;
			case '/': OutUtf8.Add('/'); break;
			case 'b': OutUtf8.Add('\b'); break;
			case 'f': OutUtf8.Add('\f'); break;
			case 'n': OutUtf8.Add('\n'); break;
			case 'r': OutUtf8.Add('\r'); break;
			case 't': OutUtf8.Add('\t'); break;
			case 'u':
			{
				uint32 CodeUnit = 0;
				if (!ReadFourHexDigits(Bytes, InOutPos, CodeUnit)) return false;

				if (CodeUnit >= 0xD800u && CodeUnit <= 0xDBFFu)
				{
					const int32 SavedPos = InOutPos;
					if (InOutPos + 2 <= Bytes.Num() && Bytes[InOutPos] == '\\' && Bytes[InOutPos + 1] == 'u')
					{
						InOutPos += 2;
						uint32 LowSurrogate = 0;
						if (ReadFourHexDigits(Bytes, InOutPos, LowSurrogate) && LowSurrogate >= 0xDC00u && LowSurrogate <= 0xDFFFu)
						{
							const uint32 Combined = 0x10000u + (((CodeUnit - 0xD800u) << 10) | (LowSurrogate - 0xDC00u));
							AppendCodepointAsUtf8(Combined, OutUtf8);
							break;
						}
					}
					InOutPos = SavedPos;
				}

				AppendCodepointAsUtf8(CodeUnit, OutUtf8);
				break;
			}
			default:
				OutUtf8.Add(Esc);
				break;
			}
		}

		return false;
	}

	static bool SkipJsonValueBytes(TConstArrayView<uint8> Bytes, int32& InOutPos)
	{
		SkipJsonWhitespaceBytes(Bytes, InOutPos);
		if (InOutPos >= Bytes.Num()) return false;

		const uint8 First = Bytes[InOutPos];
		if (First == '"')
		{
			++InOutPos;
			while (InOutPos < Bytes.Num())
			{
				const uint8 Ch = Bytes[InOutPos++];
				if (Ch == '"') return true;
				if (Ch == '\\')
				{
					if (InOutPos >= Bytes.Num()) return false;
					++InOutPos;
				}
			}
			return false;
		}

		if (First == '{' || First == '[')
		{
			const uint8 OpenCh = First;
			const uint8 CloseCh = (First == '{') ? '}' : ']';
			int32 Depth = 0;
			bool bInQuotes = false;
			bool bEscape = false;

			while (InOutPos < Bytes.Num())
			{
				const uint8 Ch = Bytes[InOutPos++];
				if (bInQuotes)
				{
					if (bEscape)
					{
						bEscape = false;
					}
					else if (Ch == '\\')
					{
						bEscape = true;
					}
					else if (Ch == '"')
					{
						bInQuotes = false;
					}
					continue;
				}

				if (Ch == '"')
				{
					bInQuotes = true;
				}
				else if (Ch == OpenCh)
				{
					++Depth;
				}
				else if (Ch == CloseCh)
				{
					--Depth;
					if (Depth == 0) return true;
				}
			}
			return false;
		}

		while (InOutPos < Bytes.Num())
		{
			const uint8 Ch = Bytes[InOutPos];
			if (Ch == ',' || Ch == '}' || Ch == ']' || IsAsciiSpace(Ch)) break;
			++InOutPos;
		}
		return true;
	}

	static bool EqualsAsciiLiteral(const TArray<uint8>& KeyBytes, const ANSICHAR* Literal)
	{
		const int32 LitLen = FCStringAnsi::Strlen(Literal);
		if (KeyBytes.Num() != LitLen) return false;
		return FMemory::Memcmp(KeyBytes.GetData(), Literal, LitLen) == 0;
	}

	static bool ParseDeltaObjectUtf8(
		TConstArrayView<uint8> Bytes,
		int32& InOutPos,
		TArray<uint8>& OutReasoningUtf8,
		TArray<uint8>& OutContentUtf8)
	{
		SkipJsonWhitespaceBytes(Bytes, InOutPos);
		if (InOutPos >= Bytes.Num() || Bytes[InOutPos] != '{') return false;
		++InOutPos;

		SkipJsonWhitespaceBytes(Bytes, InOutPos);
		if (InOutPos < Bytes.Num() && Bytes[InOutPos] == '}')
		{
			++InOutPos;
			return true;
		}

		while (InOutPos < Bytes.Num())
		{
			TArray<uint8> KeyBytes;
			if (!ReadJsonStringUnescapedUtf8(Bytes, InOutPos, KeyBytes)) return false;

			SkipJsonWhitespaceBytes(Bytes, InOutPos);
			if (InOutPos >= Bytes.Num() || Bytes[InOutPos] != ':') return false;
			++InOutPos;
			SkipJsonWhitespaceBytes(Bytes, InOutPos);
			if (InOutPos >= Bytes.Num()) return false;

			const bool bIsReasoning = EqualsAsciiLiteral(KeyBytes, "reasoning_content") || EqualsAsciiLiteral(KeyBytes, "reasoning");
			const bool bIsContent = EqualsAsciiLiteral(KeyBytes, "content");

			if (bIsReasoning && Bytes[InOutPos] == '"')
			{
				if (!ReadJsonStringUnescapedUtf8(Bytes, InOutPos, OutReasoningUtf8)) return false;
			}
			else if (bIsContent && Bytes[InOutPos] == '"')
			{
				if (!ReadJsonStringUnescapedUtf8(Bytes, InOutPos, OutContentUtf8)) return false;
			}
			else
			{
				if (!SkipJsonValueBytes(Bytes, InOutPos)) return false;
			}

			SkipJsonWhitespaceBytes(Bytes, InOutPos);
			if (InOutPos >= Bytes.Num()) return false;
			if (Bytes[InOutPos] == ',')
			{
				++InOutPos;
				continue;
			}
			if (Bytes[InOutPos] == '}')
			{
				++InOutPos;
				return true;
			}
			return false;
		}

		return false;
	}

	static bool ParseFirstChoiceObjectUtf8(
		TConstArrayView<uint8> Bytes,
		int32& InOutPos,
		TArray<uint8>& OutReasoningUtf8,
		TArray<uint8>& OutContentUtf8)
	{
		SkipJsonWhitespaceBytes(Bytes, InOutPos);
		if (InOutPos >= Bytes.Num() || Bytes[InOutPos] != '{') return false;
		++InOutPos;

		SkipJsonWhitespaceBytes(Bytes, InOutPos);
		if (InOutPos < Bytes.Num() && Bytes[InOutPos] == '}')
		{
			++InOutPos;
			return true;
		}

		while (InOutPos < Bytes.Num())
		{
			TArray<uint8> KeyBytes;
			if (!ReadJsonStringUnescapedUtf8(Bytes, InOutPos, KeyBytes)) return false;

			SkipJsonWhitespaceBytes(Bytes, InOutPos);
			if (InOutPos >= Bytes.Num() || Bytes[InOutPos] != ':') return false;
			++InOutPos;
			SkipJsonWhitespaceBytes(Bytes, InOutPos);
			if (InOutPos >= Bytes.Num()) return false;

			if ((EqualsAsciiLiteral(KeyBytes, "delta") || EqualsAsciiLiteral(KeyBytes, "message")) && Bytes[InOutPos] == '{')
			{
				if (!ParseDeltaObjectUtf8(Bytes, InOutPos, OutReasoningUtf8, OutContentUtf8)) return false;
			}
			else if (EqualsAsciiLiteral(KeyBytes, "text") && Bytes[InOutPos] == '"' && OutContentUtf8.IsEmpty())
			{
				if (!ReadJsonStringUnescapedUtf8(Bytes, InOutPos, OutContentUtf8)) return false;
			}
			else
			{
				if (!SkipJsonValueBytes(Bytes, InOutPos)) return false;
			}

			SkipJsonWhitespaceBytes(Bytes, InOutPos);
			if (InOutPos >= Bytes.Num()) return false;
			if (Bytes[InOutPos] == ',')
			{
				++InOutPos;
				continue;
			}
			if (Bytes[InOutPos] == '}')
			{
				++InOutPos;
				return true;
			}
			return false;
		}

		return false;
	}

	static TConstArrayView<uint8> StripOptionalUtf8BomView(TConstArrayView<uint8> View)
	{
		if (View.Num() >= 3 && View[0] == 0xEFu && View[1] == 0xBBu && View[2] == 0xBFu) return View.Slice(3, View.Num() - 3);
		return View;
	}

	static bool ExtractOpenAIDeltaFieldsUtf8(
		TConstArrayView<uint8> RawJsonBytes,
		TArray<uint8>& OutReasoningUtf8,
		TArray<uint8>& OutContentUtf8,
		bool* bOutSawChoicesKey = nullptr)
	{
		OutReasoningUtf8.Reset();
		OutContentUtf8.Reset();
		if (bOutSawChoicesKey) *bOutSawChoicesKey = false;

		const TConstArrayView<uint8> JsonBytes = StripOptionalUtf8BomView(RawJsonBytes);
		int32 Pos = 0;
		SkipJsonWhitespaceBytes(JsonBytes, Pos);
		if (Pos >= JsonBytes.Num() || JsonBytes[Pos] != '{') return false;
		++Pos;

		SkipJsonWhitespaceBytes(JsonBytes, Pos);
		if (Pos < JsonBytes.Num() && JsonBytes[Pos] == '}') return true;

		while (Pos < JsonBytes.Num())
		{
			TArray<uint8> RootKey;
			if (!ReadJsonStringUnescapedUtf8(JsonBytes, Pos, RootKey)) return false;

			SkipJsonWhitespaceBytes(JsonBytes, Pos);
			if (Pos >= JsonBytes.Num() || JsonBytes[Pos] != ':') return false;
			++Pos;
			SkipJsonWhitespaceBytes(JsonBytes, Pos);
			if (Pos >= JsonBytes.Num()) return false;

			if (EqualsAsciiLiteral(RootKey, "choices") && JsonBytes[Pos] == '[')
			{
				if (bOutSawChoicesKey) *bOutSawChoicesKey = true;
				++Pos;
				SkipJsonWhitespaceBytes(JsonBytes, Pos);
				if (Pos >= JsonBytes.Num()) return false;

				if (JsonBytes[Pos] == ']')
				{
					++Pos;
				}
				else
				{
					if (!ParseFirstChoiceObjectUtf8(JsonBytes, Pos, OutReasoningUtf8, OutContentUtf8)) return false;
					SkipJsonWhitespaceBytes(JsonBytes, Pos);
					while (Pos < JsonBytes.Num() && JsonBytes[Pos] == ',')
					{
						++Pos;
						if (!SkipJsonValueBytes(JsonBytes, Pos)) return false;
						SkipJsonWhitespaceBytes(JsonBytes, Pos);
					}
					if (Pos >= JsonBytes.Num() || JsonBytes[Pos] != ']') return false;
					++Pos;
				}
			}
			else
			{
				if (!SkipJsonValueBytes(JsonBytes, Pos)) return false;
			}

			SkipJsonWhitespaceBytes(JsonBytes, Pos);
			if (Pos >= JsonBytes.Num()) return false;
			if (JsonBytes[Pos] == ',')
			{
				++Pos;
				continue;
			}
			if (JsonBytes[Pos] == '}')
			{
				++Pos;
				return true;
			}
			return false;
		}

		return false;
	}

	static TConstArrayView<uint8> TrimAsciiWhitespaceView(TConstArrayView<uint8> View)
	{
		int32 Start = 0;
		int32 End = View.Num();
		while (Start < End && IsAsciiSpace(View[Start]))
		{
			++Start;
		}
		while (End > Start && IsAsciiSpace(View[End - 1]))
		{
			--End;
		}
		return View.Slice(Start, End - Start);
	}

	static bool StartsWithAsciiPrefix(TConstArrayView<uint8> View, const ANSICHAR* Prefix)
	{
		const int32 Len = FCStringAnsi::Strlen(Prefix);
		if (View.Num() < Len) return false;
		return FMemory::Memcmp(View.GetData(), Prefix, Len) == 0;
	}

	static bool EqualsAsciiView(TConstArrayView<uint8> View, const ANSICHAR* Literal)
	{
		const int32 Len = FCStringAnsi::Strlen(Literal);
		if (View.Num() != Len) return false;
		return FMemory::Memcmp(View.GetData(), Literal, Len) == 0;
	}

	static FString DecodeUtf8BufferToString(const TArray<uint8>& Utf8Bytes)
	{
		if (Utf8Bytes.IsEmpty()) return FString();
		const FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Utf8Bytes.GetData()), Utf8Bytes.Num());
		return FString(Converter.Length(), Converter.Get());
	}

	static FString StripThinkBlocksAndExtractReasoning(const FString& RawText, FString& OutExtractedThink)
	{
		return FEGA_SchemaCompiler::ExtractCleanJsonObjectText(
			RawText,
			&OutExtractedThink,
			/*bPreserveLeadingThinkTag=*/false);
	}

	static void AppendBoundedDiagnosticBytes(
		TArray<uint8>& InOutDiagnosticBytes,
		TConstArrayView<uint8> SourceBytes,
		int32 MaxBytes)
	{
		if (SourceBytes.IsEmpty() || InOutDiagnosticBytes.Num() >= MaxBytes) return;
		const int32 Remaining = MaxBytes - InOutDiagnosticBytes.Num();
		const int32 BytesToCopy = FMath::Min(Remaining, SourceBytes.Num());
		if (BytesToCopy > 0) InOutDiagnosticBytes.Append(SourceBytes.GetData(), BytesToCopy);
	}

	static const UScriptStruct* ResolveSchemaStructForTask(EEGA_InferenceTaskKind TaskKind, FString& OutSchemaName)
	{
		switch (TaskKind)
		{
		case EEGA_InferenceTaskKind::ActorStream:
			OutSchemaName = TEXT("EGA_ActorStreamOutput");
			return FEGA_ActorStreamOutput::StaticStruct();
		case EEGA_InferenceTaskKind::MemoryConsolidation:
			OutSchemaName = TEXT("EGA_MemoryConsolidationOutput");
			return FEGA_MemoryConsolidationOutput::StaticStruct();
		case EEGA_InferenceTaskKind::DirectorBatch:
			OutSchemaName = TEXT("EGA_DirectorBatchOutput");
			return FEGA_DirectorBatchOutput::StaticStruct();
		case EEGA_InferenceTaskKind::AutonomousPlan:
			OutSchemaName = TEXT("EGA_AutonomousPlanOutput");
			return FEGA_AutonomousPlanOutput::StaticStruct();
		case EEGA_InferenceTaskKind::PeerDialogueTurn:
			OutSchemaName = TEXT("EGA_PeerDialogueTurnOutput");
			return FEGA_PeerDialogueTurnOutput::StaticStruct();
		case EEGA_InferenceTaskKind::ReActStep:
			OutSchemaName = TEXT("EGA_ReActStepOutput");
			return FEGA_ReActStepOutput::StaticStruct();
		default:
			OutSchemaName = TEXT("EGA_ActorStreamOutput");
			return FEGA_ActorStreamOutput::StaticStruct();
		}
	}

	static FString CleanTrimmedUrl(const FString& RawUrl)
	{
		FString Clean = RawUrl.TrimStartAndEnd();
		while (Clean.EndsWith(TEXT("/")))
		{
			Clean.LeftChopInline(1, EAllowShrinking::No);
		}
		return Clean;
	}

	static FString StripKnownOpenAISuffix(const FString& InCleanUrl)
	{
		FString Root = CleanTrimmedUrl(InCleanUrl);
		static const TCHAR* KnownSuffixes[] = {
			TEXT("/v1/chat/completions"),
			TEXT("/chat/completions"),
			TEXT("/v1/models"),
			TEXT("/models"),
			TEXT("/v1")
		};
		for (const TCHAR* Suffix : KnownSuffixes)
		{
			if (Root.EndsWith(Suffix, ESearchCase::IgnoreCase))
			{
				Root.LeftChopInline(FCString::Strlen(Suffix), EAllowShrinking::No);
				break;
			}
		}
		return CleanTrimmedUrl(Root);
	}

	static FString DeriveSystem1UrlForLeaf(const FString& RawOverrideUrl, const FString& ApiBaseUrl, const TCHAR* TargetLeaf)
	{
		const FString OverrideClean = CleanTrimmedUrl(RawOverrideUrl);
		if (!OverrideClean.IsEmpty())
		{
			if (OverrideClean.EndsWith(TEXT("/system1/evaluate"), ESearchCase::IgnoreCase))
			{
				return FCString::Stricmp(TargetLeaf, TEXT("evaluate")) == 0
					? OverrideClean
					: (OverrideClean.Left(OverrideClean.Len() - 8) + TargetLeaf);
			}
			if (OverrideClean.EndsWith(TEXT("/system1/health"), ESearchCase::IgnoreCase))
			{
				return FCString::Stricmp(TargetLeaf, TEXT("health")) == 0
					? OverrideClean
					: (OverrideClean.Left(OverrideClean.Len() - 6) + TargetLeaf);
			}
			if (OverrideClean.EndsWith(TEXT("/system1"), ESearchCase::IgnoreCase))
			{
				return OverrideClean + TEXT("/") + TargetLeaf;
			}
			if (OverrideClean.EndsWith(TEXT("/evaluate"), ESearchCase::IgnoreCase))
			{
				return FCString::Stricmp(TargetLeaf, TEXT("evaluate")) == 0
					? OverrideClean
					: (OverrideClean.Left(OverrideClean.Len() - 8) + TargetLeaf);
			}
			if (OverrideClean.EndsWith(TEXT("/health"), ESearchCase::IgnoreCase))
			{
				return FCString::Stricmp(TargetLeaf, TEXT("health")) == 0
					? OverrideClean
					: (OverrideClean.Left(OverrideClean.Len() - 6) + TargetLeaf);
			}
			const FString StrippedOverride = StripKnownOpenAISuffix(OverrideClean);
			if (StrippedOverride.IsEmpty()) return FString();
			return StrippedOverride + TEXT("/system1/") + TargetLeaf;
		}

		const FString Root = StripKnownOpenAISuffix(ApiBaseUrl);
		if (Root.IsEmpty()) return FString();
		return Root + TEXT("/system1/") + TargetLeaf;
	}

	static FString EnsureOpenAIV1BasePath(const FString& CleanBase)
	{
		if (CleanBase.IsEmpty()) return FString();
		const int32 SchemeIdx = CleanBase.Find(TEXT("://"), ESearchCase::CaseSensitive);
		const int32 PathSearchStart = (SchemeIdx != INDEX_NONE) ? (SchemeIdx + 3) : 0;
		const int32 FirstSlashAfterHost = CleanBase.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, PathSearchStart);
		if (FirstSlashAfterHost == INDEX_NONE)
		{
			return CleanBase + TEXT("/v1");
		}
		return CleanBase;
	}

	static FString BuildChatCompletionsUrl(const FString& ApiBaseUrl)
	{
		const FString CleanBase = CleanTrimmedUrl(ApiBaseUrl);
		if (CleanBase.IsEmpty()) return FString();
		if (CleanBase.EndsWith(TEXT("/chat/completions"), ESearchCase::IgnoreCase)) return CleanBase;
		return EnsureOpenAIV1BasePath(CleanBase) + TEXT("/chat/completions");
	}

	static bool IsLocalhostEndpointUrl(const FString& Url)
	{
		return Url.Contains(TEXT("://127.0.0.1"), ESearchCase::IgnoreCase)
			|| Url.Contains(TEXT("://localhost"), ESearchCase::IgnoreCase)
			|| Url.Contains(TEXT("://[::1]"), ESearchCase::IgnoreCase);
	}

	static void ApplyAuthAndTunnelHeaders(
		const FHttpRequestRef& HttpReq,
		const FString& TargetUrl,
		const FString& ApiKey,
		const FEGA_FeatureConfig& Config)
	{
		if (!ApiKey.IsEmpty())
		{
			HttpReq->SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *ApiKey));
		}
		if (Config.CloudEndpoint.bInjectNgrokSkipWarningHeader
			&& TargetUrl.Contains(TEXT("ngrok"), ESearchCase::IgnoreCase))
		{
			HttpReq->SetHeader(TEXT("ngrok-skip-browser-warning"), TEXT("true"));
		}
	}

	static bool IsHtmlInterstitialResponse(const FHttpResponsePtr& Response, const FString& Body)
	{
		if (Response.IsValid())
		{
			const FString ContentType = Response->GetContentType();
			if (ContentType.Contains(TEXT("text/html"), ESearchCase::IgnoreCase)) return true;
		}
		const FString Trimmed = Body.TrimStartAndEnd();
		return Trimmed.StartsWith(TEXT("<!DOCTYPE"), ESearchCase::IgnoreCase)
			|| Trimmed.StartsWith(TEXT("<html"), ESearchCase::IgnoreCase);
	}

	template <typename TEnum>
	static TEnum ParseEnumLiteralCaseInsensitive(const FString& RawValue, TEnum DefaultValue)
	{
		const FString Trimmed = RawValue.TrimStartAndEnd();
		if (Trimmed.IsEmpty()) return DefaultValue;
		const UEnum* EnumObj = StaticEnum<TEnum>();
		if (!EnumObj) return DefaultValue;

		const int32 NumEntries = EnumObj->NumEnums();
		for (int32 Idx = 0; Idx < NumEntries; ++Idx)
		{
			const FString EntryName = EnumObj->GetNameStringByIndex(Idx);
			if (EntryName.EndsWith(TEXT("_MAX"), ESearchCase::CaseSensitive)) continue;
			if (EntryName.Equals(Trimmed, ESearchCase::IgnoreCase))
			{
				return static_cast<TEnum>(EnumObj->GetValueByIndex(Idx));
			}
		}
		return DefaultValue;
	}
}

UEGA_InferencePoolSubsystem::FActiveInferenceSlot::FActiveInferenceSlot() = default;
UEGA_InferencePoolSubsystem::FActiveInferenceSlot::~FActiveInferenceSlot() = default;

UEGA_InferencePoolSubsystem::UEGA_InferencePoolSubsystem() = default;
UEGA_InferencePoolSubsystem::~UEGA_InferencePoolSubsystem() = default;

UEGA_InferencePoolSubsystem* UEGA_InferencePoolSubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	if (const UGameInstance* DirectGI = Cast<UGameInstance>(WorldContextObject)) return DirectGI->GetSubsystem<UEGA_InferencePoolSubsystem>();

	const UWorld* World = GEngine
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
		: WorldContextObject->GetWorld();
	if (!IsValid(World)) return nullptr;

	UGameInstance* OwningGI = World->GetGameInstance();
	if (!IsValid(OwningGI)) return nullptr;
	return OwningGI->GetSubsystem<UEGA_InferencePoolSubsystem>();
}

bool UEGA_InferencePoolSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Super::ShouldCreateSubsystem(Outer);
}

void UEGA_InferencePoolSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	bShuttingDown.store(false, std::memory_order_release);
	CachedWeakSelf = this;
	WorkerBridge = MakeShared<FHttpStreamWorkerBridge, ESPMode::ThreadSafe>();
	WorkerBridge->OwningSubsystem = this;
	TotalDispatchedCount = 0;
	NextEnqueueSequence = 1;
	bBackendConnectionFaultActive = false;
	LastBackendConnectionFault = FEGA_BackendConnectionFaultEvent();

	if (UGameInstance* GI = GetGameInstance())
	{
		EGA_InferencePoolInternal::EnsurePromptInspectorSessionForWorld(GI->GetWorld());
	}

	if (!IConsoleManager::Get().FindConsoleObject(TEXT("EGA.SimulateConnectionFault")))
	{
		const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
		SimulateConnectionFaultConsoleCmd = IConsoleManager::Get().RegisterConsoleCommand(
			TEXT("EGA.SimulateConnectionFault"),
			TEXT("Simulates a live LLM backend connection fault to test emergency SaveGame, world pause, and recovery popup. Args: [Agy|Colab|APIKey] [ConnectionLost|Auth|Quota|Timeout|Crash|Unavailable]"),
			FConsoleCommandWithArgsDelegate::CreateLambda([WeakSelf](const TArray<FString>& Args)
			{
				UEGA_InferencePoolSubsystem* TargetPool = WeakSelf.Get();
				if (!IsValid(TargetPool) && GEngine)
				{
					for (const FWorldContext& WorldCtx : GEngine->GetWorldContexts())
					{
						if (UWorld* World = WorldCtx.World(); IsValid(World) && (World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Game))
						{
							TargetPool = UEGA_InferencePoolSubsystem::Get(World);
							if (IsValid(TargetPool)) break;
						}
					}
				}
				if (!IsValid(TargetPool))
				{
					UE_LOG(LogEGA, Warning, TEXT("[EGA.SimulateConnectionFault] No active UEGA_InferencePoolSubsystem found."));
					return;
				}

				const FString BackendArg = (Args.Num() > 0 && !Args[0].IsEmpty()) ? Args[0] : TEXT("Agy CLI");
				const FString KindArg = (Args.Num() > 1 && !Args[1].IsEmpty()) ? Args[1] : TEXT("ConnectionLost");

				FEGA_BackendConnectionFaultEvent SimEvent;
				if (BackendArg.Contains(TEXT("colab"), ESearchCase::IgnoreCase)) SimEvent.BackendLabel = TEXT("Colab");
				else if (BackendArg.Contains(TEXT("api"), ESearchCase::IgnoreCase) || BackendArg.Contains(TEXT("key"), ESearchCase::IgnoreCase)) SimEvent.BackendLabel = TEXT("API Key");
				else SimEvent.BackendLabel = TEXT("Agy CLI");

				if (KindArg.Contains(TEXT("auth"), ESearchCase::IgnoreCase) || KindArg.Contains(TEXT("401")))
				{
					SimEvent.FaultKind = EEGA_BackendConnectionFaultKind::AuthOrApiKeyError;
					SimEvent.HttpStatusCode = 401;
					SimEvent.SanitizedErrorDetail = TEXT("Simulated HTTP 401 Unauthorized / API key or login expired.");
				}
				else if (KindArg.Contains(TEXT("quota"), ESearchCase::IgnoreCase) || KindArg.Contains(TEXT("429")))
				{
					SimEvent.FaultKind = EEGA_BackendConnectionFaultKind::QuotaOrRateLimit;
					SimEvent.HttpStatusCode = 429;
					SimEvent.SanitizedErrorDetail = TEXT("Simulated HTTP 429 Quota exhausted / rate limit exceeded.");
				}
				else if (KindArg.Contains(TEXT("time"), ESearchCase::IgnoreCase))
				{
					SimEvent.FaultKind = EEGA_BackendConnectionFaultKind::Timeout;
					SimEvent.HttpStatusCode = 504;
					SimEvent.SanitizedErrorDetail = TEXT("Simulated upstream LLM request timeout.");
				}
				else if (KindArg.Contains(TEXT("crash"), ESearchCase::IgnoreCase))
				{
					SimEvent.FaultKind = EEGA_BackendConnectionFaultKind::ProcessCrashed;
					SimEvent.SanitizedErrorDetail = TEXT("Simulated agy acp process exited unexpectedly.");
				}
				else if (KindArg.Contains(TEXT("unavail"), ESearchCase::IgnoreCase) || KindArg.Contains(TEXT("502")) || KindArg.Contains(TEXT("530")))
				{
					SimEvent.FaultKind = EEGA_BackendConnectionFaultKind::EndpointUnavailable;
					SimEvent.HttpStatusCode = 502;
					SimEvent.SanitizedErrorDetail = TEXT("Simulated HTTP 502 Bad Gateway / Colab tunnel unavailable.");
				}
				else
				{
					SimEvent.FaultKind = EEGA_BackendConnectionFaultKind::ConnectionLost;
					SimEvent.SanitizedErrorDetail = TEXT("Simulated live LLM transport EOF / connection lost.");
				}

				SimEvent.AffectedNPCId = FName(TEXT("SimulatedFault"));
				TargetPool->ReportBackendConnectionFault(SimEvent);
			}),
			ECVF_Default);
	}
}

void UEGA_InferencePoolSubsystem::Deinitialize()
{
	bShuttingDown.store(true, std::memory_order_release);

	if (SimulateConnectionFaultConsoleCmd)
	{
		IConsoleManager::Get().UnregisterConsoleObject(SimulateConnectionFaultConsoleCmd);
		SimulateConnectionFaultConsoleCmd = nullptr;
	}
	bBackendConnectionFaultActive = false;

	if (WorkerBridge.IsValid())
	{
		FScopeLock BridgeLock(&WorkerBridge->Mutex);
		WorkerBridge->OwningSubsystem = nullptr;
	}

	CancelAllRequests();

	{
		FScopeLock QueueLock(&CallbackQueueMutex);
		PendingGameThreadCallbacks.Reset();
	}

	CustomLLMBackend = nullptr;
	MockInferenceDispatch.Unbind();
	{
		FScopeLock Lock(&StateMutex);
		OriginBoundApiKeys.Reset();
	}
	AuthorityOverrideForTesting.Reset();
	WorkerBridge.Reset();
	CachedWeakSelf.Reset();

	Super::Deinitialize();
}

void UEGA_InferencePoolSubsystem::SetCustomLLMBackend(TScriptInterface<IEGA_LLMBackendPort> InBackend)
{
	FScopeLock Lock(&StateMutex);
	CustomLLMBackend = InBackend;
}

void UEGA_InferencePoolSubsystem::ClearCustomLLMBackend()
{
	FScopeLock Lock(&StateMutex);
	CustomLLMBackend = nullptr;
}

void UEGA_InferencePoolSubsystem::SetMockInferenceDispatch(FOnMockInferenceDispatch InMockDispatch)
{
	FScopeLock Lock(&StateMutex);
	MockInferenceDispatch = MoveTemp(InMockDispatch);
}

void UEGA_InferencePoolSubsystem::ClearMockInferenceDispatch()
{
	FScopeLock Lock(&StateMutex);
	MockInferenceDispatch.Unbind();
}

bool UEGA_InferencePoolSubsystem::HasMockInferenceDispatch() const
{
	FScopeLock Lock(&StateMutex);
	return MockInferenceDispatch.IsBound();
}

bool UEGA_InferencePoolSubsystem::HasPoolAuthority() const
{
	if (AuthorityOverrideForTesting.IsSet()) return AuthorityOverrideForTesting.GetValue();

	const UGameInstance* GI = GetGameInstance();
	const UWorld* World = GI ? GI->GetWorld() : nullptr;
	if (World && World->GetNetMode() == NM_Client) return false;
	return true;
}

void UEGA_InferencePoolSubsystem::SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride)
{
	AuthorityOverrideForTesting = InAuthorityOverride;
}

FString UEGA_InferencePoolSubsystem::NormalizeEndpointOrigin(const FString& InUrl)
{
	const FString Trimmed = InUrl.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || Trimmed.Contains(TEXT(" ")) || Trimmed.Contains(TEXT("\t")) || Trimmed.Contains(TEXT("\r")) || Trimmed.Contains(TEXT("\n")))
	{
		return FString();
	}

	const int32 SchemeIdx = Trimmed.Find(TEXT("://"), ESearchCase::CaseSensitive);
	if (SchemeIdx <= 0) return FString();

	const FString Scheme = Trimmed.Left(SchemeIdx).ToLower();
	if (Scheme != TEXT("http") && Scheme != TEXT("https")) return FString();

	FString Remainder = Trimmed.Mid(SchemeIdx + 3);
	int32 PathSlashIdx = INDEX_NONE;
	if (Remainder.FindChar(TEXT('/'), PathSlashIdx)) Remainder.LeftInline(PathSlashIdx);
	int32 QueryIdx = INDEX_NONE;
	if (Remainder.FindChar(TEXT('?'), QueryIdx)) Remainder.LeftInline(QueryIdx);
	int32 FragIdx = INDEX_NONE;
	if (Remainder.FindChar(TEXT('#'), FragIdx)) Remainder.LeftInline(FragIdx);

	// Strip optional userinfo (`user:pass@host`) if present
	int32 AtIdx = INDEX_NONE;
	if (Remainder.FindLastChar(TEXT('@'), AtIdx)) Remainder = Remainder.Mid(AtIdx + 1);
	if (Remainder.IsEmpty()) return FString();

	FString HostLower;
	int32 Port = (Scheme == TEXT("https")) ? 443 : 80;

	if (Remainder.StartsWith(TEXT("[")))
	{
		int32 CloseBracketIdx = INDEX_NONE;
		if (!Remainder.FindChar(TEXT(']'), CloseBracketIdx) || CloseBracketIdx <= 1) return FString();
		HostLower = Remainder.Left(CloseBracketIdx + 1).ToLower();
		const FString AfterBracket = Remainder.Mid(CloseBracketIdx + 1);
		if (!AfterBracket.IsEmpty())
		{
			if (!AfterBracket.StartsWith(TEXT(":"))) return FString();
			const FString PortStr = AfterBracket.Mid(1);
			if (PortStr.IsEmpty() || !PortStr.IsNumeric()) return FString();
			Port = FCString::Atoi(*PortStr);
			if (Port <= 0 || Port > 65535) return FString();
		}
	}
	else
	{
		int32 ColonIdx = INDEX_NONE;
		if (Remainder.FindChar(TEXT(':'), ColonIdx))
		{
			HostLower = Remainder.Left(ColonIdx).ToLower();
			const FString PortStr = Remainder.Mid(ColonIdx + 1);
			if (PortStr.IsEmpty() || !PortStr.IsNumeric()) return FString();
			Port = FCString::Atoi(*PortStr);
			if (Port <= 0 || Port > 65535) return FString();
		}
		else
		{
			HostLower = Remainder.ToLower();
		}
	}

	if (HostLower.IsEmpty()) return FString();
	return FString::Printf(TEXT("%s://%s:%d"), *Scheme, *HostLower, Port);
}

void UEGA_InferencePoolSubsystem::SetRuntimeApiKeyOverrideForEndpoint(const FString& EndpointUrl, const FString& InTransientApiKey)
{
	const FString Origin = NormalizeEndpointOrigin(EndpointUrl);
	if (Origin.IsEmpty()) return;

	FScopeLock Lock(&StateMutex);
	OriginBoundApiKeys.Add(Origin, InTransientApiKey.TrimStartAndEnd());
}

void UEGA_InferencePoolSubsystem::SetRuntimeApiKeyOverride(const FString& InTransientApiKey)
{
	const FString ActiveUrl = UEGA_DeveloperSettings::GetActiveConfig().CloudEndpoint.ApiBaseUrl;
	SetRuntimeApiKeyOverrideForEndpoint(ActiveUrl, InTransientApiKey);
}

void UEGA_InferencePoolSubsystem::ClearRuntimeApiKeyOverride()
{
	FScopeLock Lock(&StateMutex);
	OriginBoundApiKeys.Reset();
}

FString UEGA_InferencePoolSubsystem::ResolveEffectiveApiKeyForUrl(const FString& TargetUrl, const FEGA_FeatureConfig& Config) const
{
	const FString TargetOrigin = NormalizeEndpointOrigin(TargetUrl);
	if (TargetOrigin.IsEmpty()) return FString();

	bool bHasAnyOriginBoundKeys = false;
	{
		FScopeLock Lock(&StateMutex);
		if (const FString* BoundKey = OriginBoundApiKeys.Find(TargetOrigin))
		{
			return *BoundKey;
		}
		bHasAnyOriginBoundKeys = !OriginBoundApiKeys.IsEmpty();
	}

	// Never leak OS environment credentials across switched origins once explicit origin-bound credentials exist,
	// or across cross-origin overrides that do not match the configured CloudEndpoint.ApiBaseUrl origin!
	const FString ConfiguredOrigin = NormalizeEndpointOrigin(Config.CloudEndpoint.ApiBaseUrl);
	const FString DefaultConfiguredOrigin = UEGA_DeveloperSettings::Get()
		? NormalizeEndpointOrigin(UEGA_DeveloperSettings::Get()->DefaultConfig.CloudEndpoint.ApiBaseUrl)
		: FString();
	if (bHasAnyOriginBoundKeys && TargetOrigin != DefaultConfiguredOrigin)
	{
		return FString();
	}
	if (!ConfiguredOrigin.IsEmpty() && TargetOrigin != ConfiguredOrigin)
	{
		return FString();
	}

	if (Config.CloudEndpoint.ApiKeyEnvVarName.IsEmpty()) return FString();
	return FPlatformMisc::GetEnvironmentVariable(*Config.CloudEndpoint.ApiKeyEnvVarName).TrimStartAndEnd();
}

FString UEGA_InferencePoolSubsystem::ResolveEffectiveApiKey(const FEGA_FeatureConfig& Config) const
{
	return ResolveEffectiveApiKeyForUrl(Config.CloudEndpoint.ApiBaseUrl, Config);
}

int32 UEGA_InferencePoolSubsystem::GetEffectiveMaxKVSlots() const
{
	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	return FMath::Clamp(Config.CoreAndTier.MaxConcurrentKVSlots, 1, 8);
}

int32 UEGA_InferencePoolSubsystem::GetActiveSlotCount() const
{
	FScopeLock Lock(&StateMutex);
	return ActiveSlots.Num();
}

int32 UEGA_InferencePoolSubsystem::GetQueuedRequestCount() const
{
	FScopeLock Lock(&StateMutex);
	return WaitingQueue.Num();
}

bool UEGA_InferencePoolSubsystem::IsRequestActive(FGuid RequestId) const
{
	if (!RequestId.IsValid()) return false;
	FScopeLock Lock(&StateMutex);
	return ActiveSlots.Contains(RequestId);
}

bool UEGA_InferencePoolSubsystem::IsRequestQueued(FGuid RequestId) const
{
	if (!RequestId.IsValid()) return false;
	FScopeLock Lock(&StateMutex);
	for (const FQueuedInferenceEntry& Entry : WaitingQueue)
	{
		if (Entry.Request.RequestId == RequestId) return true;
	}
	return false;
}

int32 UEGA_InferencePoolSubsystem::GetTotalDispatchedRequestCount() const
{
	FScopeLock Lock(&StateMutex);
	return TotalDispatchedCount;
}

void UEGA_InferencePoolSubsystem::SetAttentionFocusMode(EEGA_AttentionFocusMode NewMode)
{
	bool bShouldPump = false;
	{
		FScopeLock Lock(&StateMutex);
		if (AttentionFocusMode == NewMode) return;
		AttentionFocusMode = NewMode;
		bShouldPump = (NewMode == EEGA_AttentionFocusMode::AmbientWorldFocus);
	}

	if (bShouldPump)
	{
		TArray<TFunction<void()>> LaunchCallbacks;
		PumpFairScheduler(LaunchCallbacks);
		if (!LaunchCallbacks.IsEmpty())
		{
			DispatchOrQueueCallbacks(MoveTemp(LaunchCallbacks));
		}
	}
}

EEGA_AttentionFocusMode UEGA_InferencePoolSubsystem::GetAttentionFocusMode() const
{
	FScopeLock Lock(&StateMutex);
	return AttentionFocusMode;
}

int32 UEGA_InferencePoolSubsystem::GetPausedBackgroundQueueCount() const
{
	FScopeLock Lock(&StateMutex);
	if (AttentionFocusMode != EEGA_AttentionFocusMode::PlayerDialogueFocus) return 0;

	int32 Count = 0;
	for (const FQueuedInferenceEntry& Entry : WaitingQueue)
	{
		if (Entry.Request.Priority == EEGA_InferencePriority::BackgroundConsolidation
			|| Entry.Request.TaskKind == EEGA_InferenceTaskKind::AutonomousPlan
			|| Entry.Request.TaskKind == EEGA_InferenceTaskKind::PeerDialogueTurn)
		{
			++Count;
		}
	}
	return Count;
}

EEGA_InferencePriority UEGA_InferencePoolSubsystem::MapCognitiveLODToPriority(EEGA_CognitiveLOD LOD)
{
	switch (LOD)
	{
	case EEGA_CognitiveLOD::LOD0_HeroFocus:
		return EEGA_InferencePriority::LOD0_HeroFocus;
	case EEGA_CognitiveLOD::LOD1_DirectorBystander:
		return EEGA_InferencePriority::LOD1_DirectorBystander;
	case EEGA_CognitiveLOD::LOD2_SymbolicBackground:
	case EEGA_CognitiveLOD::LOD3_MassCrowd:
	case EEGA_CognitiveLOD::LOD_SleepIdleQueue:
	default:
		return EEGA_InferencePriority::BackgroundConsolidation;
	}
}

FName UEGA_InferencePoolSubsystem::NormalizeSubjectScheduleKey(FName RawSubjectKey)
{
	static const FName DefaultSubjectKey(TEXT("__EGA_GlobalSystemSubject__"));
	return RawSubjectKey.IsNone() ? DefaultSubjectKey : RawSubjectKey;
}

int32 UEGA_InferencePoolSubsystem::GetPriorityTierIndex(EEGA_InferencePriority Priority)
{
	switch (Priority)
	{
	case EEGA_InferencePriority::LOD0_HeroFocus: return 0;
	case EEGA_InferencePriority::LOD1_DirectorBystander: return 1;
	case EEGA_InferencePriority::BackgroundConsolidation:
	default: return 2;
	}
}

void UEGA_InferencePoolSubsystem::RecordSubjectDispatchedLocked(EEGA_InferencePriority Priority, FName NormalizedSubjectKey)
{
	const int32 TierIdx = GetPriorityTierIndex(Priority);
	TArray<FName>& History = SubjectDispatchOrderByPriority[TierIdx];
	History.RemoveSingle(NormalizedSubjectKey);
	History.Add(NormalizedSubjectKey);
	if (History.Num() > 64)
	{
		History.RemoveAt(0, History.Num() - 64, EAllowShrinking::No);
	}
}

int32 UEGA_InferencePoolSubsystem::SelectNextQueuedEntryIndexLocked() const
{
	if (WaitingQueue.IsEmpty()) return INDEX_NONE;

	const bool bPauseBackgroundForPlayer = (AttentionFocusMode == EEGA_AttentionFocusMode::PlayerDialogueFocus);

	for (int32 TierIdx = 0; TierIdx < 3; ++TierIdx)
	{
		const TArray<FName>& DispatchHistory = SubjectDispatchOrderByPriority[TierIdx];
		int32 BestQueueIdx = INDEX_NONE;
		int32 BestRecencyRank = MAX_int32;
		uint64 BestSequence = MAX_uint64;

		for (int32 QueueIdx = 0; QueueIdx < WaitingQueue.Num(); ++QueueIdx)
		{
			const FQueuedInferenceEntry& Entry = WaitingQueue[QueueIdx];
			if (GetPriorityTierIndex(Entry.Request.Priority) != TierIdx) continue;
			if (bPauseBackgroundForPlayer)
			{
				if (Entry.Request.TaskKind == EEGA_InferenceTaskKind::AutonomousPlan
					|| Entry.Request.TaskKind == EEGA_InferenceTaskKind::PeerDialogueTurn)
				{
					continue;
				}
				// Pause Tier 2 background work under PlayerDialogueFocus, but NEVER pause direct ActorStream dialogue turns.
				if (TierIdx == 2 && Entry.Request.TaskKind != EEGA_InferenceTaskKind::ActorStream)
				{
					continue;
				}
			}

			const FName SubjectKey = NormalizeSubjectScheduleKey(Entry.Request.SubjectKey);
			const int32 HistoryPos = DispatchHistory.Find(SubjectKey);
			// Subjects never dispatched before get rank -1 (highest fairness priority), otherwise older history index wins!
			const int32 RecencyRank = (HistoryPos == INDEX_NONE) ? -1 : HistoryPos;

			if (BestQueueIdx == INDEX_NONE
				|| RecencyRank < BestRecencyRank
				|| (RecencyRank == BestRecencyRank && Entry.EnqueueSequence < BestSequence))
			{
				BestQueueIdx = QueueIdx;
				BestRecencyRank = RecencyRank;
				BestSequence = Entry.EnqueueSequence;
			}
		}

		if (BestQueueIdx != INDEX_NONE) return BestQueueIdx;
	}

	return INDEX_NONE;
}

void UEGA_InferencePoolSubsystem::MarkRequestFinishedIdLocked(const FGuid& RequestId)
{
	if (!RequestId.IsValid()) return;
	if (RecentlyFinishedRequestIds.Contains(RequestId)) return;
	RecentlyFinishedRequestIds.Add(RequestId);
	if (RecentlyFinishedRequestIds.Num() > 256)
	{
		RecentlyFinishedRequestIds.RemoveAt(0, RecentlyFinishedRequestIds.Num() - 256, EAllowShrinking::No);
	}
}

bool UEGA_InferencePoolSubsystem::WasRequestRecentlyFinishedLocked(const FGuid& RequestId) const
{
	return RequestId.IsValid() && RecentlyFinishedRequestIds.Contains(RequestId);
}

bool UEGA_InferencePoolSubsystem::TryGetActiveSlotNPCInfo(
	const FGuid& RequestId,
	FName& OutNPCId,
	EEGA_InferenceTaskKind& OutTaskKind) const
{
	OutNPCId = NAME_None;
	OutTaskKind = EEGA_InferenceTaskKind::ActorStream;
	if (!RequestId.IsValid()) return false;

	FScopeLock Lock(&StateMutex);
	if (const TUniquePtr<FActiveInferenceSlot>* FoundSlot = ActiveSlots.Find(RequestId); FoundSlot && FoundSlot->IsValid())
	{
		OutNPCId = (*FoundSlot)->Request.NPCId;
		OutTaskKind = (*FoundSlot)->Request.TaskKind;
		return !OutNPCId.IsNone();
	}
	for (const FQueuedInferenceEntry& Queued : WaitingQueue)
	{
		if (Queued.Request.RequestId == RequestId)
		{
			OutNPCId = Queued.Request.NPCId;
			OutTaskKind = Queued.Request.TaskKind;
			return !OutNPCId.IsNone();
		}
	}
	return false;
}

FEGA_LLMChatRequest UEGA_InferencePoolSubsystem::BuildCompiledChatRequest(
	const FEGA_InferencePoolRequest& PoolRequest,
	const FEGA_FeatureConfig& Config) const
{
	FEGA_LLMChatRequest ChatReq;
	ChatReq.RequestId = PoolRequest.RequestId;
	ChatReq.SystemPrompt = PoolRequest.SystemPrompt;
	ChatReq.UserPrompt = PoolRequest.UserPrompt;
	const int32 DefaultMaxTokens = FMath::Clamp(Config.CloudEndpoint.MaxCompletionTokens, 64, 16384);
	ChatReq.MaxTokens = (PoolRequest.MaxTokens > 0) ? FMath::Max(16, PoolRequest.MaxTokens) : DefaultMaxTokens;
	ChatReq.bStream = PoolRequest.bStream;

	FString SchemaName;
	const UScriptStruct* ContractStruct = EGA_InferencePoolInternal::ResolveSchemaStructForTask(PoolRequest.TaskKind, SchemaName);
	ChatReq.SchemaName = SchemaName;
	if (Config.CloudEndpoint.bUseStructuredOutputsJsonSchema)
	{
		ChatReq.JsonSchemaString = PoolRequest.JsonSchemaOverride.IsEmpty()
			? FEGA_SchemaCompiler::CompileJsonSchema(ContractStruct, SchemaName, EEGA_SchemaFieldCase::SnakeCase)
			: PoolRequest.JsonSchemaOverride;
	}
	else
	{
		ChatReq.JsonSchemaString.Reset();
	}
	ChatReq.GbnfGrammarString = PoolRequest.GbnfGrammarOverride.IsEmpty()
		? FEGA_SchemaCompiler::CompileGBNFGrammar(ContractStruct, EEGA_SchemaFieldCase::SnakeCase)
		: PoolRequest.GbnfGrammarOverride;

	if (PoolRequest.Temperature >= 0.0f)
	{
		ChatReq.Temperature = PoolRequest.Temperature;
	}
	else
	{
		ChatReq.Temperature = (PoolRequest.TaskKind == EEGA_InferenceTaskKind::MemoryConsolidation)
			? Config.CloudEndpoint.MemoryTemperature
			: Config.CloudEndpoint.ActorTemperature;
	}

	ChatReq.TimeoutSeconds = (PoolRequest.TimeoutSeconds > 0.0f)
		? PoolRequest.TimeoutSeconds
		: Config.CloudEndpoint.RequestTimeoutSeconds;

	return ChatReq;
}

void UEGA_InferencePoolSubsystem::BindParserCallbacksForSlot(
	FActiveInferenceSlot& Slot,
	TArray<TFunction<void()>>*& ActiveCallbackCollectorPtr)
{
	const FGuid CapturedId = Slot.Request.RequestId;
	const FEGA_OnEarlyFieldReady PerReqEarly = Slot.Callbacks.OnEarlyFieldReady;
	const FEGA_OnPreSpeechEmbodimentReady PerReqEmbodiment = Slot.Callbacks.OnPreSpeechEmbodimentReady;
	const FEGA_OnSpeechSentenceChunk PerReqSentence = Slot.Callbacks.OnSpeechSentenceChunk;
	const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;

	Slot.StreamParser.OnEarlyFieldReady.BindLambda(
		[WeakSelf, &ActiveCallbackCollectorPtr, CapturedId, PerReqEarly](
			FName CanonicalFieldName,
			const FString& RawFieldValue,
			const FEGA_ActorStreamOutput& PartialOutput)
		{
			if (!ActiveCallbackCollectorPtr) return;
			const FString ValueCopy = RawFieldValue;
			const FEGA_ActorStreamOutput OutputCopy = PartialOutput;
			ActiveCallbackCollectorPtr->Add([WeakSelf, CapturedId, PerReqEarly, CanonicalFieldName, ValueCopy, OutputCopy]()
			{
				PerReqEarly.ExecuteIfBound(CanonicalFieldName, ValueCopy, OutputCopy);
				if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
				{
					Self->OnEarlyFieldReady.Broadcast(CapturedId, CanonicalFieldName, ValueCopy, OutputCopy);
				}
			});
		});

	Slot.StreamParser.OnPreSpeechEmbodimentReady.BindLambda(
		[WeakSelf, &ActiveCallbackCollectorPtr, CapturedId, PerReqEmbodiment](const FEGA_ActorStreamOutput& Snapshot)
		{
			if (!ActiveCallbackCollectorPtr) return;
			const FEGA_ActorStreamOutput SnapshotCopy = Snapshot;
			ActiveCallbackCollectorPtr->Add([WeakSelf, CapturedId, PerReqEmbodiment, SnapshotCopy]()
			{
				PerReqEmbodiment.ExecuteIfBound(SnapshotCopy);
				if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
				{
					Self->OnPreSpeechEmbodimentReady.Broadcast(CapturedId, SnapshotCopy);
				}
			});
		});

	Slot.StreamParser.OnSpeechSentenceChunk.BindLambda(
		[WeakSelf, &ActiveCallbackCollectorPtr, CapturedId, PerReqSentence](
			const FString& SentenceChunk,
			int32 SentenceIndex,
			bool bIsFinalFlush)
		{
			if (!ActiveCallbackCollectorPtr) return;
			const FString SentenceCopy = SentenceChunk;
			ActiveCallbackCollectorPtr->Add([WeakSelf, CapturedId, PerReqSentence, SentenceCopy, SentenceIndex, bIsFinalFlush]()
			{
				PerReqSentence.ExecuteIfBound(SentenceCopy, SentenceIndex, bIsFinalFlush);
				if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
				{
					Self->OnSpeechSentenceChunk.Broadcast(CapturedId, SentenceCopy, SentenceIndex, bIsFinalFlush);
				}
			});
		});
}

FGuid UEGA_InferencePoolSubsystem::SubmitInferenceRequest(
	const FEGA_InferencePoolRequest& Request,
	const FEGA_InferencePoolCallbacks& Callbacks)
{
	if (bShuttingDown.load(std::memory_order_acquire)) return FGuid();
	if (!HasPoolAuthority())
	{
		UE_LOG(LogEGA, Warning, TEXT("[EGA_InferencePoolSubsystem] SubmitInferenceRequest blocked on non-authoritative NM_Client (NPC=%s)."), *Request.NPCId.ToString());
		return FGuid();
	}

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	const bool bEngineActive = Config.CoreAndTier.bEnableEmergentAgentEngine && Config.CoreAndTier.ActiveTier != EEGA_HardwareTier::Tier0_PureStateTree;
	if (!bEngineActive) return FGuid();

	if (IsInGameThread() && !CachedWeakSelf.IsValid()) CachedWeakSelf = this;
	if (IsInGameThread() && !WorkerBridge.IsValid())
	{
		WorkerBridge = MakeShared<FHttpStreamWorkerBridge, ESPMode::ThreadSafe>();
		WorkerBridge->OwningSubsystem = this;
	}

	FEGA_InferencePoolRequest NormalizedRequest = Request;
	if (!NormalizedRequest.RequestId.IsValid()) NormalizedRequest.RequestId = FGuid::NewGuid();
	const FGuid AssignedId = NormalizedRequest.RequestId;

	TArray<TFunction<void()>> QueuedNotificationCallbacks;
	bool bShouldPumpNow = false;

	{
		FScopeLock Lock(&StateMutex);
		RecentlyFinishedRequestIds.RemoveSingle(AssignedId);

		const int32 MaxSlots = FMath::Clamp(Config.CoreAndTier.MaxConcurrentKVSlots, 1, 8);
		FQueuedInferenceEntry NewEntry;
		NewEntry.Request = MoveTemp(NormalizedRequest);
		NewEntry.Callbacks = Callbacks;
		NewEntry.EnqueueSequence = NextEnqueueSequence++;
		WaitingQueue.Add(MoveTemp(NewEntry));

		if (ActiveSlots.Num() >= MaxSlots)
		{
			const int32 QueuePosition = WaitingQueue.Num();
			const FEGA_OnRequestQueuedCallback PerReqQueued = Callbacks.OnQueuedWaitingForSlot;
			const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;

			QueuedNotificationCallbacks.Add([WeakSelf, AssignedId, QueuePosition, PerReqQueued]()
			{
				PerReqQueued.ExecuteIfBound(AssignedId, QueuePosition);
				if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
				{
					Self->OnRequestQueuedWaitingForSlot.Broadcast(AssignedId, QueuePosition);
				}
			});
		}
		else
		{
			bShouldPumpNow = true;
		}
	}

	if (!QueuedNotificationCallbacks.IsEmpty())
	{
		DispatchOrQueueCallbacks(MoveTemp(QueuedNotificationCallbacks));
	}

	if (bShouldPumpNow)
	{
		TArray<TFunction<void()>> LaunchCallbacks;
		PumpFairScheduler(LaunchCallbacks);
		if (!LaunchCallbacks.IsEmpty())
		{
			DispatchOrQueueCallbacks(MoveTemp(LaunchCallbacks));
		}
	}

	return AssignedId;
}

void UEGA_InferencePoolSubsystem::PumpFairScheduler(TArray<TFunction<void()>>& OutDeferredCallbacks)
{
	if (!IsInGameThread())
	{
		const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
		OutDeferredCallbacks.Add([WeakSelf]()
		{
			if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
			{
				TArray<TFunction<void()>> DeferredLaunchCallbacks;
				Self->PumpFairScheduler(DeferredLaunchCallbacks);
				if (!DeferredLaunchCallbacks.IsEmpty())
				{
					Self->DispatchOrQueueCallbacks(MoveTemp(DeferredLaunchCallbacks));
				}
			}
		});
		return;
	}

	if (!CachedWeakSelf.IsValid()) CachedWeakSelf = this;

	// Iterative re-entrancy guard: synchronous backends completing inline inside SubmitStreamingChatRequest
	// let the outer while(true) loop promote the next queued request without recursing down the GameThread stack.
	if (bIsPumpingScheduler) return;

	struct FScopedPumpGuard
	{
		bool& Flag;
		explicit FScopedPumpGuard(bool& InFlag) : Flag(InFlag) { Flag = true; }
		~FScopedPumpGuard() { Flag = false; }
	};
	FScopedPumpGuard PumpGuard(bIsPumpingScheduler);

	while (true)
	{
		const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
		const bool bEngineActive = Config.CoreAndTier.bEnableEmergentAgentEngine && Config.CoreAndTier.ActiveTier != EEGA_HardwareTier::Tier0_PureStateTree;
		if (!bEngineActive) return;

		const int32 MaxSlots = FMath::Clamp(Config.CoreAndTier.MaxConcurrentKVSlots, 1, 8);
		FQueuedInferenceEntry SelectedEntry;
		FEGA_LLMChatRequest CompiledChatRequest;
		TScriptInterface<IEGA_LLMBackendPort> BackendSnapshot;
		FOnMockInferenceDispatch MockSnapshot;
		FGuid SlotRequestId;

		{
			FScopeLock Lock(&StateMutex);
			if (ActiveSlots.Num() >= MaxSlots) return;

			const int32 NextIdx = SelectNextQueuedEntryIndexLocked();
			if (NextIdx == INDEX_NONE) return;

			SelectedEntry = MoveTemp(WaitingQueue[NextIdx]);
			WaitingQueue.RemoveAt(NextIdx, EAllowShrinking::No);

			SlotRequestId = SelectedEntry.Request.RequestId;
			RecordSubjectDispatchedLocked(
				SelectedEntry.Request.Priority,
				NormalizeSubjectScheduleKey(SelectedEntry.Request.SubjectKey));
			++TotalDispatchedCount;

			CompiledChatRequest = BuildCompiledChatRequest(SelectedEntry.Request, Config);
			BackendSnapshot = CustomLLMBackend;
			MockSnapshot = MockInferenceDispatch;

			TUniquePtr<FActiveInferenceSlot> NewSlot = MakeUnique<FActiveInferenceSlot>();
			NewSlot->Request = SelectedEntry.Request;
			NewSlot->Callbacks = SelectedEntry.Callbacks;
			NewSlot->CompiledChatRequest = CompiledChatRequest;
			NewSlot->BackendRequestId = SlotRequestId;
			NewSlot->StartTimeSeconds = FPlatformTime::Seconds();
			NewSlot->bEngineActiveSnapshot = bEngineActive;
			NewSlot->bUsedMockDispatch = MockSnapshot.IsBound();
			NewSlot->bUsedCustomBackend = !NewSlot->bUsedMockDispatch && (BackendSnapshot.GetInterface() != nullptr);
			if (NewSlot->bUsedCustomBackend)
			{
				NewSlot->LaunchingCustomBackend = BackendSnapshot;
			}

			if (NewSlot->Request.TaskKind == EEGA_InferenceTaskKind::ActorStream
				|| (NewSlot->Request.TaskKind == EEGA_InferenceTaskKind::ReActStep && NewSlot->Request.bStream))
			{
				BindParserCallbacksForSlot(*NewSlot, CurrentLockedCallbackSink);
			}

			ActiveSlots.Add(SlotRequestId, MoveTemp(NewSlot));
		}

		// Launch outside StateMutex so synchronous mock/custom backends can stream & complete re-entrantly without lock contention!
		if (MockSnapshot.IsBound())
		{
			const bool bMockAccepted = MockSnapshot.Execute(SelectedEntry.Request, CompiledChatRequest);
			if (!bMockAccepted)
			{
				CompleteSlotAndPromoteNext(SlotRequestId, false, false, TEXT("FOnMockInferenceDispatch rejected request."));
			}
			continue;
		}

		if (IEGA_LLMBackendPort* BackendPort = BackendSnapshot.GetInterface())
		{
			if (!BackendPort->IsBackendAvailable())
			{
				CompleteSlotAndPromoteNext(SlotRequestId, false, false, TEXT("Custom IEGA_LLMBackendPort reported unavailable."));
				continue;
			}

			const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
			const TWeakPtr<FHttpStreamWorkerBridge, ESPMode::ThreadSafe> WeakBridge = WorkerBridge;

			FEGA_OnLLMStreamChunk ChunkDelegate;
			ChunkDelegate.BindLambda([WeakSelf, WeakBridge, SlotRequestId](const FGuid& BackendId, FAnsiStringView Utf8Chunk)
			{
				(void)BackendId;
				const TConstArrayView<uint8> BytesView(reinterpret_cast<const uint8*>(Utf8Chunk.GetData()), Utf8Chunk.Len());
				if (IsInGameThread())
				{
					if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get()) Self->PushDecodedModelUtf8Chunk(SlotRequestId, BytesView);
					return;
				}
				const TSharedPtr<FHttpStreamWorkerBridge, ESPMode::ThreadSafe> PinnedBridge = WeakBridge.Pin();
				if (!PinnedBridge.IsValid()) return;
				FScopeLock BridgeLock(&PinnedBridge->Mutex);
				if (PinnedBridge->OwningSubsystem) PinnedBridge->OwningSubsystem->PushDecodedModelUtf8Chunk(SlotRequestId, BytesView);
			});

			FEGA_OnLLMRequestCompleted CompletedDelegate;
			CompletedDelegate.BindLambda([WeakSelf, WeakBridge, SlotRequestId](const FGuid& BackendId, bool bBackendSuccess, const FString& FullRespOrErr)
			{
				(void)BackendId;
				if (IsInGameThread())
				{
					if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get()) Self->CompleteSlotAndPromoteNext(SlotRequestId, bBackendSuccess, false, FullRespOrErr);
					return;
				}
				const TSharedPtr<FHttpStreamWorkerBridge, ESPMode::ThreadSafe> PinnedBridge = WeakBridge.Pin();
				if (!PinnedBridge.IsValid()) return;
				FScopeLock BridgeLock(&PinnedBridge->Mutex);
				if (PinnedBridge->OwningSubsystem) PinnedBridge->OwningSubsystem->CompleteSlotAndPromoteNext(SlotRequestId, bBackendSuccess, false, FullRespOrErr);
			});

			const FGuid ReturnedBackendId = BackendPort->SubmitStreamingChatRequest(
				CompiledChatRequest,
				MoveTemp(ChunkDelegate),
				MoveTemp(CompletedDelegate));

			bool bShouldFailLeakedSlot = false;
			{
				FScopeLock Lock(&StateMutex);
				if (TUniquePtr<FActiveInferenceSlot>* ExistingSlot = ActiveSlots.Find(SlotRequestId))
				{
					if (ReturnedBackendId.IsValid())
					{
						(*ExistingSlot)->BackendRequestId = ReturnedBackendId;
					}
					else
					{
						bShouldFailLeakedSlot = true;
					}
				}
			}
			if (bShouldFailLeakedSlot)
			{
				CompleteSlotAndPromoteNext(SlotRequestId, false, false, TEXT("Custom IEGA_LLMBackendPort returned invalid request FGuid without completing."));
			}
			continue;
		}

		FHttpRequestPtr CreatedHttpRequest;
		FString ImmediateHttpError;
		if (!DispatchBuiltInHttpSSERequest(SlotRequestId, SelectedEntry.Request.TaskKind, CompiledChatRequest, Config, CreatedHttpRequest, ImmediateHttpError))
		{
			CompleteSlotAndPromoteNext(SlotRequestId, false, false, ImmediateHttpError);
			continue;
		}
	}

	(void)OutDeferredCallbacks;
}

bool UEGA_InferencePoolSubsystem::DispatchBuiltInHttpSSERequest(
	const FGuid& RequestId,
	EEGA_InferenceTaskKind TaskKind,
	const FEGA_LLMChatRequest& ChatRequest,
	const FEGA_FeatureConfig& Config,
	FHttpRequestPtr& OutHttpRequest,
	FString& OutImmediateError)
{
	const FString EndpointUrl = EGA_InferencePoolInternal::BuildChatCompletionsUrl(Config.CloudEndpoint.ApiBaseUrl);
	if (EndpointUrl.IsEmpty())
	{
		OutImmediateError = TEXT("CloudEndpoint.ApiBaseUrl is empty.");
		return false;
	}

	const FString ApiKey = ResolveEffectiveApiKeyForUrl(EndpointUrl, Config);
	if (ApiKey.IsEmpty()
		&& !EGA_InferencePoolInternal::IsLocalhostEndpointUrl(EndpointUrl)
		&& !Config.CloudEndpoint.bAllowEmptyApiKey)
	{
		OutImmediateError = FString::Printf(
			TEXT("Missing API key in OS environment variable '%s' for remote endpoint '%s'."),
			*Config.CloudEndpoint.ApiKeyEnvVarName,
			*EndpointUrl);
		return false;
	}

	const bool bIsStreamingRequest = ChatRequest.bStream;

	// Build OpenAI-compatible Chat Completions + optional Structured Output JSON payload
	TSharedRef<FJsonObject> RootPayload = MakeShared<FJsonObject>();
	RootPayload->SetStringField(TEXT("model"), Config.CloudEndpoint.ModelName);
	RootPayload->SetBoolField(TEXT("stream"), bIsStreamingRequest);
	RootPayload->SetNumberField(TEXT("temperature"), ChatRequest.Temperature);
	RootPayload->SetNumberField(TEXT("max_tokens"), ChatRequest.MaxTokens);

	TArray<TSharedPtr<FJsonValue>> MessagesArray;
	if (!ChatRequest.SystemPrompt.IsEmpty())
	{
		TSharedRef<FJsonObject> SysMsg = MakeShared<FJsonObject>();
		SysMsg->SetStringField(TEXT("role"), TEXT("system"));
		SysMsg->SetStringField(TEXT("content"), ChatRequest.SystemPrompt);
		MessagesArray.Add(MakeShared<FJsonValueObject>(SysMsg));
	}
	{
		TSharedRef<FJsonObject> UserMsg = MakeShared<FJsonObject>();
		UserMsg->SetStringField(TEXT("role"), TEXT("user"));
		UserMsg->SetStringField(TEXT("content"), ChatRequest.UserPrompt);
		MessagesArray.Add(MakeShared<FJsonValueObject>(UserMsg));
	}
	RootPayload->SetArrayField(TEXT("messages"), MessagesArray);

	if (Config.CloudEndpoint.bUseStructuredOutputsJsonSchema && !ChatRequest.JsonSchemaString.IsEmpty())
	{
		TSharedPtr<FJsonObject> ParsedJsonSchemaObj;
		TSharedRef<TJsonReader<>> SchemaReader = TJsonReaderFactory<>::Create(ChatRequest.JsonSchemaString);
		if (FJsonSerializer::Deserialize(SchemaReader, ParsedJsonSchemaObj) && ParsedJsonSchemaObj.IsValid())
		{
			TSharedRef<FJsonObject> ResponseFormatObj = MakeShared<FJsonObject>();
			ResponseFormatObj->SetStringField(TEXT("type"), TEXT("json_schema"));
			ResponseFormatObj->SetObjectField(TEXT("json_schema"), ParsedJsonSchemaObj);
			RootPayload->SetObjectField(TEXT("response_format"), ResponseFormatObj);
		}
	}

	// Disable heavyweight <think> chains on background non-Actor tasks (MemoryConsolidation / DirectorBatch / SleepRumination)
	// for open-source vLLM/Colab reasoning models so background JSON jobs finish in <1s instead of stalling KV slots for 50s+.
	if (TaskKind != EEGA_InferenceTaskKind::ActorStream)
	{
		const FString LowerModel = Config.CloudEndpoint.ModelName.ToLower();
		const FString LowerUrl = EndpointUrl.ToLower();
		const bool bSupportsChatTemplateKwargs =
			LowerModel.Contains(TEXT("qwen"))
			|| LowerModel.Contains(TEXT("gemma"))
			|| LowerModel.Contains(TEXT("deepseek"))
			|| LowerUrl.Contains(TEXT("trycloudflare.com"))
			|| LowerUrl.Contains(TEXT("ngrok"))
			|| EGA_InferencePoolInternal::IsLocalhostEndpointUrl(EndpointUrl);
		if (bSupportsChatTemplateKwargs)
		{
			TSharedRef<FJsonObject> TemplateKwargs = MakeShared<FJsonObject>();
			TemplateKwargs->SetBoolField(TEXT("enable_thinking"), false);
			RootPayload->SetObjectField(TEXT("chat_template_kwargs"), TemplateKwargs);
		}
	}

	FString SerializedBody;
	{
		TSharedRef<EGA_InferencePoolInternal::FCompactJsonWriter> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&SerializedBody);
		FJsonSerializer::Serialize(RootPayload, Writer);
	}

	FHttpRequestRef HttpReq = FHttpModule::Get().CreateRequest();
	HttpReq->SetVerb(TEXT("POST"));
	HttpReq->SetURL(EndpointUrl);
	HttpReq->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	HttpReq->SetHeader(TEXT("Accept"), bIsStreamingRequest ? TEXT("text/event-stream") : TEXT("application/json"));
	EGA_InferencePoolInternal::ApplyAuthAndTunnelHeaders(HttpReq, EndpointUrl, ApiKey, Config);
	if (ChatRequest.TimeoutSeconds > 0.0f)
	{
		HttpReq->SetTimeout(ChatRequest.TimeoutSeconds);
	}
	HttpReq->SetContentAsString(SerializedBody);

	// Bind UE 5.9 SetResponseBodyReceiveStreamDelegateV2 ONLY when bStream == true!
	// When bStream == false (MemoryConsolidation / DirectorBatch), IHttpResponse buffers the full JSON body natively.
	if (bIsStreamingRequest)
	{
		TWeakPtr<FHttpStreamWorkerBridge, ESPMode::ThreadSafe> WeakBridge = WorkerBridge;
		FHttpRequestStreamDelegateV2 StreamDelegateV2;
		StreamDelegateV2.BindLambda([WeakBridge, RequestId](void* Ptr, int64& InOutLength)
		{
			if (!Ptr || InOutLength <= 0) return;

			const TSharedPtr<FHttpStreamWorkerBridge, ESPMode::ThreadSafe> PinnedBridge = WeakBridge.Pin();
			if (!PinnedBridge.IsValid())
			{
				InOutLength = 0;
				return;
			}

			FScopeLock BridgeLock(&PinnedBridge->Mutex);
			if (!PinnedBridge->OwningSubsystem)
			{
				InOutLength = 0;
				return;
			}

			const TConstArrayView<uint8> ChunkView(static_cast<const uint8*>(Ptr), static_cast<int32>(InOutLength));
			PinnedBridge->OwningSubsystem->ProcessRawSSEChunk(RequestId, ChunkView);
		});
		HttpReq->SetResponseBodyReceiveStreamDelegateV2(MoveTemp(StreamDelegateV2));
	}

	const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
	HttpReq->OnProcessRequestComplete().BindLambda(
		[WeakSelf, RequestId, bIsStreamingRequest](FHttpRequestPtr FinishedReq, FHttpResponsePtr Response, bool bConnectedSuccessfully)
		{
			(void)FinishedReq;
			UEGA_InferencePoolSubsystem* Self = WeakSelf.Get();
			if (!Self) return;

			// Drain any pending worker-thread callbacks (e.g. SSE chunks + data: [DONE] completion) in deterministic FIFO order first!
			Self->FlushPendingGameThreadCallbacks();
			if (!Self->IsRequestActive(RequestId)) return;

			const int32 StatusCode = Response.IsValid() ? Response->GetResponseCode() : 0;
			const bool bHttpOk = bConnectedSuccessfully && Response.IsValid() && EHttpResponseCodes::IsOk(StatusCode);
			if (!bHttpOk)
			{
				bool bHadReceivedStreamBytes = false;
				double ElapsedSeconds = 0.0;
				FString ErrorBody = Response.IsValid() ? Response->GetContentAsString() : FString();
				{
					FScopeLock Lock(&Self->StateMutex);
					if (const TUniquePtr<FActiveInferenceSlot>* ExistingSlot = Self->ActiveSlots.Find(RequestId);
						ExistingSlot && ExistingSlot->IsValid())
					{
						bHadReceivedStreamBytes = (*ExistingSlot)->bReceivedAnyChunk
							|| (*ExistingSlot)->bSawAnySSEFrame
							|| !(*ExistingSlot)->RawHttpDiagnosticPrefixBytes.IsEmpty();
						ElapsedSeconds = FMath::Max(0.0, FPlatformTime::Seconds() - (*ExistingSlot)->StartTimeSeconds);
						if (ErrorBody.IsEmpty() && !(*ExistingSlot)->RawHttpDiagnosticPrefixBytes.IsEmpty())
						{
							ErrorBody = EGA_InferencePoolInternal::DecodeUtf8BufferToString((*ExistingSlot)->RawHttpDiagnosticPrefixBytes);
						}
					}
				}
				ErrorBody.TrimStartAndEndInline();

				const TCHAR* ModeLabel = bIsStreamingRequest ? TEXT("SSE") : TEXT("JSON");
				FString ErrorMsg;
				const bool bLooksLikeHtml = ErrorBody.Contains(TEXT("<!doctype html"), ESearchCase::IgnoreCase)
					|| ErrorBody.Contains(TEXT("<html"), ESearchCase::IgnoreCase);
				const bool bLooksLikeRawSSE = ErrorBody.StartsWith(TEXT("data:"), ESearchCase::IgnoreCase)
					|| ErrorBody.StartsWith(TEXT("event:"), ESearchCase::IgnoreCase);

				if (bLooksLikeHtml)
				{
					FString HtmlTitle;
					const int32 TitleStart = ErrorBody.Find(TEXT("<title>"), ESearchCase::IgnoreCase);
					if (TitleStart != INDEX_NONE)
					{
						const int32 ContentStart = TitleStart + 7;
						const int32 TitleEnd = ErrorBody.Find(TEXT("</title>"), ESearchCase::IgnoreCase, ESearchDir::FromStart, ContentStart);
						if (TitleEnd != INDEX_NONE && TitleEnd > ContentStart)
						{
							HtmlTitle = ErrorBody.Mid(ContentStart, TitleEnd - ContentStart).TrimStartAndEnd();
						}
					}
					if (StatusCode == 530 || HtmlTitle.Contains(TEXT("Cloudflare"), ESearchCase::IgnoreCase) || ErrorBody.Contains(TEXT("1033")))
					{
						ErrorMsg = FString::Printf(
							TEXT("HTTP %s %d: 远端隧道已离线 (%s)，请检查 Colab 会话状态并重新连接。"),
							ModeLabel,
							StatusCode,
							HtmlTitle.IsEmpty() ? TEXT("Cloudflare Tunnel 530") : *HtmlTitle);
					}
					else
					{
						ErrorMsg = FString::Printf(
							TEXT("HTTP %s request failed (Connected=%d, StatusCode=%d): %s"),
							ModeLabel,
							bConnectedSuccessfully ? 1 : 0,
							StatusCode,
							HtmlTitle.IsEmpty() ? TEXT("Upstream returned HTML error page") : *HtmlTitle);
					}
				}
				else if (!bConnectedSuccessfully && StatusCode == 0 && (bHadReceivedStreamBytes || bLooksLikeRawSSE))
				{
					ErrorMsg = FString::Printf(
						TEXT("HTTP %s 流式响应超时中断 (Connected=0, StatusCode=0, 耗时 %.1fs)，思考链过长或隧道断开，请重试。"),
						ModeLabel,
						ElapsedSeconds);
				}
				else if (!bConnectedSuccessfully && StatusCode == 0)
				{
					ErrorMsg = FString::Printf(
						TEXT("HTTP %s 无法连接远端端点 (Connected=0, StatusCode=0)，请检查 Colab 隧道是否存活。"),
						ModeLabel);
				}
				else
				{
					FString CompactBody = ErrorBody;
					CompactBody.ReplaceInline(TEXT("\r"), TEXT(" "));
					CompactBody.ReplaceInline(TEXT("\n"), TEXT(" "));
					CompactBody.TrimStartAndEndInline();
					if (CompactBody.Len() > 220)
					{
						CompactBody.LeftInline(220, EAllowShrinking::No);
						CompactBody += TEXT("...");
					}
					ErrorMsg = CompactBody.IsEmpty()
						? FString::Printf(TEXT("HTTP %s request failed (Connected=%d, StatusCode=%d)."), ModeLabel, bConnectedSuccessfully ? 1 : 0, StatusCode)
						: FString::Printf(TEXT("HTTP %s request failed (Connected=%d, StatusCode=%d): %s"), ModeLabel, bConnectedSuccessfully ? 1 : 0, StatusCode, *CompactBody);
				}
				Self->CompleteSlotAndPromoteNext(RequestId, false, false, ErrorMsg, StatusCode);
				return;
			}

			if (!bIsStreamingRequest)
			{
				const TArray<uint8>& ContentBytes = Response->GetContent();
				if (!ContentBytes.IsEmpty())
				{
					Self->ProcessNonStreamingHttpResponseBytes(RequestId, ContentBytes);
				}
				else
				{
					const FString BodyString = Response->GetContentAsString();
					if (!BodyString.IsEmpty())
					{
						const FTCHARToUTF8 BodyUtf8(*BodyString);
						Self->ProcessNonStreamingHttpResponseBytes(
							RequestId,
							TConstArrayView<uint8>(reinterpret_cast<const uint8*>(BodyUtf8.Get()), BodyUtf8.Length()));
					}
				}

				if (Self->IsRequestActive(RequestId))
				{
					Self->CompleteSlotAndPromoteNext(RequestId, true, false, FString());
				}
				return;
			}

			// Streaming HTTP 200 closed without emitting `data: [DONE]`:
			// Recover full body if a non-SSE proxy ignored `stream: true` and returned plain JSON instead,
			// clearing PendingSSELineBytes so CompleteSlotAndPromoteNext never double-feeds the same payload.
			TArray<uint8> FallbackJsonBytes;
			{
				FScopeLock Lock(&Self->StateMutex);
				if (const TUniquePtr<FActiveInferenceSlot>* ExistingSlot = Self->ActiveSlots.Find(RequestId))
				{
					if (ExistingSlot->IsValid()
						&& !(*ExistingSlot)->bReceivedAnyChunk
						&& (*ExistingSlot)->RawContentUtf8Buffer.IsEmpty()
						&& !(*ExistingSlot)->bSawAnySSEFrame)
					{
						const TArray<uint8>& SourceRaw = !(*ExistingSlot)->NonSSEFallbackRawBytes.IsEmpty()
							? (*ExistingSlot)->NonSSEFallbackRawBytes
							: (*ExistingSlot)->RawHttpDiagnosticPrefixBytes;
						if (!SourceRaw.IsEmpty())
						{
							const TConstArrayView<uint8> TrimmedBody = EGA_InferencePoolInternal::TrimAsciiWhitespaceView(
								EGA_InferencePoolInternal::StripOptionalUtf8BomView(SourceRaw));
							if (!TrimmedBody.IsEmpty() && TrimmedBody[0] == '{')
							{
								FallbackJsonBytes.Append(TrimmedBody.GetData(), TrimmedBody.Num());
								(*ExistingSlot)->PendingSSELineBytes.Reset();
								(*ExistingSlot)->PendingMultiLineSSEDataBytes.Reset();
								(*ExistingSlot)->NonSSEFallbackRawBytes.Reset();
							}
						}
					}
				}
			}
			if (!FallbackJsonBytes.IsEmpty())
			{
				Self->ProcessNonStreamingHttpResponseBytes(RequestId, FallbackJsonBytes);
			}

			if (Self->IsRequestActive(RequestId))
			{
				Self->CompleteSlotAndPromoteNext(RequestId, true, false, FString());
			}
		});

	{
		FScopeLock Lock(&StateMutex);
		TUniquePtr<FActiveInferenceSlot>* FoundSlot = ActiveSlots.Find(RequestId);
		if (!FoundSlot || !FoundSlot->IsValid())
		{
			OutImmediateError = TEXT("Inference slot was cancelled prior to HTTP launch.");
			return false;
		}
		(*FoundSlot)->HttpRequest = HttpReq;
	}

	OutHttpRequest = HttpReq;
	if (!HttpReq->ProcessRequest())
	{
		OutImmediateError = TEXT("IHttpRequest::ProcessRequest() failed to start.");
		return false;
	}

	return true;
}

bool UEGA_InferencePoolSubsystem::CancelInferenceRequest(FGuid RequestId)
{
	if (!RequestId.IsValid()) return false;

	FHttpRequestPtr HttpToCancel;
	TScriptInterface<IEGA_LLMBackendPort> BackendToCancel;
	FGuid BackendIdToCancel;
	FEGA_InferenceCompletionResult CancelledResult;
	FEGA_OnInferenceRequestCompletedCallback PerReqCompleted;
	bool bWasQueued = false;
	bool bWasActive = false;

	{
		FScopeLock Lock(&StateMutex);

		for (int32 QueueIdx = 0; QueueIdx < WaitingQueue.Num(); ++QueueIdx)
		{
			if (WaitingQueue[QueueIdx].Request.RequestId == RequestId)
			{
				FQueuedInferenceEntry Removed = MoveTemp(WaitingQueue[QueueIdx]);
				WaitingQueue.RemoveAt(QueueIdx, EAllowShrinking::No);
				MarkRequestFinishedIdLocked(RequestId);

				CancelledResult.RequestId = RequestId;
				CancelledResult.NPCId = Removed.Request.NPCId;
				CancelledResult.SubjectKey = Removed.Request.SubjectKey;
				CancelledResult.TaskKind = Removed.Request.TaskKind;
				CancelledResult.bSuccess = false;
				CancelledResult.bWasCancelled = true;
				CancelledResult.ErrorMessage = TEXT("Cancelled while waiting in KV-slot queue.");
				PerReqCompleted = Removed.Callbacks.OnCompleted;
				bWasQueued = true;
				break;
			}
		}

		if (!bWasQueued)
		{
			if (TUniquePtr<FActiveInferenceSlot>* ActivePtr = ActiveSlots.Find(RequestId))
			{
				TUniquePtr<FActiveInferenceSlot> RemovedSlot = MoveTemp(*ActivePtr);
				ActiveSlots.Remove(RequestId);
				MarkRequestFinishedIdLocked(RequestId);

				if (RemovedSlot.IsValid())
				{
					HttpToCancel = RemovedSlot->HttpRequest;
					if (RemovedSlot->bUsedCustomBackend)
					{
						BackendToCancel = RemovedSlot->LaunchingCustomBackend.GetInterface()
							? RemovedSlot->LaunchingCustomBackend
							: CustomLLMBackend;
						BackendIdToCancel = RemovedSlot->BackendRequestId;
					}
					CancelledResult = BuildCompletionResultLocked(*RemovedSlot, false, true, TEXT("Active inference request cancelled."));
					PerReqCompleted = RemovedSlot->Callbacks.OnCompleted;
				}
				bWasActive = true;
			}
		}
	}

	if (!bWasQueued && !bWasActive) return false;

	if (HttpToCancel.IsValid())
	{
		HttpToCancel->CancelRequest();
	}
	if (IEGA_LLMBackendPort* BackendPort = BackendToCancel.GetInterface())
	{
		BackendPort->CancelChatRequest(BackendIdToCancel);
	}

	const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
	TArray<TFunction<void()>> CancelCallbacks;
	CancelCallbacks.Add([WeakSelf, PerReqCompleted, CancelledResult]()
	{
		PerReqCompleted.ExecuteIfBound(CancelledResult);
		if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
		{
			Self->OnInferenceCompleted.Broadcast(CancelledResult);
		}
	});
	DispatchOrQueueCallbacks(MoveTemp(CancelCallbacks));

	if (bWasActive)
	{
		TArray<TFunction<void()>> PromoteCallbacks;
		PumpFairScheduler(PromoteCallbacks);
		if (!PromoteCallbacks.IsEmpty())
		{
			DispatchOrQueueCallbacks(MoveTemp(PromoteCallbacks));
		}
	}

	return true;
}

void UEGA_InferencePoolSubsystem::CancelAllRequests()
{
	TArray<FHttpRequestPtr> HttpRequestsToCancel;
	TArray<TPair<TScriptInterface<IEGA_LLMBackendPort>, FGuid>> BackendsToCancel;
	TArray<TPair<FEGA_OnInferenceRequestCompletedCallback, FEGA_InferenceCompletionResult>> CancelledCompletions;
	const bool bIsShuttingDown = bShuttingDown.load(std::memory_order_acquire);

	{
		FScopeLock Lock(&StateMutex);
		for (FQueuedInferenceEntry& QueuedEntry : WaitingQueue)
		{
			MarkRequestFinishedIdLocked(QueuedEntry.Request.RequestId);
			if (!bIsShuttingDown)
			{
				FEGA_InferenceCompletionResult CancelledRes;
				CancelledRes.RequestId = QueuedEntry.Request.RequestId;
				CancelledRes.NPCId = QueuedEntry.Request.NPCId;
				CancelledRes.SubjectKey = QueuedEntry.Request.SubjectKey;
				CancelledRes.TaskKind = QueuedEntry.Request.TaskKind;
				CancelledRes.bSuccess = false;
				CancelledRes.bWasCancelled = true;
				CancelledRes.ErrorMessage = TEXT("Cancelled by CancelAllRequests while queued.");
				CancelledCompletions.Emplace(MoveTemp(QueuedEntry.Callbacks.OnCompleted), MoveTemp(CancelledRes));
			}
		}
		WaitingQueue.Reset();

		for (TPair<FGuid, TUniquePtr<FActiveInferenceSlot>>& Kvp : ActiveSlots)
		{
			MarkRequestFinishedIdLocked(Kvp.Key);
			if (!Kvp.Value.IsValid()) continue;
			if (Kvp.Value->HttpRequest.IsValid())
			{
				HttpRequestsToCancel.Add(Kvp.Value->HttpRequest);
			}
			if (Kvp.Value->bUsedCustomBackend && Kvp.Value->BackendRequestId.IsValid())
			{
				TScriptInterface<IEGA_LLMBackendPort> EffectiveBackend = Kvp.Value->LaunchingCustomBackend.GetInterface()
					? Kvp.Value->LaunchingCustomBackend
					: CustomLLMBackend;
				if (EffectiveBackend.GetInterface())
				{
					BackendsToCancel.Emplace(MoveTemp(EffectiveBackend), Kvp.Value->BackendRequestId);
				}
			}
			if (!bIsShuttingDown)
			{
				FEGA_InferenceCompletionResult CancelledRes = BuildCompletionResultLocked(
					*Kvp.Value,
					false,
					true,
					TEXT("Cancelled by CancelAllRequests while active."));
				CancelledCompletions.Emplace(MoveTemp(Kvp.Value->Callbacks.OnCompleted), MoveTemp(CancelledRes));
			}
		}
		ActiveSlots.Reset();

		for (TPair<FGuid, TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>>& AuxPair : ActiveAuxHttpRequests)
		{
			if (AuxPair.Value.IsValid())
			{
				HttpRequestsToCancel.Add(AuxPair.Value);
			}
		}
		ActiveAuxHttpRequests.Reset();
	}

	for (const FHttpRequestPtr& HttpReq : HttpRequestsToCancel)
	{
		if (HttpReq.IsValid()) HttpReq->CancelRequest();
	}

	for (const TPair<TScriptInterface<IEGA_LLMBackendPort>, FGuid>& BackendCancel : BackendsToCancel)
	{
		if (IEGA_LLMBackendPort* BackendPort = BackendCancel.Key.GetInterface())
		{
			BackendPort->CancelChatRequest(BackendCancel.Value);
		}
	}

	if (!bIsShuttingDown && !CancelledCompletions.IsEmpty())
	{
		const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
		TArray<TFunction<void()>> CancelCallbacks;
		CancelCallbacks.Reserve(CancelledCompletions.Num());
		for (TPair<FEGA_OnInferenceRequestCompletedCallback, FEGA_InferenceCompletionResult>& Entry : CancelledCompletions)
		{
			FEGA_OnInferenceRequestCompletedCallback PerReqCb = MoveTemp(Entry.Key);
			FEGA_InferenceCompletionResult ResultCopy = MoveTemp(Entry.Value);
			CancelCallbacks.Add([WeakSelf, PerReqCb, ResultCopy]()
			{
				PerReqCb.ExecuteIfBound(ResultCopy);
				if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
				{
					Self->OnInferenceCompleted.Broadcast(ResultCopy);
				}
			});
		}
		DispatchOrQueueCallbacks(MoveTemp(CancelCallbacks));
	}
}

int32 UEGA_InferencePoolSubsystem::CancelRequestsForNPC(FName NPCId)
{
	if (NPCId.IsNone()) return 0;

	TArray<FHttpRequestPtr> HttpRequestsToCancel;
	TArray<TPair<TScriptInterface<IEGA_LLMBackendPort>, FGuid>> BackendsToCancel;
	TArray<TPair<FEGA_OnInferenceRequestCompletedCallback, FEGA_InferenceCompletionResult>> CancelledCompletions;
	const bool bIsShuttingDown = bShuttingDown.load(std::memory_order_acquire);
	int32 CancelledCount = 0;

	{
		FScopeLock Lock(&StateMutex);
		for (int32 Idx = WaitingQueue.Num() - 1; Idx >= 0; --Idx)
		{
			if (WaitingQueue[Idx].Request.NPCId != NPCId) continue;

			FQueuedInferenceEntry RemovedEntry = MoveTemp(WaitingQueue[Idx]);
			WaitingQueue.RemoveAt(Idx);
			MarkRequestFinishedIdLocked(RemovedEntry.Request.RequestId);
			++CancelledCount;

			if (!bIsShuttingDown)
			{
				FEGA_InferenceCompletionResult CancelledRes;
				CancelledRes.RequestId = RemovedEntry.Request.RequestId;
				CancelledRes.NPCId = RemovedEntry.Request.NPCId;
				CancelledRes.SubjectKey = RemovedEntry.Request.SubjectKey;
				CancelledRes.TaskKind = RemovedEntry.Request.TaskKind;
				CancelledRes.bSuccess = false;
				CancelledRes.bWasCancelled = true;
				CancelledRes.ErrorMessage = TEXT("Cancelled by CancelRequestsForNPC while queued.");
				CancelledCompletions.Emplace(MoveTemp(RemovedEntry.Callbacks.OnCompleted), MoveTemp(CancelledRes));
			}
		}

		TArray<FGuid> ActiveIdsToRemove;
		for (const TPair<FGuid, TUniquePtr<FActiveInferenceSlot>>& Kvp : ActiveSlots)
		{
			if (Kvp.Value.IsValid() && Kvp.Value->Request.NPCId == NPCId)
			{
				ActiveIdsToRemove.Add(Kvp.Key);
			}
		}
		for (const FGuid& ActiveId : ActiveIdsToRemove)
		{
			TUniquePtr<FActiveInferenceSlot> RemovedSlot;
			if (!ActiveSlots.RemoveAndCopyValue(ActiveId, RemovedSlot) || !RemovedSlot.IsValid()) continue;

			MarkRequestFinishedIdLocked(ActiveId);
			++CancelledCount;

			if (RemovedSlot->HttpRequest.IsValid())
			{
				HttpRequestsToCancel.Add(RemovedSlot->HttpRequest);
			}
			if (RemovedSlot->bUsedCustomBackend && RemovedSlot->BackendRequestId.IsValid())
			{
				TScriptInterface<IEGA_LLMBackendPort> EffectiveBackend = RemovedSlot->LaunchingCustomBackend.GetInterface()
					? RemovedSlot->LaunchingCustomBackend
					: CustomLLMBackend;
				if (EffectiveBackend.GetInterface())
				{
					BackendsToCancel.Emplace(MoveTemp(EffectiveBackend), RemovedSlot->BackendRequestId);
				}
			}
			if (!bIsShuttingDown)
			{
				FEGA_InferenceCompletionResult CancelledRes = BuildCompletionResultLocked(
					*RemovedSlot,
					false,
					true,
					TEXT("Cancelled by CancelRequestsForNPC while active."));
				CancelledCompletions.Emplace(MoveTemp(RemovedSlot->Callbacks.OnCompleted), MoveTemp(CancelledRes));
			}
		}
	}

	for (const FHttpRequestPtr& HttpReq : HttpRequestsToCancel)
	{
		if (HttpReq.IsValid()) HttpReq->CancelRequest();
	}

	for (const TPair<TScriptInterface<IEGA_LLMBackendPort>, FGuid>& BackendCancel : BackendsToCancel)
	{
		if (IEGA_LLMBackendPort* BackendPort = BackendCancel.Key.GetInterface())
		{
			BackendPort->CancelChatRequest(BackendCancel.Value);
		}
	}

	if (!bIsShuttingDown && !CancelledCompletions.IsEmpty())
	{
		const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
		TArray<TFunction<void()>> CancelCallbacks;
		CancelCallbacks.Reserve(CancelledCompletions.Num());
		for (TPair<FEGA_OnInferenceRequestCompletedCallback, FEGA_InferenceCompletionResult>& Entry : CancelledCompletions)
		{
			FEGA_OnInferenceRequestCompletedCallback PerReqCb = MoveTemp(Entry.Key);
			FEGA_InferenceCompletionResult ResultCopy = MoveTemp(Entry.Value);
			CancelCallbacks.Add([WeakSelf, PerReqCb, ResultCopy]()
			{
				PerReqCb.ExecuteIfBound(ResultCopy);
				if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
				{
					Self->OnInferenceCompleted.Broadcast(ResultCopy);
				}
			});
		}
		DispatchOrQueueCallbacks(MoveTemp(CancelCallbacks));
	}

	if (CancelledCount > 0 && !bIsShuttingDown)
	{
		TArray<TFunction<void()>> PromoteCallbacks;
		PumpFairScheduler(PromoteCallbacks);
		if (!PromoteCallbacks.IsEmpty())
		{
			DispatchOrQueueCallbacks(MoveTemp(PromoteCallbacks));
		}
	}

	return CancelledCount;
}

bool UEGA_InferencePoolSubsystem::ProcessRawSSEChunkUtf8(FGuid RequestId, FAnsiStringView RawSSEUtf8)
{
	if (RawSSEUtf8.IsEmpty()) return false;
	return ProcessRawSSEChunk(
		RequestId,
		TConstArrayView<uint8>(reinterpret_cast<const uint8*>(RawSSEUtf8.GetData()), RawSSEUtf8.Len()));
}

void UEGA_InferencePoolSubsystem::FeedSlotContentBytesLocked(
	FActiveInferenceSlot& Slot,
	TConstArrayView<uint8> ContentBytes,
	TArray<TFunction<void()>>& OutDeferredCallbacks)
{
	if (ContentBytes.IsEmpty()) return;

	if (!Slot.bReceivedAnyChunk)
	{
		Slot.bReceivedAnyChunk = true;
		Slot.FirstTokenTimeSeconds = FPlatformTime::Seconds();
	}

	Slot.RawContentUtf8Buffer.Append(ContentBytes.GetData(), ContentBytes.Num());

	if (Slot.Request.TaskKind == EEGA_InferenceTaskKind::ActorStream
		|| (Slot.Request.TaskKind == EEGA_InferenceTaskKind::ReActStep && Slot.Request.bStream))
	{
		TArray<TFunction<void()>>* PrevSink = CurrentLockedCallbackSink;
		CurrentLockedCallbackSink = &OutDeferredCallbacks;
		Slot.StreamParser.PushBytes(ContentBytes);
		CurrentLockedCallbackSink = PrevSink;
	}
}

void UEGA_InferencePoolSubsystem::FeedOpenAIDeltaOrMessageFieldsLocked(
	FActiveInferenceSlot& Slot,
	const TArray<uint8>& ReasoningUtf8,
	const TArray<uint8>& ContentUtf8,
	bool bCloseReasoningImmediately,
	TArray<TFunction<void()>>& OutDeferredCallbacks)
{
	if (!ReasoningUtf8.IsEmpty())
	{
		// Accumulate raw UTF-8 reasoning bytes so multi-byte CJK sequences split across SSE deltas never corrupt into U+FFFD.
		Slot.ExplicitReasoningUtf8Buffer.Append(ReasoningUtf8.GetData(), ReasoningUtf8.Num());

		if (!Slot.bInSyntheticReasoningThinkBlock)
		{
			static const ANSICHAR OpenThinkLiteral[] = "<think>";
			FeedSlotContentBytesLocked(
				Slot,
				TConstArrayView<uint8>(reinterpret_cast<const uint8*>(OpenThinkLiteral), 7),
				OutDeferredCallbacks);
			Slot.bInSyntheticReasoningThinkBlock = true;
		}
		FeedSlotContentBytesLocked(Slot, ReasoningUtf8, OutDeferredCallbacks);

		if (bCloseReasoningImmediately && Slot.bInSyntheticReasoningThinkBlock)
		{
			static const ANSICHAR CloseThinkLiteral[] = "</think>";
			FeedSlotContentBytesLocked(
				Slot,
				TConstArrayView<uint8>(reinterpret_cast<const uint8*>(CloseThinkLiteral), 8),
				OutDeferredCallbacks);
			Slot.bInSyntheticReasoningThinkBlock = false;
		}
	}

	if (!ContentUtf8.IsEmpty())
	{
		if (Slot.bInSyntheticReasoningThinkBlock)
		{
			static const ANSICHAR CloseThinkLiteral[] = "</think>";
			FeedSlotContentBytesLocked(
				Slot,
				TConstArrayView<uint8>(reinterpret_cast<const uint8*>(CloseThinkLiteral), 8),
				OutDeferredCallbacks);
			Slot.bInSyntheticReasoningThinkBlock = false;
		}
		FeedSlotContentBytesLocked(Slot, ContentUtf8, OutDeferredCallbacks);
	}
}

void UEGA_InferencePoolSubsystem::ProcessSingleSSEDataEventBytesLocked(
	FActiveInferenceSlot& Slot,
	TConstArrayView<uint8> DataPayloadBytes,
	bool& bOutHitDoneSentinel,
	TArray<TFunction<void()>>& OutDeferredCallbacks)
{
	const TConstArrayView<uint8> Trimmed = EGA_InferencePoolInternal::TrimAsciiWhitespaceView(DataPayloadBytes);
	if (Trimmed.IsEmpty()) return;

	if (EGA_InferencePoolInternal::EqualsAsciiView(Trimmed, "[DONE]"))
	{
		if (Slot.bInSyntheticReasoningThinkBlock)
		{
			static const ANSICHAR CloseThinkLiteral[] = "</think>";
			FeedSlotContentBytesLocked(
				Slot,
				TConstArrayView<uint8>(reinterpret_cast<const uint8*>(CloseThinkLiteral), 8),
				OutDeferredCallbacks);
			Slot.bInSyntheticReasoningThinkBlock = false;
		}
		bOutHitDoneSentinel = true;
		return;
	}

	TArray<uint8> ReasoningUtf8;
	TArray<uint8> ContentUtf8;
	if (!EGA_InferencePoolInternal::ExtractOpenAIDeltaFieldsUtf8(Trimmed, ReasoningUtf8, ContentUtf8)) return;

	FeedOpenAIDeltaOrMessageFieldsLocked(Slot, ReasoningUtf8, ContentUtf8, false, OutDeferredCallbacks);
}

bool UEGA_InferencePoolSubsystem::ProcessNonStreamingHttpResponseBytes(
	const FGuid& RequestId,
	TConstArrayView<uint8> RawResponseBytes)
{
	if (!RequestId.IsValid() || RawResponseBytes.IsEmpty()) return false;

	const TConstArrayView<uint8> TrimmedBody = EGA_InferencePoolInternal::TrimAsciiWhitespaceView(
		EGA_InferencePoolInternal::StripOptionalUtf8BomView(RawResponseBytes));
	if (TrimmedBody.IsEmpty()) return false;

	// If an upstream proxy ignored `stream: false` and returned SSE `data: ...` frames anyway, route through SSE parser
	if (EGA_InferencePoolInternal::StartsWithAsciiPrefix(TrimmedBody, "data:")
		|| EGA_InferencePoolInternal::StartsWithAsciiPrefix(TrimmedBody, "event:"))
	{
		return ProcessRawSSEChunk(RequestId, RawResponseBytes);
	}

	TArray<TFunction<void()>> CapturedCallbacks;
	{
		FScopeLock Lock(&StateMutex);
		if (WasRequestRecentlyFinishedLocked(RequestId)) return false;

		TUniquePtr<FActiveInferenceSlot>* FoundSlot = ActiveSlots.Find(RequestId);
		if (!FoundSlot || !FoundSlot->IsValid()) return false;

		FActiveInferenceSlot& Slot = **FoundSlot;
		if (!Slot.bEngineActiveSnapshot || Slot.bFinalized) return false;

		EGA_InferencePoolInternal::AppendBoundedDiagnosticBytes(
			Slot.RawHttpDiagnosticPrefixBytes,
			RawResponseBytes,
			FActiveInferenceSlot::MaxHttpDiagnosticPrefixBytes);

		TArray<uint8> ReasoningUtf8;
		TArray<uint8> ContentUtf8;
		bool bSawChoicesEnvelope = false;
		const bool bParsedOpenAIEnvelope = EGA_InferencePoolInternal::ExtractOpenAIDeltaFieldsUtf8(
			TrimmedBody,
			ReasoningUtf8,
			ContentUtf8,
			&bSawChoicesEnvelope);

		if (bParsedOpenAIEnvelope && (bSawChoicesEnvelope || !ReasoningUtf8.IsEmpty() || !ContentUtf8.IsEmpty()))
		{
			FeedOpenAIDeltaOrMessageFieldsLocked(Slot, ReasoningUtf8, ContentUtf8, true, CapturedCallbacks);
		}
		else
		{
			// Fallback for custom/test endpoints returning raw structured JSON `{...}` (or `<think>...</think>{...}`) directly without `choices`
			FeedSlotContentBytesLocked(Slot, TrimmedBody, CapturedCallbacks);
		}
	}

	if (!CapturedCallbacks.IsEmpty())
	{
		DispatchOrQueueCallbacks(MoveTemp(CapturedCallbacks));
	}
	return true;
}

bool UEGA_InferencePoolSubsystem::ProcessRawSSEChunk(FGuid RequestId, TConstArrayView<uint8> RawSSEBytes)
{
	if (!RequestId.IsValid() || RawSSEBytes.IsEmpty()) return false;

	if (IsInGameThread() && !CachedWeakSelf.IsValid()) CachedWeakSelf = this;

	TArray<TFunction<void()>> CapturedCallbacks;
	bool bHitDoneSentinel = false;

	{
		FScopeLock Lock(&StateMutex);
		if (WasRequestRecentlyFinishedLocked(RequestId)) return false;

		TUniquePtr<FActiveInferenceSlot>* FoundSlot = ActiveSlots.Find(RequestId);
		if (!FoundSlot || !FoundSlot->IsValid()) return false;

		FActiveInferenceSlot& Slot = **FoundSlot;
		if (!Slot.bEngineActiveSnapshot || Slot.bFinalized) return false;

		// Preserve bounded raw HTTP prefix bytes (<= 2048 bytes) so 400/401/429/500 JSON error bodies survive StreamDelegateV2 consumption!
		EGA_InferencePoolInternal::AppendBoundedDiagnosticBytes(
			Slot.RawHttpDiagnosticPrefixBytes,
			RawSSEBytes,
			FActiveInferenceSlot::MaxHttpDiagnosticPrefixBytes);

		// While no SSE `data:` frame has appeared yet, capture the full raw body (<= 256KB) for plain-JSON proxy fallback.
		if (!Slot.bSawAnySSEFrame)
		{
			EGA_InferencePoolInternal::AppendBoundedDiagnosticBytes(
				Slot.NonSSEFallbackRawBytes,
				RawSSEBytes,
				FActiveInferenceSlot::MaxNonSSEFallbackBytes);
		}

		Slot.PendingSSELineBytes.Append(RawSSEBytes.GetData(), RawSSEBytes.Num());

		int32 LineStart = 0;
		const int32 TotalBuffered = Slot.PendingSSELineBytes.Num();
		for (int32 ScanIdx = 0; ScanIdx < TotalBuffered; ++ScanIdx)
		{
			if (Slot.PendingSSELineBytes[ScanIdx] != '\n') continue;

			int32 LineLen = ScanIdx - LineStart;
			if (LineLen > 0 && Slot.PendingSSELineBytes[LineStart + LineLen - 1] == '\r')
			{
				--LineLen;
			}

			TConstArrayView<uint8> RawLineView(Slot.PendingSSELineBytes.GetData() + LineStart, LineLen);
			LineStart = ScanIdx + 1;

			// Blank line marks end of an SSE event block — flush any buffered multi-line data payload
			if (RawLineView.IsEmpty())
			{
				if (!Slot.PendingMultiLineSSEDataBytes.IsEmpty())
				{
					ProcessSingleSSEDataEventBytesLocked(
						Slot,
						Slot.PendingMultiLineSSEDataBytes,
						bHitDoneSentinel,
						CapturedCallbacks);
					Slot.PendingMultiLineSSEDataBytes.Reset();
					if (bHitDoneSentinel) break;
				}
				continue;
			}

			int32 TrimLead = 0;
			while (TrimLead < RawLineView.Num() && (RawLineView[TrimLead] == ' ' || RawLineView[TrimLead] == '\t'))
			{
				++TrimLead;
			}
			const TConstArrayView<uint8> LineView = RawLineView.Slice(TrimLead, RawLineView.Num() - TrimLead);
			if (LineView.IsEmpty() || LineView[0] == ':') continue;

			if (!EGA_InferencePoolInternal::StartsWithAsciiPrefix(LineView, "data:")) continue;

			if (!Slot.bSawAnySSEFrame)
			{
				Slot.bSawAnySSEFrame = true;
				Slot.NonSSEFallbackRawBytes.Reset();
			}

			TConstArrayView<uint8> DataSlice = LineView.Slice(5, LineView.Num() - 5);
			if (!DataSlice.IsEmpty() && DataSlice[0] == ' ')
			{
				DataSlice = DataSlice.Slice(1, DataSlice.Num() - 1);
			}

			const TConstArrayView<uint8> TrimmedData = EGA_InferencePoolInternal::TrimAsciiWhitespaceView(DataSlice);
			if (EGA_InferencePoolInternal::EqualsAsciiView(TrimmedData, "[DONE]"))
			{
				if (!Slot.PendingMultiLineSSEDataBytes.IsEmpty())
				{
					ProcessSingleSSEDataEventBytesLocked(
						Slot,
						Slot.PendingMultiLineSSEDataBytes,
						bHitDoneSentinel,
						CapturedCallbacks);
					Slot.PendingMultiLineSSEDataBytes.Reset();
				}
				ProcessSingleSSEDataEventBytesLocked(Slot, TrimmedData, bHitDoneSentinel, CapturedCallbacks);
				break;
			}

			// Fast-path: self-contained single-line OpenAI JSON chunk (`data: {...}\n`) without re-parsing JSON twice.
			if (Slot.PendingMultiLineSSEDataBytes.IsEmpty())
			{
				TArray<uint8> FastReasoning;
				TArray<uint8> FastContent;
				if (EGA_InferencePoolInternal::ExtractOpenAIDeltaFieldsUtf8(TrimmedData, FastReasoning, FastContent))
				{
					FeedOpenAIDeltaOrMessageFieldsLocked(Slot, FastReasoning, FastContent, false, CapturedCallbacks);
					continue;
				}
			}

			// Multi-line SSE data event fallback: stage until JSON object closes or blank line arrives
			if (!Slot.PendingMultiLineSSEDataBytes.IsEmpty())
			{
				Slot.PendingMultiLineSSEDataBytes.Add('\n');
			}
			Slot.PendingMultiLineSSEDataBytes.Append(DataSlice.GetData(), DataSlice.Num());

			TArray<uint8> CombinedReasoning;
			TArray<uint8> CombinedContent;
			if (EGA_InferencePoolInternal::ExtractOpenAIDeltaFieldsUtf8(
				Slot.PendingMultiLineSSEDataBytes,
				CombinedReasoning,
				CombinedContent))
			{
				FeedOpenAIDeltaOrMessageFieldsLocked(Slot, CombinedReasoning, CombinedContent, false, CapturedCallbacks);
				Slot.PendingMultiLineSSEDataBytes.Reset();
			}
		}

		if (bHitDoneSentinel)
		{
			Slot.PendingSSELineBytes.Reset();
			Slot.PendingMultiLineSSEDataBytes.Reset();
			Slot.bFinalized = true;
		}
		else if (LineStart > 0)
		{
			Slot.PendingSSELineBytes.RemoveAt(0, LineStart, EAllowShrinking::No);
		}
	}

	if (bHitDoneSentinel)
	{
		if (IsInGameThread())
		{
			if (!CapturedCallbacks.IsEmpty())
			{
				DispatchOrQueueCallbacks(MoveTemp(CapturedCallbacks));
			}
			CompleteSlotAndPromoteNext(RequestId, true, false, FString());
		}
		else
		{
			const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
			CapturedCallbacks.Add([WeakSelf, RequestId]()
			{
				if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
				{
					Self->CompleteSlotAndPromoteNext(RequestId, true, false, FString());
				}
			});
			DispatchOrQueueCallbacks(MoveTemp(CapturedCallbacks));
		}
		return true;
	}

	if (!CapturedCallbacks.IsEmpty())
	{
		DispatchOrQueueCallbacks(MoveTemp(CapturedCallbacks));
	}

	return true;
}

bool UEGA_InferencePoolSubsystem::PushDecodedModelUtf8Chunk(FGuid RequestId, TConstArrayView<uint8> DecodedUtf8Bytes)
{
	if (!RequestId.IsValid() || DecodedUtf8Bytes.IsEmpty()) return false;

	TArray<TFunction<void()>> CapturedCallbacks;
	{
		FScopeLock Lock(&StateMutex);
		TUniquePtr<FActiveInferenceSlot>* FoundSlot = ActiveSlots.Find(RequestId);
		if (!FoundSlot || !FoundSlot->IsValid()) return false;
		if (!(*FoundSlot)->bEngineActiveSnapshot || (*FoundSlot)->bFinalized) return false;

		FeedSlotContentBytesLocked(**FoundSlot, DecodedUtf8Bytes, CapturedCallbacks);
	}

	if (!CapturedCallbacks.IsEmpty())
	{
		DispatchOrQueueCallbacks(MoveTemp(CapturedCallbacks));
	}
	return true;
}

bool UEGA_InferencePoolSubsystem::FinishManualInferenceRequest(
	FGuid RequestId,
	bool bSuccess,
	const FString& OptionalErrorOrFinalPayload)
{
	if (!RequestId.IsValid()) return false;
	{
		FScopeLock Lock(&StateMutex);
		if (!ActiveSlots.Contains(RequestId)) return false;
	}
	CompleteSlotAndPromoteNext(RequestId, bSuccess, false, OptionalErrorOrFinalPayload);
	return true;
}

FEGA_InferenceCompletionResult UEGA_InferencePoolSubsystem::BuildCompletionResultLocked(
	FActiveInferenceSlot& Slot,
	bool bSuccess,
	bool bCancelled,
	const FString& ErrorOrFinalPayload)
{
	FEGA_InferenceCompletionResult Result;
	Result.RequestId = Slot.Request.RequestId;
	Result.NPCId = Slot.Request.NPCId;
	Result.SubjectKey = Slot.Request.SubjectKey;
	Result.TaskKind = Slot.Request.TaskKind;
	Result.bWasCancelled = bCancelled;

	const double EndSeconds = FPlatformTime::Seconds();
	Result.LatencyTotalMs = FMath::Max(0.0, (EndSeconds - Slot.StartTimeSeconds) * 1000.0);
	Result.LatencyTTFTMs = (Slot.FirstTokenTimeSeconds >= Slot.StartTimeSeconds)
		? FMath::Max(0.0, (Slot.FirstTokenTimeSeconds - Slot.StartTimeSeconds) * 1000.0)
		: Result.LatencyTotalMs;

	if (bCancelled)
	{
		Result.bSuccess = false;
		Result.ErrorMessage = ErrorOrFinalPayload.IsEmpty() ? TEXT("Cancelled.") : ErrorOrFinalPayload;
		return Result;
	}

	if (!bSuccess)
	{
		Result.bSuccess = false;
		Result.ErrorMessage = ErrorOrFinalPayload.IsEmpty() ? TEXT("Inference backend request failed.") : ErrorOrFinalPayload;
		return Result;
	}

	const FString FullDecoded = EGA_InferencePoolInternal::DecodeUtf8BufferToString(Slot.RawContentUtf8Buffer);
	const FString DecodedExplicitReasoning = EGA_InferencePoolInternal::DecodeUtf8BufferToString(Slot.ExplicitReasoningUtf8Buffer);
	FString ExtractedInlineThink;
	Result.RawStructuredJson = EGA_InferencePoolInternal::StripThinkBlocksAndExtractReasoning(FullDecoded, ExtractedInlineThink);

	if (Slot.Request.TaskKind == EEGA_InferenceTaskKind::ActorStream)
	{
		Result.ActorOutput = Slot.StreamParser.GetCurrentOutput();
		Result.ExtractedThinkTrace = !Slot.StreamParser.GetStrippedReasoning().IsEmpty()
			? Slot.StreamParser.GetStrippedReasoning()
			: (!ExtractedInlineThink.IsEmpty() ? ExtractedInlineThink : DecodedExplicitReasoning);

		const bool bStreamingParsedCleanly =
			Slot.StreamParser.IsJsonRootCompleted() && Slot.StreamParser.HasParsedAnyRecognizedField();

		if (!bStreamingParsedCleanly)
		{
			if (Result.RawStructuredJson.IsEmpty())
			{
				Result.bSuccess = false;
				Result.ErrorMessage = TEXT("ActorStream finished without producing structured JSON output.");
				return Result;
			}

			FString SchemaErr;
			if (!FEGA_SchemaCompiler::DeserializeJsonToStruct(Result.RawStructuredJson, Result.ActorOutput, &SchemaErr))
			{
				Result.bSuccess = false;
				Result.ErrorMessage = SchemaErr.IsEmpty()
					? TEXT("ActorStream returned malformed JSON payload.")
					: SchemaErr;
				return Result;
			}
		}

		if (!Result.ActorOutput.bEndConversation)
		{
			Result.ActorOutput.bEndConversation = FEGA_StreamingFieldParser::ExtractEndConversationFlagFromJson(Result.RawStructuredJson);
		}

		// Guard against truncated/speechless JSON (e.g. only subtext+face_emotion emitted without speech or tool call).
		const bool bHasNonEmptySpeech = !Result.ActorOutput.Speech.TrimStartAndEnd().IsEmpty();
		const bool bHasToolCall = Result.ActorOutput.McpToolCall.HasToolCall();
		if (!bHasNonEmptySpeech && !bHasToolCall)
		{
			Result.bSuccess = false;
			Result.ErrorMessage = TEXT("ActorStream returned truncated JSON missing both speech and mcp_tool_call.");
			return Result;
		}

		Result.bSuccess = true;
		return Result;
	}

	Result.ExtractedThinkTrace = !ExtractedInlineThink.IsEmpty() ? ExtractedInlineThink : DecodedExplicitReasoning;
	if (Result.RawStructuredJson.IsEmpty())
	{
		Result.bSuccess = false;
		Result.ErrorMessage = TEXT("Empty structured JSON payload returned by backend.");
		return Result;
	}

	if (Slot.Request.TaskKind == EEGA_InferenceTaskKind::MemoryConsolidation)
	{
		FString DeserializeError;
		Result.bSuccess = FEGA_SchemaCompiler::DeserializeJsonToStruct(
			Result.RawStructuredJson,
			Result.ConsolidationOutput,
			&DeserializeError);
		if (Result.bSuccess)
		{
			Result.ConsolidationOutput.SanitizeInPlace();
		}
		else
		{
			Result.ErrorMessage = DeserializeError;
		}
		return Result;
	}

	if (Slot.Request.TaskKind == EEGA_InferenceTaskKind::AutonomousPlan)
	{
		FString PlanDeserializeError;
		Result.bSuccess = FEGA_SchemaCompiler::DeserializeJsonToStruct(
			Result.RawStructuredJson,
			Result.AutonomousPlanOutput,
			&PlanDeserializeError);
		if (Result.bSuccess)
		{
			Result.AutonomousPlanOutput.SanitizeInPlace();
		}
		else
		{
			Result.ErrorMessage = PlanDeserializeError;
		}
		return Result;
	}

	if (Slot.Request.TaskKind == EEGA_InferenceTaskKind::ReActStep)
	{
		FString ReActDeserializeError;
		const bool bDirectParsed = FEGA_SchemaCompiler::DeserializeJsonToStruct(
			Result.RawStructuredJson,
			Result.ReActStepOutput,
			&ReActDeserializeError);

		TSharedPtr<FJsonObject> RootObj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Result.RawStructuredJson);
		const bool bParsedJsonObj = FJsonSerializer::Deserialize(Reader, RootObj) && RootObj.IsValid();

		if (bParsedJsonObj)
		{
			auto SerializeJsonObj = [](const TSharedPtr<FJsonObject>& Obj) -> FString
			{
				if (!Obj.IsValid()) return TEXT("{}");
				FString Out;
				const TSharedRef<EGA_InferencePoolInternal::FCompactJsonWriter> Writer =
					TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
				FJsonSerializer::Serialize(Obj.ToSharedRef(), Writer);
				return Out;
			};

			FString StepTypeStr;
			if (RootObj->TryGetStringField(TEXT("step_type"), StepTypeStr)
				|| RootObj->TryGetStringField(TEXT("StepType"), StepTypeStr))
			{
				Result.ReActStepOutput.StepType = StepTypeStr.TrimStartAndEnd();
			}

			FString ThoughtStr;
			if (RootObj->TryGetStringField(TEXT("thought"), ThoughtStr)
				|| RootObj->TryGetStringField(TEXT("Thought"), ThoughtStr))
			{
				Result.ReActStepOutput.Thought = ThoughtStr;
			}

			const TArray<TSharedPtr<FJsonValue>>* CallsArr = nullptr;
			if (RootObj->TryGetArrayField(TEXT("calls"), CallsArr)
				|| RootObj->TryGetArrayField(TEXT("Calls"), CallsArr))
			{
				if (CallsArr)
				{
					Result.ReActStepOutput.Calls.Reset();
					for (const TSharedPtr<FJsonValue>& CallVal : *CallsArr)
					{
						if (!CallVal.IsValid() || CallVal->Type != EJson::Object) continue;
						const TSharedPtr<FJsonObject> CallObj = CallVal->AsObject();
						if (!CallObj.IsValid()) continue;

						FEGA_ReActToolCallSpec Spec;
						if (!CallObj->TryGetStringField(TEXT("tool"), Spec.Tool)
							&& !CallObj->TryGetStringField(TEXT("Tool"), Spec.Tool)
							&& !CallObj->TryGetStringField(TEXT("tool_name"), Spec.Tool)
							&& !CallObj->TryGetStringField(TEXT("name"), Spec.Tool))
						{
							continue;
						}

						FString ArgsStr;
						const TSharedPtr<FJsonObject>* ArgsObjPtr = nullptr;
						if (CallObj->TryGetObjectField(TEXT("args"), ArgsObjPtr) && ArgsObjPtr && ArgsObjPtr->IsValid())
						{
							Spec.ArgsJson = SerializeJsonObj(*ArgsObjPtr);
						}
						else if (CallObj->TryGetObjectField(TEXT("Args"), ArgsObjPtr) && ArgsObjPtr && ArgsObjPtr->IsValid())
						{
							Spec.ArgsJson = SerializeJsonObj(*ArgsObjPtr);
						}
						else if (CallObj->TryGetObjectField(TEXT("arguments"), ArgsObjPtr) && ArgsObjPtr && ArgsObjPtr->IsValid())
						{
							Spec.ArgsJson = SerializeJsonObj(*ArgsObjPtr);
						}
						else if (CallObj->TryGetStringField(TEXT("args_json"), ArgsStr)
							|| CallObj->TryGetStringField(TEXT("ArgsJson"), ArgsStr)
							|| CallObj->TryGetStringField(TEXT("args"), ArgsStr))
						{
							Spec.ArgsJson = ArgsStr.IsEmpty() ? TEXT("{}") : ArgsStr;
						}
						else
						{
							Spec.ArgsJson = TEXT("{}");
						}

						Result.ReActStepOutput.Calls.Add(MoveTemp(Spec));
					}
				}
			}

			if (!Result.ReActStepOutput.IsToolCallsStep())
			{
				const TSharedPtr<FJsonObject>* NestedActorObj = nullptr;
				if ((RootObj->TryGetObjectField(TEXT("final_actor_output"), NestedActorObj)
					|| RootObj->TryGetObjectField(TEXT("FinalActorOutput"), NestedActorObj))
					&& NestedActorObj && NestedActorObj->IsValid())
				{
					const FString NestedActorJson = SerializeJsonObj(*NestedActorObj);
					FEGA_SchemaCompiler::DeserializeJsonToStruct(
						NestedActorJson,
						Result.ReActStepOutput.FinalActorOutput,
						nullptr);
					if (!Result.ReActStepOutput.FinalActorOutput.bEndConversation)
					{
						Result.ReActStepOutput.FinalActorOutput.bEndConversation =
							FEGA_StreamingFieldParser::ExtractEndConversationFlagFromJson(NestedActorJson);
					}
				}
				else if (Result.ReActStepOutput.FinalActorOutput.Speech.IsEmpty()
					&& (RootObj->HasField(TEXT("speech")) || RootObj->HasField(TEXT("Speech"))))
				{
					FEGA_SchemaCompiler::DeserializeJsonToStruct(
						Result.RawStructuredJson,
						Result.ReActStepOutput.FinalActorOutput,
						nullptr);
					if (!Result.ReActStepOutput.FinalActorOutput.bEndConversation)
					{
						Result.ReActStepOutput.FinalActorOutput.bEndConversation =
							FEGA_StreamingFieldParser::ExtractEndConversationFlagFromJson(Result.RawStructuredJson);
					}
				}
				Result.ActorOutput = Result.ReActStepOutput.FinalActorOutput;

				const TSharedPtr<FJsonObject>* NestedPlanObj = nullptr;
				if ((RootObj->TryGetObjectField(TEXT("final_autonomous_plan"), NestedPlanObj)
					|| RootObj->TryGetObjectField(TEXT("FinalAutonomousPlan"), NestedPlanObj))
					&& NestedPlanObj && NestedPlanObj->IsValid())
				{
					FEGA_SchemaCompiler::DeserializeJsonToStruct(
						SerializeJsonObj(*NestedPlanObj),
						Result.ReActStepOutput.FinalAutonomousPlan,
						nullptr);
					Result.ReActStepOutput.FinalAutonomousPlan.SanitizeInPlace();
				}
				else if (Result.ReActStepOutput.FinalAutonomousPlan.PlanSteps.IsEmpty()
					&& (RootObj->HasField(TEXT("plan_steps")) || RootObj->HasField(TEXT("PlanSteps"))))
				{
					FEGA_SchemaCompiler::DeserializeJsonToStruct(
						Result.RawStructuredJson,
						Result.ReActStepOutput.FinalAutonomousPlan,
						nullptr);
					Result.ReActStepOutput.FinalAutonomousPlan.SanitizeInPlace();
				}

				const TSharedPtr<FJsonObject>* NestedPeerObj = nullptr;
				if ((RootObj->TryGetObjectField(TEXT("final_peer_output"), NestedPeerObj)
					|| RootObj->TryGetObjectField(TEXT("FinalPeerOutput"), NestedPeerObj))
					&& NestedPeerObj && NestedPeerObj->IsValid())
				{
					FEGA_SchemaCompiler::DeserializeJsonToStruct(
						SerializeJsonObj(*NestedPeerObj),
						Result.ReActStepOutput.FinalPeerOutput,
						nullptr);
				}
				else if (Result.ReActStepOutput.FinalPeerOutput.Speech.IsEmpty()
					&& (RootObj->HasField(TEXT("speech")) || RootObj->HasField(TEXT("Speech"))))
				{
					FEGA_SchemaCompiler::DeserializeJsonToStruct(
						Result.RawStructuredJson,
						Result.ReActStepOutput.FinalPeerOutput,
						nullptr);
				}
			}

			Result.bSuccess = true;
		}
		else
		{
			Result.bSuccess = bDirectParsed;
			if (!Result.bSuccess)
			{
				Result.ErrorMessage = ReActDeserializeError.IsEmpty()
					? TEXT("ReActStep JSON failed to deserialize.")
					: ReActDeserializeError;
			}
		}
		return Result;
	}

	if (Slot.Request.TaskKind == EEGA_InferenceTaskKind::PeerDialogueTurn)
	{
		FString PeerDeserializeError;
		Result.bSuccess = FEGA_SchemaCompiler::DeserializeJsonToStruct(
			Result.RawStructuredJson,
			Result.PeerDialogueOutput,
			&PeerDeserializeError);
		if (!Result.bSuccess)
		{
			Result.ErrorMessage = PeerDeserializeError;
		}
		else if (Result.PeerDialogueOutput.Speech.TrimStartAndEnd().IsEmpty())
		{
			// Reject schema-bleed / truncated PeerDialogue JSON missing a real spoken line (fixes T28 drop).
			Result.bSuccess = false;
			Result.ErrorMessage = TEXT("PeerDialogueTurn JSON missing non-empty speech field.");
		}
		return Result;
	}

	FString BatchDeserializeError;
	Result.bSuccess = FEGA_SchemaCompiler::DeserializeJsonToStruct(
		Result.RawStructuredJson,
		Result.DirectorBatchOutput,
		&BatchDeserializeError);
	if (!Result.bSuccess)
	{
		Result.ErrorMessage = BatchDeserializeError;
	}
	return Result;
}

void UEGA_InferencePoolSubsystem::CompleteSlotAndPromoteNext(
	const FGuid& RequestId,
	bool bSuccess,
	bool bCancelled,
	const FString& ErrorOrFinalPayload,
	int32 HttpStatusCode)
{
	if (!RequestId.IsValid()) return;

	if (!IsInGameThread())
	{
		const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
		TArray<TFunction<void()>> MarshalCallbacks;
		MarshalCallbacks.Add([WeakSelf, RequestId, bSuccess, bCancelled, ErrorOrFinalPayload, HttpStatusCode]()
		{
			if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
			{
				Self->CompleteSlotAndPromoteNext(RequestId, bSuccess, bCancelled, ErrorOrFinalPayload, HttpStatusCode);
			}
		});
		DispatchOrQueueCallbacks(MoveTemp(MarshalCallbacks));
		return;
	}

	TArray<TFunction<void()>> FinalCallbacks;
	TOptional<FEGA_BackendConnectionFaultEvent> PendingTransportFault;

	{
		FScopeLock Lock(&StateMutex);
		TUniquePtr<FActiveInferenceSlot>* FoundSlot = ActiveSlots.Find(RequestId);
		if (!FoundSlot || !FoundSlot->IsValid()) return;

		TUniquePtr<FActiveInferenceSlot> CompletedSlot = MoveTemp(*FoundSlot);
		ActiveSlots.Remove(RequestId);
		MarkRequestFinishedIdLocked(RequestId);

		// Flush any trailing un-newline-terminated SSE line if HTTP stream closed without final \n
		if (!bCancelled && !CompletedSlot->PendingSSELineBytes.IsEmpty())
		{
			TConstArrayView<uint8> TrailingView = EGA_InferencePoolInternal::TrimAsciiWhitespaceView(CompletedSlot->PendingSSELineBytes);
			if (EGA_InferencePoolInternal::StartsWithAsciiPrefix(TrailingView, "data:"))
			{
				TrailingView = TrailingView.Slice(5, TrailingView.Num() - 5);
				if (!TrailingView.IsEmpty() && TrailingView[0] == ' ')
				{
					TrailingView = TrailingView.Slice(1, TrailingView.Num() - 1);
				}
			}
			bool bDummyDone = false;
			ProcessSingleSSEDataEventBytesLocked(*CompletedSlot, TrailingView, bDummyDone, FinalCallbacks);
			CompletedSlot->PendingSSELineBytes.Reset();
		}
		if (!bCancelled && !CompletedSlot->PendingMultiLineSSEDataBytes.IsEmpty())
		{
			bool bDummyDone = false;
			ProcessSingleSSEDataEventBytesLocked(*CompletedSlot, CompletedSlot->PendingMultiLineSSEDataBytes, bDummyDone, FinalCallbacks);
			CompletedSlot->PendingMultiLineSSEDataBytes.Reset();
		}

		// Non-streaming backend fallback: if backend only returned full response in OnCompleted without OnChunk
		if (bSuccess && !bCancelled && !CompletedSlot->bReceivedAnyChunk && !ErrorOrFinalPayload.IsEmpty())
		{
			const FTCHARToUTF8 Utf8Payload(*ErrorOrFinalPayload);
			FeedSlotContentBytesLocked(
				*CompletedSlot,
				TConstArrayView<uint8>(reinterpret_cast<const uint8*>(Utf8Payload.Get()), Utf8Payload.Length()),
				FinalCallbacks);
		}

		if (!bCancelled
			&& (CompletedSlot->Request.TaskKind == EEGA_InferenceTaskKind::ActorStream
				|| (CompletedSlot->Request.TaskKind == EEGA_InferenceTaskKind::ReActStep && CompletedSlot->Request.bStream)))
		{
			if (CompletedSlot->bInSyntheticReasoningThinkBlock)
			{
				static const ANSICHAR CloseThinkLiteral[] = "</think>";
				FeedSlotContentBytesLocked(
					*CompletedSlot,
					TConstArrayView<uint8>(reinterpret_cast<const uint8*>(CloseThinkLiteral), 8),
					FinalCallbacks);
				CompletedSlot->bInSyntheticReasoningThinkBlock = false;
			}

			TArray<TFunction<void()>>* PrevSink = CurrentLockedCallbackSink;
			CurrentLockedCallbackSink = &FinalCallbacks;
			CompletedSlot->StreamParser.FinishStream();
			CurrentLockedCallbackSink = PrevSink;
		}

		const FEGA_InferenceCompletionResult FinalResult = BuildCompletionResultLocked(
			*CompletedSlot,
			bSuccess,
			bCancelled,
			ErrorOrFinalPayload);
		const FEGA_OnInferenceRequestCompletedCallback PerReqCompleted = CompletedSlot->Callbacks.OnCompleted;
		const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;

		if (!bSuccess && !bCancelled && !bShuttingDown.load(std::memory_order_acquire) && !CompletedSlot->bUsedMockDispatch)
		{
			const FEGA_FeatureConfig ActiveConfig = UEGA_DeveloperSettings::GetActiveConfig();
			const FString BackendLabel = ResolveBackendDisplayLabel(ActiveConfig, CompletedSlot->LaunchingCustomBackend);
			const EEGA_BackendConnectionFaultKind FaultKind = ClassifyTransportFault(
				BackendLabel,
				ErrorOrFinalPayload,
				HttpStatusCode,
				bCancelled);
			if (FaultKind != EEGA_BackendConnectionFaultKind::None)
			{
				FEGA_BackendConnectionFaultEvent FaultEvt;
				FaultEvt.BackendLabel = BackendLabel;
				FaultEvt.FaultKind = FaultKind;
				FaultEvt.HttpStatusCode = HttpStatusCode;
				FaultEvt.SanitizedErrorDetail = ErrorOrFinalPayload;
				FaultEvt.AffectedNPCId = CompletedSlot->Request.NPCId;
				FaultEvt.TimestampUtc = FDateTime::UtcNow().ToIso8601();
				PendingTransportFault = MoveTemp(FaultEvt);
			}
		}

		TOptional<FEGA_PromptInspectRecord> OptionalInspectRecord;
		if (!bCancelled)
		{
			FEGA_PromptInspectRecord Rec;
			Rec.NPCId = CompletedSlot->Request.NPCId;
			Rec.SubjectKey = CompletedSlot->Request.SubjectKey;
			Rec.TaskType = EGA_InferencePoolInternal::TaskKindToInspectorString(CompletedSlot->Request.TaskKind);
			Rec.SystemPrompt = CompletedSlot->Request.SystemPrompt;
			Rec.UserPrompt = CompletedSlot->Request.UserPrompt;
			Rec.RawResponse = !FinalResult.RawStructuredJson.IsEmpty()
				? FinalResult.RawStructuredJson
				: EGA_InferencePoolInternal::DecodeUtf8BufferToString(CompletedSlot->RawContentUtf8Buffer);
			Rec.TTFTMs = static_cast<float>(FinalResult.LatencyTTFTMs);
			Rec.TotalLatencyMs = static_cast<float>(FinalResult.LatencyTotalMs);
			Rec.bSucceeded = FinalResult.bSuccess;
			Rec.ErrorMessage = FinalResult.ErrorMessage;

			if (CompletedSlot->Request.TaskKind == EEGA_InferenceTaskKind::ActorStream)
			{
				Rec.ParsedSpeech = FinalResult.ActorOutput.Speech;
				if (FinalResult.ActorOutput.McpToolCall.HasToolCall())
				{
					Rec.ParsedToolName = FinalResult.ActorOutput.McpToolCall.ToolName;
					Rec.ParsedToolArgsJson = FString::Printf(
						TEXT("{\"target_id\":\"%s\",\"quantity\":%d,\"unit_price_ratio\":%.2f,\"payload_json\":%s}"),
						*FinalResult.ActorOutput.McpToolCall.TargetId,
						FinalResult.ActorOutput.McpToolCall.Quantity,
						FinalResult.ActorOutput.McpToolCall.UnitPriceRatio,
						FinalResult.ActorOutput.McpToolCall.PayloadJson.IsEmpty()
							? TEXT("{}")
							: *FinalResult.ActorOutput.McpToolCall.PayloadJson);
				}
			}

			FEGA_PromptWireMetadata WireMeta;
			if (FEGA_PromptInspectorRecorder::Get().ConsumeWireMetadataForRequest(CompletedSlot->Request.RequestId, WireMeta))
			{
				Rec.BackendName = WireMeta.BackendName;
				Rec.ModelName = WireMeta.ModelName;
				Rec.AccountLabel = WireMeta.AccountLabel;
				Rec.IsolatedAcpSessionId = WireMeta.IsolatedAcpSessionId;
				Rec.IsolationDirName = WireMeta.IsolationDirName;
				Rec.bSessionIsolated = WireMeta.bSessionIsolated;
				Rec.ExactWirePrompt = WireMeta.ExactWirePrompt;
			}
			else
			{
				Rec.BackendName = IsValid(CustomLLMBackend.GetObject())
					? CustomLLMBackend.GetObject()->GetClass()->GetName()
					: TEXT("CloudHTTP");
				Rec.ModelName = UEGA_DeveloperSettings::GetActiveConfig().CloudEndpoint.ModelName;
				Rec.IsolationDirName = TEXT("antigravity-ega-ephemeral");
				Rec.bSessionIsolated = true;
			}

			OptionalInspectRecord = MoveTemp(Rec);
		}

		FinalCallbacks.Add([WeakSelf, PerReqCompleted, FinalResult, OptionalInspectRecord = MoveTemp(OptionalInspectRecord)]() mutable
		{
			if (OptionalInspectRecord.IsSet())
			{
				if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
				{
					if (UGameInstance* GI = Self->GetGameInstance())
					{
						EGA_InferencePoolInternal::EnsurePromptInspectorSessionForWorld(GI->GetWorld());
					}
				}
				FEGA_PromptInspectorRecorder::Get().RecordTurn(MoveTemp(OptionalInspectRecord.GetValue()));
			}
			PerReqCompleted.ExecuteIfBound(FinalResult);
			if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
			{
				Self->OnInferenceCompleted.Broadcast(FinalResult);
			}
		});
	}

	DispatchOrQueueCallbacks(MoveTemp(FinalCallbacks));

	if (PendingTransportFault.IsSet())
	{
		ReportBackendConnectionFault(PendingTransportFault.GetValue());
	}

	TArray<TFunction<void()>> PromoteCallbacks;
	PumpFairScheduler(PromoteCallbacks);
	if (!PromoteCallbacks.IsEmpty())
	{
		DispatchOrQueueCallbacks(MoveTemp(PromoteCallbacks));
	}
}

FOnEGABackendConnectionFault& UEGA_InferencePoolSubsystem::OnBackendConnectionFault()
{
	return BackendConnectionFaultDelegate;
}

FString UEGA_InferencePoolSubsystem::ResolveBackendDisplayLabel(
	const FEGA_FeatureConfig& Config,
	const TScriptInterface<IEGA_LLMBackendPort>& ActiveCustomBackend)
{
	if (Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree) return TEXT("OfflineNoLLM");

	if (UObject* BackendObj = ActiveCustomBackend.GetObject(); IsValid(BackendObj))
	{
		const FString ClassName = BackendObj->GetClass()->GetName();
		if (ClassName.Contains(TEXT("ScenarioSim"), ESearchCase::IgnoreCase)
			|| ClassName.Contains(TEXT("Offline"), ESearchCase::IgnoreCase)
			|| ClassName.Contains(TEXT("Mock"), ESearchCase::IgnoreCase))
		{
			return TEXT("OfflineNoLLM");
		}
		if (ClassName.Contains(TEXT("AgyCli"), ESearchCase::IgnoreCase)) return TEXT("Agy CLI");
		return ClassName;
	}

	const FString LowerUrl = Config.CloudEndpoint.ApiBaseUrl.ToLower();
	if (LowerUrl.Contains(TEXT("trycloudflare.com"))
		|| LowerUrl.Contains(TEXT("ngrok"))
		|| LowerUrl.Contains(TEXT("colab"))
		|| LowerUrl.Contains(TEXT("gradio.live"))
		|| LowerUrl.Contains(TEXT("loca.lt")))
	{
		return TEXT("Colab");
	}
	if (EGA_InferencePoolInternal::IsLocalhostEndpointUrl(Config.CloudEndpoint.ApiBaseUrl))
	{
		return TEXT("Local HTTP");
	}
	return TEXT("API Key");
}

EEGA_BackendConnectionFaultKind UEGA_InferencePoolSubsystem::ClassifyTransportFault(
	const FString& BackendLabel,
	const FString& ErrorMessage,
	int32 HttpStatusCode,
	bool bWasCancelled)
{
	if (bWasCancelled) return EEGA_BackendConnectionFaultKind::None;

	// Never trigger fault guard for offline / simulator / mock backends.
	if (BackendLabel.Contains(TEXT("OfflineNoLLM"), ESearchCase::IgnoreCase)
		|| BackendLabel.Contains(TEXT("ScenarioSim"), ESearchCase::IgnoreCase)
		|| BackendLabel.Contains(TEXT("Offline"), ESearchCase::IgnoreCase)
		|| BackendLabel.Contains(TEXT("Mock"), ESearchCase::IgnoreCase)
		|| BackendLabel.Contains(TEXT("Tier0"), ESearchCase::IgnoreCase))
	{
		return EEGA_BackendConnectionFaultKind::None;
	}

	// HTTP 2xx means transport succeeded (any downstream failure is a benign JSON/schema error, never a disconnect).
	if (HttpStatusCode >= 200 && HttpStatusCode < 300) return EEGA_BackendConnectionFaultKind::None;

	const FString LowerErr = ErrorMessage.ToLower();

	// Intentional cancellation, shutdown, or graceful stop strings must never trigger the fault guard.
	if (LowerErr.Contains(TEXT("cancelled"))
		|| LowerErr.Contains(TEXT("canceled"))
		|| LowerErr.Contains(TEXT("persistent agy acp server stopped"))
		|| LowerErr.Contains(TEXT("disabled by emergentagentengine")))
	{
		return EEGA_BackendConnectionFaultKind::None;
	}

	// Pure model-output / JSON parse errors when transport succeeded (HttpStatusCode == 0 and no process exit/crash/pipe error).
	if (HttpStatusCode == 0
		&& !LowerErr.Contains(TEXT("exited with code"))
		&& !LowerErr.Contains(TEXT("exited unexpectedly"))
		&& !LowerErr.Contains(TEXT("failed to launch"))
		&& (LowerErr.Contains(TEXT("returned empty structured response"))
			|| LowerErr.Contains(TEXT("truncated actorstream"))
			|| LowerErr.Contains(TEXT("missing non-empty speech"))
			|| LowerErr.Contains(TEXT("failed to deserialize"))
			|| LowerErr.Contains(TEXT("json schema"))
			|| LowerErr.Contains(TEXT("invalid json"))))
	{
		return EEGA_BackendConnectionFaultKind::None;
	}

	// Exact HTTP status code classification first (highest precision).
	if (HttpStatusCode == 401 || HttpStatusCode == 403) return EEGA_BackendConnectionFaultKind::AuthOrApiKeyError;
	if (HttpStatusCode == 429) return EEGA_BackendConnectionFaultKind::QuotaOrRateLimit;
	if (HttpStatusCode == 408 || HttpStatusCode == 504) return EEGA_BackendConnectionFaultKind::Timeout;
	if ((HttpStatusCode >= 500 && HttpStatusCode <= 599) || HttpStatusCode == 404)
	{
		return EEGA_BackendConnectionFaultKind::EndpointUnavailable;
	}

	// Auth / API Key errors in text (covers Agy CLI auth expiry & pre-flight missing API key).
	if (LowerErr.Contains(TEXT("401"))
		|| LowerErr.Contains(TEXT("403"))
		|| LowerErr.Contains(TEXT("unauthorized"))
		|| LowerErr.Contains(TEXT("forbidden"))
		|| LowerErr.Contains(TEXT("invalid api key"))
		|| LowerErr.Contains(TEXT("invalid_api_key"))
		|| LowerErr.Contains(TEXT("missing api key"))
		|| LowerErr.Contains(TEXT("authentication"))
		|| LowerErr.Contains(TEXT("unauthenticated"))
		|| LowerErr.Contains(TEXT("not logged in"))
		|| LowerErr.Contains(TEXT("login expired"))
		|| LowerErr.Contains(TEXT("token expired"))
		|| LowerErr.Contains(TEXT("auth failed"))
		|| LowerErr.Contains(TEXT("invalid_grant"))
		|| ErrorMessage.Contains(TEXT("未登录"))
		|| ErrorMessage.Contains(TEXT("登录过期"))
		|| ErrorMessage.Contains(TEXT("鉴权失败"))
		|| ErrorMessage.Contains(TEXT("认证失败"))
		|| ErrorMessage.Contains(TEXT("密钥无效")))
	{
		return EEGA_BackendConnectionFaultKind::AuthOrApiKeyError;
	}

	// Quota / Rate-limit errors.
	if (LowerErr.Contains(TEXT("429"))
		|| LowerErr.Contains(TEXT("rate limit"))
		|| LowerErr.Contains(TEXT("rate_limit"))
		|| LowerErr.Contains(TEXT("quota"))
		|| LowerErr.Contains(TEXT("too many requests"))
		|| LowerErr.Contains(TEXT("insufficient_quota"))
		|| LowerErr.Contains(TEXT("resource_exhausted"))
		|| ErrorMessage.Contains(TEXT("配额"))
		|| ErrorMessage.Contains(TEXT("额度"))
		|| ErrorMessage.Contains(TEXT("限流")))
	{
		return EEGA_BackendConnectionFaultKind::QuotaOrRateLimit;
	}

	// Timeout errors.
	if (LowerErr.Contains(TEXT("timed out"))
		|| LowerErr.Contains(TEXT("timeout"))
		|| LowerErr.Contains(TEXT("time out"))
		|| LowerErr.Contains(TEXT("deadline exceeded"))
		|| LowerErr.Contains(TEXT("504"))
		|| LowerErr.Contains(TEXT("408"))
		|| ErrorMessage.Contains(TEXT("超时")))
	{
		return EEGA_BackendConnectionFaultKind::Timeout;
	}

	// Subprocess crash / launch failure (Agy CLI / ACP daemon).
	if (LowerErr.Contains(TEXT("exited unexpectedly"))
		|| LowerErr.Contains(TEXT("exited with code"))
		|| LowerErr.Contains(TEXT("failed to launch"))
		|| LowerErr.Contains(TEXT("process crashed"))
		|| LowerErr.Contains(TEXT("crashed"))
		|| LowerErr.Contains(TEXT("terminated unexpectedly"))
		|| LowerErr.Contains(TEXT("createpipe failed"))
		|| LowerErr.Contains(TEXT("failed creating async stdin"))
		|| ErrorMessage.Contains(TEXT("进程已退出"))
		|| ErrorMessage.Contains(TEXT("进程崩溃"))
		|| ErrorMessage.Contains(TEXT("启动失败")))
	{
		return EEGA_BackendConnectionFaultKind::ProcessCrashed;
	}

	// Endpoint unavailable / 5xx / Colab tunnel offline.
	if (LowerErr.Contains(TEXT("500"))
		|| LowerErr.Contains(TEXT("502"))
		|| LowerErr.Contains(TEXT("503"))
		|| LowerErr.Contains(TEXT("530"))
		|| LowerErr.Contains(TEXT("bad gateway"))
		|| LowerErr.Contains(TEXT("service unavailable"))
		|| LowerErr.Contains(TEXT("cloudflare"))
		|| LowerErr.Contains(TEXT("tunnel"))
		|| LowerErr.Contains(TEXT("1033"))
		|| LowerErr.Contains(TEXT("apibaseurl is empty"))
		|| LowerErr.Contains(TEXT("reported unavailable"))
		|| ErrorMessage.Contains(TEXT("隧道已离线"))
		|| ErrorMessage.Contains(TEXT("隧道断开"))
		|| ErrorMessage.Contains(TEXT("不可用")))
	{
		return EEGA_BackendConnectionFaultKind::EndpointUnavailable;
	}

	// Connection lost / EOF / pipe / socket / DNS / TLS / ACP transport failures.
	if (LowerErr.Contains(TEXT("eof"))
		|| LowerErr.Contains(TEXT("broken pipe"))
		|| LowerErr.Contains(TEXT("pipe"))
		|| LowerErr.Contains(TEXT("connection refused"))
		|| LowerErr.Contains(TEXT("connection reset"))
		|| LowerErr.Contains(TEXT("connection closed"))
		|| LowerErr.Contains(TEXT("disconnected"))
		|| LowerErr.Contains(TEXT("unable to connect"))
		|| LowerErr.Contains(TEXT("could not connect"))
		|| LowerErr.Contains(TEXT("connect failed"))
		|| LowerErr.Contains(TEXT("network error"))
		|| LowerErr.Contains(TEXT("dns"))
		|| LowerErr.Contains(TEXT("tls"))
		|| LowerErr.Contains(TEXT("ssl"))
		|| LowerErr.Contains(TEXT("socket"))
		|| LowerErr.Contains(TEXT("connected=0"))
		|| LowerErr.Contains(TEXT("agy acp "))
		|| LowerErr.Contains(TEXT("stdin"))
		|| ErrorMessage.Contains(TEXT("无法连接"))
		|| ErrorMessage.Contains(TEXT("连接中断"))
		|| ErrorMessage.Contains(TEXT("连接断开"))
		|| ErrorMessage.Contains(TEXT("网络错误")))
	{
		return EEGA_BackendConnectionFaultKind::ConnectionLost;
	}

	// Pure JSON / schema parse failures or unknown benign strings do NOT trigger transport fault guard.
	return EEGA_BackendConnectionFaultKind::None;
}

void UEGA_InferencePoolSubsystem::ReportBackendConnectionFault(const FEGA_BackendConnectionFaultEvent& FaultEvent)
{
	if (bShuttingDown.load(std::memory_order_acquire)) return;
	if (FaultEvent.FaultKind == EEGA_BackendConnectionFaultKind::None) return;
	if (FaultEvent.BackendLabel.Contains(TEXT("OfflineNoLLM"), ESearchCase::IgnoreCase)
		|| FaultEvent.BackendLabel.Contains(TEXT("ScenarioSim"), ESearchCase::IgnoreCase))
	{
		return;
	}

	if (!IsInGameThread())
	{
		const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
		AsyncTask(ENamedThreads::GameThread, [WeakSelf, FaultEvent]()
		{
			if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
			{
				Self->ReportBackendConnectionFault(FaultEvent);
			}
		});
		return;
	}

	// Debounce burst failures: fire exactly ONCE per outage incident until AcknowledgeBackendConnectionFault() is called.
	if (bBackendConnectionFaultActive) return;

	FEGA_BackendConnectionFaultEvent SanitizedEvent = FaultEvent;
	if (SanitizedEvent.BackendLabel.IsEmpty()) SanitizedEvent.BackendLabel = TEXT("LLM");
	SanitizedEvent.SanitizedErrorDetail = FEGA_PromptInspectorRecorder::SanitizeNoSecrets(FaultEvent.SanitizedErrorDetail);
	if (SanitizedEvent.TimestampUtc.IsEmpty()) SanitizedEvent.TimestampUtc = FDateTime::UtcNow().ToIso8601();

	bBackendConnectionFaultActive = true;
	LastBackendConnectionFault = SanitizedEvent;

	UE_LOG(
		LogEGA,
		Warning,
		TEXT("[EGA_ConnectionFault] Backend=%s Kind=%d Http=%d NPC=%s Detail=%s"),
		*LastBackendConnectionFault.BackendLabel,
		static_cast<int32>(LastBackendConnectionFault.FaultKind),
		LastBackendConnectionFault.HttpStatusCode,
		*LastBackendConnectionFault.AffectedNPCId.ToString(),
		*LastBackendConnectionFault.SanitizedErrorDetail);

	BackendConnectionFaultDelegate.Broadcast(LastBackendConnectionFault);
}

void UEGA_InferencePoolSubsystem::AcknowledgeBackendConnectionFault()
{
	bBackendConnectionFaultActive = false;
}

bool UEGA_InferencePoolSubsystem::IsBackendConnectionFaultActive() const
{
	return bBackendConnectionFaultActive;
}

const FEGA_BackendConnectionFaultEvent& UEGA_InferencePoolSubsystem::GetLastBackendConnectionFault() const
{
	return LastBackendConnectionFault;
}

void UEGA_InferencePoolSubsystem::DispatchOrQueueCallbacks(TArray<TFunction<void()>>&& CallbacksToDispatch)
{
	if (CallbacksToDispatch.IsEmpty()) return;

	if (IsInGameThread())
	{
		FlushPendingGameThreadCallbacks();
		for (TFunction<void()>& Callback : CallbacksToDispatch)
		{
			if (Callback) Callback();
		}
		return;
	}

	{
		FScopeLock QueueLock(&CallbackQueueMutex);
		for (TFunction<void()>& Callback : CallbacksToDispatch)
		{
			if (Callback) PendingGameThreadCallbacks.Add(MoveTemp(Callback));
		}
	}

	const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;
	AsyncTask(ENamedThreads::GameThread, [WeakSelf]()
	{
		if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get())
		{
			Self->FlushPendingGameThreadCallbacks();
		}
	});
}

int32 UEGA_InferencePoolSubsystem::FlushPendingGameThreadCallbacks()
{
	int32 ExecutedCount = 0;
	while (true)
	{
		TArray<TFunction<void()>> Batch;
		{
			FScopeLock QueueLock(&CallbackQueueMutex);
			if (PendingGameThreadCallbacks.IsEmpty()) break;
			Batch = MoveTemp(PendingGameThreadCallbacks);
			PendingGameThreadCallbacks.Reset();
		}

		for (TFunction<void()>& Callback : Batch)
		{
			if (Callback)
			{
				Callback();
				++ExecutedCount;
			}
		}
	}
	return ExecutedCount;
}

FString UEGA_InferencePoolSubsystem::BuildModelsUrl(const FString& ApiBaseUrl)
{
	const FString CleanBase = EGA_InferencePoolInternal::CleanTrimmedUrl(ApiBaseUrl);
	if (CleanBase.IsEmpty()) return FString();
	if (CleanBase.EndsWith(TEXT("/models"), ESearchCase::IgnoreCase)) return CleanBase;
	if (CleanBase.EndsWith(TEXT("/chat/completions"), ESearchCase::IgnoreCase))
	{
		return EGA_InferencePoolInternal::CleanTrimmedUrl(CleanBase.Left(CleanBase.Len() - 17)) + TEXT("/models");
	}
	return EGA_InferencePoolInternal::EnsureOpenAIV1BasePath(CleanBase) + TEXT("/models");
}

FString UEGA_InferencePoolSubsystem::DeriveSystem1EvaluateUrl(const FEGA_FeatureConfig& Config)
{
	return EGA_InferencePoolInternal::DeriveSystem1UrlForLeaf(
		Config.SensoryAndAntiAbuse.System1EndpointUrlOverride,
		Config.CloudEndpoint.ApiBaseUrl,
		TEXT("evaluate"));
}

FString UEGA_InferencePoolSubsystem::DeriveSystem1HealthUrl(const FEGA_FeatureConfig& Config)
{
	return EGA_InferencePoolInternal::DeriveSystem1UrlForLeaf(
		Config.SensoryAndAntiAbuse.System1EndpointUrlOverride,
		Config.CloudEndpoint.ApiBaseUrl,
		TEXT("health"));
}

int32 UEGA_InferencePoolSubsystem::GetActiveAuxiliaryHttpRequestCount() const
{
	FScopeLock Lock(&StateMutex);
	return ActiveAuxHttpRequests.Num();
}

bool UEGA_InferencePoolSubsystem::CancelSystem1HttpRequest(FGuid RequestId)
{
	if (!RequestId.IsValid()) return false;

	FHttpRequestPtr HttpToCancel;
	{
		FScopeLock Lock(&StateMutex);
		if (FHttpRequestPtr* Found = ActiveAuxHttpRequests.Find(RequestId))
		{
			HttpToCancel = *Found;
			ActiveAuxHttpRequests.Remove(RequestId);
		}
	}

	if (!HttpToCancel.IsValid()) return false;
	HttpToCancel->CancelRequest();
	return true;
}

FGuid UEGA_InferencePoolSubsystem::EvaluateSystem1HttpAsync(
	const FEGA_System1HttpRequest& Request,
	FOnEGASystem1HttpCompleted OnCompleted)
{
	if (IsInGameThread() && !CachedWeakSelf.IsValid()) CachedWeakSelf = this;

	const FGuid AssignedId = Request.RequestId.IsValid() ? Request.RequestId : FGuid::NewGuid();
	const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;

	auto DispatchImmediateFailure = [WeakSelf, AssignedId, OnCompleted](const FString& ErrorMsg)
	{
		FEGA_System1HttpResponse FailResp;
		FailResp.RequestId = AssignedId;
		FailResp.bSuccess = false;
		FailResp.ErrorMessage = ErrorMsg;

		if (IsInGameThread())
		{
			OnCompleted.ExecuteIfBound(FailResp);
			return;
		}
		AsyncTask(ENamedThreads::GameThread, [WeakSelf, OnCompleted, FailResp]()
		{
			if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get(); IsValid(Self) && !Self->bShuttingDown.load(std::memory_order_acquire))
			{
				OnCompleted.ExecuteIfBound(FailResp);
			}
		});
	};

	if (bShuttingDown.load(std::memory_order_acquire))
	{
		DispatchImmediateFailure(TEXT("InferencePoolSubsystem is shutting down."));
		return FGuid();
	}

	if (!HasPoolAuthority())
	{
		DispatchImmediateFailure(TEXT("System 1 HTTP evaluation blocked on non-authoritative NM_Client."));
		return FGuid();
	}

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	const FString EndpointUrl = !Request.EndpointUrlOverride.TrimStartAndEnd().IsEmpty()
		? EGA_InferencePoolInternal::DeriveSystem1UrlForLeaf(Request.EndpointUrlOverride, Config.CloudEndpoint.ApiBaseUrl, TEXT("evaluate"))
		: DeriveSystem1EvaluateUrl(Config);

	if (EndpointUrl.IsEmpty())
	{
		DispatchImmediateFailure(TEXT("System 1 endpoint URL is empty (neither System1EndpointUrlOverride nor CloudEndpoint.ApiBaseUrl is set)."));
		return FGuid();
	}

	const FString ApiKey = ResolveEffectiveApiKeyForUrl(EndpointUrl, Config);
	if (ApiKey.IsEmpty()
		&& !EGA_InferencePoolInternal::IsLocalhostEndpointUrl(EndpointUrl)
		&& !Config.CloudEndpoint.bAllowEmptyApiKey)
	{
		DispatchImmediateFailure(FString::Printf(
			TEXT("Missing API key in OS environment variable '%s' for remote System 1 endpoint '%s'."),
			*Config.CloudEndpoint.ApiKeyEnvVarName,
			*EndpointUrl));
		return FGuid();
	}

	const float RawThreshold = (Request.Threshold > 0.0f)
		? Request.Threshold
		: Config.SensoryAndAntiAbuse.System1JailbreakThreshold;
	const float EffectiveThreshold = FMath::Clamp(RawThreshold, 0.1f, 1.0f);

	TSharedRef<FJsonObject> RootPayload = MakeShared<FJsonObject>();
	RootPayload->SetStringField(TEXT("player_text"), Request.PlayerText);
	RootPayload->SetStringField(TEXT("npc_id"), Request.NPCId.IsNone() ? TEXT("") : Request.NPCId.ToString());
	RootPayload->SetStringField(TEXT("location_tag"), Request.LocationTag);
	RootPayload->SetBoolField(TEXT("has_held_evidence"), Request.bHasHeldEvidence);

	TArray<TSharedPtr<FJsonValue>> SkillValues;
	SkillValues.Reserve(Request.CandidateSkills.Num());
	for (const FString& SkillTag : Request.CandidateSkills)
	{
		SkillValues.Add(MakeShared<FJsonValueString>(SkillTag));
	}
	RootPayload->SetArrayField(TEXT("candidate_skills"), SkillValues);
	RootPayload->SetNumberField(TEXT("threshold"), EffectiveThreshold);

	FString SerializedBody;
	{
		TSharedRef<EGA_InferencePoolInternal::FCompactJsonWriter> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&SerializedBody);
		FJsonSerializer::Serialize(RootPayload, Writer);
	}

	const float RawTimeoutMs = (Request.TimeoutMs > 0.0f)
		? Request.TimeoutMs
		: Config.SensoryAndAntiAbuse.System1HttpTimeoutMs;
	const float EffectiveTimeoutMs = FMath::Clamp(RawTimeoutMs, 50.0f, 10000.0f);
	const double StartSeconds = FPlatformTime::Seconds();

	FHttpRequestRef HttpReq = FHttpModule::Get().CreateRequest();
	HttpReq->SetVerb(TEXT("POST"));
	HttpReq->SetURL(EndpointUrl);
	HttpReq->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	HttpReq->SetHeader(TEXT("Accept"), TEXT("application/json"));
	EGA_InferencePoolInternal::ApplyAuthAndTunnelHeaders(HttpReq, EndpointUrl, ApiKey, Config);
	HttpReq->SetTimeout(EffectiveTimeoutMs / 1000.0f);
	HttpReq->SetContentAsString(SerializedBody);

	HttpReq->OnProcessRequestComplete().BindLambda(
		[WeakSelf, AssignedId, StartSeconds, OnCompleted](
			FHttpRequestPtr FinishedReq,
			FHttpResponsePtr Response,
			bool bConnectedSuccessfully)
		{
			UEGA_InferencePoolSubsystem* Self = WeakSelf.Get();
			if (!IsValid(Self) || Self->bShuttingDown.load(std::memory_order_acquire)) return;

			bool bWasStillActive = false;
			{
				FScopeLock Lock(&Self->StateMutex);
				bWasStillActive = (Self->ActiveAuxHttpRequests.Remove(AssignedId) > 0);
			}

			const EHttpFailureReason FailureReason = FinishedReq.IsValid()
				? FinishedReq->GetFailureReason()
				: EHttpFailureReason::None;

			// Suppress completion callback on intentional cancellation so System 1 circuit breaker does not trip
			// and cancelled/torn-down turns do not fall back to local rules & launch System 2.
			if (!bWasStillActive || FailureReason == EHttpFailureReason::Cancelled) return;

			FEGA_System1HttpResponse Resp;
			Resp.RequestId = AssignedId;
			Resp.RoundTripLatencyMs = FMath::Max(0.0, (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
			Resp.HttpStatusCode = Response.IsValid() ? Response->GetResponseCode() : 0;

			if (!bConnectedSuccessfully || !Response.IsValid())
			{
				Resp.bSuccess = false;
				Resp.bTimedOut = (FailureReason == EHttpFailureReason::TimedOut);
				Resp.ErrorMessage = FString::Printf(
					TEXT("System 1 HTTP request failed (Connected=%d, Reason=%s, StatusCode=%d)."),
					bConnectedSuccessfully ? 1 : 0,
					LexToString(FailureReason),
					Resp.HttpStatusCode);
				OnCompleted.ExecuteIfBound(Resp);
				return;
			}

			const FString BodyStr = Response->GetContentAsString();
			Resp.RawResponseBody = BodyStr;

			if (!EHttpResponseCodes::IsOk(Resp.HttpStatusCode))
			{
				Resp.bSuccess = false;
				FString TrimmedErr = BodyStr.TrimStartAndEnd();
				TrimmedErr.LeftInline(512, EAllowShrinking::No);
				Resp.ErrorMessage = TrimmedErr.IsEmpty()
					? FString::Printf(TEXT("System 1 HTTP %d error."), Resp.HttpStatusCode)
					: FString::Printf(TEXT("System 1 HTTP %d: %s"), Resp.HttpStatusCode, *TrimmedErr);
				OnCompleted.ExecuteIfBound(Resp);
				return;
			}

			if (EGA_InferencePoolInternal::IsHtmlInterstitialResponse(Response, BodyStr))
			{
				Resp.bSuccess = false;
				Resp.ErrorMessage = TEXT("Received HTML interstitial instead of System 1 JSON.");
				OnCompleted.ExecuteIfBound(Resp);
				return;
			}

			TSharedPtr<FJsonObject> JsonObj;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(BodyStr);
			if (!FJsonSerializer::Deserialize(Reader, JsonObj) || !JsonObj.IsValid())
			{
				Resp.bSuccess = false;
				Resp.ErrorMessage = TEXT("Failed to parse JSON response from /system1/evaluate.");
				OnCompleted.ExecuteIfBound(Resp);
				return;
			}

			double NumVal = 0.0;
			if (JsonObj->TryGetNumberField(TEXT("jailbreak_prob"), NumVal)
				|| JsonObj->TryGetNumberField(TEXT("jailbreak_score"), NumVal))
			{
				Resp.JailbreakProb = FMath::Clamp(static_cast<float>(NumVal), 0.0f, 1.0f);
			}

			FString StrVal;
			if (JsonObj->TryGetStringField(TEXT("reflex_emotion"), StrVal))
			{
				const FString CleanEmotion = StrVal.TrimStartAndEnd();
				if (!CleanEmotion.IsEmpty()) Resp.ReflexEmotion = CleanEmotion;
			}
			Resp.ParsedReflexEmotion = EGA_InferencePoolInternal::ParseEnumLiteralCaseInsensitive<EEGA_FaceEmotion>(
				Resp.ReflexEmotion,
				EEGA_FaceEmotion::Neutral);

			if (JsonObj->TryGetStringField(TEXT("reflex_gesture"), StrVal))
			{
				const FString CleanGesture = StrVal.TrimStartAndEnd();
				if (!CleanGesture.IsEmpty()) Resp.ReflexGesture = CleanGesture;
			}
			Resp.ParsedReflexGesture = EGA_InferencePoolInternal::ParseEnumLiteralCaseInsensitive<EEGA_GestureIntent>(
				Resp.ReflexGesture,
				EEGA_GestureIntent::None);

			if (JsonObj->TryGetStringField(TEXT("skill_intent_tag"), StrVal))
			{
				Resp.SkillIntentTag = StrVal.TrimStartAndEnd();
			}
			if (JsonObj->TryGetNumberField(TEXT("offense_score"), NumVal))
			{
				Resp.OffenseScore = FMath::Clamp(static_cast<float>(NumVal), 0.0f, 1.0f);
			}
			if (JsonObj->TryGetNumberField(TEXT("latency_ms"), NumVal))
			{
				Resp.ServerLatencyMs = FMath::Max(0.0f, static_cast<float>(NumVal));
			}
			if (JsonObj->TryGetStringField(TEXT("model_id"), StrVal))
			{
				Resp.ModelId = StrVal.TrimStartAndEnd();
			}

			Resp.bSuccess = true;
			OnCompleted.ExecuteIfBound(Resp);
		});

	{
		FScopeLock Lock(&StateMutex);
		ActiveAuxHttpRequests.Add(AssignedId, HttpReq);
	}

	if (!HttpReq->ProcessRequest())
	{
		{
			FScopeLock Lock(&StateMutex);
			ActiveAuxHttpRequests.Remove(AssignedId);
		}
		DispatchImmediateFailure(TEXT("IHttpRequest::ProcessRequest() failed to start for /system1/evaluate."));
		return FGuid();
	}

	return AssignedId;
}

void UEGA_InferencePoolSubsystem::ProbeCloudEndpointHealthAsync(FOnEGAEndpointHealthProbed OnCompleted)
{
	ProbeCloudEndpointHealthAsync(UEGA_DeveloperSettings::GetActiveConfig(), MoveTemp(OnCompleted));
}

void UEGA_InferencePoolSubsystem::ProbeCloudEndpointHealthAsync(
	const FEGA_FeatureConfig& Config,
	FOnEGAEndpointHealthProbed OnCompleted)
{
	if (IsInGameThread() && !CachedWeakSelf.IsValid()) CachedWeakSelf = this;

	struct FHealthProbeAggregateState
	{
		FCriticalSection Mutex;
		FEGA_EndpointHealthStatus Status;
		int32 PendingProbes = 0;
		bool bCallbackDispatched = false;
		FOnEGAEndpointHealthProbed OnCompleted;
	};

	const TSharedRef<FHealthProbeAggregateState, ESPMode::ThreadSafe> State =
		MakeShared<FHealthProbeAggregateState, ESPMode::ThreadSafe>();
	State->OnCompleted = MoveTemp(OnCompleted);
	State->Status.System2ModelsUrl = BuildModelsUrl(Config.CloudEndpoint.ApiBaseUrl);
	State->Status.System1HealthUrl = DeriveSystem1HealthUrl(Config);

	const TWeakObjectPtr<UEGA_InferencePoolSubsystem> WeakSelf = CachedWeakSelf;

	auto TryFinishAggregate = [WeakSelf, State]()
	{
		bool bShouldFire = false;
		FEGA_EndpointHealthStatus StatusSnapshot;
		{
			FScopeLock ProbeLock(&State->Mutex);
			if (!State->bCallbackDispatched && State->PendingProbes <= 0)
			{
				State->bCallbackDispatched = true;
				bShouldFire = true;
				StatusSnapshot = State->Status;
			}
		}
		if (!bShouldFire) return;

		if (IsInGameThread())
		{
			State->OnCompleted.ExecuteIfBound(StatusSnapshot);
			return;
		}
		AsyncTask(ENamedThreads::GameThread, [WeakSelf, State, StatusSnapshot]()
		{
			if (UEGA_InferencePoolSubsystem* Self = WeakSelf.Get(); IsValid(Self) && !Self->bShuttingDown.load(std::memory_order_acquire))
			{
				State->OnCompleted.ExecuteIfBound(StatusSnapshot);
			}
		});
	};

	if (bShuttingDown.load(std::memory_order_acquire))
	{
		State->Status.System2ErrorMessage = TEXT("InferencePoolSubsystem is shutting down.");
		State->Status.System1ErrorMessage = State->Status.System2ErrorMessage;
		TryFinishAggregate();
		return;
	}

	if (!HasPoolAuthority())
	{
		State->Status.System2ErrorMessage = TEXT("Health probe blocked on non-authoritative NM_Client.");
		State->Status.System1ErrorMessage = State->Status.System2ErrorMessage;
		TryFinishAggregate();
		return;
	}

	const FString S2ApiKey = ResolveEffectiveApiKeyForUrl(State->Status.System2ModelsUrl, Config);
	const FString S1ApiKey = ResolveEffectiveApiKeyForUrl(State->Status.System1HealthUrl, Config);
	auto CanDispatchUrl = [&Config](const FString& Url, const FString& TargetApiKey, FString& OutPreFlightErr) -> bool
	{
		if (Url.IsEmpty())
		{
			OutPreFlightErr = TEXT("Target probe URL is empty.");
			return false;
		}
		if (TargetApiKey.IsEmpty()
			&& !EGA_InferencePoolInternal::IsLocalhostEndpointUrl(Url)
			&& !Config.CloudEndpoint.bAllowEmptyApiKey)
		{
			OutPreFlightErr = FString::Printf(
				TEXT("Missing API key in OS environment variable '%s' for remote endpoint '%s'."),
				*Config.CloudEndpoint.ApiKeyEnvVarName,
				*Url);
			return false;
		}
		return true;
	};

	const bool bCanProbeS2 = CanDispatchUrl(State->Status.System2ModelsUrl, S2ApiKey, State->Status.System2ErrorMessage);
	const bool bCanProbeS1 = CanDispatchUrl(State->Status.System1HealthUrl, S1ApiKey, State->Status.System1ErrorMessage);

	{
		FScopeLock ProbeLock(&State->Mutex);
		State->PendingProbes = (bCanProbeS2 ? 1 : 0) + (bCanProbeS1 ? 1 : 0);
	}

	if (!bCanProbeS2 && !bCanProbeS1)
	{
		TryFinishAggregate();
		return;
	}

	auto LaunchSingleProbe = [this, WeakSelf, State, &S2ApiKey, &S1ApiKey, &Config, TryFinishAggregate](
		bool bIsSystem2ModelsProbe,
		const FString& TargetUrl,
		float TimeoutSeconds)
	{
		const FGuid ProbeId = FGuid::NewGuid();
		const double StartSeconds = FPlatformTime::Seconds();
		const FString& BoundProbeKey = bIsSystem2ModelsProbe ? S2ApiKey : S1ApiKey;

		FHttpRequestRef HttpReq = FHttpModule::Get().CreateRequest();
		HttpReq->SetVerb(TEXT("GET"));
		HttpReq->SetURL(TargetUrl);
		HttpReq->SetHeader(TEXT("Accept"), TEXT("application/json"));
		EGA_InferencePoolInternal::ApplyAuthAndTunnelHeaders(HttpReq, TargetUrl, BoundProbeKey, Config);
		HttpReq->SetTimeout(TimeoutSeconds);

		HttpReq->OnProcessRequestComplete().BindLambda(
			[WeakSelf, State, ProbeId, bIsSystem2ModelsProbe, StartSeconds, TryFinishAggregate](
				FHttpRequestPtr FinishedReq,
				FHttpResponsePtr Response,
				bool bConnectedSuccessfully)
			{
				(void)FinishedReq;
				UEGA_InferencePoolSubsystem* Self = WeakSelf.Get();
				if (!IsValid(Self) || Self->bShuttingDown.load(std::memory_order_acquire)) return;

				{
					FScopeLock Lock(&Self->StateMutex);
					Self->ActiveAuxHttpRequests.Remove(ProbeId);
				}

				const double ElapsedMs = FMath::Max(0.0, (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
				const int32 StatusCode = Response.IsValid() ? Response->GetResponseCode() : 0;
				const bool bHttpOk = bConnectedSuccessfully && Response.IsValid() && EHttpResponseCodes::IsOk(StatusCode);
				const FString BodyStr = Response.IsValid() ? Response->GetContentAsString() : FString();

				{
					FScopeLock ProbeLock(&State->Mutex);
					bool& bOutHealthy = bIsSystem2ModelsProbe ? State->Status.bSystem2Healthy : State->Status.bSystem1Healthy;
					int32& OutCode = bIsSystem2ModelsProbe ? State->Status.System2HttpStatusCode : State->Status.System1HttpStatusCode;
					double& OutLatency = bIsSystem2ModelsProbe ? State->Status.System2LatencyMs : State->Status.System1LatencyMs;
					FString& OutErr = bIsSystem2ModelsProbe ? State->Status.System2ErrorMessage : State->Status.System1ErrorMessage;

					OutCode = StatusCode;
					OutLatency = ElapsedMs;

					if (!bHttpOk)
					{
						bOutHealthy = false;
						FString TrimErr = BodyStr.TrimStartAndEnd();
						TrimErr.LeftInline(256, EAllowShrinking::No);
						OutErr = TrimErr.IsEmpty()
							? FString::Printf(TEXT("Probe failed (Connected=%d, StatusCode=%d)."), bConnectedSuccessfully ? 1 : 0, StatusCode)
							: FString::Printf(TEXT("Probe failed (StatusCode=%d): %s"), StatusCode, *TrimErr);
					}
					else if (EGA_InferencePoolInternal::IsHtmlInterstitialResponse(Response, BodyStr))
					{
						bOutHealthy = false;
						OutErr = TEXT("Received HTML interstitial instead of JSON probe payload.");
					}
					else
					{
						TSharedPtr<FJsonObject> JsonObj;
						const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(BodyStr);
						if (!FJsonSerializer::Deserialize(Reader, JsonObj) || !JsonObj.IsValid())
						{
							bOutHealthy = false;
							OutErr = TEXT("Invalid JSON returned by health probe.");
						}
						else if (bIsSystem2ModelsProbe)
						{
							auto ExtractModelsFromArray = [&State](const TArray<TSharedPtr<FJsonValue>>& Items)
							{
								for (const TSharedPtr<FJsonValue>& ItemVal : Items)
								{
									const TSharedPtr<FJsonObject>* ItemObjPtr = nullptr;
									if (ItemVal.IsValid() && ItemVal->TryGetObject(ItemObjPtr) && ItemObjPtr && ItemObjPtr->IsValid())
									{
										FString ModelIdStr;
										if ((*ItemObjPtr)->TryGetStringField(TEXT("id"), ModelIdStr)
											|| (*ItemObjPtr)->TryGetStringField(TEXT("name"), ModelIdStr))
										{
											const FString CleanId = ModelIdStr.TrimStartAndEnd();
											if (!CleanId.IsEmpty()) State->Status.AvailableSystem2ModelIds.AddUnique(CleanId);
										}
									}
								}
							};

							const TArray<TSharedPtr<FJsonValue>>* ArrayPtr = nullptr;
							if (JsonObj->TryGetArrayField(TEXT("data"), ArrayPtr) && ArrayPtr)
							{
								ExtractModelsFromArray(*ArrayPtr);
							}
							else if (JsonObj->TryGetArrayField(TEXT("models"), ArrayPtr) && ArrayPtr)
							{
								ExtractModelsFromArray(*ArrayPtr);
							}
							else
							{
								FString SingleId;
								if (JsonObj->TryGetStringField(TEXT("id"), SingleId) && !SingleId.TrimStartAndEnd().IsEmpty())
								{
									State->Status.AvailableSystem2ModelIds.AddUnique(SingleId.TrimStartAndEnd());
								}
							}

							if (!State->Status.AvailableSystem2ModelIds.IsEmpty())
							{
								State->Status.DiscoveredSystem2ModelId = State->Status.AvailableSystem2ModelIds[0];
							}
							bOutHealthy = true;
							OutErr.Reset();
						}
						else
						{
							bool bReadyFlag = true;
							const bool bHasReadyFlag = JsonObj->TryGetBoolField(TEXT("ready"), bReadyFlag);

							FString StatusStr;
							JsonObj->TryGetStringField(TEXT("status"), StatusStr);
							const bool bBadStatusStr = StatusStr.Equals(TEXT("error"), ESearchCase::IgnoreCase)
								|| StatusStr.Equals(TEXT("unhealthy"), ESearchCase::IgnoreCase)
								|| StatusStr.Equals(TEXT("down"), ESearchCase::IgnoreCase);

							FString ModelStr;
							if (JsonObj->TryGetStringField(TEXT("model_id"), ModelStr)
								|| JsonObj->TryGetStringField(TEXT("model"), ModelStr))
							{
								State->Status.System1ModelId = ModelStr.TrimStartAndEnd();
							}

							if ((bHasReadyFlag && !bReadyFlag) || bBadStatusStr)
							{
								bOutHealthy = false;
								OutErr = TEXT("System 1 health endpoint reported not ready.");
							}
							else
							{
								bOutHealthy = true;
								OutErr.Reset();
							}
						}
					}

					--State->PendingProbes;
				}

				TryFinishAggregate();
			});

		{
			FScopeLock Lock(&StateMutex);
			ActiveAuxHttpRequests.Add(ProbeId, HttpReq);
		}

		if (!HttpReq->ProcessRequest())
		{
			{
				FScopeLock Lock(&StateMutex);
				ActiveAuxHttpRequests.Remove(ProbeId);
			}
			{
				FScopeLock ProbeLock(&State->Mutex);
				bool& bOutHealthy = bIsSystem2ModelsProbe ? State->Status.bSystem2Healthy : State->Status.bSystem1Healthy;
				FString& OutErr = bIsSystem2ModelsProbe ? State->Status.System2ErrorMessage : State->Status.System1ErrorMessage;
				bOutHealthy = false;
				OutErr = TEXT("IHttpRequest::ProcessRequest() failed to start health probe.");
				--State->PendingProbes;
			}
			TryFinishAggregate();
		}
	};

	const float S2ProbeTimeoutSecs = FMath::Clamp(Config.CloudEndpoint.RequestTimeoutSeconds, 2.0f, 8.0f);
	const float S1ProbeTimeoutSecs = FMath::Clamp(FMath::Max(Config.SensoryAndAntiAbuse.System1HttpTimeoutMs / 1000.0f, 3.0f), 1.0f, 8.0f);

	if (bCanProbeS2) LaunchSingleProbe(true, State->Status.System2ModelsUrl, S2ProbeTimeoutSecs);
	if (bCanProbeS1) LaunchSingleProbe(false, State->Status.System1HealthUrl, S1ProbeTimeoutSecs);
}
