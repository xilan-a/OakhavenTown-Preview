// Copyright @Xilan

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/CCB_Tags.h"
#include "Types/CCB_StatTypes.h"
#include "Data/CCB_StatCatalog.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StatTagKeyBidirectionalMappingTest,
	"CoreCombat.Stat.TagKeyBidirectionalMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StatTagKeyBidirectionalMappingTest::RunTest(const FString& Parameters)
{
	constexpr int32 ExpectedCount = static_cast<int32>(ECCB_StatKey::Count);
	TestEqual(TEXT("Total stat keys should match 43"), ExpectedCount, 43);

	TSet<FGameplayTag> RegisteredTags;

	for (int32 Index = 0; Index < ExpectedCount; ++Index)
	{
		const ECCB_StatKey Key = static_cast<ECCB_StatKey>(Index);
		const FGameplayTag Tag = FCCB_StatRegistry::StatKeyToTag(Key);

		TestTrue(FString::Printf(TEXT("StatKey [%d] should have a valid GameplayTag"), Index), Tag.IsValid());
		TestTrue(FString::Printf(TEXT("Tag [%s] must belong to CCB.Stat namespace"), *Tag.ToString()),
			Tag.ToString().StartsWith(TEXT("CCB.Stat.")));

		TestFalse(FString::Printf(TEXT("Tag [%s] must be uniquely mapped"), *Tag.ToString()),
			RegisteredTags.Contains(Tag));
		RegisteredTags.Add(Tag);

		const ECCB_StatKey ReverseKey = FCCB_StatRegistry::TagToStatKey(Tag);
		TestEqual(FString::Printf(TEXT("Reverse mapping for [%s] must resolve back to identical StatKey"), *Tag.ToString()),
			ReverseKey, Key);

		TestTrue(FString::Printf(TEXT("Dense index for [%d] should be valid"), Index),
			FCCB_StatRegistry::IsDenseIndexValid(static_cast<uint8>(Key)));
	}

	TestEqual(TEXT("Total registered unique tags should equal 43"), RegisteredTags.Num(), 43);

	// Boundary cases: Invalid tags and keys
	TestEqual(TEXT("EmptyTag must resolve to Invalid StatKey"),
		FCCB_StatRegistry::TagToStatKey(FGameplayTag::EmptyTag), ECCB_StatKey::Invalid);

	TestEqual(TEXT("State.Ads tag must not resolve to a StatKey"),
		FCCB_StatRegistry::TagToStatKey(CCB_CoreTags::State_Ads), ECCB_StatKey::Invalid);

	TestFalse(TEXT("Invalid StatKey must resolve to empty tag"),
		FCCB_StatRegistry::StatKeyToTag(ECCB_StatKey::Invalid).IsValid());

	TestFalse(TEXT("Dense index for 43 must be invalid"),
		FCCB_StatRegistry::IsDenseIndexValid(43));

	TestFalse(TEXT("Dense index for 255 must be invalid"),
		FCCB_StatRegistry::IsDenseIndexValid(255));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StatDefaultCatalogIntegrityTest,
	"CoreCombat.Stat.DefaultCatalogIntegrity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StatDefaultCatalogIntegrityTest::RunTest(const FString& Parameters)
{
	const TArray<FCCB_StatMetadata>& DefaultEntries = FCCB_StatRegistry::GetDefaultCatalog();
	TestEqual(TEXT("Default catalog entries count must be 43"), DefaultEntries.Num(), 43);

	TSet<ECCB_StatKey> SeenKeys;

	for (const FCCB_StatMetadata& Meta : DefaultEntries)
	{
		TestTrue(FString::Printf(TEXT("Stat %s should have valid tag"), *Meta.StatTag.ToString()), Meta.StatTag.IsValid());
		TestTrue(FString::Printf(TEXT("Stat %s should have valid key"), *Meta.StatTag.ToString()), Meta.Key != ECCB_StatKey::Invalid);
		TestFalse(FString::Printf(TEXT("Stat key %d should be unique"), static_cast<int32>(Meta.Key)), SeenKeys.Contains(Meta.Key));
		SeenKeys.Add(Meta.Key);

		TestTrue(FString::Printf(TEXT("Stat %s: MinValue (%f) <= MaxValue (%f)"),
			*Meta.StatTag.ToString(), Meta.MinValue, Meta.MaxValue), Meta.MinValue <= Meta.MaxValue);

		TestTrue(FString::Printf(TEXT("Stat %s: DefaultValue (%f) within [Min: %f, Max: %f]"),
			*Meta.StatTag.ToString(), Meta.DefaultValue, Meta.MinValue, Meta.MaxValue),
			Meta.DefaultValue >= Meta.MinValue && Meta.DefaultValue <= Meta.MaxValue);

		TestNotEqual(FString::Printf(TEXT("Stat %s must allow at least one operation"), *Meta.StatTag.ToString()),
			Meta.AllowedOpsMask, static_cast<uint8>(0));

		const FCCB_StatMetadata* DirectLookup = FCCB_StatRegistry::GetMetadata(Meta.Key);
		TestNotNull(FString::Printf(TEXT("Direct lookup for key %d should not be null"), static_cast<int32>(Meta.Key)), DirectLookup);
		if (DirectLookup)
		{
			TestEqual(TEXT("Direct lookup key match"), DirectLookup->Key, Meta.Key);
			TestEqual(TEXT("Direct lookup tag match"), DirectLookup->StatTag, Meta.StatTag);
		}
	}

	return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StatCatalogValidationRulesTest,
	"CoreCombat.Stat.CatalogValidationRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StatCatalogValidationRulesTest::RunTest(const FString& Parameters)
{
	UCCB_StatCatalog* Catalog = NewObject<UCCB_StatCatalog>();
	TestNotNull(TEXT("Catalog should instantiate successfully"), Catalog);
	if (!Catalog) return false;

	// Case 1: Default catalog should be strictly valid
	{
		FDataValidationContext Context;
		const EDataValidationResult Result = Catalog->IsDataValid(Context);
		TestEqual(TEXT("Default Catalog should be strictly Valid"), Result, EDataValidationResult::Valid);
		TestEqual(TEXT("Default Catalog should produce 0 errors"), Context.GetNumErrors(), 0);
	}

	// Case 2: Duplicate Tag rejection
	{
		UCCB_StatCatalog* BadCatalog = NewObject<UCCB_StatCatalog>();
		FCCB_StatMetadata DuplicateEntry = BadCatalog->Stats[0];
		DuplicateEntry.Key = ECCB_StatKey::Invalid; // different key but duplicate tag
		BadCatalog->Stats.Add(DuplicateEntry);

		FDataValidationContext Context;
		const EDataValidationResult Result = BadCatalog->IsDataValid(Context);
		TestEqual(TEXT("Duplicate Tag must fail validation"), Result, EDataValidationResult::Invalid);
		TestTrue(TEXT("Duplicate Tag error reported"), Context.GetNumErrors() > 0);
	}

	// Case 3: Inverted Min/Max range rejection
	{
		UCCB_StatCatalog* BadCatalog = NewObject<UCCB_StatCatalog>();
		BadCatalog->Stats[0].MinValue = 200.0f;
		BadCatalog->Stats[0].MaxValue = 50.0f; // Inverted

		FDataValidationContext Context;
		const EDataValidationResult Result = BadCatalog->IsDataValid(Context);
		TestEqual(TEXT("Inverted range must fail validation"), Result, EDataValidationResult::Invalid);
		TestTrue(TEXT("Inverted range error reported"), Context.GetNumErrors() > 0);
	}

	// Case 4: DefaultValue out of range rejection
	{
		UCCB_StatCatalog* BadCatalog = NewObject<UCCB_StatCatalog>();
		BadCatalog->Stats[0].MinValue = 0.0f;
		BadCatalog->Stats[0].MaxValue = 100.0f;
		BadCatalog->Stats[0].DefaultValue = 150.0f; // Exceeds Max

		FDataValidationContext Context;
		const EDataValidationResult Result = BadCatalog->IsDataValid(Context);
		TestEqual(TEXT("DefaultValue exceeding Max must fail validation"), Result, EDataValidationResult::Invalid);
		TestTrue(TEXT("DefaultValue out of range error reported"), Context.GetNumErrors() > 0);
	}

	// Case 5: AllowedOpsMask == 0 rejection
	{
		UCCB_StatCatalog* BadCatalog = NewObject<UCCB_StatCatalog>();
		BadCatalog->Stats[0].AllowedOpsMask = 0; // Zero ops allowed

		FDataValidationContext Context;
		const EDataValidationResult Result = BadCatalog->IsDataValid(Context);
		TestEqual(TEXT("AllowedOpsMask == 0 must fail validation"), Result, EDataValidationResult::Invalid);
		TestTrue(TEXT("AllowedOpsMask == 0 error reported"), Context.GetNumErrors() > 0);
	}

	// Case 6: Incomplete catalog (Num < 43) rejection
	{
		UCCB_StatCatalog* BadCatalog = NewObject<UCCB_StatCatalog>();
		BadCatalog->Stats.Pop(); // Now 42 elements

		FDataValidationContext Context;
		const EDataValidationResult Result = BadCatalog->IsDataValid(Context);
		TestEqual(TEXT("Incomplete catalog must fail validation"), Result, EDataValidationResult::Invalid);
		TestTrue(TEXT("Incomplete catalog error reported"), Context.GetNumErrors() > 0);
	}

	return true;
}
#endif // WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StatDenseIndexLookupTest,
	"CoreCombat.Stat.DenseIndexLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StatDenseIndexLookupTest::RunTest(const FString& Parameters)
{
	UCCB_StatCatalog* Catalog = NewObject<UCCB_StatCatalog>();
	TestNotNull(TEXT("Catalog should instantiate successfully"), Catalog);
	if (!Catalog) return false;

	// Verify dense indices and metadata retrieval
	for (int32 Index = 0; Index < static_cast<int32>(ECCB_StatKey::Count); ++Index)
	{
		const ECCB_StatKey Key = static_cast<ECCB_StatKey>(Index);
		const FGameplayTag Tag = FCCB_StatRegistry::StatKeyToTag(Key);

		const uint8 DenseIndex = Catalog->GetDenseIndex(Tag);
		TestEqual(TEXT("GetDenseIndex should match enum value"), DenseIndex, static_cast<uint8>(Index));

		FCCB_StatMetadata MetaByKey;
		TestTrue(TEXT("FindStatMetadata by Key succeeded"), Catalog->FindStatMetadata(Key, MetaByKey));
		TestEqual(TEXT("FindStatMetadata Key matched"), MetaByKey.Key, Key);

		FCCB_StatMetadata MetaByTag;
		TestTrue(TEXT("FindStatMetadataByTag succeeded"), Catalog->FindStatMetadataByTag(Tag, MetaByTag));
		TestEqual(TEXT("FindStatMetadataByTag Key matched"), MetaByTag.Key, Key);
	}

	// Unregistered tag dense index returns 255
	const uint8 InvalidIndex = Catalog->GetDenseIndex(FGameplayTag::EmptyTag);
	TestEqual(TEXT("Unregistered tag dense index returns 255 (Invalid)"), InvalidIndex, static_cast<uint8>(255));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
