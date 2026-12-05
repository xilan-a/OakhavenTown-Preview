// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

/**
 * RAII temporary UWorld wrapper for automation tests.
 * Guarantees CleanupWorld(), DestroyWorld(false), and optional WorldContext teardown
 * on all exit paths (including early test failures).
 */
struct FCCB_ScopedTestWorld
{
	UWorld* World = nullptr;
	bool bRegisteredWorldContext = false;

	explicit FCCB_ScopedTestWorld(const TCHAR* WorldName = nullptr, bool bRegisterContext = false)
	{
		World = UWorld::CreateWorld(EWorldType::Game, false, WorldName ? FName(WorldName) : NAME_None);
		if (World && bRegisterContext && GEngine)
		{
			FWorldContext& WorldCtx = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldCtx.SetCurrentWorld(World);
			bRegisteredWorldContext = true;
		}
	}

	FCCB_ScopedTestWorld(const FCCB_ScopedTestWorld&) = delete;
	FCCB_ScopedTestWorld& operator=(const FCCB_ScopedTestWorld&) = delete;

	~FCCB_ScopedTestWorld()
	{
		if (!World) return;
		if (bRegisteredWorldContext && GEngine)
		{
			GEngine->DestroyWorldContext(World);
		}
		World->CleanupWorld();
		World->DestroyWorld(false);
		World = nullptr;
	}

	UWorld* Get() const { return World; }
	UWorld* operator->() const { return World; }
	bool IsValid() const { return World != nullptr; }
	explicit operator bool() const { return World != nullptr; }
};
