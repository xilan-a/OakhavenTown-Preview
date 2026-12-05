# OmniCodex (OC) — External System Bridging Guide (UE 5.9)

`OmniCodex` has **zero runtime or editor dependencies** on gameplay plugins (`NormalInventory`, `ExampleInteraction`, `SimpleDialogue_Quest`, `CoreCombat`, `HomelandBuilder`, `GlobalWorldMap`, etc.). In `Cooker_5.9`, all cross-plugin integration is isolated in the host bridge module (`Source/CookerBridge/Public/OmniCodex/`) and host editor module (`Source/CookerEditor/`).

---

## 1. Mandatory Host Configuration (`Config/DefaultGame.ini`)

When the host project owns a unified save system (e.g., `FCB_OCSaveParticipant` inside `CookerBridge`), configure **single-track persistence** and accurate AssetManager scanning in `Config/DefaultGame.ini`:

```ini
[/Script/Engine.AssetManagerSettings]
; PrimaryAssetType for UOC_CodexEntryData (pure DataAsset — bHasBlueprintClasses must be False)
+PrimaryAssetTypesToScan=(PrimaryAssetType="CodexEntry",AssetBaseClass="/Script/OmniCodex.OC_CodexEntryData",bHasBlueprintClasses=False,bIsEditorOnly=False,Directories=((Path="/Game/0_Cooker")))
; Scan directories for UOC_ConfigDataAsset presets
+PrimaryAssetTypesToScan=(PrimaryAssetType="OC_ConfigDataAsset",AssetBaseClass="/Script/OmniCodex.OC_ConfigDataAsset",bHasBlueprintClasses=False,bIsEditorOnly=False,Directories=((Path="/OmniCodex"),(Path="/Game/0_Cooker/Settings")))

[/Script/OmniCodex.OC_DeveloperSettings]
; Disable OmniCodex standalone disk save/auto-load so host unified save is the sole disk authority
DefaultConfig=(Persistence=(bEnableDiskPersistence=False,bAutoLoadOnInitialize=False))
```

---

## 2. Bridging World Actors & Inventory Items (`IOC_CodexDisplayableInterface`)

Implement `IOC_CodexDisplayableInterface` (`Ports/OC_CodexDisplayableInterface.h`) on host Actor or Item classes—for example [`UCB_CodexInventoryItem`](../../../Source/CookerBridge/Public/OmniCodex/CB_CodexInventoryItem.h) (inheriting `UNI_InventoryItem`).

### Recommended Zero-Load Lookup Pattern (Avoid Private Maps)

Do **not** access `UOC_CodexSubsystem` internal caches directly. Use the zero-load-compatible public APIs (`GetEntryTagsByRelatedItem`, `FindOrLoadEntryDataByTag`, `FindEntryDataByTag`, `IsEntryUnlocked`):

```cpp
#include "Data/OC_CodexEntryData.h"
#include "Subsystems/OC_CodexSubsystem.h"

const UOC_CodexEntryData* UCB_CodexInventoryItem::GetCodexEntryData_Implementation() const
{
	UOC_CodexSubsystem* CodexSubsystem = ResolveCodexSubsystem();
	if (!CodexSubsystem) return nullptr;

	// Covers both automatic first-acquisition entries and manual item-linked entries in metadata-only mode
	const TArray<FGameplayTag> RelatedEntries = CodexSubsystem->GetEntryTagsByRelatedItem(GetItemTag());
	if (RelatedEntries.IsEmpty()) return nullptr;

	return CodexSubsystem->FindOrLoadEntryDataByTag(RelatedEntries[0]);
}
```

### Forwarding World Interactions on the Server

When a player interacts with a world actor on the authoritative server, forward the actor to the player's `UOC_CodexNetworkComponent` (resolved via `UCB_CodexWorldEventSubsystem::ResolveCodexNetworkComponent(PC)` using the unified `PlayerController -> PlayerState -> Pawn` fallback order):

```cpp
#include "Components/OC_CodexNetworkComponent.h"

if (UOC_CodexNetworkComponent* CodexNet = UCB_CodexWorldEventSubsystem::ResolveCodexNetworkComponent(PlayerController))
{
	CodexNet->NotifyActorInteracted(InteractedActor);
}
```

---

## 3. Bridging Cross-Plugin Gameplay Events (`UCB_CodexWorldEventSubsystem` & `UCB_CodexBridgeComponent`)

In `CookerBridge`:

- **`UCB_CodexWorldEventSubsystem`** (`Source/CookerBridge/Public/OmniCodex/CB_CodexWorldEventSubsystem.h`) observes server-authoritative events across plugins:
  - **Inventory additions** (`ObservePlayerInventory`) -> calls `CodexNet->NotifyItemAcquired(ItemTag, DeltaQuantity)` so `UOC_CodexEntryData` assets configured with `RelatedItemTag` + `bUnlockOnFirstAcquisition = true` unlock automatically.
  - **Combat kills, NPC dialogue, building placement, crop harvests, region discovery** -> explicitly distinguishes item-related tags from direct codex tags (`CodexSubsystem->GrantEntryToPlayer(PC, EntryTag)` / `CodexNet->ServerUnlockEntry(EntryTag)`).
- **`UCB_CodexBridgeComponent`** (`Source/CookerBridge/Public/OmniCodex/CB_CodexBridgeComponent.h`, attached to `APlayerState`) tracks per-player private milestone counters (`COND_OwnerOnly`, incremental diff broadcast on `OnRep_MilestoneCounters`) and grants codex entries when thresholds are reached.

---

## 4. Bridging Unified Host Save & Restore (`FCB_OCSaveParticipant`)

[`FCB_OCSaveParticipant`](../../../Source/CookerBridge/Public/OmniCodex/CB_OCSaveParticipant.h) (ExecutionOrder `70`) persists and restores each player's codex progression without touching private component internals or triggering redundant plugin disk writes:

```cpp
#include "Components/OC_CodexNetworkComponent.h"

// Capture authoritative player entries (server)
const TArray<FGameplayTag>& SavedEntries = CodexNet->GetUnlockedEntries();

// Restore authoritative player entries without double-writing OmniCodex local disk slots
// Note: ReplicatedStateVersion increments even when SavedEntries is empty, pruning stale client UI caches
CodexNet->ServerRestoreUnlockedEntries(SavedEntries, /*bAllowDiskAutoSave=*/ false);
```

### Guarding Inventory Save Restoration (Re-Entrant Counter)

`UOC_CodexNetworkComponent::SetInventoryRestoreInProgress(bool)` maintains an internal re-entrant depth counter (`InventoryRestoreDepth`), making nested restore scopes safe. Always pair `true` and `false` calls while restoring saved inventories so restored items do not trigger first-acquisition unlocks:

```cpp
CodexNet->SetInventoryRestoreInProgress(true);
// ... restore inventory items on server ...
CodexNet->SetInventoryRestoreInProgress(false);
```

---

## 5. Bridging 3D Studio Inspection (`AOC_CodexPreviewStage`) & Virtualized UI (`UOC_CodexEntryWidget`)

1. **Authoring 3D Preview Fragments**:
   - Add an `FOC_CodexFragment_3DPreview` (`Types/OC_CodexFragments.h`) to `UOC_CodexEntryData::Fragments`.
   - From C++ editor authoring utilities (such as `FCED_ItemCodexAuthoringLibrary` / `FCED_NPCAuthoringLibrary` in `Source/CookerEditor`), use `CodexEntry->FindMutableFragment<FOC_CodexFragment_3DPreview>()` instead of manual array iteration.
2. **Driving the Isolated Stage**:
   - Spawn `AOC_CodexPreviewStage` (`Actors/AOC_CodexPreviewStage.h`) on client/standalone worlds only, assign a `UTextureRenderTarget2D` via `SetRenderTarget()`, and call `SetPreviewEntry(EntryData)`.
   - `SetPreviewEntry` streams `PreviewMesh` and `IdleAnimation` asynchronously with stale-request cancellation; `ClearPreview()` cancels pending loads, hides the meshes, turns off the Channel-2 studio lights, and clears the render target.
   - Route UI drag/scroll input to `RotatePreview(PitchDelta, YawDelta)` and `ZoomPreview(ZoomDelta)` (handled immediately via zero-Tick `CameraPivot`, including while paused).
3. **Constructing List ViewModels**:
   - Create list items for `UListView` / `UTileView` via `UOC_CodexListObject::CreateCodexListObject(Outer, EntryData, bIsUnlocked)`.
   - `UOC_CodexEntryWidget` binds `Text_EntryName` and `Image_EntryIcon` via `BindWidget` and automatically subscribes to `UOC_CodexSubsystem::OnCodexEntryStateUpdated` / `OnCodexStateReset` for live unlock refreshes.

---

## 6. Host Editor Workbench Integration (`Source/CookerEditor/`)

Editor authoring workflows (e.g., `FCED_CodexItemSection`, `FCED_NPCCodexSection`, `FCED_ItemCodexAuthoringLibrary`, `FCED_NPCAuthoringLibrary`) reside in `Source/CookerEditor/` rather than `OmniCodexEditor`, keeping `OmniCodexEditor` strictly decoupled and self-contained. Generated codex entry assets target `/Game/0_Cooker/Data/Codex/Items` and `/Game/0_Cooker/Data/Codex/NPCs` so they fall within the `Config/DefaultGame.ini` AssetManager scan path.
