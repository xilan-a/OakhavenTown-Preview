// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Types/SDQ_ShowcaseTypes.h"
#include "SDQ_ShowcaseCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UInputMappingContext;
class UInputAction;
class ULocalPlayer;
struct FInputActionValue;

/**
 * SDQ Proving Ground 极限测试专属第三人称角色。
 * 纯 C++ 构建，实现完整背包累加、货币接口与满背包 QA 模拟开关，
 * 支持 320cm 常规交互射线与 1000cm QA 远距离强行交互射线。
 */
UCLASS()
class SIMPLEDIALOGUE_QUESTLEVEL_API ASDQ_ShowcaseCharacter : public ACharacter, public ISDQ_NarrativeInventoryInterface
{
	GENERATED_BODY()

public:
	ASDQ_ShowcaseCharacter();

	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void NotifyControllerChanged() override;
	virtual void PawnClientRestart() override;
	virtual void UnPossessed() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** ISDQ_NarrativeInventoryInterface 契约实现 */
	virtual bool SDQ_HasItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const override;
	virtual void SDQ_AddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) override;
	virtual void SDQ_RemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity) override;
	virtual int32 SDQ_GetItemCount_Implementation(FGameplayTag ItemTag) const override;
	virtual int64 SDQ_GetMoney_Implementation() const override;
	virtual bool SDQ_HasMoney_Implementation(int64 Amount) const override;
	virtual bool SDQ_ModifyMoney_Implementation(int64 Delta) override;
	virtual bool SDQ_CanAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const override;

	/** 交互目标查询 */
	bool HasInteractableTarget() const { return TargetInteractableActor != nullptr; }
	FText GetInteractableHint() const { return TargetInteractableHint; }
	AActor* GetTargetInteractableActor() const { return TargetInteractableActor; }

	/** 常规与 QA 作弊交互触发 */
	UFUNCTION(BlueprintCallable, Category = "SDQ|Interaction")
	void TryInteract();

	UFUNCTION(BlueprintCallable, Category = "SDQ|Interaction")
	void TryCheatLongDistanceInteract();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_TryInteract(AActor* TargetActor);

	/** QA 开关：切换或设置满背包模拟 */
	UFUNCTION(BlueprintCallable, Category = "SDQ|QA")
	void ToggleSimulateInventoryFull();

	void SetSimulateInventoryFull(bool bFull);

	bool IsSimulateInventoryFull() const { return bSimulateInventoryFull; }
	int64 GetCurrentMoney() const { return PlayerMoney; }
	const TArray<FSDQ_ShowcaseItemEntry>& GetInventoryItems() const { return InventoryItems; }
	void ClearInventory();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void UpdateInteractableTrace();
	void BuildInputContext();
	void RegisterShowcaseInputContext(APlayerController* PC);
	void UnregisterShowcaseInputContext();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> VisualBody;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> VisualHead;

	UPROPERTY(Transient)
	TObjectPtr<AActor> TargetInteractableActor;

	UPROPERTY(Transient)
	FText TargetInteractableHint;

	/** 玩家背包数据 */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	TArray<FSDQ_ShowcaseItemEntry> InventoryItems;

	/** 玩家货币（初始 500 金币） */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	int64 PlayerMoney = 500;

	/** QA 开关：模拟背包已满，使 SDQ_CanAddItem 返回 false */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category = "QA")
	bool bSimulateInventoryFull = false;

private:
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Move;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Look;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Jump;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Interact;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_CheatInteract;

	TWeakObjectPtr<ULocalPlayer> RegisteredInputLocalPlayer;

	/** 客户端交互防抖时间戳，防止按键短时间内多次重复触发 */
	double LastInteractClientTime = 0.0;

	/** 服务端权威交互防重入时间戳 */
	double LastServerInteractTime = 0.0;
};
