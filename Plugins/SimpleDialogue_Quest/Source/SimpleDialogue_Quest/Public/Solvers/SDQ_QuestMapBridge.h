// Copyright @Xilan
//
// Shared helper for soft-referencing GWM_QuestTrackingSubsystem via reflection.
// SDQ does not hard-depend on GeneralWorldMap; this bridge uses FindObject + ProcessEvent.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtr.h"

namespace SDQ::QuestMapBridge
{
	// Cached reflection results using weak pointers so Live Coding / module reload stays safe
	// and late-loaded GeneralWorldMap can resolve on retry.
	struct FCachedReflection
	{
		TWeakObjectPtr<UClass> SubsystemClass;
		TWeakObjectPtr<UFunction> GetColorFunc;
		TWeakObjectPtr<UFunction> GetNumberFunc;

		void ResolveIfNeeded()
		{
			if (SubsystemClass.IsValid() && GetColorFunc.IsValid() && GetNumberFunc.IsValid()) return;

			static const TCHAR* QuestTrackingSubsystemClassPath = TEXT("/Script/GeneralWorldMap.GWM_QuestTrackingSubsystem");
			static const FName GetQuestColorFuncName(TEXT("GetQuestColor"));
			static const FName GetQuestNumberFuncName(TEXT("GetQuestNumber"));

			UClass* FoundClass = FindObject<UClass>(nullptr, QuestTrackingSubsystemClassPath, EFindObjectFlags::ExactClass);
			if (!IsValid(FoundClass))
			{
				SubsystemClass.Reset();
				GetColorFunc.Reset();
				GetNumberFunc.Reset();
				return;
			}

			SubsystemClass = FoundClass;
			GetColorFunc = FoundClass->FindFunctionByName(GetQuestColorFuncName);
			GetNumberFunc = FoundClass->FindFunctionByName(GetQuestNumberFuncName);
		}
	};

	inline FCachedReflection& GetCachedReflection()
	{
		static FCachedReflection Cache;
		Cache.ResolveIfNeeded();
		return Cache;
	}

	inline USubsystem* ResolveQuestTrackingSubsystem(UWorld* World)
	{
		if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableQuestMapBridge) return nullptr;
		if (!World) return nullptr;

		FCachedReflection& Cache = GetCachedReflection();
		UClass* ResolvedClass = Cache.SubsystemClass.Get();
		if (!IsValid(ResolvedClass)) return nullptr;

		return World->GetSubsystemBase(ResolvedClass);
	}

	inline FLinearColor GetQuestTrackingColor(const FGameplayTag& QuestTag, UWorld* World)
	{
		USubsystem* Subsystem = ResolveQuestTrackingSubsystem(World);
		if (!IsValid(Subsystem)) return FLinearColor::White;

		FCachedReflection& Cache = GetCachedReflection();
		UFunction* ColorFunc = Cache.GetColorFunc.Get();
		if (!IsValid(ColorFunc)) return FLinearColor::White;

		struct FGetQuestColorParams
		{
			FGameplayTag QuestTag;
			FLinearColor ReturnValue = FLinearColor::White;
		} Params{};

		if (!ensureMsgf(ColorFunc->ParmsSize == sizeof(Params),
			TEXT("SDQ::QuestMapBridge::GetQuestTrackingColor ParmsSize mismatch (%u != %zu)."),
			ColorFunc->ParmsSize, sizeof(Params)))
		{
			return FLinearColor::White;
		}

		Params.QuestTag = QuestTag;
		Subsystem->ProcessEvent(ColorFunc, &Params);
		return Params.ReturnValue;
	}

	inline int32 GetQuestTrackingNumber(const FGameplayTag& QuestTag, UWorld* World)
	{
		USubsystem* Subsystem = ResolveQuestTrackingSubsystem(World);
		if (!IsValid(Subsystem)) return 0;

		FCachedReflection& Cache = GetCachedReflection();
		UFunction* NumberFunc = Cache.GetNumberFunc.Get();
		if (!IsValid(NumberFunc)) return 0;

		struct FGetQuestNumberParams
		{
			FGameplayTag QuestTag;
			int32 ReturnValue = 0;
		} Params{};

		if (!ensureMsgf(NumberFunc->ParmsSize == sizeof(Params),
			TEXT("SDQ::QuestMapBridge::GetQuestTrackingNumber ParmsSize mismatch (%u != %zu)."),
			NumberFunc->ParmsSize, sizeof(Params)))
		{
			return 0;
		}

		Params.QuestTag = QuestTag;
		Subsystem->ProcessEvent(NumberFunc, &Params);
		return Params.ReturnValue;
	}
}
