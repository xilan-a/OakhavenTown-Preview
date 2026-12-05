// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "InputActionValue.h"
#include "MGC_TablePawn.generated.h"

class UCameraComponent;
class USceneComponent;
class USpringArmComponent;

/** 桌面视角主键按下/抬起 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnTablePrimary);
/** 桌面视角缩放（Angle 无符号：正=拉近） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnTableZoom, float, Delta);

/**
 * 桌面视角 Pawn 基类（棋类/卡牌类通用"第一人称坐席"）。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_TablePawn : public APawn
{
	GENERATED_BODY()

public:
	AMGC_TablePawn();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 服务端为特定棋牌游戏覆写相机距离与俯角（自动复制到拥有端与观战端，不改动 CDO 默认值） */
	void ConfigureTableView(float InArmLength, float InZoomMin, float InZoomMax, float InTablePitch);

	// ---------------- 视角配置 ----------------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|View", meta = (ClampMin = "80.0"))
	float ArmLength = 550.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|View", meta = (ClampMin = "-89.0", ClampMax = "-5.0"))
	float TablePitch = -55.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|View", meta = (ClampMin = "20.0", ClampMax = "120.0"))
	float CameraFov = 60.f;

	// ---------------- 缩放 ----------------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|Zoom")
	bool bAllowZoom = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|Zoom", meta = (EditCondition = "bAllowZoom", ClampMin = "80.0"))
	float ZoomMin = 260.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|Zoom", meta = (EditCondition = "bAllowZoom", ClampMin = "80.0"))
	float ZoomMax = 900.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|Zoom", meta = (EditCondition = "bAllowZoom", ClampMin = "5.0"))
	float ZoomStep = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|Zoom", meta = (EditCondition = "bAllowZoom", ClampMin = "0.0"))
	float ZoomInterpSpeed = 12.f;

	// ---------------- 旋转（右键拖拽） ----------------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|Orbit")
	bool bAllowOrbit = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|Orbit", meta = (EditCondition = "bAllowOrbit", ClampMin = "-89.0", ClampMax = "-1.0"))
	float OrbitPitchMin = -85.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|Orbit", meta = (EditCondition = "bAllowOrbit", ClampMin = "-89.0", ClampMax = "-1.0"))
	float OrbitPitchMax = -10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|Orbit", meta = (EditCondition = "bAllowOrbit", ClampMin = "0.0"))
	float LookSensitivity = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Table|Orbit", meta = (EditCondition = "bAllowOrbit", ClampMin = "0.0"))
	float LookInterpSpeed = 18.f;

	// ---------------- 交互事件（派生玩法/蓝图接） ----------------

	UPROPERTY(BlueprintAssignable, Category = "MGC|Table")
	FMGC_OnTablePrimary OnPrimaryStarted;

	UPROPERTY(BlueprintAssignable, Category = "MGC|Table")
	FMGC_OnTablePrimary OnPrimaryStopped;

	UPROPERTY(BlueprintAssignable, Category = "MGC|Table")
	FMGC_OnTableZoom OnZoomed;

	// ---------------- 执行体（PC 输入驱动；派生玩法也可直接调） ----------------

	UFUNCTION(BlueprintCallable, Category = "MGC|Table")
	void AddZoomInput(float Axis);

	UFUNCTION(BlueprintCallable, Category = "MGC|Table")
	void AddLookInput(const FVector2D& Delta);

	UFUNCTION(BlueprintCallable, Category = "MGC|Table")
	void SetOrbitHeld(bool bHeld);

	void NotifyPrimaryStarted();
	void NotifyPrimaryStopped();

	UFUNCTION(BlueprintPure, Category = "MGC|Table")
	float GetCurrentArmLength() const;

	UFUNCTION(BlueprintCallable, Category = "MGC|Table")
	void SetCurrentArmLength(float NewLength);

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Table")
	TObjectPtr<USceneComponent> TableRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Table")
	TObjectPtr<USpringArmComponent> Boom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Table")
	TObjectPtr<UCameraComponent> Camera;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FMGC_TablePawnHierarchyTest;
#endif

private:
	UFUNCTION()
	void OnRep_ViewConfig();

	UPROPERTY(ReplicatedUsing = OnRep_ViewConfig)
	bool bHasViewOverride = false;

	UPROPERTY(ReplicatedUsing = OnRep_ViewConfig)
	float RepArmLength = 550.f;

	UPROPERTY(ReplicatedUsing = OnRep_ViewConfig)
	float RepZoomMin = 260.f;

	UPROPERTY(ReplicatedUsing = OnRep_ViewConfig)
	float RepZoomMax = 900.f;

	UPROPERTY(ReplicatedUsing = OnRep_ViewConfig)
	float RepTablePitch = -55.f;

	bool bOrbitHeld = false;
	float DesiredArmLength = 550.f;
	float PendingLookYaw = 0.f;
	float PendingLookPitch = 0.f;

	void UpdateTickEnabled();
};
