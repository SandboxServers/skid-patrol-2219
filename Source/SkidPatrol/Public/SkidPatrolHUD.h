// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SkidPatrolSettings.h"
#include "SkidWeaponHeat.h"
#include "SkidMissionScore.h"
#include "SkidInterceptObjective.h"
#include "SkidPatrolHUD.generated.h"

class ASkidPatrolGameMode;
class ASkidPatrolPlayerController;
class USkidInterceptRun;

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

	/** Value over Max, clamped to [0, 1]. Zero for a non-positive maximum. */
	static float FillFraction(float Value, float Max);

	/** Heat as a fraction of the weapon's maximum. */
	static float HeatFill(const FSkidWeaponHeat& Heat, const FSkidWeaponSpec& Spec);

	/** Where the overheat lock clears on the heat bar, as a fraction of its length. */
	static float RestartNotch(const FSkidWeaponSpec& Spec);

	/** "OVERHEAT  READY IN 1.3 s": tenths of a second, rounded up. Empty when not locked or the ready time is zero. */
	static FString FormatOverheat(bool bOverheated, float ReadyInSeconds);

	/** "DRONE DOWN" while the wreck is up, otherwise empty. */
	static FString DroneStatusText(float WreckSecondsRemaining);

	/** Headline for a terminal state: "COURIER STOPPED", "COURIER THROUGH THE GATE" or "SKID DESTROYED". Empty while running. */
	static FString ResultHeadline(ESkidInterceptState State);

	/** "TIME 64.0 s", one decimal. */
	static FString FormatResultTime(double Seconds);

	/** "ARMOUR LOST 30%", a whole percent clamped to 0..100. */
	static FString FormatArmourLost(float Fraction);

	/** "GRADE A  750 PTS", or "GRADE Failed  <points> PTS" on a failed run. */
	static FString FormatGrade(const FSkidMissionResult& Result);

	/** "PAR 50 s". */
	static FString FormatPar(float ParSeconds);

	/** "Press R or <gamepad key> to retry". Both retry inputs are named, from the key's own display name. */
	static FString RetryLine();

	/** The six result lines in order: headline, time, armour lost, grade, par, retry. Pure. */
	static void ResultLines(ESkidInterceptState State, const FSkidMissionResult& Result, TArray<FString>& Out);

	/** The scene panel's four lines: speaker, line, "Line 2 of 6", and the Next and Skip prompt. Pure. */
	static void ScenePanelLines(const FString& Speaker, const FString& Line, int32 Index, int32 Count, TArray<FString>& Out);

	/** "Enter or A: Next    Backspace or B: Skip", from the keys' own display names. */
	static FString SceneControlsLine();

	/** Results panel scale: the viewport height over 1080, clamped to 0.5..2. */
	static float ResultPanelScale(float ViewportHeight);

	/** Panel size in pixels at a scale. */
	static FVector2D ResultPanelSize(float Scale);

	/** Top-left corner of the panel: centred horizontally, below the top margin. */
	static FVector2D ResultPanelTopLeft(FVector2D Viewport, float Scale);

	/** Height of the headline line in pixels at a scale. Never under 24 px at the smallest scale. */
	static float ResultHeadlineHeight(float Scale);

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
	void DrawWeaponHeat(ASkidPatrolPlayerController* PC, float Scale, UFont* Font);
	void DrawDroneBars(ASkidPatrolPlayerController* PC, float Scale, UFont* Font);
	void DrawInterceptResults(const USkidInterceptRun* Run, UFont* Font);
	/** The active scene's panel: a placeholder portrait, the speaker and line, and the Next and Skip prompt. */
	void DrawScenePanel(const ASkidPatrolGameMode* Mode, UFont* Font);
	void DrawResultGlyph(ESkidInterceptState State, FVector2D Center, float Scale, const FLinearColor& Color);
};
