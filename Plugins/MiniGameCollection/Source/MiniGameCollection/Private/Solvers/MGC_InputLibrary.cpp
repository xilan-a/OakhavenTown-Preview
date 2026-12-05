// Copyright @Cooker Dev

#include "Solvers/MGC_InputLibrary.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Engine/LocalPlayer.h"

namespace
{
	UInputAction* MakeAxisAction(UObject* Outer, const TCHAR* Name, EInputActionValueType ValueType)
	{
		(void)Name;
		UInputAction* Action = NewObject<UInputAction>(Outer);
		Action->ValueType = ValueType;
		return Action;
	}

	UInputModifierSwizzleAxis* MakeSwizzle(UObject* Outer, EInputAxisSwizzle Order)
	{
		UInputModifierSwizzleAxis* Modifier = NewObject<UInputModifierSwizzleAxis>(Outer);
		Modifier->Order = Order;
		return Modifier;
	}

	UInputModifierNegate* MakeNegate(UObject* Outer, bool bX, bool bY, bool bZ)
	{
		UInputModifierNegate* Modifier = NewObject<UInputModifierNegate>(Outer);
		Modifier->bX = bX;
		Modifier->bY = bY;
		Modifier->bZ = bZ;
		return Modifier;
	}

	/** 键 → Axis2D.X（前进）；bNegate 时取负（后退） */
	void MapForward(UInputMappingContext* Context, UInputAction* Action, const FKey& Key, bool bNegate)
	{
		FEnhancedActionKeyMapping& Mapping = Context->MapKey(Action, Key);
		if (bNegate)
		{
			Mapping.Modifiers.Add(MakeNegate(Context, true, false, false));
		}
	}

	/** 键 → Axis2D.Y（右移）；bNegate 时取负（左移）。注意：键盘原始信号在 X 分量，取负必须先于 Swizzle（之后信号已位于 Y，再 Negate(X) 是空操作） */
	void MapRight(UInputMappingContext* Context, UInputAction* Action, const FKey& Key, bool bNegate)
	{
		FEnhancedActionKeyMapping& Mapping = Context->MapKey(Action, Key);
		if (bNegate)
		{
			Mapping.Modifiers.Add(MakeNegate(Context, true, false, false));
		}
		Mapping.Modifiers.Add(MakeSwizzle(Context, EInputAxisSwizzle::YXZ));
	}
}

UInputMappingContext* UMGC_InputLibrary::BuildMoveContext(UObject* Outer, TObjectPtr<UInputAction>& OutMove, TObjectPtr<UInputAction>& OutJump)
{
	UInputMappingContext* Context = NewObject<UInputMappingContext>(Outer);
	OutMove = MakeAxisAction(Outer, TEXT("IA_MGCMove"), EInputActionValueType::Axis2D);
	OutJump = MakeAxisAction(Outer, TEXT("IA_MGCJump"), EInputActionValueType::Boolean);

	// 约定：Axis2D.X = 前进，Axis2D.Y = 右移
	MapForward(Context, OutMove, EKeys::W, false);
	MapForward(Context, OutMove, EKeys::S, true);
	MapRight(Context, OutMove, EKeys::D, false);
	MapRight(Context, OutMove, EKeys::A, true);

	// 手柄左摇杆：官方模板惯例原始 Y 轴上推为 -1（经典模板 MoveForward 对 Gamepad_LeftY 用 Scale=-1.0），
	// 先取负 Y 再交换到我们的 X=前/Y=右（审计 BUG-11；行为变更：若实测手柄原本方向正确，删除此处 Negate 即可一处回退）
	{
		FEnhancedActionKeyMapping& Mapping = Context->MapKey(OutMove, EKeys::Gamepad_Left2D);
		Mapping.Modifiers.Add(MakeNegate(Context, false, true, false));
		Mapping.Modifiers.Add(MakeSwizzle(Context, EInputAxisSwizzle::YXZ));
	}

	Context->MapKey(OutJump, EKeys::SpaceBar);
	Context->MapKey(OutJump, EKeys::Gamepad_FaceButton_Bottom);
	return Context;
}

UInputMappingContext* UMGC_InputLibrary::BuildShooterContext(UObject* Outer, TObjectPtr<UInputAction>& OutMove, TObjectPtr<UInputAction>& OutLook, TObjectPtr<UInputAction>& OutFire, TObjectPtr<UInputAction>& OutAds, TObjectPtr<UInputAction>& OutReload, TObjectPtr<UInputAction>& OutJump)
{
	UInputMappingContext* Context = BuildMoveContext(Outer, OutMove, OutJump);

	OutLook = MakeAxisAction(Outer, TEXT("IA_MGCLook"), EInputActionValueType::Axis2D);

	// 鼠标：原始 Y 正值 = 向下（屏幕坐标），这里取负 Y，使代码侧 V.Y 正 = 抬头
	{
		FEnhancedActionKeyMapping& Mapping = Context->MapKey(OutLook, EKeys::Mouse2D);
		Mapping.Modifiers.Add(MakeNegate(Context, false, true, false));
	}
	// 手柄右摇杆：原始 Y 轴上推为 -1（同左摇杆惯例），取负使代码侧 V.Y 正 = 抬头，与上方鼠标映射一致（审计 BUG-11）
	{
		FEnhancedActionKeyMapping& Mapping = Context->MapKey(OutLook, EKeys::Gamepad_Right2D);
		Mapping.Modifiers.Add(MakeNegate(Context, false, true, false));
	}

	OutFire = MakeAxisAction(Outer, TEXT("IA_MGCFire"), EInputActionValueType::Boolean);
	Context->MapKey(OutFire, EKeys::LeftMouseButton);
	Context->MapKey(OutFire, EKeys::Gamepad_RightTrigger);

	OutAds = MakeAxisAction(Outer, TEXT("IA_MGCAds"), EInputActionValueType::Boolean);
	Context->MapKey(OutAds, EKeys::RightMouseButton);
	Context->MapKey(OutAds, EKeys::Gamepad_LeftTrigger);

	OutReload = MakeAxisAction(Outer, TEXT("IA_MGCReload"), EInputActionValueType::Boolean);
	Context->MapKey(OutReload, EKeys::R);
	Context->MapKey(OutReload, EKeys::Gamepad_FaceButton_Left);

	return Context;
}

UInputMappingContext* UMGC_InputLibrary::BuildTableContext(UObject* Outer, TObjectPtr<UInputAction>& OutZoom, TObjectPtr<UInputAction>& OutPrimary, TObjectPtr<UInputAction>& OutLook, TObjectPtr<UInputAction>& OutOrbit)
{
	UInputMappingContext* Context = NewObject<UInputMappingContext>(Outer);

	// 滚轮：Axis1D（正 = 上滚 = 拉近）
	OutZoom = MakeAxisAction(Outer, TEXT("IA_MGCTableZoom"), EInputActionValueType::Axis1D);
	Context->MapKey(OutZoom, EKeys::MouseWheelAxis);

	// 主键：左键（桌面拾取/落子）；触摸屏点击同键映射
	OutPrimary = MakeAxisAction(Outer, TEXT("IA_MGCTablePrimary"), EInputActionValueType::Boolean);
	Context->MapKey(OutPrimary, EKeys::LeftMouseButton);
	Context->MapKey(OutPrimary, EKeys::Gamepad_FaceButton_Bottom);

	// 鼠标增量：Axis2D（右键拖拽旋转用；Y 屏幕向下为正，Pawn 侧取负上抬）
	OutLook = MakeAxisAction(Outer, TEXT("IA_MGCTableLook"), EInputActionValueType::Axis2D);
	{
		FEnhancedActionKeyMapping& Mapping = Context->MapKey(OutLook, EKeys::Mouse2D);
		Mapping.Modifiers.Add(MakeNegate(Context, false, true, false));
	}

	// 右键：按住拖拽旋转
	OutOrbit = MakeAxisAction(Outer, TEXT("IA_MGCTableOrbit"), EInputActionValueType::Boolean);
	Context->MapKey(OutOrbit, EKeys::RightMouseButton);

	return Context;
}

UInputMappingContext* UMGC_InputLibrary::BuildCardContext(UObject* Outer,
	TObjectPtr<UInputAction>& OutPlay, TObjectPtr<UInputAction>& OutPass,
	TObjectPtr<UInputAction>& OutHit, TObjectPtr<UInputAction>& OutStand, TObjectPtr<UInputAction>& OutDouble,
	TObjectPtr<UInputAction>& OutBid1, TObjectPtr<UInputAction>& OutBid2, TObjectPtr<UInputAction>& OutBid3)
{
	UInputMappingContext* Context = NewObject<UInputMappingContext>(Outer);

	auto MakeBoolAction = [&](const TCHAR* Name)
	{
		(void)Name;
		UInputAction* Action = NewObject<UInputAction>(Outer);
		Action->ValueType = EInputActionValueType::Boolean;
		return Action;
	};

	OutPlay = MakeBoolAction(TEXT("IA_MGCCardPlay"));
	Context->MapKey(OutPlay, EKeys::SpaceBar);
	// 新契约：OutPlay 手柄键从 FaceButton_Bottom 改为 FaceButton_Left（键盘 SpaceBar 不变；其余键位全部不动）
	Context->MapKey(OutPlay, EKeys::Gamepad_FaceButton_Left);

	OutPass = MakeBoolAction(TEXT("IA_MGCCardPass"));
	Context->MapKey(OutPass, EKeys::P);
	Context->MapKey(OutPass, EKeys::Gamepad_FaceButton_Right);

	OutHit = MakeBoolAction(TEXT("IA_MGCCardHit"));
	Context->MapKey(OutHit, EKeys::H);
	Context->MapKey(OutHit, EKeys::Gamepad_FaceButton_Bottom);

	OutStand = MakeBoolAction(TEXT("IA_MGCCardStand"));
	Context->MapKey(OutStand, EKeys::S);
	Context->MapKey(OutStand, EKeys::Gamepad_FaceButton_Right);

	OutDouble = MakeBoolAction(TEXT("IA_MGCCardDouble"));
	Context->MapKey(OutDouble, EKeys::D);
	Context->MapKey(OutDouble, EKeys::Gamepad_FaceButton_Top);

	OutBid1 = MakeBoolAction(TEXT("IA_MGCCardBid1"));
	Context->MapKey(OutBid1, EKeys::One);
	Context->MapKey(OutBid1, EKeys::Gamepad_DPad_Left);

	OutBid2 = MakeBoolAction(TEXT("IA_MGCCardBid2"));
	Context->MapKey(OutBid2, EKeys::Two);
	Context->MapKey(OutBid2, EKeys::Gamepad_DPad_Down);

	OutBid3 = MakeBoolAction(TEXT("IA_MGCCardBid3"));
	Context->MapKey(OutBid3, EKeys::Three);
	Context->MapKey(OutBid3, EKeys::Gamepad_DPad_Right);

	return Context;
}

void UMGC_InputLibrary::AddContextToLocalPlayer(UInputMappingContext* Context, APlayerController* PlayerController, int32 Priority)
{
	if (!Context || !PlayerController) return;

	if (const ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			Subsystem->AddMappingContext(Context, Priority);
		}
	}
}

void UMGC_InputLibrary::RemoveContextFromLocalPlayer(UInputMappingContext* Context, APlayerController* PlayerController)
{
	if (!Context || !PlayerController) return;

	if (const ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			Subsystem->RemoveMappingContext(Context);
		}
	}
}
