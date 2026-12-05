#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/CCB_Tags.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Stubs/CCB_TestResourceProvider.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ResourceCostTransactionTest,
	"CoreCombat.Resources.ProviderTransaction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ResourceCostTransactionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_TestResourceProvider* Provider = NewObject<UCCB_TestResourceProvider>(
		GetTransientPackage());
	UCCB_ResourceCostModule* Module = NewObject<UCCB_ResourceCostModule>(
		GetTransientPackage());
	if (!TestNotNull(TEXT("Resource provider is created"), Provider)
		|| !TestNotNull(TEXT("Resource cost module is created"), Module))
	{
		return false;
	}

	Module->Cost.ResourceTag = CCB_Tags::Resource_Ammo_Pistol;
	Module->Cost.Quantity = 2;
	Module->Cost.bRecoverable = true;
	FCCB_AttackContext Context;
	Context.ResourceProviderObject = Provider;

	FCCB_CostReceipt Receipt;
	FText FailureReason = FText::FromString(TEXT("stale failure"));
	TestTrue(TEXT("Provider transaction commits"),
		Module->Commit(Context, Receipt, FailureReason));
	TestEqual(TEXT("CanCommitCost is called exactly once"),
		Provider->CanCommitCallCount, 1);
	TestEqual(TEXT("CommitCost is called exactly once"),
		Provider->CommitCallCount, 1);
	TestEqual(TEXT("Rollback is not called during commit"),
		Provider->RollbackCallCount, 0);
	TestTrue(TEXT("Successful commit clears failure reason"),
		FailureReason.IsEmpty());
	TestTrue(TEXT("Receipt is marked committed"), Receipt.bCommitted);
	TestTrue(TEXT("Receipt retains recoverable flag"), Receipt.bRecoverable);
	TestEqual(TEXT("Receipt retains resource quantity"), Receipt.Quantity, 2);
	TestTrue(TEXT("Receipt retains exact registered resource tag"),
		Receipt.ResourceTag.MatchesTagExact(CCB_Tags::Resource_Ammo_Pistol));
	TestTrue(TEXT("Module backfills receipt provider when provider omits it"),
		Receipt.ProviderObject == Provider);
	TestTrue(TEXT("Receipt has deterministic transaction id"),
		Receipt.ProviderTransactionId == FGuid(1, 2, 3, 4));

	Module->Rollback(Context, Receipt);
	TestEqual(TEXT("RollbackCost is called exactly once"),
		Provider->RollbackCallCount, 1);
	TestTrue(TEXT("Rollback receives the original transaction id"),
		Provider->LastRolledBackReceipt.ProviderTransactionId
			== Receipt.ProviderTransactionId);
	TestEqual(TEXT("Rollback receives the original quantity"),
		Provider->LastRolledBackReceipt.Quantity, Receipt.Quantity);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ResourceCostRejectedTest,
	"CoreCombat.Resources.ProviderRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ResourceCostRejectedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_TestResourceProvider* Provider = NewObject<UCCB_TestResourceProvider>(
		GetTransientPackage());
	UCCB_ResourceCostModule* Module = NewObject<UCCB_ResourceCostModule>(
		GetTransientPackage());
	if (!TestNotNull(TEXT("Rejecting resource provider is created"), Provider)
		|| !TestNotNull(TEXT("Resource cost module is created"), Module))
	{
		return false;
	}
	Provider->bCanCommit = false;
	Module->Cost.ResourceTag = CCB_Tags::Resource_Stamina;
	Module->Cost.Quantity = 5;
	FCCB_AttackContext Context;
	Context.ResourceProviderObject = Provider;

	FCCB_CostReceipt Receipt;
	FText FailureReason;
	TestFalse(TEXT("Rejected cost does not commit"),
		Module->Commit(Context, Receipt, FailureReason));
	TestEqual(TEXT("CanCommitCost is called exactly once on rejection"),
		Provider->CanCommitCallCount, 1);
	TestEqual(TEXT("CommitCost is never called after rejection"),
		Provider->CommitCallCount, 0);
	TestEqual(TEXT("RollbackCost is never called for an uncommitted receipt"),
		Provider->RollbackCallCount, 0);
	TestFalse(TEXT("Rejected cost leaves receipt uncommitted"), Receipt.bCommitted);
	TestFalse(TEXT("Rejected cost provides a failure reason"),
		FailureReason.IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
