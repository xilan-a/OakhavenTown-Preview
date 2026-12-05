// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module - Portable Console UI Automation Tests]

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Framework/Application/SlateApplication.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Framework/CGAS_ShowcasePlayerController.h"
#include "Framework/CGAS_ShowcaseCharacter.h"
#include "Actors/CGAS_ShowcaseLevelArchitect.h"
#include "UI/SCGAS_ShowcaseConsoleUI.h"
#include "Actors/CGAS_ShowcaseSignboard.h"
#include "Actors/CGAS_ShowcaseZoneRigs.h"
#include "Actors/CGAS_ShowcaseConsole.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_ShowcaseConsoleUITest,
	"CoreGAS.Showcase.ConsoleUI",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ShowcaseConsoleUITest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	TestTrue(TEXT("WorldScope should be valid"), WorldScope.IsValid());
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World pointer must be valid"), World)) return false;

	// 1. 生成受试 PC 与角色
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACGAS_ShowcasePlayerController* PC = World->SpawnActor<ACGAS_ShowcasePlayerController>(
		ACGAS_ShowcasePlayerController::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	if (!TestNotNull(TEXT("ShowcasePlayerController should be spawned"), PC)) return false;

	ACGAS_ShowcaseCharacter* Char = World->SpawnActor<ACGAS_ShowcaseCharacter>(
		ACGAS_ShowcaseCharacter::StaticClass(),
		FVector(0.f, 0.f, 100.f),
		FRotator::ZeroRotator,
		SpawnParams);
	if (!TestNotNull(TEXT("ShowcaseCharacter should be spawned"), Char)) return false;

	PC->Possess(Char);
	TestEqual(TEXT("PC should possess Character"), PC->GetPawn().Get(), Cast<APawn>(Char));

	// 2. 构造便携式 Slate 控制台 UI
	TSharedRef<SCGAS_ShowcaseConsoleUI> ConsoleUI = SNew(SCGAS_ShowcaseConsoleUI).PlayerController(PC);
	PC->SetShowcaseConsoleUIForTesting(ConsoleUI);
	TestEqual(TEXT("Initial active zone should be 0"), ConsoleUI->GetActiveZoneIndex(), 0);
	TestFalse(TEXT("Space peek should initially be inactive"), ConsoleUI->IsSpacePeekActive());

	// 3. 测试展区选择与索引更新 (Zone 0 ~ 8) 及 3步上手指南文案真实有效性
	for (int32 Z = 0; Z <= 8; ++Z)
	{
		ConsoleUI->SelectZone(Z);
		TestEqual(TEXT("ActiveZoneIndex should update"), ConsoleUI->GetActiveZoneIndex(), Z);

		FString WhoStr, ActionStr, ObserveStr;
		SCGAS_ShowcaseConsoleUI::GetZoneGuideInfo(Z, WhoStr, ActionStr, ObserveStr);
		TestFalse(FString::Printf(TEXT("Zone %d WhoStr should not be empty"), Z), WhoStr.IsEmpty());
		TestFalse(FString::Printf(TEXT("Zone %d ActionStr should not be empty"), Z), ActionStr.IsEmpty());
		TestFalse(FString::Printf(TEXT("Zone %d ObserveStr should not be empty"), Z), ObserveStr.IsEmpty());

		// 严禁虚构幻觉文案回退 (禁止出现非当前关卡实际存在的火球术/全域燃烧/Slot0/等级+1等)
		TestFalse(FString::Printf(TEXT("Zone %d Guide must not contain hallucinated 火球术"), Z), ActionStr.Contains(TEXT("火球术")));
		TestFalse(FString::Printf(TEXT("Zone %d Guide must not contain hallucinated 全域燃烧"), Z), ActionStr.Contains(TEXT("全域燃烧")));
		TestFalse(FString::Printf(TEXT("Zone %d Guide must not contain hallucinated Slot0"), Z), ActionStr.Contains(TEXT("Slot0")));
		TestFalse(FString::Printf(TEXT("Zone %d Guide must not contain hallucinated 等级+1"), Z), ActionStr.Contains(TEXT("等级+1")));
	}

	// 4. 测试预览事件穿透 (Input Tunneling)
	// 4a. 空格临时透视
	FGeometry EmptyGeom;
	FKeyEvent SpaceDown(EKeys::SpaceBar, FModifierKeysState(), 0, false, 0, 0);
	FReply ReplySpaceDown = ConsoleUI->OnPreviewKeyDown(EmptyGeom, SpaceDown);
	TestTrue(TEXT("OnPreviewKeyDown Space should be handled"), ReplySpaceDown.IsEventHandled());
	TestTrue(TEXT("Space peek should be active on space down"), ConsoleUI->IsSpacePeekActive());

	FKeyEvent SpaceUp(EKeys::SpaceBar, FModifierKeysState(), 0, false, 0, 0);
	FReply ReplySpaceUp = ConsoleUI->OnKeyUp(EmptyGeom, SpaceUp);
	TestTrue(TEXT("OnKeyUp Space should be handled"), ReplySpaceUp.IsEventHandled());
	TestFalse(TEXT("Space peek should be inactive on space up"), ConsoleUI->IsSpacePeekActive());

	// 4b. 焦点丢失自动重置透视
	ConsoleUI->OnPreviewKeyDown(EmptyGeom, SpaceDown);
	TestTrue(TEXT("Space peek should be active before focus lost"), ConsoleUI->IsSpacePeekActive());
	FFocusEvent FocusLostEvent(EFocusCause::WindowActivate, 0);
	ConsoleUI->OnFocusLost(FocusLostEvent);
	TestFalse(TEXT("Space peek should be reset on focus lost"), ConsoleUI->IsSpacePeekActive());

	// 4c. Tab / Esc 预览关闭控制台
	PC->ShowConsoleUI();
	TestTrue(TEXT("Console UI should be marked open"), PC->IsConsoleUIOpen());

	FKeyEvent TabDown(EKeys::Tab, FModifierKeysState(), 0, false, 0, 0);
	FReply ReplyTabDown = ConsoleUI->OnPreviewKeyDown(EmptyGeom, TabDown);
	TestTrue(TEXT("OnPreviewKeyDown Tab should be handled"), ReplyTabDown.IsEventHandled());
	TestFalse(TEXT("Console UI should be closed by Tab"), PC->IsConsoleUIOpen());

	PC->ShowConsoleUI();
	FKeyEvent EscDown(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
	FReply ReplyEscDown = ConsoleUI->OnPreviewKeyDown(EmptyGeom, EscDown);
	TestTrue(TEXT("OnPreviewKeyDown Esc should be handled"), ReplyEscDown.IsEventHandled());
	TestFalse(TEXT("Console UI should be closed by Esc"), PC->IsConsoleUIOpen());

	// 5. 机位书签跳转验证
	PC->TeleportCameraToView(1, 0);
	TestTrue(TEXT("Pawn should be located near Zone 1"), FVector::Dist(PC->GetPawn()->GetActorLocation(), FVector(1950.f, 2800.f, 120.f)) < 50.f);

	PC->TeleportCameraToView(1, 1);
	TestTrue(TEXT("Pawn should be elevated in overview"), PC->GetPawn()->GetActorLocation().Z > 300.f);

	PC->TeleportCameraToView(1, 2);
	TestTrue(TEXT("Pawn should return to central hub with Preset 2"), FVector::Dist(PC->GetPawn()->GetActorLocation(), FVector(150.f, 0.f, 100.f)) < 50.f);

	// 6. 操作反馈与遥测卡片接口验证
	ConsoleUI->SetActionFeedback(TEXT("Test Feedback 123"));
	TestTrue(TEXT("Feedback string should be recorded"), ConsoleUI->GetCurrentActionLog().Contains(TEXT("Test Feedback 123")));

	FText Telemetry = ConsoleUI->GetActiveZoneLiveTelemetryText();
	TestFalse(TEXT("Telemetry should not be empty"), Telemetry.IsEmpty());

	// 7. 测试 3D 控制台物理按钮射线检测与命中判定
	ACGAS_ShowcaseConsole* TestConsole = World->SpawnActor<ACGAS_ShowcaseConsole>(
		ACGAS_ShowcaseConsole::StaticClass(),
		FVector(500.f, 500.f, 20.f),
		FRotator(0.f, 180.f, 0.f),
		SpawnParams);
	if (TestNotNull(TEXT("TestConsole should spawn"), TestConsole))
	{
		bool bBtn0Pressed = false;
		bool bBtn1Pressed = false;
		TArray<FCGAS_ConsoleButtonDef> TestBtns;
		{
			FCGAS_ConsoleButtonDef Btn0;
			Btn0.ButtonLabel = FText::FromString(TEXT("TestBtn0"));
			Btn0.ButtonColor = FLinearColor::Green;
			Btn0.OnPressed = [&bBtn0Pressed]() { bBtn0Pressed = true; };
			TestBtns.Add(Btn0);

			FCGAS_ConsoleButtonDef Btn1;
			Btn1.ButtonLabel = FText::FromString(TEXT("TestBtn1"));
			Btn1.ButtonColor = FLinearColor::Blue;
			Btn1.OnPressed = [&bBtn1Pressed]() { bBtn1Pressed = true; };
			TestBtns.Add(Btn1);
		}
		TestConsole->ConfigureButtons(FText::FromString(TEXT("TestTitle")), FText::FromString(TEXT("TestSub")), TestBtns);
		TestEqual(TEXT("Console should have 2 buttons"), TestConsole->GetButtonCount(), 2);

		TestConsole->TriggerButtonByIndex(0);
		TestTrue(TEXT("Btn0 should be triggered by index"), bBtn0Pressed);
		TestConsole->TriggerButtonByIndex(1);
		TestTrue(TEXT("Btn1 should be triggered by index"), bBtn1Pressed);

		FHitResult HitDesk;
		HitDesk.HitObjectHandle = FActorInstanceHandle(TestConsole);
		HitDesk.Component = TestConsole->FindComponentByClass<UPrimitiveComponent>();
		HitDesk.ImpactPoint = FVector(500.f, 500.f, 40.f);
		FText TriggeredLabel;
		TestTrue(TEXT("TriggerButtonByHit should succeed"), TestConsole->TriggerButtonByHit(HitDesk, TriggeredLabel));
		TestFalse(TEXT("TriggeredLabel should not be empty"), TriggeredLabel.IsEmpty());
	}

	// 8. 测试 Teleporter 触碰时联动更新 PC 的 CurrentZoneIndex 与控制台状态
	ACGAS_ShowcaseTeleporter* TestTP = World->SpawnActor<ACGAS_ShowcaseTeleporter>(
		ACGAS_ShowcaseTeleporter::StaticClass(),
		FVector(1000.f, 1000.f, 0.f),
		FRotator::ZeroRotator,
		SpawnParams);
	if (TestNotNull(TEXT("TestTP should spawn"), TestTP))
	{
		TestTP->TargetZone = ECGAS_ShowcaseZone::Zone2_CombatPipeline;
		TestTP->DestinationLocation = FVector(-650.f, 4400.f, 120.f);
		TestTP->TeleportActor(Char);
		TestEqual(TEXT("PC CurrentZoneIndex should update to Zone 2"), PC->GetCurrentZoneIndex(), 2);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_Showcase3DTextPIETest,
	"CoreGAS.Showcase.3DTextPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_Showcase3DTextPIETest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	TestTrue(TEXT("WorldScope should be valid"), WorldScope.IsValid());
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World pointer must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. 测试 Signboard 在实机世界中的 3D 字体生成与可见性
	ACGAS_ShowcaseSignboard* Signboard = World->SpawnActor<ACGAS_ShowcaseSignboard>(
		ACGAS_ShowcaseSignboard::StaticClass(),
		FVector(0.f, 0.f, 0.f),
		FRotator::ZeroRotator,
		SpawnParams);
	if (!TestNotNull(TEXT("Signboard should spawn"), Signboard)) return false;

	Signboard->ConfigureSign(
		FText::FromString(TEXT("测试大标题")),
		FText::FromString(TEXT("测试副标题")),
		FText::FromString(TEXT("测试详细说明段落")),
		FText::FromString(TEXT("测试底部指引")),
		FLinearColor(0.0f, 1.0f, 1.0f));

	const bool bHasSlateApp = FSlateApplication::IsInitialized();

	TArray<UWidgetComponent*> SignWidgets;
	Signboard->GetComponents<UWidgetComponent>(SignWidgets);
	if (bHasSlateApp)
	{
		TestTrue(TEXT("Signboard should have 3D text widget components"), SignWidgets.Num() >= 4);
		for (UWidgetComponent* WidgetComp : SignWidgets)
		{
			TestTrue(TEXT("WidgetComponent must be registered"), WidgetComp->IsRegistered());
			TestTrue(TEXT("WidgetComponent must be visible"), WidgetComp->IsVisible());
			TestFalse(TEXT("WidgetComponent must not be hidden in game"), WidgetComp->bHiddenInGame);
			TestTrue(TEXT("WidgetComponent must have valid SlateWidget"), WidgetComp->GetSlateWidget().IsValid());
		}
	}
	else
	{
		// [P2-41 Fix] 无头 -NullRHI 环境未初始化 SlateApplication 时验证底层 UTextRenderComponent 文本已正确写入
		TArray<UTextRenderComponent*> SignTexts;
		Signboard->GetComponents<UTextRenderComponent>(SignTexts);
		TestTrue(TEXT("Signboard should have 4 TextRenderComponents in headless mode"), SignTexts.Num() >= 4);
	}

	// 2. 测试 TelemetryWall 在实机世界中的 3D 字体与内容刷新
	ACGAS_ShowcaseTelemetryWall* Wall = World->SpawnActor<ACGAS_ShowcaseTelemetryWall>(
		ACGAS_ShowcaseTelemetryWall::StaticClass(),
		FVector(100.f, 0.f, 0.f),
		FRotator::ZeroRotator,
		SpawnParams);
	if (!TestNotNull(TEXT("TelemetryWall should spawn"), Wall)) return false;

	Wall->SetWallTitle(FText::FromString(TEXT("测试遥测标题")));
	Wall->SetWallContent(TEXT("测试遥测内容"), FLinearColor::White);

	if (bHasSlateApp)
	{
		TArray<UWidgetComponent*> WallWidgets;
		Wall->GetComponents<UWidgetComponent>(WallWidgets);
		TestTrue(TEXT("TelemetryWall should have 3D text widget components"), WallWidgets.Num() >= 2);
		for (UWidgetComponent* WidgetComp : WallWidgets)
		{
			TestTrue(TEXT("Wall widget must be registered"), WidgetComp->IsRegistered());
			TestTrue(TEXT("Wall widget must be visible"), WidgetComp->IsVisible());
			TestFalse(TEXT("Wall widget must not be hidden in game"), WidgetComp->bHiddenInGame);
			TestTrue(TEXT("Wall widget must have valid SlateWidget"), WidgetComp->GetSlateWidget().IsValid());
		}
	}

	// 3. 测试 Teleporter 门头 3D 文本与 SetGateLabel 动态刷新 [P2-35]
	ACGAS_ShowcaseTeleporter* Teleporter = World->SpawnActor<ACGAS_ShowcaseTeleporter>(
		ACGAS_ShowcaseTeleporter::StaticClass(),
		FVector(200.f, 0.f, 0.f),
		FRotator::ZeroRotator,
		SpawnParams);
	if (!TestNotNull(TEXT("Teleporter should spawn"), Teleporter)) return false;

	Teleporter->SetGateLabel(FText::FromString(TEXT("Zone 1: 测试传送门")));
	if (UTextRenderComponent* GateText = Teleporter->FindComponentByClass<UTextRenderComponent>())
	{
		TestEqual(TEXT("Teleporter SetGateLabel updates LabelTextComp text"), GateText->Text.ToString(), FString(TEXT("Zone 1: 测试传送门")));
	}

	if (bHasSlateApp)
	{
		TArray<UWidgetComponent*> TeleporterWidgets;
		Teleporter->GetComponents<UWidgetComponent>(TeleporterWidgets);
		TestTrue(TEXT("Teleporter should have 3D text widget component"), TeleporterWidgets.Num() >= 1);
		for (UWidgetComponent* WidgetComp : TeleporterWidgets)
		{
			TestTrue(TEXT("Teleporter widget must be registered"), WidgetComp->IsRegistered());
			TestTrue(TEXT("Teleporter widget must be visible"), WidgetComp->IsVisible());
			TestFalse(TEXT("Teleporter widget must not be hidden in game"), WidgetComp->bHiddenInGame);
			TestTrue(TEXT("Teleporter widget must have valid SlateWidget"), WidgetComp->GetSlateWidget().IsValid());
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
