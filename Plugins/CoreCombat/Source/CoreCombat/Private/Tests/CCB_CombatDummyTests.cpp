#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/CCB_CombatDummy.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/CCB_HitReactionComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_CombatDummyPresentationDefaultsTest,
	"CoreCombat.Dummy.PresentationDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_CombatDummyPresentationDefaultsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const ACCB_CombatDummy* Dummy = GetDefault<ACCB_CombatDummy>();
	if (!TestNotNull(TEXT("Combat dummy CDO exists"), Dummy))
	{
		return false;
	}

	TestNotNull(TEXT("State tags component exists"), Dummy->GetStateTagsComponent());
	TestNotNull(TEXT("Combat component exists"), Dummy->GetCombatComponent());
	TestNotNull(TEXT("Hit reaction component exists"), Dummy->GetHitReactionComponent());

	const UStaticMeshComponent* VisualMesh = Dummy->GetTestVisualMeshComponent();
	if (TestNotNull(TEXT("Visible test mesh component exists"), VisualMesh))
	{
		TestNotNull(
			TEXT("Visible test mesh uses an engine mesh"),
			VisualMesh->GetStaticMesh().Get());
		TestEqual(
			TEXT("Visible test mesh does not duplicate capsule collision"),
			VisualMesh->GetCollisionEnabled(),
			ECollisionEnabled::NoCollision);
	}

	const UWidgetComponent* StatusWidget = Dummy->GetStatusWidgetComponent();
	if (TestNotNull(TEXT("Status widget component exists"), StatusWidget))
	{
		TestEqual(
			TEXT("Status widget stays readable in screen space"),
			StatusWidget->GetWidgetSpace(),
			EWidgetSpace::Screen);
	}

	TestNotNull(TEXT("Headup status text component exists"), Dummy->GetHeadupStatusText());

	const UPointLightComponent* HitLight = Dummy->GetHitFlashLightComponent();
	if (TestNotNull(TEXT("Hit flash light component exists"), HitLight))
	{
		TestEqual(TEXT("Hit flash starts disabled"), HitLight->Intensity, 0.0f, 0.001f);
	}

	TestFalse(
		TEXT("Status widget class path is configured"),
		Dummy->GetFeedbackWidgetClass().IsNull());
	TestTrue(
		TEXT("Dummy automatically resets after lethal damage"),
		Dummy->IsAutoResetAfterDeathEnabled());
	TestTrue(TEXT("Auto reset delay is positive"), Dummy->GetAutoResetDelay() > 0.0f);
	TestTrue(TEXT("Damage number duration is positive"), Dummy->GetDamageNumberDuration() > 0.0f);
	TestTrue(TEXT("Hit flash duration is positive"), Dummy->GetHitFlashDuration() > 0.0f);
	TestTrue(TEXT("Hit flash intensity is visible"), Dummy->GetHitFlashIntensity() > 0.0f);
	TestTrue(TEXT("Hit pulse never shrinks the dummy"), Dummy->GetHitPulseScale() >= 1.0f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
