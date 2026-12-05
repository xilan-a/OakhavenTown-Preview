#include "UI/CGAS_WidgetBase.h"
#include "UI/CGAS_ViewModelBase.h"
#include "CoreGAS.h"
#include "MVVMSubsystem.h"
#include "View/MVVMView.h"
#include "Engine/Engine.h"

void UCGAS_WidgetBase::NativeConstruct()
{
	Super::NativeConstruct();

	// [CGAS-P2-03] 若 SetViewModel 在 Construct 前被调用且当时 UMVVMView 尚未就绪，构造完成后自动补绑
	if (ViewModel && !bViewModelBoundToMVVM)
	{
		bViewModelBoundToMVVM = TryBindViewModelToMVVM(ViewModel);
	}
}

void UCGAS_WidgetBase::SetViewModel(UCGAS_ViewModelBase* InViewModel)
{
	if (ViewModel == InViewModel && bViewModelBoundToMVVM) return;

	const bool bChanged = (ViewModel != InViewModel);
	ViewModel = InViewModel;
	bViewModelBoundToMVVM = TryBindViewModelToMVVM(InViewModel);

	if (bChanged)
	{
		K2_OnViewModelSet();
	}
}

bool UCGAS_WidgetBase::TryBindViewModelToMVVM(UCGAS_ViewModelBase* InViewModel)
{
	if (!InViewModel) return true;
	if (!GEngine || !GEngine->GetEngineSubsystem<UMVVMSubsystem>()) return false;

	UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(this);
	if (!View) return false;

	const bool bBound = View->SetViewModel(ViewModelName, InViewModel);
	if (!bBound)
	{
		UE_LOG(LogCoreGAS, Warning, TEXT("[CGAS_WidgetBase] Failed to bind ViewModel '%s' to MVVM slot '%s' on Widget '%s'. Check ViewModelName in UMG."),
			*GetNameSafe(InViewModel), *ViewModelName.ToString(), *GetNameSafe(this));
	}
	return bBound;
}
