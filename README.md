**English** | [简体中文](README_CN.md)

# OakhavenTown Preview — Living Tavern World & Embodied LLM Agent Architecture (UE 5.9)

> **Public Engineering Showcase** · Unreal Engine 5.9 · C++20 · Server-Authoritative Multiplayer · Embodied Multi-Agent Simulation · 12 Modular Plugins

**OakhavenTown** is a public architecture preview and engineering showcase built on **Unreal Engine 5.9**, exploring a bottom-up emergent game architecture that combines a **Stardew Valley-inspired farming & survival world**, a **living coastal tavern town**, and **Embodied LLM Multi-Agent AI (`EmbodiedGameAgent`)**.

This repository focuses on **100% original C++ source code, modular plugin architecture documentation, and live in-engine screenshots** for technical review, architectural discussion, and portfolio preview.

---

## 🎯 Why OakhavenTown?

In traditional life-sim and RPG towns, NPCs usually rely on top-down scripted schedules and rigid state machines—dialogue may look rich on the surface, yet NPCs cannot truly understand world state, leading to immersion-breaking disconnects such as verbally agreeing to a trade while neither items nor coins actually move.

Inspired by classic fantasy taverns and modern AI Agents, **OakhavenTown** explores a **setting-agnostic, server-authoritative, verify-before-speaking** embodied cognitive architecture:

1. **No Top-Down Scripted Timers**: Every NPC action—welcoming guests, bargaining, borrowing a workstation, reporting a crime, spreading tavern rumors, or defending themselves—emerges from real physiological/economic attributes (`SimGAS`), a directed social relationship graph, episodic memory, and sensory perception.
2. **Verify-First, Speak-Second ReAct Tool Loop**: Through lossless native MCP Toolset Schemas, NPCs first call read-only `Read` tools to inspect ground-truth facts, then invoke server-authoritative `Write/Execute` tools to mutate world state, generating final dialogue and actions only after the C++ gateway returns real execution results.
3. **Tri-Layer Decoupled Embodied Architecture**: Cleanly separates **Strategic Reasoning (ReAct)**, **Tactical Planning (Replanning HTN + first-class task graphs)**, and **Physical Execution (6-state pure-physics StateTree)** to balance open-ended intelligence with frame-accurate stability.
4. **12 Zero-Coupling Modular Plugins**: Covering embodied AI, GAS/social simulation, combat, inventory, interaction, homeland building/farming, dynamic weather/thermodynamics, dialogue/quests, world map, codex, multiplayer networking, and tavern card mini-games—all cleanly separable and unified under hexagonal ports and dual-core configuration hubs.

---

## 📸 In-Engine Screenshots

> [!NOTE]
> **Early Work-in-Progress Notice**: The game is still in an early development stage. Not all gameplay systems and plugins have been fully integrated into `OakhavenTown` yet, and the in-game UI has not undergone deep visual polish. Screenshots reflect active engineering milestones rather than final shipping quality.

### World Scenery & Dynamic Weather (`L_OakhavenTown`)

### 1. Oakhaven Harbor, Fishing Docks & Hilltop Town Overview (`L_OakhavenTown` · Clear Day)
Layered coastal terrain spanning the harbor bay, wooden fishing piers, port market, upper town square, and hilltop windmill:

![OakhavenTown Harbor & Overview](docs/images/oakhaven_harbor_overview.png)

### 2. Enterable Hilltop Windmill (`Oakhaven_SM_Mill_Open` · Golden Hour Sunset)
Interactive coastal landmark bathed in warm sunset clouds, glowing porch lantern, and long golden meadow shadows—featuring openable doors, an interior stone grinding workstation, loft storage chests, and rotating blades:

![OakhavenTown Hilltop Windmill Sunset](docs/images/oakhaven_hilltop_windmill.png)

### 3. Upper Market Plaza (`UDSController` · Rainstorm)
Dynamic rainstorm over the upper fountain square featuring Niagara rain streaks, cobblestone raindrop splashes, wet surface reflections, and warm glowing tavern/house windows:

![OakhavenTown Market Plaza Rainstorm](docs/images/oakhaven_market_street.png)

### Live PIE Exploration & Dynamic Time-of-Day

### 4. Third-Person Town Exploration, Live HUD & NPC State Presence (`L_OakhavenTown` · Clear Day)
Playable third-person perspective walking through the upper market plaza toward the hilltop windmill with live compass landmarks, minimap, hotbar, thermodynamics/satiety HUD, and world-space NPC status plates (e.g., Tavern Card Regular Tom):

![OakhavenTown Gameplay & HUD](docs/images/oakhaven_gameplay_town_hud.jpg)

### 5. Mushroom Bay Lagoon Night Exploration (`UDSController` · Starry Night)
Live third-person night exploration across the bioluminescent Mushroom Bay Lagoon with glowing mushrooms, luminous crystal clusters, glowing willows, starry skies, and live survival HUD:

![OakhavenTown Mushroom Lagoon Night](docs/images/oakhaven_mushroom_lagoon_night.jpg)

### 6. Live Thunderstorm & Lightning Flash (`UDSController` · Live PIE)
Real-time PIE thunderstorm in the upper fountain square capturing a live lightning flash illuminating the hilltop windmill, market stall, glowing fountain, diagonal rain streaks, and full survival HUD:

![OakhavenTown Lightning Rainstorm HUD](docs/images/oakhaven_lightning_rainstorm_hud.jpg)

### Core Gameplay UI Systems

### 7. Dual-Panel Storage, Inventory, Equipment & Survival HUD (`NormalInventory` · `UDSController` · `CoreGAS`)
In-game storage chest & player backpack UI with category filters (`All` / `Consumables` / `Craftables`), sorting, farming & gathering tools (pickaxe, axe, sickle, hoe, watering can, fishing rod), equipment slots (`MainHand` / `OffHand`), currency, hotbar, minimap, top compass, and real-time survival thermodynamics (`15°C` / wetness / satiety):

![OakhavenTown Inventory & Survival HUD](docs/images/oakhaven_inventory_survival_hud.jpg)

### 8. Full-Island Interactive World Map & Dynamic POI System (`GeneralWorldMap`)
Complete island overview of OakhavenTown (Northwest Fishing Port, Player Homestead H12, Hilltop Windmill, Upper Fountain Plaza, and Mushroom Bay Lagoon) featuring category legend filters, zoom/pan, custom map pins, and double-click fast travel:

![OakhavenTown World Map & POI](docs/images/oakhaven_world_map_poi.jpg)

### Embodied LLM Multi-Agent Sandbox (`EmbodiedGameAgent`)

> [!NOTE]
> `EmbodiedGameAgent` (`EGA`) is currently in early development, active debugging, and ongoing optimization—the sandbox visuals, dialogue UI, and agent behaviors shown below are work-in-progress snapshots and do not represent final quality.

### 9. EGA MicroTown Spatial Topology & SmartObject Layout (`L_EGA_MicroTown`)
Compact sandbox town layout (tavern, smithy, inn, plaza well, market stalls, and notice board) designed for embodied multi-agent verification:

![OakhavenTown MicroTown Layout](docs/images/oakhaven_microtown_layout.png)

### 10. Real-Time Embodied LLM Tavern NPC Dialogue (`EmbodiedGameAgent` · Live PIE)
Unscripted, real-time LLM dialogue with tavern regular **Drunkard Bram** in `L_EGA_MicroTown`: live StateTree & emotion telemetry (`Emotion: Angry | LOD0 Focus Dialogue | State_ActiveDialogue | Respect / Fear / Disgust`), free-text player input, dynamic `Shift+1/2/3` contextual response & trade negotiation shortcuts, and tavern keeper **Old Tom** autonomously cooking at the stove in the background:

![OakhavenTown Embodied LLM Tavern Dialogue](docs/images/oakhaven_ega_tavern_dialogue.jpg)

---

## 🏗️ Architecture Overview

### 1. Living Tavern World + Embodied LLM Agent Cognitive Loop

```mermaid
flowchart TD
    Player["Player / Multiplayer Clients (Server-Authoritative)"]
    Town["OakhavenTown Living World\n(Tavern / Smithy / Inn / Notice Board / Card Table / Gathering)"]

    subgraph EGA["EmbodiedGameAgent (Tri-Layer Decoupled Embodied Cognition)"]
        S1["System 1 Fast Scoring & Vector Retrieval\n(Subtext / Emotion / Relevance Gating)"]
        S2["System 2 Strategic ReAct Brain\n(Interactive <=5 Steps · Autonomous <=3 Steps)"]
        HTN["Tactical Replanning HTN\n(First-Class FEGA_AgentTask + C++ Invariant Sentinels)"]
        ST["Physical Neural Layer ST_EGA_NPCMaster\n(6-State Pure Physics StateTree: Incapacitated/Combat/Dialogue/Deliberation/Task/Daily)"]
        Fog["3-Tier Subjective Cognitive Ledger (Anti-Omniscience)\nPublic Lore · Line-of-Sight Observations · Trust-Weighted Rumors"]
        Contract["Dual-Track Contracts & Anti-Forgery Verification\nFEGA_BilateralProposal + WorldActionReceipt"]
        Toolset["Native ToolsetRegistry (3-Tier Orthogonal MCP Toolsets)\nTier 1 Citizen · Tier 2 Profession-Pruned · Tier 3 SmartObject Hot-Mounted"]
    end

    subgraph SimGAS["CoreGAS / SimGAS Social Simulation Foundation"]
        Rel["Unified Directed Social Graph\n(Affinity / Trust / Fear / DebtCoins + Lazy Decay)"]
        Attr["Physiological & Economic Attributes\n(Stamina / Hunger / Temperature / Coins / KnockedOut Parity)"]
    end

    Player <-->|"Dialogue / Bilateral Signing / Interaction"| Town
    Town -->|"Sensory Transcription (LOS / Occlusion Filtered)"| Fog
    Fog --> S1 --> S2
    S2 <-->|"Read Verify / Write Authoritative"| Toolset
    Toolset --> Contract
    Contract -->|"Atomic Receipt Settlement"| Town
    S2 -->|"Commit / Revise Task Graph"| HTN
    HTN -->|"Navigation / SmartObject / Dialogue Actions"| ST
    ST -->|"Embodied Behavior & World State Changes"| Town
    Toolset <-->|"IEGA_SocialGraphPort"| Rel
    Town <-->|"State-Driven Updates & Threshold Wakeup"| Attr
    Attr -->|"Physiological / Economic Motivation Wakeup"| S2
```

### 2. 12 Zero-Coupling Plugin Topology (Hexagonal Ports & Dual-Core Settings)

Gameplay plugins are **strictly forbidden from referencing each other directly**. Every plugin follows the unified **A–E Strip-Out Module Topology** (`Runtime` / `Tests` / `Editor` / `Level`) and **Dual-Core Configuration Hub** (`U<P>_DeveloperSettings` + `U<P>_ConfigDataAsset`):

```mermaid
flowchart LR
    subgraph Host["Host World Layer (OakhavenTown)"]
        OT["OakhavenTown Module\nTown Director / Sovereignty Tool Handler / Survival / Card Table / Integration Tests"]
    end

    subgraph Core["AI & Social Simulation Core"]
        EGA["EmbodiedGameAgent\nEmbodied Cognition / MCP Toolsets / Memory"]
        CGAS["CoreGAS + SimGAS\nGAS Attributes & Abilities / Social Graph"]
        SDQ["SimpleDialogue_Quest\nDialogue Trees / Dynamic Quest Board"]
    end

    subgraph Gameplay["Survival, Building, Interaction & Multiplayer Ecosystem"]
        NI["NormalInventory\nItems / Containers / Equipment"]
        EI["ExampleInteraction\nUnified Focus & Prompt Arbitration"]
        HB["HomelandBuilder\nBuilding / Farming / Blueprint Orders"]
        UDSC["UDSController\nWorld Clock / Weather / Thermodynamics"]
        CCB["CoreCombat\nBallistics / Lag Compensation / Game Feel"]
        GWM["GeneralWorldMap\nWorld Map / Compass / Dynamic POIs"]
        OC["OmniCodex\nUnlockable Compendium & 3D Preview"]
        MNA["MultiNetArch\nLobby / Stable Identity / Voting"]
        MGC["MiniGameCollection\nCard Table Seats / Rules / Settlement"]
    end

    OT --> EGA
    OT --> CGAS
    OT --> NI
    OT --> EI
    OT --> HB
    OT --> UDSC
    OT --> GWM
    OT --> MGC
```

---

## 📂 Repository Structure

This repository contains **1 core town showcase module + complete C++ source code and architecture docs for 12 original UE 5.9 plugins** (2,050+ source and documentation files):

### 1. OakhavenTown Core Module
- [`Source/OakhavenTown/`](Source/OakhavenTown/)
  - **AI Town Director & World Sovereignty Gateway**: [`CB_EGATownDirectorWorldSubsystem.h`](Source/OakhavenTown/Public/Subsystems/CB_EGATownDirectorWorldSubsystem.h), [`CB_EGAWorldSovereigntyToolHandler.h`](Source/OakhavenTown/Public/Subsystems/CB_EGAWorldSovereigntyToolHandler.h)
  - **Town Characters & Interactions**: [`CB_EGATownNPCCharacter.h`](Source/OakhavenTown/Public/Actors/CB_EGATownNPCCharacter.h), [`CB_EGAPlayerSessionComponent.h`](Source/OakhavenTown/Public/Components/CB_EGAPlayerSessionComponent.h), [`CB_EGADialogueInteractableComponent.h`](Source/OakhavenTown/Public/Components/CB_EGADialogueInteractableComponent.h)
  - **Survival Gathering & Smart Furniture**: [`C_ChoppableTreeSubsystem.h`](Source/OakhavenTown/Public/Subsystems/C_ChoppableTreeSubsystem.h), [`C_MineableRockSubsystem.h`](Source/OakhavenTown/Public/Subsystems/C_MineableRockSubsystem.h), [`C_SmartFurnitureActors.h`](Source/OakhavenTown/Public/Actors/C_SmartFurnitureActors.h), [`SOakhavenNoticeBoardOverlay.h`](Source/OakhavenTown/Public/UI/SOakhavenNoticeBoardOverlay.h)
  - **Tavern Card Table System**: [`C_CardGameTableActor.h`](Source/OakhavenTown/Public/Actors/C_CardGameTableActor.h), [`C_CardGameDDZMode.h`](Source/OakhavenTown/Public/Solvers/C_CardGameDDZMode.h), [`C_CardGameDDZBotSolver.h`](Source/OakhavenTown/Public/Solvers/C_CardGameDDZBotSolver.h)
  - **Automated Integration Tests**: [`C_EGAV2LivingWorldIntegrationTests.cpp`](Source/OakhavenTown/Private/Tests/C_EGAV2LivingWorldIntegrationTests.cpp), [`C_MicroTownGameplayAuditSimTest.cpp`](Source/OakhavenTown/Private/Tests/C_MicroTownGameplayAuditSimTest.cpp), [`C_OakhavenSurvivalTests.cpp`](Source/OakhavenTown/Private/Tests/C_OakhavenSurvivalTests.cpp)

### 2. 12 Original UE 5.9 Plugins (Full `Source/` & `ARCHITECTURE.md`)

| Plugin | Core Responsibilities | Architecture Doc | Source |
|---|---|---|---|
| **EmbodiedGameAgent** (`EGA`) | Embodied LLM multi-agent framework: ReAct + Replanning HTN + 6-state StateTree, native MCP `ToolsetRegistry`, anti-omniscience perception ledger, bilateral proposals & receipt verification, SQLite episodic memory | [ARCHITECTURE.md](Plugins/EmbodiedGameAgent/ARCHITECTURE.md) | [Source/](Plugins/EmbodiedGameAgent/Source/) |
| **CoreGAS** (`CGAS`/`SGAS`) | GAS extensions + SimGAS social simulation foundation: unified directed social graph, physiological/economic attributes, offline simulation, and pluggable simulation clock | [ARCHITECTURE.md](Plugins/CoreGAS/ARCHITECTURE.md) | [Source/](Plugins/CoreGAS/Source/) |
| **CoreCombat** (`CCB`) | Server-authoritative combat framework: ballistics & hit zones, lag compensation, melee windows, block/parry, hit reactions, and combat feel solvers | [ARCHITECTURE.md](Plugins/CoreCombat/ARCHITECTURE.md) | [Source/](Plugins/CoreCombat/Source/) |
| **NormalInventory** (`NI`) | Modular networked inventory system: atomic trades, container persistence, held-item visuals, portable packs, and layered save snapshots | [ARCHITECTURE.md](Plugins/NormalInventory/ARCHITECTURE.md) | [Source/](Plugins/NormalInventory/Source/) |
| **ExampleInteraction** (`EI`) | Unified interaction framework: proximity/raycast focus arbitration, tap/hold triggers, and multi-source UI prompt suppression | [ARCHITECTURE.md](Plugins/ExampleInteraction/ARCHITECTURE.md) | [Source/](Plugins/ExampleInteraction/Source/) |
| **HomelandBuilder** (`HB`/`HBF`/`HBT`) | Homestead building & farming framework: top-down build sessions, authoritative grid snapping, parcel registry, crop growth, and blueprint template orders | [ARCHITECTURE.md](Plugins/HomelandBuilder/ARCHITECTURE.md) | [Source/](Plugins/HomelandBuilder/Source/) |
| **UDSController** (`UDSC`) | Authoritative clock, weather & thermodynamics controller: day-night cycles, local heat sources, perceived temperature, and hypothermia/heatstroke solvers | [ARCHITECTURE.md](Plugins/UDSController/ARCHITECTURE.md) | [Source/](Plugins/UDSController/Source/) |
| **SimpleDialogue_Quest** (`SDQ`) | Narrative dialogue & dynamic quest board: branching dialogue evaluation, dual player/world quest tracks, and event forwarding | [ARCHITECTURE.md](Plugins/SimpleDialogue_Quest/ARCHITECTURE.md) | [Source/](Plugins/SimpleDialogue_Quest/Source/) |
| **GeneralWorldMap** (`GWM`) | World map & compass navigation: dynamic NPC/quest POI tracking, zoom/pan, and fast travel | [ARCHITECTURE.md](Plugins/GeneralWorldMap/ARCHITECTURE.md) | [Source/](Plugins/GeneralWorldMap/Source/) |
| **OmniCodex** (`OC`) | Cross-system compendium framework: replicated unlock counters, entry metadata, and 3D inspection stage | [ARCHITECTURE.md](Plugins/OmniCodex/ARCHITECTURE.md) | [Source/](Plugins/OmniCodex/Source/) |
| **MultiNetArch** (`MNA`) | Multiplayer networking layer: persistent player identity, lobby state machine, replicated chat, voting, and scoreboards | [ARCHITECTURE.md](Plugins/MultiNetArch/ARCHITECTURE.md) | [Source/](Plugins/MultiNetArch/Source/) |
| **MiniGameCollection** (`MGC`) | Embedded mini-game framework: room/seat management, card rule solvers, bot AI, and cross-level idempotent reward ledgers | [ARCHITECTURE.md](Plugins/MiniGameCollection/ARCHITECTURE.md) | [Source/](Plugins/MiniGameCollection/Source/) |

---

## 🔒 Notice & Disclaimer

- **Original Source Showcase Only**: This repository exclusively contains original Unreal Engine 5.9 C++ source code (`Source/OakhavenTown` and the 12 original plugins listed above), architecture documentation, and in-engine screenshots. It intentionally **excludes** all third-party commercial/Fab/Marketplace assets (`.uasset` / `.umap` / textures / meshes / audio), third-party engine plugin code (such as GASP / Ultra Dynamic Sky), and local configuration secrets or API keys.
- **Not a Standalone Runnable Build**: Because third-party art assets and private project content are deliberately stripped out, this repository is intended for **code reading, architectural review, and technical evaluation**, not as a ready-to-package game distribution.
- **Copyright**: Unless otherwise noted, all original source code, architectural designs, and documentation in this repository are **All Rights Reserved**, published solely for public viewing and technical review.
