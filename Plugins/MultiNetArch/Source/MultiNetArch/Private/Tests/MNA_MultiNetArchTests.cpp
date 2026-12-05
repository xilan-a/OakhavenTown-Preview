// Copyright Cooker Team. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Tests/MNA_TestFixtures.h"
#include "Types/MNA_Tags.h"
#include "Types/MNA_ChatTypes.h"
#include "Types/MNA_SessionTypes.h"
#include "SaveGame/MNA_SaveGame.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Moderation/MNA_ChatModerationLibrary.h"
#include "Subsystems/MNA_IdentitySubsystem.h"
#include "Subsystems/MNA_NetDiagnosticsWorldSubsystem.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Subsystems/MNA_SaveGameSubsystem.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "UI/MNA_ChatMessageEntryWidget.h"
#include "UI/MNA_ChatWidget.h"
#include "UI/MNA_ScoreboardWidget.h"
#include "UI/MNA_MandatoryVoteWidget.h"
#include "UI/MNA_HostAdminWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ContentWidget.h"
#include "Components/HorizontalBox.h"
#include "Components/PanelWidget.h"
#include "Components/VerticalBox.h"
#include "Components/TextBlock.h"
#include "Components/ScrollBox.h"
#include "Components/EditableTextBox.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "Misc/ScopeExit.h"
#include "OnlineSessionSettings.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"
#include "UObject/UnrealType.h"
#include <limits>

namespace MNA_CoreTests_Private
{
	UButton* FindFirstButtonRecursive(UWidget* RootWidget)
	{
		if (!RootWidget) return nullptr;
		if (UButton* DirectBtn = Cast<UButton>(RootWidget)) return DirectBtn;
		if (const UContentWidget* ContentWidget = Cast<UContentWidget>(RootWidget))
		{
			if (UButton* InnerBtn = FindFirstButtonRecursive(ContentWidget->GetContent())) return InnerBtn;
		}
		if (const UPanelWidget* Panel = Cast<UPanelWidget>(RootWidget))
		{
			const int32 ChildCount = Panel->GetChildrenCount();
			for (int32 i = 0; i < ChildCount; ++i)
			{
				if (UButton* Found = FindFirstButtonRecursive(Panel->GetChildAt(i))) return Found;
			}
		}
		return nullptr;
	}

	int32 GetHostAdminProxyArrayCount(UMNA_HostAdminWidget* AdminWidget, FName PropertyName)
	{
		if (!AdminWidget) return -1;
		FArrayProperty* ArrProp = FindFProperty<FArrayProperty>(UMNA_HostAdminWidget::StaticClass(), PropertyName);
		if (!ArrProp) return -1;
		FScriptArrayHelper Helper(ArrProp, ArrProp->ContainerPtrToValuePtr<void>(AdminWidget));
		return Helper.Num();
	}

	UMNA_HostAdminRowActionProxy* GetFirstHostAdminProxy(UMNA_HostAdminWidget* AdminWidget, FName PropertyName)
	{
		if (!AdminWidget) return nullptr;
		FArrayProperty* ArrProp = FindFProperty<FArrayProperty>(UMNA_HostAdminWidget::StaticClass(), PropertyName);
		if (!ArrProp) return nullptr;
		FScriptArrayHelper Helper(ArrProp, ArrProp->ContainerPtrToValuePtr<void>(AdminWidget));
		if (Helper.Num() <= 0) return nullptr;
		FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(ArrProp->Inner);
		if (!ObjProp) return nullptr;
		return Cast<UMNA_HostAdminRowActionProxy>(ObjProp->GetObjectPropertyValue(Helper.GetRawPtr(0)));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_IdentityIsolationAndTokenTest,
	"MultiNetArch.Identity.IsolationSanitizeAndToken",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_IdentityIsolationAndTokenTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedIniValueBackup GuidIniBackup(TEXT("MultiNetArch.Identity"), TEXT("ClientPermanentGuid"), GGameUserSettingsIni);
	MNA_TestFixtures::FMNA_ScopedIniValueBackup NickIniBackup(TEXT("MultiNetArch.Identity"), TEXT("ClientNickname"), GGameUserSettingsIni);

	// 1. Base permanent GUID generation (32 hex digits when newly generated, or 36 chars when migrated from legacy [CookerIdentity])
	const FString BaseGuid = UMNA_IdentityLibrary::GetOrCreateLocalClientPermanentGuid();
	TestFalse(TEXT("Base permanent GUID must not be empty"), BaseGuid.IsEmpty());
	TestTrue(TEXT("Base permanent GUID should be 32 or 36 characters"), BaseGuid.Len() == 32 || BaseGuid.Len() == 36);

	// 2. Deterministic PIE/Multi-Instance GUID isolation (Bug #4 fix)
	const FString Inst0 = UMNA_IdentityLibrary::DeriveInstanceGuid(BaseGuid, 0);
	const FString Inst1 = UMNA_IdentityLibrary::DeriveInstanceGuid(BaseGuid, 1);
	const FString Inst2 = UMNA_IdentityLibrary::DeriveInstanceGuid(BaseGuid, 2);
	const FString Inst1Repeat = UMNA_IdentityLibrary::DeriveInstanceGuid(BaseGuid, 1);

	TestEqual(TEXT("Instance 0 returns base GUID unchanged"), Inst0, BaseGuid);
	TestNotEqual(TEXT("Instance 1 derived GUID must differ from BaseGuid"), Inst1, BaseGuid);
	TestNotEqual(TEXT("Instance 2 derived GUID must differ from Instance 1"), Inst2, Inst1);
	TestEqual(TEXT("Instance 1 derived GUID must be deterministic across calls"), Inst1, Inst1Repeat);

	// 3. Nickname sanitization (strips URL delimiters & control characters)
	const FString DirtyNick = TEXT("  Chef?Evil=1&Hack\r\n  ");
	const FString CleanNick = UMNA_IdentityLibrary::SanitizePlayerNickname(DirtyNick);
	TestFalse(TEXT("Sanitized nickname must not contain '?'"), CleanNick.Contains(TEXT("?")));
	TestFalse(TEXT("Sanitized nickname must not contain '&'"), CleanNick.Contains(TEXT("&")));
	TestFalse(TEXT("Sanitized nickname must not contain '='"), CleanNick.Contains(TEXT("=")));
	TestEqual(TEXT("Sanitized nickname expected value"), CleanNick, TEXT("ChefEvil1Hack"));

	// 4. Legacy offline token helper self-consistency (note: PreLogin uses server-issued CSPRNG tokens, never offline CRC32)
	const FString ValidToken = UMNA_IdentitySubsystem::ComputeIdentityToken(BaseGuid);
	TestFalse(TEXT("Computed identity token must not be empty"), ValidToken.IsEmpty());
	TestTrue(TEXT("Valid token must pass verification"), UMNA_IdentitySubsystem::VerifyIdentityToken(BaseGuid, ValidToken));
	TestFalse(TEXT("Tampered token must fail verification"), UMNA_IdentitySubsystem::VerifyIdentityToken(BaseGuid, TEXT("DEADBEEF")));
	TestFalse(TEXT("Mismatched StableId must fail verification"), UMNA_IdentitySubsystem::VerifyIdentityToken(Inst1, ValidToken));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_SessionPreLoginReconnectTest,
	"MultiNetArch.Session.PreLoginAndReconnectWhitelist",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_SessionPreLoginReconnectTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	if (!Fixture.IsValid()) return false;

	UMNA_SessionSubsystem* SessionSub = Fixture.GetSessionSubsystem();
	TestNotNull(TEXT("SessionSubsystem retrieved from initialized GameInstance"), SessionSub);
	if (!SessionSub) return false;

	const FString PlayerA_StableId = TEXT("11112222333344445555666677778888");
	const FString PlayerA_OldNullId = TEXT("NullSessionId_Old_01");
	const FString PlayerA_NewNullIdOnReconnect = TEXT("NullSessionId_New_99");
	const FString PlayerA_ServerToken = SessionSub->IssueReconnectToken_Authority(PlayerA_StableId);
	TestFalse(TEXT("Server-issued reconnect token must not be empty"), PlayerA_ServerToken.IsEmpty());

	// Before match lock: anyone not banned is allowed
	TestTrue(TEXT("PreLogin allowed while in open lobby"),
		SessionSub->IsPreLoginAllowed(PlayerA_OldNullId, TEXT("")));

	// Lock match roster with PlayerA's StableId and old NullId
	TArray<FString> InitialRoster = { PlayerA_StableId, PlayerA_OldNullId };
	SessionSub->BeginMatchLockRoster(InitialRoster);

	// 1. Direct UniqueId match succeeds
	TestTrue(TEXT("PreLogin allowed when UniqueId matches locked roster"),
		SessionSub->IsPreLoginAllowed(PlayerA_OldNullId, TEXT("")));

	// 2. LAN/NullSubsystem Reconnect: UniqueId changed, URL Options carries server-issued ?StableId=&?MNAToken=
	const FString ReconnectOptions = FString::Printf(TEXT("?StableId=%s?MNAToken=%s"), *PlayerA_StableId, *PlayerA_ServerToken);
	TestTrue(TEXT("PreLogin allowed on LAN/NullSubsystem reconnect via server-issued ?StableId= token"),
		SessionSub->IsPreLoginAllowed(PlayerA_NewNullIdOnReconnect, ReconnectOptions));

	// 3. Spoofed StableId with offline-computed token, invalid token, or missing token is rejected
	const FString OfflineForgedOptions = FString::Printf(TEXT("?StableId=%s?MNAToken=%s"),
		*PlayerA_StableId, *UMNA_IdentitySubsystem::ComputeIdentityToken(PlayerA_StableId));
	TestFalse(TEXT("PreLogin rejected when ?StableId= presents offline-computed token instead of server token"),
		SessionSub->IsPreLoginAllowed(PlayerA_NewNullIdOnReconnect, OfflineForgedOptions));

	const FString SpoofOptions = FString::Printf(TEXT("?StableId=%s?MNAToken=BADTOKEN"), *PlayerA_StableId);
	TestFalse(TEXT("PreLogin rejected when ?StableId= has invalid token"),
		SessionSub->IsPreLoginAllowed(PlayerA_NewNullIdOnReconnect, SpoofOptions));

	const FString MissingTokenOptions = FString::Printf(TEXT("?StableId=%s"), *PlayerA_StableId);
	TestFalse(TEXT("PreLogin rejected when ?StableId= omits ?MNAToken="),
		SessionSub->IsPreLoginAllowed(PlayerA_NewNullIdOnReconnect, MissingTokenOptions));

	// 4. Stranger not in whitelist is rejected during active match (even if server issued a token for another reason)
	const FString StrangerId = TEXT("99998888777766665555444433332222");
	const FString StrangerToken = SessionSub->IssueReconnectToken_Authority(StrangerId);
	const FString StrangerOptions = FString::Printf(TEXT("?StableId=%s?MNAToken=%s"), *StrangerId, *StrangerToken);
	TestFalse(TEXT("PreLogin rejected for non-whitelisted player during active match"),
		SessionSub->IsPreLoginAllowed(TEXT("StrangerUniqueId"), StrangerOptions));

	// 5. Banned player is rejected even after unlocking match roster (and ban revokes issued reconnect token)
	SessionSub->EndMatchUnlockRoster();
	SessionSub->BanFromCurrentSession(PlayerA_StableId);
	TestFalse(TEXT("Banned player is rejected by StableId"),
		SessionSub->IsPreLoginAllowed(PlayerA_NewNullIdOnReconnect, ReconnectOptions));

	// 6. Room password is enforced using salted BLAKE3 verification (raw password passes; legacy hash / wrong password rejected)
	SessionSub->UnbanFromCurrentSession(PlayerA_StableId);
	SessionSub->SetActiveRoomPassword(TEXT("SecretRoom123"));
	TestTrue(TEXT("HasActivePassword is true after SetActiveRoomPassword"), SessionSub->HasActivePassword());
	TestFalse(TEXT("Password-protected empty lobby rejects join without ?MNAPwd="),
		SessionSub->IsPreLoginAllowed(TEXT("GuestUniqueId"), TEXT("")));
	TestFalse(TEXT("Password-protected empty lobby rejects join with wrong ?MNAPwd="),
		SessionSub->IsPreLoginAllowed(TEXT("GuestUniqueId"), TEXT("?MNAPwd=WRONGPWD")));

	const FString LegacyPwdHash = UMNA_SessionSubsystem::ComputePasswordHash(TEXT("SecretRoom123"));
	TestFalse(TEXT("Password-protected lobby rejects legacy static ComputePasswordHash (anti Pass-the-Hash)"),
		SessionSub->IsPreLoginAllowed(TEXT("GuestUniqueId"), FString::Printf(TEXT("?MNAPwd=%s"), *LegacyPwdHash)));

	TestTrue(TEXT("Password-protected empty lobby accepts join with matching raw ?MNAPwd="),
		SessionSub->IsPreLoginAllowed(TEXT("GuestUniqueId"), TEXT("?MNAPwd=SecretRoom123")));
	SessionSub->SetActiveRoomPassword(TEXT(""));
	TestFalse(TEXT("HasActivePassword is false after clearing password"), SessionSub->HasActivePassword());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ChatFastArrayRingAndRateLimitTest,
	"MultiNetArch.Chat.FastArrayRingSingleBroadcastAndRateLimit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ChatFastArrayRingAndRateLimitTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;

	// 1. Verify single-broadcast guarantee (Bug #1 fix) and ring-buffer slot replacement without RemoveAt(0) (Bug #2 fix)
	FMNA_ChatMessageArray RingArray;
	TArray<int64> ReceivedSeqIds;
	TArray<FString> ReceivedContents;

	RingArray.OnNativeMessageAdded.AddLambda([&ReceivedSeqIds, &ReceivedContents](const FMNA_ChatMessageItem& Item)
	{
		ReceivedSeqIds.Add(Item.SequenceId);
		ReceivedContents.Add(Item.MessageContent);
	});

	const int32 TestCapacity = 3;
	RingArray.AddMessage_Authority(TEXT("ID_1"), TEXT("A"), TEXT("Msg1"), EMNA_ChatMessageType::Player, MNA_Tags::Chat_Channel_Global, TestCapacity);
	RingArray.AddMessage_Authority(TEXT("ID_1"), TEXT("A"), TEXT("Msg2"), EMNA_ChatMessageType::Player, MNA_Tags::Chat_Channel_Global, TestCapacity);
	RingArray.AddMessage_Authority(TEXT("ID_1"), TEXT("A"), TEXT("Msg3"), EMNA_ChatMessageType::Player, MNA_Tags::Chat_Channel_Global, TestCapacity);
	if (RingArray.Items.Num() == 3)
	{
		RingArray.Items[0].ReplicationID = 101;
		RingArray.Items[1].ReplicationID = 102;
		RingArray.Items[2].ReplicationID = 103;
	}
	RingArray.AddMessage_Authority(TEXT("ID_1"), TEXT("A"), TEXT("Msg4"), EMNA_ChatMessageType::Player, MNA_Tags::Chat_Channel_Global, TestCapacity);
	RingArray.AddMessage_Authority(TEXT("ID_1"), TEXT("A"), TEXT("Msg5"), EMNA_ChatMessageType::Player, MNA_Tags::Chat_Channel_Global, TestCapacity);

	TestEqual(TEXT("Ring buffer size stays capped at MaxCapacity"), RingArray.Items.Num(), TestCapacity);
	if (RingArray.Items.Num() == 3)
	{
		TestEqual(TEXT("Slot 0 preserves FFastArraySerializerItem::ReplicationID on overwrite"), RingArray.Items[0].ReplicationID, 101);
		TestEqual(TEXT("Slot 1 preserves FFastArraySerializerItem::ReplicationID on overwrite"), RingArray.Items[1].ReplicationID, 102);
		TestEqual(TEXT("Slot 2 preserves FFastArraySerializerItem::ReplicationID"), RingArray.Items[2].ReplicationID, 103);
	}
	TestEqual(TEXT("Each added message fires broadcast exactly once (5 messages = 5 broadcasts)"), ReceivedSeqIds.Num(), 5);

	TArray<FMNA_ChatMessageItem> Chronological;
	RingArray.GetChronologicalMessages(Chronological);
	TestEqual(TEXT("Chronological output has 3 items"), Chronological.Num(), 3);
	if (Chronological.Num() == 3)
	{
		TestEqual(TEXT("Oldest retained message is Msg3 (Seq 3)"), Chronological[0].MessageContent, TEXT("Msg3"));
		TestEqual(TEXT("Middle retained message is Msg4 (Seq 4)"), Chronological[1].MessageContent, TEXT("Msg4"));
		TestEqual(TEXT("Newest retained message is Msg5 (Seq 5)"), Chronological[2].MessageContent, TEXT("Msg5"));
	}

	// Simulate client replication callback on a fresh receiver array to verify PostReplicatedAdd & PostReplicatedChange single dispatch
	FMNA_ChatMessageArray ClientArray;
	ClientArray.Items = RingArray.Items;
	int32 ClientDispatchCount = 0;
	TArray<int64> ClientDispatchedSeqs;
	ClientArray.OnNativeMessageAdded.AddLambda([&ClientDispatchCount, &ClientDispatchedSeqs](const FMNA_ChatMessageItem& Item)
	{
		++ClientDispatchCount;
		ClientDispatchedSeqs.Add(Item.SequenceId);
	});

	TArray<int32> AllIndices = { 0, 1, 2 };
	ClientArray.PostReplicatedAdd(AllIndices, 3);
	TestEqual(TEXT("Client PostReplicatedAdd dispatches all 3 items once"), ClientDispatchCount, 3);
	if (ClientDispatchedSeqs.Num() == 3)
	{
		TestTrue(TEXT("Client dispatches strictly in ascending SequenceId order"),
			ClientDispatchedSeqs[0] < ClientDispatchedSeqs[1] && ClientDispatchedSeqs[1] < ClientDispatchedSeqs[2]);
	}

	// Re-calling PostReplicatedChange with identical SequenceIds must NOT duplicate broadcasts
	ClientArray.PostReplicatedChange(AllIndices, 3);
	TestEqual(TEXT("Duplicate PostReplicatedChange with same SequenceIds does not re-broadcast"), ClientDispatchCount, 3);

	// 2. Verify Token-Bucket Rate Limiter on UMNA_ChatControllerComponent
	UMNA_ChatControllerComponent* ChatCtrl = NewObject<UMNA_ChatControllerComponent>();
	TestNotNull(TEXT("ChatControllerComponent created for rate limit test"), ChatCtrl);
	if (!ChatCtrl) return false;

	const int32 BurstCap = UMNA_DeveloperSettings::GetActiveConfig().ChatRateLimitBurstCapacity;
	for (int32 i = 0; i < BurstCap; ++i)
	{
		TestTrue(TEXT("Burst message within capacity should succeed"), ChatCtrl->TryConsumeRateLimitToken(100.0));
	}
	TestFalse(TEXT("Message exceeding burst capacity at same timestamp must be rate-limited"), ChatCtrl->TryConsumeRateLimitToken(100.0));
	TestTrue(TEXT("Message after token refill interval should succeed again"), ChatCtrl->TryConsumeRateLimitToken(105.0));
	TestTrue(TEXT("Message after SeamlessTravel clock reset (lower timestamp) resets bucket cleanly"), ChatCtrl->TryConsumeRateLimitToken(2.0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ChatProfanityAndMuteListTest,
	"MultiNetArch.Chat.ProfanityAndMuteList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ChatProfanityAndMuteListTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard(true);

	// 1. Verify Mute/Block list management & offline nickname lookup on UMNA_ChatStateComponent
	UMNA_ChatStateComponent* ChatState = NewObject<UMNA_ChatStateComponent>();
	TestNotNull(TEXT("ChatStateComponent created"), ChatState);
	if (!ChatState) return false;

	const FString SpammerId = TEXT("AABBCCDDEEFF00112233445566778899");
	TestFalse(TEXT("Player is not muted initially"), ChatState->IsPlayerMuted(SpammerId));

	ChatState->MutePlayerByStableId(SpammerId, TEXT("OfflineTroll"));
	TestTrue(TEXT("Player is muted after MutePlayerByStableId"), ChatState->IsPlayerMuted(SpammerId));
	TestEqual(TEXT("FindMutedStableIdByNicknameOrId resolves cached offline nickname"),
		ChatState->FindMutedStableIdByNicknameOrId(TEXT("OfflineTroll")), SpammerId);

	ChatState->UnmutePlayerByStableId(SpammerId);
	TestFalse(TEXT("Player is unmuted after UnmutePlayerByStableId"), ChatState->IsPlayerMuted(SpammerId));
	TestTrue(TEXT("Cached offline nickname removed after UnmutePlayerByStableId"),
		ChatState->FindMutedStableIdByNicknameOrId(TEXT("OfflineTroll")).IsEmpty());

	// 2. Verify profanity filter and sanitization via runtime config override (never mutating CDO!)
	FMNA_FeatureConfig TestConfig = FMNA_FeatureConfig::MakeDefaultPreset();
	TestConfig.bEnableProfanityFilter = true;
	TestConfig.BlockedProfanityWords.AddUnique(TEXT("badword"));
	ConfigGuard.Apply(TestConfig);
	UMNA_ChatModerationLibrary::ReloadSensitiveLexicon();

	const FString Filtered = UMNA_ChatStateComponent::SanitizeAndFilterChatMessage(TEXT("Hello badword world"));
	TestFalse(TEXT("Profanity filter removes configured blocked word"), Filtered.Contains(TEXT("badword"), ESearchCase::IgnoreCase));
	TestTrue(TEXT("Profanity filter inserts mask asterisks"), Filtered.Contains(TEXT("*")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ScoreboardRoleAndLatencyTest,
	"MultiNetArch.Scoreboard.ServerClientRoleAndPingRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ScoreboardRoleAndLatencyTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;

	// 1. Verify [Server] and [Client] role badge generation in MakeRowDataForPlayer
	const FMNA_ScoreboardRowData ServerRow = UMNA_ScoreboardWidget::MakeRowDataForPlayer(nullptr, true, true, 1);
	TestTrue(TEXT("Server row has bIsServerRole = true"), ServerRow.bIsServerRole);
	TestEqual(TEXT("Server row badge is [Server]"), ServerRow.RoleBadgeText, TEXT("[Server]"));
	TestEqual(TEXT("Server row ping is 0 ms"), ServerRow.PingMs, 0);
	TestEqual(TEXT("Server row latency status is 0 ms (Host)"), ServerRow.LatencyStatusText, TEXT("0 ms (Host)"));

	const FMNA_ScoreboardRowData ClientRow = UMNA_ScoreboardWidget::MakeRowDataForPlayer(nullptr, false, false, 2);
	TestFalse(TEXT("Client row has bIsServerRole = false"), ClientRow.bIsServerRole);
	TestEqual(TEXT("Client row badge is [Client]"), ClientRow.RoleBadgeText, TEXT("[Client]"));

	// 2. Verify latency quality tiers (Good < 60ms, Fair 60-140ms, High > 140ms)
	TestEqual(TEXT("24ms client ping tier"), UMNA_ScoreboardWidget::FormatLatencyStatus(false, 24), TEXT("24 ms (极佳)"));
	TestEqual(TEXT("95ms client ping tier"), UMNA_ScoreboardWidget::FormatLatencyStatus(false, 95), TEXT("95 ms (良好)"));
	TestEqual(TEXT("180ms client ping tier"), UMNA_ScoreboardWidget::FormatLatencyStatus(false, 180), TEXT("180 ms (高延迟)"));

	// 3. Verify FormatScoreText formatting for zero, integral, negative, and fractional scores
	TestEqual(TEXT("FormatScoreText(0.0f) -> 0"), UMNA_ScoreboardWidget::FormatScoreText(0.0f), TEXT("0"));
	TestEqual(TEXT("FormatScoreText(-0.0f) -> 0"), UMNA_ScoreboardWidget::FormatScoreText(-0.0f), TEXT("0"));
	TestEqual(TEXT("FormatScoreText(250.0f) -> 250"), UMNA_ScoreboardWidget::FormatScoreText(250.0f), TEXT("250"));
	TestEqual(TEXT("FormatScoreText(12.5f) -> 12.5"), UMNA_ScoreboardWidget::FormatScoreText(12.5f), TEXT("12.5"));
	TestEqual(TEXT("FormatScoreText(12.25f) -> 12.25"), UMNA_ScoreboardWidget::FormatScoreText(12.25f), TEXT("12.25"));
	TestEqual(TEXT("FormatScoreText(-50.0f) -> -50"), UMNA_ScoreboardWidget::FormatScoreText(-50.0f), TEXT("-50"));

	// 4. Verify MakeRowDataForDisconnectedRecord preserves optional SavedScore
	FMNA_DisconnectedPawnRecord GraceRec;
	GraceRec.StablePlayerId = TEXT("OFFLINE_SCORE_ID_01");
	GraceRec.PlayerNickname = TEXT("OfflineScorer");
	GraceRec.RemainingGraceSeconds = 30;
	const FMNA_ScoreboardRowData GraceScoreRow = UMNA_ScoreboardWidget::MakeRowDataForDisconnectedRecord(GraceRec, 4, 500.0f);
	TestNearlyEqual(TEXT("Disconnected grace row preserves SavedScore = 500.0f"), GraceScoreRow.Score, 500.0f, 0.01f);
	TestEqual(TEXT("Disconnected grace row ScoreText = 500"), GraceScoreRow.ScoreText, TEXT("500"));

	// 5. Verify PlayerState->SetScore(...), BuildScoreboardRows (including spectators), and 5-column Scoreboard UI rendering
	FMNA_FeatureConfig DefaultCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	DefaultCfg.bEnableScoreboardUI = true;
	ConfigGuard.Apply(DefaultCfg);

	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid for Scoreboard test"), Fixture.IsValid());
	TestNotNull(TEXT("GameState valid for Scoreboard test"), Fixture.GameState);
	if (!Fixture.IsValid() || !Fixture.GameState) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APlayerState* ServerPS = Fixture.World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
	APlayerState* ClientPS = Fixture.World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
	APlayerState* SpectatorPS = Fixture.World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("ServerPS spawned"), ServerPS);
	TestNotNull(TEXT("ClientPS spawned"), ClientPS);
	TestNotNull(TEXT("SpectatorPS spawned"), SpectatorPS);
	if (!ServerPS || !ClientPS || !SpectatorPS) return false;

	ServerPS->SetPlayerName(TEXT("ScoreHost"));
	ServerPS->SetScore(250.0f);
	UMNA_LobbyPlayerComponent* ServerLobbyComp = NewObject<UMNA_LobbyPlayerComponent>(ServerPS);
	ServerPS->AddOwnedComponent(ServerLobbyComp);
	ServerLobbyComp->RegisterComponent();
	ServerLobbyComp->SetIsNetworkServerHost_Authority(true);
	ServerLobbyComp->SetIsHost_Authority(true);
	ServerLobbyComp->SetJoinOrderIndex_Authority(1);
	Fixture.GameState->AddPlayerState(ServerPS);

	ClientPS->SetPlayerName(TEXT("ScoreClient"));
	ClientPS->SetScore(12.5f);
	UMNA_LobbyPlayerComponent* ClientLobbyComp = NewObject<UMNA_LobbyPlayerComponent>(ClientPS);
	ClientPS->AddOwnedComponent(ClientLobbyComp);
	ClientLobbyComp->RegisterComponent();
	ClientLobbyComp->SetJoinOrderIndex_Authority(2);
	Fixture.GameState->AddPlayerState(ClientPS);

	SpectatorPS->SetPlayerName(TEXT("ScoreSpectator"));
	SpectatorPS->SetScore(75.0f);
	SpectatorPS->SetIsOnlyASpectator(true);
	Fixture.GameState->AddPlayerState(SpectatorPS);

	const FMNA_ScoreboardRowData DirectServerRow = UMNA_ScoreboardWidget::MakeRowDataForPlayer(ServerPS, true, true, 1, true);
	TestNearlyEqual(TEXT("MakeRowDataForPlayer reads ServerPS Score = 250.0f"), DirectServerRow.Score, 250.0f, 0.01f);
	TestEqual(TEXT("MakeRowDataForPlayer formats ServerPS ScoreText = 250"), DirectServerRow.ScoreText, TEXT("250"));

	TArray<FMNA_ScoreboardRowData> Rows;
	UMNA_ScoreboardWidget::BuildScoreboardRows(Fixture.World, Rows);
	TestEqual(TEXT("BuildScoreboardRows returns all 3 players including Spectator"), Rows.Num(), 3);
	if (Rows.Num() == 3)
	{
		TestEqual(TEXT("Row 0 is ServerPS"), Rows[0].PlayerName, TEXT("ScoreHost"));
		TestNearlyEqual(TEXT("Row 0 captures Score = 250.0f"), Rows[0].Score, 250.0f, 0.01f);
		TestEqual(TEXT("Row 0 formats ScoreText = 250"), Rows[0].ScoreText, TEXT("250"));

		TestEqual(TEXT("Row 1 is ClientPS"), Rows[1].PlayerName, TEXT("ScoreClient"));
		TestNearlyEqual(TEXT("Row 1 captures Score = 12.5f"), Rows[1].Score, 12.5f, 0.01f);
		TestEqual(TEXT("Row 1 formats ScoreText = 12.5"), Rows[1].ScoreText, TEXT("12.5"));

		TestEqual(TEXT("Row 2 is SpectatorPS"), Rows[2].PlayerName, TEXT("ScoreSpectator"));
		TestEqual(TEXT("Row 2 spectator shows [观战中] badge"), Rows[2].OnlineStatusText, TEXT("[观战中]"));
		TestNearlyEqual(TEXT("Row 2 captures Spectator Score = 75.0f"), Rows[2].Score, 75.0f, 0.01f);
		TestEqual(TEXT("Row 2 formats Spectator ScoreText = 75"), Rows[2].ScoreText, TEXT("75"));
	}

	UMNA_ScoreboardWidget* ScoreboardWidget = CreateWidget<UMNA_ScoreboardWidget>(Fixture.World, UMNA_ScoreboardWidget::StaticClass());
	TestNotNull(TEXT("UMNA_ScoreboardWidget created cleanly"), ScoreboardWidget);
	if (!ScoreboardWidget) return false;

	ScoreboardWidget->TakeWidget();
	ScoreboardWidget->ShowScoreboard();

	UHorizontalBox* HeaderHBox = ScoreboardWidget->WidgetTree
		? Cast<UHorizontalBox>(ScoreboardWidget->WidgetTree->FindWidget(TEXT("HeaderHBox")))
		: nullptr;
	TestNotNull(TEXT("ScoreboardWidget constructs HeaderHBox"), HeaderHBox);
	if (HeaderHBox)
	{
		TestEqual(TEXT("HeaderHBox has 5 columns including 积分"), HeaderHBox->GetChildrenCount(), 5);
		if (HeaderHBox->GetChildrenCount() == 5)
		{
			const UTextBlock* ScoreHeaderText = Cast<UTextBlock>(HeaderHBox->GetChildAt(3));
			TestNotNull(TEXT("Score column header UTextBlock exists at index 3"), ScoreHeaderText);
			if (ScoreHeaderText)
			{
				TestEqual(TEXT("Score column header label is 积分"), ScoreHeaderText->GetText().ToString(), TEXT("积分"));
			}
		}
	}

	UVerticalBox* PlayerRowsBox = ScoreboardWidget->WidgetTree
		? Cast<UVerticalBox>(ScoreboardWidget->WidgetTree->FindWidget(TEXT("PlayerRowsBox")))
		: nullptr;
	TestNotNull(TEXT("ScoreboardWidget constructs PlayerRowsBox"), PlayerRowsBox);
	if (PlayerRowsBox)
	{
		TestEqual(TEXT("PlayerRowsBox rendered 3 player rows"), PlayerRowsBox->GetChildrenCount(), 3);
		auto VerifyRowScoreCell = [&](int32 RowIndex, const FString& ExpectedScoreStr)
		{
			if (RowIndex >= PlayerRowsBox->GetChildrenCount()) return;
			const UBorder* RowBorder = Cast<UBorder>(PlayerRowsBox->GetChildAt(RowIndex));
			const UHorizontalBox* RowHBox = RowBorder ? Cast<UHorizontalBox>(RowBorder->GetContent()) : nullptr;
			const UTextBlock* ScoreCell = (RowHBox && RowHBox->GetChildrenCount() == 5)
				? Cast<UTextBlock>(RowHBox->GetChildAt(3))
				: nullptr;
			TestNotNull(TEXT("Rendered row contains Score cell UTextBlock"), ScoreCell);
			if (ScoreCell)
			{
				TestEqual(TEXT("Rendered Score cell text matches expected score"), ScoreCell->GetText().ToString(), ExpectedScoreStr);
			}
		};
		VerifyRowScoreCell(0, TEXT("250"));
		VerifyRowScoreCell(1, TEXT("12.5"));
		VerifyRowScoreCell(2, TEXT("75"));
	}

	ScoreboardWidget->HideScoreboard();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_SaveSessionAndClientProfileTest,
	"MultiNetArch.Save.SessionRosterBanAndClientProfileMutePersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_SaveSessionAndClientProfileTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedClientProfileSlot ProfileSlotGuard(TEXT("MNA_UnitTest_ClientProfile"));
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	if (!Fixture.IsValid()) return false;

	UMNA_SessionSubsystem* SourceSession = NewObject<UMNA_SessionSubsystem>(Fixture.GameInstance);
	UMNA_SessionSubsystem* RestoredSession = NewObject<UMNA_SessionSubsystem>(Fixture.GameInstance);
	TestNotNull(TEXT("SourceSession created with GameInstance Outer"), SourceSession);
	TestNotNull(TEXT("RestoredSession created with GameInstance Outer"), RestoredSession);
	if (!SourceSession || !RestoredSession) return false;

	const FString HostId = TEXT("HOST_STABLE_ID_0001");
	const FString TeammateId = TEXT("TEAMMATE_STABLE_ID_0002");
	const FString BannedTrollId = TEXT("BANNED_TROLL_ID_9999");

	SourceSession->BeginMatchLockRoster({ HostId, TeammateId });
	SourceSession->RecordPlayerKnownNickname(HostId, TEXT("ChefHost"));
	SourceSession->RecordPlayerKnownNickname(TeammateId, TEXT("SousChef"));
	SourceSession->BanFromCurrentSession(BannedTrollId);

	TestTrue(TEXT("BannedTrollId is marked banned on source session"),
		SourceSession->IsPlayerBannedFromSession(BannedTrollId));

	// Export via UMNA_SaveGame and import into RestoredSession
	UMNA_SaveGame* SaveObj = SourceSession->CreateSessionSaveObject();
	TestNotNull(TEXT("CreateSessionSaveObject succeeded"), SaveObj);
	if (!SaveObj) return false;

	TestTrue(TEXT("ApplySessionSaveObject succeeded"),
		RestoredSession->ApplySessionSaveObject(SaveObj));

	TestTrue(TEXT("RestoredSession locks match roster"),
		RestoredSession->IsMatchInProgress());
	TestTrue(TEXT("RestoredSession preserves TeammateId in whitelist"),
		RestoredSession->IsPreLoginAllowed(TeammateId, TEXT("")));
	TestFalse(TEXT("RestoredSession preserves BannedTrollId in ban list"),
		RestoredSession->IsPreLoginAllowed(BannedTrollId, TEXT("")));
	TestEqual(TEXT("RestoredSession preserves last known nickname"),
		RestoredSession->GetPlayerLastKnownNickname(TeammateId), TEXT("SousChef"));

	// Unban allows login after roster unlock
	RestoredSession->EndMatchUnlockRoster();
	RestoredSession->BanFromCurrentSession(BannedTrollId);
	TestFalse(TEXT("Banned player blocked before unban"),
		RestoredSession->IsPreLoginAllowed(BannedTrollId, TEXT("")));
	RestoredSession->UnbanFromCurrentSession(BannedTrollId);
	TestTrue(TEXT("Unbanned player allowed after UnbanFromCurrentSession"),
		RestoredSession->IsPreLoginAllowed(BannedTrollId, TEXT("")));

	// Verify ClientProfile mute persistence round-trip strictly on isolated GUID slot (never touches real profile!)
	TestEqual(TEXT("ResolveClientProfileSlotName uses isolated test slot override"),
		UMNA_ClientProfileSaveGame::ResolveClientProfileSlotName(Fixture.World), ProfileSlotGuard.GetSlotName());

	UMNA_ChatStateComponent* ChatStateA = NewObject<UMNA_ChatStateComponent>();
	UMNA_ChatStateComponent* ChatStateB = NewObject<UMNA_ChatStateComponent>();
	TestNotNull(TEXT("ChatStateA created"), ChatStateA);
	TestNotNull(TEXT("ChatStateB created"), ChatStateB);
	if (!ChatStateA || !ChatStateB) return false;

	ChatStateA->MutePlayerByStableId(TEXT("MUTED_SPAMMER_777"), TEXT("MuteTargetNick"));
	TestTrue(TEXT("SaveMuteListToClientProfile succeeded on isolated slot"),
		ChatStateA->SaveMuteListToClientProfile());

	TestTrue(TEXT("LoadMuteListFromClientProfile succeeded from isolated slot"),
		ChatStateB->LoadMuteListFromClientProfile());
	TestTrue(TEXT("Persisted muted player is restored into ChatStateB"),
		ChatStateB->IsPlayerMuted(TEXT("MUTED_SPAMMER_777")));
	TestEqual(TEXT("Persisted muted nickname is restored for offline /unblock"),
		ChatStateB->FindMutedStableIdByNicknameOrId(TEXT("MuteTargetNick")), TEXT("MUTED_SPAMMER_777"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_WorldPingAndCollectiveVoteTest,
	"MultiNetArch.PingAndVote.WorldPingAndReadyCheckMajorityVote",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_WorldPingAndCollectiveVoteTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	// Spawn 3 real connected players so Wave 1 online voter & kick-target validation passes legitimately
	const auto P1 = Fixture.SpawnConnectedPlayer(TEXT("PLAYER_1"), TEXT("Alice"));
	const auto P2 = Fixture.SpawnConnectedPlayer(TEXT("PLAYER_2"), TEXT("Bob"));
	const auto P3 = Fixture.SpawnConnectedPlayer(TEXT("PLAYER_3"), TEXT("Charlie"));
	TestTrue(TEXT("All 3 connected voters spawned"), P1.IsValid() && P2.IsValid() && P3.IsValid());
	if (!P1.IsValid() || !P2.IsValid() || !P3.IsValid()) return false;

	// 1. Verify 3D Tactical World Ping addition, default per-player cooldown, & per-player replacement
	const int32 Ping1 = Fixture.LobbyState->AddWorldPing_Authority(
		TEXT("PLAYER_1"), TEXT("Alice"), EMNA_PingType::Location, FVector(100.f, 200.f, 300.f));
	const int32 Ping2 = Fixture.LobbyState->AddWorldPing_Authority(
		TEXT("PLAYER_2"), TEXT("Bob"), EMNA_PingType::Danger, FVector(500.f, 600.f, 100.f));

	TestTrue(TEXT("Ping1 assigned valid ID"), Ping1 > 0);
	TestTrue(TEXT("Ping2 assigned valid ID"), Ping2 > Ping1);
	TestEqual(TEXT("Two distinct players have 2 active pings"), Fixture.LobbyState->GetActiveWorldPings().Num(), 2);

	// Rapid repeat from PLAYER_1 blocked by default 0.5s cooldown (MNA-P1-16)
	const int32 BlockedSpamPing = Fixture.LobbyState->AddWorldPing_Authority(
		TEXT("PLAYER_1"), TEXT("Alice"), EMNA_PingType::Item, FVector(900.f, 800.f, 50.f));
	TestEqual(TEXT("Immediate repeat ping by PLAYER_1 blocked by cooldown"), BlockedSpamPing, 0);

	// After disabling cooldown, Alice's new Item ping replaces her previous Location ping instead of growing to 3
	Fixture.LobbyState->SetWorldPingCooldownSeconds_Authority(0.0f);
	const int32 Ping3 = Fixture.LobbyState->AddWorldPing_Authority(
		TEXT("PLAYER_1"), TEXT("Alice"), EMNA_PingType::Item, FVector(900.f, 800.f, 50.f));
	TestTrue(TEXT("Ping3 assigned valid ID"), Ping3 > Ping2);
	TestEqual(TEXT("Same player's new ping replaces old ping (still 2 active pings)"), Fixture.LobbyState->GetActiveWorldPings().Num(), 2);
	TestTrue(TEXT("RemoveWorldPingBySender_Authority removes PLAYER_1 ping"),
		Fixture.LobbyState->RemoveWorldPingBySender_Authority(TEXT("PLAYER_1")));
	TestEqual(TEXT("1 ping remains after removing PLAYER_1"), Fixture.LobbyState->GetActiveWorldPings().Num(), 1);

	// 2. Verify ReadyCheck Vote (requires unanimous approval; offline voter rejected)
	TestFalse(TEXT("Offline non-connected initiator cannot start vote"),
		Fixture.LobbyState->StartVoteSession_Authority(
			EMNA_VoteType::ReadyCheck, TEXT("FakeStart"), TEXT(""), TEXT("OFFLINE_GHOST"), TEXT("Ghost"), 30, 3));

	TestTrue(TEXT("Start ReadyCheck with 3 required voters"),
		Fixture.LobbyState->StartVoteSession_Authority(
			EMNA_VoteType::ReadyCheck,
			TEXT("准备挑战Boss"),
			TEXT(""),
			TEXT("PLAYER_1"),
			TEXT("Alice"),
			30,
			3));
	TestTrue(TEXT("Vote is active after start"), Fixture.LobbyState->IsVoteInProgress());
	TestFalse(TEXT("Offline ghost cannot cast vote"), Fixture.LobbyState->CastVote_Authority(TEXT("OFFLINE_GHOST"), true));
	TestTrue(TEXT("PLAYER_2 votes Yes"), Fixture.LobbyState->CastVote_Authority(TEXT("PLAYER_2"), true));
	TestTrue(TEXT("Vote still active waiting for PLAYER_3"), Fixture.LobbyState->IsVoteInProgress());
	TestTrue(TEXT("PLAYER_3 votes Yes -> unanimous ReadyCheck passes immediately"),
		Fixture.LobbyState->CastVote_Authority(TEXT("PLAYER_3"), true));
	TestFalse(TEXT("Vote is no longer active after unanimous pass"), Fixture.LobbyState->IsVoteInProgress());
	TestEqual(TEXT("ReadyCheck LastResult is Passed"),
		Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Passed);

	// 3. Verify Majority Vote (KickPlayer requires online non-host target; 2/3 Yes passes immediately)
	TestFalse(TEXT("KickPlayer vote targeting offline ID is rejected"),
		Fixture.LobbyState->StartVoteSession_Authority(
			EMNA_VoteType::KickPlayer, TEXT("KickOffline"), TEXT("OFFLINE_TARGET"), TEXT("PLAYER_1"), TEXT("Alice"), 30, 3));

	TestTrue(TEXT("Start KickPlayer vote with 3 required voters targeting connected PLAYER_3"),
		Fixture.LobbyState->StartVoteSession_Authority(
			EMNA_VoteType::KickPlayer,
			TEXT("投票移出挂机玩家"),
			TEXT("PLAYER_3"),
			TEXT("PLAYER_1"),
			TEXT("Alice"),
			30,
			3));
	TestTrue(TEXT("PLAYER_2 votes Yes (2/3 majority reached)"),
		Fixture.LobbyState->CastVote_Authority(TEXT("PLAYER_2"), true));
	TestFalse(TEXT("Majority vote resolves immediately upon reaching 2/3 Yes"), Fixture.LobbyState->IsVoteInProgress());
	TestEqual(TEXT("Majority vote LastResult is Passed"),
		Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Passed);

	// 4. Verify AFK status on UMNA_LobbyPlayerComponent and Scoreboard row generation
	P2.LobbyPlayerComp->SetOnlineStatus_Authority(EMNA_PlayerOnlineStatus::AFK);
	TestTrue(TEXT("LobbyPlayerComp reports IsPlayerAFK() == true"), P2.LobbyPlayerComp->IsPlayerAFK());

	const FMNA_ScoreboardRowData AfkRow = UMNA_ScoreboardWidget::MakeRowDataForPlayer(P2.PS, false, false, 2);
	TestTrue(TEXT("Scoreboard row captures bIsAFK == true"), AfkRow.bIsAFK);
	TestEqual(TEXT("Scoreboard row OnlineStatusText is [AFK]"), AfkRow.OnlineStatusText, TEXT("[AFK]"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ReconnectGracePeriodPawnPreservationTest,
	"MultiNetArch.Reconnect.GracePeriodPreserveRepossessAndExpire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ReconnectGracePeriodPawnPreservationTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. Setup Player A with a possessed Pawn at a custom world transform & control rotation
	const FString PlayerA_StableId = TEXT("RECONNECT_PLAYER_A_123456");
	const FTransform ExpectedTransform(FRotator(0.f, 135.f, 0.f), FVector(1250.f, -840.f, 320.f));
	const FRotator ExpectedControlRot(15.f, 135.f, 0.f);

	APlayerController* DisconnectingPC = Fixture.World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
	APlayerState* DisconnectingPS = Fixture.World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
	ADefaultPawn* PreservedPawnA = Fixture.World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), ExpectedTransform, SpawnParams);
	TestNotNull(TEXT("DisconnectingPC spawned"), DisconnectingPC);
	TestNotNull(TEXT("DisconnectingPS spawned"), DisconnectingPS);
	TestNotNull(TEXT("PreservedPawnA spawned"), PreservedPawnA);
	if (!DisconnectingPC || !DisconnectingPS || !PreservedPawnA) return false;

	DisconnectingPS->SetPlayerName(TEXT("ReconnectChefA"));
	DisconnectingPC->PlayerState = DisconnectingPS;
	DisconnectingPC->Possess(PreservedPawnA);
	DisconnectingPC->SetControlRotation(ExpectedControlRot);
	TestTrue(TEXT("DisconnectingPC possesses PreservedPawnA before logout"), DisconnectingPC->GetPawn() == PreservedPawnA);

	// 2. Preserve Pawn on Logout with 45s grace period
	const bool bPreserved = Fixture.LobbyState->PreserveDisconnectedPlayerPawn_Authority(DisconnectingPC, PlayerA_StableId, 45.f);
	TestTrue(TEXT("PreserveDisconnectedPlayerPawn_Authority succeeded"), bPreserved);
	TestNull(TEXT("DisconnectingPC is unpossessed so PawnLeavingGame cannot destroy Pawn"), DisconnectingPC->GetPawn());
	TestFalse(TEXT("PreservedPawnA remains alive in world"), PreservedPawnA->IsActorBeingDestroyed());
	TestTrue(TEXT("HasPendingReconnectPawn is true for PlayerA"), Fixture.LobbyState->HasPendingReconnectPawn(PlayerA_StableId));

	FMNA_DisconnectedPawnRecord FoundRecord;
	TestTrue(TEXT("FindDisconnectedPawnRecord finds PlayerA"), Fixture.LobbyState->FindDisconnectedPawnRecord(PlayerA_StableId, FoundRecord));
	TestEqual(TEXT("Record stores RemainingGraceSeconds = 45"), FoundRecord.RemainingGraceSeconds, 45);
	TestEqual(TEXT("Record stores PlayerNickname = ReconnectChefA"), FoundRecord.PlayerNickname, TEXT("ReconnectChefA"));
	TestTrue(TEXT("Record stores SavedTransform location"), FoundRecord.SavedTransform.GetLocation().Equals(ExpectedTransform.GetLocation(), 0.1f));

	// 3. Verify Scoreboard row formatting for disconnected grace record
	const FMNA_ScoreboardRowData GraceRow = UMNA_ScoreboardWidget::MakeRowDataForDisconnectedRecord(FoundRecord, 2);
	TestTrue(TEXT("Scoreboard row marks bIsDisconnectedGrace"), GraceRow.bIsDisconnectedGrace);
	TestEqual(TEXT("Scoreboard row RoleBadgeText is [Offline]"), GraceRow.RoleBadgeText, TEXT("[Offline]"));
	TestEqual(TEXT("Scoreboard row OnlineStatusText shows remaining seconds"), GraceRow.OnlineStatusText, TEXT("[断线保留 45s]"));

	// 4. Simulate Player A reconnecting with a new PlayerController (and a redundant temporary newly-spawned login Pawn)
	APlayerController* ReconnectingPC = Fixture.World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
	ADefaultPawn* TempLoginPawn = Fixture.World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("ReconnectingPC spawned"), ReconnectingPC);
	TestNotNull(TEXT("TempLoginPawn spawned"), TempLoginPawn);
	if (!ReconnectingPC || !TempLoginPawn) return false;
	ReconnectingPC->Possess(TempLoginPawn);

	const bool bRestored = Fixture.LobbyState->TryRestoreDisconnectedPlayerPawn_Authority(ReconnectingPC, PlayerA_StableId);
	TestTrue(TEXT("TryRestoreDisconnectedPlayerPawn_Authority succeeded"), bRestored);
	TestTrue(TEXT("ReconnectingPC now directly possesses PreservedPawnA"), ReconnectingPC->GetPawn() == PreservedPawnA);
	TestTrue(TEXT("Temporary login pawn was destroyed upon re-possessing preserved pawn"), TempLoginPawn->IsActorBeingDestroyed());
	TestTrue(TEXT("Control rotation restored on ReconnectingPC"), ReconnectingPC->GetControlRotation().Equals(ExpectedControlRot, 0.1f));
	TestFalse(TEXT("Grace record removed after successful restore"), Fixture.LobbyState->HasPendingReconnectPawn(PlayerA_StableId));

	// 5. Verify Grace Period Expiration destroys unpossessed Pawn when timer runs out
	const FString PlayerB_StableId = TEXT("RECONNECT_PLAYER_B_789012");
	APlayerController* DisconnectingPCB = Fixture.World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
	ADefaultPawn* PreservedPawnB = Fixture.World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), ExpectedTransform, SpawnParams);
	TestNotNull(TEXT("DisconnectingPCB spawned"), DisconnectingPCB);
	TestNotNull(TEXT("PreservedPawnB spawned"), PreservedPawnB);
	if (!DisconnectingPCB || !PreservedPawnB) return false;
	DisconnectingPCB->Possess(PreservedPawnB);

	TestTrue(TEXT("PlayerB Pawn preserved with 10s grace window"),
		Fixture.LobbyState->PreserveDisconnectedPlayerPawn_Authority(DisconnectingPCB, PlayerB_StableId, 10.f));

	Fixture.LobbyState->AdvanceReconnectGraceTime_Authority(4.f);
	TestTrue(TEXT("PlayerB still in grace window after 4s (6s left)"), Fixture.LobbyState->HasPendingReconnectPawn(PlayerB_StableId));
	TestFalse(TEXT("PreservedPawnB still alive after 4s"), PreservedPawnB->IsActorBeingDestroyed());

	Fixture.LobbyState->AdvanceReconnectGraceTime_Authority(6.f);
	TestFalse(TEXT("PlayerB grace record expired after 10s total"), Fixture.LobbyState->HasPendingReconnectPawn(PlayerB_StableId));
	TestTrue(TEXT("PreservedPawnB destroyed upon grace expiration"), PreservedPawnB->IsActorBeingDestroyed());

	// 6. Verify real UWorld::DestroyActor(PlayerController) intercepts Pawn destruction via HandleWorldActorDestroyed
	const FString PlayerC_StableId = TEXT("REAL_DESTROY_PC_PLAYER_C");
	APlayerController* RealDisconnectPC = Fixture.World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
	APlayerState* RealDisconnectPS = Fixture.World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
	ADefaultPawn* PreservedPawnC = Fixture.World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), ExpectedTransform, SpawnParams);
	TestNotNull(TEXT("RealDisconnectPC spawned"), RealDisconnectPC);
	TestNotNull(TEXT("RealDisconnectPS spawned"), RealDisconnectPS);
	TestNotNull(TEXT("PreservedPawnC spawned"), PreservedPawnC);
	if (!RealDisconnectPC || !RealDisconnectPS || !PreservedPawnC) return false;

	UMNA_PlayerIdentityComponent* IdentityC = NewObject<UMNA_PlayerIdentityComponent>(RealDisconnectPS);
	RealDisconnectPS->AddOwnedComponent(IdentityC);
	IdentityC->RegisterComponent();
	IdentityC->SetStablePlayerId_Authority(PlayerC_StableId);

	RealDisconnectPC->PlayerState = RealDisconnectPS;
	RealDisconnectPC->Possess(PreservedPawnC);
	TestTrue(TEXT("RealDisconnectPC possesses PreservedPawnC prior to DestroyActor"), RealDisconnectPC->GetPawn() == PreservedPawnC);

	Fixture.World->DestroyActor(RealDisconnectPC, true);
	TestFalse(TEXT("PreservedPawnC survives UWorld::DestroyActor(PlayerController) via HandleWorldActorDestroyed"),
		PreservedPawnC->IsActorBeingDestroyed());
	TestTrue(TEXT("PlayerC is automatically registered in grace records upon PC destruction"),
		Fixture.LobbyState->HasPendingReconnectPawn(PlayerC_StableId));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_SettingsHubAndFeatureTogglesTest,
	"MultiNetArch.Settings.DeveloperSettingsPresetAndFeatureToggles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_SettingsHubAndFeatureTogglesTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard(true);
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	// 1. Verify Project Settings -> Plugins -> MultiNetArch registration contract
	const UMNA_DeveloperSettings* DevSettings = UMNA_DeveloperSettings::Get();
	TestNotNull(TEXT("UMNA_DeveloperSettings default object exists"), DevSettings);
	if (!DevSettings) return false;

	TestEqual(TEXT("ContainerName is Project"), DevSettings->GetContainerName(), FName(TEXT("Project")));
	TestEqual(TEXT("CategoryName is Plugins"), DevSettings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("SectionName is MultiNetArch"), DevSettings->GetSectionName(), FName(TEXT("MultiNetArch")));

	// 2. Verify UMNA_ConfigDataAsset preset override switching
	UMNA_ConfigDataAsset* CustomPreset = NewObject<UMNA_ConfigDataAsset>();
	TestNotNull(TEXT("UMNA_ConfigDataAsset instantiated"), CustomPreset);
	if (!CustomPreset) return false;
	TestEqual(TEXT("PrimaryAssetId type is MNA_ConfigDataAsset"),
		CustomPreset->GetPrimaryAssetId().PrimaryAssetType, FPrimaryAssetType(TEXT("MNA_ConfigDataAsset")));

	CustomPreset->Config.MaxNicknameLength = 8;
	CustomPreset->Config.bEnableWorldPingSystem = false;
	CustomPreset->Config.bEnableCollectiveVoteSystem = false;
	CustomPreset->Config.bEnableChatRateLimiting = false;
	CustomPreset->Config.bEnableProfanityFilter = false;
	CustomPreset->Config.BlockedProfanityWords = { TEXT("forbidden") };
	CustomPreset->Config.bEnableMatchRosterLock = false;
	CustomPreset->Config.bEnableSessionBanEnforcement = false;
	CustomPreset->Config.bEnableReconnectGracePeriod = false;
	CustomPreset->Config.bEnableSessionSavePersistence = false;
	CustomPreset->Config.ScoreboardGoodPingThresholdMs = 30;
	CustomPreset->Config.ScoreboardFairPingThresholdMs = 80;

	ConfigGuard.ApplyAsset(CustomPreset);
	TestEqual(TEXT("GetActiveConfig reflects preset MaxNicknameLength=8"),
		UMNA_DeveloperSettings::GetActiveConfig().MaxNicknameLength, 8);

	// 3. Verify Identity nickname length cap from active preset
	const FString TruncatedNick = UMNA_IdentityLibrary::SanitizePlayerNickname(TEXT("LongNickname12345"));
	TestEqual(TEXT("SanitizePlayerNickname truncates to preset MaxNicknameLength (8)"), TruncatedNick.Len(), 8);

	// 4. Verify Session toggles (bEnableMatchRosterLock, bEnableSessionBanEnforcement, bEnableSessionSavePersistence)
	UMNA_SessionSubsystem* SessionSub = Fixture.GetSessionSubsystem();
	TestNotNull(TEXT("SessionSub retrieved from Fixture"), SessionSub);
	if (!SessionSub) return false;

	SessionSub->BeginMatchLockRoster({ TEXT("PLAYER_1") });
	TestFalse(TEXT("BeginMatchLockRoster is no-op when bEnableMatchRosterLock=false"), SessionSub->IsMatchInProgress());

	SessionSub->BanFromCurrentSession(TEXT("BANNED_1"));
	TestFalse(TEXT("IsPlayerBannedFromSession is false when bEnableSessionBanEnforcement=false"),
		SessionSub->IsPlayerBannedFromSession(TEXT("BANNED_1")));

	TestNull(TEXT("CreateSessionSaveObject returns nullptr when bEnableSessionSavePersistence=false"),
		SessionSub->CreateSessionSaveObject());

	// 5. Verify WorldPing, Vote, and VoteKick toggles & scales on UMNA_LobbyStateComponent with real connected players
	const auto P1 = Fixture.SpawnConnectedPlayer(TEXT("P1"), TEXT("A"));
	const auto P2 = Fixture.SpawnConnectedPlayer(TEXT("P2"), TEXT("B"));
	TestTrue(TEXT("Connected players P1 and P2 spawned"), P1.IsValid() && P2.IsValid());
	if (!P1.IsValid() || !P2.IsValid()) return false;

	TestEqual(TEXT("AddWorldPing_Authority blocked when bEnableWorldPingSystem=false"),
		Fixture.LobbyState->AddWorldPing_Authority(TEXT("P1"), TEXT("A"), EMNA_PingType::Location, FVector::ZeroVector), 0);

	TestFalse(TEXT("StartVoteSession_Authority blocked when bEnableCollectiveVoteSystem=false"),
		Fixture.LobbyState->StartVoteSession_Authority(EMNA_VoteType::ReadyCheck, TEXT("Check"), TEXT(""), TEXT("P1"), TEXT("A"), 30, 2));

	// Re-enable ping & vote with custom scales and MaxActiveWorldPings=2, bEnableVoteKick=false
	CustomPreset->Config.bEnableWorldPingSystem = true;
	CustomPreset->Config.WorldPingDurationScale = 2.0f;
	CustomPreset->Config.MaxActiveWorldPings = 2;
	CustomPreset->Config.bEnableCollectiveVoteSystem = true;
	CustomPreset->Config.bEnableVoteKick = false;
	CustomPreset->Config.VoteDurationScale = 2.0f;

	Fixture.LobbyState->AddWorldPing_Authority(TEXT("P1"), TEXT("A"), EMNA_PingType::Location, FVector(10.f, 0.f, 0.f), FVector::UpVector, nullptr, 10.f);
	Fixture.LobbyState->AddWorldPing_Authority(TEXT("P2"), TEXT("B"), EMNA_PingType::Danger, FVector(20.f, 0.f, 0.f), FVector::UpVector, nullptr, 10.f);
	Fixture.LobbyState->AddWorldPing_Authority(TEXT("P3"), TEXT("C"), EMNA_PingType::Item, FVector(30.f, 0.f, 0.f), FVector::UpVector, nullptr, 10.f);
	TestEqual(TEXT("MaxActiveWorldPings=2 caps active world pings at 2"), Fixture.LobbyState->GetActiveWorldPings().Num(), 2);
	TestTrue(TEXT("WorldPingDurationScale=2.0 doubles 10s ping duration to 20s"),
		FMath::IsNearlyEqual(Fixture.LobbyState->GetActiveWorldPings()[0].DurationSeconds, 20.f, 0.01f));

	TestFalse(TEXT("KickPlayer vote blocked when bEnableVoteKick=false"),
		Fixture.LobbyState->StartVoteSession_Authority(EMNA_VoteType::KickPlayer, TEXT("Kick"), TEXT("P2"), TEXT("P1"), TEXT("A"), 20, 2));
	TestTrue(TEXT("ReadyCheck vote allowed when bEnableCollectiveVoteSystem=true"),
		Fixture.LobbyState->StartVoteSession_Authority(EMNA_VoteType::ReadyCheck, TEXT("Ready"), TEXT(""), TEXT("P1"), TEXT("A"), 20, 2));
	TestEqual(TEXT("VoteDurationScale=2.0 doubles 20s vote duration to 40s"),
		Fixture.LobbyState->GetActiveVoteSession().RemainingSeconds, 40);

	// 6. Verify Chat rate limit toggle & profanity filter toggle
	UMNA_ChatControllerComponent* ChatCtrl = NewObject<UMNA_ChatControllerComponent>();
	TestNotNull(TEXT("ChatCtrl instantiated for rate limit toggle test"), ChatCtrl);
	if (!ChatCtrl) return false;
	for (int32 i = 0; i < 20; ++i)
	{
		TestTrue(TEXT("Rate limit bypassed when bEnableChatRateLimiting=false"), ChatCtrl->TryConsumeRateLimitToken(500.0));
	}

	const FString UnmaskedMsg = UMNA_ChatStateComponent::SanitizeAndFilterChatMessage(TEXT("Say forbidden word"));
	TestEqual(TEXT("Profanity filter bypassed when bEnableProfanityFilter=false"), UnmaskedMsg, TEXT("Say forbidden word"));

	// 7. Verify Scoreboard dynamic ping tier thresholds (Good < 30ms, Fair <= 80ms)
	TestEqual(TEXT("50ms is Fair when ScoreboardGoodPingThresholdMs=30"),
		UMNA_ScoreboardWidget::FormatLatencyStatus(false, 50), TEXT("50 ms (良好)"));
	TestEqual(TEXT("95ms is High when ScoreboardFairPingThresholdMs=80"),
		UMNA_ScoreboardWidget::FormatLatencyStatus(false, 95), TEXT("95 ms (高延迟)"));

	// Clear override and confirm default settings restored cleanly
	UMNA_DeveloperSettings::ClearRuntimeConfigOverride();
	TestFalse(TEXT("HasRuntimeConfigOverride is false after ClearRuntimeConfigOverride"),
		UMNA_DeveloperSettings::HasRuntimeConfigOverride());
	TestEqual(TEXT("Active MaxNicknameLength restored to DeveloperSettings default"),
		UMNA_DeveloperSettings::GetActiveConfig().MaxNicknameLength, DevSettings->DefaultConfig.MaxNicknameLength);

	// 8. Verify built-in preset factories produce distinct valid configurations
	const FMNA_FeatureConfig DefaultPreset = FMNA_FeatureConfig::MakeDefaultPreset();
	const FMNA_FeatureConfig MinimalPreset = FMNA_FeatureConfig::MakeMinimalPreset();
	const FMNA_FeatureConfig CompetitivePreset = FMNA_FeatureConfig::MakeCompetitivePreset();
	const FMNA_FeatureConfig CoopCasualPreset = FMNA_FeatureConfig::MakeCoopCasualPreset();

	TestEqual(TEXT("DefaultPreset MaxNicknameLength is 24"), DefaultPreset.MaxNicknameLength, 24);
	TestTrue(TEXT("DefaultPreset enables WorldPingSystem"), DefaultPreset.bEnableWorldPingSystem);
	TestFalse(TEXT("MinimalPreset disables WorldPingSystem"), MinimalPreset.bEnableWorldPingSystem);
	TestFalse(TEXT("CompetitivePreset disables VoteKick"), CompetitivePreset.bEnableVoteKick);
	TestTrue(TEXT("CompetitivePreset enforces MatchRosterLock"), CompetitivePreset.bEnableMatchRosterLock);
	TestFalse(TEXT("CoopCasualPreset disables MatchRosterLock for drop-in play"), CoopCasualPreset.bEnableMatchRosterLock);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ChatAutoFadeAndWakeupTest,
	"MultiNetArch.Chat.UnfocusedAutoFadeAndWakeup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ChatAutoFadeAndWakeupTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("ChatState valid"), Fixture.ChatState);
	if (!Fixture.IsValid() || !Fixture.ChatState) return false;

	UMNA_DefaultChatWidget* ChatWidget = CreateWidget<UMNA_DefaultChatWidget>(Fixture.World, UMNA_DefaultChatWidget::StaticClass());
	TestNotNull(TEXT("UMNA_DefaultChatWidget created"), ChatWidget);
	if (!ChatWidget) return false;
	TestNotNull(TEXT("DefaultChatWidget has WidgetTree"), ChatWidget->WidgetTree.Get());
	if (!ChatWidget->WidgetTree) return false;

	ChatWidget->TakeWidget();
	ChatWidget->ForceSyncWithChatState();
	UScrollBox* ScrollBox = Cast<UScrollBox>(ChatWidget->WidgetTree->FindWidget(TEXT("MessageScrollBox")));
	UBorder* BgBorder = Cast<UBorder>(ChatWidget->WidgetTree->FindWidget(TEXT("BackgroundBorder")));
	UEditableTextBox* InputBox = Cast<UEditableTextBox>(ChatWidget->WidgetTree->FindWidget(TEXT("ChatInputBox")));
	TestNotNull(TEXT("DefaultChatWidget constructed MessageScrollBox"), ScrollBox);
	TestNotNull(TEXT("DefaultChatWidget constructed BackgroundBorder"), BgBorder);
	TestNotNull(TEXT("DefaultChatWidget constructed ChatInputBox"), InputBox);
	if (!ScrollBox || !BgBorder || !InputBox) return false;

	// 1. Push initial message while unfocused -> starts visible at opacity 1.0 & BackgroundBorder HitTestInvisible
	Fixture.ChatState->BroadcastChatMessage_Authority(
		TEXT("PLAYER_1"),
		TEXT("Alice"),
		TEXT("自动淡出测试消息 #1"),
		EMNA_ChatMessageType::Player,
		MNA_Tags::Chat_Channel_Global);

	TestFalse(TEXT("Chat input starts unfocused"), ChatWidget->IsChatInputOpen());
	TestEqual(TEXT("Unfocused BackgroundBorder is HitTestInvisible"), BgBorder->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestEqual(TEXT("1 message displayed in ScrollBox"), ChatWidget->GetDisplayedMessageCount(), 1);
	TestTrue(TEXT("Initial unfocused messages opacity is 1.0"),
		FMath::IsNearlyEqual(ChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f));
	TestEqual(TEXT("Initial unfocused ScrollBox visibility is HitTestInvisible"),
		ScrollBox->GetVisibility(), ESlateVisibility::HitTestInvisible);

	// 2. Before InactiveFadeDelay (default 7.0s): stays at opacity 1.0
	ChatWidget->SimulateInactiveTimeForTest(4.0f);
	TestTrue(TEXT("Messages stay at opacity 1.0 before InactiveFadeDelay elapses"),
		FMath::IsNearlyEqual(ChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f));
	TestEqual(TEXT("ScrollBox remains HitTestInvisible before fade completes"),
		ScrollBox->GetVisibility(), ESlateVisibility::HitTestInvisible);

	// 3. Mid-fade (7.5s total -> halfway through 1.0s FadeOutDuration): smoothly interpolating
	ChatWidget->SimulateInactiveTimeForTest(3.5f);
	TestTrue(TEXT("Messages opacity interpolates smoothly between 0 and 1 during fade window"),
		ChatWidget->GetMessagesRenderOpacity() > 0.1f && ChatWidget->GetMessagesRenderOpacity() < 0.9f);

	// 4. Past InactiveFadeDelay + FadeOutDuration: completely faded to 0.0 and Hidden
	ChatWidget->SimulateInactiveTimeForTest(2.0f);
	TestTrue(TEXT("Messages opacity reaches 0.0 after delay + fade duration"),
		FMath::IsNearlyEqual(ChatWidget->GetMessagesRenderOpacity(), 0.0f, 0.001f));
	TestTrue(TEXT("ScrollBox render opacity reaches 0.0"),
		FMath::IsNearlyEqual(ScrollBox->GetRenderOpacity(), 0.0f, 0.001f));
	TestEqual(TEXT("ScrollBox switches to Hidden once completely faded out"),
		ScrollBox->GetVisibility(), ESlateVisibility::Hidden);

	// 5. New incoming message wakes chat back to opacity 1.0 immediately
	Fixture.ChatState->BroadcastChatMessage_Authority(
		TEXT("PLAYER_2"),
		TEXT("Bob"),
		TEXT("新消息唤醒测试 #2"),
		EMNA_ChatMessageType::Player,
		MNA_Tags::Chat_Channel_Global);

	TestEqual(TEXT("2 messages retained in history"), ChatWidget->GetDisplayedMessageCount(), 2);
	TestTrue(TEXT("New message immediately wakes messages opacity back to 1.0"),
		FMath::IsNearlyEqual(ChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f));
	TestEqual(TEXT("ScrollBox wakes back to HitTestInvisible when unfocused"),
		ScrollBox->GetVisibility(), ESlateVisibility::HitTestInvisible);

	// 6. Fade out again, then OpenChatInput() -> immediately restores 1.0 and ESlateVisibility::Visible
	ChatWidget->SimulateInactiveTimeForTest(12.0f);
	TestEqual(TEXT("ScrollBox Hidden again after second inactivity period"),
		ScrollBox->GetVisibility(), ESlateVisibility::Hidden);

	ChatWidget->OpenChatInput();
	TestTrue(TEXT("Chat input is open"), ChatWidget->IsChatInputOpen());
	TestEqual(TEXT("Focused BackgroundBorder becomes Visible"), BgBorder->GetVisibility(), ESlateVisibility::Visible);
	TestTrue(TEXT("OpenChatInput immediately restores messages opacity to 1.0"),
		FMath::IsNearlyEqual(ChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f));
	TestEqual(TEXT("OpenChatInput sets ScrollBox to Visible for scrolling history"),
		ScrollBox->GetVisibility(), ESlateVisibility::Visible);
	TestEqual(TEXT("All historical messages remain intact on OpenChatInput"),
		ChatWidget->GetDisplayedMessageCount(), 2);

	// While open, inactivity simulation does NOT fade messages
	ChatWidget->SimulateInactiveTimeForTest(20.0f);
	TestTrue(TEXT("Focused chat never fades out"),
		FMath::IsNearlyEqual(ChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f));

	// Closing chat resets timer at 1.0, then fades out cleanly after delay
	ChatWidget->CloseChatInput();
	TestFalse(TEXT("Chat input closed"), ChatWidget->IsChatInputOpen());
	TestEqual(TEXT("Closed BackgroundBorder returns to HitTestInvisible"), BgBorder->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestTrue(TEXT("CloseChatInput keeps opacity at 1.0 initially"),
		FMath::IsNearlyEqual(ChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f));
	ChatWidget->SimulateInactiveTimeForTest(12.0f);
	TestTrue(TEXT("Unfocused chat fades to 0.0 after closing input"),
		FMath::IsNearlyEqual(ChatWidget->GetMessagesRenderOpacity(), 0.0f, 0.001f));
	TestEqual(TEXT("ScrollBox returns to Hidden after post-close fade"),
		ScrollBox->GetVisibility(), ESlateVisibility::Hidden);

	// RequestClearLocalChatHistory clears displayed entries on CoreDefaultChatWidget cleanly
	Fixture.ChatState->RequestClearLocalChatHistory();
	TestEqual(TEXT("RequestClearLocalChatHistory clears displayed message count to 0"), ChatWidget->GetDisplayedMessageCount(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_MandatoryPauseBlockingVoteTest,
	"MultiNetArch.PingAndVote.MandatoryPauseBlockingVoteAndModalWidget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_MandatoryPauseBlockingVoteTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	const auto P1 = Fixture.SpawnConnectedPlayer(TEXT("M_PLAYER_1"), TEXT("ChefOne"));
	const auto P2 = Fixture.SpawnConnectedPlayer(TEXT("M_PLAYER_2"), TEXT("ChefTwo"));
	const auto P3 = Fixture.SpawnConnectedPlayer(TEXT("M_PLAYER_3"), TEXT("ChefThree"));
	TestTrue(TEXT("All 3 connected players spawned"), P1.IsValid() && P2.IsValid() && P3.IsValid());
	if (!P1.IsValid() || !P2.IsValid() || !P3.IsValid()) return false;

	Fixture.LobbyState->SetHostStableId_Authority(TEXT("M_PLAYER_1"));
	TestTrue(TEXT("ChatControllerComponent sets PC->ShouldPerformFullTickWhenPaused() = true on Register"),
		P1.PC->ShouldPerformFullTickWhenPaused());

	// Non-privileged member cannot initiate mandatory pause blocking vote (MNA-P1-10)
	TestFalse(TEXT("Non-host Member M_PLAYER_2 cannot start mandatory blocking vote"),
		Fixture.LobbyState->StartMandatoryVoteSession_Authority(
			EMNA_VoteType::ReadyCheck, TEXT("UnauthorizedPause"), TEXT(""), TEXT("M_PLAYER_2"), TEXT("ChefTwo"), 0));

	// 1. Start Mandatory ReadyCheck by Host: verify NO auto-vote, world time paused, and bNoTimeLimit
	TestTrue(TEXT("StartMandatoryVoteSession_Authority succeeds for Host"),
		Fixture.LobbyState->StartMandatoryVoteSession_Authority(
			EMNA_VoteType::ReadyCheck,
			TEXT("全员就位强制确认"),
			TEXT(""),
			TEXT("M_PLAYER_1"),
			TEXT("ChefOne"),
			0));

	TestTrue(TEXT("IsMandatoryVoteActive() is true"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestTrue(TEXT("bIsMandatoryBlocking is true"), Fixture.LobbyState->GetActiveVoteSession().bIsMandatoryBlocking);
	TestTrue(TEXT("bNoTimeLimit is true"), Fixture.LobbyState->GetActiveVoteSession().bNoTimeLimit);
	TestEqual(TEXT("YesVoterIds starts at 0 (no initiator auto-vote)"), Fixture.LobbyState->GetActiveVoteSession().YesVoterIds.Num(), 0);
	TestEqual(TEXT("NoVoterIds starts at 0"), Fixture.LobbyState->GetActiveVoteSession().NoVoterIds.Num(), 0);
	TestEqual(TEXT("RequiredVoterCount equals 3 connected players"), Fixture.LobbyState->GetActiveVoteSession().RequiredVoterCount, 3);
	TestTrue(TEXT("IsWorldPausedByMandatoryVote() is true"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());
	TestTrue(TEXT("UWorld::IsPaused() is true via PauserPlayerState"), Fixture.World->IsPaused());

	// 2. Construct UMNA_MandatoryVoteWidget cleanly and verify Chinese topic/progress strings
	UMNA_MandatoryVoteWidget* ModalWidget = CreateWidget<UMNA_MandatoryVoteWidget>(Fixture.World, UMNA_MandatoryVoteWidget::StaticClass());
	TestNotNull(TEXT("UMNA_MandatoryVoteWidget constructed without errors"), ModalWidget);
	if (!ModalWidget) return false;
	ModalWidget->RefreshVoteDisplay();

	TestEqual(TEXT("ModalWidget displays Chinese topic title"),
		ModalWidget->GetDisplayedTopicText(), TEXT("全员就位强制确认"));
	TestFalse(TEXT("ModalWidget progress text is non-empty"),
		ModalWidget->GetDisplayedProgressText().IsEmpty());
	TestTrue(TEXT("ModalWidget progress text reflects 0 / 3 initial state"),
		ModalWidget->GetDisplayedProgressText().Contains(TEXT("0 / 3")));

	// 3. Advancing TickComponent by 9999 seconds NEVER expires bNoTimeLimit mandatory vote
	Fixture.LobbyState->TickComponent(9999.0f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Mandatory vote remains active after 9999s TickComponent"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestTrue(TEXT("World pause remains active after 9999s TickComponent"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());

	// 4. ReadyCheck unanimous rule: 1 No vote immediately fails and unpauses world
	TestTrue(TEXT("M_PLAYER_2 casts No vote"), Fixture.LobbyState->CastVote_Authority(TEXT("M_PLAYER_2"), false));
	TestFalse(TEXT("Mandatory ReadyCheck ends immediately on 1 No vote"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("Mandatory ReadyCheck result is Failed"), Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Failed);
	TestFalse(TEXT("IsWorldPausedByMandatoryVote() cleared on failure"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());
	TestFalse(TEXT("UWorld::IsPaused() cleared on failure"), Fixture.World->IsPaused());

	// 5. Start Mandatory ReadyCheck via /mreadycheck slash command -> unanimous 3/3 Yes passes and unpauses
	TestTrue(TEXT("/mreadycheck slash command starts mandatory vote"),
		P1.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/mreadycheck 挑战深渊领主")));
	TestTrue(TEXT("Mandatory vote active after /mreadycheck"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("Initiator has NOT auto-voted on /mreadycheck"), Fixture.LobbyState->GetActiveVoteSession().YesVoterIds.Num(), 0);
	TestTrue(TEXT("World paused again on /mreadycheck"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());

	TestTrue(TEXT("M_PLAYER_1 votes Yes"), Fixture.LobbyState->CastVote_Authority(TEXT("M_PLAYER_1"), true));
	TestTrue(TEXT("M_PLAYER_2 votes Yes"), Fixture.LobbyState->CastVote_Authority(TEXT("M_PLAYER_2"), true));
	ModalWidget->RefreshVoteDisplay();
	TestTrue(TEXT("ModalWidget progress updates to 2 / 3"),
		ModalWidget->GetDisplayedProgressText().Contains(TEXT("2 / 3")));
	TestTrue(TEXT("Still waiting for 3rd voter"), Fixture.LobbyState->IsMandatoryVoteActive());

	TestTrue(TEXT("M_PLAYER_3 votes Yes -> unanimous pass"), Fixture.LobbyState->CastVote_Authority(TEXT("M_PLAYER_3"), true));
	TestFalse(TEXT("Mandatory ReadyCheck resolved after 3/3 Yes"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("Mandatory ReadyCheck result is Passed"), Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Passed);
	TestFalse(TEXT("World unpaused after unanimous pass"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());
	TestFalse(TEXT("UWorld::IsPaused() false after unanimous pass"), Fixture.World->IsPaused());

	// 6. Start Mandatory Custom vote via /mvote -> majority (2/3 Yes) passes immediately and unpauses
	TestTrue(TEXT("/mvote slash command starts mandatory Custom vote"),
		P1.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/mvote 是否开启噩梦难度？")));
	TestTrue(TEXT("Mandatory Custom vote active"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("Custom vote starts with 0 Yes votes"), Fixture.LobbyState->GetActiveVoteSession().YesVoterIds.Num(), 0);

	TestTrue(TEXT("M_PLAYER_1 votes Yes (1/3)"), Fixture.LobbyState->CastVote_Authority(TEXT("M_PLAYER_1"), true));
	TestTrue(TEXT("Still active at 1/3 Yes"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestTrue(TEXT("M_PLAYER_3 votes Yes (2/3 majority reached)"), Fixture.LobbyState->CastVote_Authority(TEXT("M_PLAYER_3"), true));
	TestFalse(TEXT("Mandatory Custom vote resolves immediately at 2/3 majority"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("Mandatory Custom vote result is Passed"), Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Passed);
	TestFalse(TEXT("World unpaused after Custom majority pass"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());

	// 7. Disconnect safety (Anti-Softlock + Pauser reassignment): disconnecting undecided pauser resolves remaining voters
	TestTrue(TEXT("Start mandatory ReadyCheck before disconnect test"),
		Fixture.LobbyState->StartMandatoryVoteSession_Authority(
			EMNA_VoteType::ReadyCheck,
			TEXT("断线防卡死验证"),
			TEXT(""),
			TEXT("M_PLAYER_1"),
			TEXT("ChefOne"),
			0));
	TestTrue(TEXT("M_PLAYER_2 votes Yes"), Fixture.LobbyState->CastVote_Authority(TEXT("M_PLAYER_2"), true));
	TestTrue(TEXT("M_PLAYER_3 votes Yes (waiting only on M_PLAYER_1)"), Fixture.LobbyState->CastVote_Authority(TEXT("M_PLAYER_3"), true));
	TestTrue(TEXT("Vote still waiting on M_PLAYER_1 before disconnect"), Fixture.LobbyState->IsMandatoryVoteActive());

	// Simulate M_PLAYER_1 disconnecting from GameState->PlayerArray
	Fixture.GameState->RemovePlayerState(P1.PS);
	Fixture.LobbyState->TickComponent(0.1f, LEVELTICK_All, nullptr);
	TestFalse(TEXT("Disconnect reconciliation resolves remaining 2/2 Yes voters without softlock"),
		Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("Disconnect reconciliation result is Passed"),
		Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Passed);
	TestFalse(TEXT("World unpaused cleanly after disconnect resolution"),
		Fixture.LobbyState->IsWorldPausedByMandatoryVote());

	// 8. Feature toggle gate: disabling bEnableMandatoryBlockingVote blocks starting mandatory votes
	FMNA_FeatureConfig DisabledMandatoryCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	DisabledMandatoryCfg.bEnableMandatoryBlockingVote = false;
	ConfigGuard.Apply(DisabledMandatoryCfg);
	Fixture.LobbyState->SetHostStableId_Authority(TEXT("M_PLAYER_2"));
	TestFalse(TEXT("StartMandatoryVoteSession_Authority rejected when bEnableMandatoryBlockingVote=false"),
		Fixture.LobbyState->StartMandatoryVoteSession_Authority(
			EMNA_VoteType::Custom,
			TEXT("ShouldBeBlocked"),
			TEXT(""),
			TEXT("M_PLAYER_2"),
			TEXT("ChefTwo"),
			2));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_HostPrivilegeAndModeratorTest,
	"MultiNetArch.HostAuthority.PrivilegeAndModeratorProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_HostPrivilegeAndModeratorTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	const FString HostId = TEXT("HOST_SUPREME_001");
	const FString ModId = TEXT("MOD_HELPER_002");
	const FString MemberId = TEXT("CLIENT_MEMBER_003");

	const auto Host = Fixture.SpawnConnectedPlayer(HostId, TEXT("RoomHost"));
	const auto Mod = Fixture.SpawnConnectedPlayer(ModId, TEXT("RoomMod"));
	const auto Member = Fixture.SpawnConnectedPlayer(MemberId, TEXT("NormalClient"));
	TestTrue(TEXT("Host, Mod, and Member spawned"), Host.IsValid() && Mod.IsValid() && Member.IsValid());
	if (!Host.IsValid() || !Mod.IsValid() || !Member.IsValid()) return false;

	Fixture.LobbyState->SetHostStableId_Authority(HostId);

	// 1. Verify strict Host privilege vs non-host rejection
	TestTrue(TEXT("Host has strict manage privilege"), Fixture.LobbyState->HasControllerManagePrivilege(Host.PC, true));
	TestFalse(TEXT("Normal member lacks manage privilege"), Fixture.LobbyState->HasControllerManagePrivilege(Member.PC, false));

	TestFalse(TEXT("Non-host cannot kick another player"),
		Fixture.LobbyState->HostKickPlayer_Authority(Member.PC, ModId, TEXT("Unauthorized")));
	TestFalse(TEXT("Non-host cannot ban another player"),
		Fixture.LobbyState->HostBanPlayer_Authority(Member.PC, ModId, TEXT("RoomMod"), TEXT("Unauthorized")));
	TestFalse(TEXT("Non-host cannot mute another player"),
		Fixture.LobbyState->HostMutePlayerChat_Authority(Member.PC, ModId, 60.0f));

	FMNA_PlayerPermissionRecord UnauthorizedPerm = Fixture.LobbyState->GetEffectivePlayerPermission(ModId);
	UnauthorizedPerm.bCanSendChat = false;
	TestFalse(TEXT("Non-host cannot modify player permissions"),
		Fixture.LobbyState->HostSetPlayerPermissions_Authority(Member.PC, UnauthorizedPerm));

	FMNA_RoomBaseSettings UnauthorizedSettings = Fixture.LobbyState->GetRoomBaseSettings();
	UnauthorizedSettings.RoomName = TEXT("HackedRoom");
	TestFalse(TEXT("Non-host cannot update RoomBaseSettings"),
		Fixture.LobbyState->HostUpdateRoomBaseSettings_Authority(Member.PC, UnauthorizedSettings));

	Member.ChatCtrl->ServerTransferHost(MemberId);
	TestEqual(TEXT("Non-host ServerTransferHost is rejected; HostStableId unchanged"),
		Fixture.LobbyState->GetHostStableId(), HostId);

	// 2. Host cannot kick or ban themselves
	TestFalse(TEXT("Host cannot kick self"), Fixture.LobbyState->HostKickPlayer_Authority(Host.PC, HostId, TEXT("Self")));
	TestFalse(TEXT("Host cannot ban self"), Fixture.LobbyState->HostBanPlayer_Authority(Host.PC, HostId, TEXT("RoomHost"), TEXT("Self")));

	// 3. Promote Mod to Moderator and verify Moderator hierarchy & Host Supremacy protection
	FMNA_PlayerPermissionRecord PromoteMod = Fixture.LobbyState->GetEffectivePlayerPermission(ModId);
	PromoteMod.Role = EMNA_PlayerPrivilegeRole::Moderator;
	TestTrue(TEXT("Host promotes ModId to Moderator"),
		Fixture.LobbyState->HostSetPlayerPermissions_Authority(Host.PC, PromoteMod));
	TestEqual(TEXT("LobbyPlayerComponent replicates Moderator role"),
		Mod.LobbyPlayerComp->GetPrivilegeRole(), EMNA_PlayerPrivilegeRole::Moderator);
	TestTrue(TEXT("Moderator has general manage privilege"),
		Fixture.LobbyState->HasControllerManagePrivilege(Mod.PC, false));
	TestFalse(TEXT("Moderator does NOT have strict Host privilege"),
		Fixture.LobbyState->HasControllerManagePrivilege(Mod.PC, true));

	TestFalse(TEXT("Moderator CANNOT kick Host"),
		Fixture.LobbyState->HostKickPlayer_Authority(Mod.PC, HostId, TEXT("Mutiny")));
	TestFalse(TEXT("Moderator CANNOT ban Host"),
		Fixture.LobbyState->HostBanPlayer_Authority(Mod.PC, HostId, TEXT("RoomHost"), TEXT("Mutiny")));
	TestFalse(TEXT("Moderator CANNOT mute Host"),
		Fixture.LobbyState->HostMutePlayerChat_Authority(Mod.PC, HostId, 120.0f));
	TestFalse(TEXT("Moderator CANNOT modify RoomBaseSettings when bRestrictSettingsChangesToHost=true"),
		Fixture.LobbyState->HostUpdateRoomBaseSettings_Authority(Mod.PC, UnauthorizedSettings));

	TestTrue(TEXT("Moderator CAN mute normal Member"),
		Fixture.LobbyState->HostMutePlayerChat_Authority(Mod.PC, MemberId, 60.0f));
	float RemMute = 0.0f;
	TestFalse(TEXT("Muted Member cannot send chat"), Fixture.LobbyState->CanPlayerSendChat(MemberId, RemMute));
	TestTrue(TEXT("Remaining mute duration > 0"), RemMute > 0.0f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_HostPerPlayerPermissionsTest,
	"MultiNetArch.HostAuthority.PerPlayerPermissionsEnforcement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_HostPerPlayerPermissionsTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	TestNotNull(TEXT("ChatState valid"), Fixture.ChatState);
	if (!Fixture.IsValid() || !Fixture.LobbyState || !Fixture.ChatState) return false;

	const FString HostId = TEXT("PERM_HOST_01");
	const FString ClientId = TEXT("PERM_CLIENT_02");
	const auto Host = Fixture.SpawnConnectedPlayer(HostId, TEXT("ChefHost"));
	const auto Client = Fixture.SpawnConnectedPlayer(ClientId, TEXT("GuestClient"));
	TestTrue(TEXT("Host and Client spawned"), Host.IsValid() && Client.IsValid());
	if (!Host.IsValid() || !Client.IsValid()) return false;

	Fixture.LobbyState->SetHostStableId_Authority(HostId);

	auto CountPublicPlayerMessages = [&Fixture]() -> int32
	{
		int32 Count = 0;
		for (const FMNA_ChatMessageItem& Msg : Fixture.ChatState->GetChatHistory())
		{
			if (Msg.MessageType == EMNA_ChatMessageType::Player) ++Count;
		}
		return Count;
	};

	// 1. Restrict Client chat, world ping, vote initiation, and ready toggle
	FMNA_PlayerPermissionRecord RestrictedPerm = Fixture.LobbyState->GetEffectivePlayerPermission(ClientId);
	RestrictedPerm.bCanSendChat = false;
	RestrictedPerm.bCanPlaceWorldPing = false;
	RestrictedPerm.bCanInitiateVote = false;
	RestrictedPerm.bCanToggleReady = false;
	TestTrue(TEXT("Host restricts Client permissions"),
		Fixture.LobbyState->HostSetPlayerPermissions_Authority(Host.PC, RestrictedPerm));

	// Chat blocked for restricted Client, allowed for Host
	Client.ChatCtrl->ServerSendChatMessage(TEXT("Hello from restricted client"), MNA_Tags::Chat_Channel_Global);
	TestEqual(TEXT("Restricted client's chat message is blocked on server"), CountPublicPlayerMessages(), 0);

	Host.ChatCtrl->ServerSendChatMessage(TEXT("Hello from supreme host"), MNA_Tags::Chat_Channel_Global);
	TestEqual(TEXT("Host chat message broadcasts normally"), CountPublicPlayerMessages(), 1);

	// Ping blocked for restricted Client, allowed for Host
	TestFalse(TEXT("CanPlayerPlaceWorldPing is false for restricted Client"), Fixture.LobbyState->CanPlayerPlaceWorldPing(ClientId));
	TestEqual(TEXT("AddWorldPing_Authority returns 0 for restricted Client"),
		Fixture.LobbyState->AddWorldPing_Authority(ClientId, TEXT("GuestClient"), EMNA_PingType::Location, FVector(100.f, 0.f, 0.f)), 0);
	TestTrue(TEXT("AddWorldPing_Authority succeeds for Host"),
		Fixture.LobbyState->AddWorldPing_Authority(HostId, TEXT("ChefHost"), EMNA_PingType::Danger, FVector(200.f, 0.f, 0.f)) > 0);

	// Normal & Mandatory Vote blocked for restricted Client, allowed for Host, and VoteKick against Host blocked
	TestFalse(TEXT("CanPlayerInitiateVote is false for restricted Client"), Fixture.LobbyState->CanPlayerInitiateVote(ClientId));
	TestFalse(TEXT("StartVoteSession_Authority blocked for restricted Client"),
		Fixture.LobbyState->StartVoteSession_Authority(EMNA_VoteType::ReadyCheck, TEXT("ClientCheck"), TEXT(""), ClientId, TEXT("GuestClient"), 20, 2));
	TestFalse(TEXT("StartMandatoryVoteSession_Authority blocked for restricted Client"),
		Fixture.LobbyState->StartMandatoryVoteSession_Authority(EMNA_VoteType::Custom, TEXT("ClientMandatory"), TEXT(""), ClientId, TEXT("GuestClient"), 2));

	// Restore Client vote initiation, verify VoteKick on Host is STILL strictly rejected
	RestrictedPerm.bCanInitiateVote = true;
	Fixture.LobbyState->HostSetPlayerPermissions_Authority(Host.PC, RestrictedPerm);
	TestFalse(TEXT("VoteKick targeting Host is strictly rejected"),
		Fixture.LobbyState->StartVoteSession_Authority(EMNA_VoteType::KickPlayer, TEXT("KickHost"), HostId, ClientId, TEXT("GuestClient"), 20, 2));

	// Ready toggle blocked for restricted Client
	Client.ChatCtrl->ServerSetLobbyReady(true);
	TestFalse(TEXT("ServerSetLobbyReady blocked when bCanToggleReady == false"), Client.LobbyPlayerComp->IsLobbyReady());

	// Host always retains full unrestricted permissions
	float HostMuteRem = 0.0f;
	TestTrue(TEXT("Host always retains CanPlayerSendChat"), Fixture.LobbyState->CanPlayerSendChat(HostId, HostMuteRem));
	TestTrue(TEXT("Host always retains CanPlayerPlaceWorldPing"), Fixture.LobbyState->CanPlayerPlaceWorldPing(HostId));
	TestTrue(TEXT("Host always retains CanPlayerInitiateVote"), Fixture.LobbyState->CanPlayerInitiateVote(HostId));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_HostKickBanAndPreLoginTest,
	"MultiNetArch.HostAuthority.KickBanPreLoginAndNoGracePawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_HostKickBanAndPreLoginTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedSaveSlot SaveSlotGuard(TEXT("MNA_UnitTest_HostAuthorityBans"));
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	UMNA_SessionSubsystem* SessionSub = Fixture.GetSessionSubsystem();
	TestNotNull(TEXT("SessionSubsystem valid"), SessionSub);
	if (!SessionSub) return false;

	const FString HostId = TEXT("KICKBAN_HOST_01");
	const FString KickedId = TEXT("KICKED_CLIENT_02");
	const FString BannedId = TEXT("BANNED_CLIENT_03");

	const auto Host = Fixture.SpawnConnectedPlayer(HostId, TEXT("MasterHost"), true);
	const auto Kicked = Fixture.SpawnConnectedPlayer(KickedId, TEXT("RowdyGuest"), true);
	const auto Banned = Fixture.SpawnConnectedPlayer(BannedId, TEXT("GrieferTroll"), true);
	TestTrue(TEXT("Host, Kicked, and Banned players with pawns spawned"),
		Host.IsValid() && Kicked.IsValid() && Banned.IsValid() && Kicked.Pawn != nullptr && Banned.Pawn != nullptr);
	if (!Host.IsValid() || !Kicked.IsValid() || !Banned.IsValid() || !Kicked.Pawn || !Banned.Pawn) return false;

	Fixture.LobbyState->SetHostStableId_Authority(HostId);
	const FString PreBanToken = SessionSub->IssueReconnectToken_Authority(BannedId);

	// 1. HostKickPlayer_Authority disconnects player AND prevents ReconnectGracePeriod from preserving their Pawn
	TestTrue(TEXT("HostKickPlayer_Authority succeeds on KickedId"),
		Fixture.LobbyState->HostKickPlayer_Authority(Host.PC, KickedId, TEXT("挂机清理")));
	TestFalse(TEXT("Kicked player does NOT leave a preserved grace pawn"),
		Fixture.LobbyState->HasPendingReconnectPawn(KickedId));
	TestTrue(TEXT("Kicked player's pawn was destroyed"),
		Kicked.Pawn->IsActorBeingDestroyed());

	// 2. HostBanPlayer_Authority records ban, destroys pawn without grace slot, revokes token, and blocks HandleGameModePreLogin
	TestTrue(TEXT("HostBanPlayer_Authority succeeds on BannedId"),
		Fixture.LobbyState->HostBanPlayer_Authority(Host.PC, BannedId, TEXT("GrieferTroll"), TEXT("恶意捣乱")));
	TestTrue(TEXT("IsPlayerBanned returns true for BannedId"), Fixture.LobbyState->IsPlayerBanned(BannedId));
	TestEqual(TEXT("HostBanRecords contains 1 entry"), Fixture.LobbyState->GetHostBanRecords().Num(), 1);
	TestFalse(TEXT("Banned player does NOT leave a preserved grace pawn"),
		Fixture.LobbyState->HasPendingReconnectPawn(BannedId));
	TestTrue(TEXT("Banned player's pawn was destroyed"),
		Banned.Pawn->IsActorBeingDestroyed());

	FString PreLoginError;
	const FString RevokedOptions = FString::Printf(TEXT("?StableId=%s?MNAToken=%s"), *BannedId, *PreBanToken);
	TestFalse(TEXT("HandleGameModePreLogin rejects banned player"),
		UMNA_LobbyStateComponent::HandleGameModePreLogin(Fixture.World, RevokedOptions, TEXT("127.0.0.1"), FUniqueNetIdRepl(), PreLoginError));
	TestFalse(TEXT("PreLogin rejection sets non-empty error message"), PreLoginError.IsEmpty());

	// 3. HostUnbanPlayer_Authority removes ban; old revoked token remains rejected, while fresh join or re-issued token succeeds
	TestTrue(TEXT("HostUnbanPlayer_Authority succeeds"),
		Fixture.LobbyState->HostUnbanPlayer_Authority(Host.PC, BannedId));
	TestFalse(TEXT("IsPlayerBanned is false after unban"), Fixture.LobbyState->IsPlayerBanned(BannedId));

	FString StaleTokenError;
	TestFalse(TEXT("Previously revoked reconnect token stays rejected after unban"),
		UMNA_LobbyStateComponent::HandleGameModePreLogin(Fixture.World, RevokedOptions, TEXT("127.0.0.1"), FUniqueNetIdRepl(), StaleTokenError));

	FString FreshJoinError;
	TestTrue(TEXT("Unbanned player can rejoin cleanly without stale token"),
		UMNA_LobbyStateComponent::HandleGameModePreLogin(Fixture.World, TEXT(""), TEXT("127.0.0.1"), FUniqueNetIdRepl(), FreshJoinError));

	const FString FreshToken = SessionSub->IssueReconnectToken_Authority(BannedId);
	const FString FreshTokenOptions = FString::Printf(TEXT("?StableId=%s?MNAToken=%s"), *BannedId, *FreshToken);
	FString PostUnbanError;
	TestTrue(TEXT("Unbanned player allowed with freshly issued reconnect token"),
		UMNA_LobbyStateComponent::HandleGameModePreLogin(Fixture.World, FreshTokenOptions, TEXT("127.0.0.1"), FUniqueNetIdRepl(), PostUnbanError));

	// 4. Verify UMNA_SaveGameSubsystem persistent ban round-trip using RAII isolated GUID save slot
	UMNA_SaveGameSubsystem* SaveSubA = NewObject<UMNA_SaveGameSubsystem>(Fixture.GameInstance);
	UMNA_SaveGameSubsystem* SaveSubB = NewObject<UMNA_SaveGameSubsystem>(Fixture.GameInstance);
	TestNotNull(TEXT("SaveSubA created with GameInstance Outer"), SaveSubA);
	TestNotNull(TEXT("SaveSubB created with GameInstance Outer"), SaveSubB);
	if (!SaveSubA || !SaveSubB) return false;

	SaveSubA->SetSaveSlotNameOverride(SaveSlotGuard.GetSlotName());
	SaveSubB->SetSaveSlotNameOverride(SaveSlotGuard.GetSlotName());

	FMNA_HostBanRecord SavedRecord;
	SavedRecord.StablePlayerId = BannedId;
	SavedRecord.Nickname = TEXT("GrieferTroll");
	SavedRecord.Reason = TEXT("跨局封禁验证");
	SaveSubA->AddOrUpdateHostBanRecord(SavedRecord, true);

	TestTrue(TEXT("SaveSubB loads persisted host ban record from disk"), SaveSubB->LoadHostAuthorityData());
	TestTrue(TEXT("SaveSubB recognizes persisted BannedId"), SaveSubB->IsPlayerBanned(BannedId));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_HostRoomSettingsAndAdminWidgetTest,
	"MultiNetArch.HostAuthority.RoomSettingsAndAdminWidget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_HostRoomSettingsAndAdminWidgetTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;

	// Disable token-bucket rate limit so we isolate ChatSlowModeSeconds cleanly
	FMNA_FeatureConfig TestCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	TestCfg.bEnableChatRateLimiting = false;
	TestCfg.bEnableSpamDuplicateDetection = false;
	ConfigGuard.Apply(TestCfg);

	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	TestNotNull(TEXT("ChatState valid"), Fixture.ChatState);
	if (!Fixture.IsValid() || !Fixture.LobbyState || !Fixture.ChatState) return false;

	UMNA_SessionSubsystem* SessionSub = Fixture.GetSessionSubsystem();
	TestNotNull(TEXT("SessionSubsystem valid"), SessionSub);
	if (!SessionSub) return false;

	const FString HostId = TEXT("SETTINGS_HOST_01");
	const FString ClientId = TEXT("SETTINGS_CLIENT_02");

	const auto Host = Fixture.SpawnConnectedPlayer(HostId, TEXT("HostOwner"));
	const auto Client = Fixture.SpawnConnectedPlayer(ClientId, TEXT("ClientPeer"));
	TestTrue(TEXT("Host and Client spawned"), Host.IsValid() && Client.IsValid());
	if (!Host.IsValid() || !Client.IsValid()) return false;

	Fixture.LobbyState->SetHostStableId_Authority(HostId);

	// 1. Update RoomBaseSettings: lock room, MaxPlayers = 2, ChatSlowModeSeconds = 10s
	FMNA_RoomBaseSettings Settings;
	Settings.RoomName = TEXT("主厨精锐测试房");
	Settings.MaxPlayers = 2;
	Settings.bRoomLocked = true;
	Settings.ChatSlowModeSeconds = 10.0f;
	TestTrue(TEXT("Host updates RoomBaseSettings"),
		Fixture.LobbyState->HostUpdateRoomBaseSettings_Authority(Host.PC, Settings));
	TestEqual(TEXT("RoomDisplayName synced with RoomBaseSettings.RoomName"),
		Fixture.LobbyState->GetRoomDisplayName(), TEXT("主厨精锐测试房"));

	FString LockError;
	TestFalse(TEXT("Locked room rejects new stranger at PreLogin"),
		UMNA_LobbyStateComponent::HandleGameModePreLogin(Fixture.World, TEXT(""), TEXT("127.0.0.1"), FUniqueNetIdRepl(), LockError));

	// Forged offline token claiming HostId MUST NOT bypass bRoomLocked!
	const FString ForgedHostOptions = FString::Printf(TEXT("?StableId=%s?MNAToken=%s"),
		*HostId, *UMNA_IdentitySubsystem::ComputeIdentityToken(HostId));
	FString ForgedHostError;
	TestFalse(TEXT("Forged offline token for HostId is rejected on locked room"),
		UMNA_LobbyStateComponent::HandleGameModePreLogin(Fixture.World, ForgedHostOptions, TEXT("127.0.0.1"), FUniqueNetIdRepl(), ForgedHostError));

	// Server-issued reconnect token for HostId IS exempt from bRoomLocked
	const FString IssuedHostToken = SessionSub->IssueReconnectToken_Authority(HostId);
	const FString HostReconnectOptions = FString::Printf(TEXT("?StableId=%s?MNAToken=%s"), *HostId, *IssuedHostToken);
	FString HostLoginError;
	TestTrue(TEXT("Server-verified Host is exempt from bRoomLocked at PreLogin"),
		UMNA_LobbyStateComponent::HandleGameModePreLogin(Fixture.World, HostReconnectOptions, TEXT("127.0.0.1"), FUniqueNetIdRepl(), HostLoginError));

	// Unlock room, verify MaxPlayers = 2 still blocks 3rd stranger since 2 players are already in GS->PlayerArray
	Settings.bRoomLocked = false;
	Fixture.LobbyState->HostUpdateRoomBaseSettings_Authority(Host.PC, Settings);
	FString CapError;
	TestFalse(TEXT("MaxPlayers = 2 rejects 3rd stranger at PreLogin"),
		UMNA_LobbyStateComponent::HandleGameModePreLogin(Fixture.World, TEXT(""), TEXT("127.0.0.1"), FUniqueNetIdRepl(), CapError));

	// 2. Verify ChatSlowModeSeconds = 10s throttles non-host Client while Host is exempt
	auto CountMessagesFromSender = [&Fixture](const FString& SenderStableId) -> int32
	{
		int32 Count = 0;
		for (const FMNA_ChatMessageItem& Msg : Fixture.ChatState->GetChatHistory())
		{
			if (Msg.MessageType == EMNA_ChatMessageType::Player && Msg.SenderStableId == SenderStableId) ++Count;
		}
		return Count;
	};

	Client.ChatCtrl->ServerSendChatMessage(TEXT("第一条正常发言"), MNA_Tags::Chat_Channel_Global);
	Client.ChatCtrl->ServerSendChatMessage(TEXT("慢速冷却内的第二条发言"), MNA_Tags::Chat_Channel_Global);
	TestEqual(TEXT("Client 1st message passes, immediate 2nd message blocked by ChatSlowModeSeconds"),
		CountMessagesFromSender(ClientId), 1);

	Host.ChatCtrl->ServerSendChatMessage(TEXT("房主发言一"), MNA_Tags::Chat_Channel_Global);
	Host.ChatCtrl->ServerSendChatMessage(TEXT("房主发言二"), MNA_Tags::Chat_Channel_Global);
	TestEqual(TEXT("Host is exempt from ChatSlowModeSeconds and sends both messages"),
		CountMessagesFromSender(HostId), 2);

	// 3. Construct UMNA_HostAdminWidget cleanly in headless mode and verify high-contrast RoomNameInputBox
	UMNA_HostAdminWidget* AdminWidget = CreateWidget<UMNA_HostAdminWidget>(Fixture.World, UMNA_HostAdminWidget::StaticClass());
	TestNotNull(TEXT("UMNA_HostAdminWidget constructs cleanly in headless mode"), AdminWidget);
	if (!AdminWidget) return false;

	AdminWidget->RefreshAdminDisplay();
	UEditableTextBox* NameBox = AdminWidget->WidgetTree
		? Cast<UEditableTextBox>(AdminWidget->WidgetTree->FindWidget(TEXT("RoomNameInputBox")))
		: nullptr;
	TestNotNull(TEXT("UMNA_HostAdminWidget builds RoomNameInputBox in WidgetTree"), NameBox);
	if (NameBox)
	{
		TestEqual(TEXT("RoomNameInputBox syncs RoomBaseSettings.RoomName"),
			NameBox->GetText().ToString(), TEXT("主厨精锐测试房"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_MandatoryVoteSpectatorExclusionTest,
	"MultiNetArch.PingAndVote.MandatoryVoteSpectatorExclusion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_MandatoryVoteSpectatorExclusionTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	const FString Id1 = TEXT("SPEC_TEST_PLAYER_1");
	const FString Id2 = TEXT("SPEC_TEST_PLAYER_2");
	const FString SpecId = TEXT("SPEC_TEST_SPECTATOR_3");

	const auto P1 = Fixture.SpawnConnectedPlayer(Id1, TEXT("ActiveChef1"), true, FVector(300.f, 200.f, 120.f), true);
	const auto P2 = Fixture.SpawnConnectedPlayer(Id2, TEXT("ActiveChef2"), true, FVector(300.f, 200.f, 120.f), true);
	const auto P3 = Fixture.SpawnConnectedPlayer(SpecId, TEXT("SpectatorChef3"), true, FVector(300.f, 200.f, 120.f), true);
	TestTrue(TEXT("All 3 players spawned"), P1.IsValid() && P2.IsValid() && P3.IsValid());
	if (!P1.IsValid() || !P2.IsValid() || !P3.IsValid()) return false;

	Fixture.LobbyState->SetHostStableId_Authority(Id1);

	// Enter MNA Spectator mode WITHOUT setting engine PS->IsOnlyASpectator()
	TestTrue(TEXT("P3 enters MNA spectator mode"), Fixture.LobbyState->EnterPlayerSpectator_Authority(P3.PC, false));
	TestTrue(TEXT("P3 LobbyPlayerComp reports IsSpectating() == true"), P3.LobbyPlayerComp->IsSpectating());
	TestFalse(TEXT("P3 PS->IsOnlyASpectator() remains false to isolate MNA spectator check"), P3.PS->IsOnlyASpectator());

	// Attach RAII LocalPlayers to verify SyncMandatoryVoteModalUI & bManageMandatoryVoteInputExternally
	MNA_TestFixtures::FMNA_ScopedLocalPlayer LocalP1(P1.PC);
	MNA_TestFixtures::FMNA_ScopedLocalPlayer LocalP3(P3.PC);
	TestTrue(TEXT("LocalPlayers attached cleanly"), LocalP1.IsValid() && LocalP3.IsValid());
	if (!LocalP1.IsValid() || !LocalP3.IsValid()) return false;

	P1.ChatCtrl->bManageMandatoryVoteInputExternally = true;
	TArray<bool> P1ModalEvents;
	TArray<bool> P3ModalEvents;
	P1.ChatCtrl->OnMandatoryVoteModalStateChangedNative.AddLambda([&P1ModalEvents](bool bActive) { P1ModalEvents.Add(bActive); });
	P3.ChatCtrl->OnMandatoryVoteModalStateChangedNative.AddLambda([&P3ModalEvents](bool bActive) { P3ModalEvents.Add(bActive); });

	FMNA_MandatoryVoteOptions Options;
	Options.VoteType = EMNA_VoteType::ReadyCheck;
	Options.TopicTitle = TEXT("开店投票排除观战者");
	Options.InitiatorStableId = Id1;
	Options.InitiatorNickname = TEXT("ActiveChef1");
	TestTrue(TEXT("StartMandatoryVoteSessionWithOptions_Authority succeeds for Host"),
		Fixture.LobbyState->StartMandatoryVoteSessionWithOptions_Authority(Options));

	TestEqual(TEXT("RequiredVoterCount excludes MNA spectator (2 instead of 3)"),
		Fixture.LobbyState->GetActiveVoteSession().RequiredVoterCount, 2);
	TestFalse(TEXT("Spectator cannot cast a vote via CastVote_Authority"),
		Fixture.LobbyState->CastVote_Authority(SpecId, true));
	TestTrue(TEXT("Active P1 ShouldShowMandatoryVoteModal() is true"), P1.ChatCtrl->ShouldShowMandatoryVoteModal());
	TestFalse(TEXT("MNA Spectator P3 ShouldShowMandatoryVoteModal() is false"), P3.ChatCtrl->ShouldShowMandatoryVoteModal());

	P1.ChatCtrl->TickComponent(0.016f, LEVELTICK_All, nullptr);
	P3.ChatCtrl->TickComponent(0.016f, LEVELTICK_All, nullptr);

	TestNotNull(TEXT("Active player receives mandatory vote modal widget"), P1.ChatCtrl->GetActiveMandatoryVoteWidget());
	TestNull(TEXT("MNA Spectator does NOT receive mandatory vote modal widget"), P3.ChatCtrl->GetActiveMandatoryVoteWidget());
	TestEqual(TEXT("External input mode leaves P1 bShowMouseCursor untouched"), P1.PC->bShowMouseCursor, false);
	TestFalse(TEXT("External input mode leaves P1 MoveInput untouched"), P1.PC->IsMoveInputIgnored());
	TestEqual(TEXT("P1 OnMandatoryVoteModalStateChangedNative fired once with true"), P1ModalEvents.Num(), 1);
	if (P1ModalEvents.Num() == 1) TestTrue(TEXT("P1 modal event value is true"), P1ModalEvents[0]);
	TestEqual(TEXT("P3 OnMandatoryVoteModalStateChangedNative never fired for spectator"), P3ModalEvents.Num(), 0);

	// Verify UMNA_MandatoryVoteWidget excludes MNA spectator from VoterListBox and exposes CardVBox
	UMNA_MandatoryVoteWidget* VoteWidget = P1.ChatCtrl->GetActiveMandatoryVoteWidget();
	if (VoteWidget)
	{
		VoteWidget->RefreshVoteDisplay();
		TestTrue(TEXT("Widget progress displays 0 / 2"), VoteWidget->GetDisplayedProgressText().Contains(TEXT("0 / 2")));
		UVerticalBox* VoterBox = VoteWidget->WidgetTree ? Cast<UVerticalBox>(VoteWidget->WidgetTree->FindWidget(TEXT("VoterListBox"))) : nullptr;
		UVerticalBox* CardVBox = VoteWidget->WidgetTree ? Cast<UVerticalBox>(VoteWidget->WidgetTree->FindWidget(TEXT("CardVBox"))) : nullptr;
		TestNotNull(TEXT("VoterListBox exists in WidgetTree"), VoterBox);
		TestNotNull(TEXT("CardVBox exists in WidgetTree for subclass extension"), CardVBox);
		if (VoterBox)
		{
			TestEqual(TEXT("VoterListBox renders only 2 active voters (spectator excluded)"), VoterBox->GetChildrenCount(), 2);
		}
	}

	// Active voters approve -> passes 2/2 and notifies modal close
	TestTrue(TEXT("P1 casts Yes"), Fixture.LobbyState->CastVote_Authority(Id1, true));
	TestTrue(TEXT("Vote remains active waiting for P2"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestTrue(TEXT("P2 casts Yes -> passes 2/2 without spectator"), Fixture.LobbyState->CastVote_Authority(Id2, true));
	TestFalse(TEXT("Vote resolves cleanly"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("Vote result is Passed"), Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Passed);

	P1.ChatCtrl->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestNull(TEXT("P1 modal widget removed after resolution"), P1.ChatCtrl->GetActiveMandatoryVoteWidget());
	TestEqual(TEXT("P1 OnMandatoryVoteModalStateChangedNative fired close (false)"), P1ModalEvents.Num(), 2);
	if (P1ModalEvents.Num() == 2) TestFalse(TEXT("P1 second modal event value is false"), P1ModalEvents[1]);

	// Verify internal input takeover mode (!bManageMandatoryVoteInputExternally) toggles on transitions only
	P1.ChatCtrl->bManageMandatoryVoteInputExternally = false;
	Options.bPauseWorld = false;
	TestTrue(TEXT("Start second vote to verify internal input lock transition"),
		Fixture.LobbyState->StartMandatoryVoteSessionWithOptions_Authority(Options));
	P1.ChatCtrl->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Internal input mode enables bShowMouseCursor on open"), P1.PC->bShowMouseCursor);
	TestTrue(TEXT("Internal input mode ignores move input on open"), P1.PC->IsMoveInputIgnored());

	P1.PC->bShowMouseCursor = false;
	P1.ChatCtrl->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestFalse(TEXT("Internal input mode does NOT repeatedly overwrite bShowMouseCursor while active"), P1.PC->bShowMouseCursor);

	Fixture.LobbyState->CancelVoteSession_Authority();
	P1.ChatCtrl->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestFalse(TEXT("Internal input mode clears MoveInput ignore on close"), P1.PC->IsMoveInputIgnored());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_MandatoryVoteOptionsNoPauseAndPreemptTest,
	"MultiNetArch.PingAndVote.MandatoryVoteOptionsNoPauseAndPreempt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_MandatoryVoteOptionsNoPauseAndPreemptTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	const FString Id1 = TEXT("OPT_PLAYER_1");
	const FString Id2 = TEXT("OPT_PLAYER_2");
	const auto P1 = Fixture.SpawnConnectedPlayer(Id1, TEXT("ChefOne"));
	TestTrue(TEXT("P1 spawned"), P1.IsValid());
	if (!P1.IsValid()) return false;

	// 1. Verify "SYSTEM" string backdoor is rejected on StartMandatoryVoteSessionWithOptions_Authority (MNA-P1-10)
	FMNA_MandatoryVoteOptions SoloOpts;
	SoloOpts.VoteType = EMNA_VoteType::ReadyCheck;
	SoloOpts.TopicTitle = TEXT("单人开店确认");
	SoloOpts.InitiatorStableId = TEXT("SYSTEM");
	SoloOpts.InitiatorNickname = TEXT("ChefOne");
	SoloOpts.bPauseWorld = false;

	TestFalse(TEXT("Untrusted InitiatorStableId='SYSTEM' string backdoor is rejected"),
		Fixture.LobbyState->StartMandatoryVoteSessionWithOptions_Authority(SoloOpts));

	// Explicit authoritative system entry point StartMandatoryVoteSession_System succeeds cleanly
	TestTrue(TEXT("1P StartMandatoryVoteSession_System returns true"),
		Fixture.LobbyState->StartMandatoryVoteSession_System(SoloOpts));
	TestFalse(TEXT("bPauseWorld=false keeps IsWorldPausedByMandatoryVote false"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());
	TestFalse(TEXT("bPauseWorld=false keeps UWorld::IsPaused false"), Fixture.World->IsPaused());
	TestTrue(TEXT("P1 casts Yes to pass 1P mandatory vote"), Fixture.LobbyState->CastVote_Authority(Id1, true));
	TestFalse(TEXT("1P vote resolves immediately after CastVote_Authority"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("1P LastResult is Passed"), Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Passed);

	// 2. Add P2, start a casual vote, then preempt it via StartMandatoryVoteSession_System + bPreemptNonMandatoryVote=true
	const auto P2 = Fixture.SpawnConnectedPlayer(Id2, TEXT("ChefTwo"));
	TestTrue(TEXT("P2 spawned"), P2.IsValid());
	if (!P2.IsValid()) return false;

	TestTrue(TEXT("Start casual non-mandatory vote first"),
		Fixture.LobbyState->StartVoteSession_Authority(EMNA_VoteType::Custom, TEXT("CasualChatVote"), TEXT(""), Id2, TEXT("ChefTwo"), 30, 0));
	TestTrue(TEXT("Casual vote is active"), Fixture.LobbyState->IsVoteInProgress() && !Fixture.LobbyState->IsMandatoryVoteActive());

	FMNA_MandatoryVoteOptions PreemptOpts;
	PreemptOpts.VoteType = EMNA_VoteType::ReadyCheck;
	PreemptOpts.TopicTitle = TEXT("双人强制开店");
	PreemptOpts.InitiatorNickname = TEXT("ChefOne");
	PreemptOpts.bPauseWorld = false;
	PreemptOpts.bPreemptNonMandatoryVote = true;

	TestTrue(TEXT("Preempting casual vote via StartMandatoryVoteSession_System succeeds"),
		Fixture.LobbyState->StartMandatoryVoteSession_System(PreemptOpts));
	TestTrue(TEXT("Mandatory vote is now active"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestFalse(TEXT("Mandatory vote stored bPauseWorld = false"), Fixture.LobbyState->GetActiveVoteSession().bPauseWorld);
	TestFalse(TEXT("World stays unpaused with bPauseWorld = false"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());
	TestFalse(TEXT("UWorld::IsPaused remains false"), Fixture.World->IsPaused());
	TestTrue(TEXT("P1 casts Yes (1/2)"), Fixture.LobbyState->CastVote_Authority(Id1, true));
	TestTrue(TEXT("P1 is recorded in YesVoterIds"), Fixture.LobbyState->GetActiveVoteSession().YesVoterIds.Contains(Id1));

	// P2 rejects -> ReadyCheck immediately resolves as Failed
	TestTrue(TEXT("P2 casts No vote"), Fixture.LobbyState->CastVote_Authority(Id2, false));
	TestFalse(TEXT("Vote ended on rejection"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("LastResult is Failed"), Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Failed);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_MandatoryVoteNoShrinkGraceAndPreIdentityMigrationTest,
	"MultiNetArch.PingAndVote.NoShrinkGraceAndPreIdentityMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_MandatoryVoteNoShrinkGraceAndPreIdentityMigrationTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	const FString Id1 = TEXT("NOSHRINK_HOST_01");
	const FString PreId2 = TEXT("TEMP_PRE_ID_02");
	const FString PermId2 = TEXT("PERM_GUID_PLAYER_02_ABCDEF");

	const auto P1 = Fixture.SpawnConnectedPlayer(Id1, TEXT("HostChef"), true);
	const auto P2 = Fixture.SpawnConnectedPlayer(PreId2, TEXT("TempGuest"), true);
	TestTrue(TEXT("P1 and P2 spawned"), P1.IsValid() && P2.IsValid());
	if (!P1.IsValid() || !P2.IsValid()) return false;

	Fixture.LobbyState->SetHostStableId_Authority(Id1);

	// 1. Pre-Identity StableId migration test: start vote while P2 has PreId2, P2 votes Yes, then ServerRegisterClientIdentity updates P2 -> PermId2
	FMNA_MandatoryVoteOptions MigrateOpts;
	MigrateOpts.VoteType = EMNA_VoteType::ReadyCheck;
	MigrateOpts.TopicTitle = TEXT("身份升级迁移验证");
	MigrateOpts.InitiatorStableId = Id1;
	MigrateOpts.InitiatorNickname = TEXT("HostChef");
	MigrateOpts.bPauseWorld = false;
	MigrateOpts.bAllowDisconnectShrink = false;
	TestTrue(TEXT("Vote started before P2 identity registration"),
		Fixture.LobbyState->StartMandatoryVoteSessionWithOptions_Authority(MigrateOpts));
	TestTrue(TEXT("P2 casts early Yes under PreId2"), Fixture.LobbyState->CastVote_Authority(PreId2, true));
	TestTrue(TEXT("YesVoterIds contains PreId2 before identity update"),
		Fixture.LobbyState->GetActiveVoteSession().YesVoterIds.Contains(PreId2));

	P2.ChatCtrl->ServerRegisterClientIdentity(PermId2, TEXT("VerifiedChefTwo"));
	TestFalse(TEXT("Old PreId2 migrated out of YesVoterIds"),
		Fixture.LobbyState->GetActiveVoteSession().YesVoterIds.Contains(PreId2));
	TestTrue(TEXT("New PermId2 preserved P2's Yes vote"),
		Fixture.LobbyState->GetActiveVoteSession().YesVoterIds.Contains(PermId2));
	TestEqual(TEXT("RequiredVoterCount stays 2 after migration"),
		Fixture.LobbyState->GetActiveVoteSession().RequiredVoterCount, 2);
	TestTrue(TEXT("P1 casts Yes -> 2/2 passes cleanly"), Fixture.LobbyState->CastVote_Authority(Id1, true));
	TestEqual(TEXT("Migrated vote passed"), Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Passed);

	// 2. !bAllowDisconnectShrink test: 2P mandatory vote, P1 votes Yes, P2 disconnects into grace -> MUST NOT auto-pass 1/1
	FMNA_MandatoryVoteOptions NoShrinkOpts;
	NoShrinkOpts.VoteType = EMNA_VoteType::ReadyCheck;
	NoShrinkOpts.TopicTitle = TEXT("断线宽限不缩减人数验证");
	NoShrinkOpts.InitiatorStableId = Id1;
	NoShrinkOpts.InitiatorNickname = TEXT("HostChef");
	NoShrinkOpts.bPauseWorld = true;
	NoShrinkOpts.bAllowDisconnectShrink = false;

	TestTrue(TEXT("No-shrink mandatory vote started"),
		Fixture.LobbyState->StartMandatoryVoteSessionWithOptions_Authority(NoShrinkOpts));
	TestTrue(TEXT("P1 casts Yes (1/2)"), Fixture.LobbyState->CastVote_Authority(Id1, true));
	TestTrue(TEXT("Vote is active at 1/2"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestFalse(TEXT("bAllowDisconnectShrink stored as false"), Fixture.LobbyState->GetActiveVoteSession().bAllowDisconnectShrink);
	TestTrue(TEXT("World is paused"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());

	// Simulate P2 unexpected logout with ReconnectGracePeriod
	Fixture.LobbyState->HandleGameModePreLogout_Authority(P2.PC);
	Fixture.GameState->RemovePlayerState(P2.PS);
	Fixture.LobbyState->HandleGameModePostLogout_Authority(P2.PC);

	TestTrue(TEXT("P2 has pending reconnect grace pawn"), Fixture.LobbyState->HasPendingReconnectPawn(PermId2));
	TestTrue(TEXT("Vote MUST remain active (no 1/1 auto-pass while teammate is in grace)"),
		Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("RequiredVoterCount stays 2 during disconnect grace"),
		Fixture.LobbyState->GetActiveVoteSession().RequiredVoterCount, 2);
	TestTrue(TEXT("World remains paused while waiting for disconnected teammate"),
		Fixture.LobbyState->IsWorldPausedByMandatoryVote());

	// Ticking must keep 2/2 and never shrink or auto-pass
	Fixture.LobbyState->TickComponent(0.1f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Vote stays active after TickComponent during grace"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("RequiredVoterCount stays 2 after TickComponent"),
		Fixture.LobbyState->GetActiveVoteSession().RequiredVoterCount, 2);

	// Grace expiration cancels cleanly instead of silently passing without teammate
	Fixture.LobbyState->AdvanceReconnectGraceTime_Authority(120.0f);
	TestFalse(TEXT("P2 grace expired"), Fixture.LobbyState->HasPendingReconnectPawn(PermId2));
	TestFalse(TEXT("Vote cancelled upon grace expiration"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("Result is Cancelled on tracked voter grace expiration"),
		Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Cancelled);
	TestFalse(TEXT("World pause cleared when vote cancels on grace expiration"),
		Fixture.LobbyState->IsWorldPausedByMandatoryVote());
	TestFalse(TEXT("UWorld::IsPaused() cleared cleanly"), Fixture.World->IsPaused());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_MandatoryVoteZeroPlayerEmptyRoomUnpauseTest,
	"MultiNetArch.PingAndVote.ZeroPlayerEmptyRoomClearsWorldPause",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_MandatoryVoteZeroPlayerEmptyRoomUnpauseTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	const FString Id1 = TEXT("EMPTY_ROOM_P1");
	const FString Id2 = TEXT("EMPTY_ROOM_P2");
	const auto P1 = Fixture.SpawnConnectedPlayer(Id1, TEXT("ChefOne"), true);
	const auto P2 = Fixture.SpawnConnectedPlayer(Id2, TEXT("ChefTwo"), true);
	TestTrue(TEXT("P1 and P2 spawned"), P1.IsValid() && P2.IsValid());
	if (!P1.IsValid() || !P2.IsValid()) return false;

	Fixture.LobbyState->SetHostStableId_Authority(Id1);

	FMNA_MandatoryVoteOptions Opts;
	Opts.VoteType = EMNA_VoteType::ReadyCheck;
	Opts.TopicTitle = TEXT("空房强制解除世界暂停验证");
	Opts.InitiatorStableId = Id1;
	Opts.InitiatorNickname = TEXT("ChefOne");
	Opts.bPauseWorld = true;
	Opts.bAllowDisconnectShrink = false;

	TestTrue(TEXT("Mandatory pause vote started"), Fixture.LobbyState->StartMandatoryVoteSessionWithOptions_Authority(Opts));
	TestTrue(TEXT("World paused while players connected"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());
	TestTrue(TEXT("UWorld::IsPaused() is true"), Fixture.World->IsPaused());

	// Both players disconnect -> 0 connected eligible voters remain on DS
	Fixture.LobbyState->HandleGameModePreLogout_Authority(P1.PC);
	Fixture.GameState->RemovePlayerState(P1.PS);
	Fixture.LobbyState->HandleGameModePostLogout_Authority(P1.PC);
	TestTrue(TEXT("Vote remains paused while P2 is still connected"), Fixture.LobbyState->IsMandatoryVoteActive());

	Fixture.LobbyState->HandleGameModePreLogout_Authority(P2.PC);
	Fixture.GameState->RemovePlayerState(P2.PS);
	Fixture.LobbyState->HandleGameModePostLogout_Authority(P2.PC);

	TestFalse(TEXT("Vote immediately resolves when 0 connected eligible voters remain"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("Empty room vote resolves as Cancelled"), Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Cancelled);
	TestFalse(TEXT("IsWorldPausedByMandatoryVote cleared on empty DS"), Fixture.LobbyState->IsWorldPausedByMandatoryVote());
	TestFalse(TEXT("UWorld::IsPaused() cleared on empty DS"), Fixture.World->IsPaused());

	AWorldSettings* WS = Fixture.World->GetWorldSettings();
	TestNotNull(TEXT("WorldSettings valid for PauserPlayerState check"), WS);
	if (WS)
	{
		TestNull(TEXT("WorldSettings PauserPlayerState cleared on empty DS"), WS->GetPauserPlayerState());
	}

	return true;
}

// ============================================================================
// Wave 3A Security & Regression Suite:
// 1. Password Anti-Pass-the-Hash, Server CSPRNG Reconnect Tokens,
//    One-Time Identity Lock, Anti-Hijack & Ban Re-Check (MNA-P0-01 / MNA-P0-02)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_PasswordAuthAndReconnectTokenSecurityTest,
	"MultiNetArch.Security.PasswordAntiPassTheHashAndReconnectToken",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_PasswordAuthAndReconnectTokenSecurityTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedClientProfileSlot ProfileGuard(TEXT("MNA_SecTestProfile"));
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	FMNA_FeatureConfig TestCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	TestCfg.DefaultLobbyMapPath.Empty();
	TestCfg.DefaultGameMapPath.Empty();
	ConfigGuard.Apply(TestCfg);

	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	UMNA_SessionSubsystem* SessionSub = Fixture.GetSessionSubsystem();
	TestNotNull(TEXT("SessionSubsystem valid"), SessionSub);
	if (!SessionSub) return false;

	// 1. Password room anti Pass-the-Hash, no MNA_PWD_HASH advertisement & URL-encoded special characters verification
	const FString RawSecret = TEXT("Chef&Secret?2026");

	IOnlineSessionPtr SessionInterface = Online::GetSessionInterface(Fixture.World);
	if (SessionInterface.IsValid() && SessionInterface->GetNamedSession(NAME_GameSession) == nullptr)
	{
		ON_SCOPE_EXIT
		{
			if (SessionInterface.IsValid() && SessionInterface->GetNamedSession(NAME_GameSession) != nullptr)
			{
				SessionInterface->DestroySession(NAME_GameSession);
			}
		};

		FMNA_SessionCreateParams CreateParams;
		CreateParams.RoomName = TEXT("MNA_SecTestPwdRoom");
		CreateParams.Password = RawSecret;
		CreateParams.MaxPlayers = 4;
		CreateParams.bIsLAN = true;
		CreateParams.LobbyMapPath.Empty();
		CreateParams.GameMapPath.Empty();
		SessionSub->HostLobbyWithParams(CreateParams);

		if (FNamedOnlineSession* CreatedSession = SessionInterface->GetNamedSession(NAME_GameSession))
		{
			bool bAdvertisedHasPwd = false;
			TestTrue(TEXT("SessionSettings advertises MNA_HAS_PWD == true"),
				CreatedSession->SessionSettings.Get(FName(TEXT("MNA_HAS_PWD")), bAdvertisedHasPwd) && bAdvertisedHasPwd);
			FString LeakedPwdHash;
			TestFalse(TEXT("SessionSettings MUST NOT advertise legacy MNA_PWD_HASH"),
				CreatedSession->SessionSettings.Get(FName(TEXT("MNA_PWD_HASH")), LeakedPwdHash));
			TestFalse(TEXT("SessionSettings map contains zero MNA_PWD_HASH keys"),
				CreatedSession->SessionSettings.Settings.Contains(FName(TEXT("MNA_PWD_HASH"))));
		}

		SessionInterface->DestroySession(NAME_GameSession);
	}

	SessionSub->SetActiveRoomPassword(RawSecret);
	TestTrue(TEXT("HasActivePassword reports true after setting password"), SessionSub->HasActivePassword());

	FString PwdErr;
	TestTrue(TEXT("URL-encoded raw password passes EvaluatePreLogin"),
		SessionSub->EvaluatePreLogin(TEXT("Joiner_1"), TEXT("?MNAPwd=Chef%26Secret%3F2026"), PwdErr));
	TestFalse(TEXT("Wrong raw password rejected by EvaluatePreLogin"),
		SessionSub->EvaluatePreLogin(TEXT("Joiner_1"), TEXT("?MNAPwd=WrongPassword"), PwdErr));

	const FString StaticHash = UMNA_SessionSubsystem::ComputePasswordHash(RawSecret);
	TestFalse(TEXT("Legacy ComputePasswordHash replay is rejected (anti Pass-the-Hash)"),
		SessionSub->EvaluatePreLogin(TEXT("Joiner_1"), FString::Printf(TEXT("?MNAPwd=%s"), *StaticHash), PwdErr));
	SessionSub->SetActiveRoomPassword(TEXT(""));

	// 2. Server-issued CSPRNG reconnect token vs offline forged ComputeIdentityToken
	const FString LegitId = TEXT("LEGIT_RECONNECT_ID_001");
	SessionSub->BeginMatchLockRoster({ LegitId });

	const FString IssuedToken = SessionSub->IssueReconnectToken_Authority(LegitId);
	TestFalse(TEXT("IssueReconnectToken_Authority returns non-empty token"), IssuedToken.IsEmpty());
	TestTrue(TEXT("VerifyReconnectToken_Authority accepts server-issued token"),
		SessionSub->VerifyReconnectToken_Authority(LegitId, IssuedToken));

	const FString OfflineForgedToken = UMNA_IdentitySubsystem::ComputeIdentityToken(LegitId);
	TestFalse(TEXT("VerifyReconnectToken_Authority rejects offline ComputeIdentityToken"),
		SessionSub->VerifyReconnectToken_Authority(LegitId, OfflineForgedToken));

	FString ReconnectErr;
	TestTrue(TEXT("EvaluatePreLogin admits whitelisted player with server-issued reconnect token"),
		SessionSub->EvaluatePreLogin(TEXT("NewNullNetId"),
			FString::Printf(TEXT("?StableId=%s?MNAToken=%s"), *LegitId, *IssuedToken), ReconnectErr));

	FString ForgeErr;
	TestFalse(TEXT("EvaluatePreLogin rejects offline ComputeIdentityToken forgery"),
		SessionSub->EvaluatePreLogin(TEXT("NewNullNetId"),
			FString::Printf(TEXT("?StableId=%s?MNAToken=%s"), *LegitId, *OfflineForgedToken), ForgeErr));
	TestTrue(TEXT("Forged token rejection reports identity token failure"), ForgeErr.Contains(TEXT("持久身份令牌校验失败")));

	SessionSub->RevokeReconnectToken_Authority(LegitId);
	TestFalse(TEXT("Revoked server reconnect token is immediately rejected"),
		SessionSub->VerifyReconnectToken_Authority(LegitId, IssuedToken));
	SessionSub->EndMatchUnlockRoster();

	// 3. ServerRegisterClientIdentity: one-time lock, offline Host / Grace-Pawn hijack blocking, and ban re-check
	const FString HostId = TEXT("SEC_OFFLINE_HOST_001");
	const FString GraceId = TEXT("SEC_GRACE_OWNER_002");
	const FString BannedId = TEXT("SEC_BANNED_EVADER_003");

	const auto Host = Fixture.SpawnConnectedPlayer(HostId, TEXT("RealHost"), true);
	const auto GraceOwner = Fixture.SpawnConnectedPlayer(GraceId, TEXT("GraceOwner"), true);
	TestTrue(TEXT("Host and GraceOwner spawned"), Host.IsValid() && GraceOwner.IsValid() && GraceOwner.Pawn != nullptr);
	if (!Host.IsValid() || !GraceOwner.IsValid() || !GraceOwner.Pawn) return false;

	Fixture.LobbyState->SetHostStableId_Authority(HostId);
	const FString GraceToken = SessionSub->IssueReconnectToken_Authority(GraceId);

	// Disconnect GraceOwner into grace period so GraceId is reserved offline with a preserved Pawn
	TestTrue(TEXT("GraceOwner pawn preserved for 60s"),
		Fixture.LobbyState->PreserveDisconnectedPlayerPawn_Authority(GraceOwner.PC, GraceId, 60.0f));
	Fixture.GameState->RemovePlayerState(GraceOwner.PS);

	// Also simulate Host temporarily offline while HostStableId remains reserved
	Fixture.GameState->RemovePlayerState(Host.PS);
	TestTrue(TEXT("Offline HostStableId is reserved offline"), Fixture.LobbyState->IsStableIdReservedOffline_Authority(HostId));
	TestTrue(TEXT("Offline GraceId is reserved offline"), Fixture.LobbyState->IsStableIdReservedOffline_Authority(GraceId));

	// 3a. Remote attacker tries to hijack offline HostId via ServerRegisterClientIdentity -> isolated derived ID, zero Host privilege!
	const auto HostAttacker = Fixture.SpawnConnectedPlayer(TEXT("TEMP_ATK_1"), TEXT("HostAttacker"), false);
	TestTrue(TEXT("HostAttacker spawned"), HostAttacker.IsValid());
	if (!HostAttacker.IsValid()) return false;

	HostAttacker.ChatCtrl->ServerRegisterClientIdentity(HostId, TEXT("FakeHost"));
	const FString AssignedAttackerId = UMNA_IdentityLibrary::ResolvePlayerStableId(HostAttacker.PS);
	TestNotEqual(TEXT("Remote attacker claiming offline HostId receives isolated derived ID"), AssignedAttackerId, HostId);
	TestFalse(TEXT("Remote attacker does NOT gain Host privilege"), Fixture.LobbyState->HasControllerHostPrivilege(HostAttacker.PC));

	// 3b. One-time handshake lock: subsequent ServerRegisterClientIdentity call is strictly ignored
	HostAttacker.ChatCtrl->ServerRegisterClientIdentity(TEXT("SECOND_SWAP_ATTEMPT_999"), TEXT("SwapAttempt"));
	TestEqual(TEXT("One-time handshake lock prevents subsequent identity swap"),
		UMNA_IdentityLibrary::ResolvePlayerStableId(HostAttacker.PS), AssignedAttackerId);

	// 3c. Remote attacker tries to steal offline GraceOwner's preserved pawn without valid token -> blocked!
	const auto GraceAttacker = Fixture.SpawnConnectedPlayer(TEXT("TEMP_ATK_2"), TEXT("PawnThief"), false);
	TestTrue(TEXT("GraceAttacker spawned"), GraceAttacker.IsValid());
	if (!GraceAttacker.IsValid()) return false;

	GraceAttacker.ChatCtrl->ServerRegisterClientIdentity(GraceId, TEXT("PawnThief"));
	TestNotEqual(TEXT("Remote attacker claiming offline GraceId receives isolated derived ID"),
		UMNA_IdentityLibrary::ResolvePlayerStableId(GraceAttacker.PS), GraceId);
	TestNull(TEXT("Remote attacker does NOT steal preserved grace pawn"), GraceAttacker.PC->GetPawn());
	TestTrue(TEXT("Original GraceOwner grace record remains intact"), Fixture.LobbyState->HasPendingReconnectPawn(GraceId));

	// 3d. Legitimate returning GraceOwner presents server-issued token via ServerRegisterClientIdentityWithToken -> restores ID & Pawn!
	const auto LegitReturner = Fixture.SpawnConnectedPlayer(TEXT("TEMP_RET_3"), TEXT("ReturningChef"), false);
	TestTrue(TEXT("LegitReturner spawned"), LegitReturner.IsValid());
	if (!LegitReturner.IsValid()) return false;

	LegitReturner.ChatCtrl->ServerRegisterClientIdentityWithToken(GraceId, TEXT("GraceOwner"), GraceToken);
	TestEqual(TEXT("Token-verified returner acquires original GraceId"),
		UMNA_IdentityLibrary::ResolvePlayerStableId(LegitReturner.PS), GraceId);
	TestTrue(TEXT("Token-verified returner re-possesses preserved Pawn"), LegitReturner.PC->GetPawn() == GraceOwner.Pawn);
	TestFalse(TEXT("Grace record cleared after authorized return"), Fixture.LobbyState->HasPendingReconnectPawn(GraceId));

	// 3e. Ban re-check on ServerRegisterClientIdentity immediately kicks remote evader claiming a banned GUID
	Fixture.GameState->AddPlayerState(Host.PS);
	TestTrue(TEXT("Host bans BannedId"),
		Fixture.LobbyState->HostBanPlayer_Authority(Host.PC, BannedId, TEXT("BannedEvader"), TEXT("BanEvasionTest")));

	const auto BannedEvader = Fixture.SpawnConnectedPlayer(TEXT("TEMP_EVADER_4"), TEXT("SneakyGuest"), true);
	TestTrue(TEXT("BannedEvader spawned"), BannedEvader.IsValid());
	if (!BannedEvader.IsValid()) return false;

	BannedEvader.ChatCtrl->ServerRegisterClientIdentity(BannedId, TEXT("SneakyGuest"));
	TestTrue(TEXT("Remote player claiming banned GUID during handshake is disconnected/destroyed immediately"),
		BannedEvader.PC->IsActorBeingDestroyed());

	return true;
}

// ============================================================================
// 2. Fail-Closed Authority (LobbyState == nullptr), All Server RPC _Validate,
//    7 ServerHost* RPCs + ServerTransferHost, WorldPing NaN/Cooldown & Slash Cmds
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_FailClosedAndServerRpcValidationTest,
	"MultiNetArch.Security.FailClosedAndServerRpcValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_FailClosedAndServerRpcValidationTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	FMNA_FeatureConfig TestCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	TestCfg.bEnableChatRateLimiting = false;
	TestCfg.bEnableSpamDuplicateDetection = false;
	TestCfg.bEnableSpectatorSystem = true;
	TestCfg.bHoldLateJoinersInSpectator = true;
	ConfigGuard.Apply(TestCfg);

	// --- Part A: Fail-Closed when LobbyState == nullptr (MNA-P0-03) ---
	{
		MNA_TestFixtures::FMNA_ScopedTestWorld::FOptions NoLobbyOpts;
		NoLobbyOpts.WorldName = FName(TEXT("MNA_FailClosedNoLobbyWorld"));
		NoLobbyOpts.bSpawnGameState = true;
		NoLobbyOpts.bAddLobbyState = false;
		NoLobbyOpts.bAddChatState = true;
		NoLobbyOpts.bAttachMockNetDriver = true;

		MNA_TestFixtures::FMNA_ScopedTestWorld NoLobbyWorld(NoLobbyOpts);
		TestTrue(TEXT("NoLobbyWorld valid"), NoLobbyWorld.IsValid());
		TestNull(TEXT("UMNA_LobbyStateComponent is absent in NoLobbyWorld"), UMNA_LobbyStateComponent::Get(NoLobbyWorld.World));
		if (!NoLobbyWorld.IsValid()) return false;

		UMNA_SessionSubsystem* NoLobbySession = NoLobbyWorld.GetSessionSubsystem();
		TestNotNull(TEXT("NoLobbyWorld SessionSubsystem valid"), NoLobbySession);
		if (!NoLobbySession) return false;

		const auto LocalHost = NoLobbyWorld.SpawnConnectedPlayer(TEXT("FC_LOCAL_HOST"), TEXT("LocalHost"));
		const auto RemoteClient = NoLobbyWorld.SpawnConnectedPlayer(TEXT("FC_REMOTE_CLIENT"), TEXT("RemoteClient"));
		TestTrue(TEXT("LocalHost and RemoteClient spawned"), LocalHost.IsValid() && RemoteClient.IsValid());
		if (!LocalHost.IsValid() || !RemoteClient.IsValid()) return false;

		MNA_TestFixtures::FMNA_ScopedLocalPlayer HostLP(LocalHost.PC);
		TestTrue(TEXT("LocalHost is local controller"), LocalHost.PC->IsLocalController());
		TestFalse(TEXT("RemoteClient is non-local controller"), RemoteClient.PC->IsLocalController());

		const FString BannedTarget = TEXT("FC_BANNED_TARGET_99");
		NoLobbySession->BanFromCurrentSession(BannedTarget, TEXT("FailClosedTest"), false);
		TestTrue(TEXT("BannedTarget recorded in SessionSubsystem"), NoLobbySession->IsPlayerBannedFromSession(BannedTarget));

		// Remote non-local client MUST be denied /unban and ServerRequestApplyNetSimPreset when LobbyState == nullptr
		RemoteClient.ChatCtrl->TryExecuteServerSlashCommand(FString::Printf(TEXT("/unban %s"), *BannedTarget));
		TestTrue(TEXT("Fail-Closed: remote client /unban rejected when LobbyState == nullptr"),
			NoLobbySession->IsPlayerBannedFromSession(BannedTarget));

		RemoteClient.ChatCtrl->ServerRequestApplyNetSimPreset(EMNA_NetSimPreset::SeverePacketLoss);
		TestEqual(TEXT("Fail-Closed: remote client ServerRequestApplyNetSimPreset rejected when LobbyState == nullptr"),
			UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(NoLobbyWorld.World), EMNA_NetSimPreset::Off);

		// Local ListenServer host IS authorized when LobbyState == nullptr
		LocalHost.ChatCtrl->TryExecuteServerSlashCommand(FString::Printf(TEXT("/unban %s"), *BannedTarget));
		TestFalse(TEXT("Local host /unban succeeds when LobbyState == nullptr"),
			NoLobbySession->IsPlayerBannedFromSession(BannedTarget));

#if DO_ENABLE_NET_TEST
		LocalHost.ChatCtrl->ServerRequestApplyNetSimPreset(EMNA_NetSimPreset::MildJitter);
		TestEqual(TEXT("Local host ServerRequestApplyNetSimPreset succeeds when LobbyState == nullptr"),
			UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(NoLobbyWorld.World), EMNA_NetSimPreset::MildJitter);
#endif
	}

	// --- Part B: Full world RPC _Validate, 7 ServerHost* RPCs + ServerTransferHost, WorldPing NaN/Cooldown & Slash Cmds ---
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Full validation test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	TestNotNull(TEXT("ChatState valid"), Fixture.ChatState);
	if (!Fixture.IsValid() || !Fixture.LobbyState || !Fixture.ChatState) return false;

	const FString HostId = TEXT("RPC_HOST_01");
	const FString ModId = TEXT("RPC_MOD_02");
	const FString MemberId = TEXT("RPC_MEMBER_03");
	const FString LateSpecId = TEXT("RPC_LATESPEC_04");

	const auto Host = Fixture.SpawnConnectedPlayer(HostId, TEXT("RpcHost"), true);
	const auto Mod = Fixture.SpawnConnectedPlayer(ModId, TEXT("RpcMod"), true);
	const auto Member = Fixture.SpawnConnectedPlayer(MemberId, TEXT("NormalClient"), true);
	const auto LateSpec = Fixture.SpawnConnectedPlayer(LateSpecId, TEXT("WaitingGuest"), true);
	TestTrue(TEXT("All 4 core actors spawned"), Host.IsValid() && Mod.IsValid() && Member.IsValid() && LateSpec.IsValid());
	if (!Host.IsValid() || !Mod.IsValid() || !Member.IsValid() || !LateSpec.IsValid()) return false;

	Fixture.LobbyState->SetHostStableId_Authority(HostId);

	// Promote Mod to Moderator and put LateSpec into waiting spectator hold
	FMNA_PlayerPermissionRecord PromoteModRec = Fixture.LobbyState->GetEffectivePlayerPermission(ModId);
	PromoteModRec.Role = EMNA_PlayerPrivilegeRole::Moderator;
	TestTrue(TEXT("Host promotes Mod to Moderator"), Fixture.LobbyState->HostSetPlayerPermissions_Authority(Host.PC, PromoteModRec));
	TestTrue(TEXT("LateSpec placed into waiting spectator hold"), Fixture.LobbyState->EnterPlayerSpectator_Authority(LateSpec.PC, true));

	// 1. ServerSendChatMessage_Validate: oversized packet (>1024) & forged ChannelTag interception
	const FString Valid1024 = FString::ChrN(1024, TEXT('A'));
	const FString Oversized1025 = FString::ChrN(1025, TEXT('A'));
	TestTrue(TEXT("ServerSendChatMessage_Validate accepts 1024-char Global message"),
		Member.ChatCtrl->ServerSendChatMessage_Validate(Valid1024, MNA_Tags::Chat_Channel_Global));
	TestTrue(TEXT("ServerSendChatMessage_Validate accepts Party channel"),
		Member.ChatCtrl->ServerSendChatMessage_Validate(TEXT("Party msg"), MNA_Tags::Chat_Channel_Party));
	TestTrue(TEXT("ServerSendChatMessage_Validate accepts empty default channel tag"),
		Member.ChatCtrl->ServerSendChatMessage_Validate(TEXT("Default msg"), FGameplayTag()));
	TestFalse(TEXT("ServerSendChatMessage_Validate rejects oversized 1025-char payload"),
		Member.ChatCtrl->ServerSendChatMessage_Validate(Oversized1025, MNA_Tags::Chat_Channel_Global));
	TestFalse(TEXT("ServerSendChatMessage_Validate rejects forged Chat_Channel_Announcement"),
		Member.ChatCtrl->ServerSendChatMessage_Validate(TEXT("Fake Announcement"), MNA_Tags::Chat_Channel_Announcement));
	TestFalse(TEXT("ServerSendChatMessage_Validate rejects forged Chat_Channel_System"),
		Member.ChatCtrl->ServerSendChatMessage_Validate(TEXT("Fake System"), MNA_Tags::Chat_Channel_System));
	TestFalse(TEXT("ServerSendChatMessage_Validate rejects forged Chat_Channel_Whisper"),
		Member.ChatCtrl->ServerSendChatMessage_Validate(TEXT("Fake Whisper"), MNA_Tags::Chat_Channel_Whisper));

	// 2. All 7 ServerHost* RPCs + ServerTransferHost (positive Host vs negative Member/Mod unauthorized)
	struct FRpcFeedbackCapture
	{
		bool bLastSuccess = false;
		FString LastActionTag;
		int32 Count = 0;

		void Record(bool bSuccess, const FString& ActionTag, const FString& /*Msg*/)
		{
			bLastSuccess = bSuccess;
			LastActionTag = ActionTag;
			++Count;
		}
	};
	FRpcFeedbackCapture HostFb, ModFb, MemberFb;
	Host.ChatCtrl->OnHostAdminActionFeedback.AddLambda([&HostFb](bool bS, const FString& T, const FString& M) { HostFb.Record(bS, T, M); });
	Mod.ChatCtrl->OnHostAdminActionFeedback.AddLambda([&ModFb](bool bS, const FString& T, const FString& M) { ModFb.Record(bS, T, M); });
	Member.ChatCtrl->OnHostAdminActionFeedback.AddLambda([&MemberFb](bool bS, const FString& T, const FString& M) { MemberFb.Record(bS, T, M); });

	const float QuietNaN = std::numeric_limits<float>::quiet_NaN();

	// (a) ServerHostMutePlayerChat (+ _Validate NaN/bounds)
	TestFalse(TEXT("ServerHostMutePlayerChat_Validate rejects NaN duration"),
		Host.ChatCtrl->ServerHostMutePlayerChat_Validate(MemberId, QuietNaN));
	TestFalse(TEXT("ServerHostMutePlayerChat_Validate rejects >86400s duration"),
		Host.ChatCtrl->ServerHostMutePlayerChat_Validate(MemberId, 99999.0f));

	Member.ChatCtrl->ServerHostMutePlayerChat(ModId, 60.0f);
	TestFalse(TEXT("Member ServerHostMutePlayerChat rejected"), MemberFb.bLastSuccess);
	Mod.ChatCtrl->ServerHostMutePlayerChat(HostId, 60.0f);
	TestFalse(TEXT("Moderator ServerHostMutePlayerChat against Host rejected"), ModFb.bLastSuccess);
	Host.ChatCtrl->ServerHostMutePlayerChat(MemberId, 60.0f);
	TestTrue(TEXT("Host ServerHostMutePlayerChat succeeds"), HostFb.bLastSuccess && HostFb.LastActionTag == TEXT("MutePlayerChat"));
	Host.ChatCtrl->ServerHostMutePlayerChat(MemberId, 0.0f);
	TestTrue(TEXT("Host ServerHostMutePlayerChat(0) unmutes"), HostFb.bLastSuccess);

	// (b) ServerHostSetPlayerPermissions
	FMNA_PlayerPermissionRecord TestPerm = Fixture.LobbyState->GetEffectivePlayerPermission(MemberId);
	TestPerm.bCanPlaceWorldPing = false;
	Member.ChatCtrl->ServerHostSetPlayerPermissions(TestPerm);
	TestFalse(TEXT("Member ServerHostSetPlayerPermissions rejected"), MemberFb.bLastSuccess);
	Host.ChatCtrl->ServerHostSetPlayerPermissions(TestPerm);
	TestTrue(TEXT("Host ServerHostSetPlayerPermissions succeeds"), HostFb.bLastSuccess && HostFb.LastActionTag == TEXT("SetPlayerPermissions"));
	TestFalse(TEXT("Member ping disabled by RPC"), Fixture.LobbyState->CanPlayerPlaceWorldPing(MemberId));
	TestPerm.bCanPlaceWorldPing = true;
	Host.ChatCtrl->ServerHostSetPlayerPermissions(TestPerm);
	TestTrue(TEXT("Host restores Member ping permission"), Fixture.LobbyState->CanPlayerPlaceWorldPing(MemberId));

	// (c) ServerHostUpdateRoomBaseSettings (+ _Validate NaN)
	FMNA_RoomBaseSettings NaNSettings = Fixture.LobbyState->GetRoomBaseSettings();
	NaNSettings.ChatSlowModeSeconds = QuietNaN;
	TestFalse(TEXT("ServerHostUpdateRoomBaseSettings_Validate rejects NaN ChatSlowModeSeconds"),
		Host.ChatCtrl->ServerHostUpdateRoomBaseSettings_Validate(NaNSettings));

	FMNA_RoomBaseSettings ValidSettings = Fixture.LobbyState->GetRoomBaseSettings();
	ValidSettings.RoomName = TEXT("权威校验房");
	Member.ChatCtrl->ServerHostUpdateRoomBaseSettings(ValidSettings);
	TestFalse(TEXT("Member ServerHostUpdateRoomBaseSettings rejected"), MemberFb.bLastSuccess);
	Mod.ChatCtrl->ServerHostUpdateRoomBaseSettings(ValidSettings);
	TestFalse(TEXT("Moderator ServerHostUpdateRoomBaseSettings rejected"), ModFb.bLastSuccess);
	Host.ChatCtrl->ServerHostUpdateRoomBaseSettings(ValidSettings);
	TestTrue(TEXT("Host ServerHostUpdateRoomBaseSettings succeeds"), HostFb.bLastSuccess && HostFb.LastActionTag == TEXT("UpdateRoomBaseSettings"));
	TestEqual(TEXT("RoomDisplayName updated via RPC"), Fixture.LobbyState->GetRoomDisplayName(), TEXT("权威校验房"));

	// (d) ServerHostDeployWaitingSpectators
	Member.ChatCtrl->ServerHostDeployWaitingSpectators();
	TestFalse(TEXT("Member ServerHostDeployWaitingSpectators rejected"), MemberFb.bLastSuccess);
	TestEqual(TEXT("Waiting spectator count still 1 after unauthorized deploy"), Fixture.LobbyState->GetWaitingSpectatorCount(), 1);
	Host.ChatCtrl->ServerHostDeployWaitingSpectators();
	TestTrue(TEXT("Host ServerHostDeployWaitingSpectators succeeds"), HostFb.bLastSuccess && HostFb.LastActionTag == TEXT("DeployWaitingSpectators"));
	TestEqual(TEXT("Waiting spectator count drops to 0 after Host deploy"), Fixture.LobbyState->GetWaitingSpectatorCount(), 0);

	// (e) ServerHostKickPlayer
	const auto KickVictim = Fixture.SpawnConnectedPlayer(TEXT("RPC_KICK_VICTIM"), TEXT("KickVictim"), true);
	TestTrue(TEXT("KickVictim spawned"), KickVictim.IsValid());
	Member.ChatCtrl->ServerHostKickPlayer(TEXT("RPC_KICK_VICTIM"), TEXT("NoAuth"));
	TestFalse(TEXT("Member ServerHostKickPlayer rejected"), MemberFb.bLastSuccess);
	Mod.ChatCtrl->ServerHostKickPlayer(HostId, TEXT("Mutiny"));
	TestFalse(TEXT("Moderator ServerHostKickPlayer on Host rejected"), ModFb.bLastSuccess);
	Host.ChatCtrl->ServerHostKickPlayer(TEXT("RPC_KICK_VICTIM"), TEXT("HostKick"));
	TestTrue(TEXT("Host ServerHostKickPlayer succeeds"), HostFb.bLastSuccess && HostFb.LastActionTag == TEXT("KickPlayer"));

	// (f) & (g) ServerHostBanPlayer + ServerHostUnbanPlayer
	const auto BanVictim = Fixture.SpawnConnectedPlayer(TEXT("RPC_BAN_VICTIM"), TEXT("BanVictim"), true);
	TestTrue(TEXT("BanVictim spawned"), BanVictim.IsValid());
	Member.ChatCtrl->ServerHostBanPlayer(TEXT("RPC_BAN_VICTIM"), TEXT("BanVictim"), TEXT("NoAuth"));
	TestFalse(TEXT("Member ServerHostBanPlayer rejected"), MemberFb.bLastSuccess);
	Mod.ChatCtrl->ServerHostBanPlayer(TEXT("RPC_BAN_VICTIM"), TEXT("BanVictim"), TEXT("ModCannotBan"));
	TestFalse(TEXT("Moderator ServerHostBanPlayer rejected (strict Host only)"), ModFb.bLastSuccess);
	Host.ChatCtrl->ServerHostBanPlayer(TEXT("RPC_BAN_VICTIM"), TEXT("BanVictim"), TEXT("HostBan"));
	TestTrue(TEXT("Host ServerHostBanPlayer succeeds"), HostFb.bLastSuccess && HostFb.LastActionTag == TEXT("BanPlayer"));
	TestTrue(TEXT("BanVictim recorded banned"), Fixture.LobbyState->IsPlayerBanned(TEXT("RPC_BAN_VICTIM")));

	Member.ChatCtrl->ServerHostUnbanPlayer(TEXT("RPC_BAN_VICTIM"));
	TestFalse(TEXT("Member ServerHostUnbanPlayer rejected"), MemberFb.bLastSuccess);
	Mod.ChatCtrl->ServerHostUnbanPlayer(TEXT("RPC_BAN_VICTIM"));
	TestFalse(TEXT("Moderator ServerHostUnbanPlayer rejected (strict Host only)"), ModFb.bLastSuccess);
	Host.ChatCtrl->ServerHostUnbanPlayer(TEXT("RPC_BAN_VICTIM"));
	TestTrue(TEXT("Host ServerHostUnbanPlayer succeeds"), HostFb.bLastSuccess && HostFb.LastActionTag == TEXT("UnbanPlayer"));
	TestFalse(TEXT("BanVictim unbanned cleanly"), Fixture.LobbyState->IsPlayerBanned(TEXT("RPC_BAN_VICTIM")));

	// (h) ServerTransferHost
	Member.ChatCtrl->ServerTransferHost(MemberId);
	TestFalse(TEXT("Member ServerTransferHost rejected"), MemberFb.bLastSuccess);
	Mod.ChatCtrl->ServerTransferHost(ModId);
	TestFalse(TEXT("Moderator ServerTransferHost rejected"), ModFb.bLastSuccess);
	Host.ChatCtrl->ServerTransferHost(ModId);
	TestTrue(TEXT("Host ServerTransferHost to Mod succeeds"), HostFb.bLastSuccess && HostFb.LastActionTag == TEXT("TransferHost"));
	TestEqual(TEXT("HostStableId transferred to ModId"), Fixture.LobbyState->GetHostStableId(), ModId);
	Mod.ChatCtrl->ServerTransferHost(HostId);
	TestEqual(TEXT("Mod (now Host) transfers HostStableId back to HostId"), Fixture.LobbyState->GetHostStableId(), HostId);

	// 3. ServerRequestWorldPing NaN location/normal validation & per-player cooldown interception
	TestFalse(TEXT("ServerRequestWorldPing_Validate rejects NaN WorldLocation"),
		Member.ChatCtrl->ServerRequestWorldPing_Validate(
			EMNA_PingType::Location, FVector_NetQuantize(FVector(QuietNaN, 0.0, 0.0)), FVector_NetQuantizeNormal(FVector::UpVector), nullptr));
	TestFalse(TEXT("ServerRequestWorldPing_Validate rejects NaN SurfaceNormal"),
		Member.ChatCtrl->ServerRequestWorldPing_Validate(
			EMNA_PingType::Location, FVector_NetQuantize(FVector(350.0, 200.0, 120.0)), FVector_NetQuantizeNormal(FVector(QuietNaN, 0.0, 1.0)), nullptr));
	TestFalse(TEXT("ServerRequestWorldPing_Validate rejects out-of-range PingType enum"),
		Member.ChatCtrl->ServerRequestWorldPing_Validate(
			static_cast<EMNA_PingType>(250), FVector_NetQuantize(FVector(350.0, 200.0, 120.0)), FVector_NetQuantizeNormal(FVector::UpVector), nullptr));

	Fixture.LobbyState->ClearAllWorldPings_Authority();
	Fixture.LobbyState->SetWorldPingCooldownSeconds_Authority(0.5f);
	Member.ChatCtrl->ServerRequestWorldPing(EMNA_PingType::Location, FVector_NetQuantize(FVector(400.0, 200.0, 120.0)), FVector_NetQuantizeNormal(FVector::UpVector), nullptr);
	TestEqual(TEXT("First valid ServerRequestWorldPing creates 1 active ping"), Fixture.LobbyState->GetActiveWorldPings().Num(), 1);
	Member.ChatCtrl->ServerRequestWorldPing(EMNA_PingType::Danger, FVector_NetQuantize(FVector(500.0, 200.0, 120.0)), FVector_NetQuantizeNormal(FVector::UpVector), nullptr);
	if (Fixture.LobbyState->GetActiveWorldPings().Num() == 1)
	{
		TestEqual(TEXT("Immediate second ServerRequestWorldPing blocked by cooldown (type stays Location)"),
			Fixture.LobbyState->GetActiveWorldPings()[0].PingType, EMNA_PingType::Location);
	}

	// 4. Slash commands: /w, /slowmode NaN, /mute + /roll muted blocking, /kick
	auto CountMessagesMatching = [&Fixture](EMNA_ChatMessageType Type, const FString& Substring) -> int32
	{
		int32 Count = 0;
		for (const FMNA_ChatMessageItem& Msg : Fixture.ChatState->GetChatHistory())
		{
			if (Msg.MessageType == Type && Msg.MessageContent.Contains(Substring)) ++Count;
		}
		return Count;
	};

	TestTrue(TEXT("/w to online target executes cleanly"),
		Host.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/w NormalClient 秘密菜谱暗号")));
	TestTrue(TEXT("Whisper message delivered into local history"),
		CountMessagesMatching(EMNA_ChatMessageType::Whisper, TEXT("秘密菜谱暗号")) >= 1);

	const int32 WhispersBeforeOffline = CountMessagesMatching(EMNA_ChatMessageType::Whisper, TEXT("发给离线人"));
	TestTrue(TEXT("/w to offline target handled gracefully"),
		Host.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/w NonExistentGhost 发给离线人")));
	TestEqual(TEXT("/w to offline target delivers zero whispers"),
		CountMessagesMatching(EMNA_ChatMessageType::Whisper, TEXT("发给离线人")), WhispersBeforeOffline);

	// /slowmode NaN rejected; valid /slowmode by Host succeeds, non-host rejected
	TestTrue(TEXT("/slowmode NaN handled"), Host.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/slowmode NaN")));
	TestTrue(TEXT("ChatSlowModeSeconds remains finite after /slowmode NaN"),
		FMath::IsFinite(Fixture.LobbyState->GetRoomBaseSettings().ChatSlowModeSeconds));
	TestNearlyEqual(TEXT("ChatSlowModeSeconds unchanged (0.0) after /slowmode NaN"),
		Fixture.LobbyState->GetRoomBaseSettings().ChatSlowModeSeconds, 0.0f, 0.01f);

	Member.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/slowmode 5"));
	TestNearlyEqual(TEXT("Member cannot change slowmode via /slowmode 5"),
		Fixture.LobbyState->GetRoomBaseSettings().ChatSlowModeSeconds, 0.0f, 0.01f);
	Host.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/slowmode 4"));
	TestNearlyEqual(TEXT("Host /slowmode 4 updates ChatSlowModeSeconds to 4.0"),
		Fixture.LobbyState->GetRoomBaseSettings().ChatSlowModeSeconds, 4.0f, 0.01f);
	Host.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/slowmode 0"));

	// /mute blocks /roll; /unmute restores /roll
	TestTrue(TEXT("Host /mute NormalClient 60 executed"),
		Host.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/mute NormalClient 60")));
	float MuteRem = 0.0f;
	TestFalse(TEXT("Member is muted after /mute"), Fixture.LobbyState->CanPlayerSendChat(MemberId, MuteRem));

	const int32 RollsBeforeMute = CountMessagesMatching(EMNA_ChatMessageType::System, TEXT("掷出了"));
	TestTrue(TEXT("Muted Member /roll command handled"), Member.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/roll 100")));
	TestEqual(TEXT("Muted Member /roll is blocked (zero roll broadcast)"),
		CountMessagesMatching(EMNA_ChatMessageType::System, TEXT("掷出了")), RollsBeforeMute);

	TestTrue(TEXT("Host /unmute NormalClient executed"),
		Host.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/unmute NormalClient")));
	TestTrue(TEXT("Unmuted Member /roll succeeds"), Member.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/roll 100")));
	TestEqual(TEXT("Unmuted Member /roll broadcasts 1 roll result"),
		CountMessagesMatching(EMNA_ChatMessageType::System, TEXT("掷出了")), RollsBeforeMute + 1);

	// /kick slash command
	const auto SlashKickVictim = Fixture.SpawnConnectedPlayer(TEXT("SLASH_KICK_VICTIM"), TEXT("SlashVictim"), true);
	TestTrue(TEXT("SlashKickVictim spawned"), SlashKickVictim.IsValid() && SlashKickVictim.Pawn != nullptr);
	Member.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/kick RpcHost"));
	TestFalse(TEXT("Member /kick against Host does not destroy Host"), Host.PC->IsActorBeingDestroyed());
	Host.ChatCtrl->TryExecuteServerSlashCommand(TEXT("/kick SlashVictim 违规清理"));
	if (SlashKickVictim.Pawn)
	{
		TestTrue(TEXT("Host /kick destroys victim pawn without leaving grace record"),
			SlashKickVictim.Pawn->IsActorBeingDestroyed() && !Fixture.LobbyState->HasPendingReconnectPawn(TEXT("SLASH_KICK_VICTIM")));
	}

	return true;
}

// ============================================================================
// 3. P0-04 Paused Real-Time Grace Progression, MNA-P2-04 HostBanRecords Privacy,
//    & P0-07 / P1-25 UMNA_HostAdminWidget Reopen Lifecycle + Zero Proxy Leak
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_MandatoryPauseGraceHostAdminAndBanPrivacyTest,
	"MultiNetArch.Regression.MandatoryPauseGraceHostAdminAndBanPrivacy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_MandatoryPauseGraceHostAdminAndBanPrivacyTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	const FString HostId = TEXT("REG_HOST_01");
	const FString ModId = TEXT("REG_MOD_02");
	const FString MemberId = TEXT("REG_MEMBER_03");
	const FString GraceClientId = TEXT("REG_GRACE_04");

	const auto Host = Fixture.SpawnConnectedPlayer(HostId, TEXT("RegHost"), true);
	const auto Mod = Fixture.SpawnConnectedPlayer(ModId, TEXT("RegMod"), true);
	const auto Member = Fixture.SpawnConnectedPlayer(MemberId, TEXT("RegMember"), true);
	const auto GraceClient = Fixture.SpawnConnectedPlayer(GraceClientId, TEXT("RegGrace"), true);
	TestTrue(TEXT("All 4 players spawned"), Host.IsValid() && Mod.IsValid() && Member.IsValid() && GraceClient.IsValid());
	if (!Host.IsValid() || !Mod.IsValid() || !Member.IsValid() || !GraceClient.IsValid()) return false;

	Fixture.LobbyState->SetHostStableId_Authority(HostId);
	FMNA_PlayerPermissionRecord ModPerm = Fixture.LobbyState->GetEffectivePlayerPermission(ModId);
	ModPerm.Role = EMNA_PlayerPrivilegeRole::Moderator;
	TestTrue(TEXT("Promote Mod to Moderator"), Fixture.LobbyState->HostSetPlayerPermissions_Authority(Host.PC, ModPerm));

	// --- Part A: P0-04 Mandatory Pause + Disconnected Grace Real-Time Progression (Anti-Deadlock) ---
	FMNA_MandatoryVoteOptions PauseOpts;
	PauseOpts.VoteType = EMNA_VoteType::ReadyCheck;
	PauseOpts.TopicTitle = TEXT("暂停期间实时宽限推进防死锁验证");
	PauseOpts.InitiatorStableId = HostId;
	PauseOpts.InitiatorNickname = TEXT("RegHost");
	PauseOpts.bPauseWorld = true;
	PauseOpts.bAllowDisconnectShrink = false;

	TestTrue(TEXT("Start mandatory pause blocking vote"),
		Fixture.LobbyState->StartMandatoryVoteSessionWithOptions_Authority(PauseOpts));
	TestTrue(TEXT("World is paused via SetPauserPlayerState"), Fixture.World->IsPaused());
	TestEqual(TEXT("RequiredVoterCount starts at 4"), Fixture.LobbyState->GetActiveVoteSession().RequiredVoterCount, 4);

	// GraceClient disconnects with a 1.0s grace window while World is paused
	TestTrue(TEXT("Preserve GraceClient pawn for 1.0s during mandatory pause"),
		Fixture.LobbyState->PreserveDisconnectedPlayerPawn_Authority(GraceClient.PC, GraceClientId, 1.0f));
	Fixture.GameState->RemovePlayerState(GraceClient.PS);
	Fixture.LobbyState->HandleGameModePostLogout_Authority(GraceClient.PC);

	TestTrue(TEXT("GraceClient has pending reconnect pawn while paused"), Fixture.LobbyState->HasPendingReconnectPawn(GraceClientId));
	TestTrue(TEXT("Mandatory vote stays active during grace"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestTrue(TEXT("World remains paused during grace"), Fixture.World->IsPaused());
	TestTrue(TEXT("LobbyState tick enabled for paused wall-clock grace tracking"), Fixture.LobbyState->IsComponentTickEnabled());

	// First tick initializes LastPausedGraceWallTime; rapid subsequent ticks (<1s) keep state stable without premature expiry
	for (int32 i = 0; i < 5; ++i)
	{
		Fixture.LobbyState->TickComponent(0.016f, LEVELTICK_All, nullptr);
	}
	TestTrue(TEXT("Vote remains active across sub-second ticks"), Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("RequiredVoterCount stays 4 across sub-second ticks"), Fixture.LobbyState->GetActiveVoteSession().RequiredVoterCount, 4);
	TestTrue(TEXT("GraceClient still pending before 1s wall-clock elapsed"), Fixture.LobbyState->HasPendingReconnectPawn(GraceClientId));

	// Wait real wall-clock > 1.0s while World->IsPaused() == true, then run 1 TickComponent -> wall-clock drives expiry & unpause!
	FPlatformProcess::Sleep(1.15f);
	Fixture.LobbyState->TickComponent(0.016f, LEVELTICK_All, nullptr);

	TestFalse(TEXT("Real wall-clock tick expired 1s grace record despite World->IsPaused()"),
		Fixture.LobbyState->HasPendingReconnectPawn(GraceClientId));
	TestFalse(TEXT("Mandatory vote resolved cleanly on wall-clock grace expiry (no deadlock)"),
		Fixture.LobbyState->IsMandatoryVoteActive());
	TestEqual(TEXT("Resolved vote result is Cancelled"),
		Fixture.LobbyState->GetActiveVoteSession().LastResult, EMNA_VoteResult::Cancelled);
	TestFalse(TEXT("World pause cleared cleanly after wall-clock grace expiry"), Fixture.World->IsPaused());
	TestFalse(TEXT("LobbyState component tick automatically disabled once idle"), Fixture.LobbyState->IsComponentTickEnabled());

	// --- Part B: HostBanRecords Replication Privacy & Targeted ClientSyncHostBanRecords (MNA-P2-04) ---
	FProperty* HostBanProp = UMNA_LobbyStateComponent::StaticClass()->FindPropertyByName(TEXT("HostBanRecords"));
	TestNotNull(TEXT("HostBanRecords property found on UMNA_LobbyStateComponent"), HostBanProp);
	if (HostBanProp)
	{
		TestFalse(TEXT("HostBanRecords MUST NOT carry CPF_Net (never replicated globally to unauthorized clients)"),
			HostBanProp->HasAnyPropertyFlags(CPF_Net));
	}

	const FString PrivateBanId = TEXT("PRIVACY_BANNED_99");
	TestTrue(TEXT("Host bans PrivateBanId"),
		Fixture.LobbyState->HostBanPlayer_Authority(Host.PC, PrivateBanId, TEXT("BannedTroll"), TEXT("PrivacyCheck")));

	Host.ChatCtrl->RequestSyncHostBanRecords();
	Mod.ChatCtrl->RequestSyncHostBanRecords();
	Member.ChatCtrl->RequestSyncHostBanRecords();

	TestEqual(TEXT("Authorized Host receives 1 synced ban record"), Host.ChatCtrl->GetCachedHostBanRecords().Num(), 1);
	TestEqual(TEXT("Authorized Moderator receives 1 synced ban record"), Mod.ChatCtrl->GetCachedHostBanRecords().Num(), 1);
	TestEqual(TEXT("Unauthorized normal Member receives 0 ban records"), Member.ChatCtrl->GetCachedHostBanRecords().Num(), 0);

	// Demoting Moderator back to Member clears their cached ban list automatically
	FMNA_PlayerPermissionRecord DemoteMod = Fixture.LobbyState->GetEffectivePlayerPermission(ModId);
	DemoteMod.Role = EMNA_PlayerPrivilegeRole::Member;
	Host.ChatCtrl->ServerHostSetPlayerPermissions(DemoteMod);
	TestEqual(TEXT("Demoted Moderator cached ban list cleared to 0"), Mod.ChatCtrl->GetCachedHostBanRecords().Num(), 0);

	// --- Part C: UMNA_HostAdminWidget Open -> RemoveFromParent (NativeDestruct) -> GC -> Reopen & Zero Proxy Leak (P0-07 / P1-25) ---
	MNA_TestFixtures::FMNA_ScopedLocalPlayer HostLP(Host.PC);
	TestTrue(TEXT("Host LocalPlayer attached"), HostLP.IsValid());
	if (!HostLP.IsValid()) return false;

	UMNA_HostAdminWidget* AdminWidget = CreateWidget<UMNA_HostAdminWidget>(Host.PC, UMNA_HostAdminWidget::StaticClass());
	TestNotNull(TEXT("UMNA_HostAdminWidget created for HostPC"), AdminWidget);
	if (!AdminWidget || !AdminWidget->WidgetTree) return false;

	AdminWidget->AddToRoot();
	ON_SCOPE_EXIT
	{
		if (IsValid(AdminWidget)) AdminWidget->RemoveFromRoot();
	};

	// Open pass 1
	TSharedPtr<SWidget> AdminSlate = AdminWidget->TakeWidget();
	TestTrue(TEXT("Open #1 pushes HostAdmin UI input layer onto ChatCtrl stack"),
		Host.ChatCtrl->HasActiveUIInputLayer(FName(TEXT("HostAdmin"))));
	UVerticalBox* OnlineBox = Cast<UVerticalBox>(AdminWidget->WidgetTree->FindWidget(TEXT("OnlinePlayersListBox")));
	UVerticalBox* BanBox = Cast<UVerticalBox>(AdminWidget->WidgetTree->FindWidget(TEXT("BanListBox")));
	TestNotNull(TEXT("OnlinePlayersListBox built"), OnlineBox);
	TestNotNull(TEXT("BanListBox built"), BanBox);
	if (!OnlineBox || !BanBox) return false;

	TestTrue(TEXT("Open #1 populates OnlinePlayersListBox (>= 3 connected players)"), OnlineBox->GetChildrenCount() >= 3);
	TestEqual(TEXT("Open #1 populates BanListBox (1 ban entry)"), BanBox->GetChildrenCount(), 1);

	const int32 InitialOnlineProxies = MNA_CoreTests_Private::GetHostAdminProxyArrayCount(AdminWidget, TEXT("OnlineRowActionProxies"));
	const int32 InitialBanProxies = MNA_CoreTests_Private::GetHostAdminProxyArrayCount(AdminWidget, TEXT("BanRowActionProxies"));
	TestTrue(TEXT("Open #1 allocates OnlineRowActionProxies (> 0)"), InitialOnlineProxies > 0);
	TestTrue(TEXT("Open #1 allocates BanRowActionProxies (> 0)"), InitialBanProxies > 0);

	TWeakObjectPtr<UMNA_HostAdminRowActionProxy> FirstGenBanProxy =
		MNA_CoreTests_Private::GetFirstHostAdminProxy(AdminWidget, TEXT("BanRowActionProxies"));
	TestTrue(TEXT("Captured weak pointer to first-gen BanRowActionProxy"), FirstGenBanProxy.IsValid());

	// Repeatedly force roster/permission refreshes and verify proxy counts stay strictly bounded (zero leak!)
	for (int32 RefreshIdx = 0; RefreshIdx < 4; ++RefreshIdx)
	{
		FMNA_PlayerPermissionRecord FlipPerm = Fixture.LobbyState->GetEffectivePlayerPermission(MemberId);
		FlipPerm.bCanPlaceWorldPing = (RefreshIdx % 2 == 0);
		Fixture.LobbyState->HostSetPlayerPermissions_Authority(Host.PC, FlipPerm);
		AdminWidget->RefreshAdminDisplay();
	}
	TestEqual(TEXT("OnlineRowActionProxies strictly bounded across repeated refreshes (zero leak)"),
		MNA_CoreTests_Private::GetHostAdminProxyArrayCount(AdminWidget, TEXT("OnlineRowActionProxies")), InitialOnlineProxies);
	TestEqual(TEXT("BanRowActionProxies strictly bounded across repeated refreshes (zero leak)"),
		MNA_CoreTests_Private::GetHostAdminProxyArrayCount(AdminWidget, TEXT("BanRowActionProxies")), InitialBanProxies);

	// Close pass: RemoveFromParent() + release Slate root -> triggers NativeDestruct(), clears boxes, proxies & input layer
	AdminWidget->RemoveFromParent();
	AdminSlate.Reset();

	TestFalse(TEXT("NativeDestruct pops HostAdmin UI input layer from ChatCtrl stack"),
		Host.ChatCtrl->HasActiveUIInputLayer(FName(TEXT("HostAdmin"))));
	TestEqual(TEXT("NativeDestruct clears OnlinePlayersListBox children"), OnlineBox->GetChildrenCount(), 0);
	TestEqual(TEXT("NativeDestruct clears BanListBox children"), BanBox->GetChildrenCount(), 0);
	TestEqual(TEXT("NativeDestruct resets OnlineRowActionProxies to 0"),
		MNA_CoreTests_Private::GetHostAdminProxyArrayCount(AdminWidget, TEXT("OnlineRowActionProxies")), 0);
	TestEqual(TEXT("NativeDestruct resets BanRowActionProxies to 0"),
		MNA_CoreTests_Private::GetHostAdminProxyArrayCount(AdminWidget, TEXT("BanRowActionProxies")), 0);

	// Sweep garbage collection to prove old proxies were released cleanly and NOT leaked
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestFalse(TEXT("Old BanRowActionProxy garbage-collected after NativeDestruct (zero retention leak)"), FirstGenBanProxy.IsValid());

	// Reopen pass 2: TakeWidget() runs NativeConstruct() -> rebuilds lists, input layer & live clickable proxies
	AdminSlate = AdminWidget->TakeWidget();
	TestTrue(TEXT("Reopen #2 re-pushes HostAdmin UI input layer cleanly"),
		Host.ChatCtrl->HasActiveUIInputLayer(FName(TEXT("HostAdmin"))));
	TestTrue(TEXT("Reopen #2 rebuilds OnlinePlayersListBox (>= 3 players)"), OnlineBox->GetChildrenCount() >= 3);
	TestEqual(TEXT("Reopen #2 rebuilds BanListBox (1 ban entry)"), BanBox->GetChildrenCount(), 1);
	TestEqual(TEXT("Reopen #2 rebuilds exact OnlineRowActionProxies count"),
		MNA_CoreTests_Private::GetHostAdminProxyArrayCount(AdminWidget, TEXT("OnlineRowActionProxies")), InitialOnlineProxies);
	TestEqual(TEXT("Reopen #2 rebuilds exact BanRowActionProxies count"),
		MNA_CoreTests_Private::GetHostAdminProxyArrayCount(AdminWidget, TEXT("BanRowActionProxies")), InitialBanProxies);

	// Verify Unban button inside reopened BanListBox has a live bound proxy and executes unban on click!
	UButton* ReopenedUnbanBtn = MNA_CoreTests_Private::FindFirstButtonRecursive(BanBox);
	TestNotNull(TEXT("Reopened BanListBox contains Unban UButton"), ReopenedUnbanBtn);
	if (ReopenedUnbanBtn)
	{
		TestTrue(TEXT("Reopened Unban UButton OnClicked delegate is bound"), ReopenedUnbanBtn->OnClicked.IsBound());
		ReopenedUnbanBtn->OnClicked.Broadcast();
		TestFalse(TEXT("Clicking reopened Unban button executes ServerHostUnbanPlayer cleanly"),
			Fixture.LobbyState->IsPlayerBanned(PrivateBanId));
	}

	AdminSlate.Reset();
	TestFalse(TEXT("Final close pops HostAdmin UI input layer cleanly"),
		Host.ChatCtrl->HasActiveUIInputLayer(FName(TEXT("HostAdmin"))));
	return true;
}

// ============================================================================
// 4. Network Sync Regressions: FMNA_ChatMessageArray PostReplicatedReceive
//    Out-of-Order Add+Change & Reentrant Callback Safety (MNA-P1-23),
//    Plus Monotonic JoinOrderIndex & Host Disconnect Inheritance (MNA-P1-17)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ChatFastArrayReceiveReentrancyAndJoinOrderTest,
	"MultiNetArch.Network.ChatFastArrayReceiveReentrancyAndJoinOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ChatFastArrayReceiveReentrancyAndJoinOrderTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;

	// --- Part A: FMNA_ChatMessageArray::PostReplicatedReceive out-of-order Add+Change merge without dropping ---
	FMNA_ChatMessageArray ReceiverArray;
	ReceiverArray.LastDispatchedSequenceId = 3;

	FMNA_ChatMessageItem Slot0_RingChange;
	Slot0_RingChange.SequenceId = 5;
	Slot0_RingChange.MessageContent = TEXT("Seq5_RingOverwrite");
	Slot0_RingChange.ChannelTag = MNA_Tags::Chat_Channel_Global;

	FMNA_ChatMessageItem Slot1_NewAdd;
	Slot1_NewAdd.SequenceId = 4;
	Slot1_NewAdd.MessageContent = TEXT("Seq4_NewAdd");
	Slot1_NewAdd.ChannelTag = MNA_Tags::Chat_Channel_Global;

	FMNA_ChatMessageItem Slot2_AlreadySeen;
	Slot2_AlreadySeen.SequenceId = 2;
	Slot2_AlreadySeen.MessageContent = TEXT("Seq2_Old");
	Slot2_AlreadySeen.ChannelTag = MNA_Tags::Chat_Channel_Global;

	ReceiverArray.Items = { Slot0_RingChange, Slot1_NewAdd, Slot2_AlreadySeen };

	TArray<int64> MergedSeqs;
	TArray<FString> MergedTexts;
	ReceiverArray.OnNativeMessageAdded.AddLambda([&MergedSeqs, &MergedTexts](const FMNA_ChatMessageItem& Item)
	{
		MergedSeqs.Add(Item.SequenceId);
		MergedTexts.Add(Item.MessageContent);
	});

	ReceiverArray.PostReplicatedReceive(FFastArraySerializer::FPostReplicatedReceiveParameters());
	TestEqual(TEXT("PostReplicatedReceive dispatches both out-of-order Seq 4 and Seq 5 (skips old Seq 2)"), MergedSeqs.Num(), 2);
	if (MergedSeqs.Num() == 2)
	{
		TestEqual(TEXT("First dispatched message is Seq 4 (never dropped by Seq 5 Change arriving first)"), MergedSeqs[0], 4LL);
		TestEqual(TEXT("First dispatched content is Seq4_NewAdd"), MergedTexts[0], TEXT("Seq4_NewAdd"));
		TestEqual(TEXT("Second dispatched message is Seq 5"), MergedSeqs[1], 5LL);
		TestEqual(TEXT("Second dispatched content is Seq5_RingOverwrite"), MergedTexts[1], TEXT("Seq5_RingOverwrite"));
	}
	TestEqual(TEXT("LastDispatchedSequenceId updated to 5"), ReceiverArray.LastDispatchedSequenceId, 5LL);

	// --- Part B: Reentrant AddMessage_Authority inside OnNativeMessageAdded triggers TArray reallocation safely ---
	FMNA_ChatMessageArray ReentrantArray;
	int32 ReentrantCallbackCount = 0;
	bool bTriggeredNestedAdds = false;
	ReentrantArray.OnNativeMessageAdded.AddLambda([&ReentrantArray, &ReentrantCallbackCount, &bTriggeredNestedAdds](const FMNA_ChatMessageItem& Item)
	{
		++ReentrantCallbackCount;
		if (!bTriggeredNestedAdds && Item.SequenceId == 1)
		{
			bTriggeredNestedAdds = true;
			for (int32 n = 0; n < 16; ++n)
			{
				ReentrantArray.AddMessage_Authority(
					TEXT("REENTRANT_BOT"),
					TEXT("Bot"),
					FString::Printf(TEXT("Nested_%d"), n),
					EMNA_ChatMessageType::System,
					MNA_Tags::Chat_Channel_System,
					32);
			}
		}
	});

	const FMNA_ChatMessageItem& OuterReturned = ReentrantArray.AddMessage_Authority(
		TEXT("OUTER_PLAYER"),
		TEXT("Chef"),
		TEXT("OuterTrigger"),
		EMNA_ChatMessageType::Player,
		MNA_Tags::Chat_Channel_Global,
		32);

	TestEqual(TEXT("Outer AddMessage_Authority reference remains valid after reentrant TArray growth (Seq 1)"), OuterReturned.SequenceId, 1LL);
	TestEqual(TEXT("Outer AddMessage_Authority returned content intact"), OuterReturned.MessageContent, TEXT("OuterTrigger"));
	TestEqual(TEXT("All 17 messages (1 outer + 16 reentrant) dispatched cleanly"), ReentrantCallbackCount, 17);
	TestEqual(TEXT("ReentrantArray retained all 17 messages"), ReentrantArray.Items.Num(), 17);

	// --- Part C: Monotonic JoinOrderIndex & Host Disconnect Inheritance Order (MNA-P1-17) ---
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world valid"), Fixture.IsValid());
	TestNotNull(TEXT("LobbyState valid"), Fixture.LobbyState);
	if (!Fixture.IsValid() || !Fixture.LobbyState) return false;

	const FString JoinId1 = TEXT("JOIN_ORDER_1");
	const FString JoinId2 = TEXT("JOIN_ORDER_2");
	const FString JoinId3 = TEXT("JOIN_ORDER_3");
	const FString JoinId4 = TEXT("JOIN_ORDER_4");

	Fixture.LobbyState->SetHostStableId_Authority(JoinId1);

	const auto P1 = Fixture.SpawnConnectedPlayer(JoinId1, TEXT("Join1"));
	Fixture.LobbyState->HandleGameModePostLogin_Authority(P1.PC);

	const auto P2 = Fixture.SpawnConnectedPlayer(JoinId2, TEXT("Join2"));
	Fixture.LobbyState->HandleGameModePostLogin_Authority(P2.PC);

	const auto P3 = Fixture.SpawnConnectedPlayer(JoinId3, TEXT("Join3"));
	Fixture.LobbyState->HandleGameModePostLogin_Authority(P3.PC);

	TestTrue(TEXT("P1, P2, P3 spawned"), P1.IsValid() && P2.IsValid() && P3.IsValid());
	if (!P1.IsValid() || !P2.IsValid() || !P3.IsValid()) return false;

	TestEqual(TEXT("P1 assigned JoinOrderIndex == 1"), P1.LobbyPlayerComp->GetJoinOrderIndex(), 1);
	TestEqual(TEXT("P2 assigned JoinOrderIndex == 2"), P2.LobbyPlayerComp->GetJoinOrderIndex(), 2);
	TestEqual(TEXT("P3 assigned JoinOrderIndex == 3"), P3.LobbyPlayerComp->GetJoinOrderIndex(), 3);

	// P2 leaves -> P4 joins -> P4 MUST receive monotonic JoinOrderIndex == 4 (never colliding with P3's 3!)
	Fixture.LobbyState->HandleGameModePreLogout_Authority(P2.PC);
	Fixture.GameState->RemovePlayerState(P2.PS);
	Fixture.LobbyState->HandleGameModePostLogout_Authority(P2.PC);

	const auto P4 = Fixture.SpawnConnectedPlayer(JoinId4, TEXT("Join4"));
	TestTrue(TEXT("P4 spawned"), P4.IsValid());
	if (!P4.IsValid()) return false;
	Fixture.LobbyState->HandleGameModePostLogin_Authority(P4.PC);

	TestEqual(TEXT("P4 assigned strictly monotonic JoinOrderIndex == 4 after P2 left"),
		P4.LobbyPlayerComp->GetJoinOrderIndex(), 4);
	TestTrue(TEXT("P3 JoinOrderIndex < P4 JoinOrderIndex"),
		P3.LobbyPlayerComp->GetJoinOrderIndex() < P4.LobbyPlayerComp->GetJoinOrderIndex());

	// Current Host P1 disconnects -> earliest remaining player P3 (JoinOrderIndex == 3) inherits Host ahead of P4 (4)
	Fixture.LobbyState->HandleGameModePreLogout_Authority(P1.PC);
	Fixture.GameState->RemovePlayerState(P1.PS);
	Fixture.LobbyState->HandleGameModePostLogout_Authority(P1.PC);

	TestEqual(TEXT("Host disconnect transfers HostStableId to earliest remaining player P3 (JoinOrderIndex 3 < 4)"),
		Fixture.LobbyState->GetHostStableId(), JoinId3);
	TestTrue(TEXT("P3 LobbyPlayerComp marked IsLobbyHost() == true"), P3.LobbyPlayerComp->IsLobbyHost());
	TestFalse(TEXT("P4 LobbyPlayerComp remains non-host"), P4.LobbyPlayerComp->IsLobbyHost());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
