// Copyright @Cooker Dev

#include "Camera/C_CardTableCameraActor.h"

#include "Actors/C_CardGameTableActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

AC_CardTableCameraActor::AC_CardTableCameraActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	bReplicates = false;
	SetReplicatingMovement(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("CameraComponent"));
	CameraComponent->SetupAttachment(SceneRoot);
	CameraComponent->bUsePawnControlRotation = false;
	CameraComponent->SetFieldOfView(56.0f);
}

void AC_CardTableCameraActor::ConfigureForTable(
	const FVector& InEyeWorldLocation,
	const FVector& InTableCenterWorldLocation,
	const FVector& InOpponentFaceWorldLocation)
{
	BaseEyeLocation = InEyeWorldLocation;
	SetActorLocation(BaseEyeLocation);

	const FVector CardLookTarget = InTableCenterWorldLocation + FVector(0.0f, 0.0f, 2.0f);
	TableFocusRotation = (CardLookTarget - BaseEyeLocation).Rotation();
	TableFocusRotation.Roll = 0.0f;

	LeftOpponentRotation = (InOpponentFaceWorldLocation - BaseEyeLocation).Rotation();
	LeftOpponentRotation.Roll = 0.0f;
	RightOpponentRotation = LeftOpponentRotation;

	FocusTarget = EC_CardCameraFocusTarget::TableSurface;
	ManualYawOffset = 0.0f;
	ManualPitchOffset = 0.0f;
	CurrentLookRotation = TableFocusRotation;
	CurrentFOV = TableFocusFOV;

	SetActorRotation(CurrentLookRotation);
	if (IsValid(CameraComponent)) CameraComponent->SetFieldOfView(CurrentFOV);
}

void AC_CardTableCameraActor::ConfigureForTableSeat(AC_CardGameTableActor* InTable, int32 InLocalSeatIndex)
{
	if (!IsValid(InTable)) return;

	BoundTable = InTable;
	LocalSeatIndex = FMath::Clamp(InLocalSeatIndex, 0, AC_CardGameTableActor::MaxSeats - 1);

	const int32 LeftSeat = AC_CardGameTableActor::GetLeftRelativeSeatIndex(LocalSeatIndex);
	const int32 RightSeat = AC_CardGameTableActor::GetRightRelativeSeatIndex(LocalSeatIndex);

	const FVector EyeLoc = InTable->GetSeatCameraEyeWorldTransform(LocalSeatIndex).GetLocation();
	const FVector TableCenter = InTable->GetTableSurfaceCenterWorldLocation();
	const FVector LeftFace = InTable->GetSeatFaceFocusWorldLocation(LeftSeat);
	const FVector RightFace = InTable->GetSeatFaceFocusWorldLocation(RightSeat);

	ConfigureForTable(EyeLoc, TableCenter, LeftFace);
	RightOpponentRotation = (RightFace - BaseEyeLocation).Rotation();
	RightOpponentRotation.Roll = 0.0f;
}

void AC_CardTableCameraActor::ActivateForPlayer(APlayerController* PC, float BlendTime)
{
	if (!IsValid(PC)) return;
	BoundPC = PC;
	PC->SetViewTargetWithBlend(this, FMath::Max(0.0f, BlendTime), VTBlend_Cubic, 2.0f, true);
}

void AC_CardTableCameraActor::SetFocusTarget(EC_CardCameraFocusTarget NewTarget)
{
	FocusTarget = NewTarget;
	ManualYawOffset = 0.0f;
	ManualPitchOffset = 0.0f;
}

void AC_CardTableCameraActor::SetFocusOnOpponent(bool bInFocusOpponent)
{
	if (!bInFocusOpponent)
	{
		SetFocusTarget(EC_CardCameraFocusTarget::TableSurface);
		return;
	}

	if (const AC_CardGameTableActor* Table = BoundTable.Get())
	{
		const int32 RightSeat = AC_CardGameTableActor::GetRightRelativeSeatIndex(LocalSeatIndex);
		if (Table->GetActiveGameType() == EC_CardGameType::Blackjack && Table->GetBlackjackOpponentSeatIndex() == RightSeat)
		{
			SetFocusTarget(EC_CardCameraFocusTarget::RightOpponent);
			return;
		}
		const int32 LeftSeat = AC_CardGameTableActor::GetLeftRelativeSeatIndex(LocalSeatIndex);
		const FC_CardTableSeatState* LeftState = Table->GetSeatState(LeftSeat);
		const FC_CardTableSeatState* RightState = Table->GetSeatState(RightSeat);
		if ((!LeftState || !LeftState->IsOccupied()) && RightState && RightState->IsOccupied())
		{
			SetFocusTarget(EC_CardCameraFocusTarget::RightOpponent);
			return;
		}
	}

	SetFocusTarget(EC_CardCameraFocusTarget::LeftOpponent);
}

void AC_CardTableCameraActor::CycleFocusTarget()
{
	const AC_CardGameTableActor* Table = BoundTable.Get();
	const int32 LeftSeat = AC_CardGameTableActor::GetLeftRelativeSeatIndex(LocalSeatIndex);
	const int32 RightSeat = AC_CardGameTableActor::GetRightRelativeSeatIndex(LocalSeatIndex);
	const bool bLeftOcc = Table && Table->GetSeatState(LeftSeat) && Table->GetSeatState(LeftSeat)->IsOccupied();
	const bool bRightOcc = Table && Table->GetSeatState(RightSeat) && Table->GetSeatState(RightSeat)->IsOccupied();

	if (FocusTarget == EC_CardCameraFocusTarget::TableSurface)
	{
		if (Table && Table->GetActiveGameType() == EC_CardGameType::Blackjack)
		{
			SetFocusTarget((Table->GetBlackjackOpponentSeatIndex() == RightSeat)
				? EC_CardCameraFocusTarget::RightOpponent
				: EC_CardCameraFocusTarget::LeftOpponent);
		}
		else if (!bLeftOcc && bRightOcc)
		{
			SetFocusTarget(EC_CardCameraFocusTarget::RightOpponent);
		}
		else
		{
			SetFocusTarget(EC_CardCameraFocusTarget::LeftOpponent);
		}
		return;
	}

	if (FocusTarget == EC_CardCameraFocusTarget::LeftOpponent)
	{
		if (bRightOcc) SetFocusTarget(EC_CardCameraFocusTarget::RightOpponent);
		else SetFocusTarget(EC_CardCameraFocusTarget::TableSurface);
		return;
	}

	SetFocusTarget(EC_CardCameraFocusTarget::TableSurface);
}

FRotator AC_CardTableCameraActor::ComputeCurrentBaseRotation() const
{
	switch (FocusTarget)
	{
	case EC_CardCameraFocusTarget::LeftOpponent:  return LeftOpponentRotation;
	case EC_CardCameraFocusTarget::RightOpponent: return RightOpponentRotation;
	case EC_CardCameraFocusTarget::TableSurface:
	default:                                      return TableFocusRotation;
	}
}

void AC_CardTableCameraActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	float ParallaxYaw = 0.0f;
	float ParallaxPitch = 0.0f;

	if (APlayerController* PC = BoundPC.Get())
	{
		if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp))
		{
			SetFocusOnOpponent(true);
		}
		else if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown))
		{
			SetFocusTarget(EC_CardCameraFocusTarget::TableSurface);
		}

		float MouseX = 0.0f;
		float MouseY = 0.0f;
		int32 ViewW = 0;
		int32 ViewH = 0;
		PC->GetViewportSize(ViewW, ViewH);
		const bool bHasMouse = PC->GetMousePosition(MouseX, MouseY);

		if (PC->IsInputKeyDown(EKeys::RightMouseButton) && bHasMouse)
		{
			if (!bRightDragActive)
			{
				bRightDragActive = true;
				LastMousePos = FVector2D(MouseX, MouseY);
			}
			else
			{
				const FVector2D Delta = FVector2D(MouseX, MouseY) - LastMousePos;
				LastMousePos = FVector2D(MouseX, MouseY);
				ManualYawOffset = FMath::Clamp(ManualYawOffset + Delta.X * 0.14f, -32.0f, 32.0f);
				ManualPitchOffset = FMath::Clamp(ManualPitchOffset - Delta.Y * 0.10f, -16.0f, 18.0f);
			}
		}
		else
		{
			bRightDragActive = false;
			ManualYawOffset = FMath::FInterpTo(ManualYawOffset, 0.0f, DeltaSeconds, 3.0f);
			ManualPitchOffset = FMath::FInterpTo(ManualPitchOffset, 0.0f, DeltaSeconds, 3.0f);

			if (bHasMouse && ViewW > 0 && ViewH > 0)
			{
				const float NormX = FMath::Clamp((MouseX / static_cast<float>(ViewW)) * 2.0f - 1.0f, -1.0f, 1.0f);
				const float NormY = FMath::Clamp((MouseY / static_cast<float>(ViewH)) * 2.0f - 1.0f, -1.0f, 1.0f);
				ParallaxYaw = NormX * 4.5f;
				ParallaxPitch = -NormY * 2.8f;
			}
		}
	}

	if (const AC_CardGameTableActor* Table = BoundTable.Get())
	{
		const int32 LeftSeat = AC_CardGameTableActor::GetLeftRelativeSeatIndex(LocalSeatIndex);
		const int32 RightSeat = AC_CardGameTableActor::GetRightRelativeSeatIndex(LocalSeatIndex);
		LeftOpponentRotation = (Table->GetSeatFaceFocusWorldLocation(LeftSeat) - BaseEyeLocation).Rotation();
		LeftOpponentRotation.Roll = 0.0f;
		RightOpponentRotation = (Table->GetSeatFaceFocusWorldLocation(RightSeat) - BaseEyeLocation).Rotation();
		RightOpponentRotation.Roll = 0.0f;
	}

	const FRotator BaseRot = ComputeCurrentBaseRotation();
	FRotator TargetRot = BaseRot;
	TargetRot.Yaw += ManualYawOffset + ParallaxYaw;
	TargetRot.Pitch = FMath::Clamp(BaseRot.Pitch + ManualPitchOffset + ParallaxPitch, -64.0f, 12.0f);
	TargetRot.Roll = 0.0f;

	CurrentLookRotation = FMath::RInterpTo(CurrentLookRotation, TargetRot, DeltaSeconds, 7.0f);
	SetActorRotation(CurrentLookRotation);

	const bool bLookingAtOpp = (FocusTarget != EC_CardCameraFocusTarget::TableSurface);
	const FVector ForwardFlat = FRotator(0.0f, BaseRot.Yaw, 0.0f).Vector();
	const FVector TargetEye = BaseEyeLocation + ForwardFlat * (bLookingAtOpp ? -4.0f : 6.0f) + FVector(0.0f, 0.0f, bLookingAtOpp ? 3.0f : -2.0f);
	SetActorLocation(FMath::VInterpTo(GetActorLocation(), TargetEye, DeltaSeconds, 6.0f));

	const float TargetFOV = bLookingAtOpp ? OpponentFocusFOV : TableFocusFOV;
	CurrentFOV = FMath::FInterpTo(CurrentFOV, TargetFOV, DeltaSeconds, 6.0f);
	if (IsValid(CameraComponent)) CameraComponent->SetFieldOfView(CurrentFOV);
}
