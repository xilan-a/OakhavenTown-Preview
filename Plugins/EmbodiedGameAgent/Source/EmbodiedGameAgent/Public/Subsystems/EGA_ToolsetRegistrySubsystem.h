// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/EGA_ToolsetTypes.h"
#include "EGA_ToolsetRegistrySubsystem.generated.h"

/**
 * Native EGA v3 WorldSubsystem managing domain-organized Toolsets, dynamic caller permission filtering,
 * two-level progressive disclosure (`list_toolsets` / `describe_toolset`), lossless JSON Schema rendering
 * (zero 44-char truncation), and authoritative `TValueOrError`-style tool execution.
 *
 * Strictly zero dependency on Epic's experimental `NoRedist` `ToolsetRegistry` engine plugin or any sibling
 * game/bridge plugin (`CookerBridge` / `OakhavenTown` register their domain Toolsets at world startup).
 */
UCLASS()
class EMBODIEDGAMEAGENT_API UEGA_ToolsetRegistrySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UEGA_ToolsetRegistrySubsystem* Get(const UObject* WorldContextObject);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Registers or replaces a domain Toolset by `ToolsetName`. */
	bool RegisterToolset(FEGA_RegisteredToolset&& Toolset);
	bool RegisterToolset(const FEGA_RegisteredToolset& Toolset);

	/**
	 * Appends or replaces an additive extension slice (`ExtensionId`) inside an existing Toolset (e.g. `CookerBridge`
	 * contributing Write/Peer/Scout tools into EGA Core's `SocialAndMemory` or `WorldAndStealth` without overwriting core Read tools).
	 */
	bool AppendToolsetExtension(
		FName ToolsetName,
		FName ExtensionId,
		TArray<FEGA_ToolSchema> ExtraTools,
		TFunction<FEGA_ToolExecutionOutcome(
			const FEGA_ToolCallContext& /*Context*/,
			const FString& /*ToolName*/,
			const FString& /*ArgsJson*/)> ExecuteFunc);

	/** Removes a previously appended extension slice from `ToolsetName`. */
	bool RemoveToolsetExtension(FName ToolsetName, FName ExtensionId);

	/** Unregisters a domain Toolset by name. */
	bool UnregisterToolset(FName ToolsetName);

	/** Returns true if a Toolset with `ToolsetName` is registered. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Toolset")
	bool HasToolset(FName ToolsetName) const;

	/** Returns sorted names of all currently registered Toolsets. */
	TArray<FName> GetRegisteredToolsetNames() const;

	/** Returns sorted names of all currently registered Toolsets belonging to the given orthogonal `Tier`. */
	TArray<FName> GetRegisteredToolsetNamesByTier(EEGA_ToolsetTier Tier) const;

	// --------------------------------------------------------------------------------------------
	// EGA v4 Legacy Tool-Name Alias Registry (Resolved on Execute/Lookup, NEVER printed in prompts!)
	// --------------------------------------------------------------------------------------------

	/** Registers a legacy tool name alias resolving transparently to `CanonicalToolName` (case-insensitive). */
	void RegisterToolAlias(FName LegacyAliasName, FName CanonicalToolName);

	/** Resolves a requested tool name through the alias map (returns `RequestedToolName` if no alias matches). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Toolset")
	FName ResolveCanonicalToolName(FName RequestedToolName) const;

	/** Returns true when `LegacyAliasName` is registered in the alias map. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Toolset")
	bool HasToolAlias(FName LegacyAliasName) const;

	/** Registers a legacy Toolset name alias (e.g. `NormalInventory` -> `Inventory`, `Commerce` -> `Profession_Commerce`). */
	void RegisterToolsetAlias(FName LegacyToolsetName, FName CanonicalToolsetName);

	/** Resolves a requested Toolset name through the Toolset alias map (returns `RequestedToolsetName` if no alias matches). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Toolset")
	FName ResolveCanonicalToolsetName(FName RequestedToolsetName) const;

	// --------------------------------------------------------------------------------------------
	// EGA v4 Tier-3 Dynamic SmartObject / Station Hot-Mount (O(1) Scaling for 500+ SmartObjects)
	// --------------------------------------------------------------------------------------------

	/** Registers or replaces a transient Tier-3 SmartObject station toolset. */
	bool RegisterTransientStationToolset(const FEGA_RegisteredToolset& Toolset);

	/** Unregisters a transient Tier-3 SmartObject station toolset by name. */
	bool UnregisterTransientStationToolset(FName ToolsetName);

	/** Explicitly sets the caller-scoped Tier-3 station toolsets mounted for `CallerNPCId`. */
	void SetDynamicMountedToolsetsForCaller(FName CallerNPCId, const TArray<FName>& StationToolsetNames);

	/** Clears all caller-scoped Tier-3 station toolsets for `CallerNPCId`. */
	void ClearDynamicMountedToolsetsForCaller(FName CallerNPCId);

	/** Returns caller-scoped explicitly mounted Tier-3 station toolset names for `CallerNPCId`. */
	TArray<FName> GetDynamicMountedToolsetsForCaller(FName CallerNPCId) const;

	/**
	 * Dynamically gathers Tier-3 SmartObject station toolsets for `Context.CallerActor` strictly from SmartObjects
	 * currently claimed by the caller OR within `ProximityRadiusCm` (O(1) prompt size even with 500+ world SmartObjects).
	 */
	TArray<FEGA_RegisteredToolset> BuildDynamicStationToolsetsForCaller(
		const FEGA_ToolCallContext& Context,
		float ProximityRadiusCm = 350.0f) const;

	/** Evaluates brain-mode compatibility, alive/incapacitation guard, and custom `PermissionCheckFunc`. */
	bool IsToolsetPermittedForContext(
		FName ToolsetName,
		const FEGA_ToolCallContext& Context,
		FString* OutDenyReason = nullptr) const;

	/**
	 * EGA v4.1: Evaluates brain-mode compatibility and per-tool `RequiredKnowledgeTags` against `Context.CallerKnowledgeTags`
	 * (falling back to caller `UEGA_AgentComponent` / `CharacterCard` knowledge tags). Enforced identically across
	 * `BuildToolsetManifestForContext`, `DescribeToolsetJson`, and `ExecuteToolCall` (`ToolPermissionDenied`).
	 */
	bool IsToolPermittedForContext(
		const FEGA_ToolSchema& Schema,
		const FEGA_ToolCallContext& Context,
		FString* OutDenyReason = nullptr) const;

	/** Looks up the lossless `FEGA_ToolSchema` for `ToolName` across all registered Toolsets. */
	bool TryFindToolSchema(const FString& ToolName, FEGA_ToolSchema& OutSchema) const;

	/**
	 * Builds the two-level progressive disclosure manifest for `Context`:
	 *  - Level 1: Compact directory of all permitted non-expanded Toolsets (`name: DisplaySummary`).
	 *  - Level 2: Full lossless schemas for `bAlwaysExpanded` Toolsets, dynamically expanded `ExpandedToolsets`,
	 *    and any mounted `UEGA_SkillDataAsset` tools (zero description truncation!).
	 */
	FString BuildToolsetManifestForContext(
		const FEGA_ToolCallContext& Context,
		const TSet<FName>& ExpandedToolsets,
		const TArray<const UEGA_SkillDataAsset*>& MountedSkills = TArray<const UEGA_SkillDataAsset*>()) const;

	/** Serializes full lossless tool schemas for a single permitted Toolset as JSON (`describe_toolset`). */
	FString DescribeToolsetJson(FName ToolsetName, const FEGA_ToolCallContext& Context) const;

	/** Executes a tool call authoritatively against registered Toolsets (or falls back to `UEGA_MCPBridgeSubsystem`). */
	FEGA_ToolExecutionOutcome ExecuteToolCall(
		const FEGA_ToolCallContext& Context,
		const FString& ToolName,
		const FString& ArgsJson) const;

	/** Bridges a legacy `UEGA_SkillDataAsset` tool signature into a lossless `FEGA_ToolSchema`. */
	static FEGA_ToolSchema ConvertSkillToolSignatureToLosslessSchema(
		const FEGA_MCPToolSignature& Sig,
		FName ToolsetName = FName(TEXT("MountedSkill")));

	/** Formats a single `FEGA_ToolSchema` losslessly (preserving full description, param types, param descriptions, enum values & preconditions). */
	static FString FormatToolSchemaLossless(const FEGA_ToolSchema& Schema);

	/** Converts `EEGA_ToolAccessMode` to string literal (`Read`, `Write`, `Execute`). */
	static const TCHAR* AccessModeToString(EEGA_ToolAccessMode Mode);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void RegisterBuiltInCoreToolsets();
	void RegisterDefaultLegacyToolAliases();

	FEGA_ToolExecutionOutcome ExecuteCoreDiscoveryTool(const FEGA_ToolCallContext& Context, const FString& ToolName, const FString& ArgsJson) const;
	FEGA_ToolExecutionOutcome ExecuteSelfAndSocialTool(const FEGA_ToolCallContext& Context, const FString& ToolName, const FString& ArgsJson) const;
	FEGA_ToolExecutionOutcome ExecuteWorldDiscoveryTool(const FEGA_ToolCallContext& Context, const FString& ToolName, const FString& ArgsJson) const;
	FEGA_ToolExecutionOutcome ExecuteEmbodiedPlanTool(const FEGA_ToolCallContext& Context, const FString& ToolName, const FString& ArgsJson) const;
	bool TryExecuteDynamicStationToolForCaller(
		const FEGA_ToolCallContext& Context,
		const FString& ToolName,
		const FString& ArgsJson,
		FEGA_ToolExecutionOutcome& OutOutcome) const;

	TMap<FName, FEGA_RegisteredToolset> RegisteredToolsets;

	/** Lowercased legacy tool-name alias -> canonical EGA v4 tool name (zero prompt token cost). */
	TMap<FString, FName> LegacyToolAliasToCanonical;

	/** Lowercased legacy Toolset-name alias -> canonical EGA v4 Toolset name (zero prompt token cost). */
	TMap<FString, FName> LegacyToolsetAliasToCanonical;

	/** Per-caller explicitly mounted Tier-3 SmartObject station toolset names. */
	TMap<FName, TArray<FName>> DynamicStationToolsetsByCaller;
};
