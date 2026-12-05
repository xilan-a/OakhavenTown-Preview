// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Utils/CGAS_ShowcaseTypes.h"
#include "CGAS_ShowcasePlayerController.generated.h"

class SCGAS_ShowcaseHUD;
class UGameViewportClient;

UCLASS()
class COREGASLEVEL_API ACGAS_ShowcasePlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ACGAS_ShowcasePlayerController();

	virtual void PlayerTick(float DeltaTime) override;
	virtual void SetupInputComponent() override;

	/** 触发全场 24 项 QA 自动化测试并在 HUD 显示结果 */
	void RunAutomatedQASuite();

	/** 传送至特定展区 */
	void TeleportToZone(int32 ZoneIndex);
	void TeleportToZoneByKey(FKey Key);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_TeleportToZone(int32 ZoneIndex, int32 ViewPreset);
	bool Server_TeleportToZone_Validate(int32 ZoneIndex, int32 ViewPreset);
	void Server_TeleportToZone_Implementation(int32 ZoneIndex, int32 ViewPreset);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_PerformPlayerSkill(uint8 SkillType, const FHitResult& ClientHit);
	bool Server_PerformPlayerSkill_Validate(uint8 SkillType, const FHitResult& ClientHit);
	void Server_PerformPlayerSkill_Implementation(uint8 SkillType, const FHitResult& ClientHit);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_ExecuteShowcaseCommand(FName CommandId, float Param);
	bool Server_ExecuteShowcaseCommand_Validate(FName CommandId, float Param);
	void Server_ExecuteShowcaseCommand_Implementation(FName CommandId, float Param);

	/** 循环切换全局时间流速倍率 */
	void ToggleTimeDilation();

	/** 便携式控制台 UI 管理 (Tab 键无缝呼出/关闭) */
	void ToggleConsoleUI();
	void ShowConsoleUI();
	void HideConsoleUI();
	bool IsConsoleUIOpen() const { return bConsoleUIOpen; }

	/** 获取并缓存关卡总建筑师与管理器 */
	class ACGAS_ShowcaseLevelArchitect* GetShowcaseArchitect();

	/** 机位书签跳转 (ViewPreset: 0 正面特写, 1 全景俯瞰, 2 中央大厅) */
	void TeleportCameraToView(int32 ZoneIndex, int32 ViewPresetIndex = 0);

	TSharedPtr<SCGAS_ShowcaseHUD> GetShowcaseHUD() const { return ShowcaseHUD; }
	TSharedPtr<class SCGAS_ShowcaseConsoleUI> GetShowcaseConsoleUI() const { return ShowcaseConsoleUI; }
	int32 GetCurrentZoneIndex() const { return CurrentZoneIndex; }
	void SetCurrentZoneIndex(int32 InZoneIndex);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FCGAS_ShowcaseConsoleUITest;
	friend class FCGAS_M3Challenge_ServerRPCAndRoutingTest;
	friend class FCGAS_M3Challenge_CommandSwitchboardTest;
	friend class FCGAS_M3Challenge_DummyResolutionTest;
	void SetShowcaseConsoleUIForTesting(TSharedPtr<class SCGAS_ShowcaseConsoleUI> InUI) { ShowcaseConsoleUI = InUI; }
#endif

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void OnActionToggleConsoleUI();
	void OnActionInteractOrFire();
	void OnActionSecondarySkill();
	void OnActionSelfHeal();
	void OnActionDash();
	void OnActionJump();
	void OnActionStopJumping();
	void OnActionToggleInspect();
	void OnActionToggleQAReport();

	void OnMoveForward(float Value);
	void OnMoveRight(float Value);
	void OnTurn(float Value);
	void OnLookUp(float Value);

	void PerformCrosshairInspection();
	void EnsureArchitectQABound();
	void HandleArchitectQARecordsUpdated(const TArray<FCGAS_QATestRecord>& InRecords);

	TSharedPtr<SCGAS_ShowcaseHUD> ShowcaseHUD;
	TSharedPtr<class SCGAS_ShowcaseConsoleUI> ShowcaseConsoleUI;
	TWeakObjectPtr<UGameViewportClient> AttachedViewport;
	TWeakObjectPtr<class ACGAS_ShowcaseLevelArchitect> CachedArchitect;
	TWeakObjectPtr<class ACGAS_ShowcaseLevelArchitect> BoundQAArchitect;
	FDelegateHandle QARecordsDelegateHandle;
	TWeakObjectPtr<AActor> LockedInspectedActor;
	bool bTargetLocked = false;
	bool bConsoleUIOpen = false;
	int32 TimeDilationStep = 0;
	int32 CurrentZoneIndex = 0;
};
