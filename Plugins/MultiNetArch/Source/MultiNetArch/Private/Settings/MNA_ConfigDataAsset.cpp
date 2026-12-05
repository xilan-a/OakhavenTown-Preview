// Copyright Cooker Team. All Rights Reserved.

#include "Settings/MNA_ConfigDataAsset.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Types/MNA_Tags.h"

namespace
{
	void CopyProjectMapDefaults(FMNA_FeatureConfig& OutConfig)
	{
		const UMNA_DeveloperSettings* DevSettings = GetDefault<UMNA_DeveloperSettings>();
		if (!DevSettings) return;
		OutConfig.DefaultNicknamePrefix = DevSettings->DefaultConfig.DefaultNicknamePrefix;
		OutConfig.DefaultLobbyMapPath = DevSettings->DefaultConfig.DefaultLobbyMapPath;
		OutConfig.DefaultGameMapPath = DevSettings->DefaultConfig.DefaultGameMapPath;
		OutConfig.PlayGameModeClassPath = DevSettings->DefaultConfig.PlayGameModeClassPath;
	}
}

FMNA_FeatureConfig::FMNA_FeatureConfig()
{
	DefaultLobbyMapPath = TEXT("");
	DefaultGameMapPath = TEXT("");
	PlayGameModeClassPath = TEXT("");
	DefaultLobbyMaxPlayers = 4;
	DefaultLobbyModeTag = MNA_Tags::Lobby_Mode_Standard;
	DefaultChatChannelTag = MNA_Tags::Chat_Channel_Global;
	ExternalSensitiveLexiconPath = TEXT("");
	BlockedProfanityWords = { TEXT("badword"), TEXT("toxicspam") };
	AllowlistedWords = {
		TEXT("class"),
		TEXT("classic"),
		TEXT("assassin"),
		TEXT("pass"),
		TEXT("grass"),
		TEXT("glass"),
		TEXT("document"),
		TEXT("button"),
		TEXT("analysis"),
		TEXT("title"),
		TEXT("scrap"),
		TEXT("scunthorpe")
	};

	WorldPingTypeStyles = {
		MakeBuiltInDefaultPingStyle(EMNA_PingType::Location),
		MakeBuiltInDefaultPingStyle(EMNA_PingType::Danger),
		MakeBuiltInDefaultPingStyle(EMNA_PingType::Item),
		MakeBuiltInDefaultPingStyle(EMNA_PingType::Help),
		MakeBuiltInDefaultPingStyle(EMNA_PingType::Acknowledge)
	};
}

FMNA_WorldPingTypeStyle FMNA_FeatureConfig::MakeBuiltInDefaultPingStyle(EMNA_PingType InPingType)
{
	FMNA_WorldPingTypeStyle Style;
	Style.PingType = InPingType;
	Style.MeshScale = FVector::OneVector;
	Style.BeaconScale = 1.0f;
	Style.LabelHeightOffset = 368.0f;

	switch (InPingType)
	{
	case EMNA_PingType::Location:
		Style.DisplayLabel = TEXT("1 · 位置标记");
		Style.SubtitleText = TEXT("集合 / 前往此处");
		Style.ThemeColor = FLinearColor(0.122f, 0.839f, 1.000f, 1.0f);
		Style.ShapePreset = EMNA_PingVisualShape::DownwardCone;
		Style.bShowGroundRing = true;
		break;

	case EMNA_PingType::Danger:
		Style.DisplayLabel = TEXT("2 · 危险警报");
		Style.SubtitleText = TEXT("小心敌情 / 危险区域！");
		Style.ThemeColor = FLinearColor(1.000f, 0.141f, 0.125f, 1.0f);
		Style.ShapePreset = EMNA_PingVisualShape::ExclamationMark;
		Style.bShowGroundRing = false;
		break;

	case EMNA_PingType::Item:
		Style.DisplayLabel = TEXT("3 · 物资标记");
		Style.SubtitleText = TEXT("发现重要物资 / 补给");
		Style.ThemeColor = FLinearColor(1.000f, 0.816f, 0.078f, 1.0f);
		Style.ShapePreset = EMNA_PingVisualShape::RotatingDiamond;
		Style.bShowGroundRing = true;
		break;

	case EMNA_PingType::Help:
		Style.DisplayLabel = TEXT("4 · 请求支援");
		Style.SubtitleText = TEXT("需要队友协助！");
		Style.ThemeColor = FLinearColor(0.157f, 0.941f, 0.376f, 1.0f);
		Style.ShapePreset = EMNA_PingVisualShape::PlusCross;
		Style.bShowGroundRing = false;
		break;

	case EMNA_PingType::Acknowledge:
		Style.DisplayLabel = TEXT("5 · 收到确认");
		Style.SubtitleText = TEXT("已收到 · 正在赶来");
		Style.ThemeColor = FLinearColor(0.741f, 0.322f, 1.000f, 1.0f);
		Style.ShapePreset = EMNA_PingVisualShape::RallyFlag;
		Style.bShowGroundRing = false;
		break;

	default:
		break;
	}
	return Style;
}

FMNA_WorldPingTypeStyle FMNA_FeatureConfig::ResolveWorldPingStyle(EMNA_PingType InPingType) const
{
	for (const FMNA_WorldPingTypeStyle& ConfiguredStyle : WorldPingTypeStyles)
	{
		if (ConfiguredStyle.PingType == InPingType)
		{
			FMNA_WorldPingTypeStyle Resolved = ConfiguredStyle;
			if (Resolved.DisplayLabel.TrimStartAndEnd().IsEmpty())
			{
				Resolved.DisplayLabel = MakeBuiltInDefaultPingStyle(InPingType).DisplayLabel;
			}
			if (Resolved.BeaconScale <= 0.01f) Resolved.BeaconScale = 1.0f;
			if (Resolved.LabelHeightOffset <= 10.0f) Resolved.LabelHeightOffset = 368.0f;
			return Resolved;
		}
	}
	return MakeBuiltInDefaultPingStyle(InPingType);
}

FMNA_FeatureConfig FMNA_FeatureConfig::MakeDefaultPreset()
{
	FMNA_FeatureConfig Config;
	CopyProjectMapDefaults(Config);
	return Config;
}

FMNA_FeatureConfig FMNA_FeatureConfig::MakeMinimalPreset()
{
	FMNA_FeatureConfig Config = MakeDefaultPreset();
	Config.bEnableReconnectTokenVerification = false;
	Config.bEnableMatchRosterLock = false;
	Config.bEnableReconnectGracePeriod = false;
	Config.bEnableReconnectGameplaySnapshot = false;
	Config.bEnableSpectatorSystem = false;
	Config.bEnableWorldPingSystem = false;
	Config.bAutoSpawnWorldPingActors = false;
	Config.bEnableWorldPingOffScreenIndicator = false;
	Config.bEnableWorldPingRadialWheel = false;
	Config.bEnableCollectiveVoteSystem = false;
	Config.bEnableMandatoryBlockingVote = false;
	Config.bEnableChatRateLimiting = false;
	Config.bEnableProfanityFilter = false;
	Config.bEnableBuiltInSensitiveLexicon = false;
	Config.ExternalSensitiveLexiconPath.Empty();
	Config.bEnableCharsetWhitelist = false;
	Config.bBlockChatUrls = false;
	Config.bApplyModerationToNicknames = false;
	Config.bEnableSpamDuplicateDetection = false;
	Config.bEnableSpamAutoMute = false;
	Config.bEnableClientProfilePersistence = false;
	Config.bEnableSessionSavePersistence = false;
	Config.bEnableNetHealthIndicator = false;
	Config.bPersistHostBans = false;
	return Config;
}

FMNA_FeatureConfig FMNA_FeatureConfig::MakeCompetitivePreset()
{
	FMNA_FeatureConfig Config = MakeDefaultPreset();
	Config.bEnablePersistentIdentity = true;
	Config.bEnableReconnectTokenVerification = true;
	Config.bEnableMatchRosterLock = true;
	Config.bEnableSpectatorSystem = true;
	Config.bHoldLateJoinersInSpectator = true;
	Config.bEnableSessionBanEnforcement = true;
	Config.bEnableLobbyReadyCheckGate = true;
	Config.LobbyReadyCountdownSeconds = 5;
	Config.bEnableReconnectGracePeriod = true;
	Config.ReconnectGracePeriodSeconds = 90.0f;
	Config.bEnableReconnectGameplaySnapshot = true;
	Config.bAutoSerializePlayerStateOnReconnect = true;
	Config.bEnableVoteKick = false;
	Config.bEnableChatRateLimiting = true;
	Config.ChatRateLimitBurstCapacity = 3;
	Config.ChatRateLimitRefillRatePerSecond = 0.8f;
	Config.bEnableProfanityFilter = true;
	Config.bEnableBuiltInSensitiveLexicon = true;
	Config.bEnableCharsetWhitelist = true;
	Config.bBlockChatUrls = true;
	Config.bEnableSpamDuplicateDetection = true;
	Config.DuplicateMessageWindowSeconds = 20.0f;
	Config.MaxIdenticalMessagesInWindow = 1;
	Config.FloodMessageCount = 4;
	Config.FloodWindowSeconds = 8.0f;
	Config.bEnableSpamAutoMute = true;
	Config.SpamStrikesBeforeAutoMute = 2;
	Config.SpamAutoMuteBaseSeconds = 60.0f;
	Config.bEnableHostAuthority = true;
	Config.bRestrictSettingsChangesToHost = true;
	Config.ScoreboardGoodPingThresholdMs = 45;
	Config.ScoreboardFairPingThresholdMs = 100;
	Config.NetWarningPingMs = 95;
	Config.NetCriticalPingMs = 180;
	return Config;
}

FMNA_FeatureConfig FMNA_FeatureConfig::MakeCoopCasualPreset()
{
	FMNA_FeatureConfig Config = MakeDefaultPreset();
	Config.DefaultLobbyMaxPlayers = 8;
	Config.bEnableMatchRosterLock = false;
	Config.bAutoStartCountdownWhenAllReady = true;
	Config.LobbyReadyCountdownSeconds = 3;
	Config.bEnableReconnectGracePeriod = true;
	Config.ReconnectGracePeriodSeconds = 180.0f;
	Config.MaxActiveWorldPings = 16;
	Config.WorldPingDurationScale = 1.5f;
	Config.ChatRateLimitBurstCapacity = 10;
	Config.ChatRateLimitRefillRatePerSecond = 3.0f;
	Config.MaxIdenticalMessagesInWindow = 3;
	Config.FloodMessageCount = 10;
	Config.MaxRepeatedCharRun = 12;
	return Config;
}

UMNA_ConfigDataAsset::UMNA_ConfigDataAsset()
{
}

FPrimaryAssetId UMNA_ConfigDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("MNA_ConfigDataAsset"), GetFName());
}
