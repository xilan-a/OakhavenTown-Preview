#include "Actors/CGAS_CharacterBase.h"
#include "CoreGAS.h"
#include "Solvers/CGAS_CharacterAssetLoader.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Modules/CGAS_CharacterInitializer.h"
#include "Net/UnrealNetwork.h"
#include "Net/Core/PushModel/PushModel.h"

ACGAS_CharacterBase::ACGAS_CharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// The base class has no per-frame work. Subclasses can opt back in via PrimaryActorTick.bCanEverTick = true.
	PrimaryActorTick.bCanEverTick = false;
}

void ACGAS_CharacterBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	FDoRepLifetimeParams Params;
	Params.bIsPushBased = true;
	DOREPLIFETIME_WITH_PARAMS_FAST(ACGAS_CharacterBase, ReplicatedCharacterInitData, Params);
}

void ACGAS_CharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ClassLoadingHandle.IsValid())
	{
		ClassLoadingHandle->CancelHandle();
		ClassLoadingHandle.Reset();
	}

	Super::EndPlay(EndPlayReason);
}

UAbilitySystemComponent* ACGAS_CharacterBase::GetAbilitySystemComponent() const
{
	// Base class doesn't hold the ASC. Derived classes must override this.
	return nullptr;
}

void ACGAS_CharacterBase::SetReplicatedCharacterInitData(const UCGAS_CharacterClassInfo* InClassInfo, int32 InRandomSeed)
{
	if (!HasAuthority()) return;

	ReplicatedCharacterInitData.ClassInfo = InClassInfo ? TSoftObjectPtr<UCGAS_CharacterClassInfo>(FSoftObjectPath(InClassInfo)) : TSoftObjectPtr<UCGAS_CharacterClassInfo>();
	ReplicatedCharacterInitData.RandomSeed = InRandomSeed;
	MARK_PROPERTY_DIRTY_FROM_NAME(ACGAS_CharacterBase, ReplicatedCharacterInitData, this);
}

void ACGAS_CharacterBase::OnRep_ReplicatedCharacterInitData()
{
	if (HasAuthority()) return;
	if (ReplicatedCharacterInitData.ClassInfo.IsNull()) return;

	CharacterClassInfoSoft = ReplicatedCharacterInitData.ClassInfo;
	UCGAS_CharacterClassInfo* LoadedInfo = ReplicatedCharacterInitData.ClassInfo.LoadSynchronous();
	if (!LoadedInfo) return;

	FCGAS_ResolvedCharacterData ResolvedData;
	if (UCGAS_CharacterInitializer::EvaluateCharacterTemplate(LoadedInfo, ReplicatedCharacterInitData.RandomSeed, ResolvedData))
	{
		UCGAS_CharacterInitializer::ApplyPawnPresentationAndMovement(this, LoadedInfo, ResolvedData, false);
	}
}

void ACGAS_CharacterBase::StartLoadingCharacterClass(bool bAsync)
{
	if (ClassLoadingHandle.IsValid())
	{
		ClassLoadingHandle->CancelHandle();
		ClassLoadingHandle.Reset();
	}

	if (CharacterClassInfoSoft.IsNull())
	{
		SetCharacterReady(true);
		return;
	}

	if (bAsync)
	{
		ClassLoadingHandle = FCGAS_CharacterAssetLoader::LoadClassInfoAsync(
			CharacterClassInfoSoft,
			TArray<FName>(),
			[WeakThis = TWeakObjectPtr<ACGAS_CharacterBase>(this)](UCGAS_CharacterClassInfo* LoadedInfo)
			{
				if (WeakThis.IsValid()) WeakThis->OnCharacterAssetsLoaded(LoadedInfo);
			});
	}
	else
	{
		UCGAS_CharacterClassInfo* LoadedInfo = FCGAS_CharacterAssetLoader::LoadClassInfoSync(CharacterClassInfoSoft);
		OnCharacterAssetsLoaded(LoadedInfo);
	}
}

void ACGAS_CharacterBase::OnCharacterAssetsLoaded(UCGAS_CharacterClassInfo* LoadedClassInfo)
{
	if (!LoadedClassInfo)
	{
		UE_LOG(LogCoreGAS, Error, TEXT("[CoreGAS] Failed to load CharacterClassInfo '%s' for actor '%s'."),
			*CharacterClassInfoSoft.ToString(), *GetNameSafe(this));
		return;
	}

	UCGAS_CharacterInitializer::InitializeCharacter(this, LoadedClassInfo, HasAuthority());
}

void ACGAS_CharacterBase::SetCharacterReady(bool bReady)
{
	if (bIsCharacterReady == bReady) return;
	bIsCharacterReady = bReady;
	if (bIsCharacterReady) OnCharacterReady.Broadcast(this);
}
