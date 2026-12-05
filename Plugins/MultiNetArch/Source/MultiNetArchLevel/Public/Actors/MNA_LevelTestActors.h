// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/WidgetComponent.h"
#include "Framework/Text/TextLayout.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_LevelTestActors.generated.h"

class UStaticMeshComponent;
class APlayerController;
class SBorder;
class STextBlock;

/**
 * Real-window interactive console actions across the 10 bidirectional playtest stations
 * (Forward Stations 0..5 along +X and Rear Expansion Stations B1..B4 along -X).
 * Operates exclusively on real connected player windows with zero simulated bots.
 */
UENUM(BlueprintType)
enum class EMNA_LevelConsoleAction : uint8
{
	// 第 0 站（X = 0）：起点总览与多窗口联机启动指南
	OpenControlCenterUI          UMETA(DisplayName = "第0站: 打开全屏插件设置中心（快捷键 C）"),
	ToggleLobbyHUDPanel          UMETA(DisplayName = "第0站: 打开 / 关闭准备大厅面板（快捷键 L）"),

	// 第 1 站（X = 1800）：多窗口持久身份 · 实时计分板 · 角色暂离 (AFK)
	ToggleLocalPlayerAFK         UMETA(DisplayName = "第1站: 切换当前窗口玩家的【暂离 AFK】状态（快捷键 K）"),
	RandomizeSanitizedNickname   UMETA(DisplayName = "第1站: 随机更换当前玩家测试昵称（含非法字符过滤演示）"),

	// 第 2 站（X = 3600）：准备门禁 · 倒计时中断 · 房主最高权限管控（踢人/拉黑/限权/改房间设置）
	ToggleLocalPlayerReady       UMETA(DisplayName = "第2站: 切换当前窗口玩家的【已准备 / 未准备】状态"),
	HostToggleReadyCountdown     UMETA(DisplayName = "第2站: 【房主操作】启动 / 取消 5 秒全员开局倒计时"),
	OpenHostAdminPanel           UMETA(DisplayName = "第2站: 打开【房主最高权限管控中心】（快捷键 H：踢出/拉黑封禁/禁言禁标点/修改房间基础设置）"),
	HostTransferToNextPlayer     UMETA(DisplayName = "第2站: 【房主操作】将房主权限移交给下一位在线真实玩家"),

	// 第 3 站（X = 5400）：真实客户端断线角色原地保留与一键重连恢复
	ClientDisconnectSelf         UMETA(DisplayName = "第3站: 【客户端窗口专用】断开当前窗口连接（断线后按 F6 一键重连）"),
	ReconnectToSavedServer       UMETA(DisplayName = "第3站: 【断线状态专用】一键重连回本机服务器（快捷键 F6）"),
	HostClearDisconnectedPawns   UMETA(DisplayName = "第3站: 【房主操作】立即清空所有断线保留中的角色快照"),

	// 第 4 站（X = 7200）：3D 战术标点 & 【强制暂停全屏投票系统】
	StartMandatoryUnanimousVote  UMETA(DisplayName = "第4站: 发起【强制暂停投票：全员一致同意】（暂停时间 · 全员锁屏必投 · 无时限）"),
	StartMandatoryMajorityVote   UMETA(DisplayName = "第4站: 发起【强制暂停投票：过半数通过】（暂停时间 · 全员锁屏必投 · 无时限）"),
	StartStandardTimedVote       UMETA(DisplayName = "第4站: 发起【常规限时投票（对比）】（不暂停时间 · 边走边按 F8 赞成 / F9 反对）"),

	// 第 5 站（X = 9000）：聊天闲置自动淡出 · 商业级敏感词/字符白名单/禁URL/反刷屏 · 会话快照存档
	SendFadeTestAnnouncement      UMETA(DisplayName = "第5站: 发送一条全服测试消息（不碰键盘等待 6 秒，观察聊天文字自动淡出消失）"),
	OpenChatModerationSampleGuide UMETA(DisplayName = "第5站: 在本地打开聊天框并查看敏感词/禁外语/禁URL/防刷屏测试样例提示"),
	RunSaveGameRoundTripCheck     UMETA(DisplayName = "第5站: 执行服务端会话快照保存与读档回环校验"),

	// 后向扩展走廊（-X 方向紧邻第 0 站背后：X = -1800, -3600, -5400, -7200，无需重走第 1~5 站）
	RunCommercialModerationSelfCheck    UMETA(DisplayName = "后1站: 一键执行商业级聊天风控 6 维实况自检并打开测试框"),
	RearOpenHostAdminCenter             UMETA(DisplayName = "后1站: 打开【房主最高权限管控中心】（快捷键 H：踢人/拉黑/限权/房间规则）"),
	RearHostTransferPrivilege           UMETA(DisplayName = "后1站: 【房主操作】一键将房主最高权限移交给下一位玩家"),
	SpawnSurroundFivePingShowcase       UMETA(DisplayName = "后2站: 环绕生成全部 5 种 3D 战术信标（原地转身看屏幕边缘 2D 箭头）"),
	CycleWorldPingStyleThemePreset      UMETA(DisplayName = "后2站: 切换全局默认标点样式预设（实时刷新 3D 标点配色与高度）"),
	ClearAllActiveWorldPings            UMETA(DisplayName = "后2站: 一键清空全场所有 3D 战术标点"),
	GrantReconnectTestGameplayState     UMETA(DisplayName = "后3站: 发放 +250 积分与 1880 金币神装自定义快照状态"),
	RearClientDisconnectForSnapshotTest UMETA(DisplayName = "后3站: 【客户端窗口专用】携带积分装备主动断线（按 F6 重连）"),
	InspectReconnectGameplayState       UMETA(DisplayName = "后3站: 核验当前玩家重连后恢复的积分与自定义玩法属性快照"),
	ToggleLocalSpectatorMode            UMETA(DisplayName = "后4站: 切换当前窗口【多人观战模式】（快捷键 B，按 Q/E 切队友视角）"),
	HostToggleInGameLateJoinHoldMode    UMETA(DisplayName = "后4站: 切换对局中晚加入自动观战拦截（客户端按 E 直接进入待部署席位）"),
	HostDeployWaitingSpectatorsNow      UMETA(DisplayName = "后4站: 【房主操作】一键部署所有【观战待部署】玩家立即上场"),
	CycleWeakNetSimulationPreset        UMETA(DisplayName = "后4站: 循环切换 4 档【弱网模拟预设】验证右上角弱网告警 HUD")
};

/** Atomic replicated payload for AMNA_LevelTintedBlock (triggers single OnRep per update) */
USTRUCT()
struct FMNA_LevelTintedBlockRepConfig
{
	GENERATED_BODY()

	UPROPERTY()
	FVector BoxScale3D = FVector::OneVector;

	UPROPERTY()
	FLinearColor BlockColor = FLinearColor(0.08f, 0.11f, 0.16f, 1.0f);

	UPROPERTY()
	bool bEnableBlockCollision = true;
};

/** Atomic replicated payload for AMNA_LevelWorldBanner (triggers single OnRep per update) */
USTRUCT()
struct FMNA_LevelWorldBannerRepConfig
{
	GENERATED_BODY()

	UPROPERTY()
	FString BannerTitle;

	UPROPERTY()
	FString BannerSubtitle;

	UPROPERTY()
	FString BannerFooter;

	UPROPERTY()
	FLinearColor AccentColor = FLinearColor(0.18f, 0.78f, 1.0f, 1.0f);

	UPROPERTY()
	float BannerWorldScale = 0.34f;
};

/** Atomic replicated payload for AMNA_LevelSignboard (triggers single OnRep per update) */
USTRUCT()
struct FMNA_LevelSignboardRepConfig
{
	GENERATED_BODY()

	UPROPERTY()
	int32 ZoneIndex = 0;

	UPROPERTY()
	FString SignboardTitle;

	UPROPERTY()
	FString StaticDescription;

	UPROPERTY()
	FLinearColor AccentColor = FLinearColor(0.15f, 0.72f, 1.0f, 1.0f);
};

/** Atomic replicated static config payload for AMNA_LevelActionConsole */
USTRUCT()
struct FMNA_LevelConsoleRepConfig
{
	GENERATED_BODY()

	UPROPERTY()
	int32 StationIndex = 0;

	UPROPERTY()
	EMNA_LevelConsoleAction ActionType = EMNA_LevelConsoleAction::OpenControlCenterUI;

	UPROPERTY()
	FString ConsoleTitle;

	UPROPERTY()
	FString ConsoleDescription;

	UPROPERTY()
	FLinearColor AccentColor = FLinearColor(0.15f, 0.72f, 1.0f, 1.0f);
};

/** Atomic replicated execution result payload for AMNA_LevelActionConsole */
USTRUCT(BlueprintType)
struct MULTINETARCHLEVEL_API FMNA_LevelConsoleExecutionRepState
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	FString LastExecutionReport;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	bool bHasExecutedResult = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	bool bLastExecutionSucceeded = true;
};

/**
 * World-space Slate card component rendering crisp Chinese CJK glyphs in 3D space.
 * Safely caches strings in headless -nullrhi automation runs where GPU widget rendering is skipped,
 * and dirty-checks text/colors to avoid redundant RequestRedraw() churn.
 */
UCLASS()
class MULTINETARCHLEVEL_API UMNA_LevelWorldWidgetComponent : public UWidgetComponent
{
	GENERATED_BODY()

public:
	UMNA_LevelWorldWidgetComponent();

	virtual void OnRegister() override;
	virtual void OnUnregister() override;

	void ConfigureCard(
		FIntPoint InDrawSize,
		float InWorldScale,
		bool bInTwoSided = false,
		float InWrapWidth = 0.0f,
		int32 InTitleFontSize = 26,
		int32 InBodyFontSize = 19,
		int32 InStatusFontSize = 18,
		bool bInShowDivider = true,
		ETextJustify::Type InBodyJustification = ETextJustify::Center);

	void SetCardContent(
		const FString& InTitle,
		const FString& InBody,
		const FString& InStatus,
		const FLinearColor& InAccentColor,
		const FLinearColor& InStatusColor = FLinearColor(0.35f, 1.0f, 0.65f, 1.0f));

	void FaceLocalPlayerCamera();

	void SetTitleText(const FString& InTitle);
	void SetBodyText(const FString& InBody);
	void SetStatusText(const FString& InStatus, const FLinearColor& InStatusColor);
	void SetCardAccentColor(const FLinearColor& InAccentColor);

	const FString& GetTitleText() const { return CachedTitle; }
	const FString& GetBodyText() const { return CachedBody; }
	const FString& GetStatusText() const { return CachedStatus; }

protected:
	void EnsureSlateCardBuilt();
	void ApplyCachedTextAndColors();

	TSharedPtr<SBorder> OuterBorder;
	TSharedPtr<SBorder> AccentBarBorder;
	TSharedPtr<STextBlock> TitleSlateText;
	TSharedPtr<STextBlock> BodySlateText;
	TSharedPtr<STextBlock> StatusSlateText;

	FString CachedTitle;
	FString CachedBody;
	FString CachedStatus;
	FLinearColor CachedAccentColor = FLinearColor(0.15f, 0.72f, 1.0f, 1.0f);
	FLinearColor CachedStatusColor = FLinearColor(0.35f, 1.0f, 0.65f, 1.0f);

	int32 TitleFontSize = 26;
	int32 BodyFontSize = 19;
	int32 StatusFontSize = 18;
	float CustomWrapWidth = 0.0f;
	bool bShowAccentBar = true;
	bool bHasAppliedInitialContent = false;
	ETextJustify::Type BodyJustification = ETextJustify::Center;
};

/**
 * Serialized & replicated tinted static block used for corridor floors, station pads, guardrails, and target walls.
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelTintedBlock : public AActor
{
	GENERATED_BODY()

public:
	AMNA_LevelTintedBlock();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigureBlock(const FVector& InScale3D, const FLinearColor& InColor, bool bInEnableCollision);

protected:
	UFUNCTION()
	void OnRep_BlockConfig();

	void SyncRepConfigFromFields();
	void ApplyBlockVisuals();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> BoxMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FVector BoxScale3D = FVector::OneVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FLinearColor BlockColor = FLinearColor(0.08f, 0.11f, 0.16f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	bool bEnableBlockCollision = true;

	UPROPERTY(ReplicatedUsing = OnRep_BlockConfig)
	FMNA_LevelTintedBlockRepConfig ReplicatedBlockConfig;
};

/**
 * Auxiliary 3D world banner used for corridor direction signs, station platform labels, and target wall headers.
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelWorldBanner : public AActor
{
	GENERATED_BODY()

public:
	AMNA_LevelWorldBanner();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigureBanner(
		const FString& InTitle,
		const FString& InSubtitle,
		const FString& InFooter,
		const FLinearColor& InAccentColor,
		float InWorldScale = 0.34f);

	const FString& GetBannerTitle() const { return BannerTitle; }

protected:
	UFUNCTION()
	void OnRep_BannerConfig();

	void SyncRepConfigFromFields();
	void ApplyBannerVisuals();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UMNA_LevelWorldWidgetComponent> BannerCardComp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FString BannerTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FString BannerSubtitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FString BannerFooter;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FLinearColor AccentColor = FLinearColor(0.18f, 0.78f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	float BannerWorldScale = 0.34f;

	UPROPERTY(ReplicatedUsing = OnRep_BannerConfig)
	FMNA_LevelWorldBannerRepConfig ReplicatedBannerConfig;

private:
	float AppliedBannerWorldScale = -1.0f;
};

/**
 * Eye-level Chinese Three-Part Playtest Guide Board (`中文三段式实操指引展板`) placed at each of the 10 bidirectional stations (0..9).
 * Clearly displays:
 * - 【本站标题】第 N 站 / 后 N 站：...
 * - ① 本站测试什么功能
 * - ② 你该怎么操作（多窗口真实测试步骤）
 * - ③ 预期看到的正确现象
 * Plus live station telemetry at the bottom.
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelSignboard : public AActor
{
	GENERATED_BODY()

public:
	AMNA_LevelSignboard();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigureSignboard(
		int32 InZoneIndex,
		const FString& InTitle,
		const FString& InStaticDescription,
		const FLinearColor& InAccentColor);

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	int32 GetZoneIndex() const { return ZoneIndex; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	const FString& GetSignboardTitle() const { return SignboardTitle; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	const FString& GetStaticDescription() const { return StaticDescription; }

protected:
	UFUNCTION()
	void OnRep_SignboardConfig();

	void SyncRepConfigFromFields();
	void ApplySignboardVisuals();
	void RefreshLiveTelemetryText();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> LeftPillarMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> RightPillarMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> BoardPanelMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> HeaderTrimMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UMNA_LevelWorldWidgetComponent> SignboardCardComp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	int32 ZoneIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FString SignboardTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FString StaticDescription;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FLinearColor AccentColor = FLinearColor(0.15f, 0.72f, 1.0f, 1.0f);

	UPROPERTY(ReplicatedUsing = OnRep_SignboardConfig)
	FMNA_LevelSignboardRepConfig ReplicatedSignboardConfig;

private:
	float TelemetryRefreshTimer = 0.0f;
	FString LastTelemetryStatusText;
};

/**
 * Waist-high interactive station console (`按 [E] 键：...`) operating on real connected player windows.
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelActionConsole : public AActor
{
	GENERATED_BODY()

public:
	AMNA_LevelActionConsole();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigureConsole(
		int32 InStationIndex,
		EMNA_LevelConsoleAction InAction,
		const FString& InPromptTitle,
		const FString& InHintDescription,
		const FLinearColor& InAccentColor);

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	int32 GetStationIndex() const { return StationIndex; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	EMNA_LevelConsoleAction GetConsoleAction() const { return ActionType; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	const FString& GetConsoleTitle() const { return ConsoleTitle; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	const FString& GetConsoleDescription() const { return ConsoleDescription; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	const FString& GetLastExecutionReport() const { return ReplicatedExecutionState.LastExecutionReport; }

	void SetResultDisplay(const FString& InReport, bool bSuccess);

protected:
	UFUNCTION()
	void OnRep_ConsoleConfig();

	UFUNCTION()
	void OnRep_ExecutionResult();

	void SyncRepConfigFromFields();
	void ApplyConsoleVisuals();
	void ApplyExecutionResultVisuals();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> BaseStandMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> ConsoleTopMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> StatusLightMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UMNA_LevelWorldWidgetComponent> ConsoleCardComp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	int32 StationIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	EMNA_LevelConsoleAction ActionType = EMNA_LevelConsoleAction::OpenControlCenterUI;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FString ConsoleTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FString ConsoleDescription;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	FLinearColor AccentColor = FLinearColor(0.15f, 0.72f, 1.0f, 1.0f);

	UPROPERTY(ReplicatedUsing = OnRep_ConsoleConfig)
	FMNA_LevelConsoleRepConfig ReplicatedConsoleConfig;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_ExecutionResult, Category = "MNA|Showcase")
	FMNA_LevelConsoleExecutionRepState ReplicatedExecutionState;

private:
	float LightPulseTime = 0.0f;
};

/**
 * World-time reference spinner placed prominently in Station 4 (`X = 7200`).
 * Continuously rotates its colored cross-blades when world time flows normally (`bTickEvenWhenPaused = false`),
 * and freezes dead in mid-air on all windows while a Mandatory Blocking Vote pauses world time!
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelTimeSpinner : public AActor
{
	GENERATED_BODY()

public:
	AMNA_LevelTimeSpinner();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	float GetAccumulatedSpinDegrees() const { return AccumulatedSpinDegrees; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	float GetSpinDegreesPerSecond() const { return SpinDegreesPerSecond; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	FRotator GetHubRelativeRotation() const;

protected:
	void ApplySpinnerVisuals();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> PedestalTowerMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<USceneComponent> SpinnerHub;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> HubCoreMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> BladeHorizontalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> BladeVerticalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UMNA_LevelWorldWidgetComponent> SpinnerLabelComp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	float SpinDegreesPerSecond = 96.0f;

private:
	float AccumulatedSpinDegrees = 0.0f;
};

/**
 * Visual 3D World Ping Beacon spawned in the level to represent an active FMNA_WorldPingItem in 3D space.
 * Features 5 unmistakable 3D geometric silhouettes, distinct motions, vibrant material tints, prominent Chinese header badges,
 * and accurate character capsule-segment distance calculation (eliminating the ~4m third-person camera offset).
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelWorldPingBeacon : public AActor
{
	GENERATED_BODY()

public:
	AMNA_LevelWorldPingBeacon();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void UpdateFromPingItem(const FMNA_WorldPingItem& PingItem, double CurrentWorldTime);

	/** Compute surface-to-ping distance in meters from a Pawn's vertical capsule segment (0.0m when capsule touches floor or wall ping) */
	static float ComputePingDistanceMetersForPawn(const APawn* ViewerPawn, const FVector& PingWorldLocation);

	/** Localized header badge per EMNA_PingType */
	static FString GetPingCardHeaderTitle(EMNA_PingType InPingType);

	/** Vibrant theme color per EMNA_PingType */
	static FLinearColor GetPingThemeColor(EMNA_PingType InPingType);

	int32 GetTrackedPingId() const { return TrackedPingId; }
	EMNA_PingType GetTrackedPingType() const { return TrackedPingType; }
	int32 GetVisibleShapeComponentMask() const;
	FString GetDisplayedCardTitle() const;
	FString GetDisplayedCardStatus() const;

protected:
	void ApplyShapePresetForPingType(EMNA_PingType InPingType, const FLinearColor& PingColor);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<USceneComponent> ShapePivot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> GroundRingMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> LocationConeMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> DangerBarMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> DangerDotMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> ItemDiamondMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> HelpCrossVerticalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> HelpCrossHorizontalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> AckFlagPoleMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> AckFlagBannerMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UStaticMeshComponent> AckFlagTopSphereMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UMNA_LevelWorldWidgetComponent> PingCardComp;

private:
	int32 TrackedPingId = 0;
	EMNA_PingType TrackedPingType = EMNA_PingType::Location;
	bool bHasAppliedInitialType = false;
	float AnimationElapsedSeconds = 0.0f;
};
