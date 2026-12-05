// Copyright @Xilan

#pragma once

#include "Types/HB_CoreTypes.h"
#include "Types/HBT_TemplateTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/PrimaryAssetId.h"
#include "HBT_TemplateAuthorityService.generated.h"

class APlayerController;
class AHBT_TemplateParcelActor;
class UHBT_OrderReplicationComponent;
class UHBT_TemplateAssetDefinition;

DECLARE_MULTICAST_DELEGATE_FourParams(
	FHBT_OnOrderCommitted,
	APlayerController* /*Instigator*/,
	const AHBT_TemplateParcelActor* /*Parcel*/,
	const FHBT_TemplateOrder& /*Order*/,
	const FHBT_TemplateResult& /*Result*/);

DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FHBT_OnOrderRejected,
	APlayerController* /*Instigator*/,
	const FParcelId& /*ParcelId*/,
	const FHBT_TemplateResult& /*Result*/);

/**
 * 服务端权威：模板下单 / 取消 / 完成路径。
 *
 * - 仅在 Game / PIE / GamePreview 世界中创建（DoesSupportWorldType 限制）。
 * - 客户端通过 UHBT_TemplateRequestComponent::Server* RPC 进入这里。
 * - 失败路径返回 FHBT_TemplateResult；成功路径写 UHBT_OrderReplicationComponent + 扣资源。
 *
 * 本服务严格通过 IHB_InventoryAdapter 端口校验与扣退玩家库存及货币，零外部库存插件直接依赖。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBT_TemplateAuthorityService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	/**
	 * 共享有效建造成本/工期/退款计算辅助（UI 与服务端权威共用，确保显示与扣退 100% 一致）。
	 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Authority", meta=(WorldContext="WorldContextObject"))
	static int32 ComputeEffectiveMoneyCost(const UHBT_TemplateAssetDefinition* Definition, const UObject* WorldContextObject = nullptr);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Authority", meta=(WorldContext="WorldContextObject"))
	static void ComputeEffectiveResources(const UHBT_TemplateAssetDefinition* Definition, TArray<FHBT_ResourceRequirement>& OutResources, const UObject* WorldContextObject = nullptr);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Authority", meta=(WorldContext="WorldContextObject"))
	static int32 ComputeEffectiveBuildDays(const UHBT_TemplateAssetDefinition* Definition, const UObject* WorldContextObject = nullptr);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Authority", meta=(WorldContext="WorldContextObject"))
	static float ComputeEffectiveRefundRatio(const UHBT_TemplateAssetDefinition* Definition, const UObject* WorldContextObject = nullptr);

	/**
	 * 提交一笔下单：
	 *  1) 解析 Parcel + 校验 Owner；
	 *  2) 校验当前没有 active order；
	 *  3) 解析模板资产 + Parcel.AllowedTemplateTags；
	 *  4) 校验 Money + Items；
	 *  5) 扣 Money + Items；
	 *  6) 写 OrderReplicationComponent (State=Building, DaysRemaining=DaysToBuild)；
	 *     若 DaysToBuild == 0：直接 Completed + 触发 BuildAreaComponent 的 ApplyCompleted。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Authority")
	FHBT_TemplateResult TryPlaceOrder(const FParcelId& ParcelId, const FPrimaryAssetId& TemplateAssetId, APlayerController* Instigator);

	/**
	 * 带 OrderId 和稳定 PlayerPersistentId 的幂等下单接口 (HB-WP3.3)
	 * 若相同 OrderId 重复提交，直接返回缓存结果，不重复扣除资源或重复改单。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Authority")
	FHBT_TemplateResult TryPlaceOrderWithId(
		const FParcelId& ParcelId,
		const FPrimaryAssetId& TemplateAssetId,
		const FGuid& OrderId,
		const FGuid& PlayerPersistentId,
		APlayerController* Instigator);

	/**
	 * 取消订单。仅 Owner 可取消；按模板 RefundRatio 退还 Money + Items（floor）。
	 *
	 * 任何 State（Building / Completed）都可取消；Completed 状态取消会同时销毁已生成的 CompletedActor。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Authority")
	FHBT_TemplateResult TryCancelOrder(const FParcelId& ParcelId, APlayerController* Instigator);

	/**
	 * 带退款凭证的幂等取消订单接口 (HB-WP3.3)
	 * 若相同 RefundToken 重复提交，直接返回缓存结果，不重复返还资源。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Authority")
	FHBT_TemplateResult TryCancelOrderWithToken(
		const FParcelId& ParcelId,
		const FGuid& RefundToken,
		APlayerController* Instigator);

	/**
	 * 修复异常订单 (HB-WP3.3)
	 * 当订单处于 RepairNeeded 时，重新拉起表现实体并恢复 Completed 状态，不扣费。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Authority")
	FHBT_TemplateResult TryRepairOrder(const FParcelId& ParcelId, APlayerController* Instigator);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Authority")
	bool HasAuthority() const;

	static UHBT_TemplateAuthorityService* Get(const UObject* WorldContext);

	FHBT_OnOrderCommitted OnOrderCommitted;
	FHBT_OnOrderRejected OnOrderRejected;

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

	/** 解析 HBT 地皮 Actor（通过 UHBT_TemplateParcelRegistry）。 */
	AHBT_TemplateParcelActor* FindParcelActor(const FParcelId& ParcelId) const;

	/** 在 Parcel 上找已有的 OrderReplicationComponent；找不到则返回 nullptr（不会自动添加）。 */
	UHBT_OrderReplicationComponent* FindOrderComponent(AHBT_TemplateParcelActor* ParcelActor) const;

	/** 校验所有权（与 HB_BuildAuthorityService::CheckOwnership 同语义；ParcelDef.OwnerId == NAME_None 则放开）。 */
	bool CheckOwnership(const struct FParcelDefinition& ParcelDefinition, APlayerController* Instigator) const;

	/** 校验 + 扣 Money + Items。返回 Result（成功 / 缺钱 / 缺物品）。 */
	FHBT_TemplateResult ConsumeResources(
		APlayerController* Instigator,
		const UHBT_TemplateAssetDefinition* Definition,
		bool bDryRun) const;

	/** 校验 + 扣 Money + Items，并输出实付快照（已按 ItemTag 聚合）。 */
	FHBT_TemplateResult ConsumeResourcesWithSnapshot(
		APlayerController* Instigator,
		const UHBT_TemplateAssetDefinition* Definition,
		bool bDryRun,
		int32& OutPaidMoney,
		TArray<FHBT_ResourceRequirement>& OutPaidResources) const;

	/** 取消订单时：按 RefundRatio（floor）退还 Money + Items；入包失败则取消失败且订单保持原状。 */
	FHBT_TemplateResult RefundResources(
		APlayerController* Instigator,
		const UHBT_TemplateAssetDefinition* Definition) const;

	/** 按实付快照与退款比例退还 Money + Items。 */
	FHBT_TemplateResult RefundResourcesFromSnapshot(
		APlayerController* Instigator,
		int32 PaidMoney,
		const TArray<FHBT_ResourceRequirement>& PaidResources,
		float EffectiveRefundRatio,
		EHBT_OrderActionType ActionType = EHBT_OrderActionType::Cancel) const;

private:
	struct FHBT_IdempotencyCacheKey
	{
		FName PlayerOwnerKey = NAME_None;
		FParcelId ParcelId;
		FGuid Token;

		bool operator==(const FHBT_IdempotencyCacheKey& Other) const
		{
			return PlayerOwnerKey == Other.PlayerOwnerKey
				&& ParcelId.Value == Other.ParcelId.Value
				&& Token == Other.Token;
		}

		friend uint32 GetTypeHash(const FHBT_IdempotencyCacheKey& Key)
		{
			return HashCombine(
				HashCombine(GetTypeHash(Key.PlayerOwnerKey), GetTypeHash(Key.ParcelId)),
				GetTypeHash(Key.Token));
		}
	};

	static constexpr int32 MaxIdempotencyCacheSize = 256;

	TMap<FHBT_IdempotencyCacheKey, FHBT_TemplateResult> OrderResultsCache;
	TArray<FHBT_IdempotencyCacheKey> OrderResultsQueue;

	TMap<FHBT_IdempotencyCacheKey, FHBT_TemplateResult> RefundResultsCache;
	TArray<FHBT_IdempotencyCacheKey> RefundResultsQueue;
};
