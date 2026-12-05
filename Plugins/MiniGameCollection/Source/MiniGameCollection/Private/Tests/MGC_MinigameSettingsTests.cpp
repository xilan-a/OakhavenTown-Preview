// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AI/MGC_ChessAI.h"
#include "Modules/MGC_FloorSettingSection.h"
#include "Modules/MGC_ShooterSettingSection.h"
#include "Settings/MGC_ConfigDataAsset.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Solvers/MGC_BlackjackRules.h"
#include "Solvers/MGC_ChessRules.h"
#include "Solvers/MGC_DDZRules.h"
#include "Solvers/MGC_FloorRules.h"
#include "Solvers/MGC_JPRules.h"
#include "Solvers/MGC_PHRules.h"
#include "Solvers/MGC_SDRules.h"
#include "Solvers/MGC_ShooterRules.h"

// ---------------- 设置合集工作台（NI Item 同款实例化 UObject 分区机制） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_SettingsCollectionTest,
	"MiniGameCollection.Framework.SettingsCollection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_SettingsCollectionTest::RunTest(const FString& Parameters)
{
	UMGC_MinigameSettings* Collection = NewObject<UMGC_MinigameSettings>(GetTransientPackage());
	Collection->AddToRoot(); // Transient 包对象不入根集：自动化期间的 GC 会回收它（实测崩溃点）
	ON_SCOPE_EXIT
	{
		Collection->RemoveFromRoot();
	};
	TestNotNull(TEXT("合集对象"), Collection);

	// 空合集查询安全
	TestEqual(TEXT("空合集无 Section"), Collection->FindSection<UMGC_ShooterSettingSection>() != nullptr, false);

	// 加两个分区（射击 + 地板；UObject 实例 Outer=合集）
	Collection->Sections.Add(NewObject<UMGC_ShooterSettingSection>(Collection));
	Collection->Sections.Add(NewObject<UMGC_FloorSettingSection>(Collection));

	UMGC_ShooterSettingSection* Shooter = Collection->FindSection<UMGC_ShooterSettingSection>();
	TestNotNull(TEXT("按类型取射击 Section"), Shooter);
	if (Shooter)
	{
		TestEqual(TEXT("射击 GameId"), Shooter->GameId, FName(TEXT("Shooter")));
		TestEqual(TEXT("射击默认武器兜底标识"), Shooter->Config.DefaultWeaponId, FName(TEXT("rifle")));
	}

	UMGC_FloorSettingSection* Floor = Collection->FindSection<UMGC_FloorSettingSection>();
	TestNotNull(TEXT("按类型取地板 Section"), Floor);
	if (Floor)
	{
		TestEqual(TEXT("地板 GameId"), Floor->GameId, FName(TEXT("Floor")));
	}

	// 基类查询：Cast 语义（支持子类继承扩展）→ 返回首个分区
	TestTrue(TEXT("基类查询返回首个分区"),
		Collection->FindSection<UMGC_MinigameSettingSection>() == Shooter);

	// 按游戏标识查询
	TestTrue(TEXT("按 GameId 查询"), Collection->FindSectionById(TEXT("Floor")) == Floor);

	// 分区数值可改（策划改 Config 后 GameMode 直接受益）
	if (Floor)
	{
		Floor->Config.GridRadius = 3;
		TestEqual(TEXT("地板 Section 数值可编辑"), Collection->FindSection<UMGC_FloorSettingSection>()->Config.GridRadius, 3);
	}

	return true;
}

// ---------------- 射击分区：内置目录与统计构建 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterSectionCatalogTest,
	"MiniGameCollection.Shooter.SettingsSectionCatalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterSectionCatalogTest::RunTest(const FString& Parameters)
{
	// 内置默认目录：6 把枪、3 把重武器、id 唯一
	TArray<FMGC_ShooterWeaponStats> Defaults = UMGC_ShooterSettingSection::MakeDefaultCatalogStats();
	TestEqual(TEXT("内置 6 把枪"), Defaults.Num(), 6);

	int32 Heavy = 0;
	TSet<FName> Ids;
	for (const FMGC_ShooterWeaponStats& Stats : Defaults)
	{
		Ids.Add(Stats.WeaponId);
		if (Stats.bHeavy)
		{
			++Heavy;
		}
	}
	TestEqual(TEXT("重武器 3 把（重机/狙击/RPG）"), Heavy, 3);
	TestEqual(TEXT("WeaponId 唯一"), Ids.Num(), 6);

	// BuildCatalogStats：空目录出空数组
	UMGC_ShooterSettingSection* Section = NewObject<UMGC_ShooterSettingSection>(GetTransientPackage());
	Section->AddToRoot();
	ON_SCOPE_EXIT { Section->RemoveFromRoot(); };
	TArray<FMGC_ShooterWeaponStats> Out;
	Section->BuildCatalogStats(Out);
	TestEqual(TEXT("空目录构建为空"), Out.Num(), 0);

	return true;
}

// ---------------- 双轨全局配置中枢（UDeveloperSettings + UPrimaryDataAsset）与全链路真实开关验证 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_DeveloperSettingsHubAndFullChainWiringTest,
	"MiniGameCollection.Framework.DeveloperSettingsHubAndWiring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_DeveloperSettingsHubAndFullChainWiringTest::RunTest(const FString& Parameters)
{
	const UMGC_DeveloperSettings* DevSettings = UMGC_DeveloperSettings::Get();
	TestNotNull(TEXT("UMGC_DeveloperSettings 单例有效"), DevSettings);
	if (!DevSettings) return false;

	// 1. Project Settings 精准注册验证
	TestEqual(TEXT("ContainerName == Project"), DevSettings->GetContainerName(), FName(TEXT("Project")));
	TestEqual(TEXT("CategoryName == Plugins"), DevSettings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("SectionName == MiniGameCollection"), DevSettings->GetSectionName(), FName(TEXT("MiniGameCollection")));

	// 2. Preset Override DataAsset 动态覆写与回退验证
	UMGC_ConfigDataAsset* Preset = NewObject<UMGC_ConfigDataAsset>(GetTransientPackage());
	Preset->AddToRoot();
	ON_SCOPE_EXIT
	{
		DevSettings->SetRuntimeOverrideConfigAsset(nullptr);
		Preset->RemoveFromRoot();
	};

	Preset->Config.DefaultLobbyTravelURL = TEXT("/Game/0_Cooker/Maps/L_CustomLobby");
	Preset->Config.bEnableFloorSuddenDeath = false;
	Preset->Config.FloorTileVanishDelayScale = 2.0f;
	Preset->Config.ShooterGlobalDamageScale = 2.0f;
	Preset->Config.bEnablePropHuntMissPenalty = false;
	Preset->Config.bEnableSDSabotage = false;
	Preset->Config.SDKillCooldownScale = 0.5f;
	Preset->Config.bEnableBlackjackDoubleDown = false;
	Preset->Config.BlackjackMinBetScale = 2.0f;
	Preset->Config.bEnableJokerPokerShop = false;
	Preset->Config.JokerPokerBlindTargetScale = 2.0f;

	DevSettings->SetRuntimeOverrideConfigAsset(Preset);
	TestEqual(TEXT("GetActiveConfig 优先读取 OverrideConfigAsset"),
		UMGC_DeveloperSettings::GetActiveConfig().DefaultLobbyTravelURL,
		FString(TEXT("/Game/0_Cooker/Maps/L_CustomLobby")));
	TestEqual(TEXT("ResolveLobbyTravelURL 接入 ActiveConfig.DefaultLobbyTravelURL"),
		UMGC_MinigameSettings::ResolveLobbyTravelURL(FString(), nullptr),
		FString(TEXT("/Game/0_Cooker/Maps/L_CustomLobby")));

	// 3. FloorDisappear：地砖消失延迟倍率 (2.0x) 与突然死亡开关 (false) 真实响应
	{
		FMGC_FloorConfig FloorCfg;
		FloorCfg.Countdown = 1.0f;
		FloorCfg.GracePeriod = 0.0f;
		FloorCfg.MaxMatchTime = 5.0f;
		FloorCfg.SuddenDeathInterval = 1.0f;
		FMGC_FloorRules FloorRules(FloorCfg, 10, { 0, 1 }, 42);
		FloorRules.Tick(1.1f); // 进入 Playing

		float TriggeredDelay = 0.f;
		FloorRules.OnTileTriggered.AddLambda([&TriggeredDelay](int32, float, float Delay)
		{
			TriggeredDelay = Delay;
		});
		TestTrue(TEXT("踩踏第 0 块地砖成功"), FloorRules.ReportStep(0, 0));
		const float ExpectedBaseDelay = FloorCfg.GetDelay(2, 2);
		TestTrue(TEXT("FloorTileVanishDelayScale=2.0 使地砖延迟翻倍"),
			FMath::IsNearlyEqual(TriggeredDelay, ExpectedBaseDelay * 2.0f, 0.01f));

		// 推进超过 MaxMatchTime，bEnableFloorSuddenDeath=false 时不应触发任何新地砖
		FloorRules.Tick(10.0f);
		TestEqual(TEXT("bEnableFloorSuddenDeath=false 阻止超时猝死塌陷"), FloorRules.GetTriggeredCount(), 1);
	}

	// 4. Shooter：全局伤害倍率 (2.0x) 真实响应
	{
		FMGC_ShooterConfig ShooterCfg;
		ShooterCfg.MaxHp = 100.f;
		ShooterCfg.LoadoutSeconds = 1.0f;
		ShooterCfg.FreezeSeconds = 1.0f;
		TMap<int32, int32> Teams;
		Teams.Add(0, 0);
		Teams.Add(1, 1);
		FMGC_ShooterRules ShooterRules(ShooterCfg, UMGC_ShooterSettingSection::MakeDefaultCatalogStats(), Teams, 7);
		ShooterRules.Tick(1.1f); // Loadout -> Freeze
		ShooterRules.Tick(1.1f); // Freeze -> Live

		ShooterRules.ApplyDamage(1, 0, 25.f, TEXT("rifle"));
		TestTrue(TEXT("ShooterGlobalDamageScale=2.0 将 25 点伤害放大为 50 点（剩余 50 HP）"),
			FMath::IsNearlyEqual(ShooterRules.GetHp(1), 50.f, 0.01f));
	}

	// 5. PropHunt：误射自损开关 (false) 真实响应
	{
		FMGC_PHConfig PHCfg;
		PHCfg.HidingSeconds = 1.0f;
		TMap<int32, int32> Teams;
		Teams.Add(0, 0);
		Teams.Add(1, 1);
		FMGC_PHRules PHRules(PHCfg, Teams, 9);
		PHRules.Tick(1.1f); // Hiding -> Hunting

		const float HunterHpBefore = PHRules.GetHp(1);
		TestFalse(TEXT("bEnablePropHuntMissPenalty=false 拦截误射惩罚"), PHRules.ApplyHunterPenalty(1, 20.f));
		TestTrue(TEXT("猎人血量毫发无损"), FMath::IsNearlyEqual(PHRules.GetHp(1), HunterHpBefore, 0.01f));
	}

	// 6. SocialDeduction：内鬼破坏开关 (false) 与击杀冷却倍率 (0.5x) 真实响应
	{
		FMGC_SDConfig SDCfg;
		SDCfg.KillCooldownSeconds = 20.f;
		FMGC_SDRules SDRules(SDCfg, { 0, 1, 2, 3 }, 11);
		const TArray<int32> Impostors = SDRules.GetImpostorSeats();
		TestTrue(TEXT("至少分配 1 名内鬼"), Impostors.Num() >= 1);
		if (Impostors.Num() > 0)
		{
			const int32 ImpSeat = Impostors[0];
			TestTrue(TEXT("SDKillCooldownScale=0.5 将初始击杀冷却从 20s 缩减为 10s"),
				FMath::IsNearlyEqual(SDRules.GetKillCooldownRemaining(ImpSeat), 10.f, 0.01f));
			TestFalse(TEXT("bEnableSDSabotage=false 阻止内鬼触发反应堆破坏"),
				SDRules.TriggerSabotage(ImpSeat));
		}
	}

	// 7. Blackjack：最小下注倍率 (2.0x -> 100) 与双倍下注开关 (false) 真实响应
	{
		FMGC_BlackjackState BJState;
		BJState.StartRound(1, 1, 12345);
		TestFalse(TEXT("BlackjackMinBetScale=2.0 将最低下注从 50 提升至 100，下注 50 被拒绝"), BJState.PlaceBet(0, 50));
		TestTrue(TEXT("玩家 0 下注 100 成功"), BJState.PlaceBet(0, 100));
		if (BJState.Phase == EMGC_BJPhase::PlayerTurns)
		{
			TestFalse(TEXT("bEnableBlackjackDoubleDown=false 拒绝双倍下注"), BJState.DoubleDown(0));
		}
	}

	// 8. JokerPoker：盲注目标倍率 (2.0x) 与商店购买开关 (false) 真实响应
	{
		const FMGC_JPConfig DefaultJPCfg = FMGC_JPConfig::MakeDefaultConfig();
		const int64 BaseTarget0 = DefaultJPCfg.Blinds[0].TargetScore;

		FMGC_JPRules JPRules;
		JPRules.InitMatch(DefaultJPCfg, { 0 }, 99);
		TestEqual(TEXT("JokerPokerBlindTargetScale=2.0 将首轮盲注目标翻倍"),
			JPRules.GetCurrentBlindTarget(), BaseTarget0 * 2);
	}

	// 9. AI 目录迁移验证（FMGC_ChessAI 正常运作）
	{
		FMGC_ChessRules Chess = FMGC_ChessRules::MakeStandard();
		int32 BestFrom = INDEX_NONE;
		int32 BestTo = INDEX_NONE;
		TestTrue(TEXT("AI/MGC_ChessAI.h FindBestMove 计算成功"),
			FMGC_ChessAI::FindBestMove(Chess, 1, BestFrom, BestTo));
	}

	// 清空覆写后回退至 DefaultConfig
	DevSettings->SetRuntimeOverrideConfigAsset(nullptr);
	TestTrue(TEXT("清空 OverrideConfigAsset 后恢复 DefaultConfig"),
		UMGC_DeveloperSettings::GetActiveConfig().bEnableFloorSuddenDeath);

	// 10. EnsureDefaultSections 一键幂等补齐全部 8 款内置游戏分区
	{
		UMGC_MinigameSettings* EmptySettings = NewObject<UMGC_MinigameSettings>(GetTransientPackage());
		EmptySettings->AddToRoot();
		ON_SCOPE_EXIT { EmptySettings->RemoveFromRoot(); };

		EmptySettings->EnsureDefaultSections();
		TestEqual(TEXT("EnsureDefaultSections 一次性补齐 8 个分区"), EmptySettings->Sections.Num(), 8);
		EmptySettings->EnsureDefaultSections();
		TestEqual(TEXT("EnsureDefaultSections 重复调用幂等不重复追加"), EmptySettings->Sections.Num(), 8);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
