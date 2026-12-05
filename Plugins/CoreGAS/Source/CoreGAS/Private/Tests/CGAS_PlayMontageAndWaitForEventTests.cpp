// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Modules/CGAS_GameplayAbility.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Modules/CGAS_PlayMontageAndWaitForEvent.h"
#include "Modules/CGAS_PlayMontageAndWaitForEventInternal.h"
#include "Tests/CGAS_TestDelegateTarget.h"
#include "Tests/CGAS_TestScaffold.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_PlayMontageTaskDelegateOrderTest,
	"CoreGAS.Tasks.PlayMontageAndWaitForEvent.PlayThenBindOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_PlayMontageTaskDelegateOrderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TArray<FName> CallOrder;
	const bool bStarted = CGAS_PlayMontageTaskPrivate::PlayThenBind(
		[&CallOrder]()
		{
			CallOrder.Add(TEXT("Play"));
			return 1.f;
		},
		[&CallOrder]()
		{
			CallOrder.Add(TEXT("Bind"));
			return true;
		});
	TestTrue(TEXT("Successful playback and binding reports started"), bStarted);
	TestEqual(TEXT("Play and bind are both called"), CallOrder.Num(), 2);
	if (CallOrder.Num() == 2)
	{
		TestEqual(TEXT("Playback happens first"), CallOrder[0], FName(TEXT("Play")));
		TestEqual(TEXT("Montage delegates bind second"), CallOrder[1], FName(TEXT("Bind")));
	}

	bool bBindCalledAfterFailure = false;
	const bool bStartedAfterFailure = CGAS_PlayMontageTaskPrivate::PlayThenBind(
		[]() { return 0.f; },
		[&bBindCalledAfterFailure]()
		{
			bBindCalledAfterFailure = true;
			return true;
		});
	TestFalse(TEXT("Failed playback does not start task"), bStartedAfterFailure);
	TestFalse(TEXT("Failed playback does not bind montage delegates"), bBindCalledAfterFailure);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_PlayMontageTaskDynamicDelegateTest,
	"CoreGAS.Tasks.PlayMontageAndWaitForEvent.DynamicDelegateBeforeActivation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_PlayMontageTaskDynamicDelegateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	FCGAS_TestActorWithASC ActorCtx = FCGAS_TestScaffold::CreateActorWithASC(World, false);
	if (!TestTrue(TEXT("Ability owner and ASC created"), ActorCtx.IsValid())) return false;
	UCGAS_AbilitySystemComponent* ASC = ActorCtx.ASC;

	const FGameplayAbilitySpecHandle AbilityHandle = ASC->GiveAbility(
		FGameplayAbilitySpec(UCGAS_GameplayAbility::StaticClass(), 1));
	if (!TestTrue(TEXT("Test ability activates"), ASC->TryActivateAbility(AbilityHandle)))
	{
		ASC->ClearAbility(AbilityHandle);
		return false;
	}

	FGameplayAbilitySpec* AbilitySpec = ASC->FindAbilitySpecFromHandle(AbilityHandle);
	UGameplayAbility* Ability = AbilitySpec ? AbilitySpec->GetPrimaryInstance() : nullptr;
	if (!TestNotNull(TEXT("Instanced active ability"), Ability))
	{
		ASC->CancelAbilityHandle(AbilityHandle);
		ASC->ClearAbility(AbilityHandle);
		return false;
	}
	TestTrue(TEXT("Ability remains active while task starts"), Ability->IsActive());

	UCGAS_PlayMontageAndWaitForEvent* Task = UCGAS_PlayMontageAndWaitForEvent::PlayMontageAndWaitForEvent(
		Ability,
		NAME_None,
		nullptr,
		FGameplayTagContainer());
	if (!TestNotNull(TEXT("Montage task"), Task)) return false;

	UCGAS_TestDelegateTarget* DelegateTarget = NewObject<UCGAS_TestDelegateTarget>(GetTransientPackage());
	if (!TestNotNull(TEXT("Delegate target"), DelegateTarget)) return false;

	Task->OnCancelled.AddDynamic(DelegateTarget, &UCGAS_TestDelegateTarget::OnMontageTaskEvent);
	TestTrue(TEXT("Dynamic delegate is bound before task activation"), Task->OnCancelled.IsBound());

	Task->ReadyForActivation();
	TestEqual(TEXT("Pre-bound delegate receives synchronous activation failure"), DelegateTarget->MontageTaskBroadcastCount, 1);

	ASC->CancelAbilityHandle(AbilityHandle);
	ASC->ClearAbility(AbilityHandle);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
