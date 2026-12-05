// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Ports/EGA_CorePorts.h"
#include "UObject/Object.h"
#include "CB_EGAWorldSovereigntyToolHandler.generated.h"

class AActor;
class UWorld;
class UEGA_AgentComponent;
class UEGA_SkillDataAsset;
class UNI_InventoryBaseComponent;
struct FEGA_PublicShopCatalogEntry;

/**
 * Server-authoritative world-mutating MCP tool handler for MicroTown / OakhavenTown player dialogues.
 *
 * Implements `IEGA_MCPToolHandlerPort` and executes 7 grounded world-mutation tools cleanly with strict
 * anti-injection, zero-conjuration, discount-floor, craft-commission, law-enforcement, and morality enforcement:
 *  - `OpenMerchantShop`
 *  - `NegotiateShopPrice`
 *  - `RevealBackroomStock`
 *  - `ManageCraftCommission`
 *  - `AcceptBribeContract`
 *  - `DirectTradeOrServe`
 *  - `EnforceLawOrConfront`
 */
UCLASS()
class OAKHAVENTOWN_API UCB_EGAWorldSovereigntyToolHandler : public UObject, public IEGA_MCPToolHandlerPort
{
	GENERATED_BODY()

public:
	/** Registers this handler on `UEGA_MCPBridgeSubsystem` and binds live dialogue context & tool providers. */
	void InitializeForWorld(UWorld* InWorld);

	/** Unregisters delegates and tool handler cleanly during world teardown. */
	void ShutdownForWorld();

	/** Returns the canonical list of 6 world-mutation MCP tool names owned by this handler. */
	static TArray<FString> GetHandledToolNames();

	/** Populates role-appropriate player-dialogue sovereignty skill assets for `AgentComp` (respecting `<=8` cap). */
	void GatherSovereigntySkillsForNPC(
		const UEGA_AgentComponent* AgentComp,
		TArray<const UEGA_SkillDataAsset*>& InOutPrioritySkills);

	/** Appends live authoritative Shop, Backroom, CraftOrder, Negotiation Floor & Morality lines into Slot 6. */
	void GatherLiveDialogueContextForNPC(
		AActor* NPCActor,
		AActor* InitiatorActor,
		TArray<FString>& InOutExtraSlot6Lines) const;

	/** EGA v4 RC-5: Re-samples live authoritative self-state, wallet & shop lines between ReAct steps after Write/Execute tools. */
	void HandleLiveSlot6RefreshRequested(
		AActor* NPCActor,
		AActor* InterlocutorActor,
		TArray<FString>& InOutAffordanceAndStateSummaries) const;

	/** Queries open public front-of-house shop stock & unit prices for `MerchantActor` (excludes private backroom). */
	bool QueryPublicShopCatalogForMerchant(
		const AActor* MerchantActor,
		TArray<FEGA_PublicShopCatalogEntry>& OutCatalog) const;

	/** Formats a compact authoritative summary of the NPC's live shop stock, prices, backroom, self-state & theft audit. */
	FString FormatLiveMerchantAndMoralityContext(AActor* NPCActor, AActor* CustomerActor) const;

	/** When true (deterministic test override), shop-opening tools open immediately rather than using deferred pacing. */
	void SetInstantShopOpenForTesting(bool bInInstant) { bInstantShopOpenForTesting = bInInstant; }

	/** Returns true when instant shop-open testing mode is active. */
	bool IsInstantShopOpenForTesting() const { return bInstantShopOpenForTesting; }

	/** Computes readable deferred shop-open delay: Clamp(1.8 + SpeechLen * 0.055, 2.0, 3.8) seconds. */
	static float ComputeReadableShopOpenDelaySeconds(const FString& SpokenText);

	// --- IEGA_MCPToolHandlerPort ---
	virtual bool CanHandleMCPTool(const FString& ToolName, FGameplayTag StateTreeEventTag) const override;

	virtual bool ValidateMCPToolCallAuthoritative(
		FName NPCId,
		AActor* NPCActor,
		AActor* TargetRecipientActor,
		const FEGA_MCPToolCallPayload& ToolCall,
		FString& OutRejectionReason) const override;

	virtual bool ExecuteToolCallSynchronously(
		FName NPCId,
		AActor* NPCActor,
		AActor* TargetRecipientActor,
		const FEGA_MCPToolCallPayload& ToolCall,
		FString& OutFailureReason) override;

private:
	void EnsureTransientSovereigntySkillsBuilt();

	bool ExecuteOpenMerchantShop(FName NPCId, AActor* NPCActor, AActor* CustomerActor, FString& OutFailureReason);
	bool ExecuteNegotiateShopPrice(FName NPCId, AActor* NPCActor, AActor* CustomerActor, const FEGA_MCPToolCallPayload& ToolCall, FString& OutFailureReason);
	bool ExecuteRevealBackroomStock(FName NPCId, AActor* NPCActor, AActor* CustomerActor, const FEGA_MCPToolCallPayload& ToolCall, FString& OutFailureReason);
	bool ExecuteManageCraftCommission(FName NPCId, AActor* NPCActor, AActor* CustomerActor, const FEGA_MCPToolCallPayload& ToolCall, FString& OutFailureReason);
	bool ExecuteAcceptBribeContract(FName NPCId, AActor* NPCActor, AActor* CustomerActor, const FEGA_MCPToolCallPayload& ToolCall, FString& OutFailureReason);
	bool ExecuteDirectTradeOrServe(FName NPCId, AActor* NPCActor, AActor* CustomerActor, const FEGA_MCPToolCallPayload& ToolCall, FString& OutFailureReason);
	bool ExecuteEnforceLawOrConfront(FName NPCId, AActor* NPCActor, AActor* CustomerActor, const FEGA_MCPToolCallPayload& ToolCall, FString& OutFailureReason);

	bool IsJailbreakSuspected(const AActor* NPCActor, float& OutScore) const;
	FGameplayTag ResolveItemTagFlexible(const FString& RawItemIdOrName) const;
	AActor* ResolveTownNPCByNameOrId(const FString& RawTargetId) const;
	int32 ResolveEffectiveMaxDiscountPct(const AActor* NPCActor, FName NPCId) const;
	bool ResolveBribePolicy(const AActor* NPCActor, FName NPCId, bool& OutAcceptsBribe, int32& OutMinBribeCoins) const;
	bool RequestOpenOrScheduleMerchantShop(
		AActor* NPCActor,
		AActor* CustomerActor,
		UNI_InventoryBaseComponent* ShopInv,
		const FString& ActionHint,
		FString& OutFailureReason) const;

	TWeakObjectPtr<UWorld> BoundWorld;
	FDelegateHandle GlobalDialogueContextHandle;
	FDelegateHandle LiveSlot6RefreshHandle;
	FDelegateHandle PlayerDialogueSkillsHandle;
	bool bInstantShopOpenForTesting = false;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_SkillDataAsset> MerchantSovereigntySkill;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_SkillDataAsset> CraftAndActionSovereigntySkill;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_SkillDataAsset> SocialBribeSovereigntySkill;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_SkillDataAsset> GuardLawEnforcementSkill;
};
