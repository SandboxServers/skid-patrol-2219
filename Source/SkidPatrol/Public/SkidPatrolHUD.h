// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SkidPatrolSettings.h"
#include "SkidPatrolHUD.generated.h"

/** Canvas text only: speed, controls hint and the control-scheme label. No UMG. */
UCLASS()
class SKIDPATROL_API ASkidPatrolHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	/** Whole m/s, for example "SPEED 24 m/s" for 2449 cm/s. */
	static FString FormatSpeed(float CmPerSec);

	/** "Controls: Classic (course override)" when overridden, otherwise "Controls: Classic" or "Controls: Modern". */
	static FString SchemeLabel(ESkidControlScheme Scheme, bool bOverride);

	static constexpr TCHAR ControlsHint[] = TEXT("W/S thrust\u00B7reverse   A/D turn   Shift boost-drift   R reset   Esc quit");

	UFUNCTION(BlueprintPure, Category = "Controls")
	FString GetSchemeLabelText() const;
};
