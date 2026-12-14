// Skid Patrol 2219

#include "SkidPatrolPlayerController.h"
#include "SkidPatrolCameraManager.h"

ASkidPatrolPlayerController::ASkidPatrolPlayerController()
{
	PlayerCameraManagerClass = ASkidPatrolCameraManager::StaticClass();
	bShowMouseCursor = true;
}
