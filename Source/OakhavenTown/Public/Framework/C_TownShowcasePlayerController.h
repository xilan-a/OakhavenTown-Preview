// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Framework/C_PlayerController.h"
#include "C_TownShowcasePlayerController.generated.h"

class SEGA_AgyCliSettingsOverlay;
class SOakhavenNoticeBoardOverlay;
class SOakhavenStationCraftOverlay;
class STextBlock;
class SWidget;
class UCB_EGAPlayerSessionComponent;
class UC_CardGameSessionComponent;

/**
 * 橡木港综合展示关卡专用 PlayerController。
 * 在构造函数内通过 CreateDefaultSubobject 挂载 UCB_EGAPlayerSessionComponent 与 UC_CardGameSessionComponent（多人同步），
 * 使玩家按 F 可与 EGA 居民流式对话，或坐入卡牌桌体验仿《天国拯救2》桌面 21 点，并与阻塞型 UI 栈完全互斥联动。
 */
UCLASS(Blueprintable)
class OAKHAVENTOWN_API AC_TownShowcasePlayerController : public AC_PlayerController
{
	GENERATED_BODY()

public:
	AC_TownShowcasePlayerController();

	virtual bool HasActiveBridgeBlockingUI() const override;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA")
	UCB_EGAPlayerSessionComponent* GetEGASessionComponent() const { return EGASessionComponent; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|CardGame")
	UC_CardGameSessionComponent* GetCardGameSessionComponent() const { return CardGameSessionComponent; }

	/** 切换玩家 LLM 启动/后端设置面板（仅在 `L_EGA_MicroTown` 生效，绑定 F9 与控制台命令 `EGA.AgySettings`） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA")
	void ToggleAgySettingsOverlay();

	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA")
	void SetAgySettingsOverlayVisible(bool bVisible);

	/** 打开统一的 4 模式 EGA LLM 启动/实时配置面板（仅在 `L_EGA_MicroTown` 生效，支持 PIE 启动模式与 F9 运行时模式） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA")
	void OpenLLMLaunchSettingsOverlay(bool bInStartupLaunchMode = false);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA")
	bool IsAgySettingsOverlayOpen() const { return bAgySettingsOverlayOpen; }

	/** Updates or dismisses the non-blocking Slate KnockedOut countdown HUD overlay (keeps camera look live). */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Combat")
	void UpdateKnockedOutCountdownOverlay(bool bKnockedOut, float RemainingSeconds = 0.0f);

	/** Returns true when the local KnockedOut countdown HUD overlay is currently mounted in the viewport. */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Combat")
	bool IsKnockedOutOverlayVisible() const { return bKnockedOutOverlayVisible; }

	/** Invoked by `Shift+R` anti-stuck emergency key while `KnockedOut` to request safe cottage wake-up. */
	void HandleEmergencyCottageWakeKey();

	/** Opens the pure-Slate 3-tab Town Notice Board modal overlay (Bounties / Commissions / Publish). */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|NoticeBoard")
	void OpenNoticeBoardOverlay(FName BoardId = NAME_None);

	/** Closes the Town Notice Board modal overlay and restores gameplay input cleanly. */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|NoticeBoard")
	void CloseNoticeBoardOverlay();

	/** Returns true when the local Town Notice Board modal overlay is currently open. */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|NoticeBoard")
	bool IsNoticeBoardOverlayOpen() const { return bNoticeBoardOverlayOpen; }

	/** Server-to-owning-client RPC invoked when pressing `F` on `TownNoticeBoard_01`. */
	UFUNCTION(Client, Reliable)
	void Client_OpenNoticeBoardOverlay(FName BoardId);

	/** Opens the pure-Slate Actor-parity parameterized station crafting overlay (`F` on `Stove_HearthTavern_01`, etc.). */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Station")
	void OpenStationCraftOverlay(AActor* StationActor);

	/** Closes the parameterized station crafting overlay and restores gameplay input cleanly. */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Station")
	void CloseStationCraftOverlay();

	/** Returns true when the local parameterized station crafting modal overlay is currently open. */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Station")
	bool IsStationCraftOverlayOpen() const { return bStationCraftOverlayOpen; }

	/** Server-to-owning-client RPC invoked when pressing `F` on a parameterized crafting/cooking SmartObject. */
	UFUNCTION(Client, Reliable)
	void Client_OpenStationCraftOverlay(AActor* StationActor);

	/** Client-to-server RPC executing a recipe via the exact same `IEGA_ParameterizedStationPort` path used by NPCs. */
	UFUNCTION(Server, Reliable)
	void Server_ExecuteStationRecipe(AActor* StationActor, FName RecipeId);

	/** Server-to-owning-client RPC reporting authoritative recipe execution outcome back to the Slate overlay. */
	UFUNCTION(Client, Reliable)
	void Client_NotifyStationCraftResult(AActor* StationActor, FName RecipeId, bool bSucceeded, const FString& FeedbackMessage);

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void CloseActiveDialogueForModal() override;
	virtual bool TryHandleExternalEscapeKey() override;

	void HandleCardGameEscapeKey();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|EGA")
	TObjectPtr<UCB_EGAPlayerSessionComponent> EGASessionComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|CardGame")
	TObjectPtr<UC_CardGameSessionComponent> CardGameSessionComponent = nullptr;

private:
	void TickKnockedOutOverlayCountdown();

	TSharedPtr<SEGA_AgyCliSettingsOverlay> AgySettingsOverlay;
	TSharedPtr<SWidget> AgySettingsViewportWrapper;
	TSharedPtr<SOakhavenNoticeBoardOverlay> NoticeBoardOverlay;
	TSharedPtr<SWidget> NoticeBoardViewportWrapper;
	TSharedPtr<SOakhavenStationCraftOverlay> StationCraftOverlay;
	TSharedPtr<SWidget> StationCraftViewportWrapper;
	TSharedPtr<SWidget> KnockedOutOverlayWrapper;
	TSharedPtr<STextBlock> KnockedOutCountdownText;
	FTimerHandle KnockedOutOverlayTickHandle;
	bool bAgySettingsOverlayOpen = false;
	bool bNoticeBoardOverlayOpen = false;
	bool bStationCraftOverlayOpen = false;
	bool bHasShownStartupOverlay = false;
	bool bCurrentOverlayIsStartupMode = false;
	bool bKnockedOutOverlayVisible = false;
};
