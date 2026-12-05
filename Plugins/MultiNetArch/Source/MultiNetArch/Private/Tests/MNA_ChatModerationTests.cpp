// Copyright Cooker Team. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Tests/MNA_TestFixtures.h"
#include "Moderation/MNA_ChatModerationLibrary.h"
#include "Settings/MNA_ConfigDataAsset.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Types/MNA_Tags.h"
#include "UI/MNA_ChatWidget.h"
#include "UI/MNA_ChatMessageEntryWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ModerationProfanityObfuscationAndAllowlistTest,
	"MultiNetArch.Moderation.ProfanityObfuscationAndAllowlist",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ModerationProfanityObfuscationAndAllowlistTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride Guard(true);

	FMNA_FeatureConfig Config = FMNA_FeatureConfig::MakeDefaultPreset();
	Config.bEnableProfanityFilter = true;
	Config.bEnableBuiltInSensitiveLexicon = true;
	Config.bRejectMessagesWithSensitiveWords = false;
	Config.ProfanityMaskString = TEXT("***");
	Guard.Apply(Config);

	// 1. Direct & obfuscated Chinese + English + Leet + Full-width profanity masking with exact span preservation
	int32 HitCount = 0;
	TestEqual(TEXT("Spaced Chinese profanity masked accurately"),
		UMNA_ChatModerationLibrary::MaskSensitiveWords(TEXT("你好 傻 逼 队友"), HitCount),
		TEXT("你好 *** 队友"));
	TestEqual(TEXT("Single merged hit for 傻 逼"), HitCount, 1);

	TestEqual(TEXT("Symbol-injected Chinese profanity masked"),
		UMNA_ChatModerationLibrary::MaskSensitiveWords(TEXT("别骂傻*逼和草_泥_马"), HitCount),
		TEXT("别骂***和***"));
	TestEqual(TEXT("Two separate hits masked"), HitCount, 2);

	TestEqual(TEXT("Dotted English profanity masked"),
		UMNA_ChatModerationLibrary::MaskSensitiveWords(TEXT("Stop saying f.u.c.k right now"), HitCount),
		TEXT("Stop saying *** right now"));

	TestEqual(TEXT("Full-width English profanity masked"),
		UMNA_ChatModerationLibrary::MaskSensitiveWords(TEXT("テストno: ＦＵＣＫ you"), HitCount),
		TEXT("テストno: *** you"));

	TestEqual(TEXT("Leet-speak profanity inside alpha words masked"),
		UMNA_ChatModerationLibrary::MaskSensitiveWords(TEXT("No sh1t or b1tch or @sshole here"), HitCount),
		TEXT("No *** or *** or *** here"));
	TestEqual(TEXT("Three leet hits masked"), HitCount, 3);

	TestEqual(TEXT("Traditional Chinese cheat/gambling ads masked"),
		UMNA_ChatModerationLibrary::MaskSensitiveWords(TEXT("出售外掛和賭博"), HitCount),
		TEXT("出售***和***"));
	TestTrue(TEXT("Traditional Chinese 外掛 & 賭博 detected"), UMNA_ChatModerationLibrary::ContainsSensitiveWords(TEXT("出售外掛和賭博")));

	// 2. Scunthorpe-safe allowlist words must NOT false-positive
	const TArray<FString> SafeSentences = {
		TEXT("Choose your character class and classic weapon"),
		TEXT("The stealth assassin passed through tall grass"),
		TEXT("Look through the glass at the document and button"),
		TEXT("Run performance analysis on title and scrap metal"),
		TEXT("/roll 100")
	};
	for (const FString& SafeText : SafeSentences)
	{
		int32 SafeHits = -1;
		const FString MaskedSafe = UMNA_ChatModerationLibrary::MaskSensitiveWords(SafeText, SafeHits);
		TestEqual(FString::Printf(TEXT("Allowlisted text untouched: %s"), *SafeText), MaskedSafe, SafeText);
		TestEqual(TEXT("Allowlisted text has 0 hits"), SafeHits, 0);
	}

	// 3. Reject mode vs Mask mode in ModerateChatMessage
	FMNA_ChatSpamState SpamState;
	const FMNA_ChatModerationResult MaskedRes = UMNA_ChatModerationLibrary::ModerateChatMessage(
		TEXT("这人真是 傻_逼"), Config, SpamState, 10.0, 0.0f);
	TestTrue(TEXT("Mask mode allows message"), MaskedRes.IsAllowed());
	TestEqual(TEXT("Mask mode returns AllowedMasked"), MaskedRes.Verdict, EMNA_ChatModerationVerdict::AllowedMasked);
	TestEqual(TEXT("Mask mode sanitized text"), MaskedRes.SanitizedText, TEXT("这人真是 ***"));

	Config.bRejectMessagesWithSensitiveWords = true;
	const FMNA_ChatModerationResult RejectRes = UMNA_ChatModerationLibrary::ModerateChatMessage(
		TEXT("what the f.u.c.k"), Config, SpamState, 12.0, 0.0f);
	TestFalse(TEXT("Reject mode blocks message"), RejectRes.IsAllowed());
	TestEqual(TEXT("Reject mode returns RejectedSensitive"), RejectRes.Verdict, EMNA_ChatModerationVerdict::RejectedSensitive);
	TestFalse(TEXT("Reject mode populates Chinese feedback"), RejectRes.FeedbackText.IsEmpty());

	// 4. External UTF-8 lexicon file (RAII temp file) + UMNA_ChatStateComponent::FilterProfanity & Nickname moderation
	MNA_TestFixtures::FMNA_ScopedTempFile TempLexicon(TEXT("MNA_TestExternalLexicon"));
	TestTrue(TEXT("Temporary external lexicon written cleanly"),
		TempLexicon.WriteUtf8(TEXT("# Comment line\ncustomforbiddentoken\n")));

	Config.bRejectMessagesWithSensitiveWords = false;
	Config.ExternalSensitiveLexiconPath = TempLexicon.GetFilePath();
	Guard.Apply(Config);

	TestEqual(TEXT("External lexicon word masked via ChatStateComponent::FilterProfanity"),
		UMNA_ChatStateComponent::FilterProfanity(TEXT("test CustomForbiddenToken ok")),
		TEXT("test *** ok"));

	const FString ModeratedNick = UMNA_IdentityLibrary::SanitizePlayerNickname(TEXT("Chef_傻逼_あ"));
	TestEqual(TEXT("SanitizePlayerNickname strips disallowed script and masks profanity"),
		ModeratedNick, TEXT("Chef_***_"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ModerationCharsetWhitelistTest,
	"MultiNetArch.Moderation.CharsetWhitelistAndSurrogates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ModerationCharsetWhitelistTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride Guard;

	// Build UTF-16 Emoji sequence: 😀 (1F600) + 👍🏽 (1F44D + 1F3FD) + 👨‍👩‍👧 (1F468 200D 1F469 200D 1F467) + 🇨🇳 (1F1E8 1F1F3) + ❤️ (2764 FE0F)
	FString ValidRichChat = TEXT("你好世界！Hello 123 — “测试”【OK】©®™ ");
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x1F600u);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x1F44Du);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x1F3FDu);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x1F468u);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x200Du);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x1F469u);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x200Du);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x1F467u);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x1F1E8u);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x1F1F3u);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0x2764u);
	MNA_TestFixtures::AppendUtf32Codepoint(ValidRichChat, 0xFE0Fu);

	FString BadChar;
	TestFalse(TEXT("Chinese + English + Digits + Punctuation + ZWJ/Flag/SkinTone Emoji allowed"),
		UMNA_ChatModerationLibrary::ContainsDisallowedCharacters(ValidRichChat, BadChar));

	// Verify disallowed scripts & Zalgo/Bidi/Halfwidth-Katakana are strictly rejected
	FString ZalgoText = TEXT("H");
	MNA_TestFixtures::AppendUtf32Codepoint(ZalgoText, 0x0300u);

	FString BidiText = TEXT("Safe");
	MNA_TestFixtures::AppendUtf32Codepoint(BidiText, 0x202Eu);

	FString HalfwidthKana;
	MNA_TestFixtures::AppendUtf32Codepoint(HalfwidthKana, 0xFF71u);

	const TArray<FString> DisallowedSamples = {
		TEXT("こんにちは"),        // Japanese Hiragana
		TEXT("カタカナ"),          // Japanese Katakana
		HalfwidthKana,            // Half-width Katakana (U+FF71)
		TEXT("안녕하세요"),        // Korean Hangul
		TEXT("Привет"),           // Russian Cyrillic
		TEXT("مرحبا"),            // Arabic
		TEXT("สวัสดี"),             // Thai
		TEXT("Ωμέγα"),            // Greek
		ZalgoText,                // Combining Zalgo mark
		BidiText                  // Zero-width/Bidi RLO control
	};

	FMNA_FeatureConfig Config = FMNA_FeatureConfig::MakeDefaultPreset();
	FMNA_ChatSpamState SpamState;
	double Timestamp = 10.0;
	for (const FString& Sample : DisallowedSamples)
	{
		FString DetectedBad;
		TestTrue(TEXT("Disallowed script detected by ContainsDisallowedCharacters"),
			UMNA_ChatModerationLibrary::ContainsDisallowedCharacters(Sample, DetectedBad));
		TestFalse(TEXT("OutFirstBadChar is populated"), DetectedBad.IsEmpty());

		const FMNA_ChatModerationResult Res = UMNA_ChatModerationLibrary::ModerateChatMessage(Sample, Config, SpamState, Timestamp, 0.0f);
		Timestamp += 1.0;
		TestEqual(TEXT("ModerateChatMessage returns RejectedCharset"), Res.Verdict, EMNA_ChatModerationVerdict::RejectedCharset);
		TestTrue(TEXT("Feedback explains Chinese/English/Emoji rule"),
			Res.FeedbackText.Contains(TEXT("仅允许输入中文、英文、数字及 Emoji 表情")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ModerationUrlBlockerTest,
	"MultiNetArch.Moderation.UrlAndLinkBlocker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ModerationUrlBlockerTest::RunTest(const FString& Parameters)
{
	const TArray<FString> BlockedLinks = {
		TEXT("快看 https://www.example.com/gift 领福利"),
		TEXT("http://phishing.cn"),
		TEXT("ftp://192.168.1.10/pub"),
		TEXT("steam://connect/123.45.67.89:27015"),
		TEXT("访问 www.test.com 免费领"),
		TEXT("全角 www．qq．com 也能拦"),
		TEXT("句号混淆 baidu。com 拦截"),
		TEXT("汉字混淆 xxx点com 拦截"),
		TEXT("空格混淆 cheat . xyz 拦截"),
		TEXT("来加群 discord.gg/abcdef"),
		TEXT("电报 t.me/scamgroup"),
		TEXT("直连服务器 123.45.67.89")
	};

	FMNA_FeatureConfig Config = FMNA_FeatureConfig::MakeDefaultPreset();
	FMNA_ChatSpamState SpamState;
	double TimeSec = 10.0;

	for (const FString& LinkMsg : BlockedLinks)
	{
		TestTrue(FString::Printf(TEXT("ContainsUrl blocks: %s"), *LinkMsg),
			UMNA_ChatModerationLibrary::ContainsUrl(LinkMsg));

		const FMNA_ChatModerationResult Res = UMNA_ChatModerationLibrary::ModerateChatMessage(LinkMsg, Config, SpamState, TimeSec, 0.0f);
		TimeSec += 1.0;
		TestEqual(TEXT("Verdict is RejectedUrl"), Res.Verdict, EMNA_ChatModerationVerdict::RejectedUrl);
		TestEqual(TEXT("Exact Chinese URL block feedback"),
			Res.FeedbackText,
			TEXT("【系统拦截】为保障账号安全，聊天中禁止发送任何网址或外部链接！"));
	}

	const TArray<FString> AllowedNonLinks = {
		TEXT("当前版本 v1.2 已更新"),
		TEXT("圆周率约等于 3.14"),
		TEXT("好的.谢谢老板"),
		TEXT("好的。谢谢大家！"),
		TEXT("/roll 100"),
		TEXT("Nice match. gg")
	};

	for (const FString& CleanMsg : AllowedNonLinks)
	{
		TestFalse(FString::Printf(TEXT("ContainsUrl allows non-link: %s"), *CleanMsg),
			UMNA_ChatModerationLibrary::ContainsUrl(CleanMsg));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ModerationAntiSpamAndEscalationTest,
	"MultiNetArch.Moderation.AntiSpamAndAutoMuteEscalation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ModerationAntiSpamAndEscalationTest::RunTest(const FString& Parameters)
{
	FMNA_FeatureConfig Config = FMNA_FeatureConfig::MakeDefaultPreset();
	Config.bEnableSpamDuplicateDetection = true;
	Config.DuplicateMessageWindowSeconds = 15.0f;
	Config.MaxIdenticalMessagesInWindow = 2;
	Config.FloodMessageCount = 6;
	Config.FloodWindowSeconds = 8.0f;
	Config.MaxRepeatedCharRun = 8;
	Config.MaxChatMessageLines = 4;
	Config.bEnableSpamAutoMute = true;
	Config.SpamStrikesBeforeAutoMute = 3;
	Config.SpamAutoMuteBaseSeconds = 30.0f;

	// 1. Slow mode check
	{
		FMNA_ChatSpamState SlowState;
		TestEqual(TEXT("First message under slow mode allowed"),
			UMNA_ChatModerationLibrary::ModerateChatMessage(TEXT("第一句"), Config, SlowState, 10.0, 5.0f).Verdict,
			EMNA_ChatModerationVerdict::Allowed);
		const FMNA_ChatModerationResult SlowBlocked = UMNA_ChatModerationLibrary::ModerateChatMessage(
			TEXT("第二句太快"), Config, SlowState, 12.0, 5.0f);
		TestEqual(TEXT("Second message within 5s slow mode rejected"), SlowBlocked.Verdict, EMNA_ChatModerationVerdict::RejectedSlowMode);
		TestTrue(TEXT("Slow mode reports ~3s remaining"), FMath::IsNearlyEqual(SlowBlocked.MuteRemainingSeconds, 3.0f, 0.1f));
	}

	// 2. Duplicate message, repeated char run, multi-line flood, and escalating auto-mute (30s -> 60s -> 120s)
	FMNA_ChatSpamState SpamState;
	TestEqual(TEXT("Identical #1 allowed"),
		UMNA_ChatModerationLibrary::ModerateChatMessage(TEXT("组队刷本啦"), Config, SpamState, 20.0, 0.0f).Verdict,
		EMNA_ChatModerationVerdict::Allowed);
	TestEqual(TEXT("Identical #2 allowed (up to MaxIdenticalMessagesInWindow=2)"),
		UMNA_ChatModerationLibrary::ModerateChatMessage(TEXT("组 队 刷 本 啦！"), Config, SpamState, 21.0, 0.0f).Verdict,
		EMNA_ChatModerationVerdict::Allowed);

	// Strike 1: 3rd normalized duplicate
	const FMNA_ChatModerationResult Strike1 = UMNA_ChatModerationLibrary::ModerateChatMessage(
		TEXT("组.队.刷.本.啦"), Config, SpamState, 22.0, 0.0f);
	TestEqual(TEXT("Strike 1: RejectedSpamDuplicate"), Strike1.Verdict, EMNA_ChatModerationVerdict::RejectedSpamDuplicate);
	TestEqual(TEXT("StrikeCount is 1"), SpamState.StrikeCount, 1);

	// Strike 2: Repeated single-char run (> 8)
	const FMNA_ChatModerationResult Strike2 = UMNA_ChatModerationLibrary::ModerateChatMessage(
		TEXT("aaaaaaaaaaa"), Config, SpamState, 23.0, 0.0f);
	TestEqual(TEXT("Strike 2: RejectedSpamFlood on repeated char run"), Strike2.Verdict, EMNA_ChatModerationVerdict::RejectedSpamFlood);
	TestEqual(TEXT("StrikeCount is 2"), SpamState.StrikeCount, 2);

	// Strike 3: Multi-line wall (> 4 lines) -> reaches SpamStrikesBeforeAutoMute=3 -> Level 0 (30s) auto-mute!
	const FMNA_ChatModerationResult Strike3 = UMNA_ChatModerationLibrary::ModerateChatMessage(
		TEXT("L1\nL2\nL3\nL4\nL5"), Config, SpamState, 24.0, 0.0f);
	TestEqual(TEXT("Strike 3: RejectedSpamFlood on excess lines"), Strike3.Verdict, EMNA_ChatModerationVerdict::RejectedSpamFlood);
	TestEqual(TEXT("StrikeCount is 3"), SpamState.StrikeCount, 3);
	TestTrue(TEXT("Level 0 auto-mute is 30s"), FMath::IsNearlyEqual(Strike3.MuteRemainingSeconds, 30.0f, 0.1f));

	// Attempt while muted (at t=30.0, 24s left) -> RejectedMuted
	const FMNA_ChatModerationResult MutedAttempt = UMNA_ChatModerationLibrary::ModerateChatMessage(
		TEXT("正常发言也被禁言"), Config, SpamState, 30.0, 0.0f);
	TestEqual(TEXT("Active auto-mute returns RejectedMuted"), MutedAttempt.Verdict, EMNA_ChatModerationVerdict::RejectedMuted);
	TestTrue(TEXT("Remaining mute time is 24s"), FMath::IsNearlyEqual(MutedAttempt.MuteRemainingSeconds, 24.0f, 0.1f));

	// After 30s mute expires (t=55.0): next violation escalates to Level 1 (60s = 30 * 2^1)
	const FMNA_ChatModerationResult Strike4 = UMNA_ChatModerationLibrary::ModerateChatMessage(
		TEXT("bbbbbbbbbbbb"), Config, SpamState, 55.0, 0.0f);
	TestEqual(TEXT("Strike 4 escalates mute"), Strike4.Verdict, EMNA_ChatModerationVerdict::RejectedSpamFlood);
	TestTrue(TEXT("Level 1 auto-mute escalates to 60s"), FMath::IsNearlyEqual(Strike4.MuteRemainingSeconds, 60.0f, 0.1f));

	// After 60s mute expires (t=116.0): next violation escalates to Level 2 (120s = 30 * 2^2)
	const FMNA_ChatModerationResult Strike5 = UMNA_ChatModerationLibrary::ModerateChatMessage(
		TEXT("cccccccccccc"), Config, SpamState, 116.0, 0.0f);
	TestTrue(TEXT("Level 2 auto-mute escalates to 120s"), FMath::IsNearlyEqual(Strike5.MuteRemainingSeconds, 120.0f, 0.1f));

	// 3. Sliding-window flood check (6 distinct messages in 8s allowed, 7th rejected)
	FMNA_ChatSpamState FloodState;
	for (int32 i = 0; i < 6; ++i)
	{
		const FMNA_ChatModerationResult OkRes = UMNA_ChatModerationLibrary::ModerateChatMessage(
			FString::Printf(TEXT("不同消息内容_%d"), i), Config, FloodState, 200.0 + i * 0.5, 0.0f);
		TestEqual(TEXT("Distinct message within flood threshold allowed"), OkRes.Verdict, EMNA_ChatModerationVerdict::Allowed);
	}
	const FMNA_ChatModerationResult FloodRes = UMNA_ChatModerationLibrary::ModerateChatMessage(
		TEXT("第七条触发洪泛拦截"), Config, FloodState, 203.5, 0.0f);
	TestEqual(TEXT("7th message inside 8s flood window rejected as RejectedSpamFlood"),
		FloodRes.Verdict, EMNA_ChatModerationVerdict::RejectedSpamFlood);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ChatWidgetHighContrastAndDeferredScrollTest,
	"MultiNetArch.Moderation.ChatWidgetHighContrastAndDeferredScroll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ChatWidgetHighContrastAndDeferredScrollTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride Guard;
	MNA_TestFixtures::FMNA_ScopedTestWorld Fixture;
	TestTrue(TEXT("Scoped test world initialized cleanly"), Fixture.IsValid());
	TestNotNull(TEXT("ChatState valid"), Fixture.ChatState);
	if (!Fixture.IsValid() || !Fixture.ChatState) return false;

	UMNA_DefaultChatWidget* ChatWidget = CreateWidget<UMNA_DefaultChatWidget>(Fixture.World, UMNA_DefaultChatWidget::StaticClass());
	TestNotNull(TEXT("UMNA_DefaultChatWidget created"), ChatWidget);
	if (!ChatWidget) return false;
	TestNotNull(TEXT("DefaultChatWidget has valid WidgetTree"), ChatWidget->WidgetTree.Get());
	if (!ChatWidget->WidgetTree) return false;

	// Build underlying Slate widget tree so NativeConstruct / ApplyHighContrastEditableTextBoxStyle runs
	TSharedRef<SWidget> BuiltSlate = ChatWidget->TakeWidget();
	ChatWidget->ForceSyncWithChatState();

	UEditableTextBox* InputBox = Cast<UEditableTextBox>(ChatWidget->WidgetTree->FindWidget(TEXT("ChatInputBox")));
	UBorder* BgBorder = Cast<UBorder>(ChatWidget->WidgetTree->FindWidget(TEXT("BackgroundBorder")));
	TestNotNull(TEXT("ChatInputBox found in WidgetTree"), InputBox);
	TestNotNull(TEXT("BackgroundBorder found in WidgetTree"), BgBorder);
	if (!InputBox || !BgBorder) return false;

	// 1. Verify high-contrast dark obsidian EditableTextBox style (MNA-1.png fix)
	const FEditableTextBoxStyle& Style = InputBox->GetWidgetStyle();
	const FLinearColor NormalBg = Style.BackgroundImageNormal.TintColor.GetSpecifiedColor();
	const FLinearColor NormalFg = Style.ForegroundColor.GetSpecifiedColor();
	const FLinearColor FocusedFg = Style.FocusedForegroundColor.GetSpecifiedColor();

	TestTrue(TEXT("InputBox normal background is deep dark obsidian (R < 0.10, G < 0.10, B < 0.15, A >= 0.90)"),
		NormalBg.R < 0.10f && NormalBg.G < 0.10f && NormalBg.B < 0.15f && NormalBg.A >= 0.90f);
	TestTrue(TEXT("InputBox foreground text is crisp near-white (R > 0.95, G > 0.95, B > 0.95)"),
		NormalFg.R > 0.95f && NormalFg.G > 0.95f && NormalFg.B > 0.95f);
	TestTrue(TEXT("InputBox focused foreground text is pure white"),
		FocusedFg.R > 0.95f && FocusedFg.G > 0.95f && FocusedFg.B > 0.95f);

	// 2. Verify multi-line message deferred scroll scheduling & countdown across 3 ticks (even when paused / DeltaTime=0)
	Fixture.ChatState->BroadcastChatMessage_Authority(
		TEXT("PLAYER_SCROLL_1"),
		TEXT("Alice"),
		TEXT("第一行长文本自动换行测试\n第二行内容\n第三行内容\n第四行底部对齐验证"),
		EMNA_ChatMessageType::Player,
		MNA_Tags::Chat_Channel_Global);

	TestEqual(TEXT("Multi-line message added to ChatWidget"), ChatWidget->GetDisplayedMessageCount(), 1);
	TestEqual(TEXT("PendingScrollToEndFrames armed to 3 upon multi-line message arrival"),
		ChatWidget->GetPendingScrollToEndFrames(), 3);

	UMNA_ChatMessageEntryWidget* Entry0 = ChatWidget->GetDisplayedMessageEntryAt(0);
	TestNotNull(TEXT("Entry widget 0 valid"), Entry0);
	if (Entry0)
	{
		TestTrue(TEXT("Multi-line newlines preserved in displayed message"),
			Entry0->GetDisplayedContentText().Contains(TEXT("\n")));
	}

	// Simulate 3 Slate ticks even with DeltaTime=0.0f (paused world) via TakeWidget/SWidget::Tick
	const FGeometry DummyGeo;
	BuiltSlate->Tick(DummyGeo, 0.0, 0.0f);
	TestEqual(TEXT("PendingScrollToEndFrames decrements to 2 on tick 1 (paused)"), ChatWidget->GetPendingScrollToEndFrames(), 2);
	BuiltSlate->Tick(DummyGeo, 0.0, 0.0f);
	TestEqual(TEXT("PendingScrollToEndFrames decrements to 1 on tick 2 (paused)"), ChatWidget->GetPendingScrollToEndFrames(), 1);
	BuiltSlate->Tick(DummyGeo, 0.0, 0.0f);
	TestEqual(TEXT("PendingScrollToEndFrames finishes at 0 on tick 3 (paused)"), ChatWidget->GetPendingScrollToEndFrames(), 0);

	// Opening chat input also schedules 3-frame deferred scroll so shrinking ScrollBox height stays pinned to bottom
	ChatWidget->OpenChatInput();
	TestEqual(TEXT("OpenChatInput schedules 3-frame deferred scroll"), ChatWidget->GetPendingScrollToEndFrames(), 3);
	TestTrue(TEXT("Active BackgroundBorder opacity darkened to >= 0.85"), BgBorder->GetBrushColor().A >= 0.85f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ModerationBundledLexiconIntegrationTest,
	"MultiNetArch.Moderation.BundledHighQualityLexicon",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ModerationBundledLexiconIntegrationTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride Guard(true);

	const FString BundledPath = UMNA_ChatModerationLibrary::GetBundledLexiconFilePath();
	TestTrue(FString::Printf(TEXT("Bundled CN+EN lexicon file exists on disk: %s"), *BundledPath),
		FPaths::FileExists(BundledPath));

	// Even when ExternalSensitiveLexiconPath is empty (e.g. legacy .ini), bEnableBuiltInSensitiveLexicon auto-loads the 20,000+ bundled lexicon
	FMNA_FeatureConfig Config = FMNA_FeatureConfig::MakeDefaultPreset();
	Config.bEnableProfanityFilter = true;
	Config.bEnableBuiltInSensitiveLexicon = true;
	Config.bRejectMessagesWithSensitiveWords = false;
	Config.ExternalSensitiveLexiconPath.Empty();
	Config.ProfanityMaskString = TEXT("***");
	Guard.Apply(Config);
	UMNA_ChatModerationLibrary::ReloadSensitiveLexicon();

	const int32 LoadedCount = UMNA_ChatModerationLibrary::GetLoadedSensitiveWordCount();
	TestTrue(FString::Printf(TEXT("Loaded high-quality sensitive pattern count >= 20000 (Actual: %d)"), LoadedCount),
		LoadedCount >= 20000);

	// 1. Verify newly bundled CN & EN words (not in small C++ fallback array) are caught including spaced/symbol obfuscations
	int32 HitCount = 0;
	TestEqual(TEXT("Bundled CN contraband/drug words masked accurately"),
		UMNA_ChatModerationLibrary::MaskSensitiveWords(TEXT("严禁兜售蒙_汗_药与三唑仑"), HitCount),
		TEXT("严禁兜售***与***"));
	TestEqual(TEXT("Two bundled CN hits masked"), HitCount, 2);

	TestEqual(TEXT("Bundled CN spaced cult/porn phrases masked"),
		UMNA_ChatModerationLibrary::MaskSensitiveWords(TEXT("拒绝全 能 神和黄 色 小 说传播"), HitCount),
		TEXT("拒绝***和***传播"));
	TestEqual(TEXT("Two spaced CN phrases masked"), HitCount, 2);

	TestEqual(TEXT("Bundled EN profanities masked on word boundaries"),
		UMNA_ChatModerationLibrary::MaskSensitiveWords(TEXT("Stop acting like a tosser and bugger"), HitCount),
		TEXT("Stop acting like a *** and ***"));
	TestEqual(TEXT("Two bundled EN hits masked"), HitCount, 2);

	// 2. Verify zero false positives on realistic CN/EN multiplayer gameplay, Showcase stations, cooking, combat & Scunthorpe traps
	const TArray<FString> CleanGameSentences = {
		TEXT("我去第四站测试一下3D战术标记和强制暂停投票"),
		TEXT("来二号点位集合完成订单，前面需要队友支援"),
		TEXT("这波绝杀笑死我了，去厨房切猪肉做热狗"),
		TEXT("发现尸体，机枪手注意毒奶一口"),
		TEXT("Clean the basement and trimming for the party event with master skill"),
		TEXT("The therapist ate a grape in the cockpit on Saturday night"),
		TEXT("掷出了 64 点（范围 1 - 100）")
	};

	for (const FString& CleanMsg : CleanGameSentences)
	{
		int32 CleanHits = -1;
		const FString Masked = UMNA_ChatModerationLibrary::MaskSensitiveWords(CleanMsg, CleanHits);
		TestEqual(FString::Printf(TEXT("Normal game chat untouched: %s"), *CleanMsg), Masked, CleanMsg);
		TestEqual(TEXT("Normal game chat hit count is 0"), CleanHits, 0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ModerationCookingZeroWidthAndUtf16SafetyTest,
	"MultiNetArch.Moderation.CookingAllowlistBypassAndUtf16Safety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ModerationCookingZeroWidthAndUtf16SafetyTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride Guard(true);

	FMNA_FeatureConfig Config = FMNA_FeatureConfig::MakeDefaultPreset();
	Config.bEnableProfanityFilter = true;
	Config.bEnableBuiltInSensitiveLexicon = true;
	Config.bRejectMessagesWithSensitiveWords = false;
	Config.bBlockChatUrls = true;
	Config.bEnableCharsetWhitelist = true;
	Config.ExternalSensitiveLexiconPath.Empty();
	Config.ProfanityMaskString = TEXT("***");
	Guard.Apply(Config);
	UMNA_ChatModerationLibrary::ReloadSensitiveLexicon();

	// 1. Cooking & everyday Scunthorpe-prone words MUST pass 100% with zero false positives
	const TArray<FString> ZeroFalsePositiveWords = {
		TEXT("spice"),
		TEXT("spicy"),
		TEXT("spices"),
		TEXT("spiced"),
		TEXT("saltwater"),
		TEXT("suspicious"),
		TEXT("trustful"),
		TEXT("nightwatch"),
		TEXT("Add spicy spices and spiced saltwater to the soup"),
		TEXT("A suspicious yet trustful nightwatch chef checks the stove")
	};
	for (const FString& SafeWord : ZeroFalsePositiveWords)
	{
		int32 SafeHits = -1;
		const FString Masked = UMNA_ChatModerationLibrary::MaskSensitiveWords(SafeWord, SafeHits);
		TestFalse(FString::Printf(TEXT("Cooking/everyday word must NOT trigger ContainsSensitiveWords: %s"), *SafeWord),
			UMNA_ChatModerationLibrary::ContainsSensitiveWords(SafeWord));
		TestEqual(FString::Printf(TEXT("Cooking/everyday word untouched: %s"), *SafeWord), Masked, SafeWord);
		TestEqual(TEXT("Cooking/everyday word has 0 hits"), SafeHits, 0);
	}

	// 2. Non-URL everyday dot phrases & version numbers MUST pass 100%
	const TArray<FString> SafeNonUrls = {
		TEXT("ok.gg"),
		TEXT("help.me"),
		TEXT("5.9.0.1"),
		TEXT("Engine upgraded to 5.9.0.1, ok.gg and help.me next round")
	};
	for (const FString& SafePhrase : SafeNonUrls)
	{
		TestFalse(FString::Printf(TEXT("Non-URL phrase must NOT trigger ContainsUrl: %s"), *SafePhrase),
			UMNA_ChatModerationLibrary::ContainsUrl(SafePhrase));
	}

	// 3. Zero-width U+200D smuggling inside sensitive words, URLs & IPs + newline/shortlink/spaced-dian URL bypasses MUST be 100% blocked
	FString ZwjProfanity = TEXT("傻");
	for (int32 i = 0; i < 12; ++i) MNA_TestFixtures::AppendUtf32Codepoint(ZwjProfanity, 0x200Du);
	ZwjProfanity += TEXT("逼");

	FString FirstBadChar;
	TestTrue(TEXT("Isolated U+200D smuggling between CJK letters rejected by ContainsDisallowedCharacters"),
		UMNA_ChatModerationLibrary::ContainsDisallowedCharacters(ZwjProfanity, FirstBadChar));
	TestFalse(TEXT("FirstBadChar populated for U+200D smuggling"), FirstBadChar.IsEmpty());
	TestTrue(TEXT("Zero-width U+200D smuggled profanity detected by ContainsSensitiveWords"),
		UMNA_ChatModerationLibrary::ContainsSensitiveWords(ZwjProfanity));
	int32 ZwjHits = 0;
	TestEqual(TEXT("Zero-width U+200D smuggled profanity masked completely"),
		UMNA_ChatModerationLibrary::MaskSensitiveWords(ZwjProfanity, ZwjHits), TEXT("***"));
	TestEqual(TEXT("Zero-width U+200D smuggled profanity hit count == 1"), ZwjHits, 1);

	FString ZwjUrl = TEXT("evil.");
	MNA_TestFixtures::AppendUtf32Codepoint(ZwjUrl, 0x200Du);
	ZwjUrl += TEXT("com");

	FString ZwjIp = TEXT("123.45.67.");
	MNA_TestFixtures::AppendUtf32Codepoint(ZwjIp, 0x200Du);
	ZwjIp += TEXT("89");

	const TArray<FString> BlockedBypassUrls = {
		ZwjUrl,
		ZwjIp,
		TEXT("bit.ly/abc"),
		TEXT("evil.\ncom"),
		TEXT("baidu 点 com")
	};
	for (const FString& BypassUrl : BlockedBypassUrls)
	{
		TestTrue(FString::Printf(TEXT("Bypass URL must be blocked by ContainsUrl: %s"), *BypassUrl),
			UMNA_ChatModerationLibrary::ContainsUrl(BypassUrl));
	}

	// 4. Elongated, Leet, Enclosed-Latin, Bundled alphanumeric & Traditional Chinese obfuscation MUST be 100% blocked
	FString EnclosedFuck;
	MNA_TestFixtures::AppendUtf32Codepoint(EnclosedFuck, 0x1F175u); // 🅵
	MNA_TestFixtures::AppendUtf32Codepoint(EnclosedFuck, 0x1F184u); // 🆄
	MNA_TestFixtures::AppendUtf32Codepoint(EnclosedFuck, 0x1F172u); // 🅲
	MNA_TestFixtures::AppendUtf32Codepoint(EnclosedFuck, 0x1F17Au); // 🅺

	FString EnclosedBadChar;
	TestTrue(TEXT("Enclosed Latin 🅵🆄🅲🅺 rejected by charset whitelist"),
		UMNA_ChatModerationLibrary::ContainsDisallowedCharacters(EnclosedFuck, EnclosedBadChar));

	const TArray<FString> BlockedObfuscations = {
		TEXT("fuuck"),
		TEXT("傻傻逼"),
		TEXT("$h17"),
		EnclosedFuck,
		TEXT("1m1j"),
		TEXT("開掛")
	};
	for (const FString& Obfuscated : BlockedObfuscations)
	{
		int32 Hits = 0;
		const FString Masked = UMNA_ChatModerationLibrary::MaskSensitiveWords(Obfuscated, Hits);
		TestTrue(FString::Printf(TEXT("Obfuscated sensitive token detected: %s"), *Obfuscated),
			UMNA_ChatModerationLibrary::ContainsSensitiveWords(Obfuscated));
		TestTrue(FString::Printf(TEXT("Obfuscated sensitive token masked (Hits >= 1): %s"), *Obfuscated),
			Hits >= 1 && Masked.Contains(TEXT("***")));
	}

	// 5. UTF-16 Emoji surrogate-pair boundary TruncateUtf16Safe MUST never produce an orphan high surrogate
	FString EmojiBoundary = TEXT("ABC");
	MNA_TestFixtures::AppendUtf32Codepoint(EmojiBoundary, 0x1F600u); // 2 UTF-16 code units: 0xD83D 0xDE00
	TestEqual(TEXT("ABC + Emoji occupies 5 UTF-16 code units"), EmojiBoundary.Len(), 5);

	auto VerifyNoTrailingHighSurrogate = [this](const FString& Label, const FString& Candidate)
	{
		if (Candidate.IsEmpty()) return;
		const uint16 LastCodeUnit = static_cast<uint16>(Candidate[Candidate.Len() - 1]);
		TestFalse(FString::Printf(TEXT("%s must not end with orphan high surrogate (0x%04X)"), *Label, LastCodeUnit),
			LastCodeUnit >= 0xD800u && LastCodeUnit <= 0xDBFFu);
	};

	const FString ModTrunc4 = UMNA_ChatModerationLibrary::TruncateUtf16Safe(EmojiBoundary, 4);
	TestEqual(TEXT("ModerationLibrary::TruncateUtf16Safe(ABC+Emoji, 4) trims cleanly to ABC"), ModTrunc4, TEXT("ABC"));
	VerifyNoTrailingHighSurrogate(TEXT("ModTrunc4"), ModTrunc4);

	const FString IdTrunc4 = UMNA_IdentityLibrary::TruncateUtf16Safe(EmojiBoundary, 4);
	TestEqual(TEXT("IdentityLibrary::TruncateUtf16Safe(ABC+Emoji, 4) trims cleanly to ABC"), IdTrunc4, TEXT("ABC"));
	VerifyNoTrailingHighSurrogate(TEXT("IdTrunc4"), IdTrunc4);

	const FString ModTrunc5 = UMNA_ChatModerationLibrary::TruncateUtf16Safe(EmojiBoundary, 5);
	TestEqual(TEXT("ModerationLibrary::TruncateUtf16Safe(ABC+Emoji, 5) preserves complete surrogate pair"), ModTrunc5, EmojiBoundary);

	const FString IdTrunc5 = UMNA_IdentityLibrary::TruncateUtf16Safe(EmojiBoundary, 5);
	TestEqual(TEXT("IdentityLibrary::TruncateUtf16Safe(ABC+Emoji, 5) preserves complete surrogate pair"), IdTrunc5, EmojiBoundary);

	FString SingleEmoji;
	MNA_TestFixtures::AppendUtf32Codepoint(SingleEmoji, 0x1F600u);
	const FString SingleEmojiTrunc1 = UMNA_ChatModerationLibrary::TruncateUtf16Safe(SingleEmoji, 1);
	TestTrue(TEXT("Truncating a single Emoji to 1 code unit returns empty string without orphan surrogate"), SingleEmojiTrunc1.IsEmpty());
	VerifyNoTrailingHighSurrogate(TEXT("SingleEmojiTrunc1"), SingleEmojiTrunc1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
