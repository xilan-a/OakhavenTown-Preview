// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_LevelControlCenterWidget.h"
#include "Actors/MNA_LevelArenaBuilder.h"
#include "Actors/MNA_LevelTestActors.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Framework/MNA_LevelPlayerController.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void UMNA_LevelControlCenterWidget::BuildTab0_Identity(TSharedRef<SVerticalBox> Container)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnablePersistentIdentity (持久身份系统总开关)"),
			TEXT("跨会话 32 位十六进制 GUID 握手及连接 URL 附带 ?StableId= 参数的总开关。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnablePersistentIdentity; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnablePersistentIdentity = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnablePIEInstanceIdentityIsolation (多窗口身份自动隔离)"),
			TEXT("为同机多开 PIE 客户端窗口自动派生互不冲突的 StablePlayerId 与 _PIE_N 昵称后缀（可在第 1 站面对面验证）。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnablePIEInstanceIdentityIsolation; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnablePIEInstanceIdentityIsolation = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableReconnectTokenVerification (PreLogin 防伪签名令牌校验)"),
			TEXT("在 PreLogin 与断线重连阶段校验 ?MNAToken= 防伪签名，防止客户端冒充他人身份夺取角色。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableReconnectTokenVerification; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableReconnectTokenVerification = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableNicknameSanitization (昵称控制字符与 URL 分隔符净化)"),
			TEXT("剔除控制字符、换行符及 URL 分隔符（? & = #），并裁剪超长昵称。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableNicknameSanitization; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableNicknameSanitization = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("MaxNicknameLength (最大昵称字符数)"),
			TEXT("净化后玩家昵称允许保留的最大字符长度（范围 3..64）。"),
			3, 64,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.MaxNicknameLength : 24; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.MaxNicknameLength = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeTextEditRow(
			TEXT("DefaultNicknamePrefix (默认生成昵称前缀)"),
			TEXT("自动生成本地玩家默认昵称时使用的前缀（例如：Player_）。"),
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.DefaultNicknamePrefix : FString(); },
			[WeakThis](const FString& Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.DefaultNicknamePrefix = Val; WeakThis->ApplyWorkingConfigLive(); })
	];
}

void UMNA_LevelControlCenterWidget::BuildTab1_SessionAndLobby(TSharedRef<SVerticalBox> Container)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("DefaultLobbyMaxPlayers (默认最大玩家数)"),
			TEXT("创建会话或大厅时默认允许的最大玩家席位数（范围 1..64）。"),
			1, 64,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.DefaultLobbyMaxPlayers : 4; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.DefaultLobbyMaxPlayers = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableMatchRosterLock (开局参赛白名单锁定)"),
			TEXT("开启后在开局时锁定参赛名单，对局期间仅允许已登记玩家重连回房。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableMatchRosterLock; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableMatchRosterLock = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableSessionBanEnforcement (会话级踢出/封禁黑名单拦截)"),
			TEXT("在 PreLogin 阶段拦截已被踢出或封禁的 StablePlayerId。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableSessionBanEnforcement; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableSessionBanEnforcement = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableLobbyReadyCheckGate (开局前强制全员 Ready 门禁)"),
			TEXT("要求大厅内所有已连接真实玩家均处于 Ready 状态后才允许启动倒计时（可在第 2 站测试门禁拦截）。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableLobbyReadyCheckGate; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableLobbyReadyCheckGate = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bHostImplicitlyReady (房主隐式视为已准备)"),
			TEXT("将房主默认视为已准备状态，避免房主未手动点准备而阻塞开局门禁。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bHostImplicitlyReady; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bHostImplicitlyReady = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("LobbyReadyCountdownSeconds (准备倒计时基准秒数)"),
			TEXT("从大厅全员准备过渡到正式开局的基准倒计时秒数（0 表示立即跳转）。"),
			0, 30,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.LobbyReadyCountdownSeconds : 5; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.LobbyReadyCountdownSeconds = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("LobbyCountdownDurationScale (倒计时全局缩放倍率)"),
			TEXT("作用于准备倒计时秒数的全局倍率系数（范围 0.0..5.0）。"),
			0.0f, 5.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.LobbyCountdownDurationScale : 1.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.LobbyCountdownDurationScale = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bAutoStartCountdownWhenAllReady (全员准备后自动启动倒计时)"),
			TEXT("当 2 名及以上真实玩家全部处于 Ready 状态时，自动启动开局倒计时。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bAutoStartCountdownWhenAllReady; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bAutoStartCountdownWhenAllReady = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableAFKStatusToggle (允许切换暂离 AFK 状态)"),
			TEXT("允许玩家通过 /afk 指令、[K] 键或第 1 站控制台切换暂离状态，并实时同步头顶标记。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableAFKStatusToggle; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableAFKStatusToggle = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableSpectatorSystem (多人观战与队友视角切换总开关)"),
			TEXT("启用服务端权威观战模式（按 [B] 或 /spectate 进入/退出观战，观战中按 [Q]/[E] 或顶部横幅按钮切换在场队友视角）。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableSpectatorSystem; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableSpectatorSystem = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bHoldLateJoinersInSpectator (对局进行中中途加入先入观战席等待部署)"),
			TEXT("当房间处于 InGame 阶段时，未在开局白名单内的中途新加入玩家先进入观战席跟随队友视角，等待房主点击部署或输入 /deploy 后生成实体上场。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bHoldLateJoinersInSpectator; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bHoldLateJoinersInSpectator = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 8.f, 0.f, 4.f)
	[
		MakeSettingRowFrame(
			TEXT("👁 多人观战与中途加入部署快捷实测"),
			TEXT("点击右侧按钮可立即切换当前窗口的观战状态，或由房主将观战席等待中的中途加入玩家一键部署上场。"),
			SNew(SWrapBox)
			.UseAllottedSize(true)
			.InnerSlotPadding(FVector2D(8.0f, 6.0f))
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.ButtonColorAndOpacity(FLinearColor(0.12f, 0.42f, 0.68f, 1.0f))
				.ContentPadding(FMargin(12.f, 7.f))
				.OnClicked_Lambda([WeakThis]()
				{
					if (!WeakThis.IsValid()) return FReply::Handled();
					if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(WeakThis->GetOwningPlayer()))
					{
						if (UMNA_ChatControllerComponent* ChatCtrl = PC->GetChatControllerComponent())
						{
							ChatCtrl->ToggleSpectating();
						}
						PC->SetControlCenterUIOpen(false);
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("[ 👁 切换观战 (B) ]")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.ButtonColorAndOpacity(FLinearColor(0.10f, 0.56f, 0.36f, 1.0f))
				.ContentPadding(FMargin(12.f, 7.f))
				.IsEnabled_Lambda([WeakThis]() { return WeakThis.IsValid() && WeakThis->IsLocalViewerHost(); })
				.OnClicked_Lambda([WeakThis]()
				{
					if (!WeakThis.IsValid()) return FReply::Handled();
					if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(WeakThis->GetOwningPlayer()))
					{
						if (UMNA_ChatControllerComponent* ChatCtrl = PC->GetChatControllerComponent())
						{
							ChatCtrl->RequestHostDeployWaitingSpectators();
						}
						WeakThis->SetStatusBannerMessage(TEXT("🚀 已向服务器请求将观战席等待的中途加入玩家全部部署上场！"));
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("[ 🚀 房主部署观战席玩家 ]")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(FLinearColor::White)
				]
			])
	];
}

void UMNA_LevelControlCenterWidget::BuildTab2_ReconnectGrace(TSharedRef<SVerticalBox> Container)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableReconnectGracePeriod (断线宽限期角色保留总开关)"),
			TEXT("开启后在客户端窗口掉线时不销毁其角色 Pawn，而是在原地保留等待 [F6] 重连夺回（第 3 站核心功能）。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableReconnectGracePeriod; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableReconnectGracePeriod = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("ReconnectGracePeriodSeconds (断线角色保留基准秒数)"),
			TEXT("断线玩家原地保留 Pawn 等待重连的基准宽限时长（范围 0..300 秒）。"),
			0.0f, 300.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.ReconnectGracePeriodSeconds : 60.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.ReconnectGracePeriodSeconds = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("ReconnectGraceDurationScale (断线宽限期全局缩放倍率)"),
			TEXT("作用于 ReconnectGracePeriodSeconds 的全局时间缩放倍率（范围 0.1..5.0）。"),
			0.1f, 5.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.ReconnectGraceDurationScale : 1.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.ReconnectGraceDurationScale = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("MaxConcurrentDisconnectedPawns (最大同时保留断线角色上限)"),
			TEXT("单个房间最多同时保留的断线 Pawn 数量，超出时自动淘汰最早掉线的角色。"),
			1, 32,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.MaxConcurrentDisconnectedPawns : 8; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.MaxConcurrentDisconnectedPawns = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableReconnectGameplaySnapshot (断线重连保留并移交玩家业务状态快照)"),
			TEXT("掉线销毁旧 PlayerState 前自动捕获分数、SavedGameplayAttributes、自定义键值与 IMNA_PlayerIdentityInterface 业务快照，重连后无缝写回新 PlayerState。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableReconnectGameplaySnapshot; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableReconnectGameplaySnapshot = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bAutoSerializePlayerStateOnReconnect (自动二进制序列化恢复 SaveGame 属性)"),
			TEXT("通过 ArIsSaveGame 自动序列化旧 PlayerState 与组件上所有 UPROPERTY(SaveGame) 字段并在重连新实例上还原。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bAutoSerializePlayerStateOnReconnect; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bAutoSerializePlayerStateOnReconnect = Val; WeakThis->ApplyWorkingConfigLive(); })
	];
}

void UMNA_LevelControlCenterWidget::BuildTab3_WorldPingAndVote(TSharedRef<SVerticalBox> Container)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableMandatoryBlockingVote (启用强制锁屏暂停投票)"),
			TEXT("允许通过第 4 站控制台或 /mvote、/mreadycheck 发起全屏强制投票：全员必投、发起人不自动赞成、无倒计时限制。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableMandatoryBlockingVote; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableMandatoryBlockingVote = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bPauseWorldDuringMandatoryVote (强制投票期间暂停世界时间)"),
			TEXT("开启后在强制投票激活期间权威暂停服务端与全客户端世界时间（第 4 站巨型时间旋转仪立即定格）。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bPauseWorldDuringMandatoryVote; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bPauseWorldDuringMandatoryVote = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableCollectiveVoteSystem (多人集体投票与就绪确认总开关)"),
			TEXT("集体投票系统的总开关，涵盖强制暂停投票、常规限时投票与投票踢人。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableCollectiveVoteSystem; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableCollectiveVoteSystem = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableVoteKick (允许发起投票踢人 /votekick)"),
			TEXT("允许玩家通过多数票表决机制发起踢出/封禁指定玩家的投票。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableVoteKick; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableVoteKick = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("DefaultVoteDurationSeconds (常规限时投票默认持续秒数)"),
			TEXT("常规限时投票（不暂停时间）的默认有效窗口时长（范围 5..180 秒；强制暂停投票无时限）。"),
			5, 180,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.DefaultVoteDurationSeconds : 20; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.DefaultVoteDurationSeconds = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("VoteDurationScale (常规投票持续时长缩放倍率)"),
			TEXT("作用于 DefaultVoteDurationSeconds 的全局时长倍率（范围 0.1..5.0）。"),
			0.1f, 5.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.VoteDurationScale : 1.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.VoteDurationScale = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableWorldPingSystem (3D 战术世界标点总开关)"),
			TEXT("在世界场景中按 [1]~[5] 切换 5 种差异化造型标点并按 [G] 放置向全员广播的总开关。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableWorldPingSystem; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableWorldPingSystem = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("DefaultWorldPingDurationSeconds (3D 标点默认持续秒数)"),
			TEXT("放置后的 3D 战术世界标点默认存在时长（范围 1..60 秒）。"),
			1.0f, 60.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.DefaultWorldPingDurationSeconds : 8.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.DefaultWorldPingDurationSeconds = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("WorldPingDurationScale (3D 标点持续时长缩放倍率)"),
			TEXT("作用于 DefaultWorldPingDurationSeconds 的全局时长倍率（范围 0.1..5.0）。"),
			0.1f, 5.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.WorldPingDurationScale : 1.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.WorldPingDurationScale = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("WorldPingMaxTraceDistance (3D 标点射线最大检测距离 cm)"),
			TEXT("从摄像机视角发射 3D 标点射线检测的最大距离，单位厘米（范围 500..30000）。"),
			500.0f, 30000.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.WorldPingMaxTraceDistance : 10000.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.WorldPingMaxTraceDistance = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("MaxActiveWorldPings (场景最大同时激活 3D 标点数)"),
			TEXT("当前会话中同时存在的最大 3D 世界标点上限（范围 1..32）。"),
			1, 32,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.MaxActiveWorldPings : 12; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.MaxActiveWorldPings = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bAutoSpawnWorldPingActors (核心层自动生成 3D 差异化战术标点实体)"),
			TEXT("由 MultiNetArch 核心层按 WorldPingTypeStyles 默认样式自动生成 5 类差异化 3D 光柱信标 AMNA_WorldPingActor（删除演示关卡仍完整生效）。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bAutoSpawnWorldPingActors; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bAutoSpawnWorldPingActors = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableWorldPingOffScreenIndicator (启用屏幕外 2D 边缘方向箭头与距离指示器)"),
			TEXT("当队友或自己的 3D 标点位于视野外或背后时，在屏幕边缘显示配色方向箭头、标点类型与实时米数。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableWorldPingOffScreenIndicator; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableWorldPingOffScreenIndicator = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("WorldPingEdgeMarginPx (屏幕外标点边缘吸附内边距 px)"),
			TEXT("2D 屏幕外方向指示器距离视口四边的安全像素内边距（范围 16..160 px）。"),
			16.0f, 160.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.WorldPingEdgeMarginPx : 48.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.WorldPingEdgeMarginPx = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableWorldPingRadialWheel (启用按住 V 呼出 5 扇区战术标点轮盘)"),
			TEXT("按住 [V] 键在屏幕中央展开零蓝图 5 扇区战术轮盘，鼠标移向对应扇区松开即刻放置标点，停在中心死区松开自动取消。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableWorldPingRadialWheel; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableWorldPingRadialWheel = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("WorldPingRadialDeadzonePx (战术标点轮盘中心取消死区半径 px)"),
			TEXT("轮盘中心不触发标点的安全死区像素半径（范围 16..120 px）。"),
			16.0f, 120.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.WorldPingRadialDeadzonePx : 42.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.WorldPingRadialDeadzonePx = Val; })
	];
}

void UMNA_LevelControlCenterWidget::BuildTab4_ChatAndModeration(TSharedRef<SVerticalBox> Container)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableChatSystem (全局聊天广播与收发总开关)"),
			TEXT("环形缓冲区网络同步聊天、闲置自动淡出与多行自动滚到底部界面的总开关。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableChatSystem; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableChatSystem = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableCharsetWhitelist (语言字符集严格白名单：仅限中文/英文/数字/Emoji)"),
			TEXT("开启后放行汉字、英文、数字、常用标点与 Emoji，精准拦截俄文 (Привет)、韩文 (안녕)、日文假名 (こんにちは)、阿拉伯文及零宽字符。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableCharsetWhitelist; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableCharsetWhitelist = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bBlockChatUrls (严禁发送任何链接 URL / 域名 / IPv4)"),
			TEXT("开启后拦截 http/https、www.、裸域名 (baidu.com / discord.gg)、全角混淆链接 (test。com / xxx点com) 及 IPv4 地址。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bBlockChatUrls; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bBlockChatUrls = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableBuiltInSensitiveLexicon (启用商业级 Aho-Corasick 内置中英文敏感词库)"),
			TEXT("启用 230+ 内置中英脏话/变体词库 + 跳符号反绕过 (如 f.u.c.k、傻 逼、傻*逼) + 正常词白名单防误伤 (class / assassin)。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableBuiltInSensitiveLexicon; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableBuiltInSensitiveLexicon = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bRejectMessagesWithSensitiveWords (命中敏感词直接整条拒发)"),
			TEXT("开启时整条拦截并提示发送者；关闭时使用 ProfanityMaskString (***) 精准遮罩敏感词跨度后广播。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bRejectMessagesWithSensitiveWords; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bRejectMessagesWithSensitiveWords = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bApplyModerationToNicknames (对玩家昵称同步执行字符集/URL/敏感词净化)"),
			TEXT("在玩家登录与修改昵称时自动应用敏感词打码、禁止链接与字符集白名单校验。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bApplyModerationToNicknames; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bApplyModerationToNicknames = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableSpamDuplicateDetection (启用重复复读与高频洪泛反刷屏检测)"),
			TEXT("检测滑窗内完全相同或高度重复复读消息与高频洪泛刷屏。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableSpamDuplicateDetection; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableSpamDuplicateDetection = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableSpamAutoMute (违规刷屏累计自动阶梯禁言)"),
			TEXT("连续触发刷屏拦截达到阈值后自动执行阶梯式翻倍禁言 (SpamAutoMuteBaseSeconds × 2^N)。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableSpamAutoMute; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableSpamAutoMute = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("SpamStrikesBeforeAutoMute (触发自动禁言所需违规次数)"),
			TEXT("累计刷屏违规多少次后自动禁言该玩家（范围 1..10）。"),
			1, 10,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.SpamStrikesBeforeAutoMute : 3; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.SpamStrikesBeforeAutoMute = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("SpamAutoMuteBaseSeconds (自动禁言基础时长秒数)"),
			TEXT("首次触发刷屏自动禁言的持续秒数，后续累犯按 2 倍阶梯递增（范围 5..600 秒）。"),
			5.0f, 600.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.SpamAutoMuteBaseSeconds : 30.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.SpamAutoMuteBaseSeconds = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("MaxChatMessageLines (单条消息最大允许换行数)"),
			TEXT("限制单条消息最多包含的行数，防止超长竖排回车刷屏（范围 1..20）。"),
			1, 20,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.MaxChatMessageLines : 4; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.MaxChatMessageLines = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("MaxRepeatedCharRun (单字符连续重复折叠上限)"),
			TEXT("超过该长度的连续相同字符（如哈哈哈哈哈哈哈哈哈）将被自动折叠裁剪（0 表示不限制）。"),
			0, 64,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.MaxRepeatedCharRun : 6; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.MaxRepeatedCharRun = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableProfanityFilter (敏感词过滤总开关)"),
			TEXT("商业级敏感词库与自定义敏感词遮罩/拦截总开关。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableProfanityFilter; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableProfanityFilter = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeTextEditRow(
			TEXT("ProfanityMaskString (敏感词替换掩码)"),
			TEXT("检测到敏感词时用于替换遮罩的字符串（例如：***）。"),
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.ProfanityMaskString : FString(); },
			[WeakThis](const FString& Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.ProfanityMaskString = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeTextEditRow(
			TEXT("BlockedProfanityWords (额外自定义敏感词，英文逗号分隔)"),
			TEXT("以英文逗号分隔的附加禁用词列表（例如：badword,toxicspam）。"),
			[WeakThis]() { return WeakThis.IsValid() ? FString::Join(WeakThis->WorkingConfig.BlockedProfanityWords, TEXT(",")) : FString(); },
			[WeakThis](const FString& Val)
			{
				if (!WeakThis.IsValid()) return;
				TArray<FString> Parsed;
				Val.ParseIntoArray(Parsed, TEXT(","), true);
				WeakThis->WorkingConfig.BlockedProfanityWords.Reset();
				for (FString& Item : Parsed)
				{
					Item.TrimStartAndEndInline();
					if (!Item.IsEmpty()) WeakThis->WorkingConfig.BlockedProfanityWords.Add(Item);
				}
				WeakThis->ApplyWorkingConfigLive();
			})
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeTextEditRow(
			TEXT("AllowlistedWords (防误伤白名单短语，英文逗号分隔)"),
			TEXT("允许正常通过的易误伤词汇（如 class,assassin,pass,grass）。"),
			[WeakThis]() { return WeakThis.IsValid() ? FString::Join(WeakThis->WorkingConfig.AllowlistedWords, TEXT(",")) : FString(); },
			[WeakThis](const FString& Val)
			{
				if (!WeakThis.IsValid()) return;
				TArray<FString> Parsed;
				Val.ParseIntoArray(Parsed, TEXT(","), true);
				WeakThis->WorkingConfig.AllowlistedWords.Reset();
				for (FString& Item : Parsed)
				{
					Item.TrimStartAndEndInline();
					if (!Item.IsEmpty()) WeakThis->WorkingConfig.AllowlistedWords.Add(Item);
				}
				WeakThis->ApplyWorkingConfigLive();
			})
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableSlashCommands (启用斜杠指令解析)"),
			TEXT("启用 /help、/clear、/w、/roll、/ping、/afk、/mvote、/mreadycheck、/readycheck、/vote、/votekick、/yes、/no、/kick、/host。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableSlashCommands; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableSlashCommands = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableWhisperCommand (启用私聊密语指令 /w)"),
			TEXT("允许通过 /w <目标玩家昵称> <消息内容> 发送仅双方可见的点对点私聊密语。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableWhisperCommand; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableWhisperCommand = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableRollCommand (启用随机掷骰指令 /roll)"),
			TEXT("允许通过 /roll [最大值] 由服务端权威生成并向所有窗口广播随机掷骰结果。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableRollCommand; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableRollCommand = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("MaxChatHistoryCapacity (环形聊天缓冲区容量)"),
			TEXT("FFastArraySerializer 环形聊天消息队列的固定最大容量（范围 10..300 条）。"),
			10, 300,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.MaxChatHistoryCapacity : 64; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.MaxChatHistoryCapacity = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("MaxChatMessageLength (单条消息最大字符长度)"),
			TEXT("单条聊天消息允许的最大 UTF-16 字符数（范围 16..512）。"),
			16, 512,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.MaxChatMessageLength : 256; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.MaxChatMessageLength = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableChatRateLimiting (启用服务端令牌桶发言限流)"),
			TEXT("开启服务端令牌桶限流器，防止高频连续恶意刷屏。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableChatRateLimiting; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableChatRateLimiting = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("ChatRateLimitBurstCapacity (令牌桶突发容量上限)"),
			TEXT("触发发言限流前允许连续突发发送的消息条数上限（范围 1..30）。"),
			1, 30,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.ChatRateLimitBurstCapacity : 5; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.ChatRateLimitBurstCapacity = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("ChatRateLimitRefillRatePerSecond (令牌桶每秒恢复速率)"),
			TEXT("玩家发言限流令牌桶每秒补充恢复的令牌数量（范围 0.1..20.0）。"),
			0.1f, 20.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.ChatRateLimitRefillRatePerSecond : 1.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.ChatRateLimitRefillRatePerSecond = Val; })
	];
}

void UMNA_LevelControlCenterWidget::BuildTab5_PersistenceAndUI(TSharedRef<SVerticalBox> Container)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableClientProfilePersistence (客户端本地屏蔽名单存档持久化)"),
			TEXT("通过 UMNA_ClientProfileSaveGame 持久化保存与读取客户端本地屏蔽列表。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableClientProfilePersistence; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableClientProfilePersistence = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableSessionSavePersistence (服务端会话快照与黑名单存档导出导入)"),
			TEXT("启用服务端权威会话名册与黑名单快照的 UMNA_SaveGame 导出与恢复功能（可在第 5 站测试）。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableSessionSavePersistence; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableSessionSavePersistence = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableLobbyHUD (启用准备大厅 HUD 面板)"),
			TEXT("启用按 [L] 键打开的 UMNA_LobbyHUDWidget 玩家列表与就绪操作界面。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableLobbyHUD; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableLobbyHUD = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableScoreboardUI (启用按住 Tab 键多人实时计分板)"),
			TEXT("启用按住 [Tab] 呼出的 UMNA_ScoreboardWidget，展示 [房主/Server]、[客户端/Client]、延迟与断线保留行。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableScoreboardUI; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableScoreboardUI = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("ScoreboardPingRefreshIntervalSeconds (计分板延迟刷新间隔秒)"),
			TEXT("计分板按住显示期间实时延迟刷新的时间间隔（范围 0.1..5.0 秒）。"),
			0.1f, 5.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.ScoreboardPingRefreshIntervalSeconds : 1.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.ScoreboardPingRefreshIntervalSeconds = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("ScoreboardGoodPingThresholdMs (计分板'极佳'延迟阈值 ms)"),
			TEXT("低于此数值（毫秒）时计分板判定为绿色极佳延迟（范围 10..200 ms）。"),
			10, 200,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.ScoreboardGoodPingThresholdMs : 60; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.ScoreboardGoodPingThresholdMs = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("ScoreboardFairPingThresholdMs (计分板'良好'延迟阈值 ms)"),
			TEXT("低于此数值判定为黄色良好延迟，高于此数值判定为红色高延迟（范围 30..500 ms）。"),
			30, 500,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.ScoreboardFairPingThresholdMs : 120; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.ScoreboardFairPingThresholdMs = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("ChatWidgetFadeDelayScale (聊天面板与历史文字闲置自动淡出倍率)"),
			TEXT("作用于聊天框边框与历史消息文字闲置自动淡出等待时间（默认约 7 秒 × 倍率；收到新消息或按 Enter 立即恢复 100% 不透明）。"),
			0.1f, 5.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.ChatWidgetFadeDelayScale : 1.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.ChatWidgetFadeDelayScale = Val; })
	];

	auto MakeNetSimBtn = [WeakThis](const FString& BtnText, const FLinearColor& BtnColor, EMNA_NetSimPreset Preset) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ButtonColorAndOpacity(BtnColor)
			.ContentPadding(FMargin(10.f, 7.f))
			.IsEnabled_Lambda([WeakThis]() { return WeakThis.IsValid() && WeakThis->IsLocalViewerHost(); })
			.OnClicked_Lambda([WeakThis, Preset]()
			{
				if (!WeakThis.IsValid()) return FReply::Handled();
				if (!WeakThis->IsLocalViewerHost())
				{
					WeakThis->SetStatusBannerMessage(TEXT("🔒 权限不足：仅房主可切换全局弱网模拟档位！"));
					return FReply::Handled();
				}

				if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(WeakThis->GetOwningPlayer()))
				{
					// Unified authority path via AMNA_LevelGameState::SetShowcaseNetSimPreset_Authority (single-end server injection)
					PC->RequestSetShowcaseNetSimPreset(Preset);
					WeakThis->SetStatusBannerMessage(PC->GetLastActionFeedback());
				}
				else
				{
					UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(WeakThis.Get(), Preset);
					WeakThis->SetStatusBannerMessage(FString::Printf(
						TEXT("📡 已切换弱网模拟档位：%s（关闭控制中心后可在屏幕右上角观察弱网健康度告警胶囊）"),
						*UMNA_NetDiagnosticsLibrary::GetNetSimulationPresetDisplayName(Preset)));
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Text(FText::FromString(BtnText))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
				.ColorAndOpacity(FLinearColor::White)
			];
	};

	Container->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 6.f)
	[
		MakeSettingRowFrame(
			TEXT("📡 一键弱网模拟预设（房主单端权威注入 UNetDriver PktLag / PktLoss）"),
			TEXT("仅房主可一键注入服务端单端延迟、抖动与丢包（避免双端叠乘翻倍），关闭面板后可在右上角观察弱网告警并测试客户端预测冲刺。"),
			SNew(SWrapBox)
			.UseAllottedSize(true)
			.InnerSlotPadding(FVector2D(6.0f, 6.0f))
			+ SWrapBox::Slot()
			[
				MakeNetSimBtn(TEXT("正常 0ms"), FLinearColor(0.12f, 0.50f, 0.30f, 1.0f), EMNA_NetSimPreset::Off)
			]
			+ SWrapBox::Slot()
			[
				MakeNetSimBtn(TEXT("轻度波动 80ms+1%"), FLinearColor(0.58f, 0.44f, 0.10f, 1.0f), EMNA_NetSimPreset::MildJitter)
			]
			+ SWrapBox::Slot()
			[
				MakeNetSimBtn(TEXT("高延迟 180ms+3%"), FLinearColor(0.72f, 0.32f, 0.10f, 1.0f), EMNA_NetSimPreset::HighLatency)
			]
			+ SWrapBox::Slot()
			[
				MakeNetSimBtn(TEXT("恶劣弱网 300ms+12%"), FLinearColor(0.72f, 0.14f, 0.16f, 1.0f), EMNA_NetSimPreset::SeverePacketLoss)
			])
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableNetHealthIndicator (启用右上角自适应弱网健康度告警胶囊)"),
			TEXT("实时采样 UNetConnection 延迟、抖动与双向丢包率；网络良好时自动隐藏零打扰，超标时弹出琥珀黄/深红告警。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableNetHealthIndicator; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableNetHealthIndicator = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bAlwaysShowNetHealthIndicator (网络良好时仍常驻显示右上角网络指标)"),
			TEXT("开启后即使延迟/抖动/丢包完全健康，也在右上角常驻显示绿色实时网络诊断胶囊。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bAlwaysShowNetHealthIndicator; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bAlwaysShowNetHealthIndicator = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("NetWarningPingMs (弱网黄色预警延迟阈值 ms)"),
			TEXT("RTT 延迟达到该毫秒数时触发右上角黄色预警（范围 40..500 ms）。"),
			40, 500,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.NetWarningPingMs : 120; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.NetWarningPingMs = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeIntSliderRow(
			TEXT("NetCriticalPingMs (弱网红色严重高延迟阈值 ms)"),
			TEXT("RTT 延迟达到该毫秒数时触发右上角深红色严重弱网告警（范围 80..1000 ms）。"),
			80, 1000,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.NetCriticalPingMs : 250; },
			[WeakThis](int32 Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.NetCriticalPingMs = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("NetWarningJitterMs (弱网黄色抖动预警阈值 ms)"),
			TEXT("延迟方差抖动达到该毫秒数时触发弱网波动提示（范围 5..200 ms）。"),
			5.0f, 200.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.NetWarningJitterMs : 35.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.NetWarningJitterMs = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("NetWarningPacketLossPercent (弱网黄色丢包率预警阈值 %)"),
			TEXT("入站或出站丢包率达到该百分比时触发黄色丢包预警（范围 0.5..50.0 %）。"),
			0.5f, 50.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.NetWarningPacketLossPercent : 2.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.NetWarningPacketLossPercent = Val; })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("NetCriticalPacketLossPercent (弱网红色严重丢包率阈值 %)"),
			TEXT("入站或出站丢包率达到该百分比时触发红色严重丢包告警（范围 1.0..80.0 %）。"),
			1.0f, 80.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.NetCriticalPacketLossPercent : 8.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.NetCriticalPacketLossPercent = Val; })
	];
}

void UMNA_LevelControlCenterWidget::BuildTab6_HostAuthority(TSharedRef<SVerticalBox> Container)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);

	Container->AddSlot().AutoHeight().Padding(0.f, 4.f, 0.f, 10.f)
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.14f, 0.10f, 0.03f, 0.94f))
		.Padding(FMargin(16.0f, 12.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("👑 房主最高权限管控中心：支持在线成员角色授权（协管员）、单项权限开关（发言/私聊/标点/发起投票）、踢出房间、永久/限时拉黑封禁（PreLogin 级拦截 + 解封）以及实时修改房间名称/最大人数/锁房/慢速发言。")))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
				.ColorAndOpacity(FLinearColor(1.0f, 0.92f, 0.55f, 1.0f))
				.AutoWrapText(true)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Left)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(FLinearColor(0.76f, 0.52f, 0.08f, 1.0f))
				.ContentPadding(FMargin(16.0f, 10.0f))
				.OnClicked_Lambda([WeakThis]()
				{
					if (!WeakThis.IsValid()) return FReply::Handled();
					WeakThis->CommitWorkingConfigIfDirty();
					if (AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(WeakThis->GetOwningPlayer()))
					{
						PC->OpenHostAdminFromControlCenter();
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("[ 👑 打开房主最高权限管控面板 (快捷键 H) ]")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
		]
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bEnableHostAuthority (启用房主最高权限管控体系总开关)"),
			TEXT("开启房主对房间基础设置、成员细粒度权限、强制踢出与黑名单封禁的最高权威控制。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bEnableHostAuthority; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bEnableHostAuthority = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bRestrictSettingsChangesToHost (仅允许房主修改全局设置与房间基础配置)"),
			TEXT("开启后普通客户端窗口处于只读保护模式，任何非房主客户端伪造修改配置 RPC 均在服务端被权威拦截。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bRestrictSettingsChangesToHost; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bRestrictSettingsChangesToHost = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bAllowModeratorRole (允许房主任命协管员 Moderator)"),
			TEXT("允许房主授予指定受信任成员协管员身份，协助执行日常禁言与踢人管理（不可操作房主本人）。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bAllowModeratorRole; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bAllowModeratorRole = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeBooleanToggleRow(
			TEXT("bPersistHostBans (持久化保存房主拉黑封禁黑名单)"),
			TEXT("将房主拉黑封禁的 StablePlayerId / NetId / IP 摘要持久化写入存档，重启会话后依然生效直至手动解除拉黑。"),
			[WeakThis]() { return WeakThis.IsValid() && WeakThis->WorkingConfig.bPersistHostBans; },
			[WeakThis](bool Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.bPersistHostBans = Val; WeakThis->ApplyWorkingConfigLive(); })
	];

	Container->AddSlot().AutoHeight().Padding(0.f, 5.f)
	[
		MakeFloatSliderRow(
			TEXT("DefaultHostMuteSeconds (房主一键限时禁言默认秒数)"),
			TEXT("房主在管控面板点击限时禁言时默认应用的禁言时长（范围 10..3600 秒）。"),
			10.0f, 3600.0f,
			[WeakThis]() { return WeakThis.IsValid() ? WeakThis->WorkingConfig.DefaultHostMuteSeconds : 120.0f; },
			[WeakThis](float Val) { if (!WeakThis.IsValid()) return; WeakThis->WorkingConfig.DefaultHostMuteSeconds = Val; })
	];
}

void UMNA_LevelControlCenterWidget::BuildTab7_PlaytestGuideAndTeleport(TSharedRef<SVerticalBox> Container)
{
	const TWeakObjectPtr<UMNA_LevelControlCenterWidget> WeakThis(this);
	AMNA_LevelPlayerController* RawPC = Cast<AMNA_LevelPlayerController>(GetOwningPlayer());
	const TWeakObjectPtr<AMNA_LevelPlayerController> WeakPC(RawPC);
	AMNA_LevelArenaBuilder* Builder = RawPC ? RawPC->GetCachedArenaBuilder() : AMNA_LevelArenaBuilder::Get(this);

	// Section 1: Rear Expansion Wing (-X) + Forward Corridor (+X) Instant Teleport Buttons (Single Source of Truth)
	Container->AddSlot().AutoHeight().Padding(0.f, 4.f, 0.f, 10.f)
	[
		SNew(STextBlock)
		.Text(FText::FromString(TEXT("一、全走廊 10 大站点一键传送（含第 0 站背后 -X【后 1~后 4 新增功能专区】，点击立即传送）")))
		.Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
		.ColorAndOpacity(FLinearColor(0.35f, 0.88f, 1.0f, 1.0f))
		.AutoWrapText(true)
	];

	const TArray<FMNA_ShowcaseZoneDescriptor>& Zones = (Builder && Builder->GetZoneDescriptors().Num() > 0)
		? Builder->GetZoneDescriptors()
		: AMNA_LevelArenaBuilder::GetDefaultZoneDescriptors();

	static constexpr int32 DisplayOrder[10] = { 6, 7, 8, 9, 0, 1, 2, 3, 4, 5 };

	for (int32 RowStart = 0; RowStart < 10; RowStart += 2)
	{
		TSharedRef<SHorizontalBox> ZoneBtnRow = SNew(SHorizontalBox);
		for (int32 Col = 0; Col < 2; ++Col)
		{
			const int32 OrderIdx = RowStart + Col;
			if (OrderIdx >= 10) break;

			const int32 ZIdx = DisplayOrder[OrderIdx];
			if (!Zones.IsValidIndex(ZIdx)) continue;

			const FMNA_ShowcaseZoneDescriptor& Desc = Zones[ZIdx];
			const FString BtnLabel = Desc.ZoneTitle;
			FLinearColor BtnColor = Desc.AccentColor * 0.78f;
			BtnColor.A = 1.0f;

			ZoneBtnRow->AddSlot()
			.FillWidth(1.0f)
			.Padding(5.0f, 4.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(BtnColor)
				.ContentPadding(FMargin(12.0f, 10.0f))
				.OnClicked_Lambda([WeakThis, WeakPC, ZIdx]()
				{
					if (WeakThis.IsValid()) WeakThis->CommitWorkingConfigIfDirty();
					if (AMNA_LevelPlayerController* PC = WeakPC.Get())
					{
						PC->RequestTeleportToZone(ZIdx);
						PC->SetControlCenterUIOpen(false);
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(FText::FromString(FString::Printf(TEXT("传送至 -> %s"), *BtnLabel)))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(FLinearColor::White)
					.Justification(ETextJustify::Center)
					.AutoWrapText(true)
				]
			];
		}
		Container->AddSlot().AutoHeight()[ ZoneBtnRow ];
	}

	// Section 2: Real-Window Quick Action Triggers (Zero Fake Bots)
	Container->AddSlot().AutoHeight().Padding(0.f, 14.f, 0.f, 8.f)
	[
		SNew(STextBlock)
		.Text(FText::FromString(TEXT("二、快捷联机操作（直接作用于当前真实联机窗口，零假人）")))
		.Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
		.ColorAndOpacity(FLinearColor(0.98f, 0.84f, 0.32f, 1.0f))
		.AutoWrapText(true)
	];

	struct FRealQuickAction
	{
		EMNA_LevelConsoleAction Action;
		FString Label;
		FLinearColor Color;
		bool bCloseControlCenter;
	};
	const TArray<FRealQuickAction> QuickActions = {
		{ EMNA_LevelConsoleAction::RunCommercialModerationSelfCheck, TEXT("🛡️ 一键运行【商业级聊天审查 6 维实况自检】并打开测试输入框"), FLinearColor(0.14f, 0.58f, 0.76f, 1.0f), true },
		{ EMNA_LevelConsoleAction::OpenHostAdminPanel, TEXT("👑 打开【房主最高权限管控中心】（快捷键 H：踢人/拉黑/限权/改房间设置）"), FLinearColor(0.72f, 0.50f, 0.08f, 1.0f), true },
		{ EMNA_LevelConsoleAction::SpawnSurroundFivePingShowcase, TEXT("📍 环绕生成【全部 5 种 3D 战术信标】（转身看屏幕边缘 2D 追踪箭头）"), FLinearColor(0.14f, 0.62f, 0.84f, 1.0f), true },
		{ EMNA_LevelConsoleAction::CycleWorldPingStyleThemePreset, TEXT("🎨 【房主操作】循环切换【全局默认标点样式预设（标准 / 赛博霓虹 / 巨型）】"), FLinearColor(0.76f, 0.46f, 0.14f, 1.0f), false },
		{ EMNA_LevelConsoleAction::GrantReconnectTestGameplayState, TEXT("💎 发放【+250 积分 + 1880 金币神装】重连快照测试状态"), FLinearColor(0.14f, 0.66f, 0.44f, 1.0f), false },
		{ EMNA_LevelConsoleAction::ToggleLocalSpectatorMode, TEXT("👁️ 切换当前窗口【多人观战模式】（快捷键 B，观战中按 Q/E 切队友视角）"), FLinearColor(0.46f, 0.30f, 0.84f, 1.0f), true },
		{ EMNA_LevelConsoleAction::HostDeployWaitingSpectatorsNow, TEXT("🚀 【房主操作】一键部署所有【观战待部署】玩家立即上场参战"), FLinearColor(0.18f, 0.68f, 0.46f, 1.0f), false },
		{ EMNA_LevelConsoleAction::CycleWeakNetSimulationPreset, TEXT("📡 【房主操作】循环切换 4 档【弱网模拟预设】验证右上角弱网告警 HUD"), FLinearColor(0.78f, 0.24f, 0.30f, 1.0f), false },
		{ EMNA_LevelConsoleAction::StartMandatoryUnanimousVote, TEXT("发起【强制暂停投票：全员一致同意】（暂停世界时间 · 全员锁屏必投）"), FLinearColor(0.62f, 0.20f, 0.72f, 1.0f), true },
		{ EMNA_LevelConsoleAction::StartMandatoryMajorityVote, TEXT("发起【强制暂停投票：过半数通过】（暂停世界时间 · 全员锁屏必投）"), FLinearColor(0.48f, 0.24f, 0.76f, 1.0f), true },
		{ EMNA_LevelConsoleAction::SendFadeTestAnnouncement, TEXT("发送一条全服测试消息（关闭面板后不碰键盘等 6 秒看自动淡出）"), FLinearColor(0.16f, 0.54f, 0.46f, 1.0f), true },
		{ EMNA_LevelConsoleAction::RunSaveGameRoundTripCheck, TEXT("【房主操作】执行服务端会话快照保存与读档回环校验"), FLinearColor(0.24f, 0.48f, 0.32f, 1.0f), false }
	};

	for (int32 i = 0; i < QuickActions.Num(); i += 2)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 Col = 0; Col < 2; ++Col)
		{
			const int32 Idx = i + Col;
			if (!QuickActions.IsValidIndex(Idx)) break;
			const EMNA_LevelConsoleAction Act = QuickActions[Idx].Action;
			const FString Lbl = QuickActions[Idx].Label;
			const FLinearColor BtnClr = QuickActions[Idx].Color;
			const bool bAutoClose = QuickActions[Idx].bCloseControlCenter;

			Row->AddSlot()
			.FillWidth(1.0f)
			.Padding(5.0f, 4.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(BtnClr)
				.ContentPadding(FMargin(12.0f, 10.0f))
				.OnClicked_Lambda([WeakThis, WeakPC, Act, bAutoClose]()
				{
					if (WeakThis.IsValid()) WeakThis->CommitWorkingConfigIfDirty();
					if (AMNA_LevelPlayerController* PC = WeakPC.Get())
					{
						if (bAutoClose) PC->SetControlCenterUIOpen(false);
						PC->RequestExecuteConsoleAction(Act);
						if (WeakThis.IsValid()) WeakThis->SetStatusBannerMessage(PC->GetLastActionFeedback());
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(FText::FromString(Lbl))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(FLinearColor::White)
					.AutoWrapText(true)
				]
			];
		}
		Container->AddSlot().AutoHeight()[ Row ];
	}

	// Section 3: Complete 10-Station Bidirectional Multi-Window Real Playtest Checklist
	Container->AddSlot().AutoHeight().Padding(0.f, 16.f, 0.f, 8.f)
	[
		SNew(STextBlock)
		.Text(FText::FromString(TEXT("三、《多窗口真实联机完整测试清单》（全 10 站：后向扩展后 1~后 4 站 + 前向第 0~5 站实操步骤）")))
		.Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
		.ColorAndOpacity(FLinearColor(0.42f, 1.0f, 0.65f, 1.0f))
		.AutoWrapText(true)
	];

	const FString ChecklistText =
		TEXT("【启动准备】在 UE 编辑器顶部点击运行按钮旁的 [⋮] -> 将“玩家数量 (Number of Players)”设为 2 ~ 4，网络模式选择“作为监听服务器运行 (Play As Listen Server)”，点击运行即可打开多个真实玩家窗口。\n\n")
		TEXT("🔥【新增功能后向扩展走廊（第 0 站出生点直接 180° 转身向后沿 -X 直行，无需重走第 1~5 站！）】\n")
		TEXT("• 后 1 站（X = -1800）：商业级敏感词/外语/URL/反刷屏审查 & 房主最高权限专站\n")
		TEXT("  - 按 1 号台一键运行 6 维风控实况自检并试发 f.u.c.k、傻 逼、俄文 Привет、混淆链接 test。com 及正常英文 assassin；\n")
		TEXT("  - 房主按 [H] 或 2 号台测试踢人、拉黑封禁（窗口 2 按 F6 重连在 PreLogin 即被拒）、禁言/禁标点与锁房；3 号台移交房主权限。\n")
		TEXT("• 后 2 站（X = -3600）：[V] 5 扇区战术标点轮盘 · 视野外 2D 边缘方向箭头 · 默认样式配置专站\n")
		TEXT("  - 对准前方 5 色靶柱长按 [V] 键划向任一扇区松开立即落标；按 1 号台环绕生成 5 种信标，转身背对观察屏幕四周 2D 边缘箭头；按 2 号台热切换全局默认标点样式主题！\n")
		TEXT("• 后 3 站（X = -5400）：断线重连【玩法状态快照交接】（积分 + 金币神装跨重连保留）专站\n")
		TEXT("  - 让客户端窗口 2 在 1 号台领 +250 积分与 1880 金币传说步枪 -> 2 号台主动断线 -> 按 [F6] 重连 -> 3 号台核验积分与 SaveGame 属性 100% 恢复！\n")
		TEXT("• 后 4 站（X = -7200）：多人观战 / 队友视角切换 / 中途加入部署 & 右上角弱网告警模拟专站\n")
		TEXT("  - 按 [B] 或 1 号台进入观战并用 [Q]/[E] 轮换队友视角；客户端按 2 号台进入 [观战待部署]，房主按 3 号台一键部署上场；按 4 号台循环切换 4 档弱网模拟观察右上角黄/红告警卡片！\n\n")
		TEXT("• 第 0 站（起点总览，X = 0）：\n")
		TEXT("  4 个出生点（1P~4P）并排朝向正前方走廊。按 [C] 可调出本设置中心（房主可改全部参数，普通客户端显示只读保护横幅），按 [H] 打开房主最高权限管控中心。\n\n")
		TEXT("• 第 1 站（多窗口持久身份 · 计分板 · 暂离 AFK，X = 1800）：\n")
		TEXT("  1) 让窗口 1 和窗口 2 面对面站立，核对头顶昵称与短 ID 自动隔离互不冲突；\n")
		TEXT("  2) 按住 [Tab] 键查看实时计分板；按 [K] 或控制台切换 [暂离] 状态。\n\n")
		TEXT("• 第 2 站（准备门禁 · 倒计时中断 · 房主最高权限管控，X = 3600）：\n")
		TEXT("  1) 验证未全员准备时启动倒计时被门禁拦截，全员准备后启动 5 秒倒计时、中途取消准备立即中断；\n")
		TEXT("  2) 用房主窗口 1 按 [H]（或 4 号控制台）打开【房主最高权限管控中心】：单独关闭窗口 2 的发言/标点/投票权限，实时修改房间最大人数/锁房/慢速发言；\n")
		TEXT("  3) 试试【踢出】或【拉黑封禁】窗口 2：被拉黑后窗口 2 按 [F6] 重连会在 PreLogin 阶段直接被拒之门外，直到房主点击【解除拉黑】！\n\n")
		TEXT("• 第 3 站（真实客户端断线角色原地保留与 F6 一键重连，X = 5400）：\n")
		TEXT("  让【客户端窗口 2】站上黄色站台，对断线控制台按 [E] 主动断开 -> 在窗口 1 确认角色仍留在站台 -> 切回窗口 2 按 [F6] 原位夺回角色！\n\n")
		TEXT("• 第 4 站（5 类差异化 3D 战术标点 & 强制暂停全屏投票，X = 7200）：\n")
		TEXT("  1) 按数字键 [1]~[5] 仅切换标点类型（不会误触直接放置），再瞄准靶墙或地面按 [G] 放置标点；依次对比 5 种截然不同的 3D 造型与高饱和配色（1 青色下指箭头、2 猩红巨型感叹号、3 金色旋转菱晶、4 翠绿立体十字、5 紫罗兰战旗）；\n")
		TEXT("  2) 操控角色贴紧地面或墙面上的标点，验证实时距离从角色胶囊体表面起算并精准归零为 0.0m（彻底消除第三人称镜头偏移导致的 4m 误差）；\n")
		TEXT("  3) 对控制台按 [E] 发起【强制暂停投票】：世界时间旋转仪瞬间定格，全员表决后恢复旋转！\n\n")
		TEXT("• 第 5 站（商业级敏感词/外语/URL 拦截 · 防刷屏 · 闲置淡出 · 存档校验，X = 9000）：\n")
		TEXT("  1) 商业级敏感词审查：输入脏话或带分隔符变体（如 f.u.c.k、傻 逼）精准打码/拦截，正常英文单词（如 class、assassin）零误伤；\n")
		TEXT("  2) 语言字符集白名单：中文/英文/Emoji 正常发送，输入俄文 Привет、韩文 안녕、日文假名 こんにちは 被拦截；\n")
		TEXT("  3) 严禁任何链接 URL：输入 https://...、www.baidu.com、混淆链接 test。com 均被拦截；\n")
		TEXT("  4) 防刷屏与多行自动触底：连续重复刷屏触发自动禁言；发送多行长消息自动滚到底部且深色输入框白字清晰易读；静置 6 秒观察聊天框自动淡出。");

	Container->AddSlot().AutoHeight().Padding(0.f, 4.f)
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.015f, 0.03f, 0.055f, 0.96f))
		.Padding(FMargin(16.0f, 14.0f))
		[
			SNew(STextBlock)
			.Text(FText::FromString(ChecklistText))
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
			.AutoWrapText(true)
			.ColorAndOpacity(FLinearColor(0.88f, 0.96f, 0.92f, 1.0f))
		]
	];
}
