// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidStoryRows.h"

/** Orders a scene's dialogue lines and drops mature lines unless the player opted in. */
struct SKIDPATROLSTORY_API FSkidScenePlayer
{
	static TArray<const FSkidDialogueRow*> LinesForScene(const UDataTable& Dialogue, FName Scene, bool bMatureContent);
};
