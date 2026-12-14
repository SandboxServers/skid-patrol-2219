// Skid Patrol 2219

#include "SkidPatrolGameMode.h"
#include "SkidPatrolPlayerController.h"

ASkidPatrolGameMode::ASkidPatrolGameMode()
{
	PlayerControllerClass = ASkidPatrolPlayerController::StaticClass();
}
