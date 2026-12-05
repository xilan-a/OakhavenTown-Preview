// Copyright Cooker. All Rights Reserved.

#include "Modules/CGAS_CharacterInitializer.h"
#include "CoreGAS.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Modules/CGAS_BackendProfile.h"
#include "SaveGame/CGAS_SaveGame.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Actors/CGAS_CharacterBase.h"
#include "Actors/CGAS_PlayerCharacter.h"
#include "Actors/CGAS_PlayerState.h"
#include "Actors/SGAS_NPCPawn.h"
#include "Animation/AnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Data/SGAS_TagRegistry.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "HAL/CriticalSection.h"
#include "Materials/MaterialInterface.h"
#include "Math/RandomStream.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Types/CGAS_Tags.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "AbilitySystemInterface.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "UObject/ObjectKey.h"
#include "UObject/Package.h"
#if WITH_EDITOR
#include "Editor.h"
#endif

namespace CGAS_Initializer_Internal
{
	struct FDemotedPersistentEffectCache
	{
		TWeakObjectPtr<AActor> Actor;
		TArray<FCGAS_PersistentEffectEntry> PersistentEffects;
	};

	static FRWLock GFeatureInstallerLock;
	static TArray<TSharedRef<ICGAS_CharacterFeatureInstaller>> GFeatureInstallers;
	static FCGAS_OnCharacterInitializedNative GOnCharacterInitializedDelegate;
	static FCGAS_OnCharacterPromotedNative GOnCharacterPromotedDelegate;
	static FCGAS_OnCharacterDemotedNative GOnCharacterDemotedDelegate;
	static TMap<FObjectKey, FDemotedPersistentEffectCache> GDemotedPersistentEffects;

#if WITH_EDITOR
	static FDelegateHandle GEndPIEHandle;

	static void CleanupStaleEntriesAndPIEListeners()
	{
		// 压缩并移除委托列表中已失效（含 PIE 销毁后失效）的弱 UObject 绑定，不触及持久静态/模块回调
		GOnCharacterInitializedDelegate.RemoveAll(nullptr);
		GOnCharacterPromotedDelegate.RemoveAll(nullptr);
		GOnCharacterDemotedDelegate.RemoveAll(nullptr);

		for (auto It = GDemotedPersistentEffects.CreateIterator(); It; ++It)
		{
			const AActor* CachedActor = It.Value().Actor.Get();
			if (!CachedActor || (CachedActor->GetWorld() && CachedActor->GetWorld()->IsPlayInEditor()))
			{
				It.RemoveCurrent();
			}
		}
	}

	static void EnsureEndPIEHookRegistered()
	{
		if (GEndPIEHandle.IsValid()) return;
		GEndPIEHandle = FEditorDelegates::EndPIE.AddLambda([](const bool)
		{
			CleanupStaleEntriesAndPIEListeners();
		});
	}

	static void UnregisterEndPIEHook()
	{
		if (!GEndPIEHandle.IsValid()) return;
		FEditorDelegates::EndPIE.Remove(GEndPIEHandle);
		GEndPIEHandle.Reset();
	}
#endif

	static void PruneStaleDemotedPersistentEffects()
	{
		for (auto It = GDemotedPersistentEffects.CreateIterator(); It; ++It)
		{
			if (!It.Value().Actor.IsValid()) It.RemoveCurrent();
		}
	}

	/** 通用加权随机索引抽取 helper，消除 EvaluateCharacterTemplate 中 4 处重复逻辑 (CGAS-P3-04) */
	template <typename TEntry, typename TWeightGetter>
	static int32 PickWeightedEntryIndex(const TArray<TEntry>& Entries, FRandomStream& Stream, TWeightGetter GetWeight, float MinWeightFloor = 0.0f)
	{
		if (Entries.IsEmpty()) return INDEX_NONE;

		float TotalWeight = 0.0f;
		for (const TEntry& Entry : Entries)
		{
			const float W = FMath::Max(MinWeightFloor, GetWeight(Entry));
			if (W > 0.0f) TotalWeight += W;
		}
		if (TotalWeight <= 0.0f) return INDEX_NONE;

		float Roll = Stream.FRandRange(0.0f, TotalWeight);
		for (int32 Idx = 0; Idx < Entries.Num(); ++Idx)
		{
			const float W = FMath::Max(MinWeightFloor, GetWeight(Entries[Idx]));
			Roll -= W;
			if (Roll <= 0.0f) return Idx;
		}
		return Entries.Num() - 1;
	}

	/** 通用 Max* 优先排序属性覆写 helper，消除 3 处重复排序逻辑 (CGAS-P3-04) */
	static void ApplyAttributePairsMaxFirst(
		UAbilitySystemComponent* ASC,
		TArray<TPair<FGameplayAttribute, float>>& AttrPairs,
		const UCGAS_CharacterClassInfo* ContextClassInfo = nullptr,
		bool bLogMissingAttributeSet = false)
	{
		if (!ASC || AttrPairs.IsEmpty()) return;

		AttrPairs.StableSort([](const TPair<FGameplayAttribute, float>& A, const TPair<FGameplayAttribute, float>& B)
		{
			const bool bALimit = A.Key.GetName().Contains(TEXT("Max"));
			const bool bBLimit = B.Key.GetName().Contains(TEXT("Max"));
			return bALimit && !bBLimit;
		});

		for (const TPair<FGameplayAttribute, float>& Pair : AttrPairs)
		{
			if (!Pair.Key.IsValid() || !FMath::IsFinite(Pair.Value)) continue;

			if (!ASC->HasAttributeSetForAttribute(Pair.Key))
			{
				if (bLogMissingAttributeSet)
				{
					UE_LOG(LogCoreGAS, Warning,
						TEXT("[CoreGAS] CharacterClassInfo '%s' configures attribute '%s', but ASC '%s' has no matching AttributeSet."),
						*GetNameSafe(ContextClassInfo), *Pair.Key.GetName(), *GetNameSafe(ASC));
				}
				continue;
			}
			ASC->SetNumericAttributeBase(Pair.Key, Pair.Value);
		}
	}

	/** 统一带 FScopedAbilityListLock 且按 (AbilityClass, SourceObject, InputTag) 三元组去重的能力授予 helper (CGAS-P1-26) */
	static void GrantAbilitiesIdempotent(
		UAbilitySystemComponent* ASC,
		const TArray<FCGAS_GrantedAbility>& Abilities,
		UObject* SourceObject,
		int32 FallbackLevel = 1)
	{
		if (!ASC || Abilities.IsEmpty()) return;

		for (const FCGAS_GrantedAbility& Entry : Abilities)
		{
			UClass* AbilityClass = Entry.AbilityClass.LoadSynchronous();
			if (!AbilityClass) continue;

			bool bAlreadyGranted = false;
			{
				FScopedAbilityListLock AbilityListLock(*ASC);
				for (const FGameplayAbilitySpec& ExistingSpec : ASC->GetActivatableAbilities())
				{
					const UGameplayAbility* ExistingAbility = ExistingSpec.Ability;
					if (!ExistingAbility || ExistingAbility->GetClass() != AbilityClass) continue;
					if (ExistingSpec.SourceObject.Get() != SourceObject) continue;

					const bool bInputTagMatches = Entry.InputTag.IsValid()
						? ExistingSpec.GetDynamicSpecSourceTags().HasTagExact(Entry.InputTag)
						: ExistingSpec.GetDynamicSpecSourceTags().IsEmpty();
					if (bInputTagMatches)
					{
						bAlreadyGranted = true;
						break;
					}
				}
			}

			if (bAlreadyGranted) continue;

			const int32 AbilityLevel = Entry.AbilityLevel > 0 ? Entry.AbilityLevel : FMath::Max(1, FallbackLevel);
			FGameplayAbilitySpec AbilitySpec(TSubclassOf<UGameplayAbility>(AbilityClass), AbilityLevel, INDEX_NONE, SourceObject);
			if (Entry.InputTag.IsValid())
			{
				AbilitySpec.GetDynamicSpecSourceTags().AddTag(Entry.InputTag);
			}
			ASC->GiveAbility(AbilitySpec);
		}
	}

	/** 统一解析 Profile 归属的 SourceObject（优先宿主 CharacterClassInfo，保证三处授予路径 SourceObject 一致） */
	static UObject* ResolveAbilitySourceObject(const UCGAS_FullProfile* FullProfile, const UCGAS_CharacterClassInfo* ClassInfo = nullptr)
	{
		if (ClassInfo) return const_cast<UCGAS_CharacterClassInfo*>(ClassInfo);
		if (!FullProfile) return nullptr;
		if (UCGAS_CharacterClassInfo* OuterInfo = FullProfile->GetTypedOuter<UCGAS_CharacterClassInfo>()) return OuterInfo;
		return const_cast<UCGAS_FullProfile*>(FullProfile);
	}

	/** 单次走复制通道设置/清零 LooseTag，避免先非复制后复制导致 CountDelta == 0 吞复制 (CGAS-P0-03 / P1-27) */
	static void SetReplicatedTagCountSinglePass(UAbilitySystemComponent* ASC, const FGameplayTag& Tag, int32 Count)
	{
		if (!ASC || !Tag.IsValid()) return;

		if (UCGAS_AbilitySystemComponent* CGAS_ASC = Cast<UCGAS_AbilitySystemComponent>(ASC))
		{
			const AActor* OwnerActor = CGAS_ASC->GetOwnerActor();
			if (OwnerActor && OwnerActor->HasAuthority())
			{
				CGAS_ASC->SetReplicatedLooseTagCount(Tag, Count);
				return;
			}
		}
		ASC->SetLooseGameplayTagCount(Tag, Count, EGameplayTagReplicationState::TagOnly);
	}

	static UAbilitySystemComponent* FindASCOnActor(AActor* TargetActor)
	{
		if (!TargetActor) return nullptr;
		if (IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(TargetActor))
		{
			if (UAbilitySystemComponent* ASC = ASI->GetAbilitySystemComponent()) return ASC;
		}
		return TargetActor->FindComponentByClass<UAbilitySystemComponent>();
	}

	static int32 TryReadReplicatedSeedFromActor(const AActor* TargetActor)
	{
		if (!TargetActor) return 0;
		if (const ASGAS_NPCPawn* NPCPawn = Cast<ASGAS_NPCPawn>(TargetActor)) return NPCPawn->GetRandomSeed();
		if (const ACGAS_CharacterBase* CharBase = Cast<ACGAS_CharacterBase>(TargetActor)) return CharBase->GetReplicatedCharacterInitData().RandomSeed;
		if (const APlayerState* PS = Cast<APlayerState>(TargetActor))
		{
			if (const ACGAS_CharacterBase* PawnChar = Cast<ACGAS_CharacterBase>(PS->GetPawn())) return PawnChar->GetReplicatedCharacterInitData().RandomSeed;
		}
		if (const USGAS_NPCComponent* NPCComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>()) return NPCComp->GetRandomSeed();
		return 0;
	}
}

void UCGAS_CharacterInitializer::RegisterFeatureInstaller(const TSharedRef<ICGAS_CharacterFeatureInstaller>& Installer)
{
	if (!IsInGameThread())
	{
		UE_LOG(LogCoreGAS, Warning, TEXT("[CoreGAS] RegisterFeatureInstaller('%s') called off GameThread."), *Installer->GetInstallerName().ToString());
	}
#if WITH_EDITOR
	if (IsInGameThread()) CGAS_Initializer_Internal::EnsureEndPIEHookRegistered();
#endif

	const FName Name = Installer->GetInstallerName();
	FWriteScopeLock WriteLock(CGAS_Initializer_Internal::GFeatureInstallerLock);
	CGAS_Initializer_Internal::GFeatureInstallers.RemoveAll([Name](const TSharedRef<ICGAS_CharacterFeatureInstaller>& Existing)
	{
		return Existing->GetInstallerName() == Name;
	});
	CGAS_Initializer_Internal::GFeatureInstallers.Add(Installer);
}

void UCGAS_CharacterInitializer::UnregisterFeatureInstaller(FName InstallerName)
{
	if (!IsInGameThread())
	{
		UE_LOG(LogCoreGAS, Warning, TEXT("[CoreGAS] UnregisterFeatureInstaller('%s') called off GameThread."), *InstallerName.ToString());
	}

	FWriteScopeLock WriteLock(CGAS_Initializer_Internal::GFeatureInstallerLock);
	CGAS_Initializer_Internal::GFeatureInstallers.RemoveAll([InstallerName](const TSharedRef<ICGAS_CharacterFeatureInstaller>& Existing)
	{
		return Existing->GetInstallerName() == InstallerName;
	});
}

TArray<TSharedRef<ICGAS_CharacterFeatureInstaller>> UCGAS_CharacterInitializer::GetFeatureInstallers()
{
	TArray<TSharedRef<ICGAS_CharacterFeatureInstaller>> Sorted;
	{
		FReadScopeLock ReadLock(CGAS_Initializer_Internal::GFeatureInstallerLock);
		Sorted = CGAS_Initializer_Internal::GFeatureInstallers;
	}
	Sorted.Sort([](const TSharedRef<ICGAS_CharacterFeatureInstaller>& A, const TSharedRef<ICGAS_CharacterFeatureInstaller>& B)
	{
		return A->GetExecutionOrder() < B->GetExecutionOrder();
	});
	return Sorted;
}

FCGAS_OnCharacterInitializedNative& UCGAS_CharacterInitializer::OnCharacterInitializedNative()
{
#if WITH_EDITOR
	if (IsInGameThread()) CGAS_Initializer_Internal::EnsureEndPIEHookRegistered();
#endif
	return CGAS_Initializer_Internal::GOnCharacterInitializedDelegate;
}

FCGAS_OnCharacterPromotedNative& UCGAS_CharacterInitializer::OnCharacterPromotedNative()
{
#if WITH_EDITOR
	if (IsInGameThread()) CGAS_Initializer_Internal::EnsureEndPIEHookRegistered();
#endif
	return CGAS_Initializer_Internal::GOnCharacterPromotedDelegate;
}

FCGAS_OnCharacterDemotedNative& UCGAS_CharacterInitializer::OnCharacterDemotedNative()
{
#if WITH_EDITOR
	if (IsInGameThread()) CGAS_Initializer_Internal::EnsureEndPIEHookRegistered();
#endif
	return CGAS_Initializer_Internal::GOnCharacterDemotedDelegate;
}

void UCGAS_CharacterInitializer::ShutdownFeatureInstallersAndDelegates()
{
	{
		FWriteScopeLock WriteLock(CGAS_Initializer_Internal::GFeatureInstallerLock);
		CGAS_Initializer_Internal::GFeatureInstallers.Reset();
	}
	CGAS_Initializer_Internal::GOnCharacterInitializedDelegate.Clear();
	CGAS_Initializer_Internal::GOnCharacterPromotedDelegate.Clear();
	CGAS_Initializer_Internal::GOnCharacterDemotedDelegate.Clear();
	CGAS_Initializer_Internal::GDemotedPersistentEffects.Reset();

#if WITH_EDITOR
	CGAS_Initializer_Internal::UnregisterEndPIEHook();
#endif
	UCGAS_DeveloperSettings::ShutdownRuntimeOverridesAndDelegates();
}

ECGAS_InitResult UCGAS_CharacterInitializer::InitializeCharacter(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo, bool bIsServer)
{
	return InitializeCharacterWithSeed(TargetActor, ClassInfo, 0, bIsServer);
}

bool UCGAS_CharacterInitializer::EvaluateCharacterTemplate(const UCGAS_CharacterClassInfo* ClassInfo, int32 Seed, FCGAS_ResolvedCharacterData& OutResolved, int32 CharacterLevel)
{
	if (!ClassInfo) return false;

	OutResolved = FCGAS_ResolvedCharacterData();
	const bool bIsRandom = ClassInfo->IsRandomTemplate();
	const int32 EffectiveSeed = bIsRandom ? (Seed != 0 ? Seed : 1337) : 0;
	OutResolved.Seed = EffectiveSeed;
	FRandomStream Stream(EffectiveSeed);

	// 1. 基础 PawnConfig 拷贝
	const FCGAS_PawnConfig& PawnCfg = ClassInfo->PawnConfig;
	OutResolved.SkeletalMesh = PawnCfg.SkeletalMesh;
	OutResolved.AnimClass = PawnCfg.AnimClass;
	OutResolved.PreviewAnimation = PawnCfg.PreviewAnimation;
	OutResolved.MeshRelativeTransform = PawnCfg.MeshRelativeTransform;
	OutResolved.UniformScale = 1.0f;
	OutResolved.MaterialOverrides = PawnCfg.MaterialOverrides;
	OutResolved.SocketAttachments = PawnCfg.SocketAttachments;
	OutResolved.CollisionRadius = PawnCfg.CollisionRadius;
	OutResolved.CollisionHalfHeight = PawnCfg.CollisionHalfHeight;
	OutResolved.CollisionProfileName = PawnCfg.CollisionProfileName;
	OutResolved.MaxMoveSpeed = PawnCfg.MaxMoveSpeed;
	OutResolved.MoveAcceleration = PawnCfg.MoveAcceleration;
	OutResolved.MoveDeceleration = PawnCfg.MoveDeceleration;
	OutResolved.TurningBoost = PawnCfg.TurningBoost;

	// 2. 随机外观与体型求值
	float RolledRangeScale = 1.0f;
	if (bIsRandom)
	{
		const FCGAS_RandomGenerationConfig& RandCfg = ClassInfo->RandomGeneration;
		const float MinScale = FMath::Max(0.05f, FMath::Min(RandCfg.ScaleRange.X, RandCfg.ScaleRange.Y));
		const float MaxScale = FMath::Max(MinScale, FMath::Max(RandCfg.ScaleRange.X, RandCfg.ScaleRange.Y));
		RolledRangeScale = Stream.FRandRange(MinScale, MaxScale);
		OutResolved.UniformScale = RolledRangeScale;
		OutResolved.MeshRelativeTransform.SetScale3D(PawnCfg.MeshRelativeTransform.GetScale3D() * OutResolved.UniformScale);

		// 候选骨骼网格体权重抽取
		const int32 PickedMeshIdx = CGAS_Initializer_Internal::PickWeightedEntryIndex(
			RandCfg.WeightedMeshPool,
			Stream,
			[](const FCGAS_WeightedMeshEntry& E) { return E.Weight; },
			0.0f);
		if (RandCfg.WeightedMeshPool.IsValidIndex(PickedMeshIdx))
		{
			const FCGAS_WeightedMeshEntry& Picked = RandCfg.WeightedMeshPool[PickedMeshIdx];
			if (!Picked.SkeletalMesh.IsNull()) OutResolved.SkeletalMesh = Picked.SkeletalMesh;
			if (!Picked.AnimClassOverride.IsNull()) OutResolved.AnimClass = Picked.AnimClassOverride;
			for (const TPair<int32, TSoftObjectPtr<UMaterialInterface>>& MatPair : Picked.MaterialOverrides)
			{
				OutResolved.MaterialOverrides.Add(MatPair.Key, MatPair.Value);
			}
		}

		// 随机可选挂件抽取
		const float ClampedChance = FMath::Clamp(RandCfg.AttachmentSpawnChance, 0.f, 1.f);
		for (const FCGAS_SocketAttachmentEntry& OptAttach : RandCfg.OptionalAttachmentPool)
		{
			if (Stream.FRand() <= ClampedChance)
			{
				OutResolved.SocketAttachments.Add(OptAttach);
			}
		}
	}

	// 3. FullGAS 属性与技能求值
	const UCGAS_FullProfile* FullProfile = ClassInfo->GetFullProfile();
	if (!FullProfile && ClassInfo->GetSimProfile() && ClassInfo->GetSimProfile()->bSupportsPromotionToFullGAS)
	{
		FullProfile = ClassInfo->GetSimProfile()->PromotionFullProfile;
	}
	if (FullProfile)
	{
		for (const FCGAS_InitialAttributeOverride& Override : FullProfile->InitialAttributeOverrides)
		{
			if (!Override.Attribute.IsValid()) continue;
			const float BaseVal = Override.InitialValue.GetValueAtLevel(static_cast<float>(CharacterLevel));
			if (bIsRandom && Override.bRandomizeInRange)
			{
				const float MaxVal = Override.MaxRandomValue.GetValueAtLevel(static_cast<float>(CharacterLevel));
				const float Lo = FMath::Min(BaseVal, MaxVal);
				const float Hi = FMath::Max(BaseVal, MaxVal);
				OutResolved.ResolvedFullAttributes.Add(Override.Attribute, Stream.FRandRange(Lo, Hi));
			}
			else
			{
				OutResolved.ResolvedFullAttributes.Add(Override.Attribute, BaseVal);
			}
		}

		OutResolved.ResolvedAbilities = FullProfile->DefaultAbilities;
		if (bIsRandom && FullProfile->RandomAbilityPool.Num() > 0 && FullProfile->MaxRandomAbilitiesToGrant > 0)
		{
			const int32 MinGrant = FMath::Max(0, FullProfile->MinRandomAbilitiesToGrant);
			const int32 MaxGrant = FMath::Max(MinGrant, FullProfile->MaxRandomAbilitiesToGrant);
			const int32 NumToGrant = FMath::Min(Stream.RandRange(MinGrant, MaxGrant), FullProfile->RandomAbilityPool.Num());
			TArray<FCGAS_WeightedAbilityEntry> Candidates = FullProfile->RandomAbilityPool;
			for (int32 Pick = 0; Pick < NumToGrant && Candidates.Num() > 0; ++Pick)
			{
				const int32 ChosenIdx = CGAS_Initializer_Internal::PickWeightedEntryIndex(
					Candidates,
					Stream,
					[](const FCGAS_WeightedAbilityEntry& E) { return E.Weight; },
					0.01f);
				if (!Candidates.IsValidIndex(ChosenIdx)) break;
				OutResolved.ResolvedAbilities.Add(Candidates[ChosenIdx].Ability);
				Candidates.RemoveAt(ChosenIdx);
			}
		}
	}

	// 4. SimGAS 属性与标签求值
	if (const UCGAS_SimProfile* SimProfile = ClassInfo->GetSimProfile())
	{
		OutResolved.ResolvedSimStats = SimProfile->InitialStatOverrides;
		OutResolved.ResolvedSimTags = SimProfile->InitialTags;

		if (bIsRandom)
		{
			for (const TPair<FSGAS_StatId, FCGAS_SimStatRange>& RangePair : SimProfile->RandomStatRanges)
			{
				if (!RangePair.Key.IsValid()) continue;
				const int32 Lo = FMath::Min<int32>(RangePair.Value.MinValue, RangePair.Value.MaxValue);
				const int32 Hi = FMath::Max<int32>(RangePair.Value.MinValue, RangePair.Value.MaxValue);
				OutResolved.ResolvedSimStats.Add(RangePair.Key, static_cast<uint8>(Stream.RandRange(Lo, Hi)));
			}

			if (SimProfile->RandomSimTagPool.Num() > 0 && SimProfile->MaxRandomTagsToGrant > 0)
			{
				const int32 MinTags = FMath::Max(0, SimProfile->MinRandomTagsToGrant);
				const int32 MaxTags = FMath::Max(MinTags, SimProfile->MaxRandomTagsToGrant);
				const int32 NumToGrant = FMath::Min(Stream.RandRange(MinTags, MaxTags), SimProfile->RandomSimTagPool.Num());
				TArray<FCGAS_WeightedSimTagEntry> Candidates = SimProfile->RandomSimTagPool;
				for (int32 Pick = 0; Pick < NumToGrant && Candidates.Num() > 0; ++Pick)
				{
					const int32 ChosenIdx = CGAS_Initializer_Internal::PickWeightedEntryIndex(
						Candidates,
						Stream,
						[](const FCGAS_WeightedSimTagEntry& E) { return E.Weight; },
						0.01f);
					if (!Candidates.IsValidIndex(ChosenIdx)) break;
					if (Candidates[ChosenIdx].Tag.IsValid())
					{
						OutResolved.ResolvedSimTags.AddTag(Candidates[ChosenIdx].Tag);
					}
					Candidates.RemoveAt(ChosenIdx);
				}
			}
		}
	}

	// 5. RPG 角色人设与生理特征求值 (Persona & Physical Profile)
	const FCGAS_CharacterPersonaConfig& PersonaCfg = ClassInfo->PersonaConfig;
	OutResolved.ResolvedGender = PersonaCfg.Gender;
	OutResolved.ResolvedAge = FMath::Max(0, PersonaCfg.Age);
	OutResolved.ResolvedHeightCm = FMath::Max(30.0f, PersonaCfg.HeightCm);
	OutResolved.ResolvedWeightKg = FMath::Max(1.0f, PersonaCfg.WeightKg);
	OutResolved.ResolvedPersonalityTags = PersonaCfg.PersonalityTags;
	OutResolved.ResolvedDisplayName = PersonaCfg.ResolveConcreteFullName(ClassInfo->CharacterDisplayName);

	if (!bIsRandom)
	{
		if (PersonaCfg.bLinkHeightToMeshScale && PersonaCfg.ReferenceHeightCm > 1.0f)
		{
			OutResolved.UniformScale = FMath::Clamp(OutResolved.ResolvedHeightCm / PersonaCfg.ReferenceHeightCm, 0.2f, 5.0f);
			OutResolved.MeshRelativeTransform.SetScale3D(PawnCfg.MeshRelativeTransform.GetScale3D() * OutResolved.UniformScale);
		}
	}
	else
	{
		const FCGAS_RandomGenerationConfig& RandCfg = ClassInfo->RandomGeneration;

		// 5.1 随机性别
		if (RandCfg.bRandomizeGender)
		{
			const float MaleW = FMath::Max(0.0f, RandCfg.MaleGenderWeight);
			const float FemaleW = FMath::Max(0.0f, RandCfg.FemaleGenderWeight);
			const float TotalGenderW = MaleW + FemaleW;
			if (TotalGenderW > KINDA_SMALL_NUMBER)
			{
				const float GenderRoll = Stream.FRandRange(0.0f, TotalGenderW);
				OutResolved.ResolvedGender = (GenderRoll <= MaleW) ? ECGAS_CharacterGender::Male : ECGAS_CharacterGender::Female;
			}
		}

		// 5.2 随机姓名 (支持 姓氏+名字 组合池 或 完整姓名池)
		if (RandCfg.bRandomizeName)
		{
			FText PickedName;
			if (RandCfg.bCombineSurnameAndGivenName)
			{
				FText PickedSurname;
				if (RandCfg.RandomSurnamePool.Num() > 0)
				{
					PickedSurname = RandCfg.RandomSurnamePool[Stream.RandRange(0, RandCfg.RandomSurnamePool.Num() - 1)];
				}
				else if (!PersonaCfg.Surname.IsEmptyOrWhitespace())
				{
					PickedSurname = PersonaCfg.Surname;
				}

				const TArray<FText>* GivenPool = &RandCfg.RandomMaleGivenNamePool;
				if (OutResolved.ResolvedGender == ECGAS_CharacterGender::Female && RandCfg.RandomFemaleGivenNamePool.Num() > 0)
				{
					GivenPool = &RandCfg.RandomFemaleGivenNamePool;
				}
				else if (GivenPool->Num() == 0 && RandCfg.RandomFemaleGivenNamePool.Num() > 0)
				{
					GivenPool = &RandCfg.RandomFemaleGivenNamePool;
				}

				FText PickedGiven;
				if (GivenPool && GivenPool->Num() > 0)
				{
					PickedGiven = (*GivenPool)[Stream.RandRange(0, GivenPool->Num() - 1)];
				}
				else if (!PersonaCfg.GivenName.IsEmptyOrWhitespace())
				{
					PickedGiven = PersonaCfg.GivenName;
				}

				const bool bHasS = !PickedSurname.IsEmptyOrWhitespace();
				const bool bHasG = !PickedGiven.IsEmptyOrWhitespace();
				if (bHasS && bHasG)
				{
					PickedName = FText::FromString(FString::Printf(
						TEXT("%s%s%s"),
						*PickedSurname.ToString().TrimStartAndEnd(),
						RandCfg.bSpaceBetweenNameParts ? TEXT(" ") : TEXT(""),
						*PickedGiven.ToString().TrimStartAndEnd()));
				}
				else if (bHasS)
				{
					PickedName = PickedSurname;
				}
				else if (bHasG)
				{
					PickedName = PickedGiven;
				}
			}

			if (PickedName.IsEmptyOrWhitespace() && RandCfg.RandomFullNamePool.Num() > 0)
			{
				PickedName = RandCfg.RandomFullNamePool[Stream.RandRange(0, RandCfg.RandomFullNamePool.Num() - 1)];
			}

			if (!PickedName.IsEmptyOrWhitespace())
			{
				OutResolved.ResolvedDisplayName = PickedName;
			}
		}

		// 5.3 随机年龄
		if (RandCfg.bRandomizeAge)
		{
			const int32 MinAge = FMath::Max(0, FMath::Min(RandCfg.AgeRange.X, RandCfg.AgeRange.Y));
			const int32 MaxAge = FMath::Max(MinAge, FMath::Max(RandCfg.AgeRange.X, RandCfg.AgeRange.Y));
			OutResolved.ResolvedAge = Stream.RandRange(MinAge, MaxAge);
		}

		// 5.4 随机身高与 3D 网格体缩放联动（显式 ECGAS_MeshScaleMode 枚举控制，Auto 兼容旧资产）[CGAS-P2-22]
		if (RandCfg.bRandomizeHeight)
		{
			const float MinH = FMath::Max(30.0f, FMath::Min(RandCfg.HeightCmRange.X, RandCfg.HeightCmRange.Y));
			const float MaxH = FMath::Max(MinH, FMath::Max(RandCfg.HeightCmRange.X, RandCfg.HeightCmRange.Y));
			OutResolved.ResolvedHeightCm = Stream.FRandRange(MinH, MaxH);
		}

		switch (RandCfg.MeshScaleMode)
		{
		case ECGAS_MeshScaleMode::Fixed:
			OutResolved.UniformScale = 1.0f;
			OutResolved.MeshRelativeTransform.SetScale3D(PawnCfg.MeshRelativeTransform.GetScale3D());
			break;
		case ECGAS_MeshScaleMode::UseScaleRange:
			OutResolved.UniformScale = RolledRangeScale;
			OutResolved.MeshRelativeTransform.SetScale3D(PawnCfg.MeshRelativeTransform.GetScale3D() * OutResolved.UniformScale);
			break;
		case ECGAS_MeshScaleMode::LinkFromHeight:
			if (PersonaCfg.ReferenceHeightCm > 1.0f)
			{
				OutResolved.UniformScale = FMath::Clamp(OutResolved.ResolvedHeightCm / PersonaCfg.ReferenceHeightCm, 0.2f, 5.0f);
				OutResolved.MeshRelativeTransform.SetScale3D(PawnCfg.MeshRelativeTransform.GetScale3D() * OutResolved.UniformScale);
			}
			break;
		case ECGAS_MeshScaleMode::Auto:
		default:
		{
			const bool bDefaultScaleRange = RandCfg.ScaleRange.Equals(FVector2D(0.95f, 1.05f), 0.001f);
			if (PersonaCfg.bLinkHeightToMeshScale && PersonaCfg.ReferenceHeightCm > 1.0f && bDefaultScaleRange)
			{
				OutResolved.UniformScale = FMath::Clamp(OutResolved.ResolvedHeightCm / PersonaCfg.ReferenceHeightCm, 0.2f, 5.0f);
				OutResolved.MeshRelativeTransform.SetScale3D(PawnCfg.MeshRelativeTransform.GetScale3D() * OutResolved.UniformScale);
			}
			break;
		}
		}

		// 5.5 随机体重
		if (RandCfg.bRandomizeWeight)
		{
			const float MinW = FMath::Max(1.0f, FMath::Min(RandCfg.WeightKgRange.X, RandCfg.WeightKgRange.Y));
			const float MaxW = FMath::Max(MinW, FMath::Max(RandCfg.WeightKgRange.X, RandCfg.WeightKgRange.Y));
			OutResolved.ResolvedWeightKg = Stream.FRandRange(MinW, MaxW);
		}

		// 5.6 随机性格/人物特质标签抽取
		if (RandCfg.RandomPersonalityTagPool.Num() > 0 && RandCfg.MaxRandomPersonalityTags > 0)
		{
			const int32 MinPTags = FMath::Max(0, RandCfg.MinRandomPersonalityTags);
			const int32 MaxPTags = FMath::Max(MinPTags, RandCfg.MaxRandomPersonalityTags);
			const int32 NumToGrant = FMath::Min(Stream.RandRange(MinPTags, MaxPTags), RandCfg.RandomPersonalityTagPool.Num());
			TArray<FCGAS_WeightedPersonalityTagEntry> Candidates = RandCfg.RandomPersonalityTagPool;
			for (int32 Pick = 0; Pick < NumToGrant && Candidates.Num() > 0; ++Pick)
			{
				const int32 ChosenIdx = CGAS_Initializer_Internal::PickWeightedEntryIndex(
					Candidates,
					Stream,
					[](const FCGAS_WeightedPersonalityTagEntry& E) { return E.Weight; },
					0.01f);
				if (!Candidates.IsValidIndex(ChosenIdx)) break;
				if (Candidates[ChosenIdx].PersonalityTag.IsValid())
				{
					OutResolved.ResolvedPersonalityTags.AddTag(Candidates[ChosenIdx].PersonalityTag);
				}
				Candidates.RemoveAt(ChosenIdx);
			}
		}
	}

	// [CGAS-P2-22] 统一 Concrete / Random 双模式语义：最终确定的 Sim.* 性格特质标签均并入 ResolvedSimTags
	if (ClassInfo->GetSimProfile() != nullptr)
	{
		const FGameplayTag SimRootTag = CGAS_Tags::Sim::Root.GetTag();
		for (const FGameplayTag& PersonaTag : OutResolved.ResolvedPersonalityTags)
		{
			if (PersonaTag.IsValid() && (!SimRootTag.IsValid() || PersonaTag.MatchesTag(SimRootTag)))
			{
				OutResolved.ResolvedSimTags.AddTag(PersonaTag);
			}
		}
	}

	return true;
}

void UCGAS_CharacterInitializer::ApplyPawnPresentationAndMovement(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo, const FCGAS_ResolvedCharacterData& ResolvedData, bool bIsServer)
{
	if (!TargetActor || !ClassInfo) return;

	AActor* EffectiveActor = TargetActor;
	if (const APlayerState* PS = Cast<APlayerState>(TargetActor))
	{
		if (APawn* Pawn = PS->GetPawn()) EffectiveActor = Pawn;
	}
	if (!EffectiveActor) return;

	// 1. 仅针对根碰撞组件更新碰撞参数，避免误伤交互/感知球体 (CGAS-P1-29)
	USceneComponent* RootComp = EffectiveActor->GetRootComponent();
	if (USphereComponent* SphereComp = Cast<USphereComponent>(RootComp))
	{
		if (ResolvedData.CollisionRadius > 0.f) SphereComp->SetSphereRadius(ResolvedData.CollisionRadius);
		if (!ResolvedData.CollisionProfileName.IsNone()) SphereComp->SetCollisionProfileName(ResolvedData.CollisionProfileName);
	}
	else if (UCapsuleComponent* CapsuleComp = Cast<UCapsuleComponent>(RootComp))
	{
		if (ResolvedData.CollisionRadius > 0.f && ResolvedData.CollisionHalfHeight > 0.f)
		{
			CapsuleComp->SetCapsuleSize(ResolvedData.CollisionRadius, ResolvedData.CollisionHalfHeight);
		}
		if (!ResolvedData.CollisionProfileName.IsNone()) CapsuleComp->SetCollisionProfileName(ResolvedData.CollisionProfileName);
	}

	// 2. 主骨骼网格体精准定位：优先 ACharacter::GetMesh() / ASGAS_NPCPawn::GetMeshComponent() (CGAS-P1-29)
	USkeletalMeshComponent* SkelMeshComp = nullptr;
	if (ACharacter* Character = Cast<ACharacter>(EffectiveActor))
	{
		SkelMeshComp = Character->GetMesh();
	}
	else if (ASGAS_NPCPawn* NPCPawn = Cast<ASGAS_NPCPawn>(EffectiveActor))
	{
		SkelMeshComp = NPCPawn->GetMeshComponent();
	}
	if (!SkelMeshComp)
	{
		SkelMeshComp = EffectiveActor->FindComponentByClass<USkeletalMeshComponent>();
	}

	if (SkelMeshComp)
	{
		if (!ResolvedData.SkeletalMesh.IsNull())
		{
			if (USkeletalMesh* LoadedMesh = ResolvedData.SkeletalMesh.LoadSynchronous())
			{
				SkelMeshComp->SetSkeletalMesh(LoadedMesh);
			}
		}

		SkelMeshComp->SetRelativeTransform(ResolvedData.MeshRelativeTransform);

		if (!ResolvedData.AnimClass.IsNull())
		{
			if (UClass* LoadedAnimClass = ResolvedData.AnimClass.LoadSynchronous())
			{
				SkelMeshComp->SetAnimInstanceClass(LoadedAnimClass);
			}
		}

		for (const TPair<int32, TSoftObjectPtr<UMaterialInterface>>& MatPair : ResolvedData.MaterialOverrides)
		{
			if (MatPair.Key >= 0 && !MatPair.Value.IsNull())
			{
				if (UMaterialInterface* LoadedMat = MatPair.Value.LoadSynchronous())
				{
					SkelMeshComp->SetMaterial(MatPair.Key, LoadedMat);
				}
			}
		}

		// 幂等清理旧的动态插槽挂件：销毁前 Rename 到 TransientPackage + MakeUniqueObjectName 彻底避免同帧重名覆写 (CGAS-P1-29)
		static const FName SocketAttachTag(TEXT("CGAS_DynamicSocketAttachment"));
		TArray<UActorComponent*> ExistingAttachments = EffectiveActor->GetComponentsByTag(USceneComponent::StaticClass(), SocketAttachTag);
		for (UActorComponent* Comp : ExistingAttachments)
		{
			if (!Comp) continue;
			Comp->DestroyComponent();
			Comp->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional);
		}

		for (int32 AttachIdx = 0; AttachIdx < ResolvedData.SocketAttachments.Num(); ++AttachIdx)
		{
			const FCGAS_SocketAttachmentEntry& Entry = ResolvedData.SocketAttachments[AttachIdx];
			if (!Entry.StaticMesh.IsNull())
			{
				if (UStaticMesh* LoadedSM = Entry.StaticMesh.LoadSynchronous())
				{
					const FName UniqueSMName = MakeUniqueObjectName(
						EffectiveActor,
						UStaticMeshComponent::StaticClass(),
						FName(*FString::Printf(TEXT("CGAS_SocketSM_%d"), AttachIdx)));
					UStaticMeshComponent* NewSMComp = NewObject<UStaticMeshComponent>(EffectiveActor, UniqueSMName);
					NewSMComp->ComponentTags.Add(SocketAttachTag);
					NewSMComp->SetStaticMesh(LoadedSM);
					NewSMComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					EffectiveActor->AddInstanceComponent(NewSMComp);
					NewSMComp->AttachToComponent(SkelMeshComp, FAttachmentTransformRules::KeepRelativeTransform, Entry.SocketName);
					NewSMComp->SetRelativeTransform(Entry.RelativeTransform);
					NewSMComp->RegisterComponent();
				}
			}
			else if (!Entry.SkeletalMesh.IsNull())
			{
				if (USkeletalMesh* LoadedSK = Entry.SkeletalMesh.LoadSynchronous())
				{
					const FName UniqueSKName = MakeUniqueObjectName(
						EffectiveActor,
						USkeletalMeshComponent::StaticClass(),
						FName(*FString::Printf(TEXT("CGAS_SocketSK_%d"), AttachIdx)));
					USkeletalMeshComponent* NewSKComp = NewObject<USkeletalMeshComponent>(EffectiveActor, UniqueSKName);
					NewSKComp->ComponentTags.Add(SocketAttachTag);
					NewSKComp->SetSkeletalMesh(LoadedSK);
					NewSKComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					EffectiveActor->AddInstanceComponent(NewSKComp);
					NewSKComp->AttachToComponent(SkelMeshComp, FAttachmentTransformRules::KeepRelativeTransform, Entry.SocketName);
					NewSKComp->SetRelativeTransform(Entry.RelativeTransform);
					NewSKComp->RegisterComponent();
				}
			}
		}
	}

	// 3. 轻量移动参数装配 (适配 UFloatingPawnMovement 与 UCharacterMovementComponent)
	if (UFloatingPawnMovement* FloatingMove = EffectiveActor->FindComponentByClass<UFloatingPawnMovement>())
	{
		FloatingMove->MaxSpeed = ResolvedData.MaxMoveSpeed;
		FloatingMove->Acceleration = ResolvedData.MoveAcceleration;
		FloatingMove->Deceleration = ResolvedData.MoveDeceleration;
		FloatingMove->TurningBoost = ResolvedData.TurningBoost;
	}
	else if (UCharacterMovementComponent* CharMove = EffectiveActor->FindComponentByClass<UCharacterMovementComponent>())
	{
		CharMove->MaxWalkSpeed = ResolvedData.MaxMoveSpeed;
		CharMove->MaxAcceleration = ResolvedData.MoveAcceleration;
		CharMove->BrakingDecelerationWalking = ResolvedData.MoveDeceleration;
	}

	// 4. 服务端专属：AIControllerClass 加载设置 + 双基类确定性种子复制同步 (CGAS-P0-07 / P1-29)
	if (bIsServer)
	{
		if (APawn* Pawn = Cast<APawn>(EffectiveActor))
		{
			Pawn->AutoPossessAI = ClassInfo->PawnConfig.AutoPossessAI;
			if (!ClassInfo->PawnConfig.AIControllerClass.IsNull())
			{
				if (UClass* LoadedAIClass = ClassInfo->PawnConfig.AIControllerClass.LoadSynchronous())
				{
					Pawn->AIControllerClass = LoadedAIClass;
				}
			}

			if (ASGAS_NPCPawn* NPCPawn = Cast<ASGAS_NPCPawn>(Pawn))
			{
				NPCPawn->SetReplicatedPawnInitData(const_cast<UCGAS_CharacterClassInfo*>(ClassInfo), ResolvedData.Seed);
			}
			if (ACGAS_CharacterBase* CharBase = Cast<ACGAS_CharacterBase>(Pawn))
			{
				CharBase->SetReplicatedCharacterInitData(ClassInfo, ResolvedData.Seed);
			}
		}
		else if (ACGAS_CharacterBase* CharBase = Cast<ACGAS_CharacterBase>(EffectiveActor))
		{
			CharBase->SetReplicatedCharacterInitData(ClassInfo, ResolvedData.Seed);
		}
	}
}

ECGAS_InitResult UCGAS_CharacterInitializer::InitializeCharacterWithSeed(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo, int32 Seed, bool bIsServer)
{
	if (!TargetActor) return ECGAS_InitResult::Failed_NullActor;
	if (!ClassInfo) return ECGAS_InitResult::Failed_NullClassInfo;

	if (!Stage_ResolveAssets(ClassInfo)) return ECGAS_InitResult::Failed_MissingProfile;

	const ECGAS_CharacterRuntimeMode RuntimeMode = ClassInfo->GetRuntimeMode();

	// [CGAS-P1-27] 入口严格幂等检查：避免重生/重连重复触发 OnCharacterInitialized、FeatureInstaller 或追加随机技能
	if (RuntimeMode == ECGAS_CharacterRuntimeMode::FullGAS)
	{
		const UCGAS_FullProfile* FullProfile = ClassInfo->GetFullProfile();
		if (!FullProfile) return ECGAS_InitResult::Failed_MissingProfile;

		UAbilitySystemComponent* ASC = CGAS_Initializer_Internal::FindASCOnActor(TargetActor);
		if (!ASC) return ECGAS_InitResult::Failed_MissingASC;

		const FGameplayTag InitializedTag = CGAS_Tags::State::Initialized.GetTag();
		if (InitializedTag.IsValid() && ASC->HasMatchingGameplayTag(InitializedTag)) return ECGAS_InitResult::AlreadyInitialized;
	}
	else
	{
		const UCGAS_SimProfile* SimProfile = ClassInfo->GetSimProfile();
		if (!SimProfile) return ECGAS_InitResult::Failed_MissingProfile;

		if (bIsServer)
		{
			if (const USGAS_NPCComponent* ExistingComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>())
			{
				const FSoftObjectPath ExistingClassPath = ExistingComp->GetReplicatedPawnInitData().ClassInfo.ToSoftObjectPath();
				if (ExistingClassPath.IsValid() && ExistingClassPath == FSoftObjectPath(ClassInfo)) return ECGAS_InitResult::AlreadyInitialized;
			}
		}
	}

	// [CGAS-P0-07] 仅服务端允许在 Seed==0 时生成非零随机种子；客户端未收到复制种子前绝不本地自行随机
	int32 EffectiveSeed = Seed;
	if (ClassInfo->IsRandomTemplate() && EffectiveSeed == 0)
	{
		if (bIsServer)
		{
			EffectiveSeed = FMath::RandHelper(MAX_int32 - 1) + 1;
		}
		else
		{
			EffectiveSeed = CGAS_Initializer_Internal::TryReadReplicatedSeedFromActor(TargetActor);
		}
	}

	const bool bCanApplyPresentation = bIsServer || !ClassInfo->IsRandomTemplate() || EffectiveSeed != 0;
	FCGAS_ResolvedCharacterData ResolvedData;
	EvaluateCharacterTemplate(ClassInfo, EffectiveSeed, ResolvedData, 1);

	if (bCanApplyPresentation)
	{
		ApplyPawnPresentationAndMovement(TargetActor, ClassInfo, ResolvedData, bIsServer);
	}

	if (RuntimeMode == ECGAS_CharacterRuntimeMode::FullGAS)
	{
		const UCGAS_FullProfile* FullProfile = ClassInfo->GetFullProfile();
		UAbilitySystemComponent* ASC = CGAS_Initializer_Internal::FindASCOnActor(TargetActor);
		if (!FullProfile) return ECGAS_InitResult::Failed_MissingProfile;
		if (!ASC) return ECGAS_InitResult::Failed_MissingASC;

		Stage_GrantFullGAS(TargetActor, ASC, FullProfile, bIsServer);

		// 若在随机模板模式下抽中了额外候选技能，走统一带锁三元组去重 helper 授予 (CGAS-P1-26)
		if (bIsServer && ClassInfo->IsRandomTemplate())
		{
			CGAS_Initializer_Internal::GrantAbilitiesIdempotent(
				ASC,
				ResolvedData.ResolvedAbilities,
				CGAS_Initializer_Internal::ResolveAbilitySourceObject(FullProfile, ClassInfo),
				1);
		}

		Stage_ApplyFullDefaults(ASC, FullProfile, bIsServer);

		// 若在随机模板模式下有区间随机后的属性值，按 Max* 优先顺序覆写 BaseValue
		if (bIsServer && ClassInfo->IsRandomTemplate() && ResolvedData.ResolvedFullAttributes.Num() > 0)
		{
			TArray<TPair<FGameplayAttribute, float>> OrderedAttrs;
			OrderedAttrs.Reserve(ResolvedData.ResolvedFullAttributes.Num());
			for (const TPair<FGameplayAttribute, float>& Pair : ResolvedData.ResolvedFullAttributes)
			{
				OrderedAttrs.Add(Pair);
			}
			CGAS_Initializer_Internal::ApplyAttributePairsMaxFirst(ASC, OrderedAttrs, ClassInfo, false);
		}
	}
	else
	{
		const UCGAS_SimProfile* SimProfile = ClassInfo->GetSimProfile();
		if (!SimProfile) return ECGAS_InitResult::Failed_MissingProfile;

		// [CGAS-P1-27] SimGAS 挂载与数值/标签注入严格限于服务端权威端
		if (bIsServer)
		{
			USGAS_NPCComponent* NPCComp = nullptr;
			Stage_GrantSimGAS(TargetActor, SimProfile, bIsServer, NPCComp);
			if (NPCComp)
			{
				TArray<USGAS_StatThresholdRuleSet*> LoadedRuleSets;
				for (const TSoftObjectPtr<USGAS_StatThresholdRuleSet>& RuleSetPtr : SimProfile->ThresholdRuleSets)
				{
					if (USGAS_StatThresholdRuleSet* RS = RuleSetPtr.LoadSynchronous()) LoadedRuleSets.Add(RS);
				}
				NPCComp->InitializeFromSimProfileData(
					SimProfile->ResolveStatRegistry(),
					ResolvedData.ResolvedSimStats,
					ResolvedData.ResolvedSimTags,
					LoadedRuleSets,
					SimProfile->bAutoSimulate
				);
				NPCComp->SetReplicatedPawnInitData(ClassInfo, ResolvedData.Seed);
			}
		}
	}

	Stage_Finalize(TargetActor, ClassInfo, bIsServer);
	return ECGAS_InitResult::Success;
}

APawn* UCGAS_CharacterInitializer::SpawnAndInitializePawn(UObject* WorldContextObject, UCGAS_CharacterClassInfo* ClassInfo, const FTransform& SpawnTransform, int32 Seed)
{
	if (!WorldContextObject || !ClassInfo) return nullptr;
	UWorld* World = WorldContextObject->GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return nullptr;

	UClass* PawnClassToSpawn = ASGAS_NPCPawn::StaticClass();
	if (!ClassInfo->PawnConfig.PawnClass.IsNull())
	{
		if (UClass* LoadedClass = ClassInfo->PawnConfig.PawnClass.LoadSynchronous())
		{
			PawnClassToSpawn = LoadedClass;
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	APawn* SpawnedPawn = World->SpawnActor<APawn>(PawnClassToSpawn, SpawnTransform, SpawnParams);
	if (!SpawnedPawn) return nullptr;

	InitializeCharacterWithSeed(SpawnedPawn, ClassInfo, Seed, SpawnedPawn->HasAuthority());
	return SpawnedPawn;
}

ECGAS_InitResult UCGAS_CharacterInitializer::InitializePlayer(AController* Controller, ACGAS_PlayerState* PS, ACGAS_PlayerCharacter* Pawn, UCGAS_CharacterClassInfo* ClassInfo, bool bIsServer)
{
	if (!PS) return ECGAS_InitResult::Failed_NullActor;

	UAbilitySystemComponent* ASC = PS->GetAbilitySystemComponent();
	if (!ASC) return ECGAS_InitResult::Failed_MissingASC;

	// 无论服务端还是客户端，均必须重连 AvatarActor (Pawn)
	ASC->InitAbilityActorInfo(PS, Pawn);

	if (!ClassInfo)
	{
		// [CGAS-P0-04] 使用 !IsNull() 替代 IsValid()，防止冷启动未预加载资产时 100% 跳过 LoadSynchronous
		if (Pawn && !Pawn->CharacterClassInfoSoft.IsNull())
		{
			ClassInfo = Pawn->CharacterClassInfoSoft.LoadSynchronous();
		}
	}

	if (!ClassInfo) return ECGAS_InitResult::Failed_NullClassInfo;

	// [CGAS-P0-07] 统一决定单次 EffectiveSeed，消除 PS 与 Pawn 分支各自抽种/硬编码 Seed=0 的分裂
	int32 EffectiveSeed = 0;
	if (ClassInfo->IsRandomTemplate())
	{
		if (Pawn) EffectiveSeed = Pawn->GetReplicatedCharacterInitData().RandomSeed;
		if (EffectiveSeed == 0 && bIsServer)
		{
			EffectiveSeed = FMath::RandHelper(MAX_int32 - 1) + 1;
		}
	}

	// 执行具有严格幂等保护的通用初始化管线
	const ECGAS_InitResult Result = InitializeCharacterWithSeed(PS, ClassInfo, EffectiveSeed, bIsServer);

	if (Pawn)
	{
		// 玩家重生（AlreadyInitialized）或 PS->GetPawn() != Pawn 时，仅重绑新 Pawn 的外观与复制种子，不重复触发 Stage_Finalize / FeatureInstaller
		if (Result == ECGAS_InitResult::AlreadyInitialized || PS->GetPawn() != Pawn)
		{
			const bool bCanApplyPresentation = bIsServer || !ClassInfo->IsRandomTemplate() || EffectiveSeed != 0;
			if (bCanApplyPresentation)
			{
				FCGAS_ResolvedCharacterData PlayerResolved;
				if (EvaluateCharacterTemplate(ClassInfo, EffectiveSeed, PlayerResolved, 1))
				{
					ApplyPawnPresentationAndMovement(Pawn, ClassInfo, PlayerResolved, bIsServer);
				}
			}
		}
		Pawn->SetCharacterReady(true);
	}

	return Result;
}

ECGAS_InitResult UCGAS_CharacterInitializer::ReinitializeNPC(AActor* TargetActor, UCGAS_CharacterClassInfo* NewClassInfo)
{
	if (!TargetActor) return ECGAS_InitResult::Failed_NullActor;
	if (!NewClassInfo) return ECGAS_InitResult::Failed_NullClassInfo;
	// [CGAS-P1-27] 强制服务端权威校验
	if (!TargetActor->HasAuthority()) return ECGAS_InitResult::Failed_MissingProfile;

	const UCGAS_CharacterClassInfo* OldClassInfo = nullptr;
	if (ACGAS_CharacterBase* CharBase = Cast<ACGAS_CharacterBase>(TargetActor))
	{
		OldClassInfo = CharBase->CharacterClassInfoSoft.Get();
		CharBase->CharacterClassInfoSoft = NewClassInfo;
	}

	// 换职业时丢弃原职业可能缓存的降级持久 GE 快照
	CGAS_Initializer_Internal::GDemotedPersistentEffects.Remove(FObjectKey(TargetActor));

	if (USGAS_NPCComponent* NPCComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>())
	{
		if (const UCGAS_SimProfile* SimProfile = NewClassInfo->GetSimProfile())
		{
			if (NPCComp->IsPromotedToFullGAS()) DemoteFullToSim(TargetActor, nullptr, SimProfile);

			const int32 NewSeed = NewClassInfo->IsRandomTemplate() ? (FMath::RandHelper(MAX_int32 - 1) + 1) : 0;
			FCGAS_ResolvedCharacterData ResolvedData;
			EvaluateCharacterTemplate(NewClassInfo, NewSeed, ResolvedData, 1);

			// [CGAS-P1-27] 换表后同步刷新模型、材质、挂件、碰撞与移动参数
			ApplyPawnPresentationAndMovement(TargetActor, NewClassInfo, ResolvedData, true);

			TArray<USGAS_StatThresholdRuleSet*> LoadedRuleSets;
			for (const TSoftObjectPtr<USGAS_StatThresholdRuleSet>& RuleSetPtr : SimProfile->ThresholdRuleSets)
			{
				if (USGAS_StatThresholdRuleSet* RS = RuleSetPtr.LoadSynchronous()) LoadedRuleSets.Add(RS);
			}

			NPCComp->InitializeFromSimProfileData(
				SimProfile->ResolveStatRegistry(),
				ResolvedData.ResolvedSimStats,
				ResolvedData.ResolvedSimTags,
				LoadedRuleSets,
				SimProfile->bAutoSimulate
			);
			NPCComp->SetReplicatedPawnInitData(NewClassInfo, ResolvedData.Seed);

			Stage_Finalize(TargetActor, NewClassInfo, true);
			return ECGAS_InitResult::Success;
		}
	}

	// 若为 FullGAS 模式，重刷初值前先取消技能、按旧 SourceObject 卸载旧职业能力并经复制通道清零幂等标签
	if (UAbilitySystemComponent* ASC = CGAS_Initializer_Internal::FindASCOnActor(TargetActor))
	{
		ASC->CancelAllAbilities();
		if (OldClassInfo)
		{
			TArray<FGameplayAbilitySpecHandle> HandlesToRemove;
			{
				FScopedAbilityListLock AbilityListLock(*ASC);
				for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
				{
					if (Spec.SourceObject.Get() == OldClassInfo) HandlesToRemove.Add(Spec.Handle);
				}
			}
			for (const FGameplayAbilitySpecHandle& Handle : HandlesToRemove)
			{
				ASC->ClearAbility(Handle);
			}
		}

		const FGameplayTag InitializedTag = CGAS_Tags::State::Initialized.GetTag();
		if (InitializedTag.IsValid())
		{
			CGAS_Initializer_Internal::SetReplicatedTagCountSinglePass(ASC, InitializedTag, 0);
		}
	}

	return InitializeCharacter(TargetActor, NewClassInfo, true);
}

bool UCGAS_CharacterInitializer::Stage_ResolveAssets(UCGAS_CharacterClassInfo* ClassInfo)
{
	if (!ClassInfo) return false;
	return ClassInfo->Profile != nullptr;
}

bool UCGAS_CharacterInitializer::Stage_GrantFullGAS(AActor* TargetActor, UAbilitySystemComponent* ASC, const UCGAS_FullProfile* FullProfile, bool bIsServer)
{
	if (!ASC || !FullProfile) return false;

	// 1. 动态配置网络复制模式 (WP2.5)
	if (UCGAS_AbilitySystemComponent* CGAS_ASC = Cast<UCGAS_AbilitySystemComponent>(ASC))
	{
		CGAS_ASC->ApplyProfileReplicationMode(FullProfile);
	}

	// 2. [CGAS-P1-26] 仅服务端权威端创建并注册 AttributeSets，杜绝客户端本地新建僵尸属性集被复制顶替
	if (bIsServer)
	{
		for (const TSoftClassPtr<UAttributeSet>& SoftSetClass : FullProfile->AttributeSets)
		{
			UClass* SetClass = SoftSetClass.LoadSynchronous();
			if (!SetClass) continue;

			if (!ASC->GetAttributeSet(SetClass))
			{
				UAttributeSet* NewSet = NewObject<UAttributeSet>(ASC->GetOwner(), SetClass);
				ASC->AddSpawnedAttribute(NewSet);
			}
		}
	}

	// 更新属性源门面委托绑定（客户端在属性集复制到达后亦会由 OnRep 补偿重绑）
	if (UCGAS_AbilitySystemComponent* CGAS_ASC = Cast<UCGAS_AbilitySystemComponent>(ASC))
	{
		CGAS_ASC->BindAttributeSourceDelegates();
	}

	// 3. [CGAS-P1-26] 仅服务端权威端经统一带锁三元组去重 helper 授予能力
	if (bIsServer)
	{
		CGAS_Initializer_Internal::GrantAbilitiesIdempotent(
			ASC,
			FullProfile->DefaultAbilities,
			CGAS_Initializer_Internal::ResolveAbilitySourceObject(FullProfile),
			1);
	}

	return true;
}

bool UCGAS_CharacterInitializer::Stage_GrantSimGAS(AActor* TargetActor, const UCGAS_SimProfile* SimProfile, bool bIsServer, USGAS_NPCComponent*& OutNPCComp)
{
	if (!TargetActor || !SimProfile) return false;

	OutNPCComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>();
	if (!OutNPCComp && bIsServer)
	{
		OutNPCComp = NewObject<USGAS_NPCComponent>(TargetActor, TEXT("SGAS_NPCComponent"));
		TargetActor->AddOwnedComponent(OutNPCComp);
		OutNPCComp->RegisterComponent();
	}

	return OutNPCComp != nullptr;
}

bool UCGAS_CharacterInitializer::Stage_ApplyFullDefaults(UAbilitySystemComponent* ASC, const UCGAS_FullProfile* FullProfile, bool bIsServer)
{
	if (!ASC || !FullProfile || !bIsServer) return false;

	// 幂等保护：若该 ASC 已经初始化过默认属性，跳过初始化 GE 防止重生或重新 Possession 时覆盖 Buff 与当前数值
	const FGameplayTag InitializedTag = CGAS_Tags::State::Initialized.GetTag();
	if (InitializedTag.IsValid() && ASC->HasMatchingGameplayTag(InitializedTag)) return true;

	// 1. 施加默认属性 GE
	if (!FullProfile->DefaultAttributes.IsNull())
	{
		if (UClass* GEClass = FullProfile->DefaultAttributes.LoadSynchronous())
		{
			FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
			Context.AddSourceObject(ASC->GetOwner());
			ASC->ApplyGameplayEffectToSelf(GEClass->GetDefaultObject<UGameplayEffect>(), 1.f, Context);
		}
	}

	// 2. 覆盖特定属性 BaseValue：使用统一 Max* 优先 helper 防止数值被截断
	TArray<TPair<FGameplayAttribute, float>> OrderedAttrs;
	OrderedAttrs.Reserve(FullProfile->InitialAttributeOverrides.Num());
	for (const FCGAS_InitialAttributeOverride& Override : FullProfile->InitialAttributeOverrides)
	{
		if (Override.Attribute.IsValid())
		{
			OrderedAttrs.Emplace(Override.Attribute, Override.InitialValue.GetValueAtLevel(1.f));
		}
	}
	CGAS_Initializer_Internal::ApplyAttributePairsMaxFirst(ASC, OrderedAttrs);

	// [CGAS-P1-27] 走单次复制通道写入 State.Initialized，确保客户端同步感知已初始化态
	if (InitializedTag.IsValid())
	{
		CGAS_Initializer_Internal::SetReplicatedTagCountSinglePass(ASC, InitializedTag, 1);
	}

	return true;
}

void UCGAS_CharacterInitializer::ApplyClassInfoAttributeDefaults(AActor* AvatarActor, UAbilitySystemComponent* ASC, const UCGAS_CharacterClassInfo* ClassInfo, int32 Level)
{
	if (!ASC || !ClassInfo) return;

	const UCGAS_FullProfile* FullProfile = ClassInfo->GetFullProfile();
	if (!FullProfile) return;

	TSubclassOf<UGameplayEffect> DefaultAttributesClass = nullptr;
	if (!FullProfile->DefaultAttributes.IsNull())
	{
		DefaultAttributesClass = FullProfile->DefaultAttributes.LoadSynchronous();
	}

	if (DefaultAttributesClass)
	{
		FGameplayEffectContextHandle ContextHandle = ASC->MakeEffectContext();
		ContextHandle.AddInstigator(AvatarActor, AvatarActor);

		FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(DefaultAttributesClass, Level, ContextHandle);
		if (SpecHandle.IsValid())
		{
			ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
		}
	}

	TArray<TPair<FGameplayAttribute, float>> OrderedAttrs;
	OrderedAttrs.Reserve(FullProfile->InitialAttributeOverrides.Num());
	for (const FCGAS_InitialAttributeOverride& Entry : FullProfile->InitialAttributeOverrides)
	{
		if (Entry.Attribute.IsValid())
		{
			OrderedAttrs.Emplace(Entry.Attribute, Entry.InitialValue.GetValueAtLevel(static_cast<float>(Level)));
		}
	}
	CGAS_Initializer_Internal::ApplyAttributePairsMaxFirst(ASC, OrderedAttrs, ClassInfo, true);
}

void UCGAS_CharacterInitializer::GrantClassInfoAbilities(UAbilitySystemComponent* ASC, UCGAS_CharacterClassInfo* ClassInfo, int32 Level)
{
	if (!ASC || !ClassInfo) return;

	const UCGAS_FullProfile* FullProfile = ClassInfo->GetFullProfile();
	if (!FullProfile) return;

	CGAS_Initializer_Internal::GrantAbilitiesIdempotent(
		ASC,
		FullProfile->DefaultAbilities,
		ClassInfo,
		Level);
}

bool UCGAS_CharacterInitializer::Stage_ApplySimDefaults(USGAS_NPCComponent* NPCComp, const UCGAS_SimProfile* SimProfile, bool bIsServer)
{
	if (!NPCComp || !SimProfile || !bIsServer) return false;

	TArray<USGAS_StatThresholdRuleSet*> LoadedRuleSets;
	for (const TSoftObjectPtr<USGAS_StatThresholdRuleSet>& RuleSetPtr : SimProfile->ThresholdRuleSets)
	{
		if (USGAS_StatThresholdRuleSet* RS = RuleSetPtr.LoadSynchronous()) LoadedRuleSets.Add(RS);
	}

	NPCComp->InitializeFromSimProfileData(
		SimProfile->ResolveStatRegistry(),
		SimProfile->InitialStatOverrides,
		SimProfile->InitialTags,
		LoadedRuleSets,
		SimProfile->bAutoSimulate
	);

	return true;
}

void UCGAS_CharacterInitializer::Stage_Finalize(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo, bool bIsServer)
{
	if (!TargetActor) return;

	// 若 TargetActor 是 PlayerState，自动解析其当前控制的 Avatar Pawn 传递给外部特征装配器
	AActor* EffectiveAvatar = TargetActor;
	if (const APlayerState* PS = Cast<APlayerState>(TargetActor))
	{
		if (APawn* Pawn = PS->GetPawn()) EffectiveAvatar = Pawn;
	}

	// 进一步兜底：若未通过 PS 获取到 Pawn（如多人客户端模拟代理或过早初始化时），从 ASC->GetAvatarActor() 获取
	if (EffectiveAvatar == TargetActor)
	{
		const UAbilitySystemComponent* ASC = CGAS_Initializer_Internal::FindASCOnActor(TargetActor);
		if (ASC && ASC->GetAvatarActor())
		{
			EffectiveAvatar = ASC->GetAvatarActor();
		}
	}

	if (ACGAS_CharacterBase* CharacterBase = Cast<ACGAS_CharacterBase>(EffectiveAvatar)) CharacterBase->SetCharacterReady(true);
	else if (ACGAS_CharacterBase* TargetChar = Cast<ACGAS_CharacterBase>(TargetActor)) TargetChar->SetCharacterReady(true);

	const TArray<TSharedRef<ICGAS_CharacterFeatureInstaller>> Installers = GetFeatureInstallers();
	for (const TSharedRef<ICGAS_CharacterFeatureInstaller>& Installer : Installers)
	{
		Installer->OnCharacterInitialized(EffectiveAvatar, ClassInfo, bIsServer);
	}

	CGAS_Initializer_Internal::GOnCharacterInitializedDelegate.Broadcast(EffectiveAvatar, ClassInfo, bIsServer);
}

ECGAS_InitResult UCGAS_CharacterInitializer::PromoteSimToFull(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo, const UCGAS_FullProfile* FullProfileOverride)
{
	if (!TargetActor) return ECGAS_InitResult::Failed_NullActor;
	// [CGAS-P0-06] 强制服务端权威守卫
	if (!TargetActor->HasAuthority()) return ECGAS_InitResult::Failed_MissingProfile;

	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableSimToFullPromotion) return ECGAS_InitResult::Failed_MissingProfile;

	USGAS_NPCComponent* NPCComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>();
	if (!NPCComp) return ECGAS_InitResult::Failed_MissingProfile;

	// [CGAS-P0-06] 幂等守卫：已晋升的 NPC 绝不二次覆写实战血量或重复触发晋升委托
	if (NPCComp->IsPromotedToFullGAS()) return ECGAS_InitResult::AlreadyInitialized;

	const UCGAS_FullProfile* FullProfile = FullProfileOverride;
	if (!FullProfile && ClassInfo)
	{
		FullProfile = ClassInfo->GetFullProfile();
		if (!FullProfile)
		{
			if (const UCGAS_SimProfile* Sim = ClassInfo->GetSimProfile())
			{
				if (Sim->bSupportsPromotionToFullGAS && Sim->PromotionFullProfile)
				{
					FullProfile = Sim->PromotionFullProfile;
				}
			}
		}
	}
	if (!FullProfile) return ECGAS_InitResult::Failed_MissingProfile;

	// [CGAS-P0-06 / P0-09] 晋升前先结清休眠衰减并立刻失效 Sim 堆调度事件，防止残留事件触发死循环
	if (const UWorld* World = TargetActor->GetWorld())
	{
		if (USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			NPCComp->AdvanceSimulation(Sub->GetCurrentSimTime());
		}
	}
	NPCComp->InvalidateScheduledEvents();

	// 1. 获取或动态创建 ASC
	UAbilitySystemComponent* ASC = TargetActor->FindComponentByClass<UAbilitySystemComponent>();
	if (!ASC)
	{
		ASC = NewObject<UCGAS_AbilitySystemComponent>(TargetActor, TEXT("AbilitySystemComponent"));
		TargetActor->AddOwnedComponent(ASC);
		ASC->RegisterComponent();
	}

	ASC->InitAbilityActorInfo(TargetActor, TargetActor);
	ASC->SetComponentTickEnabled(true);
	ASC->SetIsReplicated(true);

	Stage_GrantFullGAS(TargetActor, ASC, FullProfile, true);
	Stage_ApplyFullDefaults(ASC, FullProfile, true);

	// 2. 状态与数值迁移 (Sim Tag -> ASC Replicated Loose Tags, Sim Stats -> ASC Attributes)
	NPCComp->RemoveAllTagsFromSource(FSGAS_TagSource(FName(TEXT("FullGASPromotion"))));

	FGameplayTagContainer SimOwnedTags;
	NPCComp->GetOwnedTagsContainer(SimOwnedTags);
	for (const FGameplayTag& Tag : SimOwnedTags)
	{
		CGAS_Initializer_Internal::SetReplicatedTagCountSinglePass(ASC, Tag, 1);
	}

	const bool bHasSimHealth = (NPCComp->GetStat(ESGAS_Stat::Health) > 0) ||
		(NPCComp->StatRegistry && NPCComp->StatRegistry->HasStat(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Health)));
	if (bHasSimHealth)
	{
		const float HealthNorm = NPCComp->GetStatNormalized(ESGAS_Stat::Health);
		if (const UCGAS_VitalSet* VitalSet = ASC->GetSet<UCGAS_VitalSet>())
		{
			const float MaxH = VitalSet->GetMaxHealth();
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), MaxH * HealthNorm);
		}
		else if (const UCGAS_AttributeSet* LegacySet = ASC->GetSet<UCGAS_AttributeSet>())
		{
			const float MaxH = LegacySet->GetMaxHealth();
			ASC->SetNumericAttributeBase(UCGAS_AttributeSet::GetHealthAttribute(), MaxH * HealthNorm);
		}
	}

	const bool bHasSimEnergy = (NPCComp->GetStat(ESGAS_Stat::Energy) > 0) ||
		(NPCComp->StatRegistry && NPCComp->StatRegistry->HasStat(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy)));
	if (bHasSimEnergy)
	{
		const float EnergyNorm = NPCComp->GetStatNormalized(ESGAS_Stat::Energy);
		if (const UCGAS_ResourceSet* ResourceSet = ASC->GetSet<UCGAS_ResourceSet>())
		{
			const float MaxS = ResourceSet->GetMaxStamina();
			ASC->SetNumericAttributeBase(UCGAS_ResourceSet::GetStaminaAttribute(), MaxS * EnergyNorm);
		}
		else if (const UCGAS_AttributeSet* LegacySet = ASC->GetSet<UCGAS_AttributeSet>())
		{
			const float MaxS = LegacySet->GetMaxStamina();
			ASC->SetNumericAttributeBase(UCGAS_AttributeSet::GetStaminaAttribute(), MaxS * EnergyNorm);
		}
	}

	// [CGAS-P0-06] 二次晋升时恢复上次降级前缓存的 SaveEffect 持久 GE 快照
	CGAS_Initializer_Internal::PruneStaleDemotedPersistentEffects();
	const FObjectKey ActorKey(TargetActor);
	if (CGAS_Initializer_Internal::FDemotedPersistentEffectCache* Cached = CGAS_Initializer_Internal::GDemotedPersistentEffects.Find(ActorKey))
	{
		UCGAS_SaveGame::ApplyPersistentEffectsToASC(ASC, Cached->PersistentEffects, /*bClearExistingSaveEffects=*/false);
		CGAS_Initializer_Internal::GDemotedPersistentEffects.Remove(ActorKey);
	}

	// 3. 挂起 NPCComponent 的轻量模拟并提升网络同步频率至 FullGAS 规格 (默认 66Hz)
	NPCComp->bAutoSimulate = false;
	NPCComp->SetPromotedToFullGAS(true);
	TargetActor->SetNetUpdateFrequency(FMath::Max(1.0f, ActiveConfig.PromotedNetUpdateFrequency));

	if (ACGAS_CharacterBase* CharacterBase = Cast<ACGAS_CharacterBase>(TargetActor)) CharacterBase->SetCharacterReady(true);
	const TArray<TSharedRef<ICGAS_CharacterFeatureInstaller>> Installers = GetFeatureInstallers();
	for (const TSharedRef<ICGAS_CharacterFeatureInstaller>& Installer : Installers)
	{
		Installer->OnCharacterPromotedToFull(TargetActor, ClassInfo);
	}
	CGAS_Initializer_Internal::GOnCharacterPromotedDelegate.Broadcast(TargetActor, ClassInfo);

	return ECGAS_InitResult::Success;
}

ECGAS_InitResult UCGAS_CharacterInitializer::DemoteFullToSim(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo, const UCGAS_SimProfile* SimProfileOverride)
{
	if (!TargetActor) return ECGAS_InitResult::Failed_NullActor;
	// [CGAS-P0-06] 强制服务端权威守卫
	if (!TargetActor->HasAuthority()) return ECGAS_InitResult::Failed_MissingProfile;

	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableSimToFullPromotion) return ECGAS_InitResult::Failed_MissingProfile;

	UAbilitySystemComponent* ASC = TargetActor->FindComponentByClass<UAbilitySystemComponent>();
	USGAS_NPCComponent* NPCComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>();

	const UCGAS_SimProfile* SimProfile = SimProfileOverride;
	if (!SimProfile && ClassInfo)
	{
		SimProfile = ClassInfo->GetSimProfile();
	}

	if (!NPCComp && SimProfile)
	{
		Stage_GrantSimGAS(TargetActor, SimProfile, true, NPCComp);
		Stage_ApplySimDefaults(NPCComp, SimProfile, true);
	}

	if (!NPCComp) return ECGAS_InitResult::Failed_MissingProfile;

	if (ASC)
	{
		// 1. [CGAS-P0-06] 在清除 GE 之前，先采集要回写的 Sim.* 标签与持久 GE (SaveEffect) 快照，防止 GE 授予的标签与持久 Buff 丢失
		FGameplayTagContainer SimTagsToWriteBack;
		{
			FGameplayTagContainer PreClearASCTags;
			ASC->GetOwnedGameplayTags(PreClearASCTags);
			const FGameplayTag SimRootTag = CGAS_Tags::Sim::Root.GetTag();
			for (const FGameplayTag& Tag : PreClearASCTags)
			{
				if (SimRootTag.IsValid() && Tag.MatchesTag(SimRootTag) && !NPCComp->HasTag(Tag))
				{
					SimTagsToWriteBack.AddTag(Tag);
				}
			}
		}

		TArray<FCGAS_PersistentEffectEntry> CapturedPersistentEffects;
		UCGAS_SaveGame::CapturePersistentEffectsFromASC(ASC, CapturedPersistentEffects);
		CGAS_Initializer_Internal::PruneStaleDemotedPersistentEffects();
		const FObjectKey ActorKey(TargetActor);
		if (CapturedPersistentEffects.Num() > 0)
		{
			CGAS_Initializer_Internal::FDemotedPersistentEffectCache& CacheEntry = CGAS_Initializer_Internal::GDemotedPersistentEffects.FindOrAdd(ActorKey);
			CacheEntry.Actor = TargetActor;
			CacheEntry.PersistentEffects = MoveTemp(CapturedPersistentEffects);
		}
		else
		{
			CGAS_Initializer_Internal::GDemotedPersistentEffects.Remove(ActorKey);
		}

		// 2. 清理激活技能、蒙太奇与全部活跃 GE
		ASC->CancelAllAbilities();
		ASC->ClearAllAbilities();
		ASC->CurrentMontageStop();
		FGameplayEffectQuery ClearAllQuery;
		ASC->RemoveActiveEffects(ClearAllQuery);

		// 3. 对称清理晋升期间转移至 ASC 的 loose tags（单次复制通道，确保客户端收到清除）
		FGameplayTagContainer SimOwnedTags;
		NPCComp->GetOwnedTagsContainer(SimOwnedTags);
		for (const FGameplayTag& Tag : SimOwnedTags)
		{
			if (ASC->HasMatchingGameplayTag(Tag))
			{
				CGAS_Initializer_Internal::SetReplicatedTagCountSinglePass(ASC, Tag, 0);
			}
		}

		const FGameplayTag InitializedTag = CGAS_Tags::State::Initialized.GetTag();
		if (InitializedTag.IsValid() && ASC->HasMatchingGameplayTag(InitializedTag))
		{
			CGAS_Initializer_Internal::SetReplicatedTagCountSinglePass(ASC, InitializedTag, 0);
		}

		// 4. 将清 GE 前采集到的战斗新 Sim.* 标签安全回写至 NPCComp
		static const FSGAS_TagSource PromotionSource(FName(TEXT("FullGASPromotion")));
		for (const FGameplayTag& Tag : SimTagsToWriteBack)
		{
			if (!NPCComp->HasTag(Tag))
			{
				NPCComp->AddSimTag(Tag, PromotionSource);
			}
		}

		// 5. 回写当前 Health / Stamina 比例至 SimGAS
		float HealthPct = 1.f;
		float StaminaPct = 1.f;

		if (const UCGAS_VitalSet* VitalSet = ASC->GetSet<UCGAS_VitalSet>())
		{
			const float MaxH = VitalSet->GetMaxHealth();
			HealthPct = MaxH > 0.f ? FMath::Clamp(VitalSet->GetHealth() / MaxH, 0.f, 1.f) : 1.f;
		}
		else if (const UCGAS_AttributeSet* LegacySet = ASC->GetSet<UCGAS_AttributeSet>())
		{
			const float MaxH = LegacySet->GetMaxHealth();
			HealthPct = MaxH > 0.f ? FMath::Clamp(LegacySet->GetHealth() / MaxH, 0.f, 1.f) : 1.f;
		}

		if (const UCGAS_ResourceSet* ResourceSet = ASC->GetSet<UCGAS_ResourceSet>())
		{
			const float MaxS = ResourceSet->GetMaxStamina();
			StaminaPct = MaxS > 0.f ? FMath::Clamp(ResourceSet->GetStamina() / MaxS, 0.f, 1.f) : 1.f;
		}
		else if (const UCGAS_AttributeSet* LegacySet = ASC->GetSet<UCGAS_AttributeSet>())
		{
			const float MaxS = LegacySet->GetMaxStamina();
			StaminaPct = MaxS > 0.f ? FMath::Clamp(LegacySet->GetStamina() / MaxS, 0.f, 1.f) : 1.f;
		}

		const bool bHasSimHealth = (NPCComp->GetStat(ESGAS_Stat::Health) > 0) ||
			(NPCComp->StatRegistry && NPCComp->StatRegistry->HasStat(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Health)));
		if (bHasSimHealth)
		{
			const uint8 HealthMax = NPCComp->ResolveMaxValue(ESGAS_Stat::Health);
			NPCComp->SetStat(ESGAS_Stat::Health, static_cast<uint8>(FMath::RoundToInt(HealthPct * (HealthMax > 0 ? HealthMax : 255))));
		}

		const bool bHasSimEnergy = (NPCComp->GetStat(ESGAS_Stat::Energy) > 0) ||
			(NPCComp->StatRegistry && NPCComp->StatRegistry->HasStat(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy)));
		if (bHasSimEnergy)
		{
			const uint8 EnergyMax = NPCComp->ResolveMaxValue(ESGAS_Stat::Energy);
			NPCComp->SetStat(ESGAS_Stat::Energy, static_cast<uint8>(FMath::RoundToInt(StaminaPct * (EnergyMax > 0 ? EnergyMax : 255))));
		}

		// [CGAS-P0-06] 严禁同帧调用 ASC->SetIsReplicated(false)！保持复制通道开启由低 NetUpdateFrequency 节流，确保客户端完成清理同步
		ASC->SetComponentTickEnabled(false);
	}

	// 6. 重新启用 Sim 模拟并同步锚点与降低同步频率至配置值 (默认 2Hz)
	NPCComp->SetPromotedToFullGAS(false);
	NPCComp->bAutoSimulate = SimProfile ? SimProfile->bAutoSimulate : true;
	TargetActor->SetNetUpdateFrequency(FMath::Max(0.1f, ActiveConfig.DemotedNetUpdateFrequency));
	if (UWorld* World = TargetActor->GetWorld())
	{
		if (USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			NPCComp->SetLastSimTime(Sub->GetCurrentSimTime());
			NPCComp->RefreshAllAnchors(Sub->GetCurrentSimTime());
			Sub->ScheduleThresholdEvent(NPCComp);
		}
	}
	NPCComp->EvaluateAllThresholds();

	const TArray<TSharedRef<ICGAS_CharacterFeatureInstaller>> Installers = GetFeatureInstallers();
	for (const TSharedRef<ICGAS_CharacterFeatureInstaller>& Installer : Installers)
	{
		Installer->OnCharacterDemotedToSim(TargetActor, ClassInfo);
	}
	CGAS_Initializer_Internal::GOnCharacterDemotedDelegate.Broadcast(TargetActor, ClassInfo);

	return ECGAS_InitResult::Success;
}
