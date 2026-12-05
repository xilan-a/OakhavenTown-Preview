// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "Ports/CCB_PortVersions.h"
#include "CCB_PortB_Damage.generated.h"

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_PortHitInfo
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Hit")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Hit")
	FVector ImpactPoint = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Hit")
	FVector Normal = FVector::UpVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Hit")
	FVector ImpactNormal = FVector::UpVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Hit")
	FName BoneName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Hit")
	float Distance = 0.0f;
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DamagePacket
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	float Amount = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage", meta = (Categories = "CCB.Damage"))
	FGameplayTag DamageTypeTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage", meta = (Categories = "CCB.Zone,CoreCombat.HitRegion,CCB.Damage.Zone"))
	FGameplayTag ZoneTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage", meta = (Categories = "CCB.Damage,CoreCombat.Damage"))
	FGameplayTagContainer DamageTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage", meta = (Categories = "CCB,CoreCombat"))
	FGameplayTagContainer PayloadTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	TWeakObjectPtr<UObject> Instigator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	TWeakObjectPtr<UObject> Causer;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	FCCB_PortHitInfo RepresentativeHit;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	int32 HitCountInPacket = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	bool bHeadshotAny = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	bool bRegionMultiplierAlreadyApplied = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	int32 ShotId = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	int32 RandomSeed = 0;
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DamageResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	bool bApplied = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	float ActualDamage = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	bool bKilled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	bool bShieldBroken = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	bool bArmorHit = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage")
	bool bCritical = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Damage", meta = (Categories = "CCB,CoreCombat"))
	FGameplayTagContainer ResultTags;
};

UINTERFACE(BlueprintType, meta=(CannotImplementInterfaceInBlueprint))
class CORECOMBAT_API UCCB_DamageReceiver : public UInterface
{
	GENERATED_BODY()
};

class CORECOMBAT_API ICCB_DamageReceiver
{
	GENERATED_BODY()

public:
	virtual int32 GetPortVersion() const { return CCB_Ports::PortB_Damage_Version; }
	virtual FCCB_DamageResult ReceiveDamage(const FCCB_DamagePacket& Packet) = 0;
};
