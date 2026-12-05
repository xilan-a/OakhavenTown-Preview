// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EGA_SchemaCompiler.generated.h"

class FProperty;
class UEnum;
class UScriptStruct;
struct FEGA_ActorStreamOutput;

/**
 * Field naming convention used when compiling a reflected UScriptStruct into JSON Schema / GBNF.
 */
UENUM(BlueprintType)
enum class EEGA_SchemaFieldCase : uint8
{
	SnakeCase	UMETA(DisplayName = "snake_case (subtext, face_emotion, speech)"),
	CamelCase	UMETA(DisplayName = "camelCase (subtext, faceEmotion, speech)"),
	PascalCase	UMETA(DisplayName = "PascalCase (Subtext, FaceEmotion, Speech)")
};

/**
 * Stateless Single-Source-of-Truth UStruct -> OpenAI Structured Output JSON Schema & llama.cpp GBNF compiler (Master TDD v3.0 §5.3 & §7.2).
 * Traverses TFieldIterator<FProperty>(Struct) in exact C++ declaration order so pre-speech embodiment fields always precede Speech.
 */
struct EMBODIEDGAMEAGENT_API FEGA_SchemaCompiler
{
	/**
	 * Compiles a reflected UScriptStruct into an OpenAI Structured Output json_schema envelope string
	 * ("name", "strict": true, "schema": { "type": "object", "properties": {...}, "required": [...], "additionalProperties": false }).
	 */
	static FString CompileJsonSchema(
		const UScriptStruct* Struct,
		const FString& SchemaName = FString(),
		EEGA_SchemaFieldCase FieldCase = EEGA_SchemaFieldCase::SnakeCase);

	/**
	 * Compiles a slim, mode-specific EGA v3/v4 ReAct step JSON schema containing ONLY the single active
	 * final payload struct (`final_actor_output`, `final_peer_output`, or `final_autonomous_plan`) instead
	 * of forcing the LLM to emit all 3 nested payload structs on every step.
	 * When `bIncludeInteractiveControlFields` is true and `FinalPayloadStruct == FEGA_ActorStreamOutput`,
	 * explicitly declares optional `b_end_conversation` (`boolean`) and `suggested_options` (`array<string>`)
	 * inside `final_actor_output` so strict `additionalProperties: false` endpoints allow conversation exit & quick replies.
	 */
	static FString CompileSlimReActStepJsonSchema(
		const UScriptStruct* FinalPayloadStruct,
		const FString& FinalPayloadFieldName,
		const FString& SchemaName,
		bool bAllowToolCalls = true,
		EEGA_SchemaFieldCase FieldCase = EEGA_SchemaFieldCase::SnakeCase,
		bool bIncludeInteractiveControlFields = true);

	/**
	 * Compiles a reflected UScriptStruct into a llama.cpp .gbnf context-free grammar enforcing exact field order,
	 * RFC 8259 JSON string escaping, nested structs/arrays, and strict UEnum literal alternatives.
	 */
	static FString CompileGBNFGrammar(
		const UScriptStruct* Struct,
		EEGA_SchemaFieldCase FieldCase = EEGA_SchemaFieldCase::SnakeCase);

	/** Converts a C++ PascalCase property name into the target JSON field naming style. */
	static FString ConvertPropertyName(const FString& PropertyName, EEGA_SchemaFieldCase FieldCase);

	/** Resolves a snake_case, camelCase, or PascalCase JSON field name back to the owning UScriptStruct's FProperty. */
	static const FProperty* ResolvePropertyByFieldName(const UScriptStruct* Struct, const FString& SchemaFieldName);

	/** Collects non-hidden, non-_MAX UEnum entry names in exact declaration order. */
	static TArray<FString> ExtractEnumNames(const UEnum* Enum);

	/**
	 * Deterministic round-trip deserializer accepting snake_case, camelCase, or PascalCase JSON text
	 * and populating an initialized UScriptStruct instance in memory.
	 * Automatically invokes `PopulateActorStreamInteractiveControlFields` for `FEGA_ActorStreamOutput`
	 * and nested `FEGA_ReActStepOutput::FinalActorOutput` so non-UPROPERTY `bEndConversation` & `SuggestedOptions` are never dropped.
	 */
	static bool DeserializeJsonToStruct(
		const UScriptStruct* Struct,
		const FString& JsonText,
		void* OutStructMemory,
		FString* OutError = nullptr);

	/** Parses non-UPROPERTY interactive control fields (`b_end_conversation` / `suggested_options`) from actor JSON into `InOutOutput`. */
	static void PopulateActorStreamInteractiveControlFields(
		const FString& ActorOutputJson,
		FEGA_ActorStreamOutput& InOutOutput);

	/** Typed convenience wrapper for DeserializeJsonToStruct. */
	template <typename TStruct>
	static bool DeserializeJsonToStruct(const FString& JsonText, TStruct& OutStruct, FString* OutError = nullptr)
	{
		return DeserializeJsonToStruct(TStruct::StaticStruct(), JsonText, &OutStruct, OutError);
	}

	/**
	 * Strips `<think>...</think>` blocks, unwraps Markdown ```json code fences, and extracts the outermost balanced
	 * `{ ... }` JSON object slice when present. Optionally captures stripped reasoning into `OutExtractedThink` and
	 * preserves a single `<think>...</think>` prefix immediately ahead of the cleaned JSON when `bPreserveLeadingThinkTag` is true.
	 */
	static FString ExtractCleanJsonObjectText(
		const FString& RawText,
		FString* OutExtractedThink = nullptr,
		bool bPreserveLeadingThinkTag = false);
};
