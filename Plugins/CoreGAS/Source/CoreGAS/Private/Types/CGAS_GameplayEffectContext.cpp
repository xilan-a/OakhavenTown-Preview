// Copyright Cooker. All Rights Reserved.

#include "Types/CGAS_GameplayEffectContext.h"

bool FCGAS_GameplayEffectContext::NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess)
{
	bool bSuperSuccess = true;
	Super::NetSerialize(Ar, Map, bSuperSuccess);

	uint8 RepBits = 0;
	if (Ar.IsSaving())
	{
		if (bIsCriticalHit) RepBits |= 1 << 0;
		if (UnmitigatedDamage != 0.0f) RepBits |= 1 << 1;
		if (MitigatedDamage != 0.0f) RepBits |= 1 << 2;
		if (ShieldAbsorbed != 0.0f) RepBits |= 1 << 3;
		if (OldHealth != 0.0f) RepBits |= 1 << 4;
		if (NewHealth != 0.0f) RepBits |= 1 << 5;
	}

	Ar.SerializeBits(&RepBits, 6);

	if (Ar.IsLoading())
	{
		bIsCriticalHit = (RepBits & (1 << 0)) != 0;
	}

	if (RepBits & (1 << 1)) Ar << UnmitigatedDamage;
	else if (Ar.IsLoading()) UnmitigatedDamage = 0.0f;

	if (RepBits & (1 << 2)) Ar << MitigatedDamage;
	else if (Ar.IsLoading()) MitigatedDamage = 0.0f;

	if (RepBits & (1 << 3)) Ar << ShieldAbsorbed;
	else if (Ar.IsLoading()) ShieldAbsorbed = 0.0f;

	if (RepBits & (1 << 4)) Ar << OldHealth;
	else if (Ar.IsLoading()) OldHealth = 0.0f;

	if (RepBits & (1 << 5)) Ar << NewHealth;
	else if (Ar.IsLoading()) NewHealth = 0.0f;

	bOutSuccess = bSuperSuccess && !Ar.IsError();
	return bOutSuccess;
}

FCGAS_GameplayEffectContext* FCGAS_GameplayEffectContext::ExtractEffectContext(FGameplayEffectContextHandle Handle)
{
	FGameplayEffectContext* BaseEffectContext = Handle.Get();
	if (!BaseEffectContext) return nullptr;
	if (BaseEffectContext->GetScriptStruct()->IsChildOf(FCGAS_GameplayEffectContext::StaticStruct()))
	{
		return static_cast<FCGAS_GameplayEffectContext*>(BaseEffectContext);
	}
	return nullptr;
}
