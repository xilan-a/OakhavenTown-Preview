// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SDQ_ShowcaseGameMode.generated.h"

class UFont;
class UMaterial;
class UMaterialInterface;
class UStaticMesh;

/**
 * SDQ Proving Ground 游戏模式。
 * 绑定 Showcase 专属的角色、控制器、HUD，托管 Cook 可追踪的默认资源引用，并自动配置关卡基础光照与后期环境。
 */
UCLASS()
class SIMPLEDIALOGUE_QUESTLEVEL_API ASDQ_ShowcaseGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASDQ_ShowcaseGameMode();

	virtual void BeginPlay() override;

	/** 共用基础光照与后期环境补全逻辑（跳过 Dedicated Server，供 GameMode 与 LevelBuilder 复用） */
	static void EnsureShowcaseLightingAndPostProcess(UWorld* World, TArray<TObjectPtr<AActor>>* OutSpawnedActors = nullptr);

	/** Cook 阶段可追踪的演示资源引用（消除运行时纯字符串 LoadObject 漏 Cook 风险） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SDQ|Assets")
	TSoftObjectPtr<UFont> ChineseFontAsset;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SDQ|Assets")
	TSoftObjectPtr<UFont> FallbackFontAsset;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SDQ|Assets")
	TSoftObjectPtr<UMaterial> MasterMaterialAsset;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SDQ|Assets")
	TSoftObjectPtr<UMaterialInterface> Widget3DTranslucentMaterialAsset;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SDQ|Assets")
	TSoftObjectPtr<UMaterialInterface> DefaultTextTranslucentMaterialAsset;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SDQ|Assets")
	TSoftObjectPtr<UStaticMesh> BasicCubeMeshAsset;

protected:
	void EnsurePostProcessAndLighting();
};
