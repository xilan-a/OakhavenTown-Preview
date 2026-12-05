// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "Modules/MGC_MinigameSettingSection.h"
#include "MGC_MinigameSettings.generated.h"

class AActor;
class UInputAction;
class USceneComponent;

/**
 * 小游戏统一设置合集（单资产承载所有小游戏的调参分区）。
 * 默认资产路径：/MiniGameCollection/Settings/DA_MGC_Settings。
 */
UCLASS(BlueprintType)
class MINIGAMECOLLECTION_API UMGC_MinigameSettings : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 默认合集资产软路径 */
	static const TCHAR* DefaultCollectionPath;

	/** 房间关闭返回大厅时的默认 Travel URL（若具体 GameMode 未覆写 LobbyTravelURL，则使用此配置或 UMGC_DeveloperSettings.DefaultLobbyTravelURL） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Settings|Flow", meta = (MultiLine = "true"))
	FString DefaultLobbyTravelURL;

	/** 各小游戏设置分区（Instanced，可在专用编辑器中一键补齐全部内置游戏分区） */
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadOnly, Category = "Settings")
	TArray<TObjectPtr<UMGC_MinigameSettingSection>> Sections;

	/** 按类型查找分区（游戏 GameMode 运行时读取自身配置的首选入口） */
	template <typename TSection>
	const TSection* FindSection() const
	{
		for (const TObjectPtr<UMGC_MinigameSettingSection>& Section : Sections)
		{
			if (const TSection* Typed = Cast<TSection>(Section)) return Typed;
		}
		return nullptr;
	}

	template <typename TSection>
	TSection* FindSection()
	{
		for (const TObjectPtr<UMGC_MinigameSettingSection>& Section : Sections)
		{
			if (TSection* Typed = Cast<TSection>(Section)) return Typed;
		}
		return nullptr;
	}

	/**
	 * 按类型获取分区；若不存在则自动实例化并注册入 Sections（运行时与编辑器容灾）。
	 * 保证即使 DataAsset 中缺失某个子游戏分区，GameMode 也能安全获取到带默认值的有效配置。
	 */
	template <typename TSection>
	TSection* GetOrCreateSection()
	{
		if (TSection* Existing = FindSection<TSection>()) return Existing;
		TSection* NewSection = NewObject<TSection>(this, TSection::StaticClass(), NAME_None, RF_Transient);
		Sections.Add(NewSection);
		return NewSection;
	}

	/** 一键补齐全部内置小游戏默认设置分区（编辑器工作台与资产修复通用） */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "MGC|Settings")
	void EnsureDefaultSections();

	/** 按 GameId 查找分区 */
	UFUNCTION(BlueprintPure, Category = "MGC|Settings")
	UMGC_MinigameSettingSection* FindSectionById(FName InGameId) const;

	/** 解析有效的返回大厅 URL（优先级：GameMode.LobbyTravelURL -> Settings.DefaultLobbyTravelURL -> DeveloperSettings.DefaultLobbyTravelURL -> DefaultGame.ini [MiniGameCollection] DefaultLobbyTravelURL） */
	UFUNCTION(BlueprintPure, Category = "MGC|Settings")
	static FString ResolveLobbyTravelURL(const FString& OverrideURL, const UMGC_MinigameSettings* Settings);

	/** 从碰撞配置按通道名（默认 "InteractableActor"）动态解析交互射线通道，避免硬编码 ECC_GameTraceChannel */
	static ECollisionChannel ResolveInteractableTraceChannel(FName ChannelName = TEXT("InteractableActor"));

	/** 动态查找 ExampleInteraction 插件的 UEI_InteractableComponent 类（零硬依赖） */
	static UClass* ResolveEIInteractableClass();

	/** 通过反射从 UEI_InteractionSettings.DefaultInteractionKey 解析交互绑定的 UInputAction（无 EI 时安全返回 nullptr） */
	static UInputAction* ResolveEIInteractInputAction();

	/** 通过反射配置 EI_InteractableComponent 的提示文本、交互类型 (0=Press, 1=Hold) 与长按时长 */
	static void ConfigureEIInteractable(USceneComponent* Comp, const FText& DisplayText, uint8 InteractionTypeByte, float DurationSeconds);

	/** 若构造函数期 EI 模块尚未加载导致退化为 USceneComponent，则在 PostInitializeComponents 期动态升级为 EI_InteractableComponent */
	static void UpgradeEIInteractableIfNeeded(AActor* Owner, TObjectPtr<USceneComponent>& Comp, USceneComponent* ParentComp, const FVector& RelLoc, const FText& DisplayText, uint8 InteractionTypeByte, float DurationSeconds);

	/** 通过反射将 Owner 的 UFUNCTION 绑定到 EI_InteractableComponent 的 OnInteract 多播委托 */
	static void BindEIOnInteractDelegate(AActor* Owner, USceneComponent* Comp, const FName& FuncName);

#if WITH_EDITOR
	static UMGC_MinigameSettings* CreateDefaultCollectionForEditor(const FString& InPackagePath = DefaultCollectionPath);
#endif
};
