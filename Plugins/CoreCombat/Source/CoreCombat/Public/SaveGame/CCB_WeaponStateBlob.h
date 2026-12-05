// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "CCB_WeaponStateBlob.generated.h"

struct FCCB_WeaponPublicState;
struct FCCB_WeaponPrivateState;

constexpr uint32 CCB_WEAPON_BLOB_MAGIC = 0x43434257; // 'CCBW'

/**
 * Byte-stable, versioned serialized archive for persistent storage and migrations.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponStateBlob
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Serialization")
	uint8 SchemaVersion = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Serialization")
	TArray<uint8> RawBytes;

	static FCCB_WeaponStateBlob ExportFrom(
		const FCCB_WeaponPublicState& PublicState,
		const FCCB_WeaponPrivateState& PrivateState);

	static bool ImportTo(
		const FCCB_WeaponStateBlob& Blob,
		FCCB_WeaponPublicState& OutPublicState,
		FCCB_WeaponPrivateState& OutPrivateState,
		FString& OutErrorReport);
};
