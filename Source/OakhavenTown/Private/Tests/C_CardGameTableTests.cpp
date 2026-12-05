// Copyright @Cooker Dev

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/C_CardGameTableActor.h"
#include "Actors/C_SmartFurnitureActors.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/BoxComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Data/GWM_MapDataAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Materials/Material.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Solvers/C_CardGameDDZBotSolver.h"
#include "Types/C_OakhavenTags.h"
#include "UI/EI_PromptUserWidget.h"

namespace
{
	UWorld* CreateTransientCardTestWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(Name));
		if (!IsValid(World)) return nullptr;
		World->InitializeActorsForPlay(FURL());
		return World;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FC_CardGameStrictRealismAndGoldTest,
	"OakhavenTown.CardGame.StrictRealismAndGoldSettlement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FC_CardGameStrictRealismAndGoldTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateTransientCardTestWorld(TEXT("CardGameBJTestWorld"));
	if (!TestNotNull(TEXT("Transient test world created"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AC_CardGameTableActor* Table = World->SpawnActor<AC_CardGameTableActor>(AC_CardGameTableActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	APlayerController* TestPC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	APawn* TestPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FVector(200.0f, 0.0f, 90.0f), FRotator::ZeroRotator, SpawnParams);
	APawn* TestNPC = World->SpawnActor<APawn>(APawn::StaticClass(), FVector(-200.0f, 0.0f, 90.0f), FRotator::ZeroRotator, SpawnParams);

	if (!TestNotNull(TEXT("Table spawned"), Table)
		|| !TestNotNull(TEXT("PC spawned"), TestPC)
		|| !TestNotNull(TEXT("Pawn spawned"), TestPawn)
		|| !TestNotNull(TEXT("NPC spawned"), TestNPC))
	{
		World->DestroyWorld(false);
		return false;
	}

	Table->DealerRevealDelaySeconds = 0.0f;
	TestPC->Possess(TestPawn);

	UNI_InventoryBaseComponent* MainInv = NewObject<UNI_InventoryBaseComponent>(TestPC, TEXT("MainTestInventory"));
	MainInv->RegisterComponent();

	// 1. 三椅几何校验：3 把椅子均匀环绕桌心，均面向桌面中心且两两无碰撞重叠
	const FVector TableCenter = Table->GetActorLocation();
	FTransform Seats[3];
	for (int32 i = 0; i < 3; ++i)
	{
		Seats[i] = Table->GetSeatWorldTransform(i);
		const FVector ToCenter = (TableCenter - Seats[i].GetLocation()).GetSafeNormal2D();
		const FVector Forward2D = Seats[i].GetRotation().GetForwardVector().GetSafeNormal2D();
		TestTrue(*FString::Printf(TEXT("Seat %d faces table center"), i), FVector::DotProduct(Forward2D, ToCenter) > 0.95f);
	}
	TestTrue(TEXT("Seat 0 and Seat 1 separated > 100cm"), FVector::Dist2D(Seats[0].GetLocation(), Seats[1].GetLocation()) > 100.0f);
	TestTrue(TEXT("Seat 1 and Seat 2 separated > 100cm"), FVector::Dist2D(Seats[1].GetLocation(), Seats[2].GetLocation()) > 100.0f);
	TestTrue(TEXT("Seat 0 and Seat 2 separated > 100cm"), FVector::Dist2D(Seats[0].GetLocation(), Seats[2].GetLocation()) > 100.0f);

	// 2. 严格写实校验 A：仅玩家入座进入 WaitingForOpponent，严禁押注
	FText Reason;
	TestTrue(TEXT("Player seats at table"), Table->TrySeatPlayer(TestPC, Reason));
	TestEqual(TEXT("Phase is WaitingForOpponent when NPC absent"), Table->GetSessionPhase(), EC_CardTableSessionPhase::WaitingForOpponent);
	TestFalse(TEXT("Blackjack locked with 1 occupant"), Table->CanPlayBlackjack());
	TestFalse(TEXT("DouDiZhu locked with 1 occupant"), Table->CanPlayDouDiZhu());

	MainInv->AddMoney(100);
	TestFalse(TEXT("Strict realism rejects bet without seated NPC"), Table->ServerPlaceBetAndDeal(TestPC, 10, Reason));
	TestEqual(TEXT("Gold untouched when bet rejected"), MainInv->GetMoney(), 100);

	// 3. 严格写实校验 B：第 1 名 NPC 入座解锁 21 点但仍锁定斗地主
	TestTrue(TEXT("NPC occupies Seat 1"), Table->BeginWorkPostureAtStation(TestNPC));
	TestEqual(TEXT("Phase advances to Betting when 2nd occupant sits"), Table->GetSessionPhase(), EC_CardTableSessionPhase::Betting);
	TestTrue(TEXT("Blackjack unlocked with 2 occupants"), Table->CanPlayBlackjack());
	TestFalse(TEXT("DouDiZhu still locked with 2 occupants"), Table->CanPlayDouDiZhu());
	TestFalse(TEXT("ServerSelectGameType rejects DDZ with only 2 occupants"), Table->ServerSelectGameType(TestPC, EC_CardGameType::DouDiZhu, Reason));

	MainInv->ConsumeMoney(95);
	TestFalse(TEXT("Strict realism rejects bet with insufficient NI gold"), Table->ServerPlaceBetAndDeal(TestPC, 10, Reason));
	TestEqual(TEXT("Gold still 5 after insufficient-gold rejection"), MainInv->GetMoney(), 5);

	// 4. 正常押注、真实扣金与结算返金
	MainInv->AddMoney(95);
	TestTrue(TEXT("Bet 10 succeeds with seated NPC and 100 gold"), Table->ServerPlaceBetAndDeal(TestPC, 10, Reason));
	if (Table->GetSessionPhase() == EC_CardTableSessionPhase::PlayerTurn)
	{
		TestEqual(TEXT("10 gold escrowed on bet"), MainInv->GetMoney(), 90);
		TestTrue(TEXT("PlayerStand completes round"), Table->PlayerStand(TestPawn));
	}
	TestEqual(TEXT("Phase reaches RoundOver after stand"), Table->GetSessionPhase(), EC_CardTableSessionPhase::RoundOver);
	TestEqual(TEXT("NI gold matches 100 + NetDelta after settlement"), MainInv->GetMoney(), 100 + Table->GetLastNetGoldDelta());

	// 5. NPC 中途离席退款保护测试
	TestTrue(TEXT("Prepare next round"), Table->ServerPrepareNextRound(TestPC, Reason));
	for (int32 Attempt = 0; Attempt < 5; ++Attempt)
	{
		if (MainInv->GetMoney() < 10) MainInv->AddMoney(50);
		if (!Table->ServerPlaceBetAndDeal(TestPC, 10, Reason)) break;
		if (Table->GetSessionPhase() == EC_CardTableSessionPhase::PlayerTurn)
		{
			const int32 GoldDuringHand = MainInv->GetMoney();
			Table->EndWorkPostureAtStation(TestNPC);
			TestEqual(TEXT("Escrowed 10 gold refunded when NPC vacates mid-hand"), MainInv->GetMoney(), GoldDuringHand + 10);
			TestEqual(TEXT("Phase returns to WaitingForOpponent"), Table->GetSessionPhase(), EC_CardTableSessionPhase::WaitingForOpponent);
			break;
		}
		Table->ServerPrepareNextRound(TestPC, Reason);
	}

	TestTrue(TEXT("Player leaves table cleanly"), Table->TryLeaveTable(TestPC));
	TestEqual(TEXT("Phase returns to Idle after player leaves"), Table->GetSessionPhase(), EC_CardTableSessionPhase::Idle);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FC_CardGameThreeSeatAndDouDiZhuTest,
	"OakhavenTown.CardGame.ThreeSeatOpponentPickAndDouDiZhu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FC_CardGameThreeSeatAndDouDiZhuTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateTransientCardTestWorld(TEXT("CardGameDDZTestWorld"));
	if (!TestNotNull(TEXT("Transient DDZ test world created"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AC_CardGameTableActor* Table = World->SpawnActor<AC_CardGameTableActor>(AC_CardGameTableActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	APlayerController* TestPC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	APawn* TestPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FVector(200.0f, 0.0f, 90.0f), FRotator::ZeroRotator, SpawnParams);
	APawn* NpcLeft = World->SpawnActor<APawn>(APawn::StaticClass(), FVector(-150.0f, 150.0f, 90.0f), FRotator::ZeroRotator, SpawnParams);
	APawn* NpcRight = World->SpawnActor<APawn>(APawn::StaticClass(), FVector(-150.0f, -150.0f, 90.0f), FRotator::ZeroRotator, SpawnParams);

	if (!TestNotNull(TEXT("Table"), Table) || !TestNotNull(TEXT("PC"), TestPC) || !TestNotNull(TEXT("Pawn"), TestPawn)
		|| !TestNotNull(TEXT("NpcLeft"), NpcLeft) || !TestNotNull(TEXT("NpcRight"), NpcRight))
	{
		World->DestroyWorld(false);
		return false;
	}

	Table->SetPropStyle(EC_CardTablePropStyle::WoodenTable);
	Table->DealerRevealDelaySeconds = 0.0f;
	Table->DDZBotThinkDelaySeconds = 0.0f;
	TestPC->Possess(TestPawn);

	UNI_InventoryBaseComponent* MainInv = NewObject<UNI_InventoryBaseComponent>(TestPC, TEXT("MainDDZInventory"));
	MainInv->RegisterComponent();
	MainInv->AddMoney(500);

	// 1. 三人依次入座：1 人等待 -> 2 人解锁 21 点 -> 3 人齐席解锁斗地主与自由挑对手
	FText Reason;
	TestTrue(TEXT("Player seats Seat 0"), Table->TrySeatPlayer(TestPC, Reason));
	TestTrue(TEXT("NpcLeft seats Seat 1"), Table->OccupyStation(NpcLeft));
	TestFalse(TEXT("Station still open for 2nd NPC"), Table->IsStationOccupied());
	TestTrue(TEXT("NpcRight seats Seat 2"), Table->OccupyStation(NpcRight));
	TestTrue(TEXT("Station now full with 2 NPCs"), Table->IsStationOccupied());
	TestEqual(TEXT("Occupied seat count is 3"), Table->GetOccupiedSeatCount(), 3);
	TestTrue(TEXT("DouDiZhu unlocked at 3 occupants"), Table->CanPlayDouDiZhu());

	// 2. 3 人玩 21 点自由挑选对手（左席 1 <-> 右席 2）
	TestTrue(TEXT("Pick Right Opponent Seat 2 for Blackjack"), Table->ServerSelectBlackjackOpponentSeat(TestPC, 2, Reason));
	TestEqual(TEXT("Blackjack opponent is Seat 2"), Table->GetBlackjackOpponentSeatIndex(), 2);
	TestEqual(TEXT("Seated opponent actor matches NpcRight"), Table->GetSeatedOpponentActor(), static_cast<AActor*>(NpcRight));

	TestTrue(TEXT("Pick Left Opponent Seat 1 for Blackjack"), Table->ServerSelectBlackjackOpponentSeat(TestPC, 1, Reason));
	TestEqual(TEXT("Blackjack opponent is Seat 1"), Table->GetBlackjackOpponentSeatIndex(), 1);
	TestEqual(TEXT("Seated opponent actor matches NpcLeft"), Table->GetSeatedOpponentActor(), static_cast<AActor*>(NpcLeft));

	// 3. 切换至斗地主玩法并检验金币底分门槛（< BaseStake*2 拒绝）
	TestTrue(TEXT("Switch table game type to DouDiZhu"), Table->ServerSelectGameType(TestPC, EC_CardGameType::DouDiZhu, Reason));
	TestEqual(TEXT("Active game type is DouDiZhu"), Table->GetActiveGameType(), EC_CardGameType::DouDiZhu);

	MainInv->ConsumeMoney(495); // 仅剩 5 金 < 10*2=20
	TestFalse(TEXT("DDZ rejects stake 10 when gold=5 < 20"), Table->ServerStartDDZMatch(TestPC, 10, Reason));
	MainInv->AddMoney(495); // 恢复 500 金

	// 4. 开启完整一局 3 人斗地主：叫分 → 翻底牌 → Hint 求解器与 NPC Bot 协作打完全局 → 权威 NI 金币结算
	const int32 GoldBeforeDDZ = MainInv->GetMoney();
	TestTrue(TEXT("Start DDZ match with base stake 10"), Table->ServerStartDDZMatch(TestPC, 10, Reason));
	TestTrue(TEXT("DDZ match active"), Table->IsMatchActive());

	// 叫分阶段底牌严格保密
	if (Table->GetDDZPublicSnapshot().Phase == EMGC_DDZPhase::Bidding)
	{
		TestEqual(TEXT("Bottom cards hidden during bidding"), Table->GetDDZPublicSnapshot().RevealedBottomCards.Num(), 0);
	}

	// 玩家侧全程通过合法叫分 + ComputeDDZHintCandidatesForLocalHand（同客户端零泄露接口）打完一整局
	int32 SafetySteps = 0;
	while (Table->IsMatchActive() && SafetySteps < 120)
	{
		++SafetySteps;
		const FC_DDZPublicSnapshot& Pub = Table->GetDDZPublicSnapshot();
		const int32 MySeat = Table->GetSeatIndexForActor(TestPC);
		if (Pub.CurrentTurnSeat != MySeat)
		{
			AddError(TEXT("Expected turn to belong to human seat when DDZBotThinkDelaySeconds==0"));
			break;
		}

		if (Pub.Phase == EMGC_DDZPhase::Bidding)
		{
			const int32 BidVal = (Pub.CurrentBid < 3) ? (Pub.CurrentBid + 1) : 0;
			TestTrue(TEXT("Human DDZ bid succeeds"), Table->ServerDDZBid(TestPC, BidVal, Reason));
		}
		else if (Pub.Phase == EMGC_DDZPhase::Playing)
		{
			TestEqual(TEXT("3 bottom cards revealed once playing"), Pub.RevealedBottomCards.Num(), 3);
			FC_DDZPrivateHandSnapshot MyHand;
			TestTrue(TEXT("Server builds private hand for human"), Table->BuildServerDDZPrivateHand(MySeat, MyHand));

			TArray<TArray<int32>> Hints;
			const bool bHasHint = Table->ComputeDDZHintCandidatesForLocalHand(MySeat, MyHand, Hints);
			if (bHasHint && !Hints.IsEmpty())
			{
				TestTrue(TEXT("Human plays first hinted legal combo"), Table->ServerDDZPlayCards(TestPC, Hints[0], Reason));
			}
			else
			{
				TestTrue(TEXT("Human passes when no legal beat exists"), Table->ServerDDZPass(TestPC, Reason));
			}
		}
	}

	TestFalse(TEXT("DDZ match completed within bounded turns"), Table->IsMatchActive());
	TestEqual(TEXT("DDZ reached RoundOver phase"), Table->GetSessionPhase(), EC_CardTableSessionPhase::RoundOver);

	const FC_CardTableSeatState* PlayerSeatState = Table->GetSeatState(0);
	TestNotNull(TEXT("Player seat state valid"), PlayerSeatState);
	if (PlayerSeatState)
	{
		TestEqual(TEXT("NI gold matches GoldBeforeDDZ + LastNetGoldDelta"), MainInv->GetMoney(), GoldBeforeDDZ + PlayerSeatState->LastNetGoldDelta);
		TestTrue(TEXT("Winner/loser net gold delta is non-zero"), PlayerSeatState->LastNetGoldDelta != 0);
	}

	// 5. 下一局准备与离桌清理
	TestTrue(TEXT("Prepare next DDZ round succeeds"), Table->ServerPrepareNextRound(TestPC, Reason));
	TestEqual(TEXT("Back to Betting phase"), Table->GetSessionPhase(), EC_CardTableSessionPhase::Betting);

	// NPC 离席退回 2 人时自动回切 21 点
	Table->VacateStation(NpcRight);
	TestEqual(TEXT("Occupied count drops to 2"), Table->GetOccupiedSeatCount(), 2);
	TestEqual(TEXT("Auto falls back to Blackjack when < 3 occupants"), Table->GetActiveGameType(), EC_CardGameType::Blackjack);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FC_WindowShutterAndSitAnimTest,
	"OakhavenTown.CardGame.WindowShutterClearanceAndSeatedAnim",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FC_WindowShutterAndSitAnimTest::RunTest(const FString& Parameters)
{
	// 1. 验证 AC_SmartWindowActor 开窗状态左右窗扇相对墙体（SM_Window_Wall 半厚 ~18.68cm）零穿模
	UWorld* World = CreateTransientCardTestWorld(TEXT("WindowShutterClearanceTestWorld"));
	if (!TestNotNull(TEXT("Transient test world created"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AC_SmartWindowActor* WindowActor = World->SpawnActor<AC_SmartWindowActor>(AC_SmartWindowActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("SmartWindow spawned"), WindowActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	WindowActor->SetWindowOpenAuthoritative(true);
	for (int32 Step = 0; Step < 20; ++Step)
	{
		WindowActor->Tick(0.1f);
	}

	TArray<UStaticMeshComponent*> ShutterMeshes;
	WindowActor->GetComponents<UStaticMeshComponent>(ShutterMeshes);
	TestEqual(TEXT("SmartWindow has 2 shutter meshes"), ShutterMeshes.Num(), 2);

	const float WallOuterFaceY = 18.68f;
	for (UStaticMeshComponent* ShutterComp : ShutterMeshes)
	{
		if (!IsValid(ShutterComp) || !IsValid(ShutterComp->GetStaticMesh())) continue;
		const FBox LocalBox = ShutterComp->GetStaticMesh()->GetBoundingBox();
		const FTransform CompToWindow = ShutterComp->GetComponentTransform().GetRelativeTransform(WindowActor->GetActorTransform());
		FVector Corners[8];
		LocalBox.GetVertices(Corners);
		for (int32 c = 0; c < 8; ++c)
		{
			const FVector P = CompToWindow.TransformPosition(Corners[c]);
			// 凡是超出窗洞净宽 [-HalfOpeningWidth, +HalfOpeningWidth] 的窗扇顶点，必须严格位于外墙面之外（无穿墙）
			if (FMath::Abs(P.X) > WindowActor->HalfOpeningWidth + 0.5f)
			{
				TestTrue(
					*FString::Printf(TEXT("%s corner %d outside opening clears exterior wall (Y=%.2f >= %.2f)"), *ShutterComp->GetName(), c, P.Y, WallOuterFaceY),
					P.Y >= WallOuterFaceY - 0.1f);
			}
		}
	}

	// 2. 验证坐姿动画 AS_Sit_02 / AS_Sit_01 与玩家（GASP SKM_Manny_Simple）及男女城镇 NPC 骨架兼容且 GASP 具备 FullBody 槽位
	UAnimSequence* Sit02 = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/FreeAnimationLibrary/Animations/Update_2/Chair/AS_Sit_02.AS_Sit_02"));
	UAnimSequence* Sit01 = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/FreeAnimationLibrary/Animations/Update_2/Chair/AS_Sit_01.AS_Sit_01"));
	USkeletalMesh* PlayerMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/GASP/GASP/Characters/UE5_Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	USkeletalMesh* MaleNpcMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Polyart/ModularStylizedChars/Meshes/SkeletalMeshes/Characters/SK_Garret_FullBody.SK_Garret_FullBody"));
	USkeletalMesh* FemaleNpcMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Polyart/ModularStylizedChars/Meshes/SkeletalMeshes/Characters/SK_Elara_FullBody.SK_Elara_FullBody"));

	TestNotNull(TEXT("AS_Sit_02 loaded"), Sit02);
	TestNotNull(TEXT("AS_Sit_01 loaded"), Sit01);
	TestNotNull(TEXT("Player SKM_Manny_Simple loaded"), PlayerMesh);
	TestNotNull(TEXT("Male NPC SK_Garret_FullBody loaded"), MaleNpcMesh);
	TestNotNull(TEXT("Female NPC SK_Elara_FullBody loaded"), FemaleNpcMesh);

	if (Sit02 && Sit02->GetSkeleton() && PlayerMesh && MaleNpcMesh && FemaleNpcMesh)
	{
		TestTrue(TEXT("AS_Sit_02 compatible with Player SKM_Manny_Simple"), Sit02->GetSkeleton()->IsCompatibleMesh(PlayerMesh));
		TestTrue(TEXT("AS_Sit_02 compatible with Male NPC SK_Garret_FullBody"), Sit02->GetSkeleton()->IsCompatibleMesh(MaleNpcMesh));
		TestTrue(TEXT("AS_Sit_02 compatible with Female NPC SK_Elara_FullBody"), Sit02->GetSkeleton()->IsCompatibleMesh(FemaleNpcMesh));
		TestTrue(TEXT("Player skeleton exposes FullBody slot after GASP IK"), PlayerMesh->GetSkeleton() && PlayerMesh->GetSkeleton()->ContainsSlotName(TEXT("FullBody")));
		TestTrue(TEXT("Polyart NPC skeleton exposes FullBody slot after ControlRig IK"), MaleNpcMesh->GetSkeleton() && MaleNpcMesh->GetSkeleton()->ContainsSlotName(TEXT("FullBody")));
	}
	if (Sit01 && Sit01->GetSkeleton() && PlayerMesh && MaleNpcMesh && FemaleNpcMesh)
	{
		TestTrue(TEXT("AS_Sit_01 compatible with Player SKM_Manny_Simple"), Sit01->GetSkeleton()->IsCompatibleMesh(PlayerMesh));
		TestTrue(TEXT("AS_Sit_01 compatible with Male NPC SK_Garret_FullBody"), Sit01->GetSkeleton()->IsCompatibleMesh(MaleNpcMesh));
		TestTrue(TEXT("AS_Sit_01 compatible with Female NPC SK_Elara_FullBody"), Sit01->GetSkeleton()->IsCompatibleMesh(FemaleNpcMesh));
	}

	// 3. 验证 3D 扑克牌主材质启用 Masked 模式（消除透明圆角白边）
	UMaterial* CardMat = LoadObject<UMaterial>(nullptr, TEXT("/Game/0_Cooker/OakhavenTown/Materials/M_OakhavenPlayingCard.M_OakhavenPlayingCard"));
	TestNotNull(TEXT("M_OakhavenPlayingCard loaded"), CardMat);
	if (CardMat)
	{
		TestEqual(TEXT("M_OakhavenPlayingCard uses BLEND_Masked for clean rounded corners"), CardMat->BlendMode, BLEND_Masked);
	}

	// 4. 验证木椅贴地射线严格忽略已入座的 Pawn 胶囊体（不因 NPC 站在 Seat 1 而把椅子抬飞 +45cm）
	AC_CardGameTableActor* GroundTable = World->SpawnActor<AC_CardGameTableActor>(
		AC_CardGameTableActor::StaticClass(), FVector(500.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	if (TestNotNull(TEXT("Ground test CardTable spawned"), GroundTable))
	{
		GroundTable->SetPropStyle(EC_CardTablePropStyle::WoodenTable);
		const FTransform BaselineSeat1 = GroundTable->GetSeatWorldTransform(1);
		ACharacter* BlockingNPC = World->SpawnActor<ACharacter>(
			ACharacter::StaticClass(), BaselineSeat1.GetLocation(), BaselineSeat1.Rotator(), SpawnParams);
		if (TestNotNull(TEXT("Blocking NPC spawned at Seat 1"), BlockingNPC))
		{
			GroundTable->PersistentSeatedNPCs.Add(BlockingNPC);
			GroundTable->SetPropStyle(EC_CardTablePropStyle::WoodenTable);
			const FTransform AfterSeat1 = GroundTable->GetSeatWorldTransform(1);
			TestTrue(
				*FString::Printf(TEXT("Seat 1 Z must NOT float up when NPC Pawn occupies Seat 1 (Before=%.1f, After=%.1f)"),
					BaselineSeat1.GetLocation().Z, AfterSeat1.GetLocation().Z),
				FMath::IsNearlyEqual(BaselineSeat1.GetLocation().Z, AfterSeat1.GetLocation().Z, 1.0f));
		}
	}

	// 5. 验证橡木港 GWM 专属大地图配置完好且完整覆盖全镇 14 栋房屋与 H12 玩家小屋
	UGWM_MapDataAsset* OakhavenMap = LoadObject<UGWM_MapDataAsset>(
		nullptr, TEXT("/Game/0_Cooker/OakhavenTown/Data/Map/DA_GWM_OakhavenTown.DA_GWM_OakhavenTown"));
	if (TestNotNull(TEXT("DA_GWM_OakhavenTown loaded"), OakhavenMap))
	{
		TestTrue(TEXT("DA_GWM_OakhavenTown has at least 1 map tile"), OakhavenMap->MapTiles.Num() >= 1);
		if (OakhavenMap->MapTiles.Num() >= 1)
		{
			UTexture2D* MapTex = OakhavenMap->MapTiles[0].TileTexture.LoadSynchronous();
			TestNotNull(TEXT("T_GWM_OakhavenTown_Map texture loaded"), MapTex);
			TestFalse(TEXT("Primary Oakhaven tile is not locked behind demo fog"), OakhavenMap->MapTiles[0].RegionTag.IsValid());
		}

		const FVector2D C = OakhavenMap->GlobalMapBounds.Center;
		const FVector2D E = OakhavenMap->GlobalMapBounds.Extent;
		const FVector2D H12World(-1956.0f, -10988.0f);
		const float H12U = (H12World.X - (C.X - E.X)) / (2.0f * E.X);
		const float H12V = (H12World.Y - (C.Y - E.Y)) / (2.0f * E.Y);
		TestTrue(
			*FString::Printf(TEXT("H12 Player Home falls cleanly inside DA_GWM_OakhavenTown bounds (UV=%.3f,%.3f)"), H12U, H12V),
			H12U > 0.05f && H12U < 0.95f && H12V > 0.05f && H12V < 0.95f);
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FC_SmartWindowInteractiveVaultTest,
	"OakhavenTown.Window.InteractiveVaultAndDualOptions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FC_SmartWindowInteractiveVaultTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateTransientCardTestWorld(TEXT("SmartWindowInteractiveVaultTestWorld"));
	if (!TestNotNull(TEXT("Transient test world created"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AC_SmartWindowActor* WindowActor = World->SpawnActor<AC_SmartWindowActor>(
		AC_SmartWindowActor::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("SmartWindow spawned"), WindowActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	UEI_InteractableComponent* Interactable = WindowActor->FindComponentByClass<UEI_InteractableComponent>();
	UBoxComponent* SillBox = nullptr;
	TArray<UBoxComponent*> Boxes;
	WindowActor->GetComponents<UBoxComponent>(Boxes);
	for (UBoxComponent* Box : Boxes)
	{
		if (IsValid(Box) && Box->GetName().Contains(TEXT("WindowSillTraversalBox")))
		{
			SillBox = Box;
			break;
		}
	}

	if (!TestNotNull(TEXT("SmartWindow has EI_InteractableComponent"), Interactable) ||
		!TestNotNull(TEXT("SmartWindow has WindowSillTraversalBox"), SillBox))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 1. 关窗状态：仅暴露单一打开选项，禁用空格/跑动翻越，且拒绝交互式翻越
	TestFalse(TEXT("Window starts closed"), WindowActor->bIsOpen);
	TestEqual(TEXT("Closed window has 0 secondary EI options"), Interactable->GetInteractableData().InteractionOptions.Num(), 0);
	TestEqual(TEXT("Closed window prompt is 打开窗户"), Interactable->GetEffectiveDisplayText().ToString(), FString(TEXT("打开窗户")));
	TestEqual(TEXT("Closed window sill ignores GASP TraversalBlock channel"),
		SillBox->GetCollisionResponseToChannel(ECC_GameTraceChannel1), ECR_Ignore);
	TestTrue(TEXT("Closed window sill carries GASP Banned tag"), SillBox->ComponentTags.Contains(FName(TEXT("Banned"))));

	APawn* DummyPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FVector(0.0f, 95.0f, 90.0f), FRotator::ZeroRotator, SpawnParams);
	TestFalse(TEXT("Closed window rejects TryVaultWindowAuthoritative"), WindowActor->TryVaultWindowAuthoritative(DummyPawn));

	// 2. 开窗状态：同时存在 开关窗（主选项）+ 翻越窗户（子选项 Action_WindowVault），且空格/跑动翻越保持禁用
	WindowActor->SetWindowOpenAuthoritative(true);
	TestTrue(TEXT("Window is now open"), WindowActor->bIsOpen);
	TestEqual(TEXT("Open window sill STILL ignores GASP TraversalBlock channel (no running vault)"),
		SillBox->GetCollisionResponseToChannel(ECC_GameTraceChannel1), ECR_Ignore);
	TestTrue(TEXT("Open window sill STILL carries GASP Banned tag"), SillBox->ComponentTags.Contains(FName(TEXT("Banned"))));
	TestTrue(TEXT("Open window sill retains GASP_WindowTraversal tag for interactive wall-ignore"),
		SillBox->ComponentTags.Contains(FName(TEXT("GASP_WindowTraversal"))));

	const FEI_InteractableData& OpenData = Interactable->GetInteractableData();
	TestEqual(TEXT("Open window primary prompt is 关闭窗户"), OpenData.DisplayText.ToString(), FString(TEXT("关闭窗户")));
	TestEqual(TEXT("Open window exposes 1 secondary EI option (total 2 modes)"), OpenData.InteractionOptions.Num(), 1);
	if (OpenData.InteractionOptions.Num() == 1)
	{
		TestEqual(TEXT("Secondary option tag is Action_WindowVault"),
			OpenData.InteractionOptions[0].OptionTag, OakhavenTags::Action_WindowVault.GetTag());
		TestEqual(TEXT("Secondary option text is 翻越窗户"),
			OpenData.InteractionOptions[0].DisplayText.ToString(), FString(TEXT("翻越窗户")));
	}

	// 3. 验证 EI 选项切换驱动 GetEffectiveDisplayText 实时切换，且关窗自动复位
	Interactable->SetActiveInteractionOptionTag(OakhavenTags::Action_WindowVault);
	TestEqual(TEXT("Switched option displays 翻越窗户"), Interactable->GetEffectiveDisplayText().ToString(), FString(TEXT("翻越窗户")));
	Interactable->SetActiveInteractionOptionTag(FGameplayTag());
	TestEqual(TEXT("Primary option displays 关闭窗户"), Interactable->GetEffectiveDisplayText().ToString(), FString(TEXT("关闭窗户")));

	Interactable->SetActiveInteractionOptionTag(OakhavenTags::Action_WindowVault);
	WindowActor->SetWindowOpenAuthoritative(false);
	TestEqual(TEXT("Closing window removes secondary options"), Interactable->GetInteractableData().InteractionOptions.Num(), 0);
	TestFalse(TEXT("Closing window clears ActiveInteractionOptionTag"), Interactable->GetActiveInteractionOptionTag().IsValid());
	TestEqual(TEXT("Closing window restores primary display to 打开窗户"), Interactable->GetEffectiveDisplayText().ToString(), FString(TEXT("打开窗户")));

	// 4. 验证静止翻越蒙太奇资产存在且与玩家骨架兼容
	UAnimMontage* StandHurdle = LoadObject<UAnimMontage>(
		nullptr, TEXT("/GASP/GASP/Characters/UE5_Mannequins/Animations/Traversal/Hurdle/AM_M_Neutral_Traversal_Hurdle_1_0_stand_F_V2_Lfoot.AM_M_Neutral_Traversal_Hurdle_1_0_stand_F_V2_Lfoot"));
	USkeletalMesh* PlayerMesh = LoadObject<USkeletalMesh>(
		nullptr, TEXT("/GASP/GASP/Characters/UE5_Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	TestNotNull(TEXT("Standing hurdle montage loaded"), StandHurdle);
	if (StandHurdle && StandHurdle->GetSkeleton() && PlayerMesh)
	{
		TestTrue(TEXT("Standing hurdle montage compatible with player SKM_Manny_Simple"),
			StandHurdle->GetSkeleton()->IsCompatibleMesh(PlayerMesh));
	}

	// 5. 验证 EI 提示控件实时响应门/窗状态切换与滚轮多选项切换
	UEI_PromptUserWidget* PromptWidget = NewObject<UEI_PromptUserWidget>(World);
	if (TestNotNull(TEXT("PromptWidget created"), PromptWidget))
	{
		PromptWidget->DisplayText = NewObject<UTextBlock>(PromptWidget);
		PromptWidget->Tooltip = NewObject<UTextBlock>(PromptWidget);

		// 5a. 房门开关实时刷新（开门 -> 关门 -> 开门）
		AC_SmartDoorActor* DoorActor = World->SpawnActor<AC_SmartDoorActor>(
			AC_SmartDoorActor::StaticClass(), FVector(300.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
		UEI_InteractableComponent* DoorEI = IsValid(DoorActor) ? DoorActor->FindComponentByClass<UEI_InteractableComponent>() : nullptr;
		if (TestNotNull(TEXT("DoorActor has EI component"), DoorEI))
		{
			DoorEI->InitializeInteractionPromptWidget(PromptWidget, nullptr);
			TestEqual(TEXT("Door prompt starts as 开门"), PromptWidget->DisplayText->GetText().ToString(), FString(TEXT("开门")));

			DoorActor->SetDoorOpenAuthoritative(true);
			TestEqual(TEXT("Door prompt updates live to 关门 after open"), PromptWidget->DisplayText->GetText().ToString(), FString(TEXT("关门")));

			DoorActor->SetDoorOpenAuthoritative(false);
			TestEqual(TEXT("Door prompt updates live back to 开门 after close"), PromptWidget->DisplayText->GetText().ToString(), FString(TEXT("开门")));
		}

		// 5b. 窗户开合 + 滚轮切选项实时刷新（打开窗户 -> 关闭窗户 <-> 翻越窗户）
		Interactable->InitializeInteractionPromptWidget(PromptWidget, nullptr);
		TestEqual(TEXT("Closed window widget text is 打开窗户"), PromptWidget->DisplayText->GetText().ToString(), FString(TEXT("打开窗户")));

		WindowActor->SetWindowOpenAuthoritative(true);
		TestEqual(TEXT("Open window widget text updates live to 关闭窗户"), PromptWidget->DisplayText->GetText().ToString(), FString(TEXT("关闭窗户")));
		TestTrue(TEXT("Open window tooltip highlights active 关闭窗户 option"),
			PromptWidget->Tooltip->GetText().ToString().Contains(TEXT("[▶ 关闭窗户]")));

		Interactable->SetActiveInteractionOptionTag(OakhavenTags::Action_WindowVault);
		Interactable->RefreshInteractionPromptWidget(PromptWidget);
		TestEqual(TEXT("Option cycle updates widget DisplayText live to 翻越窗户"), PromptWidget->DisplayText->GetText().ToString(), FString(TEXT("翻越窗户")));
		TestTrue(TEXT("Option cycle updates widget Tooltip live to highlight 翻越窗户"),
			PromptWidget->Tooltip->GetText().ToString().Contains(TEXT("[▶ 翻越窗户]")));

		Interactable->SetActiveInteractionOptionTag(FGameplayTag());
		Interactable->RefreshInteractionPromptWidget(PromptWidget);
		TestEqual(TEXT("Option cycle back updates widget DisplayText live to 关闭窗户"), PromptWidget->DisplayText->GetText().ToString(), FString(TEXT("关闭窗户")));
	}

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
