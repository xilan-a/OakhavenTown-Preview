// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Ports/CCB_PortVersions.h"
#include "Ports/CCB_PortB_Damage.h"
#include "CCB_AttachmentModBench.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * 中央军械大厅枪匠配件改装交互工作台 (纯 C++ 驱动)
 * 允许玩家通过按键交互或射击测试台，快速装备/卸下扩容弹匣、4x ACOG 瞄具、消音器与前握把
 * 实时显示武器 Revision 递增与配件状态
 */
UCLASS(Blueprintable)
class CORECOMBATLEVEL_API ACCB_AttachmentModBench : public AActor, public ICCB_DamageReceiver
{
	GENERATED_BODY()

public:
	ACCB_AttachmentModBench();

	virtual void BeginPlay() override;

	// ICCB_DamageReceiver (Port B)
	virtual int32 GetPortVersion() const override { return CCB_Ports::PortB_Damage_Version; }
	virtual FCCB_DamageResult ReceiveDamage(const FCCB_DamagePacket& Packet) override;

	/** 循环切换预设配件组合并装配到目标角色 */
	UFUNCTION(BlueprintCallable, Category = "CCB|ModBench")
	void CycleAttachmentPreset(AActor* InstigatorActor);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BenchMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> TitleText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> StatusText;

	/** 当前正在操作的槽位序号 0-3（弹匣/瞄具/枪口/下挂），每次交互推进一格并取反该槽。 */
	UPROPERTY(ReplicatedUsing = OnRep_CurrentPresetIndex, VisibleAnywhere, BlueprintReadOnly, Category = "State")
	int32 CurrentPresetIndex = 0;

	/** 最近一次交互的角色（服务端记录并复制，用于双端同步显示其当前装配）。 */
	UPROPERTY(ReplicatedUsing = OnRep_LastInteractorPawn, VisibleInstanceOnly, BlueprintReadOnly, Category = "State")
	TObjectPtr<APawn> LastInteractorPawn = nullptr;

	UFUNCTION()
	void OnRep_CurrentPresetIndex();

	UFUNCTION()
	void OnRep_LastInteractorPawn();

private:
	void RefreshDisplay();
};
