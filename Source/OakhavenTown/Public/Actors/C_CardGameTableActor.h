// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Ports/EGA_CorePorts.h"
#include "Solvers/C_CardGameDDZMode.h"
#include "Solvers/MGC_BlackjackRules.h"
#include "Types/C_CardGameTypes.h"
#include "Types/MGC_BlackjackTypes.h"
#include "Types/MGC_CardTypes.h"
#include "C_CardGameTableActor.generated.h"

class APlayerController;
class UBoxComponent;
class UEGA_SmartObjectAffordanceComponent;
class UEI_InteractableComponent;
class UEI_InteractorComponent;
class UMaterialInterface;
class UNI_InventoryBaseComponent;
class USceneComponent;
class USmartObjectComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;
class UTexture2D;

DECLARE_MULTICAST_DELEGATE_OneParam(FC_OnCardTableStateUpdated, class AC_CardGameTableActor*);

/**
 * 仿《天国拯救2》风格的多卡牌玩法共享 3 席世界空间牌桌 SmartObject：
 * - 内置木箱/木桶/木桌主体与 3 把逐椅贴地的相对木椅（Seat 0 主位 / Seat 1 左对面 / Seat 2 右对面）及各席位坐姿/起身/眼位锚点；
 * - 严格写实按人数解锁玩法：
 *   * 1 人入座：等待酒馆牌友入座；
 *   * 2 人入座：自动解锁【二十一点（21点）】，直接与入座者对弈；
 *   * 3 人入座：同时解锁【二十一点】与【斗地主（3人 54张）】，选 21 点时可自由指定挑战左席或右席入座者；
 * - 支持任意「真人联机玩家 + 城镇 NPC」组合凑席，服务端权威驱动 NI 金币结算、斗地主 Owner-only 私密手牌与城镇 NPC 牌桌 AI；
 * - 客户端在桌面上实时演绎 3D 扑克牌滑入、底牌/暗牌翻转与黄铜筹码堆。
 */
UCLASS(BlueprintType, Blueprintable, ClassGroup = ("OakhavenTown"))
class OAKHAVENTOWN_API AC_CardGameTableActor
	: public AActor
	, public IEGA_SmartObjectStationPort
	, public IEGA_WorldInteractablePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxSeats = 3;

	AC_CardGameTableActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	// ~Begin IEGA_SmartObjectStationPort
	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override;
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override;
	virtual bool IsStationOccupied() const override;
	virtual AActor* GetStationOccupantActor() const override;
	virtual FGameplayTag GetStationSkillTag() const override { return FGameplayTag(); }
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;
	// ~End IEGA_SmartObjectStationPort

	// ~Begin IEGA_WorldInteractablePort
	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;
	// ~End IEGA_WorldInteractablePort

	/** 切换桌体外观（木箱/木桶/木桌）并自动对齐桌面高度与 3 把木椅位置及坡地贴地 */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|CardTable")
	void SetPropStyle(EC_CardTablePropStyle NewStyle);

	/** 服务端权威：玩家入座首个空闲席位（支持 1~3 名联机玩家同桌） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable")
	bool TrySeatPlayer(APlayerController* PlayerPC, FText& OutFailureReason);

	/** 服务端权威：玩家离座（牌局进行中离座按玩法规则安全结算/没收逃跑筹码） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable")
	bool TryLeaveTable(APlayerController* PlayerPC);

	/** 服务端权威：在非对局中切换桌面玩法（21点 / 斗地主；斗地主需 3 人齐席） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable")
	bool ServerSelectGameType(APlayerController* PlayerPC, EC_CardGameType NewGameType, FText& OutFailureReason);

	/** 服务端权威：3 人入座玩 21 点时自由指定挑战目标席位（左席或右席入座者） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable")
	bool ServerSelectBlackjackOpponentSeat(APlayerController* PlayerPC, int32 TargetSeatIndex, FText& OutFailureReason);

	/** 服务端权威（21点）：选择筹码档位押注并开始一局（严格校验目标对手在座与 NI 金币充足） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable")
	bool ServerPlaceBetAndDeal(APlayerController* PlayerPC, int32 BetAmount, FText& OutFailureReason);

	/** 服务端权威（通用）：从结算态回到下注/准备态（21点与斗地主共用） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable")
	bool ServerPrepareNextRound(APlayerController* PlayerPC, FText& OutFailureReason);

	/** 服务端权威（21点）：玩家要牌（Hit） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable")
	bool PlayerHit(AActor* PlayerActor);

	/** 服务端权威（21点）：玩家停牌（Stand）并进入庄家揭牌结算 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable")
	bool PlayerStand(AActor* PlayerActor);

	/** 服务端权威（21点）：玩家双倍下注（Double Down，严格校验额外 NI 金币充足） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable")
	bool PlayerDoubleDown(APlayerController* PlayerPC, FText& OutFailureReason);

	/** 服务端权威（斗地主）：选底分开局（需 3 人齐席且每名真人玩家持有至少 2 倍底分金币） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable|DDZ")
	bool ServerStartDDZMatch(APlayerController* PlayerPC, int32 BaseStake, FText& OutFailureReason);

	/** 服务端权威（斗地主）：叫地主（0=不叫，1..3=叫分） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable|DDZ")
	bool ServerDDZBid(APlayerController* PlayerPC, int32 BidScore, FText& OutFailureReason);

	/** 服务端权威（斗地主）：打出选中牌堆 ID */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable|DDZ")
	bool ServerDDZPlayCards(APlayerController* PlayerPC, const TArray<int32>& CardIds, FText& OutFailureReason);

	/** 服务端权威（斗地主）：本轮不出（Pass） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable|DDZ")
	bool ServerDDZPass(APlayerController* PlayerPC, FText& OutFailureReason);

	/** 兼容旧调用：按 MinBet 开启 21 点 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|CardTable")
	bool StartNewMatchAgainstNPC(AActor* PlayerActor);

	/** 3 席几何锚点查询（兼容原有 Seat 0/1 接口并扩展通用按 SeatIndex 查询） */
	FTransform GetSeatWorldTransform(int32 SeatIndex) const;
	FTransform GetSeatStandUpWorldTransform(int32 SeatIndex) const;
	FTransform ResolveBestSeatEntryWithSide(int32 SeatIndex, const AActor* RequestingPawn, int32& OutSideSign) const;
	FTransform ResolveBestSeatEntryWorldTransform(int32 SeatIndex, const AActor* RequestingPawn = nullptr) const;
	FTransform GetSeatCameraEyeWorldTransform(int32 SeatIndex) const;
	FVector GetSeatFaceFocusWorldLocation(int32 SeatIndex) const;

	FTransform GetPlayerSeatWorldTransform() const { return GetSeatWorldTransform(0); }
	FTransform GetPlayerStandUpWorldTransform() const { return GetSeatStandUpWorldTransform(0); }
	FTransform GetOpponentSeatWorldTransform() const { return GetSeatWorldTransform(FMath::Clamp(ReplicatedBlackjackOpponentSeat, 1, 2)); }
	FTransform GetPlayerCameraEyeWorldTransform() const { return GetSeatCameraEyeWorldTransform(0); }
	FVector GetTableSurfaceCenterWorldLocation() const;
	FVector GetOpponentFaceFocusWorldLocation() const;

	/** 席位拓扑与入座查询（多人视角：对任意本地席位 S，(S+1)%3 恒为左席、(S+2)%3 恒为右席） */
	static int32 GetLeftRelativeSeatIndex(int32 LocalSeatIndex) { return (LocalSeatIndex >= 0 && LocalSeatIndex < MaxSeats) ? ((LocalSeatIndex + 1) % MaxSeats) : 1; }
	static int32 GetRightRelativeSeatIndex(int32 LocalSeatIndex) { return (LocalSeatIndex >= 0 && LocalSeatIndex < MaxSeats) ? ((LocalSeatIndex + 2) % MaxSeats) : 2; }
	int32 GetSeatIndexForActor(const AActor* Actor) const;
	int32 GetOccupiedSeatCount() const;
	bool CanPlayBlackjack() const { return GetOccupiedSeatCount() >= 2; }
	bool CanPlayDouDiZhu() const { return GetOccupiedSeatCount() >= MaxSeats; }
	const TArray<FC_CardTableSeatState>& GetSeats() const { return ReplicatedSeats; }
	const FC_CardTableSeatState* GetSeatState(int32 SeatIndex) const { return ReplicatedSeats.IsValidIndex(SeatIndex) ? &ReplicatedSeats[SeatIndex] : nullptr; }

	/** 本地视觉控制：本地玩家入座时隐藏 3D 浮空调试字，保持沉浸感 */
	void SetLocalSeatedViewActive(bool bLocalSeated);

	/** 同步当前全部入座玩家与 NPC 的坐姿动画（服务端与所有客户端本地均可安全幂等调用） */
	void SyncSeatedVisualPostures();

	/** 只读状态查询（供 UI、相机与会话组件读取） */
	EC_CardGameType GetActiveGameType() const { return ReplicatedGameType; }
	EC_CardTableSessionPhase GetSessionPhase() const { return ReplicatedSessionPhase; }
	EC_CardRoundOutcome GetLastOutcome() const { return ReplicatedLastOutcome; }
	bool IsMatchActive() const { return bMatchActive; }
	bool HasSeatedOpponent() const { return bReplicatedHasOpponent; }
	int32 GetBlackjackOpponentSeatIndex() const { return ReplicatedBlackjackOpponentSeat; }
	int32 GetBlackjackPlayerSeatIndex() const { return ReplicatedBlackjackPlayerSeat; }
	const FString& GetOpponentDisplayName() const { return ReplicatedOpponentName; }
	int32 GetCurrentBet() const { return ReplicatedCurrentBet; }
	int32 GetLastNetGoldDelta() const { return ReplicatedLastNetGoldDelta; }
	int32 GetPlayerScore() const { return ReplicatedPlayerScore; }
	bool IsPlayerScoreSoft() const { return bReplicatedPlayerSoft; }
	int32 GetDealerVisibleScore() const { return ReplicatedDealerVisibleScore; }
	bool IsDealerScoreSoft() const { return bReplicatedDealerSoft; }
	bool CanPlayerDoubleDown() const { return bReplicatedCanDoubleDown; }
	int32 GetPlayerWins() const { return ReplicatedPlayerWins; }
	int32 GetOpponentWins() const { return ReplicatedOpponentWins; }
	int32 GetRoundCounter() const { return ReplicatedRoundCounter; }
	const TArray<int32>& GetBetTiers() const { return BetTiers; }
	const TArray<int32>& GetDDZStakeTiers() const { return DDZStakeTiers; }
	const FC_DDZPublicSnapshot& GetDDZPublicSnapshot() const { return ReplicatedDDZState; }
	APawn* GetSeatedPlayerPawn() const { return ReplicatedSeatedPlayerPawn.Get(); }
	AActor* GetSeatedOpponentActor() const { return ReplicatedSeatedOpponentActor.Get(); }

	/** 供客户端/自动化测试查询当前斗地主权威私有手牌（服务端有效） */
	bool BuildServerDDZPrivateHand(int32 SeatIndex, FC_DDZPrivateHandSnapshot& OutPrivate) const;

	/** 供客户端本地提示器/测试基于已有私有手牌与桌况生成斗地主合法出牌候选 */
	bool ComputeDDZHintCandidatesForLocalHand(
		int32 LocalSeatIndex,
		const FC_DDZPrivateHandSnapshot& PrivateHand,
		TArray<TArray<int32>>& OutCandidates) const;

	/** 解析玩家主背包组件（跳过建造背包，用于权威金币查询与扣返） */
	static UNI_InventoryBaseComponent* ResolvePlayerMainInventory(APlayerController* PlayerPC);

	/** 根据 FMGC_PlayingCard 解析对应的 Fab CardDeck / 大小王纹理路径 */
	static FString ResolveFabCardFaceTexturePath(const FMGC_PlayingCard& Card);
	static FString ResolveFabCardBackTexturePath();

	/** 状态刷新多播（各端 OnRep 或权威更新时广播） */
	FC_OnCardTableStateUpdated OnTableStateUpdated;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable")
	EC_CardTablePropStyle PropStyle = EC_CardTablePropStyle::WoodenBarrel;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable")
	FName TableId = TEXT("H12_FrontCardTable");

	/** 21点桌面底注（默认与 BetTiers 首档一致） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable", meta = (ClampMin = "1"))
	int32 MinBet = 10;

	/** 21点可选三档真实金币赌注 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable")
	TArray<int32> BetTiers = { 10, 25, 50 };

	/** 斗地主可选三档每倍底分金币（地主 ±2×底分×倍率，农民 ±1×底分×倍率） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|DDZ")
	TArray<int32> DDZStakeTiers = { 5, 10, 25 };

	/** 内置木椅网格体（默认 StylizedIsland SM_Stylized_Chair） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|Visual")
	TSoftObjectPtr<UStaticMesh> ChairMeshAsset;

	/** 木椅自身正面朝向的 Yaw 偏移（度），经 SM_Stylized_Chair 椅背顶点实测为 -90° */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|Visual")
	float ChairForwardYawOffsetDeg = -90.0f;

	/** 木桶/木箱牌桌：椅子中心距桌体边缘额外净空（cm），保证前移坐姿后膝盖与木桶留有舒适间距 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|SeatCalibration", meta = (ClampMin = "18.0", ClampMax = "65.0"))
	float BarrelChairClearanceCm = 36.0f;

	/** 长木桌牌桌：椅子中心距桌沿额外净空（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|SeatCalibration", meta = (ClampMin = "14.0", ClampMax = "55.0"))
	float WoodenTableChairClearanceCm = 28.0f;

	/** 坐姿锚点相对椅心沿朝桌方向的前移量（cm）：精确匹配 GASP Bench 统一落座骨盆偏移（-12cm），确保臀部稳坐椅面中前部、背部零穿木靠背且膝盖净空木桶桌 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|SeatCalibration", meta = (ClampMin = "14.0", ClampMax = "48.0"))
	float SeatForwardOffsetCm = 22.0f;

	/** 坐姿胶囊中心相对椅面高度的抬升补偿（cm），保证大腿不陷椅面且双脚稳踏地面 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|SeatCalibration", meta = (ClampMin = "38.0", ClampMax = "54.0"))
	float SeatCapsuleHeightOffsetCm = 44.5f;

	/** 椅前侧入座/起身安全入口锚点的侧向偏移（cm，需 > 椅半宽 28 + 玩家胶囊 36 = 64cm 以 100% 避开椅角与靠背）与前向偏移（cm，> 椅前缘 24cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|SeatCalibration", meta = (ClampMin = "40.0", ClampMax = "95.0"))
	float SeatEntrySideOffsetCm = 70.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|SeatCalibration", meta = (ClampMin = "0.0", ClampMax = "45.0"))
	float SeatEntryForwardOffsetCm = 28.0f;

	/** 扑克牌主材质（带 CardTexture 参数；为空时按默认路径加载） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|Visual")
	TSoftObjectPtr<UMaterialInterface> CardBaseMaterial;

	/** 单张扑克牌在桌面上的长×宽尺寸（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|Visual")
	FVector2D CardWorldSizeCm = FVector2D(15.0f, 10.5f);

	/** 21点庄家揭牌停顿演出时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|Visual", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float DealerRevealDelaySeconds = 0.65f;

	/** 斗地主城镇 NPC 思考/出牌停顿节拍（秒；自动化测试可置 0 立即推进） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable|DDZ", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float DDZBotThinkDelaySeconds = 0.85f;

	/** 旧字段保留兼容 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|CardTable", meta = (ClampMin = "200.0"))
	float AutoInviteNPCRadius = 1800.0f;

	/** 开局常驻保持入座的牌客/测试 NPC 引用（服务端 BeginPlay 自动锁定入座、播放坐姿动画并阻止离席） */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "OakhavenTown|CardTable|Resident")
	TArray<TObjectPtr<AActor>> PersistentSeatedNPCs;

protected:
	struct FC_AnimatedCardVisual
	{
		int32 CardInstanceId = 0;
		TObjectPtr<UStaticMeshComponent> MeshComp = nullptr;
		FVector StartPos = FVector::ZeroVector;
		FVector TargetPos = FVector::ZeroVector;
		FRotator StartRot = FRotator::ZeroRotator;
		FRotator TargetRot = FRotator::ZeroRotator;
		float DealAlpha = 1.0f;
		float FlipAlpha = 1.0f;
		bool bFaceUp = true;
		bool bPendingTextureSwap = false;
		FMGC_PlayingCard Card;
	};

	UFUNCTION()
	void OnRep_TableState();

	UFUNCTION()
	void HandlePrimaryInteract(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	UFUNCTION()
	void HandleStandInteract(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	void EnsureSeatArraysInitialized();
	void RefreshSeatSummaryAndCompatFields();
	void RefreshSessionPhaseAfterOccupancyChange();
	void ApplyPropStyleMeshAndSurface();
	void BuildDefaultShowcaseSpread();
	void SyncReplicatedSnapshotFromRules();
	void SyncDDZSnapshotAndPushPrivateHands();
	void PushPrivateDDZHandsToHumanSeats();
	void ScheduleDDZBotTurnIfNeeded();
	void ExecuteDDZBotTurn();
	void SettleDDZGoldAuthoritative();
	void AbortActiveDDZMatchDueToLeave(const FText& ReasonNotice);
	void RebuildTabletopCardsVisual();
	void RebuildBetChipVisuals();
	void RefreshPromptsAndStatusText();
	void CompleteDealerTurnAndSettle();
	void SettleEscrowedGoldAuthoritative();
	void RefundEscrowedGoldIfNeeded(const FText& ReasonNotice);
	void ApplyNPCSeatedPostureAtSeat(AActor* NPCActor, int32 SeatIndex, bool bSit);
	void ApplyActorSittingAnimation(AActor* TargetActor, bool bSit, int32 SeatIndex = 0) const;
	void ScheduleSeatedPostureEnsurePass();
	void SeatPersistentNPCsOnAuthority();
	FVector ComputeCardSlotLocalPosition(const FC_TabletopCardSlotState& Slot) const;
	FRotator ComputeCardSlotLocalRotation(const FC_TabletopCardSlotState& Slot) const;
	UStaticMeshComponent* CreateCardVisualMesh(const FVector& LocalPos, const FRotator& LocalRot, UTexture2D* CardTexture, const FName& CompName);
	void ApplyCardTextureToMesh(UStaticMeshComponent* CardComp, UTexture2D* CardTexture);
	void TickCardAnimations(float DeltaSeconds);
	FString ResolveActorDisplayName(AActor* Actor, int32 SeatIndex) const;
	APlayerController* GetSeatPlayerController(int32 SeatIndex) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> TableBaseMesh = nullptr;

	/** Seat 0 木椅（保留原名兼容已有地图实例） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> PlayerChairMesh = nullptr;

	/** Seat 1 木椅（左对面，保留原名兼容已有地图实例） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> OpponentChairMesh = nullptr;

	/** Seat 2 木椅（右对面，补齐 3 椅斗地主与 21 点自由挑对手） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> ThirdChairMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> PlayerSeatAnchor = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> PlayerStandAnchor = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> OpponentSeatAnchor = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> OpponentStandAnchor = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> ThirdSeatAnchor = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> ThirdStandAnchor = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> PlayerCameraAnchor = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> OpponentCameraAnchor = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> ThirdCameraAnchor = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USceneComponent> CardSurfaceRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UStaticMeshComponent> DrawDeckMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UTextRenderComponent> TableStatusText = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UBoxComponent> PrimaryInteractionBox = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UBoxComponent> StandInteractionBox = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> PrimaryInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEI_InteractableComponent> StandInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> SmartObjectAffordance = nullptr;

	// ── 共享 3 席与双玩法权威复制状态 ──

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	EC_CardGameType ReplicatedGameType = EC_CardGameType::Blackjack;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	TArray<FC_CardTableSeatState> ReplicatedSeats;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	int32 ReplicatedBlackjackPlayerSeat = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	int32 ReplicatedBlackjackOpponentSeat = 1;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	FC_DDZPublicSnapshot ReplicatedDDZState;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	bool bMatchActive = false;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	EMGC_BJPhase ReplicatedPhase = EMGC_BJPhase::Betting;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	EC_CardTableSessionPhase ReplicatedSessionPhase = EC_CardTableSessionPhase::Idle;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	EC_CardRoundOutcome ReplicatedLastOutcome = EC_CardRoundOutcome::None;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	TArray<FC_TabletopCardSlotState> ReplicatedTableCards;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	FString ReplicatedStatusBanner;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	FString ReplicatedOpponentName;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	bool bReplicatedHasOpponent = false;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	int32 ReplicatedRoundCounter = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	int32 ReplicatedCurrentBet = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	int32 ReplicatedLastNetGoldDelta = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	int32 ReplicatedPlayerScore = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	bool bReplicatedPlayerSoft = false;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	int32 ReplicatedDealerVisibleScore = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	bool bReplicatedDealerSoft = false;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	bool bReplicatedCanDoubleDown = false;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	int32 ReplicatedPlayerWins = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	int32 ReplicatedOpponentWins = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	TObjectPtr<APawn> ReplicatedSeatedPlayerPawn = nullptr;

	UPROPERTY(ReplicatedUsing = OnRep_TableState)
	TObjectPtr<AActor> ReplicatedSeatedOpponentActor = nullptr;

	// ── 服务端玩法引擎实例与非复制运行时缓存 ──

	FMGC_BlackjackState BlackjackRules;
	FC_CardGameDDZMode DDZMode;

	TWeakObjectPtr<APlayerController> SeatPlayerControllers[MaxSeats];
	TWeakObjectPtr<AActor> SeatOccupantActors[MaxSeats];
	TWeakObjectPtr<APlayerController> SeatedPlayerPC;
	TWeakObjectPtr<AActor> SeatedPlayer;
	TWeakObjectPtr<AActor> SeatedNPC;

	int32 EscrowedBetAmount = 0;
	int32 NextCardInstanceSerial = 1;
	TMap<int32, int32> DeckIndexToInstanceId;
	FTimerHandle DealerRevealTimerHandle;
	FTimerHandle DDZBotTurnTimerHandle;
	FTimerHandle SeatPostureRetryTimerHandle;
	FTimerHandle PersistentSeatInitTimerHandle;
	float CachedSurfaceLocalZ = 82.0f;
	float CachedChairOffsetX = 96.0f;
	TWeakObjectPtr<AActor> VisualSeatedSeatActors[MaxSeats];
	bool bLocalPlayerSeatedHere = false;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> SpawnedCardMeshes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> SpawnedChipMeshes;

	TArray<FC_AnimatedCardVisual> ActiveCardVisuals;
};
