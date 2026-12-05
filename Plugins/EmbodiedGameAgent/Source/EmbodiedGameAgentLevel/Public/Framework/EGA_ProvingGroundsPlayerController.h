// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Actors/EGA_TavernSandboxActors.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "GameFramework/PlayerController.h"
#include "EGA_ProvingGroundsPlayerController.generated.h"

class AEGA_ProvingGroundsCharacter;
class IInputProcessor;
class SEGA_BrainInspectorOverlay;
class UEGA_PlayerDialogueComponent;
class UGameViewportClient;
struct FEGA_PrivateDialogueSessionState;

/**
 * Playable Showcase PlayerController for `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds`.
 *
 * Responsibilities:
 * 1. Creates `UEGA_PlayerDialogueComponent` via `CreateDefaultSubobject` in constructor (`COND_OwnerOnly` private session).
 * 2. Binds direct `InputComponent` keys/axes (`WASD` + Mouse Look + `Space` Jump + `V` Camera + `F` Interact +
 *    `Tab` Cursor/UI Mode + `Esc` End Session & P0-3b Hippocampus Consolidation + `F1..F7` Experiments + `F8/F9` Telemetry)
 *    with ZERO external `UInputMappingContext` asset dependency.
 * 3. Mounts `SEGA_BrainInspectorOverlay` onto `GEngine->GameViewport` on local `BeginPlay` (safely skipping under `-nullrhi`
 *    or headless tests) and removes it cleanly in `EndPlay`.
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_ProvingGroundsPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AEGA_ProvingGroundsPlayerController();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void SetupInputComponent() override;

	/** Mouse look multiplier applied in free-look mode (`!bShowMouseCursor`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Input", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float MouseLookSensitivity = 0.85f;

	/** Returns the pre-wired owner-only `UEGA_PlayerDialogueComponent`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Dialogue")
	UEGA_PlayerDialogueComponent* GetPlayerDialogueComponent() const { return PlayerDialogueComponent; }

	/** Returns the controlled `AEGA_ProvingGroundsCharacter` (or `nullptr`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Input")
	AEGA_ProvingGroundsCharacter* GetShowcaseCharacter() const;

	/** Returns the NPC currently locked in the Brain X-Ray Inspector & Dialogue Bar (or nearest focused NPC). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Dialogue")
	AEGA_TavernNPCCharacter* GetSelectedDialogueNPC() const { return SelectedDialogueNPC.Get(); }

	/** Locks `NewTargetNPC` into the Brain X-Ray Inspector & Dialogue Bar, optionally focusing the chat box. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Dialogue")
	void SelectTargetDialogueNPC(AEGA_TavernNPCCharacter* NewTargetNPC, bool bEnterDialogueUIMode = true);

	/** Sends `RawUtterance` to `SelectedDialogueNPC` (or `OptionalFallbackNPC`), surfacing any 0ms client sanitizer warning. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Dialogue")
	bool SendUtteranceToSelectedNPC(const FString& RawUtterance, AEGA_TavernNPCCharacter* OptionalFallbackNPC = nullptr);

	/** Ends active NPC dialogue (`Escape` / `[结束对话离场]`), triggering P0-3b Hippocampus consolidation and returning to movement. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Dialogue")
	void EndActiveNPCDialogueSession();

	/** Toggles free-look camera mode vs UI mouse click mode (`Tab`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Input")
	void ToggleMouseCursorMode();

	/** Explicitly enables or disables UI mouse cursor click mode. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Input")
	void SetUICursorMode(bool bEnableCursor, bool bFocusChatInput = false);

	/** Executes `[F]` context interaction on the focused `AEGA_TavernNPCCharacter` or `AEGA_InteractivePedestalActor`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Input")
	void HandleInteractPressed();

	/** Executes 1-based Proving Grounds experiment (`1..7` for `F1..F7`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	void TriggerShowcaseExperiment(int32 ExperimentIndex1To7);

	UFUNCTION(Server, Reliable)
	void Server_TriggerShowcaseExperiment(int32 ExperimentIndex1To7);

	UFUNCTION(Server, Reliable)
	void Server_InteractWithPedestal(AEGA_InteractivePedestalActor* PedestalActor);

	UFUNCTION(Server, Reliable)
	void Server_SwitchBackendMode(
		EEGA_ShowcaseBackendMode NewMode,
		const FString& EndpointUrl,
		const FString& ModelName,
		const FString& TransientApiKey);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_ApplyBackendSettingsExtended(
		EEGA_ShowcaseBackendMode NewMode,
		const FString& EndpointUrl,
		const FString& ModelName,
		const FString& TransientApiKey,
		bool bAllowEmptyApiKey,
		float System1TimeoutMs,
		bool bTriggerHealthProbe);

	/** Routes overlay settings toggles/actions safely to server (0=MasterEngine, 1=StructuredSchema, 2=AllowEmptyApiKey, 3=CycleSystem1Mode, 4=ProbeHealth, 5=SavePersistent). */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetShowcaseToggle(uint8 ToggleKind, bool bEnabled);

	/** Selects one of the server-registered allowed backend profiles (credentials stay strictly server-side). */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SelectBackendProfile(FName ProfileId, bool bTriggerHealthProbe);

	/** Labels the last recorded `.jsonl` turn as `GoodSample` (`F8`) or `BadSample` (`F9`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Telemetry")
	void TagLastTurnTelemetrySample(bool bGoodSample);

	/** Returns true when a Slate text input box on `SEGA_BrainInspectorOverlay` currently holds keyboard focus. */
	bool IsChatTextBoxFocused() const;

	TSharedPtr<SEGA_BrainInspectorOverlay> GetBrainInspectorOverlay() const { return BrainInspectorOverlay; }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UEGA_PlayerDialogueComponent> PlayerDialogueComponent = nullptr;

private:
	void HandleMouseTurn(float AxisValue);
	void HandleMouseLookUp(float AxisValue);
	void HandleJumpPressed();
	void HandleJumpReleased();
	void HandleToggleCameraPressed();

	void HandleExperimentF1() { TriggerShowcaseExperiment(1); }
	void HandleExperimentF2() { TriggerShowcaseExperiment(2); }
	void HandleExperimentF3() { TriggerShowcaseExperiment(3); }
	void HandleExperimentF4() { TriggerShowcaseExperiment(4); }
	void HandleExperimentF5() { TriggerShowcaseExperiment(5); }
	void HandleExperimentF6() { TriggerShowcaseExperiment(6); }
	void HandleExperimentF7() { TriggerShowcaseExperiment(7); }
	void HandleTagGoodSampleF8() { TagLastTurnTelemetrySample(true); }
	void HandleTagBadSampleF9() { TagLastTurnTelemetrySample(false); }

	void HandlePrivateSessionUpdated(const FEGA_PrivateDialogueSessionState& NewSessionState);

private:
	TSharedPtr<SEGA_BrainInspectorOverlay> BrainInspectorOverlay;
	TWeakObjectPtr<UGameViewportClient> MountedViewportClient;
	TSharedPtr<IInputProcessor> ShowcaseInputPreProcessor;
	TWeakObjectPtr<AEGA_TavernNPCCharacter> SelectedDialogueNPC;
	FTimerHandle PendingFocusChatTimer;
	FDelegateHandle PrivateSessionUpdatedHandle;
};
