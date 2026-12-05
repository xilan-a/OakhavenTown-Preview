// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/EI_AnimNotifyState_QTEWindow.h"
#include "Components/BoxComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/ProgressBar.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextBlock.h"
#include "Data/EI_InteractionKey.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "NativeGameplayTags.h"
#include "Ports/EI_InteractableInterface.h"
#include "Ports/EI_InteractionIndicatorInterface.h"
#include "Settings/EI_ConfigDataAsset.h"
#include "Settings/EI_InteractionSettings.h"
#include "Subsystems/EI_InteractionWorldSubsystem.h"
#include "Tests/EI_InteractionTestHelper.h"
#include "Tests/EI_TestInteractionObjects.h"
#include "TimerManager.h"
#include "Types/EI_InteractableData.h"
#include "UI/EI_PromptUserWidget.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Cov_Required, "Interaction.Test.CovRequired");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Cov_Blocked, "Interaction.Test.CovBlocked");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Cov_OptPrimary, "Interaction.Action.CovPrimary");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Cov_OptSecondary, "Interaction.Action.CovSecondary");

namespace
{
	struct FEI_ScopedCoverageSettingsRestore
	{
		UEI_InteractionSettings* Settings = nullptr;
		FEI_FeatureConfig SavedDefaultConfig;
		TSoftObjectPtr<UEI_ConfigDataAsset> SavedOverrideAsset;
		TSoftObjectPtr<UEI_InteractionKey> SavedLegacyKey;
		TSoftClassPtr<UUserWidget> SavedLegacyWidget;

		FEI_ScopedCoverageSettingsRestore()
		{
			Settings = UEI_InteractionSettings::GetMutable();
			if (!Settings) return;
			SavedDefaultConfig = Settings->DefaultConfig;
			SavedOverrideAsset = Settings->OverrideConfigAsset;
			SavedLegacyKey = Settings->DefaultInteractionKey;
			SavedLegacyWidget = Settings->DefaultPromptWidgetClass;
			Settings->SetRuntimeOverrideConfigAsset(nullptr);
			Settings->OverrideConfigAsset.Reset();
			Settings->DefaultConfig = FEI_FeatureConfig();
			Settings->RefreshActiveConfigCache();
		}

		~FEI_ScopedCoverageSettingsRestore()
		{
			if (!Settings) return;
			Settings->SetRuntimeOverrideConfigAsset(nullptr);
			Settings->DefaultConfig = SavedDefaultConfig;
			Settings->OverrideConfigAsset = SavedOverrideAsset;
			Settings->DefaultInteractionKey = SavedLegacyKey;
			Settings->DefaultPromptWidgetClass = SavedLegacyWidget;
			Settings->RefreshActiveConfigCache();
		}
	};
}

// =============================================================================
// Coverage 1: IEI_InteractableInterface::EI_QueryInteractTarget (CORE-P0-01)
//             & Owner Interface Forwarding (CORE-P1-24)
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Coverage_InterfaceQueryAndForwardingTest,
	"ExampleInteraction.Coverage.InterfaceQueryNoCheckZeroAndForwarding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Coverage_InterfaceQueryAndForwardingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn"), Pawn)) return false;
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	// 1. Pure interface actor: default EI_QueryInteractable delegates to EI_CanInteractWith without check(0)
	AEI_TestInterfaceActor* PureActor = TestWorld->SpawnActor<AEI_TestInterfaceActor>();
	if (!TestNotNull(TEXT("PureActor"), PureActor)) return false;

	PureActor->bCustomCanInteract = true;
	const FEI_InteractionQueryResult AllowedRes = IEI_InteractableInterface::EI_QueryInteractTarget(PureActor, Interactor);
	TestTrue(TEXT("EI_QueryInteractTarget allows when bCustomCanInteract is true"), AllowedRes.bCanInteract);

	PureActor->bCustomCanInteract = false;
	const FEI_InteractionQueryResult DeniedRes = IEI_InteractableInterface::EI_QueryInteractTarget(PureActor, Interactor);
	TestFalse(TEXT("EI_QueryInteractTarget denies cleanly without check(0) when bCustomCanInteract is false"), DeniedRes.bCanInteract);

	PureActor->bUseCustomQueryResult = true;
	PureActor->CustomQueryResult = FEI_InteractionQueryResult();
	PureActor->CustomQueryResult.bCanInteract = false;
	PureActor->CustomQueryResult.bShowPromptWhenLocked = true;
	PureActor->CustomQueryResult.DenyReasonText = FText::FromString(TEXT("Needs Keycard"));
	const FEI_InteractionQueryResult CustomRes = IEI_InteractableInterface::EI_QueryInteractTarget(PureActor, Interactor);
	TestFalse(TEXT("Custom EI_QueryInteractable returns denied"), CustomRes.bCanInteract);
	TestEqual(TEXT("Custom deny reason preserved"), CustomRes.DenyReasonText.ToString(), FString(TEXT("Needs Keycard")));

	// 2. Actor with BOTH UEI_InteractableComponent and IEI_InteractableInterface forwards owner query (CORE-P1-24)
	UEI_InteractableComponent* Comp = NewObject<UEI_InteractableComponent>(PureActor);
	PureActor->AddInstanceComponent(Comp);
	Comp->RegisterComponent();

	const FEI_InteractionQueryResult ForwardedDenied = Comp->QueryCanInteract(Interactor);
	TestFalse(TEXT("Component QueryCanInteract forwards owner custom denial"), ForwardedDenied.bCanInteract);
	TestEqual(TEXT("Forwarded deny reason matches owner interface"),
		ForwardedDenied.DenyReasonText.ToString(), FString(TEXT("Needs Keycard")));

	PureActor->bUseCustomQueryResult = false;
	PureActor->bCustomCanInteract = true;
	const FEI_InteractionQueryResult ForwardedAllowed = Comp->QueryCanInteract(Interactor);
	TestTrue(TEXT("Component QueryCanInteract allows once owner interface allows"), ForwardedAllowed.bCanInteract);

	return true;
}

// =============================================================================
// Coverage 2: UEI_PromptUserWidget Full Lifecycle & BindWidget Controls
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Coverage_PromptUserWidgetFullLifecycleTest,
	"ExampleInteraction.Coverage.PromptUserWidgetFullLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Coverage_PromptUserWidgetFullLifecycleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FEI_ScopedCoverageSettingsRestore SettingsGuard;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	UEI_InteractableComponent* Comp = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Comp);
	Comp->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 2.0f;
	Data.DisplayText = FText::FromString(TEXT("Open Vault"));
	Data.TooltipText = FText::FromString(TEXT("Hold to crack"));
	Comp->SetInteractableData(Data);

	UEI_TestPromptWidget* Widget = NewObject<UEI_TestPromptWidget>(TargetActor);
	if (!TestNotNull(TEXT("Widget"), Widget)) return false;
	Widget->Background = NewObject<UTextBlock>(Widget);
	Widget->KeyPanel = NewObject<UTextBlock>(Widget);
	Widget->Hint = NewObject<UTextBlock>(Widget);
	Widget->ProgressBar = NewObject<UProgressBar>(Widget);
	Widget->TextBorder = NewObject<UTextBlock>(Widget);
	Widget->DisplayText = NewObject<UTextBlock>(Widget);
	Widget->Tooltip = NewObject<UTextBlock>(Widget);
	Widget->DefaultFallbackHintText = FText::FromString(TEXT("F"));

	// 1. InitializeReferences binds delegates & populates UI widgets
	IEI_InteractionIndicatorInterface::Execute_InitializeReferences(Widget, Comp);
	TestEqual(TEXT("BoundInteractableComponent set"), Widget->GetTestBoundInteractable(), Comp);
	TestEqual(TEXT("DisplayText populated"), Widget->DisplayText->GetText().ToString(), FString(TEXT("Open Vault")));
	TestEqual(TEXT("Tooltip populated"), Widget->Tooltip->GetText().ToString(), FString(TEXT("Hold to crack")));
	TestEqual(TEXT("TextBorder visible for non-empty DisplayText"), Widget->TextBorder->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestEqual(TEXT("Background visible for EIT_Hold"), Widget->Background->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestEqual(TEXT("KeyPanel visible"), Widget->KeyPanel->GetVisibility(), ESlateVisibility::HitTestInvisible);
	if (UTextBlock* HintText = Cast<UTextBlock>(Widget->Hint))
	{
		TestEqual(TEXT("Hint falls back to DefaultFallbackHintText"), HintText->GetText().ToString(), FString(TEXT("F")));
	}

	// 2. UpdateLockState locks Tooltip to DenyReason, then unlocks back to TooltipText
	IEI_InteractionIndicatorInterface::Execute_UpdateLockState(Widget, true, FText::FromString(TEXT("Locked By Security")));
	TestTrue(TEXT("Widget locked"), Widget->IsTestLocked());
	TestEqual(TEXT("Tooltip shows DenyReason while locked"), Widget->Tooltip->GetText().ToString(), FString(TEXT("Locked By Security")));
	TestEqual(TEXT("Tooltip visible while locked"), Widget->Tooltip->GetVisibility(), ESlateVisibility::HitTestInvisible);

	IEI_InteractionIndicatorInterface::Execute_UpdateLockState(Widget, false, FText::GetEmpty());
	TestFalse(TEXT("Widget unlocked"), Widget->IsTestLocked());
	TestEqual(TEXT("Tooltip restored to original TooltipText"), Widget->Tooltip->GetText().ToString(), FString(TEXT("Hold to crack")));

	// 3. Empty DisplayText collapses TextBorder
	Comp->SetDisplayText(FText::GetEmpty());
	Widget->RefreshTextDisplay(Comp);
	TestEqual(TEXT("TextBorder collapsed for empty DisplayText"), Widget->TextBorder->GetVisibility(), ESlateVisibility::Collapsed);

	// 4. SetInteractionMode visibility rules: Press / Hold / PressAndHold
	Widget->SetInteractionMode(EEI_InteractionType::EIT_Press);
	TestEqual(TEXT("Background collapsed in EIT_Press"), Widget->Background->GetVisibility(), ESlateVisibility::Collapsed);

	Data.InteractionType = EEI_InteractionType::EIT_PressAndHold;
	Comp->SetInteractableData(Data);
	Widget->SetInteractionMode(EEI_InteractionType::EIT_PressAndHold);
	TestEqual(TEXT("Background collapsed in EIT_PressAndHold at 0% progress"), Widget->Background->GetVisibility(), ESlateVisibility::Collapsed);

	Comp->OnInteractionPercentageUpdated.Broadcast(0.45f, Comp);
	TestEqual(TEXT("Background becomes visible in EIT_PressAndHold when progress > 0"), Widget->Background->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestTrue(TEXT("ProgressBar updated to 0.45"), FMath::IsNearlyEqual(Widget->ProgressBar->GetPercent(), 0.45f, 0.001f));

	Comp->OnInteractionPercentageUpdated.Broadcast(0.0f, Comp);
	TestEqual(TEXT("Background collapses again in EIT_PressAndHold when progress resets to 0"), Widget->Background->GetVisibility(), ESlateVisibility::Collapsed);

	// 5. UpdateTimedWindowParameters clamps out-of-range values
	IEI_InteractionIndicatorInterface::Execute_UpdateTimedWindowParameters(Widget, -0.2f, 1.5f, 0.8f, 0.4f);
	float WinStart = 0.f, WinEnd = 0.f, SweetStart = 0.f, SweetEnd = 0.f;
	Widget->GetTestCachedTimedWindow(WinStart, WinEnd, SweetStart, SweetEnd);
	TestEqual(TEXT("WindowStart clamped to 0"), WinStart, 0.f);
	TestEqual(TEXT("WindowEnd clamped to 1"), WinEnd, 1.f);
	TestEqual(TEXT("SweetSpotStart clamped to 0.8"), SweetStart, 0.8f);
	TestEqual(TEXT("SweetSpotEnd clamped >= SweetSpotStart"), SweetEnd, 0.8f);

	// 6. UpdateInteractionOptions caches options
	const FGameplayTag OptPrimary = TAG_EI_Cov_OptPrimary.GetTag();
	if (!TestTrue(TEXT("OptPrimary tag valid"), OptPrimary.IsValid())) return false;
	TArray<FEI_InteractionOption> Options;
	FEI_InteractionOption Opt;
	Opt.OptionTag = OptPrimary;
	Opt.DisplayText = FText::FromString(TEXT("Hack"));
	Options.Add(Opt);
	IEI_InteractionIndicatorInterface::Execute_UpdateInteractionOptions(Widget, Options);
	TestEqual(TEXT("CachedInteractionOptions count is 1"), Widget->GetTestCachedOptions().Num(), 1);

	// 7. NativeDestruct unbinds delegates and clears cached state
	const int32 PreDestructPctCalls = Widget->PercentageCallbackCount;
	const int32 PreDestructInfoCalls = Widget->WidgetInfoCallbackCount;
	Widget->InvokeTestNativeDestruct();
	TestNull(TEXT("BoundInteractableComponent cleared on NativeDestruct"), Widget->GetTestBoundInteractable());
	TestEqual(TEXT("CachedInteractionOptions cleared on NativeDestruct"), Widget->GetTestCachedOptions().Num(), 0);

	Comp->OnInteractionPercentageUpdated.Broadcast(0.75f, Comp);
	Comp->OnUpdateWidgetInfo.Broadcast(Comp);
	TestEqual(TEXT("Unbound percentage delegate does not fire after NativeDestruct"), Widget->PercentageCallbackCount, PreDestructPctCalls);
	TestEqual(TEXT("Unbound widget info delegate does not fire after NativeDestruct"), Widget->WidgetInfoCallbackCount, PreDestructInfoCalls);

	return true;
}

// =============================================================================
// Coverage 3: UEI_InteractionWorldSubsystem Edges, TimeDilation Stack & Multi-World Isolation
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Coverage_WorldSubsystemEdgesAndIsolationTest,
	"ExampleInteraction.Coverage.WorldSubsystemEdgesAndMultiWorldIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Coverage_WorldSubsystemEdgesAndIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FEI_ScopedCoverageSettingsRestore SettingsGuard;

	UWorld* WorldA = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("WorldA"), WorldA)) return false;
	ON_SCOPE_EXIT { if (WorldA) WorldA->DestroyWorld(false); };

	UWorld* WorldB = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("WorldB"), WorldB)) return false;
	ON_SCOPE_EXIT { if (WorldB) WorldB->DestroyWorld(false); };

	UEI_InteractionWorldSubsystem* SubA = UEI_InteractionWorldSubsystem::Get(WorldA);
	UEI_InteractionWorldSubsystem* SubB = UEI_InteractionWorldSubsystem::Get(WorldB);
	if (!TestNotNull(TEXT("SubA"), SubA) || !TestNotNull(TEXT("SubB"), SubB)) return false;
	TestTrue(TEXT("Distinct worlds own distinct UEI_InteractionWorldSubsystem instances"), SubA != SubB);

	AActor* ActorA1 = WorldA->SpawnActor<AActor>();
	AActor* ActorA2 = WorldA->SpawnActor<AActor>();
	AActor* ActorB1 = WorldB->SpawnActor<AActor>();
	APawn* PawnA = WorldA->SpawnActor<APawn>();
	APawn* PawnAOther = WorldA->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("ActorA1"), ActorA1) || !TestNotNull(TEXT("ActorA2"), ActorA2) ||
		!TestNotNull(TEXT("ActorB1"), ActorB1) || !TestNotNull(TEXT("PawnA"), PawnA) || !TestNotNull(TEXT("PawnAOther"), PawnAOther))
	{
		return false;
	}

	UEI_InteractorComponent* InteractorA = NewObject<UEI_InteractorComponent>(PawnA);
	PawnA->AddInstanceComponent(InteractorA);
	InteractorA->RegisterComponent();

	UEI_InteractorComponent* InteractorAOther = NewObject<UEI_InteractorComponent>(PawnAOther);
	PawnAOther->AddInstanceComponent(InteractorAOther);
	InteractorAOther->RegisterComponent();

	// 1. Fresh actor cooldown & strict '<' boundary
	TestEqual(TEXT("Fresh actor LastInteractionTime is -1.0"), SubA->GetActorLastInteractionTime(ActorA1), -1.0);
	SubA->SetActorLastInteractionTime(ActorA1, 100.0);
	TestTrue(TEXT("Actor in cooldown at 104.9s for 5.0s cooldown"), SubA->IsActorInCooldown(ActorA1, 5.0f, 104.9));
	TestFalse(TEXT("Actor NOT in cooldown at exact 105.0s boundary"), SubA->IsActorInCooldown(ActorA1, 5.0f, 105.0));

	// 2. CleanStaleEntries prunes expired records while retaining fresh ones
	SubA->SetActorLastInteractionTime(ActorA2, 180.0);
	SubA->CleanStaleEntries(200.0, 50.0);
	TestEqual(TEXT("Stale record (age 100 > 50) purged"), SubA->GetActorLastInteractionTime(ActorA1), -1.0);
	TestEqual(TEXT("Recent record (age 20 <= 50) preserved"), SubA->GetActorLastInteractionTime(ActorA2), 180.0);

	// 3. Multi-world isolation: WorldB has no record for ActorA2 or ActorB1
	TestEqual(TEXT("WorldB unaffected by WorldA records"), SubB->GetActorLastInteractionTime(ActorB1), -1.0);

	// 4. Occupancy API + ReleaseActorOccupancy(nullptr, Interactor) safety
	TestTrue(TEXT("TryOccupyActor succeeds for ActorA1"), SubA->TryOccupyActor(ActorA1, InteractorA));
	TestTrue(TEXT("TryOccupyActor succeeds for ActorA2"), SubA->TryOccupyActor(ActorA2, InteractorA));
	TestEqual(TEXT("GetActorOccupant returns InteractorA"), SubA->GetActorOccupant(ActorA1), InteractorA);
	TestTrue(TEXT("IsActorOccupiedByOther true for other interactor"), SubA->IsActorOccupiedByOther(ActorA1, InteractorAOther));
	TestFalse(TEXT("ReleaseActorOccupancy(nullptr, InteractorA) safely returns false without wiping valid occupancies"),
		SubA->ReleaseActorOccupancy(nullptr, InteractorA));
	TestEqual(TEXT("ActorA1 still occupied after null release call"), SubA->GetActorOccupant(ActorA1), InteractorA);

	SubA->ReleaseAllOccupanciesForInteractor(InteractorA);
	TestNull(TEXT("ActorA1 released by ReleaseAllOccupanciesForInteractor"), SubA->GetActorOccupant(ActorA1));
	TestNull(TEXT("ActorA2 released by ReleaseAllOccupanciesForInteractor"), SubA->GetActorOccupant(ActorA2));

	// 5. Reference-counted QTE TimeDilation stack takes minimum dilation and restores cleanly
	const int32 TokenA = 1;
	const int32 TokenB = 2;
	TestFalse(TEXT("No active QTE time dilation initially"), SubA->HasActiveQTETimeDilation());
	SubA->PushQTETimeDilation(&TokenA, 0.5f);
	TestTrue(TEXT("HasActiveQTETimeDilation true after push"), SubA->HasActiveQTETimeDilation());
	TestTrue(TEXT("WorldA dilation set to 0.5f"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(WorldA), 0.5f, 0.01f));
	TestTrue(TEXT("WorldB dilation unaffected (1.0f)"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(WorldB), 1.0f, 0.01f));

	SubA->PushQTETimeDilation(&TokenB, 0.2f);
	TestTrue(TEXT("WorldA dilation takes min 0.2f"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(WorldA), 0.2f, 0.01f));

	SubA->PopQTETimeDilation(&TokenB);
	TestTrue(TEXT("WorldA dilation returns to 0.5f after popping TokenB"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(WorldA), 0.5f, 0.01f));

	SubA->PopQTETimeDilation(&TokenA);
	TestFalse(TEXT("HasActiveQTETimeDilation false after popping all tokens"), SubA->HasActiveQTETimeDilation());
	TestTrue(TEXT("WorldA dilation restored to 1.0f"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(WorldA), 1.0f, 0.01f));

	// 6. Actor destruction during active AnimNotify QTE cleans up subsystem state & restores TimeDilation
	AActor* QTEActor = WorldA->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("QTEActor"), QTEActor)) return false;
	USkeletalMeshComponent* QTEMesh = NewObject<USkeletalMeshComponent>(QTEActor);
	QTEActor->AddInstanceComponent(QTEMesh);
	QTEMesh->RegisterComponent();
	UEI_InteractableComponent* QTEComp = NewObject<UEI_InteractableComponent>(QTEActor);
	QTEActor->AddInstanceComponent(QTEComp);
	QTEComp->RegisterComponent();

	UEI_AnimNotifyState_QTEWindow* QTENotify = NewObject<UEI_AnimNotifyState_QTEWindow>(WorldA);
	QTENotify->bEnableTimeDilation = true;
	QTENotify->CustomTimeDilation = 0.25f;
	FAnimNotifyEventReference DummyRef;
	QTENotify->NotifyBegin(QTEMesh, nullptr, 1.0f, DummyRef);
	TestNotNull(TEXT("QTE state created before destroy"), SubA->FindAnimNotifyQTEState(QTEMesh, QTENotify));
	TestTrue(TEXT("TimeDilation active at 0.25f"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(WorldA), 0.25f, 0.01f));

	QTEActor->Destroy();
	TestNull(TEXT("QTE state cleaned up on actor destroy"), SubA->FindAnimNotifyQTEState(QTEMesh, QTENotify));
	TestFalse(TEXT("TimeDilation stack empty after actor destroy"), SubA->HasActiveQTETimeDilation());
	TestTrue(TEXT("WorldA TimeDilation restored to 1.0f on actor destroy"),
		FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(WorldA), 1.0f, 0.01f));

	return true;
}

// =============================================================================
// Coverage 4: UEI_AnimNotifyState_QTEWindow Stateless Fallback, EditorPreview Guard & Hot-Toggle
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Coverage_AnimNotifyStatelessFallbackAndHotToggleTest,
	"ExampleInteraction.Coverage.AnimNotifyStatelessFallbackAndHotToggle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Coverage_AnimNotifyStatelessFallbackAndHotToggleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FEI_ScopedCoverageSettingsRestore SettingsGuard;

	// 1. CDO flags
	UEI_AnimNotifyState_QTEWindow* CDO = GetMutableDefault<UEI_AnimNotifyState_QTEWindow>();
	if (!TestNotNull(TEXT("QTEWindow CDO"), CDO)) return false;
	TestTrue(TEXT("QTEWindow bIsNativeBranchingPoint is true"), CDO->bIsNativeBranchingPoint);
#if WITH_EDITOR
	TestFalse(TEXT("QTEWindow ShouldFireInEditor is false"), CDO->ShouldFireInEditor());
#endif

	// 2. EditorPreview world ignored
	UWorld* PreviewWorld = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("PreviewWorld"), PreviewWorld)) return false;
	ON_SCOPE_EXIT { if (PreviewWorld) PreviewWorld->DestroyWorld(false); };

	AActor* PreviewActor = PreviewWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("PreviewActor"), PreviewActor)) return false;
	USkeletalMeshComponent* PreviewMesh = NewObject<USkeletalMeshComponent>(PreviewActor);
	PreviewActor->AddInstanceComponent(PreviewMesh);
	PreviewMesh->RegisterComponent();
	UEI_InteractableComponent* PreviewComp = NewObject<UEI_InteractableComponent>(PreviewActor);
	PreviewActor->AddInstanceComponent(PreviewComp);
	PreviewComp->RegisterComponent();

	UEI_AnimNotifyState_QTEWindow* Notify = NewObject<UEI_AnimNotifyState_QTEWindow>(PreviewWorld);
	Notify->bEnableTimeDilation = true;
	Notify->CustomTimeDilation = 0.25f;
	FAnimNotifyEventReference EventRef;
	Notify->NotifyBegin(PreviewMesh, nullptr, 1.0f, EventRef);
	TestFalse(TEXT("EditorPreview world does not activate NotifyDrivenQTE"), PreviewComp->IsNotifyDrivenQTE());

	// 3. Game world: Mesh without InteractableComponent falls back to Interactor's HoveringInteractable
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("InteractorPawn"), InteractorPawn) || !TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	USkeletalMeshComponent* PawnMesh = NewObject<USkeletalMeshComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(PawnMesh);
	PawnMesh->RegisterComponent();

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	UEI_InteractableComponent* TargetComp = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(TargetComp);
	TargetComp->RegisterComponent();

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = TargetComp;

	UEI_AnimNotifyState_QTEWindow* GameNotify = NewObject<UEI_AnimNotifyState_QTEWindow>(TestWorld);
	GameNotify->bEnableTimeDilation = true;
	GameNotify->CustomTimeDilation = 0.3f;
	GameNotify->NotifyBegin(PawnMesh, nullptr, 1.0f, EventRef);

	TestTrue(TEXT("Fallback to Interactor HoveringInteractable activates NotifyDrivenQTE"), TargetComp->IsNotifyDrivenQTE());
	TestTrue(TEXT("World dilation set to 0.3f"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(TestWorld), 0.3f, 0.01f));

	// 4. Hot-toggle bEnableAnimNotifyQTE and bEnableQTETimeDilation OFF mid-window:
	//    NotifyEnd MUST still pop time dilation and clean up state!
	UEI_InteractionSettings* Settings = UEI_InteractionSettings::GetMutable();
	Settings->DefaultConfig.bEnableAnimNotifyQTE = false;
	Settings->DefaultConfig.bEnableQTETimeDilation = false;
	Settings->RefreshActiveConfigCache();

	GameNotify->NotifyEnd(PawnMesh, nullptr, EventRef);
	UEI_InteractionWorldSubsystem* WorldSub = UEI_InteractionWorldSubsystem::Get(TestWorld);
	if (TestNotNull(TEXT("WorldSub"), WorldSub))
	{
		TestNull(TEXT("QTE state cleaned despite bEnableAnimNotifyQTE disabled mid-window"),
			WorldSub->FindAnimNotifyQTEState(PawnMesh, GameNotify));
		TestFalse(TEXT("Time dilation stack popped despite bEnableQTETimeDilation disabled mid-window"),
			WorldSub->HasActiveQTETimeDilation());
	}
	TestFalse(TEXT("TargetComp NotifyDrivenQTE cleared on NotifyEnd"), TargetComp->IsNotifyDrivenQTE());
	TestTrue(TEXT("Global time dilation restored to 1.0f"),
		FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(TestWorld), 1.0f, 0.01f));

	return true;
}

// =============================================================================
// Coverage 5: UEI_InteractableComponent Activation (CORE-P0-09), Timers, EndPlay & Concurrency
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Coverage_InteractableActivationTimersAndConcurrencyTest,
	"ExampleInteraction.Coverage.InteractableActivationTimersAndConcurrency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Coverage_InteractableActivationTimersAndConcurrencyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FEI_ScopedCoverageSettingsRestore SettingsGuard;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	APawn* PawnA = TestWorld->SpawnActor<APawn>();
	APawn* PawnB = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor) || !TestNotNull(TEXT("PawnA"), PawnA) || !TestNotNull(TEXT("PawnB"), PawnB)) return false;

	UEI_InteractableComponent* Comp = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Comp);
	Comp->RegisterComponent();

	UEI_InteractorComponent* InteractorA = NewObject<UEI_InteractorComponent>(PawnA);
	PawnA->AddInstanceComponent(InteractorA);
	InteractorA->RegisterComponent();

	UEI_InteractorComponent* InteractorB = NewObject<UEI_InteractorComponent>(PawnB);
	PawnB->AddInstanceComponent(InteractorB);
	InteractorB->RegisterComponent();

	// 1. CORE-P0-09: bStartWithInteractionActive = false -> BeginPlay -> SetInteractionActiveAuthority(true)
	FEI_InteractionTestHelper::bStartWithInteractionActive(Comp) = false;
	FEI_InteractionTestHelper::CallBeginPlay(Comp);
	TestFalse(TEXT("Inactive after BeginPlay when bStartWithInteractionActive is false"), Comp->IsInteractionActive());
	TestFalse(TEXT("Prompt locally disabled while inactive"), Comp->IsInteractionPromptLocallyEnabled());

	Comp->SetInteractionActiveAuthority(true);
	TestTrue(TEXT("Active after SetInteractionActiveAuthority(true)"), Comp->IsInteractionActive());
	TestTrue(TEXT("Prompt locally enabled after SetInteractionActiveAuthority(true)"), Comp->IsInteractionPromptLocallyEnabled());

	// 2. Non-authority setter guard
	TargetActor->SetRole(ROLE_SimulatedProxy);
	Comp->SetInteractionActiveAuthority(false);
	TestTrue(TEXT("Non-authority SetInteractionActiveAuthority ignored"), Comp->IsInteractionActive());
	TargetActor->SetRole(ROLE_Authority);

	// 3. Real FTimerManager::Tick driving Aligning -> Starting -> ActiveLoop -> Completing -> Cooldown -> Idle
	FEI_InteractableData PhaseData;
	PhaseData.InteractionType = EEI_InteractionType::EIT_Hold;
	PhaseData.InteractionDuration = 1.0f;
	PhaseData.AligningPhaseDuration = 0.2f;
	PhaseData.StartingPhaseDuration = 0.2f;
	PhaseData.CompletionPhaseDuration = 0.2f;
	PhaseData.DelayBetweenInteraction = 0.3f;
	Comp->SetInteractableData(PhaseData);

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	Comp->OnOccupancyChanged.AddDynamic(Listener, &UEI_TestInteractionListener::OnOccupancyChangedCallback);
	Comp->OnInteractionAligningStarted.AddDynamic(Listener, &UEI_TestInteractionListener::OnAligningStartedCallback);

	TestTrue(TEXT("ReserveInteractable succeeds"), Comp->ReserveInteractable(InteractorA));
	TestEqual(TEXT("OnOccupancyChanged fired on reserve"), Listener->OccupancyChangedCount, 1);
	TestEqual(TEXT("LastOccupier is InteractorA"), Listener->LastOccupier.Get(), InteractorA);

	Comp->BeginInteractionPhase(InteractorA);
	TestEqual(TEXT("Phase starts in Aligning"), Comp->GetCurrentPhase(), EEI_InteractionPhase::Aligning);
	TestEqual(TEXT("OnInteractionAligningStarted fired"), Listener->AligningStartedCount, 1);

	// First Tick flushes PendingTimerSet into ActiveTimerHeap; second Tick expires the timer.
	// Increment GFrameCounter before each Tick because FTimerManager::Tick early-outs when HasBeenTickedThisFrame() is true.
	auto AdvanceTimer = [TestWorld](float DurationSeconds)
	{
		++GFrameCounter;
		TestWorld->GetTimerManager().Tick(0.01f);
		++GFrameCounter;
		TestWorld->GetTimerManager().Tick(DurationSeconds);
	};

	AdvanceTimer(0.25f);
	TestEqual(TEXT("Phase advances to Starting after Aligning timer"), Comp->GetCurrentPhase(), EEI_InteractionPhase::Starting);

	AdvanceTimer(0.25f);
	TestEqual(TEXT("Phase advances to ActiveLoop after Starting timer"), Comp->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);

	TestTrue(TEXT("CommitInteraction succeeds from ActiveLoop"), Comp->CommitInteraction(InteractorA));
	TestEqual(TEXT("Phase enters Completing"), Comp->GetCurrentPhase(), EEI_InteractionPhase::Completing);

	AdvanceTimer(0.25f);
	TestEqual(TEXT("Phase advances to Cooldown after Completing timer"), Comp->GetCurrentPhase(), EEI_InteractionPhase::Cooldown);

	AdvanceTimer(0.35f);
	TestEqual(TEXT("Phase returns to Idle after Cooldown timer"), Comp->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	// 4. EndPlay clears active timers and releases occupancy
	Comp->ReserveInteractable(InteractorA);
	Comp->BeginInteractionPhase(InteractorA);
	TestTrue(TEXT("Aligning timer active before EndPlay"),
		TestWorld->GetTimerManager().IsTimerActive(FEI_InteractionTestHelper::AligningTimerHandle(Comp)));
	FEI_InteractionTestHelper::CallEndPlay(Comp, EEndPlayReason::Destroyed);
	TestFalse(TEXT("Aligning timer cleared on EndPlay"),
		TestWorld->GetTimerManager().IsTimerActive(FEI_InteractionTestHelper::AligningTimerHandle(Comp)));
	TestNull(TEXT("OccupyingInteractor released on EndPlay"), Comp->GetOccupyingInteractor());

	// 5. Concurrent interactors allowed when bAllowConcurrentInteractors = true
	Comp->SetCurrentPhase(EEI_InteractionPhase::Idle);
	Comp->SetAllowConcurrentInteractors(true);
	Comp->ReserveInteractable(InteractorA);
	TestFalse(TEXT("Not occupied by other when bAllowConcurrentInteractors is true"), Comp->IsOccupiedByOther(InteractorB));
	TestTrue(TEXT("Second interactor CanInteract when concurrent enabled"), Comp->CanInteract(InteractorB));

	return true;
}

// =============================================================================
// Coverage 6: Interactor Suppression, TryInteract, Rate Limiting & Remaining FEI_FeatureConfig Toggles
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Coverage_InteractorAndFeatureConfigTogglesTest,
	"ExampleInteraction.Coverage.InteractorSuppressionTryInteractAndFeatureConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Coverage_InteractorAndFeatureConfigTogglesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FEI_ScopedCoverageSettingsRestore SettingsGuard;
	UEI_InteractionSettings* Settings = UEI_InteractionSettings::GetMutable();
	if (!TestNotNull(TEXT("Settings"), Settings)) return false;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };
	TestWorld->TimeSeconds = 10.0;

	AEI_TestTagPawn* Pawn = TestWorld->SpawnActor<AEI_TestTagPawn>();
	APlayerController* RemotePC = TestWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Pawn"), Pawn) || !TestNotNull(TEXT("RemotePC"), RemotePC)) return false;
	USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn);
	Pawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	Pawn->SetActorLocation(FVector::ZeroVector);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->bCheckLineOfSight = false;

	// 1. Multi-source suppression stack
	TestFalse(TEXT("Prompt not suppressed initially"), Interactor->IsInteractionPromptSuppressed());
	Interactor->SetInteractionPromptSuppressionSource(TEXT("Cutscene"), true);
	Interactor->SetInteractionPromptSuppressionSource(TEXT("Menu"), true);
	TestTrue(TEXT("Prompt suppressed with 2 sources"), Interactor->IsInteractionPromptSuppressed());
	Interactor->SetInteractionPromptSuppressionSource(TEXT("Cutscene"), false);
	TestTrue(TEXT("Prompt remains suppressed while Menu source active"), Interactor->IsInteractionPromptSuppressed());
	Interactor->SetInteractionPromptSuppressionSource(TEXT("Menu"), false);
	TestFalse(TEXT("Prompt unsuppressed once all sources removed"), Interactor->IsInteractionPromptSuppressed());

	// 2. TryInteract + bConsumeInputAfterInteraction
	AActor* PressActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("PressActor"), PressActor)) return false;
	UEI_InteractableComponent* PressComp = NewObject<UEI_InteractableComponent>(PressActor);
	PressActor->AddInstanceComponent(PressComp);
	PressActor->SetRootComponent(PressComp);
	PressComp->RegisterComponent();
	PressComp->SetWorldLocation(FVector(50.f, 0.f, 0.f));

	UEI_InteractionKey* ConsumeKey = NewObject<UEI_InteractionKey>(TestWorld);
	ConsumeKey->bConsumeInputAfterInteraction = true;
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = ConsumeKey;

	FEI_InteractableData PressData;
	PressData.InteractionType = EEI_InteractionType::EIT_Press;
	PressData.DelayBetweenInteraction = 0.f;
	PressData.InteractionKey = ConsumeKey;
	PressComp->SetInteractableData(PressData);
	PressComp->CacheInteractionKey(false);

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	PressComp->OnInteract.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractCallback);

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = PressComp;
	Interactor->TryInteract();
	TestEqual(TEXT("TryInteract executed press interaction once"), Listener->ServerCount, 1);
	++GFrameCounter;
	TestWorld->GetTimerManager().Tick(0.05f);

	// bConsumeInputAfterInteraction blocks re-press before release/next-tick clear
	Interactor->InteractionInput(ConsumeKey, true);
	TestEqual(TEXT("First press triggers interact"), Listener->ServerCount, 2);
	Interactor->InteractionInput(ConsumeKey, true);
	TestEqual(TEXT("Duplicate press while held does not re-trigger"), Listener->ServerCount, 2);
	Interactor->InteractionInput(ConsumeKey, false);
	++GFrameCounter;
	TestWorld->GetTimerManager().Tick(0.05f);

	// 3. MaxMashFrequency rate limit & GlobalMashIncrementScale
	FEI_InteractableData MashData;
	MashData.InteractionType = EEI_InteractionType::EIT_Mash;
	MashData.InteractionDuration = 1.0f;
	MashData.MashIncrement = 0.2f;
	MashData.MaxMashFrequency = 5.0f; // min 0.2s between presses
	MashData.InteractionKey = ConsumeKey;
	PressComp->SetInteractableData(MashData);
	PressComp->CacheInteractionKey(false);
	PressComp->SetCurrentInteractionTime(0.f, Interactor);

	TestWorld->TimeSeconds = 20.0;
	Interactor->InteractionInput(ConsumeKey, true);
	Interactor->InteractionInput(ConsumeKey, false);
	const float AfterFirstMash = PressComp->GetInteractionTime();
	TestTrue(TEXT("First Mash press increases progress to ~0.2"), FMath::IsNearlyEqual(AfterFirstMash, 0.2f, 0.02f));

	TestWorld->TimeSeconds = 20.05; // < 0.2s -> rate limited
	Interactor->InteractionInput(ConsumeKey, true);
	Interactor->InteractionInput(ConsumeKey, false);
	TestTrue(TEXT("Rapid Mash within MaxMashFrequency window ignored"),
		FMath::IsNearlyEqual(PressComp->GetInteractionTime(), AfterFirstMash, 0.001f));

	// Double GlobalMashIncrementScale -> next valid mash adds 0.4 instead of 0.2
	Settings->DefaultConfig.GlobalMashIncrementScale = 2.0f;
	Settings->RefreshActiveConfigCache();
	TestWorld->TimeSeconds = 20.30;
	Interactor->InteractionInput(ConsumeKey, true);
	Interactor->InteractionInput(ConsumeKey, false);
	TestTrue(TEXT("GlobalMashIncrementScale=2.0 adds ~0.4 progress"),
		FMath::IsNearlyEqual(PressComp->GetInteractionTime(), AfterFirstMash + 0.4f, 0.02f));
	Settings->DefaultConfig.GlobalMashIncrementScale = 1.0f;
	Settings->RefreshActiveConfigCache();

	// 4. bEnableGameplayTagFiltering
	const FGameplayTag ReqTag = TAG_EI_Cov_Required.GetTag();
	const FGameplayTag BlockTag = TAG_EI_Cov_Blocked.GetTag();
	if (!TestTrue(TEXT("Cov tags valid"), ReqTag.IsValid() && BlockTag.IsValid())) return false;

	FEI_InteractableData TagData;
	TagData.InteractionType = EEI_InteractionType::EIT_Press;
	TagData.RequiredInteractorTags.AddTag(ReqTag);
	TagData.BlockedInteractorTags.AddTag(BlockTag);
	PressComp->SetInteractableData(TagData);
	TestFalse(TEXT("Tag filtering denies pawn missing required tag"), PressComp->CanInteract(Interactor));

	Settings->DefaultConfig.bEnableGameplayTagFiltering = false;
	Settings->RefreshActiveConfigCache();
	TestTrue(TEXT("bEnableGameplayTagFiltering=false bypasses tag check"), PressComp->CanInteract(Interactor));
	Settings->DefaultConfig.bEnableGameplayTagFiltering = true;
	Settings->RefreshActiveConfigCache();

	// 5. bEnableMultiActionOptions
	const FGameplayTag OptSec = TAG_EI_Cov_OptSecondary.GetTag();
	if (!TestTrue(TEXT("OptSec tag valid"), OptSec.IsValid())) return false;
	FEI_InteractableData OptData;
	OptData.InteractionType = EEI_InteractionType::EIT_Press;
	FEI_InteractionOption SecOpt;
	SecOpt.OptionTag = OptSec;
	SecOpt.InteractionType = EEI_InteractionType::EIT_Hold;
	SecOpt.InteractionDuration = 3.0f;
	OptData.InteractionOptions.Add(SecOpt);
	PressComp->SetInteractableData(OptData);
	PressComp->SetActiveInteractionOptionTag(OptSec);
	TestEqual(TEXT("MultiActionOptions enabled resolves Hold override"), PressComp->GetInteractionType(), EEI_InteractionType::EIT_Hold);

	Settings->DefaultConfig.bEnableMultiActionOptions = false;
	Settings->RefreshActiveConfigCache();
	TestEqual(TEXT("bEnableMultiActionOptions=false falls back to base Press"), PressComp->GetInteractionType(), EEI_InteractionType::EIT_Press);
	Settings->DefaultConfig.bEnableMultiActionOptions = true;
	Settings->RefreshActiveConfigCache();
	PressComp->SetActiveInteractionOptionTag(FGameplayTag());

	// 6. bEnableInteractionPromptUI, PromptFadeDurationScale, bForceShowDebugTraces
	Settings->DefaultConfig.bEnableInteractionPromptUI = false;
	Settings->RefreshActiveConfigCache();
	TestFalse(TEXT("bEnableInteractionPromptUI=false blocks prompt presentation"), Interactor->ShouldPresentInteractionPrompt(PressComp));
	Settings->DefaultConfig.bEnableInteractionPromptUI = true;

	Settings->DefaultConfig.PromptFadeDurationScale = 0.0f;
	Settings->RefreshActiveConfigCache();
	TestEqual(TEXT("PromptFadeDurationScale=0 yields 0 show delay"), Interactor->GetInteractionPromptShowDelay(), 0.f);
	Settings->DefaultConfig.PromptFadeDurationScale = 2.0f;
	Settings->RefreshActiveConfigCache();
	TestTrue(TEXT("PromptFadeDurationScale=2 doubles show delay"),
		FMath::IsNearlyEqual(Interactor->GetInteractionPromptShowDelay(), 0.4f, 0.001f));
	Settings->DefaultConfig.PromptFadeDurationScale = 1.0f;

	Interactor->SetShowDebugTraces(false);
	Settings->DefaultConfig.bForceShowDebugTraces = false;
	Settings->RefreshActiveConfigCache();
	TestEqual(TEXT("DrawDebugType is None when both flags false"), Interactor->GetDrawDebugType(), EDrawDebugTrace::None);
	Settings->DefaultConfig.bForceShowDebugTraces = true;
	Settings->RefreshActiveConfigCache();
	TestEqual(TEXT("bForceShowDebugTraces=true forces ForDuration debug trace"), Interactor->GetDrawDebugType(), EDrawDebugTrace::ForDuration);
	Settings->DefaultConfig.bForceShowDebugTraces = false;
	Settings->RefreshActiveConfigCache();

	// 7. ServerValidationSlackScale & bEnableServerHoldDurationValidation
	RemotePC->Possess(Pawn); // Remote non-local PC -> remote client validation active
	Interactor->DetectionBoxForwardOffset = 100.f;
	Interactor->DetectionBoxHalfExtent = FVector(50.f, 50.f, 50.f); // diag ~86.6 -> base ~186.6
	Interactor->ServerValidationSlack = 200.f;
	PressComp->SetWorldLocation(FVector(300.f, 0.f, 0.f));

	Settings->DefaultConfig.ServerValidationSlackScale = 0.0f;
	Settings->RefreshActiveConfigCache();
	TestFalse(TEXT("ServerValidationSlackScale=0 rejects 300cm target"), Interactor->IsInteractableReachableByServer(PressComp));

	Settings->DefaultConfig.ServerValidationSlackScale = 1.0f;
	Settings->RefreshActiveConfigCache();
	TestTrue(TEXT("ServerValidationSlackScale=1 accepts 300cm target"), Interactor->IsInteractableReachableByServer(PressComp));

	// bEnableServerHoldDurationValidation = false allows immediate hold commit from remote client
	FEI_InteractableData HoldData;
	HoldData.InteractionType = EEI_InteractionType::EIT_Hold;
	HoldData.InteractionDuration = 3.0f;
	HoldData.DelayBetweenInteraction = 0.f;
	PressComp->SetInteractableData(HoldData);
	PressComp->SetWorldLocation(FVector(50.f, 0.f, 0.f));

	UEI_TestValidationReasonListener* ReasonListener = NewObject<UEI_TestValidationReasonListener>(TestWorld);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(ReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	Settings->DefaultConfig.bEnableServerHoldDurationValidation = false;
	Settings->RefreshActiveConfigCache();
	Interactor->Server_InteractTarget_Implementation(PressActor, PressComp, EEI_InteractionTriggerType::EITT_Hold, FGameplayTag());
	TestTrue(TEXT("bEnableServerHoldDurationValidation=false accepts immediate hold"), ReasonListener->bAccepted);
	Settings->DefaultConfig.bEnableServerHoldDurationValidation = true;
	Settings->RefreshActiveConfigCache();

	// 8. bEnableClientPrediction = false suppresses OnPredictedInteract on client proxy
	UEI_TestInteractionListener* PredListener = NewObject<UEI_TestInteractionListener>(TestWorld);
	PressComp->OnPredictedInteract.AddDynamic(PredListener, &UEI_TestInteractionListener::OnInteractCallback);
	FEI_InteractableData SimplePress;
	SimplePress.InteractionType = EEI_InteractionType::EIT_Press;
	PressComp->SetInteractableData(SimplePress);
	Pawn->SetRole(ROLE_AutonomousProxy);
	PressActor->SetRole(ROLE_SimulatedProxy);
	Settings->DefaultConfig.bEnableClientPrediction = false;
	Settings->RefreshActiveConfigCache();
	Interactor->Local_Interact(PressComp, EEI_InteractionTriggerType::EITT_Press, FGameplayTag());
	TestEqual(TEXT("bEnableClientPrediction=false suppresses PredictInteract"), PredListener->LocalCount, 0);
	Settings->DefaultConfig.bEnableClientPrediction = true;
	Settings->RefreshActiveConfigCache();
	Pawn->SetRole(ROLE_Authority);
	PressActor->SetRole(ROLE_Authority);

	// 9. bEnableAutoBridgeForPureInterfaceActors = false prevents AutoBridge creation
	AEI_TestInterfaceActor* PureActor = TestWorld->SpawnActor<AEI_TestInterfaceActor>();
	if (!TestNotNull(TEXT("PureActor"), PureActor)) return false;
	UBoxComponent* PureBox = NewObject<UBoxComponent>(PureActor);
	PureBox->InitBoxExtent(FVector(40.f));
	PureBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	PureBox->SetCollisionResponseToAllChannels(ECR_Block);
	PureActor->SetRootComponent(PureBox);
	PureBox->RegisterComponent();
	PureActor->SetActorLocation(FVector(80.f, 0.f, 0.f));

	Settings->DefaultConfig.bEnableAutoBridgeForPureInterfaceActors = false;
	Settings->RefreshActiveConfigCache();
	TestNull(TEXT("bEnableAutoBridgeForPureInterfaceActors=false returns nullptr for pure interface actor"),
		Interactor->SelectHoveringInteractable());

	Settings->DefaultConfig.bEnableAutoBridgeForPureInterfaceActors = true;
	Settings->RefreshActiveConfigCache();
	UEI_InteractableComponent* BridgedComp = Interactor->SelectHoveringInteractable();
	TestNotNull(TEXT("bEnableAutoBridgeForPureInterfaceActors=true creates AutoBridge"), BridgedComp);
	if (BridgedComp) TestTrue(TEXT("Created component is AutoBridge"), BridgedComp->IsAutoBridgeComponent());

	// 10. bEnableLineOfSightCheck = false bypasses blocking wall in PerformLineOfSightTrace
	AActor* WallActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("WallActor"), WallActor)) return false;
	UBoxComponent* WallBox = NewObject<UBoxComponent>(WallActor);
	WallBox->InitBoxExtent(FVector(10.f, 200.f, 200.f));
	WallBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	WallBox->SetCollisionResponseToAllChannels(ECR_Block);
	WallActor->SetRootComponent(WallBox);
	WallBox->RegisterComponent();
	WallActor->SetActorLocation(FVector(40.f, 0.f, 0.f));

	Interactor->bCheckLineOfSight = true;
	Settings->DefaultConfig.bEnableLineOfSightCheck = true;
	Settings->RefreshActiveConfigCache();
	TestFalse(TEXT("Line of sight blocked by wall when bEnableLineOfSightCheck=true"),
		Interactor->PerformLineOfSightTrace(PureActor, BridgedComp));

	Settings->DefaultConfig.bEnableLineOfSightCheck = false;
	Settings->RefreshActiveConfigCache();
	TestTrue(TEXT("Line of sight bypassed when bEnableLineOfSightCheck=false"),
		Interactor->PerformLineOfSightTrace(PureActor, BridgedComp));

	// 11. DetectionRangeScale shrinks detection reach below target distance
	WallActor->Destroy();
	PureActor->SetActorLocation(FVector(120.f, 0.f, 0.f));
	Settings->DefaultConfig.DetectionRangeScale = 0.2f;
	Settings->RefreshActiveConfigCache();
	TestNull(TEXT("DetectionRangeScale=0.2 excludes target at 120cm"), Interactor->SelectHoveringInteractable());

	Settings->DefaultConfig.DetectionRangeScale = 1.5f;
	Settings->RefreshActiveConfigCache();
	TestNotNull(TEXT("DetectionRangeScale=1.5 detects target at 120cm"), Interactor->SelectHoveringInteractable());

	return true;
}

#if WITH_EDITOR
// =============================================================================
// Coverage 7: ExampleInteractionEditor Module, AssetDefinition & Factory Registration (TEST-P2-05)
// Uses reflection via CoreUObject so Runtime test module needs zero Editor module header dependencies.
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Coverage_EditorModuleAndAssetRegistrationTest,
	"ExampleInteraction.Coverage.EditorModuleAndAssetRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Coverage_EditorModuleAndAssetRegistrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	IModuleInterface* EditorModule = FModuleManager::Get().LoadModule(TEXT("ExampleInteractionEditor"));
	if (!TestNotNull(TEXT("ExampleInteractionEditor module loaded"), EditorModule)) return false;

	UClass* AssetDefClass = FindObject<UClass>(nullptr, TEXT("/Script/ExampleInteractionEditor.AssetDefinition_EI_InteractionKey"));
	if (TestNotNull(TEXT("UAssetDefinition_EI_InteractionKey class registered"), AssetDefClass))
	{
		TestNotNull(TEXT("UAssetDefinition_EI_InteractionKey CDO valid"), AssetDefClass->GetDefaultObject());
	}

	UClass* FactoryClass = FindObject<UClass>(nullptr, TEXT("/Script/ExampleInteractionEditor.EI_InteractionKeyFactory"));
	if (!TestNotNull(TEXT("UEI_InteractionKeyFactory class registered"), FactoryClass)) return false;

	UObject* FactoryCDO = FactoryClass->GetDefaultObject();
	if (!TestNotNull(TEXT("UEI_InteractionKeyFactory CDO valid"), FactoryCDO)) return false;

	if (const FClassProperty* SupportedClassProp = CastField<FClassProperty>(FactoryClass->FindPropertyByName(TEXT("SupportedClass"))))
	{
		UObject* SupportedObj = SupportedClassProp->GetObjectPropertyValue_InContainer(FactoryCDO);
		TestEqual(TEXT("Factory SupportedClass is UEI_InteractionKey"),
			SupportedObj, static_cast<UObject*>(UEI_InteractionKey::StaticClass()));
	}
	else if (const FObjectPropertyBase* SupportedObjProp = CastField<FObjectPropertyBase>(FactoryClass->FindPropertyByName(TEXT("SupportedClass"))))
	{
		UObject* SupportedObj = SupportedObjProp->GetObjectPropertyValue_InContainer(FactoryCDO);
		TestEqual(TEXT("Factory SupportedClass is UEI_InteractionKey"),
			SupportedObj, static_cast<UObject*>(UEI_InteractionKey::StaticClass()));
	}
	else
	{
		AddError(TEXT("SupportedClass property missing on UEI_InteractionKeyFactory"));
	}

	if (const FBoolProperty* CreateNewProp = CastField<FBoolProperty>(FactoryClass->FindPropertyByName(TEXT("bCreateNew"))))
	{
		TestTrue(TEXT("Factory bCreateNew is true"), CreateNewProp->GetPropertyValue_InContainer(FactoryCDO));
	}
	if (const FBoolProperty* EditAfterNewProp = CastField<FBoolProperty>(FactoryClass->FindPropertyByName(TEXT("bEditAfterNew"))))
	{
		TestTrue(TEXT("Factory bEditAfterNew is true"), EditAfterNewProp->GetPropertyValue_InContainer(FactoryCDO));
	}
	if (const FBoolProperty* EditorImportProp = CastField<FBoolProperty>(FactoryClass->FindPropertyByName(TEXT("bEditorImport"))))
	{
		TestFalse(TEXT("Factory bEditorImport is false"), EditorImportProp->GetPropertyValue_InContainer(FactoryCDO));
	}

	return true;
}
#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
