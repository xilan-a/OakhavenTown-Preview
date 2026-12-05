#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AbilitySystemInterface.h"
#include "CGAS_CharacterBase.generated.h"

class UCGAS_CharacterClassInfo;
struct FStreamableHandle;

USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_ReplicatedCharacterInitData
{
	GENERATED_BODY()

	UPROPERTY()
	TSoftObjectPtr<class UCGAS_CharacterClassInfo> ClassInfo;

	UPROPERTY()
	int32 RandomSeed = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCGAS_OnCharacterReady, ACGAS_CharacterBase*, Character);

UCLASS(Abstract)
class COREGAS_API ACGAS_CharacterBase : public ACharacter, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	explicit ACGAS_CharacterBase(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/**
	 * Base class does not own the ASC. Derived classes MUST override this to return
	 * the ASC living on either the PlayerState (ACGAS_PlayerCharacter) or on the Character itself (ACGAS_NPCCharacter).
	 */
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	/** 角色准备就绪委托 (资产加载完毕且运行时初始化完成时触发) */
	UPROPERTY(BlueprintAssignable, Category = "CoreGAS|Lifecycle")
	FCGAS_OnCharacterReady OnCharacterReady;

	/** 角色资产与初始化是否已就绪 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Lifecycle")
	bool IsCharacterReady() const { return bIsCharacterReady; }

	/** 角色使用的 ClassInfo 软引用 (WP2.2) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CoreGAS|Character",
		meta = (DisplayName = "角色类配置 (软引用)"))
	TSoftObjectPtr<UCGAS_CharacterClassInfo> CharacterClassInfoSoft;

	/** 服务端设置并同步角色 ClassInfo 与确定性随机种子 (CGAS-P0-07) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Character")
	void SetReplicatedCharacterInitData(const UCGAS_CharacterClassInfo* InClassInfo, int32 InRandomSeed);

	/** 获取角色同步的初始化快照 */
	const FCGAS_ReplicatedCharacterInitData& GetReplicatedCharacterInitData() const { return ReplicatedCharacterInitData; }

	/** 发起 ClassInfo 及其关联 Bundle 资源的流式加载 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Character")
	void StartLoadingCharacterClass(bool bAsync = true);

	/** 资产加载完成后的虚回调 (派生类可在此执行管线初始化) */
	virtual void OnCharacterAssetsLoaded(UCGAS_CharacterClassInfo* LoadedClassInfo);

	/** 设置角色就绪状态 (状态切换至 true 时广播 OnCharacterReady) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Lifecycle")
	void SetCharacterReady(bool bReady);

protected:
	UFUNCTION()
	void OnRep_ReplicatedCharacterInitData();

	UPROPERTY(ReplicatedUsing = OnRep_ReplicatedCharacterInitData)
	FCGAS_ReplicatedCharacterInitData ReplicatedCharacterInitData;

	/** 内部持有的流式加载句柄 */
	TSharedPtr<FStreamableHandle> ClassLoadingHandle;

	/** 内部就绪状态 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "CoreGAS|Lifecycle")
	bool bIsCharacterReady = false;
};
