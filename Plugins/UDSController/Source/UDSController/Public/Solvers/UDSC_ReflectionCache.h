// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakFieldPtr.h"
#include <initializer_list>

class UDSCONTROLLER_API FUDSC_ReflectionCache
{
public:
	// Normalizes string by stripping non-alphanumeric characters and converting to lowercase.
	static FString NormalizeName(const FString& InName);

	// Safe cached property and function lookups (O(1))
	static FProperty* GetProperty(
		UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates = {});

	static UFunction* GetFunction(
		UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates = {});

	// Safe accessors
	static bool SetFloat(
		UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates,
		double Value);

	static bool GetFloat(
		const UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates,
		double& OutValue);

	static bool SetBool(
		UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates,
		bool bValue);

	static bool GetBool(
		const UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates,
		bool& OutValue);

	static bool SetEnum(
		UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates,
		uint8 Value);

	static bool SetObject(
		UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates,
		UObject* Value);

	static bool Invoke(
		UObject* Target,
		FName Key,
		std::initializer_list<const TCHAR*> Candidates,
		void* Parms = nullptr);

	// Cache maintenance
	static void ClearCache();
	static void InvalidateClass(UClass* InClass);
	static void RegisterEditorHooks();
	static void UnregisterEditorHooks();

private:
	struct FClassCache
	{
		TMap<FName, TWeakFieldPtr<FProperty>> Properties;
		TMap<FName, TWeakObjectPtr<UFunction>> Functions;
		bool bPopulated = false;
	};

	static void EnsureClassPopulated(UClass* InClass, FClassCache& OutCache);
	static void RepopulateClass(UClass* InClass, FClassCache& OutCache);

	static TMap<TWeakObjectPtr<UClass>, FClassCache> CacheByClass;
	static FCriticalSection CacheLock;
};
