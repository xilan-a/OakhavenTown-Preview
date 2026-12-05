# CoreGAS Bridge & Cross-Plugin Integration Guide

This guide explains how external plugins (`CoreCombat`, `NormalInventory`, `SimpleDialogue_Quest`, `OmniCodex`, project modules) integrate with `CoreGAS` (`CGAS`) and `CoreGASEditor` without introducing circular dependencies.

---

## 1. Star-Topology Data Extension (`UCGAS_CharacterClassInfo`, Schema V4)

`UCGAS_CharacterClassInfo` (`Data/CGAS_CharacterClassInfo.h`, `SchemaVersion = 4`) acts as a zero-coupling hub for character definitions across both `FullGAS` (`UCGAS_FullProfile`) and `SimulatedNPC` (`UCGAS_SimProfile`) backends. External plugins attach custom data to a character in two ways, and consume unified Schema V4 pawn/persona/random-template data via deterministic evaluation.

### 1.1 Associated DataAssets (`AssociatedDataAssets`)

Attach any external `UDataAsset` subclass (e.g., an Inventory loadout, Dialogue profile, or Combat weapon preset) to `UCGAS_CharacterClassInfo::AssociatedDataAssets` (`FCGAS_AssociatedDataAssetEntry`) with an `ECGAS_AssociatedAssetScope` (`Always`, `FullGASOnly`, `SimNPCOnly`) and optional `BundleGroup`.

```cpp
#include "Data/CGAS_CharacterClassInfo.h"

if (const UMyInventoryPreset* InvPreset = ClassInfo->FindAssociatedDataAsset<UMyInventoryPreset>())
{
	// Configure inventory from InvPreset
}
```

### 1.2 Inline Character Fragments (`CharacterFragments`)

For lightweight per-character structs that do not require a separate `.uasset`, derive from `FCGAS_CharacterFragment` and store via `TInstancedStruct<FCGAS_CharacterFragment>`:

```cpp
#include "Data/CGAS_CharacterClassInfo.h"

if (const FCGAS_NameplateOffsetFragment* OffsetFrag = ClassInfo->FindFragment<FCGAS_NameplateOffsetFragment>())
{
	WidgetComp->SetRelativeLocation(OffsetFrag->Offset);
}
```

### 1.3 Schema V4 Extensions (`ArchetypeMode`, `PawnConfig`, `RandomGeneration`, `PersonaConfig`)

Schema V4 unifies character presentation, RPG persona data, and deterministic procedural generation inside `UCGAS_CharacterClassInfo`:

- **`ArchetypeMode` (`ECGAS_CharacterArchetypeMode`)**: Selects `ConcreteCharacter` (fixed hero/named NPC) or `RandomTemplate` (seed-driven procedural NPC/enemy archetype). Query via `ClassInfo->IsRandomTemplate()` or switch via `ClassInfo->SetArchetypeMode(...)`.
- **`PawnConfig` (`FCGAS_PawnConfig`)**: Configures `PawnClass` (defaulting to lightweight `ASGAS_NPCPawn`), `AIControllerClass`, `AutoPossessAI`, `SkeletalMesh`, `MeshRelativeTransform`, `MaterialOverrides`, `SocketAttachments`, `AnimClass`, `PreviewAnimation`, `ActionMontages`, collision dimensions, and movement parameters.
- **`RandomGeneration` (`FCGAS_RandomGenerationConfig`)**: Active when `ArchetypeMode == RandomTemplate`; defines `WeightedMeshPool`, `ScaleRange`, `OptionalAttachmentPool`, `AttachmentSpawnChance`, and random RPG persona pools (surnames, gendered given names, full names, gender weights, age/height/weight ranges, and `RandomPersonalityTagPool`).
- **`PersonaConfig` (`FCGAS_CharacterPersonaConfig`)**: Fixed RPG identity and biography (`Surname`, `GivenName`, `FullNameOverride`, `Nickname`, `Gender`, `Age`, `HeightCm`, `ReferenceHeightCm`, `bLinkHeightToMeshScale`, `WeightKg`, `Occupation`, `OriginPlace`, `PersonalityTags`, `VoiceStyleTag`, `Biography`).

Server, clients, and the editor 3D Workbench Viewport share the exact same pure deterministic evaluator `UCGAS_CharacterInitializer::EvaluateCharacterTemplate` (`FRandomStream(Seed)`):

```cpp
#include "Modules/CGAS_CharacterInitializer.h"

FCGAS_ResolvedCharacterData Resolved;
if (UCGAS_CharacterInitializer::EvaluateCharacterTemplate(ClassInfo, Seed, Resolved, CharacterLevel))
{
	// Resolved.ResolvedDisplayName, Resolved.UniformScale, Resolved.SkeletalMesh,
	// Resolved.ResolvedFullAttributes, Resolved.ResolvedSimStats, Resolved.ResolvedPersonalityTags
}

// Authoritative spawn + deterministic full-pipeline initialization (Server only):
APawn* SpawnedPawn = UCGAS_CharacterInitializer::SpawnAndInitializePawn(WorldContextObject, ClassInfo, SpawnTransform, Seed);
```

---

## 2. Feature Installer Pipeline (`ICGAS_CharacterFeatureInstaller`)

External plugins hook into `UCGAS_CharacterInitializer` (`Modules/CGAS_CharacterInitializer.h`) to assemble components, grant plugin-owned data, or react whenever a character finishes core initialization, promotes from `SimGAS` to `FullGAS`, or demotes from `FullGAS` back to `SimGAS`.

Always pair `RegisterFeatureInstaller` in `StartupModule()` with `UnregisterFeatureInstaller` in `ShutdownModule()` so module unloading, HotReload, or LiveCoding never leaves dangling vtables in the static registry.

```cpp
#include "Modules/CGAS_CharacterInitializer.h"

class FMyInventoryFeatureInstaller final : public ICGAS_CharacterFeatureInstaller
{
public:
	static FName StaticInstallerName() { return TEXT("MyInventoryInstaller"); }

	virtual FName GetInstallerName() const override { return StaticInstallerName(); }
	virtual int32 GetExecutionOrder() const override { return 20; }

	virtual void OnCharacterInitialized(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo, bool bIsServer) override
	{
		if (!bIsServer || !TargetActor || !ClassInfo) return;
		if (const UMyInventoryPreset* Preset = ClassInfo->FindAssociatedDataAsset<UMyInventoryPreset>())
		{
			// Grant initial loadout on server authority
		}
	}

	virtual void OnCharacterPromotedToFull(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo) override
	{
		if (!TargetActor || !TargetActor->HasAuthority() || !ClassInfo) return;
		// Equip FullGAS combat gear / activate FullGASOnly associated assets
	}

	virtual void OnCharacterDemotedToSim(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo) override
	{
		if (!TargetActor || !TargetActor->HasAuthority() || !ClassInfo) return;
		// Release combat-only equipment actors and return to lightweight SimGAS state
	}
};

// In FMyInventoryModule::StartupModule():
void FMyInventoryModule::StartupModule()
{
	UCGAS_CharacterInitializer::RegisterFeatureInstaller(MakeShared<FMyInventoryFeatureInstaller>());
}

// In FMyInventoryModule::ShutdownModule():
void FMyInventoryModule::ShutdownModule()
{
	UCGAS_CharacterInitializer::UnregisterFeatureInstaller(FMyInventoryFeatureInstaller::StaticInstallerName());
}
```

> **Tip**: Listeners that only need passive observation (without installer ordering) can also bind directly to `UCGAS_CharacterInitializer::OnCharacterInitializedNative()`, `OnCharacterPromotedNative()`, and `OnCharacterDemotedNative()` (and unbind their `FDelegateHandle` on teardown).

---

## 3. Unified Attribute & State Port (`ICGAS_AttributeSource` & `UCGAS_AttributeLibrary`)

External systems (UI, AI perception, StateTree, `CoreCombat`, dialogue conditions) should query character attributes, normalized ratios, and state tags through the backend-agnostic `ICGAS_AttributeSource` port (`Ports/CGAS_AttributeSourceInterface.h`) resolved via `UCGAS_AttributeLibrary::FindAttributeSource` (`Solvers/CGAS_AttributeLibrary.h`), instead of hardcoding `UAttributeSet` or `USGAS_NPCComponent` dependencies.

Both `UCGAS_AbilitySystemComponent` (FullGAS) and `USGAS_NPCComponent` (SimGAS) implement `ICGAS_AttributeSource`:

- **`UCGAS_AttributeLibrary::FindAttributeSource(AActor* TargetActor)`**: Resolves the active `TScriptInterface<ICGAS_AttributeSource>` in deterministic priority order: Actor itself -> Actor components (if a `USGAS_NPCComponent` is promoted to FullGAS, prefers the active combat `UCGAS_AbilitySystemComponent`) -> `PlayerState` / `PlayerState` components -> `IAbilitySystemInterface` / `UAbilitySystemComponent`.
- **Stateless convenience wrappers**: `UCGAS_AttributeLibrary::GetAttributeValue`, `GetAttributeNormalized`, `HasStateTag`, plus registry helpers `FormatAttributeValue`, `ClampAttributeValue`, and `GetAttributeDefaultValue`.
- **Native change delegates**: `GetOnAttributeChangedNative()` (`FCGAS_OnAttributeChangedNative(FGameplayTag AttrId, float NewValue)`) and `GetOnStateTagChangedNative()` (`FCGAS_OnStateTagChangedNative(FGameplayTag Tag, bool bAdded)`). Always store a weak reference (`TWeakInterfacePtr<ICGAS_AttributeSource>`) and remove delegate handles on cleanup to avoid UAF when observed targets are garbage collected.
- **Native GameplayTags**: Always reference `CGAS_Tags::*` (`Types/CGAS_Tags.h`) instead of hardcoding tag strings.

```cpp
#include "Ports/CGAS_AttributeSourceInterface.h"
#include "Solvers/CGAS_AttributeLibrary.h"
#include "Types/CGAS_Tags.h"
#include "UObject/WeakInterfacePtr.h"

void InspectTargetHealthAndState(AActor* TargetActor)
{
	if (!TargetActor) return;

	const TScriptInterface<ICGAS_AttributeSource> Source = UCGAS_AttributeLibrary::FindAttributeSource(TargetActor);
	if (!Source.GetInterface()) return;

	if (Source->HasStateTag(CGAS_Tags::State::Dead)) return;

	float CurrentHealth = 0.0f;
	float HealthRatio = 0.0f;
	if (Source->GetAttributeValue(CGAS_Tags::Attribute::Vital::Health, CurrentHealth)
		&& Source->GetAttributeNormalized(CGAS_Tags::Attribute::Vital::Health, HealthRatio))
	{
		// Works transparently for both FullGAS (ASC + VitalSet) and SimGAS (USGAS_NPCComponent)
	}
}

// One-line stateless queries via UCGAS_AttributeLibrary:
bool IsTargetHungryOrDead(AActor* TargetActor)
{
	if (!TargetActor) return false;
	return UCGAS_AttributeLibrary::HasStateTag(TargetActor, CGAS_Tags::State::Dead)
		|| UCGAS_AttributeLibrary::HasStateTag(TargetActor, CGAS_Tags::Sim::State::Hungry);
}

// Reactive subscription pattern (safe against target GC):
void BindToTargetAttributes(AActor* TargetActor, TWeakInterfacePtr<ICGAS_AttributeSource>& OutWeakSource, FDelegateHandle& OutHandle)
{
	const TScriptInterface<ICGAS_AttributeSource> Source = UCGAS_AttributeLibrary::FindAttributeSource(TargetActor);
	if (!Source.GetInterface()) return;

	OutWeakSource = Source.GetObject();
	OutHandle = Source->GetOnAttributeChangedNative().AddLambda([](FGameplayTag AttrId, float NewValue)
	{
		if (AttrId == CGAS_Tags::Attribute::Vital::Health)
		{
			// React to health update
		}
	});
}
```

> **Note on Damage / Healing Writes**: `ICGAS_AttributeSource` is intentionally a read & observation port. To deal damage or apply healing to FullGAS targets from external combat modules, apply a `UGameplayEffect` (such as `UCGAS_GameplayEffect_Damage` or `UCGAS_GameplayEffect_Healing`) with `CGAS_Tags::SetByCaller::Damage` / `CGAS_Tags::SetByCaller::Healing` on server authority so armor mitigation, shields, critical hits, and replicated death tags execute through the authoritative GAS pipeline.

---

## 4. SaveGame & Cross-Backend Persistence (`UCGAS_SaveGame`)

Use `UCGAS_SaveGame` and `FCGAS_AttributeSnapshot` (`SaveGame/CGAS_SaveGame.h`) to capture and restore both FullGAS and SimGAS state across save/load cycles or server travel.

Core persistence invariants (`UCGAS_SaveGame::LatestSaveVersion = 3`, validated via `IsSaveVersionValid()`):
1. **FullGAS (`BaseAttributeValues` + `PersistentEffects`)**: Captures `BaseValue` only (never `CurrentValue`) so temporary buffs are never baked into permanent saves, plus persistent GameplayEffects (`FCGAS_PersistentEffectEntry`: `EffectClassPath`, `EffectLevel`, `StackCount`, `RemainingDuration`, `SetByCallerMagnitudes`, captured/restored via `CapturePersistentEffectsFromASC` / `ApplyPersistentEffectsToASC`). Restores `Max*` attributes before dependent current values on server authority.
2. **SimGAS (`SimStatValues` + `SimStateTags` + `LastSimTime`)**: Stores `FGameplayTag` maps/arrays rather than raw 64-bit bitmasks (`FSGAS_TagMask`), so reordering or deprecating bits in `USGAS_TagRegistry` never corrupts existing saves.
3. **Typed Save Entries (`FCGAS_SaveEntry::EntryType`)**: Uses `ECGAS_SaveEntryType` (`Player`, `SimNPC`, `Unknown` for legacy entries) so single-entry player fallback never misapplies an NPC snapshot to a player.

### 4.1 Embedding `FCGAS_AttributeSnapshot` in a Project SaveGame

Project save containers (e.g., `UC_SaveGame`) can embed `FCGAS_AttributeSnapshot` directly and call the static low-level capture/apply APIs:

```cpp
#include "SaveGame/CGAS_SaveGame.h"
#include "AbilitySystemComponent.h"
#include "Components/SGAS_NPCComponent.h"

// FullGAS capture & restore (Server authority):
void SaveAndRestoreFullGAS(UAbilitySystemComponent* ASC, FCGAS_AttributeSnapshot& InOutSnapshot)
{
	if (!ASC) return;

	if (UCGAS_SaveGame::CaptureFromASC(ASC, InOutSnapshot))
	{
		// Serialize InOutSnapshot inside your project USaveGame
	}

	// On load (Server authority):
	UCGAS_SaveGame::ApplyToASC(ASC, InOutSnapshot);
}

// SimGAS capture & restore (Tag-name decoupled, Server authority):
void SaveAndRestoreSimNPC(USGAS_NPCComponent* NPCComp, FCGAS_AttributeSnapshot& InOutSnapshot)
{
	if (!NPCComp) return;

	if (UCGAS_SaveGame::CaptureFromSimComponent(NPCComp, InOutSnapshot))
	{
		// Serialize InOutSnapshot (SimStatValues, SimStateTags, LastSimTime)
	}

	// On load (rebuilds 64-bit TagMask from current USGAS_TagRegistry and degrades deprecated tags):
	UCGAS_SaveGame::ApplyToSimComponent(NPCComp, InOutSnapshot);
}
```

### 4.2 Standalone `UCGAS_SaveGame` (Single-Target & World Batch Operations)

`UCGAS_SaveGame` also provides ready-to-use `USaveGame` slot I/O and world-wide player capture/restore:

```cpp
#include "SaveGame/CGAS_SaveGame.h"

// Batch save all players + world SimTime on Server:
void SaveWorldCoreGASState(const UObject* WorldContextObject, const FString& SlotName)
{
	UCGAS_SaveGame* SaveObj = UCGAS_SaveGame::LoadFromSlot(SlotName, 0, /*bCreateIfMissing=*/true);
	if (!SaveObj) return;

	SaveObj->CaptureFromWorld(WorldContextObject);
	SaveObj->SaveToSlot(SlotName, 0);
}

// Single-target PlayerController / NPCComponent operations:
void SaveAndRestoreSinglePlayer(UCGAS_SaveGame* SaveObj, APlayerController* PC)
{
	if (!SaveObj || !PC) return;
	SaveObj->CaptureFromPlayerController(PC);
	SaveObj->ApplyToPlayerController(PC, /*bAllowSingleEntryFallback=*/false);
}

void SaveAndRestoreSingleNPC(UCGAS_SaveGame* SaveObj, USGAS_NPCComponent* NPCComp)
{
	if (!SaveObj || !NPCComp) return;
	SaveObj->CaptureFromNPCComponent(NPCComp);
	SaveObj->ApplyToNPCComponent(NPCComp);
}

void RestoreWorldCoreGASState(const UObject* WorldContextObject, const FString& SlotName)
{
	const UCGAS_SaveGame* SaveObj = UCGAS_SaveGame::LoadFromSlot(SlotName, 0, /*bCreateIfMissing=*/false);
	if (!SaveObj) return;
	SaveObj->ApplyToWorld(WorldContextObject, /*bAllowSingleEntryFallback=*/false);
}
```

---

## 5. Editor Workbench Extension (`ICoreGASEditorModule` & `ICGAS_CharacterEditorSectionProvider`)

External **Editor** modules can inject dedicated configuration tabs directly into `SCGAS_CharacterWorkbench` without adding dependencies from `CoreGASEditor` to business plugins.

- **`ICoreGASEditorModule`** (`CoreGASEditor.h`): Provides `RegisterCharacterEditorSection`, `UnregisterCharacterEditorSection`, `GetCharacterEditorSections`, `OnCharacterEditorSectionsChanged`, `OnCharacterWorkbenchLanguageChanged`, and `OpenCharacterWorkbench(Asset, InitialSectionId)`.
- **`ICGAS_CharacterEditorSectionProvider`** (`Workbench/CGAS_CharacterEditorSectionProvider.h`): Defines navigation group (`ECGAS_WorkbenchNavGroup`), mode visibility (`ECGAS_SectionVisibility::Always` / `FullGASOnly` / `SimNPCOnly`), status badge (`GetStatus`), section Slate UI (`BuildSectionWidget`), and optional cross-asset validation (`ValidateSection`).
- **`TCGAS_AssociatedAssetSectionProvider<TAssetClass>`**: Generic ready-to-use base template for any associated `UDataAsset` subclass; automatically wires `CGAS_CharacterEditorUI::MakeAssociatedDataAssetSectionWidget` (asset picker, scope selector, one-click `DA_<Char>_<Type>` creation, inline `IDetailsView`, and toolkit save tracking via `FCGAS_CharacterEditorSectionContext`).

```cpp
#include "CoreGASEditor.h"
#include "Workbench/CGAS_CharacterEditorSectionProvider.h"

class FMyInventoryCharacterSectionProvider final : public TCGAS_AssociatedAssetSectionProvider<UMyInventoryPreset>
{
public:
	static FName StaticSectionId() { return TEXT("MyInventorySection"); }

	virtual FName GetSectionId() const override { return StaticSectionId(); }
	virtual FText GetDisplayName() const override { return NSLOCTEXT("MyInventoryEd", "SectionTitle", "Inventory Loadout"); }
	virtual ECGAS_WorkbenchNavGroup GetNavGroup() const override { return ECGAS_WorkbenchNavGroup::GameplayExtensions; }
	virtual ECGAS_SectionVisibility GetVisibilityMode() const override { return ECGAS_SectionVisibility::Always; }
	virtual int32 GetSortOrder() const override { return 20; }
};

// In FMyInventoryEditorModule::StartupModule():
void FMyInventoryEditorModule::StartupModule()
{
	if (ICoreGASEditorModule::IsAvailable())
	{
		ICoreGASEditorModule::Get().RegisterCharacterEditorSection(MakeShared<FMyInventoryCharacterSectionProvider>());
	}
}

// In FMyInventoryEditorModule::ShutdownModule():
void FMyInventoryEditorModule::ShutdownModule()
{
	if (ICoreGASEditorModule::IsAvailable())
	{
		ICoreGASEditorModule::Get().UnregisterCharacterEditorSection(FMyInventoryCharacterSectionProvider::StaticSectionId());
	}
}
```
