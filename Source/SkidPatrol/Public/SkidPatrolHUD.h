// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SkidPatrolSettings.h"
#include "SkidPatrolHUD.generated.h"

class ASkidPatrolPlayerController;

/** Canvas text and the Modern aim ring: speed, controls hint, the control-scheme label. No UMG. */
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

	/** The one-line controls hint for a scheme. Classic and Modern differ; both name Tab. */
	static FString ControlsHintFor(ESkidControlScheme Scheme);

	static constexpr int32 ReticleSegments = 24;
	static constexpr float ReticleRadiusPx = 18.f;

	/** Pure: Segments points on a circle of Radius around Center, starting at angle zero and going counter-clockwise on screen. */
	static void ReticleRingPoints(FVector2D Center, float Radius, int32 Segments, TArray<FVector2D>& Out);

	UFUNCTION(BlueprintPure, Category = "Controls")
	FString GetSchemeLabelText() const;

private:
	const ASkidPatrolPlayerController* OwnerController() const;
	ESkidControlScheme ActiveScheme() const;
	void DrawAimReticle(ASkidPatrolPlayerController* PC, float Scale);
};
