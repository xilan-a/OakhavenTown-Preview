// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Utils/CGAS_ShowcaseTypes.h"
#include "CGAS_ShowcaseLevelArchitect.generated.h"

class ACGAS_ShowcaseDummy;
class ACGAS_ShowcaseConsole;
class ACGAS_ShowcaseTelemetryWall;
class ACGAS_ShowcaseTeleporter;
class ACGAS_ShowcaseBlockerWall;
class ACGAS_ShowcaseCrowdRig;
class ACGAS_ShowcaseSignboard;
class USGAS_StatRegistry;
class USGAS_TagRegistry;
class USGAS_StatThresholdRuleSet;
class UCGAS_CharacterClassInfo;

/**
 * 演示关卡总建筑师与 QA 自动化测试引擎
 * 负责生成 Zone 0 ~ Zone 7 的全部展台、受试体、操作台，并执行 24 项实机 QA 断言测试。
 */
UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseLevelArchitect : public AActor
{
	GENERATED_BODY()

public:
	ACGAS_ShowcaseLevelArchitect();

	/** 【编辑器一键建图】在当前关卡中自动生成八角大厅与 7 大测试展区的全部建筑与 Actor */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Showcase|Architect")
	void RebuildShowcaseLevelInEditor();

	/** 【编辑器一键清图】清理所有由 Architect 生成的演示 Actor（仅清理 CGAS_ShowcaseOwned 与演示专用类） */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Showcase|Architect")
	void ClearSpawnedShowcaseActors();

	/** 【运行全量 24 项 QA 自动化巡检】返回结构化测试报告并在全局巨幕上展示 */
	UFUNCTION(BlueprintCallable, Category = "Showcase|Architect")
	void RunAllQATests(TArray<FCGAS_QATestRecord>& OutRecords);

	const TArray<FCGAS_QATestRecord>& GetLatestQARecords() const { return LatestQARecords; }

	/** 按 UWorld 隔离查找对应世界的 Architect 实例（杜绝多开 PIE 跨 World 脏引用与 GC 崩溃） */
	static ACGAS_ShowcaseLevelArchitect* Get(const UObject* WorldContextObject);

	USGAS_StatRegistry* GetShowcaseStatRegistry() const { return ShowcaseStatRegistry; }
	USGAS_StatRegistry* GetActiveDecayStatRegistry() const { return ActiveDecayStatRegistry; }
	USGAS_TagRegistry* GetShowcaseTagRegistryV1() const { return ShowcaseTagRegistryV1; }
	USGAS_StatThresholdRuleSet* GetShowcaseRuleSet() const { return ShowcaseRuleSet; }

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;

	// 压测人群管理
	void SpawnBenchmarkCrowd(int32 Count);
	void ClearBenchmarkCrowd();
	void TriggerMidIterationUnregisterChaosTest();

	DECLARE_MULTICAST_DELEGATE_TwoParams(FCGAS_OnShowcaseActionExecuted, const FString& /* ActionTitle */, const FString& /* Details */);
	FCGAS_OnShowcaseActionExecuted OnShowcaseActionExecuted;

	DECLARE_MULTICAST_DELEGATE_OneParam(FCGAS_OnShowcaseQARecordsUpdated, const TArray<FCGAS_QATestRecord>& /* Records */);
	FCGAS_OnShowcaseQARecordsUpdated OnShowcaseQARecordsUpdated;

	FString GetLastActionFeedback() const { return LastActionFeedback; }

#if WITH_DEV_AUTOMATION_TESTS
	void ClearLastActionFeedbackForTesting() { LastActionFeedback.Empty(); }
#endif

	// === 中心化展区控制台操作 (3D台面与便携式UI通用，全部要求 HasAuthority()) ===
	void ExecuteZone0_ToggleSimPause();
	void ExecuteZone0_SetSimPaused(bool bPaused);
	void ExecuteZone0_SetSimDilation(float Dilation);
	void ExecuteZone0_SetTemperature(float Factor);

	void ExecuteZone1_DoubleMaxHealth();
	void ExecuteZone1_ReduceMaxHealth();
	void ExecuteZone1_CheckBuffBake();
	void ExecuteZone1_BoostMoveSpeed();
	void ExecuteZone1_ResetMoveSpeed();
	void ExecuteZone1_SetDummyHealth(float Health);
	void ExecuteZone1_SetDummyMaxHealth(float MaxHealth);
	void ExecuteZone1_SetDummyMoveSpeed(float Speed);

	void ExecuteZone2_ApplyShieldAbsorbDamage();
	void ExecuteZone2_ApplyPierceDamage();
	void ExecuteZone2_ApplyCritDamage();
	void ExecuteZone2_ResetDummy2A();
	void ExecuteZone2_ToggleInvincible();
	void ExecuteZone2_SetDummyShield(float Shield);
	void ExecuteZone2_SetDummyArmor(float Armor);

	void ExecuteZone3_ToggleBlockerWall();
	void ExecuteZone3_SimulateLegitHit();
	void ExecuteZone3_SimulateCheatPacket();

	void ExecuteZone4_DeltaSatiety(float Delta);
	void ExecuteZone4_TestMutexTags();
	void ExecuteZone4_TestSettleDecay();
	void ExecuteZone4_SetSatiety(float Value);
	void ExecuteZone4_SetEnergy(float Value);
	void ExecuteZone4_SetMood(float Value);

	void ExecuteZone5_PromoteGuard();
	void ExecuteZone5_ReloadSchema();
	void ExecuteZone5_TestFallbackHealth();

	void ExecuteZone6_SaveFullGAS();
	void ExecuteZone6_SaveSimGAS();
	void ExecuteZone6_LoadV1ToV2();

	void ExecuteZone7_SpawnCrowd(int32 Count);
	void ExecuteZone7_ChaosUnregister();
	void ExecuteZone7_ClearCrowd();

	void ResetAllShowcaseEntities();
	void NotifyActionExecuted(const FString& Title, const FString& Details, ECGAS_ShowcaseZone Zone = ECGAS_ShowcaseZone::Zone0_CentralHub);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	static const FName ShowcaseOwnedTag;
	void RegisterSpawnedActor(AActor* Actor);

	void ResolveLevelActors();
	void BuildSharedShowcaseAssets();
	void BuildEnvironmentLightingAndFloor();
	void BuildZone0_CentralHub();
	void BuildZone1_AttributeSetsAndScaling();
	void BuildZone2_CombatAndDamagePipeline();
	void BuildZone3_AbilitiesAndTasks();
	void BuildZone4_SimGASCoreAndRules();
	void BuildZone5_DynamicPromotionAndSchemaV4();
	void BuildZone6_PersistenceAndSaveGame();
	void BuildZone7_ExtrapolationLODAndCrowd();

	// 单项 QA 实机运行时测试执行方法
	void RunQA_01(FCGAS_QATestRecord& Record);
	void RunQA_02(FCGAS_QATestRecord& Record);
	void RunQA_03(FCGAS_QATestRecord& Record);
	void RunQA_04(FCGAS_QATestRecord& Record);
	void RunQA_05(FCGAS_QATestRecord& Record);
	void RunQA_06(FCGAS_QATestRecord& Record);
	void RunQA_07(FCGAS_QATestRecord& Record);
	void RunQA_08(FCGAS_QATestRecord& Record);
	void RunQA_09(FCGAS_QATestRecord& Record);
	void RunQA_10(FCGAS_QATestRecord& Record);
	void RunQA_11(FCGAS_QATestRecord& Record);
	void RunQA_12(FCGAS_QATestRecord& Record);
	void RunQA_13(FCGAS_QATestRecord& Record);
	void RunQA_14(FCGAS_QATestRecord& Record);
	void RunQA_15(FCGAS_QATestRecord& Record);
	void RunQA_16(FCGAS_QATestRecord& Record);
	void RunQA_17(FCGAS_QATestRecord& Record);
	void RunQA_18(FCGAS_QATestRecord& Record);
	void RunQA_19(FCGAS_QATestRecord& Record);
	void RunQA_20(FCGAS_QATestRecord& Record);
	void RunQA_21(FCGAS_QATestRecord& Record);
	void RunQA_22(FCGAS_QATestRecord& Record);
	void RunQA_23(FCGAS_QATestRecord& Record);
	void RunQA_24(FCGAS_QATestRecord& Record);

	UPROPERTY(Transient)
	TObjectPtr<USGAS_StatRegistry> ShowcaseStatRegistry;

	UPROPERTY(Transient)
	TObjectPtr<USGAS_TagRegistry> ShowcaseTagRegistryV1;

	UPROPERTY(Transient)
	TObjectPtr<USGAS_TagRegistry> ShowcaseTagRegistryV2;

	UPROPERTY(Transient)
	TObjectPtr<USGAS_StatThresholdRuleSet> ShowcaseRuleSet;

	UPROPERTY(Transient)
	TObjectPtr<UCGAS_CharacterClassInfo> PromotableGuardClassInfo;

	UPROPERTY(Transient)
	TObjectPtr<USGAS_StatRegistry> ActiveDecayStatRegistry;

	UPROPERTY(Transient)
	TObjectPtr<UCGAS_CharacterClassInfo> FarmerClassInfo;

	bool bDummy5BIsSentry = false;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> SpawnedShowcaseActors;

	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseTelemetryWall> CentralReportWall;

	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseCrowdRig> CrowdRig;

	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseBlockerWall> Zone3BlockerWall;

	// 各展区关键受试 Dummy 引用
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy1A_1;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy1B_Keep;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy1B_Ratio;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy1B_Fill;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy1C;

	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy2A;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy2B_1;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy2B_2;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy2B_3;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy2B_4;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy2D_1;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy2D_2;

	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy3A;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy3B;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy3C;

	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy4A;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy4B;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy4C;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy4D;

	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy5A;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy5B;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy5C;

	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy6A;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy6B_Source;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy6B_Target;

	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy7A_Left;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy7A_Right;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy7B_Near;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy7B_Mid;
	UPROPERTY(Transient)
	TObjectPtr<ACGAS_ShowcaseDummy> Dummy7B_Far;

	UPROPERTY(ReplicatedUsing = OnRep_LastActionFeedback)
	FString LastActionFeedback = TEXT("系统就绪，请选择测试功能");

	UPROPERTY(ReplicatedUsing = OnRep_LatestQARecords)
	TArray<FCGAS_QATestRecord> LatestQARecords;

	UPROPERTY(ReplicatedUsing = OnRep_ServerClockState)
	float ReplicatedSimTime = 0.0f;

	UPROPERTY(ReplicatedUsing = OnRep_ServerClockState)
	float ReplicatedTimeDilation = 1.0f;

	UPROPERTY(ReplicatedUsing = OnRep_ServerClockState)
	bool bReplicatedIsPaused = false;

	UFUNCTION()
	void OnRep_LastActionFeedback();

	UFUNCTION()
	void OnRep_LatestQARecords();

	UFUNCTION()
	void OnRep_ServerClockState();
};
