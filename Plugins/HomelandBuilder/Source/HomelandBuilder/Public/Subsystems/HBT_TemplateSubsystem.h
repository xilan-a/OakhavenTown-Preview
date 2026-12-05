// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "HBT_TemplateSubsystem.generated.h"

class UHBT_OrderReplicationComponent;

/**
 * Native 委托：HBT 订单完成多日推进时触发（参数为本次推进天数 + 完成的订单数）。
 */
DECLARE_MULTICAST_DELEGATE_TwoParams(FHBT_OnTemplatesAdvanced, int32 /*DaysAdvanced*/, int32 /*CompletedCount*/);

/**
 * 模板系统全局协调（World 级）：
 *  - 在世界初始化时订阅 UHBF_FarmingSubsystem::OnDayAdvancedNative；
 *  - AdvanceDay 触发时遍历世界所有 Parcel 上的 UHBT_OrderReplicationComponent，
 *    把 Building 订单 DaysRemaining 减去推进天数；归零时切到 Completed。
 *  - 不直接处理可视化（由 HBT_BuildAreaComponent 接管）。
 *  - 不修改 HBF Subsystem，仅监听其多播。
 *
 * 仅在 Game/PIE/GamePreview 世界生效；测试环境通过 NewObject + Initialize 模拟。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBT_TemplateSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UHBT_TemplateSubsystem();

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * 直接推进 N 天（不依赖 HBF）。Authority-only 写入；非权威路径直接返回 0。
	 * 返回本次因推进而进入 Completed 状态的订单数。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template")
	int32 AdvanceDays(int32 Days);

	/** Native 多播：AdvanceDays 完成后触发。 */
	FHBT_OnTemplatesAdvanced OnTemplatesAdvancedNative;

	static UHBT_TemplateSubsystem* Get(const UObject* WorldContext);

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	void HandleHBFDayAdvanced(int32 DaysAdvanced);

	bool HasAuthority() const;

	FDelegateHandle HBFDelegateHandle;
};
