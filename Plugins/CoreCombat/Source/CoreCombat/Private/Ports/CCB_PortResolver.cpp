// Copyright Epic Games, Inc. All Rights Reserved.

#include "Ports/CCB_PortResolver.h"
#include "GameFramework/Actor.h"
#include "Components/ActorComponent.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogCCBPorts, Log, All);

ICCB_StatModifierSource* FCCB_PortResolver::ResolveStatSource(UObject* Target, int32 ExpectedVersion)
{
	if (!Target) return nullptr;
	ICCB_StatModifierSource* Port = Cast<ICCB_StatModifierSource>(Target);
	if (!Port)
	{
		if (const AActor* Actor = Cast<AActor>(Target))
		{
			for (UActorComponent* Comp : Actor->GetComponents())
			{
				if (Comp && (Port = Cast<ICCB_StatModifierSource>(Comp)) != nullptr) break;
			}
		}
	}
	if (!Port) return nullptr;
	if (Port->GetPortVersion() != ExpectedVersion)
	{
		UE_LOG(LogCCBPorts, Error, TEXT("[CCB Port A] Version mismatch on %s: Expected %d, Got %d"),
			*Target->GetName(), ExpectedVersion, Port->GetPortVersion());
		return nullptr;
	}
	return Port;
}

ICCB_DamageReceiver* FCCB_PortResolver::ResolveDamageReceiver(UObject* Target, int32 ExpectedVersion)
{
	if (!Target) return nullptr;
	ICCB_DamageReceiver* Port = Cast<ICCB_DamageReceiver>(Target);
	if (!Port)
	{
		if (const AActor* Actor = Cast<AActor>(Target))
		{
			for (UActorComponent* Comp : Actor->GetComponents())
			{
				if (Comp && (Port = Cast<ICCB_DamageReceiver>(Comp)) != nullptr) break;
			}
		}
	}
	if (!Port) return nullptr;
	if (Port->GetPortVersion() != ExpectedVersion)
	{
		UE_LOG(LogCCBPorts, Error, TEXT("[CCB Port B] Version mismatch on %s: Expected %d, Got %d"),
			*Target->GetName(), ExpectedVersion, Port->GetPortVersion());
		return nullptr;
	}
	return Port;
}

ICCB_CombatResourceProvider* FCCB_PortResolver::ResolveResourceProvider(UObject* Target, int32 ExpectedVersion)
{
	if (!Target) return nullptr;
	ICCB_CombatResourceProvider* Port = Cast<ICCB_CombatResourceProvider>(Target);
	if (!Port)
	{
		if (const AActor* Actor = Cast<AActor>(Target))
		{
			for (UActorComponent* Comp : Actor->GetComponents())
			{
				if (Comp && (Port = Cast<ICCB_CombatResourceProvider>(Comp)) != nullptr) break;
			}
		}
	}
	if (!Port) return nullptr;
	if (Port->GetPortVersion() != ExpectedVersion)
	{
		UE_LOG(LogCCBPorts, Error, TEXT("[CCB Port C] Version mismatch on %s: Expected %d, Got %d"),
			*Target->GetName(), ExpectedVersion, Port->GetPortVersion());
		return nullptr;
	}
	return Port;
}

ICCB_HitReactionReceiver* FCCB_PortResolver::ResolveHitReactionReceiver(UObject* Target, int32 ExpectedVersion)
{
	if (!Target) return nullptr;
	ICCB_HitReactionReceiver* Port = Cast<ICCB_HitReactionReceiver>(Target);
	if (!Port)
	{
		if (const AActor* Actor = Cast<AActor>(Target))
		{
			for (UActorComponent* Comp : Actor->GetComponents())
			{
				if (Comp && (Port = Cast<ICCB_HitReactionReceiver>(Comp)) != nullptr) break;
			}
		}
	}
	if (!Port) return nullptr;
	if (Port->GetPortVersion() != ExpectedVersion)
	{
		UE_LOG(LogCCBPorts, Error, TEXT("[CCB Port D] Version mismatch on %s: Expected %d, Got %d"),
			*Target->GetName(), ExpectedVersion, Port->GetPortVersion());
		return nullptr;
	}
	return Port;
}

ICCB_CombatEventListener* FCCB_PortResolver::ResolveCombatEventListener(UObject* Target, int32 ExpectedVersion)
{
	if (!Target) return nullptr;
	ICCB_CombatEventListener* Port = Cast<ICCB_CombatEventListener>(Target);
	if (!Port)
	{
		if (const AActor* Actor = Cast<AActor>(Target))
		{
			for (UActorComponent* Comp : Actor->GetComponents())
			{
				if (Comp && (Port = Cast<ICCB_CombatEventListener>(Comp)) != nullptr) break;
			}
		}
	}
	if (!Port) return nullptr;
	if (Port->GetPortVersion() != ExpectedVersion)
	{
		UE_LOG(LogCCBPorts, Error, TEXT("[CCB Port E] Version mismatch on %s: Expected %d, Got %d"),
			*Target->GetName(), ExpectedVersion, Port->GetPortVersion());
		return nullptr;
	}
	return Port;
}
