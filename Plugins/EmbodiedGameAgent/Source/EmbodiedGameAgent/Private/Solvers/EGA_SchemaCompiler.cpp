// Copyright Cooker Project. All Rights Reserved.

#include "Solvers/EGA_SchemaCompiler.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "GameplayTagContainer.h"
#include "GameplayTagsManager.h"
#include "JsonObjectConverter.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Types/EGA_OutputContracts.h"
#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

namespace EGA_SchemaCompilerInternal
{
	using FPrettyJsonWriter = TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>;

	static FString NormalizeIdentifierKey(const FString& RawKey)
	{
		FString Out;
		Out.Reserve(RawKey.Len());
		for (TCHAR Ch : RawKey)
		{
			if (Ch == TEXT('_') || Ch == TEXT('-') || FChar::IsWhitespace(Ch)) continue;
			Out.AppendChar(FChar::ToLower(Ch));
		}
		return Out;
	}

	static TArray<FString> SplitIdentifierWords(const FString& PropertyName)
	{
		TArray<FString> Words;
		if (PropertyName.IsEmpty()) return Words;

		FString Current;
		const int32 Len = PropertyName.Len();
		for (int32 Index = 0; Index < Len; ++Index)
		{
			const TCHAR Ch = PropertyName[Index];
			if (Ch == TEXT('_') || Ch == TEXT('-'))
			{
				if (!Current.IsEmpty())
				{
					Words.Add(Current);
					Current.Reset();
				}
				continue;
			}

			if (!Current.IsEmpty() && FChar::IsUpper(Ch))
			{
				const TCHAR Prev = PropertyName[Index - 1];
				const bool bPrevLowerOrDigit = FChar::IsLower(Prev) || FChar::IsDigit(Prev);
				const bool bAcronymBoundary = FChar::IsUpper(Prev) && (Index + 1 < Len) && FChar::IsLower(PropertyName[Index + 1]);
				if (bPrevLowerOrDigit || bAcronymBoundary)
				{
					Words.Add(Current);
					Current.Reset();
				}
			}
			Current.AppendChar(Ch);
		}

		if (!Current.IsEmpty())
		{
			Words.Add(Current);
		}
		return Words;
	}

	static FString MakeGbnfRuleName(const FString& RawName)
	{
		const TArray<FString> Words = SplitIdentifierWords(RawName);
		TArray<FString> LowerTokens;
		LowerTokens.Reserve(Words.Num());
		for (const FString& Word : Words)
		{
			FString Clean;
			for (TCHAR Ch : Word)
			{
				if (FChar::IsAlnum(Ch))
				{
					Clean.AppendChar(FChar::ToLower(Ch));
				}
			}
			if (!Clean.IsEmpty())
			{
				LowerTokens.Add(Clean);
			}
		}
		return LowerTokens.IsEmpty() ? TEXT("anon-rule") : FString::Join(LowerTokens, TEXT("-"));
	}

	static bool TryExtractBalancedJsonObjectSlice(const FString& Source, FString& OutJsonObject)
	{
		OutJsonObject.Reset();
		if (Source.IsEmpty()) return false;

		FString FirstBalancedFallback;
		const int32 Len = Source.Len();
		for (int32 StartIdx = 0; StartIdx < Len; ++StartIdx)
		{
			if (Source[StartIdx] != TEXT('{')) continue;

			int32 Depth = 0;
			bool bInQuotes = false;
			bool bEscapeNext = false;
			for (int32 Idx = StartIdx; Idx < Len; ++Idx)
			{
				const TCHAR Ch = Source[Idx];
				if (bInQuotes)
				{
					if (bEscapeNext)
					{
						bEscapeNext = false;
					}
					else if (Ch == TEXT('\\'))
					{
						bEscapeNext = true;
					}
					else if (Ch == TEXT('"'))
					{
						bInQuotes = false;
					}
					continue;
				}

				if (Ch == TEXT('"'))
				{
					bInQuotes = true;
				}
				else if (Ch == TEXT('{'))
				{
					++Depth;
				}
				else if (Ch == TEXT('}'))
				{
					--Depth;
					if (Depth == 0)
					{
						const FString Candidate = Source.Mid(StartIdx, Idx - StartIdx + 1);
						TSharedPtr<FJsonObject> ParsedCandidate;
						const TSharedRef<TJsonReader<>> CandidateReader = TJsonReaderFactory<>::Create(Candidate);
						if (FJsonSerializer::Deserialize(CandidateReader, ParsedCandidate) && ParsedCandidate.IsValid())
						{
							OutJsonObject = Candidate;
							return true;
						}
						if (FirstBalancedFallback.IsEmpty()) FirstBalancedFallback = Candidate;
						StartIdx = Idx;
						break;
					}
				}
			}
			// Continue scanning past unbalanced or non-JSON prose braces (e.g. "note {1} ... {\"speech\":\"ok\"}")
		}

		if (!FirstBalancedFallback.IsEmpty())
		{
			OutJsonObject = MoveTemp(FirstBalancedFallback);
			return true;
		}
		return false;
	}

	static FString StripThinkBlocksFromText(const FString& RawText, FString& OutExtractedThink)
	{
		OutExtractedThink.Reset();
		if (RawText.IsEmpty()) return FString();

		FString Working = RawText;
		const FString OpenTag = TEXT("<think>");
		const FString CloseTag = TEXT("</think>");

		while (true)
		{
			const int32 OpenIdx = Working.Find(OpenTag, ESearchCase::IgnoreCase);
			if (OpenIdx == INDEX_NONE) break;

			const int32 ContentStart = OpenIdx + OpenTag.Len();
			const int32 CloseIdx = Working.Find(CloseTag, ESearchCase::IgnoreCase, ESearchDir::FromStart, ContentStart);
			if (CloseIdx == INDEX_NONE)
			{
				const FString TrailingThink = Working.Mid(ContentStart).TrimStartAndEnd();
				if (!TrailingThink.IsEmpty())
				{
					if (!OutExtractedThink.IsEmpty()) OutExtractedThink += TEXT("\n");
					OutExtractedThink += TrailingThink;
				}
				Working = Working.Left(OpenIdx);
				break;
			}

			const FString SegmentThink = Working.Mid(ContentStart, CloseIdx - ContentStart).TrimStartAndEnd();
			if (!SegmentThink.IsEmpty())
			{
				if (!OutExtractedThink.IsEmpty()) OutExtractedThink += TEXT("\n");
				OutExtractedThink += SegmentThink;
			}
			Working = Working.Left(OpenIdx) + Working.Mid(CloseIdx + CloseTag.Len());
		}

		Working.TrimStartAndEndInline();
		return Working;
	}

	static bool IsGameplayTagStruct(const UScriptStruct* Struct)
	{
		if (!Struct) return false;
		return Struct == TBaseStructure<FGameplayTag>::Get() || Struct->GetFName() == TEXT("GameplayTag");
	}

	static bool IsGameplayTagContainerStruct(const UScriptStruct* Struct)
	{
		if (!Struct) return false;
		return Struct == TBaseStructure<FGameplayTagContainer>::Get() || Struct->GetFName() == TEXT("GameplayTagContainer");
	}

	static const UEnum* ExtractEnumFromProperty(const FProperty* Prop)
	{
		if (!Prop) return nullptr;
		if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop)) return EnumProp->GetEnum();
		if (const FByteProperty* ByteProp = CastField<FByteProperty>(Prop)) return ByteProp->Enum;
		return nullptr;
	}

	static void WritePropertyJsonSchema(
		const TSharedRef<FPrettyJsonWriter>& Writer,
		const FProperty* Prop,
		EEGA_SchemaFieldCase FieldCase,
		TSet<const UScriptStruct*>& VisitedStructs);

	static void WriteStructObjectSchemaBody(
		const TSharedRef<FPrettyJsonWriter>& Writer,
		const UScriptStruct* Struct,
		EEGA_SchemaFieldCase FieldCase,
		TSet<const UScriptStruct*>& VisitedStructs,
		bool bAppendActorInteractiveControlFields = false)
	{
		Writer->WriteValue(TEXT("type"), TEXT("object"));

		TArray<FString> OrderedRequiredFields;
		Writer->WriteObjectStart(TEXT("properties"));

		if (Struct && !VisitedStructs.Contains(Struct))
		{
			VisitedStructs.Add(Struct);
			for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
			{
				const FProperty* Prop = *It;
				if (!Prop || Prop->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated)) continue;

				const FString MappedFieldName = FEGA_SchemaCompiler::ConvertPropertyName(Prop->GetName(), FieldCase);
				OrderedRequiredFields.Add(MappedFieldName);

				Writer->WriteObjectStart(MappedFieldName);
				WritePropertyJsonSchema(Writer, Prop, FieldCase, VisitedStructs);
				Writer->WriteObjectEnd();
			}
			VisitedStructs.Remove(Struct);
		}

		// EGA v4 RC-1: explicitly declare optional post-speech interactive control fields inside final_actor_output
		// so strict additionalProperties:false endpoints permit b_end_conversation & suggested_options without violating 6-field UStruct order!
		if (bAppendActorInteractiveControlFields && Struct == FEGA_ActorStreamOutput::StaticStruct())
		{
			Writer->WriteObjectStart(TEXT("b_end_conversation"));
			Writer->WriteValue(TEXT("type"), TEXT("boolean"));
			Writer->WriteObjectEnd();

			Writer->WriteObjectStart(TEXT("suggested_options"));
			Writer->WriteValue(TEXT("type"), TEXT("array"));
			Writer->WriteObjectStart(TEXT("items"));
			Writer->WriteValue(TEXT("type"), TEXT("string"));
			Writer->WriteObjectEnd();
			Writer->WriteObjectEnd();
		}

		Writer->WriteObjectEnd();

		Writer->WriteArrayStart(TEXT("required"));
		for (const FString& ReqName : OrderedRequiredFields)
		{
			Writer->WriteValue(ReqName);
		}
		Writer->WriteArrayEnd();

		Writer->WriteValue(TEXT("additionalProperties"), false);
	}

	static void WritePropertyJsonSchema(
		const TSharedRef<FPrettyJsonWriter>& Writer,
		const FProperty* Prop,
		EEGA_SchemaFieldCase FieldCase,
		TSet<const UScriptStruct*>& VisitedStructs)
	{
		if (!Prop)
		{
			Writer->WriteValue(TEXT("type"), TEXT("string"));
			return;
		}

		if (const UEnum* Enum = ExtractEnumFromProperty(Prop))
		{
			Writer->WriteValue(TEXT("type"), TEXT("string"));
			Writer->WriteArrayStart(TEXT("enum"));
			for (const FString& EntryName : FEGA_SchemaCompiler::ExtractEnumNames(Enum))
			{
				Writer->WriteValue(EntryName);
			}
			Writer->WriteArrayEnd();
			return;
		}

		if (CastField<FBoolProperty>(Prop))
		{
			Writer->WriteValue(TEXT("type"), TEXT("boolean"));
			return;
		}

		if (CastField<FIntProperty>(Prop) || CastField<FInt64Property>(Prop) || CastField<FUInt32Property>(Prop)
			|| CastField<FInt16Property>(Prop) || CastField<FByteProperty>(Prop))
		{
			Writer->WriteValue(TEXT("type"), TEXT("integer"));
			return;
		}

		if (CastField<FFloatProperty>(Prop) || CastField<FDoubleProperty>(Prop) || CastField<FNumericProperty>(Prop))
		{
			Writer->WriteValue(TEXT("type"), TEXT("number"));
			return;
		}

		if (CastField<FStrProperty>(Prop) || CastField<FNameProperty>(Prop) || CastField<FTextProperty>(Prop))
		{
			Writer->WriteValue(TEXT("type"), TEXT("string"));
			return;
		}

		if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Prop))
		{
			Writer->WriteValue(TEXT("type"), TEXT("array"));
			Writer->WriteObjectStart(TEXT("items"));
			WritePropertyJsonSchema(Writer, ArrayProp->Inner, FieldCase, VisitedStructs);
			Writer->WriteObjectEnd();
			return;
		}

		if (const FStructProperty* StructProp = CastField<FStructProperty>(Prop))
		{
			if (IsGameplayTagStruct(StructProp->Struct))
			{
				Writer->WriteValue(TEXT("type"), TEXT("string"));
				return;
			}
			if (IsGameplayTagContainerStruct(StructProp->Struct))
			{
				Writer->WriteValue(TEXT("type"), TEXT("array"));
				Writer->WriteObjectStart(TEXT("items"));
				Writer->WriteValue(TEXT("type"), TEXT("string"));
				Writer->WriteObjectEnd();
				return;
			}

			WriteStructObjectSchemaBody(Writer, StructProp->Struct, FieldCase, VisitedStructs);
			return;
		}

		Writer->WriteValue(TEXT("type"), TEXT("string"));
	}

	struct FGbnfBuildContext
	{
		EEGA_SchemaFieldCase FieldCase = EEGA_SchemaFieldCase::SnakeCase;
		TSet<const UScriptStruct*> EmittedStructs;
		TSet<const UEnum*> EmittedEnums;
		TArray<FString> OrderedSubRules;
	};

	static FString ResolvePropertyGbnfExpr(const FProperty* Prop, FGbnfBuildContext& Context);

	static FString BuildStructGbnfRuleBody(const UScriptStruct* Struct, FGbnfBuildContext& Context)
	{
		TArray<FString> FieldFragments;
		if (Struct)
		{
			for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
			{
				const FProperty* Prop = *It;
				if (!Prop || Prop->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated)) continue;

				const FString FieldKey = FEGA_SchemaCompiler::ConvertPropertyName(Prop->GetName(), Context.FieldCase);
				const FString ValueExpr = ResolvePropertyGbnfExpr(Prop, Context);
				FieldFragments.Add(FString::Printf(TEXT("\"\\\"%s\\\"\" ws \":\" ws %s"), *FieldKey, *ValueExpr));
			}
		}

		if (FieldFragments.IsEmpty()) return TEXT("\"{\" ws \"}\"");

		return FString::Printf(
			TEXT("\"{\" ws %s ws \"}\""),
			*FString::Join(FieldFragments, TEXT(" ws \",\" ws ")));
	}

	static FString ResolvePropertyGbnfExpr(const FProperty* Prop, FGbnfBuildContext& Context)
	{
		if (!Prop) return TEXT("json-string");

		if (const UEnum* Enum = ExtractEnumFromProperty(Prop))
		{
			const FString EnumRuleName = MakeGbnfRuleName(Enum->GetName());
			if (!Context.EmittedEnums.Contains(Enum))
			{
				Context.EmittedEnums.Add(Enum);
				const TArray<FString> Entries = FEGA_SchemaCompiler::ExtractEnumNames(Enum);
				TArray<FString> QuotedLiterals;
				QuotedLiterals.Reserve(Entries.Num());
				for (const FString& Entry : Entries)
				{
					QuotedLiterals.Add(FString::Printf(TEXT("\"\\\"%s\\\"\""), *Entry));
				}
				const FString Alternatives = QuotedLiterals.IsEmpty()
					? TEXT("json-string")
					: FString::Join(QuotedLiterals, TEXT(" | "));
				Context.OrderedSubRules.Add(FString::Printf(TEXT("%s ::= %s"), *EnumRuleName, *Alternatives));
			}
			return EnumRuleName;
		}

		if (CastField<FBoolProperty>(Prop)) return TEXT("boolean");
		if (CastField<FIntProperty>(Prop) || CastField<FInt64Property>(Prop) || CastField<FUInt32Property>(Prop) || CastField<FInt16Property>(Prop) || CastField<FByteProperty>(Prop)) return TEXT("integer");
		if (CastField<FFloatProperty>(Prop) || CastField<FDoubleProperty>(Prop) || CastField<FNumericProperty>(Prop)) return TEXT("number");
		if (CastField<FStrProperty>(Prop) || CastField<FNameProperty>(Prop) || CastField<FTextProperty>(Prop)) return TEXT("json-string");

		if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Prop))
		{
			const FString ElemExpr = ResolvePropertyGbnfExpr(ArrayProp->Inner, Context);
			return FString::Printf(TEXT("\"[\" ws (%s (ws \",\" ws %s)*)? ws \"]\""), *ElemExpr, *ElemExpr);
		}

		if (const FStructProperty* StructProp = CastField<FStructProperty>(Prop))
		{
			if (IsGameplayTagStruct(StructProp->Struct)) return TEXT("json-string");
			if (IsGameplayTagContainerStruct(StructProp->Struct)) return TEXT("\"[\" ws (json-string (ws \",\" ws json-string)*)? ws \"]\"");

			const UScriptStruct* SubStruct = StructProp->Struct;
			if (!SubStruct) return TEXT("\"{\" ws \"}\"");

			const FString StructRuleName = MakeGbnfRuleName(SubStruct->GetName());
			if (!Context.EmittedStructs.Contains(SubStruct))
			{
				Context.EmittedStructs.Add(SubStruct);
				const FString Body = BuildStructGbnfRuleBody(SubStruct, Context);
				Context.OrderedSubRules.Add(FString::Printf(TEXT("%s ::= %s"), *StructRuleName, *Body));
			}
			return StructRuleName;
		}

		return TEXT("json-string");
	}

	static TSharedPtr<FJsonValue> NormalizeJsonValueForProperty(const FProperty* Prop, const TSharedPtr<FJsonValue>& InVal);

	static TSharedPtr<FJsonObject> NormalizeJsonObjectForStruct(
		const UScriptStruct* Struct,
		const TSharedPtr<FJsonObject>& SourceObj)
	{
		TSharedPtr<FJsonObject> Normalized = MakeShared<FJsonObject>();
		if (!Struct || !SourceObj.IsValid()) return Normalized;

		for (const TPair<FString, TSharedPtr<FJsonValue>>& Kvp : SourceObj->Values)
		{
			const FProperty* MatchedProp = FEGA_SchemaCompiler::ResolvePropertyByFieldName(Struct, Kvp.Key);
			if (!MatchedProp)
			{
				Normalized->SetField(Kvp.Key, Kvp.Value);
				continue;
			}

			Normalized->SetField(MatchedProp->GetName(), NormalizeJsonValueForProperty(MatchedProp, Kvp.Value));
		}
		return Normalized;
	}

	static FString ResolveRegisteredGameplayTagString(const FString& RawTagText)
	{
		FString Trimmed = RawTagText;
		Trimmed.TrimStartAndEndInline();
		if (Trimmed.IsEmpty() || Trimmed.Equals(TEXT("None"), ESearchCase::IgnoreCase)) return FString();

		const TSharedPtr<FGameplayTagNode> TagNode = UGameplayTagsManager::Get().FindTagNode(FName(*Trimmed));
		return TagNode.IsValid() ? TagNode->GetCompleteTagString() : FString();
	}

	static TSharedPtr<FJsonValue> NormalizeJsonValueForProperty(const FProperty* Prop, const TSharedPtr<FJsonValue>& InVal)
	{
		if (!Prop || !InVal.IsValid()) return InVal;

		if (const UEnum* Enum = ExtractEnumFromProperty(Prop))
		{
			if (InVal->Type == EJson::String)
			{
				const FString Candidate = InVal->AsString().TrimStartAndEnd();
				const TArray<FString> ValidNames = FEGA_SchemaCompiler::ExtractEnumNames(Enum);
				for (const FString& ValidName : ValidNames)
				{
					if (ValidName.Equals(Candidate, ESearchCase::IgnoreCase))
					{
						return MakeShared<FJsonValueString>(ValidName);
					}
				}
				if (!ValidNames.IsEmpty())
				{
					return MakeShared<FJsonValueString>(ValidNames[0]);
				}
			}
			return InVal;
		}

		if (const FStructProperty* StructProp = CastField<FStructProperty>(Prop))
		{
			if (IsGameplayTagStruct(StructProp->Struct) && InVal->Type == EJson::String)
			{
				TSharedPtr<FJsonObject> TagObj = MakeShared<FJsonObject>();
				TagObj->SetStringField(TEXT("TagName"), ResolveRegisteredGameplayTagString(InVal->AsString()));
				return MakeShared<FJsonValueObject>(TagObj);
			}

			if (IsGameplayTagContainerStruct(StructProp->Struct))
			{
				if (InVal->Type == EJson::Array)
				{
					TSharedPtr<FJsonObject> ContainerObj = MakeShared<FJsonObject>();
					TArray<TSharedPtr<FJsonValue>> NormalizedTags;
					const TArray<TSharedPtr<FJsonValue>>& RawArray = InVal->AsArray();
					NormalizedTags.Reserve(RawArray.Num());
					for (const TSharedPtr<FJsonValue>& Elem : RawArray)
					{
						if (!Elem.IsValid() || Elem->Type != EJson::String) continue;
						const FString RegisteredTag = ResolveRegisteredGameplayTagString(Elem->AsString());
						if (RegisteredTag.IsEmpty()) continue;

						TSharedPtr<FJsonObject> TagEntry = MakeShared<FJsonObject>();
						TagEntry->SetStringField(TEXT("TagName"), RegisteredTag);
						NormalizedTags.Add(MakeShared<FJsonValueObject>(TagEntry));
					}
					ContainerObj->SetArrayField(TEXT("GameplayTags"), NormalizedTags);
					return MakeShared<FJsonValueObject>(ContainerObj);
				}

				if (InVal->Type == EJson::String)
				{
					TSharedPtr<FJsonObject> ContainerObj = MakeShared<FJsonObject>();
					TArray<TSharedPtr<FJsonValue>> NormalizedTags;
					TArray<FString> Tokens;
					InVal->AsString().ParseIntoArray(Tokens, TEXT(","), true);
					for (const FString& Token : Tokens)
					{
						const FString RegisteredTag = ResolveRegisteredGameplayTagString(Token);
						if (RegisteredTag.IsEmpty()) continue;

						TSharedPtr<FJsonObject> TagEntry = MakeShared<FJsonObject>();
						TagEntry->SetStringField(TEXT("TagName"), RegisteredTag);
						NormalizedTags.Add(MakeShared<FJsonValueObject>(TagEntry));
					}
					ContainerObj->SetArrayField(TEXT("GameplayTags"), NormalizedTags);
					return MakeShared<FJsonValueObject>(ContainerObj);
				}
			}

			if (InVal->Type == EJson::Object) return MakeShared<FJsonValueObject>(NormalizeJsonObjectForStruct(StructProp->Struct, InVal->AsObject()));
		}

		if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Prop))
		{
			if (InVal->Type == EJson::Array)
			{
				const TArray<TSharedPtr<FJsonValue>>& SrcArr = InVal->AsArray();
				TArray<TSharedPtr<FJsonValue>> NormArr;
				NormArr.Reserve(SrcArr.Num());
				for (const TSharedPtr<FJsonValue>& Elem : SrcArr)
				{
					NormArr.Add(NormalizeJsonValueForProperty(ArrayProp->Inner, Elem));
				}
				return MakeShared<FJsonValueArray>(NormArr);
			}
		}

		return InVal;
	}
}

FString FEGA_SchemaCompiler::ConvertPropertyName(const FString& PropertyName, EEGA_SchemaFieldCase FieldCase)
{
	if (PropertyName.IsEmpty()) return FString();
	if (FieldCase == EEGA_SchemaFieldCase::PascalCase) return PropertyName;

	const TArray<FString> Words = EGA_SchemaCompilerInternal::SplitIdentifierWords(PropertyName);
	if (Words.IsEmpty()) return PropertyName;

	if (FieldCase == EEGA_SchemaFieldCase::SnakeCase)
	{
		TArray<FString> LowerWords;
		LowerWords.Reserve(Words.Num());
		for (const FString& Word : Words)
		{
			LowerWords.Add(Word.ToLower());
		}
		return FString::Join(LowerWords, TEXT("_"));
	}

	// CamelCase
	FString Result = Words[0].ToLower();
	for (int32 Index = 1; Index < Words.Num(); ++Index)
	{
		FString Capitalized = Words[Index].ToLower();
		if (!Capitalized.IsEmpty())
		{
			Capitalized[0] = FChar::ToUpper(Capitalized[0]);
		}
		Result += Capitalized;
	}
	return Result;
}

const FProperty* FEGA_SchemaCompiler::ResolvePropertyByFieldName(const UScriptStruct* Struct, const FString& SchemaFieldName)
{
	if (!Struct || SchemaFieldName.IsEmpty()) return nullptr;

	const FString TargetKey = EGA_SchemaCompilerInternal::NormalizeIdentifierKey(SchemaFieldName);
	for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		const FProperty* Prop = *It;
		if (!Prop) continue;
		if (EGA_SchemaCompilerInternal::NormalizeIdentifierKey(Prop->GetName()) == TargetKey) return Prop;
	}
	return nullptr;
}

TArray<FString> FEGA_SchemaCompiler::ExtractEnumNames(const UEnum* Enum)
{
	TArray<FString> Names;
	if (!Enum) return Names;

	const int32 TotalCount = Enum->NumEnums();
	const int32 UsableLimit = FMath::Max(0, TotalCount - 1);
	for (int32 Index = 0; Index < UsableLimit; ++Index)
	{
#if WITH_EDITORONLY_DATA
		if (Enum->HasMetaData(TEXT("Hidden"), Index)) continue;
#endif
		const FString EntryName = Enum->GetNameStringByIndex(Index);
		if (EntryName.IsEmpty() || EntryName.EndsWith(TEXT("_MAX"))) continue;
		Names.Add(EntryName);
	}
	return Names;
}

FString FEGA_SchemaCompiler::CompileJsonSchema(
	const UScriptStruct* Struct,
	const FString& SchemaName,
	EEGA_SchemaFieldCase FieldCase)
{
	if (!Struct) return FString();

	const FString EffectiveName = SchemaName.IsEmpty() ? Struct->GetName() : SchemaName;
	FString OutJson;
	TSharedRef<EGA_SchemaCompilerInternal::FPrettyJsonWriter> Writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&OutJson);

	TSet<const UScriptStruct*> VisitedStructs;

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("name"), EffectiveName);
	Writer->WriteValue(TEXT("strict"), true);
	Writer->WriteObjectStart(TEXT("schema"));
	EGA_SchemaCompilerInternal::WriteStructObjectSchemaBody(Writer, Struct, FieldCase, VisitedStructs);
	Writer->WriteObjectEnd();
	Writer->WriteObjectEnd();
	Writer->Close();

	return OutJson;
}

FString FEGA_SchemaCompiler::CompileSlimReActStepJsonSchema(
	const UScriptStruct* FinalPayloadStruct,
	const FString& FinalPayloadFieldName,
	const FString& SchemaName,
	bool bAllowToolCalls,
	EEGA_SchemaFieldCase FieldCase,
	bool bIncludeInteractiveControlFields)
{
	if (!FinalPayloadStruct || FinalPayloadFieldName.IsEmpty()) return FString();

	const FString EffectiveName = SchemaName.IsEmpty() ? TEXT("EGA_ReActStepOutput") : SchemaName;
	FString OutJson;
	TSharedRef<EGA_SchemaCompilerInternal::FPrettyJsonWriter> Writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&OutJson);

	TSet<const UScriptStruct*> VisitedStructs;

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("name"), EffectiveName);
	Writer->WriteValue(TEXT("strict"), false);
	Writer->WriteObjectStart(TEXT("schema"));
	Writer->WriteValue(TEXT("type"), TEXT("object"));
	Writer->WriteObjectStart(TEXT("properties"));

	// step_type
	Writer->WriteObjectStart(TEXT("step_type"));
	Writer->WriteValue(TEXT("type"), TEXT("string"));
	Writer->WriteArrayStart(TEXT("enum"));
	if (bAllowToolCalls) Writer->WriteValue(TEXT("tool_calls"));
	Writer->WriteValue(TEXT("final"));
	Writer->WriteArrayEnd();
	Writer->WriteObjectEnd();

	// thought
	Writer->WriteObjectStart(TEXT("thought"));
	Writer->WriteValue(TEXT("type"), TEXT("string"));
	Writer->WriteObjectEnd();

	// calls (present only on steps where tool_calls are permitted)
	if (bAllowToolCalls)
	{
		Writer->WriteObjectStart(TEXT("calls"));
		Writer->WriteValue(TEXT("type"), TEXT("array"));
		Writer->WriteObjectStart(TEXT("items"));
		Writer->WriteValue(TEXT("type"), TEXT("object"));
		Writer->WriteObjectStart(TEXT("properties"));
		Writer->WriteObjectStart(TEXT("tool"));
		Writer->WriteValue(TEXT("type"), TEXT("string"));
		Writer->WriteObjectEnd();
		Writer->WriteObjectStart(TEXT("args_json"));
		Writer->WriteValue(TEXT("type"), TEXT("string"));
		Writer->WriteObjectEnd();
		Writer->WriteObjectEnd();
		Writer->WriteArrayStart(TEXT("required"));
		Writer->WriteValue(TEXT("tool"));
		Writer->WriteValue(TEXT("args_json"));
		Writer->WriteArrayEnd();
		Writer->WriteValue(TEXT("additionalProperties"), true);
		Writer->WriteObjectEnd();
		Writer->WriteObjectEnd();
	}

	// Mode-specific single final payload struct (NEVER bloats with the other 2 unused structs!)
	Writer->WriteObjectStart(FinalPayloadFieldName);
	EGA_SchemaCompilerInternal::WriteStructObjectSchemaBody(
		Writer,
		FinalPayloadStruct,
		FieldCase,
		VisitedStructs,
		bIncludeInteractiveControlFields && FinalPayloadStruct == FEGA_ActorStreamOutput::StaticStruct());
	Writer->WriteObjectEnd();

	Writer->WriteObjectEnd(); // properties

	Writer->WriteArrayStart(TEXT("required"));
	Writer->WriteValue(TEXT("step_type"));
	Writer->WriteValue(TEXT("thought"));
	if (!bAllowToolCalls) Writer->WriteValue(FinalPayloadFieldName);
	Writer->WriteArrayEnd();

	Writer->WriteValue(TEXT("additionalProperties"), false);
	Writer->WriteObjectEnd(); // schema
	Writer->WriteObjectEnd();
	Writer->Close();

	return OutJson;
}

FString FEGA_SchemaCompiler::CompileGBNFGrammar(
	const UScriptStruct* Struct,
	EEGA_SchemaFieldCase FieldCase)
{
	if (!Struct) return FString();

	EGA_SchemaCompilerInternal::FGbnfBuildContext Context;
	Context.FieldCase = FieldCase;
	Context.EmittedStructs.Add(Struct);

	const FString RootBody = EGA_SchemaCompilerInternal::BuildStructGbnfRuleBody(Struct, Context);

	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("root ::= ws %s ws"), *RootBody));
	for (const FString& SubRule : Context.OrderedSubRules)
	{
		Lines.Add(SubRule);
	}

	// Standard RFC 8259 JSON primitive & escape terminals for llama.cpp GBNF
	Lines.Add(TEXT("json-string ::= \"\\\"\" json-char* \"\\\"\""));
	Lines.Add(TEXT("json-char ::= [^\"\\\\\\x00-\\x1F] | \"\\\\\" ([\"\\\\/bfnrt] | \"u\" hex-digit hex-digit hex-digit hex-digit)"));
	Lines.Add(TEXT("hex-digit ::= [0-9a-fA-F]"));
	Lines.Add(TEXT("integer ::= \"-\"? (\"0\" | [1-9] [0-9]*)"));
	Lines.Add(TEXT("number ::= integer (\".\" [0-9]+)? ([eE] [+-]? [0-9]+)?"));
	Lines.Add(TEXT("boolean ::= \"true\" | \"false\""));
	Lines.Add(TEXT("ws ::= [ \\t\\n\\r]*"));

	return FString::Join(Lines, TEXT("\n"));
}

FString FEGA_SchemaCompiler::ExtractCleanJsonObjectText(
	const FString& RawText,
	FString* OutExtractedThink,
	bool bPreserveLeadingThinkTag)
{
	FString ExtractedThink;
	FString Working = EGA_SchemaCompilerInternal::StripThinkBlocksFromText(RawText, ExtractedThink);
	if (OutExtractedThink) *OutExtractedThink = ExtractedThink;

	FString CleanedBody;
	bool bExtractedBalanced = false;

	// Prefer content inside ``` ... ``` fenced code blocks when present so surrounding prose never steals braces
	int32 SearchPos = 0;
	while (!bExtractedBalanced)
	{
		const int32 FenceOpenIdx = Working.Find(TEXT("```"), ESearchCase::CaseSensitive, ESearchDir::FromStart, SearchPos);
		if (FenceOpenIdx == INDEX_NONE) break;

		const int32 BodyStart = FenceOpenIdx + 3;
		const int32 FenceCloseIdx = Working.Find(TEXT("```"), ESearchCase::CaseSensitive, ESearchDir::FromStart, BodyStart);
		const FString FenceSlice = (FenceCloseIdx != INDEX_NONE)
			? Working.Mid(BodyStart, FenceCloseIdx - BodyStart)
			: Working.Mid(BodyStart);

		if (EGA_SchemaCompilerInternal::TryExtractBalancedJsonObjectSlice(FenceSlice, CleanedBody))
		{
			bExtractedBalanced = true;
			break;
		}
		if (FenceCloseIdx == INDEX_NONE) break;
		SearchPos = FenceCloseIdx + 3;
	}

	if (!bExtractedBalanced && !EGA_SchemaCompilerInternal::TryExtractBalancedJsonObjectSlice(Working, CleanedBody))
	{
		CleanedBody = Working;
		if (CleanedBody.StartsWith(TEXT("```")))
		{
			const int32 NewlineIdx = CleanedBody.Find(TEXT("\n"));
			if (NewlineIdx != INDEX_NONE)
			{
				CleanedBody.RightChopInline(NewlineIdx + 1, EAllowShrinking::No);
			}
			else if (CleanedBody.StartsWith(TEXT("```json"), ESearchCase::IgnoreCase))
			{
				CleanedBody.RightChopInline(7, EAllowShrinking::No);
			}
			else
			{
				CleanedBody.RightChopInline(3, EAllowShrinking::No);
			}
			CleanedBody.TrimStartAndEndInline();
		}
		if (CleanedBody.EndsWith(TEXT("```"), ESearchCase::CaseSensitive))
		{
			CleanedBody.LeftChopInline(3, EAllowShrinking::No);
			CleanedBody.TrimStartAndEndInline();
		}
	}

	CleanedBody.TrimStartAndEndInline();
	if (bPreserveLeadingThinkTag && !ExtractedThink.IsEmpty())
	{
		return FString::Printf(TEXT("<think>%s</think>%s"), *ExtractedThink, *CleanedBody);
	}
	return CleanedBody;
}

bool FEGA_SchemaCompiler::DeserializeJsonToStruct(
	const UScriptStruct* Struct,
	const FString& JsonText,
	void* OutStructMemory,
	FString* OutError)
{
	if (!Struct || !OutStructMemory)
	{
		if (OutError) *OutError = TEXT("Struct or OutStructMemory is null.");
		return false;
	}

	const FString CleanedJsonText = ExtractCleanJsonObjectText(JsonText);
	if (CleanedJsonText.IsEmpty())
	{
		if (OutError) *OutError = TEXT("Failed to parse empty JSON object text.");
		return false;
	}

	TSharedPtr<FJsonObject> RawObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(CleanedJsonText);
	if (!FJsonSerializer::Deserialize(Reader, RawObject) || !RawObject.IsValid())
	{
		if (OutError) *OutError = TEXT("Failed to parse JSON object text.");
		return false;
	}

	const TSharedPtr<FJsonObject> NormalizedObject =
		EGA_SchemaCompilerInternal::NormalizeJsonObjectForStruct(Struct, RawObject);

	FText FailReason;
	if (!FJsonObjectConverter::JsonObjectToUStruct(NormalizedObject.ToSharedRef(), Struct, OutStructMemory, 0, 0, false, &FailReason))
	{
		if (OutError) *OutError = FailReason.ToString();
		return false;
	}

	// EGA v4 RC-1 / Gate 0 #3: preserve non-UPROPERTY interactive control fields (b_end_conversation, suggested_options)
	// when deserializing FEGA_ActorStreamOutput directly or nested inside FEGA_ReActStepOutput::FinalActorOutput.
	auto ApplyControlFieldsFromJsonObject = [](const TSharedPtr<FJsonObject>& Obj, FEGA_ActorStreamOutput& Target)
	{
		if (!Obj.IsValid()) return;
		bool bEndConv = false;
		if (Obj->TryGetBoolField(TEXT("b_end_conversation"), bEndConv)
			|| Obj->TryGetBoolField(TEXT("bEndConversation"), bEndConv)
			|| Obj->TryGetBoolField(TEXT("end_conversation"), bEndConv))
		{
			Target.bEndConversation = bEndConv;
		}
		const TArray<TSharedPtr<FJsonValue>>* OptArr = nullptr;
		if (Obj->TryGetArrayField(TEXT("suggested_options"), OptArr)
			|| Obj->TryGetArrayField(TEXT("suggestedOptions"), OptArr))
		{
			if (OptArr)
			{
				Target.SuggestedOptions.Reset();
				for (const TSharedPtr<FJsonValue>& Val : *OptArr)
				{
					if (!Val.IsValid() || Val->Type != EJson::String) continue;
					FString OptText = Val->AsString().TrimStartAndEnd();
					if (OptText.IsEmpty()) continue;
					if (OptText.Len() > 24) OptText.LeftInline(24, EAllowShrinking::No);
					Target.SuggestedOptions.Add(MoveTemp(OptText));
					if (Target.SuggestedOptions.Num() >= 3) break;
				}
			}
		}
	};

	if (Struct == FEGA_ActorStreamOutput::StaticStruct())
	{
		ApplyControlFieldsFromJsonObject(RawObject, *static_cast<FEGA_ActorStreamOutput*>(OutStructMemory));
	}
	else if (Struct == FEGA_ReActStepOutput::StaticStruct())
	{
		FEGA_ReActStepOutput* StepOut = static_cast<FEGA_ReActStepOutput*>(OutStructMemory);
		const TSharedPtr<FJsonObject>* NestedActorObj = nullptr;
		if (RawObject->TryGetObjectField(TEXT("final_actor_output"), NestedActorObj)
			|| RawObject->TryGetObjectField(TEXT("finalActorOutput"), NestedActorObj)
			|| RawObject->TryGetObjectField(TEXT("FinalActorOutput"), NestedActorObj))
		{
			if (NestedActorObj && NestedActorObj->IsValid())
			{
				ApplyControlFieldsFromJsonObject(*NestedActorObj, StepOut->FinalActorOutput);
			}
		}
		// Also accept top-level convenience control flags if placed outside final_actor_output
		if (!StepOut->FinalActorOutput.bEndConversation)
		{
			bool bTopEnd = false;
			if (RawObject->TryGetBoolField(TEXT("b_end_conversation"), bTopEnd)
				|| RawObject->TryGetBoolField(TEXT("bEndConversation"), bTopEnd))
			{
				StepOut->FinalActorOutput.bEndConversation = bTopEnd;
			}
		}
	}

	if (OutError) OutError->Reset();
	return true;
}

void FEGA_SchemaCompiler::PopulateActorStreamInteractiveControlFields(
	const FString& ActorOutputJson,
	FEGA_ActorStreamOutput& InOutOutput)
{
	const FString Cleaned = ExtractCleanJsonObjectText(ActorOutputJson);
	if (Cleaned.IsEmpty()) return;

	TSharedPtr<FJsonObject> Obj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Cleaned);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid()) return;

	const TSharedPtr<FJsonObject>* TargetObj = &Obj;
	const TSharedPtr<FJsonObject>* NestedActorObj = nullptr;
	if (Obj->TryGetObjectField(TEXT("final_actor_output"), NestedActorObj)
		|| Obj->TryGetObjectField(TEXT("finalActorOutput"), NestedActorObj)
		|| Obj->TryGetObjectField(TEXT("FinalActorOutput"), NestedActorObj))
	{
		if (NestedActorObj && NestedActorObj->IsValid()) TargetObj = NestedActorObj;
	}

	bool bEndConv = false;
	if ((*TargetObj)->TryGetBoolField(TEXT("b_end_conversation"), bEndConv)
		|| (*TargetObj)->TryGetBoolField(TEXT("bEndConversation"), bEndConv)
		|| (*TargetObj)->TryGetBoolField(TEXT("end_conversation"), bEndConv)
		|| Obj->TryGetBoolField(TEXT("b_end_conversation"), bEndConv))
	{
		InOutOutput.bEndConversation = bEndConv;
	}

	const TArray<TSharedPtr<FJsonValue>>* OptArr = nullptr;
	if ((*TargetObj)->TryGetArrayField(TEXT("suggested_options"), OptArr)
		|| (*TargetObj)->TryGetArrayField(TEXT("suggestedOptions"), OptArr)
		|| Obj->TryGetArrayField(TEXT("suggested_options"), OptArr))
	{
		if (OptArr)
		{
			InOutOutput.SuggestedOptions.Reset();
			for (const TSharedPtr<FJsonValue>& Val : *OptArr)
			{
				if (!Val.IsValid() || Val->Type != EJson::String) continue;
				FString OptText = Val->AsString().TrimStartAndEnd();
				if (OptText.IsEmpty()) continue;
				if (OptText.Len() > 24) OptText.LeftInline(24, EAllowShrinking::No);
				InOutOutput.SuggestedOptions.Add(MoveTemp(OptText));
				if (InOutOutput.SuggestedOptions.Num() >= 3) break;
			}
		}
	}
}
