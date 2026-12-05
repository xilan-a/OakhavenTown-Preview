// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "HAL/CriticalSection.h"
#include "Templates/Atomic.h"
#include "CCB_StatTypes.generated.h"

UENUM(BlueprintType)
enum class ECCB_StatValueType : uint8
{
	Float = 0,
	Integer = 1
};

UENUM(BlueprintType)
enum class ECCB_StatCategory : uint8
{
	Damage = 0,
	FireAmmo = 1,
	Handling = 2,
	Movement = 3,
	Recoil = 4,
	Spread = 5,
	AcousticSuppression = 6,
	HitReaction = 7
};

UENUM(BlueprintType, meta=(Bitflags, UseEnumValuesAsMaskValuesInEditor="true"))
enum class ECCB_StatModifierOp : uint8
{
	None     = 0,
	Add      = 1 << 0,
	AddPct   = 1 << 1,
	Mul      = 1 << 2,
	Override = 1 << 3,
	All      = Add | AddPct | Mul | Override
};
ENUM_CLASS_FLAGS(ECCB_StatModifierOp);

UENUM(BlueprintType)
enum class ECCB_StatKey : uint8
{
	// Damage Group (10)
	Damage_Base = 0,
	Damage_HeadMult,
	Damage_LimbMult,
	Damage_RangeStart,
	Damage_RangeEnd,
	Damage_MinScale,
	Damage_Pen_Thickness,
	Damage_Pen_Loss,
	Damage_ArmorPierce,
	Explosion_Radius,

	// Fire & Ammo Group (7)
	Fire_Rpm,
	Fire_PelletCount,
	Fire_BurstInterval,
	Fire_ChargeTime,
	Fire_SpinUpTime,
	Ammo_MagSize,
	Ammo_PerShot,

	// Handling Group (5)
	Handling_ReloadSpeed,
	Handling_EquipSpeed,
	Handling_AdsSpeed,
	Handling_SprintToFireTime,
	Handling_MeleeSpeed,

	// Movement Group (3)
	Move_HipSpeedMult,
	Move_AdsSpeedMult,
	Move_SprintSpeedMult,

	// Recoil Group (6)
	Recoil_Vertical,
	Recoil_Horizontal,
	Recoil_Randomness,
	Recoil_Recovery,
	Recoil_FirstShotScale,
	Recoil_KickScale,

	// Spread Group (6)
	Spread_Hip,
	Spread_Ads,
	Spread_MovePenalty,
	Spread_AirPenalty,
	Spread_BloomPerShot,
	Spread_Recovery,

	// Noise & Suppression Group (2)
	Noise_Loudness,
	Suppression_Out,

	// Hit Reaction & Poise Group (4)
	Poise_Max,
	Poise_Recovery,
	Poise_DamageOut,
	Flinch_Resist,

	Count = 43,
	Invalid = 255
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_StatMetadata
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat",
		meta=(Categories="CCB.Stat"))
	FGameplayTag StatTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	ECCB_StatKey Key = ECCB_StatKey::Invalid;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	ECCB_StatCategory Category = ECCB_StatCategory::Damage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	ECCB_StatValueType ValueType = ECCB_StatValueType::Float;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	float DefaultValue = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	float MinValue = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	float MaxValue = 10000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat",
		meta=(Bitmask, BitmaskEnum="/Script/CoreCombat.ECCB_StatModifierOp"))
	uint8 AllowedOpsMask = static_cast<uint8>(ECCB_StatModifierOp::All);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	bool bAllowConditionalModifiers = true;

	bool IsOpAllowed(ECCB_StatModifierOp Op) const
	{
		return (AllowedOpsMask & static_cast<uint8>(Op)) != 0;
	}
};

/**
 * High-performance, O(1) static lookup registry for CCB combat stat metadata and dense indices.
 */
class CORECOMBAT_API FCCB_StatRegistry
{
public:
	static ECCB_StatKey TagToStatKey(const FGameplayTag& Tag);
	static FGameplayTag StatKeyToTag(ECCB_StatKey Key);
	static const FCCB_StatMetadata* GetMetadata(ECCB_StatKey Key);
	static const TArray<FCCB_StatMetadata>& GetDefaultCatalog();
	static bool IsDenseIndexValid(uint8 DenseIndex) { return DenseIndex < static_cast<uint8>(ECCB_StatKey::Count); }

private:
	static void EnsureInitialized();
	static FCriticalSection RegistryMutex;
	static TArray<FCCB_StatMetadata> DefaultEntries;
	static TMap<FGameplayTag, ECCB_StatKey> TagToKeyMap;
	static TAtomic<bool> bInitialized;
};

constexpr int32 CCB_STAT_KEY_COUNT = static_cast<int32>(ECCB_StatKey::Count);

/**
 * Modifier description representing external or attachment stat manipulations.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_StatModifier
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	FGuid SourceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	ECCB_StatKey Key = ECCB_StatKey::Invalid;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	ECCB_StatModifierOp Op = ECCB_StatModifierOp::Add;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	float Value = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	int32 Priority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat",
		meta=(Categories="CCB.State,CoreCombat.State"))
	FGameplayTag ConditionTag;

	bool operator==(const FCCB_StatModifier& Other) const
	{
		return SourceId == Other.SourceId && Key == Other.Key && Op == Other.Op &&
			FMath::IsNearlyEqual(Value, Other.Value) && Priority == Other.Priority && ConditionTag == Other.ConditionTag;
	}
};

/**
 * Query context passed to Port A modifier sources.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_StatQuery
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	TWeakObjectPtr<UObject> SourceObject;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat",
		meta=(Categories="CoreCombat.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat",
		meta=(Categories="CoreCombat.Weapon"))
	FGameplayTag ArchetypeTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat",
		meta=(Categories="CCB.Ammo"))
	FGameplayTag AmmoTag;
};

/**
 * Transient unclamped per-key accumulator cached by FCCB_StatResolver::ResolveStaticLayer
 * so EvaluateConditionalLayer combines static and conditional modifiers in one unified math pass.
 */
struct CORECOMBAT_API FCCB_StaticStatAccumulator
{
	float BaseValue = 0.0f;
	float SumAdd = 0.0f;
	float SumAddPct = 0.0f;
	float ProdMul = 1.0f;
	bool bHasOverride = false;
	float OverrideValue = 0.0f;
	int32 OverridePriority = MIN_int32;
	FGuid OverrideSourceId;
};

/**
 * Dense O(1) attribute array indexed by ECCB_StatKey.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DenseStatArray
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	TArray<float> Values;

	/** Transient unclamped static-layer accumulator cache populated by ResolveStaticLayer. */
	TArray<FCCB_StaticStatAccumulator> StaticLayerCache;
	bool bHasStaticLayerCache = false;

	FCCB_DenseStatArray()
	{
		Values.Init(0.0f, CCB_STAT_KEY_COUNT);
	}

	float Get(ECCB_StatKey Key) const
	{
		const int32 Index = static_cast<int32>(Key);
		if (Values.IsValidIndex(Index)) return Values[Index];
		return 0.0f;
	}

	void Set(ECCB_StatKey Key, float NewValue)
	{
		const int32 Index = static_cast<int32>(Key);
		if (Values.IsValidIndex(Index))
		{
			Values[Index] = NewValue;
			bHasStaticLayerCache = false;
		}
	}

	float GetByTag(const FGameplayTag& Tag) const
	{
		const ECCB_StatKey Key = FCCB_StatRegistry::TagToStatKey(Tag);
		return Get(Key);
	}
};
