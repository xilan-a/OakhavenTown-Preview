#include "Data/CGAS_InputConfig.h"
#include "CoreGAS.h"
#include "InputAction.h"

const UInputAction* UCGAS_InputConfig::FindNativeInputActionForTag(const FGameplayTag& InputTag, bool bLogNotFound) const
{
	if (!InputTag.IsValid()) return nullptr;

	for (const FCGAS_InputAction& Action : AbilityInputActions)
	{
		if (Action.InputAction && Action.InputTag == InputTag) return Action.InputAction.Get();
	}

	if (bLogNotFound)
	{
		UE_LOG(LogCoreGAS, Warning, TEXT("Can't find NativeInputAction for InputTag [%s] on InputConfig [%s]"), *InputTag.ToString(), *GetNameSafe(this));
	}

	return nullptr;
}

FGameplayTag UCGAS_InputConfig::FindInputTagForAction(const UInputAction* InputAction, bool bLogNotFound) const
{
	if (InputAction)
	{
		for (const FCGAS_InputAction& Entry : AbilityInputActions)
		{
			if (Entry.InputAction == InputAction && Entry.InputTag.IsValid()) return Entry.InputTag;
		}
	}

	if (bLogNotFound)
	{
		UE_LOG(LogCoreGAS, Warning, TEXT("Can't find InputTag for InputAction [%s] on InputConfig [%s]"), *GetNameSafe(InputAction), *GetNameSafe(this));
	}

	return FGameplayTag();
}
