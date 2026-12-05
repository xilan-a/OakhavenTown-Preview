// Copyright Cooker. All Rights Reserved.

#include "SaveGame/CGAS_SaveGame.h"
#include "CoreGAS.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_DailyEnergyAttributeSet.h"
#include "Components/Submodules/CGAS_SurvivalAttributeSet.h"
#include "Types/CGAS_Tags.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "Engine/LocalPlayer.h"
#include "UObject/UObjectIterator.h"
#include "Kismet/GameplayStatics.h"

DEFINE_LOG_CATEGORY_STATIC(LogCGASSaveGame, Log, All);

namespace CGAS_SaveGame_Validation
{
	static constexpr float MaxSafeAttributeValue = 1.0e7f;
	static constexpr float MaxSafeMoveSpeed = 1.0e5f;
	static constexpr float MaxSafeRegenRate = 1.0e5f;
	static constexpr float MaxSafeArmor = 10000.0f;
	static constexpr float MaxSafeCritMultiplier = 100.0f;
	static constexpr float MaxSafeEffectLevel = 1000.0f;
	static constexpr int32 MaxSafeEffectStacks = 999;
	static constexpr float MaxSafeRemainingDurationSeconds = 86400.0f * 365.0f;

	static void AddFiniteBaseAttribute(TMap<FGameplayTag, float>& OutMap, const FGameplayTag& Tag, float Value)
	{
		if (Tag.IsValid() && FMath::IsFinite(Value))
		{
			OutMap.Add(Tag, Value);
		}
	}

	static bool TryGetSanitizedFloat(const TMap<FGameplayTag, float>& Map, const FGameplayTag& Tag, float MinAllowed, float MaxAllowed, float& OutValue)
	{
		const float* Found = Map.Find(Tag);
		if (!Found || !FMath::IsFinite(*Found)) return false;

		const float SafeLo = FMath::Min(MinAllowed, MaxAllowed);
		const float SafeHi = FMath::Max(MinAllowed, MaxAllowed);
		OutValue = FMath::Clamp(*Found, SafeLo, SafeHi);
		return true;
	}

	static void ClearDeadStateOnRevive(UAbilitySystemComponent* ASC)
	{
		if (!ASC) return;

		if (UCGAS_VitalSet* VitalSet = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>()))
		{
			VitalSet->ResetOutOfHealthState();
		}
		if (UCGAS_AttributeSet* LegacySet = const_cast<UCGAS_AttributeSet*>(ASC->GetSet<UCGAS_AttributeSet>()))
		{
			LegacySet->ResetOutOfHealthState();
		}

		const FGameplayTag DeadTag = CGAS_Tags::State::Dead.GetTag();
		if (DeadTag.IsValid() && ASC->HasMatchingGameplayTag(DeadTag))
		{
			if (UCGAS_AbilitySystemComponent* CGAS_ASC = Cast<UCGAS_AbilitySystemComponent>(ASC))
			{
				CGAS_ASC->SetReplicatedLooseTagCount(DeadTag, 0);
			}
			else
			{
				ASC->SetLooseGameplayTagCount(DeadTag, 0, EGameplayTagReplicationState::TagOnly);
			}
		}
	}
}

UCGAS_SaveGame::UCGAS_SaveGame()
{
	SaveVersion = LatestSaveVersion;
}

void UCGAS_SaveGame::ResetEntries()
{
	Entries.Reset();
}

int32 UCGAS_SaveGame::FindEntryIndex(const FString& Identifier) const
{
	for (int32 i = 0; i < Entries.Num(); ++i)
	{
		if (Entries[i].Identifier == Identifier) return i;
	}
	return INDEX_NONE;
}

bool UCGAS_SaveGame::FindEntry(const FString& Identifier, FCGAS_SaveEntry& OutEntry) const
{
	const int32 Index = FindEntryIndex(Identifier);
	if (Index == INDEX_NONE) return false;

	OutEntry = Entries[Index];
	return true;
}

bool UCGAS_SaveGame::RemoveEntry(const FString& Identifier)
{
	const int32 Index = FindEntryIndex(Identifier);
	if (Index == INDEX_NONE) return false;

	Entries.RemoveAt(Index);
	return true;
}

// -----------------------------------------------------------------------------
// ResolvePlayerSaveID
// -----------------------------------------------------------------------------
FString UCGAS_SaveGame::ResolvePlayerSaveID(const APlayerController* PlayerController)
{
	if (!PlayerController) return TEXT("UnknownPlayer");

	// 1. Platform UniqueNetId
	if (PlayerController->PlayerState)
	{
		const FUniqueNetIdRepl UniqueId = PlayerController->PlayerState->GetUniqueId();
		if (UniqueId.IsValid()) return UniqueId.ToString();
	}

	// 2. Local player index
	if (PlayerController->IsLocalController())
	{
		if (const ULocalPlayer* LP = PlayerController->GetLocalPlayer()) return FString::Printf(TEXT("LocalPlayer_%d"), LP->GetLocalPlayerIndex());
		return TEXT("LocalPlayer_0");
	}

	// 3. Remote player fallback
	if (PlayerController->PlayerState)
	{
		UE_LOG(LogCGASSaveGame, Warning,
			TEXT("[CGAS_SaveGame] 远程玩家无 UniqueNetId，使用 PlayerId %d。"),
			PlayerController->PlayerState->GetPlayerId());
		return FString::Printf(TEXT("PlayerId_%d"), PlayerController->PlayerState->GetPlayerId());
	}

	return FString::Printf(TEXT("ObjectId_%d"), PlayerController->GetUniqueID());
}

namespace
{
	void AddCGASPlayerSaveIDCandidate(TArray<FString>& OutCandidates, const FString& Candidate)
	{
		if (!Candidate.IsEmpty()) OutCandidates.AddUnique(Candidate);
	}

	void BuildCGASPlayerSaveIDCandidates(
		const APlayerController* PlayerController,
		TArray<FString>& OutCandidates)
	{
		OutCandidates.Reset();
		if (!PlayerController)
		{
			AddCGASPlayerSaveIDCandidate(OutCandidates, TEXT("UnknownPlayer"));
			return;
		}

		AddCGASPlayerSaveIDCandidate(OutCandidates, UCGAS_SaveGame::ResolvePlayerSaveID(PlayerController));

		if (PlayerController->IsLocalController())
		{
			if (const ULocalPlayer* LP = PlayerController->GetLocalPlayer())
			{
				AddCGASPlayerSaveIDCandidate(OutCandidates, FString::Printf(TEXT("LocalPlayer_%d"), LP->GetLocalPlayerIndex()));
			}
			AddCGASPlayerSaveIDCandidate(OutCandidates, TEXT("LocalPlayer_0"));
		}

		if (const APlayerState* PS = PlayerController->PlayerState)
		{
			AddCGASPlayerSaveIDCandidate(OutCandidates, FString::Printf(TEXT("PlayerId_%d"), PS->GetPlayerId()));
			AddCGASPlayerSaveIDCandidate(OutCandidates, PS->GetPlayerName());
			AddCGASPlayerSaveIDCandidate(OutCandidates, PS->GetName());
		}

		AddCGASPlayerSaveIDCandidate(OutCandidates, FString::Printf(TEXT("ObjectId_%d"), PlayerController->GetUniqueID()));
	}

	UAbilitySystemComponent* ResolveASCFromActor(AActor* TargetActor)
	{
		if (!TargetActor) return nullptr;

		if (const IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(TargetActor))
		{
			if (UAbilitySystemComponent* ASC = ASI->GetAbilitySystemComponent()) return ASC;
		}

		if (const APawn* Pawn = Cast<APawn>(TargetActor))
		{
			if (const APlayerState* PS = Pawn->GetPlayerState())
			{
				if (const IAbilitySystemInterface* PSI = Cast<IAbilitySystemInterface>(PS))
				{
					if (UAbilitySystemComponent* ASC = PSI->GetAbilitySystemComponent()) return ASC;
				}
				if (UAbilitySystemComponent* PSComp = PS->FindComponentByClass<UAbilitySystemComponent>()) return PSComp;
			}
		}

		return TargetActor->FindComponentByClass<UAbilitySystemComponent>();
	}

	UAbilitySystemComponent* ResolveASCFromPlayerController(APlayerController* PlayerController)
	{
		if (!PlayerController) return nullptr;

		if (APawn* Pawn = PlayerController->GetPawn())
		{
			if (UAbilitySystemComponent* PawnASC = ResolveASCFromActor(Pawn)) return PawnASC;
		}

		// [CGAS-P1-24] 死亡/观战/重生间隙无 Pawn 时，回退至 PlayerState 上的权威 ASC
		if (APlayerState* PS = PlayerController->PlayerState)
		{
			if (UAbilitySystemComponent* PSASC = ResolveASCFromActor(PS)) return PSASC;
		}

		return ResolveASCFromActor(PlayerController);
	}
}

// -----------------------------------------------------------------------------
// FullGAS: 仅序列化 BaseValue，杜绝烘焙临时 Buff；支持全内置属性集与持久 GE
// -----------------------------------------------------------------------------
void UCGAS_SaveGame::CapturePersistentEffectsFromASC(const UAbilitySystemComponent* ASC, TArray<FCGAS_PersistentEffectEntry>& OutEffects)
{
	OutEffects.Reset();
	if (!ASC) return;

	const float WorldTime = ASC->GetActiveGameplayEffects().GetWorldTime();
	for (const FActiveGameplayEffectHandle& Handle : ASC->GetActiveGameplayEffects().GetAllActiveEffectHandles())
	{
		const FActiveGameplayEffect* ActiveGE = ASC->GetActiveGameplayEffect(Handle);
		if (!ActiveGE || ActiveGE->IsPendingRemove || !ActiveGE->Spec.Def) continue;

		const EGameplayEffectDurationType DurationPolicy = ActiveGE->Spec.Def->DurationPolicy;
		if (DurationPolicy != EGameplayEffectDurationType::Infinite && DurationPolicy != EGameplayEffectDurationType::HasDuration) continue;

		const bool bHasSaveTag = ActiveGE->Spec.Def->GetAssetTags().HasTag(CGAS_Tags::Persistence::SaveEffect) ||
			ActiveGE->Spec.GetDynamicAssetTags().HasTag(CGAS_Tags::Persistence::SaveEffect);
		if (!bHasSaveTag) continue;

		float CapturedRemaining = -1.0f;
		if (DurationPolicy == EGameplayEffectDurationType::HasDuration)
		{
			const float Remaining = ActiveGE->GetTimeRemaining(WorldTime);
			if (!FMath::IsFinite(Remaining) || Remaining <= KINDA_SMALL_NUMBER) continue;
			CapturedRemaining = Remaining;
		}

		UClass* GEClass = ActiveGE->Spec.Def->GetClass();
		if (!GEClass) continue;

		FCGAS_PersistentEffectEntry Entry;
		Entry.EffectClassPath = GEClass->GetPathName();
		Entry.EffectLevel = FMath::IsFinite(ActiveGE->Spec.GetLevel()) ? ActiveGE->Spec.GetLevel() : 1.0f;
		Entry.StackCount = FMath::Max(1, ActiveGE->Spec.GetStackCount());
		Entry.RemainingDuration = CapturedRemaining;

		for (const TPair<FGameplayTag, float>& Pair : ActiveGE->Spec.SetByCallerTagMagnitudes)
		{
			if (Pair.Key.IsValid() && FMath::IsFinite(Pair.Value))
			{
				Entry.SetByCallerMagnitudes.Add(Pair.Key, Pair.Value);
			}
		}

		OutEffects.Add(MoveTemp(Entry));
	}
}

void UCGAS_SaveGame::ApplyPersistentEffectsToASC(UAbilitySystemComponent* ASC, const TArray<FCGAS_PersistentEffectEntry>& InEffects, bool bClearExistingSaveEffects)
{
	if (!ASC) return;

	if (bClearExistingSaveEffects)
	{
		FGameplayEffectQuery RemoveQuery;
		RemoveQuery.EffectTagQuery = FGameplayTagQuery::MakeQuery_MatchTag(CGAS_Tags::Persistence::SaveEffect);
		ASC->RemoveActiveEffects(RemoveQuery);
	}

	for (const FCGAS_PersistentEffectEntry& Entry : InEffects)
	{
		if (Entry.EffectClassPath.IsEmpty()) continue;

		UClass* GEClass = LoadClass<UGameplayEffect>(nullptr, *Entry.EffectClassPath);
		if (!GEClass || GEClass->HasAnyClassFlags(CLASS_Abstract)) continue;

		const UGameplayEffect* GE_CDO = GEClass->GetDefaultObject<UGameplayEffect>();
		if (!GE_CDO || GE_CDO->DurationPolicy == EGameplayEffectDurationType::Instant)
		{
			UE_LOG(LogCGASSaveGame, Warning,
				TEXT("[CGAS_SaveGame] 拒绝恢复非法或 Instant 类型的持久化 GE: '%s'。"),
				*Entry.EffectClassPath);
			continue;
		}

		const float SafeLevel = FMath::IsFinite(Entry.EffectLevel)
			? FMath::Clamp(Entry.EffectLevel, 1.0f, CGAS_SaveGame_Validation::MaxSafeEffectLevel)
			: 1.0f;

		if (GE_CDO->DurationPolicy == EGameplayEffectDurationType::HasDuration)
		{
			if (!FMath::IsFinite(Entry.RemainingDuration) || Entry.RemainingDuration <= KINDA_SMALL_NUMBER) continue;
		}

		FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
		Context.AddSourceObject(ASC->GetOwnerActor());
		FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(GEClass, SafeLevel, Context);
		if (!SpecHandle.IsValid() || !SpecHandle.Data.IsValid()) continue;

		SpecHandle.Data->AddDynamicAssetTag(CGAS_Tags::Persistence::SaveEffect);

		for (const TPair<FGameplayTag, float>& Pair : Entry.SetByCallerMagnitudes)
		{
			if (Pair.Key.IsValid() && FMath::IsFinite(Pair.Value))
			{
				SpecHandle.Data->SetSetByCallerMagnitude(Pair.Key, Pair.Value);
			}
		}

		if (GE_CDO->DurationPolicy == EGameplayEffectDurationType::HasDuration)
		{
			const float SafeDuration = FMath::Clamp(Entry.RemainingDuration, KINDA_SMALL_NUMBER, CGAS_SaveGame_Validation::MaxSafeRemainingDurationSeconds);
			SpecHandle.Data->SetDuration(SafeDuration, true);
		}

		const int32 MaxStackCap = (GE_CDO->GetStackLimitCount() > 0)
			? FMath::Min(GE_CDO->GetStackLimitCount(), CGAS_SaveGame_Validation::MaxSafeEffectStacks)
			: CGAS_SaveGame_Validation::MaxSafeEffectStacks;
		const int32 SafeStacks = FMath::Clamp(Entry.StackCount, 1, FMath::Max(1, MaxStackCap));
		if (SafeStacks > 1) SpecHandle.Data->SetStackCount(SafeStacks);

		ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
	}
}

bool UCGAS_SaveGame::CaptureFromASC(UAbilitySystemComponent* ASC, FCGAS_AttributeSnapshot& OutSnapshot)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (!ASC) return false;

	OutSnapshot.BaseAttributeValues.Reset();

	using CGAS_SaveGame_Validation::AddFiniteBaseAttribute;

	// 1. 优先从 VitalSet 捕获基础值
	if (const UCGAS_VitalSet* VitalSet = ASC->GetSet<UCGAS_VitalSet>())
	{
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::Health, ASC->GetNumericAttributeBase(VitalSet->GetHealthAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::MaxHealth, ASC->GetNumericAttributeBase(VitalSet->GetMaxHealthAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::Shield, ASC->GetNumericAttributeBase(VitalSet->GetShieldAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::MaxShield, ASC->GetNumericAttributeBase(VitalSet->GetMaxShieldAttribute()));
	}
	else if (const UCGAS_AttributeSet* LegacySet = ASC->GetSet<UCGAS_AttributeSet>())
	{
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::Health, ASC->GetNumericAttributeBase(LegacySet->GetHealthAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::MaxHealth, ASC->GetNumericAttributeBase(LegacySet->GetMaxHealthAttribute()));
	}

	// 2. 从 ResourceSet 捕获耐力与恢复速率基础值
	if (const UCGAS_ResourceSet* ResourceSet = ASC->GetSet<UCGAS_ResourceSet>())
	{
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Resource::Stamina, ASC->GetNumericAttributeBase(ResourceSet->GetStaminaAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Resource::MaxStamina, ASC->GetNumericAttributeBase(ResourceSet->GetMaxStaminaAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Resource::StaminaRegenRate, ASC->GetNumericAttributeBase(ResourceSet->GetStaminaRegenRateAttribute()));
	}
	else if (const UCGAS_AttributeSet* LegacySet = ASC->GetSet<UCGAS_AttributeSet>())
	{
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Resource::Stamina, ASC->GetNumericAttributeBase(LegacySet->GetStaminaAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Resource::MaxStamina, ASC->GetNumericAttributeBase(LegacySet->GetMaxStaminaAttribute()));
	}

	// 3. 从 MovementSet 与 CombatSet 捕获全部战斗/移动基础值
	if (const UCGAS_MovementSet* MovementSet = ASC->GetSet<UCGAS_MovementSet>())
	{
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Movement::MoveSpeed, ASC->GetNumericAttributeBase(MovementSet->GetMoveSpeedAttribute()));
	}
	if (const UCGAS_CombatSet* CombatSet = ASC->GetSet<UCGAS_CombatSet>())
	{
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Combat::Armor, ASC->GetNumericAttributeBase(CombatSet->GetArmorAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Combat::AttackPower, ASC->GetNumericAttributeBase(CombatSet->GetAttackPowerAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Combat::CriticalRate, ASC->GetNumericAttributeBase(CombatSet->GetCriticalRateAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Combat::CriticalDamageMultiplier, ASC->GetNumericAttributeBase(CombatSet->GetCriticalDamageMultiplierAttribute()));
	}

	// 4. 从 DailyEnergyAttributeSet 与 SurvivalAttributeSet 捕获玩家每日体力与生存基础值 [CGAS-P1-23]
	if (const UCGAS_DailyEnergyAttributeSet* DailyEnergySet = ASC->GetSet<UCGAS_DailyEnergyAttributeSet>())
	{
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::DailyEnergy::DailyEnergy, ASC->GetNumericAttributeBase(DailyEnergySet->GetDailyEnergyAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::DailyEnergy::MaxDailyEnergy, ASC->GetNumericAttributeBase(DailyEnergySet->GetMaxDailyEnergyAttribute()));
	}
	if (const UCGAS_SurvivalAttributeSet* SurvivalSet = ASC->GetSet<UCGAS_SurvivalAttributeSet>())
	{
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Survival::Temperature, ASC->GetNumericAttributeBase(SurvivalSet->GetTemperatureAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Survival::Humidity, ASC->GetNumericAttributeBase(SurvivalSet->GetHumidityAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Survival::Hunger, ASC->GetNumericAttributeBase(SurvivalSet->GetHungerAttribute()));
		AddFiniteBaseAttribute(OutSnapshot.BaseAttributeValues, CGAS_Tags::Attribute::Survival::EffectiveMaxStamina, ASC->GetNumericAttributeBase(SurvivalSet->GetEffectiveMaxStaminaAttribute()));
	}

	// 5. 捕获显式声明 CoreGAS.Persistence.SaveEffect 标记的非 Instant 活跃 GE
	CapturePersistentEffectsFromASC(ASC, OutSnapshot.PersistentEffects);

	return true;
}

bool UCGAS_SaveGame::ApplyToASC(UAbilitySystemComponent* ASC, const FCGAS_AttributeSnapshot& Snapshot)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (!ASC) return false;
	// [CGAS-P1-24] 仅要求 AbilityActorInfo 与 OwnerActor 有效，允许死亡/无 Avatar 的 PlayerState ASC 正常读档
	if (!ASC->AbilityActorInfo.IsValid() || !ASC->AbilityActorInfo->OwnerActor.IsValid()) return false;

	const AActor* OwnerActor = ASC->GetOwnerActor();
	if (!OwnerActor || !OwnerActor->HasAuthority()) return false;

	using CGAS_SaveGame_Validation::TryGetSanitizedFloat;
	using CGAS_SaveGame_Validation::MaxSafeAttributeValue;

	// 1. 恢复 VitalSet / LegacySet：仅当快照显式含 Max* 键时覆写上限，防止局部快照抹掉现有上限 [CGAS-P1-23]
	if (UCGAS_VitalSet* VitalSet = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>()))
	{
		float SanitizedMaxHealth = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::MaxHealth, 1.0f, MaxSafeAttributeValue, SanitizedMaxHealth))
		{
			ASC->SetNumericAttributeBase(VitalSet->GetMaxHealthAttribute(), SanitizedMaxHealth);
		}

		const float EffectiveMaxHealth = FMath::Max(1.0f, ASC->GetNumericAttributeBase(VitalSet->GetMaxHealthAttribute()));
		float SanitizedHealth = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::Health, 0.0f, EffectiveMaxHealth, SanitizedHealth))
		{
			ASC->SetNumericAttributeBase(VitalSet->GetHealthAttribute(), SanitizedHealth);
			if (SanitizedHealth > 0.0f) CGAS_SaveGame_Validation::ClearDeadStateOnRevive(ASC);
		}
		else if (Snapshot.BaseAttributeValues.Contains(CGAS_Tags::Attribute::Vital::MaxHealth))
		{
			// 若仅覆写了更低上限，顺带钳制当前 Health 防止超上限
			const float ClampedCurHealth = FMath::Clamp(ASC->GetNumericAttributeBase(VitalSet->GetHealthAttribute()), 0.0f, EffectiveMaxHealth);
			ASC->SetNumericAttributeBase(VitalSet->GetHealthAttribute(), ClampedCurHealth);
		}

		float SanitizedMaxShield = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::MaxShield, 0.0f, MaxSafeAttributeValue, SanitizedMaxShield))
		{
			ASC->SetNumericAttributeBase(VitalSet->GetMaxShieldAttribute(), SanitizedMaxShield);
		}

		const float EffectiveMaxShield = FMath::Max(0.0f, ASC->GetNumericAttributeBase(VitalSet->GetMaxShieldAttribute()));
		float SanitizedShield = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::Shield, 0.0f, EffectiveMaxShield, SanitizedShield))
		{
			ASC->SetNumericAttributeBase(VitalSet->GetShieldAttribute(), SanitizedShield);
		}
		else if (Snapshot.BaseAttributeValues.Contains(CGAS_Tags::Attribute::Vital::MaxShield))
		{
			const float ClampedCurShield = FMath::Clamp(ASC->GetNumericAttributeBase(VitalSet->GetShieldAttribute()), 0.0f, EffectiveMaxShield);
			ASC->SetNumericAttributeBase(VitalSet->GetShieldAttribute(), ClampedCurShield);
		}
	}
	else if (UCGAS_AttributeSet* LegacySet = const_cast<UCGAS_AttributeSet*>(ASC->GetSet<UCGAS_AttributeSet>()))
	{
		float SanitizedMaxHealth = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::MaxHealth, 1.0f, MaxSafeAttributeValue, SanitizedMaxHealth))
		{
			ASC->SetNumericAttributeBase(LegacySet->GetMaxHealthAttribute(), SanitizedMaxHealth);
		}

		const float EffectiveMaxHealth = FMath::Max(1.0f, ASC->GetNumericAttributeBase(LegacySet->GetMaxHealthAttribute()));
		float SanitizedHealth = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Vital::Health, 0.0f, EffectiveMaxHealth, SanitizedHealth))
		{
			ASC->SetNumericAttributeBase(LegacySet->GetHealthAttribute(), SanitizedHealth);
			if (SanitizedHealth > 0.0f) CGAS_SaveGame_Validation::ClearDeadStateOnRevive(ASC);
		}
		else if (Snapshot.BaseAttributeValues.Contains(CGAS_Tags::Attribute::Vital::MaxHealth))
		{
			const float ClampedCurHealth = FMath::Clamp(ASC->GetNumericAttributeBase(LegacySet->GetHealthAttribute()), 0.0f, EffectiveMaxHealth);
			ASC->SetNumericAttributeBase(LegacySet->GetHealthAttribute(), ClampedCurHealth);
		}
	}

	// 2. 恢复 ResourceSet 耐力与恢复速率
	if (UCGAS_ResourceSet* ResourceSet = const_cast<UCGAS_ResourceSet*>(ASC->GetSet<UCGAS_ResourceSet>()))
	{
		float SanitizedMaxStamina = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Resource::MaxStamina, 0.0f, MaxSafeAttributeValue, SanitizedMaxStamina))
		{
			ASC->SetNumericAttributeBase(ResourceSet->GetMaxStaminaAttribute(), SanitizedMaxStamina);
		}

		const float EffectiveMaxStamina = FMath::Max(0.0f, ASC->GetNumericAttributeBase(ResourceSet->GetMaxStaminaAttribute()));
		float SanitizedStamina = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Resource::Stamina, 0.0f, EffectiveMaxStamina, SanitizedStamina))
		{
			ASC->SetNumericAttributeBase(ResourceSet->GetStaminaAttribute(), SanitizedStamina);
		}
		else if (Snapshot.BaseAttributeValues.Contains(CGAS_Tags::Attribute::Resource::MaxStamina))
		{
			const float ClampedCurStamina = FMath::Clamp(ASC->GetNumericAttributeBase(ResourceSet->GetStaminaAttribute()), 0.0f, EffectiveMaxStamina);
			ASC->SetNumericAttributeBase(ResourceSet->GetStaminaAttribute(), ClampedCurStamina);
		}

		float SanitizedRegen = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Resource::StaminaRegenRate, 0.0f, CGAS_SaveGame_Validation::MaxSafeRegenRate, SanitizedRegen))
		{
			ASC->SetNumericAttributeBase(ResourceSet->GetStaminaRegenRateAttribute(), SanitizedRegen);
		}
	}
	else if (UCGAS_AttributeSet* LegacySet = const_cast<UCGAS_AttributeSet*>(ASC->GetSet<UCGAS_AttributeSet>()))
	{
		float SanitizedMaxStamina = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Resource::MaxStamina, 0.0f, MaxSafeAttributeValue, SanitizedMaxStamina))
		{
			ASC->SetNumericAttributeBase(LegacySet->GetMaxStaminaAttribute(), SanitizedMaxStamina);
		}

		const float EffectiveMaxStamina = FMath::Max(0.0f, ASC->GetNumericAttributeBase(LegacySet->GetMaxStaminaAttribute()));
		float SanitizedStamina = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Resource::Stamina, 0.0f, EffectiveMaxStamina, SanitizedStamina))
		{
			ASC->SetNumericAttributeBase(LegacySet->GetStaminaAttribute(), SanitizedStamina);
		}
		else if (Snapshot.BaseAttributeValues.Contains(CGAS_Tags::Attribute::Resource::MaxStamina))
		{
			const float ClampedCurStamina = FMath::Clamp(ASC->GetNumericAttributeBase(LegacySet->GetStaminaAttribute()), 0.0f, EffectiveMaxStamina);
			ASC->SetNumericAttributeBase(LegacySet->GetStaminaAttribute(), ClampedCurStamina);
		}
	}

	// 3. 恢复 MovementSet 与 CombatSet
	if (UCGAS_MovementSet* MovementSet = const_cast<UCGAS_MovementSet*>(ASC->GetSet<UCGAS_MovementSet>()))
	{
		float SanitizedMoveSpeed = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Movement::MoveSpeed, 0.0f, CGAS_SaveGame_Validation::MaxSafeMoveSpeed, SanitizedMoveSpeed))
		{
			ASC->SetNumericAttributeBase(MovementSet->GetMoveSpeedAttribute(), SanitizedMoveSpeed);
		}
	}
	if (UCGAS_CombatSet* CombatSet = const_cast<UCGAS_CombatSet*>(ASC->GetSet<UCGAS_CombatSet>()))
	{
		float Val = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Combat::Armor, 0.0f, CGAS_SaveGame_Validation::MaxSafeArmor, Val))
		{
			ASC->SetNumericAttributeBase(CombatSet->GetArmorAttribute(), Val);
		}
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Combat::AttackPower, 0.0f, MaxSafeAttributeValue, Val))
		{
			ASC->SetNumericAttributeBase(CombatSet->GetAttackPowerAttribute(), Val);
		}
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Combat::CriticalRate, 0.0f, 1.0f, Val))
		{
			ASC->SetNumericAttributeBase(CombatSet->GetCriticalRateAttribute(), Val);
		}
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Combat::CriticalDamageMultiplier, 1.0f, CGAS_SaveGame_Validation::MaxSafeCritMultiplier, Val))
		{
			ASC->SetNumericAttributeBase(CombatSet->GetCriticalDamageMultiplierAttribute(), Val);
		}
	}

	// 4. 恢复 DailyEnergyAttributeSet 与 SurvivalAttributeSet [CGAS-P1-23]
	if (UCGAS_DailyEnergyAttributeSet* DailyEnergySet = const_cast<UCGAS_DailyEnergyAttributeSet*>(ASC->GetSet<UCGAS_DailyEnergyAttributeSet>()))
	{
		float SanitizedMaxDE = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::DailyEnergy::MaxDailyEnergy, 0.0f, MaxSafeAttributeValue, SanitizedMaxDE))
		{
			ASC->SetNumericAttributeBase(DailyEnergySet->GetMaxDailyEnergyAttribute(), SanitizedMaxDE);
		}

		const float EffectiveMaxDE = FMath::Max(0.0f, ASC->GetNumericAttributeBase(DailyEnergySet->GetMaxDailyEnergyAttribute()));
		float SanitizedDE = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::DailyEnergy::DailyEnergy, 0.0f, EffectiveMaxDE, SanitizedDE))
		{
			ASC->SetNumericAttributeBase(DailyEnergySet->GetDailyEnergyAttribute(), SanitizedDE);
		}
		else if (Snapshot.BaseAttributeValues.Contains(CGAS_Tags::Attribute::DailyEnergy::MaxDailyEnergy))
		{
			const float ClampedDE = FMath::Clamp(ASC->GetNumericAttributeBase(DailyEnergySet->GetDailyEnergyAttribute()), 0.0f, EffectiveMaxDE);
			ASC->SetNumericAttributeBase(DailyEnergySet->GetDailyEnergyAttribute(), ClampedDE);
		}
	}
	if (UCGAS_SurvivalAttributeSet* SurvivalSet = const_cast<UCGAS_SurvivalAttributeSet*>(ASC->GetSet<UCGAS_SurvivalAttributeSet>()))
	{
		const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
		const float MinTemp = FMath::Min(ActiveConfig.MinPlayerTemperatureCelsius, ActiveConfig.MaxPlayerTemperatureCelsius);
		const float MaxTemp = FMath::Max(ActiveConfig.MinPlayerTemperatureCelsius, ActiveConfig.MaxPlayerTemperatureCelsius);

		float Val = 0.0f;
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Survival::Temperature, MinTemp, MaxTemp, Val))
		{
			ASC->SetNumericAttributeBase(SurvivalSet->GetTemperatureAttribute(), Val);
		}
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Survival::Humidity, 0.0f, 100.0f, Val))
		{
			ASC->SetNumericAttributeBase(SurvivalSet->GetHumidityAttribute(), Val);
		}
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Survival::Hunger, 0.0f, 100.0f, Val))
		{
			ASC->SetNumericAttributeBase(SurvivalSet->GetHungerAttribute(), Val);
		}
		if (TryGetSanitizedFloat(Snapshot.BaseAttributeValues, CGAS_Tags::Attribute::Survival::EffectiveMaxStamina, 0.0f, MaxSafeAttributeValue, Val))
		{
			ASC->SetNumericAttributeBase(SurvivalSet->GetEffectiveMaxStaminaAttribute(), Val);
		}
	}

	// 5. 恢复持久化 GameplayEffect（拒绝 Instant，含剩余时长与 SetByCaller 参数）
	ApplyPersistentEffectsToASC(ASC, Snapshot.PersistentEffects, /*bClearExistingSaveEffects=*/true);

	return true;
}

// -----------------------------------------------------------------------------
// SimGAS: 序列化 Stat 值、Tag 名列表 (不存 mask)、LastSimTime，读取时重建 mask 并降级
// -----------------------------------------------------------------------------
bool UCGAS_SaveGame::CaptureFromSimComponent(const USGAS_NPCComponent* Component, FCGAS_AttributeSnapshot& OutSnapshot)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (!Component) return false;

	// 若处于权威端且未晋升，先推进至当前时钟，确保休眠期间积累的衰减与事件完全结清
	if (const AActor* Owner = Component->GetOwner())
	{
		if (Owner->HasAuthority() && !Component->IsPromotedToFullGAS())
		{
			if (const UWorld* World = Component->GetWorld())
			{
				if (USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>())
				{
					const_cast<USGAS_NPCComponent*>(Component)->AdvanceSimulation(SimSub->GetCurrentSimTime());
				}
			}
		}
	}

	OutSnapshot.SimStatValues.Reset();
	OutSnapshot.SimStateTags.Reset();

	// 1. 捕获 Stat 数值
	if (Component->StatRegistry)
	{
		TArray<FSGAS_StatId> AllIds;
		Component->StatRegistry->GetAllStatIds(AllIds);
		for (const FSGAS_StatId& StatId : AllIds)
		{
			if (StatId.IsValid()) OutSnapshot.SimStatValues.Add(StatId.Tag, Component->GetStat(StatId));
		}
	}
	else
	{
		for (uint8 i = 0; i < static_cast<uint8>(ESGAS_Stat::MAX_STATS); ++i)
		{
			ESGAS_Stat Stat = static_cast<ESGAS_Stat>(i);
			FSGAS_StatId MappedId = FSGAS_StatId::FromLegacyEnum(Stat);
			if (MappedId.IsValid())
			{
				OutSnapshot.SimStatValues.Add(MappedId.Tag, Component->GetStat(Stat));
			}
		}
	}

	// 2. 捕获标签名称容器 (纯 Tag 列表，与位图索引完全解耦)
	FGameplayTagContainer OwnedContainer;
	Component->GetOwnedTagsContainer(OwnedContainer);

	// 3. [CGAS-P1-24] 已晋升为 FullGAS 的 SimNPC：采集活跃 FullGAS 数据并同步最新生命/耐力与 Sim.* 标签
	if (Component->IsPromotedToFullGAS())
	{
		if (UAbilitySystemComponent* PromotedASC = ResolveASCFromActor(Component->GetOwner()))
		{
			CaptureFromASC(PromotedASC, OutSnapshot);

			float HealthPct = -1.0f;
			if (const UCGAS_VitalSet* VitalSet = PromotedASC->GetSet<UCGAS_VitalSet>())
			{
				const float MaxH = VitalSet->GetMaxHealth();
				if (MaxH > 0.0f && FMath::IsFinite(VitalSet->GetHealth())) HealthPct = FMath::Clamp(VitalSet->GetHealth() / MaxH, 0.0f, 1.0f);
			}
			else if (const UCGAS_AttributeSet* LegacySet = PromotedASC->GetSet<UCGAS_AttributeSet>())
			{
				const float MaxH = LegacySet->GetMaxHealth();
				if (MaxH > 0.0f && FMath::IsFinite(LegacySet->GetHealth())) HealthPct = FMath::Clamp(LegacySet->GetHealth() / MaxH, 0.0f, 1.0f);
			}

			if (HealthPct >= 0.0f)
			{
				const FSGAS_StatId HealthStatId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Health);
				const bool bHasSimHealth = (Component->GetStat(ESGAS_Stat::Health) > 0) ||
					(Component->StatRegistry && Component->StatRegistry->HasStat(HealthStatId));
				if (bHasSimHealth && HealthStatId.IsValid())
				{
					const uint8 MaxVal = Component->ResolveMaxValue(ESGAS_Stat::Health);
					OutSnapshot.SimStatValues.Add(HealthStatId.Tag, static_cast<uint8>(FMath::RoundToInt(HealthPct * (MaxVal > 0 ? MaxVal : 255))));
				}
			}

			float StaminaPct = -1.0f;
			if (const UCGAS_ResourceSet* ResourceSet = PromotedASC->GetSet<UCGAS_ResourceSet>())
			{
				const float MaxS = ResourceSet->GetMaxStamina();
				if (MaxS > 0.0f && FMath::IsFinite(ResourceSet->GetStamina())) StaminaPct = FMath::Clamp(ResourceSet->GetStamina() / MaxS, 0.0f, 1.0f);
			}
			else if (const UCGAS_AttributeSet* LegacySet = PromotedASC->GetSet<UCGAS_AttributeSet>())
			{
				const float MaxS = LegacySet->GetMaxStamina();
				if (MaxS > 0.0f && FMath::IsFinite(LegacySet->GetStamina())) StaminaPct = FMath::Clamp(LegacySet->GetStamina() / MaxS, 0.0f, 1.0f);
			}

			if (StaminaPct >= 0.0f)
			{
				const FSGAS_StatId EnergyStatId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy);
				const bool bHasSimEnergy = (Component->GetStat(ESGAS_Stat::Energy) > 0) ||
					(Component->StatRegistry && Component->StatRegistry->HasStat(EnergyStatId));
				if (bHasSimEnergy && EnergyStatId.IsValid())
				{
					const uint8 MaxVal = Component->ResolveMaxValue(ESGAS_Stat::Energy);
					OutSnapshot.SimStatValues.Add(EnergyStatId.Tag, static_cast<uint8>(FMath::RoundToInt(StaminaPct * (MaxVal > 0 ? MaxVal : 255))));
				}
			}

			FGameplayTagContainer ASCTags;
			PromotedASC->GetOwnedGameplayTags(ASCTags);
			const FGameplayTag SimRootTag = CGAS_Tags::Sim::Root.GetTag();
			for (const FGameplayTag& Tag : ASCTags)
			{
				if (SimRootTag.IsValid() && Tag.MatchesTag(SimRootTag))
				{
					OwnedContainer.AddTag(Tag);
				}
			}
		}
	}

	OwnedContainer.GetGameplayTagArray(OutSnapshot.SimStateTags);

	// 4. 捕获时间戳
	OutSnapshot.LastSimTime = FMath::IsFinite(Component->GetLastSimTime()) ? Component->GetLastSimTime() : 0.0;

	return true;
}

bool UCGAS_SaveGame::ApplyToSimComponent(USGAS_NPCComponent* Component, const FCGAS_AttributeSnapshot& Snapshot)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (!Component) return false;
	const AActor* Owner = Component->GetOwner();
	if (!Owner || !Owner->HasAuthority()) return false;

	// 1. [CGAS-P1-24] 先按 StatRegistry 默认值初始化所有槽位，防止版本迭代新增 Stat 被静默清零
	FSGAS_RuntimeStats RestoredStats;
	if (Component->StatRegistry)
	{
		TArray<FSGAS_StatId> AllIds;
		Component->StatRegistry->GetAllStatIds(AllIds);
		for (const FSGAS_StatId& StatId : AllIds)
		{
			if (!StatId.IsValid()) continue;
			const uint8 MaxVal = Component->ResolveMaxValue(StatId);
			const uint8 DefaultVal = FMath::Min(Component->StatRegistry->GetDefaultValueById(StatId), MaxVal);
			const ESGAS_Stat LegacyEnum = StatId.ToLegacyEnum();
			if (LegacyEnum != ESGAS_Stat::MAX_STATS)
			{
				RestoredStats.SetStat(LegacyEnum, DefaultVal);
			}
			else
			{
				uint8 SlotIndex = static_cast<uint8>(INDEX_NONE);
				if (Component->StatRegistry->TryGetSlotIndex(StatId, SlotIndex) && SlotIndex < FSGAS_RuntimeStats::NumStats)
				{
					RestoredStats.Stats[SlotIndex] = DefaultVal;
				}
			}
		}
	}

	// 再用存档快照中的显式数值覆写，并严格按 ResolveMaxValue 钳制
	for (const TPair<FGameplayTag, uint8>& Pair : Snapshot.SimStatValues)
	{
		FSGAS_StatId StatId(Pair.Key);
		if (!StatId.IsValid()) continue;

		const ESGAS_Stat EnumVal = StatId.ToLegacyEnum();
		if (EnumVal != ESGAS_Stat::MAX_STATS)
		{
			const uint8 MaxVal = Component->ResolveMaxValue(EnumVal);
			RestoredStats.SetStat(EnumVal, FMath::Min(Pair.Value, MaxVal));
		}
		else if (Component->StatRegistry)
		{
			uint8 SlotIndex = static_cast<uint8>(INDEX_NONE);
			if (Component->StatRegistry->TryGetSlotIndex(StatId, SlotIndex) && SlotIndex < FSGAS_RuntimeStats::NumStats)
			{
				const uint8 MaxVal = Component->ResolveMaxValue(StatId);
				RestoredStats.Stats[SlotIndex] = FMath::Min(Pair.Value, MaxVal);
			}
		}
	}

	// 2. 还原状态标签并重建位图掩码 (解耦位索引，容错降级)
	FSGAS_TagMask RebuiltMask;
	if (Component->TagRegistry)
	{
		for (const FGameplayTag& Tag : Snapshot.SimStateTags)
		{
			if (!Tag.IsValid()) continue;

			if (Component->TagRegistry->IsTagDeprecated(Tag))
			{
				UE_LOG(LogCGASSaveGame, Warning,
					TEXT("[CGAS_SaveGame] 存档中的标签 '%s' 已在当前 TagRegistry 中标记为废弃，已平滑忽略。"),
					*Tag.ToString());
				continue;
			}

			const int32 BitIndex = Component->TagRegistry->GetBitIndex(Tag);
			if (BitIndex != INDEX_NONE && BitIndex < FSGAS_TagMask::MaxBits)
			{
				RebuiltMask.Set(static_cast<uint8>(BitIndex));
			}
			else
			{
				UE_LOG(LogCGASSaveGame, Warning,
					TEXT("[CGAS_SaveGame] 存档中的标签 '%s' 未在当前 TagRegistry 中注册，已跳过。"),
					*Tag.ToString());
			}
		}
	}

	// 3. 校验时间戳合法性后恢复状态
	const double SafeLastSimTime = (FMath::IsFinite(Snapshot.LastSimTime) && Snapshot.LastSimTime >= 0.0) ? Snapshot.LastSimTime : 0.0;
	Component->SetLastSimTime(SafeLastSimTime);
	Component->RestoreState(RestoredStats, RebuiltMask);

	// 4. 若当前 NPC 已晋升为 FullGAS 且快照中保存了 FullGAS 属性/持久 GE，同步还原至活跃 ASC
	if (Component->IsPromotedToFullGAS() && (!Snapshot.BaseAttributeValues.IsEmpty() || !Snapshot.PersistentEffects.IsEmpty()))
	{
		if (UAbilitySystemComponent* PromotedASC = ResolveASCFromActor(Component->GetOwner()))
		{
			ApplyToASC(PromotedASC, Snapshot);
		}
	}

	return true;
}

// -----------------------------------------------------------------------------
// PlayerController 级别存取接口 (支持死亡/无 Pawn 时回退 PlayerState ASC)
// -----------------------------------------------------------------------------
bool UCGAS_SaveGame::CaptureFromPlayerController(APlayerController* PlayerController)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (!PlayerController) return false;

	UAbilitySystemComponent* ASC = ResolveASCFromPlayerController(PlayerController);
	if (!ASC) return false;

	FCGAS_SaveEntry Entry;
	Entry.Identifier = ResolvePlayerSaveID(PlayerController);
	Entry.EntryType = ECGAS_SaveEntryType::Player;
	if (!CaptureFromASC(ASC, Entry.Snapshot)) return false;

	const int32 Existing = FindEntryIndex(Entry.Identifier);
	if (Existing == INDEX_NONE)
	{
		Entries.Add(MoveTemp(Entry));
	}
	else
	{
		Entries[Existing] = MoveTemp(Entry);
	}
	return true;
}

bool UCGAS_SaveGame::ApplyToPlayerController(APlayerController* PlayerController, bool bAllowSingleEntryFallback) const
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (!IsSaveVersionValid()) return false;
	if (!PlayerController) return false;

	UAbilitySystemComponent* ASC = ResolveASCFromPlayerController(PlayerController);
	if (!ASC) return false;

	FCGAS_SaveEntry Entry;
	TArray<FString> CandidateIds;
	BuildCGASPlayerSaveIDCandidates(PlayerController, CandidateIds);
	bool bFoundEntry = false;
	bool bUsedSingleEntryFallback = false;

	for (const FString& CandidateId : CandidateIds)
	{
		if (FindEntry(CandidateId, Entry) && Entry.EntryType != ECGAS_SaveEntryType::SimNPC)
		{
			bFoundEntry = true;
			break;
		}
	}

	if (!bFoundEntry)
	{
		if (!bAllowSingleEntryFallback) return false;

		// [CGAS-P1-24] 单条目兜底仅统计玩家条目（排除 SimNPC），防止含 NPC 时失效或把单条 NPC 错套给玩家
		int32 MatchingPlayerIndex = INDEX_NONE;
		int32 PlayerCandidateCount = 0;
		for (int32 i = 0; i < Entries.Num(); ++i)
		{
			const FCGAS_SaveEntry& Candidate = Entries[i];
			const bool bIsPlayerCandidate = (Candidate.EntryType == ECGAS_SaveEntryType::Player) ||
				(Candidate.EntryType == ECGAS_SaveEntryType::Unknown && Candidate.Snapshot.SimStatValues.IsEmpty());
			if (bIsPlayerCandidate)
			{
				MatchingPlayerIndex = i;
				++PlayerCandidateCount;
			}
		}

		if (PlayerCandidateCount != 1 || MatchingPlayerIndex == INDEX_NONE) return false;
		Entry = Entries[MatchingPlayerIndex];
		bUsedSingleEntryFallback = true;
	}

	const bool bApplied = ApplyToASC(ASC, Entry.Snapshot);
	if (bApplied && bUsedSingleEntryFallback)
	{
		UE_LOG(LogCGASSaveGame, Log,
			TEXT("[CGAS_SaveGame] 玩家 %s 使用单条目兜底存档恢复 (原存档 ID: %s)。"),
			*ResolvePlayerSaveID(PlayerController),
			*Entry.Identifier);
	}
	return bApplied;
}

bool UCGAS_SaveGame::CaptureFromNPCComponent(USGAS_NPCComponent* Component)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (!Component || Component->SimNPCIdentifier == NAME_None) return false;

	FCGAS_SaveEntry Entry;
	Entry.Identifier = Component->SimNPCIdentifier.ToString();
	Entry.EntryType = ECGAS_SaveEntryType::SimNPC;
	if (!CaptureFromSimComponent(Component, Entry.Snapshot)) return false;

	const int32 Existing = FindEntryIndex(Entry.Identifier);
	if (Existing == INDEX_NONE)
	{
		Entries.Add(MoveTemp(Entry));
	}
	else
	{
		Entries[Existing] = MoveTemp(Entry);
	}
	return true;
}

bool UCGAS_SaveGame::ApplyToNPCComponent(USGAS_NPCComponent* Component) const
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (!IsSaveVersionValid()) return false;
	if (!Component || Component->SimNPCIdentifier == NAME_None) return false;

	FCGAS_SaveEntry Entry;
	if (!FindEntry(Component->SimNPCIdentifier.ToString(), Entry)) return false;
	if (Entry.EntryType == ECGAS_SaveEntryType::Player) return false;

	return ApplyToSimComponent(Component, Entry.Snapshot);
}

// -----------------------------------------------------------------------------
// 批量全局存取
// -----------------------------------------------------------------------------
namespace CGAS_SaveGame_Internal
{
	static UWorld* ResolveWorld(const UObject* WorldContextObject)
	{
		if (!WorldContextObject) return nullptr;
		return GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	}
}

int32 UCGAS_SaveGame::CaptureFromWorld(const UObject* WorldContextObject)
{
	// [CGAS-P1-24] 关闭持久化时顶部直接拦截，避免清空 Entries 或改写 SavedWorldSimTime
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return 0;

	UWorld* World = CGAS_SaveGame_Internal::ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	SaveVersion = LatestSaveVersion;
	Entries.Reset();

	int32 Captured = 0;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC) continue;
		if (CaptureFromPlayerController(PC)) ++Captured;
	}

	if (USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>())
	{
		const double CurTime = SimSub->GetCurrentSimTime();
		SavedWorldSimTime = (FMath::IsFinite(CurTime) && CurTime >= 0.0) ? CurTime : 0.0;
		TArray<USGAS_NPCComponent*> RegisteredComps;
		SimSub->GetAllRegisteredComponents(RegisteredComps);
		for (USGAS_NPCComponent* NPCComp : RegisteredComps)
		{
			if (NPCComp && IsValid(NPCComp) && NPCComp->SimNPCIdentifier != NAME_None)
			{
				if (CaptureFromNPCComponent(NPCComp)) ++Captured;
			}
		}
	}
	else
	{
		for (TObjectIterator<USGAS_NPCComponent> It; It; ++It)
		{
			USGAS_NPCComponent* NPCComp = *It;
			if (NPCComp && !NPCComp->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) && IsValid(NPCComp) && NPCComp->GetWorld() == World && NPCComp->SimNPCIdentifier != NAME_None)
			{
				if (CaptureFromNPCComponent(NPCComp)) ++Captured;
			}
		}
	}

	return Captured;
}

int32 UCGAS_SaveGame::ApplyToWorld(const UObject* WorldContextObject, bool bAllowSingleEntryFallback) const
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return 0;
	if (!IsSaveVersionValid())
	{
		UE_LOG(LogCGASSaveGame, Error,
			TEXT("[CGAS_SaveGame] 拒绝应用不合法或不受支持的 SaveVersion (%d，支持范围 1..%d)。"),
			SaveVersion, LatestSaveVersion);
		return 0;
	}

	UWorld* World = CGAS_SaveGame_Internal::ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	int32 Applied = 0;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC) continue;
		if (ApplyToPlayerController(PC, bAllowSingleEntryFallback)) ++Applied;
	}

	if (USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>())
	{
		if (FMath::IsFinite(SavedWorldSimTime) && SavedWorldSimTime > 0.0)
		{
			SimSub->SetCurrentSimTime(SavedWorldSimTime);
		}
		TArray<USGAS_NPCComponent*> RegisteredComps;
		SimSub->GetAllRegisteredComponents(RegisteredComps);
		for (USGAS_NPCComponent* NPCComp : RegisteredComps)
		{
			if (NPCComp && IsValid(NPCComp) && NPCComp->SimNPCIdentifier != NAME_None)
			{
				if (ApplyToNPCComponent(NPCComp)) ++Applied;
			}
		}
	}
	else
	{
		for (TObjectIterator<USGAS_NPCComponent> It; It; ++It)
		{
			USGAS_NPCComponent* NPCComp = *It;
			if (NPCComp && !NPCComp->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) && IsValid(NPCComp) && NPCComp->GetWorld() == World && NPCComp->SimNPCIdentifier != NAME_None)
			{
				if (ApplyToNPCComponent(NPCComp)) ++Applied;
			}
		}
	}

	return Applied;
}

// -----------------------------------------------------------------------------
// 磁盘 I/O
// -----------------------------------------------------------------------------
bool UCGAS_SaveGame::SaveToSlot(const FString& SlotName, int32 UserIndex)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return false;
	if (SlotName.IsEmpty()) return false;
	return UGameplayStatics::SaveGameToSlot(this, SlotName, UserIndex);
}

UCGAS_SaveGame* UCGAS_SaveGame::LoadFromSlot(const FString& SlotName, int32 UserIndex, bool bCreateIfMissing)
{
	if (SlotName.IsEmpty()) return nullptr;

	if (UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		UCGAS_SaveGame* Loaded = Cast<UCGAS_SaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex));
		if (!Loaded) return nullptr;

		// [CGAS-P2-27] 读档校验 SaveVersion 合法性，拒绝损坏或不受支持的高版本存档
		if (!Loaded->IsSaveVersionValid())
		{
			UE_LOG(LogCGASSaveGame, Error,
				TEXT("[CGAS_SaveGame] 存档槽 '%s' 的 SaveVersion (%d) 无效或不受支持（支持范围 1..%d），已拒绝加载。"),
				*SlotName, Loaded->SaveVersion, LatestSaveVersion);
			return nullptr;
		}
		return Loaded;
	}

	if (bCreateIfMissing) return Cast<UCGAS_SaveGame>(UGameplayStatics::CreateSaveGameObject(UCGAS_SaveGame::StaticClass()));

	return nullptr;
}
