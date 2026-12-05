// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HB_DemoGameMode.generated.h"

class FHB_DemoStatefulAdapter;
class IHB_InventoryAdapter;
class IHB_InteractionAdapter;

/**
 * 演示关卡专属纯 C++ GameMode（零蓝图逻辑）。
 * 绑定 AHB_DemoCharacter 与 AHB_DemoPlayerController，
 * 在服务端 InitGame 时安全保存并切换适配器与配置，EndPlay 时完整恢复，杜绝污染主场景。
 */
UCLASS()
class HOMELANDBUILDERLEVEL_API AHB_DemoGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHB_DemoGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 获取当前激活的测试适配器实例 */
	TSharedPtr<FHB_DemoStatefulAdapter> GetStatefulAdapter() const { return StatefulAdapter; }

private:
	void AdoptPrePlacedParcelObjects();

	TSharedPtr<FHB_DemoStatefulAdapter> StatefulAdapter;
	TSharedPtr<IHB_InventoryAdapter> PreviousInventoryAdapter;
	TSharedPtr<IHB_InteractionAdapter> PreviousInteractionAdapter;
	FString PreviousPreferredAssetPrefix;
	bool bSavedAssetPrefix = false;
};
