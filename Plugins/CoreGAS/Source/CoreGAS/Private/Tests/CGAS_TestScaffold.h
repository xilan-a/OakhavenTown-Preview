// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/Guid.h"
#include "UObject/Package.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Components/CGAS_AbilitySystemComponent.h"

/**
 * RAII Scope helper for managing ephemeral UWorld instances in Automation Tests.
 */
class FCGAS_TestWorldScope
{
public:
	explicit FCGAS_TestWorldScope(EWorldType::Type InWorldType = EWorldType::Game, bool bInInformEngineOfWorld = false)
		: bInformEngineOfWorld(bInInformEngineOfWorld)
	{
		World = UWorld::CreateWorld(InWorldType, bInformEngineOfWorld);
	}

	~FCGAS_TestWorldScope()
	{
		if (World)
		{
			World->DestroyWorld(bInformEngineOfWorld);
			World = nullptr;
		}
	}

	UWorld* GetWorld() const { return World; }
	operator UWorld*() const { return World; }
	bool IsValid() const { return World != nullptr; }

	FCGAS_TestWorldScope(const FCGAS_TestWorldScope&) = delete;
	FCGAS_TestWorldScope& operator=(const FCGAS_TestWorldScope&) = delete;

private:
	UWorld* World = nullptr;
	bool bInformEngineOfWorld = false;
};

/**
 * Bundled test context for an Actor with an initialized ASC and AttributeSet.
 */
struct FCGAS_TestActorWithASC
{
	AActor* OwnerActor = nullptr;
	UCGAS_AbilitySystemComponent* ASC = nullptr;
	UCGAS_AttributeSet* AttributeSet = nullptr;

	bool IsValid() const { return OwnerActor && ASC; }
};

/**
 * Bundled test context for an Actor with an initialized ASC and modular V2 AttributeSets.
 */
struct FCGAS_TestModularActorWithASC
{
	AActor* OwnerActor = nullptr;
	UCGAS_AbilitySystemComponent* ASC = nullptr;
	UCGAS_VitalSet* VitalSet = nullptr;
	UCGAS_MetaSet* MetaSet = nullptr;
	UCGAS_ResourceSet* ResourceSet = nullptr;
	UCGAS_CombatSet* CombatSet = nullptr;
	UCGAS_MovementSet* MovementSet = nullptr;

	bool IsValid() const { return OwnerActor && ASC && VitalSet && MetaSet; }
};

/**
 * Suite of factory utilities for CoreGAS automated test scaffolding.
 */
class FCGAS_TestScaffold
{
public:
	/** Generates a globally unique transient package name to prevent cross-run package collisions. */
	static FString MakeUniqueTransientPackageName(const TCHAR* Prefix)
	{
		const TCHAR* SafePrefix = (Prefix && *Prefix) ? Prefix : TEXT("CGAS_Test");
		return FString::Printf(TEXT("/Engine/Transient/%s_%s"), SafePrefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	/** Spawns a basic authoritative Actor with an initialized ASC and optional AttributeSet. */
	static FCGAS_TestActorWithASC CreateActorWithASC(UWorld* World, bool bAddAttributeSet = true)
	{
		FCGAS_TestActorWithASC Context;
		if (!World) return Context;

		Context.OwnerActor = World->SpawnActor<AActor>();
		if (!Context.OwnerActor) return Context;
		Context.OwnerActor->SetRole(ROLE_Authority);

		Context.ASC = NewObject<UCGAS_AbilitySystemComponent>(Context.OwnerActor);
		if (!Context.ASC) return Context;

		Context.OwnerActor->AddOwnedComponent(Context.ASC);
		Context.ASC->RegisterComponent();
		Context.ASC->InitAbilityActorInfo(Context.OwnerActor, Context.OwnerActor);

		if (bAddAttributeSet)
		{
			Context.AttributeSet = NewObject<UCGAS_AttributeSet>(Context.OwnerActor);
			if (Context.AttributeSet)
			{
				Context.ASC->AddAttributeSetSubobject(Context.AttributeSet);
			}
		}

		return Context;
	}

	/** Spawns an authoritative Actor with an initialized ASC and modular AttributeSets (VitalSet + MetaSet + optional sets). */
	static FCGAS_TestModularActorWithASC CreateActorWithModularSets(
		UWorld* World,
		bool bAddResource = true,
		bool bAddCombat = true,
		bool bAddMovement = false)
	{
		FCGAS_TestModularActorWithASC Context;
		if (!World) return Context;

		Context.OwnerActor = World->SpawnActor<AActor>();
		if (!Context.OwnerActor) return Context;
		Context.OwnerActor->SetRole(ROLE_Authority);

		Context.ASC = NewObject<UCGAS_AbilitySystemComponent>(Context.OwnerActor);
		if (!Context.ASC) return Context;

		Context.OwnerActor->AddOwnedComponent(Context.ASC);
		Context.ASC->RegisterComponent();
		Context.ASC->InitAbilityActorInfo(Context.OwnerActor, Context.OwnerActor);

		Context.VitalSet = NewObject<UCGAS_VitalSet>(Context.OwnerActor);
		if (Context.VitalSet) Context.ASC->AddAttributeSetSubobject(Context.VitalSet);

		Context.MetaSet = NewObject<UCGAS_MetaSet>(Context.OwnerActor);
		if (Context.MetaSet) Context.ASC->AddAttributeSetSubobject(Context.MetaSet);

		if (bAddResource)
		{
			Context.ResourceSet = NewObject<UCGAS_ResourceSet>(Context.OwnerActor);
			if (Context.ResourceSet) Context.ASC->AddAttributeSetSubobject(Context.ResourceSet);
		}

		if (bAddCombat)
		{
			Context.CombatSet = NewObject<UCGAS_CombatSet>(Context.OwnerActor);
			if (Context.CombatSet) Context.ASC->AddAttributeSetSubobject(Context.CombatSet);
		}

		if (bAddMovement)
		{
			Context.MovementSet = NewObject<UCGAS_MovementSet>(Context.OwnerActor);
			if (Context.MovementSet) Context.ASC->AddAttributeSetSubobject(Context.MovementSet);
		}

		return Context;
	}

	/** Spawns a transient CharacterClassInfo asset in memory. */
	static UCGAS_CharacterClassInfo* CreateTransientClassInfo(UObject* Outer = nullptr)
	{
		UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
		return NewObject<UCGAS_CharacterClassInfo>(EffectiveOuter);
	}

	/** Spawns a transient StatRegistry asset in memory. */
	static USGAS_StatRegistry* CreateTransientStatRegistry(UObject* Outer = nullptr)
	{
		UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
		return NewObject<USGAS_StatRegistry>(EffectiveOuter);
	}

	/** Spawns a transient TagRegistry asset in memory. */
	static USGAS_TagRegistry* CreateTransientTagRegistry(UObject* Outer = nullptr)
	{
		UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
		return NewObject<USGAS_TagRegistry>(EffectiveOuter);
	}

	/** Attaches and registers a USGAS_NPCComponent to the given Actor. */
	static USGAS_NPCComponent* AddSimNPCComponent(AActor* OwnerActor)
	{
		if (!OwnerActor) return nullptr;

		USGAS_NPCComponent* Component = NewObject<USGAS_NPCComponent>(OwnerActor);
		if (!Component) return nullptr;

		OwnerActor->AddOwnedComponent(Component);
		Component->RegisterComponent();
		return Component;
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS
