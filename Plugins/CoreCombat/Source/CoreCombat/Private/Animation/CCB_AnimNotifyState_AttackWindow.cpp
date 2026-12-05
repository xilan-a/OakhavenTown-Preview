// Copyright Cooker Game. All Rights Reserved.

#include "Animation/CCB_AnimNotifyState_AttackWindow.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

void UAnimNotifyState_CCB_AttackWindow::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (!IsValid(Owner) || !Owner->HasAuthority()) return;

	UCCB_CombatComponent* Combat = Owner->FindComponentByClass<UCCB_CombatComponent>();
	if (!IsValid(Combat)) return;

	Combat->SetActiveAttackWindowIndex(WindowIndex);
	Combat->OpenAttackWindow();
}

void UAnimNotifyState_CCB_AttackWindow::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (!IsValid(Owner) || !Owner->HasAuthority()) return;

	UCCB_CombatComponent* Combat = Owner->FindComponentByClass<UCCB_CombatComponent>();
	if (!IsValid(Combat)) return;

	Combat->TickAttackWindow();
}

void UAnimNotifyState_CCB_AttackWindow::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (!IsValid(Owner) || !Owner->HasAuthority()) return;

	UCCB_CombatComponent* Combat = Owner->FindComponentByClass<UCCB_CombatComponent>();
	if (!IsValid(Combat)) return;

	Combat->CloseAttackWindow();
}

FString UAnimNotifyState_CCB_AttackWindow::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("CCB Attack Window [%d]"), WindowIndex);
}
