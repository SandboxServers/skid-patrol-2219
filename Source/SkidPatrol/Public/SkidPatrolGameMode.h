// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SkidPatrolSettings.h"
#include "SkidPatrolGameMode.generated.h"

UCLASS()
class SKIDPATROL_API ASkidPatrolGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASkidPatrolGameMode();

	/** This course runs Classic regardless of the project default. Settings are never written. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Controls")
	bool bOverrideControlScheme = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Controls", meta = (EditCondition = "bOverrideControlScheme"))
	ESkidControlScheme ControlSchemeOverride = ESkidControlScheme::Classic;

	/** The override when set, otherwise the project's ControlScheme. Read-only. */
	UFUNCTION(BlueprintPure, Category = "Controls")
	ESkidControlScheme GetEffectiveControlScheme() const;
};
