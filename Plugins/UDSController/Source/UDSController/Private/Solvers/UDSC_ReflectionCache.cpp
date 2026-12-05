// Copyright @Cooker Dev

#include "Solvers/UDSC_ReflectionCache.h"
#include "Misc/CoreDelegates.h"
#include "Misc/ScopeLock.h"
#include "UObject/StructOnScope.h"
#if WITH_EDITOR
#include "Editor.h"
#endif

TMap<TWeakObjectPtr<UClass>, FUDSC_ReflectionCache::FClassCache> FUDSC_ReflectionCache::CacheByClass;
FCriticalSection FUDSC_ReflectionCache::CacheLock;

namespace
{
#if WITH_EDITOR
	FDelegateHandle GPostEngineInitHandle;
	FDelegateHandle GBlueprintCompiledHandle;

	void BindBlueprintCompiledDelegate()
	{
		if (GBlueprintCompiledHandle.IsValid() || !GEditor) return;
		GBlueprintCompiledHandle = GEditor->OnBlueprintCompiled().AddLambda([]()
		{
			FUDSC_ReflectionCache::ClearCache();
		});
	}
#endif

	void AddPropertyIfMissing(TMap<FName, TWeakFieldPtr<FProperty>>& Properties, FName Key, FProperty* Prop)
	{
		if (Key.IsNone() || !Prop) return;
		if (!Properties.Contains(Key)) Properties.Add(Key, Prop);
	}

	void AddFunctionIfMissing(TMap<FName, TWeakObjectPtr<UFunction>>& Functions, FName Key, UFunction* Func)
	{
		if (Key.IsNone() || !Func) return;
		if (!Functions.Contains(Key)) Functions.Add(Key, Func);
	}
}

FString FUDSC_ReflectionCache::NormalizeName(const FString& InName)
{
	FString Result;
	Result.Reserve(InName.Len());
	for (const TCHAR C : InName)
	{
		if (FChar::IsAlnum(C))
		{
			Result.AppendChar(FChar::ToLower(C));
		}
	}
	return Result;
}

void FUDSC_ReflectionCache::RepopulateClass(UClass* InClass, FClassCache& OutCache)
{
	OutCache.Properties.Reset();
	OutCache.Functions.Reset();
	OutCache.bPopulated = false;
	EnsureClassPopulated(InClass, OutCache);
}

void FUDSC_ReflectionCache::EnsureClassPopulated(UClass* InClass, FClassCache& OutCache)
{
	if (OutCache.bPopulated || !InClass) return;

	// TFieldIterator iterates derived class -> base class; keep first (most-derived) match per key.
	for (TFieldIterator<FProperty> PropIt(InClass, EFieldIterationFlags::IncludeSuper); PropIt; ++PropIt)
	{
		FProperty* Prop = *PropIt;
		if (!Prop) continue;

		AddPropertyIfMissing(OutCache.Properties, Prop->GetFName(), Prop);

		const FString NormName = NormalizeName(Prop->GetName());
		if (!NormName.IsEmpty()) AddPropertyIfMissing(OutCache.Properties, FName(*NormName), Prop);

		const FString AuthoredName = InClass->GetAuthoredNameForField(Prop);
		if (!AuthoredName.IsEmpty())
		{
			const FString NormAuthoredName = NormalizeName(AuthoredName);
			if (!NormAuthoredName.IsEmpty()) AddPropertyIfMissing(OutCache.Properties, FName(*NormAuthoredName), Prop);
		}

#if WITH_EDITOR
		const FString DisplayName = Prop->GetMetaData(TEXT("DisplayName"));
		if (!DisplayName.IsEmpty())
		{
			const FString NormDisplayName = NormalizeName(DisplayName);
			if (!NormDisplayName.IsEmpty()) AddPropertyIfMissing(OutCache.Properties, FName(*NormDisplayName), Prop);
		}
#endif
	}

	for (TFieldIterator<UFunction> FuncIt(InClass, EFieldIterationFlags::IncludeSuper); FuncIt; ++FuncIt)
	{
		UFunction* Func = *FuncIt;
		if (!Func) continue;

		AddFunctionIfMissing(OutCache.Functions, Func->GetFName(), Func);

		const FString NormName = NormalizeName(Func->GetName());
		if (!NormName.IsEmpty()) AddFunctionIfMissing(OutCache.Functions, FName(*NormName), Func);

		const FString AuthoredFuncName = InClass->GetAuthoredNameForField(Func);
		if (!AuthoredFuncName.IsEmpty())
		{
			const FString NormAuthoredFuncName = NormalizeName(AuthoredFuncName);
			if (!NormAuthoredFuncName.IsEmpty()) AddFunctionIfMissing(OutCache.Functions, FName(*NormAuthoredFuncName), Func);
		}
	}

	OutCache.bPopulated = true;
}

FProperty* FUDSC_ReflectionCache::GetProperty(
	UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates)
{
	if (!Target || !IsValid(Target)) return nullptr;

	UClass* TargetClass = Target->GetClass();
	if (!TargetClass) return nullptr;

	FScopeLock Lock(&CacheLock);
	FClassCache& ClassCache = CacheByClass.FindOrAdd(TargetClass);
	EnsureClassPopulated(TargetClass, ClassCache);

	const FString NormKeyStr = NormalizeName(Key.ToString());
	const FName NormKey = NormKeyStr.IsEmpty() ? Key : FName(*NormKeyStr);

	auto LookupInCache = [&ClassCache, Key, NormKey, &Candidates](bool& bSawStaleEntry) -> FProperty*
	{
		if (const TWeakFieldPtr<FProperty>* Found = ClassCache.Properties.Find(NormKey))
		{
			if (Found->IsValid()) return Found->Get();
			bSawStaleEntry = true;
		}

		if (const TWeakFieldPtr<FProperty>* Found = ClassCache.Properties.Find(Key))
		{
			if (Found->IsValid())
			{
				ClassCache.Properties.Add(NormKey, *Found);
				return Found->Get();
			}
			bSawStaleEntry = true;
		}

		for (const TCHAR* Candidate : Candidates)
		{
			if (!Candidate || *Candidate == TEXT('\0')) continue;

			const FString NormCandStr = NormalizeName(Candidate);
			const FName NormCand = NormCandStr.IsEmpty() ? FName(Candidate) : FName(*NormCandStr);

			if (const TWeakFieldPtr<FProperty>* Found = ClassCache.Properties.Find(NormCand))
			{
				if (Found->IsValid())
				{
					ClassCache.Properties.Add(NormKey, *Found);
					return Found->Get();
				}
				bSawStaleEntry = true;
			}

			if (const TWeakFieldPtr<FProperty>* Found = ClassCache.Properties.Find(FName(Candidate)))
			{
				if (Found->IsValid())
				{
					ClassCache.Properties.Add(NormKey, *Found);
					return Found->Get();
				}
				bSawStaleEntry = true;
			}
		}

		return nullptr;
	};

	bool bSawStaleEntry = false;
	if (FProperty* Found = LookupInCache(bSawStaleEntry)) return Found;
	if (bSawStaleEntry)
	{
		RepopulateClass(TargetClass, ClassCache);
		bool bUnusedStale = false;
		return LookupInCache(bUnusedStale);
	}
	return nullptr;
}

UFunction* FUDSC_ReflectionCache::GetFunction(
	UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates)
{
	if (!Target || !IsValid(Target)) return nullptr;

	UClass* TargetClass = Target->GetClass();
	if (!TargetClass) return nullptr;

	FScopeLock Lock(&CacheLock);
	FClassCache& ClassCache = CacheByClass.FindOrAdd(TargetClass);
	EnsureClassPopulated(TargetClass, ClassCache);

	const FString NormKeyStr = NormalizeName(Key.ToString());
	const FName NormKey = NormKeyStr.IsEmpty() ? Key : FName(*NormKeyStr);

	auto LookupInCache = [&ClassCache, Key, NormKey, &Candidates](bool& bSawStaleEntry) -> UFunction*
	{
		if (const TWeakObjectPtr<UFunction>* Found = ClassCache.Functions.Find(NormKey))
		{
			if (Found->IsValid()) return Found->Get();
			bSawStaleEntry = true;
		}

		if (const TWeakObjectPtr<UFunction>* Found = ClassCache.Functions.Find(Key))
		{
			if (Found->IsValid())
			{
				ClassCache.Functions.Add(NormKey, *Found);
				return Found->Get();
			}
			bSawStaleEntry = true;
		}

		for (const TCHAR* Candidate : Candidates)
		{
			if (!Candidate || *Candidate == TEXT('\0')) continue;

			const FString NormCandStr = NormalizeName(Candidate);
			const FName NormCand = NormCandStr.IsEmpty() ? FName(Candidate) : FName(*NormCandStr);

			if (const TWeakObjectPtr<UFunction>* Found = ClassCache.Functions.Find(NormCand))
			{
				if (Found->IsValid())
				{
					ClassCache.Functions.Add(NormKey, *Found);
					return Found->Get();
				}
				bSawStaleEntry = true;
			}

			if (const TWeakObjectPtr<UFunction>* Found = ClassCache.Functions.Find(FName(Candidate)))
			{
				if (Found->IsValid())
				{
					ClassCache.Functions.Add(NormKey, *Found);
					return Found->Get();
				}
				bSawStaleEntry = true;
			}
		}

		return nullptr;
	};

	bool bSawStaleEntry = false;
	if (UFunction* Found = LookupInCache(bSawStaleEntry)) return Found;
	if (bSawStaleEntry)
	{
		RepopulateClass(TargetClass, ClassCache);
		bool bUnusedStale = false;
		return LookupInCache(bUnusedStale);
	}
	return nullptr;
}

bool FUDSC_ReflectionCache::SetFloat(
	UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates,
	double Value)
{
	if (!Target || !IsValid(Target) || !FMath::IsFinite(Value)) return false;

	FProperty* Prop = GetProperty(Target, Key, Candidates);
	if (!Prop) return false;

	if (FNumericProperty* NumProp = CastField<FNumericProperty>(Prop))
	{
		if (NumProp->IsFloatingPoint())
		{
			NumProp->SetFloatingPointPropertyValue(NumProp->ContainerPtrToValuePtr<void>(Target), Value);
			return true;
		}
		if (NumProp->IsInteger())
		{
			NumProp->SetIntPropertyValue(NumProp->ContainerPtrToValuePtr<void>(Target), static_cast<int64>(FMath::RoundToDouble(Value)));
			return true;
		}
	}

	return false;
}

bool FUDSC_ReflectionCache::GetFloat(
	const UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates,
	double& OutValue)
{
	if (!Target || !IsValid(Target)) return false;

	FProperty* Prop = GetProperty(const_cast<UObject*>(Target), Key, Candidates);
	if (!Prop) return false;

	if (const FNumericProperty* NumProp = CastField<FNumericProperty>(Prop))
	{
		if (NumProp->IsFloatingPoint())
		{
			OutValue = NumProp->GetFloatingPointPropertyValue(NumProp->ContainerPtrToValuePtr<void>(Target));
			return true;
		}
		if (NumProp->IsInteger())
		{
			OutValue = static_cast<double>(NumProp->GetSignedIntPropertyValue(NumProp->ContainerPtrToValuePtr<void>(Target)));
			return true;
		}
	}

	return false;
}

bool FUDSC_ReflectionCache::SetBool(
	UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates,
	bool bValue)
{
	if (!Target || !IsValid(Target)) return false;

	FProperty* Prop = GetProperty(Target, Key, Candidates);
	if (!Prop) return false;

	if (FBoolProperty* BoolProp = CastField<FBoolProperty>(Prop))
	{
		BoolProp->SetPropertyValue_InContainer(Target, bValue);
		return true;
	}

	return false;
}

bool FUDSC_ReflectionCache::GetBool(
	const UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates,
	bool& OutValue)
{
	if (!Target || !IsValid(Target)) return false;

	FProperty* Prop = GetProperty(const_cast<UObject*>(Target), Key, Candidates);
	if (!Prop) return false;

	if (const FBoolProperty* BoolProp = CastField<FBoolProperty>(Prop))
	{
		OutValue = BoolProp->GetPropertyValue_InContainer(Target);
		return true;
	}

	return false;
}

bool FUDSC_ReflectionCache::SetEnum(
	UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates,
	uint8 Value)
{
	if (!Target || !IsValid(Target)) return false;

	FProperty* Prop = GetProperty(Target, Key, Candidates);
	if (!Prop) return false;

	if (FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
	{
		FNumericProperty* UnderlyingProp = EnumProp->GetUnderlyingProperty();
		if (!UnderlyingProp) return false;
		UnderlyingProp->SetIntPropertyValue(EnumProp->ContainerPtrToValuePtr<void>(Target), static_cast<int64>(Value));
		return true;
	}

	if (FByteProperty* ByteProp = CastField<FByteProperty>(Prop))
	{
		ByteProp->SetPropertyValue_InContainer(Target, Value);
		return true;
	}

	return false;
}

bool FUDSC_ReflectionCache::SetObject(
	UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates,
	UObject* Value)
{
	if (!Target || !IsValid(Target)) return false;

	FProperty* Prop = GetProperty(Target, Key, Candidates);
	if (!Prop) return false;

	if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Prop))
	{
		if (Value && !Value->IsA(ObjProp->PropertyClass)) return false;
		ObjProp->SetObjectPropertyValue_InContainer(Target, Value);
		return true;
	}

	return false;
}

bool FUDSC_ReflectionCache::Invoke(
	UObject* Target,
	FName Key,
	std::initializer_list<const TCHAR*> Candidates,
	void* Parms)
{
	if (!Target || !IsValid(Target)) return false;

	UFunction* Func = GetFunction(Target, Key, Candidates);
	if (!Func) return false;

	if (!Parms && Func->ParmsSize > 0)
	{
		FStructOnScope TempScope(Func);
		Target->ProcessEvent(Func, TempScope.GetStructMemory());
		return true;
	}

	Target->ProcessEvent(Func, Parms);
	return true;
}

void FUDSC_ReflectionCache::ClearCache()
{
	FScopeLock Lock(&CacheLock);
	CacheByClass.Empty();
}

void FUDSC_ReflectionCache::InvalidateClass(UClass* InClass)
{
	if (!InClass) return;
	FScopeLock Lock(&CacheLock);
	CacheByClass.Remove(InClass);
}

void FUDSC_ReflectionCache::RegisterEditorHooks()
{
#if WITH_EDITOR
	if (GEditor)
	{
		BindBlueprintCompiledDelegate();
	}
	else if (!GPostEngineInitHandle.IsValid())
	{
		GPostEngineInitHandle = FCoreDelegates::OnPostEngineInit.AddStatic(&BindBlueprintCompiledDelegate);
	}
#endif
}

void FUDSC_ReflectionCache::UnregisterEditorHooks()
{
#if WITH_EDITOR
	if (GPostEngineInitHandle.IsValid())
	{
		FCoreDelegates::OnPostEngineInit.Remove(GPostEngineInitHandle);
		GPostEngineInitHandle.Reset();
	}
	if (GBlueprintCompiledHandle.IsValid())
	{
		if (GEditor) GEditor->OnBlueprintCompiled().Remove(GBlueprintCompiledHandle);
		GBlueprintCompiledHandle.Reset();
	}
#endif
}
