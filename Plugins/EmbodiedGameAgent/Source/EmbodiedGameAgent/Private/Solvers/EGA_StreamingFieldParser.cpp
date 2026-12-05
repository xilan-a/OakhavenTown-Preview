// Copyright Cooker Project. All Rights Reserved.

#include "Solvers/EGA_StreamingFieldParser.h"

#include "Dom/JsonObject.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Class.h"

namespace EGA_StreamingParserInternal
{
	static FString NormalizeFieldKey(const FString& Key)
	{
		FString Out;
		Out.Reserve(Key.Len());
		for (TCHAR Ch : Key)
		{
			if (Ch == TEXT('_') || Ch == TEXT('-') || FChar::IsWhitespace(Ch)) continue;
			Out.AppendChar(FChar::ToLower(Ch));
		}
		return Out;
	}

	template <typename TEnum>
	static TEnum ParseEnumFlexible(const FString& RawValue, TEnum FallbackValue)
	{
		const UEnum* EnumPtr = StaticEnum<TEnum>();
		if (!EnumPtr || RawValue.IsEmpty()) return FallbackValue;

		const FString TargetNorm = NormalizeFieldKey(RawValue);
		const int32 UsableCount = FMath::Max(0, EnumPtr->NumEnums() - 1);
		for (int32 Index = 0; Index < UsableCount; ++Index)
		{
			const FString CandidateName = EnumPtr->GetNameStringByIndex(Index);
			if (NormalizeFieldKey(CandidateName) == TargetNorm) return static_cast<TEnum>(EnumPtr->GetValueByIndex(Index));
		}
		return FallbackValue;
	}

	static int32 HexCharToNibble(TCHAR Ch)
	{
		if (Ch >= TEXT('0') && Ch <= TEXT('9')) return static_cast<int32>(Ch - TEXT('0'));
		if (Ch >= TEXT('a') && Ch <= TEXT('f')) return 10 + static_cast<int32>(Ch - TEXT('a'));
		if (Ch >= TEXT('A') && Ch <= TEXT('F')) return 10 + static_cast<int32>(Ch - TEXT('A'));
		return -1;
	}

	static bool ContainsNonWhitespace(const FString& Str)
	{
		for (TCHAR Ch : Str)
		{
			if (!FChar::IsWhitespace(Ch)) return true;
		}
		return false;
	}
}

FEGA_StreamingFieldParser::FEGA_StreamingFieldParser()
{
	Reset();
}

void FEGA_StreamingFieldParser::Reset()
{
	PendingUtf8Bytes.Reset();
	ExpectedUtf8Length = 0;

	Phase = EParserPhase::PreJsonPrologue;
	PrologueBuffer.Reset();
	ThinkAccumulator.Reset();
	StrippedReasoningText.Reset();

	CurrentKeyBuffer.Reset();
	CurrentValueBuffer.Reset();
	CurrentSpeechSentenceBuffer.Reset();

	ResetJsonStringUnescaper();

	StructuredNestingDepth = 0;
	bStructuredInQuotes = false;
	bStructuredEscapeNext = false;

	CurrentOutput = FEGA_ActorStreamOutput();
	ParsedSuggestedPlayerOptions.Reset();
	bSawFaceEmotion = false;
	bSawLeakEmotion = false;
	bSawGesture = false;
	bPreSpeechEmbodimentDispatched = false;
	ParsedRecognizedFieldCount = 0;
	EmittedSentenceCount = 0;
}

bool FEGA_StreamingFieldParser::IsSentenceBoundaryPunctuation(TCHAR Ch)
{
	const uint32 Code = static_cast<uint32>(Ch);
	return Code == 0xFF0Cu  // ，
		|| Code == 0x3002u  // 。
		|| Code == 0xFF1Fu  // ？
		|| Code == 0xFF01u  // ！
		|| Code == 0xFF1Bu  // ；
		|| Ch == TEXT(',')
		|| Ch == TEXT('.')
		|| Ch == TEXT('?')
		|| Ch == TEXT('!')
		|| Ch == TEXT(';');
}

void FEGA_StreamingFieldParser::PushUtf8Chunk(FAnsiStringView Chunk)
{
	if (Chunk.IsEmpty()) return;
	PushBytes(TConstArrayView<uint8>(reinterpret_cast<const uint8*>(Chunk.GetData()), Chunk.Len()));
}

void FEGA_StreamingFieldParser::PushBytes(TConstArrayView<uint8> Chunk)
{
	if (Chunk.IsEmpty()) return;

	for (int32 Index = 0; Index < Chunk.Num(); ++Index)
	{
		const uint8 Byte = Chunk[Index];

		if (PendingUtf8Bytes.IsEmpty())
		{
			if (Byte < 0x80u)
			{
				ConsumeDecodedCodepoint(static_cast<uint32>(Byte));
				continue;
			}

			if ((Byte & 0xE0u) == 0xC0u)
			{
				ExpectedUtf8Length = 2;
				PendingUtf8Bytes.Add(Byte);
			}
			else if ((Byte & 0xF0u) == 0xE0u)
			{
				ExpectedUtf8Length = 3;
				PendingUtf8Bytes.Add(Byte);
			}
			else if ((Byte & 0xF8u) == 0xF0u)
			{
				ExpectedUtf8Length = 4;
				PendingUtf8Bytes.Add(Byte);
			}
			else
			{
				ConsumeDecodedCodepoint(0xFFFDu);
			}
			continue;
		}

		// Collecting continuation bytes (10xxxxxx)
		if ((Byte & 0xC0u) != 0x80u)
		{
			// Interrupted multi-byte sequence: emit replacement and re-evaluate Byte as lead byte
			PendingUtf8Bytes.Reset();
			ExpectedUtf8Length = 0;
			ConsumeDecodedCodepoint(0xFFFDu);
			--Index;
			continue;
		}

		PendingUtf8Bytes.Add(Byte);
		if (PendingUtf8Bytes.Num() == ExpectedUtf8Length)
		{
			uint32 Codepoint = 0;
			if (ExpectedUtf8Length == 2)
			{
				Codepoint = ((static_cast<uint32>(PendingUtf8Bytes[0]) & 0x1Fu) << 6)
					| (static_cast<uint32>(PendingUtf8Bytes[1]) & 0x3Fu);
			}
			else if (ExpectedUtf8Length == 3)
			{
				Codepoint = ((static_cast<uint32>(PendingUtf8Bytes[0]) & 0x0Fu) << 12)
					| ((static_cast<uint32>(PendingUtf8Bytes[1]) & 0x3Fu) << 6)
					| (static_cast<uint32>(PendingUtf8Bytes[2]) & 0x3Fu);
			}
			else if (ExpectedUtf8Length == 4)
			{
				Codepoint = ((static_cast<uint32>(PendingUtf8Bytes[0]) & 0x07u) << 18)
					| ((static_cast<uint32>(PendingUtf8Bytes[1]) & 0x3Fu) << 12)
					| ((static_cast<uint32>(PendingUtf8Bytes[2]) & 0x3Fu) << 6)
					| (static_cast<uint32>(PendingUtf8Bytes[3]) & 0x3Fu);
			}

			PendingUtf8Bytes.Reset();
			ExpectedUtf8Length = 0;
			ConsumeDecodedCodepoint(Codepoint);
		}
	}
}

void FEGA_StreamingFieldParser::FinishStream()
{
	if (!PendingUtf8Bytes.IsEmpty())
	{
		PendingUtf8Bytes.Reset();
		ExpectedUtf8Length = 0;
	}

	MaybeDispatchPreSpeechEmbodiment(bSawFaceEmotion || bSawLeakEmotion || bSawGesture || !CurrentOutput.Subtext.IsEmpty());
	FlushPendingSpeechSentence(true);
}

void FEGA_StreamingFieldParser::ConsumeDecodedCodepoint(uint32 Codepoint)
{
	if (Codepoint <= 0xFFFFu)
	{
		ConsumeChar(static_cast<TCHAR>(Codepoint));
		return;
	}

	if (Codepoint <= 0x10FFFFu)
	{
		if constexpr (sizeof(TCHAR) == 2)
		{
			const uint32 Adjusted = Codepoint - 0x10000u;
			const TCHAR HighSurrogate = static_cast<TCHAR>(0xD800u + (Adjusted >> 10));
			const TCHAR LowSurrogate = static_cast<TCHAR>(0xDC00u + (Adjusted & 0x3FFu));
			ConsumeChar(HighSurrogate);
			ConsumeChar(LowSurrogate);
		}
		else
		{
			ConsumeChar(static_cast<TCHAR>(Codepoint));
		}
	}
}

void FEGA_StreamingFieldParser::ResetJsonStringUnescaper()
{
	bJsonInEscape = false;
	bJsonInUnicodeHex = false;
	JsonUnicodeHexDigitsRead = 0;
	JsonUnicodeAccumulator = 0;
	PendingHighSurrogate = 0;
}

void FEGA_StreamingFieldParser::FeedJsonStringChar(
	TCHAR Ch,
	TCHAR& OutDecodedChar,
	bool& bOutHasChar,
	bool& bOutClosedQuote)
{
	OutDecodedChar = 0;
	bOutHasChar = false;
	bOutClosedQuote = false;

	if (bJsonInUnicodeHex)
	{
		const int32 Nibble = EGA_StreamingParserInternal::HexCharToNibble(Ch);
		if (Nibble < 0)
		{
			bJsonInUnicodeHex = false;
			JsonUnicodeHexDigitsRead = 0;
			JsonUnicodeAccumulator = 0;
			// Fall through so non-hex terminator (e.g. closing '"' or '\\') is not swallowed.
		}
		else
		{
			JsonUnicodeAccumulator = (JsonUnicodeAccumulator << 4) | static_cast<uint32>(Nibble);
			++JsonUnicodeHexDigitsRead;
			if (JsonUnicodeHexDigitsRead == 4)
			{
				const uint16 Unit = static_cast<uint16>(JsonUnicodeAccumulator & 0xFFFFu);
				bJsonInUnicodeHex = false;
				JsonUnicodeHexDigitsRead = 0;
				JsonUnicodeAccumulator = 0;

				if constexpr (sizeof(TCHAR) == 2)
				{
					OutDecodedChar = static_cast<TCHAR>(Unit);
					bOutHasChar = true;
				}
				else
				{
					if (Unit >= 0xD800u && Unit <= 0xDBFFu)
					{
						PendingHighSurrogate = Unit;
					}
					else if (Unit >= 0xDC00u && Unit <= 0xDFFFu && PendingHighSurrogate != 0)
					{
						const uint32 FullCp = 0x10000u
							+ ((static_cast<uint32>(PendingHighSurrogate - 0xD800u) << 10)
							| static_cast<uint32>(Unit - 0xDC00u));
						PendingHighSurrogate = 0;
						OutDecodedChar = static_cast<TCHAR>(FullCp);
						bOutHasChar = true;
					}
					else
					{
						PendingHighSurrogate = 0;
						OutDecodedChar = static_cast<TCHAR>(Unit);
						bOutHasChar = true;
					}
				}
			}
			return;
		}
	}

	if (bJsonInEscape)
	{
		bJsonInEscape = false;
		switch (Ch)
		{
		case TEXT('"'): OutDecodedChar = TEXT('"'); bOutHasChar = true; break;
		case TEXT('\\'): OutDecodedChar = TEXT('\\'); bOutHasChar = true; break;
		case TEXT('/'): OutDecodedChar = TEXT('/'); bOutHasChar = true; break;
		case TEXT('b'): OutDecodedChar = TEXT('\b'); bOutHasChar = true; break;
		case TEXT('f'): OutDecodedChar = TEXT('\f'); bOutHasChar = true; break;
		case TEXT('n'): OutDecodedChar = TEXT('\n'); bOutHasChar = true; break;
		case TEXT('r'): OutDecodedChar = TEXT('\r'); bOutHasChar = true; break;
		case TEXT('t'): OutDecodedChar = TEXT('\t'); bOutHasChar = true; break;
		case TEXT('u'):
			bJsonInUnicodeHex = true;
			JsonUnicodeHexDigitsRead = 0;
			JsonUnicodeAccumulator = 0;
			break;
		default:
			OutDecodedChar = Ch;
			bOutHasChar = true;
			break;
		}
		return;
	}

	if (Ch == TEXT('\\'))
	{
		bJsonInEscape = true;
		return;
	}

	if (Ch == TEXT('"'))
	{
		bOutClosedQuote = true;
		return;
	}

	OutDecodedChar = Ch;
	bOutHasChar = true;
}

void FEGA_StreamingFieldParser::ConsumeChar(TCHAR Ch)
{
	switch (Phase)
	{
	case EParserPhase::PreJsonPrologue:
	{
		if (PrologueBuffer.IsEmpty())
		{
			if (FChar::IsWhitespace(Ch)) return;
			if (Ch == TEXT('{'))
			{
				Phase = EParserPhase::TopLevelWaitKey;
				return;
			}
		}

		PrologueBuffer.AppendChar(Ch);
		static const FString OpenThinkTag = TEXT("<think>");
		if (PrologueBuffer.Equals(OpenThinkTag, ESearchCase::IgnoreCase))
		{
			PrologueBuffer.Reset();
			ThinkAccumulator.Reset();
			Phase = EParserPhase::InsideThinkBlock;
			return;
		}

		if (OpenThinkTag.StartsWith(PrologueBuffer, ESearchCase::IgnoreCase)) return;

		// Prologue was not <think>; check if '{' arrived to open the JSON root
		if (Ch == TEXT('{'))
		{
			PrologueBuffer.Reset();
			Phase = EParserPhase::TopLevelWaitKey;
		}
		else if (Ch == TEXT('<'))
		{
			PrologueBuffer = TEXT("<");
		}
		else
		{
			PrologueBuffer.Reset();
		}
		return;
	}

	case EParserPhase::InsideThinkBlock:
	{
		ThinkAccumulator.AppendChar(Ch);
		static const FString CloseThinkTag = TEXT("</think>");
		if (ThinkAccumulator.Len() >= CloseThinkTag.Len()
			&& ThinkAccumulator.Right(CloseThinkTag.Len()).Equals(CloseThinkTag, ESearchCase::IgnoreCase))
		{
			const FString ExtractedThink = ThinkAccumulator.LeftChop(CloseThinkTag.Len());
			if (!StrippedReasoningText.IsEmpty() && !ExtractedThink.IsEmpty())
			{
				StrippedReasoningText.AppendChar(TEXT('\n'));
			}
			StrippedReasoningText += ExtractedThink;
			ThinkAccumulator.Reset();
			PrologueBuffer.Reset();
			Phase = EParserPhase::PreJsonPrologue;
		}
		return;
	}

	case EParserPhase::TopLevelWaitKey:
	{
		if (FChar::IsWhitespace(Ch) || Ch == TEXT(',')) return;
		if (Ch == TEXT('}'))
		{
			if (ParsedRecognizedFieldCount == 0)
			{
				// Empty '{}' or stray non-ActorStream brace block in prologue prose: keep scanning for the real JSON object.
				CurrentKeyBuffer.Reset();
				CurrentValueBuffer.Reset();
				PrologueBuffer.Reset();
				Phase = EParserPhase::PreJsonPrologue;
				return;
			}
			MaybeDispatchPreSpeechEmbodiment(bSawFaceEmotion || bSawLeakEmotion || bSawGesture || !CurrentOutput.Subtext.IsEmpty());
			FlushPendingSpeechSentence(true);
			Phase = EParserPhase::Completed;
			return;
		}
		if (Ch == TEXT('"'))
		{
			CurrentKeyBuffer.Reset();
			ResetJsonStringUnescaper();
			Phase = EParserPhase::TopLevelReadKey;
			return;
		}
		if (ParsedRecognizedFieldCount == 0)
		{
			// Malformed brace sequence like '{1}' or '{not json}' in prose before JSON: recover to prologue scanning.
			CurrentKeyBuffer.Reset();
			CurrentValueBuffer.Reset();
			PrologueBuffer.Reset();
			Phase = EParserPhase::PreJsonPrologue;
		}
		return;
	}

	case EParserPhase::TopLevelReadKey:
	{
		TCHAR Decoded = 0;
		bool bHasChar = false;
		bool bClosed = false;
		FeedJsonStringChar(Ch, Decoded, bHasChar, bClosed);
		if (bHasChar)
		{
			CurrentKeyBuffer.AppendChar(Decoded);
		}
		if (bClosed)
		{
			Phase = EParserPhase::TopLevelWaitColon;
		}
		return;
	}

	case EParserPhase::TopLevelWaitColon:
	{
		if (FChar::IsWhitespace(Ch)) return;
		if (Ch == TEXT(':'))
		{
			Phase = EParserPhase::TopLevelWaitValueStart;
		}
		return;
	}

	case EParserPhase::TopLevelWaitValueStart:
	{
		if (FChar::IsWhitespace(Ch)) return;

		const FString NormKey = EGA_StreamingParserInternal::NormalizeFieldKey(CurrentKeyBuffer);
		if (Ch == TEXT('"'))
		{
			CurrentValueBuffer.Reset();
			ResetJsonStringUnescaper();
			if (NormKey == TEXT("speech"))
			{
				++ParsedRecognizedFieldCount;
				// Only commit pre-speech embodiment now if at least one embodiment field was already parsed;
				// if speech arrived before face_emotion/gesture, let ApplyCompletedStringField dispatch real values once parsed.
				if (bSawFaceEmotion || bSawLeakEmotion || bSawGesture)
				{
					MaybeDispatchPreSpeechEmbodiment(true);
				}
				CurrentOutput.Speech.Reset();
				CurrentSpeechSentenceBuffer.Reset();
				Phase = EParserPhase::TopLevelReadSpeechStringValue;
			}
			else
			{
				Phase = EParserPhase::TopLevelReadScalarStringValue;
			}
			return;
		}

		if (Ch == TEXT('{') || Ch == TEXT('['))
		{
			CurrentValueBuffer.Reset();
			CurrentValueBuffer.AppendChar(Ch);
			StructuredNestingDepth = 1;
			bStructuredInQuotes = false;
			bStructuredEscapeNext = false;
			Phase = EParserPhase::TopLevelReadStructuredValue;
			return;
		}

		CurrentValueBuffer.Reset();
		CurrentValueBuffer.AppendChar(Ch);
		Phase = EParserPhase::TopLevelReadBareLiteralValue;
		return;
	}

	case EParserPhase::TopLevelReadScalarStringValue:
	{
		TCHAR Decoded = 0;
		bool bHasChar = false;
		bool bClosed = false;
		FeedJsonStringChar(Ch, Decoded, bHasChar, bClosed);
		if (bHasChar)
		{
			CurrentValueBuffer.AppendChar(Decoded);
		}
		if (bClosed)
		{
			ApplyCompletedStringField(CurrentKeyBuffer, CurrentValueBuffer);
			Phase = EParserPhase::TopLevelWaitKey;
		}
		return;
	}

	case EParserPhase::TopLevelReadSpeechStringValue:
	{
		TCHAR Decoded = 0;
		bool bHasChar = false;
		bool bClosed = false;
		FeedJsonStringChar(Ch, Decoded, bHasChar, bClosed);
		if (bHasChar)
		{
			CurrentOutput.Speech.AppendChar(Decoded);
			CurrentSpeechSentenceBuffer.AppendChar(Decoded);
			if (IsSentenceBoundaryPunctuation(Decoded))
			{
				FlushPendingSpeechSentence(false);
			}
		}
		if (bClosed)
		{
			FlushPendingSpeechSentence(true);
			Phase = EParserPhase::TopLevelWaitKey;
		}
		return;
	}

	case EParserPhase::TopLevelReadStructuredValue:
	{
		CurrentValueBuffer.AppendChar(Ch);
		if (bStructuredInQuotes)
		{
			if (bStructuredEscapeNext)
			{
				bStructuredEscapeNext = false;
			}
			else if (Ch == TEXT('\\'))
			{
				bStructuredEscapeNext = true;
			}
			else if (Ch == TEXT('"'))
			{
				bStructuredInQuotes = false;
			}
			return;
		}

		if (Ch == TEXT('"'))
		{
			bStructuredInQuotes = true;
			return;
		}

		if (Ch == TEXT('{') || Ch == TEXT('['))
		{
			++StructuredNestingDepth;
			return;
		}

		if (Ch == TEXT('}') || Ch == TEXT(']'))
		{
			--StructuredNestingDepth;
			if (StructuredNestingDepth <= 0)
			{
				ApplyCompletedStructuredField(CurrentKeyBuffer, CurrentValueBuffer);
				Phase = EParserPhase::TopLevelWaitKey;
			}
		}
		return;
	}

	case EParserPhase::TopLevelReadBareLiteralValue:
	{
		if (Ch == TEXT(',') || Ch == TEXT('}') || FChar::IsWhitespace(Ch))
		{
			ApplyCompletedBareLiteralField(CurrentKeyBuffer, CurrentValueBuffer);
			Phase = EParserPhase::TopLevelWaitKey;
			if (Ch == TEXT('}'))
			{
				ConsumeChar(Ch);
			}
			return;
		}
		CurrentValueBuffer.AppendChar(Ch);
		return;
	}

	case EParserPhase::Completed:
	default:
		return;
	}
}

void FEGA_StreamingFieldParser::ApplyCompletedStringField(const FString& RawKey, const FString& DecodedValue)
{
	const FString NormKey = EGA_StreamingParserInternal::NormalizeFieldKey(RawKey);

	if (NormKey == TEXT("subtext"))
	{
		++ParsedRecognizedFieldCount;
		CurrentOutput.Subtext = DecodedValue;
		OnEarlyFieldReady.ExecuteIfBound(TEXT("Subtext"), DecodedValue, CurrentOutput);
	}
	else if (NormKey == TEXT("faceemotion"))
	{
		++ParsedRecognizedFieldCount;
		CurrentOutput.FaceEmotion = EGA_StreamingParserInternal::ParseEnumFlexible<EEGA_FaceEmotion>(
			DecodedValue,
			EEGA_FaceEmotion::Neutral);
		bSawFaceEmotion = true;
		OnEarlyFieldReady.ExecuteIfBound(TEXT("FaceEmotion"), DecodedValue, CurrentOutput);
	}
	else if (NormKey == TEXT("leakemotion"))
	{
		++ParsedRecognizedFieldCount;
		CurrentOutput.LeakEmotion = EGA_StreamingParserInternal::ParseEnumFlexible<EEGA_MicroLeakEmotion>(
			DecodedValue,
			EEGA_MicroLeakEmotion::None);
		bSawLeakEmotion = true;
		OnEarlyFieldReady.ExecuteIfBound(TEXT("LeakEmotion"), DecodedValue, CurrentOutput);
	}
	else if (NormKey == TEXT("gesture"))
	{
		++ParsedRecognizedFieldCount;
		CurrentOutput.Gesture = EGA_StreamingParserInternal::ParseEnumFlexible<EEGA_GestureIntent>(
			DecodedValue,
			EEGA_GestureIntent::None);
		bSawGesture = true;
		OnEarlyFieldReady.ExecuteIfBound(TEXT("Gesture"), DecodedValue, CurrentOutput);
	}

	if (bSawFaceEmotion && bSawLeakEmotion && bSawGesture)
	{
		MaybeDispatchPreSpeechEmbodiment(true);
	}
}

void FEGA_StreamingFieldParser::ApplyCompletedStructuredField(const FString& RawKey, const FString& RawJsonValue)
{
	const FString NormKey = EGA_StreamingParserInternal::NormalizeFieldKey(RawKey);
	if (NormKey == TEXT("suggestedoptions") || NormKey == TEXT("suggestedplayeroptions"))
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJsonValue);
		if (FJsonSerializer::Deserialize(Reader, Arr))
		{
			ParsedSuggestedPlayerOptions.Reset();
			for (const TSharedPtr<FJsonValue>& Elem : Arr)
			{
				if (!Elem.IsValid() || Elem->Type != EJson::String) continue;
				FString Opt = Elem->AsString().TrimStartAndEnd();
				Opt.ReplaceInline(TEXT("\r"), TEXT(" "));
				Opt.ReplaceInline(TEXT("\n"), TEXT(" "));
				if (Opt.IsEmpty()) continue;
				if (Opt.Len() > 26) Opt = Opt.Left(26);
				ParsedSuggestedPlayerOptions.AddUnique(MoveTemp(Opt));
				if (ParsedSuggestedPlayerOptions.Num() >= 3) break;
			}
		}
		return;
	}
	if (NormKey != TEXT("mcptoolcall")) return;

	++ParsedRecognizedFieldCount;

	TSharedPtr<FJsonObject> Obj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJsonValue);
	if (FJsonSerializer::Deserialize(Reader, Obj) && Obj.IsValid())
	{
		FEGA_MCPToolCallPayload ParsedPayload;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Obj->Values)
		{
			if (!Pair.Value.IsValid() || Pair.Value->IsNull()) continue;
			const FString SubKey = EGA_StreamingParserInternal::NormalizeFieldKey(Pair.Key);
			if (SubKey == TEXT("toolname"))
			{
				if (Pair.Value->Type == EJson::String) ParsedPayload.ToolName = Pair.Value->AsString();
			}
			else if (SubKey == TEXT("targetid"))
			{
				if (Pair.Value->Type == EJson::String) ParsedPayload.TargetId = Pair.Value->AsString();
			}
			else if (SubKey == TEXT("quantity"))
			{
				double NumQty = 0.0;
				if (Pair.Value->TryGetNumber(NumQty))
				{
					ParsedPayload.Quantity = static_cast<int32>(NumQty);
				}
			}
			else if (SubKey == TEXT("unitpriceratio"))
			{
				double NumRatio = 0.0;
				if (Pair.Value->TryGetNumber(NumRatio))
				{
					ParsedPayload.UnitPriceRatio = static_cast<float>(NumRatio);
				}
			}
			else if (SubKey == TEXT("payloadjson"))
			{
				if (Pair.Value->Type == EJson::String)
				{
					ParsedPayload.PayloadJson = Pair.Value->AsString();
				}
				else if (Pair.Value->Type == EJson::Object && Pair.Value->AsObject().IsValid())
				{
					FString CompactPayload;
					TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
						TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&CompactPayload);
					FJsonSerializer::Serialize(Pair.Value->AsObject().ToSharedRef(), Writer);
					ParsedPayload.PayloadJson = MoveTemp(CompactPayload);
				}
				else if (Pair.Value->Type == EJson::Array)
				{
					FString CompactPayload;
					TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
						TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&CompactPayload);
					FJsonSerializer::Serialize(Pair.Value->AsArray(), Writer);
					ParsedPayload.PayloadJson = MoveTemp(CompactPayload);
				}
			}
		}
		CurrentOutput.McpToolCall = MoveTemp(ParsedPayload);
	}

	OnEarlyFieldReady.ExecuteIfBound(TEXT("McpToolCall"), RawJsonValue, CurrentOutput);
}

void FEGA_StreamingFieldParser::ApplyCompletedBareLiteralField(const FString& RawKey, const FString& RawLiteral)
{
	const FString NormKey = EGA_StreamingParserInternal::NormalizeFieldKey(RawKey);
	if (NormKey == TEXT("mcptoolcall"))
	{
		++ParsedRecognizedFieldCount;
		CurrentOutput.McpToolCall = FEGA_MCPToolCallPayload();
		OnEarlyFieldReady.ExecuteIfBound(TEXT("McpToolCall"), RawLiteral, CurrentOutput);
		return;
	}
	if (NormKey == TEXT("bendconversation") || NormKey == TEXT("endconversation"))
	{
		const FString Trimmed = RawLiteral.TrimStartAndEnd();
		CurrentOutput.bEndConversation = Trimmed.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Trimmed == TEXT("1");
	}
}

void FEGA_StreamingFieldParser::MaybeDispatchPreSpeechEmbodiment(bool bForceIfNotYetDispatched)
{
	if (!bForceIfNotYetDispatched || bPreSpeechEmbodimentDispatched) return;
	bPreSpeechEmbodimentDispatched = true;
	OnPreSpeechEmbodimentReady.ExecuteIfBound(CurrentOutput);
}

void FEGA_StreamingFieldParser::FlushPendingSpeechSentence(bool bIsFinalFlush)
{
	if (!EGA_StreamingParserInternal::ContainsNonWhitespace(CurrentSpeechSentenceBuffer))
	{
		CurrentSpeechSentenceBuffer.Reset();
		return;
	}

	FString ChunkToEmit = CurrentSpeechSentenceBuffer;
	ChunkToEmit.TrimStartInline();
	CurrentSpeechSentenceBuffer.Reset();
	if (ChunkToEmit.IsEmpty()) return;

	const int32 CurrentIdx = EmittedSentenceCount++;
	OnSpeechSentenceChunk.ExecuteIfBound(ChunkToEmit, CurrentIdx, bIsFinalFlush);
}

bool FEGA_StreamingFieldParser::ExtractSuggestedPlayerOptionsFromJson(
	const FString& RawJson,
	TArray<FString>& OutOptions,
	int32 MaxOptions)
{
	OutOptions.Reset();
	if (RawJson.IsEmpty() || MaxOptions <= 0) return false;

	const int32 OpenBrace = RawJson.Find(TEXT("{"), ESearchCase::CaseSensitive);
	const int32 CloseBrace = RawJson.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	if (OpenBrace == INDEX_NONE || CloseBrace == INDEX_NONE || CloseBrace <= OpenBrace) return false;

	const FString JsonSlice = RawJson.Mid(OpenBrace, CloseBrace - OpenBrace + 1);
	TSharedPtr<FJsonObject> RootObj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonSlice);
	if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid()) return false;

	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : RootObj->Values)
	{
		if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::Array) continue;
		const FString NormKey = EGA_StreamingParserInternal::NormalizeFieldKey(Pair.Key);
		if (NormKey != TEXT("suggestedoptions") && NormKey != TEXT("suggestedplayeroptions")) continue;

		for (const TSharedPtr<FJsonValue>& Elem : Pair.Value->AsArray())
		{
			if (!Elem.IsValid() || Elem->Type != EJson::String) continue;
			FString Opt = Elem->AsString().TrimStartAndEnd();
			Opt.ReplaceInline(TEXT("\r"), TEXT(" "));
			Opt.ReplaceInline(TEXT("\n"), TEXT(" "));
			if (Opt.IsEmpty()) continue;
			if (Opt.Len() > 26) Opt = Opt.Left(26);
			OutOptions.AddUnique(MoveTemp(Opt));
			if (OutOptions.Num() >= MaxOptions) break;
		}
		break;
	}

	return !OutOptions.IsEmpty();
}

bool FEGA_StreamingFieldParser::ExtractEndConversationFlagFromJson(const FString& RawJson)
{
	if (RawJson.IsEmpty()) return false;

	const int32 OpenBrace = RawJson.Find(TEXT("{"), ESearchCase::CaseSensitive);
	const int32 CloseBrace = RawJson.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	if (OpenBrace == INDEX_NONE || CloseBrace == INDEX_NONE || CloseBrace <= OpenBrace) return false;

	const FString JsonSlice = RawJson.Mid(OpenBrace, CloseBrace - OpenBrace + 1);
	TSharedPtr<FJsonObject> RootObj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonSlice);
	if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid()) return false;

	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : RootObj->Values)
	{
		if (!Pair.Value.IsValid()) continue;
		const FString NormKey = EGA_StreamingParserInternal::NormalizeFieldKey(Pair.Key);
		if (NormKey != TEXT("bendconversation") && NormKey != TEXT("endconversation")) continue;

		if (Pair.Value->Type == EJson::Boolean) return Pair.Value->AsBool();
		if (Pair.Value->Type == EJson::String)
		{
			const FString Val = Pair.Value->AsString().TrimStartAndEnd();
			return Val.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Val == TEXT("1");
		}
		if (Pair.Value->Type == EJson::Number)
		{
			return Pair.Value->AsNumber() != 0.0;
		}
	}
	return false;
}
