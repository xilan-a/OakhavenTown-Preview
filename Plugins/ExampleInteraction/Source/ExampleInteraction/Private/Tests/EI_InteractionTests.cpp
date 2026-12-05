// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Types/EI_InteractableData.h"
#include "Ports/EI_InteractableInterface.h"
#include "Data/EI_InteractionKey.h"
#include "EnhancedInputComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Tests/EI_InteractionTestHelper.h"
#include "Tests/EI_TestInteractionObjects.h"
#include "Components/BoxComponent.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Animation/EI_AnimNotifyState_QTEWindow.h"
#include "UI/EI_PromptUserWidget.h"
#include "Components/SkeletalMeshComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Ports/EI_InteractionIndicatorInterface.h"
#include "Subsystems/EI_InteractionWorldSubsystem.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Test_Required, "Interaction.Test.Required");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Test_Blocked, "Interaction.Test.Blocked");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Test_ActionPrimary, "Interaction.Action.TestPrimary");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Test_ActionSecondary, "Interaction.Action.TestSecondary");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Test_ActionForged, "Interaction.Action.TestForged");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactable_BasePropertyTest,
	"ExampleInteraction.Component.InteractableBaseProperty",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactable_BasePropertyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld)
	{
		return false;
	}

	AActor* DummyActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("DummyActor spawn"), DummyActor);
	if (!DummyActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(DummyActor);
	TestNotNull(TEXT("InteractableComponent creation"), Component);
	if (!Component)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	Component->RegisterComponent();

	// 1) 初始激活状态
	TestTrue(TEXT("Initial active state should be true"), Component->IsInteractionActive());

	// 2) 改变激活状态
	Component->SetInteractionActiveAuthority(false);
	TestFalse(TEXT("Active state after setting inactive"), Component->IsInteractionActive());

	// 3) 设置文本
	Component->SetDisplayText(TEXT("Test Display Text"));
	TestTrue(TEXT("DisplayText match"), Component->GetInteractableData().DisplayText.ToString().Equals(TEXT("Test Display Text")));

	Component->SetTooltipText(TEXT("Test Tooltip Text"));
	TestTrue(TEXT("TooltipText match"), Component->GetInteractableData().TooltipText.ToString().Equals(TEXT("Test Tooltip Text")));

	// 4) 持续时间设置
	Component->SetInteractionDuration(3.5f);
	TestEqual(TEXT("Duration match"), Component->GetInteractableData().InteractionDuration, 3.5f);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactable_SharedPromptAnchorTest,
	"ExampleInteraction.Component.InteractableSharedPromptAnchor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactable_SharedPromptAnchorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld))
	{
		return false;
	}

	AActor* DummyActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DummyActor spawn"), DummyActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(DummyActor);
	if (!TestNotNull(TEXT("InteractableComponent creation"), Component))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	Component->SetWidgetClass(UEI_TestPromptWidget::StaticClass());
	DummyActor->AddInstanceComponent(Component);
	Component->RegisterComponent();

	TestTrue(TEXT("Interactable component supports on-demand Tick for animation scrubbing"),
		Component->PrimaryComponentTick.bCanEverTick);
	TestFalse(TEXT("Interactable component must not start with Tick enabled"),
		Component->PrimaryComponentTick.bStartWithTickEnabled);
	TestFalse(TEXT("Interactable component Tick must remain disabled while idle"), Component->IsComponentTickEnabled());
	TestEqual(TEXT("Configured prompt class is retained for the shared presenter"),
		Component->GetInteractionPromptWidgetClass().Get(), UEI_TestPromptWidget::StaticClass());
	// 3A 工业级优化：移除了对 WidgetClass 破坏性清空副作用，组件稳定保留配置类
	TestEqual(TEXT("Anchor WidgetClass is retained for component stability"),
		Component->GetWidgetClass().Get(), UEI_TestPromptWidget::StaticClass());

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactor_PromptDefaultsAndFadeTest,
	"ExampleInteraction.Component.InteractorPromptDefaultsAndFade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactor_PromptDefaultsAndFadeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UEI_InteractorComponent* Component = NewObject<UEI_InteractorComponent>();
	if (!TestNotNull(TEXT("InteractorComponent creation"), Component))
	{
		return false;
	}

	TestEqual(TEXT("Prompt show delay defaults to 0.2 seconds"),
		Component->GetInteractionPromptShowDelay(), 0.2f);
	TestEqual(TEXT("Fade-in begins at transparent"),
		Component->EvaluateInteractionPromptFade(0.f, 1.f, 0.f, 0.2f), 0.f);
	TestEqual(TEXT("Fade-in reaches midpoint"),
		Component->EvaluateInteractionPromptFade(0.f, 1.f, 0.1f, 0.2f), 0.5f);
	TestEqual(TEXT("Fade-in reaches opaque endpoint"),
		Component->EvaluateInteractionPromptFade(0.f, 1.f, 0.2f, 0.2f), 1.f);
	TestEqual(TEXT("Fade-out reaches midpoint"),
		Component->EvaluateInteractionPromptFade(1.f, 0.f, 0.075f, 0.15f), 0.5f);
	TestEqual(TEXT("Zero-duration fade resolves immediately"),
		Component->EvaluateInteractionPromptFade(0.25f, 1.f, 0.f, 0.f), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactor_PromptCancellationTest,
	"ExampleInteraction.Component.InteractorPromptCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactor_PromptCancellationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld))
	{
		return false;
	}

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	AActor* InteractableActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn) ||
		!TestNotNull(TEXT("InteractableActor spawn"), InteractableActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(InteractableActor);
	if (!TestNotNull(TEXT("InteractorComponent creation"), Interactor) ||
		!TestNotNull(TEXT("InteractableComponent creation"), Interactable))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactable->SetWidgetClass(UEI_TestPromptWidget::StaticClass());
	InteractableActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractionTestHelper::bDetectionActive(Interactor) = true;
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	Interactor->RequestInteractionPrompt(Interactable);
	TestEqual(TEXT("Eligible hover becomes the pending prompt target"),
		FEI_InteractionTestHelper::PendingInteractionPromptTarget(Interactor).Get(), Interactable);
	TestTrue(TEXT("Show-delay timer is active"),
		TestWorld->GetTimerManager().IsTimerActive(FEI_InteractionTestHelper::InteractionPromptShowDelayTimerHandle(Interactor)));

	Interactor->HideInteractionPrompt();
	TestFalse(TEXT("Hiding cancels the pending target"),
		FEI_InteractionTestHelper::PendingInteractionPromptTarget(Interactor).IsValid());
	TestFalse(TEXT("Hiding clears the show-delay timer"),
		TestWorld->GetTimerManager().IsTimerActive(FEI_InteractionTestHelper::InteractionPromptShowDelayTimerHandle(Interactor)));

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactor_LocalPromptPresenterTest,
	"ExampleInteraction.Component.InteractorLocalPromptPresenter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactor_LocalPromptPresenterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld))
	{
		return false;
	}

	APlayerController* LocalController = TestWorld->SpawnActor<APlayerController>();
	APawn* LocalPawn = TestWorld->SpawnActor<APawn>();
	APawn* NonControlledPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("LocalController spawn"), LocalController) ||
		!TestNotNull(TEXT("LocalPawn spawn"), LocalPawn) ||
		!TestNotNull(TEXT("NonControlledPawn spawn"), NonControlledPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("MockLocalPlayer creation"), LocalPlayer))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	LocalController->SetPlayer(LocalPlayer);
	LocalController->Possess(LocalPawn);
	TestTrue(TEXT("Possessed pawn is locally controlled in the game test world"), LocalPawn->IsLocallyControlled());

	UEI_InteractorComponent* LocalInteractor = NewObject<UEI_InteractorComponent>(LocalPawn);
	UEI_InteractorComponent* NonLocalInteractor = NewObject<UEI_InteractorComponent>(NonControlledPawn);
	LocalPawn->AddInstanceComponent(LocalInteractor);
	NonControlledPawn->AddInstanceComponent(NonLocalInteractor);
	LocalInteractor->RegisterComponent();
	NonLocalInteractor->RegisterComponent();

	LocalInteractor->SetDetectionActive(false);
	UWidgetComponent* FirstPresenter = LocalInteractor->GetInteractionPromptWidgetComponent();
	TestNotNull(TEXT("Locally controlled Interactor creates one presenter"), FirstPresenter);
	LocalInteractor->SetDetectionActive(true);
	TestEqual(TEXT("Repeated activation reuses the same presenter"),
		LocalInteractor->GetInteractionPromptWidgetComponent(), FirstPresenter);

	NonLocalInteractor->SetDetectionActive(true);
	TestNull(TEXT("Non-controlled Interactor does not create a presenter"),
		NonLocalInteractor->GetInteractionPromptWidgetComponent());

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactable_CooldownTest,
	"ExampleInteraction.Component.InteractableCooldown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactable_CooldownTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld)
	{
		return false;
	}

	AActor* DummyActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("DummyActor spawn"), DummyActor);
	if (!DummyActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(DummyActor);
	TestNotNull(TEXT("InteractableComponent creation"), Component);
	if (!Component)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	Component->RegisterComponent();

	// 1) 初始时，没有冷却记录，可以交互
	TestTrue(TEXT("CanInteract initially should be true"), Component->CanInteract(nullptr));

	// 2) 提交交互，开始冷却
	Component->SetInteractionDuration(1.0f);
	Component->ResetInteractionCooldown();
	TestTrue(TEXT("CanInteract before commit"), Component->CanInteract(nullptr));

	Component->CommitInteraction(nullptr);

	// 3) 立即查询 CanInteract，因为在冷却内，应当返回 false
	TestFalse(TEXT("CanInteract immediately after commit should be false"), Component->CanInteract(nullptr));

	// 4) 重置冷却，应当重新允许交互
	Component->ResetInteractionCooldown();
	TestTrue(TEXT("CanInteract after ResetInteractionCooldown should be true"), Component->CanInteract(nullptr));

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactable_OverlapAndHoverTest,
	"ExampleInteraction.Component.OverlapAndHover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactable_OverlapAndHoverTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld)
	{
		return false;
	}

	// 必须是 APawn 实例，因为组件内有 Cast<APawn>
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn);
	if (!InteractorPawn)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(InteractorPawn);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	if (!InteractorComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractorComp->RegisterComponent();

	AActor* InteractableActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("InteractableActor spawn"), InteractableActor);
	if (!InteractableActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* InteractableComp = NewObject<UEI_InteractableComponent>(InteractableActor);
	TestNotNull(TEXT("InteractableComponent creation"), InteractableComp);
	if (!InteractableComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractableComp->RegisterComponent();

	// 1) 初始时 overlap 和 hover 状态均为 false
	TestFalse(TEXT("Initial bIsBeingOverlapped"), InteractableComp->GetIsBeingOverlapped());
	TestFalse(TEXT("Initial bIsBeingHovered"), InteractableComp->GetIsBeingHovered());

	// 2) 模拟 Overlap 开始
	InteractableComp->UpdateOverlap(true, InteractorComp);
	TestTrue(TEXT("bIsBeingOverlapped should be true"), InteractableComp->GetIsBeingOverlapped());

	// 3) 模拟 Overlap 结束
	InteractableComp->UpdateOverlap(false, InteractorComp);
	TestFalse(TEXT("bIsBeingOverlapped should be false"), InteractableComp->GetIsBeingOverlapped());

	// 4) 模拟 Hover 开始
	InteractableComp->UpdateHover(true, InteractorComp);
	TestTrue(TEXT("bIsBeingHovered should be true"), InteractableComp->GetIsBeingHovered());

	// 5) 模拟 Hover 结束
	InteractableComp->UpdateHover(false, InteractorComp);
	TestFalse(TEXT("bIsBeingHovered should be false"), InteractableComp->GetIsBeingHovered());

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactor_DetectionModeTest,
	"ExampleInteraction.Component.InteractorDetectionMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactor_DetectionModeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld)
	{
		return false;
	}

	APawn* DummyPawn = TestWorld->SpawnActor<APawn>();
	TestNotNull(TEXT("DummyPawn spawn"), DummyPawn);
	if (!DummyPawn)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(DummyPawn);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	if (!InteractorComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractorComp->RegisterComponent();

	// 1) 初始检测模式验证
	TestTrue(TEXT("Initial detection mode should be CharacterProximity"), InteractorComp->GetDetectionMode() == EEI_DetectionMode::DM_CharacterProximity);

	// 2) 切换检测模式
	InteractorComp->SetDetectionMode(EEI_DetectionMode::DM_CameraProximity);
	TestTrue(TEXT("Detection mode after switch"), InteractorComp->GetDetectionMode() == EEI_DetectionMode::DM_CameraProximity);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_PressTest,
	"ExampleInteraction.Network.Press",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_PressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn);
	if (!InteractorPawn)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(InteractorPawn);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	if (!InteractorComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractorComp->RegisterComponent();

	AActor* InteractableActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("InteractableActor spawn"), InteractableActor);
	if (!InteractableActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* InteractableComp = NewObject<UEI_InteractableComponent>(InteractableActor);
	TestNotNull(TEXT("InteractableComponent creation"), InteractableComp);
	if (!InteractableComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractableComp->RegisterComponent();

	// 显式指定交互模式为 Press，因数据默认初始化是 Hold
	InteractableComp->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;

	// 设置 Hover 目标
	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = InteractableComp;

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	InteractableComp->OnInteract.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractCallback);
	InteractableComp->OnPredictedInteract.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractCallback);

	// 本地 Authority + 模拟 Press
	InteractorComp->InteractionInput(nullptr, true);

	TestEqual(TEXT("Local interact count should be 1"), Listener->LocalCount, 1);
	TestEqual(TEXT("Server interact count should be 1"), Listener->ServerCount, 1);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_HoldTest,
	"ExampleInteraction.Network.Hold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_HoldTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn);
	if (!InteractorPawn)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(InteractorPawn);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	if (!InteractorComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractorComp->RegisterComponent();

	AActor* InteractableActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("InteractableActor spawn"), InteractableActor);
	if (!InteractableActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* InteractableComp = NewObject<UEI_InteractableComponent>(InteractableActor);
	TestNotNull(TEXT("InteractableComponent creation"), InteractableComp);
	if (!InteractableComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractableComp->RegisterComponent();

	// 配置为 Hold 模式，空 Key 代表走默认 Key
	InteractableComp->InteractableData.InteractionType = EEI_InteractionType::EIT_Hold;
	InteractableComp->InteractableData.InteractionDuration = 1.0f;
	InteractableComp->InteractableData.InteractionKey = nullptr;

	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = InteractableComp;

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	InteractableComp->OnInteract.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractCallback);

	// 输入按下（未指定 Key 自动采用 DefaultKey，匹配空/默认 Key）
	InteractorComp->InteractionInput(nullptr, true);

	// 模拟进度更新：Hold 0.5s，不应该触发交互
	InteractorComp->UpdateInteraction(0.5f);
	TestEqual(TEXT("InteractionTime should accumulate"), InteractableComp->GetInteractionTime(), 0.5f);
	TestEqual(TEXT("ServerInteractCount should remain 0"), Listener->ServerCount, 0);

	// 模拟进度更新：再 Hold 0.6s，累计 1.1s，应该触发 Hold 交互
	InteractorComp->UpdateInteraction(0.6f);
	TestEqual(TEXT("ServerInteractCount should be 1"), Listener->ServerCount, 1);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_ResetInputStateStopsHoldTest,
	"ExampleInteraction.Network.ResetInputStateStopsHold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_ResetInputStateStopsHoldTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	AActor* InteractableActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn);
	TestNotNull(TEXT("InteractableActor spawn"), InteractableActor);
	if (!InteractorPawn || !InteractableActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(InteractorPawn);
	UEI_InteractableComponent* InteractableComp = NewObject<UEI_InteractableComponent>(InteractableActor);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	TestNotNull(TEXT("InteractableComponent creation"), InteractableComp);
	if (!InteractorComp || !InteractableComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractorComp->RegisterComponent();
	InteractableComp->RegisterComponent();

	InteractableComp->SetInteractionType(EEI_InteractionType::EIT_Hold);
	InteractableComp->SetInteractionDuration(1.0f);
	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = InteractableComp;

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	InteractableComp->OnInteract.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractCallback);

	InteractorComp->InteractionInput(nullptr, true);
	InteractorComp->UpdateInteraction(0.4f);
	TestEqual(TEXT("Hold progress should start before reset"), InteractableComp->GetInteractionTime(), 0.4f);

	InteractorComp->ResetInteractionInputState();
	TestEqual(TEXT("Reset clears hold progress"), InteractableComp->GetInteractionTime(), 0.0f);

	InteractorComp->UpdateInteraction(2.0f);
	TestEqual(TEXT("Cleared held key should not trigger hold later"), Listener->ServerCount, 0);
	TestEqual(TEXT("Hold progress stays cleared without active key"), InteractableComp->GetInteractionTime(), 0.0f);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_UpdateInteractionSurvivesInputResetCallbackTest,
	"ExampleInteraction.Network.UpdateInteractionSurvivesInputResetCallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_UpdateInteractionSurvivesInputResetCallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	AActor* InteractableActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn);
	TestNotNull(TEXT("InteractableActor spawn"), InteractableActor);
	if (!InteractorPawn || !InteractableActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(InteractorPawn);
	UEI_InteractableComponent* InteractableComp = NewObject<UEI_InteractableComponent>(InteractableActor);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	TestNotNull(TEXT("InteractableComponent creation"), InteractableComp);
	if (!InteractorComp || !InteractableComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	InteractorComp->RegisterComponent();
	InteractableComp->RegisterComponent();

	InteractableComp->SetInteractionType(EEI_InteractionType::EIT_Hold);
	InteractableComp->SetInteractionDuration(1.0f);
	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = InteractableComp;

	UEI_TestResetInputOnInteractListener* ResetListener =
		NewObject<UEI_TestResetInputOnInteractListener>(TestWorld);
	InteractableComp->OnInteract.AddDynamic(
		ResetListener,
		&UEI_TestResetInputOnInteractListener::OnInteractCallback);

	InteractorComp->InteractionInput(nullptr, true);
	InteractorComp->UpdateInteraction(1.1f);

	TestEqual(TEXT("Hold interaction should still fire once"), ResetListener->ServerCount, 1);
	TestTrue(TEXT("Interaction callback should clear active keys"), FEI_InteractionTestHelper::ActiveKeys(InteractorComp).IsEmpty());
	TestTrue(TEXT("Interaction callback should clear triggered keys"), FEI_InteractionTestHelper::TriggeredKeys(InteractorComp).IsEmpty());
	TestEqual(TEXT("Interaction callback should clear hold progress"), InteractableComp->GetInteractionTime(), 0.0f);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_PressAndHoldTest,
	"ExampleInteraction.Network.PressAndHold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_PressAndHoldTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn);
	if (!InteractorPawn)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(InteractorPawn);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	if (!InteractorComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractorComp->RegisterComponent();

	AActor* InteractableActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("InteractableActor spawn"), InteractableActor);
	if (!InteractableActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* InteractableComp = NewObject<UEI_InteractableComponent>(InteractableActor);
	TestNotNull(TEXT("InteractableComponent creation"), InteractableComp);
	if (!InteractableComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractableComp->RegisterComponent();

	InteractableComp->InteractableData.InteractionType = EEI_InteractionType::EIT_PressAndHold;
	InteractableComp->InteractableData.InteractionDuration = 2.0f;
	InteractableComp->InteractableData.PressInteractionThreshold = 0.2f;
	InteractableComp->InteractableData.InteractionKey = nullptr;
	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = InteractableComp;

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	InteractableComp->OnInteractWithTrigger.AddDynamic(
		Listener,
		&UEI_TestInteractionListener::OnInteractWithTriggerCallback);

	InteractorComp->InteractionInput(nullptr, true);
	InteractorComp->UpdateInteraction(0.1f);
	InteractorComp->InteractionInput(nullptr, false);
	TestEqual(TEXT("Short release should trigger one server press"), Listener->ServerPressCount, 1);
	TestEqual(TEXT("Short release should not trigger server hold"), Listener->ServerHoldCount, 0);

	InteractableComp->ResetInteractionCooldown();
	InteractorComp->InteractionInput(nullptr, true);
	InteractorComp->UpdateInteraction(0.3f);
	InteractorComp->InteractionInput(nullptr, false);
	TestEqual(TEXT("Mid release should not add server press"), Listener->ServerPressCount, 1);
	TestEqual(TEXT("Mid release should not add server hold"), Listener->ServerHoldCount, 0);

	InteractableComp->ResetInteractionCooldown();
	InteractorComp->InteractionInput(nullptr, true);
	InteractorComp->UpdateInteraction(2.1f);
	TestEqual(TEXT("Completed hold should trigger one server hold"), Listener->ServerHoldCount, 1);
	TestEqual(TEXT("Completed hold should not add server press"), Listener->ServerPressCount, 1);
	InteractorComp->InteractionInput(nullptr, false);
	TestEqual(TEXT("Releasing after hold should not fall back to press"), Listener->ServerPressCount, 1);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_CooldownTest,
	"ExampleInteraction.Network.Cooldown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_CooldownTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn);
	if (!InteractorPawn)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(InteractorPawn);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	if (!InteractorComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractorComp->RegisterComponent();

	AActor* InteractableActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("InteractableActor spawn"), InteractableActor);
	if (!InteractableActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* InteractableComp = NewObject<UEI_InteractableComponent>(InteractableActor);
	TestNotNull(TEXT("InteractableComponent creation"), InteractableComp);
	if (!InteractableComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractableComp->RegisterComponent();

	// 显式指定交互模式为 Press，因数据默认初始化是 Hold
	InteractableComp->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;

	// 设置冷却间隔时间为 2 秒
	InteractableComp->InteractableData.DelayBetweenInteraction = 2.0f;
	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = InteractableComp;

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	InteractableComp->OnInteract.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractCallback);

	// 第一次 Press 交互，应该成功
	InteractorComp->InteractionInput(nullptr, true);
	// 释放按键清空触发键状态
	InteractorComp->InteractionInput(nullptr, false);

	// 在 2s 冷却期内再次触发 Press 交互，应该被冷却机制过滤
	InteractorComp->InteractionInput(nullptr, true);

	TestEqual(TEXT("Server interact count under cooldown filter should be 1"), Listener->ServerCount, 1);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_AutoPressChainWhileHeldTest,
	"ExampleInteraction.Network.AutoPressChainWhileHeld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_AutoPressChainWhileHeldTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn);
	if (!InteractorPawn)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(InteractorPawn);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	if (!InteractorComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractorComp->RegisterComponent();

	UEI_InteractionKey* InteractionKey = NewObject<UEI_InteractionKey>(TestWorld);
	TestNotNull(TEXT("Interaction key creation"), InteractionKey);
	if (!InteractionKey)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractionKey->bAutoInteractNewTargetsWhileHeld = true;
	InteractionKey->bConsumeInputAfterInteraction = true;

	AActor* FirstInteractableActor = TestWorld->SpawnActor<AActor>();
	AActor* SecondInteractableActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("First interactable actor spawn"), FirstInteractableActor);
	TestNotNull(TEXT("Second interactable actor spawn"), SecondInteractableActor);
	if (!FirstInteractableActor || !SecondInteractableActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* FirstInteractable = NewObject<UEI_InteractableComponent>(FirstInteractableActor);
	UEI_InteractableComponent* SecondInteractable = NewObject<UEI_InteractableComponent>(SecondInteractableActor);
	TestNotNull(TEXT("First interactable creation"), FirstInteractable);
	TestNotNull(TEXT("Second interactable creation"), SecondInteractable);
	if (!FirstInteractable || !SecondInteractable)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	FirstInteractable->RegisterComponent();
	SecondInteractable->RegisterComponent();

	FirstInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	FirstInteractable->InteractableData.InteractionKey = InteractionKey;
	SecondInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	SecondInteractable->InteractableData.InteractionKey = InteractionKey;

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	FirstInteractable->OnInteractWithTrigger.AddDynamic(
		Listener,
		&UEI_TestInteractionListener::OnInteractWithTriggerCallback);
	SecondInteractable->OnInteractWithTrigger.AddDynamic(
		Listener,
		&UEI_TestInteractionListener::OnInteractWithTriggerCallback);

	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = FirstInteractable;
	InteractorComp->InteractionInput(InteractionKey, true);
	TestEqual(TEXT("Holding should press the first target immediately"), Listener->ServerPressCount, 1);

	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = SecondInteractable;
	InteractorComp->HandleHoveringInteractableChanged(FirstInteractable);
	TestEqual(TEXT("While still holding, switching hover should press the next target automatically"), Listener->ServerPressCount, 2);
	TestEqual(TEXT("Auto press chaining should not use hold triggers"), Listener->ServerHoldCount, 0);

	InteractorComp->InteractionInput(InteractionKey, false);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_AutoMixedChainWhileHeldTest,
	"ExampleInteraction.Network.AutoMixedChainWhileHeld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_AutoMixedChainWhileHeldTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn);
	if (!InteractorPawn)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(InteractorPawn);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	if (!InteractorComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractorComp->RegisterComponent();

	UEI_InteractionKey* InteractionKey = NewObject<UEI_InteractionKey>(TestWorld);
	TestNotNull(TEXT("Interaction key creation"), InteractionKey);
	if (!InteractionKey)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractionKey->bAutoInteractNewTargetsWhileHeld = true;
	InteractionKey->bConsumeInputAfterInteraction = true;

	AActor* PressActor = TestWorld->SpawnActor<AActor>();
	AActor* HoldActor = TestWorld->SpawnActor<AActor>();
	AActor* PressAndHoldActor = TestWorld->SpawnActor<AActor>();
	AActor* FinalPressActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("Press actor spawn"), PressActor);
	TestNotNull(TEXT("Hold actor spawn"), HoldActor);
	TestNotNull(TEXT("PressAndHold actor spawn"), PressAndHoldActor);
	TestNotNull(TEXT("Final press actor spawn"), FinalPressActor);
	if (!PressActor || !HoldActor || !PressAndHoldActor || !FinalPressActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* PressInteractable = NewObject<UEI_InteractableComponent>(PressActor);
	UEI_InteractableComponent* HoldInteractable = NewObject<UEI_InteractableComponent>(HoldActor);
	UEI_InteractableComponent* PressAndHoldInteractable = NewObject<UEI_InteractableComponent>(PressAndHoldActor);
	UEI_InteractableComponent* FinalPressInteractable = NewObject<UEI_InteractableComponent>(FinalPressActor);
	TestNotNull(TEXT("Press interactable creation"), PressInteractable);
	TestNotNull(TEXT("Hold interactable creation"), HoldInteractable);
	TestNotNull(TEXT("PressAndHold interactable creation"), PressAndHoldInteractable);
	TestNotNull(TEXT("Final press interactable creation"), FinalPressInteractable);
	if (!PressInteractable || !HoldInteractable || !PressAndHoldInteractable || !FinalPressInteractable)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PressInteractable->RegisterComponent();
	HoldInteractable->RegisterComponent();
	PressAndHoldInteractable->RegisterComponent();
	FinalPressInteractable->RegisterComponent();

	PressInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	PressInteractable->InteractableData.InteractionKey = InteractionKey;

	HoldInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Hold;
	HoldInteractable->InteractableData.InteractionDuration = 1.0f;
	HoldInteractable->InteractableData.InteractionKey = InteractionKey;

	PressAndHoldInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_PressAndHold;
	PressAndHoldInteractable->InteractableData.InteractionDuration = 1.0f;
	PressAndHoldInteractable->InteractableData.PressInteractionThreshold = 0.2f;
	PressAndHoldInteractable->InteractableData.InteractionKey = InteractionKey;

	FinalPressInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	FinalPressInteractable->InteractableData.InteractionKey = InteractionKey;

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	PressInteractable->OnInteractWithTrigger.AddDynamic(
		Listener,
		&UEI_TestInteractionListener::OnInteractWithTriggerCallback);
	HoldInteractable->OnInteractWithTrigger.AddDynamic(
		Listener,
		&UEI_TestInteractionListener::OnInteractWithTriggerCallback);
	PressAndHoldInteractable->OnInteractWithTrigger.AddDynamic(
		Listener,
		&UEI_TestInteractionListener::OnInteractWithTriggerCallback);
	FinalPressInteractable->OnInteractWithTrigger.AddDynamic(
		Listener,
		&UEI_TestInteractionListener::OnInteractWithTriggerCallback);

	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = PressInteractable;
	InteractorComp->InteractionInput(InteractionKey, true);
	TestEqual(TEXT("The chain should start with an immediate press"), Listener->ServerPressCount, 1);

	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = HoldInteractable;
	InteractorComp->HandleHoveringInteractableChanged(PressInteractable);
	TestEqual(TEXT("Switching to a hold target should not trigger a press"), Listener->ServerPressCount, 1);
	TestEqual(TEXT("Hold target should wait for hold completion"), Listener->ServerHoldCount, 0);

	InteractorComp->UpdateInteraction(1.1f);
	TestEqual(TEXT("Hold target should complete from the same held key"), Listener->ServerHoldCount, 1);

	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = PressAndHoldInteractable;
	InteractorComp->HandleHoveringInteractableChanged(HoldInteractable);
	TestEqual(TEXT("PressAndHold targets should not auto-fire a press when chaining"), Listener->ServerPressCount, 1);
	TestEqual(TEXT("PressAndHold targets should still have only one completed hold so far"), Listener->ServerHoldCount, 1);

	InteractorComp->UpdateInteraction(1.1f);
	TestEqual(TEXT("PressAndHold targets should complete as hold while the key stays held"), Listener->ServerHoldCount, 2);

	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = FinalPressInteractable;
	InteractorComp->HandleHoveringInteractableChanged(PressAndHoldInteractable);
	TestEqual(TEXT("After completing hold targets, the chain should continue to later press targets"), Listener->ServerPressCount, 2);

	InteractorComp->InteractionInput(InteractionKey, false);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_ValidationFailTest,
	"ExampleInteraction.Network.ValidationFail",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_ValidationFailTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld creation"), TestWorld);
	if (!TestWorld) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn);
	if (!InteractorPawn)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* InteractorComp = NewObject<UEI_InteractorComponent>(InteractorPawn);
	TestNotNull(TEXT("InteractorComponent creation"), InteractorComp);
	if (!InteractorComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractorComp->RegisterComponent();

	AActor* InteractableActor = TestWorld->SpawnActor<AActor>();
	TestNotNull(TEXT("InteractableActor spawn"), InteractableActor);
	if (!InteractableActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* InteractableComp = NewObject<UEI_InteractableComponent>(InteractableActor);
	TestNotNull(TEXT("InteractableComponent creation"), InteractableComp);
	if (!InteractableComp)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	InteractableComp->RegisterComponent();
	InteractableActor->SetRootComponent(InteractableComp);
	InteractableComp->SetWorldLocation(FVector(10000.0f, 0.0f, 0.0f));

	InteractableComp->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	FEI_InteractionTestHelper::HoveringInteractable(InteractorComp) = InteractableComp;

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	InteractorComp->OnInteractionValidated.AddUniqueDynamic(Listener, &UEI_TestInteractionListener::OnValidatedCallback);

	// 本地触发交互，这会发起服务器校验并回执
	InteractorComp->InteractionInput(nullptr, true);

	TestTrue(TEXT("OnInteractionValidated delegate should be called"), Listener->bValidatedCalled);
	TestFalse(TEXT("Validation should fail due to distance"), Listener->bValidatedSuccess);

	TestWorld->DestroyWorld(false);
	return true;
}

// NOTE: Real multiplayer FTestWorlds tests (including ExampleInteraction.Network.RealClientRejection)
// live in EI_NetworkChallengeTests.cpp under #if WITH_EDITOR so Non-Editor builds compile cleanly (TEST-P0-01).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interface_PolymorphismTest,
	"ExampleInteraction.Interface.Polymorphism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interface_PolymorphismTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	// 1) 验证 UEI_InteractableComponent 作为 IEI_InteractableInterface 实现
	AActor* DummyActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DummyActor spawn"), DummyActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(DummyActor);
	if (!TestNotNull(TEXT("Component creation"), Component))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	Component->RegisterComponent();
	Component->SetDisplayText(TEXT("Interface Test Prompt"));
	Component->SetInteractionDuration(2.0f);

	// 原生 C++ 转换测试
	IEI_InteractableInterface* NativeInterface = Cast<IEI_InteractableInterface>(Component);
	TestNotNull(TEXT("Component should implement IEI_InteractableInterface via Cast"), NativeInterface);
	if (NativeInterface)
	{
		FEI_InteractableData Data = NativeInterface->Execute_EI_GetInteractionData(Component);
		TestEqual(TEXT("Interface GetInteractionData DisplayText match"), Data.DisplayText.ToString(), TEXT("Interface Test Prompt"));
		TestEqual(TEXT("Interface GetInteractionData Duration match"), Data.InteractionDuration, 2.0f);
		TestTrue(TEXT("Interface CanInteractWith should return true"), NativeInterface->Execute_EI_CanInteractWith(Component, nullptr));
		TestTrue(TEXT("Interface IsInteractableActive should return true"), NativeInterface->Execute_EI_IsInteractableActive(Component));
		TestEqual(TEXT("Interface GetInteractablePriority match"), NativeInterface->Execute_EI_GetInteractablePriority(Component), 0);
	}

	// 静态辅助分发测试
	FEI_InteractableData HelperData;
	TestTrue(TEXT("TryGetInteractionData on Component should succeed"), IEI_InteractableInterface::EI_TryGetInteractionData(Component, HelperData));
	TestEqual(TEXT("HelperData match"), HelperData.DisplayText.ToString(), TEXT("Interface Test Prompt"));
	TestTrue(TEXT("CanInteractTarget on Component should be true"), IEI_InteractableInterface::EI_CanInteractTarget(Component, nullptr));

	// 2) 验证独立 Mock Actor 实现 IEI_InteractableInterface（完全脱离 UWidgetComponent）
	AEI_TestInterfaceActor* InterfaceActor = TestWorld->SpawnActor<AEI_TestInterfaceActor>();
	if (!TestNotNull(TEXT("InterfaceActor spawn"), InterfaceActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	InterfaceActor->CustomData.DisplayText = FText::FromString(TEXT("Mock Actor Prompt"));
	InterfaceActor->CustomPriority = 42;
	TestEqual(TEXT("InterfaceActor Priority match"), IEI_InteractableInterface::EI_GetTargetPriority(InterfaceActor), 42);
	TestTrue(TEXT("InterfaceActor Active match"), IEI_InteractableInterface::EI_IsTargetActive(InterfaceActor));

	FEI_InteractableData ActorData;
	TestTrue(TEXT("TryGetInteractionData on InterfaceActor should succeed"), IEI_InteractableInterface::EI_TryGetInteractionData(InterfaceActor, ActorData));
	TestEqual(TEXT("ActorData DisplayText match"), ActorData.DisplayText.ToString(), TEXT("Mock Actor Prompt"));
	TestTrue(TEXT("CanInteractTarget on InterfaceActor should be true"), IEI_InteractableInterface::EI_CanInteractTarget(InterfaceActor, nullptr));

	// 执行接口交互
	TestFalse(TEXT("InterfaceActor before execute interact"), InterfaceActor->bInteracted);
	TestTrue(TEXT("TryExecuteInteraction should succeed"), IEI_InteractableInterface::EI_TryExecuteInteraction(InterfaceActor, nullptr, true, EEI_InteractionTriggerType::EITT_Press));
	TestTrue(TEXT("InterfaceActor after execute interact"), InterfaceActor->bInteracted);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interface_ActorDirectInteractionTest,
	"ExampleInteraction.Interface.ActorDirectInteraction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interface_ActorDirectInteractionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AEI_TestInterfaceActor* TargetActor = TestWorld->SpawnActor<AEI_TestInterfaceActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	TargetActor->CustomData.InteractionType = EEI_InteractionType::EIT_Press;
	TargetActor->CustomData.DisplayText = FText::FromString(TEXT("Direct Interface Actor"));

	TestFalse(TEXT("Before interact"), TargetActor->bInteracted);
	Interactor->Server_InteractTarget(TargetActor, nullptr, EEI_InteractionTriggerType::EITT_Press);
	TestTrue(TEXT("After authoritative server interact"), TargetActor->bInteracted);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactor_NoDuplicateDelegateBindingTest,
	"ExampleInteraction.Component.InteractorNoDuplicateDelegateBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactor_NoDuplicateDelegateBindingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC spawn"), PC) || !TestNotNull(TEXT("Pawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);
	PC->Possess(InteractorPawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->SetDetectionActive(true);

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	Interactable->SetWidgetClass(UEI_TestPromptWidget::StaticClass());
	Interactable->RegisterComponent();

	TestNotNull(TEXT("Presenter should exist"), Interactor->GetInteractionPromptWidgetComponent());

	UEI_TestPromptWidget* Widget = NewObject<UEI_TestPromptWidget>(InteractorPawn);
	if (!TestNotNull(TEXT("TestPromptWidget"), Widget))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	Interactable->InitializeInteractionPromptWidget(Widget);
	Interactable->OnInteractionPercentageUpdated.Broadcast(0.5f, Interactable);
	Interactable->OnUpdateWidgetInfo.Broadcast(Interactable);
	TestEqual(TEXT("First init receives exactly 1 percentage callback"), Widget->PercentageCallbackCount, 1);
	TestEqual(TEXT("First init receives exactly 1 widget-info callback"), Widget->WidgetInfoCallbackCount, 1);

	Interactor->UnbindInteractionPromptWidget(Interactable, Widget);
	Interactable->OnInteractionPercentageUpdated.Broadcast(0.6f, Interactable);
	Interactable->OnUpdateWidgetInfo.Broadcast(Interactable);
	TestEqual(TEXT("Unbound widget receives 0 percentage callbacks"), Widget->PercentageCallbackCount, 1);
	TestEqual(TEXT("Unbound widget receives 0 widget-info callbacks"), Widget->WidgetInfoCallbackCount, 1);

	// Re-initialize twice in a row to verify zero duplicate delegate bindings
	Interactable->InitializeInteractionPromptWidget(Widget);
	Interactable->InitializeInteractionPromptWidget(Widget);
	Interactable->OnInteractionPercentageUpdated.Broadcast(0.75f, Interactable);
	Interactable->OnUpdateWidgetInfo.Broadcast(Interactable);
	TestEqual(TEXT("Re-init twice fires percentage callback exactly once"), Widget->PercentageCallbackCount, 2);
	TestEqual(TEXT("Re-init twice fires widget-info callback exactly once"), Widget->WidgetInfoCallbackCount, 2);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactor_CustomKeyAutoBindTest,
	"ExampleInteraction.Component.InteractorCustomKeyAutoBind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactor_CustomKeyAutoBindTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC spawn"), PC) || !TestNotNull(TEXT("Pawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);
	PC->Possess(InteractorPawn);

	UEnhancedInputComponent* EnhancedInput = NewObject<UEnhancedInputComponent>(InteractorPawn);
	InteractorPawn->InputComponent = Cast<UInputComponent>(EnhancedInput);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	UEI_InteractionKey* CustomKey = NewObject<UEI_InteractionKey>(TestWorld);
	UInputAction* CustomAction = NewObject<UInputAction>(TestWorld);
	CustomKey->InputAction = CustomAction;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	Interactable->InteractableData.InteractionKey = CustomKey;
	Interactable->RegisterComponent();

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	Interactor->TryBindInteractionInput();

	TestTrue(TEXT("Custom action should be bound"), FEI_InteractionTestHelper::bInteractionInputBound(Interactor));

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_HoldChainingInitiationTest,
	"ExampleInteraction.Network.HoldChainingInitiation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_HoldChainingInitiationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC spawn"), PC) || !TestNotNull(TEXT("Pawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC->Possess(InteractorPawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(TestWorld);
	Key->bAutoInteractNewTargetsWhileHeld = true;

	AActor* HoldActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* HoldInteractable = NewObject<UEI_InteractableComponent>(HoldActor);
	HoldInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Hold;
	HoldInteractable->InteractableData.InteractionDuration = 1.0f;
	HoldInteractable->InteractableData.InteractionKey = Key;
	HoldInteractable->RegisterComponent();

	// 模拟按键按住状态下切入 HoldInteractable
	FEI_InteractionTestHelper::ActiveKeys(Interactor).AddUnique(Key);
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = HoldInteractable;
	Interactor->HandleHoveringInteractableChanged(nullptr);

	TestEqual(TEXT("ServerHoldTarget should be set to HoldInteractable"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get(), static_cast<UObject*>(HoldInteractable));
	TestTrue(TEXT("ServerHoldStartTime should be greater than zero"), FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) > 0.0);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactable_EditorOnRegisterProtectionTest,
	"ExampleInteraction.Component.EditorOnRegisterProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactable_EditorOnRegisterProtectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1) 在非游戏世界 (如 EditorPreview) 中，OnRegister 必须保留 WidgetClass，杜绝配置丢失
	UWorld* EditorWorld = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("EditorWorld creation"), EditorWorld)) return false;

	AActor* EditorActor = EditorWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("EditorActor spawn"), EditorActor))
	{
		EditorWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* EditorComp = NewObject<UEI_InteractableComponent>(EditorActor);
	if (!TestNotNull(TEXT("EditorComp creation"), EditorComp))
	{
		EditorWorld->DestroyWorld(false);
		return false;
	}

	EditorComp->SetWidgetClass(UEI_TestPromptWidget::StaticClass());
	EditorActor->AddInstanceComponent(EditorComp);
	EditorComp->RegisterComponent();

	TestEqual(TEXT("WidgetClass must be retained in non-game world upon OnRegister"),
		EditorComp->GetWidgetClass().Get(), UEI_TestPromptWidget::StaticClass());

	EditorWorld->DestroyWorld(false);

	// 2) 在游戏世界 (Game) 中，OnRegister 将 WidgetClass 缓存至 InteractionPromptWidgetClass 且无损保留原 WidgetClass
	UWorld* GameWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("GameWorld creation"), GameWorld)) return false;

	AActor* GameActor = GameWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("GameActor spawn"), GameActor))
	{
		GameWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* GameComp = NewObject<UEI_InteractableComponent>(GameActor);
	if (!TestNotNull(TEXT("GameComp creation"), GameComp))
	{
		GameWorld->DestroyWorld(false);
		return false;
	}

	GameComp->SetWidgetClass(UEI_TestPromptWidget::StaticClass());
	GameActor->AddInstanceComponent(GameComp);
	GameComp->RegisterComponent();

	TestEqual(TEXT("InteractionPromptWidgetClass cached in game world"),
		GameComp->GetInteractionPromptWidgetClass().Get(), UEI_TestPromptWidget::StaticClass());
	// 3A 工业级优化：游戏世界中同样安全保留 WidgetClass 配置，不再发生破坏性清空
	TestEqual(TEXT("WidgetClass retained in game world to prevent configuration loss"),
		GameComp->GetWidgetClass().Get(), UEI_TestPromptWidget::StaticClass());

	GameWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_HoldRepeatWhileHeldTest,
	"ExampleInteraction.Network.HoldRepeatWhileHeld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_HoldRepeatWhileHeldTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC spawn"), PC) || !TestNotNull(TEXT("Pawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);
	PC->Possess(InteractorPawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(TestWorld);
	Key->bRepeatWhileHeld = true;
	Key->bConsumeInputAfterInteraction = false;

	AActor* HoldActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* HoldInteractable = NewObject<UEI_InteractableComponent>(HoldActor);
	HoldInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Hold;
	HoldInteractable->InteractableData.InteractionDuration = 0.5f;
	HoldInteractable->InteractableData.DelayBetweenInteraction = 0.f;
	HoldInteractable->InteractableData.InteractionKey = Key;
	HoldInteractable->RegisterComponent();

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	HoldInteractable->OnInteract.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractCallback);

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = HoldInteractable;

	// 1) 本地控制端：按下按键发起长按
	Interactor->InteractionInput(Key, true);
	TestEqual(TEXT("ServerHoldTarget initialized"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get(), static_cast<UObject*>(HoldInteractable));
	TestTrue(TEXT("ServerHoldStartTime initialized"), FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) > 0.0);

	// 2) 第一次长按推进 0.55s 完成
	Interactor->UpdateInteraction(0.55f);
	TestEqual(TEXT("First hold completes"), Listener->ServerCount, 1);
	TestEqual(TEXT("ServerHoldTarget retained for repeat"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get(), static_cast<UObject*>(HoldInteractable));
	TestTrue(TEXT("ServerHoldStartTime reset for next hold"), FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) > 0.0);

	// 3) 玩家不松手，继续推进 0.55s 进行第二次长按
	Interactor->UpdateInteraction(0.55f);
	TestEqual(TEXT("Second hold completes without releasing key"), Listener->ServerCount, 2);

	// 4) 玩家松开按键，ServerHoldTarget 清空
	Interactor->InteractionInput(Key, false);
	TestNull(TEXT("ServerHoldTarget cleared on release"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get());
	TestEqual(TEXT("ServerHoldStartTime zeroed on release"), FEI_InteractionTestHelper::ServerHoldStartTime(Interactor), 0.0);

	// 5) 远端客户端防作弊时钟与重复长按校验
	APawn* RemotePawn = TestWorld->SpawnActor<APawn>();
	APlayerController* RemotePC = TestWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("RemotePC spawn"), RemotePC) || !TestNotNull(TEXT("RemotePawn spawn"), RemotePawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	RemotePC->Possess(RemotePawn); // RemotePC 无 LocalPlayer，被判定为远端客户端 (bIsRemoteClient = true)

	UEI_InteractorComponent* RemoteInteractor = NewObject<UEI_InteractorComponent>(RemotePawn);
	RemotePawn->AddInstanceComponent(RemoteInteractor);
	RemoteInteractor->RegisterComponent();
	FEI_InteractionTestHelper::HoveringInteractable(RemoteInteractor) = HoldInteractable;
	Listener->ServerCount = 0;

	// 5.1 远端客户端按下发起长按，真实推进时钟不松手完成第 1 次与第 2 次连续 Hold
	TestWorld->TimeSeconds = 100.0;
	RemoteInteractor->InteractionInput(Key, true);
	TestEqual(TEXT("Remote: ServerHoldTarget initialized"), FEI_InteractionTestHelper::ServerHoldTarget(RemoteInteractor).Get(), static_cast<UObject*>(HoldInteractable));

	TestWorld->TimeSeconds = 100.6; // 0.6s >= 0.5s * 0.8
	HoldInteractable->SetCurrentInteractionTime(0.55f, RemoteInteractor);
	RemoteInteractor->RequestInteractTarget(HoldInteractable, EEI_InteractionTriggerType::EITT_Hold);
	TestEqual(TEXT("Remote: Valid first hold accepted"), Listener->ServerCount, 1);
	TestEqual(TEXT("Remote: ServerHoldTarget retained for bRepeatWhileHeld"), FEI_InteractionTestHelper::ServerHoldTarget(RemoteInteractor).Get(), static_cast<UObject*>(HoldInteractable));
	TestTrue(TEXT("Remote: ServerHoldStartTime refreshed to 100.6"), FEI_InteractionTestHelper::ServerHoldStartTime(RemoteInteractor) >= 100.6);

	// 5.2 不松手再次经历合法时长后完成第 2 次长按
	TestWorld->TimeSeconds = 101.2;
	RemoteInteractor->RequestInteractTarget(HoldInteractable, EEI_InteractionTriggerType::EITT_Hold);
	TestEqual(TEXT("Remote: Second hold accepted after duration without releasing key"), Listener->ServerCount, 2);

	// 5.3 玩家松开按键，ServerHoldTarget 与 ServerHoldStartTime 清空
	RemoteInteractor->InteractionInput(Key, false);
	TestNull(TEXT("Remote: ServerHoldTarget cleared on release"), FEI_InteractionTestHelper::ServerHoldTarget(RemoteInteractor).Get());
	TestEqual(TEXT("Remote: ServerHoldStartTime zeroed on release"), FEI_InteractionTestHelper::ServerHoldStartTime(RemoteInteractor), 0.0);

	// 5.4 独立反作弊测试 (CORE-P1-09)：过早提交 Hold 必须被拦截并立即清理 ServerHoldTarget 与 ServerHoldStartTime
	TestWorld->TimeSeconds = 102.0;
	RemoteInteractor->InteractionInput(Key, true);
	TestEqual(TEXT("Remote: ServerHoldTarget re-initialized for anti-cheat check"), FEI_InteractionTestHelper::ServerHoldTarget(RemoteInteractor).Get(), static_cast<UObject*>(HoldInteractable));

	TestWorld->TimeSeconds = 102.1; // 仅 0.1s < 0.4s
	RemoteInteractor->RequestInteractTarget(HoldInteractable, EEI_InteractionTriggerType::EITT_Hold);
	TestEqual(TEXT("Remote: Premature hold rejected by anti-cheat"), Listener->ServerCount, 2);
	TestNull(TEXT("Remote: ServerHoldTarget immediately cleared on premature hold rejection"), FEI_InteractionTestHelper::ServerHoldTarget(RemoteInteractor).Get());
	TestEqual(TEXT("Remote: ServerHoldStartTime zeroed on premature hold rejection"), FEI_InteractionTestHelper::ServerHoldStartTime(RemoteInteractor), 0.0);
	RemoteInteractor->InteractionInput(Key, false);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interface_ClientAutoBridgeNetworkInteractTest,
	"ExampleInteraction.Interface.ClientAutoBridgeNetworkInteract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interface_ClientAutoBridgeNetworkInteractTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AEI_TestInterfaceActor* TargetActor = TestWorld->SpawnActor<AEI_TestInterfaceActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	TargetActor->CustomData.InteractionType = EEI_InteractionType::EIT_Press;
	TargetActor->CustomData.DisplayText = FText::FromString(TEXT("Bridge Interface"));
	TargetActor->CustomPriority = 42;
	TargetActor->bActive = true;

	// 创建瞬态 AutoBridge 模拟客户端自动桥接
	UEI_InteractableComponent* AutoBridge = NewObject<UEI_InteractableComponent>(TargetActor, NAME_None, RF_Transient);
	TargetActor->AddInstanceComponent(AutoBridge);
	AutoBridge->RegisterComponent();
	AutoBridge->InteractableData = TargetActor->CustomData;
	FEI_InteractionTestHelper::InteractionPriority(AutoBridge) = TargetActor->CustomPriority;
	AutoBridge->SetInteractionActiveAuthority(TargetActor->bActive);

	TestTrue(TEXT("AutoBridge has RF_Transient flag"), AutoBridge->HasAnyFlags(RF_Transient));

	// 设置 Hover 并触发交互
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = AutoBridge;
	TestFalse(TEXT("Before interact"), TargetActor->bInteracted);

	Interactor->InteractionInput(nullptr, true);
	TestTrue(TEXT("After authoritative interact via AutoBridge"), TargetActor->bInteracted);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Interactor_LifecycleStackOrderTest,
	"ExampleInteraction.Interactor.LifecycleStackOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Interactor_LifecycleStackOrderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn)) return false;
	USceneComponent* PawnRoot = NewObject<USceneComponent>(InteractorPawn);
	InteractorPawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	InteractorPawn->SetActorLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->bCheckLineOfSight = false;
	Interactor->DetectionFrequency = 0.0f;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor)) return false;
	UBoxComponent* TargetBox = NewObject<UBoxComponent>(TargetActor);
	TargetBox->InitBoxExtent(FVector(30.f));
	TargetBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TargetBox->SetCollisionResponseToAllChannels(ECR_Block);
	TargetActor->SetRootComponent(TargetBox);
	TargetBox->RegisterComponent();
	TargetActor->SetActorLocation(FVector(100.f, 0.f, 0.f));

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	Interactable->SetupAttachment(TargetBox);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	TArray<FString> EventSequence;
	bool bHoverStateDuringUnoverlap = false;

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TargetActor);
	Listener->EventSequence = &EventSequence;
	Listener->bHoverStateDuringUnoverlap = &bHoverStateDuringUnoverlap;
	Interactable->OnOverlapUpdated.AddDynamic(Listener, &UEI_TestInteractionListener::HandleOverlapUpdated);
	Interactable->OnHoverUpdated.AddDynamic(Listener, &UEI_TestInteractionListener::HandleHoverUpdated);

	// 1) 真实调用 UpdateDetection 进入感知范围 (Enter): 必须严格保证 Overlap_True 早于 Hover_True
	Interactor->UpdateDetection(0.1f);

	TestEqual(TEXT("Event count on enter"), EventSequence.Num(), 2);
	if (EventSequence.Num() >= 2)
	{
		TestEqual(TEXT("Enter 1st event is Overlap_True"), EventSequence[0], TEXT("Overlap_True"));
		TestEqual(TEXT("Enter 2nd event is Hover_True"), EventSequence[1], TEXT("Hover_True"));
	}

	// 2) 将目标移出范围并再次调用真实 UpdateDetection 退出感知范围 (Exit): 必须严格保证 Hover_False 早于 Overlap_False
	TargetActor->SetActorLocation(FVector(5000.f, 0.f, 0.f));
	Interactor->UpdateDetection(0.1f);

	TestEqual(TEXT("Event count after exit"), EventSequence.Num(), 4);
	if (EventSequence.Num() >= 4)
	{
		TestEqual(TEXT("Exit 3rd event is Hover_False"), EventSequence[2], TEXT("Hover_False"));
		TestEqual(TEXT("Exit 4th event is Overlap_False"), EventSequence[3], TEXT("Overlap_False"));
	}
	TestFalse(TEXT("bIsBeingHovered must be FALSE when Overlap_False is triggered"), bHoverStateDuringUnoverlap);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerSecurityExploitTest,
	"ExampleInteraction.3A.ServerSecurityExploit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerSecurityExploitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActorA = TestWorld->SpawnActor<AActor>();
	AActor* TargetActorB = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActorA spawn"), TargetActorA) || !TestNotNull(TEXT("TargetActorB spawn"), TargetActorB))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* CompA = NewObject<UEI_InteractableComponent>(TargetActorA);
	TargetActorA->AddInstanceComponent(CompA);
	CompA->RegisterComponent();

	UEI_TestValidationReasonListener* Listener = NewObject<UEI_TestValidationReasonListener>(InteractorPawn);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(Listener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 攻击尝试：传入 TargetActorB，但传入挂在 TargetActorA 上的 CompA！
	Interactor->Server_InteractTarget(TargetActorB, CompA, EEI_InteractionTriggerType::EITT_Press);

	TestTrue(TEXT("Validation callback called"), Listener->bCalled);
	TestFalse(TEXT("Validation rejected"), Listener->bAccepted);
	TestTrue(TEXT("Reason indicates owner mismatch"), Listener->Reason.Contains(TEXT("Mismatch")));

	// 测试 Server_BeginInteractTarget 也同样校验防作弊
	Interactor->Server_BeginInteractTarget(TargetActorB, CompA);
	TestNull(TEXT("ServerHoldTarget should be null due to mismatch"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get());

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AutoBridgeDynamicUpdateAndWidgetFallbackTest,
	"ExampleInteraction.3A.AutoBridgeDynamicUpdateAndWidgetFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AutoBridgeDynamicUpdateAndWidgetFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn)) return false;
	USceneComponent* PawnRoot = NewObject<USceneComponent>(InteractorPawn);
	InteractorPawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	InteractorPawn->SetActorLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->bCheckLineOfSight = false;

	AEI_TestInterfaceActor* TargetActor = TestWorld->SpawnActor<AEI_TestInterfaceActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor)) return false;
	UBoxComponent* TargetBox = NewObject<UBoxComponent>(TargetActor);
	TargetBox->InitBoxExtent(FVector(30.f));
	TargetBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TargetBox->SetCollisionResponseToAllChannels(ECR_Block);
	TargetActor->SetRootComponent(TargetBox);
	TargetBox->RegisterComponent();
	TargetActor->SetActorLocation(FVector(80.f, 0.f, 0.f));

	TargetActor->CustomData.DisplayText = FText::FromString(TEXT("Initial Text"));
	TargetActor->CustomPriority = 5;

	// 1) 通过真实 SelectHoveringInteractable 触发 AutoBridge 创建并同步初始数据
	TestNull(TEXT("AutoBridge not created yet"), TargetActor->FindComponentByClass<UEI_InteractableComponent>());
	UEI_InteractableComponent* AutoBridge = Interactor->SelectHoveringInteractable();
	if (!TestNotNull(TEXT("SelectHoveringInteractable creates AutoBridge"), AutoBridge)) return false;

	TestTrue(TEXT("AutoBridge is flagged as auto bridge"), AutoBridge->IsAutoBridgeComponent());
	TestEqual(TEXT("Initial display text"), AutoBridge->GetInteractableData().DisplayText.ToString(), TEXT("Initial Text"));
	TestEqual(TEXT("Initial priority"), AutoBridge->GetInteractionPriority(), 5);

	// 2) 验证 WidgetClass 回退到全局默认配置，避免空引用或无法显示
	TSubclassOf<UUserWidget> ResolvedWidgetClass = AutoBridge->GetInteractionPromptWidgetClass();
	TestNotNull(TEXT("AutoBridge prompt widget class falls back to default"), ResolvedWidgetClass.Get());

	// 3) 真实第二帧 TargetActor 数据动态改变，再次调用 SelectHoveringInteractable 自动刷新 AutoBridge
	TargetActor->CustomData.DisplayText = FText::FromString(TEXT("Updated Dynamic Text"));
	TargetActor->CustomPriority = 20;

	UEI_InteractableComponent* RefreshedBridge = Interactor->SelectHoveringInteractable();
	TestEqual(TEXT("AutoBridge instance reused across frames"), RefreshedBridge, AutoBridge);
	TestEqual(TEXT("Updated display text dynamically synced by pipeline"),
		AutoBridge->GetInteractableData().DisplayText.ToString(), TEXT("Updated Dynamic Text"));
	TestEqual(TEXT("Updated priority dynamically synced by pipeline"), AutoBridge->GetInteractionPriority(), 20);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_HoldDesyncPreventionTest,
	"ExampleInteraction.3A.HoldDesyncPrevention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_HoldDesyncPreventionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();
	Interactable->SetInteractionType(EEI_InteractionType::EIT_Hold);
	Interactable->SetInteractionDuration(1.0f);

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	Key->bAutoInteractNewTargetsWhileHeld = false; // 默认不自动串联
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;

	// 1) 玩家在空气中按住按键（未 Hover 任何目标）
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = nullptr;
	Interactor->InteractionInput(Key, true);
	TestNull(TEXT("ActiveHoldTarget should be null when pressed in air"), FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get());

	// 2) 玩家走近目标，HoveringInteractable 变为目标
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	// 驱动一帧交互更新
	Interactor->UpdateInteraction(0.5f);

	// 必须防撕裂：未在目标上发起长按，进度不得推进！
	TestEqual(TEXT("InteractionTime should remain 0 when walked in with held key"), Interactable->GetInteractionTime(), 0.f);

	// 3) 玩家松开按键，然后在目标上重新按下
	Interactor->InteractionInput(Key, false);
	Interactor->InteractionInput(Key, true);

	TestEqual(TEXT("ActiveHoldTarget is now target"), FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get(), Interactable);

	// 再次推进
	Interactor->UpdateInteraction(0.5f);
	TestEqual(TEXT("InteractionTime should now progress"), Interactable->GetInteractionTime(), 0.5f);

	Interactor->ResetInteractionInputState();
	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_DirectionalConeTest,
	"ExampleInteraction.3A.DirectionalCone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_DirectionalConeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	USceneComponent* InteractorRoot = NewObject<USceneComponent>(InteractorPawn);
	InteractorPawn->SetRootComponent(InteractorRoot);
	InteractorRoot->RegisterComponent();

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	USceneComponent* TargetRoot = NewObject<USceneComponent>(TargetActor);
	TargetActor->SetRootComponent(TargetRoot);
	TargetRoot->RegisterComponent();

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	Interactable->SetupAttachment(TargetRoot);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	// 目标放置在原点，朝向 +X (Yaw = 0)
	TargetActor->SetActorLocationAndRotation(FVector(0.f, 0.f, 0.f), FRotator(0.f, 0.f, 0.f));
	// 限制交互扇区为正前方 ±60 度，指定为 Press 模式
	Interactable->SetMaxInteractionAngle(60.f);
	Interactable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;

	// 1) 玩家位于正前方 (100, 0, 0)，夹角 0 度 -> 应允许交互
	InteractorPawn->SetActorLocation(FVector(100.f, 0.f, 0.f));
	TestTrue(TEXT("Front location within cone"), Interactable->IsLocationWithinInteractionCone(InteractorPawn->GetActorLocation()));
	FEI_InteractionQueryResult FrontQuery = Interactable->QueryCanInteract(Interactor);
	TestTrue(TEXT("Front query can interact"), FrontQuery.bCanInteract);

	// 2) 玩家位于正后方 (-100, 0, 0)，夹角 180 度 -> 应拒绝交互
	InteractorPawn->SetActorLocation(FVector(-100.f, 0.f, 0.f));
	TestFalse(TEXT("Behind location outside cone"), Interactable->IsLocationWithinInteractionCone(InteractorPawn->GetActorLocation()));
	FEI_InteractionQueryResult BehindQuery = Interactable->QueryCanInteract(Interactor);
	TestFalse(TEXT("Behind query cannot interact"), BehindQuery.bCanInteract);
	TestEqual(TEXT("Deny reason text"), BehindQuery.DenyReasonText.ToString(), TEXT("Outside Interaction Cone"));

	// 3) 服务端 RPC 校验方位角
	UEI_TestValidationReasonListener* Listener = NewObject<UEI_TestValidationReasonListener>(InteractorPawn);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(Listener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Press);
	TestTrue(TEXT("Server rejected behind interaction"), Listener->bCalled && !Listener->bAccepted);
	TestTrue(TEXT("Server reason is directional cone"), Listener->Reason.Contains(TEXT("Cone")));

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerOccupancyLockTest,
	"ExampleInteraction.3A.ServerOccupancyLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerOccupancyLockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* Pawn1 = TestWorld->SpawnActor<APawn>();
	APawn* Pawn2 = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn1 spawn"), Pawn1) || !TestNotNull(TEXT("Pawn2 spawn"), Pawn2))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor1 = NewObject<UEI_InteractorComponent>(Pawn1);
	Pawn1->AddInstanceComponent(Interactor1);
	Interactor1->RegisterComponent();

	UEI_InteractorComponent* Interactor2 = NewObject<UEI_InteractorComponent>(Pawn2);
	Pawn2->AddInstanceComponent(Interactor2);
	Interactor2->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();
	Interactable->SetAllowConcurrentInteractors(false);

	// 1) 初始状态无占用
	TestFalse(TEXT("Initially not occupied 1"), Interactable->IsOccupiedByOther(Interactor1));
	TestFalse(TEXT("Initially not occupied 2"), Interactable->IsOccupiedByOther(Interactor2));

	// 2) Interactor1 开始交互并锁定
	Interactor1->Server_BeginInteractTarget(TargetActor, Interactable);
	TestEqual(TEXT("Interactor1 occupied the target"), Interactable->GetOccupyingInteractor(), Interactor1);
	TestFalse(TEXT("Not occupied by other for Interactor1"), Interactable->IsOccupiedByOther(Interactor1));
	TestTrue(TEXT("Occupied by other for Interactor2"), Interactable->IsOccupiedByOther(Interactor2));

	// 3) Interactor2 尝试交互被拒绝
	UEI_TestValidationReasonListener* Listener2 = NewObject<UEI_TestValidationReasonListener>(Pawn2);
	Interactor2->OnInteractionValidatedWithReason.AddDynamic(Listener2, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	Interactor2->Server_BeginInteractTarget(TargetActor, Interactable);
	TestTrue(TEXT("Interactor2 begin rejected"), Listener2->bCalled && !Listener2->bAccepted);
	TestTrue(TEXT("Reason indicates occupied"), Listener2->Reason.Contains(TEXT("Occupied")));

	// 4) Interactor1 取消长按释放锁
	Interactor1->Server_CancelInteractTarget(TargetActor, Interactable);
	TestNull(TEXT("Lock released"), Interactable->GetOccupyingInteractor());
	TestFalse(TEXT("Not occupied for Interactor2 after release"), Interactable->IsOccupiedByOther(Interactor2));

	// 5) Interactor2 此时可以成功获取锁
	Listener2->bCalled = false;
	Interactor2->Server_BeginInteractTarget(TargetActor, Interactable);
	TestEqual(TEXT("Interactor2 now occupies target"), Interactable->GetOccupyingInteractor(), Interactor2);

	Interactor2->Server_CancelInteractTarget(TargetActor, Interactable);
	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_GameplayTagFilterTest,
	"ExampleInteraction.3A.GameplayTagFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_GameplayTagFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AEI_TestTagPawn* InteractorPawn = TestWorld->SpawnActor<AEI_TestTagPawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	const FGameplayTag CookTag = TAG_EI_Test_Required.GetTag();
	const FGameplayTag FightTag = TAG_EI_Test_Blocked.GetTag();
	if (!TestTrue(TEXT("Native GameplayTags valid"), CookTag.IsValid() && FightTag.IsValid()))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	FEI_InteractableData Data = Interactable->GetInteractableData();

	// 1) 测试 RequiredInteractorTags
	Data.RequiredInteractorTags.AddTag(CookTag);
	Interactable->SetInteractableData(Data);

	// Interactor 没有 CookTag -> 拒绝
	FEI_InteractionQueryResult Query1 = Interactable->QueryCanInteract(Interactor);
	TestFalse(TEXT("Missing required tag rejected"), Query1.bCanInteract);
	TestEqual(TEXT("Deny reason for missing tag"), Query1.DenyReasonText.ToString(), TEXT("Missing Required GameplayTag"));

	// 给 Interactor 添加 CookTag -> 允许
	InteractorPawn->OwnedTags.AddTag(CookTag);
	FEI_InteractionQueryResult Query2 = Interactable->QueryCanInteract(Interactor);
	TestTrue(TEXT("Has required tag accepted"), Query2.bCanInteract);

	// 2) 测试 BlockedInteractorTags
	Data.BlockedInteractorTags.AddTag(FightTag);
	Interactable->SetInteractableData(Data);

	// Interactor 没有 FightTag -> 仍允许
	FEI_InteractionQueryResult Query3 = Interactable->QueryCanInteract(Interactor);
	TestTrue(TEXT("Not blocked accepted"), Query3.bCanInteract);

	// 给 Interactor 添加 FightTag -> 阻挡
	InteractorPawn->OwnedTags.AddTag(FightTag);
	FEI_InteractionQueryResult Query4 = Interactable->QueryCanInteract(Interactor);
	TestFalse(TEXT("Has blocked tag rejected"), Query4.bCanInteract);
	TestEqual(TEXT("Deny reason for blocked tag"), Query4.DenyReasonText.ToString(), TEXT("Blocked by GameplayTag"));

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_QTEAndDecayTest,
	"ExampleInteraction.3A.QTEAndDecay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_QTEAndDecayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	// ==================== 1. 测试 EIT_HoldWithDecay (阻尼回退长按) ====================
	FEI_InteractableData HoldData;
	HoldData.InteractionType = EEI_InteractionType::EIT_HoldWithDecay;
	HoldData.InteractionDuration = 1.0f;
	HoldData.DecayRate = 0.5f; // 0.5/s
	Interactable->SetInteractableData(HoldData);

	// 按下按键推进 0.6s
	Interactor->InteractionInput(Key, true);
	Interactor->UpdateInteraction(0.6f);
	TestEqual(TEXT("HoldWithDecay initial progress"), Interactable->GetInteractionTime(), 0.6f);

	// 松开按键：不应瞬间归零！
	Interactor->InteractionInput(Key, false);
	TestEqual(TEXT("HoldWithDecay progress retained on release"), Interactable->GetInteractionTime(), 0.6f);

	// 驱动一帧衰减：0.2s 衰减量 = 0.5 * 1.0 * 0.2 = 0.1s -> 剩余 0.5s
	Interactor->UpdateInteraction(0.2f);
	TestTrue(TEXT("HoldWithDecay smoothly decayed"), FMath::IsNearlyEqual(Interactable->GetInteractionTime(), 0.5f, 0.05f));

	Interactor->ResetInteractionInputState();

	// ==================== 2. 测试 EIT_Mash (QTE 连打) ====================
	FEI_InteractableData MashData;
	MashData.InteractionType = EEI_InteractionType::EIT_Mash;
	MashData.InteractionDuration = 1.0f;
	MashData.MashIncrement = 0.35f;
	MashData.MaxMashFrequency = 0.0f; // 0 表示不限频，支持单测微秒级连续调用
	MashData.DecayRate = 0.1f;
	Interactable->SetInteractableData(MashData);

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TargetActor);
	Interactable->OnInteractWithTrigger.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractWithTriggerCallback);

	// 点击第 1 次: 增加 0.35s
	Interactor->InteractionInput(Key, true);
	Interactor->InteractionInput(Key, false);
	TestTrue(TEXT("Mash 1st tap incremented"), Interactable->GetInteractionTime() >= 0.34f);

	// 点击第 2 次: 增加 0.35s -> ~0.70s
	Interactor->InteractionInput(Key, true);
	Interactor->InteractionInput(Key, false);
	TestTrue(TEXT("Mash 2nd tap incremented"), Interactable->GetInteractionTime() >= 0.69f);

	// 点击第 3 次: 增加 0.35s -> 超过 1.0s 触发 MashSuccess!
	Interactor->InteractionInput(Key, true);
	Interactor->InteractionInput(Key, false);
	TestEqual(TEXT("Mash completed trigger type is MashSuccess"), Listener->LastTriggerType, EEI_InteractionTriggerType::EITT_MashSuccess);

	Interactor->ResetInteractionInputState();
	Interactable->ResetInteractionCooldown();

	// ==================== 3. 测试 EIT_TimedWindow (时机判定) ====================
	FEI_InteractableData TimedData;
	TimedData.InteractionType = EEI_InteractionType::EIT_TimedWindow;
	TimedData.InteractionDuration = 1.0f;
	TimedData.DelayBetweenInteraction = 0.0f;
	TimedData.TimedWindowStart = 0.5f;
	TimedData.TimedWindowEnd = 0.9f;
	TimedData.TimedSweetSpotStart = 0.7f;
	TimedData.TimedSweetSpotEnd = 0.8f;
	Interactable->SetInteractableData(TimedData);

	Listener->LastTriggerType = EEI_InteractionTriggerType::EITT_Press;

	// 初次按下：启动游标
	Interactor->InteractionInput(Key, true);
	Interactor->InteractionInput(Key, false);
	TestTrue(TEXT("TimedWindow started"), Interactable->GetInteractionTime() > 0.f);

	// 游标推进至 0.75s（正好落在 SweetSpot [0.7, 0.8]）
	Interactor->UpdateInteraction(0.75f);

	// 再次按下触发判定
	Interactor->InteractionInput(Key, true);
	Interactor->InteractionInput(Key, false);
	TestEqual(TEXT("TimedWindow hit sweet spot"), Listener->LastTriggerType, EEI_InteractionTriggerType::EITT_TimedSweetSpot);

	Interactor->ResetInteractionInputState();
	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_RealAutoBridgeIsolationTest,
	"ExampleInteraction.3A.RealAutoBridgeIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_RealAutoBridgeIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	USceneComponent* InteractorRoot = NewObject<USceneComponent>(InteractorPawn);
	InteractorPawn->SetRootComponent(InteractorRoot);
	InteractorRoot->RegisterComponent();
	InteractorPawn->SetActorLocation(FVector(0.f, 0.f, 0.f));

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	FEI_InteractionTestHelper::bDetectionActive(Interactor) = true;

	// 目标 Actor 同时实现 IEI_InteractableInterface 并挂载真实 UEI_InteractableComponent
	AEI_TestInterfaceActor* TargetActor = TestWorld->SpawnActor<AEI_TestInterfaceActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UBoxComponent* TargetBox = NewObject<UBoxComponent>(TargetActor);
	TargetBox->InitBoxExtent(FVector(50.f, 50.f, 50.f));
	TargetBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TargetBox->SetCollisionResponseToAllChannels(ECR_Block);
	TargetActor->SetRootComponent(TargetBox);
	TargetBox->RegisterComponent();
	TargetActor->SetActorLocation(FVector(100.f, 0.f, 0.f));

	TargetActor->CustomData.DisplayText = FText::FromString(TEXT("Interface Fallback Text"));
	TargetActor->CustomPriority = 5;

	UEI_InteractableComponent* RealComponent = NewObject<UEI_InteractableComponent>(TargetActor);
	RealComponent->SetDisplayText(TEXT("Real Component Authority Text"));
	RealComponent->SetInteractionPriority(10);
	TargetActor->AddInstanceComponent(RealComponent);
	RealComponent->RegisterComponent();

	// 触发检测并选择悬停目标
	UEI_InteractableComponent* Selected = Interactor->SelectHoveringInteractable();
	TestNotNull(TEXT("Selected interactable should not be null"), Selected);
	TestEqual(TEXT("Selected must be the real component, not a synthetic bridge"), Selected, RealComponent);
	TestFalse(TEXT("Real component must not be marked as auto bridge"), RealComponent->IsAutoBridgeComponent());
	TestEqual(TEXT("Real component DisplayText must NOT be overwritten by Interface data"),
		RealComponent->GetInteractableData().DisplayText.ToString(), TEXT("Real Component Authority Text"));
	TestEqual(TEXT("Real component Priority must NOT be overwritten"), RealComponent->GetInteractionPriority(), 10);

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerBeginExploitPreventionTest,
	"ExampleInteraction.3A.ServerBeginExploitPrevention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerBeginExploitPreventionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	USceneComponent* InteractorRoot = NewObject<USceneComponent>(InteractorPawn);
	InteractorPawn->SetRootComponent(InteractorRoot);
	InteractorRoot->RegisterComponent();
	InteractorPawn->SetActorLocation(FVector(0.f, 0.f, 0.f));

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->bCheckLineOfSight = true;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	USceneComponent* TargetRoot = NewObject<USceneComponent>(TargetActor);
	TargetActor->SetRootComponent(TargetRoot);
	TargetRoot->RegisterComponent();
	TargetActor->SetActorLocationAndRotation(FVector(200.f, 0.f, 0.f), FRotator(0.f, 0.f, 0.f));

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	Interactable->SetupAttachment(TargetRoot);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();
	Interactable->SetMaxInteractionAngle(60.f);

	UEI_TestValidationReasonListener* ReasonListener = NewObject<UEI_TestValidationReasonListener>(InteractorPawn);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(ReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1) 视线遮挡拦截：在玩家与目标之间放置阻挡墙
	AActor* WallActor = TestWorld->SpawnActor<AActor>();
	UBoxComponent* WallBox = NewObject<UBoxComponent>(WallActor);
	WallBox->InitBoxExtent(FVector(10.f, 100.f, 100.f));
	WallBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	WallBox->SetCollisionResponseToAllChannels(ECR_Block);
	WallActor->SetRootComponent(WallBox);
	WallBox->RegisterComponent();
	WallActor->SetActorLocation(FVector(100.f, 0.f, 0.f));

	ReasonListener->bCalled = false;
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	TestTrue(TEXT("LoS blocked: validation callback called"), ReasonListener->bCalled);
	TestFalse(TEXT("LoS blocked: request rejected"), ReasonListener->bAccepted);
	TestTrue(TEXT("LoS blocked: reason text matches"), ReasonListener->Reason.Contains(TEXT("Line of Sight Blocked")));
	TestNull(TEXT("LoS blocked: occupancy lock not granted"), Interactable->GetOccupyingInteractor());
	TestNull(TEXT("LoS blocked: ServerHoldTarget not set"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get());

	// 销毁遮挡墙
	WallActor->Destroy();

	// 2) 方位角背身拦截：玩家处于目标正后方 (目标在 (200, 0, 0) 朝向 +X，玩家在 (0, 0, 0) 朝向目标的背面)
	ReasonListener->bCalled = false;
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	TestTrue(TEXT("Behind cone: validation callback called"), ReasonListener->bCalled);
	TestFalse(TEXT("Behind cone: request rejected"), ReasonListener->bAccepted);
	TestTrue(TEXT("Behind cone: reason text matches"), ReasonListener->Reason.Contains(TEXT("Directional Cone Validation Failed")));
	TestNull(TEXT("Behind cone: occupancy lock not granted"), Interactable->GetOccupyingInteractor());
	TestNull(TEXT("Behind cone: ServerHoldTarget not set"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get());

	// 3) 合法正前方交互：玩家移至目标正前方 (300, 0, 0)
	InteractorPawn->SetActorLocation(FVector(300.f, 0.f, 0.f));
	ReasonListener->bCalled = false;
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	TestEqual(TEXT("Valid front interaction grants occupancy lock"), Interactable->GetOccupyingInteractor(), Interactor);
	TestEqual(TEXT("Valid front interaction sets ServerHoldTarget"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get(), static_cast<UObject*>(Interactable));

	// 释放锁定
	Interactor->Server_CancelInteractTarget(TargetActor, Interactable);
	TestNull(TEXT("Cancel releases occupancy lock"), Interactable->GetOccupyingInteractor());

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_SyncTransformTest,
	"ExampleInteraction.3A.SyncTransform",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_SyncTransformTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	// 1) 未悬停时，GetCurrentInteractionSyncTransform 返回 Identity
	TestEqual(TEXT("No hover returns identity transform"),
		Interactor->GetCurrentInteractionSyncTransform(), FTransform::Identity);

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	USceneComponent* RootComp = NewObject<USceneComponent>(TargetActor);
	TargetActor->SetRootComponent(RootComp);
	RootComp->RegisterComponent();
	TargetActor->SetActorLocationAndRotation(FVector(200.f, 50.f, 10.f), FRotator(0.f, 90.f, 0.f));

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	Interactable->SetupAttachment(RootComp);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();
	Interactable->SetRelativeLocationAndRotation(FVector(20.f, 0.f, 0.f), FRotator(0.f, 0.f, 0.f));

	// 2) 无 Socket 时，GetInteractionSyncTransform 回退为组件自身世界 Transform
	const FTransform ExpectedCompTransform = Interactable->GetComponentTransform();
	const FTransform ActualSyncTransform = Interactable->GetInteractionSyncTransform();
	TestTrue(TEXT("Sync transform matches component transform when no socket"),
		ActualSyncTransform.Equals(ExpectedCompTransform));

	// 3) 设置悬停目标后，Interactor 能够通过 GetCurrentInteractionSyncTransform 获取对齐变换
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	const FTransform HoverSyncTransform = Interactor->GetCurrentInteractionSyncTransform();
	TestTrue(TEXT("Hover sync transform matches component sync transform"),
		HoverSyncTransform.Equals(ActualSyncTransform));

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_PhaseOldValueTrackingTest,
	"ExampleInteraction.3A.PhaseOldValueTracking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_PhaseOldValueTrackingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_TestPhaseListener* Listener = NewObject<UEI_TestPhaseListener>(TargetActor);
	Interactable->OnInteractionPhaseChanged.AddDynamic(Listener, &UEI_TestPhaseListener::OnPhaseChanged);

	// 1) 初始状态必须是 Idle
	TestEqual(TEXT("Initial phase is Idle"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	// 2) 切入 ActiveLoop
	Interactable->SetCurrentPhase(EEI_InteractionPhase::ActiveLoop);
	TestEqual(TEXT("1st transition call count"), Listener->CallCount, 1);
	TestEqual(TEXT("1st transition new phase"), Listener->LastNewPhase, EEI_InteractionPhase::ActiveLoop);
	TestEqual(TEXT("1st transition old phase"), Listener->LastOldPhase, EEI_InteractionPhase::Idle);

	// 3) 重复设置同一状态不应触发广播
	Interactable->SetCurrentPhase(EEI_InteractionPhase::ActiveLoop);
	TestEqual(TEXT("Duplicate phase does not broadcast"), Listener->CallCount, 1);

	// 4) 模拟客户端网络复制 OnRep_CurrentPhase
	Interactable->CurrentPhase = EEI_InteractionPhase::Completing;
	Interactable->OnRep_CurrentPhase(EEI_InteractionPhase::ActiveLoop);
	TestEqual(TEXT("OnRep call count"), Listener->CallCount, 2);
	TestEqual(TEXT("OnRep new phase"), Listener->LastNewPhase, EEI_InteractionPhase::Completing);
	TestEqual(TEXT("OnRep old phase"), Listener->LastOldPhase, EEI_InteractionPhase::ActiveLoop);

	// 5) 冷却阶段及重置回退
	Interactable->SetCurrentPhase(EEI_InteractionPhase::Cooldown);
	TestEqual(TEXT("Cooldown new phase"), Listener->LastNewPhase, EEI_InteractionPhase::Cooldown);
	TestEqual(TEXT("Cooldown old phase"), Listener->LastOldPhase, EEI_InteractionPhase::Completing);

	Interactable->ResetInteractionCooldown();
	TestEqual(TEXT("Reset cooldown resets to Idle"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);
	TestEqual(TEXT("Reset cooldown new phase"), Listener->LastNewPhase, EEI_InteractionPhase::Idle);
	TestEqual(TEXT("Reset cooldown old phase"), Listener->LastOldPhase, EEI_InteractionPhase::Cooldown);

	TestWorld->DestroyWorld(false);
	return true;
}

// ==============================================================================
// 二次代码审查专属自动化回归测试集 (3A Features & Edge Cases)
// ==============================================================================

// 1. 自定义按键在感知重叠与 Hover 变更时自绑定测试 (无需手动调用 TryBindInteractionInput)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AutoBindOnDetectionAndHoverTest,
	"ExampleInteraction.3A.AutoBindOnDetectionAndHover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AutoBindOnDetectionAndHoverTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC spawn"), PC) || !TestNotNull(TEXT("Pawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);
	PC->Possess(InteractorPawn);

	USceneComponent* InteractorRoot = NewObject<USceneComponent>(InteractorPawn);
	InteractorPawn->SetRootComponent(InteractorRoot);
	InteractorRoot->RegisterComponent();
	InteractorPawn->SetActorLocation(FVector(0.f, 0.f, 0.f));

	UEnhancedInputComponent* EnhancedInput = NewObject<UEnhancedInputComponent>(InteractorPawn);
	InteractorPawn->InputComponent = Cast<UInputComponent>(EnhancedInput);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	UEI_InteractionKey* CustomKey = NewObject<UEI_InteractionKey>(TestWorld);
	UInputAction* CustomAction = NewObject<UInputAction>(TestWorld);
	CustomKey->InputAction = CustomAction;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UBoxComponent* TargetBox = NewObject<UBoxComponent>(TargetActor);
	TargetBox->InitBoxExtent(FVector(50.f, 50.f, 50.f));
	TargetBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TargetBox->SetCollisionResponseToAllChannels(ECR_Block);
	TargetActor->SetRootComponent(TargetBox);
	TargetBox->RegisterComponent();
	TargetActor->SetActorLocation(FVector(100.f, 0.f, 0.f));

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->InteractableData.InteractionKey = CustomKey;
	Interactable->RegisterComponent();

	// 激活检测时应自绑定已存在的配置
	Interactor->SetDetectionActive(true);

	// 触发感知更新：BoxTrace 扫到 TargetActor，自动设置 Hovering 并完成按键绑定
	Interactor->DetectionFrequency = 0.0f;
	Interactor->UpdateDetection(0.01f);

	TestTrue(TEXT("Custom action bound automatically via UpdateDetection"), FEI_InteractionTestHelper::BoundInputActions(Interactor).Contains(CustomAction));

	TestWorld->DestroyWorld(false);
	return true;
}

// 2. UI 进度条背景显隐校验测试 (除 Press 外所有模式均需显示 Background)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_WidgetProgressVisibilityTest,
	"ExampleInteraction.3A.WidgetProgressVisibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_WidgetProgressVisibilityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_TestPromptWidget* Widget = NewObject<UEI_TestPromptWidget>(TargetActor);
	UImage* Background = NewObject<UImage>(Widget, TEXT("Background"));
	Widget->Background = Background;

	// Press 模式：隐藏进度背景
	Interactable->SetInteractionType(EEI_InteractionType::EIT_Press);
	Interactable->ApplyInteractionModeToWidget(Widget);
	TestEqual(TEXT("Press mode background collapsed"), Background->GetVisibility(), ESlateVisibility::Collapsed);

	// HoldWithDecay 模式：必须显示进度背景
	Interactable->SetInteractionType(EEI_InteractionType::EIT_HoldWithDecay);
	Interactable->ApplyInteractionModeToWidget(Widget);
	TestEqual(TEXT("HoldWithDecay mode background visible"), Background->GetVisibility(), ESlateVisibility::HitTestInvisible);

	// Mash 连打模式：必须显示进度背景
	Interactable->SetInteractionType(EEI_InteractionType::EIT_Mash);
	Interactable->ApplyInteractionModeToWidget(Widget);
	TestEqual(TEXT("Mash mode background visible"), Background->GetVisibility(), ESlateVisibility::HitTestInvisible);

	// TimedWindow 时机校准模式：必须显示进度背景
	Interactable->SetInteractionType(EEI_InteractionType::EIT_TimedWindow);
	Interactable->ApplyInteractionModeToWidget(Widget);
	TestEqual(TEXT("TimedWindow mode background visible"), Background->GetVisibility(), ESlateVisibility::HitTestInvisible);

	TestWorld->DestroyWorld(false);
	return true;
}

// 3. EIT_HoldWithDecay 联机客户端间歇按压防作弊校验测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_HoldWithDecayClientServerTest,
	"ExampleInteraction.3A.HoldWithDecayClientServer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_HoldWithDecayClientServerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	// 远程客户端 Controller (非本地控制)
	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	PC->Possess(InteractorPawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData HoldData;
	HoldData.InteractionType = EEI_InteractionType::EIT_HoldWithDecay;
	HoldData.InteractionDuration = 2.0f;
	HoldData.DecayRate = 0.5f;
	Interactable->SetInteractableData(HoldData);

	UEI_TestValidationReasonListener* ReasonListener = NewObject<UEI_TestValidationReasonListener>(Interactor);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(ReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1) 客户端发起第一次长按
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	TestTrue(TEXT("ServerHoldTarget is valid"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).IsValid());

	// 模拟按住 1.5s
	FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) = TestWorld->GetTimeSeconds() - 1.5;

	// 2) 客户端中途松手
	Interactor->Server_CancelInteractTarget(TargetActor, Interactable);
	TestTrue(TEXT("ServerCumulativeHoldSeconds recorded ~1.5s"), FEI_InteractionTestHelper::ServerCumulativeHoldSeconds(Interactor) >= 1.4f);

	// 模拟松手后过了 0.4s (衰减量 = 0.4 * 0.5 * 2.0 = 0.4s -> 剩余 1.1s)
	FEI_InteractionTestHelper::ServerLastReleaseTime(Interactor) = TestWorld->GetTimeSeconds() - 0.4;

	// 3) 客户端再次按下发起长按
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	TestTrue(TEXT("ServerCumulativeHoldSeconds decayed to ~1.1s"), FMath::IsNearlyEqual(static_cast<float>(FEI_InteractionTestHelper::ServerCumulativeHoldSeconds(Interactor)), 1.1f, 0.1f));

	// 模拟第二次按住 0.7s (总时长 1.1s + 0.7s = 1.8s >= 2.0 * 0.8 = 1.6s)
	FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) = TestWorld->GetTimeSeconds() - 0.7;

	// 4) 客户端完成长按发送 RPC
	ReasonListener->bCalled = false;
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Hold);

	TestTrue(TEXT("Validation should be called"), ReasonListener->bCalled);
	TestTrue(TEXT("HoldWithDecay validation accepted"), ReasonListener->bAccepted);
	TestEqual(TEXT("No failure reason"), ReasonListener->Reason, FString(TEXT("")));

	TestWorld->DestroyWorld(false);
	return true;
}

// 4. EIT_Mash 量纲归一化与衰减归零释放独占锁测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_MashScalingAndLockReleaseTest,
	"ExampleInteraction.3A.MashScalingAndLockRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_MashScalingAndLockReleaseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	FEI_InteractableData MashData;
	MashData.InteractionType = EEI_InteractionType::EIT_Mash;
	MashData.InteractionDuration = 3.0f; // 3 秒满条
	MashData.MashIncrement = 0.2f;      // 每次按键增加 20% (即 0.6 秒)
	MashData.MaxMashFrequency = 0.0f;
	MashData.DecayRate = 1.0f;          // 每秒衰减 1.0 * Duration = 3.0 秒
	Interactable->SetInteractableData(MashData);

	// 点击第 1 次: 增加 0.6s -> Percent 应为 0.6 / 3.0 = 0.2f
	Interactor->InteractionInput(Key, true);
	Interactor->InteractionInput(Key, false);

	TestTrue(TEXT("Mash 1st tap time is 0.6s"), FMath::IsNearlyEqual(Interactable->GetInteractionTime(), 0.6f, 0.05f));
	const float Percent1 = Interactable->SetCurrentInteractionTime(Interactable->GetInteractionTime(), Interactor);
	TestTrue(TEXT("Mash 1st tap percent is 0.2f, not clamped to 0.6f"), FMath::IsNearlyEqual(Percent1, 0.2f, 0.05f));
	TestTrue(TEXT("Target is reserved during active mash"), Interactable->GetOccupyingInteractor() == Interactor);

	// 驱动一帧衰减 (0.5s 衰减 0.5 * 1.0 * 3.0 = 1.5s -> 彻底归零)
	Interactor->UpdateInteraction(0.5f);
	TestEqual(TEXT("Time decayed to 0"), Interactable->GetInteractionTime(), 0.f);
	TestNull(TEXT("Lock released after decay to 0"), Interactable->GetOccupyingInteractor());
	TestEqual(TEXT("Phase returned to Idle"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	TestWorld->DestroyWorld(false);
	return true;
}

// 5. 角色销毁 / 玩家断线时释放独占锁测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_DisconnectLockReleaseTest,
	"ExampleInteraction.3A.DisconnectLockRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_DisconnectLockReleaseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	InteractorPawn->DispatchBeginPlay();
	TargetActor->DispatchBeginPlay();

	// 模拟服务端收到长按锁定
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	TestEqual(TEXT("Target reserved"), Interactable->GetOccupyingInteractor(), Interactor);
	TestEqual(TEXT("ServerHoldTarget set"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get(), static_cast<UObject*>(Interactable));
	TestEqual(TEXT("Phase is ActiveLoop"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);

	// 模拟玩家断线/角色死亡触发 EndPlay
	FEI_InteractionTestHelper::CallEndPlay(Interactor, EEndPlayReason::Destroyed);

	TestNull(TEXT("OccupyingInteractor released on disconnect"), Interactable->GetOccupyingInteractor());
	TestEqual(TEXT("Phase reset to Idle on disconnect"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);
	TestNull(TEXT("ServerHoldTarget reset"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get());

	TestWorld->DestroyWorld(false);
	return true;
}

// 6. 交互后 Cooldown 阶段保持与定时重置测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_PhaseCooldownAndTimerTest,
	"ExampleInteraction.3A.PhaseCooldownAndTimer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_PhaseCooldownAndTimerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.DelayBetweenInteraction = 0.5f;
	Interactable->SetInteractableData(Data);

	// 服务端执行交互
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Press);

	// 验证阶段必须为 Cooldown（不可被 Completing 覆盖）
	TestEqual(TEXT("CurrentPhase is Cooldown after interaction with delay"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Cooldown);

	// 重置冷却后应恢复 Idle
	Interactable->ResetInteractionCooldown();
	TestEqual(TEXT("CurrentPhase is Idle after ResetInteractionCooldown"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	TestWorld->DestroyWorld(false);
	return true;
}

// 7. 纯接口实现预测交互自动回退测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_InterfacePredictedFallbackTest,
	"ExampleInteraction.3A.InterfacePredictedFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_InterfacePredictedFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AEI_TestInterfaceActor* TargetActor = TestWorld->SpawnActor<AEI_TestInterfaceActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	TargetActor->bInteracted = false;
	TargetActor->bLastIsLocal = false;

	// 调用预测交互，目标未提供预测重写，应自动回退到 EI_ExecuteInteraction 并设置 bIsLocal=true
	const bool bSuccess = IEI_InteractableInterface::EI_TryExecutePredictedInteraction(TargetActor, Interactor, EEI_InteractionTriggerType::EITT_Press);
	TestTrue(TEXT("TryExecutePredictedInteraction succeeds"), bSuccess);
	TestTrue(TEXT("Target executed interaction"), TargetActor->bInteracted);
	TestTrue(TEXT("Target executed with bIsLocal=true"), TargetActor->bLastIsLocal);

	TestWorld->DestroyWorld(false);
	return true;
}

// 8. 纯接口 Actor 在 CanInteract 校验失败时不被计入冷却表测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_InterfaceCooldownOrderTest,
	"ExampleInteraction.3A.InterfaceCooldownOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_InterfaceCooldownOrderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AEI_TestInterfaceActor* TargetActor = TestWorld->SpawnActor<AEI_TestInterfaceActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	TargetActor->CustomData.DelayBetweenInteraction = 1.0f;
	TargetActor->bCustomCanInteract = false; // 目标不可交互

	Interactor->Server_InteractTarget(TargetActor, nullptr, EEI_InteractionTriggerType::EITT_Press);

	// 校验拒绝时不应被加入 ServerActorLastInteractionTimes 冷却表
	TestFalse(TEXT("Target rejected should not be added to cooldown table"), FEI_InteractionTestHelper::ServerActorLastInteractionTimes(Interactor).Contains(TargetActor));

	TestWorld->DestroyWorld(false);
	return true;
}

// 9. 时长校验失败 (Hold Duration Validation Failed) 时独占锁与状态彻底释放测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_DurationValidationLockReleaseTest,
	"ExampleInteraction.3A.DurationValidationLockRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_DurationValidationLockReleaseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Pawn spawn"), InteractorPawn) || !TestNotNull(TEXT("PC spawn"), PC))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC->Possess(InteractorPawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData HoldData;
	HoldData.InteractionType = EEI_InteractionType::EIT_Hold;
	HoldData.InteractionDuration = 2.0f;
	Interactable->SetInteractableData(HoldData);

	UEI_TestValidationReasonListener* ReasonListener = NewObject<UEI_TestValidationReasonListener>(Interactor);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(ReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1) 客户端正常开始长按锁定
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	TestEqual(TEXT("Target is reserved"), Interactable->GetOccupyingInteractor(), Interactor);
	TestEqual(TEXT("Phase is ActiveLoop"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);

	// 2) 客户端仅按了 0.1s 就强行发送完成 RPC (外挂/时钟作弊)
	FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) = TestWorld->GetTimeSeconds() - 0.1;
	ReasonListener->bCalled = false;
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Hold);

	// 3) 校验服务端坚决拒绝，并立即释放占用锁、清理 ServerHoldTarget、恢复阶段为 Idle (CORE-P0-04 / CORE-P1-08)
	TestTrue(TEXT("Validation callback called"), ReasonListener->bCalled);
	TestFalse(TEXT("Validation rejected"), ReasonListener->bAccepted);
	TestEqual(TEXT("Failure reason match"), ReasonListener->Reason, FString(TEXT("Hold Duration Validation Failed")));
	TestNull(TEXT("OccupyingInteractor released immediately on duration rejection"), Interactable->GetOccupyingInteractor());
	TestNull(TEXT("ServerHoldTarget cleared immediately on duration rejection"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get());
	TestEqual(TEXT("Phase reset to Idle immediately on duration rejection"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	// 4) 客户端后续松开按键触发 CancelInteract 保持幂等安全
	Interactor->Server_CancelInteractTarget(TargetActor, Interactable);
	TestNull(TEXT("OccupyingInteractor remains null after cancel"), Interactable->GetOccupyingInteractor());
	TestNull(TEXT("ServerHoldTarget remains null after cancel"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get());
	TestEqual(TEXT("Phase remains Idle after cancel"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	TestWorld->DestroyWorld(false);
	return true;
}

// 10. ServerHoldStartTime <= 0.0 时长绕过防作弊拦截测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_HoldStartTimeZeroRejectionTest,
	"ExampleInteraction.3A.HoldStartTimeZeroRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_HoldStartTimeZeroRejectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Pawn spawn"), InteractorPawn) || !TestNotNull(TEXT("PC spawn"), PC))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC->Possess(InteractorPawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData HoldData;
	HoldData.InteractionType = EEI_InteractionType::EIT_Hold;
	HoldData.InteractionDuration = 1.0f;
	Interactable->SetInteractableData(HoldData);

	UEI_TestValidationReasonListener* ReasonListener = NewObject<UEI_TestValidationReasonListener>(Interactor);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(ReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 客户端未调用 BeginInteractTarget 或已松手 (ServerHoldStartTime = 0.0)，强行调用 Server_InteractTarget
	FEI_InteractionTestHelper::ServerHoldTarget(Interactor) = Interactable;
	FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) = 0.0;
	ReasonListener->bCalled = false;
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Hold);

	TestTrue(TEXT("Validation callback called"), ReasonListener->bCalled);
	TestFalse(TEXT("Validation rejected for 0.0 start time"), ReasonListener->bAccepted);
	TestEqual(TEXT("Hold Not Initiated reason match"), ReasonListener->Reason, FString(TEXT("Hold Not Initiated")));
	TestNull(TEXT("ServerHoldTarget reset"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get());

	TestWorld->DestroyWorld(false);
	return true;
}

// 11. 客户端延迟 Possess / InputComponent 异步注入自绑定测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_DelayedPossessInputBindingTest,
	"ExampleInteraction.3A.DelayedPossessInputBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_DelayedPossessInputBindingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC spawn"), PC) || !TestNotNull(TEXT("Pawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);

	USceneComponent* InteractorRoot = NewObject<USceneComponent>(InteractorPawn);
	InteractorPawn->SetRootComponent(InteractorRoot);
	InteractorRoot->RegisterComponent();

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(TestWorld);
	UInputAction* Action = NewObject<UInputAction>(TestWorld);
	Key->InputAction = Action;
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;

	// 初始状态：Pawn 未被 Possess 且无 InputComponent，自绑定无法执行
	Interactor->SetDetectionActive(true);
	TestFalse(TEXT("Input not bound yet"), FEI_InteractionTestHelper::bInteractionInputBound(Interactor));

	// 模拟联机客户端第 2 帧完成 Possess 与 InputComponent 注入
	PC->Possess(InteractorPawn);
	UEnhancedInputComponent* EnhancedInput = NewObject<UEnhancedInputComponent>(InteractorPawn);
	InteractorPawn->InputComponent = Cast<UInputComponent>(EnhancedInput);

	// 在无新 overlap、无 hover 变化的情况下驱动一次 UpdateDetection
	Interactor->DetectionFrequency = 0.0f;
	Interactor->UpdateDetection(0.01f);

	TestTrue(TEXT("Input bound automatically after delayed possess"), FEI_InteractionTestHelper::bInteractionInputBound(Interactor));
	TestTrue(TEXT("Action bound in EnhancedInputComponent"), FEI_InteractionTestHelper::BoundInputActions(Interactor).Contains(Action));

	TestWorld->DestroyWorld(false);
	return true;
}

// 12. 客户端本地预测与冷却阶段流转时序测试 (Completing -> Cooldown -> Idle)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ClientPhaseCooldownSequenceTest,
	"ExampleInteraction.3A.ClientPhaseCooldownSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ClientPhaseCooldownSequenceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	// 客户端 Pawn
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.DelayBetweenInteraction = 0.5f;
	Interactable->SetInteractableData(Data);

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	// 客户端发起 Press 交互
	Interactor->InteractionInput(Key, true);

	// 验证阶段已成功转入 Cooldown，未被本地预测的 Completing 覆盖
	TestEqual(TEXT("Client phase transitioned to Cooldown"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Cooldown);

	// 重置冷却后应恢复 Idle
	Interactable->ResetInteractionCooldown();
	TestEqual(TEXT("Client phase reset to Idle"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	TestWorld->DestroyWorld(false);
	return true;
}

// 13. 多动作交互选项列表 (InteractionOptions) 按键自绑定测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_InteractionOptionsAutoBindTest,
	"ExampleInteraction.3A.InteractionOptionsAutoBind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_InteractionOptionsAutoBindTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC spawn"), PC) || !TestNotNull(TEXT("Pawn spawn"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);
	PC->Possess(InteractorPawn);

	USceneComponent* InteractorRoot = NewObject<USceneComponent>(InteractorPawn);
	InteractorPawn->SetRootComponent(InteractorRoot);
	InteractorRoot->RegisterComponent();

	UEnhancedInputComponent* EnhancedInput = NewObject<UEnhancedInputComponent>(InteractorPawn);
	InteractorPawn->InputComponent = Cast<UInputComponent>(EnhancedInput);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	// 配置两个选项带不同按键
	UEI_InteractionKey* OptionKeyA = NewObject<UEI_InteractionKey>(TestWorld);
	UInputAction* ActionA = NewObject<UInputAction>(TestWorld);
	OptionKeyA->InputAction = ActionA;

	UEI_InteractionKey* OptionKeyB = NewObject<UEI_InteractionKey>(TestWorld);
	UInputAction* ActionB = NewObject<UInputAction>(TestWorld);
	OptionKeyB->InputAction = ActionB;

	FEI_InteractionOption OptionA;
	OptionA.InteractionKey = OptionKeyA;
	FEI_InteractionOption OptionB;
	OptionB.InteractionKey = OptionKeyB;

	FEI_InteractableData Data;
	Data.InteractionOptions.Add(OptionA);
	Data.InteractionOptions.Add(OptionB);
	Interactable->SetInteractableData(Data);

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	Interactor->TryBindInteractionInput();

	TestTrue(TEXT("Option A action bound"), FEI_InteractionTestHelper::BoundInputActions(Interactor).Contains(ActionA));
	TestTrue(TEXT("Option B action bound"), FEI_InteractionTestHelper::BoundInputActions(Interactor).Contains(ActionB));

	TestWorld->DestroyWorld(false);
	return true;
}

// 14. 网络复制/数据表加载下 OverrideWidgetClass 缓存刷新与 InteractionOptions 软引用预加载测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ReplicationWidgetClassAndSoftKeyPreloadTest,
	"ExampleInteraction.3A.ReplicationWidgetClassAndSoftKeyPreload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ReplicationWidgetClassAndSoftKeyPreloadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	// 1. 验证 OverrideWidgetClass 优先级高于组件自身的 WidgetClass
	Interactable->SetWidgetClass(UEI_TestPromptWidget::StaticClass());
	Interactable->InteractableData.OverrideWidgetClass = UUserWidget::StaticClass();
	Interactable->OnReplicated_InteractableData();
	TestTrue(TEXT("OverrideWidgetClass takes precedence over component WidgetClass"),
		Interactable->GetInteractionPromptWidgetClass() == UUserWidget::StaticClass());

	// 2. 验证 OverrideWidgetClass 为空时安全回退至组件 WidgetClass
	Interactable->InteractableData.OverrideWidgetClass = nullptr;
	Interactable->OnReplicated_InteractableData();
	TestTrue(TEXT("Falls back to component WidgetClass when OverrideWidgetClass is null"),
		Interactable->GetInteractionPromptWidgetClass() == UEI_TestPromptWidget::StaticClass());

	// 3. 验证当组件 WidgetClass 亦为空时安全回退至全局设置默认 WidgetClass
	Interactable->SetWidgetClass(nullptr);
	TestTrue(TEXT("Falls back to global default prompt widget class when all are null"),
		Interactable->GetInteractionPromptWidgetClass() != nullptr && Interactable->GetInteractionPromptWidgetClass() != UEI_TestPromptWidget::StaticClass());

	// 4. 验证 SetInteractableDataBasedOnDataTable 自动更新 OverrideWidgetClass 缓存并覆盖组件默认
	Interactable->SetWidgetClass(UEI_TestPromptWidget::StaticClass());
	UDataTable* DataTable = NewObject<UDataTable>(TestWorld);
	DataTable->RowStruct = FEI_InteractableData::StaticStruct();
	FEI_InteractableData RowData;
	RowData.InteractionType = EEI_InteractionType::EIT_Press;
	RowData.OverrideWidgetClass = UUserWidget::StaticClass();
	DataTable->AddRow(FName("TestRow"), RowData);

	Interactable->SetInteractableDataBasedOnDataTable(DataTable, FName("TestRow"));
	TestTrue(TEXT("DataTable loading caches OverrideWidgetClass over component WidgetClass"),
		Interactable->GetInteractionPromptWidgetClass() == UUserWidget::StaticClass());

	// 5. 验证 InteractionOptions 中未加载软引用按键在 CacheInteractionKey 时自动预加载，并防御空键与非法路径
	const FSoftObjectPath SoftKeyPath(TEXT("/ExampleInteraction/Data/B_EI_SimpleInteractionKey.B_EI_SimpleInteractionKey"));
	const FSoftObjectPath InvalidKeyPath(TEXT("/ExampleInteraction/Data/NonExistentKey.NonExistentKey"));

	FEI_InteractionOption SoftOption;
	SoftOption.InteractionKey = TSoftObjectPtr<UEI_InteractionKey>(SoftKeyPath);

	FEI_InteractionOption NullOption;
	NullOption.InteractionKey = nullptr;

	FEI_InteractionOption InvalidOption;
	InvalidOption.InteractionKey = TSoftObjectPtr<UEI_InteractionKey>(InvalidKeyPath);

	Interactable->InteractableData.InteractionOptions.Reset();
	Interactable->InteractableData.InteractionOptions.Add(SoftOption);
	Interactable->InteractableData.InteractionOptions.Add(NullOption);
	Interactable->InteractableData.InteractionOptions.Add(InvalidOption);

	Interactable->CacheInteractionKey();

	const FEI_InteractionOption& LoadedOption = Interactable->GetInteractableData().InteractionOptions[0];
	TestTrue(TEXT("Soft InteractionKey is resolved after CacheInteractionKey"), LoadedOption.InteractionKey.IsValid());
	TestNotNull(TEXT("Option.InteractionKey.Get() returns loaded key"), LoadedOption.InteractionKey.Get());

	const FEI_InteractionOption& EmptyOption = Interactable->GetInteractableData().InteractionOptions[1];
	TestTrue(TEXT("Null Option remains null without crash"), EmptyOption.InteractionKey.IsNull());

	const FEI_InteractionOption& BadOption = Interactable->GetInteractableData().InteractionOptions[2];
	TestFalse(TEXT("Invalid Option safely fails to resolve"), BadOption.InteractionKey.IsValid());

	TestWorld->DestroyWorld(false);
	return true;
}

// 15. QTE 判定失败 (TimedFail) 不得触发成功事件，正确广播 OnInteractionFailed 并还原至 Idle
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_TimedWindowFailNoSuccessBroadcastTest,
	"ExampleInteraction.3A.TimedWindowFailNoSuccessBroadcast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_TimedWindowFailNoSuccessBroadcastTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	FEI_InteractableData TimedData;
	TimedData.InteractionType = EEI_InteractionType::EIT_TimedWindow;
	TimedData.InteractionDuration = 1.0f;
	TimedData.TimedWindowStart = 0.4f;
	TimedData.TimedWindowEnd = 0.8f;
	TimedData.AbortPhaseDuration = 0.0f;
	Interactable->SetInteractableData(TimedData);

	UEI_TestInteractionListener* SuccessListener = NewObject<UEI_TestInteractionListener>(TestWorld);
	Interactable->OnInteract.AddDynamic(SuccessListener, &UEI_TestInteractionListener::OnInteractCallback);
	Interactor->OnInteract.AddDynamic(SuccessListener, &UEI_TestInteractionListener::OnPlayerInteractCallback);

	UEI_TestFailListener* FailListener = NewObject<UEI_TestFailListener>(TestWorld);
	Interactable->OnInteractionFailed.AddDynamic(FailListener, &UEI_TestFailListener::OnComponentFailed);
	Interactor->OnInteractionFailed.AddDynamic(FailListener, &UEI_TestFailListener::OnPlayerFailed);

	// 启动交互 (按一下启动游标)
	Interactor->InteractionInput(Key, true);
	Interactor->InteractionInput(Key, false);
	// 推进时长超时 (1.1s > 1.0s) -> 触发 TimedFail
	Interactor->UpdateInteraction(1.1f);

	TestEqual(TEXT("No success broadcast on interactable"), SuccessListener->ServerCount, 0);
	TestEqual(TEXT("No success broadcast on interactor"), SuccessListener->PlayerInteractCount, 0);
	TestTrue(TEXT("Fail broadcast called on component"), FailListener->ComponentFailCount > 0);
	TestTrue(TEXT("Fail broadcast called on player"), FailListener->PlayerFailCount > 0);
	TestEqual(TEXT("Phase returns to Idle on fail with zero abort duration"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	TestWorld->DestroyWorld(false);
	return true;
}

// 16. EIT_Mash 连打阻尼衰减归零触发 MashFail、释放占用锁并还原至 Idle
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_MashDecayToZeroTriggersMashFailTest,
	"ExampleInteraction.3A.MashDecayToZeroTriggersMashFail",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_MashDecayToZeroTriggersMashFailTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	FEI_InteractableData MashData;
	MashData.InteractionType = EEI_InteractionType::EIT_Mash;
	MashData.InteractionDuration = 5.0f;
	MashData.MashIncrement = 0.2f; // 每次点击 1.0s
	MashData.MaxMashFrequency = 0.0f;
	MashData.DecayRate = 1.0f; // 5.0s / s
	MashData.AbortPhaseDuration = 0.0f;
	Interactable->SetInteractableData(MashData);

	UEI_TestFailListener* FailListener = NewObject<UEI_TestFailListener>(TestWorld);
	Interactable->OnInteractionFailed.AddDynamic(FailListener, &UEI_TestFailListener::OnComponentFailed);
	Interactor->OnInteractionFailed.AddDynamic(FailListener, &UEI_TestFailListener::OnPlayerFailed);

	// 点击一次：累加 1.0s 进度，建立占用独占锁
	Interactor->InteractionInput(Key, true);
	Interactor->InteractionInput(Key, false);
	TestTrue(TEXT("Mash progress active"), Interactable->GetInteractionTime() > 0.f);
	TestTrue(TEXT("Target is reserved during active mash"), Interactable->IsReserved());

	// 驱动衰减归零 (0.3s * 5.0 = 1.5s > 1.0s)
	Interactor->UpdateInteraction(0.3f);
	TestEqual(TEXT("Interaction time decayed to 0"), Interactable->GetInteractionTime(), 0.0f);
	TestTrue(TEXT("Fail listener notified on component"), FailListener->ComponentFailCount > 0);
	TestTrue(TEXT("Fail listener notified on player"), FailListener->PlayerFailCount > 0);
	TestNull(TEXT("Occupying interactor released"), Interactable->GetOccupyingInteractor());
	TestEqual(TEXT("Phase is Idle"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	TestWorld->DestroyWorld(false);
	return true;
}

// 17. 服务端防作弊安全加固：连打耗时过短与时机校准超前判定被服务端拒绝
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerSecurityMashAndTimedWindowAntiCheatTest,
	"ExampleInteraction.3A.ServerSecurityMashAndTimedWindowAntiCheat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerSecurityMashAndTimedWindowAntiCheatTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	PC->Possess(InteractorPawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_TestValidationReasonListener* ReasonListener = NewObject<UEI_TestValidationReasonListener>(Interactor);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(ReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1. Mash 防作弊：Duration=10s, MashIncrement=0.1 (需要 10 次点击), MaxMashFrequency=10Hz
	// 客户端在 0.02s 内谎报完成 MashSuccess -> 服务端拒绝
	FEI_InteractableData MashData;
	MashData.InteractionType = EEI_InteractionType::EIT_Mash;
	MashData.InteractionDuration = 10.0f;
	MashData.MashIncrement = 0.1f;
	MashData.MaxMashFrequency = 10.0f;
	Interactable->SetInteractableData(MashData);

	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) = TestWorld->GetTimeSeconds() - 0.02;

	ReasonListener->bCalled = false;
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_MashSuccess);
	TestTrue(TEXT("Mash anti-cheat validation triggered"), ReasonListener->bCalled);
	TestFalse(TEXT("Impossibly fast Mash rejected"), ReasonListener->bAccepted);

	// 2. Timed 防作弊：Duration=2.0s, TimedWindowStart=0.5 (1.0s), TimedWindowEnd=0.8 (1.6s)
	// 客户端在 0.2s 时谎报已达到 TimedSuccess -> 服务端拒绝
	FEI_InteractableData TimedData;
	TimedData.InteractionType = EEI_InteractionType::EIT_TimedWindow;
	TimedData.InteractionDuration = 2.0f;
	TimedData.TimedWindowStart = 0.5f;
	TimedData.TimedWindowEnd = 0.8f;
	Interactable->SetInteractableData(TimedData);

	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) = TestWorld->GetTimeSeconds() - 0.2;

	ReasonListener->bCalled = false;
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_TimedSuccess);
	TestTrue(TEXT("Timed anti-cheat validation triggered"), ReasonListener->bCalled);
	TestFalse(TEXT("Premature TimedSuccess rejected"), ReasonListener->bAccepted);

	TestWorld->DestroyWorld(false);
	return true;
}

// 18. Server_BeginInteractTarget 准入校验：锁定或不可交互目标拒绝建立独占锁
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerBeginInteractLockedTargetRejectionTest,
	"ExampleInteraction.3A.ServerBeginInteractLockedTargetRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerBeginInteractLockedTargetRejectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	// 设置目标为禁止交互
	FEI_InteractionTestHelper::bInteractionActive(Interactable) = false;

	UEI_TestValidationReasonListener* ReasonListener = NewObject<UEI_TestValidationReasonListener>(Interactor);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(ReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 恶意客户端尝试抢先锁定不可交互目标
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);

	TestFalse(TEXT("Locked target is not reserved"), Interactable->IsReserved());
	TestNull(TEXT("No occupying interactor"), Interactable->GetOccupyingInteractor());
	TestFalse(TEXT("ServerHoldTarget cleared"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).IsValid());
	TestTrue(TEXT("Validation reason broadcast called"), ReasonListener->bCalled);
	TestFalse(TEXT("Validation rejected"), ReasonListener->bAccepted);

	TestWorld->DestroyWorld(false);
	return true;
}

// 19. InteractionOptions 单目标多动作执行与 ActionOptionTag 穿透测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_InteractionOptionsActionExecutionTest,
	"ExampleInteraction.3A.InteractionOptionsActionExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_InteractionOptionsActionExecutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	const FGameplayTag ActionTag1 = TAG_EI_Test_ActionPrimary.GetTag();
	const FGameplayTag ActionTag2 = TAG_EI_Test_ActionSecondary.GetTag();
	if (!TestTrue(TEXT("Native action option tags valid"), ActionTag1.IsValid() && ActionTag2.IsValid()))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	FEI_InteractionOption Option1;
	Option1.OptionTag = ActionTag1;
	FEI_InteractionOption Option2;
	Option2.OptionTag = ActionTag2;

	Interactable->InteractableData.InteractionOptions.Add(Option1);
	Interactable->InteractableData.InteractionOptions.Add(Option2);

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	Interactable->OnInteractWithTrigger.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractWithTriggerCallback);

	// 服务端执行指定 ActionOptionTag 的交互
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Press, ActionTag2);

	TestEqual(TEXT("Server received press"), Listener->ServerPressCount, 1);
	TestEqual(TEXT("ActionOptionTag received matches requested tag"), Listener->LastActionOptionTag, ActionTag2);

	TestWorld->DestroyWorld(false);
	return true;
}

// 20. 空间检测模式 (EEI_DetectionMode) 状态切换与重叠查询测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_OverlapDetectionModeTest,
	"ExampleInteraction.3A.OverlapDetectionMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_OverlapDetectionModeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	TestEqual(TEXT("Default detection mode is CharacterProximity"), Interactor->GetDetectionMode(), EEI_DetectionMode::DM_CharacterProximity);

	Interactor->SetDetectionMode(EEI_DetectionMode::DM_CameraProximity);
	TestEqual(TEXT("Switched detection mode to CameraProximity"), Interactor->GetDetectionMode(), EEI_DetectionMode::DM_CameraProximity);

	Interactor->SetDetectionMode(EEI_DetectionMode::DM_CharacterProximity);
	TestEqual(TEXT("Switched detection mode back to CharacterProximity"), Interactor->GetDetectionMode(), EEI_DetectionMode::DM_CharacterProximity);

	TestWorld->DestroyWorld(false);
	return true;
}

// 21. 纯接口 Actor (AEI_TestInterfaceActor) 全局世界级冷却与多玩家并发占用排他性测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_GlobalActorChestCooldownAndOccupancyTest,
	"ExampleInteraction.3A.GlobalActorChestCooldownAndOccupancy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_GlobalActorChestCooldownAndOccupancyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };
	TestWorld->TimeSeconds = 100.0;

	APlayerController* RemotePC1 = TestWorld->SpawnActor<APlayerController>();
	APawn* Pawn1 = TestWorld->SpawnActor<APawn>();
	APlayerController* RemotePC2 = TestWorld->SpawnActor<APlayerController>();
	APawn* Pawn2 = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("RemotePC1"), RemotePC1) || !TestNotNull(TEXT("Pawn1"), Pawn1) ||
		!TestNotNull(TEXT("RemotePC2"), RemotePC2) || !TestNotNull(TEXT("Pawn2"), Pawn2))
	{
		return false;
	}
	RemotePC1->Possess(Pawn1); // Non-local controller -> bIsRemoteClient == true
	RemotePC2->Possess(Pawn2);

	UEI_InteractorComponent* Interactor1 = NewObject<UEI_InteractorComponent>(Pawn1);
	Pawn1->AddInstanceComponent(Interactor1);
	Interactor1->RegisterComponent();
	Interactor1->bCheckLineOfSight = false;

	UEI_InteractorComponent* Interactor2 = NewObject<UEI_InteractorComponent>(Pawn2);
	Pawn2->AddInstanceComponent(Interactor2);
	Interactor2->RegisterComponent();
	Interactor2->bCheckLineOfSight = false;

	AEI_TestInterfaceActor* ChestActor = TestWorld->SpawnActor<AEI_TestInterfaceActor>();
	if (!TestNotNull(TEXT("ChestActor"), ChestActor)) return false;
	ChestActor->CustomData.DelayBetweenInteraction = 5.0f;
	ChestActor->CustomData.InteractionType = EEI_InteractionType::EIT_Hold;
	ChestActor->CustomData.InteractionDuration = 1.0f;

	UEI_TestValidationReasonListener* ReasonListener2 = NewObject<UEI_TestValidationReasonListener>(Interactor2);
	Interactor2->OnInteractionValidatedWithReason.AddDynamic(ReasonListener2, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1. 远端玩家 1 锁定纯接口目标
	Interactor1->Server_BeginInteractTarget(ChestActor, nullptr);

	// 2. 远端玩家 2 尝试锁定同一目标 -> 被全局并发独占锁拦截
	ReasonListener2->bCalled = false;
	Interactor2->Server_BeginInteractTarget(ChestActor, nullptr);
	TestTrue(TEXT("Player 2 begin interact validated callback"), ReasonListener2->bCalled);
	TestFalse(TEXT("Player 2 locked out by occupancy"), ReasonListener2->bAccepted);
	TestEqual(TEXT("Rejection reason is Occupied"), ReasonListener2->Reason, FString(TEXT("Interactable Occupied")));

	// 3. 推进世界时间 1.2s，玩家 1 合法完成交互
	TestWorld->TimeSeconds = 101.2;
	Interactor1->Server_InteractTarget(ChestActor, nullptr, EEI_InteractionTriggerType::EITT_Hold);
	TestTrue(TEXT("Chest interacted by Player 1"), ChestActor->bInteracted);

	// 4. 玩家 2 发起长按并推进 1.2s（仍在 5.0s 全局冷却内）-> 满足时长但被全局世界级冷却拦截
	ReasonListener2->bCalled = false;
	Interactor2->Server_BeginInteractTarget(ChestActor, nullptr);
	TestWorld->TimeSeconds = 102.4;
	Interactor2->Server_InteractTarget(ChestActor, nullptr, EEI_InteractionTriggerType::EITT_Hold);
	TestTrue(TEXT("Player 2 interact validated callback"), ReasonListener2->bCalled);
	TestFalse(TEXT("Player 2 rejected due to global cooldown"), ReasonListener2->bAccepted);
	TestEqual(TEXT("Rejection reason is Cooldown Active"), ReasonListener2->Reason, FString(TEXT("Cooldown Active")));

	return true;
}

// 22. CompletionPhaseDuration 异步完成阶段独占锁驻留与取消保护测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_CompletionPhaseDurationAsyncHoldTest,
	"ExampleInteraction.3A.CompletionPhaseDurationAsyncHold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_CompletionPhaseDurationAsyncHoldTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn1 = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor1 = NewObject<UEI_InteractorComponent>(Pawn1);
	Pawn1->AddInstanceComponent(Interactor1);
	Interactor1->RegisterComponent();

	APawn* Pawn2 = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor2 = NewObject<UEI_InteractorComponent>(Pawn2);
	Pawn2->AddInstanceComponent(Interactor2);
	Interactor2->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.CompletionPhaseDuration = 0.5f;
	Data.DelayBetweenInteraction = 1.0f;
	Interactable->SetInteractableData(Data);

	UEI_TestValidationReasonListener* ReasonListener2 = NewObject<UEI_TestValidationReasonListener>(Interactor2);
	Interactor2->OnInteractionValidatedWithReason.AddDynamic(ReasonListener2, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1. 玩家 1 执行交互
	Interactor1->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Press);

	// 2. 验证状态处于 Completing 且独占锁未被立即释放
	TestEqual(TEXT("Phase is Completing"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Completing);
	TestTrue(TEXT("Interactable remains reserved during Completing"), Interactable->IsReserved());
	TestEqual(TEXT("Occupant is still Interactor1"), Interactable->GetOccupyingInteractor(), Interactor1);

	// 3. 玩家 2 尝试介入 -> 被拦截
	ReasonListener2->bCalled = false;
	Interactor2->Server_BeginInteractTarget(TargetActor, Interactable);
	TestTrue(TEXT("Player 2 rejected"), ReasonListener2->bCalled);
	TestFalse(TEXT("Player 2 cannot reserve during Completing"), ReasonListener2->bAccepted);

	// 4. 玩家 1 尝试 CancelInteract -> Completing 阶段受保护不被重置回 Idle
	Interactor1->Server_CancelInteractTarget(TargetActor, Interactable);
	TestEqual(TEXT("Phase remains Completing after Cancel"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Completing);
	TestEqual(TEXT("Occupant remains Interactor1"), Interactable->GetOccupyingInteractor(), Interactor1);

	// 5. 模拟完成阶段结束
	Interactable->FinalizeCommitInteraction(Interactor1);
	TestEqual(TEXT("Phase transitions to Cooldown"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Cooldown);
	TestNull(TEXT("Reservation released after completion finalized"), Interactable->GetOccupyingInteractor());

	TestWorld->DestroyWorld(false);
	return true;
}

// 23. Aligning 与 Starting 阶段异步流转时序测试 (Aligning -> Starting -> ActiveLoop)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AligningAndStartingPhaseProgressionTest,
	"ExampleInteraction.3A.AligningAndStartingPhaseProgression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AligningAndStartingPhaseProgressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 2.0f;
	Data.AligningPhaseDuration = 0.5f;
	Data.StartingPhaseDuration = 0.5f;
	Interactable->SetInteractableData(Data);

	// 1. 发起交互，验证进入 Aligning 阶段并持有独占锁
	Interactable->BeginInteractionPhase(Interactor);
	TestEqual(TEXT("Phase begins in Aligning"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Aligning);
	TestTrue(TEXT("Interactable is reserved during Aligning"), Interactable->IsReserved());
	TestEqual(TEXT("Occupant is Interactor"), Interactable->GetOccupyingInteractor(), Interactor);

	// 2. 模拟对位完成推进至 Starting 阶段
	Interactable->AdvanceToStartingPhase(Interactor);
	TestEqual(TEXT("Phase advances to Starting"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Starting);
	TestTrue(TEXT("Interactable remains reserved during Starting"), Interactable->IsReserved());

	// 3. 模拟进场完成推进至 ActiveLoop 阶段
	Interactable->AdvanceToActiveLoopPhase(Interactor);
	TestEqual(TEXT("Phase advances to ActiveLoop"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);
	TestTrue(TEXT("Interactable remains reserved during ActiveLoop"), Interactable->IsReserved());

	TestWorld->DestroyWorld(false);
	return true;
}

// 24. Aligning 阶段独占锁排他与中途取消还原测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AligningPhaseCancellationTest,
	"ExampleInteraction.3A.AligningPhaseCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AligningPhaseCancellationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn1 = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor1 = NewObject<UEI_InteractorComponent>(Pawn1);
	Pawn1->AddInstanceComponent(Interactor1);
	Interactor1->RegisterComponent();

	APawn* Pawn2 = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor2 = NewObject<UEI_InteractorComponent>(Pawn2);
	Pawn2->AddInstanceComponent(Interactor2);
	Interactor2->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.AligningPhaseDuration = 1.0f;
	Data.AbortPhaseDuration = 0.5f;
	Interactable->SetInteractableData(Data);

	UEI_TestValidationReasonListener* ReasonListener2 = NewObject<UEI_TestValidationReasonListener>(Interactor2);
	Interactor2->OnInteractionValidatedWithReason.AddDynamic(ReasonListener2, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1. 玩家 1 启动 Aligning 阶段
	Interactor1->Server_BeginInteractTarget(TargetActor, Interactable);
	TestEqual(TEXT("Phase is Aligning"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Aligning);

	// 2. 玩家 2 尝试介入 -> 被独占锁拒绝
	ReasonListener2->bCalled = false;
	Interactor2->Server_BeginInteractTarget(TargetActor, Interactable);
	TestTrue(TEXT("Player 2 received response"), ReasonListener2->bCalled);
	TestFalse(TEXT("Player 2 cannot interact during Aligning"), ReasonListener2->bAccepted);
	TestEqual(TEXT("Rejection reason is Target Occupied"), ReasonListener2->Reason, FString(TEXT("Target Occupied")));

	// 3. 玩家 1 中途取消 -> 释放独占锁并清理状态
	Interactable->ReleaseReservation(Interactor1);
	TestFalse(TEXT("Reservation cleared after cancel"), Interactable->IsReserved());

	TestWorld->DestroyWorld(false);
	return true;
}

// 25. LineOfSightChannel 视线检测通道配置独立性测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_LineOfSightChannelCustomizationTest,
	"ExampleInteraction.3A.LineOfSightChannelCustomization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_LineOfSightChannelCustomizationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	// 1. 验证默认配置为 ECC_Visibility
	TestEqual(TEXT("Default LoS channel is Visibility"), Interactor->LineOfSightChannel.GetValue(), ECC_Visibility);

	// 2. 自定义视线通道为 ECC_Camera
	Interactor->LineOfSightChannel = ECC_Camera;
	TestEqual(TEXT("Custom LoS channel is Camera"), Interactor->LineOfSightChannel.GetValue(), ECC_Camera);

	// 3. 验证与 DetectionChannel 解耦
	TestEqual(TEXT("Detection channel remains Visibility"), Interactor->DetectionChannel.GetValue(), ECC_Visibility);

	TestWorld->DestroyWorld(false);
	return true;
}

// 26. Animation Scrubbing 动画帧擦除数据与更新计算测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AnimationScrubbingTest,
	"ExampleInteraction.3A.AnimationScrubbing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AnimationScrubbingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UAnimMontage* DummyMontage = NewObject<UAnimMontage>(TargetActor);
	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Mash;
	Data.InteractionDuration = 1.0f;
	Data.bEnableAnimationScrubbing = true;
	Data.ScrubStartTime = 0.2f;
	Data.ScrubEndTime = 1.8f;
	Data.InteractableMontage = DummyMontage;
	Interactable->SetInteractableData(Data);

	// 1. 验证 Scrubbing 数据配置正确生效
	TestTrue(TEXT("Animation scrubbing enabled"), Interactable->GetInteractableData().bEnableAnimationScrubbing);
	TestEqual(TEXT("Scrub start time"), Interactable->GetInteractableData().ScrubStartTime, 0.2f);
	TestEqual(TEXT("Scrub end time"), Interactable->GetInteractableData().ScrubEndTime, 1.8f);

	// 2. 驱动真实 UpdateAnimationScrubbing，断言目标/平滑进度、Pending 标志与按需 Tick 启用
	const float Progress = Interactable->SetCurrentInteractionTime(0.5f, Interactor);
	TestEqual(TEXT("Progress is 50%"), Progress, 0.5f);

	Interactable->UpdateAnimationScrubbing(Progress, Interactor);
	TestEqual(TEXT("TargetScrubPercentage set to 0.5f"), FEI_InteractionTestHelper::TargetScrubPercentage(Interactable), 0.5f);
	TestTrue(TEXT("SmoothedScrubPercentage advances toward 0.5f"),
		FEI_InteractionTestHelper::SmoothedScrubPercentage(Interactable) > 0.f &&
		FEI_InteractionTestHelper::SmoothedScrubPercentage(Interactable) <= 0.5f);
	TestTrue(TEXT("bHasPendingScrubTarget enabled"), FEI_InteractionTestHelper::bHasPendingScrubTarget(Interactable));
	TestTrue(TEXT("Interactable tick enabled on demand while scrubbing"), Interactable->IsComponentTickEnabled());
	TestTrue(TEXT("ReplicatedInteractionPercentage updated > 0"), Interactable->ReplicatedInteractionPercentage > 0);

	TestWorld->DestroyWorld(false);
	return true;
}

// 27. UEI_AnimNotifyState_QTEWindow 动态 QTE 窗口与时间膨胀测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AnimNotifyStateQTEWindowExecutionTest,
	"ExampleInteraction.3A.AnimNotifyStateQTEWindowExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AnimNotifyStateQTEWindowExecutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* CharacterActor = TestWorld->SpawnActor<AActor>();
	USkeletalMeshComponent* MeshComp = NewObject<USkeletalMeshComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(MeshComp);
	MeshComp->RegisterComponent();

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_AnimNotifyState_QTEWindow* QTENotify = NewObject<UEI_AnimNotifyState_QTEWindow>();
	QTENotify->TimedWindowStart = 0.3f;
	QTENotify->TimedWindowEnd = 0.8f;
	QTENotify->TimedSweetSpotStart = 0.5f;
	QTENotify->TimedSweetSpotEnd = 0.65f;
	QTENotify->bEnableTimeDilation = true;
	QTENotify->CustomTimeDilation = 0.2f;

	FAnimNotifyEventReference EventRef;
	const float OriginalWindowStart = Interactable->GetInteractableData().TimedWindowStart;
	UEI_InteractionWorldSubsystem* WorldSub = UEI_InteractionWorldSubsystem::Get(TestWorld);

	// 1. 触发 NotifyBegin，验证时间膨胀栈与瞬态窗口覆盖（不污染复制态 InteractableData）
	QTENotify->NotifyBegin(MeshComp, nullptr, 1.0f, EventRef);
	TestTrue(TEXT("Time dilation applied"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(TestWorld), 0.2f, 0.01f));
	if (TestNotNull(TEXT("WorldSub valid"), WorldSub)) TestTrue(TEXT("Active QTE dilation pushed"), WorldSub->HasActiveQTETimeDilation());

	float EffWinStart = 0.f, EffWinEnd = 0.f, EffSweetStart = 0.f, EffSweetEnd = 0.f;
	Interactable->GetTimedWindowBounds(EffWinStart, EffWinEnd, EffSweetStart, EffSweetEnd);
	TestEqual(TEXT("Effective window start synced"), EffWinStart, 0.3f);
	TestEqual(TEXT("Effective window end synced"), EffWinEnd, 0.8f);
	TestEqual(TEXT("Effective sweet spot start synced"), EffSweetStart, 0.5f);
	TestEqual(TEXT("Effective sweet spot end synced"), EffSweetEnd, 0.65f);
	TestEqual(TEXT("Base replicated TimedWindowStart unmutated"), Interactable->GetInteractableData().TimedWindowStart, OriginalWindowStart);
	TestEqual(TEXT("Phase is ActiveLoop"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);

	// 2. 模拟 NotifyTick 推进每网格进度
	QTENotify->NotifyTick(MeshComp, nullptr, 0.5f, EventRef);
	TestEqual(TEXT("Notify progress for MeshComp is 0.5"), QTENotify->GetCurrentProgress(MeshComp), 0.5f);

	// 3. 触发 NotifyEnd，验证时间流速栈与运行期状态彻底恢复
	QTENotify->NotifyEnd(MeshComp, nullptr, EventRef);
	TestTrue(TEXT("Time dilation restored to 1.0"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(TestWorld), 1.0f, 0.01f));
	if (WorldSub)
	{
		TestFalse(TEXT("QTE dilation stack empty after NotifyEnd"), WorldSub->HasActiveQTETimeDilation());
		TestNull(TEXT("MeshComp QTE state cleaned after NotifyEnd"), WorldSub->FindAnimNotifyQTEState(MeshComp, QTENotify));
	}

	TestWorld->DestroyWorld(false);
	return true;
}

// 28. UEI_PromptUserWidget C++ 类型解耦与接口多态测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_PromptUserWidgetBindingTest,
	"ExampleInteraction.3A.PromptUserWidgetBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_PromptUserWidgetBindingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();
	Interactable->SetDisplayText(TEXT("Bound Prompt"));

	// 验证 UEI_PromptUserWidget 接口多态能力及真实绑定刷新
	TestTrue(TEXT("UEI_PromptUserWidget implements IEI_InteractionIndicatorInterface"),
		UEI_PromptUserWidget::StaticClass()->ImplementsInterface(UEI_InteractionIndicatorInterface::StaticClass()));

	UEI_TestPromptWidget* Widget = NewObject<UEI_TestPromptWidget>(TargetActor);
	if (!TestNotNull(TEXT("TestPromptWidget"), Widget)) return false;
	Widget->DisplayText = NewObject<UTextBlock>(Widget);

	IEI_InteractionIndicatorInterface::Execute_InitializeReferences(Widget, Interactable);
	TestEqual(TEXT("Widget bound to Interactable"), Widget->GetTestBoundInteractable(), Interactable);
	TestEqual(TEXT("DisplayText populated through interface"), Widget->DisplayText->GetText().ToString(), FString(TEXT("Bound Prompt")));

	return true;
}

// 29. AnimNotifyState_QTEWindow 完整判定流、成功/失败分支与防重复累加测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AnimNotifyQTECompletionAndBranchingTest,
	"ExampleInteraction.3A.AnimNotifyQTECompletionAndBranching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AnimNotifyQTECompletionAndBranchingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* CharacterActor = TestWorld->SpawnActor<AActor>();
	USkeletalMeshComponent* MeshComp = NewObject<USkeletalMeshComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(MeshComp);
	MeshComp->RegisterComponent();

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	UEI_AnimNotifyState_QTEWindow* QTENotify = NewObject<UEI_AnimNotifyState_QTEWindow>();
	QTENotify->TimedWindowStart = 0.3f;
	QTENotify->TimedWindowEnd = 0.8f;
	QTENotify->TimedSweetSpotStart = 0.5f;
	QTENotify->TimedSweetSpotEnd = 0.7f;
	QTENotify->SuccessSectionName = TEXT("Section_Success");
	QTENotify->FailSectionName = TEXT("Section_Fail");

	FAnimNotifyEventReference EventRef;

	// 1. NotifyBegin 初始化状态
	QTENotify->NotifyBegin(MeshComp, nullptr, 2.0f, EventRef);
	TestTrue(TEXT("Interactable is in notify QTE mode"), Interactable->IsNotifyDrivenQTE());
	TestFalse(TEXT("QTE initially not completed"), Interactable->IsNotifyQTECompleted());
	TestEqual(TEXT("Phase is ActiveLoop"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);

	// 2. 验证 UpdateInteraction 不会产生重复 DeltaTime 累加
	QTENotify->NotifyTick(MeshComp, nullptr, 0.6f, EventRef);
	TestEqual(TEXT("Time set by notify tick"), Interactable->GetInteractionTime(), 0.6f);
	Interactor->UpdateInteraction(0.5f);
	TestEqual(TEXT("UpdateInteraction frozen while in notify QTE"), Interactable->GetInteractionTime(), 0.6f);

	// 3. 模拟玩家命中 QTE 成功
	Interactable->Interact(Interactor, true, EEI_InteractionTriggerType::EITT_TimedSweetSpot);
	TestTrue(TEXT("QTE marked completed after SweetSpot"), Interactable->IsNotifyQTECompleted());

	// 4. NotifyEnd 执行收尾：清理组件状态与 WorldSubsystem 每网格运行期状态（无资产级 bQTECompleted 污染）
	TestTrue(TEXT("IsQTECompleted true for MeshComp before NotifyEnd"), QTENotify->IsQTECompleted(MeshComp));
	QTENotify->NotifyEnd(MeshComp, nullptr, EventRef);
	TestFalse(TEXT("Notify QTE mode cleared"), Interactable->IsNotifyDrivenQTE());
	if (UEI_InteractionWorldSubsystem* WorldSub = UEI_InteractionWorldSubsystem::Get(TestWorld))
	{
		TestNull(TEXT("WorldSubsystem per-mesh QTE state cleaned on NotifyEnd"),
			WorldSub->FindAnimNotifyQTEState(MeshComp, QTENotify));
	}

	// 5. 验证未命中时的失败回退
	UEI_AnimNotifyState_QTEWindow* FailNotify = NewObject<UEI_AnimNotifyState_QTEWindow>();
	Interactable->SetCurrentPhase(EEI_InteractionPhase::Idle);
	FailNotify->NotifyBegin(MeshComp, nullptr, 1.0f, EventRef);
	TestFalse(TEXT("New notify not completed"), Interactable->IsNotifyQTECompleted());

	UEI_TestFailListener* FailListener = NewObject<UEI_TestFailListener>(TestWorld);
	Interactable->OnInteractionFailed.AddDynamic(FailListener, &UEI_TestFailListener::OnComponentFailed);

	// 未按键直接结束
	FailNotify->NotifyEnd(MeshComp, nullptr, EventRef);
	TestTrue(TEXT("TimedFail triggered when QTE window missed"), FailListener->ComponentFailCount > 0);

	TestWorld->DestroyWorld(false);
	return true;
}

// 30. AnimationScrubbing 条件修复与未播放时自动 Play 校验
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AnimationScrubbingPlayAndInvertedConditionTest,
	"ExampleInteraction.3A.AnimationScrubbingPlayAndInvertedCondition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AnimationScrubbingPlayAndInvertedConditionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UAnimMontage* DummyMontage = NewObject<UAnimMontage>(TargetActor);
	FEI_InteractableData Data;
	Data.bEnableAnimationScrubbing = false;
	Data.InteractableMontage = DummyMontage;
	Interactable->SetInteractableData(Data);

	// 1. 验证 bEnableAnimationScrubbing 为 false 时安全早退且不污染擦除目标或启用 Tick
	Interactable->UpdateAnimationScrubbing(0.5f, nullptr);
	TestEqual(TEXT("Disabled scrubbing keeps TargetScrubPercentage at 0"),
		FEI_InteractionTestHelper::TargetScrubPercentage(Interactable), 0.0f);
	TestFalse(TEXT("Disabled scrubbing keeps bHasPendingScrubTarget false"),
		FEI_InteractionTestHelper::bHasPendingScrubTarget(Interactable));
	TestFalse(TEXT("Disabled scrubbing keeps component tick disabled"), Interactable->IsComponentTickEnabled());

	// 2. 开启 Scrubbing，验证越界输入 (1.5f) 钳制为 1.0f 且中间值 (0.4f) 启用平滑 Tick
	Data.bEnableAnimationScrubbing = true;
	Data.ScrubStartTime = 0.1f;
	Data.ScrubEndTime = 1.9f;
	Interactable->SetInteractableData(Data);

	Interactable->UpdateAnimationScrubbing(1.5f, nullptr);
	TestEqual(TEXT("Overshoot 1.5f clamped to TargetScrubPercentage 1.0f"),
		FEI_InteractionTestHelper::TargetScrubPercentage(Interactable), 1.0f);
	TestEqual(TEXT("Overshoot 1.5f snaps SmoothedScrubPercentage to 1.0f"),
		FEI_InteractionTestHelper::SmoothedScrubPercentage(Interactable), 1.0f);
	TestFalse(TEXT("Pending scrub cleared on clamped 1.0f"),
		FEI_InteractionTestHelper::bHasPendingScrubTarget(Interactable));

	Interactable->UpdateAnimationScrubbing(0.4f, nullptr);
	TestEqual(TEXT("Intermediate scrub target set to 0.4f"),
		FEI_InteractionTestHelper::TargetScrubPercentage(Interactable), 0.4f);
	TestTrue(TEXT("Pending scrub enabled for intermediate target"),
		FEI_InteractionTestHelper::bHasPendingScrubTarget(Interactable));
	TestTrue(TEXT("Component tick enabled while converging to intermediate target"),
		Interactable->IsComponentTickEnabled());

	TestWorld->DestroyWorld(false);
	return true;
}

// 31. 多动作选项 InteractionOptions 在长按推进阶段覆写类型与时长测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_InteractionOptionsHeldProgressOverrideTest,
	"ExampleInteraction.3A.InteractionOptionsHeldProgressOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_InteractionOptionsHeldProgressOverrideTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_InteractionKey* PrimaryKey = NewObject<UEI_InteractionKey>(TestWorld);
	UEI_InteractionKey* OptionKey = NewObject<UEI_InteractionKey>(TestWorld);

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press; // 主按键是短按
	Data.InteractionDuration = 0.0f;
	Data.InteractionKey = PrimaryKey;

	const FGameplayTag OptionTag = TAG_EI_Test_ActionPrimary.GetTag();
	if (!TestTrue(TEXT("Native OptionTag valid"), OptionTag.IsValid())) { TestWorld->DestroyWorld(false); return false; }
	FEI_InteractionOption Option;
	Option.OptionTag = OptionTag;
	Option.InteractionType = EEI_InteractionType::EIT_Hold; // 选项按键是长按 1.0 秒
	Option.InteractionDuration = 1.0f;
	Option.InteractionKey = OptionKey;
	Data.InteractionOptions.Add(Option);

	Interactable->SetInteractableData(Data);
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	Interactable->OnInteractWithTrigger.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractWithTriggerCallback);

	// 1. 按下选项按键
	Interactor->InteractionInput(OptionKey, true);
	TestEqual(TEXT("ActiveHoldTarget is Interactable"), FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get(), Interactable);

	// 2. 推进 0.5 秒，确认长按进度正确累加 (不会因为主配置是 Press 而被丢弃)
	Interactor->UpdateInteraction(0.5f);
	TestEqual(TEXT("Current interaction time is 0.5s"), Interactable->GetInteractionTime(), 0.5f);

	// 3. 推进至 1.0 秒，触发选项的长按完成
	Interactor->UpdateInteraction(0.6f);
	TestEqual(TEXT("Trigger type is Hold"), Listener->LastTriggerType, EEI_InteractionTriggerType::EITT_Hold);

	TestWorld->DestroyWorld(false);
	return true;
}

// 32. 服务端失败校验隔离与跨玩家恶意打断防御测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerSecurityFailureIsolationTest,
	"ExampleInteraction.3A.ServerSecurityFailureIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerSecurityFailureIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn1 = TestWorld->SpawnActor<APawn>();
	USceneComponent* Root1 = NewObject<USceneComponent>(Pawn1);
	Pawn1->SetRootComponent(Root1);
	Root1->RegisterComponent();
	UEI_InteractorComponent* Interactor1 = NewObject<UEI_InteractorComponent>(Pawn1);
	Pawn1->AddInstanceComponent(Interactor1);
	Interactor1->RegisterComponent();

	APawn* Pawn2 = TestWorld->SpawnActor<APawn>();
	USceneComponent* Root2 = NewObject<USceneComponent>(Pawn2);
	Pawn2->SetRootComponent(Root2);
	Root2->RegisterComponent();
	UEI_InteractorComponent* Interactor2 = NewObject<UEI_InteractorComponent>(Pawn2);
	Pawn2->AddInstanceComponent(Interactor2);
	Interactor2->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	USceneComponent* TargetRoot = NewObject<USceneComponent>(TargetActor);
	TargetActor->SetRootComponent(TargetRoot);
	TargetRoot->RegisterComponent();
	TargetActor->SetActorLocation(FVector(100.f, 0.f, 0.f));
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_TimedWindow;
	Data.InteractionDuration = 2.0f;
	Interactable->SetInteractableData(Data);

	UEI_TestValidationReasonListener* ReasonListener2 = NewObject<UEI_TestValidationReasonListener>(Interactor2);
	Interactor2->OnInteractionValidatedWithReason.AddDynamic(ReasonListener2, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1. 玩家 1 锁定交互物
	Interactable->ReserveInteractable(Interactor1);
	Interactable->SetCurrentPhase(EEI_InteractionPhase::ActiveLoop);
	TestTrue(TEXT("Interactable is occupied by Interactor1"), Interactable->IsReserved());

	// 2. 玩家 2 (非占用者) 试图发送 EITT_TimedFail 恶意打断他人
	ReasonListener2->bCalled = false;
	Interactor2->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_TimedFail);

	// 3. 校验：玩家 2 被拒绝，玩家 1 的独占状态未被打断
	TestTrue(TEXT("Player 2 received validation rejection"), ReasonListener2->bCalled);
	TestFalse(TEXT("Player 2 cannot disrupt interaction"), ReasonListener2->bAccepted);
	TestEqual(TEXT("Interactable remains reserved by Player 1"), Interactable->GetOccupyingInteractor(), Interactor1);
	TestEqual(TEXT("Phase remains ActiveLoop"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);

	// 4. 远程超距玩家 3 发起失败包，先被距离校验拦截
	APawn* FarPawn = TestWorld->SpawnActor<APawn>();
	USceneComponent* FarRoot = NewObject<USceneComponent>(FarPawn);
	FarPawn->SetRootComponent(FarRoot);
	FarRoot->RegisterComponent();
	FarPawn->SetActorLocation(FVector(10000.f, 0.f, 0.f));
	UEI_InteractorComponent* FarInteractor = NewObject<UEI_InteractorComponent>(FarPawn);
	FarPawn->AddInstanceComponent(FarInteractor);
	FarInteractor->RegisterComponent();

	UEI_TestValidationReasonListener* FarListener = NewObject<UEI_TestValidationReasonListener>(FarInteractor);
	FarInteractor->OnInteractionValidatedWithReason.AddDynamic(FarListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	FarInteractor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_TimedFail);
	TestTrue(TEXT("Far player rejected"), FarListener->bCalled);
	TestEqual(TEXT("Rejection reason is distance"), FarListener->Reason, FString(TEXT("Distance Validation Failed")));

	TestWorld->DestroyWorld(false);
	return true;
}

// 33. Aligning 与 Starting 阶段冻结长按推进及服务端防跨阶段作弊校验
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AligningStartingPhaseFreezeTest,
	"ExampleInteraction.3A.AligningStartingPhaseFreeze",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AligningStartingPhaseFreezeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	PC->Possess(Pawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(TestWorld);

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 1.0f;
	Data.AligningPhaseDuration = 0.5f;
	Data.StartingPhaseDuration = 0.5f;
	Data.InteractionKey = Key;
	Interactable->SetInteractableData(Data);

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	Interactor->InteractionInput(Key, true);

	// 1. 在 Aligning 阶段，UpdateInteraction 冻结进度推进
	TestEqual(TEXT("Phase is Aligning"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Aligning);
	Interactor->UpdateInteraction(0.3f);
	TestEqual(TEXT("Progress remains zero in Aligning phase"), Interactable->GetInteractionTime(), 0.f);

	// 2. 推进到 Starting 阶段，依然冻结进度推进
	Interactable->AdvanceToStartingPhase(Interactor);
	TestEqual(TEXT("Phase is Starting"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Starting);
	Interactor->UpdateInteraction(0.3f);
	TestEqual(TEXT("Progress remains zero in Starting phase"), Interactable->GetInteractionTime(), 0.f);

	// 3. 推进到 ActiveLoop 阶段，读条正常开始累加
	Interactable->AdvanceToActiveLoopPhase(Interactor);
	TestEqual(TEXT("Phase is ActiveLoop"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);
	Interactor->UpdateInteraction(0.4f);
	TestEqual(TEXT("Progress begins accumulating in ActiveLoop"), Interactable->GetInteractionTime(), 0.4f);

	TestWorld->DestroyWorld(false);
	return true;
}

// 34. 预测回滚清理完整性与 UEI_PromptUserWidget 进度条自响应测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_PredictionRollbackCleanupAndPromptProgressTest,
	"ExampleInteraction.3A.PredictionRollbackCleanupAndPromptProgress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_PredictionRollbackCleanupAndPromptProgressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.CompletionPhaseDuration = 2.0f;
	Interactable->SetInteractableData(Data);

	// 1. 模拟本地预测进入 Completing 阶段并启动 CompletionTimerHandle
	Interactable->SetCurrentPhase(EEI_InteractionPhase::Completing);
	TestEqual(TEXT("Phase is Completing"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Completing);

	// 2. 触发服务端校验拒绝 / ResetInteractionCooldown
	Interactable->ResetInteractionCooldown();
	TestEqual(TEXT("Phase restored to Idle after rollback"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	// 3. 验证 UEI_PromptUserWidget 自动绑定与进度更新
	UEI_PromptUserWidget* Widget = NewObject<UEI_PromptUserWidget>(Pawn);
	UProgressBar* ProgressBar = NewObject<UProgressBar>(Widget);
	Widget->ProgressBar = ProgressBar;

	Widget->InitializeReferences_Implementation(Interactable);

	// 组件广播百分比，控件自动响应
	Interactable->OnInteractionPercentageUpdated.Broadcast(0.65f, Interactable);
	TestEqual(TEXT("ProgressBar percent automatically updated to 0.65"), ProgressBar->GetPercent(), 0.65f);

	TestWorld->DestroyWorld(false);
	return true;
}

// 35. AnimNotifyState_QTEWindow 多角色并发隔离测试：防共享成员状态污染与独立成功/失败判定
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AnimNotifyQTEMultiCharacterIsolationTest,
	"ExampleInteraction.3A.AnimNotifyQTEMultiCharacterIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AnimNotifyQTEMultiCharacterIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	// 创建角色 A 与 交互物 A
	AActor* CharacterA = TestWorld->SpawnActor<AActor>();
	USkeletalMeshComponent* MeshA = NewObject<USkeletalMeshComponent>(CharacterA);
	CharacterA->AddInstanceComponent(MeshA);
	MeshA->RegisterComponent();
	UEI_InteractableComponent* CompA = NewObject<UEI_InteractableComponent>(CharacterA);
	CharacterA->AddInstanceComponent(CompA);
	CompA->RegisterComponent();

	// 创建角色 B 与 交互物 B
	AActor* CharacterB = TestWorld->SpawnActor<AActor>();
	USkeletalMeshComponent* MeshB = NewObject<USkeletalMeshComponent>(CharacterB);
	CharacterB->AddInstanceComponent(MeshB);
	MeshB->RegisterComponent();
	UEI_InteractableComponent* CompB = NewObject<UEI_InteractableComponent>(CharacterB);
	CharacterB->AddInstanceComponent(CompB);
	CompB->RegisterComponent();

	// 共享同一个 UAnimNotifyState 资产实例（模拟 Montage 资产级单例）
	UEI_AnimNotifyState_QTEWindow* SharedQTENotify = NewObject<UEI_AnimNotifyState_QTEWindow>();
	SharedQTENotify->TimedWindowStart = 0.3f;
	SharedQTENotify->TimedWindowEnd = 0.8f;
	SharedQTENotify->TimedSweetSpotStart = 0.5f;
	SharedQTENotify->TimedSweetSpotEnd = 0.7f;
	SharedQTENotify->SuccessSectionName = TEXT("Section_Success");
	SharedQTENotify->FailSectionName = TEXT("Section_Fail");

	FAnimNotifyEventReference EventRef;

	// 1. 角色 A 与 角色 B 均触发 NotifyBegin
	SharedQTENotify->NotifyBegin(MeshA, nullptr, 2.0f, EventRef);
	SharedQTENotify->NotifyBegin(MeshB, nullptr, 2.0f, EventRef);

	TestTrue(TEXT("CompA in notify QTE mode"), CompA->IsNotifyDrivenQTE());
	TestTrue(TEXT("CompB in notify QTE mode"), CompB->IsNotifyDrivenQTE());
	TestFalse(TEXT("CompA initially not completed"), CompA->IsNotifyQTECompleted());
	TestFalse(TEXT("CompB initially not completed"), CompB->IsNotifyQTECompleted());

	// 2. 角色 A 与 B 各自推进 NotifyTick，确认各自累加而未相互翻倍
	SharedQTENotify->NotifyTick(MeshA, nullptr, 0.4f, EventRef);
	TestEqual(TEXT("CompA time ticked to 0.4s"), CompA->GetInteractionTime(), 0.4f);

	SharedQTENotify->NotifyTick(MeshB, nullptr, 0.2f, EventRef);
	TestEqual(TEXT("CompB time ticked to 0.2s"), CompB->GetInteractionTime(), 0.2f);
	TestEqual(TEXT("CompA time unaffected by CompB tick"), CompA->GetInteractionTime(), 0.4f);

	// 3. 角色 A 命中 SweetSpot 成功，角色 B 未命中
	CompA->Interact(nullptr, true, EEI_InteractionTriggerType::EITT_TimedSweetSpot);
	TestTrue(TEXT("CompA completed"), CompA->IsNotifyQTECompleted());
	TestFalse(TEXT("CompB not completed despite CompA completion"), CompB->IsNotifyQTECompleted());

	// 4. 角色 B 触发 NotifyEnd，应执行失败分支
	UEI_TestFailListener* FailListenerB = NewObject<UEI_TestFailListener>(TestWorld);
	CompB->OnInteractionFailed.AddDynamic(FailListenerB, &UEI_TestFailListener::OnComponentFailed);

	SharedQTENotify->NotifyEnd(MeshB, nullptr, EventRef);
	TestTrue(TEXT("CompB failed when NotifyEnd fired without input"), FailListenerB->ComponentFailCount > 0);

	// 5. 角色 A 触发 NotifyEnd，应保持成功
	UEI_TestFailListener* FailListenerA = NewObject<UEI_TestFailListener>(TestWorld);
	CompA->OnInteractionFailed.AddDynamic(FailListenerA, &UEI_TestFailListener::OnComponentFailed);

	SharedQTENotify->NotifyEnd(MeshA, nullptr, EventRef);
	TestEqual(TEXT("CompA fail count is 0"), FailListenerA->ComponentFailCount, 0);

	TestWorld->DestroyWorld(false);
	return true;
}

// 36. 交互选项时长与服务端防作弊长按时长匹配测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_InteractionOptionsDurationAndServerAntiCheatTest,
	"ExampleInteraction.3A.InteractionOptionsDurationAndServerAntiCheat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_InteractionOptionsDurationAndServerAntiCheatTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC->Possess(Pawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor valid"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	// 主配置为 Press (0秒)，选项配置为 Hold 1.5秒
	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.InteractionDuration = 0.0f;

	const FGameplayTag OptionTag = TAG_EI_Test_ActionPrimary.GetTag();
	if (!TestTrue(TEXT("Native OptionTag valid"), OptionTag.IsValid())) { TestWorld->DestroyWorld(false); return false; }
	FEI_InteractionOption Option;
	Option.OptionTag = OptionTag;
	Option.InteractionType = EEI_InteractionType::EIT_Hold;
	Option.InteractionDuration = 1.5f;
	Data.InteractionOptions.Add(Option);
	Interactable->SetInteractableData(Data);

	UEI_TestValidationReasonListener* Listener = NewObject<UEI_TestValidationReasonListener>(Pawn);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(Listener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1. 服务端记录开始交互
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	TestEqual(TEXT("ServerHoldTarget is Interactable"), FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get(), static_cast<UObject*>(Interactable));

	// 2. 模拟客户端按住时长不足 (仅0.1秒) 发送选项的 Hold 触发
	FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) = TestWorld->GetTimeSeconds() - 0.1;
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Hold, OptionTag);

	TestTrue(TEXT("Premature option hold rejected by server"), Listener->bCalled && !Listener->bAccepted);
	TestTrue(TEXT("Reason indicates duration failure"), Listener->Reason.Contains(TEXT("Duration")));

	// 3. 模拟客户端按住满足选项时长 (1.35秒，达到 1.5s * 0.8 = 1.2s 阈值)
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) = TestWorld->GetTimeSeconds() - 1.35;
	Listener->bCalled = false;
	Listener->bAccepted = false;
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Hold, OptionTag);

	TestTrue(TEXT("Valid option hold accepted by server"), Listener->bCalled && Listener->bAccepted);

	TestWorld->DestroyWorld(false);
	return true;
}

// 37. AnimNotifyState_QTEWindow 注销解绑委托测试：UnregisterNotifyQTE 必须从 OnInteractWithTriggerNative 移除 MeshComp 关联的 Lambda 监听，防止多次 Montage 累积或状态残留
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_NotifyQTEUnregisterDelegateCleanTest,
	"ExampleInteraction.3A.NotifyQTEUnregisterDelegateClean",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_NotifyQTEUnregisterDelegateCleanTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* CharacterActor = TestWorld->SpawnActor<AActor>();
	USkeletalMeshComponent* MeshComp = NewObject<USkeletalMeshComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(MeshComp);
	MeshComp->RegisterComponent();

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_AnimNotifyState_QTEWindow* QTENotify = NewObject<UEI_AnimNotifyState_QTEWindow>();
	QTENotify->TimedWindowStart = 0.2f;
	QTENotify->TimedWindowEnd = 0.8f;
	QTENotify->TimedSweetSpotStart = 0.4f;
	QTENotify->TimedSweetSpotEnd = 0.6f;
	QTENotify->SuccessSectionName = TEXT("Section_Success");

	FAnimNotifyEventReference EventRef;

	// 1. 模拟第一次进入 NotifyBegin
	QTENotify->NotifyBegin(MeshComp, nullptr, 1.0f, EventRef);
	TestTrue(TEXT("Interactable is in notify QTE mode"), Interactable->IsNotifyDrivenQTE());
	TestFalse(TEXT("QTE completed initially false"), Interactable->IsNotifyQTECompleted());

	// 2. 模拟 NotifyEnd 正常注销或显式调用 UnregisterNotifyQTE
	Interactable->UnregisterNotifyQTE();
	TestFalse(TEXT("Interactable notify QTE mode cleared"), Interactable->IsNotifyDrivenQTE());

	// 3. 此时即便广播 OnInteractWithTriggerNative 成功信号，已注销的 Lambda 不应再次修改 bNotifyQTECompleted
	Interactable->SetNotifyQTECompleted(false);
	Interactable->OnInteractWithTriggerNative.Broadcast(nullptr, Interactable, true, EEI_InteractionTriggerType::EITT_TimedSuccess, FGameplayTag());
	TestFalse(TEXT("Unregistered lambda should not mark QTE completed"), Interactable->IsNotifyQTECompleted());

	// 4. 第二次触发 NotifyBegin，验证重新绑定正常工作
	QTENotify->NotifyBegin(MeshComp, nullptr, 1.0f, EventRef);
	TestTrue(TEXT("Interactable re-enters notify QTE mode"), Interactable->IsNotifyDrivenQTE());
	Interactable->OnInteractWithTriggerNative.Broadcast(nullptr, Interactable, true, EEI_InteractionTriggerType::EITT_TimedSuccess, FGameplayTag());
	TestTrue(TEXT("Newly registered lambda marks QTE completed"), Interactable->IsNotifyQTECompleted());

	// 5. 再次注销清理
	Interactable->UnregisterNotifyQTE();
	TestFalse(TEXT("Second unregister clears notify QTE mode"), Interactable->IsNotifyDrivenQTE());

	TestWorld->DestroyWorld(false);
	return true;
}

// 38. TryTriggerInteraction 交互选项类型覆写穿透测试：主配置为 Hold，子选项为 PressAndHold 时，短按触发必须以选项的类型判定放行
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_OptionInteractionTypeTriggerAllowedTest,
	"ExampleInteraction.3A.OptionInteractionTypeTriggerAllowed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_OptionInteractionTypeTriggerAllowedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC->Possess(Pawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	// 主配置为 Hold（不允许 Press 触发）
	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 2.0f;

	// 子选项配置为 PressAndHold（允许 Press 触发）
	const FGameplayTag OptionTag = TAG_EI_Test_ActionPrimary.GetTag();
	if (!TestTrue(TEXT("Native OptionTag valid"), OptionTag.IsValid())) { TestWorld->DestroyWorld(false); return false; }
	FEI_InteractionOption Option;
	Option.OptionTag = OptionTag;
	Option.InteractionType = EEI_InteractionType::EIT_PressAndHold;
	Option.InteractionDuration = 1.0f;
	Data.InteractionOptions.Add(Option);
	Interactable->SetInteractableData(Data);

	// 1. 无 OptionTag 时使用主配置 (Hold)，EITT_Press 触发应被拒绝
	const bool bMainPressResult = Interactor->TryTriggerInteraction(Interactable, nullptr, EEI_InteractionTriggerType::EITT_Press, FGameplayTag::EmptyTag);
	TestFalse(TEXT("Main Hold interaction rejects Press trigger"), bMainPressResult);

	// 2. 带 OptionTag 时覆写为 PressAndHold，EITT_Press 触发应被放行
	const bool bOptionPressResult = Interactor->TryTriggerInteraction(Interactable, nullptr, EEI_InteractionTriggerType::EITT_Press, OptionTag);
	TestTrue(TEXT("Option PressAndHold interaction allows Press trigger"), bOptionPressResult);

	TestWorld->DestroyWorld(false);
	return true;
}

// 39. PromptUserWidget 初始化重置进度测试：复用 Widget 在绑定新目标时必须将 ProgressBar 归零
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_PromptWidgetInitializeResetsProgressTest,
	"ExampleInteraction.3A.PromptWidgetInitializeResetsProgress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_PromptWidgetInitializeResetsProgressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* ActorA = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* InteractableA = NewObject<UEI_InteractableComponent>(ActorA);
	ActorA->AddInstanceComponent(InteractableA);
	InteractableA->RegisterComponent();

	AActor* ActorB = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* InteractableB = NewObject<UEI_InteractableComponent>(ActorB);
	ActorB->AddInstanceComponent(InteractableB);
	InteractableB->RegisterComponent();

	UEI_PromptUserWidget* Widget = NewObject<UEI_PromptUserWidget>(TestWorld);
	UProgressBar* ProgressBar = NewObject<UProgressBar>(Widget);
	Widget->ProgressBar = ProgressBar;

	// 1. 模拟上一个目标在读条进行中 (如 70%)
	ProgressBar->SetPercent(0.7f);
	TestEqual(TEXT("Initial dirty progress is 0.7"), ProgressBar->GetPercent(), 0.7f);

	// 2. 绑定新目标 InteractableA，进度条应立即重置归零
	Widget->InitializeReferences_Implementation(InteractableA);
	TestEqual(TEXT("ProgressBar reset to 0.0 on InitializeReferences with InteractableA"), ProgressBar->GetPercent(), 0.0f);

	// 3. InteractableA 推进进度到 45%
	InteractableA->OnInteractionPercentageUpdated.Broadcast(0.45f, InteractableA);
	TestEqual(TEXT("ProgressBar updated to 0.45 by InteractableA"), ProgressBar->GetPercent(), 0.45f);

	// 4. 再次切换至 InteractableB，进度条再次清零
	Widget->InitializeReferences_Implementation(InteractableB);
	TestEqual(TEXT("ProgressBar reset to 0.0 on InitializeReferences with InteractableB"), ProgressBar->GetPercent(), 0.0f);

	TestWorld->DestroyWorld(false);
	return true;
}

// 40. PressAndHold 短按释放 Completing 阶段保持测试：短按触发后松键不得误发 CancelInteract，且不得冲刷掉 Completing 状态
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_PressAndHoldShortPressCompletingPhasePreservedTest,
	"ExampleInteraction.3A.PressAndHoldShortPressCompletingPhasePreserved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_PressAndHoldShortPressCompletingPhasePreservedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC->Possess(Pawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_PressAndHold;
	Data.PressInteractionThreshold = 0.5f;
	Data.InteractionDuration = 2.0f;
	Data.CompletionPhaseDuration = 0.5f;
	Data.DelayBetweenInteraction = 1.0f;
	Interactable->SetInteractableData(Data);

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>();
	Key->bRepeatWhileHeld = false;

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	// 1. 按下按键启动交互记录
	Interactor->InteractionInput(Key, true);

	// 2. 模拟在 PressInteractionThreshold 内快速松开按键 (短按释放触发 Press)
	Interactor->InteractionInput(Key, false);

	// 3. 断言短按成功触发且状态必须保持为 Completing，绝不能被松键逻辑误刷回 Idle
	TestEqual(TEXT("Phase remains Completing after short press release"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Completing);
	TestTrue(TEXT("Interactable remains reserved during Completing"), Interactable->IsReserved());

	// 4. 模拟收尾期到期提交
	Interactable->FinalizeCommitInteraction(Interactor);
	TestEqual(TEXT("Phase transitions to Cooldown after FinalizeCommitInteraction"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Cooldown);

	TestWorld->DestroyWorld(false);
	return true;
}

// 41. NotifyQTE 重新注册前置清理测试：同一组件未注销便二次注册时必须清理前一次绑定的动态委托
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_NotifyQTEReRegisterPreCleanupTest,
	"ExampleInteraction.3A.NotifyQTEReRegisterPreCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_NotifyQTEReRegisterPreCleanupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* CharacterActor = TestWorld->SpawnActor<AActor>();
	USkeletalMeshComponent* MeshA = NewObject<USkeletalMeshComponent>(CharacterActor);
	USkeletalMeshComponent* MeshB = NewObject<USkeletalMeshComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(MeshA);
	CharacterActor->AddInstanceComponent(MeshB);
	MeshA->RegisterComponent();
	MeshB->RegisterComponent();

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_AnimNotifyState_QTEWindow* QTENotifyA = NewObject<UEI_AnimNotifyState_QTEWindow>();
	QTENotifyA->SuccessSectionName = TEXT("SuccessA");

	UEI_AnimNotifyState_QTEWindow* QTENotifyB = NewObject<UEI_AnimNotifyState_QTEWindow>();
	QTENotifyB->SuccessSectionName = TEXT("SuccessB");

	FAnimNotifyEventReference EventRef;

	// 1. MeshA 启动 QTE
	QTENotifyA->NotifyBegin(MeshA, nullptr, 1.0f, EventRef);
	TestTrue(TEXT("Comp is in notify QTE mode for MeshA"), Interactable->IsNotifyDrivenQTE());

	// 2. 模拟中断重入：未调用 NotifyEnd 即为 MeshB 启动新 QTE
	QTENotifyB->NotifyBegin(MeshB, nullptr, 1.0f, EventRef);
	TestTrue(TEXT("Comp remains in notify QTE mode for MeshB"), Interactable->IsNotifyDrivenQTE());

	// 3. 验证触发成功判定能正常工作
	Interactable->OnInteractWithTriggerNative.Broadcast(nullptr, Interactable, true, EEI_InteractionTriggerType::EITT_TimedSuccess, FGameplayTag());
	TestTrue(TEXT("QTE completed marked by active registration"), Interactable->IsNotifyQTECompleted());

	// 4. 注销清理
	Interactable->UnregisterNotifyQTE();
	TestFalse(TEXT("Notify QTE mode cleared after unregister"), Interactable->IsNotifyDrivenQTE());

	TestWorld->DestroyWorld(false);
	return true;
}

// 42. 悬停目标切换 Completing 阶段保持测试：目标处于 Completing 时移开准星绝不能强制重置回 Idle 或发送 Cancel
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_HoverChangedPreservesCompletingPhaseTest,
	"ExampleInteraction.3A.HoverChangedPreservesCompletingPhase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_HoverChangedPreservesCompletingPhaseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC->Possess(Pawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActorA = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* CompA = NewObject<UEI_InteractableComponent>(TargetActorA);
	TargetActorA->AddInstanceComponent(CompA);
	CompA->RegisterComponent();

	AActor* TargetActorB = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* CompB = NewObject<UEI_InteractableComponent>(TargetActorB);
	TargetActorB->AddInstanceComponent(CompB);
	CompB->RegisterComponent();

	FEI_InteractableData DataA;
	DataA.InteractionType = EEI_InteractionType::EIT_Press;
	DataA.CompletionPhaseDuration = 1.0f;
	DataA.DelayBetweenInteraction = 2.0f;
	CompA->SetInteractableData(DataA);

	// 1. 玩家与 CompA 交互进入 Completing 阶段
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = CompA;
	Interactor->Server_InteractTarget(TargetActorA, CompA, EEI_InteractionTriggerType::EITT_Press);
	TestEqual(TEXT("CompA phase is Completing"), CompA->GetCurrentPhase(), EEI_InteractionPhase::Completing);
	TestTrue(TEXT("CompA is reserved"), CompA->IsReserved());

	// 2. 玩家准星移至 CompB，触发 HandleHoveringInteractableChanged
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = CompB;
	Interactor->HandleHoveringInteractableChanged(CompA);

	// 3. 断言 CompA 的 Completing 阶段不受移开准星影响，保持 Completing 与独占锁
	TestEqual(TEXT("CompA phase preserved as Completing across hover switch"), CompA->GetCurrentPhase(), EEI_InteractionPhase::Completing);
	TestTrue(TEXT("CompA reservation preserved across hover switch"), CompA->IsReserved());

	// 4. CompA 正常完成收尾
	CompA->FinalizeCommitInteraction(Interactor);
	TestEqual(TEXT("CompA transitions to Cooldown upon completion"), CompA->GetCurrentPhase(), EEI_InteractionPhase::Cooldown);

	TestWorld->DestroyWorld(false);
	return true;
}

// 43. ResetInteractionCooldown 彻底注销并解绑 NotifyQTE 状态与 Lambda 测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ResetCooldownClearsNotifyQTETest,
	"ExampleInteraction.3A.ResetCooldownClearsNotifyQTE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ResetCooldownClearsNotifyQTETest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* CharacterActor = TestWorld->SpawnActor<AActor>();
	USkeletalMeshComponent* MeshComp = NewObject<USkeletalMeshComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(MeshComp);
	MeshComp->RegisterComponent();

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_AnimNotifyState_QTEWindow* QTENotify = NewObject<UEI_AnimNotifyState_QTEWindow>();
	QTENotify->SuccessSectionName = TEXT("Section_Success");

	FAnimNotifyEventReference EventRef;
	QTENotify->NotifyBegin(MeshComp, nullptr, 1.0f, EventRef);
	TestTrue(TEXT("Interactable is in notify QTE mode"), Interactable->IsNotifyDrivenQTE());
	TestNotNull(TEXT("NotifyMeshComp is valid"), FEI_InteractionTestHelper::NotifyMeshComp(Interactable).Get());

	// 1. 进行中的 Notify QTE 窗口必须受保护，ResetInteractionCooldown 不得中途撕裂活窗口
	Interactable->ResetInteractionCooldown();
	TestTrue(TEXT("Active Notify QTE preserved across ResetInteractionCooldown"), Interactable->IsNotifyDrivenQTE());
	TestNotNull(TEXT("NotifyMeshComp remains valid while Notify QTE active"), FEI_InteractionTestHelper::NotifyMeshComp(Interactable).Get());

	// 2. NotifyEnd 正常结束窗口后，彻底注销 NotifyQTE 状态、解绑原生委托并清理 WorldSubsystem 条目
	QTENotify->NotifyEnd(MeshComp, nullptr, EventRef);
	TestFalse(TEXT("Notify QTE mode cleared on NotifyEnd"), Interactable->IsNotifyDrivenQTE());
	TestFalse(TEXT("QTE completed is false"), Interactable->IsNotifyQTECompleted());
	TestNull(TEXT("NotifyMeshComp is reset on NotifyEnd"), FEI_InteractionTestHelper::NotifyMeshComp(Interactable).Get());
	if (UEI_InteractionWorldSubsystem* WorldSub = UEI_InteractionWorldSubsystem::Get(TestWorld))
	{
		TestNull(TEXT("WorldSubsystem QTE state cleared on NotifyEnd"), WorldSub->FindAnimNotifyQTEState(MeshComp, QTENotify));
	}

	// 再次广播通知事件，确认残留 Lambda 已被清理，不会二次标记完成
	Interactable->OnInteractWithTriggerNative.Broadcast(nullptr, Interactable, true, EEI_InteractionTriggerType::EITT_TimedSuccess, FGameplayTag());
	TestFalse(TEXT("Unbound lambda does not set completed"), Interactable->IsNotifyQTECompleted());

	TestWorld->DestroyWorld(false);
	return true;
}

// 44. UpdateInteraction 中 TimedWindow 超时失败与状态重置测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_TimedWindowUpdateFailTest,
	"ExampleInteraction.3A.TimedWindowUpdateFail",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_TimedWindowUpdateFailTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC->Possess(Pawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_TimedWindow;
	Data.InteractionDuration = 1.0f;
	Data.AbortPhaseDuration = 0.5f;
	Interactable->SetInteractableData(Data);

	UEI_TestFailListener* FailListener = NewObject<UEI_TestFailListener>(TestWorld);
	Interactor->OnInteractionFailed.AddDynamic(FailListener, &UEI_TestFailListener::OnPlayerFailed);
	UEI_TestValidationReasonListener* ReasonListener = NewObject<UEI_TestValidationReasonListener>(TestWorld);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(ReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1. 反作弊验证 (CORE-P0-06)：未发起合法会话直接伪造 EITT_TimedFail 必须被拒绝
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_TimedFail);
	TestTrue(TEXT("Forged fail validation callback called"), ReasonListener->bCalled);
	TestFalse(TEXT("Forged uninitiated TimedFail rejected"), ReasonListener->bAccepted);
	TestEqual(TEXT("Forged fail reason is Invalid Failure State"), ReasonListener->Reason, FString(TEXT("Invalid Failure State")));
	TestEqual(TEXT("Fail listener count stays 0 on forged fail"), FailListener->PlayerFailCount, 0);

	// 2. 合法发起 TimedWindow 会话后超时失败
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	FEI_InteractionTestHelper::ActiveHoldTarget(Interactor) = Interactable;
	Interactable->SetCurrentInteractionTime(0.5f, Interactor);

	// 推进 0.6s，总时间 1.1s > 1.0s，触发超时失败
	Interactor->UpdateInteraction(0.6f);

	TestTrue(TEXT("Fail listener called"), FailListener->PlayerFailCount > 0);
	TestEqual(TEXT("Fail trigger type is TimedFail"), FailListener->LastPlayerTrigger, EEI_InteractionTriggerType::EITT_TimedFail);
	TestEqual(TEXT("Interactable enters Aborting phase"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Aborting);
	TestNull(TEXT("ActiveHoldTarget reset"), FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get());

	TestWorld->DestroyWorld(false);
	return true;
}

// 45. InteractionOption 释放与长按双路径独立时长穿透测试：子选项覆盖 PressAndHold 与 1.0s 时长（主配置为 Hold 3.0s）
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_OptionReleaseInteractionDurationPreservedTest,
	"ExampleInteraction.3A.OptionReleaseInteractionDurationPreserved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_OptionReleaseInteractionDurationPreservedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };
	TestWorld->TimeSeconds = 100.0;

	APlayerController* RemotePC = TestWorld->SpawnActor<APlayerController>();
	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("RemotePC valid"), RemotePC) || !TestNotNull(TEXT("Pawn valid"), Pawn)) return false;
	RemotePC->Possess(Pawn); // Non-local controller -> bIsRemoteClient == true

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->bCheckLineOfSight = false;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 3.0f;
	Data.PressInteractionThreshold = 0.5f;
	Data.CompletionPhaseDuration = 0.5f;

	const FGameplayTag OptionTag = TAG_EI_Test_ActionPrimary.GetTag();
	if (!TestTrue(TEXT("Native OptionTag valid"), OptionTag.IsValid())) return false;
	UEI_InteractionKey* OptionKey = NewObject<UEI_InteractionKey>(TestWorld);
	OptionKey->bRepeatWhileHeld = false;

	FEI_InteractionOption Option;
	Option.OptionTag = OptionTag;
	Option.InteractionType = EEI_InteractionType::EIT_PressAndHold;
	Option.InteractionDuration = 1.0f;
	Option.InteractionKey = OptionKey;
	Data.InteractionOptions.Add(Option);
	Interactable->SetInteractableData(Data);

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	// 路径 1：短按释放测试。按下按键后快速松开（< 0.5s），触发选项的 Press
	Interactor->InteractionInput(OptionKey, true);
	TestTrue(TEXT("OptionKey actively held"), FEI_InteractionTestHelper::ActiveKeys(Interactor).Contains(OptionKey));

	Interactor->InteractionInput(OptionKey, false);
	TestEqual(TEXT("Short press on PressAndHold option enters Completing"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Completing);
	TestTrue(TEXT("Option short press preserves interactable reservation"), Interactable->IsReserved());

	// 模拟完成收尾重置为 Idle
	Interactable->FinalizeCommitInteraction(Interactor);
	Interactable->ResetInteractionCooldown();
	TestEqual(TEXT("Interactable returns to Idle"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	// 路径 2：长按推进测试。再次按下，按住持续 1.0s（子选项时长），真实推进世界时钟至 101.2s，触发选项的 Hold
	Interactor->InteractionInput(OptionKey, true);
	TestEqual(TEXT("ActiveHoldActionOptionTag matches OptionTag"), Interactor->GetActiveHoldActionOptionTag(), OptionTag);

	TestWorld->TimeSeconds = 101.2;
	Interactor->UpdateInteraction(1.0f);
	TestEqual(TEXT("Long hold triggers Completing phase at option duration"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Completing);
	TestTrue(TEXT("OptionKey recorded in TriggeredKeys"), FEI_InteractionTestHelper::TriggeredKeys(Interactor).Contains(OptionKey));

	// 松开按键：已触发长按，松开时不得二次触发短按，且不得破坏 Completing 状态
	Interactor->InteractionInput(OptionKey, false);
	TestEqual(TEXT("Releasing held key maintains Completing phase"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Completing);

	return true;
}

// 46. 3A 工业级特性：动画帧擦除停止与蒙太奇重置测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AnimationScrubbingStopMontageTest,
	"ExampleInteraction.3A.AnimationScrubbingStopMontage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AnimationScrubbingStopMontageTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Mash;
	Data.InteractionDuration = 1.0f;
	Data.bEnableAnimationScrubbing = true;
	Data.ScrubStartTime = 0.2f;
	Data.ScrubEndTime = 1.8f;
	Interactable->SetInteractableData(Data);

	// 1. 模拟帧擦除更新
	const float Progress = Interactable->SetCurrentInteractionTime(0.5f, Interactor);
	TestEqual(TEXT("Progress is 50%"), Progress, 0.5f);
	Interactable->UpdateAnimationScrubbing(Progress, Interactor);
	TestTrue(TEXT("Replicated scrubbing percentage > 0"), Interactable->ReplicatedInteractionPercentage > 0);

	// 2. 主动调用 StopAnimationScrubbing
	Interactable->StopAnimationScrubbing(0.2f, Interactor);

	// 3. 进度归零时自动调用 StopAnimationScrubbing 并归零量化同步字段
	Interactable->SetCurrentInteractionTime(0.4f, Interactor);
	Interactable->SetCurrentInteractionTime(0.0f, Interactor);
	TestEqual(TEXT("ReplicatedInteractionPercentage reset to 0 on 0 progress"), Interactable->ReplicatedInteractionPercentage, static_cast<uint8>(0));

	// 4. 重置冷却时清理
	Interactable->ResetInteractionCooldown();
	TestEqual(TEXT("ReplicatedInteractionPercentage is 0 after ResetInteractionCooldown"), Interactable->ReplicatedInteractionPercentage, static_cast<uint8>(0));

	TestWorld->DestroyWorld(false);
	return true;
}

// 47. 3A 工业级防作弊：世界时间膨胀下服务端长按时长校验防脱节测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_TimeDilationAntiCheatTest,
	"ExampleInteraction.3A.TimeDilationAntiCheat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_TimeDilationAntiCheatTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn) || !TestNotNull(TEXT("PC valid"), PC))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn);
	Pawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	PC->Possess(Pawn);
	Pawn->SetActorLocation(FVector(0.f, 0.f, 0.f));
	Pawn->SetActorRotation(FRotator(0.f, 0.f, 0.f));

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	USceneComponent* TargetRoot = NewObject<USceneComponent>(TargetActor);
	TargetActor->SetRootComponent(TargetRoot);
	TargetRoot->RegisterComponent();
	TargetActor->SetActorLocationAndRotation(FVector(100.f, 0.f, 0.f), FRotator(0.f, 180.f, 0.f));

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	Interactable->SetupAttachment(TargetRoot);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();
	Interactable->SetMaxInteractionAngle(180.f);

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 1.0f;
	Data.DelayBetweenInteraction = 0.0f;
	Interactable->SetInteractableData(Data);

	// 通过 WorldSubsystem 引用计数时间膨胀栈启用 0.5x 子弹时间
	UEI_InteractionWorldSubsystem* WorldSub = UEI_InteractionWorldSubsystem::Get(TestWorld);
	const int32 DilationToken = 47;
	if (TestNotNull(TEXT("WorldSub"), WorldSub))
	{
		WorldSub->PushQTETimeDilation(&DilationToken, 0.5f);
	}
	const float ActiveDilation = UGameplayStatics::GetGlobalTimeDilation(TestWorld);
	TestTrue(TEXT("Global time dilation applied at 0.5x"), FMath::IsNearlyEqual(ActiveDilation, 0.5f, 0.01f));

	UEI_TestValidationReasonListener* ReasonListener = NewObject<UEI_TestValidationReasonListener>(Interactor);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(ReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// 1. 开启长按并真实按膨胀速率推进 0.4s 现实时间 (0.4 * 0.5 = 0.2s 世界时间 < 0.8s 阈值) -> 拒绝
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	TestTrue(TEXT("ServerHoldStartTime initialized at world time"), FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) >= 100.0);

	ReasonListener->bCalled = false;
	TestWorld->TimeSeconds += 0.4 * static_cast<double>(ActiveDilation);
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Hold);
	TestTrue(TEXT("Validation rejected callback called"), ReasonListener->bCalled);
	TestFalse(TEXT("Insufficient dilated hold rejected"), ReasonListener->bAccepted);
	TestEqual(TEXT("Hold duration failure reason"), ReasonListener->Reason, FString(TEXT("Hold Duration Validation Failed")));

	// 2. 重新发起长按并真实按膨胀速率推进 1.8s 现实时间 (1.8 * 0.5 = 0.9s 世界时间 >= 0.8s 阈值) -> 放行成功
	ReasonListener->bCalled = false;
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable);
	TestWorld->TimeSeconds += 1.8 * static_cast<double>(ActiveDilation);
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Hold);
	TestTrue(TEXT("Validation success callback called"), ReasonListener->bCalled);
	TestTrue(TEXT("Interaction succeeds after sufficient dilated hold"), ReasonListener->bAccepted);
	TestEqual(TEXT("Interaction phase completes to Idle"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	if (WorldSub)
	{
		WorldSub->PopQTETimeDilation(&DilationToken);
		TestFalse(TEXT("Time dilation stack empty after pop"), WorldSub->HasActiveQTETimeDilation());
	}
	TestTrue(TEXT("Global time dilation restored to 1.0x"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(TestWorld), 1.0f, 0.01f));

	TestWorld->DestroyWorld(false);
	return true;
}

// 48. 3A 工业级优化：连打与判定窗释放按键时多选项标签持久保持测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_OptionReleaseStatePreservedTest,
	"ExampleInteraction.3A.OptionReleaseStatePreserved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_OptionReleaseStatePreservedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn);
	Pawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	Pawn->SetActorLocation(FVector(0.f, 0.f, 0.f));
	Pawn->SetActorRotation(FRotator(0.f, 0.f, 0.f));

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	USceneComponent* TargetRoot = NewObject<USceneComponent>(TargetActor);
	TargetActor->SetRootComponent(TargetRoot);
	TargetRoot->RegisterComponent();
	TargetActor->SetActorLocationAndRotation(FVector(100.f, 0.f, 0.f), FRotator(0.f, 180.f, 0.f));

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	Interactable->SetupAttachment(TargetRoot);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();
	Interactable->SetMaxInteractionAngle(180.f);

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.InteractionDuration = 1.0f;
	Data.MashIncrement = 0.3f;
	Data.MaxMashFrequency = 0.f;

	const FGameplayTag OptionTag = TAG_EI_Test_ActionPrimary.GetTag();
	if (!TestTrue(TEXT("Native OptionTag valid"), OptionTag.IsValid())) { TestWorld->DestroyWorld(false); return false; }
	UEI_InteractionKey* OptionKey = NewObject<UEI_InteractionKey>(TestWorld);

	FEI_InteractionOption Option;
	Option.OptionTag = OptionTag;
	Option.InteractionType = EEI_InteractionType::EIT_Mash;
	Option.InteractionDuration = 1.0f;
	Option.MashIncrement = 0.3f;
	Option.InteractionKey = OptionKey;
	Data.InteractionOptions.Add(Option);
	Interactable->SetInteractableData(Data);

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	// 第一次连打按压
	Interactor->InteractionInput(OptionKey, true);
	TestEqual(TEXT("ActiveHoldActionOptionTag matches option on first press"), Interactor->GetActiveHoldActionOptionTag(), OptionTag);
	TestTrue(TEXT("Interaction time advanced"), Interactable->GetInteractionTime() > 0.f);

	// 松开按键：由于处于 Mash 进行中，OptionTag 必须保持，不得被误清空
	Interactor->InteractionInput(OptionKey, false);
	TestEqual(TEXT("ActiveHoldActionOptionTag preserved across key release"), Interactor->GetActiveHoldActionOptionTag(), OptionTag);
	TestEqual(TEXT("ActiveHoldTarget preserved across key release"), FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get(), Interactable);

	// 最终收尾
	Interactable->SetCurrentInteractionTime(0.0f, Interactor);
	Interactable->SetCurrentPhase(EEI_InteractionPhase::Idle);

	TestWorld->DestroyWorld(false);
	return true;
}

// 49. 3A 工业级加权评分：Camera Proximity 距离衰减与防抖死区测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_CameraProximityScoringAndDeadzoneTest,
	"ExampleInteraction.3A.CameraProximityScoringAndDeadzone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_CameraProximityScoringAndDeadzoneTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn);
	Pawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	Pawn->SetActorLocation(FVector(0.f, 0.f, 0.f));
	Pawn->SetActorRotation(FRotator(0.f, 0.f, 0.f));

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->SetDetectionMode(EEI_DetectionMode::DM_CameraProximity);
	Interactor->bCheckLineOfSight = false;

	AActor* TargetA = TestWorld->SpawnActor<AActor>();
	UBoxComponent* BoxA = NewObject<UBoxComponent>(TargetA);
	BoxA->InitBoxExtent(FVector(10.f, 10.f, 10.f));
	BoxA->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	BoxA->SetCollisionResponseToAllChannels(ECR_Block);
	TargetA->SetRootComponent(BoxA);
	BoxA->RegisterComponent();
	TargetA->SetActorLocation(FVector(100.f, 15.f, 0.f));

	UEI_InteractableComponent* CompA = NewObject<UEI_InteractableComponent>(TargetA);
	CompA->SetupAttachment(BoxA);
	TargetA->AddInstanceComponent(CompA);
	CompA->RegisterComponent();
	CompA->SetMaxInteractionAngle(180.f);

	AActor* TargetB = TestWorld->SpawnActor<AActor>();
	UBoxComponent* BoxB = NewObject<UBoxComponent>(TargetB);
	BoxB->InitBoxExtent(FVector(10.f, 10.f, 10.f));
	BoxB->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	BoxB->SetCollisionResponseToAllChannels(ECR_Block);
	TargetB->SetRootComponent(BoxB);
	BoxB->RegisterComponent();
	TargetB->SetActorLocation(FVector(100.f, -15.f, 0.f));

	UEI_InteractableComponent* CompB = NewObject<UEI_InteractableComponent>(TargetB);
	CompB->SetupAttachment(BoxB);
	TargetB->AddInstanceComponent(CompB);
	CompB->RegisterComponent();
	CompB->SetMaxInteractionAngle(180.f);

	// 1. 朝向 TargetA (Y = +15) -> 严格选中 CompA
	Pawn->SetActorRotation(FRotator(0.f, 15.f, 0.f));
	UEI_InteractableComponent* SelectedA = Interactor->SelectHoveringInteractable();
	TestEqual(TEXT("Aiming toward TargetA selects CompA"), SelectedA, CompA);

	// 2. 设立当前悬停为 CompA 后，旋转朝向 TargetB (Y = -15) -> 越过防抖死区顺畅切换至 CompB
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = CompA;
	Pawn->SetActorRotation(FRotator(0.f, -15.f, 0.f));
	UEI_InteractableComponent* SelectedB = Interactor->SelectHoveringInteractable();
	TestEqual(TEXT("Aiming toward TargetB switches selection cleanly to CompB"), SelectedB, CompB);

	TestWorld->DestroyWorld(false);
	return true;
}

// 50. 3A 工业级生命周期：世界交互子系统 (UEI_InteractionWorldSubsystem) 并发锁与自动释放测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_WorldSubsystemLifecycleAndOccupancyTest,
	"ExampleInteraction.3A.WorldSubsystemLifecycleAndOccupancy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_WorldSubsystemLifecycleAndOccupancyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(TestWorld);
	if (!TestNotNull(TEXT("InteractionWorldSubsystem valid"), Subsystem))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	APawn* Pawn1 = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor1 = NewObject<UEI_InteractorComponent>(Pawn1);
	Pawn1->AddInstanceComponent(Interactor1);
	Interactor1->RegisterComponent();

	APawn* Pawn2 = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor2 = NewObject<UEI_InteractorComponent>(Pawn2);
	Pawn2->AddInstanceComponent(Interactor2);
	Interactor2->RegisterComponent();

	// 1. Interactor1 成功占用 TargetActor
	TestTrue(TEXT("Interactor1 occupies TargetActor"), Subsystem->TryOccupyActor(TargetActor, Interactor1));
	TestFalse(TEXT("TargetActor is not occupied by other for Interactor1"), Subsystem->IsActorOccupiedByOther(TargetActor, Interactor1));
	TestTrue(TEXT("TargetActor IS occupied by other for Interactor2"), Subsystem->IsActorOccupiedByOther(TargetActor, Interactor2));
	TestFalse(TEXT("Interactor2 cannot occupy already occupied Actor"), Subsystem->TryOccupyActor(TargetActor, Interactor2));

	// 2. Interactor1 释放占用
	Subsystem->ReleaseActorOccupancy(TargetActor, Interactor1);
	TestFalse(TEXT("TargetActor no longer occupied"), Subsystem->IsActorOccupiedByOther(TargetActor, Interactor2));
	TestTrue(TEXT("Interactor2 can now occupy TargetActor"), Subsystem->TryOccupyActor(TargetActor, Interactor2));

	// 3. 测试自动释放：调用 ReleaseAllOccupanciesForInteractor
	Subsystem->ReleaseAllOccupanciesForInteractor(Interactor2);
	TestFalse(TEXT("Occupancy released for Interactor2"), Subsystem->IsActorOccupiedByOther(TargetActor, Interactor1));

	// 4. 全局冷却测试
	Subsystem->SetActorLastInteractionTime(TargetActor, 100.0);
	TestTrue(TEXT("In cooldown at 102s"), Subsystem->IsActorInCooldown(TargetActor, 5.0f, 102.0));
	TestFalse(TEXT("Out of cooldown at 106s"), Subsystem->IsActorInCooldown(TargetActor, 5.0f, 106.0));

	TestWorld->DestroyWorld(false);
	return true;
}

// 51. 3A 工业级提示：提示可见锥形与锁定展示测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_DirectionalPromptVisibleAngleTest,
	"ExampleInteraction.3A.DirectionalPromptVisibleAngle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_DirectionalPromptVisibleAngleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	Pawn->SetActorLocation(FVector(0.f, 0.f, 0.f));
	Pawn->SetActorRotation(FRotator(0.f, 0.f, 0.f));

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UBoxComponent* TargetBox = NewObject<UBoxComponent>(TargetActor);
	TargetBox->InitBoxExtent(FVector(30.f, 30.f, 30.f));
	TargetBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TargetBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TargetBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	TargetActor->SetRootComponent(TargetBox);
	TargetBox->RegisterComponent();
	// Target 在 (120, 0, 0)，面向 120 度
	TargetActor->SetActorLocationAndRotation(FVector(120.f, 0.f, 0.f), FRotator(0.f, 120.f, 0.f));

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	Interactable->SetupAttachment(TargetBox);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	Interactable->SetMaxInteractionAngle(45.f);
	FEI_InteractionTestHelper::MaxPromptVisibleAngle(Interactable) = 90.f;
	FEI_InteractionTestHelper::bShowPromptWhenLocked(Interactable) = true;

	// 验证玩家处于 60 度夹角：超出 45 度交互锥，但在 90 度提示锥内
	const bool bInInteract = Interactable->IsLocationWithinInteractionCone(Pawn->GetActorLocation());
	const bool bInPrompt = Interactable->IsLocationWithinPromptCone(Pawn->GetActorLocation());
	TestFalse(TEXT("Outside interaction cone (60 > 45)"), bInInteract);
	TestTrue(TEXT("Inside prompt cone (60 <= 90)"), bInPrompt);

	// 验证 SelectHoveringInteractable 仍能选中该对象以展示锁定提示
	UEI_InteractableComponent* Selected = Interactor->SelectHoveringInteractable();
	TestEqual(TEXT("Selected interactable is Candidate"), Selected, Interactable);

	// 验证交互本身被拒绝（锁定）
	TestFalse(TEXT("CanInteract returns false when outside interaction cone"), Interactable->CanInteract(Interactor));

	TestWorld->DestroyWorld(false);
	return true;
}

// 52. 3A 工业级客户端保护：服务端拒绝原因 "Cooldown Active" 下保护本地冷却不被覆写测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ClientValidationCooldownProtectionTest,
	"ExampleInteraction.3A.ClientValidationCooldownProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ClientValidationCooldownProtectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	// 设定目标处于冷却中
	Interactable->SetCurrentPhase(EEI_InteractionPhase::Cooldown);
	TestEqual(TEXT("Target is in Cooldown phase"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Cooldown);

	// 1. 服务端/ListenServer 权威保护 (CORE-P1-10)：权威端收到任意拒绝回执均不得回滚权威冷却
	Interactor->Client_InteractionValidated(TargetActor, false, TEXT("Hold Duration Validation Failed"));
	TestEqual(TEXT("Authority cooldown preserved regardless of rejection reason"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Cooldown);

	// 2. 非权威客户端代理 (ROLE_AutonomousProxy / ROLE_SimulatedProxy)
	Pawn->SetRole(ROLE_AutonomousProxy);
	TargetActor->SetRole(ROLE_SimulatedProxy);

	// 收到 "Cooldown Active" 拒绝时，保护本地复制冷却不被覆写
	Interactor->Client_InteractionValidated(TargetActor, false, TEXT("Cooldown Active"));
	TestEqual(TEXT("Client cooldown phase preserved on Cooldown Active rejection"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Cooldown);

	// 收到其他原因的拒绝（如 Hold Duration Failed），客户端正常回滚本地预测状态至 Idle
	Interactor->Client_InteractionValidated(TargetActor, false, TEXT("Hold Duration Validation Failed"));
	TestEqual(TEXT("Client resets predicted phase to Idle on non-cooldown rejection"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	TestWorld->DestroyWorld(false);
	return true;
}

// 53. 3A 工业级动画通知：AnimNotifyState_QTEWindow 自定义按键与模式覆盖测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AnimNotifyQTECustomKeyAndTypeTest,
	"ExampleInteraction.3A.AnimNotifyQTECustomKeyAndType",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AnimNotifyQTECustomKeyAndTypeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* CharacterActor = TestWorld->SpawnActor<AActor>();
	USkeletalMeshComponent* MeshComp = NewObject<USkeletalMeshComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(MeshComp);
	MeshComp->RegisterComponent();

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData OriginalData;
	OriginalData.InteractionType = EEI_InteractionType::EIT_TimedWindow;
	OriginalData.DisplayText = FText::FromString(TEXT("Original"));
	Interactable->SetInteractableData(OriginalData);

	UEI_AnimNotifyState_QTEWindow* QTENotify = NewObject<UEI_AnimNotifyState_QTEWindow>();
	QTENotify->OverrideInteractionType = EEI_InteractionType::EIT_Mash;
	UEI_InteractionKey* CustomKey = NewObject<UEI_InteractionKey>();
	QTENotify->OverrideKey = CustomKey;
	QTENotify->OverridePromptText = FText::FromString(TEXT("Mash Fast!"));

	FAnimNotifyEventReference EventRef;

	// 1. NotifyBegin 通过瞬态 ActiveNotifyQTEParams 覆盖生效值，不篡改复制态基础 InteractableData (CORE-P0-03)
	QTENotify->NotifyBegin(MeshComp, nullptr, 1.0f, EventRef);
	TestEqual(TEXT("Effective InteractionType overridden to Mash"), Interactable->GetInteractionType(), EEI_InteractionType::EIT_Mash);
	TestEqual(TEXT("Effective InteractionKey overridden to CustomKey"), Interactable->GetResolvedInteractionKey(), CustomKey);
	TestEqual(TEXT("Effective DisplayText overridden to Mash Fast!"), Interactable->GetEffectiveDisplayText().ToString(), FString(TEXT("Mash Fast!")));
	TestEqual(TEXT("Base replicated InteractionType remains TimedWindow"), Interactable->GetInteractableData().InteractionType, EEI_InteractionType::EIT_TimedWindow);
	TestEqual(TEXT("Base replicated DisplayText remains Original"), Interactable->GetInteractableData().DisplayText.ToString(), FString(TEXT("Original")));

	// 2. NotifyEnd 清理瞬态覆盖，有效值恢复原始参数
	QTENotify->NotifyEnd(MeshComp, nullptr, EventRef);
	TestEqual(TEXT("Effective InteractionType restored to TimedWindow"), Interactable->GetInteractionType(), EEI_InteractionType::EIT_TimedWindow);
	TestEqual(TEXT("Effective DisplayText restored to Original"), Interactable->GetEffectiveDisplayText().ToString(), FString(TEXT("Original")));

	TestWorld->DestroyWorld(false);
	return true;
}

// 54. 3A 工业级高阶特性：子弹时间(0.25x)下时机校准防作弊与多角色(CDO)状态完全隔离测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_QTEWindowUnderTimeDilationAndConcurrentMeshIsolationTest,
	"ExampleInteraction.3A.QTEWindowUnderTimeDilationAndConcurrentMeshIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_QTEWindowUnderTimeDilationAndConcurrentMeshIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	// 角色 A
	APawn* PawnA = TestWorld->SpawnActor<APawn>();
	APlayerController* PC_A = TestWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PawnA"), PawnA) || !TestNotNull(TEXT("PC_A"), PC_A))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC_A->Possess(PawnA);
	PawnA->SetActorLocation(FVector(0.f, 0.f, 0.f));
	USkeletalMeshComponent* MeshA = NewObject<USkeletalMeshComponent>(PawnA);
	PawnA->AddInstanceComponent(MeshA);
	MeshA->RegisterComponent();
	UEI_InteractorComponent* InteractorA = NewObject<UEI_InteractorComponent>(PawnA);
	PawnA->AddInstanceComponent(InteractorA);
	InteractorA->RegisterComponent();
	UEI_InteractableComponent* CompA = NewObject<UEI_InteractableComponent>(PawnA);
	PawnA->AddInstanceComponent(CompA);
	CompA->RegisterComponent();
	CompA->InteractableData.DelayBetweenInteraction = 0.0f;

	// 角色 B
	APawn* PawnB = TestWorld->SpawnActor<APawn>();
	APlayerController* PC_B = TestWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PawnB"), PawnB) || !TestNotNull(TEXT("PC_B"), PC_B))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC_B->Possess(PawnB);
	PawnB->SetActorLocation(FVector(100.f, 0.f, 0.f));
	USkeletalMeshComponent* MeshB = NewObject<USkeletalMeshComponent>(PawnB);
	PawnB->AddInstanceComponent(MeshB);
	MeshB->RegisterComponent();
	UEI_InteractorComponent* InteractorB = NewObject<UEI_InteractorComponent>(PawnB);
	PawnB->AddInstanceComponent(InteractorB);
	InteractorB->RegisterComponent();
	UEI_InteractableComponent* CompB = NewObject<UEI_InteractableComponent>(PawnB);
	PawnB->AddInstanceComponent(CompB);
	CompB->RegisterComponent();
	CompB->InteractableData.DelayBetweenInteraction = 0.0f;

	// 共享同一 UAnimNotifyState CDO 资产实例
	UEI_AnimNotifyState_QTEWindow* SharedNotify = NewObject<UEI_AnimNotifyState_QTEWindow>();
	SharedNotify->TimedWindowStart = 0.4f;
	SharedNotify->TimedWindowEnd = 0.85f;
	SharedNotify->TimedSweetSpotStart = 0.6f;
	SharedNotify->TimedSweetSpotEnd = 0.7f;
	SharedNotify->bEnableTimeDilation = true;
	SharedNotify->CustomTimeDilation = 0.25f;

	FAnimNotifyEventReference EventRef;

	// 1. A 与 B 共享同一个 NotifyBegin 启动
	SharedNotify->NotifyBegin(MeshA, nullptr, 1.0f, EventRef);
	SharedNotify->NotifyBegin(MeshB, nullptr, 1.0f, EventRef);

	TestFalse(TEXT("MeshA not completed initially"), SharedNotify->IsQTECompleted(MeshA));
	TestFalse(TEXT("MeshB not completed initially"), SharedNotify->IsQTECompleted(MeshB));

	// 2. MeshA 独立推进到 0.65s (SweetSpot 区间)，MeshB 独立保持 0.0s
	SharedNotify->NotifyTick(MeshA, nullptr, 0.65f, EventRef);
	TestEqual(TEXT("MeshA progress at 0.65"), SharedNotify->GetCurrentProgress(MeshA), 0.65f);
	TestEqual(TEXT("MeshB progress strictly isolated at 0.0"), SharedNotify->GetCurrentProgress(MeshB), 0.0f);

	// 3. MeshA 触发 SweetSpot 判定成功
	CompA->Interact(InteractorA, true, EEI_InteractionTriggerType::EITT_TimedSweetSpot);
	TestTrue(TEXT("MeshA marked completed"), SharedNotify->IsQTECompleted(MeshA));
	TestFalse(TEXT("MeshB strictly unpolluted by MeshA completion"), SharedNotify->IsQTECompleted(MeshB));

	// 4. 服务端时钟谐波校验：真实按 0.25x 子弹时间推进 2.6s 现实时间 (2.6 * 0.25 = 0.65s 世界时间命中 SweetSpot [0.6, 0.7])
	UEI_InteractionWorldSubsystem* WorldSub = UEI_InteractionWorldSubsystem::Get(TestWorld);
	const float CurrentDilation = UGameplayStatics::GetGlobalTimeDilation(TestWorld);
	TestTrue(TEXT("Bullet time dilation active at 0.25x"), FMath::IsNearlyEqual(CurrentDilation, 0.25f, 0.01f));
	if (WorldSub) TestTrue(TEXT("WorldSub reports active QTE dilation"), WorldSub->HasActiveQTETimeDilation());

	UEI_TestValidationReasonListener* ReasonListenerA = NewObject<UEI_TestValidationReasonListener>(InteractorA);
	InteractorA->OnInteractionValidatedWithReason.AddDynamic(ReasonListenerA, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	TestWorld->TimeSeconds += 2.6 * static_cast<double>(CurrentDilation); // 100.0 -> 100.65
	ReasonListenerA->bCalled = false;
	InteractorA->Server_InteractTarget(PawnA, CompA, EEI_InteractionTriggerType::EITT_TimedSweetSpot);
	TestTrue(TEXT("MeshA server validates successfully under bullet time"), ReasonListenerA->bCalled && ReasonListenerA->bAccepted);
	TestEqual(TEXT("MeshA phase resets to Idle after commit"), CompA->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	// 5. MeshB 仅推进 0.2s，未达窗口直接结束，触发失败分支；MeshA 仍持膨胀栈令牌，时间膨胀维持 0.25x
	SharedNotify->NotifyTick(MeshB, nullptr, 0.2f, EventRef);
	UEI_TestFailListener* FailListenerB = NewObject<UEI_TestFailListener>(TestWorld);
	CompB->OnInteractionFailed.AddDynamic(FailListenerB, &UEI_TestFailListener::OnComponentFailed);

	SharedNotify->NotifyEnd(MeshB, nullptr, EventRef);
	TestTrue(TEXT("MeshB correctly fails without false-positive completion from MeshA"), FailListenerB->ComponentFailCount > 0);
	TestTrue(TEXT("Time dilation remains 0.25x while MeshA window is still active"),
		FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(TestWorld), 0.25f, 0.01f));

	// 6. MeshA 执行 NotifyEnd 收尾并弹出最后一枚令牌，时间膨胀栈归零恢复 1.0x
	SharedNotify->NotifyEnd(MeshA, nullptr, EventRef);
	TestTrue(TEXT("Time dilation restored to 1.0x after all meshes end"),
		FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(TestWorld), 1.0f, 0.01f));
	if (WorldSub) TestFalse(TEXT("QTE time dilation stack empty after both meshes end"), WorldSub->HasActiveQTETimeDilation());

	TestWorld->DestroyWorld(false);
	return true;
}

// 55. 3A 工业级目标锁定与悬停数组重置测试：仅在 NotifyQTE 或 对位/进场 期间锁定，且 PendingOverlappingInteractables 不重复追加
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_SelectHoveringInteractableLockAndArrayResetTest,
	"ExampleInteraction.3A.SelectHoveringInteractableLockAndArrayReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_SelectHoveringInteractableLockAndArrayResetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	Pawn->SetActorLocation(FVector(0.f, 0.f, 0.f));
	Pawn->SetActorRotation(FRotator(0.f, 0.f, 0.f));

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActorA = TestWorld->SpawnActor<AActor>();
	TargetActorA->SetActorLocation(FVector(100.f, 0.f, 0.f));
	UEI_InteractableComponent* CompA = NewObject<UEI_InteractableComponent>(TargetActorA);
	TargetActorA->AddInstanceComponent(CompA);
	CompA->RegisterComponent();

	// 1. 设置 ActiveHoldTarget 为 CompA，处于 ActiveLoop 但不是 NotifyDrivenQTE
	FEI_InteractionTestHelper::ActiveHoldTarget(Interactor) = CompA;
	CompA->SetCurrentPhase(EEI_InteractionPhase::ActiveLoop);
	CompA->SetNotifyDrivenQTEActive(false);

	// 当转头向后（ActorRotation 180 度），普通长按不应死锁在 CompA 上（因为不是 QTE 或 Aligning/Starting）
	Pawn->SetActorRotation(FRotator(0.f, 180.f, 0.f));
	UEI_InteractableComponent* Selected = Interactor->SelectHoveringInteractable();
	TestNotEqual(TEXT("Normal ActiveLoop does not lock hover target when turning away"), Selected, CompA);

	// 2. 当处于 NotifyDrivenQTE 时，转头也必须锁定 CompA，且多次调用不会使 PendingOverlappingInteractables 无限膨胀
	CompA->SetNotifyDrivenQTEActive(true);
	Selected = Interactor->SelectHoveringInteractable();
	TestEqual(TEXT("NotifyDrivenQTE locks hover target even when turned away"), Selected, CompA);
	TestEqual(TEXT("PendingOverlappingInteractables num is 1 after first call"), FEI_InteractionTestHelper::PendingOverlappingInteractables(Interactor).Num(), 1);

	// 再次调用，验证 PendingOverlappingInteractables.Reset() 起效，长度依然为 1 而非 2
	Selected = Interactor->SelectHoveringInteractable();
	TestEqual(TEXT("PendingOverlappingInteractables num remains 1 on second call"), FEI_InteractionTestHelper::PendingOverlappingInteractables(Interactor).Num(), 1);

	// 3. 当处于 Aligning 或 Starting 时同样锁定
	CompA->SetNotifyDrivenQTEActive(false);
	CompA->SetCurrentPhase(EEI_InteractionPhase::Aligning);
	Selected = Interactor->SelectHoveringInteractable();
	TestEqual(TEXT("Aligning phase locks hover target"), Selected, CompA);
	TestEqual(TEXT("PendingOverlappingInteractables num is 1 for Aligning"), FEI_InteractionTestHelper::PendingOverlappingInteractables(Interactor).Num(), 1);

	TestWorld->DestroyWorld(false);
	return true;
}

// 56. 3A 工业级动画驱动 QTE：连打模式(Mash)下 NotifyTick 不自动累加时长与 MashSuccess 完成跳转
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_AnimNotifyQTEWindowMashNotAutoTickedAndMashSuccessTest,
	"ExampleInteraction.3A.AnimNotifyQTEWindowMashNotAutoTickedAndMashSuccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_AnimNotifyQTEWindowMashNotAutoTickedAndMashSuccessTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* CharacterActor = TestWorld->SpawnActor<AActor>();
	USkeletalMeshComponent* MeshComp = NewObject<USkeletalMeshComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(MeshComp);
	MeshComp->RegisterComponent();

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(CharacterActor);
	CharacterActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_AnimNotifyState_QTEWindow* QTENotify = NewObject<UEI_AnimNotifyState_QTEWindow>();
	QTENotify->OverrideInteractionType = EEI_InteractionType::EIT_Mash;

	FAnimNotifyEventReference EventRef;

	// 1. NotifyBegin 启动 QTE Window（通过瞬态覆盖呈现 EIT_Mash）
	QTENotify->NotifyBegin(MeshComp, nullptr, 1.0f, EventRef);
	TestEqual(TEXT("Effective InteractionType is Mash"), Interactable->GetInteractionType(), EEI_InteractionType::EIT_Mash);
	TestEqual(TEXT("Phase is ActiveLoop"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);

	const float InitialTime = Interactable->GetInteractionTime();

	// 2. NotifyTick 推进 0.2s：由于是 Mash 模式，绝不能自动累加时间！
	QTENotify->NotifyTick(MeshComp, nullptr, 0.2f, EventRef);
	TestEqual(TEXT("Mash mode interaction time is NOT auto-incremented by NotifyTick"), Interactable->GetInteractionTime(), InitialTime);

	// 3. 验证 Interact 与 PredictInteract 收到 EITT_MashSuccess 时均正确设置 bNotifyQTECompleted = true
	Interactable->SetNotifyQTECompleted(false);
	Interactable->Interact(Interactor, true, EEI_InteractionTriggerType::EITT_MashSuccess);
	TestTrue(TEXT("bNotifyQTECompleted is true on Interact with EITT_MashSuccess"), Interactable->IsNotifyQTECompleted());

	Interactable->SetNotifyQTECompleted(false);
	Interactable->PredictInteract(Interactor, EEI_InteractionTriggerType::EITT_MashSuccess);
	TestTrue(TEXT("bNotifyQTECompleted is true on PredictInteract with EITT_MashSuccess"), Interactable->IsNotifyQTECompleted());

	QTENotify->NotifyEnd(MeshComp, nullptr, EventRef);
	TestWorld->DestroyWorld(false);
	return true;
}

// 57. 3A 工业级动画擦除与进度归零保护：SetCurrentInteractionTime(0) 安全停止擦除且防止蒙太奇定格在第 0 帧
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_SetCurrentInteractionTimeZeroScrubbingResetTest,
	"ExampleInteraction.3A.SetCurrentInteractionTimeZeroScrubbingReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_SetCurrentInteractionTimeZeroScrubbingResetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 2.0f;
	Data.bEnableAnimationScrubbing = true;
	Interactable->SetInteractableData(Data);

	// 1. 推进到 1.0s (50%)
	const float Progress50 = Interactable->SetCurrentInteractionTime(1.0f, Interactor);
	TestEqual(TEXT("Progress is 50%"), Progress50, 0.5f);
	TestTrue(TEXT("Replicated percentage is around 128"), Interactable->ReplicatedInteractionPercentage > 0);

	// 2. 调用 SetCurrentInteractionTime(0.0f) 归零：安全早退，广播 0.f，量化字段清零
	const float ProgressZero = Interactable->SetCurrentInteractionTime(0.0f, Interactor);
	TestEqual(TEXT("Return value is 0.f"), ProgressZero, 0.f);
	TestEqual(TEXT("CurrentInteractionTime is 0.f"), Interactable->GetInteractionTime(), 0.f);
	TestEqual(TEXT("ReplicatedInteractionPercentage is 0 on zero time"), Interactable->ReplicatedInteractionPercentage, static_cast<uint8>(0));

	// 3. 负数时长保护 (-0.5f)
	const float ProgressNegative = Interactable->SetCurrentInteractionTime(-0.5f, Interactor);
	TestEqual(TEXT("Negative time returns 0.f"), ProgressNegative, 0.f);
	TestEqual(TEXT("CurrentInteractionTime remains 0.f"), Interactable->GetInteractionTime(), 0.f);
	TestEqual(TEXT("ReplicatedInteractionPercentage remains 0"), Interactable->ReplicatedInteractionPercentage, static_cast<uint8>(0));

	TestWorld->DestroyWorld(false);
	return true;
}

// 58. 3A 工业级联机动画擦除进度与非活跃目标锁定保护测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ReplicatedScrubbingZeroAndInactiveLockTest,
	"ExampleInteraction.3A.ReplicatedScrubbingZeroAndInactiveLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ReplicatedScrubbingZeroAndInactiveLockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn valid"), Pawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	// 1. 验证 SelectHoveringInteractable：当 ActiveHoldTarget 处于 Aligning 或 QTE，但被置为 Inactive 时，不强制锁定
	FEI_InteractionTestHelper::ActiveHoldTarget(Interactor) = Interactable;
	Interactable->SetCurrentPhase(EEI_InteractionPhase::Aligning);
	Interactable->SetInteractionActiveLocalVisual(false);
	FEI_InteractionTestHelper::bInteractionActive(Interactable) = false;
	Pawn->SetActorRotation(FRotator(0.f, 180.f, 0.f));
	UEI_InteractableComponent* Selected = Interactor->SelectHoveringInteractable();
	TestNull(TEXT("Inactive target is not locked in hover even if phase is Aligning"), Selected);

	// 2. 验证 OnRep_ReplicatedInteractionPercentage：量化进度为 0 时安全停止擦除
	FEI_InteractionTestHelper::bInteractionActive(Interactable) = true;
	Interactable->SetInteractionActiveLocalVisual(true);
	Interactable->ReserveInteractable(Interactor);
	Interactable->ReplicatedInteractionPercentage = 0;
	Interactable->OnRep_ReplicatedInteractionPercentage();
	TestEqual(TEXT("ReplicatedInteractionPercentage remains 0"), Interactable->ReplicatedInteractionPercentage, static_cast<uint8>(0));
	TestEqual(TEXT("InteractionTime remains 0 after OnRep 0%"), Interactable->GetInteractionTime(), 0.f);

	Interactable->ReplicatedInteractionPercentage = 128;
	Interactable->OnRep_ReplicatedInteractionPercentage();
	TestEqual(TEXT("ReplicatedInteractionPercentage remains 128"), Interactable->ReplicatedInteractionPercentage, static_cast<uint8>(128));

	Interactable->ReplicatedInteractionPercentage = 0;
	Interactable->OnRep_ReplicatedInteractionPercentage();
	TestEqual(TEXT("ReplicatedInteractionPercentage resets to 0"), Interactable->ReplicatedInteractionPercentage, static_cast<uint8>(0));

	// 3. 验证 UpdateAnimationScrubbing 在 Interactor 为 nullptr 时能够正确回退到 OccupyingInteractor
	FEI_InteractableData Data;
	Data.bEnableAnimationScrubbing = true;
	Data.InteractionDuration = 2.0f;
	Interactable->SetInteractableData(Data);
	Interactable->UpdateAnimationScrubbing(0.f, nullptr);
	TestEqual(TEXT("InteractionTime remains 0 after zero percentage scrubbing"), Interactable->GetInteractionTime(), 0.f);

	TestWorld->DestroyWorld(false);
	return true;
}

// 59. 服务端进度定时器在本地控制 Pawn（Standalone / 房主）时不重复累加测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerProgressStandaloneNoDoubleCountTest,
	"ExampleInteraction.3A.ServerProgressStandaloneNoDoubleCount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerProgressStandaloneNoDoubleCountTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* LocalPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("LocalPawn valid"), LocalPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);
	PC->Possess(LocalPawn);
	TestTrue(TEXT("LocalPawn is locally controlled"), LocalPawn->IsLocallyControlled());

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(LocalPawn);
	LocalPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 2.0f;
	Interactable->SetInteractableData(Data);

	Interactable->ReserveInteractable(Interactor);
	Interactable->SetCurrentPhase(EEI_InteractionPhase::ActiveLoop);
	Interactable->SetCurrentInteractionTime(0.5f, Interactor);

	// 调用 UpdateServerInteractionProgress，由于 LocalPawn 是本地控制，严禁重复累加
	Interactable->UpdateServerInteractionProgress();
	TestEqual(TEXT("CurrentInteractionTime not double counted for locally controlled pawn"), Interactable->GetInteractionTime(), 0.5f);

	TestWorld->DestroyWorld(false);
	return true;
}

// 60. 服务端进度定时器远端镜像上限 99% 钳制与 Decay 衰减归零测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerProgressClampedMirrorTest,
	"ExampleInteraction.3A.ServerProgressClampedMirror",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerProgressClampedMirrorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	// 创建未被本地 Controller Possess 的远端 Pawn
	APawn* RemotePawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("RemotePawn valid"), RemotePawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	TestFalse(TEXT("RemotePawn is not locally controlled"), RemotePawn->IsLocallyControlled());

	UEI_InteractorComponent* RemoteInteractor = NewObject<UEI_InteractorComponent>(RemotePawn);
	RemotePawn->AddInstanceComponent(RemoteInteractor);
	RemoteInteractor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 1.0f;
	Interactable->SetInteractableData(Data);

	Interactable->ReserveInteractable(RemoteInteractor);
	Interactable->SetCurrentPhase(EEI_InteractionPhase::ActiveLoop);
	// 设置到接近 1.0f 的 0.985f
	Interactable->SetCurrentInteractionTime(0.985f, RemoteInteractor);

	// 调用 UpdateServerInteractionProgress，应钳制在 Duration * 0.99f = 0.99f，不跨越 1.0f 归零
	Interactable->UpdateServerInteractionProgress();
	TestTrue(TEXT("CurrentInteractionTime is clamped to 0.99f"), FMath::IsNearlyEqual(Interactable->GetInteractionTime(), 0.99f, 0.001f));
	TestEqual(TEXT("CurrentPhase remains ActiveLoop without premature zero reset"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);

	// 测试 HoldWithDecay 在无人 Hover 时的衰减
	Data.InteractionType = EEI_InteractionType::EIT_HoldWithDecay;
	Data.DecayRate = 1.0f;
	Data.InteractionDuration = 2.0f;
	Interactable->SetInteractableData(Data);
	Interactable->ReleaseReservation(RemoteInteractor);
	Interactable->SetCurrentPhase(EEI_InteractionPhase::Idle);
	Interactable->SetCurrentInteractionTime(1.0f, nullptr);

	// 衰减推进：1.0f - (1.0 * 2.0 * 0.05f) = 0.9f
	Interactable->UpdateServerInteractionProgress();
	TestTrue(TEXT("CurrentInteractionTime decayed in server progress"), FMath::IsNearlyEqual(Interactable->GetInteractionTime(), 0.9f, 0.01f));

	TestWorld->DestroyWorld(false);
	return true;
}

// 61. Server_CancelInteractTarget 携带 ActionOptionTag 正确覆写子选项类型与时长测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerCancelOptionTagOverrideTest,
	"ExampleInteraction.3A.ServerCancelOptionTagOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerCancelOptionTagOverrideTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	const FGameplayTag OptionTag = TAG_EI_Test_ActionPrimary.GetTag();
	if (!TestTrue(TEXT("Native OptionTag valid"), OptionTag.IsValid())) { TestWorld->DestroyWorld(false); return false; }

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press; // 主类型是 Press
	Data.InteractionDuration = 0.f;

	FEI_InteractionOption DecayOption;
	DecayOption.OptionTag = OptionTag;
	DecayOption.InteractionType = EEI_InteractionType::EIT_HoldWithDecay; // 子选项是 HoldWithDecay
	DecayOption.InteractionDuration = 3.0f;
	Data.InteractionOptions.Add(DecayOption);
	Interactable->SetInteractableData(Data);

	// 模拟已开始对 OptionTag 进行长按
	FEI_InteractionTestHelper::ServerHoldTarget(Interactor) = Interactable;
	FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) = 98.0;
	FEI_InteractionTestHelper::ServerCumulativeHoldSeconds(Interactor) = 0.0;
	FEI_InteractionTestHelper::ActiveHoldActionOptionTag(Interactor) = OptionTag;

	// 服务端松手取消，传入 OptionTag
	Interactor->Server_CancelInteractTarget(TargetActor, Interactable, OptionTag);

	// 断言：由于正确覆写了 HoldWithDecay，ServerCumulativeHoldSeconds 记录了 2.0 秒蓄力段而非清零！
	TestTrue(TEXT("ServerCumulativeHoldSeconds preserved for HoldWithDecay sub-option"),
		FMath::IsNearlyEqual(FEI_InteractionTestHelper::ServerCumulativeHoldSeconds(Interactor), 2.0, 0.01));
	TestTrue(TEXT("ServerLastReleaseTime recorded release timestamp"),
		FEI_InteractionTestHelper::ServerLastReleaseTime(Interactor) > 0.0);

	TestWorld->DestroyWorld(false);
	return true;
}

// 62. SelectedOptionIndex 切换与按键匹配安全性测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_SelectedOptionIndexKeyMatchingTest,
	"ExampleInteraction.3A.SelectedOptionIndexKeyMatching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_SelectedOptionIndexKeyMatchingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UEI_InteractionKey* KeyPrimary = NewObject<UEI_InteractionKey>();
	UEI_InteractionKey* KeyOption = NewObject<UEI_InteractionKey>();
	UEI_InteractionKey* KeyUnrelated = NewObject<UEI_InteractionKey>();

	const FGameplayTag OptionTag = TAG_EI_Test_ActionPrimary.GetTag();
	if (!TestTrue(TEXT("Native OptionTag valid"), OptionTag.IsValid())) { TestWorld->DestroyWorld(false); return false; }

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.InteractionKey = KeyPrimary;

	FEI_InteractionOption SubOption;
	SubOption.OptionTag = OptionTag;
	SubOption.InteractionType = EEI_InteractionType::EIT_Hold;
	SubOption.InteractionDuration = 2.0f;
	SubOption.InteractionKey = KeyOption;
	Data.InteractionOptions.Add(SubOption);
	Interactable->SetInteractableData(Data);

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	Interactor->SetSelectedOptionIndex(1); // 选中子选项 1

	// 1. 按下一个无关按键 KeyUnrelated，不应触发/匹配到子选项 1
	Interactor->InteractionInput(KeyUnrelated, true);
	TestFalse(TEXT("Unrelated key does not activate OptionTag"),
		Interactor->GetActiveHoldActionOptionTag() == OptionTag);
	Interactor->InteractionInput(KeyUnrelated, false);

	// 2. 按下子选项所配置的 KeyOption，成功匹配
	Interactor->InteractionInput(KeyOption, true);
	TestEqual(TEXT("Matching key activates OptionTag"),
		Interactor->GetActiveHoldActionOptionTag(), OptionTag);

	// 3. UpdateInteraction 推进长按
	Interactor->UpdateInteraction(0.5f);
	TestTrue(TEXT("Interaction time advances with matching key on selected option"),
		Interactable->GetInteractionTime() > 0.4f);

	Interactor->InteractionInput(KeyOption, false);
	TestWorld->DestroyWorld(false);
	return true;
}

// 63. 动画擦除平滑插值 (FInterpTo) 与归零重置测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ScrubbingSmoothingInterpolationTest,
	"ExampleInteraction.3A.ScrubbingSmoothingInterpolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ScrubbingSmoothingInterpolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UAnimMontage* DummyMontage = NewObject<UAnimMontage>();
	FEI_InteractableData Data;
	Data.bEnableAnimationScrubbing = true;
	Data.InteractionDuration = 1.0f;
	Data.InteractableMontage = DummyMontage;
	Interactable->SetInteractableData(Data);

	// 1. 更新为 0.5f 时，TargetScrubPercentage 设为 0.5f
	Interactable->UpdateAnimationScrubbing(0.5f, nullptr);
	TestEqual(TEXT("TargetScrubPercentage is 0.5f"), FEI_InteractionTestHelper::TargetScrubPercentage(Interactable), 0.5f);
	TestTrue(TEXT("SmoothedScrubPercentage has started moving towards 0.5f"),
		FEI_InteractionTestHelper::SmoothedScrubPercentage(Interactable) > 0.f &&
		FEI_InteractionTestHelper::SmoothedScrubPercentage(Interactable) <= 0.5f);

	// 2. 传入 1.0f 时直接归位并关闭 Pending
	Interactable->UpdateAnimationScrubbing(1.0f, nullptr);
	TestEqual(TEXT("SmoothedScrubPercentage snaps to 1.0f on complete"),
		FEI_InteractionTestHelper::SmoothedScrubPercentage(Interactable), 1.0f);
	TestFalse(TEXT("bHasPendingScrubTarget is false on complete"),
		FEI_InteractionTestHelper::bHasPendingScrubTarget(Interactable));

	// 3. 传入 0.0f 时直接归位
	Interactable->UpdateAnimationScrubbing(0.0f, nullptr);
	TestEqual(TEXT("SmoothedScrubPercentage snaps to 0.0f on reset"),
		FEI_InteractionTestHelper::SmoothedScrubPercentage(Interactable), 0.0f);
	TestFalse(TEXT("bHasPendingScrubTarget is false on reset"),
		FEI_InteractionTestHelper::bHasPendingScrubTarget(Interactable));

	TestWorld->DestroyWorld(false);
	return true;
}

// 64. 子选项与交互物 bRepeatWhileHeld 自动解析测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_RepeatWhileHeldEffectiveKeyResolutionTest,
	"ExampleInteraction.3A.RepeatWhileHeldEffectiveKeyResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_RepeatWhileHeldEffectiveKeyResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	// 输入 Key 没有开启 bRepeatWhileHeld
	UEI_InteractionKey* GenericInputKey = NewObject<UEI_InteractionKey>();
	GenericInputKey->bRepeatWhileHeld = false;

	// 选项 Key 开启了 bRepeatWhileHeld = true
	UEI_InteractionKey* OptionKey = NewObject<UEI_InteractionKey>();
	OptionKey->bRepeatWhileHeld = true;

	const FGameplayTag OptionTag = TAG_EI_Test_ActionPrimary.GetTag();
	if (!TestTrue(TEXT("Native OptionTag valid"), OptionTag.IsValid())) { TestWorld->DestroyWorld(false); return false; }

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 0.5f;

	FEI_InteractionOption Option;
	Option.OptionTag = OptionTag;
	Option.InteractionType = EEI_InteractionType::EIT_Hold;
	Option.InteractionDuration = 0.5f;
	Option.InteractionKey = OptionKey;
	Data.InteractionOptions.Add(Option);
	Interactable->SetInteractableData(Data);

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	FEI_InteractionTestHelper::ActiveHoldActionOptionTag(Interactor) = OptionTag;

	// 模拟已触发过一次交互
	FEI_InteractionTestHelper::TriggeredKeys(Interactor).Add(GenericInputKey);

	// TryTriggerInteraction 应从 OptionKey 解析到 bRepeatWhileHeld = true，允许再次触发
	const bool bAllowed = Interactor->TryTriggerInteraction(Interactable, GenericInputKey, EEI_InteractionTriggerType::EITT_Hold, OptionTag);
	TestTrue(TEXT("TryTriggerInteraction allows repeat when option key has bRepeatWhileHeld"), bAllowed);

	TestWorld->DestroyWorld(false);
	return true;
}

// 65. 服务端子选项类型与时长镜像推进及 HoldWithDecay 阻尼衰减测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerProgressSubOptionTypeAndDurationTest,
	"ExampleInteraction.3A.ServerProgressSubOptionTypeAndDuration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerProgressSubOptionTypeAndDurationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APawn* RemotePawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("RemotePawn valid"), RemotePawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractorComponent* RemoteInteractor = NewObject<UEI_InteractorComponent>(RemotePawn);
	RemotePawn->AddInstanceComponent(RemoteInteractor);
	RemoteInteractor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	const FGameplayTag OptionTag = TAG_EI_Test_ActionPrimary.GetTag();
	if (!TestTrue(TEXT("Native OptionTag valid"), OptionTag.IsValid())) { TestWorld->DestroyWorld(false); return false; }

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press; // 主配置为普通短按
	Data.InteractionDuration = 0.0f;
	Data.DecayRate = 1.0f;

	FEI_InteractionOption Option;
	Option.OptionTag = OptionTag;
	Option.InteractionType = EEI_InteractionType::EIT_HoldWithDecay; // 子选项为 HoldWithDecay
	Option.InteractionDuration = 3.0f;
	Data.InteractionOptions.Add(Option);
	Interactable->SetInteractableData(Data);

	// 远端 Interactor 发起带有 OptionTag 的 BeginInteract
	RemoteInteractor->Server_BeginInteractTarget(TargetActor, Interactable, OptionTag);
	TestEqual(TEXT("ActiveInteractionOptionTag set on Interactable"), Interactable->GetActiveInteractionOptionTag(), OptionTag);
	TestTrue(TEXT("ServerProgressTimerHandle is valid for child HoldWithDecay option"),
		FEI_InteractionTestHelper::ServerProgressTimerHandle(Interactable).IsValid());

	// 镜像推进上限应基于子选项 Duration = 3.0f，钳制在 3.0f * 0.99f = 2.97f
	Interactable->SetCurrentInteractionTime(2.95f, RemoteInteractor);
	Interactable->UpdateServerInteractionProgress();
	TestTrue(TEXT("CurrentInteractionTime clamped to 99% of sub-option duration (2.97f)"),
		FMath::IsNearlyEqual(Interactable->GetInteractionTime(), 2.97f, 0.01f));

	// 释放占用进入 Idle 阶段，由于子选项为 HoldWithDecay 且 CurrentInteractionTime > 0，定时器不应被清除
	Interactable->ReleaseReservation(RemoteInteractor);
	Interactable->SetCurrentPhase(EEI_InteractionPhase::Idle);
	TestTrue(TEXT("ServerProgressTimerHandle persists during decay for child option"),
		FEI_InteractionTestHelper::ServerProgressTimerHandle(Interactable).IsValid());

	// 执行衰减：3.0f * 1.0f * 0.05f = 0.15f，时间应减少
	Interactable->UpdateServerInteractionProgress();
	TestTrue(TEXT("CurrentInteractionTime decayed in server progress for sub-option"),
		Interactable->GetInteractionTime() < 2.97f);

	TestWorld->DestroyWorld(false);
	return true;
}

// 66. Server_InteractTarget 缺省 OptionTag 时自动回退至 ActiveHoldActionOptionTag 校验测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ServerInteractOptionTagFallbackTest,
	"ExampleInteraction.3A.ServerInteractOptionTagFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ServerInteractOptionTagFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };
	TestWorld->TimeSeconds = 100.0;

	APlayerController* RemotePC = TestWorld->SpawnActor<APlayerController>();
	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("RemotePC"), RemotePC) || !TestNotNull(TEXT("Pawn"), Pawn)) return false;
	RemotePC->Possess(Pawn); // Non-local controller -> bIsRemoteClient == true (TEST-P1-02)

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->bCheckLineOfSight = false;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	const FGameplayTag OptionTag = TAG_EI_Test_ActionPrimary.GetTag();
	const FGameplayTag ForgedTag = TAG_EI_Test_ActionForged.GetTag();
	if (!TestTrue(TEXT("Native tags valid"), OptionTag.IsValid() && ForgedTag.IsValid())) return false;

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press; // 主配置为短按
	Data.InteractionDuration = 0.f;

	FEI_InteractionOption Option;
	Option.OptionTag = OptionTag;
	Option.InteractionType = EEI_InteractionType::EIT_Hold; // 子选项为长按
	Option.InteractionDuration = 1.0f;
	Data.InteractionOptions.Add(Option);
	Interactable->SetInteractableData(Data);

	UEI_TestValidationReasonListener* ReasonListener = NewObject<UEI_TestValidationReasonListener>(TestWorld);
	UEI_TestInteractionListener* InteractListener = NewObject<UEI_TestInteractionListener>(TestWorld);
	Interactor->OnInteractionValidatedWithReason.AddDynamic(ReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);
	Interactable->OnInteractWithTrigger.AddDynamic(InteractListener, &UEI_TestInteractionListener::OnInteractWithTriggerCallback);

	// 1. 远端客户端发起 BeginInteract 并推进世界时间至长按完成，缺省 OptionTag 自动回退至 ActiveHoldActionOptionTag
	Interactor->Server_BeginInteractTarget(TargetActor, Interactable, OptionTag);
	TestEqual(TEXT("ActiveHoldActionOptionTag matches OptionTag"),
		FEI_InteractionTestHelper::ActiveHoldActionOptionTag(Interactor), OptionTag);

	TestWorld->TimeSeconds = 101.5;
	ReasonListener->bCalled = false;
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Hold, FGameplayTag());

	TestTrue(TEXT("Validation accepted via fallback option tag"), ReasonListener->bCalled && ReasonListener->bAccepted);
	TestEqual(TEXT("ServerHoldCount is 1"), InteractListener->ServerHoldCount, 1);
	TestEqual(TEXT("LastActionOptionTag matches OptionTag"), InteractListener->LastActionOptionTag, OptionTag);
	// 非 bRepeatWhileHeld 长按完成后，ServerHoldTarget 与 ServerHoldStartTime 清理归零 (防止无限制重放)
	TestNull(TEXT("ServerHoldTarget cleared after non-repeating hold completion"),
		FEI_InteractionTestHelper::ServerHoldTarget(Interactor).Get());
	TestEqual(TEXT("ServerHoldStartTime cleared after non-repeating hold completion"),
		FEI_InteractionTestHelper::ServerHoldStartTime(Interactor), 0.0);

	// 2. 反作弊验证 (CORE-P0-06)：伪造不存在的 ActionOptionTag 必须被严格拒绝
	ReasonListener->bCalled = false;
	ReasonListener->Reason.Reset();
	Interactor->Server_InteractTarget(TargetActor, Interactable, EEI_InteractionTriggerType::EITT_Press, ForgedTag);
	TestTrue(TEXT("Forged option tag validation called"), ReasonListener->bCalled);
	TestFalse(TEXT("Forged option tag rejected"), ReasonListener->bAccepted);
	TestEqual(TEXT("Forged option tag deny reason"), ReasonListener->Reason, FString(TEXT("Invalid Action Option Tag")));

	return true;
}

// 67. 动画擦除平滑在 TickComponent 中持续收敛至目标值并自动关闭 Tick 测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_ScrubbingComponentTickConvergenceTest,
	"ExampleInteraction.3A.ScrubbingComponentTickConvergence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_ScrubbingComponentTickConvergenceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	UAnimMontage* DummyMontage = NewObject<UAnimMontage>();
	FEI_InteractableData Data;
	Data.bEnableAnimationScrubbing = true;
	Data.InteractionDuration = 1.0f;
	Data.InteractableMontage = DummyMontage;
	Interactable->SetInteractableData(Data);

	// 1. 设置目标百分比 0.6f
	Interactable->UpdateAnimationScrubbing(0.6f, nullptr);
	TestTrue(TEXT("bHasPendingScrubTarget is true"), FEI_InteractionTestHelper::bHasPendingScrubTarget(Interactable));
	TestTrue(TEXT("Component tick is enabled while scrubbing has pending target"), Interactable->IsComponentTickEnabled());

	// 2. 模拟多次 Tick 推进，验证平滑插值持续收敛至 0.6f
	for (int32 Step = 0; Step < 20; ++Step)
	{
		Interactable->TickComponent(0.05f, LEVELTICK_All, nullptr);
	}

	TestTrue(TEXT("SmoothedScrubPercentage converged to 0.6f"),
		FMath::IsNearlyEqual(FEI_InteractionTestHelper::SmoothedScrubPercentage(Interactable), 0.6f, 0.005f));
	TestFalse(TEXT("bHasPendingScrubTarget is cleared upon convergence"),
		FEI_InteractionTestHelper::bHasPendingScrubTarget(Interactable));
	TestFalse(TEXT("Component tick is disabled after convergence (zero overhead)"),
		Interactable->IsComponentTickEnabled());

	TestWorld->DestroyWorld(false);
	return true;
}

// 68. 重复按键/Action输入绑定防重与单帧多次触发幂等性保护测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_DuplicateInputBindingPreventionTest,
	"ExampleInteraction.3A.DuplicateInputBindingPrevention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_DuplicateInputBindingPreventionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC valid"), PC) || !TestNotNull(TEXT("InteractorPawn valid"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);
	PC->Possess(InteractorPawn);

	UEnhancedInputComponent* EnhancedInput = NewObject<UEnhancedInputComponent>(InteractorPawn);
	InteractorPawn->InputComponent = Cast<UInputComponent>(EnhancedInput);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	// 1. 构建共享同一个 UInputAction 的 PrimaryKey 与 OptionKey
	UEI_InteractionKey* PrimaryKey = NewObject<UEI_InteractionKey>(TestWorld);
	UInputAction* SharedAction = NewObject<UInputAction>(TestWorld);
	PrimaryKey->InputAction = SharedAction;

	UEI_InteractionKey* OptionKey = NewObject<UEI_InteractionKey>(TestWorld);
	OptionKey->InputAction = SharedAction;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.InteractionDuration = 0.0f;
	Data.InteractionKey = PrimaryKey;

	FEI_InteractionOption SubOption;
	SubOption.InteractionKey = OptionKey;
	SubOption.InteractionType = EEI_InteractionType::EIT_Press;
	Data.InteractionOptions.Add(SubOption);
	Interactable->SetInteractableData(Data);
	Interactable->RegisterComponent();

	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = PrimaryKey;
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	// 2. 验证 TryBindInteractionInput 对同一 Action 的去重绑定
	Interactor->TryBindInteractionInput();
	TestTrue(TEXT("bInteractionInputBound is true after bind"),
		FEI_InteractionTestHelper::bInteractionInputBound(Interactor));
	TestTrue(TEXT("SharedAction is in BoundInputActions"),
		FEI_InteractionTestHelper::BoundInputActions(Interactor).Contains(SharedAction));
	TestEqual(TEXT("BoundInputActions contains exactly 1 unique action despite multiple keys sharing it"),
		FEI_InteractionTestHelper::BoundInputActions(Interactor).Num(), 1);

	// 再次调用 TryBindInteractionInput 验证幂等性
	Interactor->TryBindInteractionInput();
	TestEqual(TEXT("BoundInputActions remains 1 after redundant TryBindInteractionInput calls"),
		FEI_InteractionTestHelper::BoundInputActions(Interactor).Num(), 1);

	// 3. 注册交互监听器
	UEI_TestInteractionListener* Listener = NewObject<UEI_TestInteractionListener>(TestWorld);
	Interactable->OnInteract.AddDynamic(Listener, &UEI_TestInteractionListener::OnInteractCallback);
	Interactor->OnInteract.AddDynamic(Listener, &UEI_TestInteractionListener::OnPlayerInteractCallback);

	// 4. 模拟同帧/连续触发两次 Pressed 输入（模拟按键抖动或双重绑定）
	Interactor->InteractionInput(PrimaryKey, true);
	TestEqual(TEXT("ActiveKeys has exactly 1 entry on initial press"),
		FEI_InteractionTestHelper::ActiveKeys(Interactor).Num(), 1);
	TestEqual(TEXT("PlayerInteractCount incremented once"),
		Listener->PlayerInteractCount, 1);

	// 第二次未释放直接再次输入 Pressed
	Interactor->InteractionInput(PrimaryKey, true);
	TestEqual(TEXT("ActiveKeys remains 1 entry after duplicate press"),
		FEI_InteractionTestHelper::ActiveKeys(Interactor).Num(), 1);
	TestEqual(TEXT("PlayerInteractCount is NOT incremented again by duplicate press"),
		Listener->PlayerInteractCount, 1);
	TestEqual(TEXT("ServerCount on Interactable is exactly 1"),
		Listener->ServerCount, 1);

	// 5. 释放按键，验证状态完全重置
	Interactor->InteractionInput(PrimaryKey, false);
	TestTrue(TEXT("ActiveKeys is empty after release"),
		FEI_InteractionTestHelper::ActiveKeys(Interactor).IsEmpty());
	TestTrue(TEXT("TriggeredKeys is empty after release"),
		FEI_InteractionTestHelper::TriggeredKeys(Interactor).IsEmpty());

	TestWorld->DestroyWorld(false);
	return true;
}

// 69. EIT_TimedWindow 同帧/极速抖动双击保护测试 (<0.05s 阈值忽略二次按下，杜绝误判 TimedFail)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_TimedWindowSameFrameProtectionTest,
	"ExampleInteraction.3A.TimedWindowSameFrameProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_TimedWindowSameFrameProtectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;
	TestWorld->TimeSeconds = 100.0;

	APlayerController* PC = TestWorld->SpawnActor<APlayerController>();
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC valid"), PC) || !TestNotNull(TEXT("InteractorPawn valid"), InteractorPawn))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	PC->Possess(InteractorPawn);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);

	FEI_InteractableData TimedData;
	TimedData.InteractionType = EEI_InteractionType::EIT_TimedWindow;
	TimedData.InteractionDuration = 1.0f;
	TimedData.TimedWindowStart = 0.4f;
	TimedData.TimedWindowEnd = 0.8f;
	TimedData.TimedSweetSpotStart = 0.55f;
	TimedData.TimedSweetSpotEnd = 0.65f;
	TimedData.AbortPhaseDuration = 0.5f;
	Interactable->SetInteractableData(TimedData);
	Interactable->RegisterComponent();

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;

	UEI_TestInteractionListener* SuccessListener = NewObject<UEI_TestInteractionListener>(TestWorld);
	Interactable->OnInteract.AddDynamic(SuccessListener, &UEI_TestInteractionListener::OnInteractCallback);
	Interactable->OnInteractWithTrigger.AddDynamic(SuccessListener, &UEI_TestInteractionListener::OnInteractWithTriggerCallback);
	Interactor->OnInteract.AddDynamic(SuccessListener, &UEI_TestInteractionListener::OnPlayerInteractCallback);

	UEI_TestFailListener* FailListener = NewObject<UEI_TestFailListener>(TestWorld);
	Interactable->OnInteractionFailed.AddDynamic(FailListener, &UEI_TestFailListener::OnComponentFailed);
	Interactor->OnInteractionFailed.AddDynamic(FailListener, &UEI_TestFailListener::OnPlayerFailed);

	// 1. 初次按下：启动游标进度条
	Interactor->InteractionInput(Key, true);
	TestTrue(TEXT("ActiveHoldTarget is set to Interactable after first press"),
		FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get() == Interactable);
	TestEqual(TEXT("Interactable enters ActiveLoop phase on first press"),
		Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);
	TestTrue(TEXT("CurrentInteractionTime initialized to KINDA_SMALL_NUMBER"),
		Interactable->GetInteractionTime() > 0.0f && Interactable->GetInteractionTime() < 0.01f);

	// 2. 模拟同帧/极速抖动二次按键 (< 0.05s 阈值，如此时仅经过 0.0001s)
	// 在未达到 0.05s 时再次触发 InteractionInput(Key, true)
	Interactor->InteractionInput(Key, true);

	// 关键断言：同帧保护生效，二次按键被直接忽略，绝不会误触发 TimedFail！
	TestEqual(TEXT("PlayerFailCount remains 0 under rapid bounce < 0.05s"),
		FailListener->PlayerFailCount, 0);
	TestEqual(TEXT("ComponentFailCount remains 0 under rapid bounce < 0.05s"),
		FailListener->ComponentFailCount, 0);
	TestEqual(TEXT("Interactable remains in ActiveLoop phase (not Aborting or Idle)"),
		Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);
	TestTrue(TEXT("ActiveHoldTarget remains valid and unchanged"),
		FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get() == Interactable);
	TestTrue(TEXT("CurrentInteractionTime is preserved and still positive"),
		Interactable->GetInteractionTime() > 0.0f);

	// 3. 边界值测试：进度推进一步至 0.04f (< 0.05s)，再次按键应依然被忽略
	Interactable->SetCurrentInteractionTime(0.04f, Interactor);
	Interactor->InteractionInput(Key, true);
	TestEqual(TEXT("PlayerFailCount remains 0 at 0.04s (< 0.05s threshold)"),
		FailListener->PlayerFailCount, 0);
	TestEqual(TEXT("Interactable phase remains ActiveLoop at 0.04s"),
		Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);

	// 4. 游标正常前进跨过 0.05s 并到达甜点区间 (0.60f，属于 [0.55, 0.65])
	TestWorld->TimeSeconds = 100.6;
	Interactable->SetCurrentInteractionTime(0.60f, Interactor);
	Interactor->InteractionInput(Key, true);

	// 关键断言：达到正常判定区间后，二次按键成功触发甜点判定 (EITT_TimedSweetSpot)
	TestEqual(TEXT("PlayerFailCount remains 0 upon sweet spot hit"),
		FailListener->PlayerFailCount, 0);
	TestEqual(TEXT("SuccessListener received sweet spot trigger"),
		SuccessListener->LastTriggerType, EEI_InteractionTriggerType::EITT_TimedSweetSpot);
	TestEqual(TEXT("PlayerInteractCount incremented on sweet spot success"),
		SuccessListener->PlayerInteractCount, 1);
	TestNull(TEXT("ActiveHoldTarget cleared after completion"),
		FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get());

	TestWorld->DestroyWorld(false);
	return true;
}

// 70. EIT_PressAndHold 归一化进度死区、线性映射及非权威客户端同步进度测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_NormalizedProgressDeadzoneAndReplicationTest,
	"ExampleInteraction.3A.NormalizedProgressDeadzoneAndReplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_NormalizedProgressDeadzoneAndReplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	// =========================================================================
	// 1. 本地权威端：EIT_PressAndHold 死区 (Threshold=0.3s, Duration=2.0s)
	// =========================================================================
	FEI_InteractableData PressAndHoldData;
	PressAndHoldData.InteractionType = EEI_InteractionType::EIT_PressAndHold;
	PressAndHoldData.InteractionDuration = 2.0f;
	PressAndHoldData.PressInteractionThreshold = 0.3f;
	Interactable->SetInteractableData(PressAndHoldData);

	// 1.1 初始 0.0s：严格返回 0.f
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 0.0f;
	TestEqual(TEXT("Progress at 0.0s is 0.0f"), Interactable->GetNormalizedProgress(), 0.0f);

	// 1.2 死区内 0.15s (< 0.3s)：严格返回 0.f
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 0.15f;
	TestEqual(TEXT("Progress inside deadzone (0.15s) is 0.0f"), Interactable->GetNormalizedProgress(), 0.0f);

	// 1.3 死区边界 0.30s (== 0.3s)：<= Threshold 判定严格返回 0.f
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 0.30f;
	TestEqual(TEXT("Progress at exact deadzone threshold (0.30s) is 0.0f"), Interactable->GetNormalizedProgress(), 0.0f);

	// 1.4 跨过死区线性映射：(Time - 0.3) / (2.0 - 0.3) = (Time - 0.3) / 1.7
	// (0.725 - 0.3) / 1.7 = 0.425 / 1.7 = 0.25f (25%)
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 0.725f;
	TestTrue(TEXT("Progress at 0.725s is 0.25f"), FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 0.25f, 0.001f));

	// (1.150 - 0.3) / 1.7 = 0.850 / 1.7 = 0.50f (50%)
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 1.150f;
	TestTrue(TEXT("Progress at 1.150s is 0.50f"), FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 0.50f, 0.001f));

	// (1.830 - 0.3) / 1.7 = 1.530 / 1.7 = 0.90f (90%)
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 1.830f;
	TestTrue(TEXT("Progress at 1.830s is 0.90f"), FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 0.90f, 0.001f));

	// (2.000 - 0.3) / 1.7 = 1.700 / 1.7 = 1.00f (100%)
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 2.000f;
	TestTrue(TEXT("Progress at full duration (2.0s) is 1.00f"), FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 1.00f, 0.001f));

	// 1.5 极值越界截断：负值钳制为 0.f，超时钳制为 1.f
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = -0.5f;
	TestEqual(TEXT("Negative time clamps to 0.0f"), Interactable->GetNormalizedProgress(), 0.0f);

	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 3.5f;
	TestEqual(TEXT("Overshoot time clamps to 1.0f"), Interactable->GetNormalizedProgress(), 1.0f);

	// =========================================================================
	// 2. 其它交互类型对比测试
	// =========================================================================
	// 2.1 EIT_Press 类型永远返回 0.f
	FEI_InteractableData PressData;
	PressData.InteractionType = EEI_InteractionType::EIT_Press;
	PressData.InteractionDuration = 1.0f;
	Interactable->SetInteractableData(PressData);
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 0.5f;
	TestEqual(TEXT("Press type always returns 0.0f normalized progress"), Interactable->GetNormalizedProgress(), 0.0f);

	// 2.2 EIT_Hold 类型无死区线性映射 (2.0s / 4.0s = 0.5f)
	FEI_InteractableData HoldData;
	HoldData.InteractionType = EEI_InteractionType::EIT_Hold;
	HoldData.InteractionDuration = 4.0f;
	Interactable->SetInteractableData(HoldData);
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 2.0f;
	TestTrue(TEXT("Hold progress at 2.0s is 0.5f"), FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 0.50f, 0.001f));

	// 2.3 EIT_Hold 在小时间 (0.2s) 无死区截断
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 0.2f;
	TestTrue(TEXT("Hold progress at 0.2s is 0.05f"), FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 0.05f, 0.001f));

	// =========================================================================
	// 3. 非权威客户端：被他人占用时的网络同步进度回退 (ReplicatedInteractionPercentage)
	// =========================================================================
	TargetActor->SetRole(ROLE_SimulatedProxy);
	TestFalse(TEXT("TargetActor is non-authoritative on client"), TargetActor->HasAuthority());

	APawn* OccupantPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* OccupantInteractor = NewObject<UEI_InteractorComponent>(OccupantPawn);
	OccupantPawn->AddInstanceComponent(OccupantInteractor);
	OccupantInteractor->RegisterComponent();

	APawn* SpectatorPawn = TestWorld->SpawnActor<APawn>();
	UEI_InteractorComponent* SpectatorInteractor = NewObject<UEI_InteractorComponent>(SpectatorPawn);
	SpectatorPawn->AddInstanceComponent(SpectatorInteractor);
	SpectatorInteractor->RegisterComponent();

	// 设立占用
	Interactable->ReserveInteractable(OccupantInteractor);
	TestTrue(TEXT("Target is occupied by other for spectator"), Interactable->IsOccupiedByOther(SpectatorInteractor));

	// 客户端本地交互时间置 0
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 0.0f;

	// 3.1 同步进度为 0 时：返回 0.f
	Interactable->ReplicatedInteractionPercentage = 0;
	TestEqual(TEXT("Client normalized progress with replicated 0 is 0.0f"), Interactable->GetNormalizedProgress(), 0.0f);

	// 3.2 同步进度为 128 (约 50.2%)：返回 128 / 255.f
	Interactable->ReplicatedInteractionPercentage = 128;
	TestTrue(TEXT("Client normalized progress with replicated 128 is ~0.502f"),
		FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 128.f / 255.f, 0.001f));

	// 3.3 同步进度为 64 (约 25.1%)：返回 64 / 255.f
	Interactable->ReplicatedInteractionPercentage = 64;
	TestTrue(TEXT("Client normalized progress with replicated 64 is ~0.251f"),
		FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 64.f / 255.f, 0.001f));

	// 3.4 同步进度为 255 (100%)：返回 1.0f
	Interactable->ReplicatedInteractionPercentage = 255;
	TestTrue(TEXT("Client normalized progress with replicated 255 is 1.0f"),
		FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 1.0f, 0.001f));

	// 3.5 即使客户端本地 CurrentInteractionTime 发生变化，非权威客户端仍优先采用 ReplicatedInteractionPercentage
	FEI_InteractionTestHelper::CurrentInteractionTime(Interactable) = 0.15f;
	TestTrue(TEXT("Replicated progress takes precedence over local time on client"),
		FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 1.0f, 0.001f));

	TestWorld->DestroyWorld(false);
	return true;
}

// 71. 独占锁 (IsOccupiedByOther) 隔离与第三方操作进度防清零防篡改测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_3A_OccupancyLockProgressIsolationTest,
	"ExampleInteraction.3A.OccupancyLockProgressIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_3A_OccupancyLockProgressIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld creation"), TestWorld)) return false;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawn"), TargetActor))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();
	Interactable->SetAllowConcurrentInteractors(false);

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 4.0f;
	Interactable->SetInteractableData(Data);

	// 角色 A：当前持有人 (Active Occupant)
	APawn* PawnA = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PawnA spawn"), PawnA))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	UEI_InteractorComponent* InteractorA = NewObject<UEI_InteractorComponent>(PawnA);
	PawnA->AddInstanceComponent(InteractorA);
	InteractorA->RegisterComponent();

	// 角色 B：旁观者 / 第三方 (Bystander / Third Party)
	APawn* PawnB = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PawnB spawn"), PawnB))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}
	UEI_InteractorComponent* InteractorB = NewObject<UEI_InteractorComponent>(PawnB);
	PawnB->AddInstanceComponent(InteractorB);
	InteractorB->RegisterComponent();

	// =========================================================================
	// 1. 占用锁建立与状态校验
	// =========================================================================
	const bool bReserved = Interactable->ReserveInteractable(InteractorA);
	TestTrue(TEXT("Interactor A successfully reserves target"), bReserved);
	TestTrue(TEXT("Interactable is reserved"), Interactable->IsReserved());
	TestEqual(TEXT("OccupyingInteractor is Interactor A"), Interactable->GetOccupyingInteractor(), InteractorA);

	TestFalse(TEXT("Interactor A is not occupied by other"), Interactable->IsOccupiedByOther(InteractorA));
	TestTrue(TEXT("Interactor B is occupied by other"), Interactable->IsOccupiedByOther(InteractorB));
	TestTrue(TEXT("nullptr query is occupied by other"), Interactable->IsOccupiedByOther(nullptr));

	// =========================================================================
	// 2. 持有人 A 推进进度至 50% (2.0s / 4.0s)
	// =========================================================================
	const float RetA = Interactable->SetCurrentInteractionTime(2.0f, InteractorA);
	TestEqual(TEXT("SetCurrentInteractionTime for Interactor A returns 0.5f"), RetA, 0.5f);
	TestEqual(TEXT("CurrentInteractionTime is 2.0s"), Interactable->GetInteractionTime(), 2.0f);
	TestEqual(TEXT("Normalized progress is 0.5f"), Interactable->GetNormalizedProgress(), 0.5f);

	// =========================================================================
	// 3. 攻击向量 1：旁观者 B 尝试通过 SetCurrentInteractionTime(0.f, InteractorB) 恶意清零
	// =========================================================================
	const float RetBZero = Interactable->SetCurrentInteractionTime(0.0f, InteractorB);
	TestEqual(TEXT("SetCurrentInteractionTime(0.f, InteractorB) returns untouched CurrentInteractionTime (0.5f)"), RetBZero, 0.5f);
	TestEqual(TEXT("CurrentInteractionTime remains 2.0s after Interactor B zeroing attempt"), Interactable->GetInteractionTime(), 2.0f);
	TestEqual(TEXT("Normalized progress remains 0.5f after Interactor B zeroing attempt"), Interactable->GetNormalizedProgress(), 0.5f);

	// =========================================================================
	// 4. 攻击向量 2：匿名/空指针调用者尝试通过 SetCurrentInteractionTime(0.f, nullptr) 清零
	// =========================================================================
	const float RetNullZero = Interactable->SetCurrentInteractionTime(0.0f, nullptr);
	TestEqual(TEXT("SetCurrentInteractionTime(0.f, nullptr) returns untouched CurrentInteractionTime (0.5f)"), RetNullZero, 0.5f);
	TestEqual(TEXT("CurrentInteractionTime remains 2.0s after nullptr zeroing attempt"), Interactable->GetInteractionTime(), 2.0f);
	TestEqual(TEXT("Normalized progress remains 0.5f after nullptr zeroing attempt"), Interactable->GetNormalizedProgress(), 0.5f);

	// =========================================================================
	// 5. 攻击向量 3：旁观者 B 尝试注入伪造进度 (3.5s)
	// =========================================================================
	const float RetBHijack = Interactable->SetCurrentInteractionTime(3.5f, InteractorB);
	TestEqual(TEXT("SetCurrentInteractionTime(3.5f, InteractorB) rejected and returns 0.5f"), RetBHijack, 0.5f);
	TestEqual(TEXT("CurrentInteractionTime remains 2.0s after Interactor B injection attempt"), Interactable->GetInteractionTime(), 2.0f);

	// =========================================================================
	// 6. 攻击向量 4：旁观者 B 悬停/离开悬停 (UpdateHover 场景)
	// =========================================================================
	Interactable->UpdateHover(true, InteractorB);
	TestEqual(TEXT("CurrentInteractionTime intact after Interactor B hover"), Interactable->GetInteractionTime(), 2.0f);

	Interactable->UpdateHover(false, InteractorB);
	TestEqual(TEXT("CurrentInteractionTime intact after Interactor B unhover"), Interactable->GetInteractionTime(), 2.0f);

	// =========================================================================
	// 7. 攻击向量 5：旁观者 B 尝试发起交互查询与阶段切入
	// =========================================================================
	const FEI_InteractionQueryResult QueryB = Interactable->QueryCanInteract(InteractorB);
	TestFalse(TEXT("QueryCanInteract denies Interactor B while occupied"), QueryB.bCanInteract);
	TestTrue(TEXT("Deny reason text indicates Target Occupied"), QueryB.DenyReasonText.ToString().Contains(TEXT("Occupied")));

	Interactable->BeginInteractionPhase(InteractorB);
	TestEqual(TEXT("CurrentInteractionTime intact after Interactor B BeginInteractionPhase"), Interactable->GetInteractionTime(), 2.0f);
	TestEqual(TEXT("Occupant remains Interactor A"), Interactable->GetOccupyingInteractor(), InteractorA);

	// =========================================================================
	// 8. 极限边界：持有人推进至 99% (3.96s / 4.0s) 并抵御清零 (复现 F1 假人持续占用场景)
	// =========================================================================
	Interactable->SetCurrentInteractionTime(3.96f, InteractorA);
	TestEqual(TEXT("CurrentInteractionTime is 3.96s"), Interactable->GetInteractionTime(), 3.96f);
	TestTrue(TEXT("Normalized progress is nearly 0.99f"), FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 0.99f, 0.01f));

	Interactable->SetCurrentInteractionTime(0.0f, InteractorB);
	TestEqual(TEXT("99% progress intact after Interactor B zeroing attempt"), Interactable->GetInteractionTime(), 3.96f);

	Interactable->SetCurrentInteractionTime(0.0f, nullptr);
	TestEqual(TEXT("99% progress intact after nullptr zeroing attempt"), Interactable->GetInteractionTime(), 3.96f);

	// =========================================================================
	// 9. 释放锁与交接：持有人主动释放后，旁观者 B 成功接管
	// =========================================================================
	Interactable->ReleaseReservation(InteractorA);
	TestFalse(TEXT("Interactable is no longer reserved after release"), Interactable->IsReserved());
	TestNull(TEXT("Occupant is null after release"), Interactable->GetOccupyingInteractor());
	TestFalse(TEXT("Interactor B is no longer occupied by other"), Interactable->IsOccupiedByOther(InteractorB));

	// 旁观者 B 成功接管
	const bool bReservedB = Interactable->ReserveInteractable(InteractorB);
	TestTrue(TEXT("Interactor B successfully reserves interactable"), bReservedB);
	TestEqual(TEXT("Occupant is now Interactor B"), Interactable->GetOccupyingInteractor(), InteractorB);

	// 此时 Interactor A 变为第三方
	TestTrue(TEXT("Interactor A is now occupied by other"), Interactable->IsOccupiedByOther(InteractorA));

	Interactable->SetCurrentInteractionTime(1.0f, InteractorB);
	TestEqual(TEXT("Interactor B can now set interaction time to 1.0s"), Interactable->GetInteractionTime(), 1.0f);

	Interactable->SetCurrentInteractionTime(0.0f, InteractorA);
	TestEqual(TEXT("Interactor A cannot zero Interactor B's progress"), Interactable->GetInteractionTime(), 1.0f);

	Interactable->ReleaseReservation(InteractorB);
	TestWorld->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS


