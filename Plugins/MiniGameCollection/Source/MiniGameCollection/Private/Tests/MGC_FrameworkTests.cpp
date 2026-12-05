// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Actors/MGC_Arcade.h"
#include "Actors/MGC_GameModeBase.h"
#include "Actors/MGC_GameStateBase.h"
#include "Actors/MGC_PlayerStart.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Actors/MGC_TablePawn.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Online/CoreOnline.h"
#include "Solvers/MGC_InputLibrary.h"
#include "Tests/MGC_TestHook.h"

namespace
{
	/** 测试用假网络身份：FUniqueNetId 仅要求实现纯虚的 GetBytes/GetSize/IsValid/ToString/ToDebugString */
	class FTestNetId : public FUniqueNetId
	{
	public:
		explicit FTestNetId(int32 InId)
			: Id(InId)
		{
		}

		virtual FName GetType() const override { return TEXT("MGC.Test"); }
		virtual const uint8* GetBytes() const override { return reinterpret_cast<const uint8*>(&Id); }
		virtual int32 GetSize() const override { return sizeof(Id); }
		virtual bool IsValid() const override { return Id > 0; }
		virtual FString ToString() const override { return FString::Printf(TEXT("MGCTestId%d"), Id); }
		virtual FString ToDebugString() const override { return ToString(); }

		virtual bool Compare(const FUniqueNetId& Other) const override
		{
			return GetType() == Other.GetType() && ToString() == Other.ToString();
		}

	private:
		int32 Id;
	};

	FUniqueNetIdRepl MakeTestNetId(int32 InId)
	{
		// 两步构造：TSharedRef 派生→基类提升与 FUniqueNetIdRepl 包装各算一次用户定义转换，不能合并
		const FUniqueNetIdRef NetIdRef = MakeShared<FTestNetId, ESPMode::ThreadSafe>(InId);
		return FUniqueNetIdRepl(NetIdRef);
	}

	/** 独立测试世界脚手架（项目约定：GameInstance->InitializeStandalone） */
	struct FTestWorld
	{
		UGameInstance* GameInstance = nullptr;
		UWorld* World = nullptr;

		bool Init(const FName WorldName)
		{
			GameInstance = NewObject<UGameInstance>(GEngine);
			if (!GameInstance)
			{
				return false;
			}
			GameInstance->InitializeStandalone(WorldName);
			World = GameInstance->GetWorld();
			return World != nullptr;
		}

		void Shutdown()
		{
			if (GameInstance)
			{
				GameInstance->Shutdown();
				GameInstance = nullptr;
				World = nullptr;
			}
		}
	};

	AMGC_PlayerStateBase* SpawnPS(UWorld* World)
	{
		return World ? World->SpawnActor<AMGC_PlayerStateBase>() : nullptr;
	}
}

// ---------------- 席位分配与释放 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkSeatTest,
	"MiniGameCollection.Framework.SeatAssignment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkSeatTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCSeatTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	AMGC_RoomState* Room = T.World->SpawnActor<AMGC_RoomState>();
	if (!TestNotNull(TEXT("RoomState"), Room))
	{
		return false;
	}
	Room->InitRoom(3);
	TestEqual(TEXT("3 个空位"), Room->NumFreeSeats(), 3);

	AMGC_PlayerStateBase* A = SpawnPS(T.World);
	AMGC_PlayerStateBase* B = SpawnPS(T.World);
	AMGC_PlayerStateBase* C = SpawnPS(T.World);
	AMGC_PlayerStateBase* D = SpawnPS(T.World);
	if (!TestNotNull(TEXT("玩家 A"), A) || !TestNotNull(TEXT("玩家 B"), B) ||
		!TestNotNull(TEXT("玩家 C"), C) || !TestNotNull(TEXT("玩家 D"), D))
	{
		return false;
	}

	TestTrue(TEXT("A 分配到 0 号位"), Room->AssignSeat(A) && A->SeatIndex == 0);
	TestTrue(TEXT("B 分配到 1 号位"), Room->AssignSeat(B) && B->SeatIndex == 1);
	TestTrue(TEXT("A 重复分配保持原位"), Room->AssignSeat(A) && A->SeatIndex == 0);

	Room->AssignSeat(C);
	TestFalse(TEXT("满员后 D 分配失败"), Room->AssignSeat(D));
	TestTrue(TEXT("满员判定"), Room->IsFull());
	TestEqual(TEXT("空位数为 0"), Room->NumFreeSeats(), 0);

	Room->LeaveSeat(B);
	TestTrue(TEXT("B 离座后 1 号位空闲"), Room->IsSeatFree(1));
	TestTrue(TEXT("B 进入观众席"), Room->IsSpectator(B));
	TestEqual(TEXT("B 座位号复位"), B->SeatIndex, INDEX_NONE);

	TestTrue(TEXT("D 指定入座腾出的 1 号位"), Room->TrySitAtSeat(D, 1));
	TestTrue(TEXT("D 不再是观众"), !Room->IsSpectator(D));
	TestFalse(TEXT("被占用座位拒绝入座"), Room->TrySitAtSeat(D, 0));

	// 座位与观众席互斥（审计 BUG-8）：已入座玩家直接 MakeSpectator 须先清座位，否则产生双状态
	const int32 DSeat = D->SeatIndex;
	Room->MakeSpectator(D);
	TestTrue(TEXT("已入座玩家 MakeSpectator 后进入观众席"), Room->IsSpectator(D));
	TestTrue(TEXT("MakeSpectator 同时释放原座位"), Room->IsSeatFree(DSeat));
	TestEqual(TEXT("MakeSpectator 后座位号复位"), D->SeatIndex, INDEX_NONE);

	// 观众席玩家 AssignSeat 时须同步移出观众席
	TestTrue(TEXT("观众席玩家重新分配座位"), Room->AssignSeat(D));
	TestFalse(TEXT("AssignSeat 后不再是观众"), Room->IsSpectator(D));

	return true;
}

// ---------------- 就绪流程 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkReadyTest,
	"MiniGameCollection.Framework.ReadyFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkReadyTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCReadyTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	AMGC_RoomState* Room = T.World->SpawnActor<AMGC_RoomState>();
	if (!TestNotNull(TEXT("RoomState"), Room))
	{
		return false;
	}
	Room->InitRoom(2);

	AMGC_PlayerStateBase* A = SpawnPS(T.World);
	AMGC_PlayerStateBase* B = SpawnPS(T.World);
	if (!TestNotNull(TEXT("玩家 A"), A) || !TestNotNull(TEXT("玩家 B"), B))
	{
		return false;
	}
	Room->AssignSeat(A);
	Room->AssignSeat(B);

	Room->SetReady(A, true);
	TestEqual(TEXT("就绪人数 1"), Room->NumReady(), 1);
	TestTrue(TEXT("A.bReady 复制载体同步"), A->bReady);

	Room->SetReady(A, false);
	TestEqual(TEXT("取消就绪后人数 0"), Room->NumReady(), 0);
	TestFalse(TEXT("A.bReady 复位"), A->bReady);

	return true;
}

// ---------------- 断线与重连恢复 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkReconnectTest,
	"MiniGameCollection.Framework.DisconnectReconnect",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkReconnectTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCReconnectTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	AMGC_RoomState* Room = T.World->SpawnActor<AMGC_RoomState>();
	if (!TestNotNull(TEXT("RoomState"), Room))
	{
		return false;
	}
	Room->InitRoom(4);

	AMGC_PlayerStateBase* A = SpawnPS(T.World);
	if (!TestNotNull(TEXT("玩家 A"), A))
	{
		return false;
	}
	A->SetUniqueId(MakeTestNetId(101));
	A->SetScore(42.f);
	Room->AssignSeat(A);
	Room->SetReady(A, true);
	const int32 OriginalSeat = A->SeatIndex;

	Room->MarkDisconnected(A);
	TestEqual(TEXT("断线后座位状态"), Room->Seats[OriginalSeat].State, EMGC_PlayerSlotState::Disconnected);
	TestTrue(TEXT("A.bDisconnected 置位"), A->bDisconnected);
	TestTrue(TEXT("断线座位仍占用"), !Room->IsSeatFree(OriginalSeat));
	TestEqual(TEXT("在线入座数不含断线"), Room->NumActiveSeated(), 0);

	// 不同身份不能顶替
	AMGC_PlayerStateBase* Stranger = SpawnPS(T.World);
	Stranger->SetUniqueId(MakeTestNetId(999));
	TestFalse(TEXT("其他身份无法恢复"), Room->TryRestoreConnection(Stranger));

	// 无身份不匹配
	AMGC_PlayerStateBase* Anonymous = SpawnPS(T.World);
	TestFalse(TEXT("无网络身份无法恢复"), Room->TryRestoreConnection(Anonymous));

	// 同身份重连恢复
	AMGC_PlayerStateBase* A2 = SpawnPS(T.World);
	A2->SetUniqueId(MakeTestNetId(101));
	TestTrue(TEXT("同身份恢复成功"), Room->TryRestoreConnection(A2));
	TestEqual(TEXT("恢复原座位号"), A2->SeatIndex, OriginalSeat);
	TestTrue(TEXT("恢复分数"), FMath::IsNearlyEqual(A2->GetScore(), 42.f));
	TestTrue(TEXT("恢复就绪状态"), A2->bReady);
	TestEqual(TEXT("恢复后座位状态"), Room->Seats[OriginalSeat].State, EMGC_PlayerSlotState::Ready);
	TestTrue(TEXT("座位重绑新 PlayerState"), Room->Seats[OriginalSeat].Player.Get() == A2);
	TestEqual(TEXT("在线入座数恢复"), Room->NumActiveSeated(), 1);

	// 宽限到期释放
	Room->MarkDisconnected(A2);
	Room->ReleaseDisconnectedSeat(OriginalSeat);
	TestTrue(TEXT("释放后座位空闲"), Room->IsSeatFree(OriginalSeat));

	return true;
}

// ---------------- 断线重连：席位重绑（审计 BUG-1） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkSeatRebindTest,
	"MiniGameCollection.Framework.SeatRebind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkSeatRebindTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCSeatRebindTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	AMGC_RoomState* Room = T.World->SpawnActor<AMGC_RoomState>();
	if (!TestNotNull(TEXT("RoomState"), Room))
	{
		return false;
	}
	Room->InitRoom(2);

	// 断线：快照身份/分数/就绪
	AMGC_PlayerStateBase* A = SpawnPS(T.World);
	if (!TestNotNull(TEXT("玩家 A"), A))
	{
		return false;
	}
	A->SetUniqueId(MakeTestNetId(101));
	A->SetScore(42.f);
	Room->AssignSeat(A);
	Room->SetReady(A, true);
	const int32 Seat = A->SeatIndex;
	Room->MarkDisconnected(A);

	// 模拟框架在 Super::PostLogin 之前把席位绑到引擎临时生成的 PS
	AMGC_PlayerStateBase* TempPS = SpawnPS(T.World);
	if (!TestNotNull(TEXT("临时 PS"), TempPS))
	{
		return false;
	}
	TempPS->SetUniqueId(MakeTestNetId(101));
	TestTrue(TEXT("临时 PS 恢复成功"), Room->TryRestoreConnection(TempPS));

	// 引擎 FindInactivePlayer 匹配成功后销毁临时 PS，PC 被换回复用旧 PS
	TempPS->Destroy();

	// GameMode 在 Super::PostLogin 之后以重取的 PS 调用重绑（等价真实调用路径）
	AMGC_PlayerStateBase* ReusedPS = SpawnPS(T.World);
	if (!TestNotNull(TEXT("复用 PS"), ReusedPS))
	{
		return false;
	}
	Room->RebindSeatToPlayerState(Seat, ReusedPS);

	TestTrue(TEXT("Rebind 后 IsSeated(新PS) 为真"), Room->IsSeated(ReusedPS));
	TestTrue(TEXT("席位对象已改绑"), Room->Seats[Seat].Player.Get() == ReusedPS);
	TestEqual(TEXT("座位号同步"), ReusedPS->SeatIndex, Seat);
	TestTrue(TEXT("按快照恢复分数"), FMath::IsNearlyEqual(ReusedPS->GetScore(), 42.f));
	TestTrue(TEXT("按快照恢复就绪"), ReusedPS->bReady);
	TestFalse(TEXT("复用 PS 不再处于断线"), ReusedPS->bDisconnected);
	TestEqual(TEXT("座位状态保持"), Room->Seats[Seat].State, EMGC_PlayerSlotState::Ready);

	// 重绑后再次 MarkDisconnected → Release 流程可用（审计 BUG-1 后果链"座位永久占用泄漏"的回归防线）
	Room->MarkDisconnected(ReusedPS);
	TestEqual(TEXT("复用 PS 断线后座位状态"), Room->Seats[Seat].State, EMGC_PlayerSlotState::Disconnected);
	Room->ReleaseDisconnectedSeat(Seat);
	TestTrue(TEXT("释放后座位重新可用"), Room->IsSeatFree(Seat));

	// 防御：非法席位号无副作用
	Room->RebindSeatToPlayerState(INDEX_NONE, ReusedPS);
	TestTrue(TEXT("非法席位 Rebind 无副作用"), Room->IsSeatFree(Seat));

	return true;
}

// ---------------- 阶段机迁移守卫（审计 BUG-3） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkPhaseGuardTest,
	"MiniGameCollection.Framework.PhaseGuard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkPhaseGuardTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCPhaseGuardTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	AMGC_RoomState* Room = T.World->SpawnActor<AMGC_RoomState>();
	if (!TestNotNull(TEXT("RoomState"), Room))
	{
		return false;
	}
	Room->InitRoom(2);

	// Lobby → Playing：自由迁移
	Room->SetPhase(EMGC_RoomPhase::Playing);
	TestEqual(TEXT("自由迁移生效"), Room->Phase, EMGC_RoomPhase::Playing);

	// Playing → Finished：合法终态进入
	Room->SetPhase(EMGC_RoomPhase::Finished);
	TestEqual(TEXT("进入 Finished"), Room->Phase, EMGC_RoomPhase::Finished);

	// Finished → Playing：非法回写，被拒绝
	Room->SetPhase(EMGC_RoomPhase::Playing);
	TestEqual(TEXT("Finished 拒绝回写 Playing"), Room->Phase, EMGC_RoomPhase::Finished);

	// Finished → Closed：唯一合法出路
	Room->SetPhase(EMGC_RoomPhase::Closed);
	TestEqual(TEXT("Finished 可关房"), Room->Phase, EMGC_RoomPhase::Closed);

	// Closed：终态拒绝一切迁移（客户端关房信号不可丢失）
	Room->SetPhase(EMGC_RoomPhase::Playing);
	TestEqual(TEXT("Closed 后 SetPhase(Playing) 无效"), Room->Phase, EMGC_RoomPhase::Closed);
	Room->SetPhase(EMGC_RoomPhase::Lobby);
	TestEqual(TEXT("Closed 后 SetPhase(Lobby) 无效"), Room->Phase, EMGC_RoomPhase::Closed);

	// Closed 后结算同样被拒绝
	FMGC_MatchResult Result;
	TestFalse(TEXT("Closed 后拒绝结算"), Room->SettleMatch(Result));
	TestEqual(TEXT("拒绝结算后阶段不变"), Room->Phase, EMGC_RoomPhase::Closed);

	return true;
}

// ---------------- 结算生命周期 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkSettleTest,
	"MiniGameCollection.Framework.Settlement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkSettleTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCSettleTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	AMGC_RoomState* Room = T.World->SpawnActor<AMGC_RoomState>();
	UMGC_TestHook* Hook = NewObject<UMGC_TestHook>();
	if (!TestNotNull(TEXT("RoomState"), Room) || !TestNotNull(TEXT("Hook"), Hook))
	{
		return false;
	}
	Room->OnMatchSettled.AddDynamic(Hook, &UMGC_TestHook::OnSettled);
	Room->InitRoom(2);

	// 大厅阶段直接结算被拒绝
	FMGC_MatchResult Early;
	Early.PlayerResults.Add(FMGC_PlayerResult());
	TestFalse(TEXT("大厅阶段拒绝结算"), Room->SettleMatch(Early));
	TestEqual(TEXT("未触发结算委托"), Hook->SettleCount, 0);

	Room->SetPhase(EMGC_RoomPhase::Playing);

	FMGC_MatchResult Result;
	Result.Outcome = EMGC_MatchOutcome::Completed;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FMGC_PlayerResult Entry;
		Entry.SeatIndex = Index;
		Entry.Score = 10 * (2 - Index);
		Entry.Rank = Index + 1;
		Entry.bWinner = Index == 0;
		Result.PlayerResults.Add(Entry);
	}

	TestTrue(TEXT("比赛中结算成功"), Room->SettleMatch(Result));
	TestEqual(TEXT("进入结算阶段"), Room->Phase, EMGC_RoomPhase::Settling);
	TestEqual(TEXT("结算委托触发"), Hook->SettleCount, 1);
	TestTrue(TEXT("MatchId 已分配"), Room->MatchResult.MatchId >= 1);
	TestEqual(TEXT("结果条目数一致"), Room->MatchResult.PlayerResults.Num(), 2);
	TestEqual(TEXT("服务端 MatchId 单调递增"), Hook->LastMatchId, Room->MatchResult.MatchId);

	// 结算阶段重复结算被拒绝
	TestFalse(TEXT("结算阶段拒绝重复结算"), Room->SettleMatch(Result));

	Room->CloseRoom();
	TestEqual(TEXT("关房后阶段"), Room->Phase, EMGC_RoomPhase::Closed);

	return true;
}

// ---------------- 结算 → 奖励通道 MatchId 贯通（审计 BUG-2，GameMode 级） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkSettleRewardsTest,
	"MiniGameCollection.Framework.SettleRewards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkSettleRewardsTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCSettleRewardsTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	// GameMode 级测试：手动构造房间并经 friend 注入 RoomPtr（不依赖引擎登录流程）
	AMGC_GameModeBase* GM = T.World->SpawnActor<AMGC_GameModeBase>();
	AMGC_RoomState* Room = T.World->SpawnActor<AMGC_RoomState>();
	if (!TestNotNull(TEXT("GameMode"), GM) || !TestNotNull(TEXT("RoomState"), Room))
	{
		return false;
	}
	Room->InitRoom(2);
	GM->RoomPtr = Room;

	AMGC_PlayerStateBase* A = SpawnPS(T.World);
	if (!TestNotNull(TEXT("玩家 A"), A))
	{
		return false;
	}
	Room->AssignSeat(A);
	Room->SetPhase(EMGC_RoomPhase::Playing);

	// OnRewardsRequested 与 OnMatchSettled 委托签名一致（const FMGC_MatchResult&），
	// 复用 TestHook::OnSettled 记录奖励通道收到的结果
	UMGC_TestHook* RewardsHook = NewObject<UMGC_TestHook>();
	if (!TestNotNull(TEXT("RewardsHook"), RewardsHook))
	{
		return false;
	}
	GM->OnRewardsRequested.AddDynamic(RewardsHook, &UMGC_TestHook::OnSettled);

	FMGC_MatchResult Result;
	Result.Outcome = EMGC_MatchOutcome::Completed;
	GM->SettleMatch(Result);

	// 审计 BUG-2：奖励回调必须携带分配过 MatchId 的房间结果，而非 MatchId 恒为 0 的原始入参
	TestTrue(TEXT("OnRewardsRequested 收到 MatchId>0"), RewardsHook->LastMatchId > 0);
	TestEqual(TEXT("奖励通道与房间 MatchId 一致"), RewardsHook->LastMatchId, Room->MatchResult.MatchId);
	TestEqual(TEXT("结算后进入 Finished"), Room->Phase, EMGC_RoomPhase::Finished);

	// 非比赛阶段重复结算被拒：不重复发放奖励、不再次分配 MatchId
	const int64 FirstMatchId = Room->MatchResult.MatchId;
	GM->SettleMatch(Result);
	TestEqual(TEXT("重复结算被拒后 MatchId 不变"), Room->MatchResult.MatchId, FirstMatchId);
	TestEqual(TEXT("奖励仅发放一次"), RewardsHook->SettleCount, 1);

	return true;
}

// ---------------- 新契约：席位断线/释放回调与无人自动中止 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkSeatReleasedTest,
	"MiniGameCollection.Framework.SeatReleasedAbort",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkSeatReleasedTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCSeatReleasedTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	AMGC_GameModeBase* GM = T.World->SpawnActor<AMGC_GameModeBase>();
	AMGC_RoomState* Room = T.World->SpawnActor<AMGC_RoomState>();
	if (!TestNotNull(TEXT("GameMode"), GM) || !TestNotNull(TEXT("RoomState"), Room))
	{
		return false;
	}
	Room->InitRoom(2);
	GM->RoomPtr = Room;

	AMGC_PlayerStateBase* A = SpawnPS(T.World);
	if (!TestNotNull(TEXT("玩家 A"), A))
	{
		return false;
	}
	Room->AssignSeat(A);
	Room->SetPhase(EMGC_RoomPhase::Playing);

	// 仍有在线入座玩家：释放其他座位不触发中止
	GM->HandleSeatReleased(1);
	TestEqual(TEXT("有在线玩家时释放座位不中止"), Room->Phase, EMGC_RoomPhase::Playing);

	// 断线回调默认空实现：不改变阶段
	Room->MarkDisconnected(A);
	GM->HandleSeatDisconnected(A->SeatIndex);
	TestEqual(TEXT("HandleSeatDisconnected 默认不改阶段"), Room->Phase, EMGC_RoomPhase::Playing);

	// 释放唯一在线席位：Playing 且无在线入座玩家 → 自动中止（Aborted 结局）
	GM->HandleSeatReleased(A->SeatIndex);
	TestEqual(TEXT("全员离线自动中止进入 Finished"), Room->Phase, EMGC_RoomPhase::Finished);
	TestTrue(TEXT("结局为 Aborted"), Room->MatchResult.Outcome == EMGC_MatchOutcome::Aborted);
	TestTrue(TEXT("Aborted 结局同样分配 MatchId"), Room->MatchResult.MatchId >= 1);

	return true;
}

// ---------------- 服务端权威倒计时 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkCountdownTest,
	"MiniGameCollection.Framework.Countdown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkCountdownTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCCountdownTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	// 独立 GameState 实例（不进 GameState 槽位，仅驱动计时逻辑）
	AMGC_GameStateBase* GS = T.World->SpawnActor<AMGC_GameStateBase>();
	UMGC_TestHook* Hook = NewObject<UMGC_TestHook>();
	if (!TestNotNull(TEXT("GameState"), GS) || !TestNotNull(TEXT("Hook"), Hook))
	{
		return false;
	}
	GS->OnCountdownFinished.AddDynamic(Hook, &UMGC_TestHook::OnCountdownFinished);

	GS->StartCountdown(5);
	TestEqual(TEXT("初始剩余秒数"), GS->RemainingSeconds, 5);
	TestTrue(TEXT("倒计时激活"), GS->IsCountdownActive());

	GS->HandleCountdownTick();
	GS->HandleCountdownTick();
	TestEqual(TEXT("两次 Tick 后剩余 3"), GS->RemainingSeconds, 3);

	GS->SetCountdownPaused(true);
	GS->HandleCountdownTick();
	TestEqual(TEXT("暂停期间不扣减"), GS->RemainingSeconds, 3);
	GS->SetCountdownPaused(false);

	GS->HandleCountdownTick();
	GS->HandleCountdownTick();
	GS->HandleCountdownTick();
	TestEqual(TEXT("归零"), GS->RemainingSeconds, 0);
	TestFalse(TEXT("倒计时结束"), GS->IsCountdownActive());
	TestEqual(TEXT("归零触发 Finished 委托"), Hook->CountdownFinishedCount, 1);

	// 主动取消不触发 Finished
	GS->StartCountdown(10);
	GS->StopCountdown();
	TestEqual(TEXT("取消后归零"), GS->RemainingSeconds, 0);
	TestEqual(TEXT("取消不触发 Finished"), Hook->CountdownFinishedCount, 1);

	return true;
}

// ---------------- TablePawn 根组件与旋转继承 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_TablePawnHierarchyTest,
	"MiniGameCollection.Framework.TablePawn.HierarchyAndRotation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_TablePawnHierarchyTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCTablePawnTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	AMGC_TablePawn* Pawn = T.World->SpawnActor<AMGC_TablePawn>();
	if (!TestNotNull(TEXT("TablePawn 实例"), Pawn))
	{
		return false;
	}

	// 1. 验证 RootComponent 为 TableRoot 且开启了移动复制
	TestNotNull(TEXT("TableRoot 有效"), Pawn->TableRoot.Get());
	TestEqual(TEXT("RootComponent 应为 TableRoot"), Pawn->GetRootComponent(), static_cast<USceneComponent*>(Pawn->TableRoot.Get()));
	TestTrue(TEXT("Pawn 开启移动复制"), Pawn->IsReplicatingMovement());

	// 2. 验证 Boom 挂载于 TableRoot，并继承 Yaw
	TestNotNull(TEXT("Boom 有效"), Pawn->Boom.Get());
	TestEqual(TEXT("Boom 挂载于 TableRoot"), Pawn->Boom->GetAttachParent(), static_cast<USceneComponent*>(Pawn->TableRoot.Get()));
	TestTrue(TEXT("Boom 开启 bInheritYaw"), Pawn->Boom->bInheritYaw);
	TestFalse(TEXT("Boom 关闭 bInheritPitch"), Pawn->Boom->bInheritPitch);
	TestEqual(TEXT("Boom 初始俯仰角应保持 TablePitch"), Pawn->Boom->GetRelativeRotation().Pitch, static_cast<double>(Pawn->TablePitch));

	// 3. 验证席位水平朝向旋转（如 90 度）不会覆盖 Boom 的相对 TablePitch 俯角
	Pawn->SetActorLocationAndRotation(FVector(100.0, 200.0, 300.0), FRotator(0.0, 90.0, 0.0));
	TestEqual(TEXT("Pawn 世界坐标更新"), Pawn->GetActorLocation(), FVector(100.0, 200.0, 300.0));
	TestEqual(TEXT("Pawn 世界朝向 Yaw 更新为 90"), Pawn->GetActorRotation().Yaw, 90.0);
	TestEqual(TEXT("Boom 相对俯角仍保持 TablePitch"), Pawn->Boom->GetRelativeRotation().Pitch, static_cast<double>(Pawn->TablePitch));
	TestEqual(TEXT("Boom 相对偏航仍为 0"), Pawn->Boom->GetRelativeRotation().Yaw, 0.0);

	// 4. 配置同步（审计 BUG-4）：实例覆盖视角配置后，构建期须同步进 Boom/Camera
	// （SpawnActorDeferred 在 FinishSpawning 前改属性，等价蓝图派生类默认值在构建时生效的路径）
	AMGC_TablePawn* CustomPawn = T.World->SpawnActorDeferred<AMGC_TablePawn>(AMGC_TablePawn::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("定制视角 TablePawn"), CustomPawn))
	{
		return false;
	}
	CustomPawn->ArmLength = 800.f;
	CustomPawn->TablePitch = -30.f;
	CustomPawn->CameraFov = 90.f;
	CustomPawn->FinishSpawning(FTransform::Identity);
	TestEqual(TEXT("覆盖 ArmLength 同步进 Boom"), CustomPawn->Boom->TargetArmLength, 800.f);
	TestEqual(TEXT("覆盖 TablePitch 同步进 Boom"), CustomPawn->Boom->GetRelativeRotation().Pitch, -30.0);
	TestEqual(TEXT("覆盖 CameraFov 同步进 Camera"), CustomPawn->Camera->FieldOfView, 90.f);

	return true;
}

// ---------------- 观战出生点路由（审计 BUG-9，GameMode 级） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkSpectatorStartTest,
	"MiniGameCollection.Framework.SpectatorStart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkSpectatorStartTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCSpectatorStartTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	AMGC_GameModeBase* GM = T.World->SpawnActor<AMGC_GameModeBase>();
	if (!TestNotNull(TEXT("GameMode"), GM))
	{
		return false;
	}

	// 席位出生点 + 两种观战出生点（AMGC_PlayerStart.bSpectatorStart / PlayerStartTag==MGCSpectator）
	AMGC_PlayerStart* SeatStart = T.World->SpawnActor<AMGC_PlayerStart>();
	AMGC_PlayerStart* SpecStart = T.World->SpawnActor<AMGC_PlayerStart>();
	APlayerStart* TaggedStart = T.World->SpawnActor<APlayerStart>();
	if (!TestNotNull(TEXT("席位出生点"), SeatStart) ||
		!TestNotNull(TEXT("观战出生点"), SpecStart) ||
		!TestNotNull(TEXT("标签观战出生点"), TaggedStart))
	{
		return false;
	}
	SeatStart->SeatIndex = 0;
	SpecStart->bSpectatorStart = true;
	TaggedStart->PlayerStartTag = TEXT("MGCSpectator");

	// 无座位玩家（SeatIndex==INDEX_NONE）优先选观战出生点
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	AMGC_PlayerStateBase* PS = SpawnPS(T.World);
	if (!TestNotNull(TEXT("PlayerController"), PC) || !TestNotNull(TEXT("PlayerState"), PS))
	{
		return false;
	}
	PC->PlayerState = PS;
	TestEqual(TEXT("玩家默认无座位"), PS->SeatIndex, INDEX_NONE);

	AActor* Chosen = GM->FindPlayerStart(PC);
	TestTrue(TEXT("观战者选中观战出生点"), Chosen == static_cast<AActor*>(SpecStart) || Chosen == TaggedStart);
	TestFalse(TEXT("观战者不落席位出生点"), Chosen == SeatStart);

	return true;
}

// ---------------- 牌类上下文键位契约（OutPlay 手柄键 FaceButton_Left） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkCardContextTest,
	"MiniGameCollection.Framework.CardContext",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkCardContextTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCCardContextTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	TObjectPtr<UInputAction> OutPlay, OutPass, OutHit, OutStand, OutDouble, OutBid1, OutBid2, OutBid3;
	UInputMappingContext* Context = UMGC_InputLibrary::BuildCardContext(
		T.World, OutPlay, OutPass, OutHit, OutStand, OutDouble, OutBid1, OutBid2, OutBid3);
	if (!TestNotNull(TEXT("IMC_MGCCard"), Context) || !TestNotNull(TEXT("IA_MGCCardPlay"), OutPlay.Get()))
	{
		return false;
	}

	auto HasMapping = [Context](const UInputAction* Action, const FKey& Key)
	{
		if (!Action)
		{
			return false;
		}
		for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
		{
			if (Mapping.Action.Get() == Action && Mapping.Key == Key)
			{
				return true;
			}
		}
		return false;
	};

	// 新契约：OutPlay 手柄键从 FaceButton_Bottom 改为 FaceButton_Left，键盘 SpaceBar 不变
	TestTrue(TEXT("OutPlay 保留键盘 SpaceBar"), HasMapping(OutPlay.Get(), EKeys::SpaceBar));
	TestTrue(TEXT("OutPlay 手柄键为 FaceButton_Left"), HasMapping(OutPlay.Get(), EKeys::Gamepad_FaceButton_Left));
	TestFalse(TEXT("OutPlay 不再占用 FaceButton_Bottom"), HasMapping(OutPlay.Get(), EKeys::Gamepad_FaceButton_Bottom));

	// 其余键位全部不动
	TestTrue(TEXT("OutHit 仍占用 FaceButton_Bottom"), HasMapping(OutHit.Get(), EKeys::Gamepad_FaceButton_Bottom));
	TestTrue(TEXT("OutHit 保留键盘 H"), HasMapping(OutHit.Get(), EKeys::H));
	TestTrue(TEXT("OutPass 仍为 P + FaceButton_Right"), HasMapping(OutPass.Get(), EKeys::P) && HasMapping(OutPass.Get(), EKeys::Gamepad_FaceButton_Right));
	TestTrue(TEXT("OutStand 仍为 S + FaceButton_Right"), HasMapping(OutStand.Get(), EKeys::S) && HasMapping(OutStand.Get(), EKeys::Gamepad_FaceButton_Right));
	TestTrue(TEXT("OutDouble 仍为 D + FaceButton_Top"), HasMapping(OutDouble.Get(), EKeys::D) && HasMapping(OutDouble.Get(), EKeys::Gamepad_FaceButton_Top));
	TestTrue(TEXT("Bid1/2/3 DPad 映射不动"), HasMapping(OutBid1.Get(), EKeys::Gamepad_DPad_Left) && HasMapping(OutBid2.Get(), EKeys::Gamepad_DPad_Down) && HasMapping(OutBid3.Get(), EKeys::Gamepad_DPad_Right));

	return true;
}

// ---------------- 街机感应半径配置同步（审计 BUG-5） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FrameworkArcadeConfigSyncTest,
	"MiniGameCollection.Framework.ArcadeConfigSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FrameworkArcadeConfigSyncTest::RunTest(const FString& Parameters)
{
	FTestWorld T;
	if (!TestTrue(TEXT("测试世界初始化"), T.Init(TEXT("MGCArcadeConfigSyncTestWorld"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { T.Shutdown(); };

	// 实例覆盖 InteractionRadius 后，构建期须同步进感应区球体
	AMGC_Arcade* Arcade = T.World->SpawnActorDeferred<AMGC_Arcade>(AMGC_Arcade::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("Arcade"), Arcade))
	{
		return false;
	}
	Arcade->InteractionRadius = 350.f;
	Arcade->FinishSpawning(FTransform::Identity);
	TestNotNull(TEXT("感应区组件"), Arcade->InteractionZone.Get());
	TestEqual(TEXT("InteractionRadius 同步进感应区"), Arcade->InteractionZone->GetUnscaledSphereRadius(), 350.f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
