// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Modules/EGA_AgyCliBackendModule.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Subsystems/WorldSubsystem.h"
#include "TimerManager.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "CB_EGATownDirectorWorldSubsystem.generated.h"

class AActor;
class APlayerController;
class ACB_EGAMicroTownSmartPropActor;
class ACB_EGATownNPCCharacter;
class UCB_EGAWorldEconomyPortAdapter;
class UCB_EGAWorldSovereigntyToolHandler;
class UEGA_HarnessWorldSubsystem;
class UEGA_ScenarioSimBackendModule;
class UUDSC_TimeWeatherComponent;
struct FEGA_CommitmentRow;
struct FEGA_EconomyStockQuery;
struct FEGA_PublicShopCatalogEntry;

/** Server-authoritative record of an unwitnessed theft from a town merchant's prop/stock. */
USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FCB_UnseenTheftRecord
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Economy")
	FName OwnerNPCId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Economy")
	FName PropId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Economy", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Economy")
	FString ItemDisplayName;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Economy")
	int32 MissingQty = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Economy")
	int32 DayStolen = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Economy")
	float HourStolen = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Economy")
	bool bDiscoveredByOwner = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Economy")
	int32 DayDiscovered = 0;
};

/**
 * 服务端权威 EGA 城镇生态导演子系统（OakhavenTown 独立模块）。
 * 只要世界中存在 ACB_EGATownNPCCharacter，自动驱动：
 * 1. SQLite 会话初始化与无 API Key 时的 ScenarioSim 自动保底挂载（析构时安全卸载防止跨图/PIE 泄漏）。
 * 2. 0.25s 周期性 5 级认知 LOD 调度与空间状态同步。
 * 3. LOD 2 零 Token 邻近八卦传播扫描。
 * 4. UDSC 跨日推进 -> EGA 夜间睡眠反刍（TomorrowAutonomousGoalTag，按真实玩家规范 SubjectKey 汇总）。
 * 5. 基于实时 UDSC 天气与昼夜时钟的居民日常作息（巡游/避雨/夜间归巢 + LOD 1 群体天气反应）。
 */
UCLASS()
class OAKHAVENTOWN_API UCB_EGATownDirectorWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UCB_EGATownDirectorWorldSubsystem* Get(const UObject* WorldContextObject);

	/** 返回给定世界是否为 EGA 微缩小镇（`L_EGA_MicroTown` 地图/包名匹配或存在 `ACB_EGAMicroTownDirectorActor`） */
	static bool IsMicroTownWorld(const UWorld* World);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** 注册/注销城镇 EGA 居民（由 ACB_EGATownNPCCharacter BeginPlay/EndPlay 自动调用） */
	void RegisterTownNPC(ACB_EGATownNPCCharacter* TownNPC);
	void UnregisterTownNPC(ACB_EGATownNPCCharacter* TownNPC);

	/** 配置是否在 CloudEndpoint.ApiBaseUrl 为空时挂载 ScenarioSim 离线模拟器 */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EmbodiedAgent")
	void EnsureBackendReady(bool bAllowOfflineScenarioSimFallback = true);

	/** 一键启用或卸载本机隔离 `agy.exe` CLI 后端（配合 `EGA.UseAgyCli [1|0]` 控制台命令在 PIE 中随时切换） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EmbodiedAgent")
	bool SetUseLocalAgyCliBackend(bool bEnable, const FString& OptionalModel = TEXT(""), const FString& OptionalEffort = TEXT(""));

	/** 手动冲刷由本子系统托管的 `agy.exe` 临时会话清理队列 */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EmbodiedAgent")
	int32 CleanupManagedAgyCliEphemeralConversations();

	/** 返回当前由本子系统托管的本机 `UEGA_AgyCliBackendModule`（供设置面板/控制台实时读取模型与切换） */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	UEGA_AgyCliBackendModule* GetManagedAgyCliBackend() const { return ManagedAgyCliBackend; }

	/** 动态切换本机 `agy` 后端的模型与思考强度并保存到本地用户配置（立即生效于下一轮 NPC 推理） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EmbodiedAgent")
	bool SetManagedAgyCliModelAndEffort(const FString& InModelId, const FString& InEffortLevel, bool bPersistToUserSettings = true);

	/** 是否正等待玩家在 PIE 启动配置面板点击“确认并进入体验”（期间暂挂自动 NPC LLM 启动推理，自动化测试永不阻塞） */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	bool IsAwaitingStartupBackendConfirmation() const { return bAwaitingStartupBackendConfirmation; }

	/** 返回当前已激活的 4 模式启动选择 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	EEGA_LLMBackendLaunchMode GetActiveLaunchMode() const { return ActiveLaunchPreferences.SelectedMode; }

	/** 构建用于启动面板预填的非敏感偏好（优先当前会话选择，否则读取 GameUserSettings.ini + DeveloperSettings 默认值） */
	FEGA_PlayerLLMBackendPreferences GetInitialLaunchPreferences() const;

	/** 返回当前生效 LLM 后端的简短可读状态文案 */
	FString GetActiveBackendSummaryText() const;

	/** 懒创建/返回受管 `UEGA_AgyCliBackendModule`（不挂载推理池、不启动导演循环，供启动面板 Ping / 预热预览使用） */
	UEGA_AgyCliBackendModule* EnsureManagedAgyCliBackendInstance(bool bApplyCurrentPrefs = true);

	/**
	 * 统一应用 4 模式 LLM 启动/实时配置，绑定瞬态内存 API Key（严禁落盘），按需保存非敏感偏好至 GameUserSettings.ini，
	 * 并解除 PIE 启动闸门启动城镇导演循环。
	 */
	bool ApplyLaunchBackendConfiguration(
		const FEGA_PlayerLLMBackendPreferences& InPrefs,
		const FString& OptionalTransientApiKey,
		bool bPersistNonSecretPreferences,
		FString& OutFeedbackMessage);

	/** 当玩家直接跳过/关闭初始启动面板时，以安全零外呼的离线 ScenarioSim 模式解除启动闸门，确保城镇正常运转 */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EmbodiedAgent")
	void ConfirmStartupWithOfflineFallbackIfAwaiting();

	/** 返回当前世界中活跃的 EGA 城镇居民数量 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	int32 GetRegisteredTownNPCCount() const { return RegisteredNPCs.Num(); }

	// --------------------------------------------------------------------------------------------
	// UDSC 昼夜时钟控制（L_EGA_MicroTown 可观测时间流速、跳时与时间倍率）
	// --------------------------------------------------------------------------------------------

	/** 直接设置当前世界 UDSC 时刻（0.0 ~ 24.0 小时制，如 7.5 = 07:30，对应 `EGA.SetHour`） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Time")
	bool SetWorldHourOfDay(float TargetHourOfDay);

	/** 向前/向后跳过指定游戏小时数；跨过 24:00 时自动触发 UDSC 跨日与 EGA 夜间反刍（对应 `EGA.SkipHours`） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Time")
	bool SkipWorldHours(float DeltaHours);

	/** 动态调节 UDSC 时钟倍率（0 = 暂停，1 = 默认流速，对应 `EGA.TimeScale`） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Time")
	bool SetWorldTimeScale(float TimeScaleMultiplier);

	/** 配置微缩小镇每秒现实时间推进的游戏分钟数（默认 2.0 游戏分/秒 -> 30 秒推进 1 游戏小时） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Time")
	bool SetMicroTownMinutesPerRealSecond(float InMinutesPerRealSecond);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Time")
	float GetMicroTownMinutesPerRealSecond() const { return MicroTownMinutesPerRealSecond; }

	/** 将 0..24 小时制时刻映射为 6 阶段人类日常作息名称（与 EGA 自主反思阶段一致） */
	static FString DescribeDailyPhaseForHour(float HourOfDay, int32* OutPhaseIndex = nullptr);

	// --------------------------------------------------------------------------------------------
	// M3 微缩城镇硬约束供应链、债务账本、跨日承诺生命周期与 M4 永久死亡/偷窃目击权威 API
	// --------------------------------------------------------------------------------------------

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Economy")
	ACB_EGATownNPCCharacter* FindTownNPCById(FName NPCId) const;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Economy")
	ACB_EGAMicroTownSmartPropActor* FindSmartPropByObjectId(FName ObjectId) const;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Economy")
	bool IsNPCOrShopPermanentlyHalted(FName NPCOrLocationId) const;

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Economy")
	bool ProcessGarrickMorningRestock(int32 CurrentDay, float CurrentHour, const FString& WeatherSummary);

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Economy")
	bool TryMerchantPurchaseForNPC(
		ACB_EGATownNPCCharacter* Buyer,
		ACB_EGATownNPCCharacter* Seller,
		UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
		int32 Quantity,
		int32 UnitPriceCoins,
		FName HeldVisualId);

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Economy")
	bool ProcessTomTavernCookingCycle();

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Economy")
	bool ProcessOrinForgeCraftingCycle();

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Economy")
	bool ProcessVillagerMealOrCredit(ACB_EGATownNPCCharacter* Diner, int32 CurrentDay);

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Economy")
	int32 ProcessOverdueDebtCollections(int32 CurrentDay);

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Commitments")
	bool CreateValidatedCommitment(const FEGA_CommitmentProposal& Proposal, FString& OutCommitmentId, FString& OutRejectionReason);

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Commitments")
	bool TryFulfillPlayerCommitment(const FString& CommitmentId, APlayerController* PlayerController, FString& OutOutcomeMessage);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Commitments")
	bool FindOpenCraftOrderCommitment(FName PromisorId, FName PromiseeKey, FEGA_CommitmentRow& OutCommitment) const;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Commitments")
	bool FindOpenCraftOrderForPlayer(FName PromisorId, const AActor* PlayerOrPC, FEGA_CommitmentRow& OutCommitment) const;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Commitments")
	UCB_EGAWorldSovereigntyToolHandler* GetWorldSovereigntyToolHandler() const { return WorldSovereigntyToolHandler; }

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Economy")
	void NotifyVillagerPermanentlyDeceased(FName NPCId, AActor* KillerActor, const FVector& DeathLocation);

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Economy")
	void RecordUnseenTheft(
		FName OwnerNPCId,
		FName PropId,
		UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
		const FString& ItemDisplayName,
		int32 MissingQty = 1,
		bool bAlsoDeductOwnerShopInventory = true);

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Economy")
	int32 AuditAllUnseenTheftsOnDawn();

	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Economy")
	int32 AuditUnseenTheftsForOwner(FName OwnerNPCId, bool bForceEvenIfSleeping = false);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Economy")
	FString GetDiscoveredTheftAuditSummary(FName OwnerNPCId) const;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Economy")
	int32 GetPendingUnseenTheftCount(FName OwnerNPCId = NAME_None) const;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Economy")
	float GetCurrentMarketPriceMultiplier() const { return CurrentMarketPriceMultiplier; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Economy")
	bool IsGarrickRestockDelayedByRain() const { return bGarrickRestockDelayedByRain; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Economy")
	int32 GetLastGarrickRestockDay() const { return LastGarrickRestockDay; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Emergent")
	int32 GetTotalPeerFollowUpActionsExecuted() const { return TotalPeerFollowUpActionsExecuted; }

	// --------------------------------------------------------------------------------------------
	// EGA v3 Pillar 1 & 4: Data-Driven SimGAS Initial Social Seeding & Embodied Physical Execution
	// --------------------------------------------------------------------------------------------

	/** Idempotently seeds `InitialSocialEdges` from `TownNPC`'s runtime CharacterCard into `USGAS_SocialGraphSubsystem`. */
	int32 SeedCharacterCardInitialSocialEdges(ACB_EGATownNPCCharacter* TownNPC);

	/**
	 * Embodied `WalkAndTalkToEntity`: if `Speaker` is within `<=350cm` of `Target`, immediately launches unified
	 * Interactive ReAct `StartMultiTurnNPCDialogue`; otherwise enqueues a real physical `MoveTo` and launches upon arrival.
	 */
	bool ExecuteEmbodiedWalkAndTalkToEntity(
		FName SpeakerNPCId,
		FName TargetNPCId,
		const FString& Topic,
		FName TalkMode = TEXT("chat"),
		int32 RequestedMaxTurns = 4);

	/**
	 * Embodied `AttemptTakeOwnedItem`: enforces strict `<=350cm` physical proximity (zero teleport stealing).
	 * If already within reach, executes real `TryConsumeStockAuthoritative(..., bIsTheft=true)` immediately;
	 * otherwise enqueues a sneaking `MoveTo` and executes upon arrival within reach.
	 */
	bool ExecuteEmbodiedTakeOwnedItem(
		FName ThiefNPCId,
		FName TargetPropId,
		bool& bOutExecutedImmediately);

	/** Embodied `AdjustShopPrice`: validates living merchant shop ownership and mutates live dynamic shop prices. */
	bool ExecuteEmbodiedAdjustShopPrice(
		FName MerchantNPCId,
		const FGameplayTag& ItemTag,
		int32 NewPriceCoins,
		const FString& Reason);

	/** Returns the number of queued embodied arrival tasks awaiting physical `MoveTo` completion. */
	int32 GetPendingEmbodiedArrivalTaskCount() const { return PendingEmbodiedArrivalTasks.Num(); }

	// --------------------------------------------------------------------------------------------
	// EGA v4 Player↔NPC Parity (`KnockedOut` Ignition, `public_shop_catalog`, `inv_loot_body`, `law_confiscate_or_fine`)
	// --------------------------------------------------------------------------------------------

	/** Broadcasts in-place Player `KnockedOut` perception & `MotivationIgnition` to awake nearby MicroTown NPCs. */
	void NotifyPlayerKnockedOutInTown(AActor* KnockedOutPlayer, AActor* InstigatorActor);

	/** Appends open front-of-house public stock/prices (both merchant NI inventory and open SmartProp shelves; excludes private backroom). */
	bool QueryMerchantPublicShopCatalog(const AActor* MerchantActor, TArray<FEGA_PublicShopCatalogEntry>& InOutCatalog) const;

	/** Telemetry counter of authoritative unconscious/corpse body loot events observed in this world. */
	int32 GetTotalUnconsciousBodyLootEvents() const { return TotalUnconsciousBodyLootEvents; }

	/** Telemetry counter of authoritative Guard fine/confiscation settlements observed in this world. */
	int32 GetTotalLawConfiscationEvents() const { return TotalLawConfiscationEvents; }

	// --------------------------------------------------------------------------------------------
	// EGA v4.1 Public Town Notice Board (`TownNoticeBoard_01`), Bottom-Up Quest Ignition & Interrogation
	// --------------------------------------------------------------------------------------------

	/** Finds the physical public Town Notice Board SmartProp (`TownNoticeBoard_01`, alias `GuardPost_Watch_01`, or `IsTownNoticeBoardProp()`). */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|NoticeBoard")
	ACB_EGAMicroTownSmartPropActor* FindTownNoticeBoardActor(FName OptionalBoardId = NAME_None) const;

	/** Resolves world coordinates and canonical BoardId of the public Town Notice Board. */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|NoticeBoard")
	bool ResolveTownNoticeBoardLocation(FName OptionalBoardId, FVector& OutWorldLocation, FName& OutCanonicalBoardId) const;

	/** Bottom-up MotivationIgnition ("NoticeBoardUpdated") notifying nearby awake idle/gold-seeking NPCs when a public quest or bounty is posted. */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|NoticeBoard")
	int32 NotifyNoticeBoardQuestPublishedInTown(
		const FGuid& DynamicQuestId,
		FName BoardId,
		FName IssuerEntityId,
		bool bIssuerIsPlayer,
		bool bIsOfficialTownBounty,
		int32 PromisedRewardGold,
		const FString& Title);

	/** Telemetry counter of bottom-up Notice Board quest publication ignitions observed in this world. */
	int32 GetTotalNoticeBoardIgnitions() const { return TotalNoticeBoardIgnitions; }

	/** Telemetry counter of authoritative Guard `sdq_guard_force_interrogate` sessions observed in this world. */
	int32 GetTotalGuardInterrogations() const { return TotalGuardInterrogations; }

private:
	enum class EPendingEmbodiedTaskKind : uint8
	{
		WalkAndTalkToEntity = 0,
		TakeOwnedItem = 1
	};

	struct FPendingEmbodiedArrivalTask
	{
		EPendingEmbodiedTaskKind Kind = EPendingEmbodiedTaskKind::WalkAndTalkToEntity;
		FName ActorNPCId = NAME_None;
		FName TargetId = NAME_None;
		FString Topic;
		FName TalkMode = TEXT("chat");
		int32 RequestedMaxTurns = 4;
		double CreatedWorldSeconds = 0.0;
		double TimeoutSeconds = 30.0;
	};

	static constexpr float EmbodiedInteractionProximityCm = 350.0f;

	void TickPendingEmbodiedArrivalTasks();
	UUDSC_TimeWeatherComponent* ResolveAuthoritativeTimeWeatherComponent() const;
	void ConfigureMicroTownUDSCClockIfNeeded(bool bResetToMorningStart);
	void UnbindMicroTownClockStopDelegate();
	void HandleMicroTownClockStopReached(const struct FUDSC_TimeWeatherState& State);
	void SetMicroTownStartupClockPaused(bool bPaused);
	bool ShouldDeferStartupUntilPlayerConfirms(const UWorld& InWorld) const;
	void ReleaseStartupGateAndStartDirectorIfNeeded();
	void StartDirectorLoopIfNeeded();
	void StopDirectorLoop();
	void TickDirector();
	void TickCognitiveLODAndSpatialSync();
	void TickProximityGossip(int32 CurrentDay);
	void TickWeatherAndDailySchedule(float HourOfDay, const FString& WeatherSummary, bool bIsNight);
	void TickTownEconomyAndCommitments(int32 CurrentDay, float HourOfDay, const FString& WeatherSummary);
	void EnsurePeerDialogueFollowUpBound();
	void UnbindPeerDialogueFollowUp();
	void HandlePeerDialogueFollowUpAction(
		FName SpeakerNPCId,
		FName ListenerNPCId,
		const FString& FollowUpAction,
		const FString& TargetId,
		const FString& Topic);
	void EnqueueNextPatrolRoutine(ACB_EGATownNPCCharacter* NPC);
	void EnqueueShelterRoutine(ACB_EGATownNPCCharacter* NPC, const FString& ReasonActionName);
	void HandleGlobalDayAdvanced(int32 DaysAdvanced, FName SeasonId, bool bIsRainyWeather);
	static bool IsBadWeatherSummary(const FString& WeatherSummary);

	bool IsWorldAuthoritative() const;
	FName ResolveNPCIdForActor(const ACB_EGATownNPCCharacter* NPC) const;
	FName ResolveActorSubjectKey(const AActor* Actor) const;
	void ResolveCurrentDayAndHour(int32& OutDay, float& OutHour) const;
	void SyncNPCWalletToAgentVitalNeeds(ACB_EGATownNPCCharacter* NPC) const;
	bool HasActiveCraftOrderForPromisor(FName PromisorId) const;
	void BindTownNPCEscalationDelegates(ACB_EGATownNPCCharacter* TownNPC);
	void UnbindTownNPCEscalationDelegates(ACB_EGATownNPCCharacter* TownNPC);
	void BindSmartPropStockDelegate(ACB_EGAMicroTownSmartPropActor* Prop);
	void BindAllSmartPropStockDelegates();
	void UnbindAllSmartPropStockDelegates();
	void BindWorldEconomyPortCallbacks();
	void UnbindWorldEconomyPortCallbacks();
	void EnsureWorldSovereigntyToolHandlerRegistered();
	void BindV4HostParityDelegates();
	void UnbindV4HostParityDelegates();
	void HandlePlayerKnockedOutGlobal(UWorld* InWorld, AActor* KnockedOutPlayer, AActor* InstigatorActor);
	void HandlePublicShopCatalogQuery(const AActor* MerchantActor, TArray<FEGA_PublicShopCatalogEntry>& InOutCatalog) const;
	void HandleDomainBodyLooted(
		UWorld* InWorld,
		AActor* LooterActor,
		AActor* DownedTargetActor,
		int32 LootedGold,
		const FString& LootedItemSummary,
		bool bWitnessed);
	void HandleDomainLawConfiscateOrFine(
		UWorld* InWorld,
		AActor* GuardActor,
		AActor* SuspectActor,
		int32 CollectedFineGold,
		int32 ConfiscatedItemCount,
		bool bHostilityCleared);
	void HandleResolveNoticeBoardActor(
		UWorld* InWorld,
		FName RequestedBoardId,
		AActor*& InOutBoardActor,
		FName& InOutCanonicalBoardId) const;
	void HandleNoticeBoardDynamicQuestPublished(
		UWorld* InWorld,
		FGuid DynamicQuestId,
		FName BoardId,
		FName IssuerEntityId,
		bool bIssuerIsPlayer,
		bool bIsOfficialTownBounty,
		int32 PromisedRewardGold,
		const FString& Title);
	void HandleGuardInterrogationStarted(
		UWorld* InWorld,
		AActor* GuardActor,
		AActor* TargetActor,
		const FString& OpeningLine,
		int32 DemandedFineGold);
	void HandleDoorOrContainerOperate(
		UWorld* InWorld,
		AActor* CallerActor,
		FName CallerEntityId,
		AActor* TargetActor,
		FName TargetObjectId,
		FName Operation,
		struct FCB_EGADoorOperationResult& InOutResult);
	void HandleMerchantStockChanged(
		UWorld* InWorld,
		AActor* MerchantActor,
		FName MerchantEntityId,
		FGameplayTag ItemTag);
	void HandleWorldActorSpawned(AActor* SpawnedActor);
	void HandleNPCIncapacitated(AActor* NPC, EEGA_CombatIncapacitationState NewState, AActor* Instigator);
	void HandleNPCWarningCallout(AActor* NPC, AActor* TargetPlayer, const FString& WarningLine);
	void HandleSmartPropStockMutated(ACB_EGAMicroTownSmartPropActor* Prop, int32 NewStock, int32 MaxStock, AActor* ConsumerActor, bool bIsTheft);
	bool HandleEconomyQueryStationStock(FName StationId, FName ItemId, FEGA_EconomyStockQuery& OutStock) const;
	bool HandleEconomyConsumeStationStock(FName StationId, FName ItemId, int32 Quantity, AActor* ConsumerActor);
	bool HandleEconomyProduceStationStock(FName StationId, FName ItemId, int32 Quantity, AActor* ProducerActor);
	bool HandleEconomyCheckShopClosed(FName ShopLocationOrNPCId) const;

	TArray<TWeakObjectPtr<ACB_EGATownNPCCharacter>> RegisteredNPCs;
	TMap<TWeakObjectPtr<ACB_EGATownNPCCharacter>, int32> PatrolCursorByNPC;
	TMap<TWeakObjectPtr<ACB_EGATownNPCCharacter>, double> NextRoutineWorldTimeByNPC;
	TMap<TWeakObjectPtr<ACB_EGATownNPCCharacter>, FDelegateHandle> NPCIncapacitatedHandles;
	TMap<TWeakObjectPtr<ACB_EGATownNPCCharacter>, FDelegateHandle> NPCWarningCalloutHandles;
	TMap<TWeakObjectPtr<ACB_EGAMicroTownSmartPropActor>, FDelegateHandle> SmartPropStockHandles;
	TWeakObjectPtr<UCB_EGAWorldEconomyPortAdapter> BoundEconomyAdapter;
	TWeakObjectPtr<UEGA_HarnessWorldSubsystem> BoundHarnessForFollowUp;
	FDelegateHandle ActorSpawnedHandle;
	FDelegateHandle UnseenTheftReportedHandle;
	FDelegateHandle PeerDialogueFollowUpHandle;
	FDelegateHandle PlayerKnockedOutGlobalHandle;
	FDelegateHandle PublicShopCatalogQueryHandle;
	FDelegateHandle DomainBodyLootedHandle;
	FDelegateHandle DomainLawConfiscateHandle;
	FDelegateHandle NoticeBoardQuestPublishedHandle;
	FDelegateHandle GuardInterrogationStartedHandle;
	FDelegateHandle ResolveNoticeBoardActorHandle;
	FDelegateHandle DoorOrContainerOperateHandle;
	FDelegateHandle MerchantStockChangedHandle;
	TWeakObjectPtr<UUDSC_TimeWeatherComponent> BoundClockTimeWeatherComp;
	FDelegateHandle ClockStopReachedHandle;
	bool bAdvancingMicroTownDay = false;

	int32 TotalPeerFollowUpActionsExecuted = 0;
	int32 TotalUnconsciousBodyLootEvents = 0;
	int32 TotalLawConfiscationEvents = 0;
	int32 TotalNoticeBoardIgnitions = 0;
	int32 TotalGuardInterrogations = 0;

	TSet<FName> PermanentlyDeceasedNPCIds;
	int32 LastGarrickRestockDay = 0;
	bool bGarrickRestockDelayedByRain = false;
	float CurrentMarketPriceMultiplier = 1.0f;
	double LastEconomyTickWorldSeconds = 0.0;
	double LastProductionCycleWorldSeconds = -100.0;
	int32 LastRainDelayBarkDay = 0;
	int32 DebtSequenceCounter = 0;
	double LastTomShortageBarkWorldSeconds = -100.0;
	double LastOrinShortageBarkWorldSeconds = -100.0;

	TArray<FCB_UnseenTheftRecord> PendingUnseenThefts;
	TMap<FName, FString> DiscoveredTheftSummaries;
	TArray<FPendingEmbodiedArrivalTask> PendingEmbodiedArrivalTasks;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_ScenarioSimBackendModule> FallbackScenarioSimBackend = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_AgyCliBackendModule> ManagedAgyCliBackend = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCB_EGAWorldSovereigntyToolHandler> WorldSovereigntyToolHandler = nullptr;

	FTimerHandle DirectorTimerHandle;
	FDelegateHandle DayAdvancedHandle;
	double LastGossipTickWorldSeconds = -100.0;
	double LastWeatherBatchWorldSeconds = -100.0;
	bool bWasBadWeather = false;
	bool bWasNightRestHours = false;
	bool bMemorySessionEnsured = false;

	bool bAwaitingStartupBackendConfirmation = false;
	bool bHasAppliedDirectorConfigOverride = false;
	bool bModifiedRuntimeApiKeyOverride = false;
	bool bHasActiveLaunchPreferences = false;
	bool bMicroTownClockConfigured = false;
	float MicroTownStartTimeOfDayHHMM = 730.0f;
	float MicroTownClockStopTimeOfDayHHMM = 2400.0f;
	float MicroTownMinutesPerRealSecond = 2.0f;
	int32 LastLoggedDailyPhaseIndex = INDEX_NONE;
	FEGA_FeatureConfig CachedBaselineFeatureConfig;
	TOptional<FEGA_FeatureConfig> PriorRuntimeConfigOverride;
	FEGA_PlayerLLMBackendPreferences ActiveLaunchPreferences;
};
