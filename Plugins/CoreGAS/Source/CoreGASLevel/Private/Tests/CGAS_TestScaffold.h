// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "UObject/Package.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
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
	FCGAS_TestWorldScope(EWorldType::Type InWorldType = EWorldType::Game)
	{
		World = UWorld::CreateWorld(InWorldType, false);
	}

	~FCGAS_TestWorldScope()
	{
		if (World)
		{
			World->DestroyWorld(false);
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
};

/**
 * Bundled test context for an Actor with an initialized ASC and optional modular or legacy AttributeSets.
 */
struct FCGAS_TestActorWithASC
{
	AActor* OwnerActor = nullptr;
	UCGAS_AbilitySystemComponent* ASC = nullptr;
	UCGAS_AttributeSet* AttributeSet = nullptr;
	UCGAS_VitalSet* VitalSet = nullptr;
	UCGAS_MetaSet* MetaSet = nullptr;
	UCGAS_ResourceSet* ResourceSet = nullptr;
	UCGAS_CombatSet* CombatSet = nullptr;
	UCGAS_MovementSet* MovementSet = nullptr;

	bool IsValid() const { return OwnerActor && ASC; }
};

/**
 * Suite of factory utilities for CoreGASLevel automated test scaffolding (aligned with CoreGAS test scaffold).
 */
class FCGAS_TestScaffold
{
public:
	/** Spawns an authoritative Actor with initialized ASC and modular Vital/Meta/Resource/Combat/Movement sets. */
	static FCGAS_TestActorWithASC CreateActorWithModularASC(UWorld* World)
	{
		FCGAS_TestActorWithASC Context = CreateActorWithASC(World, false);
		if (!Context.IsValid()) return Context;

		Context.VitalSet = NewObject<UCGAS_VitalSet>(Context.OwnerActor);
		Context.MetaSet = NewObject<UCGAS_MetaSet>(Context.OwnerActor);
		Context.ResourceSet = NewObject<UCGAS_ResourceSet>(Context.OwnerActor);
		Context.CombatSet = NewObject<UCGAS_CombatSet>(Context.OwnerActor);
		Context.MovementSet = NewObject<UCGAS_MovementSet>(Context.OwnerActor);

		if (Context.VitalSet) Context.ASC->AddAttributeSetSubobject(Context.VitalSet);
		if (Context.MetaSet) Context.ASC->AddAttributeSetSubobject(Context.MetaSet);
		if (Context.ResourceSet) Context.ASC->AddAttributeSetSubobject(Context.ResourceSet);
		if (Context.CombatSet) Context.ASC->AddAttributeSetSubobject(Context.CombatSet);
		if (Context.MovementSet) Context.ASC->AddAttributeSetSubobject(Context.MovementSet);
		Context.ASC->BindAttributeSourceDelegates();

		return Context;
	}

	/** Spawns a basic authoritative Actor with an initialized ASC and optional legacy AttributeSet. */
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

	static UCGAS_CharacterClassInfo* CreateTransientClassInfo(UObject* Outer = nullptr)
	{
		UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
		return NewObject<UCGAS_CharacterClassInfo>(EffectiveOuter);
	}

	static USGAS_StatRegistry* CreateTransientStatRegistry(UObject* Outer = nullptr)
	{
		UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
		return NewObject<USGAS_StatRegistry>(EffectiveOuter);
	}

	static USGAS_TagRegistry* CreateTransientTagRegistry(UObject* Outer = nullptr)
	{
		UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
		return NewObject<USGAS_TagRegistry>(EffectiveOuter);
	}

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
