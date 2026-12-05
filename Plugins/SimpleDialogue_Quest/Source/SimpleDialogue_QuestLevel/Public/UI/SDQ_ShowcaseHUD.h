// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SDQ_ShowcaseHUD.generated.h"

class USDQ_DialogueComponent;
class USDQ_PlayerQuestComponent;

struct FSDQ_ShowcaseHUDMessage
{
	FString Text;
	FLinearColor Color = FLinearColor::White;
	float RemainingTime = 3.5f;
};

/**
 * SDQ Proving Ground 实时遥测与调试 HUD。
 * 纯 C++ 渲染准星、动态宽度交互提示、操作指南、Shipping 兼容通知浮层及右上角 Telemetry 遥测面板。
 */
UCLASS()
class SIMPLEDIALOGUE_QUESTLEVEL_API ASDQ_ShowcaseHUD : public AHUD
{
	GENERATED_BODY()

public:
	ASDQ_ShowcaseHUD();

	virtual void DrawHUD() override;

	/** 切换遥测面板展开/折叠 */
	void ToggleTelemetry() { bShowTelemetry = !bShowTelemetry; }

	/** 添加一条由服务端 RPC 或本地推送的浮层通知（兼容 Shipping/DS/远端客户端） */
	void AddShowcaseMessage(const FString& Message, const FLinearColor& Color, float Duration = 3.5f);

protected:
	void DrawCrosshair();
	void DrawInteractionPrompt();
	void DrawControlsGuide();
	void DrawShowcaseMessages();
	void DrawTelemetryPanel();
	void DrawHUDText(const FString& Text, FLinearColor TextColor, float ScreenX, float ScreenY, float Scale = 1.0f);
	USDQ_DialogueComponent* ResolveActiveDialogueComponentForHUD(USDQ_PlayerQuestComponent* PQC) const;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SDQ|Telemetry")
	bool bShowTelemetry = true;

	TArray<FSDQ_ShowcaseHUDMessage> ActiveMessages;
};
