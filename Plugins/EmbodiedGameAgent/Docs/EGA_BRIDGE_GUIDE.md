# EmbodiedGameAgent (`EGA`) — Host Hexagonal Port Bridge Guide (Part B)

## 1. Zero Internal `Bridge` Module Principle

In accordance with Cooker's Unified Plugin Architecture:
- **`EmbodiedGameAgent` (`Plugins/EmbodiedGameAgent/`) has ZERO dependencies on sibling gameplay plugins** (`NormalInventory`, `SimpleDialogue_Quest`, `ExampleInteraction`, `UDSController`, `CoreGAS`, `GASP`).
- **`EmbodiedGameAgent` does NOT define an internal `EmbodiedGameAgentBridge` C++ module.**
- Instead, `Source/EmbodiedGameAgent/Public/Ports/EGA_CorePorts.h` exposes seven lightweight `UInterface` Hexagonal Ports (`IEGA_*Port`).
- The host project implements concrete adapters in **`Source/CookerBridge/Public/EmbodiedGameAgent/CB_EmbodiedAgentAdapters.h`** and **`Source/CookerBridge/Private/EmbodiedGameAgent/CB_EmbodiedAgentAdapters.cpp`**, controlled centrally by `UCB_DeveloperSettings` (`FCB_FeatureConfig::bEnableBridge_EmbodiedGameAgent` and `FCB_PluginPresetBundle::EmbodiedAgentPreset` / `EmbodiedAgentSoftPreset`).

```mermaid
flowchart LR
    subgraph Plugin["Plugins/EmbodiedGameAgent (Zero Sibling Dependencies)"]
        Agent["UEGA_AgentComponent / Harness / MCPBridge / SovereigntyGate"]
        Ports["Public/Ports/EGA_CorePorts.h (IEGA_*Port)"]
        Agent --> Ports
    end

    subgraph Host["Source/CookerBridge/Public/EmbodiedGameAgent"]
        Wiring["UCB_EmbodiedAgentBridgeWiring"]
        InvAdapter["UCB_EGAInventoryPortAdapter"]
        QuestAdapter["UCB_EGAQuestGuardPortAdapter"]
        TimeAdapter["UCB_EGATimeWeatherPortAdapter"]
        AppAdapter["UCB_EGAAppearancePortAdapter"]
        Wiring --> InvAdapter
        Wiring --> QuestAdapter
        Wiring --> TimeAdapter
        Wiring --> AppAdapter
    end

    subgraph Siblings["Sibling Gameplay Plugins"]
        NI["NormalInventory (UNI_InventoryBaseComponent / UNI_ItemRegistrySubsystem)"]
        SDQ["SimpleDialogue_Quest (USDQ_DialogueComponent / USDQ_PlayerQuestComponent)"]
        UDSC["UDSController (UUDSC_ControlSubsystem / UUDSC_TimeWeatherComponent)"]
        CGAS["CoreGAS (UAbilitySystemComponent) + UCB_EquipmentBridgeComponent"]
    end

    InvAdapter -. "implements" .-> Ports
    QuestAdapter -. "implements" .-> Ports
    TimeAdapter -. "implements" .-> Ports
    AppAdapter -. "implements" .-> Ports

    InvAdapter --> NI
    QuestAdapter --> SDQ
    TimeAdapter --> UDSC
    AppAdapter --> CGAS
```

---

## 2. Hexagonal Port Mapping Matrix (`Public/Ports/EGA_CorePorts.h` -> `CookerBridge`)

| Port Interface | Authority / Realm | Concrete Adapter / Implementation | Host Target & Core Responsibilities |
|---|---|---|---|
| **`IEGA_InventoryPort`** | Server Authoritative (`HasAuthority()`) | **`UCB_EGAInventoryPortAdapter`** (`CB_EmbodiedAgentAdapters.h`) | Bridges `NormalInventory` (`UNI_InventoryBaseComponent`, `UNI_InventoryStatics::ResolveAutoResolveTargetFor`, `UNI_ItemRegistrySubsystem` base prices, `TransferItemsByTag`, and `UCB_EquipmentBridgeComponent` / hotbar forensic courtroom evidence descriptors). |
| **`IEGA_QuestGuardPort`** | Server Authoritative (`HasAuthority()`) | **`UCB_EGAQuestGuardPortAdapter`** (`CB_EmbodiedAgentAdapters.h`) | Protects `GameItems::Quest::Relic` and active `SimpleDialogue_Quest` main-quest objective items against transfer/destruction (`bEnforceQuestItemProtection`), and routes `TriggerFallbackStaticDialogue` directly to `USDQ_DialogueComponent` when `EmbodiedGameAgent` is disabled or in `Tier0_PureStateTree`. |
| **`IEGA_TimeWeatherPort`** | Server Authoritative (`HasAuthority()`) | **`UCB_EGATimeWeatherPortAdapter`** (`CB_EmbodiedAgentAdapters.h`) | Bridges `UDSController` (`UUDSC_ControlSubsystem` / `UUDSC_TimeWeatherComponent`) calendar day index, normalized `[0..24)` hour (`TimeOfDayToMinutes`), weather preset summary, and nighttime detection for Harness Slot 5 & daily memory decay. |
| **`IEGA_AppearancePort`** | Server Authoritative (`HasAuthority()`) | **`UCB_EGAAppearancePortAdapter`** (`CB_EmbodiedAgentAdapters.h`) | Extracts observable `EGA.Appearance.*` and `EGA.State.Disguised` tags from `IGameplayTagAssetInterface`, `CoreGAS` `UAbilitySystemComponent`, `UCB_EquipmentBridgeComponent`, and explicit disguise overlays without leaking concealed player `NetId`s. |
| **`IEGA_LLMBackendPort`** | Server / Host Pool | `UEGA_InferencePoolSubsystem` HTTP SSE (Tier 3) / **`UEGA_LocalDualLoRABackendModule`** (Tier 1/2) | Submits structured streaming Actor (`Temp=0.7`), Director Batch (`Temp=0.4`), or async Memory Consolidation (`Temp=0.1`) requests with `FEGA_SchemaCompiler` JSON Schema / `.gbnf` constraints and `0ms` Dual-LoRA slot switching. |
| **`IEGA_TTSPort`** | Client Local Presentation | Host Streaming TTS / Local CPU ONNX (`Kokoro`) | Converts punctuation-sliced `Speech` chunks multicast via `UEGA_AgentComponent` into spatialized client PCM audio streams without consuming server replication bandwidth. |
| **`IEGA_LipSyncPort`** | Client Local Presentation | `FEGA_EmbodimentSolver` PCM RMS/ZCR Viseme Driver / MetaHuman Curve Adapter | Consumes synthesized TTS PCM frames and normalized amplitude envelopes at 60 FPS to drive lower-face MetaHuman viseme curves independently of LLM token cadence. |

---

## 3. Automatic World Wiring & Per-NPC Adapter Registration (`CookerBridge`)

### 3.1 Automatic World Lifecycle Wiring (`UCB_BridgeWorldSubsystem`)

`UCB_BridgeWorldSubsystem` automatically wires and tears down the four world-level host port adapters on authoritative `Game` / `PIE` worlds:
- **`OnWorldBeginPlay`**: Invokes `UCB_EmbodiedAgentBridgeWiring::BindHostPortsToWorld(&InWorld)`, registering `UCB_EGAInventoryPortAdapter`, `UCB_EGAQuestGuardPortAdapter`, `UCB_EGATimeWeatherPortAdapter`, and `UCB_EGAAppearancePortAdapter` onto `UEGA_MCPBridgeSubsystem` and `UEGA_HarnessWorldSubsystem`.
- **`Deinitialize`**: Invokes `UCB_EmbodiedAgentBridgeWiring::UnbindHostPortsFromWorld(World)` to release all `TScriptInterface` references cleanly.
- **Zero-Fake-Switch Bridge Gate (`bEnableBridge_EmbodiedGameAgent`)**: When `UCB_DeveloperSettings::GetActiveConfig().bEnableBridge_EmbodiedGameAgent == false` (or on `NM_Client`), `BindHostPortsToWorld` immediately unbinds any active host ports and returns `false`.

### 3.2 Per-Merchant / Per-Bartender NPC Inventory Binding

For individual shopkeepers or tavern bartenders owning dedicated `UNI_InventoryBaseComponent` stock:

```cpp
// Register a dedicated NormalInventory adapter for a specific NPC on the authoritative Server:
UCB_EGAInventoryPortAdapter* BartenderInvAdapter = UCB_EmbodiedAgentBridgeWiring::RegisterNPCInventoryAdapter(
	World,
	TEXT("NPC_B_Innkeeper"),
	InnkeeperCharacter,
	OptionalExplicitInventoryComponent);
```

### 3.3 Preset Bundle Cascade (`FCB_PluginPresetBundle` & `UCB_GlobalSettingsSubsystem`)

`Source/CookerBridge/Public/Settings/CB_ConfigDataAsset.h` exposes:
1. `bool bEnableBridge_EmbodiedGameAgent = true;` on `FCB_FeatureConfig` (`Category = "01_BridgeGates"`).
2. `TObjectPtr<UEGA_ConfigDataAsset> EmbodiedAgentPreset = nullptr;` and `TSoftObjectPtr<UEGA_ConfigDataAsset> EmbodiedAgentSoftPreset;` on `FCB_PluginPresetBundle`.
3. `UCB_GlobalSettingsSubsystem::ApplyPluginPresetBundle`, `ApplyBuiltInPresetMode` (`Realistic`, `Arcade`, `MinimalPerformance`), and `ClearAllRuntimeOverrides` cascade directly into `UEGA_DeveloperSettings::SetRuntimeAssetOverride` / `SetRuntimeConfigOverride` / `ClearAllRuntimeOverrides`.

---

## 4. `EmbodiedGameAgentLevel` Sandbox & Level Placement Iron Law

- **Sandbox Module (`Plugins/EmbodiedGameAgent/Source/EmbodiedGameAgentLevel/`)**:
  - `AEGA_TavernNPCCharacter`: Pre-wired `ACharacter` creating `UEGA_AgentComponent` and `UEGA_SensoryTranscriberComponent` via `CreateDefaultSubobject`.
  - `AEGA_SandboxSmartObjectStation`: Tavern bar / blacksmith anvil SmartObject station mounting progressive `UEGA_SkillDataAsset` SOPs & tools (`ServeDrink`, `Fetch_Ale`).
  - `AEGA_SandboxLockableCellarDoor`: Replicated (`bIsCellarLocked = true`) cellar door grounding locked physical traversal failures into `@Depth 0` (`[ActionFailed: Fetch_Ale, Reason: Cellar_Door_Locked]`).
  - `AEGA_SandboxArenaManager`: Orchestrates the Tavern station + locked cellar door + 4-NPC Murder-Mystery scenario.
- **Level Placement Iron Law (`AGENTS.md`)**:
  - All live sandbox actors and `AEGA_SandboxArenaManager` instances **MUST** target **`/Game/ThirdPerson/Lvl_ThirdPerson`** (`TargetSandboxMapPath = "/Game/ThirdPerson/Lvl_ThirdPerson"`).
  - **NEVER** place test NPCs, SmartObject stations, items, or arena managers into `/Game/0_Cooker/Maps/L_Lobby`.

---

## 5. Headless Bridge Verification Command

```powershell
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
  "<ProjectRoot>/Cooker.uproject" `
  -ExecCmds="Automation RunTests CookerBridge.EmbodiedGameAgent; Quit" `
  -unattended -nopause -nullrhi -NoSplash -log -stdout `
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_cb_ega_bridge.log"
```
Verifies `CookerBridge.EmbodiedGameAgent.HostPortAdaptersAndPresetWiring` (4-port binding on `UEGA_MCPBridgeSubsystem` & `UEGA_HarnessWorldSubsystem`, `NormalInventory` stack query/cost/transfer, `GameItems::Quest::Relic` Sovereignty Gate block, `UDSC` day/clock/weather snapshot, disguise tags, `EmbodiedAgentPreset` cascade, and `bEnableBridge_EmbodiedGameAgent = false` unbinding).
