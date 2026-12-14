// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "SkidPatrolSettings.generated.h"

/** Classic: tank-style steering and a low-res post-process. Modern: twin-stick. */
UENUM(BlueprintType)
enum class ESkidControlScheme : uint8
{
	Classic,
	Modern
};

/** Project-wide game settings. Project Settings > Game > Skid Patrol. */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Skid Patrol"))
class SKIDPATROLCORE_API USkidPatrolSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	USkidPatrolSettings();

	/** Mature content (strong language, graphic injury) is off unless the player opts in. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Content")
	bool bMatureContent = false;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Controls")
	ESkidControlScheme ControlScheme = ESkidControlScheme::Modern;

	/** Camera tilt from straight down, in degrees. The design keeps it between 10 and 15. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Camera", meta = (ClampMin = "10", ClampMax = "15"))
	float CameraTiltDegrees = 12.f;

	static const USkidPatrolSettings& Get() { return *GetDefault<USkidPatrolSettings>(); }
};
