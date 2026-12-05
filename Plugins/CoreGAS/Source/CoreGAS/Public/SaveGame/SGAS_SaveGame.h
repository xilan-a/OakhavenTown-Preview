// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Types/SGAS_SocialGraphTypes.h"
#include "Types/SGAS_StatTypes.h"
#include "Types/SGAS_TagTypes.h"
#include "SGAS_SaveGame.generated.h"

class USGAS_NPCComponent;
class USGAS_StatRegistry;
class USGAS_TagRegistry;
class UCGAS_SaveGame;

/**
 * Per-NPC SimGAS save entry. One row per persistent NPC keyed by the
 * USGAS_NPCComponent::SimNPCIdentifier the designer assigns on the level-
 * placed blueprint.
 *
 * RuntimeStats and TagMask use custom Serialize functions (see SGAS_StatTypes.h
 * and SGAS_TagTypes.h) so the on-disk byte layout matches the on-wire layout —
 * 32 bytes for stats + 8 bytes for the tag bitmap, no per-element reflection.
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_NPCSaveEntry
{
	GENERATED_BODY()

	/** Stable identifier from USGAS_NPCComponent::SimNPCIdentifier. */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SimGAS|存档",
		meta = (DisplayName = "NPC 标识"))
	FName SimNPCIdentifier;

	/** 32-byte runtime stat block. */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SimGAS|存档",
		meta = (DisplayName = "属性数据"))
	FSGAS_RuntimeStats RuntimeStats;

	/** 8-byte gameplay tag bitmap. */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SimGAS|存档",
		meta = (DisplayName = "标签位图"))
	FSGAS_TagMask TagMask;
};

/**
 * SimGAS persistence container.
 *
 * Mirrors the pattern used by UHB_SaveGame / UHBT_SaveGame: a Capture/Apply
 * API plus convenience SaveToSlot / LoadFromSlot helpers. The main project's
 * UC_SaveSubsystem copies the captured Entries array into UC_SaveGame so that
 * all systems share a single slot file, but this class can also be used
 * standalone for plugin-level save tests.
 *
 * Identifier filtering: NPC components whose SimNPCIdentifier is NAME_None
 * are skipped on capture, so transient / dynamically-spawned NPCs do not
 * pollute the save table.
 */
UCLASS(BlueprintType, meta = (DeprecatedNode, DeprecationMessage = "Use UCGAS_SaveGame instead for unified CoreGAS persistence."))
class COREGAS_API USGAS_SaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 LatestSaveVersion = 2;

	USGAS_SaveGame();

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SimGAS|存档",
		meta = (DisplayName = "存档版本号", ToolTip = "存档结构变更时递增, 由迁移代码使用"))
	int32 SaveVersion = LatestSaveVersion;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SimGAS|存档",
		meta = (DisplayName = "NPC 存档条目", ToolTip = "每个持久化 NPC 一行, 按 SimNPCIdentifier 索引"))
	TArray<FSGAS_NPCSaveEntry> Entries;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SimGAS|存档",
		meta = (DisplayName = "社会关系边列表", ToolTip = "持久化 SimGAS 全图有向社会关系边 (EntityA -> EntityB)，向后兼容 v1 旧存档"))
	TArray<FSGAS_SocialEdge> SocialGraphEdges;

	// ==================== Single-component operations ====================

	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档")
	void ResetEntries();

	/**
	 * Captures the component's current state into the Entries array. Returns
	 * false when the component is null or its SimNPCIdentifier is NAME_None
	 * (filter for transient NPCs). Existing entries with the same identifier
	 * are overwritten.
	 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档")
	bool CaptureFromComponent(USGAS_NPCComponent* Component);

	/**
	 * Looks up the entry matching the component's SimNPCIdentifier and atomically
	 * restores its stats + tag bitmap via USGAS_NPCComponent::RestoreState.
	 * Returns false when no matching entry exists.
	 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档")
	bool ApplyToComponent(USGAS_NPCComponent* Component) const;

	// ==================== Batch world operations ====================

	/**
	 * Iterates every USGAS_NPCComponent in the world and captures the ones
	 * with a non-empty SimNPCIdentifier. Returns the number of entries written.
	 * Server-only (operates on authoritative state).
	 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档",
		meta = (WorldContext = "WorldContextObject"))
	int32 CaptureFromWorld(const UObject* WorldContextObject);

	/**
	 * Iterates every USGAS_NPCComponent in the world and applies any matching
	 * Entries via ApplyToComponent. Returns the number of components actually
	 * restored. Server-only.
	 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档",
		meta = (WorldContext = "WorldContextObject"))
	int32 ApplyToWorld(const UObject* WorldContextObject) const;

	/** 从当前世界的 USGAS_SocialGraphSubsystem 导出全部有向社会关系边（服务端权威） */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档",
		meta = (WorldContext = "WorldContextObject"))
	int32 CaptureSocialGraphFromWorld(const UObject* WorldContextObject);

	/** 将存档中的有向社会关系边导入当前世界的 USGAS_SocialGraphSubsystem（服务端权威，v1 旧存档自动跳过以保持兼容） */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档",
		meta = (WorldContext = "WorldContextObject"))
	int32 ApplySocialGraphToWorld(const UObject* WorldContextObject) const;

	// ==================== Lookup helpers ====================

	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档")
	bool FindEntry(FName SimNPCIdentifier, FSGAS_NPCSaveEntry& OutEntry) const;

	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档")
	bool RemoveEntry(FName SimNPCIdentifier);

	// ==================== Disk I/O ====================

	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档")
	bool SaveToSlot(const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档")
	static USGAS_SaveGame* LoadFromSlot(const FString& SlotName, int32 UserIndex = 0, bool bCreateIfMissing = true);

	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档",
		meta = (WorldContext = "WorldContextObject"))
	static bool SaveWorldSimGASToSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档",
		meta = (WorldContext = "WorldContextObject"))
	static int32 LoadWorldSimGASFromSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex = 0);

	/**
	 * 迁移辅助工具 (CGAS-P2-26)：将旧版 USGAS_SaveGame（位图格式）一次性转换为新版统一 UCGAS_SaveGame（纯 Tag 名列表格式）。
	 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|存档")
	static UCGAS_SaveGame* ConvertToCGASSaveGame(const USGAS_SaveGame* LegacySave, const USGAS_StatRegistry* StatRegistry = nullptr, const USGAS_TagRegistry* TagRegistry = nullptr);

private:
	int32 FindEntryIndex(const FName& SimNPCIdentifier) const;
	static UWorld* ResolveWorld(const UObject* WorldContextObject);
};
