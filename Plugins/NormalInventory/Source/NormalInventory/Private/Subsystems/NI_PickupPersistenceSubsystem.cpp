// Copyright @Xilan

#include "Subsystems/NI_PickupPersistenceSubsystem.h"

#include "Components/NI_ItemComponent.h"
#include "Data/NI_ItemDefinition.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Types/NI_ItemFragment.h"

namespace
{
	void AddPickupActorPersistentIdSuffix(
		const AActor* Actor,
		const FString& ActorToken,
		TArray<FString>& OutSuffixes)
	{
		if (!IsValid(Actor) || ActorToken.IsEmpty()) return;

		OutSuffixes.AddUnique(FString::Printf(TEXT("%s|%s"),
			*Actor->GetClass()->GetPathName(),
			*ActorToken));
	}

	void BuildPickupActorPersistentIdSuffixes(
		const AActor* Actor,
		TArray<FString>& OutSuffixes)
	{
		OutSuffixes.Reset();
		if (!IsValid(Actor)) return;

		// 优先：设计时稳定拾取 ID
		if (const UNI_ItemComponent* ItemComp = Actor->FindComponentByClass<UNI_ItemComponent>())
		{
			const FName PersistentPickupId = ItemComp->GetPersistentPickupId();
			if (!PersistentPickupId.IsNone())
			{
				AddPickupActorPersistentIdSuffix(
					Actor,
					PersistentPickupId.ToString(),
					OutSuffixes);
				return;
			}
		}

		// 确定性位置 Token（优先使用 ItemComp 缓存的初始出生坐标，防止物理位移或爆炸冲击导致拾取持久化 ID 漂移）
		FVector Loc = Actor->GetActorLocation();
		if (const UNI_ItemComponent* ItemComp = Actor->FindComponentByClass<UNI_ItemComponent>())
		{
			FVector InitLoc;
			if (ItemComp->GetInitialSpawnLocation(InitLoc))
			{
				Loc = InitLoc;
			}
		}
		const FString LocationToken = FString::Printf(TEXT("Loc_%lld_%lld_%lld"),
			static_cast<long long>(FMath::RoundToInt64(Loc.X)),
			static_cast<long long>(FMath::RoundToInt64(Loc.Y)),
			static_cast<long long>(FMath::RoundToInt64(Loc.Z)));
		AddPickupActorPersistentIdSuffix(
			Actor,
			LocationToken,
			OutSuffixes);

#if WITH_EDITORONLY_DATA
		const FGuid ActorGuid = Actor->GetActorGuid();
		if (ActorGuid.IsValid())
		{
			AddPickupActorPersistentIdSuffix(
				Actor,
				ActorGuid.ToString(EGuidFormats::Digits),
				OutSuffixes);
		}
#endif
	}

	FString MakePickupActorPersistentIdSuffix(const AActor* Actor)
	{
		TArray<FString> Suffixes;
		BuildPickupActorPersistentIdSuffixes(Actor, Suffixes);
		return Suffixes.Num() > 0 ? Suffixes[0] : FString();
	}

	FString ResolveNormalizedLevelPackageString(const AActor* Actor)
	{
		const FName LevelPackageName = UNI_InventoryStatics::NormalizePieLevelPackageName(Actor);
		return LevelPackageName.IsNone() ? FString() : LevelPackageName.ToString();
	}

	bool ContainsPickupActorId(
		const TSet<FString>& PickedUpActorIds,
		const AActor* Actor)
	{
		if (PickedUpActorIds.IsEmpty() || !IsValid(Actor)) return false;

		const FString LevelPackageName = ResolveNormalizedLevelPackageString(Actor);

		TArray<FString> Suffixes;
		BuildPickupActorPersistentIdSuffixes(Actor, Suffixes);
		for (const FString& Suffix : Suffixes)
		{
			if (Suffix.IsEmpty()) continue;
			// 精确匹配：LevelPackageName|Suffix 进行 O(1) 查找，彻底杜绝跨关卡 EndsWith 误删
			const FString CandidateId = FString::Printf(TEXT("%s|%s"), *LevelPackageName, *Suffix);
			if (PickedUpActorIds.Contains(CandidateId)) return true;
		}

		return false;
	}

	void AddPickupActorPersistentIds(
		const AActor* Actor,
		TSet<FString>& OutActorIds)
	{
		if (!IsValid(Actor)) return;

		const FString LevelPackageName = ResolveNormalizedLevelPackageString(Actor);

		TArray<FString> Suffixes;
		BuildPickupActorPersistentIdSuffixes(Actor, Suffixes);
		for (const FString& Suffix : Suffixes)
		{
			if (!Suffix.IsEmpty())
			{
				OutActorIds.Add(FString::Printf(TEXT("%s|%s"),
					*LevelPackageName,
					*Suffix));
			}
		}
	}
}

bool UNI_PickupPersistenceSubsystem::IsActorEligibleForPickupPersistence(const AActor* Actor)
{
	if (!IsValid(Actor)) return false;
	const UNI_ItemComponent* ItemComp = Actor->FindComponentByClass<UNI_ItemComponent>();
	if (!IsValid(ItemComp)) return false;
	if (Actor->IsNetStartupActor()) return true;
	return ItemComp->ShouldPersistDynamicPickup() && !ItemComp->GetPersistentPickupId().IsNone();
}

FString UNI_PickupPersistenceSubsystem::MakePickupActorPersistentId(
	const AActor* Actor)
{
	if (!IsValid(Actor)) return FString();

	const FString LevelPackageName = ResolveNormalizedLevelPackageString(Actor);

	return FString::Printf(TEXT("%s|%s"),
		*LevelPackageName,
		*MakePickupActorPersistentIdSuffix(Actor));
}

void UNI_PickupPersistenceSubsystem::RecordPickedUpActor(AActor* Actor)
{
	if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnablePickupPersistence) return;
	if (!IsValid(Actor) || !Actor->HasAuthority() || !IsActorEligibleForPickupPersistence(Actor)) return;

	TSet<FString> OutActorIds;
	AddPickupActorPersistentIds(Actor, OutActorIds);
	for (const FString& Id : OutActorIds)
	{
		PickedUpActorIds.Add(Id);
		PartialPickupQuantities.Remove(Id);
	}
}

void UNI_PickupPersistenceSubsystem::RecordPartialPickup(
	AActor* Actor,
	int32 RemainingQuantity)
{
	if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnablePickupPersistence) return;
	if (!IsValid(Actor) || !Actor->HasAuthority() || !IsActorEligibleForPickupPersistence(Actor)) return;

	if (RemainingQuantity <= 0)
	{
		RecordPickedUpActor(Actor);
		return;
	}

	TSet<FString> OutActorIds;
	AddPickupActorPersistentIds(Actor, OutActorIds);
	for (const FString& Id : OutActorIds)
	{
		PartialPickupQuantities.Add(Id, RemainingQuantity);
	}
}

int32 UNI_PickupPersistenceSubsystem::GetRemainingPickupQuantity(
	const AActor* Actor) const
{
	if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnablePickupPersistence) return 0;
	if (PartialPickupQuantities.IsEmpty() || !IsActorEligibleForPickupPersistence(Actor)) return 0;

	const FString LevelPackageName = ResolveNormalizedLevelPackageString(Actor);

	TArray<FString> Suffixes;
	BuildPickupActorPersistentIdSuffixes(Actor, Suffixes);
	for (const FString& Suffix : Suffixes)
	{
		if (Suffix.IsEmpty()) continue;
		const FString CandidateId = FString::Printf(TEXT("%s|%s"), *LevelPackageName, *Suffix);
		if (const int32* FoundQty = PartialPickupQuantities.Find(CandidateId)) return *FoundQty;
	}

	return 0;
}

bool UNI_PickupPersistenceSubsystem::IsActorRecordedPickedUp(
	const AActor* Actor) const
{
	if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnablePickupPersistence) return false;
	if (!IsActorEligibleForPickupPersistence(Actor)) return false;
	return ContainsPickupActorId(PickedUpActorIds, Actor);
}

void UNI_PickupPersistenceSubsystem::SetPickedUpActorIds(
	const TArray<FString>& InActorIds)
{
	PickedUpActorIds.Reset();
	for (const FString& ActorId : InActorIds)
	{
		if (!ActorId.IsEmpty())
		{
			PickedUpActorIds.Add(ActorId);
		}
	}
}

void UNI_PickupPersistenceSubsystem::GetPickedUpActorIds(
	TArray<FString>& OutActorIds) const
{
	OutActorIds.Reset();
	OutActorIds.Reserve(PickedUpActorIds.Num());
	for (const FString& ActorId : PickedUpActorIds)
	{
		OutActorIds.Add(ActorId);
	}
	OutActorIds.Sort();
}

void UNI_PickupPersistenceSubsystem::SetPartialPickupQuantities(
	const TMap<FString, int32>& InQuantities)
{
	PartialPickupQuantities = InQuantities;
}

void UNI_PickupPersistenceSubsystem::GetPartialPickupQuantities(
	TMap<FString, int32>& OutQuantities) const
{
	OutQuantities = PartialPickupQuantities;
}

int32 UNI_PickupPersistenceSubsystem::RemovePickedUpActorsFromWorld() const
{
	if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnablePickupPersistence) return 0;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || (PickedUpActorIds.IsEmpty() && PartialPickupQuantities.IsEmpty())) return 0;

	int32 RemovedCount = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || !IsActorEligibleForPickupPersistence(Actor)) continue;

		UNI_ItemComponent* ItemComp = Actor->FindComponentByClass<UNI_ItemComponent>();
		if (!ItemComp) continue;

		if (ContainsPickupActorId(PickedUpActorIds, Actor))
		{
			Actor->Destroy();
			++RemovedCount;
		}
		else
		{
			const int32 RemainingQty = GetRemainingPickupQuantity(Actor);
			if (RemainingQty > 0)
			{
				FNI_ItemManifest Manifest = ItemComp->GetItemManifest();
				int32 MaxAllowedStack = RemainingQty;
				if (Manifest.GetItemTypeTag().IsValid())
				{
					if (Manifest.RequiresSingleInstanceStack())
					{
						MaxAllowedStack = 1;
					}
					else if (const FNI_StackableFragment* StackFrag = Manifest.GetFragment<FNI_StackableFragment>())
					{
						MaxAllowedStack = FMath::Max(1, StackFrag->GetMaxStackSize());
					}
					else if (const UNI_ItemDefinition* Def = !Manifest.GetItemDefinition().IsNull()
						? Manifest.GetItemDefinition().LoadSynchronous()
						: UNI_ItemRegistrySubsystem::FindDefinition(Actor, Manifest.GetItemTypeTag()))
					{
						MaxAllowedStack = FMath::Max(1, Def->GetMaxStackSize());
					}
				}
				const int32 ClampedQty = FMath::Clamp(RemainingQty, 1, FMath::Max(1, MaxAllowedStack));
				ItemComp->SetPickupQuantity(ClampedQty);
				if (Manifest.GetItemTypeTag().IsValid())
				{
					if (FNI_StackableFragment* Stackable = Manifest.GetMutableFragmentNoMutationMark<FNI_StackableFragment>())
					{
						Stackable->SetStackCount(ClampedQty);
					}
					Manifest.SetTotalStackCount(ClampedQty);
					ItemComp->InitItemManifest(MoveTemp(Manifest));
				}
			}
		}
	}

	return RemovedCount;
}
