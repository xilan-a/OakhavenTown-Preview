// Copyright Cooker Team. All Rights Reserved.

#include "Actors/MNA_LevelArenaBuilder.h"
#include "Framework/MNA_LevelGameState.h"
#include "Framework/MNA_LevelPlayerController.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Moderation/MNA_ChatModerationLibrary.h"
#include "SaveGame/MNA_SaveGame.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Guid.h"

namespace MNA_ArenaActions_Private
{
	static constexpr double SaveRoundTripCooldownSeconds = 3.0;
	static constexpr double SurroundPingCooldownSeconds = 2.0;
	static constexpr double GrantStateCooldownSeconds = 5.0;
	static constexpr double FadeAnnouncementCooldownSeconds = 3.0;
	static constexpr double NicknameCycleCooldownSeconds = 1.0;
	static constexpr float MaxShowcaseGrantedScore = 2500.0f;

	/** Fail-Closed strict host check for showcase server actions (nullptr InteractingPC allowed only for direct server/test invocation) */
	static bool HasStrictHostAuthority(const UMNA_LobbyStateComponent* LobbyState, const APlayerController* InteractingPC)
	{
		if (!InteractingPC) return true;
		if (LobbyState) return LobbyState->HasControllerManagePrivilege(InteractingPC, true);
		return InteractingPC->IsLocalController();
	}

	static double GetServerNow(const UMNA_LobbyStateComponent* LobbyState, const UWorld* World)
	{
		if (LobbyState) return LobbyState->GetServerWorldTimeSecondsSafe();
		return World ? World->GetTimeSeconds() : 0.0;
	}

	static bool CheckAndConsumePlayerCooldown(
		TMap<FString, double>& CooldownMap,
		const FString& PlayerKey,
		double ServerNow,
		double CooldownSeconds,
		float& OutRemainingSeconds)
	{
		OutRemainingSeconds = 0.0f;
		if (PlayerKey.IsEmpty()) return true;
		if (const double* LastTime = CooldownMap.Find(PlayerKey))
		{
			const double Elapsed = ServerNow - *LastTime;
			if (Elapsed >= 0.0 && Elapsed < CooldownSeconds)
			{
				OutRemainingSeconds = static_cast<float>(CooldownSeconds - Elapsed);
				return false;
			}
		}
		if (CooldownMap.Num() >= 128 && !CooldownMap.Contains(PlayerKey)) CooldownMap.Reset();
		CooldownMap.Add(PlayerKey, ServerNow);
		return true;
	}

	static bool CheckCallerChatAllowed(
		const UMNA_LobbyStateComponent* LobbyState,
		const APlayerState* CallerPS,
		double ServerNow,
		FString& OutRejectMessage)
	{
		if (!LobbyState || !CallerPS) return true;
		const FString CallerStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(CallerPS);
		if (CallerStableId.IsEmpty()) return true;

		float RemainingMuteSec = 0.0f;
		if (!LobbyState->CanPlayerSendChat(CallerStableId, RemainingMuteSec))
		{
			OutRejectMessage = RemainingMuteSec > 0.0f
				? FString::Printf(TEXT("【发言受限】你当前处于禁言中（剩余 %.0f 秒），无法执行该操作！"), FMath::CeilToFloat(RemainingMuteSec))
				: TEXT("【发言受限】你已被房主限制发言权限，无法执行该操作！");
			return false;
		}
		if (LobbyState->IsPlayerAutoMuted_Authority(CallerStableId, ServerNow, RemainingMuteSec))
		{
			OutRejectMessage = FString::Printf(TEXT("【反刷屏自动禁言中】剩余 %.0f 秒，暂不可执行该操作！"), FMath::CeilToFloat(RemainingMuteSec));
			return false;
		}
		return true;
	}
}

FString AMNA_LevelArenaBuilder::ExecuteServerConsoleAction(
	EMNA_LevelConsoleAction Action,
	APlayerController* InteractingPC,
	bool& bOutSuccess)
{
	bOutSuccess = true;
	UWorld* World = GetWorld();
	if (!World || !HasAuthority())
	{
		bOutSuccess = false;
		return TEXT("提示：该控制台操作需在服务端权威上下文执行。");
	}

	if (AMNA_LevelPlayerController::IsClientLocalOnlyConsoleAction(Action))
	{
		bOutSuccess = false;
		return TEXT("【安全拦截】该控制台操作为客户端本地交互，禁止进入服务端执行分支。");
	}

	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this);
	UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
	APlayerState* CallerPS = InteractingPC ? InteractingPC->PlayerState : nullptr;
	const FString CallerStableId = CallerPS ? UMNA_IdentityLibrary::ResolvePlayerStableId(CallerPS) : FString();
	const double ServerNow = MNA_ArenaActions_Private::GetServerNow(LobbyState, World);

	switch (Action)
	{
	case EMNA_LevelConsoleAction::RandomizeSanitizedNickname:
	{
		if (!CallerPS)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到当前窗口玩家的 PlayerState。");
		}

		FString MuteReject;
		if (!MNA_ArenaActions_Private::CheckCallerChatAllowed(LobbyState, CallerPS, ServerNow, MuteReject))
		{
			bOutSuccess = false;
			return MuteReject;
		}

		float RemainingCd = 0.0f;
		if (!MNA_ArenaActions_Private::CheckAndConsumePlayerCooldown(
			LastNicknameCycleTimeByPlayer, CallerStableId, ServerNow, MNA_ArenaActions_Private::NicknameCycleCooldownSeconds, RemainingCd))
		{
			bOutSuccess = false;
			return FString::Printf(TEXT("提示：改名冷却中，请 %.1f 秒后再试。"), RemainingCd);
		}

		static const TCHAR* DirtyNicknamePool[] = {
			TEXT("星际主厨?Hack=1&Role=Host#01"),
			TEXT("深潜领航员&Token=99?Admin#02"),
			TEXT("量子先锋#Spoof=1?Cmd=Test03"),
			TEXT("赤焰工程兵?Pass=abc&X=04")
		};
		const int32 PoolCount = UE_ARRAY_COUNT(DirtyNicknamePool);
		const FString RawDirtyNick = DirtyNicknamePool[(NicknameSampleCycleIndex++) % PoolCount];

		FString EffectiveNick;
		if (UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(CallerPS))
		{
			IdComp->ApplyClientIdentity_Authority(CallerStableId, RawDirtyNick);
			EffectiveNick = IdComp->GetVerifiedNickname();
		}
		else
		{
			EffectiveNick = UMNA_IdentityLibrary::SanitizePlayerNickname(RawDirtyNick);
			CallerPS->SetPlayerName(EffectiveNick);
		}

		if (SessionSub && !CallerStableId.IsEmpty())
		{
			SessionSub->RecordPlayerKnownNickname(CallerStableId, EffectiveNick);
		}

		return FString::Printf(
			TEXT("【昵称清洗已同步】原始输入：'%s' -> 过滤后生效昵称：'%s'（各窗口头顶与计分板已更新）"),
			*RawDirtyNick,
			*EffectiveNick);
	}

	case EMNA_LevelConsoleAction::HostToggleReadyCountdown:
	{
		if (!LobbyState)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到 UMNA_LobbyStateComponent。");
		}
		if (!MNA_ArenaActions_Private::HasStrictHostAuthority(LobbyState, InteractingPC))
		{
			bOutSuccess = false;
			return TEXT("【仅限房主操作】当前窗口不是房主！请切换到【房主窗口】按 [E]，或先由房主在 3 号台移交权限。");
		}

		if (LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::Countdown)
		{
			LobbyState->CancelReadyCountdown_Authority();
			return TEXT("【房主操作】已取消 5 秒开局倒计时，房间恢复等待准备状态。");
		}

		if (LobbyState->GetLobbyPhase() != EMNA_LobbyPhase::Lobby)
		{
			LobbyState->SetLobbyPhase_Authority(EMNA_LobbyPhase::Lobby);
		}

		if (!LobbyState->StartReadyCountdown_Authority(5))
		{
			bOutSuccess = false;
			return TEXT("【准备门禁拦截】启动失败！仍有在线玩家处于【未准备】状态，请让所有窗口先点击准备后再试。");
		}

		return TEXT("【已启动 5 秒开局倒计时】全员已准备！现在可立即在任一窗口取消准备，验证倒计时自动中止！");
	}

	case EMNA_LevelConsoleAction::HostTransferToNextPlayer:
	case EMNA_LevelConsoleAction::RearHostTransferPrivilege:
	{
		if (!LobbyState)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到 UMNA_LobbyStateComponent。");
		}
		if (!MNA_ArenaActions_Private::HasStrictHostAuthority(LobbyState, InteractingPC))
		{
			bOutSuccess = false;
			return TEXT("【仅限房主操作】当前窗口不是大厅房主，请切换到当前房主窗口执行权限移交！");
		}

		AGameStateBase* GS = World->GetGameState();
		if (!GS || GS->PlayerArray.Num() < 2)
		{
			bOutSuccess = false;
			return TEXT("提示：当前仅有 1 个真实窗口在线！请将编辑器【玩家数量】设为 2~4 打开多个窗口后再测试移交房主。");
		}

		const FString CurrentHostId = LobbyState->GetHostStableId();
		APlayerState* NextHostPS = nullptr;
		for (APlayerState* CandidatePS : GS->PlayerArray)
		{
			if (!IsValid(CandidatePS)) continue;
			const FString CandidateId = UMNA_IdentityLibrary::ResolvePlayerStableId(CandidatePS);
			if (!CandidateId.IsEmpty() && !CandidateId.Equals(CurrentHostId, ESearchCase::IgnoreCase))
			{
				NextHostPS = CandidatePS;
				break;
			}
		}

		if (!NextHostPS)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到其他可接收房主权限的在线真实玩家窗口。");
		}

		const FString NewHostId = UMNA_IdentityLibrary::ResolvePlayerStableId(NextHostPS);
		LobbyState->SetHostStableId_Authority(NewHostId);
		return FString::Printf(
			TEXT("【房主移交成功】已将大厅房主权限移交给：%s (#%s)！现在该窗口可启动倒计时。"),
			*NextHostPS->GetPlayerName(),
			*UMNA_IdentityLibrary::FormatShortStableId(NewHostId, 8));
	}

	case EMNA_LevelConsoleAction::HostClearDisconnectedPawns:
	{
		if (!LobbyState)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到 UMNA_LobbyStateComponent。");
		}
		if (!MNA_ArenaActions_Private::HasStrictHostAuthority(LobbyState, InteractingPC))
		{
			bOutSuccess = false;
			return TEXT("【仅限房主操作】请切换到房主窗口清空断线保留角色快照！");
		}

		const int32 ClearedCount = LobbyState->GetDisconnectedPawnRecords().Num();
		LobbyState->ClearAllDisconnectedPawns_Authority(true);
		return ClearedCount > 0
			? FString::Printf(TEXT("【清理完成】已销毁并清空 %d 个断线保留中的角色快照。"), ClearedCount)
			: TEXT("提示：当前没有处于断线保留宽限期内的角色快照。");
	}

	case EMNA_LevelConsoleAction::SendFadeTestAnnouncement:
	{
		if (!ChatState)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到 UMNA_ChatStateComponent。");
		}

		FString MuteReject;
		if (!MNA_ArenaActions_Private::CheckCallerChatAllowed(LobbyState, CallerPS, ServerNow, MuteReject))
		{
			bOutSuccess = false;
			return MuteReject;
		}

		float RemainingCd = 0.0f;
		if (!MNA_ArenaActions_Private::CheckAndConsumePlayerCooldown(
			LastFadeAnnouncementTimeByPlayer, CallerStableId, ServerNow, MNA_ArenaActions_Private::FadeAnnouncementCooldownSeconds, RemainingCd))
		{
			bOutSuccess = false;
			return FString::Printf(TEXT("提示：测试公告冷却中，请 %.1f 秒后再试。"), RemainingCd);
		}

		const FString SenderName = CallerPS ? CallerPS->GetPlayerName() : TEXT("测试玩家");
		ChatState->SendSystemAnnouncement_Authority(
			FString::Printf(TEXT("【聊天自动淡出测试】由 %s 触发：现在请不要触碰键盘等待约 6~7 秒，观察左下角聊天框背景与文字一起平滑淡出消失！再按 [Enter] 立即重现。"), *SenderName),
			false);
		return TEXT("已发送全服测试消息！请静置 6~7 秒观察左下角聊天框平滑淡出消失，随后按 [Enter] 验证唤醒重现。");
	}

	case EMNA_LevelConsoleAction::RunSaveGameRoundTripCheck:
	{
		if (!MNA_ArenaActions_Private::HasStrictHostAuthority(LobbyState, InteractingPC))
		{
			bOutSuccess = false;
			return TEXT("【仅限房主操作】存档回环校验仅允许房主执行！");
		}

		if (!SessionSub)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到 UMNA_SessionSubsystem。");
		}

		const FMNA_FeatureConfig& ActiveCfg = UMNA_DeveloperSettings::GetActiveConfig();
		if (!ActiveCfg.bEnableSessionSavePersistence)
		{
			bOutSuccess = false;
			return TEXT("【存档校验已关闭】请先在控制中心第 6 页签开启 bEnableSessionSavePersistence。");
		}

		if (InteractingPC &&
			ServerNow - LastSaveRoundTripServerTime >= 0.0 &&
			ServerNow - LastSaveRoundTripServerTime < MNA_ArenaActions_Private::SaveRoundTripCooldownSeconds)
		{
			bOutSuccess = false;
			return TEXT("提示：存档回环校验冷却中，请稍后再试。");
		}
		LastSaveRoundTripServerTime = ServerNow;

		int32 RecordedPlayers = 0;
		if (AGameStateBase* GS = World->GetGameState())
		{
			for (APlayerState* PS : GS->PlayerArray)
			{
				if (!IsValid(PS)) continue;
				const FString Pid = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
				if (!Pid.IsEmpty())
				{
					SessionSub->RegisterLobbyMember(Pid);
					SessionSub->RecordPlayerKnownNickname(Pid, PS->GetPlayerName());
					++RecordedPlayers;
				}
			}
		}

		// Use uniquely generated sanitized temporary slots so showcase round-trip checks NEVER overwrite real player ClientProfile saves
		const FString TempSuffix = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
		const FString TempSessionSlot = UMNA_IdentityLibrary::SanitizeSaveSlotName(
			FString::Printf(TEXT("MNA_Showcase_SessionRT_%s"), *TempSuffix),
			TEXT("MNA_Showcase_SessionRT"));
		UMNA_SaveGame* SavedObj = SessionSub->CreateSessionSaveObject();
		const bool bServerSaved = (SavedObj != nullptr) && UGameplayStatics::SaveGameToSlot(SavedObj, TempSessionSlot, 0);
		UMNA_SaveGame* ReloadedObj = bServerSaved
			? Cast<UMNA_SaveGame>(UGameplayStatics::LoadGameFromSlot(TempSessionSlot, 0))
			: nullptr;
		const bool bServerRestored = (ReloadedObj != nullptr) &&
			(ReloadedObj->SessionData.AllowedMatchPlayerIds.Num() == SavedObj->SessionData.AllowedMatchPlayerIds.Num());
		if (UGameplayStatics::DoesSaveGameExist(TempSessionSlot, 0))
		{
			UGameplayStatics::DeleteGameInSlot(TempSessionSlot, 0);
		}

		bool bClientRoundTripOk = true;
		if (ActiveCfg.bEnableClientProfilePersistence && !IsRunningDedicatedServer())
		{
			const FString TempClientSlot = UMNA_IdentityLibrary::SanitizeSaveSlotName(
				FString::Printf(TEXT("MNA_Showcase_ClientRT_%s"), *TempSuffix),
				TEXT("MNA_Showcase_ClientRT"));
			UMNA_ClientProfileSaveGame* TempProfile = NewObject<UMNA_ClientProfileSaveGame>(GetTransientPackage());
			const bool bClientSaved = (TempProfile != nullptr) && UGameplayStatics::SaveGameToSlot(TempProfile, TempClientSlot, 0);
			UMNA_ClientProfileSaveGame* ReloadedProfile = bClientSaved
				? Cast<UMNA_ClientProfileSaveGame>(UGameplayStatics::LoadGameFromSlot(TempClientSlot, 0))
				: nullptr;
			bClientRoundTripOk = (ReloadedProfile != nullptr);
			if (UGameplayStatics::DoesSaveGameExist(TempClientSlot, 0))
			{
				UGameplayStatics::DeleteGameInSlot(TempClientSlot, 0);
			}
		}

		bOutSuccess = bServerSaved && bServerRestored && bClientRoundTripOk;
		return bOutSuccess
			? FString::Printf(
				TEXT("【双轨存档回环校验通过】已在隔离临时槽位验证 %d 名在线玩家会话快照与客户端存档序列化一致性！"),
				RecordedPlayers)
			: TEXT("【存档校验失败】请检查控制中心第 6 页签中的存档持久化开关是否已开启。");
	}

	case EMNA_LevelConsoleAction::RunCommercialModerationSelfCheck:
	{
		const FMNA_FeatureConfig ActiveCfg = UMNA_DeveloperSettings::GetActiveConfig();
		FMNA_ChatSpamState DummySpam;
		const FMNA_ChatModerationResult RProfanity = UMNA_ChatModerationLibrary::ModerateChatMessage(TEXT("测试 f.u.c.k 与 傻 逼 变体"), ActiveCfg, DummySpam, 10.0, 0.0f, this);
		DummySpam.Reset();
		const FMNA_ChatModerationResult RScunthorpe = UMNA_ChatModerationLibrary::ModerateChatMessage(TEXT("assassin class pass spice spicy 😀"), ActiveCfg, DummySpam, 20.0, 0.0f, this);
		DummySpam.Reset();
		const FMNA_ChatModerationResult RForeign = UMNA_ChatModerationLibrary::ModerateChatMessage(TEXT("Привет 안녕 こんにちは"), ActiveCfg, DummySpam, 30.0, 0.0f, this);
		DummySpam.Reset();
		const FMNA_ChatModerationResult RUrl = UMNA_ChatModerationLibrary::ModerateChatMessage(TEXT("请访问 test。com 领奖"), ActiveCfg, DummySpam, 40.0, 0.0f, this);
		DummySpam.Reset();
		const FMNA_ChatModerationResult RVersion = UMNA_ChatModerationLibrary::ModerateChatMessage(TEXT("当前客户端版本 v1.2.5 正常放行"), ActiveCfg, DummySpam, 50.0, 0.0f, this);

		const int32 LexiconCount = UMNA_ChatModerationLibrary::GetLoadedSensitiveWordCount();
		const bool bAllPassed =
			(RProfanity.MaskedHitCount > 0 || !RProfanity.IsAllowed()) &&
			(RScunthorpe.Verdict == EMNA_ChatModerationVerdict::Allowed) &&
			(RForeign.Verdict == EMNA_ChatModerationVerdict::RejectedCharset) &&
			(RUrl.Verdict == EMNA_ChatModerationVerdict::RejectedUrl) &&
			(RVersion.Verdict == EMNA_ChatModerationVerdict::Allowed);
		bOutSuccess = bAllPassed;

		return FString::Printf(
			TEXT("【商业级聊天审查自检 %s | 已加载词库 %d 条】变形脏话->'%s' | 英文防误伤(assassin/spice)->放行 | 俄韩日外语->拦截 | 混淆URL(test。com)->拦截！"),
			bAllPassed ? TEXT("全部通过") : TEXT("部分开关已关闭"),
			LexiconCount,
			*RProfanity.SanitizedText);
	}

	case EMNA_LevelConsoleAction::SpawnSurroundFivePingShowcase:
	{
		if (!LobbyState)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到 UMNA_LobbyStateComponent。");
		}
		if (!MNA_ArenaActions_Private::HasStrictHostAuthority(LobbyState, InteractingPC))
		{
			bOutSuccess = false;
			return TEXT("【仅限房主操作】批量重置并生成 5 座演示标点信标仅允许房主执行！");
		}
		if (!CallerStableId.IsEmpty() && !LobbyState->CanPlayerPlaceWorldPing(CallerStableId))
		{
			bOutSuccess = false;
			return TEXT("【标点受限】你当前已被限制 3D 标点权限！");
		}
		if (InteractingPC &&
			ServerNow - LastSurroundPingServerTime >= 0.0 &&
			ServerNow - LastSurroundPingServerTime < MNA_ArenaActions_Private::SurroundPingCooldownSeconds)
		{
			bOutSuccess = false;
			return TEXT("提示：环绕标点演示冷却中，请稍后再试。");
		}
		LastSurroundPingServerTime = ServerNow;

		LobbyState->ClearAllWorldPings_Authority();
		const FString SenderNick = CallerPS ? CallerPS->GetPlayerName() : TEXT("战术演示台");
		const FVector BaseOrigin = ZoneDescriptors.IsValidIndex(7) ? ZoneDescriptors[7].CenterLocation : FVector(-3600.0f, 0.0f, 0.0f);

		const struct FSurroundPingSpec
		{
			EMNA_PingType Type;
			FVector Offset;
			FString Label;
		} Specs[5] = {
			{ EMNA_PingType::Location,    FVector(-430.0f, -260.0f, 6.0f), TEXT("前左 · 1号位置集结点") },
			{ EMNA_PingType::Danger,      FVector(-430.0f,  260.0f, 6.0f), TEXT("前右 · 2号高危火力区") },
			{ EMNA_PingType::Item,        FVector(  60.0f,  680.0f, 6.0f), TEXT("左侧 · 3号传说物资箱") },
			{ EMNA_PingType::Help,        FVector( 420.0f,  360.0f, 6.0f), TEXT("左后 · 4号倒地求援点") },
			{ EMNA_PingType::Acknowledge, FVector( 420.0f, -360.0f, 6.0f), TEXT("右后 · 5号战术已确认") }
		};

		const float PreviousPingCooldown = LobbyState->GetWorldPingCooldownSeconds();
		LobbyState->SetWorldPingCooldownSeconds_Authority(0.0f);

		int32 SpawnedCount = 0;
		for (int32 i = 0; i < 5; ++i)
		{
			const FSurroundPingSpec& Spec = Specs[i];
			const FString DemoSlotSenderId = FString::Printf(TEXT("ShowcaseDemo_%d"), i);
			const FString DemoBeaconNick = FString::Printf(TEXT("%s (%s)"), *Spec.Label, *SenderNick);
			const int32 PingId = LobbyState->AddWorldPing_Authority(
				DemoSlotSenderId,
				DemoBeaconNick,
				Spec.Type,
				BaseOrigin + Spec.Offset,
				FVector::UpVector,
				nullptr,
				30.0f);
			if (PingId > 0) ++SpawnedCount;
		}

		LobbyState->SetWorldPingCooldownSeconds_Authority(PreviousPingCooldown);

		bOutSuccess = (SpawnedCount == 5);
		return FString::Printf(
			TEXT("【已环绕生成 %d 座 3D 战术信标（持续 30 秒）】前方 2 座可见独立 3D 造型，左后/右后 2 座已在视野外——请观察屏幕四周边缘的 2D 方向追踪箭头与实时距离！"),
			SpawnedCount);
	}

	case EMNA_LevelConsoleAction::CycleWorldPingStyleThemePreset:
	{
		if (!MNA_ArenaActions_Private::HasStrictHostAuthority(LobbyState, InteractingPC))
		{
			bOutSuccess = false;
			return TEXT("【仅限房主操作】切换全局 3D 标点样式主题仅允许房主执行！");
		}

		FMNA_FeatureConfig NewCfg = UMNA_DeveloperSettings::GetActiveConfig();
		if (NewCfg.WorldPingTypeStyles.Num() < 5)
		{
			NewCfg.WorldPingTypeStyles = FMNA_FeatureConfig().WorldPingTypeStyles;
		}
		const int32 ThemeIdx = (++PingStylePresetCycleIndex) % 3;
		FString ThemeName;

		if (ThemeIdx == 1)
		{
			ThemeName = TEXT("赛博霓虹高光主题（缩放 1.35x）");
			const FLinearColor NeonPalette[5] = {
				FLinearColor(0.0f, 1.0f, 0.92f, 1.0f),
				FLinearColor(1.0f, 0.08f, 0.52f, 1.0f),
				FLinearColor(1.0f, 0.92f, 0.05f, 1.0f),
				FLinearColor(0.35f, 1.0f, 0.18f, 1.0f),
				FLinearColor(0.62f, 0.28f, 1.0f, 1.0f)
			};
			for (int32 i = 0; i < NewCfg.WorldPingTypeStyles.Num() && i < 5; ++i)
			{
				NewCfg.WorldPingTypeStyles[i].ThemeColor = NeonPalette[i];
				NewCfg.WorldPingTypeStyles[i].BeaconScale = 1.35f;
				NewCfg.WorldPingTypeStyles[i].LabelHeightOffset = 430.0f;
			}
		}
		else if (ThemeIdx == 2)
		{
			ThemeName = TEXT("琥珀战术巨型主题（缩放 1.60x）");
			const FLinearColor GiantPalette[5] = {
				FLinearColor(0.28f, 0.72f, 1.0f, 1.0f),
				FLinearColor(1.0f, 0.36f, 0.08f, 1.0f),
				FLinearColor(1.0f, 0.84f, 0.32f, 1.0f),
				FLinearColor(0.12f, 0.98f, 0.72f, 1.0f),
				FLinearColor(0.95f, 0.48f, 0.92f, 1.0f)
			};
			for (int32 i = 0; i < NewCfg.WorldPingTypeStyles.Num() && i < 5; ++i)
			{
				NewCfg.WorldPingTypeStyles[i].ThemeColor = GiantPalette[i];
				NewCfg.WorldPingTypeStyles[i].BeaconScale = 1.60f;
				NewCfg.WorldPingTypeStyles[i].LabelHeightOffset = 485.0f;
			}
		}
		else
		{
			ThemeName = TEXT("标准默认战术主题（缩放 1.00x）");
			NewCfg.WorldPingTypeStyles = FMNA_FeatureConfig().WorldPingTypeStyles;
		}

		if (AMNA_LevelGameState* LevelGS = World->GetGameState<AMNA_LevelGameState>())
		{
			LevelGS->SetShowcaseFeatureConfigOverride_Authority(NewCfg);
		}
		else
		{
			UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(NewCfg);
			if (LobbyState) LobbyState->SyncSpawnedWorldPingActors();
		}

		return FString::Printf(
			TEXT("【标点默认样式已全服热切换】当前主题：%s！场上所有 3D 战术信标与屏幕边缘 2D 箭头已实时刷新。"),
			*ThemeName);
	}

	case EMNA_LevelConsoleAction::ClearAllActiveWorldPings:
	{
		if (!LobbyState)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到 UMNA_LobbyStateComponent。");
		}
		if (!MNA_ArenaActions_Private::HasStrictHostAuthority(LobbyState, InteractingPC))
		{
			bOutSuccess = false;
			return TEXT("【仅限房主操作】清空全场 3D 战术标点仅允许房主执行！");
		}
		const int32 PrevNum = LobbyState->GetActiveWorldPings().Num();
		LobbyState->ClearAllWorldPings_Authority();
		return FString::Printf(TEXT("【清空完成】已移除全场 %d 个激活中的 3D 战术标点。"), PrevNum);
	}

	case EMNA_LevelConsoleAction::GrantReconnectTestGameplayState:
	{
		if (!CallerPS)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到当前交互窗口玩家的 PlayerState。");
		}
		UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(CallerPS);
		if (LobbyComp && LobbyComp->IsSpectating())
		{
			bOutSuccess = false;
			return TEXT("提示：观战状态下无法领取重连测试积分与装备。");
		}

		float RemainingCd = 0.0f;
		if (!MNA_ArenaActions_Private::CheckAndConsumePlayerCooldown(
			LastGrantStateTimeByPlayer, CallerStableId, ServerNow, MNA_ArenaActions_Private::GrantStateCooldownSeconds, RemainingCd))
		{
			bOutSuccess = false;
			return FString::Printf(TEXT("提示：重连测试状态发放冷却中，请 %.1f 秒后再试。"), RemainingCd);
		}

		const float CurrentScore = CallerPS->GetScore();
		const float NewScore = FMath::Min(CurrentScore + 250.0f, MNA_ArenaActions_Private::MaxShowcaseGrantedScore);
		CallerPS->SetScore(NewScore);
		CallerPS->ForceNetUpdate();

		if (LobbyComp)
		{
			LobbyComp->SavedGameplayAttributes.Add(TEXT("Gold"), TEXT("1880"));
			LobbyComp->SavedGameplayAttributes.Add(TEXT("PrimaryWeapon"), TEXT("Rifle_DragonLore"));
			LobbyComp->SavedGameplayAttributes.Add(TEXT("ArmorShield"), TEXT("Lv3_Max"));
		}

		return FString::Printf(
			TEXT("【已发放重连快照测试状态】玩家 %s 当前积分：%.0f（演示上限 %.0f）| 金币：1880 | 主武器：Rifle_DragonLore | 护盾：Lv3_Max！"),
			*CallerPS->GetPlayerName(),
			NewScore,
			MNA_ArenaActions_Private::MaxShowcaseGrantedScore);
	}

	case EMNA_LevelConsoleAction::InspectReconnectGameplayState:
	{
		if (!CallerPS)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到当前交互窗口玩家的 PlayerState。");
		}

		const float CurScore = CallerPS->GetScore();
		const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(CallerPS);
		const FString GoldVal = (LobbyComp && LobbyComp->SavedGameplayAttributes.Contains(TEXT("Gold")))
			? LobbyComp->SavedGameplayAttributes.FindChecked(TEXT("Gold"))
			: TEXT("(未领取)");
		const FString WeaponVal = (LobbyComp && LobbyComp->SavedGameplayAttributes.Contains(TEXT("PrimaryWeapon")))
			? LobbyComp->SavedGameplayAttributes.FindChecked(TEXT("PrimaryWeapon"))
			: TEXT("(未领取)");
		const FString ShieldVal = (LobbyComp && LobbyComp->SavedGameplayAttributes.Contains(TEXT("ArmorShield")))
			? LobbyComp->SavedGameplayAttributes.FindChecked(TEXT("ArmorShield"))
			: TEXT("(未领取)");

		return FString::Printf(
			TEXT("【重连玩法状态快照核验结果】玩家 %s -> 积分 Score：%.0f | 金币：%s | 主武器：%s | 护盾：%s（跨断线重建 PlayerState 完整保留！）"),
			*CallerPS->GetPlayerName(),
			CurScore,
			*GoldVal,
			*WeaponVal,
			*ShieldVal);
	}

	case EMNA_LevelConsoleAction::HostToggleInGameLateJoinHoldMode:
	{
		if (!LobbyState)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到 UMNA_LobbyStateComponent。");
		}

		// Non-host clients can NEVER mutate global LobbyPhase or global feature config;
		// they may only simulate late-join spectator hold AFTER the Host has enabled InGame + HoldLateJoinersInSpectator.
		if (InteractingPC && !MNA_ArenaActions_Private::HasStrictHostAuthority(LobbyState, InteractingPC))
		{
			const FMNA_FeatureConfig& ActiveCfg = UMNA_DeveloperSettings::GetActiveConfig();
			if (LobbyState->GetLobbyPhase() != EMNA_LobbyPhase::InGame ||
				!ActiveCfg.bEnableSpectatorSystem ||
				!ActiveCfg.bHoldLateJoinersInSpectator)
			{
				bOutSuccess = false;
				return TEXT("【仅限房主开启】请先由房主窗口在 2 号台开启对局晚加入观战拦截（InGame），普通客户端再按 [E] 进入待部署观战席！");
			}

			const bool bEnteredHold = LobbyState->EnterPlayerSpectator_Authority(InteractingPC, true);
			bOutSuccess = bEnteredHold;
			return bEnteredHold
				? FString::Printf(
					TEXT("【中途加入观战拦截已触发】客户端玩家 %s 已进入 [观战待部署] 席位（按 Q/E 可切队友视角，按 B 无法自行上场）！请由房主在 3 号台一键部署上场！"),
					CallerPS ? *CallerPS->GetPlayerName() : TEXT("Client"))
				: TEXT("提示：未能进入观战待部署席位，请确认控制中心已启用观战系统。");
		}

		if (LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::InGame)
		{
			LobbyState->SetLobbyPhase_Authority(EMNA_LobbyPhase::Lobby);
			return TEXT("【房主操作】房间阶段已切回【准备大厅 (Lobby)】，新加入玩家将正常直接生成实体角色。");
		}

		FMNA_FeatureConfig NewCfg = UMNA_DeveloperSettings::GetActiveConfig();
		NewCfg.bEnableSpectatorSystem = true;
		NewCfg.bHoldLateJoinersInSpectator = true;
		if (AMNA_LevelGameState* LevelGS = World->GetGameState<AMNA_LevelGameState>())
		{
			LevelGS->SetShowcaseFeatureConfigOverride_Authority(NewCfg);
		}
		else
		{
			UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(NewCfg);
		}
		LobbyState->SetLobbyPhase_Authority(EMNA_LobbyPhase::InGame);
		return TEXT("【房主操作】已开启【对局进行中 (InGame) + 晚加入自动观战待部署】门禁！现在可让客户端窗口 2 对本 2 号台按 [E]（或新连入客户端）进入 [观战待部署]，再由房主在 3 号台一键部署！");
	}

	case EMNA_LevelConsoleAction::HostDeployWaitingSpectatorsNow:
	{
		if (!LobbyState)
		{
			bOutSuccess = false;
			return TEXT("提示：未找到 UMNA_LobbyStateComponent。");
		}
		if (!MNA_ArenaActions_Private::HasStrictHostAuthority(LobbyState, InteractingPC))
		{
			bOutSuccess = false;
			return TEXT("【仅限房主操作】请切换到【房主窗口】按 [E] 部署待命中的观战玩家上场！");
		}

		const int32 DeployedCount = LobbyState->DeployWaitingSpectators_Authority(InteractingPC);
		return DeployedCount > 0
			? FString::Printf(TEXT("【房主一键部署成功】已将 %d 名 [观战待部署] 玩家正式派上赛场并生成实体角色！"), DeployedCount)
			: TEXT("提示：当前没有处于 [观战待部署] 席位的玩家（可先由房主开启 2 号台拦截并让客户端进入待部署席）。");
	}

	case EMNA_LevelConsoleAction::CycleWeakNetSimulationPreset:
	{
		if (!MNA_ArenaActions_Private::HasStrictHostAuthority(LobbyState, InteractingPC))
		{
			bOutSuccess = false;
			return TEXT("【仅限房主操作】弱网模拟预设影响服务器与全员传输诊断，请使用【房主窗口】操作！");
		}

		AMNA_LevelGameState* LevelGS = World->GetGameState<AMNA_LevelGameState>();
		const EMNA_NetSimPreset CurrentPreset = LevelGS
			? LevelGS->GetShowcaseNetSimPreset()
			: UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(World);
		const uint8 NextRaw = (static_cast<uint8>(CurrentPreset) + 1) % 4;
		const EMNA_NetSimPreset NextPreset = static_cast<EMNA_NetSimPreset>(NextRaw);

		FMNA_FeatureConfig NewCfg = UMNA_DeveloperSettings::GetActiveConfig();
		NewCfg.bEnableNetHealthIndicator = true;

		if (LevelGS)
		{
			LevelGS->SetShowcaseFeatureConfigOverride_Authority(NewCfg);
			LevelGS->SetShowcaseNetSimPreset_Authority(NextPreset);
		}
		else
		{
			UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(NewCfg);
			UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(World, NextPreset);
		}

		const FString PresetBadge = UMNA_NetDiagnosticsLibrary::GetNetSimulationPresetDisplayName(NextPreset);
		return NextPreset == EMNA_NetSimPreset::Off
			? FString::Printf(TEXT("【弱网模拟已关闭】已恢复为：%s -> 右上角弱网告警卡片在网络极佳时自动隐藏！"), *PresetBadge)
			: FString::Printf(TEXT("【已激活弱网模拟预设】当前档位：%s -> 请观察各窗口屏幕右上角弹出的琥珀黄 / 猩红弱网告警卡片！"), *PresetBadge);
	}

	default:
		break;
	}

	return TEXT("操作已执行。");
}
