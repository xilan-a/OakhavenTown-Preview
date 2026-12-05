// Copyright @Xilan

#pragma once

#include "Components/ActorComponent.h"
#include "Types/HBT_TemplateTypes.h"
#include "HBT_OrderReplicationComponent.generated.h"

class AHBT_TemplateParcelActor;
class UHBT_OrderReplicationComponent;

/** Authority + 客户端共用：订单变化（含 None -> Building -> Completed -> None）。 */
DECLARE_MULTICAST_DELEGATE_TwoParams(
	FHBT_OnOrderChangedNative,
	UHBT_OrderReplicationComponent* /*Component*/,
	const FHBT_TemplateOrder& /*NewOrder*/);

/**
 * 复制单地皮的模板订单状态（每地皮最多 1 个订单）。
 *
 * 设计要点：
	 *  - 挂在 AHBT_TemplateParcelActor（或其派生 BP）上；GetOwner() 即所属 Parcel；
 *  - 订单本体使用 ReplicatedUsing=OnRep_Order，每次写入触发客户端 OnRep；
 *  - 服务端通过 ServerSet/ServerClear/ServerDecrementDay/ServerComplete 管理生命周期，
 *    每次写入都会广播 OnOrderChangedNative；
	 *  - 不依赖普通 HB furniture placement 的地皮渲染/复制组件。
 *
 * 注意：本组件是「权威单一来源」；HBT_BuildAreaComponent / SaveGame / UI 都从这里读。
 */
UCLASS(BlueprintType, ClassGroup=("HomelandBuilder|Template"), meta=(BlueprintSpawnableComponent))
class HOMELANDBUILDER_API UHBT_OrderReplicationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHBT_OrderReplicationComponent();

	//~ Begin UActorComponent
	virtual void GetLifetimeReplicatedProps(TArray<class FLifetimeProperty>& OutLifetimeProps) const override;
	//~ End UActorComponent

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Replication")
	const FHBT_TemplateOrder& GetOrder() const { return CurrentOrder; }

	/** 是否存在活动订单（Building / Completed）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Replication")
	bool HasActiveOrder() const { return CurrentOrder.IsActive(); }

	/** 解析所属 Parcel（按 GetOwner() 的 cast）；可能为 null。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|Replication")
	AHBT_TemplateParcelActor* GetOwningParcel() const;

	/**
	 * Authority-only：写入完整订单状态。会替换 CurrentOrder 并触发 OnRep + 多播。
	 * 注意：不做业务校验（Money / Items / Ownership），由 UHBT_TemplateAuthorityService 在调本函数前完成。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Replication")
	bool ServerSetOrder(const FHBT_TemplateOrder& InOrder);

	/** Authority-only：清空订单（变成 None）。返回是否实际变化。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Replication")
	bool ServerClearOrder();

	/**
	 * Authority-only：将 Building 状态的订单 DaysRemaining -= Days；归零后切到 Completed。
	 * 仅当当前 State == Building 时生效。返回是否触发了状态变化或天数变化。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Replication")
	bool ServerAdvanceDays(int32 Days);

	/** Authority-only：直接把当前 Building 订单切到 Completed（用于 DaysToBuild=0 的即时交付）。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Replication")
	bool ServerCompleteImmediately();

	/** 写入完成实体 GUID（用于 SpawnActor 后回填，方便后续清理）。Authority-only。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|Replication")
	bool ServerSetCompletedActorId(const FGuid& InActorId);

	/** 客户端 + 服务端 Native 多播：每次 OnRep / Server 写入后触发。Widget / BuildAreaComponent 监听。 */
	FHBT_OnOrderChangedNative OnOrderChangedNative;

protected:
	UFUNCTION()
	void OnRep_Order(const FHBT_TemplateOrder& Previous);

	UPROPERTY(ReplicatedUsing=OnRep_Order, Transient)
	FHBT_TemplateOrder CurrentOrder;

private:
	void BroadcastChanged();

#if WITH_DEV_AUTOMATION_TESTS
	friend class FHBT_OrderReplicationServerWriteTest;
	friend class FHBT_TemplateAuthorityServiceTests;
#endif
};
