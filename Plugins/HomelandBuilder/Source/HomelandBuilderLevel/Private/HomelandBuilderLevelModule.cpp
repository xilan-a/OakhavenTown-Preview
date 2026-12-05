// Copyright Epic Games, Inc. All Rights Reserved.

#include "HomelandBuilderLevelModule.h"
#include "Actors/HB_DemoSignboardActor.h"
#include "Actors/HB_DemoSoilActors.h"
#include "Actors/HB_DemoStatefulGadgetActor.h"
#include "Actors/HB_BuildStationActor.h"
#include "Actors/HBF_SoilActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UObject/UObjectIterator.h"

void FHomelandBuilderLevelModule::StartupModule()
{
	for (TObjectIterator<UWorld> WorldIt; WorldIt; ++WorldIt)
	{
		UWorld* World = *WorldIt;
		if (!IsValid(World) || World->WorldType != EWorldType::Editor) continue;
		for (TActorIterator<AActor> ActorIt(World); ActorIt; ++ActorIt)
		{
			AActor* Actor = *ActorIt;
			if (!IsValid(Actor)) continue;
			if (Actor->IsA<AHB_DemoSignboardActor>()
				|| Actor->IsA<AHB_BuildStationActor>()
				|| Actor->IsA<AHB_DemoStatefulGadgetActor>()
				|| Actor->IsA<AHBF_SoilActor>()
				|| Actor->IsA<AHB_DemoPedestalTableActor>())
			{
				Actor->OnConstruction(Actor->GetActorTransform());
			}
		}
	}
}

void FHomelandBuilderLevelModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FHomelandBuilderLevelModule, HomelandBuilderLevel)
