// Skid Patrol 2219

#include "SkidPatrolGameMode.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPatrolHUD.h"
#include "SkidPawn.h"

ASkidPatrolGameMode::ASkidPatrolGameMode()
{
	PlayerControllerClass = ASkidPatrolPlayerController::StaticClass();
	DefaultPawnClass = ASkidPawn::StaticClass();
	HUDClass = ASkidPatrolHUD::StaticClass();
	bStartPlayersAsSpectators = false;
}

ESkidControlScheme ASkidPatrolGameMode::GetEffectiveControlScheme() const
{
	return bOverrideControlScheme ? ControlSchemeOverride : USkidPatrolSettings::Get().ControlScheme;
}
