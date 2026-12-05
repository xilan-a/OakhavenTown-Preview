// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Camera/CCB_CameraFeedbackReceiver.h"
#include "UI/SCCB_CombatHubOverlay.h"
#include "CCB_ProvingGroundsPlayerController.generated.h"

class UGameViewportClient;
class ULocalPlayer;

UENUM(BlueprintType)
enum class ECCB_NetFaultAction : uint8
{
	InjectFutureTimestamp,   // 注入未来时间戳 (+300s) -> TimeError
	InjectOriginOffsetCheat, // 注入穿墙偏移 Origin (+400cm) -> OriginError
	InjectSilentAimAngle,    // 注入背身静默自瞄 (120°) -> AngleError
	InjectSpeedHackBurst,    // 连续超速包 -> FireRateError
	InjectStaleRevision,     // 注入过期 Revision (999) -> RevisionMismatch
	ResetRejectionCounters   // 清零统计面板
};

UENUM(BlueprintType)
enum class ECCB_CombatRuleSetMode : uint8
{
	Competitive = 0, // 标准竞技: PvP 开启, 友伤关闭, 1.0x 标准伤害与后坐力
	Hardcore = 1,    // 硬核写实: PvP 开启, 友伤开启, 2.0x 伤害, 1.8x 高后坐力, 2.0x 硬直
	Arcade = 2,      // 极简街机: 0.15x 极低后坐, 1.5x 辅助瞄准, 激光枪低散布
	MeleeOnly = 3    // 近战格斗: 近战 1.5x 伤害, 招架与硬直放大, 自动配近战
};

UENUM(BlueprintType)
enum class ECCB_NetFaultMode : uint8
{
	Normal = 0,      // 正常网络: 0ms RTT, 0% 丢包, 0ms 抖动
	HighLatency = 1, // 高延迟: 150ms 模拟延迟
	PacketLoss = 2,  // 丢包模拟: 10% 丢包率
	Jitter = 3,      // 延迟抖动: 50ms 波动
	OutOfOrder = 4   // 乱序包模拟: 20% 乱序包
};

USTRUCT(BlueprintType)
struct CORECOMBATLEVEL_API FCCB_LevelRulesState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	ECCB_CombatRuleSetMode RuleSetMode = ECCB_CombatRuleSetMode::Competitive;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	ECCB_NetFaultMode NetFaultMode = ECCB_NetFaultMode::Normal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	bool bInfiniteAmmo = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	bool bTrajectoryDraw = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	float TrajectoryDuration = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	bool bPhysicalBallistics = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	bool bRecoilCompensation = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	bool bZeroRecoil = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	float DummyHealth = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	float DummyShield = 0.0f;
};

/**
 * 演示与 QA 验证关卡专用 PlayerController (完全封装在 CoreCombatLevel 中)
 */
UCLASS()
class CORECOMBATLEVEL_API ACCB_ProvingGroundsPlayerController : public APlayerController, public ICCB_CameraFeedbackReceiver
{
	GENERATED_BODY()

public:
	ACCB_ProvingGroundsPlayerController();

	virtual void ReceiveCombatCameraImpulse_Implementation(const FCCB_CameraImpulseData& Impulse) override;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 切换鼠标指针显示与视口锁定模式 (按 M 键) */
	UFUNCTION(BlueprintCallable, Category="CCB|Input")
	void ToggleMouseCursor();

	/** 切换屏幕调试信息面板 (按 Tab 键) */
	UFUNCTION(BlueprintCallable, Category="CCB|Input")
	void ToggleHUDDebugOverlay();

	/** 打开/切换全屏军械库 UI (K键) */
	UFUNCTION(BlueprintCallable, Category="CCB|UI")
	void ToggleArmoryUI();

	/** 打开/切换全屏枪匠改装 UI (J键) */
	UFUNCTION(BlueprintCallable, Category="CCB|UI")
	void ToggleGunsmithUI();

	/** 打开/切换规则与调试设置 UI (L键) */
	UFUNCTION(BlueprintCallable, Category="CCB|UI")
	void ToggleRulesConfigUI();

	/** 关闭全屏 UI 并恢复纯战斗输入 */
	UFUNCTION(BlueprintCallable, Category="CCB|UI")
	void CloseCombatHubUI();

	UFUNCTION(BlueprintPure, Category="CCB|UI")
	bool IsCombatHubUIOpen() const { return bIsHubUIOpen; }

	UFUNCTION(BlueprintPure, Category="CCB|Rules")
	const FCCB_LevelRulesState& GetRulesState() const { return CurrentRulesState; }

	/** 专用服务器模式下允许拥有管理员权限的控制器修改全局规则 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Rules")
	bool bHasRulesAdminPrivilege = false;

	/** 判断当前控制器是否有权修改试炼场全局规则（单机/主机本地控制器/专用服务器管理员） */
	UFUNCTION(BlueprintPure, Category="CCB|Rules")
	bool CanModifyLevelRules() const;

	// ============================================================================================
	// Server RPCs: 规则控制与网络调试权威仲裁接口
	// ============================================================================================

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerSetCombatRuleSetMode(ECCB_CombatRuleSetMode NewMode);

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerSetNetFaultMode(ECCB_NetFaultMode NewMode);

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerSetInfiniteAmmo(bool bEnable);

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerSetTrajectoryDraw(bool bEnable);

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerSetTrajectoryDuration(float NewDuration);

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerSetBallisticsMode(bool bEnablePhysicalBallistics);

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerSetRecoilCompensation(bool bEnable);

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerSetZeroRecoil(bool bEnable);

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerResetAllDummies();

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerSetDummyHealthPreset(float NewHealth, float NewShield);

	UFUNCTION(Server, Reliable, WithValidation, Category="CCB|Rules")
	void ServerExecuteNetFaultAction(ECCB_NetFaultAction Action);

	UFUNCTION(BlueprintCallable, Category = "CCB|NetQA")
	static void ExecuteFaultAction(ECCB_NetFaultAction Action, AActor* InstigatorPawn);

	void ApplyRulesStateToWorld();

protected:
	UPROPERTY(ReplicatedUsing=OnRep_RulesState, BlueprintReadOnly, Category="CCB|Rules")
	FCCB_LevelRulesState CurrentRulesState;

	UFUNCTION()
	void OnRep_RulesState();

private:
	void OpenOrSwitchHubTab(ECCB_HubPanelTab TargetTab);
	void DetachHubWidgetFromViewport();
	void BroadcastRulesStateToControllers();

	TSharedPtr<SCCB_CombatHubOverlay> CombatHubWidget;
	TWeakObjectPtr<UGameViewportClient> AttachedViewport;
	TWeakObjectPtr<ULocalPlayer> AttachedLocalPlayer;
	bool bIsHubUIOpen = false;
};
