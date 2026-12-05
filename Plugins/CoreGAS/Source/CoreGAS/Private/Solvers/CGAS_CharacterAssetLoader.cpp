// Copyright Cooker. All Rights Reserved.

#include "Solvers/CGAS_CharacterAssetLoader.h"
#include "Engine/AssetManager.h"
#include "UObject/StrongObjectPtr.h"

namespace CGAS_AssetLoaderPrivate
{
	static TUniquePtr<FStreamableManager> GFallbackStreamableManager;

	struct FAsyncClassLoadState
	{
		TSharedPtr<FStreamableHandle> SecondaryHandle;
		bool bCancelled = false;
	};
}

FStreamableManager& FCGAS_CharacterAssetLoader::GetStreamableManager()
{
	if (UAssetManager::IsInitialized()) return UAssetManager::GetStreamableManager();

	if (!CGAS_AssetLoaderPrivate::GFallbackStreamableManager.IsValid())
	{
		CGAS_AssetLoaderPrivate::GFallbackStreamableManager = MakeUnique<FStreamableManager>();
		CGAS_AssetLoaderPrivate::GFallbackStreamableManager->SetManagerName(TEXT("CGAS_FallbackStreamableManager"));
	}
	return *CGAS_AssetLoaderPrivate::GFallbackStreamableManager;
}

void FCGAS_CharacterAssetLoader::ShutdownFallbackStreamableManager()
{
	CGAS_AssetLoaderPrivate::GFallbackStreamableManager.Reset();
}

TSharedPtr<FStreamableHandle> FCGAS_CharacterAssetLoader::LoadClassInfoAsync(
	const TSoftObjectPtr<UCGAS_CharacterClassInfo>& ClassInfoPtr,
	const TArray<FName>& Bundles,
	TFunction<void(UCGAS_CharacterClassInfo*)> OnComplete)
{
	if (ClassInfoPtr.IsNull())
	{
		if (OnComplete) OnComplete(nullptr);
		return nullptr;
	}

	FStreamableManager& Streamable = GetStreamableManager();

	if (UCGAS_CharacterClassInfo* LoadedClassInfo = ClassInfoPtr.Get())
	{
		TArray<FSoftObjectPath> SecondaryPaths;
		LoadedClassInfo->GetAssetPathsForBundles(SecondaryPaths, Bundles);

		if (SecondaryPaths.Num() == 0)
		{
			if (OnComplete) OnComplete(LoadedClassInfo);
			return nullptr;
		}

		// Keep ClassInfo alive across async secondary load via TStrongObjectPtr to prevent GC UAF (CGAS-P1-03).
		TStrongObjectPtr<UCGAS_CharacterClassInfo> StrongClassInfo(LoadedClassInfo);
		TWeakObjectPtr<UCGAS_CharacterClassInfo> WeakClassInfo(LoadedClassInfo);
		return Streamable.RequestAsyncLoad(SecondaryPaths, FStreamableDelegate::CreateLambda([StrongClassInfo, WeakClassInfo, OnComplete]()
		{
			UCGAS_CharacterClassInfo* ValidClassInfo = StrongClassInfo.IsValid() ? StrongClassInfo.Get() : WeakClassInfo.Get();
			if (OnComplete) OnComplete(IsValid(ValidClassInfo) ? ValidClassInfo : nullptr);
		}));
	}

	TSharedRef<CGAS_AssetLoaderPrivate::FAsyncClassLoadState> State = MakeShared<CGAS_AssetLoaderPrivate::FAsyncClassLoadState>();
	TSharedPtr<FStreamableHandle> FirstHandle;
	TSharedRef<TWeakPtr<FStreamableHandle>> FirstHandleWeakRef = MakeShared<TWeakPtr<FStreamableHandle>>();

	FirstHandle = Streamable.RequestAsyncLoad(
		ClassInfoPtr.ToSoftObjectPath(),
		FStreamableDelegate::CreateLambda([ClassInfoPtr, Bundles, OnComplete, State, FirstHandleWeakRef]()
		{
			TSharedPtr<FStreamableHandle> PinnedFirst = FirstHandleWeakRef->Pin();
			if (State->bCancelled || (PinnedFirst.IsValid() && (PinnedFirst->WasCanceled() || !PinnedFirst->IsActive()))) return;

			UCGAS_CharacterClassInfo* ResolvedClassInfo = ClassInfoPtr.Get();
			if (!IsValid(ResolvedClassInfo))
			{
				if (OnComplete) OnComplete(nullptr);
				return;
			}

			TArray<FSoftObjectPath> SecondaryPaths;
			ResolvedClassInfo->GetAssetPathsForBundles(SecondaryPaths, Bundles);

			if (SecondaryPaths.Num() == 0)
			{
				if (OnComplete) OnComplete(ResolvedClassInfo);
				return;
			}

			TStrongObjectPtr<UCGAS_CharacterClassInfo> StrongClassInfo(ResolvedClassInfo);
			TWeakObjectPtr<UCGAS_CharacterClassInfo> WeakClassInfo(ResolvedClassInfo);
			FStreamableManager& InnerStreamable = FCGAS_CharacterAssetLoader::GetStreamableManager();

			// Keep PinnedFirst alive while SecondaryHandle is in flight so a late CancelHandle()/ReleaseHandle()
			// on the returned handle is still observed even after FirstHandle completes.
			State->SecondaryHandle = InnerStreamable.RequestAsyncLoad(
				SecondaryPaths,
				FStreamableDelegate::CreateLambda([StrongClassInfo, WeakClassInfo, OnComplete, State, PinnedFirst]()
				{
					State->SecondaryHandle.Reset();
					if (State->bCancelled) return;
					if (PinnedFirst.IsValid() && (PinnedFirst->WasCanceled() || !PinnedFirst->IsActive())) return;

					UCGAS_CharacterClassInfo* ValidClassInfo = StrongClassInfo.IsValid() ? StrongClassInfo.Get() : WeakClassInfo.Get();
					if (OnComplete) OnComplete(IsValid(ValidClassInfo) ? ValidClassInfo : nullptr);
				}));
		}));

	if (FirstHandle.IsValid())
	{
		*FirstHandleWeakRef = FirstHandle;
		FirstHandle->BindCancelDelegate(FStreamableDelegate::CreateLambda([State]()
		{
			State->bCancelled = true;
			if (State->SecondaryHandle.IsValid())
			{
				State->SecondaryHandle->CancelHandle();
				State->SecondaryHandle.Reset();
			}
		}));
	}

	return FirstHandle;
}

UCGAS_CharacterClassInfo* FCGAS_CharacterAssetLoader::LoadClassInfoSync(
	const TSoftObjectPtr<UCGAS_CharacterClassInfo>& ClassInfoPtr,
	const TArray<FName>& Bundles)
{
	if (ClassInfoPtr.IsNull()) return nullptr;

	UCGAS_CharacterClassInfo* LoadedClassInfo = ClassInfoPtr.LoadSynchronous();
	if (!IsValid(LoadedClassInfo)) return nullptr;

	TArray<FSoftObjectPath> SecondaryPaths;
	LoadedClassInfo->GetAssetPathsForBundles(SecondaryPaths, Bundles);

	if (SecondaryPaths.Num() > 0)
	{
		FStreamableManager& Streamable = GetStreamableManager();
		Streamable.RequestSyncLoad(SecondaryPaths);
	}

	return LoadedClassInfo;
}
