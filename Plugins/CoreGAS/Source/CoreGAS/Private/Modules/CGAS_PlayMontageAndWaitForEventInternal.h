#pragma once

#include "CoreMinimal.h"

namespace CGAS_PlayMontageTaskPrivate
{
	/** Keep the ordering testable: an active montage instance must exist before delegates bind. */
	inline bool PlayThenBind(
		const TFunctionRef<float()>& PlayMontage,
		const TFunctionRef<bool()>& BindMontageDelegates)
	{
		return PlayMontage() > 0.f && BindMontageDelegates();
	}
}
