// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Solvers/UDSC_ReflectionCache.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Types/UDSC_CalendarTypes.h"
#include "Components/DirectionalLightComponent.h"
#include "UObject/Package.h"

namespace UDSC_ReflectionTestHelpers
{
	struct FScopedReflectionCacheReset
	{
		FScopedReflectionCacheReset() { FUDSC_ReflectionCache::ClearCache(); }
		~FScopedReflectionCacheReset() { FUDSC_ReflectionCache::ClearCache(); }
		FScopedReflectionCacheReset(const FScopedReflectionCacheReset&) = delete;
		FScopedReflectionCacheReset& operator=(const FScopedReflectionCacheReset&) = delete;
	};
}

// ------------------------------------------------------------------------------------------------
// Test 1: Property and Function Cache Lookup, Setters, and Invocation
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ReflectionCacheLookupTest,
	"UDSController.Reflection.CachePropertyAndFunctionLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ReflectionCacheLookupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSC_ReflectionTestHelpers::FScopedReflectionCacheReset CacheGuard;

	UDirectionalLightComponent* Light = NewObject<UDirectionalLightComponent>(GetTransientPackage());
	TestNotNull(TEXT("Created test DirectionalLightComponent"), Light);
	if (!Light) return false;

	// 1. Property Lookup & O(1) Pointer Equality
	FProperty* PropFirst = FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("Intensity")), { TEXT("Intensity"), TEXT("Light Intensity") });
	TestNotNull(TEXT("Resolved Intensity property on Light"), PropFirst);
	if (!PropFirst) return false;

	FProperty* PropCached = FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("Intensity")), { TEXT("Intensity") });
	TestEqual(TEXT("Subsequent lookup returns identical cached FProperty pointer (O(1))"), PropCached, PropFirst);

	// 2. SetFloat Verification
	const double NewIntensityValue = 15000.0;
	const bool bSetIntensityOk = FUDSC_ReflectionCache::SetFloat(Light, FName(TEXT("Intensity")), { TEXT("Intensity") }, NewIntensityValue);
	TestTrue(TEXT("SetFloat on Intensity succeeded"), bSetIntensityOk);
	TestEqual(TEXT("Light Intensity was updated to 15000.0"), static_cast<double>(Light->Intensity), NewIntensityValue);

	// 3. SetBool Verification
	const bool bSetShadowsFalse = FUDSC_ReflectionCache::SetBool(Light, FName(TEXT("CastShadows")), { TEXT("bCastShadows"), TEXT("Cast Shadows") }, false);
	TestTrue(TEXT("SetBool on CastShadows to false succeeded"), bSetShadowsFalse);
	TestFalse(TEXT("Light CastShadows is now false"), Light->CastShadows);

	const bool bSetShadowsTrue = FUDSC_ReflectionCache::SetBool(Light, FName(TEXT("CastShadows")), { TEXT("bCastShadows"), TEXT("Cast Shadows") }, true);
	TestTrue(TEXT("SetBool on CastShadows to true succeeded"), bSetShadowsTrue);
	TestTrue(TEXT("Light CastShadows is now true"), Light->CastShadows);

	// 4. SetEnum Verification (using UUDSC_CalendarConfigAsset)
	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test UUDSC_CalendarConfigAsset"), Config);
	if (!Config) return false;

	const bool bSetEnumOk = FUDSC_ReflectionCache::SetEnum(
		Config,
		FName(TEXT("CalendarMode")),
		{ TEXT("CalendarMode"), TEXT("Calendar Mode") },
		static_cast<uint8>(EUDSC_CalendarMode::FixedDaysPerMonth));
	TestTrue(TEXT("SetEnum succeeded on CalendarMode"), bSetEnumOk);
	TestEqual(TEXT("Config CalendarMode is now FixedDaysPerMonth"), Config->CalendarMode, EUDSC_CalendarMode::FixedDaysPerMonth);

	// 5. UFunction Lookup & Invocation Verification
	UFunction* FuncFirst = FUDSC_ReflectionCache::GetFunction(Light, FName(TEXT("SetIntensity")), { TEXT("SetIntensity"), TEXT("Set Intensity") });
	TestNotNull(TEXT("Resolved SetIntensity function on Light"), FuncFirst);
	if (!FuncFirst) return false;

	UFunction* FuncCached = FUDSC_ReflectionCache::GetFunction(Light, FName(TEXT("SetIntensity")), { TEXT("SetIntensity") });
	TestEqual(TEXT("Subsequent function lookup returns identical cached UFunction pointer (O(1))"), FuncCached, FuncFirst);

	// Invoke SetIntensity(float NewIntensity)
	struct FSetIntensityParms
	{
		float NewIntensity = 0.0f;
	};
	FSetIntensityParms Parms;
	Parms.NewIntensity = 25000.0f;

	const bool bInvokeOk = FUDSC_ReflectionCache::Invoke(Light, FName(TEXT("SetIntensity")), { TEXT("SetIntensity") }, &Parms);
	TestTrue(TEXT("Invoke on SetIntensity returned true"), bInvokeOk);
	TestEqual(TEXT("Light Intensity was updated via Invoke to 25000.0"), Light->Intensity, 25000.0f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 2: Name Normalization (Spaces, underscores, casing variations)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ReflectionNameNormalizationTest,
	"UDSController.Reflection.NameNormalization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ReflectionNameNormalizationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSC_ReflectionTestHelpers::FScopedReflectionCacheReset CacheGuard;

	// 1. Direct Normalization Unit Verification
	TestEqual(TEXT("Normalizes 'Cloud Speed'"), FUDSC_ReflectionCache::NormalizeName(TEXT("Cloud Speed")), TEXT("cloudspeed"));
	TestEqual(TEXT("Normalizes 'Cloud_Speed'"), FUDSC_ReflectionCache::NormalizeName(TEXT("Cloud_Speed")), TEXT("cloudspeed"));
	TestEqual(TEXT("Normalizes 'cloud-speed'"), FUDSC_ReflectionCache::NormalizeName(TEXT("cloud-speed")), TEXT("cloudspeed"));
	TestEqual(TEXT("Normalizes '  Cloud__Speed  '"), FUDSC_ReflectionCache::NormalizeName(TEXT("  Cloud__Speed  ")), TEXT("cloudspeed"));
	TestEqual(TEXT("Normalizes 'bCastShadows'"), FUDSC_ReflectionCache::NormalizeName(TEXT("bCastShadows")), TEXT("bcastshadows"));
	TestEqual(TEXT("Normalizes 'Time of Day'"), FUDSC_ReflectionCache::NormalizeName(TEXT("Time of Day")), TEXT("timeofday"));

	// 2. Candidate Alias Resolution on DirectionalLightComponent
	UDirectionalLightComponent* Light = NewObject<UDirectionalLightComponent>(GetTransientPackage());
	TestNotNull(TEXT("Created test DirectionalLightComponent"), Light);
	if (!Light) return false;

	// All candidate variations should resolve to the same property
	FProperty* Prop1 = FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("CastShadows")), { TEXT("bCastShadows") });
	FProperty* Prop2 = FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("CastShadows")), { TEXT("Cast Shadows") });
	FProperty* Prop3 = FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("CastShadows")), { TEXT("cast_shadows") });
	FProperty* Prop4 = FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("CastShadows")), { TEXT("CASTSHADOWS") });

	TestNotNull(TEXT("Prop1 resolved"), Prop1);
	TestEqual(TEXT("Prop2 matches Prop1"), Prop2, Prop1);
	TestEqual(TEXT("Prop3 matches Prop1"), Prop3, Prop1);
	TestEqual(TEXT("Prop4 matches Prop1"), Prop4, Prop1);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 3: Missing Property & Error Handling (Null targets, non-existent fields, type mismatches)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ReflectionMissingPropertyGracefulTest,
	"UDSController.Reflection.MissingPropertyGracefulHandling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ReflectionMissingPropertyGracefulTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSC_ReflectionTestHelpers::FScopedReflectionCacheReset CacheGuard;

	// 1. Null Object Target Handling
	TestNull(TEXT("GetProperty with nullptr target returns nullptr"), FUDSC_ReflectionCache::GetProperty(nullptr, FName(TEXT("Intensity")), { TEXT("Intensity") }));
	TestNull(TEXT("GetFunction with nullptr target returns nullptr"), FUDSC_ReflectionCache::GetFunction(nullptr, FName(TEXT("SetIntensity")), { TEXT("SetIntensity") }));
	TestFalse(TEXT("SetFloat with nullptr target returns false"), FUDSC_ReflectionCache::SetFloat(nullptr, FName(TEXT("Intensity")), { TEXT("Intensity") }, 1.0));
	TestFalse(TEXT("SetBool with nullptr target returns false"), FUDSC_ReflectionCache::SetBool(nullptr, FName(TEXT("CastShadows")), { TEXT("CastShadows") }, true));
	TestFalse(TEXT("SetEnum with nullptr target returns false"), FUDSC_ReflectionCache::SetEnum(nullptr, FName(TEXT("CalendarMode")), { TEXT("CalendarMode") }, 0));
	TestFalse(TEXT("Invoke with nullptr target returns false"), FUDSC_ReflectionCache::Invoke(nullptr, FName(TEXT("SetIntensity")), { TEXT("SetIntensity") }, nullptr));

	// 2. Non-Existent Property & Function on Valid Target
	UDirectionalLightComponent* Light = NewObject<UDirectionalLightComponent>(GetTransientPackage());
	TestNotNull(TEXT("Created test DirectionalLightComponent"), Light);
	if (!Light) return false;

	TestNull(TEXT("Non-existent property returns nullptr"),
		FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("NonExistentProperty_999")), { TEXT("NonExistentProperty_999") }));
	TestFalse(TEXT("SetFloat on non-existent property returns false"),
		FUDSC_ReflectionCache::SetFloat(Light, FName(TEXT("NonExistentProperty_999")), { TEXT("NonExistentProperty_999") }, 42.0));
	TestFalse(TEXT("SetBool on non-existent property returns false"),
		FUDSC_ReflectionCache::SetBool(Light, FName(TEXT("NonExistentProperty_999")), { TEXT("NonExistentProperty_999") }, true));
	TestFalse(TEXT("SetEnum on non-existent property returns false"),
		FUDSC_ReflectionCache::SetEnum(Light, FName(TEXT("NonExistentProperty_999")), { TEXT("NonExistentProperty_999") }, 1));

	TestNull(TEXT("Non-existent function returns nullptr"),
		FUDSC_ReflectionCache::GetFunction(Light, FName(TEXT("NonExistentFunc_888")), { TEXT("NonExistentFunc_888") }));
	TestFalse(TEXT("Invoke on non-existent function returns false"),
		FUDSC_ReflectionCache::Invoke(Light, FName(TEXT("NonExistentFunc_888")), { TEXT("NonExistentFunc_888") }, nullptr));

	// 3. Type Mismatch Defense (Safe Cast Protections)
	// Attempt SetFloat on a boolean property (CastShadows)
	const bool bFloatOnBool = FUDSC_ReflectionCache::SetFloat(Light, FName(TEXT("CastShadows")), { TEXT("bCastShadows") }, 100.0);
	TestFalse(TEXT("SetFloat on boolean property fails safely"), bFloatOnBool);

	// Attempt SetBool on a numeric property (Intensity)
	const bool bBoolOnFloat = FUDSC_ReflectionCache::SetBool(Light, FName(TEXT("Intensity")), { TEXT("Intensity") }, true);
	TestFalse(TEXT("SetBool on numeric property fails safely"), bBoolOnFloat);

	// Attempt SetEnum on a numeric property (Intensity)
	const bool bEnumOnFloat = FUDSC_ReflectionCache::SetEnum(Light, FName(TEXT("Intensity")), { TEXT("Intensity") }, 2);
	TestFalse(TEXT("SetEnum on numeric property fails safely"), bEnumOnFloat);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
