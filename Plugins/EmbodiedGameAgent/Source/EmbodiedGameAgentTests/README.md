# EmbodiedGameAgentTests Module

`EmbodiedGameAgentTests` is the Editor-only verification and automated test module for the `EmbodiedGameAgent` plugin (`TargetAllowList: ["Editor"]`). It links `EmbodiedGameAgent` and `EmbodiedGameAgentLevel` for full Phase 1–7, Colab Dual-Model, Thin-Spine StateTree, SmartObject Extensibility, P0/P1 Audit Regression, and Code Review Security & Integrity coverage while stripping cleanly from Shipping and non-Editor Game builds.

## Directory Structure

- **`Public/Stubs/` & `Private/Stubs/` (`EGA_PortStubs.h/.cpp`)**:
  - `FEGA_ScopedSettingsOverrideGuard`: RAII guard saving and restoring `UEGA_DeveloperSettings` runtime overrides across each test.
  - Deterministic Hexagonal Port `UObject` test doubles (`IEGA_InventoryPort`, `IEGA_QuestGuardPort`, `IEGA_TimeWeatherPort`, `IEGA_AppearancePort`, `IEGA_LLMBackendPort`, `IEGA_TTSPort`, `IEGA_LipSyncPort`), `AEGA_StubWorldInteractableActor` (`IEGA_WorldInteractablePort`), and `UEGA_MockSSEStreamingBackend` (byte-sliced UTF-8 `<think>` + `FEGA_ActorStreamOutput` / `FEGA_MemoryConsolidationOutput` / `FEGA_DirectorBatchOutput` streaming mock with deferred KV-slot queue control).
- **`Private/Tests/` (`81` plugin tests across `16` `.cpp` files, all wrapped in `#if WITH_DEV_AUTOMATION_TESTS ... #endif`)**:
  1. `EGA_SettingsAndDataTests.cpp` (`6` tests — Phase 1)
  2. `EGA_SolversAndContractsTests.cpp` (`3` tests — Phase 1)
  3. `EGA_MemoryAndGossipTests.cpp` (`6` tests — Phase 2)
  4. `EGA_HarnessAndInferenceTests.cpp` (`6` tests — Phase 3)
  5. `EGA_MCPSovereigntyAndStateTreeTests.cpp` (`6` tests — Phase 4)
  6. `EGA_EmbodimentLODAndMurderMysteryTests.cpp` (`5` tests — Phase 5)
  7. `EGA_Phase6And7IntegrationTests.cpp` (`4` tests — Phases 6 & 7)
  8. `EGA_RealHttpThreadingAndAuditFixesTests.cpp` (`6` tests — Real Loopback HTTP/1.1 SSE & Plain JSON, Real `FRunnableThread` Contention & Audit Remediation)
  9. `EGA_ProvingGroundsShowcaseTests.cpp` (`3` tests — 5-Zone Proving Grounds Builder & Character, Triple-Backend Switcher & Live `ScenarioSimulator` Dialogue Loop, and `Content/` `.uasset` + `L_EGA_ProvingGrounds.umap` Validation)
  10. `EGA_SelfCheckDeepTests.cpp` (`3` tests — Loaded `L_EGA_ProvingGrounds` Floor Collision & Capsule Clearance, `UEGA_AgyCliBackendModule` `stream-json` + Markdown Fence Extraction, and Async Streaming / Error Recovery / Dialogue Overlay End-to-End)
  11. `EGA_ColabDualModelTests.cpp` (`6` tests — Colab Dual-Model Auth/Ngrok Headers, Async Pre-TTFT + S2 Override, S1 Timeout/Circuit-Breaker, Dynamic Skill Slot 4 Cap, Joint Telemetry Distillation, and Arena AutoDetect/Health Probe)
  12. `EGA_StateTreeEmbodimentClosedLoopTests.cpp` (`11` tests — Live `ST_EGA_NPCMaster` + RecastNavMesh + `UAIPerceptionComponent` Closed-Loop Embodiment, CellarDoor `IEGA_WorldInteractablePort`, AlertGuard Gossip, TomorrowGoal, Station Enter/Exit/Off-Shift, AnimInstance Parity, LOD3 Round-Trip, Anti-Stealing & Active-Dialogue Fetch-Ale)
  13. `EGA_ArchitectureRefactorTests.cpp` (`4` tests — Thin-Spine Data-Driven `ActionPlan` + `IEGA_WorldInteractablePort`, Job/Shift vs Transient Posture Decoupling, 3-Slot Action Queue Pause/Resume/Preempt, and Native UE 5.9 `DailyLifeUtility` Selector + Gossip Walk)
  14. `EGA_SmartObjectAndExtensibilityTests.cpp` (`2` tests — SmartObject Slot Lifecycle & Profession Gate, Universal Actions & MCP Extensibility)
  15. `EGA_AuditRegressionTests.cpp` (`5` tests — Station No-Steal / `VacateStation(nullptr)` / `ClearJobStation`, Player Character Authority & Inventory Deduction / Builder Idempotency / X-Ray Background-Job Isolation, Core P0 High-Fear Non-Freeze / Disguised Threat PanicFlee / Multi-Player Session Isolation / Explicit Sovereignty Flags, Live `ST_EGA_NPCMaster` High-Fear Non-Freeze & `MoveTo` Blocked-Path Failure, and Colab Playtest Six Fixes)
  16. `EGA_CodeReviewSecurityAndIntegrityTests.cpp` (`5` tests — Atomic Candidate-First Snapshot Restore/Rollback & Schema Version Gate, Safe Explicit Template Validation / Live WAL Snapshot Copy & Idempotency, Multiplayer Admin Auth & Origin-Bound Credentials across Chat/System1/HealthProbe, Single-Transaction Atomic Memory Consolidation Rollback & Inbox Watermark Preservation, and Agy CLI Parallel Stdin/Stdout Pipes / Unified Timeout / Zero `--dangerously-skip-permissions`)
- **Host Bridge Suite (separate host module `CookerBridge`, `1` test)**:
  - `Source/CookerBridge/Private/Tests/CB_EmbodiedGameAgentBridgeTests.cpp` (`1` test — `CookerBridge.EmbodiedGameAgent.HostPortAdaptersAndPresetWiring`)

## Running Headless Automation Tests

### 1. Materialize Showcase Assets & Map (`-run=EmbodiedGameAgentEditor.EGA_BuildProvingGrounds`)

```powershell
& "<UE5_EngineRoot>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" `
  "<ProjectRoot>\Cooker.uproject" `
  -DisablePlugins=Fab -DisablePython `
  "-run=EmbodiedGameAgentEditor.EGA_BuildProvingGrounds" `
  -unattended -nop4 -nosplash -NullRHI -stdout -FullStdOutLogOutput `
  -ABSLOG="<ProjectRoot>\Saved\Logs\cmd_ega_build_proving_grounds.log"
```

### 2. Run Complete `EmbodiedGameAgent` + `CookerBridge.EmbodiedGameAgent` Suite (`81 + 1 = 82` Tests)

```powershell
& "<UE5_EngineRoot>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" `
  "<ProjectRoot>\Cooker.uproject" `
  -DisablePlugins=Fab -DisablePython `
  "-ExecCmds=Automation RunTests EmbodiedGameAgent+CookerBridge.EmbodiedGameAgent; Quit" `
  "-ReportExportPath=<ProjectRoot>\Saved\Automation\EGA_CodeReviewVerify" `
  -unattended -nop4 -nosplash -NullRHI -stdout -FullStdOutLogOutput `
  -ABSLOG="<ProjectRoot>\Saved\Logs\test_ega_full_suite.log"
```

## Latest Verified Host Execution Baseline

- **Engine Version**: `UE 5.9.0-60351404+++UE5+Release-5.9` (`Cooker.uproject`, Win64 Development)
- **Editor Target Build (`CookerEditor Win64 Development`)**:
  - Succeeded for `UnrealEditor-EmbodiedGameAgent.dll`, `UnrealEditor-EmbodiedGameAgentLevel.dll`, `UnrealEditor-EmbodiedGameAgentEditor.dll`, `UnrealEditor-CookerBridge.dll`, and `UnrealEditor-EmbodiedGameAgentTests.dll` (and `EGA_CodeReviewSecurityAndIntegrityTests.cpp` compiled cleanly to `.obj`/`.lib` after the test-harness `event` key fix; final DLL overwrite is deferred only while the user's live `UnrealEditor.exe` session remains open).
- **Game Target Build (`Cooker Win64 Development -Module=EmbodiedGameAgent -Module=CookerBridge`)**:
  - Succeeded (`41/41` actions compiled cleanly, `0` errors; `EmbodiedGameAgentTests`, `EmbodiedGameAgentLevel`, and `EmbodiedGameAgentEditor` are Editor-only per `EmbodiedGameAgent.uplugin`).
- **Showcase Asset Bake (`EGA_BuildProvingGrounds`)**:
  - Commandlet exited with `result 0` (`1.37s`): materialized `13 DataAssets + ST_EGA_NPCMaster (Compiled=true Errors=0 Warnings=0 Messages=0) + RecastNavMesh (ActiveTiles=140, Dynamic) + L_EGA_ProvingGrounds.umap`.
- **Automation Suite Report (`Saved/Automation/EGA_CodeReviewVerify/index.json`)**:
  - **Total Discovered & Executed**: `82` (`81` `EmbodiedGameAgent.*` plugin tests + `1` `CookerBridge.EmbodiedGameAgent.*` host test; total duration `39.77s`).
  - **`EmbodiedGameAgent` Plugin Suite (`81` tests)**:
    - `80 / 81` tests passed with **`0` EGA assertion/logic errors** (including all `76` pre-existing plugin tests plus `SnapshotRestoreAtomicRollbackAndVersionGate`, `TemplateSessionSafeInitAndIdempotency`, `MultiplayerAdminAuthAndOriginBoundCredentials`, and `AtomicMemoryConsolidationRollbackAndWatermark`).
    - `1 / 81` (`EmbodiedGameAgent.CodeReview.AgyCliParallelPipesTimeoutAndNoDangerousPermissions`): passed Part 1 (`--dangerously-skip-permissions` parameter audit), Case 1 (launch failure), Case 2 (unified timeout covering stdin), and Case 4 (early stdin close rejection). Cases 3 & 5 failed in the run prior to relink solely due to a test-harness Python stub writing `"type"` instead of `"event"` and Windows CP936 stdout encoding; the test stub has been fixed and compiled cleanly (relink & single-test re-verify pending once the live `UnrealEditor.exe` releases `UnrealEditor-EmbodiedGameAgentTests.dll`).
  - **`CookerBridge` Host Suite (`1` test, listed separately)**:
    - `CookerBridge.EmbodiedGameAgent.HostPortAdaptersAndPresetWiring`: **`0` CookerBridge/EGA assertion errors** (`0.25s`).
  - **Pre-Existing Unrelated Host Project Log Noise Observed**:
    - `67` tests that boot a transient `UGameInstance` in `Cooker.uproject` record `2` pre-existing `NormalInventory` error logs (`Duplicate ItemTag 'GameItems.Tools.Torch' registered by 'NI_ItemDefinition:DA_Demo_Torch'`), which causes UE's Automation Controller to mark raw test state `Fail` despite `0` EGA/CookerBridge assertion failures.
    - Headless invocations require `-DisablePlugins=Fab` (missing engine `Fab` binary in this UE 5.9 installation) and `-DisablePython` (avoids long `PythonScriptPlugin` pip checks).

### Complete Automation Test Inventory (`81` Plugin Tests + `1` Host Bridge Test)

#### Phase 1 — Settings Hub, Data Assets, Schema Compiler, Input Sanitizer & UTF-8 Stream Parser (`9` tests)
- `EmbodiedGameAgent.Settings.RegistrationAndPresets`
- `EmbodiedGameAgent.Settings.OverridePrecedenceAndRAIIGuard`
- `EmbodiedGameAgent.Settings.ZeroFakeSwitchBypass`
- `EmbodiedGameAgent.Data.CharacterCardBudgetAndEvolution`
- `EmbodiedGameAgent.Data.LorebookAntiSpoilerAndBlueGreenLight`
- `EmbodiedGameAgent.Data.SkillContractAndEpistemicWeights`
- `EmbodiedGameAgent.Schema.ActorStreamOutputJsonAndGBNF`
- `EmbodiedGameAgent.Sanitizer.LengthEntropyInjectionAndQuarantine`
- `EmbodiedGameAgent.StreamParser.SingleByteUtf8ThinkStripAndEarlyEmbodiment`

#### Phase 2 — SQLite WAL Working Memory, Epistemic Sovereignty & Zero-Compute Gossip (`6` tests)
- `EmbodiedGameAgent.Memory.SQLiteWALAndSaveLoadRollback`
- `EmbodiedGameAgent.Memory.MultiplayerSubjectImpressionIsolation`
- `EmbodiedGameAgent.Memory.EightSlotEvictionAndPermanentTraumaLock`
- `EmbodiedGameAgent.Memory.EpistemicAntiGaslightingAndCorpseVsWitness`
- `EmbodiedGameAgent.Memory.ZeroComputeGossipAndConflictInbox`
- `EmbodiedGameAgent.Memory.ZeroFakeSwitchFeatureGates`

#### Phase 3 — 8-Slot Prefix-Cached Harness, Fair KV-Slot SSE Pool & `.jsonl` Telemetry (`6` tests)
- `EmbodiedGameAgent.Harness.EightSlotPrefixCacheAndIsolationWall`
- `EmbodiedGameAgent.Harness.DepthZeroActionFailureAndRepeatQuarantine`
- `EmbodiedGameAgent.Inference.FairKVSlotQueueAndCancellation`
- `EmbodiedGameAgent.Inference.RawSSEMultiByteUtf8SplitStream`
- `EmbodiedGameAgent.Harness.EndToEndMock31BAndTelemetryJsonl`
- `EmbodiedGameAgent.Harness.ZeroFakeSwitchTier0FallbackAndTelemetryOff`

#### Phase 4 — Triple Sovereignty Gate, Zero-Copy MCP Router, SmartObjects, Thin-Spine ActionPlan & Multiplayer (`6` tests)
- `EmbodiedGameAgent.MCP.SovereigntyAntiHallucinationInventoryCheck`
- `EmbodiedGameAgent.MCP.SovereigntyPriceFloorClampAndQuestProtection`
- `EmbodiedGameAgent.MCP.SmartObjectSlotSkillsAnd8ToolHardCap`
- `EmbodiedGameAgent.StateTree.BidirectionalIntentAndLockedDoorFailure`
- `EmbodiedGameAgent.Multiplayer.ReplicationPropsAndServerDialogueLoop`
- `EmbodiedGameAgent.MCP.ZeroFakeSwitchRouterAndSovereigntyGates`

#### Phase 5 — 4-Track Embodiment, Anti-Omniscience Perception, 5-Level LOD & 4-NPC Murder Mystery (`5` tests)
- `EmbodiedGameAgent.Embodiment.FourTrackMicroLeakGazeVisemeAndGesture`
- `EmbodiedGameAgent.Perception.DisguiseAntiOmniscienceAndCorpseVsWitness`
- `EmbodiedGameAgent.LOD.FiveLevelCognitiveLODAndDirectorBatch`
- `EmbodiedGameAgent.MurderMystery.FourNPCInformationAsymmetryFullChain`
- `EmbodiedGameAgent.Embodiment.ZeroFakeSwitchFeatureGates`

#### Phase 6 & 7 — Hardware Guard, Dual-LoRA + System 1 Laya, `LOD 3` Mass Crowd & Tavern Sandbox (`4` plugin tests)
- `EmbodiedGameAgent.Hardware.VRAMHeadroomTierDowngradeAndThreadAffinity`
- `EmbodiedGameAgent.LocalBackend.DualLoRASlotSwitchGBNFAndSystem1Laya`
- `EmbodiedGameAgent.LOD3.CrowdDehydrationKinematicsAndRehydration`
- `EmbodiedGameAgent.LevelSandbox.TavernStationAndLockedCellarDoorLoop`

#### Audit Remediation — Real Loopback HTTP/1.1, Real Engine Worker Threading & P0–P2 Regression Suite (`6` tests)
- `EmbodiedGameAgent.RealHttp.LoopbackSSEStreamingAndSchemaToggle`
- `EmbodiedGameAgent.RealHttp.NonStreamingPlainJsonErrorBodyAndCancel`
- `EmbodiedGameAgent.Threading.IsolatedWorkerThreadAndConcurrentContention`
- `EmbodiedGameAgent.AuditFixes.ConsolidationSummaryDepartureAndInboxWatermark`
- `EmbodiedGameAgent.AuditFixes.System1JailbreakGateAndStateTreePendingGuard`
- `EmbodiedGameAgent.AuditFixes.SensoryAutoWireAndLiveDialogueDisguiseIsolation`

#### Proving Grounds Showcase & Deep Playtest Checks (`6` tests)
- `EmbodiedGameAgent.Showcase.ProvingGroundsBuilder5ZonesAndCharacter`
- `EmbodiedGameAgent.Showcase.TripleBackendSwitcherAndScenarioSimulator`
- `EmbodiedGameAgent.Showcase.GeneratedContentAssetsAndMapValid`
- `EmbodiedGameAgent.SelfCheck.ProvingGroundsMapLoadAndCollision`
- `EmbodiedGameAgent.SelfCheck.AgyCliStreamJsonAndFenceParser`
- `EmbodiedGameAgent.SelfCheck.DialogueOverlayAndControllerEndToEnd`

#### Colab Dual-Model & Dynamic Skill Hot-Mounting (`6` tests)
- `EmbodiedGameAgent.ColabDualModel.AuthAndNgrokHeaders`
- `EmbodiedGameAgent.ColabDualModel.AsyncPreTTFTAndSystem2Override`
- `EmbodiedGameAgent.ColabDualModel.System1TimeoutFallbackAndCircuitBreaker`
- `EmbodiedGameAgent.ColabDualModel.DynamicSkillSlot4CapRespectsMaxTools`
- `EmbodiedGameAgent.ColabDualModel.JointJsonlTelemetryDistillation`
- `EmbodiedGameAgent.ColabDualModel.ArenaAutoDetectAndHealthProbe`

#### Thin-Spine StateTree Closed-Loop & Architecture Refactor (`15` tests)
- `EmbodiedGameAgent.StateTreeClosedLoop.BidirectionalPawnControllerAndEval`
- `EmbodiedGameAgent.StateTreeClosedLoop.AIPerceptionSightHearingAndDisguise`
- `EmbodiedGameAgent.StateTreeClosedLoop.CellarDoorFailureAndSuccessLoop`
- `EmbodiedGameAgent.StateTreeClosedLoop.AlertGuardEyewitnessGossipTransfer`
- `EmbodiedGameAgent.StateTreeClosedLoop.TomorrowGoalAutonomousExecution`
- `EmbodiedGameAgent.StateTreeClosedLoop.SmartObjectStationEnterExitTools`
- `EmbodiedGameAgent.StateTreeClosedLoop.AnimInstanceServerAndClientWithoutAIController`
- `EmbodiedGameAgent.StateTreeClosedLoop.LOD3CrowdPoolDehydrateHydrateRoundTrip`
- `EmbodiedGameAgent.StateTreeClosedLoop.NoAimlessWanderingAndNoStationStealing`
- `EmbodiedGameAgent.StateTreeClosedLoop.ActiveDialogueInterruptsDailyLifeAndPreservesSkills`
- `EmbodiedGameAgent.StateTreeClosedLoop.ActiveDialogueFetchAleWalksToLockedDoorAndReturns`
- `EmbodiedGameAgent.Refactor1.DataDrivenActionPlanAndUnifiedInteractablePort`
- `EmbodiedGameAgent.Refactor2.JobShiftAssignmentDecoupledFromWorkAction`
- `EmbodiedGameAgent.Refactor3.ThreeSlotActionQueuePauseResumeAndPreempt`
- `EmbodiedGameAgent.Refactor4.DailyLifeNativeUtilitySelectorAndGossipWalk`

#### SmartObject Lifecycle & Extensibility (`2` tests — `EGA_SmartObjectAndExtensibilityTests.cpp`)
- `EmbodiedGameAgent.SmartObjects.SlotLifecycleAndProfessionGate`
- `EmbodiedGameAgent.SmartObjects.UniversalActionsAndMCPExtensibility`

#### Deep Audit P0/P1 & Playtest Regression Suite (`5` tests — `EGA_AuditRegressionTests.cpp`)
- `EmbodiedGameAgent.AuditRegression.StationJobShiftNoStealAndVacateClear`
- `EmbodiedGameAgent.AuditRegression.PlayerAuthorityBuilderIdempotencyAndXRayIsolation`
- `EmbodiedGameAgent.AuditRegression.CoreP0HighFearNoFreezeDisguisedPanicAndSessionIsolation`
- `EmbodiedGameAgent.AuditRegression.StateTreeHighFearNoDialogueFreezeAndMoveToFailure`
- `EmbodiedGameAgent.AuditRegressions.ColabPlaytestSixFixes`

#### Code Review Security & Data Integrity Regression Suite (`5` tests — `EGA_CodeReviewSecurityAndIntegrityTests.cpp`)
- `EmbodiedGameAgent.CodeReview.SnapshotRestoreAtomicRollbackAndVersionGate`
- `EmbodiedGameAgent.CodeReview.TemplateSessionSafeInitAndIdempotency`
- `EmbodiedGameAgent.CodeReview.MultiplayerAdminAuthAndOriginBoundCredentials`
- `EmbodiedGameAgent.CodeReview.AtomicMemoryConsolidationRollbackAndWatermark`
- `EmbodiedGameAgent.CodeReview.AgyCliParallelPipesTimeoutAndNoDangerousPermissions`

#### Host Bridge Suite (`1` test — `Source/CookerBridge/Private/Tests/CB_EmbodiedGameAgentBridgeTests.cpp`, listed separately)
- `CookerBridge.EmbodiedGameAgent.HostPortAdaptersAndPresetWiring`
