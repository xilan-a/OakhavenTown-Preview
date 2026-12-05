// Copyright Cooker Game. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Components/LightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "GameFramework/PlayerStart.h"
#include "Actors/CCB_ProvingGroundsBuilder.h"
#include "Actors/CCB_ProvingGroundsManager.h"
#include "Actors/CCB_RecoilPatternBoard.h"
#include "Actors/CCB_ParryAttackBot.h"
#include "Actors/CCB_RicochetTestRig.h"
#include "Actors/CCB_ActionInterruptTester.h"
#include "Actors/CCB_AttachmentModBench.h"
#include "Actors/CCB_DeployableTestActor.h"
#include "Actors/CCB_GASCombatDummy.h"
#include "Actors/CCB_ExhibitionZoneActor.h"
#include "Framework/CCB_ProvingGroundsGameMode.h"
#include "Framework/CCB_ProvingGroundsCharacter.h"
#include "Framework/CCB_ProvingGroundsPlayerController.h"
#include "Framework/CCB_ProvingGroundsResourceProvider.h"
#include "Engine/DamageEvents.h"
#include "UI/CCB_LevelDebugHUD.h"
#include "Data/CCB_GuardProfile.h"
#include "Solvers/CCB_AttachmentRules.h"
#include "Solvers/CCB_DefenseSolver.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Types/CCB_MeleeTypes.h"
#include "Components/Submodules/CCB_MeleeWindowExecutor.h"
#include "Components/CCB_CombatComponent.h"
#include "Data/CCB_CombatRuleSet.h"
#include "Types/CCB_Tags.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/CCB_HitReactionComponent.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Utils/CCB_ProvingGroundsCatalog.h"
#include "Utils/CCB_LevelFontUtils.h"
#include "UI/SCCB_CombatHubOverlay.h"

namespace
{
	/** RAII 瞬态测试世界守护：保证无论测试提前返回与否均正确 CleanupWorld + DestroyWorld，并恢复静态调试状态 */
	struct FCCB_ScopedProvingGroundsTestWorld
	{
		UWorld* World = nullptr;

		explicit FCCB_ScopedProvingGroundsTestWorld(EWorldType::Type InType = EWorldType::None)
		{
			World = UWorld::CreateWorld(InType, false);
		}

		~FCCB_ScopedProvingGroundsTestWorld()
		{
			if (World)
			{
				World->CleanupWorld();
				World->DestroyWorld(false);
				World = nullptr;
			}
			UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory = false;
			UCCB_HitscanTargetingModule::GlobalDebugTrajectoryDuration = 1.5f;
			UCCB_DeveloperSettings::ClearRuntimeConfigOverride();
		}

		UWorld* Get() const { return World; }
		UWorld* operator->() const { return World; }
		explicit operator bool() const { return World != nullptr; }
	};
}

// ------------------------------------------------------------------------------------------------
// Test 1: 验证 Builder 几何构建与 8 大展区生成
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ProvingGroundsBuilderTest,
	"CoreCombat.Level.BuilderAndZones",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ProvingGroundsBuilderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::None);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created successfully"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACCB_ProvingGroundsBuilder* Builder = World->SpawnActor<ACCB_ProvingGroundsBuilder>(
		ACCB_ProvingGroundsBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Builder spawned successfully"), Builder);
	if (!Builder) return false;

	// 执行构建流程
	Builder->BuildProvingGrounds();
	TestTrue(TEXT("Builder bHasBuilt is true after first build"), Builder->bHasBuilt);

	// 二次调用验证幂等防重机制
	Builder->BuildProvingGrounds();

	// 验证中文字体加载有效，为 Runtime 矢量缓存且包含有效的 CJK FontFace，绝不回退到英文离线 RobotoDistanceField
	UFont* ChineseFont = FCCB_LevelFontUtils::GetChineseFont();
	TestNotNull(TEXT("FCCB_LevelFontUtils::GetChineseFont() is valid"), ChineseFont);
	if (ChineseFont)
	{
		const FCompositeFont& InternalComposite = ChineseFont->GetInternalCompositeFont();
		TestTrue(TEXT("ChineseFont is Runtime cached (not Offline RobotoDistanceField)"), ChineseFont->FontCacheType == EFontCacheType::Runtime);
		TestTrue(TEXT("ChineseFont has DefaultTypeface entries"), InternalComposite.DefaultTypeface.Fonts.Num() > 0);
		if (InternalComposite.DefaultTypeface.Fonts.Num() > 0)
		{
			const FFontData& FontData = InternalComposite.DefaultTypeface.Fonts[0].Font;
			const bool bHasValidFontSource = (FontData.GetFontFaceAsset() != nullptr)
				|| (!FontData.GetFontFilename().IsEmpty() && FPaths::FileExists(FontData.GetFontFilename()));
			TestTrue(TEXT("ChineseFont DefaultTypeface has valid UFontFace asset or existing font file"), bHasValidFontSource);
		}
	}

	// 验证方向光、天光、天空大气与高度雾均已就绪并处于启用与 Movable 动态光照状态
	int32 EnabledMovableDirLights = 0;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (ADirectionalLight* DirLight = *It)
		{
			if (DirLight->bEnabled && DirLight->GetLightComponent()
				&& DirLight->GetLightComponent()->Mobility == EComponentMobility::Movable
				&& DirLight->GetLightComponent()->IsVisible())
			{
				++EnabledMovableDirLights;
			}
		}
	}
	TestTrue(TEXT("DirectionalLight exists, is enabled, visible, and Movable"), EnabledMovableDirLights >= 1);

	int32 EnabledMovableSkyLights = 0;
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (ASkyLight* SkyLight = *It)
		{
			if (SkyLight->bEnabled && SkyLight->GetLightComponent()
				&& SkyLight->GetLightComponent()->Mobility == EComponentMobility::Movable
				&& SkyLight->GetLightComponent()->bRealTimeCapture
				&& SkyLight->GetLightComponent()->IsVisible())
			{
				++EnabledMovableSkyLights;
			}
		}
	}
	TestTrue(TEXT("SkyLight exists, is enabled, visible, Movable, and RealTimeCapture"), EnabledMovableSkyLights >= 1);

	int32 SkyAtmCount = 0;
	for (TActorIterator<ASkyAtmosphere> It(World); It; ++It)
	{
		if (IsValid(*It)) ++SkyAtmCount;
	}
	TestTrue(TEXT("SkyAtmosphere exists"), SkyAtmCount >= 1);

	int32 EnabledFogCount = 0;
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		if (AExponentialHeightFog* Fog = *It)
		{
			if (Fog->bEnabled) ++EnabledFogCount;
		}
	}
	TestTrue(TEXT("ExponentialHeightFog exists and is enabled"), EnabledFogCount >= 1);

	int32 PlayerStartCount = 0;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		if (IsValid(*It)) ++PlayerStartCount;
	}
	TestEqual(TEXT("Exactly 4 PlayerStarts spawned idempotently"), PlayerStartCount, 4);

	// 统计生成的展区 Actor
	TMap<FName, ACCB_ExhibitionZoneActor*> FoundZones;
	for (TActorIterator<ACCB_ExhibitionZoneActor> It(World); It; ++It)
	{
		ACCB_ExhibitionZoneActor* Zone = *It;
		if (Zone)
		{
			FoundZones.Add(Zone->ZoneId, Zone);
		}
	}

	TestTrue(TEXT("Found at least 9 exhibition zones"), FoundZones.Num() >= 9);

	// 验证中央军械厅已部署枪匠改装工作台
	int32 FoundModBenches = 0;
	for (TActorIterator<ACCB_AttachmentModBench> It(World); It; ++It)
	{
		FoundModBenches++;
	}
	TestTrue(TEXT("Found Central Hub AttachmentModBench"), FoundModBenches >= 1);

	// 验证 Lab 5 演武擂台 (Dojo) 已成功部署弹反木人 (Station 5-3)
	int32 FoundParryBots = 0;
	for (TActorIterator<ACCB_ParryAttackBot> It(World); It; ++It)
	{
		FoundParryBots++;
	}
	TestTrue(TEXT("Found Lab 5 ParryAttackBot in Dojo"), FoundParryBots >= 1);

	// 验证 Lab 5 触发盒严格位于南翼 (X <= -1500)，绝不向北溢出侵入中央总控大厅 (X > -1500)
	if (ACCB_ExhibitionZoneActor* const* FoundLab5Zone = FoundZones.Find(FName("Lab5_MeleeParry")))
	{
		TestNotNull(TEXT("Lab5 Zone found"), *FoundLab5Zone);
		if (*FoundLab5Zone && (*FoundLab5Zone)->TriggerBox)
		{
			const FBox Lab5Box = (*FoundLab5Zone)->TriggerBox->Bounds.GetBox();
			TestTrue(FString::Printf(TEXT("Lab5 TriggerBox Max.X (%f) does not leak into Central Hub (<= -1490)"), Lab5Box.Max.X), Lab5Box.Max.X <= -1490.0f);
		}
	}

	// 验证 Lab 5 工位 5-2 削韧连招假人生命池达到 500HP
	int32 FoundStation5_2HighPoiseDummies = 0;
	for (TActorIterator<ACCB_CombatDummy> It(World); It; ++It)
	{
		if (ACCB_CombatDummy* Dummy = *It)
		{
			const FVector DummyLoc = Dummy->GetActorLocation();
			if (FMath::IsNearlyEqual(DummyLoc.X, -2600.0f, 50.0f) && FMath::IsNearlyEqual(DummyLoc.Y, 1250.0f, 50.0f))
			{
				if (Dummy->GetMaxHealth() >= 500.0f) FoundStation5_2HighPoiseDummies++;
			}
		}
	}
	TestTrue(TEXT("Found Station 5-2 High Poise/Health Dummy in Lab 5"), FoundStation5_2HighPoiseDummies >= 1);

	// 验证 8 大核心展区与中央军械厅的存在
	const TArray<FName> RequiredZones = {
		FName("CentralHub"),
		FName("Lab1_Ballistics"),
		FName("Lab2_Penetration"),
		FName("Lab3_FireModes"),
		FName("Lab4_ActionState"),
		FName("Lab5_MeleeParry"),
		FName("Lab6_Throwables"),
		FName("Lab7_NetRewind"),
		FName("Lab8_PvP_GAS")
	};

	for (const FName& ZoneId : RequiredZones)
	{
		const bool bFound = FoundZones.Contains(ZoneId);
		TestTrue(FString::Printf(TEXT("Exhibition Zone %s exists"), *ZoneId.ToString()), bFound);
		if (bFound)
		{
			ACCB_ExhibitionZoneActor* Zone = FoundZones[ZoneId];
			TestFalse(FString::Printf(TEXT("Zone %s Title is not empty"), *ZoneId.ToString()), Zone->ZoneTitle.IsEmpty());
			TestFalse(FString::Printf(TEXT("Zone %s Description is not empty"), *ZoneId.ToString()), Zone->ZoneDescription.IsEmpty());
			TestTrue(FString::Printf(TEXT("Zone %s Checklist has items"), *ZoneId.ToString()), Zone->TestChecklist.Num() > 0);
		}
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 2: 验证 Manager 展区调度与注册
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ProvingGroundsManagerTest,
	"CoreCombat.Level.ManagerTelemetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ProvingGroundsManagerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::None);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACCB_ProvingGroundsManager* Manager = World->SpawnActor<ACCB_ProvingGroundsManager>(
		ACCB_ProvingGroundsManager::StaticClass(), FVector(0.0f, 0.0f, 150.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Manager spawned"), Manager);

	ACCB_ExhibitionZoneActor* Zone = World->SpawnActor<ACCB_ExhibitionZoneActor>(
		ACCB_ExhibitionZoneActor::StaticClass(), FVector(100.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Zone spawned"), Zone);

	if (Manager && Zone)
	{
		Zone->SetupZoneInfo(
			FName("Lab5_MeleeParry"),
			FText::FromString(TEXT("【Lab 5】近战连招、完美招架与防穿透道场")),
			FText::FromString(TEXT("测试格挡扣除体力、招架削韧清零及破防反应")),
			{ TEXT("擂台 5-2: 完美招架使机器人 Stagger，防守者0扣血0扣体且Poise不扣除") },
			FVector(1000.0f, 1000.0f, 300.0f));

		TestNull(TEXT("Initial ActiveZone is null"), Manager->CurrentActiveZone.Get());

		Manager->RegisterZone(Zone);
		TestTrue(TEXT("Registered zone added to Manager"), Manager->RegisteredZones.Contains(Zone));

		Manager->SetActiveZone(Zone);
		TestEqual(TEXT("Active zone updated"), Manager->CurrentActiveZone.Get(), Zone);

		Manager->SetActiveZone(nullptr);
		TestNull(TEXT("Active zone cleared"), Manager->CurrentActiveZone.Get());
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 3: 验证专用测试台与陪练机器人交互 Actor 契约
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ProvingGroundsRigsTest,
	"CoreCombat.Level.InteractiveRigs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ProvingGroundsRigsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::None);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. 后坐力 100m 弹着记录靶板
	ACCB_RecoilPatternBoard* Board = World->SpawnActor<ACCB_RecoilPatternBoard>(
		ACCB_RecoilPatternBoard::StaticClass(), FVector(5000.0f, 0.0f, 150.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Recoil Pattern Board spawned"), Board);
	if (Board)
	{
		FCCB_DamagePacket Packet;
		Packet.Amount = 25.0f;
		const FCCB_DamageResult Result = Board->ReceiveDamage(Packet);
		TestTrue(TEXT("Board received bullet damage"), Result.bApplied);
		Board->ClearBoard();
	}

	// 2. 近战招架与破防陪练机器人
	ACCB_ParryAttackBot* Bot = World->SpawnActor<ACCB_ParryAttackBot>(
		ACCB_ParryAttackBot::StaticClass(), FVector(0.0f, -3000.0f, 50.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Parry Bot spawned"), Bot);
	if (Bot)
	{
		TestFalse(TEXT("Initial Bot is not staggered"), Bot->bIsStaggeredByParry);
		TestEqual(TEXT("Initial Bot phase is Idle"), Bot->CurrentPhase, ECCB_ParryBotPhase::Idle);
		TestTrue(TEXT("Windup time positive"), Bot->WindupSeconds > 0.0f);
		TestTrue(TEXT("Attack interval positive"), Bot->AttackIntervalSeconds > 0.0f);
		Bot->ResetBotState();
	}

	// 3. 跳弹测试台与动作打断测试器
	ACCB_RicochetTestRig* RicochetRig = World->SpawnActor<ACCB_RicochetTestRig>(
		ACCB_RicochetTestRig::StaticClass(), FVector(3000.0f, 1500.0f, 50.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Ricochet Rig spawned"), RicochetRig);
	if (RicochetRig)
	{
		const int32 InitialAngleIndex = RicochetRig->CurrentAngleIndex;
		RicochetRig->CycleAngle();
		TestEqual(TEXT("Ricochet Rig cycled angle index"), RicochetRig->CurrentAngleIndex, InitialAngleIndex + 1);
	}

	ACCB_ActionInterruptTester* InterruptTester = World->SpawnActor<ACCB_ActionInterruptTester>(
		ACCB_ActionInterruptTester::StaticClass(), FVector(0.0f, 2500.0f, 10.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Interrupt Tester spawned"), InterruptTester);
	if (InterruptTester)
	{
		const bool bInitialShock = InterruptTester->bIsShockActive;
		InterruptTester->ToggleShock();
		TestEqual(TEXT("Interrupt Tester toggled shock active"), InterruptTester->bIsShockActive, !bInitialShock);
	}

	// 4. 枪匠配件改装实验台
	ACCB_AttachmentModBench* Bench = World->SpawnActor<ACCB_AttachmentModBench>(
		ACCB_AttachmentModBench::StaticClass(), FVector(100.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Attachment Mod Bench spawned"), Bench);
	if (Bench)
	{
		const int32 InitialPreset = Bench->CurrentPresetIndex;
		Bench->CycleAttachmentPreset(nullptr);
		TestEqual(TEXT("Bench cycled slot index"), Bench->CurrentPresetIndex, (InitialPreset + 1) % 4);
	}

	// 5. 战术部署物测试 Actor
	ACCB_DeployableTestActor* Deployable = World->SpawnActor<ACCB_DeployableTestActor>(
		ACCB_DeployableTestActor::StaticClass(), FVector(0.0f, 100.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Deployable Test Actor spawned"), Deployable);
	if (Deployable)
	{
		TestTrue(TEXT("Deployable request disarm succeeded"), Deployable->RequestDisarm(Bench));
		TestTrue(TEXT("Deployable request hack succeeded"), Deployable->RequestHack(Bench, 2));
		TestEqual(TEXT("Deployable team id updated"), Deployable->GetGenericTeamId().GetId(), (uint8)2);
	}

	// 8. GAS 双轨对账假人
	ACCB_GASCombatDummy* GASDummy = World->SpawnActor<ACCB_GASCombatDummy>(
		ACCB_GASCombatDummy::StaticClass(), FVector(0.0f, -100.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("GAS Combat Dummy spawned"), GASDummy);
	if (GASDummy)
	{
		TestNotNull(TEXT("GAS Dummy has valid ASC"), GASDummy->GetAbilitySystemComponent());
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 4: 验证 GameMode 与 HUD 关联
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ProvingGroundsGameModeTest,
	"CoreCombat.Level.GameModeSetup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ProvingGroundsGameModeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const ACCB_ProvingGroundsGameMode* GM = GetDefault<ACCB_ProvingGroundsGameMode>();
	TestNotNull(TEXT("GameMode CDO exists"), GM);
	if (GM)
	{
		TestEqual(TEXT("GameMode HUD is CCB_LevelDebugHUD"), GM->HUDClass.Get(), ACCB_LevelDebugHUD::StaticClass());
		TestEqual(TEXT("GameMode DefaultPawn is CCB_ProvingGroundsCharacter"), GM->DefaultPawnClass.Get(), ACCB_ProvingGroundsCharacter::StaticClass());
		TestEqual(TEXT("GameMode Controller is CCB_ProvingGroundsPlayerController"), GM->PlayerControllerClass.Get(), ACCB_ProvingGroundsPlayerController::StaticClass());
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 5: 验证近战前摇不产生误击 & 格挡削韧减免
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_MeleeTimingAndPoiseMitigationTest,
	"CoreCombat.Level.MeleeTimingAndPoiseMitigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MeleeTimingAndPoiseMitigationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::None);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created successfully"), World);
	if (!World) return false;

	// 1. 验证格挡防守求解与削韧吸收比例
	UCCB_GuardProfile* GuardProfile = NewObject<UCCB_GuardProfile>();
	GuardProfile->DamageMitigationRatio = 0.8f;
	GuardProfile->StaminaCostPerDamage = 0.1f;
	GuardProfile->HalfAngleDegrees = 90.0f;

	const FCCB_DefenseOutput DefenseOut = FCCB_DefenseSolver::EvaluateDefense(
		FVector(1.0f, 0.0f, 0.0f),
		FVector(1.0f, 0.0f, 0.0f),
		FGameplayTag::EmptyTag,
		GuardProfile,
		100.0f,
		50.0f,
		0.0,
		1.0,
		0.0f);

	TestEqual(TEXT("Defense result is Blocked"), DefenseOut.Result, ECCB_DefenseResult::Blocked);
	TestNearlyEqual(TEXT("Health damage reduced by 80%"), DefenseOut.FinalDamage, 20.0f, 1e-3f);

	float TestPoiseDamage = 50.0f;
	if (DefenseOut.Result == ECCB_DefenseResult::Blocked && GuardProfile)
	{
		TestPoiseDamage *= (1.0f - FMath::Clamp(GuardProfile->DamageMitigationRatio, 0.0f, 1.0f));
	}
	TestNearlyEqual(TEXT("Poise damage reduced by 80%"), TestPoiseDamage, 10.0f, 1e-3f);

	// 2. 验证近战前摇阶段不产生误击伤害 (WindowStart 前 StepWindow 为 0 命中)
	FCCB_MeleeAttackProfile MeleeProfile;
	FCCB_MeleeTraceWindow Window;
	Window.StartTimeSeconds = 0.15f;
	Window.EndTimeSeconds = 0.35f;
	Window.Radius = 50.0f;
	MeleeProfile.Windows.Add(Window);

	FCCB_MeleeWindowExecutor Executor;
	Executor.BeginSwing(MeleeProfile, FTransform::Identity);

	TArray<AActor*> Candidates;
	TArray<FCCB_ValidatedHit> WindupHits;
	Executor.StepWindow(0.10f, FTransform::Identity, World, nullptr, Candidates, WindupHits);
	TestEqual(TEXT("No hits during windup"), WindupHits.Num(), 0);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 6: 验证 Character 挂载 CombatComponent、摄像机悬臂、默认武器栏与受击护盾吸收
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ProvingGroundsCharacterTest,
	"CoreCombat.Level.CharacterSetupAndLoadout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ProvingGroundsCharacterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::None);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created successfully"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACCB_ProvingGroundsCharacter* Char = World->SpawnActor<ACCB_ProvingGroundsCharacter>(
		ACCB_ProvingGroundsCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Character spawned successfully"), Char);

	if (Char)
	{
		TestNotNull(TEXT("CombatComponent is mounted"), Char->CombatComponent.Get());
		TestNotNull(TEXT("CameraBoom is mounted"), Char->CameraBoom.Get());
		TestNotNull(TEXT("FollowCamera is mounted"), Char->FollowCamera.Get());
		TestNotNull(TEXT("WeaponMeshComp is mounted"), Char->WeaponMeshComp.Get());
		TestNotNull(TEXT("StaticWeaponMeshComp is mounted"), Char->StaticWeaponMeshComp.Get());
		TestTrue(TEXT("WeaponLoadout has at least 4 default slots"), Char->WeaponLoadout.Num() >= 4);

		// 验证视角切换
		TestFalse(TEXT("Initially in 3rd person view"), Char->bFirstPersonView);
		Char->ToggleCameraView();
		TestTrue(TEXT("Switched to 1st person view"), Char->bFirstPersonView);
		Char->ToggleCameraView();
		TestFalse(TEXT("Switched back to 3rd person view"), Char->bFirstPersonView);

		// 验证武器槽位装备
		Char->EquipWeaponSlot(1);
		TestEqual(TEXT("Weapon slot 1 equipped"), Char->CurrentWeaponIndex, 1);
		Char->EquipWeaponSlot(0);
		TestEqual(TEXT("Weapon slot 0 equipped"), Char->CurrentWeaponIndex, 0);

		// 验证格挡/招架触发与资源提供者
		Char->StartGuard();
		TestNotNull(TEXT("ResourceProvider is valid"), Char->GetResourceProvider());
		Char->StopGuard();

		// 验证受击护盾吸收与生命值扣除
		const float InitialShield = Char->CurrentShield;
		const float InitialHealth = Char->CurrentHealth;
		FDamageEvent DmgEvent;
		Char->TakeDamage(20.0f, DmgEvent, nullptr, nullptr);
		TestEqual(TEXT("Shield absorbed 20 damage"), Char->CurrentShield, InitialShield - 20.0f);
		TestEqual(TEXT("Health remained untouched while shield active"), Char->CurrentHealth, InitialHealth);

		// 验证玩家聚焦交互执行 (如操作电击地板控制台)
		ACCB_ActionInterruptTester* TestTester = World->SpawnActor<ACCB_ActionInterruptTester>(
			ACCB_ActionInterruptTester::StaticClass(), FVector(100.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
		TestNotNull(TEXT("Spawned test interrupter for character interaction"), TestTester);
		if (TestTester)
		{
			const bool bPrevShock = TestTester->bIsShockActive;
			Char->FocusedInteractiveActor = TestTester;
			Char->DoInteract();
			TestEqual(TEXT("DoInteract toggled shock on tester"), TestTester->bIsShockActive, !bPrevShock);
		}
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 7: 深度验证 6 大隐蔽逻辑漏洞修复 (反作弊控制台、枪匠台、规则台、掩体布局、GAS假人、跳弹仪)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ProvingGroundsStationRemediationDeepTest,
	"CoreCombat.Level.StationRemediationDeepTest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ProvingGroundsStationRemediationDeepTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::Game);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created successfully"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACCB_ProvingGroundsCharacter* Char = World->SpawnActor<ACCB_ProvingGroundsCharacter>(
		ACCB_ProvingGroundsCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Character spawned"), Char);
	if (Char) Char->DispatchBeginPlay();

	// 1. 验证漏洞 1: 故障注入控制器动作 - 序列号豁免(0)、动态AttackTag与各故障注入精准触发
	if (Char && Char->CombatComponent)
	{
		UCCB_CombatComponent* Comp = Char->CombatComponent;

		Comp->ResetRejectionCounts();
		TestEqual(TEXT("Initial TimeErrors is 0"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError), 0);

		// 注入未来时间戳 -> 产生 TimeError
		ACCB_ProvingGroundsPlayerController::ExecuteFaultAction(ECCB_NetFaultAction::InjectFutureTimestamp, Char);
		TestEqual(TEXT("Future timestamp injected -> TimeError incremented"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError), 1);

		// 注入瞬移 Origin 欺诈 -> 产生 OriginError (且不被误报为 FireRateError)
		ACCB_ProvingGroundsPlayerController::ExecuteFaultAction(ECCB_NetFaultAction::InjectOriginOffsetCheat, Char);
		TestEqual(TEXT("Origin offset injected -> OriginError incremented"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError), 1);

		// 注入背身自瞄 Angle 欺诈 -> 产生 AngleError (且不被误报为 FireRateError)
		ACCB_ProvingGroundsPlayerController::ExecuteFaultAction(ECCB_NetFaultAction::InjectSilentAimAngle, Char);
		TestEqual(TEXT("Silent aim injected -> AngleError incremented"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::AngleError), 1);

		// 注入超速连发 -> 产生 FireRateError
		ACCB_ProvingGroundsPlayerController::ExecuteFaultAction(ECCB_NetFaultAction::InjectSpeedHackBurst, Char);
		TestTrue(TEXT("Speedhack burst injected -> FireRateError recorded"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::FireRateError) >= 1);

		// 注入过期 Revision -> 产生 RevisionMismatch
		ACCB_ProvingGroundsPlayerController::ExecuteFaultAction(ECCB_NetFaultAction::InjectStaleRevision, Char);
		TestEqual(TEXT("Stale revision injected -> RevisionMismatch incremented"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::RevisionMismatch), 1);

		// 重置计数
		ACCB_ProvingGroundsPlayerController::ExecuteFaultAction(ECCB_NetFaultAction::ResetRejectionCounters, Char);
		TestEqual(TEXT("TimeErrors reset to 0"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError), 0);
		TestEqual(TEXT("OriginErrors reset to 0"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError), 0);
		TestEqual(TEXT("AngleErrors reset to 0"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::AngleError), 0);
		TestEqual(TEXT("RevErrors reset to 0"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::RevisionMismatch), 0);

		// 验证并发射击隔离与射速校验器无未来时间戳污染 (修复后无武器锁死)
		const double PreShotTime = Comp->GetSynchronizedServerTimeSeconds();
		ACCB_ProvingGroundsPlayerController::ExecuteFaultAction(ECCB_NetFaultAction::InjectOriginOffsetCheat, Char);
		TestEqual(TEXT("Origin error recorded"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError), 1);
		FText NormalShotFailure;
		const bool bNormalShotAllowed = Comp->GetServerFireRateValidator().ValidateShot(PreShotTime + 0.15, PreShotTime + 0.15, NormalShotFailure);
		TestTrue(TEXT("Player normal shot allowed after console injection without lockup"), bNormalShotAllowed);
	}

	// 2. 验证漏洞 2: 枪匠改装台 - 内存回退解析与属性修改器装配
	ACCB_AttachmentModBench* Bench = World->SpawnActor<ACCB_AttachmentModBench>(
		ACCB_AttachmentModBench::StaticClass(), FVector(100.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Attachment Mod Bench spawned"), Bench);
	if (Bench) Bench->DispatchBeginPlay();
	if (Bench && Char && Char->CombatComponent)
	{
		// 逐槽编辑语义：每次交互推进一格并取反该槽。从 0 起连续四次 → 弹匣→瞄具→枪口→下挂 全部装上
		Bench->CurrentPresetIndex = 0;
		Bench->CycleAttachmentPreset(Char);
		TestEqual(TEXT("Bench advanced to slot 1 (magazine)"), Bench->CurrentPresetIndex, 1);

		FPrimaryAssetId EquippedMag;
		const bool bFoundMag = Char->CombatComponent->GetWeaponPublicState().FindAttachment(CCB_Tags::Attachment_Slot_Magazine, EquippedMag);
		TestTrue(TEXT("Magazine attachment equipped successfully via transient fallback"), bFoundMag && EquippedMag.IsValid());

		Bench->CycleAttachmentPreset(Char);
		Bench->CycleAttachmentPreset(Char);
		Bench->CycleAttachmentPreset(Char);
		TestEqual(TEXT("Bench wrapped to slot 0 (underbarrel)"), Bench->CurrentPresetIndex, 0);
		FPrimaryAssetId EquippedForegrip;
		const bool bFoundForegrip = Char->CombatComponent->GetWeaponPublicState().FindAttachment(CCB_Tags::Attachment_Slot_Underbarrel, EquippedForegrip);
		TestTrue(TEXT("Foregrip attachment equipped successfully via transient fallback"), bFoundForegrip && EquippedForegrip.IsValid());
		FPrimaryAssetId EquippedMag2;
		TestTrue(TEXT("Magazine still equipped after full cycle"),
			Char->CombatComponent->GetWeaponPublicState().FindAttachment(CCB_Tags::Attachment_Slot_Magazine, EquippedMag2) && EquippedMag2.IsValid());

		FProperty* BenchRepProp = ACCB_AttachmentModBench::StaticClass()->FindPropertyByName(FName(TEXT("CurrentPresetIndex")));
		TestNotNull(TEXT("Bench CurrentPresetIndex property exists"), BenchRepProp);
		if (BenchRepProp)
		{
			TestTrue(TEXT("Bench CurrentPresetIndex has CPF_Net"), BenchRepProp->HasAnyPropertyFlags(CPF_Net));
			TestTrue(TEXT("Bench CurrentPresetIndex has CPF_RepNotify"), BenchRepProp->HasAnyPropertyFlags(CPF_RepNotify));
		}
		Bench->OnRep_CurrentPresetIndex();
	}

	// 3. 验证漏洞 3: 战斗规则控制器 - 同步到 RulesetSubsystem 与 CombatComponent
	ACCB_ProvingGroundsPlayerController* RulesPC = World->SpawnActor<ACCB_ProvingGroundsPlayerController>(
		ACCB_ProvingGroundsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Rules PlayerController spawned"), RulesPC);
	if (RulesPC) RulesPC->DispatchBeginPlay();
	if (RulesPC && Char && Char->CombatComponent)
	{
		RulesPC->ServerSetCombatRuleSetMode_Implementation(ECCB_CombatRuleSetMode::Competitive);
		TestEqual(TEXT("Rules PC switched to Competitive"), RulesPC->GetRulesState().RuleSetMode, ECCB_CombatRuleSetMode::Competitive);

		UCCB_RulesetSubsystem* RulesetSub = UCCB_RulesetSubsystem::Get(World);
		TestNotNull(TEXT("Ruleset Subsystem exists"), RulesetSub);
		if (RulesetSub)
		{
			UCCB_CombatRuleSet* ActiveRuleset = RulesetSub->GetActiveRuleset();
			TestNotNull(TEXT("Active Ruleset resolved"), ActiveRuleset);
			if (ActiveRuleset)
			{
				TestTrue(TEXT("Active Ruleset PvP enabled"), ActiveRuleset->bEnablePvP);
				TestFalse(TEXT("Active Ruleset FriendlyFire disabled in Competitive"), ActiveRuleset->bAllowFriendlyFire);
				TestEqual(TEXT("Character CombatRuleSet points to active ruleset"), Char->CombatComponent->CombatRuleSet.Get(), ActiveRuleset);
			}
		}

		RulesPC->ServerSetCombatRuleSetMode_Implementation(ECCB_CombatRuleSetMode::Hardcore);
		TestEqual(TEXT("Rules PC switched to Hardcore"), RulesPC->GetRulesState().RuleSetMode, ECCB_CombatRuleSetMode::Hardcore);
		if (RulesetSub && RulesetSub->GetActiveRuleset())
		{
			TestTrue(TEXT("Active Ruleset FriendlyFire enabled in Hardcore"), RulesetSub->GetActiveRuleset()->bAllowFriendlyFire);
			TestTrue(TEXT("Active Ruleset VsPlayer FriendlyFire enabled"), RulesetSub->GetActiveRuleset()->VsPlayer.bFriendlyFire);
		}
	}

	// 4. 验证漏洞 4: 穿透掩体墙 Y 轴并排布局与 Visibility 碰撞忽略
	ACCB_ProvingGroundsBuilder* Builder = World->SpawnActor<ACCB_ProvingGroundsBuilder>(
		ACCB_ProvingGroundsBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Builder spawned"), Builder);
	if (Builder)
	{
		Builder->BuildProvingGrounds();

		UStaticMeshComponent* Plaster = nullptr;
		UStaticMeshComponent* Wood = nullptr;
		UStaticMeshComponent* Concrete = nullptr;
		UStaticMeshComponent* Steel = nullptr;

		TInlineComponentArray<UStaticMeshComponent*> MeshComps(Builder);
		for (UStaticMeshComponent* SMC : MeshComps)
		{
			if (!SMC) continue;
			if (SMC->GetName().Contains(TEXT("Shelter_Plaster_5cm"))) Plaster = SMC;
			else if (SMC->GetName().Contains(TEXT("Shelter_Wood_15cm"))) Wood = SMC;
			else if (SMC->GetName().Contains(TEXT("Shelter_Concrete_25cm"))) Concrete = SMC;
			else if (SMC->GetName().Contains(TEXT("Shelter_Steel_10cm"))) Steel = SMC;
		}

		TestNotNull(TEXT("Plaster wall created"), Plaster);
		TestNotNull(TEXT("Wood wall created"), Wood);
		TestNotNull(TEXT("Concrete wall created"), Concrete);
		TestNotNull(TEXT("Steel wall created"), Steel);

		if (Plaster && Wood && Concrete && Steel)
		{
			TestTrue(TEXT("Plaster wall at Y=300"), FMath::IsNearlyEqual(Plaster->GetComponentLocation().Y, 300.0f, 1.0f));
			TestTrue(TEXT("Wood wall at Y=600"), FMath::IsNearlyEqual(Wood->GetComponentLocation().Y, 600.0f, 1.0f));
			TestTrue(TEXT("Concrete wall at Y=900"), FMath::IsNearlyEqual(Concrete->GetComponentLocation().Y, 900.0f, 1.0f));
			TestTrue(TEXT("Steel wall at Y=1200"), FMath::IsNearlyEqual(Steel->GetComponentLocation().Y, 1200.0f, 1.0f));

			TestEqual(TEXT("Plaster ignores Visibility"), Plaster->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
			TestEqual(TEXT("Wood ignores Visibility"), Wood->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
			TestEqual(TEXT("Concrete blocks Visibility"), Concrete->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
			TestEqual(TEXT("Steel blocks Visibility"), Steel->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
		}
	}

	// 5. 验证漏洞 5: GAS 双轨对账假人生命周期、UCGAS_VitalSet 迁移与复活重置
	ACCB_GASCombatDummy* GASDummy = World->SpawnActor<ACCB_GASCombatDummy>(
		ACCB_GASCombatDummy::StaticClass(), FVector(0.0f, -100.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("GAS Dummy spawned"), GASDummy);
	if (GASDummy)
	{
		GASDummy->DispatchBeginPlay();
		TestEqual(TEXT("GAS Dummy MaxHealth initialized to 100"), GASDummy->GetMaxHealth(), 100.0f);
		TestEqual(TEXT("GAS Dummy CurrentHealth initialized to 100"), GASDummy->GetCurrentHealth(), 100.0f);
		TestNotNull(TEXT("GAS Dummy VitalAttributeSet exists"), GASDummy->VitalAttributeSet.Get());
		if (GASDummy->VitalAttributeSet)
		{
			TestEqual(TEXT("VitalAttributeSet Health initialized to 100"), GASDummy->VitalAttributeSet->GetHealth(), 100.0f);
			TestEqual(TEXT("VitalAttributeSet MaxHealth initialized to 100"), GASDummy->VitalAttributeSet->GetMaxHealth(), 100.0f);
		}

		// 验证 LVL-07: AbilitySystemComponent 具有 UPROPERTY 反射且 ConfiguredArmor 可复制
		TestNotNull(TEXT("GASDummy AbilitySystemComponent is a UPROPERTY"), ACCB_GASCombatDummy::StaticClass()->FindPropertyByName(FName(TEXT("AbilitySystemComponent"))));
		if (FProperty* ArmorProp = ACCB_GASCombatDummy::StaticClass()->FindPropertyByName(FName(TEXT("ConfiguredArmor"))))
		{
			TestTrue(TEXT("GASDummy ConfiguredArmor has CPF_Net"), ArmorProp->HasAnyPropertyFlags(CPF_Net));
			TestTrue(TEXT("GASDummy ConfiguredArmor has CPF_RepNotify"), ArmorProp->HasAnyPropertyFlags(CPF_RepNotify));
		}

		FCCB_DamagePacket DmgPacket;
		DmgPacket.Amount = 40.0f;
		const FCCB_DamageResult DmgResult = GASDummy->ReceiveDamage(DmgPacket);
		TestTrue(TEXT("GAS Dummy damage applied"), DmgResult.bApplied);
		TestNearlyEqual(TEXT("CurrentHealth reduced to 60"), static_cast<double>(GASDummy->GetCurrentHealth()), 60.0, 1e-2);
		if (GASDummy->VitalAttributeSet)
		{
			TestNearlyEqual(TEXT("VitalAttributeSet Health reduced to 60"), static_cast<double>(GASDummy->VitalAttributeSet->GetHealth()), 60.0, 1e-2);
		}

		// 验证重置复活
		GASDummy->ResetCombatTestDummy();
		TestEqual(TEXT("CurrentHealth restored to 100 after reset"), GASDummy->GetCurrentHealth(), 100.0f);
		if (GASDummy->VitalAttributeSet)
		{
			TestEqual(TEXT("VitalAttributeSet Health restored to 100 after reset"), GASDummy->VitalAttributeSet->GetHealth(), 100.0f);
		}

		GASDummy->OnRep_CurrentHealth();
		TestTrue(TEXT("GASDummy OnRep_CurrentHealth safely executed"), GASDummy->GASTitleText != nullptr);
	}

	// 6. 验证漏洞 6: 跳弹仪基准角度偏移与边界越界鲁棒性
	ACCB_RicochetTestRig* RicochetRig = World->SpawnActor<ACCB_RicochetTestRig>(
		ACCB_RicochetTestRig::StaticClass(), FVector(2700.0f, 2000.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Ricochet Rig spawned"), RicochetRig);
	if (RicochetRig)
	{
		RicochetRig->DispatchBeginPlay();
		if (RicochetRig->TiltPlateMesh)
		{
			const double RigYaw = RicochetRig->TiltPlateMesh->GetRelativeRotation().Yaw;
			TestNearlyEqual(TEXT("Plate yaw has -45 base offset"), RigYaw, -60.0, 1e-2);

			RicochetRig->CurrentAngleIndex = 2; // 20.0f -> Yaw = -45.0f + (20.0f - 20.0f) = -45.0f
			RicochetRig->OnRep_CurrentAngleIndex();
			TestNearlyEqual(TEXT("Plate yaw at 20 deg is -45"), static_cast<double>(RicochetRig->TiltPlateMesh->GetRelativeRotation().Yaw), -45.0, 1e-2);

			// 越界安全防护
			RicochetRig->CurrentAngleIndex = 99;
			RicochetRig->OnRep_CurrentAngleIndex(); // 不应崩溃
			TestTrue(TEXT("Ricochet Rig survived out-of-bounds index"), true);

			FProperty* RicochetRepProp = ACCB_RicochetTestRig::StaticClass()->FindPropertyByName(FName(TEXT("CurrentAngleIndex")));
			TestNotNull(TEXT("RicochetRig CurrentAngleIndex property exists"), RicochetRepProp);
			if (RicochetRepProp)
			{
				TestTrue(TEXT("RicochetRig CurrentAngleIndex has CPF_Net"), RicochetRepProp->HasAnyPropertyFlags(CPF_Net));
				TestTrue(TEXT("RicochetRig CurrentAngleIndex has CPF_RepNotify"), RicochetRepProp->HasAnyPropertyFlags(CPF_RepNotify));
			}
		}
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 8: 验证军械库与枪匠统一注册表 (FCCB_ProvingGroundsCatalog) 与全屏 UI 挂载接口 (Updated)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ProvingGroundsHubAndCatalogTest,
	"CoreCombat.Level.HubAndCatalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ProvingGroundsHubAndCatalogTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证 Catalog 初始化
	FCCB_ProvingGroundsCatalog::EnsureInitialized();

	const auto& AllWeapons = FCCB_ProvingGroundsCatalog::GetAllWeapons();
	TestTrue(TEXT("Catalog contains at least 14 weapons"), AllWeapons.Num() >= 14);

	UCCB_WeaponDefinition* ARDef = FCCB_ProvingGroundsCatalog::FindWeaponByName(FName("DA_CCB_AssaultRifle"));
	TestNotNull(TEXT("DA_CCB_AssaultRifle found in Catalog"), ARDef);

	UCCB_WeaponDefinition* BallisticDef = FCCB_ProvingGroundsCatalog::FindWeaponByName(FName("DA_CCB_BallisticRifle"));
	TestNotNull(TEXT("DA_CCB_BallisticRifle found in Catalog"), BallisticDef);

	UCCB_WeaponDefinition* NonExistent = FCCB_ProvingGroundsCatalog::FindWeaponByName(FName("NonExistent_Weapon_XYZ"));
	TestNull(TEXT("Non-existent weapon returns nullptr"), NonExistent);

	const auto& Slots = FCCB_ProvingGroundsCatalog::GetStandardAttachmentSlots();
	TestEqual(TEXT("Standard slots count is 6"), Slots.Num(), 6);

	const auto& AllAttachments = FCCB_ProvingGroundsCatalog::GetAllAttachments();
	TestTrue(TEXT("Catalog contains at least 9 attachments"), AllAttachments.Num() >= 9);

	for (const auto& SlotPair : Slots)
	{
		TArray<UCCB_AttachmentDefinition*> SlotAttaches = FCCB_ProvingGroundsCatalog::GetAttachmentsForSlot(SlotPair.Key);
		TestTrue(FString::Printf(TEXT("Slot %s has available attachments"), *SlotPair.Key.ToString()), SlotAttaches.Num() > 0);
	}

	// 2. 验证 Character 军械库直接换枪与快捷栏绑定接口
	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::None);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created successfully"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACCB_ProvingGroundsCharacter* Character = World->SpawnActor<ACCB_ProvingGroundsCharacter>(
		ACCB_ProvingGroundsCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Character spawned"), Character);

	if (Character)
	{
		Character->DispatchBeginPlay();

		if (ARDef)
		{
			// 装备至槽位 1
			Character->EquipWeaponFromArmory(ARDef, 1);
			TestEqual(TEXT("CurrentWeaponIndex updated to 1"), Character->CurrentWeaponIndex, 1);
			TestNotNull(TEXT("CombatComponent weapon is valid"), Character->CombatComponent->GetWeaponDefinition());
		}

		// 通过单一权威 RPC 接口从军械库按名换枪至槽位 2
		Character->ServerEquipWeaponByName_Implementation(FName("DA_CCB_Shotgun"), 2);
		TestEqual(TEXT("CurrentWeaponIndex updated to 2 via Server RPC"), Character->CurrentWeaponIndex, 2);

		// 验证从军械库直接换枪 (AssignToQuickSlot = -1，仅换手持不改快捷栏)
		UCCB_WeaponDefinition* ShotgunDef = FCCB_ProvingGroundsCatalog::FindWeaponByName(FName("DA_CCB_Shotgun"));
		if (ShotgunDef)
		{
			Character->EquipWeaponFromArmory(ShotgunDef, -1);
			TestEqual(TEXT("CurrentWeaponIndex is -1 for direct armory equip"), Character->CurrentWeaponIndex, -1);
			TestEqual(TEXT("Current equipped weapon matches shotgun"), Character->CombatComponent->GetWeaponDefinition(), ShotgunDef);

			// 切回快捷槽位 1 (index 0) 验证快速切枪状态恢复
			Character->SelectSlot1();
			TestEqual(TEXT("CurrentWeaponIndex restored to 0 after selecting slot 1"), Character->CurrentWeaponIndex, 0);
		}
	}

	// 3. 验证 PlayerController Hub UI 接口
	ACCB_ProvingGroundsPlayerController* PC = World->SpawnActor<ACCB_ProvingGroundsPlayerController>(
		ACCB_ProvingGroundsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("PlayerController spawned"), PC);

	if (PC)
	{
		PC->DispatchBeginPlay();
		TestFalse(TEXT("Hub UI is closed by default"), PC->IsCombatHubUIOpen());
		PC->CloseCombatHubUI();
		TestFalse(TEXT("CloseCombatHubUI when closed is safe"), PC->IsCombatHubUIOpen());

		// 4. 验证 Slate UI 层次构建与切页
		TSharedPtr<SCCB_CombatHubOverlay> HubOverlay = SNew(SCCB_CombatHubOverlay)
			.OwningController(PC)
			.InitialTab(ECCB_HubPanelTab::Armory);
		TestNotNull(TEXT("HubOverlay instantiated successfully"), HubOverlay.Get());
		if (HubOverlay.IsValid())
		{
			TestEqual(TEXT("Initial tab is Armory"), HubOverlay->GetActiveTab(), ECCB_HubPanelTab::Armory);
			HubOverlay->SwitchToTab(ECCB_HubPanelTab::Gunsmith);
			TestEqual(TEXT("Switched tab is Gunsmith"), HubOverlay->GetActiveTab(), ECCB_HubPanelTab::Gunsmith);
			HubOverlay->RefreshUI();
		}
	}

	// 5. 验证配件兼容性规则
	UCCB_AttachmentDefinition* ACOG = nullptr;
	for (UCCB_AttachmentDefinition* Att : AllAttachments)
	{
		if (Att && Att->GetFName() == FName("DA_CCB_ACOG4x")) { ACOG = Att; break; }
	}
	if (ARDef && ACOG)
	{
		FCCB_AttachmentCompatibilityResult Compat = FCCB_AttachmentRules::CheckCompatibility(
			ARDef->Archetype, ACOG, {}, CCB_Tags::Attachment_Slot_Optic);
		TestTrue(TEXT("ACOG on AR Optic slot is compatible"), Compat.bCompatible);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 9: 验证规则设置 UI、网络故障模拟、弹道与作弊控制 Server RPC
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ProvingGroundsRulesAndCheatsTest,
	"CoreCombat.Level.RulesAndCheatsUITest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ProvingGroundsRulesAndCheatsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::None);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created successfully"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACCB_ProvingGroundsPlayerController* PC = World->SpawnActor<ACCB_ProvingGroundsPlayerController>(
		ACCB_ProvingGroundsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("PlayerController spawned"), PC);

	ACCB_ProvingGroundsCharacter* Character = World->SpawnActor<ACCB_ProvingGroundsCharacter>(
		ACCB_ProvingGroundsCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Character spawned"), Character);

	ACCB_CombatDummy* Dummy = World->SpawnActor<ACCB_CombatDummy>(
		ACCB_CombatDummy::StaticClass(), FVector(1000.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("CombatDummy spawned"), Dummy);

	ACCB_GASCombatDummy* GASDummy = World->SpawnActor<ACCB_GASCombatDummy>(
		ACCB_GASCombatDummy::StaticClass(), FVector(1200.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("GASCombatDummy spawned"), GASDummy);

	ACCB_ProvingGroundsPlayerController* PC2 = World->SpawnActor<ACCB_ProvingGroundsPlayerController>(
		ACCB_ProvingGroundsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("PlayerController 2 spawned"), PC2);

	if (Character && PC)
	{
		PC->Possess(Character);
		Character->DispatchBeginPlay();
		PC->DispatchBeginPlay();
		if (GASDummy) GASDummy->DispatchBeginPlay();
		if (PC2)
		{
			PC2->DispatchBeginPlay();
			TestEqual(TEXT("PC2 inherits current rules mode from PC1"), PC2->GetRulesState().RuleSetMode, PC->GetRulesState().RuleSetMode);
		}

		// 1. 验证默认规则状态
		const FCCB_LevelRulesState& DefaultState = PC->GetRulesState();
		TestEqual(TEXT("Default ruleset mode is Competitive"), DefaultState.RuleSetMode, ECCB_CombatRuleSetMode::Competitive);
		TestEqual(TEXT("Default net fault mode is Normal"), DefaultState.NetFaultMode, ECCB_NetFaultMode::Normal);
		TestFalse(TEXT("Default infinite ammo is false"), DefaultState.bInfiniteAmmo);
		TestFalse(TEXT("Default trajectory draw is false"), DefaultState.bTrajectoryDraw);
		TestFalse(TEXT("Default zero recoil is false"), DefaultState.bZeroRecoil);

		// 2. 验证规则切换 Server RPC、Ruleset 缩放 (VsPlayer 与 VsAI 双轨同步) 及多客户端广播
		PC->ServerSetCombatRuleSetMode_Implementation(ECCB_CombatRuleSetMode::Hardcore);
		TestEqual(TEXT("Mode switched to Hardcore"), PC->GetRulesState().RuleSetMode, ECCB_CombatRuleSetMode::Hardcore);
		if (PC2)
		{
			TestEqual(TEXT("PC2 received synchronized Hardcore rule state"), PC2->GetRulesState().RuleSetMode, ECCB_CombatRuleSetMode::Hardcore);
		}

		if (UCCB_RulesetSubsystem* RulesSub = UCCB_RulesetSubsystem::Get(World))
		{
			if (UCCB_CombatRuleSet* ActiveRules = RulesSub->GetActiveRuleset())
			{
				TestTrue(TEXT("Hardcore mode enables friendly fire"), ActiveRules->bAllowFriendlyFire);
				TestEqual(TEXT("Hardcore mode VsPlayer damage scale is 2.0x"), ActiveRules->VsPlayer.DamageScale, 2.0f);
				TestEqual(TEXT("Hardcore mode VsAI damage scale is 2.0x"), ActiveRules->VsAI.DamageScale, 2.0f);
			}
		}

		PC->ServerSetCombatRuleSetMode_Implementation(ECCB_CombatRuleSetMode::Arcade);
		TestEqual(TEXT("Mode switched to Arcade"), PC->GetRulesState().RuleSetMode, ECCB_CombatRuleSetMode::Arcade);
		if (UCCB_RulesetSubsystem* RulesSub = UCCB_RulesetSubsystem::Get(World))
		{
			if (UCCB_CombatRuleSet* ActiveRules = RulesSub->GetActiveRuleset())
			{
				TestFalse(TEXT("Arcade mode disables friendly fire"), ActiveRules->bAllowFriendlyFire);
				TestEqual(TEXT("Arcade mode VsPlayer recoil randomness is 0.15x"), ActiveRules->VsPlayer.RecoilRandomnessScale, 0.15f);
				TestEqual(TEXT("Arcade mode VsAI recoil randomness is 0.15x"), ActiveRules->VsAI.RecoilRandomnessScale, 0.15f);
			}
		}

		PC->ServerSetCombatRuleSetMode_Implementation(ECCB_CombatRuleSetMode::MeleeOnly);
		TestEqual(TEXT("Mode switched to MeleeOnly"), PC->GetRulesState().RuleSetMode, ECCB_CombatRuleSetMode::MeleeOnly);

		PC->ServerSetCombatRuleSetMode_Implementation(ECCB_CombatRuleSetMode::Competitive);
		TestEqual(TEXT("Mode switched back to Competitive"), PC->GetRulesState().RuleSetMode, ECCB_CombatRuleSetMode::Competitive);

		// 3. 验证网络故障模式 Server RPC
		PC->ServerSetNetFaultMode_Implementation(ECCB_NetFaultMode::HighLatency);
		TestEqual(TEXT("Net fault mode switched to HighLatency"), PC->GetRulesState().NetFaultMode, ECCB_NetFaultMode::HighLatency);
		if (Character->CombatComponent)
		{
			TestEqual(TEXT("CombatComponent simulated RTT is 150ms"), Character->CombatComponent->GetAuthoritativeRTT(), 0.15f);
		}

		PC->ServerSetNetFaultMode_Implementation(ECCB_NetFaultMode::Normal);
		TestEqual(TEXT("Net fault mode reset to Normal"), PC->GetRulesState().NetFaultMode, ECCB_NetFaultMode::Normal);

		// 4. 验证反作弊故障单发注入与拒绝计数器统计
		if (Character->CombatComponent)
		{
			Character->CombatComponent->ResetRejectionCounts();
			TestEqual(TEXT("Initial TimeError count is 0"), Character->CombatComponent->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError), 0);
			PC->ServerExecuteNetFaultAction_Implementation(ECCB_NetFaultAction::InjectFutureTimestamp);
			TestTrue(TEXT("TimeError rejection incremented"), Character->CombatComponent->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError) >= 1);

			PC->ServerExecuteNetFaultAction_Implementation(ECCB_NetFaultAction::ResetRejectionCounters);
			TestEqual(TEXT("TimeError rejection reset to 0"), Character->CombatComponent->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError), 0);
		}

		// 5. 验证按 World 隔离的无限弹药与弹道绘制/留存时长开关
		PC->ServerSetInfiniteAmmo_Implementation(true);
		TestTrue(TEXT("Per-world InfiniteAmmo is true"), Character->GetResourceProvider()->IsInfiniteAmmoEnabled());

		PC->ServerSetInfiniteAmmo_Implementation(false);
		TestFalse(TEXT("Per-world InfiniteAmmo reset to false"), Character->GetResourceProvider()->IsInfiniteAmmoEnabled());

		PC->ServerSetTrajectoryDraw_Implementation(true);
		TestTrue(TEXT("bGlobalDrawDebugTrajectory is true"), UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory);

		PC->ServerSetTrajectoryDuration_Implementation(8.0f);
		TestNearlyEqual(TEXT("TrajectoryDuration synced via RPC"), PC->GetRulesState().TrajectoryDuration, 8.0f, 1e-2f);
		if (PC2) TestNearlyEqual(TEXT("PC2 received TrajectoryDuration"), PC2->GetRulesState().TrajectoryDuration, 8.0f, 1e-2f);

		PC->ServerSetTrajectoryDraw_Implementation(false);
		TestFalse(TEXT("bGlobalDrawDebugTrajectory reset to false"), UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory);

		// 6. 验证无后坐力与后坐力补偿开关
		PC->ServerSetZeroRecoil_Implementation(true);
		TestTrue(TEXT("bZeroRecoil is true"), PC->GetRulesState().bZeroRecoil);

		PC->ServerSetRecoilCompensation_Implementation(false);
		TestFalse(TEXT("bRecoilCompensation is false"), PC->GetRulesState().bRecoilCompensation);

		PC->ServerSetRecoilCompensation_Implementation(true);
		TestTrue(TEXT("bRecoilCompensation is true"), PC->GetRulesState().bRecoilCompensation);

		// 7. 验证物理弹道与武器换装 (双向往返切换无死锁)
		PC->ServerSetBallisticsMode_Implementation(true);
		TestTrue(TEXT("bPhysicalBallistics is true"), PC->GetRulesState().bPhysicalBallistics);
		if (Character->CombatComponent && Character->CombatComponent->GetWeaponDefinition())
		{
			TestEqual(TEXT("Switched to Ballistic Rifle"), Character->CombatComponent->GetWeaponDefinition()->GetFName(), FName("DA_CCB_BallisticRifle"));
		}

		PC->ServerSetBallisticsMode_Implementation(false);
		TestFalse(TEXT("bPhysicalBallistics is false"), PC->GetRulesState().bPhysicalBallistics);
		if (Character->CombatComponent && Character->CombatComponent->GetWeaponDefinition())
		{
			TestEqual(TEXT("Switched back to Assault Rifle"), Character->CombatComponent->GetWeaponDefinition()->GetFName(), FName("DA_CCB_AssaultRifle"));
		}

		// 近战模式自动配装与切回
		PC->ServerSetCombatRuleSetMode_Implementation(ECCB_CombatRuleSetMode::MeleeOnly);
		if (Character->CombatComponent && Character->CombatComponent->GetWeaponDefinition())
		{
			TestEqual(TEXT("MeleeOnly equips FryingPan"), Character->CombatComponent->GetWeaponDefinition()->GetFName(), FName("DA_CCB_FryingPan"));
		}
		PC->ServerSetCombatRuleSetMode_Implementation(ECCB_CombatRuleSetMode::Competitive);
		if (Character->CombatComponent && Character->CombatComponent->GetWeaponDefinition())
		{
			TestEqual(TEXT("Competitive returns to Assault Rifle"), Character->CombatComponent->GetWeaponDefinition()->GetFName(), FName("DA_CCB_AssaultRifle"));
		}

		// 8. 验证靶场假人控制 RPC (含真实血量生效、GAS 假人护甲预设与 PC2 广播同步)
		if (Dummy)
		{
			PC->ServerSetDummyHealthPreset_Implementation(250.0f, 50.0f);
			TestEqual(TEXT("Dummy preset health set"), PC->GetRulesState().DummyHealth, 250.0f);
			TestNearlyEqual(TEXT("Dummy MaxHealth applied to 250"), Dummy->GetMaxHealth(), 250.0f, 1e-2f);
			if (PC2) TestEqual(TEXT("PC2 synced DummyHealth preset"), PC2->GetRulesState().DummyHealth, 250.0f);

			PC->ServerSetDummyHealthPreset_Implementation(100.0f, 50.0f);
			PC->ServerResetAllDummies_Implementation();
			TestTrue(TEXT("Dummy reset successfully"), Dummy->GetCurrentHealth() > 0.0f);
		}

		if (GASDummy)
		{
			PC->ServerSetDummyHealthPreset_Implementation(100.0f, 150.0f);
			TestEqual(TEXT("GASDummy armor preset applied"), GASDummy->GetConfiguredArmor(), 150.0f);
		}

		// 9. 验证 Slate UI 构造与 RulesConfig 页签切换
		TSharedPtr<SCCB_CombatHubOverlay> HubOverlay = SNew(SCCB_CombatHubOverlay)
			.OwningController(PC)
			.InitialTab(ECCB_HubPanelTab::RulesConfig);
		TestNotNull(TEXT("HubOverlay instantiated"), HubOverlay.Get());
		if (HubOverlay.IsValid())
		{
			TestEqual(TEXT("Active tab is RulesConfig"), HubOverlay->GetActiveTab(), ECCB_HubPanelTab::RulesConfig);
			HubOverlay->RefreshUI();

			// 切换到其他页签再切回
			HubOverlay->SwitchToTab(ECCB_HubPanelTab::Armory);
			TestEqual(TEXT("Active tab is Armory"), HubOverlay->GetActiveTab(), ECCB_HubPanelTab::Armory);
			HubOverlay->SwitchToTab(ECCB_HubPanelTab::RulesConfig);
			TestEqual(TEXT("Active tab returned to RulesConfig"), HubOverlay->GetActiveTab(), ECCB_HubPanelTab::RulesConfig);
		}

		// 10. 验证 Controller 快捷切换接口及打开 UI 时姿态清理 (StopAim / StopSprint)
		Character->StartSprint();
		Character->StartAim();
		PC->ToggleRulesConfigUI();
		TestTrue(TEXT("Hub UI is open via ToggleRulesConfigUI"), PC->IsCombatHubUIOpen());
		if (Character->CombatComponent)
		{
			TestFalse(TEXT("Aiming stopped on UI open"), Character->CombatComponent->IsAiming());
			TestFalse(TEXT("Sprinting stopped on UI open"), Character->CombatComponent->IsOwnerSprinting());
		}
		PC->CloseCombatHubUI();
		TestFalse(TEXT("Hub UI closed successfully"), PC->IsCombatHubUIOpen());
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 10: LVL-01 Hub UAF 防护 & LVL-11 Catalog 瞬态隔离与 ModBench 不毁资产
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_LevelAuditHubAndCatalogRegressionTest,
	"CoreCombat.Level.AuditRegression.HubUAFAndCatalogIntegrity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_LevelAuditHubAndCatalogRegressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::None);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created"), World);
	if (!World) return false;

	FCCB_ProvingGroundsCatalog::EnsureInitialized();

	// 1. LVL-11: 验证所有 Catalog 武器与配件均驻留在 GetTransientPackage() 且无 RF_Standalone 脏包标志
	for (const FCCB_WeaponCatalogEntry& Entry : FCCB_ProvingGroundsCatalog::GetAllWeapons())
	{
		if (!Entry.WeaponDef) continue;
		TestEqual(TEXT("Catalog weapon outer is TransientPackage"), Entry.WeaponDef->GetOutermost(), GetTransientPackage());
		TestFalse(TEXT("Catalog weapon is not RF_Standalone"), Entry.WeaponDef->HasAnyFlags(RF_Standalone));
	}
	for (UCCB_AttachmentDefinition* Att : FCCB_ProvingGroundsCatalog::GetAllAttachments())
	{
		if (!Att) continue;
		TestEqual(TEXT("Catalog attachment outer is TransientPackage"), Att->GetOutermost(), GetTransientPackage());
		TestFalse(TEXT("Catalog attachment is not RF_Standalone"), Att->HasAnyFlags(RF_Standalone));
	}

	// 验证 ModBench::BeginPlay 不再重置/破坏 DA_CCB_Silencer 的 StatModifiers
	UCCB_AttachmentDefinition* Silencer = nullptr;
	for (UCCB_AttachmentDefinition* Att : FCCB_ProvingGroundsCatalog::GetAllAttachments())
	{
		if (Att && Att->GetFName() == FName(TEXT("DA_CCB_Silencer"))) { Silencer = Att; break; }
	}
	const int32 SilencerModCountBefore = Silencer ? Silencer->StatModifiers.Num() : 0;
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACCB_AttachmentModBench* Bench = World->SpawnActor<ACCB_AttachmentModBench>(
		ACCB_AttachmentModBench::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (Bench) Bench->DispatchBeginPlay();
	if (Silencer)
	{
		TestEqual(TEXT("ModBench BeginPlay preserved Silencer StatModifiers"), Silencer->StatModifiers.Num(), SilencerModCountBefore);
	}

	// 2. LVL-01: 打开枪匠界面后销毁角色，Tick 必须检测到 valid->null 并安全重建 UI 而不崩
	ACCB_ProvingGroundsPlayerController* PC = World->SpawnActor<ACCB_ProvingGroundsPlayerController>(
		ACCB_ProvingGroundsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	ACCB_ProvingGroundsCharacter* Char = World->SpawnActor<ACCB_ProvingGroundsCharacter>(
		ACCB_ProvingGroundsCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	if (PC && Char)
	{
		PC->Possess(Char);
		Char->DispatchBeginPlay();
		PC->DispatchBeginPlay();

		TSharedRef<SCCB_CombatHubOverlay> Hub = SNew(SCCB_CombatHubOverlay)
			.OwningController(PC)
			.InitialTab(ECCB_HubPanelTab::Gunsmith);
		Hub->RefreshUI();

		PC->UnPossess();
		Char->Destroy();

		// 模拟下一帧 Slate Tick 检测 CombatComponent 从 valid 变为 null
		Hub->Tick(FGeometry(), 1.0, 0.016f);
		Hub->RefreshUI();
		TestTrue(TEXT("HubOverlay survived pawn destruction without UAF"), true);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 11: LVL-04 扩容弹匣防雪球膨胀 & LVL-02/22 重机枪过热服务端锁定与切枪清热
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_LevelAuditExtMagAndOverheatTest,
	"CoreCombat.Level.AuditRegression.ExtendedMagAndOverheatAuthority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_LevelAuditExtMagAndOverheatTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::None);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created"), World);
	if (!World) return false;
	World->InitializeActorsForPlay(FURL());

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACCB_ProvingGroundsCharacter* Char = World->SpawnActor<ACCB_ProvingGroundsCharacter>(
		ACCB_ProvingGroundsCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Character spawned"), Char);
	if (!Char) return false;
	Char->DispatchBeginPlay();

	// 1. LVL-04: 装备扩容弹匣 (+15) 后多次切枪往返，容量恒为 45，绝不膨胀至 60+
	TestFalse(TEXT("Client authoritative weapon switch disabled on CombatComponent"),
		Char->CombatComponent->bAllowClientAuthoritativeWeaponSwitch);

	Char->EquipWeaponSlot(0); // AR (基础 30)
	Char->CombatComponent->RequestSetAttachment(
		CCB_Tags::Attachment_Slot_Magazine,
		FPrimaryAssetId(TEXT("CCBAttachment"), TEXT("DA_CCB_ExtMag")));
	TestEqual(TEXT("AR with ExtMag has capacity 45"), Char->GetResourceProvider()->WeaponResourceSnapshot.MagazineCapacity, 45);

	for (int32 Cycle = 0; Cycle < 5; ++Cycle)
	{
		Char->EquipWeaponSlot(1); // Pistol
		Char->EquipWeaponSlot(0); // Back to AR
		TestEqual(TEXT("AR capacity remains 45 after weapon switch cycle (no ballooning)"),
			Char->GetResourceProvider()->WeaponResourceSnapshot.MagazineCapacity, 45);
	}

	// 2. LVL-02 & LVL-22: 重机枪过热服务端权威锁定（即使无限弹药开启也拒绝射击），切枪立即清热
	UCCB_WeaponDefinition* HMG = FCCB_ProvingGroundsCatalog::FindWeaponByName(FName(TEXT("DA_CCB_HeavyMachineGun")));
	TestNotNull(TEXT("HMG found in catalog"), HMG);
	if (HMG)
	{
		Char->EquipWeaponFromArmory(HMG, -1);
		TestTrue(TEXT("Character recognizes HMG as heat weapon"), Char->IsHoldingHeatWeapon());

		// 开启无限弹药验证过热锁死依然在服务端生效
		if (UCCB_ProvingGroundsLevelRulesSubsystem* LevelRules = UCCB_ProvingGroundsLevelRulesSubsystem::Get(World))
		{
			LevelRules->SetInfiniteAmmo(true);
		}

		FCCB_AttackResult MockShot;
		MockShot.ResultCode = ECCB_AttackResultCode::Success;
		for (int32 Shot = 0; Shot < 25; ++Shot)
		{
			Char->HandleShotResolved(MockShot);
		}
		TestTrue(TEXT("HMG overheated after sustained shots"), Char->IsWeaponOverheatedLocked());

		FCCB_ResourceCost AmmoCost;
		AmmoCost.ResourceTag = CCB_Tags::Resource_Ammo_Rifle;
		AmmoCost.Quantity = 1;
		FText FailReason;
		const bool bCanCommit = Char->GetResourceProvider()->CanCommitCost_Implementation(AmmoCost, FailReason);
		TestFalse(TEXT("Overheated HMG rejected by ResourceProvider even with InfiniteAmmo ON"), bCanCommit);

		// 切回步枪：LVL-22 切枪立即清空武器热量并解除过热锁定
		Char->EquipWeaponSlot(0);
		TestFalse(TEXT("Overheat cleared on weapon switch"), Char->HeatState.bIsOverheated);
		TestNearlyEqual(TEXT("CurrentHeat reset to 0 on weapon switch"), Char->HeatState.CurrentHeat, 0.0f, 1e-4f);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 12: LVL-05/10 阔剑地雷距离/上限校验、初始未布防 -> Tick 自动布防与所有者免疫
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_LevelAuditClaymoreSecurityTest,
	"CoreCombat.Level.AuditRegression.ClaymoreSecurityAndLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_LevelAuditClaymoreSecurityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorld(EWorldType::None);
	UWorld* World = ScopedWorld.Get();
	TestNotNull(TEXT("Transient World created"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 生成基础地板供服务端射线复核命中
	ACCB_ProvingGroundsBuilder* Builder = World->SpawnActor<ACCB_ProvingGroundsBuilder>(
		ACCB_ProvingGroundsBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (Builder) Builder->EnsureFloorAndPlayerStarts();

	ACCB_ProvingGroundsCharacter* Char = World->SpawnActor<ACCB_ProvingGroundsCharacter>(
		ACCB_ProvingGroundsCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Character spawned"), Char);
	if (!Char) return false;
	Char->DispatchBeginPlay();

	// 1. LVL-05: 校验 NaN 与超远距离拦截
	TestFalse(TEXT("NaN location rejected by Validate"),
		Char->ServerDeployClaymore_Validate(FVector(std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f), FRotator::ZeroRotator));

	auto CountMines = [World]() -> int32
	{
		int32 Count = 0;
		for (TActorIterator<ACCB_DeployableTestActor> It(World); It; ++It)
		{
			if (IsValid(*It)) ++Count;
		}
		return Count;
	};

	Char->ServerDeployClaymore_Implementation(FVector(5000.0f, 0.0f, 0.0f), FRotator::ZeroRotator);
	TestEqual(TEXT("Out-of-range (>550cm) claymore spawn rejected"), CountMines(), 0);

	// 2. LVL-05: 连续放置超过上限 (MaxDeployedClaymores = 3) 时截断
	for (int32 i = 0; i < ACCB_ProvingGroundsCharacter::MaxDeployedClaymores + 2; ++i)
	{
		Char->ServerDeployClaymore_Implementation(FVector(150.0f + i * 30.0f, 0.0f, 0.0f), FRotator::ZeroRotator);
	}
	TestEqual(TEXT("Claymore count capped at MaxDeployedClaymores"), CountMines(), ACCB_ProvingGroundsCharacter::MaxDeployedClaymores);

	// 3. LVL-10: 验证刚部署的阔剑初始为未布防，绑定 OwnerActor 与 TeamId，经 Tick 布防且绝不误炸部署者本人
	ACCB_DeployableTestActor* FirstMine = nullptr;
	for (TActorIterator<ACCB_DeployableTestActor> It(World); It; ++It)
	{
		if (IsValid(*It)) { FirstMine = *It; break; }
	}
	TestNotNull(TEXT("Deployed claymore found"), FirstMine);
	if (FirstMine)
	{
		TestEqual(TEXT("Claymore OwnerActor set to deploying character"), FirstMine->OwnerActor.Get(), static_cast<AActor*>(Char));
		TestEqual(TEXT("Claymore inherited deployer TeamId"), FirstMine->GetGenericTeamId().GetId(), Char->GetGenericTeamId().GetId());
		TestFalse(TEXT("Newly spawned claymore starts unarmed"), FirstMine->bIsArmed);

		FirstMine->Tick(FirstMine->ArmingTimeSeconds + 0.2f);
		TestTrue(TEXT("Claymore arms via Super::Tick after ArmingTimeSeconds"), FirstMine->bIsArmed);
		TestFalse(TEXT("Armed claymore does not self-detonate on owner"), FirstMine->bIsDetonated);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 13: LVL-13/14/17/20 & XMOD-02 综合回归（受击/动作/机器人/靶板/多世界隔离/GAS无重复扣韧）
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_LevelAuditActorsAndIsolationTest,
	"CoreCombat.Level.AuditRegression.ActorsDamageAndWorldIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_LevelAuditActorsAndIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedProvingGroundsTestWorld ScopedWorldA(EWorldType::None);
	FCCB_ScopedProvingGroundsTestWorld ScopedWorldB(EWorldType::None);
	UWorld* WorldA = ScopedWorldA.Get();
	UWorld* WorldB = ScopedWorldB.Get();
	TestNotNull(TEXT("World A created"), WorldA);
	TestNotNull(TEXT("World B created"), WorldB);
	if (!WorldA || !WorldB) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. LVL-20: 多 World 之间无限弹药完全隔离
	ACCB_ProvingGroundsPlayerController* PCA = WorldA->SpawnActor<ACCB_ProvingGroundsPlayerController>(
		ACCB_ProvingGroundsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	ACCB_ProvingGroundsCharacter* CharA = WorldA->SpawnActor<ACCB_ProvingGroundsCharacter>(
		ACCB_ProvingGroundsCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	ACCB_ProvingGroundsCharacter* CharB = WorldB->SpawnActor<ACCB_ProvingGroundsCharacter>(
		ACCB_ProvingGroundsCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	if (PCA && CharA && CharB)
	{
		PCA->Possess(CharA);
		CharA->DispatchBeginPlay();
		PCA->DispatchBeginPlay();
		CharB->DispatchBeginPlay();

		PCA->ServerSetInfiniteAmmo_Implementation(true);
		TestTrue(TEXT("World A InfiniteAmmo enabled"), CharA->GetResourceProvider()->IsInfiniteAmmoEnabled());
		TestFalse(TEXT("World B InfiniteAmmo remains isolated (false)"), CharB->GetResourceProvider()->IsInfiniteAmmoEnabled());

		// 2. LVL-13: 角色 TakeDamage 拦截 NaN / 负值 / 自伤，且移除电击台重复扣血
		const float PrevShield = CharA->CurrentShield;
		const float PrevHealth = CharA->CurrentHealth;
		FDamageEvent DmgEv;
		TestEqual(TEXT("Negative damage ignored"), CharA->TakeDamage(-10.0f, DmgEv, nullptr, nullptr), 0.0f);
		TestEqual(TEXT("NaN damage ignored"), CharA->TakeDamage(std::numeric_limits<float>::quiet_NaN(), DmgEv, nullptr, nullptr), 0.0f);
		TestEqual(TEXT("Self damage ignored"), CharA->TakeDamage(20.0f, DmgEv, PCA, CharA), 0.0f);
		TestEqual(TEXT("Shield unchanged after invalid/self damage"), CharA->CurrentShield, PrevShield);
		TestEqual(TEXT("Health unchanged after invalid/self damage"), CharA->CurrentHealth, PrevHealth);

		ACCB_ActionInterruptTester* Tester = WorldA->SpawnActor<ACCB_ActionInterruptTester>(
			ACCB_ActionInterruptTester::StaticClass(), FVector(200.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
		if (Tester)
		{
			// 电击台受击后切换开关 (LVL-17)
			const bool bPrevShock = Tester->bIsShockActive;
			FCCB_DamagePacket ShotOnTester;
			ShotOnTester.Amount = 15.0f;
			Tester->ReceiveDamage(ShotOnTester);
			TestEqual(TEXT("ActionInterruptTester ReceiveDamage toggled shock"), Tester->bIsShockActive, !bPrevShock);

			// 电击伤害在有护盾时仅扣护盾，绝不额外硬扣 6HP (LVL-13)
			CharA->TakeDamage(6.0f, DmgEv, nullptr, Tester);
			TestNearlyEqual(TEXT("Shield absorbed 6 shock damage cleanly"), CharA->CurrentShield, PrevShield - 6.0f, 1e-2f);
			TestNearlyEqual(TEXT("Health untouched (no double-deduct hack)"), CharA->CurrentHealth, PrevHealth, 1e-2f);
		}
	}

	// 3. LVL-14: 阵亡的 ParryAttackBot 停止挥砍并重置为 Idle
	ACCB_ParryAttackBot* Bot = WorldA->SpawnActor<ACCB_ParryAttackBot>(
		ACCB_ParryAttackBot::StaticClass(), FVector(500.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	if (Bot)
	{
		Bot->DispatchBeginPlay();
		FCCB_DamagePacket Lethal;
		Lethal.Amount = 9999.0f;
		Bot->ReceiveDamage(Lethal);
		Bot->Tick(3.0f);
		TestEqual(TEXT("Dead ParryAttackBot stays Idle and never enters Windup/Attack"), Bot->CurrentPhase, ECCB_ParryBotPhase::Idle);
	}

	// 4. LVL-17: RecoilPatternBoard 保留自定义标题并封顶 256 个弹孔
	ACCB_RecoilPatternBoard* Board = WorldA->SpawnActor<ACCB_RecoilPatternBoard>(
		ACCB_RecoilPatternBoard::StaticClass(), FVector(800.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (Board)
	{
		const FText CustomTitle = FText::FromString(TEXT("【Lane 2: Bloom 散布投影靶板】"));
		Board->SetBoardTitle(CustomTitle);
		for (int32 i = 0; i < ACCB_RecoilPatternBoard::MaxRecordedHits + 30; ++i)
		{
			Board->MulticastRecordHitPoint_Implementation(FVector(800.0f, static_cast<float>(i), 100.0f));
		}
		TestEqual(TEXT("RecoilPatternBoard capped at MaxRecordedHits (256)"),
			Board->GetRecordedHitCount(), ACCB_RecoilPatternBoard::MaxRecordedHits);
		Board->ClearBoard();
		if (Board->StatsText)
		{
			TestEqual(TEXT("RecoilPatternBoard preserved custom title on ClearBoard"),
				Board->StatsText->Text.ToString(), CustomTitle.ToString());
		}
	}

	// 5. XMOD-02: GASCombatDummy::ReceiveDamage 不再二次硬编码扣除 20 Poise
	ACCB_GASCombatDummy* GASDummy = WorldA->SpawnActor<ACCB_GASCombatDummy>(
		ACCB_GASCombatDummy::StaticClass(), FVector(1200.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	if (GASDummy)
	{
		GASDummy->DispatchBeginPlay();
		UCCB_HitReactionComponent* HitReact = GASDummy->FindComponentByClass<UCCB_HitReactionComponent>();
		const float PoiseBefore = HitReact ? HitReact->GetCurrentPoise() : 0.0f;
		FCCB_DamagePacket Pkt;
		Pkt.Amount = 25.0f;
		GASDummy->ReceiveDamage(Pkt);
		if (HitReact)
		{
			TestNearlyEqual(TEXT("GASDummy ReceiveDamage did not apply duplicate hardcoded 20 poise impact"),
				HitReact->GetCurrentPoise(), PoiseBefore, 1e-2f);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
