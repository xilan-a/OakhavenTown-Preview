// Copyright @Xilan

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Ports/CCB_PortVersions.h"
#include "Ports/CCB_PortA_StatSource.h"
#include "Ports/CCB_PortB_Damage.h"
#include "Ports/CCB_PortC_Resource.h"
#include "Ports/CCB_PortD_Gating.h"
#include "Ports/CCB_PortE_Events.h"
#include "Ports/CCB_PortResolver.h"
#include "Components/CCB_StateTagsComponent.h"
#include "Types/CCB_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PortNullSafetyTest,
	"CoreCombat.Ports.NullSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PortNullSafetyTest::RunTest(const FString& Parameters)
{
	// All resolvers must return nullptr safely without crash
	TestNull(TEXT("ResolveStatSource with null"), FCCB_PortResolver::ResolveStatSource(nullptr));
	TestNull(TEXT("ResolveDamageReceiver with null"), FCCB_PortResolver::ResolveDamageReceiver(nullptr));
	TestNull(TEXT("ResolveResourceProvider with null"), FCCB_PortResolver::ResolveResourceProvider(nullptr));
	TestNull(TEXT("ResolveHitReactionReceiver with null"), FCCB_PortResolver::ResolveHitReactionReceiver(nullptr));
	TestNull(TEXT("ResolveCombatEventListener with null"), FCCB_PortResolver::ResolveCombatEventListener(nullptr));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StateTagsComponentGatingTest,
	"CoreCombat.Ports.StateTagsGating",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StateTagsComponentGatingTest::RunTest(const FString& Parameters)
{
	UCCB_StateTagsComponent* Comp = NewObject<UCCB_StateTagsComponent>();
	TestNotNull(TEXT("StateTagsComponent created"), Comp);

	// 1. External write to CCB.State.* must be strictly rejected
	AddExpectedError(TEXT("Rejected external write to protected state tag"), EAutomationExpectedErrorFlags::Contains, 1);
	const FGameplayTag ProtectedStateTag = CCB_CoreTags::State_Ads;
	const bool bAddedProtected = Comp->AddExternalTag(ProtectedStateTag, FName("ExternalCaller"));
	TestFalse(TEXT("External caller must NOT be able to add CCB.State.* tag"), bAddedProtected);
	TestFalse(TEXT("Component must not have protected tag after rejection"), Comp->HasTag(ProtectedStateTag));

	// 2. Normal external tag with reference counting using registered tags
	const FGameplayTag ExternalBuffTag = CCB_CoreTags::Damage_Type_Ranged;
	const bool bAdded1 = Comp->AddExternalTag(ExternalBuffTag, FName("BuffSource1"));
	TestTrue(TEXT("Valid external tag added"), bAdded1);
	TestTrue(TEXT("Has tag after first add"), Comp->HasTag(ExternalBuffTag));
	TestEqual(TEXT("RefCount is 1"), Comp->GetTagRefCount(ExternalBuffTag), 1);

	// Add second time with different source
	const bool bAdded2 = Comp->AddExternalTag(ExternalBuffTag, FName("BuffSource2"));
	TestTrue(TEXT("Valid external tag added second time"), bAdded2);
	TestEqual(TEXT("RefCount is 2"), Comp->GetTagRefCount(ExternalBuffTag), 2);

	// Remove from first source: tag should remain
	const bool bRemoved1 = Comp->RemoveExternalTag(ExternalBuffTag, FName("BuffSource1"));
	TestTrue(TEXT("Removed from Source 1"), bRemoved1);
	TestTrue(TEXT("Tag still active with RefCount 1"), Comp->HasTag(ExternalBuffTag));
	TestEqual(TEXT("RefCount is now 1"), Comp->GetTagRefCount(ExternalBuffTag), 1);

	// Remove from second source: tag should now be fully cleared
	const bool bRemoved2 = Comp->RemoveExternalTag(ExternalBuffTag, FName("BuffSource2"));
	TestTrue(TEXT("Removed from Source 2"), bRemoved2);
	TestFalse(TEXT("Tag is cleared when RefCount hits 0"), Comp->HasTag(ExternalBuffTag));
	TestEqual(TEXT("RefCount is now 0"), Comp->GetTagRefCount(ExternalBuffTag), 0);

	// 3. Internal state tag modification works via internal API
	Comp->SetInternalStateTag(ProtectedStateTag, true);
	TestTrue(TEXT("Internal state tag set to active"), Comp->HasTag(ProtectedStateTag));

	Comp->SetInternalStateTag(ProtectedStateTag, false);
	TestFalse(TEXT("Internal state tag cleared"), Comp->HasTag(ProtectedStateTag));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StateTagsComponentBlockingTest,
	"CoreCombat.Ports.StateTagsBlocking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StateTagsComponentBlockingTest::RunTest(const FString& Parameters)
{
	UCCB_StateTagsComponent* Comp = NewObject<UCCB_StateTagsComponent>();
	TestNotNull(TEXT("StateTagsComponent created"), Comp);

	const FGameplayTag StunTag = CCB_CoreTags::Damage_Zone_Head;
	const FGameplayTag RequiredTag = CCB_CoreTags::Damage_Zone_Torso;

	FGameplayTagContainer BlockContainer;
	BlockContainer.AddTag(StunTag);

	FGameplayTagContainer ReqContainer;
	ReqContainer.AddTag(RequiredTag);

	FGameplayTag OutBlockingTag;
	FGameplayTag OutMissingTag;

	// Initially not blocked and missing required
	TestFalse(TEXT("Not blocked initially"), Comp->IsBlockedByTags(BlockContainer, OutBlockingTag));
	TestFalse(TEXT("Missing required initially"), Comp->MeetsRequiredTags(ReqContainer, OutMissingTag));
	TestEqual(TEXT("Reported missing tag"), OutMissingTag, RequiredTag);

	// Add required tag
	Comp->AddExternalTag(RequiredTag, FName("RequirementSource"));
	TestTrue(TEXT("Meets requirement now"), Comp->MeetsRequiredTags(ReqContainer, OutMissingTag));

	// Add blocking tag
	Comp->AddExternalTag(StunTag, FName("BlockerSource"));
	TestTrue(TEXT("Blocked now"), Comp->IsBlockedByTags(BlockContainer, OutBlockingTag));
	TestEqual(TEXT("Reported blocking tag"), OutBlockingTag, StunTag);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
