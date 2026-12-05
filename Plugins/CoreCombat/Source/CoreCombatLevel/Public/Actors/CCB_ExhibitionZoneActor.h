// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/BoxComponent.h"
#include "Components/TextRenderComponent.h"
#include "CCB_ExhibitionZoneActor.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCCB_OnZonePlayerOverlap, ACCB_ExhibitionZoneActor*, Zone, APlayerController*, PC);

/**
 * 展区交互触发与信息看板 Actor (完全独立封装在 CoreCombatLevel 中)
 */
UCLASS(BlueprintType, Blueprintable)
class CORECOMBATLEVEL_API ACCB_ExhibitionZoneActor : public AActor
{
	GENERATED_BODY()

public:
	ACCB_ExhibitionZoneActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Zone")
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Zone")
	TObjectPtr<UBoxComponent> TriggerBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Zone")
	TObjectPtr<UTextRenderComponent> TitleText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Zone")
	TObjectPtr<UTextRenderComponent> DescriptionText;

	/** 操作指引清单 3D 文字（玩家步骤化指引，进区即可见，无需 Tab） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Zone")
	TObjectPtr<UTextRenderComponent> ChecklistText;

	/** 展区唯一标识符 (例如 CentralHub, Lab1_Ballistics 等) */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category="Zone|Config")
	FName ZoneId;

	/** 展区中文主标题 */
	UPROPERTY(ReplicatedUsing=OnRep_ZoneData, EditAnywhere, BlueprintReadWrite, Category="Zone|Config")
	FText ZoneTitle;

	/** 展区核心功能概述 */
	UPROPERTY(ReplicatedUsing=OnRep_ZoneData, EditAnywhere, BlueprintReadWrite, Category="Zone|Config")
	FText ZoneDescription;

	/** 专项 QA 捉虫测试要点清单 */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category="Zone|Config")
	TArray<FString> TestChecklist;

	/** 触发盒范围 (网络同步保证客户端与服务端触发范围完全一致) */
	UPROPERTY(ReplicatedUsing=OnRep_BoxExtent, EditAnywhere, BlueprintReadWrite, Category="Zone|Config")
	FVector TriggerBoxExtent = FVector(1000.0f, 1000.0f, 300.0f);

	/** 实时监控调试指标项 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Zone|Config")
	TArray<FString> TelemetryKeys;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_ZoneData();

	UFUNCTION()
	void OnRep_BoxExtent();

	UPROPERTY(BlueprintAssignable, Category="Zone|Events")
	FCCB_OnZonePlayerOverlap OnPlayerEnterZone;

	UPROPERTY(BlueprintAssignable, Category="Zone|Events")
	FCCB_OnZonePlayerOverlap OnPlayerExitZone;

	UFUNCTION(BlueprintCallable, Category="Zone")
	void SetupZoneInfo(
		FName InZoneId,
		const FText& InTitle,
		const FText& InDescription,
		const TArray<FString>& InChecklist,
		const FVector& BoxExtent = FVector(1000.0f, 1000.0f, 300.0f));

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void HandleBoxBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void HandleBoxEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	void RefreshSignboard();
};
