// Copyright @Xilan

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Misc/ScopeExit.h"
#include "SaveGame/SDQ_SaveGame.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Types/SDQ_DynamicQuestTypes.h"

namespace SDQ_DynamicQuestTestUtils
{
	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	static FSDQ_DynamicQuestPublishRequest MakeValidNoticeBoardRequest(
		const FString& Title,
		int32 RewardGold = 180,
		int32 Qty = 3,
		ESDQ_DynamicQuestCategory Category = ESDQ_DynamicQuestCategory::ItemDelivery)
	{
		FSDQ_DynamicQuestPublishRequest Req;
		Req.Title = Title;
		Req.Description = TEXT("Acquire fresh goods and bring them back to the issuer.");
		Req.Category = Category;
		Req.Visibility = ESDQ_DynamicQuestVisibility::NoticeBoardPublic;
		Req.BoardId = TEXT("TownNoticeBoard_01");
		Req.ObjectiveItemQuery = TEXT("Apple");
		Req.RequiredQuantity = Qty;
		Req.PromisedRewardGold = RewardGold;
		return Req;
	}
}

// =================================================================================================
// TEST 1: Native Dynamic Quest Board Lifecycle, Anti-Spam Caps, Host Settlement Hook & Bounty Revoke
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_DynamicQuest_BoardLifecycleAntiSpamAndRevokeTest,
	"SimpleDialogue_Quest.DynamicQuest.BoardLifecycleAntiSpamAndRevoke",
	SDQ_DynamicQuestTestUtils::TestFlags)

bool FSDQ_DynamicQuest_BoardLifecycleAntiSpamAndRevokeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace SDQ_DynamicQuestTestUtils;

	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocated"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQ_DynamicQuestBoardLifecycleWorld"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("Standalone World created"), World)) return false;

	AGameStateBase* GS = World->SpawnActor<AGameStateBase>();
	if (!TestNotNull(TEXT("GameState spawned"), GS)) return false;
	GS->SetRole(ROLE_Authority);
	World->SetGameState(GS);

	USDQ_WorldQuestComponent* WQC = NewObject<USDQ_WorldQuestComponent>(GS);
	if (!TestNotNull(TEXT("WorldQuestComponent created"), WQC)) return false;
	WQC->RegisterComponent();
	GS->AddOwnedComponent(WQC);

	TestEqual(TEXT("USDQ_WorldQuestComponent::Get resolves GameState component"), USDQ_WorldQuestComponent::Get(World), WQC);

	int32 PublishedCallbackCount = 0;
	int32 ChangedNativeCallbackCount = 0;
	int32 StateChangedCallbackCount = 0;
	WQC->OnDynamicQuestPublishedNative.AddLambda([&PublishedCallbackCount](const FSDQ_DynamicQuestEntry&) { ++PublishedCallbackCount; });
	WQC->OnDynamicQuestsChangedNative.AddLambda([&ChangedNativeCallbackCount](const FGuid&) { ++ChangedNativeCallbackCount; });
	WQC->OnDynamicQuestStateChangedNative.AddLambda([&StateChangedCallbackCount](const FSDQ_DynamicQuestEntry&, ESDQ_DynamicQuestStatus, ESDQ_DynamicQuestStatus) { ++StateChangedCallbackCount; });

	// 1. Reject malformed requests (empty title / out-of-bounds reward)
	{
		FSDQ_DynamicQuestPublishRequest BadReq = MakeValidNoticeBoardRequest(TEXT("   "), 100);
		FGuid BadId;
		FString BadErr;
		TestFalse(TEXT("Empty title request rejected"),
			WQC->PublishDynamicQuest(BadReq, TEXT("NPC_IssuerA"), FText::FromString(TEXT("IssuerA")), false, 8.0, BadId, BadErr));
		TestFalse(TEXT("Invalid request produces non-empty error"), BadErr.IsEmpty());

		FSDQ_DynamicQuestPublishRequest OverGoldReq = MakeValidNoticeBoardRequest(TEXT("Overpriced"), FSDQ_DynamicQuestLimits::MaxPromisedRewardGold + 500);
		TestFalse(TEXT("Reward > MaxPromisedRewardGold rejected"),
			WQC->PublishDynamicQuest(OverGoldReq, TEXT("NPC_IssuerA"), FText::FromString(TEXT("IssuerA")), false, 8.0, BadId, BadErr));
	}

	// 2. Publish valid public Notice Board quest
	FGuid DeliveryQuestId;
	FString PublishErr;
	const FSDQ_DynamicQuestPublishRequest DeliveryReq = MakeValidNoticeBoardRequest(TEXT("Collect Three Apples"), 180, 3);
	TestTrue(TEXT("Valid NoticeBoardPublic quest published"),
		WQC->PublishDynamicQuest(DeliveryReq, TEXT("NPC_IssuerA"), FText::FromString(TEXT("IssuerA")), false, 8.5, DeliveryQuestId, PublishErr));
	TestTrue(TEXT("Published quest has valid GUID"), DeliveryQuestId.IsValid());
	TestEqual(TEXT("OnDynamicQuestPublishedNative fired once"), PublishedCallbackCount, 1);
	TestTrue(TEXT("OnDynamicQuestsChangedNative fired"), ChangedNativeCallbackCount >= 1);

	// 3. Self-accept MUST be forbidden
	FString AcceptErr;
	TestFalse(TEXT("Issuer cannot accept own dynamic quest"),
		WQC->AcceptDynamicQuest(DeliveryQuestId, TEXT("NPC_IssuerA"), FText::FromString(TEXT("IssuerA")), false, AcceptErr));

	// 4. DirectOffer target isolation (wrong assignee rejected, intended assignee accepted, visibility filtered)
	FSDQ_DynamicQuestPublishRequest DirectReq = MakeValidNoticeBoardRequest(TEXT("Private Delivery"), 90, 1, ESDQ_DynamicQuestCategory::SocialOrIntel);
	DirectReq.Visibility = ESDQ_DynamicQuestVisibility::DirectOffer;
	DirectReq.DirectOfferTargetEntityId = TEXT("NPC_TargetA");
	FGuid DirectQuestId;
	TestTrue(TEXT("DirectOffer quest published"),
		WQC->PublishDynamicQuest(DirectReq, TEXT("NPC_IssuerA"), FText::FromString(TEXT("IssuerA")), false, 8.6, DirectQuestId, PublishErr));

	FSDQ_DynamicQuestQueryFilter WrongVisFilter;
	WrongVisFilter.VisibleToEntityId = TEXT("NPC_WrongB");
	const TArray<FSDQ_DynamicQuestEntry> VisibleToWrong = WQC->QueryDynamicQuests(WrongVisFilter);
	TestFalse(TEXT("DirectOffer hidden from unrelated entity NPC_WrongB"),
		VisibleToWrong.ContainsByPredicate([&](const FSDQ_DynamicQuestEntry& E) { return E.DynamicQuestId == DirectQuestId; }));

	FSDQ_DynamicQuestQueryFilter TargetVisFilter;
	TargetVisFilter.VisibleToEntityId = TEXT("NPC_TargetA");
	const TArray<FSDQ_DynamicQuestEntry> VisibleToTarget = WQC->QueryDynamicQuests(TargetVisFilter);
	TestTrue(TEXT("DirectOffer visible to intended target NPC_TargetA"),
		VisibleToTarget.ContainsByPredicate([&](const FSDQ_DynamicQuestEntry& E) { return E.DynamicQuestId == DirectQuestId; }));

	TestFalse(TEXT("Unrelated NPC_WrongB rejected from DirectOffer"),
		WQC->AcceptDynamicQuest(DirectQuestId, TEXT("NPC_WrongB"), FText::FromString(TEXT("WrongB")), false, AcceptErr));
	TestTrue(TEXT("Intended target NPC_TargetA accepts DirectOffer"),
		WQC->AcceptDynamicQuest(DirectQuestId, TEXT("NPC_TargetA"), FText::FromString(TEXT("TargetA")), false, AcceptErr));

	// 5. Progress update -> auto ReadyToTurnIn + Host Turn-In Settlement Hook (Reject -> Approve with Partial Gold + Debt Fallback)
	TestTrue(TEXT("NPC_Worker accepts public DeliveryQuest"),
		WQC->AcceptDynamicQuest(DeliveryQuestId, TEXT("NPC_Worker"), FText::FromString(TEXT("Worker")), false, AcceptErr));

	FString ProgErr;
	TestTrue(TEXT("Progress +2 updates CurrentProgress to 2"),
		WQC->UpdateDynamicQuestProgress(DeliveryQuestId, 2, TEXT("Picked 2"), false, ProgErr));
	FSDQ_DynamicQuestEntry Snap;
	TestTrue(TEXT("DeliveryQuest stays Accepted at 2/3"),
		WQC->FindDynamicQuest(DeliveryQuestId, Snap) && Snap.CurrentProgress == 2 && Snap.Status == ESDQ_DynamicQuestStatus::Accepted);

	TestTrue(TEXT("Progress +1 auto-promotes to ReadyToTurnIn at 3/3"),
		WQC->UpdateDynamicQuestProgress(DeliveryQuestId, 1, TEXT("Picked 3rd"), false, ProgErr));
	TestTrue(TEXT("DeliveryQuest promoted to ReadyToTurnIn"),
		WQC->FindDynamicQuest(DeliveryQuestId, Snap) && Snap.CurrentProgress == 3 && Snap.Status == ESDQ_DynamicQuestStatus::ReadyToTurnIn);

	WQC->OnDynamicQuestTurnInSettlementNative.BindLambda(
		[](const FSDQ_DynamicQuestEntry&, AActor*, FName) -> FSDQ_DynamicQuestSettlementResult
		{
			return FSDQ_DynamicQuestSettlementResult::MakeRejected(TEXT("MissingRequiredItems"), TEXT("Need 3 Apples"));
		});
	FSDQ_DynamicQuestSettlementResult RejectedSettle;
	TestFalse(TEXT("Turn-in rejected by host hook keeps quest open"),
		WQC->RequestTurnInDynamicQuest(DeliveryQuestId, nullptr, TEXT("NPC_Worker"), RejectedSettle));
	TestEqual(TEXT("Rejected settlement preserves ErrorCode"), RejectedSettle.ErrorCode, FString(TEXT("MissingRequiredItems")));
	TestTrue(TEXT("Quest stays ReadyToTurnIn after host rejection"),
		WQC->FindDynamicQuest(DeliveryQuestId, Snap) && Snap.Status == ESDQ_DynamicQuestStatus::ReadyToTurnIn);

	WQC->OnDynamicQuestTurnInSettlementNative.BindLambda(
		[](const FSDQ_DynamicQuestEntry&, AActor*, FName) -> FSDQ_DynamicQuestSettlementResult
		{
			return FSDQ_DynamicQuestSettlementResult::MakeApproved(60, 120, TEXT("Paid 60g + 120g SimGAS Debt"));
		});
	FSDQ_DynamicQuestSettlementResult ApprovedSettle;
	TestTrue(TEXT("Turn-in approved by host hook completes quest"),
		WQC->RequestTurnInDynamicQuest(DeliveryQuestId, nullptr, TEXT("NPC_Worker"), ApprovedSettle));
	TestEqual(TEXT("Approved PaidGold == 60"), ApprovedSettle.PaidGold, 60);
	TestEqual(TEXT("Approved ConvertedDebtGold == 120"), ApprovedSettle.ConvertedDebtGold, 120);
	TestTrue(TEXT("Quest transitioned to Completed"),
		WQC->FindDynamicQuest(DeliveryQuestId, Snap) && Snap.Status == ESDQ_DynamicQuestStatus::Completed);
	TestTrue(TEXT("OnDynamicQuestStateChangedNative fired during lifecycle"), StateChangedCallbackCount >= 2);
	WQC->OnDynamicQuestTurnInSettlementNative.Unbind();

	// 6. Abandon reopens public board quest; Issuer cancel marks Cancelled
	FGuid ReopenQuestId;
	TestTrue(TEXT("Publish reopenable board quest"),
		WQC->PublishDynamicQuest(MakeValidNoticeBoardRequest(TEXT("Chop Firewood"), 50, 2), TEXT("NPC_IssuerB"), FText::FromString(TEXT("IssuerB")), false, 9.0, ReopenQuestId, PublishErr));
	TestTrue(TEXT("Worker accepts reopenable quest"),
		WQC->AcceptDynamicQuest(ReopenQuestId, TEXT("NPC_Worker"), FText::FromString(TEXT("Worker")), false, AcceptErr));

	ESDQ_DynamicQuestStatus CancelResultStatus = ESDQ_DynamicQuestStatus::Failed;
	FString CancelErr;
	TestTrue(TEXT("Assignee abandons public board quest"),
		WQC->CancelOrAbandonDynamicQuest(ReopenQuestId, TEXT("NPC_Worker"), TEXT("Too busy"), CancelResultStatus, CancelErr));
	TestEqual(TEXT("Abandoned public quest reopens to Open"), CancelResultStatus, ESDQ_DynamicQuestStatus::Open);
	TestTrue(TEXT("Reopened quest cleared AssigneeEntityId"),
		WQC->FindDynamicQuest(ReopenQuestId, Snap) && Snap.Status == ESDQ_DynamicQuestStatus::Open && Snap.AssigneeEntityId.IsNone());

	TestTrue(TEXT("Issuer cancels own open quest"),
		WQC->CancelOrAbandonDynamicQuest(ReopenQuestId, TEXT("NPC_IssuerB"), TEXT("No longer needed"), CancelResultStatus, CancelErr));
	TestEqual(TEXT("Cancelled quest reaches Cancelled status"), CancelResultStatus, ESDQ_DynamicQuestStatus::Cancelled);

	// 7. Anti-spam cap: MaxOpenQuestsPerIssuer (5) enforced strictly
	for (int32 Idx = 0; Idx < FSDQ_DynamicQuestLimits::MaxOpenQuestsPerIssuer; ++Idx)
	{
		FGuid SpamId;
		FString SpamErr;
		const bool bPublished = WQC->PublishDynamicQuest(
			MakeValidNoticeBoardRequest(FString::Printf(TEXT("SpamQuest_%d"), Idx), 20, 1),
			TEXT("NPC_Spammer"),
			FText::FromString(TEXT("Spammer")),
			false,
			10.0,
			SpamId,
			SpamErr);
		TestTrue(FString::Printf(TEXT("Issuer open quest #%d allowed within cap"), Idx + 1), bPublished);
	}
	{
		FGuid ExcessId;
		FString ExcessErr;
		TestFalse(TEXT("6th open quest from same issuer rejected by anti-spam cap"),
			WQC->PublishDynamicQuest(
				MakeValidNoticeBoardRequest(TEXT("SpamQuest_Overflow"), 20, 1),
				TEXT("NPC_Spammer"),
				FText::FromString(TEXT("Spammer")),
				false,
				10.0,
				ExcessId,
				ExcessErr));
		TestFalse(TEXT("Anti-spam rejection sets error message"), ExcessErr.IsEmpty());
	}

	// 8. Official Town Bounty + RevokeBountiesForTarget + ExpireOverdueDynamicQuests
	FSDQ_DynamicQuestPublishRequest BountyReq;
	BountyReq.Title = TEXT("Wanted: Suspect X");
	BountyReq.Description = TEXT("Subdue or report Suspect X for theft.");
	BountyReq.Category = ESDQ_DynamicQuestCategory::BountyWanted;
	BountyReq.Visibility = ESDQ_DynamicQuestVisibility::NoticeBoardPublic;
	BountyReq.BoardId = TEXT("TownNoticeBoard_01");
	BountyReq.ObjectiveTargetEntityId = TEXT("NPC_SuspectX");
	BountyReq.PromisedRewardGold = 250;
	BountyReq.bIsOfficialTownBounty = true;
	BountyReq.BountyCrimeReason = TEXT("ShopTheft");

	FGuid BountyQuestId;
	TestTrue(TEXT("Official Town Bounty published"),
		WQC->PublishDynamicQuest(BountyReq, TEXT("NPC_GuardRoderick"), FText::FromString(TEXT("Roderick")), false, 11.0, BountyQuestId, PublishErr));

	FSDQ_DynamicQuestPublishRequest ExpiringReq = MakeValidNoticeBoardRequest(TEXT("Timed Errand"), 40, 1);
	ExpiringReq.DeadlineSimTimeHours = 12.0;
	FGuid ExpiringQuestId;
	TestTrue(TEXT("Timed quest with deadline 12.0h published"),
		WQC->PublishDynamicQuest(ExpiringReq, TEXT("NPC_IssuerC"), FText::FromString(TEXT("IssuerC")), false, 11.0, ExpiringQuestId, PublishErr));

	TArray<FGuid> RevokedIds;
	const int32 RevokedCount = WQC->RevokeBountiesForTarget(TEXT("NPC_SuspectX"), FGuid(), TEXT("FinePaid"), RevokedIds);
	TestEqual(TEXT("RevokeBountiesForTarget revoked 1 active bounty"), RevokedCount, 1);
	TestTrue(TEXT("RevokedIds contains BountyQuestId"), RevokedIds.Contains(BountyQuestId));
	TestTrue(TEXT("Revoked bounty marked Cancelled"),
		WQC->FindDynamicQuest(BountyQuestId, Snap) && Snap.Status == ESDQ_DynamicQuestStatus::Cancelled);
	TestTrue(TEXT("Non-bounty timed quest unaffected by RevokeBountiesForTarget"),
		WQC->FindDynamicQuest(ExpiringQuestId, Snap) && Snap.Status == ESDQ_DynamicQuestStatus::Open);

	const int32 ExpiredCount = WQC->ExpireOverdueDynamicQuests(13.0);
	TestTrue(TEXT("ExpireOverdueDynamicQuests expired timed quest past 12.0h"), ExpiredCount >= 1);
	TestTrue(TEXT("Timed quest transitioned to Expired"),
		WQC->FindDynamicQuest(ExpiringQuestId, Snap) && Snap.Status == ESDQ_DynamicQuestStatus::Expired);

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 2: Player Validated Server RPCs, Anti-Bounty-Forgery, Tracking & SaveGame v7 Round-Trip
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_DynamicQuest_PlayerRPCsTrackingAndSaveGameV7Test,
	"SimpleDialogue_Quest.DynamicQuest.PlayerRPCsTrackingAndSaveGameV7",
	SDQ_DynamicQuestTestUtils::TestFlags)

bool FSDQ_DynamicQuest_PlayerRPCsTrackingAndSaveGameV7Test::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace SDQ_DynamicQuestTestUtils;

	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocated"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQ_DynamicQuestSaveV7World"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	USDQ_NarrativeSubsystem* NarrativeSub = GameInstance->GetSubsystem<USDQ_NarrativeSubsystem>();
	if (!TestNotNull(TEXT("NarrativeSubsystem exists"), NarrativeSub)) return false;

	AGameStateBase* GS = World->SpawnActor<AGameStateBase>();
	if (!TestNotNull(TEXT("GameState spawned"), GS)) return false;
	GS->SetRole(ROLE_Authority);
	World->SetGameState(GS);

	USDQ_WorldQuestComponent* WQC = NewObject<USDQ_WorldQuestComponent>(GS);
	if (!TestNotNull(TEXT("WorldQuestComponent created"), WQC)) return false;
	WQC->RegisterComponent();
	GS->AddOwnedComponent(WQC);

	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PlayerController spawned"), PC)) return false;
	PC->SetRole(ROLE_Authority);

	APlayerState* PS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PlayerState spawned"), PS)) return false;
	PS->SetRole(ROLE_Authority);
	PC->PlayerState = PS;

	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(PS);
	if (!TestNotNull(TEXT("PlayerQuestComponent created"), PQC)) return false;
	PQC->RegisterComponent();
	PS->AddOwnedComponent(PQC);

	bool bSawFeedbackFailure = false;
	bool bSawTrackedChangedNative = false;
	PQC->OnDynamicQuestActionFeedbackNative.AddLambda(
		[&bSawFeedbackFailure](const FGuid&, bool bSuccess, const FString&)
		{
			if (!bSuccess) bSawFeedbackFailure = true;
		});
	PQC->OnTrackedDynamicQuestChangedNative.AddLambda(
		[&bSawTrackedChangedNative](const FGuid& TrackedId)
		{
			if (TrackedId.IsValid()) bSawTrackedChangedNative = true;
		});

	// 1. Security guard: Player MUST NOT forge official Town Bounties via Server RPC
	{
		FSDQ_DynamicQuestPublishRequest ForgedBounty;
		ForgedBounty.Title = TEXT("Forged Official Bounty");
		ForgedBounty.Description = TEXT("Player attempting to forge official town bounty.");
		ForgedBounty.Category = ESDQ_DynamicQuestCategory::BountyWanted;
		ForgedBounty.Visibility = ESDQ_DynamicQuestVisibility::NoticeBoardPublic;
		ForgedBounty.BoardId = TEXT("TownNoticeBoard_01");
		ForgedBounty.ObjectiveTargetEntityId = TEXT("NPC_Innocent");
		ForgedBounty.PromisedRewardGold = 400;
		ForgedBounty.bIsOfficialTownBounty = true;

		PQC->RequestPublishDynamicQuest(ForgedBounty);

		FSDQ_DynamicQuestQueryFilter BountyFilter;
		BountyFilter.bOfficialBountiesOnly = true;
		TestEqual(TEXT("Player forged official bounty rejected (0 bounties created)"),
			WQC->QueryDynamicQuests(BountyFilter).Num(), 0);
		TestTrue(TEXT("Rejection feedback fired via OnDynamicQuestActionFeedbackNative"), bSawFeedbackFailure);
	}

	// Advance world clock past RPC rate limit before next Player RPC
	World->Tick(LEVELTICK_All, 0.6f);

	// 2. Player publishes legitimate public ItemDelivery quest via Server RPC
	const FSDQ_DynamicQuestPublishRequest PlayerReq = MakeValidNoticeBoardRequest(TEXT("Player Wants Fresh Bread"), 150, 4);
	PQC->RequestPublishDynamicQuest(PlayerReq);

	FSDQ_DynamicQuestQueryFilter BoardFilter;
	BoardFilter.BoardId = TEXT("TownNoticeBoard_01");
	const TArray<FSDQ_DynamicQuestEntry> BoardQuestsAfterPlayer = WQC->QueryDynamicQuests(BoardFilter);
	TestEqual(TEXT("Player published 1 valid public quest onto TownNoticeBoard_01"), BoardQuestsAfterPlayer.Num(), 1);
	const bool bPlayerQuestFieldsOk = BoardQuestsAfterPlayer.Num() == 1
		&& BoardQuestsAfterPlayer[0].bIssuerIsPlayer
		&& BoardQuestsAfterPlayer[0].PromisedRewardGold == 150
		&& BoardQuestsAfterPlayer[0].Title == TEXT("Player Wants Fresh Bread");
	TestTrue(TEXT("Player-authored quest recorded bIssuerIsPlayer=true and reward=150g"), bPlayerQuestFieldsOk);

	// 3. NPC posts a public quest; Player accepts & tracks it via RPCs
	FGuid NPCQuestId;
	FString PublishErr;
	TestTrue(TEXT("NPC publishes public quest"),
		WQC->PublishDynamicQuest(
			MakeValidNoticeBoardRequest(TEXT("Merchant Needs Apples"), 120, 2),
			TEXT("NPC_Merchant"),
			FText::FromString(TEXT("Merchant")),
			false,
			10.0,
			NPCQuestId,
			PublishErr));

	World->Tick(LEVELTICK_All, 0.6f);
	PQC->RequestAcceptDynamicQuest(NPCQuestId);
	World->Tick(LEVELTICK_All, 0.6f);
	PQC->SetTrackedDynamicQuest(NPCQuestId);

	FSDQ_DynamicQuestEntry AcceptedEntry;
	TestTrue(TEXT("Player accepted NPC quest via RPC"),
		WQC->FindDynamicQuest(NPCQuestId, AcceptedEntry)
		&& AcceptedEntry.Status == ESDQ_DynamicQuestStatus::Accepted
		&& AcceptedEntry.bAssigneeIsPlayer);
	TestEqual(TEXT("Player TrackedDynamicQuestGuid matches accepted NPC quest"), PQC->GetTrackedDynamicQuestGuid(), NPCQuestId);
	TestTrue(TEXT("OnTrackedDynamicQuestChangedNative fired"), bSawTrackedChangedNative);

	// 4. SaveGame v7 (ESDQSaveVersion::DynamicQuestBoard) round-trip
	USDQ_SaveGame* SaveObj = NewObject<USDQ_SaveGame>(GameInstance);
	if (!TestNotNull(TEXT("USDQ_SaveGame allocated"), SaveObj)) return false;

	NarrativeSub->SaveNarrativeState(SaveObj, PC);
	TestTrue(TEXT("SaveVersion >= ESDQSaveVersion::DynamicQuestBoard (7)"),
		SaveObj->SaveVersion >= ESDQSaveVersion::DynamicQuestBoard);
	TestEqual(TEXT("SaveObj captured both dynamic quests"), SaveObj->DynamicQuests.Num(), 2);

	bool bSavedTrackedGuidFound = false;
	for (const TPair<FString, FSDQ_PlayerSaveData>& Pair : SaveObj->PlayerQuestData)
	{
		if (Pair.Value.TrackedDynamicQuestGuid == NPCQuestId)
		{
			bSavedTrackedGuidFound = true;
			break;
		}
	}
	TestTrue(TEXT("SaveObj->PlayerQuestData captured TrackedDynamicQuestGuid"), bSavedTrackedGuidFound);

	// Wipe live state completely, then restore via LoadNarrativeState
	WQC->ClearAllDynamicQuests();
	PQC->RestoreTrackedDynamicQuestGuid(FGuid());
	NarrativeSub->ClearCachedNarrativeState();

	TestEqual(TEXT("DynamicQuests cleared before load"), WQC->GetAllDynamicQuests().Num(), 0);
	TestFalse(TEXT("TrackedDynamicQuestGuid cleared before load"), PQC->GetTrackedDynamicQuestGuid().IsValid());

	TestTrue(TEXT("LoadNarrativeState v7 succeeds"), NarrativeSub->LoadNarrativeState(SaveObj, PC));
	TestEqual(TEXT("Both dynamic quests restored from SaveGame v7"), WQC->GetAllDynamicQuests().Num(), 2);

	FSDQ_DynamicQuestEntry RestoredNPCQuest;
	TestTrue(TEXT("Restored NPC quest retains Accepted status, reward=120g & bAssigneeIsPlayer=true"),
		WQC->FindDynamicQuest(NPCQuestId, RestoredNPCQuest)
		&& RestoredNPCQuest.Status == ESDQ_DynamicQuestStatus::Accepted
		&& RestoredNPCQuest.PromisedRewardGold == 120
		&& RestoredNPCQuest.bAssigneeIsPlayer);
	TestEqual(TEXT("TrackedDynamicQuestGuid restored from SaveGame v7"), PQC->GetTrackedDynamicQuestGuid(), NPCQuestId);

	// 5. Legacy v6 SaveGame backward compatibility (must load cleanly without crash)
	USDQ_SaveGame* LegacyV6Save = NewObject<USDQ_SaveGame>(GameInstance);
	LegacyV6Save->SaveVersion = ESDQSaveVersion::ResilientQuestSave;
	LegacyV6Save->DynamicQuests.Empty();
	TestTrue(TEXT("Legacy v6 SaveGame loads cleanly without crash"), NarrativeSub->LoadNarrativeState(LegacyV6Save, PC));

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
