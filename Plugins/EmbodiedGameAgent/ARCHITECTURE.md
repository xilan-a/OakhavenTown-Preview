# EmbodiedGameAgent (`EGA`) — Architecture & Developer Navigation Guide

## 1. 4-Module Strip-Out Architecture Overview

`EmbodiedGameAgent` (`EGA`) is structured as a strict 4-module Unreal Engine 5.9 plugin implementing the **Tri-Speed Embodied Emergent NPC AI Architecture** (`Master TDD v3.0`, Phases 1–7 complete) with **100% server-authoritative multiplayer safety** and **zero hard dependencies** on sibling gameplay plugins (`NormalInventory`, `SimpleDialogue_Quest`, `ExampleInteraction`, `UDSController`, `CoreGAS`, `GASP`).

| Architecture Part | Module / Artifact | Type & Loading Phase | Purpose & Strip-Out Contract |
|---|---|---|---|
| **Module A** | **`EmbodiedGameAgent`** | `Runtime` (`PreDefault`) | **Single Production Runtime Module.** Houses the dual-core `Settings/` hub, Hexagonal `Ports/`, native `GameplayTags` & output/memory contracts (`Types/`), Character Card / Lorebook / Skill `Data/` assets, deterministic `Solvers/` (`SchemaCompiler`, `InputSanitizer`, `StreamingFieldParser`, `MemoryRetentionSolver`, `PromptAssembler`, `TelemetryLogger`, `SovereigntyGateSolver`, `EmbodimentSolver`, `HardwareGuardSolver`), local inference `Modules/` (`UEGA_System1LayaModule`, `UEGA_LocalDualLoRABackendModule`), `SQLiteCore` WAL `SaveGame/` session store & `USaveGame` snapshot container, `Subsystems/` (`UEGA_MemorySubsystem`, `UEGA_InferencePoolSubsystem`, `UEGA_HarnessWorldSubsystem`, `UEGA_MCPBridgeSubsystem`), multiplayer & sensory `Components/` (`UEGA_AgentComponent`, `UEGA_PlayerDialogueComponent`, `UEGA_SensoryTranscriberComponent`), `AI/` StateTree/SmartObject extensions & `LOD 3` SoA Mass Crowd pool (`FEGA_LOD3CrowdPool`), and strict `BindWidget` `UI/`. Zero sibling gameplay plugin dependencies (`HTTP`, `RHI`, and `SQLiteCore` linked privately). |
| **Part B (Host Bridge)** | **`Source/CookerBridge/Public/EmbodiedGameAgent/`** + **[Docs/EGA_BRIDGE_GUIDE.md](Docs/EGA_BRIDGE_GUIDE.md)** | Host Game Module + Integration Guide *(No plugin Bridge module)* | **Hexagonal Port Host Wiring.** Per the Unified Plugin Refactor Law, `EmbodiedGameAgent` defines **no** internal `Bridge` C++ module. Concrete host adapters (`UCB_EGAInventoryPortAdapter`, `UCB_EGAQuestGuardPortAdapter`, `UCB_EGATimeWeatherPortAdapter`, `UCB_EGAAppearancePortAdapter`, `UCB_EmbodiedAgentBridgeWiring`) live exclusively in `Source/CookerBridge/` behind `FCB_FeatureConfig::bEnableBridge_EmbodiedGameAgent` and `FCB_PluginPresetBundle::EmbodiedAgentPreset`. |
| **Module C** | **`EmbodiedGameAgentTests`** | `Runtime` (`Default`, `TargetAllowList: ["Editor"]`) | **Strip-Out Automated Test & Stubs Module.** Links `EmbodiedGameAgent` and `EmbodiedGameAgentLevel` (with `HTTP`, `Sockets`, and `Networking` linked privately for local ephemeral loopback HTTP/1.1 testing); contains `FEGA_ScopedSettingsOverrideGuard`, mock Hexagonal Port `UObject` stubs + `UEGA_MockSSEStreamingBackend` (`Stubs/`), and all 10 headless `Automation RunTests EmbodiedGameAgent` test suites (`48` plugin tests in `Private/Tests/`, `49` total including `CookerBridge`). Stripped automatically from non-Editor cooked builds. |
| **Module D** | **`EmbodiedGameAgentEditor`** | `Editor` (`PostEngineInit`) | **Editor Asset Definitions, Showcase Asset Library & Commandlet.** Registers `UAssetDefinitionDefault` entries (`Workbench/EGA_AssetDefinitions.h`) for `UEGA_ConfigDataAsset`, `UEGA_CharacterCardDataAsset`, `UEGA_LorebookDataAsset`, and `UEGA_SkillDataAsset`, and houses `UEGA_ProvingGroundsAssetLibrary` + `UEGA_BuildProvingGroundsCommandlet` (`Library/EGA_ProvingGroundsAssetLibrary.h`, `-run=EmbodiedGameAgentEditor.EGA_BuildProvingGrounds`) materializing all 10 `DA_EGA_*` `.uasset` packages and `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds.umap`. |
| **Module E** | **`EmbodiedGameAgentLevel`** | `Runtime` (`Default`, `TargetAllowList: ["Editor"]`) | **Strip-Out 5-Zone Proving Grounds & Playable Showcase Module.** Houses procedural 5-zone hall & interactive pedestals (`Actors/EGA_ProvingGroundsBuilder.h`, `Actors/EGA_TavernSandboxActors.h`), playable showcase framework & live Triple-Backend switcher (`Framework/EGA_ProvingGroundsGameMode.h`, `EGA_ProvingGroundsPlayerController.h`, `EGA_ProvingGroundsCharacter.h`, `EGA_SandboxArenaManager.h`), pure C++ Slate Brain X-Ray HUD (`UI/SEGA_BrainInspectorOverlay.h`, `UI/EGA_LevelDebugHUD.h`), and CJK/material utilities (`Utils/EGA_LevelVisualUtils.h`) powering `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds` and `/Game/ThirdPerson/Lvl_ThirdPerson` (never `L_Lobby`). Stripped from production shipping builds. |

### Module Dependency DAG

```mermaid
flowchart TD
    HostBridge["CookerBridge (Host Hexagonal Port Adapters)"]
    EGA["Module A: EmbodiedGameAgent (Runtime - PreDefault)"]
    EGATests["Module C: EmbodiedGameAgentTests (Editor-Target Runtime)"]
    EGAEditor["Module D: EmbodiedGameAgentEditor (Editor - PostEngineInit)"]
    EGALevel["Module E: EmbodiedGameAgentLevel (Editor-Target Runtime)"]

    HostBridge --> EGA
    EGATests --> EGA
    EGATests --> EGALevel
    EGAEditor --> EGA
    EGAEditor --> EGALevel
    EGALevel --> EGA
```

---

## 2. Closed-Set Folder Whitelist & Zero-Empty-Folders Law

Every module in `EmbodiedGameAgent` enforces a strict **Closed-Set Folder Whitelist** under `Public/` and `Private/`, governed by two non-negotiable rules:
1. **Zero Empty Folders**: A subdirectory is created on disk **only** in the phase when concrete `.h`/`.cpp` files are placed inside it.
2. **1:1 `Public/` & `Private/` Mirroring**: Every public subdirectory has a matching private subdirectory (`Private/Tests/` is the sole exception, existing only under `Private/`).

### 2.1 Module A (`Source/EmbodiedGameAgent`) Closed-Set Whitelist

| Subdirectory | Status | Responsibility | Key Classes & Headers |
|---|---|---|---|
| **`Settings/`** | Active (Phase 1) | Dual-Core Global Configuration Hub (`UDeveloperSettings` + `UPrimaryDataAsset` + 7-domain Zero-Fake-Switch toggles) | `EGA_ConfigDataAsset.h` (`UEGA_ConfigDataAsset`, `FEGA_FeatureConfig`), `EGA_DeveloperSettings.h` (`UEGA_DeveloperSettings`) |
| **`Ports/`** | Active (Phase 1) | Hexagonal cross-plugin decoupling `UInterface` contracts | `EGA_CorePorts.h` (`IEGA_InventoryPort`, `IEGA_QuestGuardPort`, `IEGA_TimeWeatherPort`, `IEGA_AppearancePort`, `IEGA_LLMBackendPort`, `IEGA_TTSPort`, `IEGA_LipSyncPort`) |
| **`Types/`** | Active (Phase 1–5) | Native `GameplayTags`, enums, symbolic perception atoms, locked field-order output contracts, and SQLite row/snapshot structs | `EGA_Tags.h`, `EGA_CoreTypes.h` (`EEGA_HardwareTier`, `EEGA_CognitiveLOD`, `FEGA_PhysicalEventAtom`), `EGA_OutputContracts.h` (`FEGA_ActorStreamOutput`, `FEGA_MemoryConsolidationOutput`, `FEGA_DirectorBatchOutput`, `FEGA_DirectorBystanderReaction`), `EGA_MemoryTypes.h` (`FEGA_EpisodicMemorySlot`, `FEGA_NPCSubjectRelationRow`, `FEGA_PendingInboxEntry`, `FEGA_RegionEpithetRow`, `FEGA_SaveGameMemoryBlob`) |
| **`Data/`** | Active (Phase 1) | Designer-authored `UPrimaryDataAsset` definitions (distinct from global `Settings/`) | `EGA_CharacterCardDataAsset.h`, `EGA_LorebookDataAsset.h`, `EGA_SkillDataAsset.h` |
| **`Solvers/`** | Active (Phase 1–7) | Stateless, deterministic pure C++ engines (100% unit-testable without a `UWorld`) | `EGA_SchemaCompiler.h` (`UScriptStruct` -> JSON Schema & `.gbnf`), `EGA_InputSanitizer.h` (entropy/length/repetition/sandwich gate), `EGA_StreamingFieldParser.h` (byte-safe UTF-8 `<think>` stripper & early-embodiment splitter), `EGA_MemoryRetentionSolver.h` (8-slot retention, `>=90` trauma lock, epistemic anti-gaslighting, zero-LLM gossip & sovereign consolidation), `EGA_PromptAssembler.h` (8-slot Prefix-Cached SillyTavern Harness assembler, `<=8` MCP tool hard cap & Context Isolation Wall), `EGA_TelemetryLogger.h` (thread-safe `.jsonl` trajectory recorder & in-place quality re-labeler), `EGA_SovereigntyGateSolver.h` (C++ Triple Sovereignty Gate & non-slicing `FInstancedStruct` payloads), `EGA_EmbodimentSolver.h` (4-track facial micro-leak, eye gaze IK/saccades, PCM visemes + TTS/LipSync dispatch & `spine_01` `Chooser` gesture), `EGA_HardwareGuardSolver.h` (`-nullrhi`-safe `QueryLiveVRAMSnapshot`, `1536MB` rendering VRAM safety cushion `Tier2 -> Tier1 -> Tier0` downgrade & core `0..2` worker thread CPU affinity isolation) |
| **`Modules/`** | Active (Phase 7 & Showcase) | Instanced local System 1 (`Laya` / ONNX), System 2 (`0ms` pointer-swapped Dual-LoRA `.gguf`), sanctioned `agy.exe` CLI subscription backend, & context-aware offline Scenario Simulator | `EGA_LocalInferenceModules.h` (`UEGA_System1LayaModule`, `UEGA_LocalDualLoRABackendModule`, `EEGA_ActiveLoRASlot`, `FEGA_LoRASlotDescriptor`), `EGA_AgyCliBackendModule.h` (`UEGA_AgyCliBackendModule`), `EGA_ScenarioSimBackendModule.h` (`UEGA_ScenarioSimBackendModule`, `EEGA_SimulatedScenarioBranch`) |
| **`SaveGame/`** | Active (Phase 2) | `SQLiteCore` WAL session working DB isolation, parameterized 5-table CRUD, & `USaveGame` binary snapshot rollback | `EGA_MemorySessionStore.h` (`FEGA_MemorySessionStore`), `EGA_MemorySaveGame.h` (`UEGA_MemorySaveGame`) |
| **`Subsystems/`** | Active (Phase 2–5) | Server-authoritative `UGameInstanceSubsystem` & `UWorldSubsystem` lifecycle hubs | `EGA_MemorySubsystem.h` (`UEGA_MemorySubsystem`), `EGA_InferencePoolSubsystem.h` (`UEGA_InferencePoolSubsystem` global fair KV-slot scheduler & byte-safe OpenAI SSE client), `EGA_HarnessWorldSubsystem.h` (`UEGA_HarnessWorldSubsystem` server-authoritative dialogue turn orchestrator, 5-Level Cognitive LOD scheduler, `LOD 1` Director Batch, `LOD 2` proximity gossip, lazy consolidation & capped async sleep rumination), `EGA_MCPBridgeSubsystem.h` (`UEGA_MCPBridgeSubsystem` in-process zero-copy MCP resource reader & authoritative tool router) |
| **`Components/`** | Active (Phase 4–5) | Server-authoritative NPC, Player dialogue & symbolic sensory components (`SetIsReplicatedByDefault(true)` where replicated) | `EGA_AgentComponent.h` (`UEGA_AgentComponent`, `FEGA_ReplicatedEmbodimentState`), `EGA_PlayerDialogueComponent.h` (`UEGA_PlayerDialogueComponent`, `COND_OwnerOnly` `FEGA_PrivateDialogueSessionState`), `EGA_SensoryTranscriberComponent.h` (`UEGA_SensoryTranscriberComponent`, anti-omniscience disguise signature transcription, witness vs. corpse provenance & courtroom evidence inspection) |
| **`AI/`** | Active (Phase 4 & 7) | `SmartObject` progressive skill slot metadata, bidirectional `StateTree` tasks/conditions & `LOD 3` SoA Mass Crowd pool | `EGA_SmartObjectSkillData.h` (`FEGA_SmartObjectSkillDefinitionData`), `EGA_StateTreeTasks.h` (`FEGA_StateTreeTask_ExecuteMCPIntent`, `FEGA_StateTreeTask_ReportActionFailure`, `FEGA_StateTreeCondition_IsSubjectIgnored`), `EGA_MassCrowdRepresentation.h` (`FEGA_CrowdAgentRecord`, `FEGA_LOD3CrowdPool`) |
| **`Camera/`** | On-Demand | Dialogue framing, gaze focus camera modifiers, and viewport feedback *(created strictly when populated; zero empty directories)* | Reserved in Closed-Set Whitelist (`Camera/`) |
| **`UI/`** | Active (Phase 4) | Strict `UPROPERTY(meta=(BindWidget))` runtime dialogue & speech widgets | `EGA_DialogueWidget.h` (`UEGA_DialogueWidget`) |

### 2.2 Supporting Modules (`Tests` / `Editor` / `Level`) & Host `CookerBridge`

- **`Source/EmbodiedGameAgentTests`**:
  - `Stubs/`: `EGA_PortStubs.h` (`FEGA_ScopedSettingsOverrideGuard`, mock Hexagonal Port `UObject` implementations + `UEGA_StubInventoryPort` / `UEGA_StubQuestGuardPort` aliases, and `UEGA_MockSSEStreamingBackend`)
  - `Private/Tests/` (`48` tests across `10` files): `EGA_SettingsAndDataTests.cpp`, `EGA_SolversAndContractsTests.cpp`, `EGA_MemoryAndGossipTests.cpp`, `EGA_HarnessAndInferenceTests.cpp`, `EGA_MCPSovereigntyAndStateTreeTests.cpp`, `EGA_EmbodimentLODAndMurderMysteryTests.cpp`, `EGA_Phase6And7IntegrationTests.cpp`, `EGA_RealHttpThreadingAndAuditFixesTests.cpp`, `EGA_ProvingGroundsShowcaseTests.cpp`, `EGA_SelfCheckDeepTests.cpp`
- **`Source/EmbodiedGameAgentEditor`**:
  - `Library/`: `EGA_ProvingGroundsAssetLibrary.h` (`UEGA_ProvingGroundsAssetLibrary`, `UEGA_BuildProvingGroundsCommandlet` via `-run=EmbodiedGameAgentEditor.EGA_BuildProvingGrounds`)
  - `Workbench/`: `EGA_AssetDefinitions.h` (`UAssetDefinitionDefault` subclasses)
- **`Source/EmbodiedGameAgentLevel`**:
  - `Actors/`: `EGA_TavernSandboxActors.h` (`AEGA_TavernNPCCharacter`, `AEGA_SandboxSmartObjectStation`, `AEGA_SandboxLockableCellarDoor`, `AEGA_InteractivePedestalActor`), `EGA_ProvingGroundsBuilder.h` (`AEGA_ProvingGroundsBuilder`, `AEGA_ExhibitionZoneBillboard`)
  - `Framework/`: `EGA_SandboxArenaManager.h` (`AEGA_SandboxArenaManager`, `UEGA_ShowcaseWorldPortProvider`, `EEGA_ShowcaseBackendMode`), `EGA_ProvingGroundsGameMode.h`, `EGA_ProvingGroundsPlayerController.h`, `EGA_ProvingGroundsCharacter.h`
  - `UI/`: `EGA_LevelDebugHUD.h` (`AEGA_LevelDebugHUD`), `SEGA_BrainInspectorOverlay.h` (`SEGA_BrainInspectorOverlay`)
  - `Utils/`: `EGA_LevelVisualUtils.h` (`FEGA_LevelVisualUtils`)
- **`Plugins/EmbodiedGameAgent/Content/` & Playtest Guide**:
  - Materialized showcase map `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds` + `Settings/DA_EGA_DefaultConfig`, 5 `Data/Cards/DA_EGA_Card_*`, `Data/Lorebooks/DA_EGA_Lore_OakhavenTavern`, and 3 `Data/Skills/DA_EGA_Skill_*` — step-by-step PIE walkthrough in **[Docs/PROVING_GROUNDS_PLAYTEST_GUIDE.md](Docs/PROVING_GROUNDS_PLAYTEST_GUIDE.md)**
- **`Source/CookerBridge` (Host Project Hexagonal Port Adapters)**:
  - `Public/EmbodiedGameAgent/CB_EmbodiedAgentAdapters.h` & `Private/EmbodiedGameAgent/CB_EmbodiedAgentAdapters.cpp` (`UCB_EGAInventoryPortAdapter`, `UCB_EGAQuestGuardPortAdapter`, `UCB_EGATimeWeatherPortAdapter`, `UCB_EGAAppearancePortAdapter`, `UCB_EmbodiedAgentBridgeWiring`)
  - `Private/Tests/CB_EmbodiedGameAgentBridgeTests.cpp` (`CookerBridge.EmbodiedGameAgent.HostPortAdaptersAndPresetWiring`)

---

## 3. Phase 2 Working Memory, Epistemic Sovereignty & Zero-Compute Gossip

Phase 2 implements the **Zero-Vector-DB Symbolic Relational Working Memory Engine** (`Master TDD v3.0` §6.1–§6.5, §8.2, §9.2–§9.3) backed by Unreal Engine 5.9's native `SQLiteCore` module (linked privately so `FSQLiteDatabase` never leaks into public headers).

### 3.1 Five Normalized SQLite Tables (`FEGA_MemorySessionStore`)

All SQLite sessions open with `PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;` and execute 100% parameterized `FSQLitePreparedStatement` bindings (zero raw SQL string interpolation). GameplayTags serialize safely via `FEGA_MemoryTagSerializer` (`FromExportString` round-trip, never polluting `UGameplayTagsManager` with unregistered strings):

| SQLite Table | Primary Key & Constraints | C++ Row Struct | Architectural Purpose |
|---|---|---|---|
| **`NPC_Cognitive_Profile`** | `PRIMARY KEY (NPC_ID)` | `FEGA_NPCCognitiveProfileRow` | Tracks overnight autonomous goal (`Tomorrow_Goal_Tag` under `EGA.Goal.*`), `Needs_Consolidation` dirty bit, and `Last_Consolidated_Day`. |
| **`NPC_Subject_Relations`** | `PRIMARY KEY (NPC_ID, Subject_Key)` | `FEGA_NPCSubjectRelationRow` | **Multiplayer per-subject isolation**: `<=80`-char qualitative `Impression_80`, System 0 reflex cache (`Fear`, `Respect`, `Disgust` in `[0..100]`), `Consecutive_Repeats`, and `Ignore_Until_Sec` anti-spam cooldown. |
| **`NPC_Episodic_Memory`** | `PRIMARY KEY (NPC_ID, Slot_Index)` with `CHECK(Slot_Index >= 0 AND Slot_Index < 8)` | `FEGA_EpisodicMemorySlot` | Bounded **8-slot episodic table** per NPC storing `Event_ID`, `Subject_Key`, `Summary`, Ebbinghaus `Initial_Importance` / `Current_Retention`, `Permanent_Locked` (`>=90.0`), epistemic `Source_Type` & `Source_Weight`, and `Verb_Tag` / `Location_Tag` / `Appearance_Tags`. |
| **`NPC_Pending_Inbox`** | `Inbox_ID INTEGER PRIMARY KEY AUTOINCREMENT` | `FEGA_PendingInboxEntry` | Zero-compute background staging queue for conflicting rumors (`Conflicts_Existing = 1`), deferring LLM arbitration until lazy consolidation. |
| **`Region_Epithets`** | `PRIMARY KEY (Region_Tag, Subject_Key)` | `FEGA_RegionEpithetRow` | Regional emergent nicknames (`Epithet_Title`), `Reputation_Score`, and observable `EGA.Appearance.*` disguise signature tags. |

### 3.2 WAL Session Snapshot & Anti-Save-Scum Timeline Rollback (`TDD §6.5`)

To prevent save-scumming ("Timeline T2 rampage bleeding back into a reloaded Timeline T1 save"), `UEGA_MemorySubsystem` and `FEGA_MemorySessionStore` strictly isolate live working memory from saved slots:
1. **Isolated Session Working DB**: `StartIsolatedSession` / `InitializeSessionFromTemplateFile` copies any read-only template database into an isolated `Session_Working_Memory.db` under `Saved/EGA/Sessions/` so runtime mutations never touch authored templates or saved slot files.
2. **Seamless Checkpoint Capture (`CaptureToSaveGame` / `ExportSnapshotToBlob`)**: Acquires a write lock on `DatabaseLock`, executes `PRAGMA wal_checkpoint(TRUNCATE);` to flush all WAL frames into the main database image, reads clean SQLite bytes into `UEGA_MemorySaveGame::SessionMemoryBlob` (`FEGA_SaveGameMemoryBlob`), seals with `FCrc::MemCrc32`, and immediately reopens the live session without interrupting gameplay.
3. **Sidecar-Purging Atomic Restore (`RestoreFromSaveGame` / `RestoreSnapshotBlob`)**: Verifies `IsValidSnapshot()` (CRC32 + `SQLite format 3` magic header), closes the active handle, deletes stale `-wal`, `-shm`, and `-journal` sidecars via `IFileManager`, atomically writes the T1 binary snapshot, reopens WAL mode, and runs `PerformQuickIntegrityCheck()` — guaranteeing 100% erasure of post-save T2 timeline mutations.

### 3.3 Retention, Epistemic Anti-Gaslighting & Zero-Compute Gossip (`FEGA_MemoryRetentionSolver`)

- **8-Slot Cap & `>=90` Permanent Trauma Lock**: Each NPC holds at most `MaxEpisodicSlotsPerNPC` (`8`) episodic slots. Daily progression (`AdvanceDayAndDecayMemories`) subtracts `DailyDecayRate * DaysElapsed` from unlocked slots and purges entries dropping below `RetentionPurgeThreshold` (`15.0`), whereas trauma/milestone slots (`bPermanentLocked || InitialImportance >= 90.0f`) suffer `0.0f` decay and can **never** be evicted.
- **Epistemic Provenance Hierarchy & Sovereignty (`1.0 > 0.85 > 0.75 > 0.5 > 0.2`)**:
  - `CorpseOrSceneDiscovered (0.85f)` automatically strips unseen `SubjectKey` / `SubjectAppearanceTags` so guards discovering a body never omnisciently know the killer.
  - `UnverifiedPlayerClaim (0.2f)` contradicting a `FirstHandWitnessed (1.0f)` slot returns `EEGA_EpistemicVerdict::LieDetected_RejectOverwrite`.
  - Even if background consolidation (`ApplyLazyConsolidation`) emits a hallucinated `EEGA_MemoryOperation::Overwrite` targeting a locked `1.0f` witness slot from a lower-credibility claim, C++ Engine Sovereignty hard-blocks the overwrite (`bSovereigntyBlockedOverwrite = true`).
- **Zero-Compute Encounter Gossip (`PropagateEncounterGossip`)**: When two NPCs meet in the background, memories with `CurrentRetentionScore >= GossipMinImportance` (`60.0f`) transfer deterministically in C++ as attenuated `SecondHandGossip (0.5f)` (`InitialImportance * 0.8f`, unlocked) with **zero LLM calls**; if the receiver already holds the same `EventId` with a conflicting culprit or summary, the rumor routes into `NPC_Pending_Inbox` (`bConflictsWithExistingMemory = true`) and sets `NPC_Cognitive_Profile.bNeedsConsolidation = true`.

---

## 4. Phase 3: 8-Slot Prefix-Cached Harness, Fair KV-Slot SSE Pool & `.jsonl` Telemetry

Phase 3 implements the **SillyTavern-Grade 8-Slot Prefix-Cached Harness Engine**, **Global Fair KV-Slot SSE Inference Pool**, **Server-Authoritative Dialogue Turn Orchestrator**, and **Distillation Trajectory `.jsonl` Logger** (`Master TDD v3.0` §4.1–§4.4, §5.1–§5.4, §8.1–§8.3).

### 4.1 8-Slot Prefix-Cached Harness & Context Isolation Wall (`FEGA_PromptAssembler`)

Every real-time NPC turn splits strictly into an immutable **Static Cache Prefix** (`Slots 1–3`, mapped to `SystemPrompt`) and a per-turn **Dynamic Turn Suffix** (`Slots 4–8`, mapped to `UserPrompt`):

| Slot | Partition | Contents & Determinism Contract |
|---|---|---|
| **Slot 1** | `StaticCachePrefix` | **Global Persona & Immutable World Rules**: Embodied roleplay rules, epistemic discipline, and Sandwich anti-jailbreak boundary instructions. |
| **Slot 2** | `StaticCachePrefix` | **Character Card & Conditional Overrides**: `UEGA_CharacterCardDataAsset` (`CorePersona`, `SpeechStyleExamples`, and priority-sorted `PersonaOverrideRules` matching `ActiveNPCStateTags`). |
| **Slot 3** | `StaticCachePrefix` | **Blue-Light Static Regional Lorebook**: Always-active `UEGA_LorebookDataAsset` entries matching `CurrentLocationTag` and passing `KnowledgePermissionTags.HasAll(Entry.RequiredKnowledgeTags)`. **100% byte-identical across consecutive turns** so vLLM / SGLang / llama.cpp reuse prefilled KV blocks (`<50ms` prefill). |
| **Slot 4** | `DynamicTurnSuffix` | **Green-Light Keyword Lorebook**: Dynamically triggered regional entries matching recent dialogue keywords, gated by the exact same `RequiredKnowledgeTags` anti-spoiler permission mask. |
| **Slot 5** | `DynamicTurnSuffix` | **Perceived Surroundings & Episodic Working Memory**: Time/weather snapshot, `EGA.Appearance.*` disguise tags, held physical evidence, `<=80`-char `Impression_80`, and top SQLite episodic slots stamped with localized epistemic badges (`[亲眼目击 1.0]`, `[发现现场 0.85]`, `[道听途说 0.5]`, `[玩家自称 0.2]`). |
| **Slot 6** | `DynamicTurnSuffix` | **Mounted Skill SOPs & Hard-Capped MCP Tools**: Active `UEGA_SkillDataAsset` SOP instructions and deduplicated `FEGA_MCPToolSignature` schemas strictly capped at `min(Config.MaxActiveMCPTools, 8)` (`HardMaxActiveMCPTools = 8`). |
| **Slot 7** | `DynamicTurnSuffix` | **FIFO Sliding Context & Context Isolation Wall**: Strictly the last `MaxSlidingContextTurns` (default `4`) turns of **publicly audible `VisibleSpeech` only** — strips `<think>...</think>` reasoning traces and private `[Subtext:...]` monologues so hidden thoughts never leak across turns. |
| **Slot 8** | `DynamicTurnSuffix` | **`@Depth 0` Imperatives & Output Contract**: One-shot physical action-failure alerts (`[@Depth 0 ActionFailure]` -> `[ActionFailed: <Action>, Reason: <Reason>]`), repetition escalation directives, `[NPC_Boundary_Start] ... [NPC_Boundary_End]` sandwiched player speech, and the locked 6-field `FEGA_ActorStreamOutput` JSON contract (`Speech` strictly last). |

### 4.2 Global Fair KV-Slot Scheduler & Byte-Safe Raw SSE Client (`UEGA_InferencePoolSubsystem`)

- **Bounded KV Slots & Multiplayer Round-Robin Fairness**: Caps concurrent requests to `MaxConcurrentKVSlots` (`[1..8]`). Waiting requests sort by `(Priority, SubjectFairnessRank, EnqueueSequence)` so one player spamming turns never starves other connected players.
- **Multi-Byte UTF-8 Safe Raw SSE Accumulator (`ProcessRawSSEChunk`)**: Buffers incomplete SSE lines across TCP packet boundaries and unescapes `choices[0].delta.content` directly into raw UTF-8 bytes without premature wide-char conversion, preventing `U+FFFD` corruption even when 3-byte Chinese UTF-8 codepoints split `1 + 2` bytes across frames.
- **Early Embodiment & Sentence Streaming**: Fires `OnEarlyFieldReady` and `OnPreSpeechEmbodimentReady` **before** `Speech` finishes generating, and emits punctuation-delimited speech chunks via `OnSpeechSentenceChunk`.
- **Zero Plaintext Credentials**: Cloud/BYOK API keys resolve exclusively at request time from OS environment variable `FPlatformMisc::GetEnvironmentVariable(*ApiKeyEnvVarName)` (default `"EGA_LLM_API_KEY"`).

---

## 5. Phase 4: C++ Sovereignty Gate, Zero-Copy MCP Router, SmartObjects, StateTree Loop & Multiplayer Replication

1. **C++ Triple Sovereignty Gate (`FEGA_SovereigntyGateSolver`)**: Arbitrates every untrusted `FEGA_MCPToolCallPayload` through Mounted Tool Whitelist (`<= 8`), Main-Quest Item Protection (`IEGA_QuestGuardPort`), Anti-Hallucination Stock & Gift Cap (`IEGA_InventoryPort`), and Anti-Exploit Price Floor Clamp (`MinTradePriceFloorRatio = 0.80f`), constructing non-slicing `FInstancedStruct` payloads (`TInstancedStruct<FEGA_IntentPayloadBase>::Make<TDerived>(...)`).
2. **In-Process Zero-Copy MCP Bridge (`UEGA_MCPBridgeSubsystem`)**: Pure C++ `UWorldSubsystem` sampling `ReadNPCResourceSnapshot` in-memory and routing rejected tool calls back into `UEGA_HarnessWorldSubsystem::ReportNPCActionFailure` (`@Depth 0`).
3. **Progressive `SmartObject` Skills & Bidirectional `StateTree` Tasks (`AI/`)**: `FEGA_SmartObjectSkillDefinitionData` hot-mounts station SOPs/tools (`<= 8`) while an NPC occupies a station; `FEGA_StateTreeTask_ExecuteMCPIntent` and `FEGA_StateTreeTask_ReportActionFailure` close the physical-world failure loop back into `@Depth 0`.

---

## 6. Phase 5: 4-Track MetaHuman Embodiment, Anti-Omniscience Symbolic Perception, 5-Level Cognitive LOD & Sleep Rumination

1. **4-Track Decoupled Embodiment (`FEGA_EmbodimentSolver`)**:
   - Track 1: Streaming sentence TTS & PCM RMS/ZCR viseme curve synthesis (`IEGA_TTSPort` + `IEGA_LipSyncPort`).
   - Track 2: `0.35s` subconscious upper-face micro-expression leak (`GuiltTwitch`, `Contempt`, `Panic`) crossfading into socially masked `EEGA_FaceEmotion`.
   - Track 3: Eye gaze IK with `FearScore >= 60` / active-lie downward/lateral gaze aversion, micro-saccades, and elevated blink rate.
   - Track 4: `Chooser`-compatible `spine_01` upper-body gesture descriptor preserving GASP lower-body Motion Matching.
2. **Anti-Omniscience Symbolic Perception (`UEGA_SensoryTranscriberComponent`)**: Synthesizes deterministic disguise keys (`Disguised_MaskHood_RedCloak`) without leaking concealed `TruePlayerNetId`, separates eyewitness (`1.0f`) vs. aftermath corpse discovery (`0.85f`, `SubjectKey = NAME_None`), and inspects courtroom physical evidence (`1.0f` vs. `0.2f`).
3. **5-Level Cognitive LOD & Capped Sleep Rumination (`UEGA_HarnessWorldSubsystem`)**: Assigns `LOD0_HeroFocus` (`<=5m` / active dialogue), `LOD1_DirectorBystander` (`<=15m`, single-call batch for up to 4 bystanders), `LOD2_SymbolicBackground` (`<=60m`, 0-LLM gossip), `LOD3_MassCrowd` (`>60m`), and `LOD_SleepRumination` (`<= MaxSleepRuminationNPCs = 3` non-blocking background consolidations).

---

## 7. Phase 6: Host `CookerBridge` Hexagonal Adapters & `EmbodiedGameAgentLevel` Tavern Sandbox

Phase 6 wires `EmbodiedGameAgent` into the host `Cooker` project without introducing a single sibling plugin dependency into `EmbodiedGameAgent.Build.cs`:

### 7.1 `CookerBridge` Host Hexagonal Port Adapters (`Source/CookerBridge/Public/EmbodiedGameAgent/CB_EmbodiedAgentAdapters.h`)

- **`UCB_EGAInventoryPortAdapter` (`IEGA_InventoryPort`)**: Bridges `NormalInventory` (`UNI_InventoryBaseComponent`, `UNI_InventoryStatics::ResolveAutoResolveTargetFor`, `UNI_ItemRegistrySubsystem` item pricing, `TransferItemsByTag`, and `UCB_EquipmentBridgeComponent` / hotbar courtroom physical evidence inspection).
- **`UCB_EGAQuestGuardPortAdapter` (`IEGA_QuestGuardPort`)**: Protects `GameItems::Quest::Relic` and active `SimpleDialogue_Quest` main-quest objective items against LLM transfer/destruction, and routes `TriggerFallbackStaticDialogue` to `USDQ_DialogueComponent` when `EmbodiedGameAgent` is disabled or in `Tier0_PureStateTree`.
- **`UCB_EGATimeWeatherPortAdapter` (`IEGA_TimeWeatherPort`)**: Reads authoritative calendar day, `[0..24)` clock hour, weather preset summary, and nighttime flag from `UDSController` (`UUDSC_ControlSubsystem` / `UUDSC_TimeWeatherComponent`).
- **`UCB_EGAAppearancePortAdapter` (`IEGA_AppearancePort`)**: Extracts observable `EGA.Appearance.*` and `EGA.State.Disguised` tags from `IGameplayTagAssetInterface`, `CoreGAS` `UAbilitySystemComponent`, `UCB_EquipmentBridgeComponent`, and explicit disguise overlays.
- **Central Bridge Wiring & Preset Cascade (`UCB_EmbodiedAgentBridgeWiring`)**: Automatically invoked by `UCB_BridgeWorldSubsystem::OnWorldBeginPlay` / `Deinitialize`, gated by `FCB_FeatureConfig::bEnableBridge_EmbodiedGameAgent`, with `FCB_PluginPresetBundle::EmbodiedAgentPreset` (`UEGA_ConfigDataAsset`) cascaded via `UCB_GlobalSettingsSubsystem`.

### 7.2 `EmbodiedGameAgentLevel` Tavern & 4-NPC Murder-Mystery Sandbox (`Source/EmbodiedGameAgentLevel/`)

- **`AEGA_TavernNPCCharacter` (`ACharacter`)**: Pre-wired server-authoritative character creating `UEGA_AgentComponent` and `UEGA_SensoryTranscriberComponent` via `CreateDefaultSubobject` in constructor.
- **`AEGA_SandboxSmartObjectStation` (`AActor`)**: Server-authoritative tavern bar / anvil SmartObject station hot-mounting `StationSkills` (`ServeDrink` + `Fetch_Ale`) and `StationLocationTag` (`EGA.Location.Tavern`) onto occupying NPCs.
- **`AEGA_SandboxLockableCellarDoor` (`AActor`)**: Replicated (`bIsCellarLocked = true`, `DOREPLIFETIME`) cellar door that rejects traversal on Server when locked and calls `UEGA_AgentComponent::ReportActionFailure("Fetch_Ale", "Cellar_Door_Locked")` to ground physical failure into `@Depth 0`.
- **`AEGA_SandboxArenaManager` (`AActor`)**: Orchestrates the complete Tavern station + locked cellar door + 4-NPC Murder-Mystery rig strictly targeting `/Game/ThirdPerson/Lvl_ThirdPerson` (never `/Game/0_Cooker/Maps/L_Lobby`).

---

## 8. Phase 7: Hardware Guard (`1.5GB` VRAM Cushion & Thread Affinity), Dual-LoRA Local Inference & `LOD 3` Mass Crowd

Phase 7 delivers production hardware frame-pacing protection, local System 1 / System 2 inference modules, and off-screen `LOD 3` SoA crowd scaling (`Master TDD v3.0` §1.2, §2.1–§2.2, §8.1, §10.1–§10.3):

1. **VRAM `1536MB` Safety Cushion & Core `0..2` Thread Isolation (`FEGA_HardwareGuardSolver`)**:
   - `QueryLiveVRAMSnapshot()` safely guards `GDynamicRHI != nullptr` (returning `bRHIStatsValid = false` cleanly under `-nullrhi` automation runs) before querying UE 5.9 `RHIGetTextureMemoryStats` & `RHIGetMemoryStats`.
   - `EvaluateSafeHardwareTier` protects UE5 Nanite/Lumen/StreamingPool by enforcing `MinVRAMHeadroomMB` (`1536MB`), smoothly downgrading `Tier2_Local8GB -> Tier1_Local4GB -> Tier0_PureStateTree` under VRAM pressure while allowing `Tier3_CloudEndpoint` to bypass local GPU limits.
   - `ComputeWorkerThreadAffinityMask` masks out logical cores `0, 1, 2` (`~0x7ULL`, reserving `GameThread`, `RenderThread`, `RHIThread`) on `> 4`-core CPUs when `bIsolateWorkerThreadAffinity == true`, and returns the full logical core mask when `false` or on `<= 4`-core CPUs.
2. **System 1 `Laya` Gate & `0ms` Pointer-Swapped Dual-LoRA Backend (`EGA_LocalInferenceModules.h`)**:
   - `UEGA_System1LayaModule`: Calibrated fast intent & prompt-injection gate intercepting English/Chinese jailbreak attempts exceeding `System1JailbreakThreshold` (`0.85f` -> `EGA_Tags::StateTreeEvent_System_IgnorePlayer`) while classifying fast trade/bartender/blacksmith/guard intents in `< 1ms`.
   - `UEGA_LocalDualLoRABackendModule` (`IEGA_LLMBackendPort`): Maintains a single frozen `.gguf` base descriptor (`BaseWeightsLoadGeneration`) and switches `LoRA_Output_Actor <-> LoRA_Input_Memory` via O(1) `0ms` pointer swap (`SwitchActiveLoRASlot`) without reloading base weights, binding cached `.gbnf` grammars compiled from `FEGA_ActorStreamOutput`, `FEGA_MemoryConsolidationOutput`, and `FEGA_DirectorBatchOutput`.
3. **Zero-Actor `LOD 3` (`> 60m`) SoA Mass Crowd (`FEGA_LOD3CrowdPool`)**:
   - `DehydrateActorToLOD3Crowd` snapshots `NPCId`, `WorldPosition`, `CurrentLocationTag`, `AuthorizedKnowledgeTags`, and SQLite `TomorrowAutonomousGoalTag` into contiguous `Records` + synchronized `PositionsSoA` / `DirectionsSoA` buffers so off-screen actors can despawn with **`0` `AActor` tick and `0` LLM overhead**.
   - `StepLOD3CrowdKinematics` advances crowd positions in a single cache-friendly O(N) loop, `StepLOD3ProximityGossip` runs 0-LLM background rumor propagation, and `HydrateActorFromLOD3Crowd` seamlessly restores identity, spatial state, knowledge permissions, and SQLite autonomous goals onto a fresh `UEGA_AgentComponent` when a player approaches `< 60m`.

---

## 9. Server-Authoritative Multiplayer Pipeline & Ten Anti-Drift Invariants

1. **100% Server-Side Cognition & Sovereignty (`HasAuthority()`)**: Every mutating entry point across `EmbodiedGameAgent`, `EmbodiedGameAgentLevel`, and `CookerBridge` blocks `NM_Client` callers; `Server_SubmitDialogueToNPC` resolves `SubjectKey` strictly on the Server.
2. **Per-Subject Relational Isolation (`NPC_Subject_Relations`)**: Impressions, `Fear/Respect/Disgust` scores, and 180s 3-strike quarantine cooldowns are isolated per `(NPC_ID, Subject_Key)`.
3. **Bandwidth-Safe Embodiment Replication (`MP-3`) & `COND_OwnerOnly` Session State**: `FEGA_ReplicatedEmbodimentState` replicates lightweight enums/sequence before speech finishes (`0` `<think>`/`Subtext` leakage), while `FEGA_PrivateDialogueSessionState` uses `COND_OwnerOnly`.
4. **Ten Anti-Drift Invariants & Pre-31B Audit Hardening Preserved**: Singleton bounded KV pool (`<= 8` slots), in-process zero-copy MCP (port `18080` debug off by default, never `8000`), zero Vector DB (`8` SQLite slots + deterministic Lorebook), single-pass Actor stream (`Speech` 6th & last, `Reliable` sentence multicast, optional `bUseStructuredOutputsJsonSchema` toggle backed by explicit Slot 1 enum/MCP literals), 95% symbolic perception (sibling `UEGA_SensoryTranscriberComponent` auto-wired into `HandleServerPlayerDialogue` with live `Disguised_*` anti-omniscience identity isolation), semantic intent boundary (`HasPendingDispatchedIntent()` StateTree consumption guard), C++ Triple Sovereignty Gate + live Gate 3 `UEGA_System1LayaModule` jailbreak shield, WAL session DB timeline rollback + `EpisodicSummary60` / `EndServerPlayerDialogue` departure consolidation + `MaxConsumedInboxRowId` concurrent rumor watermark + multi-day `DaysElapsed` sleep decay, real `FHttpModule` streaming SSE (`bStream=true`) & plain JSON (`bStream=false`) + non-200 error diagnostics + strict worker->`GameThread` marshaling, context quarantine wall, and zero plaintext API keys (`EGA_LLM_API_KEY` env var only).

---

## 10. CLI Build, Showcase Asset Commandlet & Headless Automation Test Commands

### Build Editor Target

```powershell
"<UE5_EngineRoot>/Engine/Build/BatchFiles/Build.bat" `
  CookerEditor Win64 Development `
  -Project="<ProjectRoot>/Cooker.uproject" `
  -WaitMutex -FromMsBuild
```
Expected result: `Result: Succeeded`.

### Materialize Self-Contained Proving Grounds `.umap` & `.uasset` Packages (`-run=EmbodiedGameAgentEditor.EGA_BuildProvingGrounds`)

```powershell
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
  "<ProjectRoot>/Cooker.uproject" `
  -run=EmbodiedGameAgentEditor.EGA_BuildProvingGrounds `
  -unattended -nopause -nullrhi -NoSplash -log -stdout `
  -ABSLOG="<ProjectRoot>/Saved/Logs/cmd_ega_build_proving_grounds.log"
```
Materializes `/EmbodiedGameAgent/Settings/DA_EGA_DefaultConfig`, all 5 `DA_EGA_Card_*` Character Cards, `DA_EGA_Lore_OakhavenTavern`, all 3 `DA_EGA_Skill_*` Skills, and `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds` (`.umap`). See **[Docs/PROVING_GROUNDS_PLAYTEST_GUIDE.md](Docs/PROVING_GROUNDS_PLAYTEST_GUIDE.md)** for the full 5-minute PIE walkthrough.

### Run Full `EmbodiedGameAgent` + `CookerBridge.EmbodiedGameAgent` Automation Suite (`48 + 1 = 49` Tests)

```powershell
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
  "<ProjectRoot>/Cooker.uproject" `
  -ExecCmds="Automation RunTests EmbodiedGameAgent+CookerBridge.EmbodiedGameAgent; Quit" `
  -unattended -nopause -nullrhi -NoSplash -log -stdout `
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_ega_proving_grounds_showcase.log"
```
Sub-suite prefixes (`48` plugin tests + `1` host bridge test):
- **Phase 1 (`9` tests)**: `EmbodiedGameAgent.Settings`, `EmbodiedGameAgent.Data`, `EmbodiedGameAgent.Schema`, `EmbodiedGameAgent.Sanitizer`, `EmbodiedGameAgent.StreamParser`
- **Phase 2 (`6` tests)**: `EmbodiedGameAgent.Memory`
- **Phase 3 (`6` tests)**: `EmbodiedGameAgent.Harness`, `EmbodiedGameAgent.Inference`
- **Phase 4 (`6` tests)**: `EmbodiedGameAgent.MCP`, `EmbodiedGameAgent.StateTree`, `EmbodiedGameAgent.Multiplayer`
- **Phase 5 (`5` tests)**: `EmbodiedGameAgent.Embodiment`, `EmbodiedGameAgent.Perception`, `EmbodiedGameAgent.LOD`, `EmbodiedGameAgent.MurderMystery`
- **Phase 6 & 7 (`4` plugin tests + `1` bridge test)**: `EmbodiedGameAgent.Hardware`, `EmbodiedGameAgent.LocalBackend`, `EmbodiedGameAgent.LOD3`, `EmbodiedGameAgent.LevelSandbox`, `CookerBridge.EmbodiedGameAgent`
- **Audit Remediation (`6` plugin tests)**: `EmbodiedGameAgent.RealHttp`, `EmbodiedGameAgent.Threading`, `EmbodiedGameAgent.AuditFixes`
- **Proving Grounds Showcase (`3` plugin tests)**: `EmbodiedGameAgent.Showcase` (`ProvingGroundsBuilder5ZonesAndCharacter`, `TripleBackendSwitcherAndScenarioSimulator`, `GeneratedContentAssetsAndMapValid`)
- **Playtest & Self-Audit Deep Checks (`3` plugin tests)**: `EmbodiedGameAgent.SelfCheck` (`ProvingGroundsMapLoadAndCollision`, `AgyCliStreamJsonAndFenceParser`, `DialogueOverlayAndControllerEndToEnd`)
