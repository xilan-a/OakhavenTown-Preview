// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/C_CardGameTypes.h"
#include "C_CardTableCameraActor.generated.h"

class AC_CardGameTableActor;
class APlayerController;
class UCameraComponent;
class USceneComponent;

/**
 * 仿《天国拯救2》第一人称坐姿牌桌相机（纯本地客户端 Actor，不复制）。
 * - 依托 SetViewTargetWithBlend 与 GASP 相机平滑互切；
 * - 支持三向注视切换：「俯看牌面 ↔ 左侧牌友 ↔ 右侧牌友」（滚轮 / V 键循环 / Q 看左席 / E 看右席）；
 * - 实时追踪左右两位入座对手的真实 head 骨骼位置，带 KCD2 式微妙鼠标视差与右键受限环视。
 */
UCLASS(NotBlueprintable)
class OAKHAVENTOWN_API AC_CardTableCameraActor : public AActor
{
	GENERATED_BODY()

public:
	AC_CardTableCameraActor();

	virtual void Tick(float DeltaSeconds) override;

	/** 配置桌面视角基准点（兼容旧签名） */
	void ConfigureForTable(
		const FVector& InEyeWorldLocation,
		const FVector& InTableCenterWorldLocation,
		const FVector& InOpponentFaceWorldLocation);

	/** 配置 3 席牌桌指定本地席位视角（自动绑定左右对面席位追踪） */
	void ConfigureForTableSeat(AC_CardGameTableActor* InTable, int32 InLocalSeatIndex);

	/** 平滑切换玩家镜头至牌桌第一人称视角 */
	void ActivateForPlayer(APlayerController* PC, float BlendTime = 0.55f);

	/** 三向焦点切换（牌面 / 左席 / 右席） */
	void SetFocusTarget(EC_CardCameraFocusTarget NewTarget);
	void CycleFocusTarget();
	EC_CardCameraFocusTarget GetFocusTarget() const { return FocusTarget; }

	/** 兼容旧双态切换接口 */
	void SetFocusOnOpponent(bool bInFocusOpponent);
	void ToggleFocusMode() { CycleFocusTarget(); }
	bool IsFocusingOpponent() const { return FocusTarget != EC_CardCameraFocusTarget::TableSurface; }

	void SetBoundPlayerController(APlayerController* PC) { BoundPC = PC; }
	void SetBoundTable(AC_CardGameTableActor* InTable) { BoundTable = InTable; }

protected:
	FRotator ComputeCurrentBaseRotation() const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|CardCamera")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|CardCamera")
	TObjectPtr<UCameraComponent> CameraComponent = nullptr;

	TWeakObjectPtr<APlayerController> BoundPC;
	TWeakObjectPtr<AC_CardGameTableActor> BoundTable;
	int32 LocalSeatIndex = 0;
	FVector BaseEyeLocation = FVector::ZeroVector;
	FRotator TableFocusRotation = FRotator::ZeroRotator;
	FRotator LeftOpponentRotation = FRotator::ZeroRotator;
	FRotator RightOpponentRotation = FRotator::ZeroRotator;
	FRotator CurrentLookRotation = FRotator::ZeroRotator;
	EC_CardCameraFocusTarget FocusTarget = EC_CardCameraFocusTarget::TableSurface;
	float CurrentFOV = 56.0f;
	float TableFocusFOV = 56.0f;
	float OpponentFocusFOV = 46.0f;
	float ManualYawOffset = 0.0f;
	float ManualPitchOffset = 0.0f;
	bool bRightDragActive = false;
	FVector2D LastMousePos = FVector2D::ZeroVector;
};
