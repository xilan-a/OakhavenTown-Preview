# CoreCombat (CCB) — Gameplay Ability System (GAS) Bridge Guide

## Overview

`CoreCombat` (`Source/CoreCombat`) is intentionally **100% decoupled from `GameplayAbilities`, `GameplayTasks`, and `CoreGAS`**. It executes weapon state machines, client prediction (`FCCB_PredictionLedger`), lag-compensated hitscan/ballistics (`UCCB_LagCompensationSubsystem`), and deterministic damage/armor math (`FCCB_DamageCalculator`) without requiring an `UAbilitySystemComponent` (ASC).

When integrating `CoreCombat` into a project that uses GAS (or `CoreGAS`), bridge the two systems in your game module (or a dedicated bridge component) using **Hexagonal Ports (Ports B, C, D)** and **`UCCB_EffectModuleBase`**.

---

## 1. Bridging Port B: `ICCB_DamageReceiver` -> GAS `UAttributeSet`

When `UCCB_DirectDamageEffectModule` (or a melee/projectile impact) hits an Actor, `FCCB_PortResolver` resolves `ICCB_DamageReceiver` on the target Actor or its components and calls `ReceiveDamage(const FCCB_DamagePacket& Packet)`.

### Example: Authoritative GAS Damage & Armor Mitigation

Use `FCCB_DamageCalculator::CalculateMitigatedDamage` (`#include "Solvers/CCB_DamageCalculation.h"`) to compute armor-mitigated damage, then apply it to your `UAttributeSet` (or via a `UGameplayEffectSpec`):

```cpp
#include "Ports/CCB_PortB_Damage.h"
#include "Solvers/CCB_DamageCalculation.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "CM/Runtime/Components/CGAS_AbilitySystemComponent.h"
#include "AM/Full/CGAS_AttributeSet.h"

FCCB_DamageResult AMyGASCharacter::ReceiveDamage(const FCCB_DamagePacket& Packet)
{
	FCCB_DamageResult Result;
	if (!HasAuthority() || !CoreAttributeSet || CoreAttributeSet->GetHealth() <= 0.0f) return Result;

	// 1. Validate PvP / Friendly Fire rules via UCCB_RulesetSubsystem
	if (const UCCB_RulesetSubsystem* RulesetSub = UCCB_RulesetSubsystem::Get(GetWorld()))
	{
		const AActor* InstigatorActor = Cast<AActor>(Packet.Instigator.Get());
		if (InstigatorActor && !RulesetSub->CanApplyDamage(InstigatorActor, this)) return Result;
	}

	// 2. Compute armor-mitigated damage using CoreCombat's deterministic solver
	const float CurrentArmor = GetConfiguredArmor();
	const float MitigatedDamage = FCCB_DamageCalculator::CalculateMitigatedDamage(
		Packet.Amount,
		/*DamageScale=*/ 1.0f,
		CurrentArmor);

	// 3. Deduct health on the authoritative AttributeSet
	const float OldHP = CoreAttributeSet->GetHealth();
	const float NewHP = FMath::Max(0.0f, OldHP - MitigatedDamage);
	CoreAttributeSet->SetHealth(NewHP);

	// 4. Populate FCCB_DamageResult for hit markers, telemetry, and kill confirmation
	Result.bApplied = true;
	Result.ActualDamage = MitigatedDamage;
	Result.bKilled = (NewHP <= 0.0f);

	// 5. Forward poise damage to UCCB_HitReactionComponent if present
	if (Packet.PoiseDamage > 0.0f && HitReactionComponent)
	{
		HitReactionComponent->ApplyPoiseDamage(Packet.PoiseDamage);
	}

	return Result;
}
```

> **Reference Implementation:** See `ACCB_GASCombatDummy` in `Plugins/CoreCombat/Source/CoreCombatLevel/Public/Actors/CCB_GASCombatDummy.h` and `Private/Actors/CCB_GASCombatDummy.cpp`.

---

## 2. Bridging Port C: `ICCB_CombatResourceProvider` -> GAS Stamina / Mana & `NormalInventory`

`CoreCombat` separates **Magazine/Reserve Ammo** (typically backed by `NormalInventory` via `UCCB_InventoryResourceBridge`) from **Action Resources** like Stamina, Energy, or Mana (Port C `ICCB_CombatResourceProvider` in `Ports/CCB_PortC_Resource.h`).

To back Stamina costs (e.g., melee swings, sprinting, hold-breath, guard stamina drain) with a GAS Attribute:

1. Implement `ICCB_CombatResourceProvider` on your Character or a bridge component.
2. In `CanAfford(ResourceTag, CostAmount)`, query your ASC's attribute value (e.g., `ASC->GetNumericAttribute(UMyAttributeSet::GetStaminaAttribute()) >= CostAmount`).
3. In `CommitCost(ResourceTag, CostAmount)`, deduct the attribute value and return a valid `FCCB_ResourceReceipt`.
4. In `RollbackCost(const FCCB_ResourceReceipt& Receipt)`, restore `Receipt.AmountCommitted` if a predicted action is rejected by the server.

---

## 3. Bridging Port D: `ICCB_ActionGatingPort` -> ASC Owned Gameplay Tags

`UCCB_CombatComponent` checks `UCCB_StateTagsComponent` and `ICCB_ActionGatingPort` (`Ports/CCB_PortD_Gating.h`) to determine if firing, aiming, or reloading is blocked (e.g., `CCB.State.Dead`, `CCB.State.Stunned`, `CCB.State.PoiseBroken`).

To synchronize GAS Loose/Effect GameplayTags with `CoreCombat`:
- **Option A (Port D Implementation):** Implement `ICCB_ActionGatingPort` on your Character and forward tag queries to `AbilitySystemComponent->HasMatchingGameplayTag(...)` / `HasAnyMatchingGameplayTags(...)`.
- **Option B (`UCCB_StateTagsComponent` Mirroring):** Register an `RegisterGenericGameplayTagEvent()` callback on your ASC and mirror relevant `CCB.State.*` tags into `UCCB_StateTagsComponent`.

---

## 4. Custom `UGameplayEffect` Application via `UCCB_EffectModuleBase`

If your project prefers applying damage, buffs, or elemental debuffs through full `UGameplayEffect` specs rather than `ICCB_DamageReceiver`:

1. Subclass `UCCB_EffectModuleBase` (`#include "Modules/CCB_AttackModules.h"`) in your game module (which depends on both `CoreCombat` and `GameplayAbilities`).
2. Expose a `UPROPERTY(EditDefaultsOnly, Category = "GAS") TSubclassOf<UGameplayEffect> GameplayEffectClass;` and `FGameplayTag SetByCallerDamageTag;`.
3. Override `ApplyEffects(const FCCB_AttackContext& Context, const TArray<FCCB_ValidatedHit>& Hits, FCCB_AttackResult& InOutResult) const`:
   - Resolve the source and target `UAbilitySystemComponent` via `UAbilitySystemGlobals::GetAbilitySystemComponentFromActor`.
   - Construct an `FGameplayEffectContextHandle`, populate the `FHitResult`, assign the SetByCaller magnitude (`Context.AttackDefinition->BaseDamage`), and apply the spec on the server.
4. Assign your custom `UCCB_EffectModuleBase` subclass to `UCCB_AttackDefinition::EffectModules` in the editor.
