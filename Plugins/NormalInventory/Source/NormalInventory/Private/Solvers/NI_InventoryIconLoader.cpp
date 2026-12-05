#include "Solvers/NI_InventoryIconLoader.h"

TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>>&
NI_InventoryIconLoader::Private::GetHandleCache()
{
	// 进程级缓存：首个请求的线程（典型是 GameThread）初始化；后续调用都共享同一份。
	// 仅在 GameThread 上读写（Widget 刷新都在 GameThread），所以不需要加锁。
	static TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>> HandleCache;
	return HandleCache;
}

TMap<FSoftObjectPath, TArray<TFunction<void()>>>&
NI_InventoryIconLoader::Private::GetPendingCallbacks()
{
	static TMap<FSoftObjectPath, TArray<TFunction<void()>>> PendingCallbacks;
	return PendingCallbacks;
}

TMap<TWeakObjectPtr<const UWidget>, FSoftObjectPath>&
NI_InventoryIconLoader::Private::GetWidgetExpectedIconMap()
{
	static TMap<TWeakObjectPtr<const UWidget>, FSoftObjectPath> WidgetExpectedIconMap;
	return WidgetExpectedIconMap;
}

void NI_InventoryIconLoader::ClearHandleCache()
{
	TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>>& Cache = Private::GetHandleCache();
	for (TPair<FSoftObjectPath, TSharedPtr<FStreamableHandle>>& Pair : Cache)
	{
		if (Pair.Value.IsValid() && Pair.Value->IsLoadingInProgress())
		{
			Pair.Value->CancelHandle();
		}
	}
	Cache.Empty();
	Private::GetPendingCallbacks().Empty();
	Private::GetWidgetExpectedIconMap().Empty();
}
