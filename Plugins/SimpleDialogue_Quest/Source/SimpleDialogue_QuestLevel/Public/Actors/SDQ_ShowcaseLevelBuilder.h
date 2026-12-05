// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "SDQ_ShowcaseLevelBuilder.generated.h"

class ASDQ_ShowcaseNPC;
class ASDQ_ShowcaseActionPedestal;
class ASDQ_ShowcaseLocationZone;
class ASDQ_ShowcaseBoothSign;
class USDQ_DialogueAsset;
class USDQ_QuestAsset;

USTRUCT()
struct FSDQ_ShowcaseNPCDialogueBinding
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TArray<TObjectPtr<USDQ_DialogueAsset>> AvailableDialogues;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USDQ_DialogueAsset>> PassiveDialogues;
};

/**
 * SDQ Proving Ground 全自动构建器 Actor。
 * 拖入空白关卡 (0,0,0) 即可在 BeginPlay 中按精确坐标全自动生成 120m×80m 展区 00~09、
 * 围栏、地面标尺、NPC、机关基座与确定性 GUID 绑定的全套 Dialogue/Quest 数据资产。
 * 支持 NM_Client 在空白地图本地构建非复制表现层与按 NPCTag 确定性回绑对话资产。
 */
UCLASS()
class SIMPLEDIALOGUE_QUESTLEVEL_API ASDQ_ShowcaseLevelBuilder : public AActor
{
	GENERATED_BODY()

public:
	ASDQ_ShowcaseLevelBuilder();

	virtual void BeginPlay() override;

#if WITH_EDITOR
	virtual void PostActorCreated() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 在编辑器中勾选此项即可全量构建/重建所有展区 Actor */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SDQ|Showcase")
	bool bTriggerRebuild = false;

	/** 一键全量构建 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "SDQ|Showcase")
	void BuildShowcaseLevel();

	/** 清理所有生成的测试 Actor */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "SDQ|Showcase")
	void ClearSpawnedActors();

	/** 为客户端动态复制到达或重生的 Showcase NPC 按 NPCTag 回绑确定性本地对话资产 */
	static void BindLocalDialogueAssetsForNPC(ASDQ_ShowcaseNPC* NPC);

	/** 获取全量生成的资产列表 (包含确定性 GUID 注入后的 DialogueAsset 和 QuestAsset) */
	const TArray<TObjectPtr<UObject>>& GetCreatedAssets() const { return CreatedAssets; }
	const TArray<TObjectPtr<AActor>>& GetSpawnedActors() const { return SpawnedActors; }

protected:
	void BuildEnvironment();
	void BuildBoundaries();
	void BuildZone00_Hub();
	void BuildZone01_Scheduling();
	void BuildZone02_RichText();
	void BuildZone03_Economy();
	void BuildZone04_NonBlocking();
	void BuildZone05_QuestObjectives();
	void BuildZone06_Timers();
	void BuildZone07_WorldQuests();
	void BuildZone08_SaveLoad();
	void BuildZone09_PassiveDialogue();

	void RegisterNPCDialogueBinding(
		FGameplayTag NPCTag,
		const TArray<USDQ_DialogueAsset*>& InAvailableDialogues,
		const TArray<USDQ_DialogueAsset*>& InPassiveDialogues = TArray<USDQ_DialogueAsset*>());

	/** 复用关卡内预放置/已复制的游戏逻辑 Actor，仅服务端允许新 Spawn */
	template<typename T>
	T* GetOrSpawnActor(UWorld* World, const FVector& Loc, const FRotator& Rot, const FActorSpawnParameters& P);

	/** 复用或本地 Spawn 非复制静态表现 Actor（地板/围墙/立牌/刻度线），空白关卡下 NM_Client 同步构建 */
	template<typename T>
	T* GetOrSpawnLocalVisualActor(UWorld* World, const FVector& Loc, const FRotator& Rot, const FActorSpawnParameters& P);

	UPROPERTY(VisibleAnywhere, Category = "SDQ|Showcase")
	TArray<TObjectPtr<AActor>> SpawnedActors;

	UPROPERTY(VisibleAnywhere, Category = "SDQ|Showcase")
	TArray<TObjectPtr<UObject>> CreatedAssets;

	UPROPERTY(Transient, meta = (Categories = "NPC"))
	TMap<FGameplayTag, FSDQ_ShowcaseNPCDialogueBinding> DialogueBindingsByNPCTag;
};
