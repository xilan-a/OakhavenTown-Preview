// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/Character.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Ports/OC_CodexDisplayableInterface.h"
#include "Types/EGA_CoreTypes.h"
#include "CB_EGATownNPCCharacter.generated.h"

class AActor;
class UAIPerceptionStimuliSourceComponent;
class UCCB_CombatComponent;
class UCCB_HitReactionComponent;
class UCCB_WeaponDefinition;
class UCB_CombatBridgeComponent;
class UCB_EGAAnimGenMotionAdapter;
class UCB_EGACombatEscalationComponent;
class UCB_EGADialogueInteractableComponent;
class UCB_EGATTSAudioComponent;
class UCB_GWMTrackableNPCComponent;
class UCB_InteractionMotionComponent;
class UCGAS_AbilitySystemComponent;
class UCGAS_CombatSet;
class UCGAS_MetaSet;
class UCGAS_ResourceSet;
class UCGAS_VitalSet;
class UEGA_AgentComponent;
class UEGA_CharacterCardDataAsset;
class UEGA_LorebookDataAsset;
class UEGA_SensoryTranscriberComponent;
class UEGA_SkillDataAsset;
class UGWM_MapPOIComponent;
class UNI_HeldItemVisualComponent;
class UNI_InventoryBaseComponent;
class UOC_CodexEntryData;
class USDQ_DialogueComponent;
class USDQ_PassiveDialogueComponent;
class USGAS_NPCComponent;
class USphereComponent;
class UStateTree;
class UWidgetComponent;
class SCB_EGANPCOverheadSlateWidget;
struct FEGA_PublicShopCatalogEntry;
struct FEGA_ReplicatedEmbodimentState;
struct FEGA_ReplicatedMotionStyleState;

/** Pre-authored real NormalInventory item entry seeded into a merchant NPC's hidden backroom stash. */
USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FCB_TownNPCBackroomItemSeed
{
	GENERATED_BODY()

	/** Real NormalInventory item tag seeded into this merchant's hidden backroom stash. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Economy", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	/** Hidden backroom item quantity (>= 1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Economy", meta = (ClampMin = "1"))
	int32 Quantity = 1;

	/** Optional custom buy price override when revealed into the front shop (0 = use item definition base price). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Economy", meta = (ClampMin = "0"))
	int32 CustomBuyPriceCoins = 0;
};

/**
 * 生产运行时级 EGA 城镇常驻居民角色（OakhavenTown 独立模块，可独立打包与多人联机同步）。
 * 构造内一次性装配：
 * - EGA 核心大脑（AgentComponent + SensoryTranscriber + AI Perception + AEGA_NPCAIController + ST_EGA_NPCMaster）
 * - ExampleInteraction 统一 F 键交互（CB_EGADialogueInteractableComponent + InteractionSphere）
 * - NormalInventory 真实随身/商铺库存与右手持物视觉（HeldItemVisualComponent）
 * - InteractionMotionComponent 平滑家具入座/卧床对齐
 * - CoreGAS 四大模块化属性集（VitalSet / ResourceSet / CombatSet / MetaSet）+ CoreCombat + CombatBridge + CombatEscalation 四阶冲突闭环
 * - SimpleDialogue_Quest 对话/被动对话组件（SDQDialogueComponent + SDQPassiveDialogueComponent）
 * - GeneralWorldMap 动态追踪 POI（世界地图/小地图实时移动图标）
 * - OmniCodex 图鉴展示接口（交互即解锁人物词条，按本地玩家子系统查询解锁态）
 * - 纯 Slate 屏幕空间头顶铭牌 + 实时流式气泡 + 情绪/状态徽章
 */
UCLASS(BlueprintType, Blueprintable)
class OAKHAVENTOWN_API ACB_EGATownNPCCharacter
	: public ACharacter
	, public IAbilitySystemInterface
	, public IGameplayTagAssetInterface
	, public IOC_CodexDisplayableInterface
{
	GENERATED_BODY()

public:
	ACB_EGATownNPCCharacter();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ~Begin IAbilitySystemInterface
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	// ~End IAbilitySystemInterface

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	// ~Begin IOC_CodexDisplayableInterface
	virtual const UOC_CodexEntryData* GetCodexEntryData_Implementation() const override { return CodexEntryData; }
	virtual bool IsEntryUnlocked_Implementation() const override;
	// ~End IOC_CodexDisplayableInterface

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	UEGA_AgentComponent* GetAgentComponent() const { return AgentComponent; }

	/** Returns the active runtime character card (transient v3 copy populated with schedule/drives/stations/relations). */
	const UEGA_CharacterCardDataAsset* GetEffectiveCharacterCard() const;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	UNI_InventoryBaseComponent* GetNPCInventoryComponent() const { return NPCInventoryComponent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	UNI_HeldItemVisualComponent* GetHeldItemVisualComponent() const { return HeldItemVisualComponent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	UCB_InteractionMotionComponent* GetInteractionMotionComponent() const { return InteractionMotionComponent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	UCCB_CombatComponent* GetCombatComponent() const { return CombatComponent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	UCCB_HitReactionComponent* GetHitReactionComponent() const { return HitReactionComponent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	USGAS_NPCComponent* GetSimGASComponent() const { return SimGASComponent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	UCB_CombatBridgeComponent* GetCombatBridgeComponent() const { return CombatBridgeComponent; }

	/** Formats authoritative SimGAS + CoreGAS + embodied physical state for Slot 6 `[SELF_EMBODIED_STATE]` prompt injection. */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|EmbodiedState")
	FString FormatSelfEmbodiedStateForPrompt(const AActor* Interlocutor = nullptr) const;

	/** Server-authoritative: synchronizes `SimGASComponent` runtime stats & tags from CoreGAS AttributeSets & EGA VitalNeeds. */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|EmbodiedState")
	void SyncSimGASFromCoreGASAndEGA();

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	UCB_EGACombatEscalationComponent* GetCombatEscalationComponent() const { return CombatEscalationComponent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	USDQ_DialogueComponent* GetSDQDialogueComponent() const { return SDQDialogueComponent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	USDQ_PassiveDialogueComponent* GetSDQPassiveDialogueComponent() const { return SDQPassiveDialogueComponent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	UCB_EGAAnimGenMotionAdapter* GetAnimGenMotionAdapter() const { return AnimGenMotionAdapter; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	bool IsPermanentlyDeceased() const { return bIsPermanentlyDeceased; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	int32 GetInitialMoneyCoins() const { return InitialMoneyCoins; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Economy")
	bool IsMerchantShopEnabled() const { return bEnableMerchantShop; }

	/** KCD2-style corpse / knocked-out body looting: disables paid shop, opens free NI container, loots carried coins, and runs witness crime detection. */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|Combat")
	bool LootCorpseOrUnconsciousBody(AActor* LooterActor, int32& OutLootedCoins, bool& OutWitnessedCrime);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Economy")
	int32 GetMaxDiscountPercent() const { return MaxDiscountPercent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Morality")
	bool AcceptsBribeContracts() const { return bAcceptsBribeContracts; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Morality")
	int32 GetMinBribeCoins() const { return MinBribeCoins; }

	const TArray<FCB_TownNPCBackroomItemSeed>& GetBackroomSeedItems() const { return BackroomSeedItems; }

	/** Server-authoritative: enables NormalInventory merchant shop rules and idempotently seeds pre-authored backroom stash. */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|Economy")
	void ConfigureMerchantShopAndBackroom();

	/**
	 * Builds the public front-of-house shop catalog visible to any customer (`inv_query_target(scope="public_shop_catalog")`).
	 * Excludes hidden backroom items (`BackroomSeedItems` / unrevealed backroom stock) and returns false if shop is disabled or closed.
	 */
	bool BuildPublicShopCatalog(TArray<FEGA_PublicShopCatalogEntry>& OutCatalog) const;

	/** Server-authoritative: executes an accepted bribe contract to sprint to TargetNPC, taunt, and initiate L2_UnarmedBrawl or L1 intimidate. */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|Combat")
	bool ExecuteBribeAssaultContract(AActor* TargetNPC, bool bIsAssault, const FString& TauntLine);

	/** 服务端权威：按活动/短名映射并同步右手持物视觉与 EGA Carrying 状态。 */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|Visual")
	void SyncHeldItemVisualForActivity(FName ActivityOrItemId);

	/** 服务端权威：驱动 InteractionMotionComponent 平滑落座/卧床对齐，并同步 EGA 姿态。 */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|Motion")
	bool BeginSmoothFurnitureAlignment(
		AActor* FurnitureActor,
		const FTransform& EntryTransform,
		const FTransform& SeatTransform,
		EEGA_NPCPosture TargetPosture);

	/** 服务端权威：结束家具平滑占用过渡并恢复 Standing 姿态。 */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|Motion")
	void EndSmoothFurnitureAlignment(const FTransform& ExitTransform);

	/** Ensures the character mesh uses AnimGenExample's UEFN mannequin & native AnimGen neural AnimInstance when applicable. */
	void EnsureAnimGenPresentationSetup();

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	FText GetEffectiveDisplayTitle() const;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	FText GetEffectiveRoleSubtitle() const { return RoleSubtitle; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	FLinearColor GetAccentColor() const { return NameplateAccentColor; }

	/** 服务端权威入口：先更新具身情绪/姿态复制状态，再通过不可靠多播播放纯表现头顶气泡 */
	void TriggerAmbientBark(const FString& BarkText, EEGA_FaceEmotion Emotion, EEGA_GestureIntent Gesture);

	/** 纯表现头顶台词气泡多播（不可靠通道，避免群体天气反应冲击可靠信道） */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_ShowAmbientBark(const FString& BarkText, EEGA_FaceEmotion Emotion, EEGA_GestureIntent Gesture);

	/** 将当前位置与角色卡元数据同步给 UEGA_HarnessWorldSubsystem */
	void SyncSpatialStateToHarness(bool bInActiveDialogue = false);

	/** 根据 5 级认知 LOD 调整 StateTree Tick 频率 */
	void ApplyCognitiveLODSettings(EEGA_CognitiveLOD NewLOD);

public:
	/** 唯一逻辑 NPC ID（留空时回退 CharacterCard->NpcId 或 Actor 名称） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PresentationMeta, Category = "TownNPC|Identity")
	FName NPCId = NAME_None;

	/** 显示在头顶铭牌、交互提示与对话面板上的角色名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PresentationMeta, Category = "TownNPC|Identity")
	FText DisplayTitle;

	/** 角色身份副标题（例如：橡木港铁匠铺 / 旅馆掌柜 / 城镇守卫） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PresentationMeta, Category = "TownNPC|Identity")
	FText RoleSubtitle;

	/** 铭牌与角色主题色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PresentationMeta, Category = "TownNPC|Identity")
	FLinearColor NameplateAccentColor = FLinearColor(0.95f, 0.75f, 0.32f, 1.0f);

	/** 关联的 SDQ NPC 标签（同步至 GWM 追踪与 SDQ 任务） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Identity", meta = (Categories = "NPC"))
	FGameplayTag NarrativeNPCTag;

	/** 关联的 OmniCodex 人物图鉴条目 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Identity")
	TObjectPtr<UOC_CodexEntryData> CodexEntryData = nullptr;

	/** 四层动态角色卡资产 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|EGA")
	TObjectPtr<UEGA_CharacterCardDataAsset> CharacterCard = nullptr;

	/** 城镇共享 Lorebook 世界观书 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|EGA")
	TObjectPtr<UEGA_LorebookDataAsset> Lorebook = nullptr;

	/** 常驻内置技能资产 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|EGA")
	TArray<TObjectPtr<UEGA_SkillDataAsset>> InnateSkills;

	/** 可由 System 1 动态热挂载的候选技能资产 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|EGA")
	TArray<TObjectPtr<UEGA_SkillDataAsset>> DynamicSkillCandidates;

	/** 默认地理区域标签 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|EGA", meta = (Categories = "EGA.Location"))
	FGameplayTag InitialLocationTag;

	/** 初始认知权限标签（防剧透掩码） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|EGA", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer InitialKnowledgeTags;

	/** 默认 StateTree 资产（默认指向 /EmbodiedGameAgent/AI/ST_EGA_NPCMaster） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|EGA")
	TSoftObjectPtr<UStateTree> DefaultStateTreeAsset;

	/** 分配的常驻工位 Actor（实现 IEGA_SmartObjectStationPort；留空则作为自由巡游居民） */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "TownNPC|Schedule")
	TObjectPtr<AActor> AssignedWorkStation = nullptr;

	/** 白天自由巡游/办事途经的地标锚点列表（例如 Plaza -> Tavern -> Bridge -> Market） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Schedule", meta = (Categories = "EGA.Location"))
	TArray<FGameplayTag> DaytimePatrolLocations;

	/** 夜间休息或雨雪天躲雨返回的室内/据点锚点标签 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Schedule", meta = (Categories = "EGA.Location"))
	FGameplayTag ShelterOrHomeLocationTag;

	/** 雨雪恶劣天气时是否自动前往室内避雨 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Schedule")
	bool bSeeksShelterInBadWeather = true;

	/** 快捷对话建议按钮（显示在 EGA 对话面板底部，方便一键体验角色特色） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Dialogue")
	TArray<FString> SuggestedPlayerPrompts;

	/** 开局注入到 NPC 真实 NormalInventory 背包中的货物（供 EGA 交易/赠与主权校验） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Inventory", meta = (Categories = "GameItems"))
	TMap<FGameplayTag, int32> StartingInventoryItems;

	/** EGA 技能短名（如 Ale_Mug / Iron_Shield）到真实 GameItems.* 标签的映射别名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Inventory", meta = (Categories = "GameItems"))
	TMap<FName, FGameplayTag> SymbolicItemTagAliases;

	/** 可选开局预埋的一条高重要性记忆（使 NPC 开场即可互相八卦与向玩家讲述城镇故事） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Memory")
	FString InitialSeedMemorySummary;

	/** 预埋记忆的重要性权重（>= 60 可触发自然八卦传播） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float InitialSeedMemoryImportance = 72.0f;

	/** True to automatically apply AnimGenExample UEFN Mannequin + native `UCB_EGAAnimGenAnimInstance` when no custom Blueprint AnimBP is assigned. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TownNPC|Animation")
	bool bUseAnimGenPresentation = true;

	/** Selects female AnimGen locomotion/posture style baseline (`NeutralFemale` / `ElderlyFemale`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PresentationMeta, Category = "TownNPC|Animation")
	bool bFemalePresentation = false;

	/** Optional explicit trained `AGC_AnimGenNPC` style tag override (leave None for automatic EGA Archetype + Mood style resolution). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PresentationMeta, Category = "TownNPC|Animation")
	FName AnimGenStyleTagOverride = NAME_None;

	/** 开局注入到 NPC 随身背包的初始金币数（仅当背包金币为 0 时注入） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Economy", meta = (ClampMin = "0"))
	int32 InitialMoneyCoins = 40;

	/** Enables native NormalInventory merchant shop mode (openable via shop props or LLM OpenMerchantShop). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Economy")
	bool bEnableMerchantShop = false;

	/** Hard server-enforced ceiling (%) on player haggling discounts (0 = fixed price; e.g. Garrick 25, Tom 20, Orin 15). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Economy", meta = (ClampMin = "0", ClampMax = "50"))
	int32 MaxDiscountPercent = 0;

	/** Whether this NPC's morality allows accepting player bribes to assault/intimidate another villager. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Morality")
	bool bAcceptsBribeContracts = false;

	/** Minimum real gold coins required before this NPC will consider a bribe contract. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Morality", meta = (ClampMin = "0"))
	int32 MinBribeCoins = 20;

	/** Pre-authored hidden backroom stash seeded into `NPCInventoryComponent` on BeginPlay (zero runtime conjuration). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Economy")
	TArray<FCB_TownNPCBackroomItemSeed> BackroomSeedItems;

	/** 角色致死武装战斗时拔出的武器定义（L3_LethalArmed） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Combat")
	TSoftObjectPtr<UCCB_WeaponDefinition> RoleLethalWeaponAsset;

	/** 是否为城镇守卫（响应平民报警并参与致死武装执法） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Combat")
	bool bRoleIsTownGuard = false;

	/** 是否允许在 L3 冲突中拔出致死武器迎战 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Combat")
	bool bRoleCanFightLethally = false;

	/** 初始最大生命值（写入 UCGAS_VitalSet） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Combat", meta = (ClampMin = "10.0"))
	float InitialMaxHealth = 100.0f;

	/** 初始最大耐力值（写入 UCGAS_ResourceSet） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Combat", meta = (ClampMin = "10.0"))
	float InitialMaxStamina = 100.0f;

	/** 复制标记：角色是否已在致死战斗中永久死亡（客户端同步更新铭牌与碰撞） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PresentationMeta, Category = "OakhavenTown|EGA|Combat")
	bool bIsPermanentlyDeceased = false;

protected:
	UFUNCTION()
	void OnRep_PresentationMeta();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UEGA_AgentComponent> AgentComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UEGA_SensoryTranscriberComponent> SensoryTranscriberComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UAIPerceptionStimuliSourceComponent> PerceptionStimuliSource = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<USphereComponent> InteractionSphere = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCB_EGADialogueInteractableComponent> DialogueInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UGWM_MapPOIComponent> MapPOIComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCB_GWMTrackableNPCComponent> TrackableNPCComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UNI_InventoryBaseComponent> NPCInventoryComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UNI_HeldItemVisualComponent> HeldItemVisualComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCB_InteractionMotionComponent> InteractionMotionComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCGAS_AbilitySystemComponent> AbilitySystemComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCGAS_VitalSet> VitalSet = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCGAS_ResourceSet> ResourceSet = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCGAS_CombatSet> CombatSet = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCGAS_MetaSet> MetaSet = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<USGAS_NPCComponent> SimGASComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCCB_CombatComponent> CombatComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCCB_HitReactionComponent> HitReactionComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCB_CombatBridgeComponent> CombatBridgeComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCB_EGACombatEscalationComponent> CombatEscalationComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<USDQ_DialogueComponent> SDQDialogueComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<USDQ_PassiveDialogueComponent> SDQPassiveDialogueComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UWidgetComponent> OverheadWidgetComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCB_EGAAnimGenMotionAdapter> AnimGenMotionAdapter = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TownNPC|Components")
	TObjectPtr<UCB_EGATTSAudioComponent> TTSAudioComponent = nullptr;

private:
	void RefreshPresentationMeta();
	void SetupOverheadSlateWidget();
	void RefreshOverheadWidgetState();
	void SyncMovementGaitSpeed(const FEGA_ReplicatedMotionStyleState& MotionStyleState);
	void HandleSpeechSentenceReceived(const FString& SentenceText, EEGA_FaceEmotion Emotion, uint32 TurnSequence);
	void HandleEmbodimentUpdated(const FEGA_ReplicatedEmbodimentState& EmbodimentState);
	void HandleMotionStyleUpdated(const FEGA_ReplicatedMotionStyleState& MotionStyleState);
	void HandlePostureUpdated(EEGA_NPCPosture NewPosture, FName ActiveSmartObjectId);
	void HandleDialogueInterrupted(EEGA_InterruptionSeverity Severity, const FString& StimulusSummary);
	void HandleCombatEscalationChanged(AActor* NPC, EEGA_CombatEscalationLevel OldLevel, EEGA_CombatEscalationLevel NewLevel, AActor* Opponent);
	void HandleNPCIncapacitated(AActor* NPC, EEGA_CombatIncapacitationState NewState, AActor* InInstigator);
	void SyncCorpseInteractionSphereToRagdoll();
	void TickNavigationStuckWatchdog();
	void TickBribeAssaultContract();
	void ExecuteBribeConfrontationNow(AActor* TargetNPC);
	void FlushCoalescedTurnTTS();
	void ClearExpiredSpeechBubble();
	void ApplyMicroTownV3CharacterCardData();

	TWeakObjectPtr<UEGA_CharacterCardDataAsset> RuntimeCharacterCard;
	TSharedPtr<SCB_EGANPCOverheadSlateWidget> OverheadSlateWidget;
	FDelegateHandle SpeechDelegateHandle;
	FDelegateHandle EmbodimentDelegateHandle;
	FDelegateHandle MotionStyleDelegateHandle;
	FDelegateHandle PostureDelegateHandle;
	FDelegateHandle DialogueInterruptedDelegateHandle;
	FDelegateHandle EscalationChangedDelegateHandle;
	FDelegateHandle IncapacitatedDelegateHandle;
	FDelegateHandle SimGASHealthSyncHandle;
	FTimerHandle BubbleClearTimerHandle;
	FTimerHandle PendingTurnTTSTimerHandle;
	FTimerHandle NavStuckWatchdogTimerHandle;
	FTimerHandle BribeContractTickTimerHandle;
	FTimerHandle CorpseInteractionSyncTimerHandle;
	FVector NavStuckAnchorLocation = FVector::ZeroVector;
	float NavStuckAccumSeconds = 0.0f;
	float NavStuckReportCooldownSec = 0.0f;
	FString ActiveBubbleText;
	uint32 ActiveSpeechBubbleTurnSequence = 0;
	FString CoalescedTurnSpeechText;
	EEGA_FaceEmotion PendingTurnTTSEmotion = EEGA_FaceEmotion::Neutral;
	bool bBackroomSeeded = false;
	TWeakObjectPtr<AActor> ActiveBribeContractTarget;
	bool bActiveBribeContractIsAssault = true;
	FString ActiveBribeContractTaunt;
	float BribeContractElapsedSec = 0.0f;
	bool bBribeConfrontationTriggered = false;
	FName LastSyncedCarriedItemId = NAME_None;
	bool bSyncingHeldVisualFromMotionStyle = false;
	bool bShowingTemporaryPropVisual = false;
	TWeakObjectPtr<AActor> ActiveFurnitureActor;
	FTransform ActiveFurnitureSeatTransform = FTransform::Identity;
	FName ActiveFurnitureLockReason = NAME_None;
};
