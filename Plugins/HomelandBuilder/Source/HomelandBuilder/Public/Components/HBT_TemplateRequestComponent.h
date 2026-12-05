// Copyright @Xilan

#pragma once

#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Types/HB_CoreTypes.h"
#include "Types/HBT_TemplateTypes.h"
#include "UObject/PrimaryAssetId.h"
#include "HBT_TemplateRequestComponent.generated.h"

class APlayerController;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FHBT_OnOrderResultBP,
	const FParcelId&, ParcelId,
	const FHBT_TemplateResult&, Result);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHBT_OnInfoMessageRequestedBP, FGameplayTag, MessageTag);

/**
 * 玩家与服务端的"模板订单"通信桥梁。
 *
 * 挂在 APlayerController 上（与 UHB_BuildRequestComponent 同位）。
 * UI / 交互组件调用 SubmitPlaceOrder / SubmitCancelOrder，组件内部按需走
 * 直接调用（HasAuthority）或 Server RPC（客户端）。结果通过 OnOrderResult 反馈到本地。
 */
UCLASS(BlueprintType, ClassGroup=("HomelandBuilder|Template"), meta=(BlueprintSpawnableComponent))
class HOMELANDBUILDER_API UHBT_TemplateRequestComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHBT_TemplateRequestComponent();

	/** 在 PC 上找一个 UHBT_TemplateRequestComponent；找不到则按需创建。 */
	static UHBT_TemplateRequestComponent* GetOrCreate(APlayerController* OwningPlayerController, bool bAddIfMissing = true);

	/** 客户端 / 单机：提交一笔下单请求。结果通过 OnOrderResult 回调本地。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Request")
	void SubmitPlaceOrder(const FParcelId& ParcelId, const FPrimaryAssetId& TemplateAssetId);

	/** 客户端 / 单机：取消订单请求。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Request")
	void SubmitCancelOrder(const FParcelId& ParcelId);

	/** 客户端 / 单机：修复处于 RepairNeeded 状态的订单。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Request")
	void SubmitRepairOrder(const FParcelId& ParcelId);

	/** 本地结果回调（无论 Place 还是 Cancel 均会触发）。 */
	UPROPERTY(BlueprintAssignable, Category="HomelandBuilder|Template|Request")
	FHBT_OnOrderResultBP OnOrderResult;

	/**
	 * HBT 业务结果 → InfoMessage tag（HUD 提示用）。
	 * 只在客户端有效（Client_NotifyOrderResult 内部触发）。HUDWidget 订阅本多播，
	 * 通过 UC_InfoMessageConfig 把 Tag 翻译成本地化文本后弹 InfoMessage。
	 */
	UPROPERTY(BlueprintAssignable, Category="HomelandBuilder|Template|Request")
	FHBT_OnInfoMessageRequestedBP OnInfoMessageRequested;

	/**
	 * 把 FHBT_TemplateResult.ResultTag（业务 tag, HomelandBuilder.Template.Result.*）映射到
	 * HBT_InfoMessageTags::* 的 InfoMessage tag。未识别返回 EmptyTag（HUD 不会显示）。
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category="HomelandBuilder|Template|Request")
	static FGameplayTag MapResultTagToInfoMessageTag(const FGameplayTag& ResultTag, bool bSuccess);

	/** 根据完整结果（含 ActionType）映射到精确的 InfoMessage Tag（Place / Cancel / Repair / Failure）。 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category="HomelandBuilder|Template|Request")
	static FGameplayTag MapResultToInfoMessageTag(const FHBT_TemplateResult& Result);

protected:
	virtual void BeginPlay() override;

private:
	APlayerController* GetOwningPlayerController() const;
	static FGuid ResolvePlayerPersistentId(const APlayerController* OwningPC);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestPlaceOrder(const FParcelId& ParcelId, const FPrimaryAssetId& TemplateAssetId, const FGuid& OrderId);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestCancelOrder(const FParcelId& ParcelId, const FGuid& RefundToken);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestRepairOrder(const FParcelId& ParcelId);

	UFUNCTION(Client, Reliable)
	void Client_NotifyOrderResult(const FParcelId& ParcelId, const FHBT_TemplateResult& Result);

	/**
	 * 服务端限流闸门，语义与 UHB_BuildRequestComponent::ConsumeServerRequestBudget 一致，
	 * 共用 UHB_BuildModeSettings::MaxServerRequestsPerSecond 配置。
	 *
	 * 下单路径每次都会解析模板资产、查背包、扣钱扣物，比建造放置更重，更需要拦住请求洪水。
	 */
	bool ConsumeServerRequestBudget(const TCHAR* RequestKind);

	double ServerRateWindowStartSeconds = 0.0;
	int32 ServerRequestsInWindow = 0;
};
