// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SkidModernControls.h"
#include "SkidPatrolSettings.h"
#include "SkidPatrolPlayerController.generated.h"

class UEnhancedInputComponent;
class UInputAction;
class UInputMappingContext;
class ASkidPatrolGameMode;
class ASkidPawn;
class USkidCombatComponent;
class USkidInterceptRun;

/**
 * One frame's raw input, plus the cursor ray and camera yaw. PlayerTick builds it from devices; tests build it
 * directly, so the controller's logic runs without a viewport or a keyboard.
 */
struct SKIDPATROL_API FSkidFrameInput
{
	/** Classic: -1..1. */
	float Throttle = 0.f;
	/** Classic: -1..1. */
	float Steer = 0.f;
	/** Modern keyboard or left stick, raw (not yet shaped). X right, Y forward in camera space. */
	FVector2D Move = FVector2D::ZeroVector;
	/** Modern right stick, raw. */
	FVector2D AimStick = FVector2D::ZeroVector;
	bool bBoost = false;
	/** Fire button held. Space, left mouse or the right trigger. */
	bool bFire = false;
	/** Reset pressed this frame. ApplyFrameInput runs the same path as the reset action before it applies the rest. */
	bool bReset = false;
	/** False when the cursor is outside the window or the ray could not be built. */
	bool bCursorValid = false;
	FVector CursorOrigin = FVector::ZeroVector;
	FVector CursorDir = FVector(1.f, 0.f, 0.f);
	/** The cursor's screen position in pixels. A change between frames is what marks the mouse as the active aim device. */
	FVector2D CursorScreen = FVector2D::ZeroVector;
	/** Camera yaw in degrees. Modern intent is mapped through it. */
	float CameraYawDeg = 0.f;
};

/**
 * Owns the skid's input: eight actions, a Classic and a Modern mapping context, and the scheme switch.
 * Exactly one context is active. Every action is bound once on the input component, whatever the scheme.
 * The course override from the game mode sets the starting scheme; a runtime choice (Tab or the setting) wins from then on.
 */
UCLASS()
class SKIDPATROL_API ASkidPatrolPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ASkidPatrolPlayerController();

	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;

	/** Binds the skid actions and the scene actions to an input component. Idempotent for the same component. */
	void BindSkidActions(UEnhancedInputComponent* EnhancedInput);

	void OnResetPressed();
	void OnQuitPressed();
	void OnToggleSchemePressed();

	/** Advance and Skip. Routed to the game mode's scene flow; a no-op when no scene is active. Ignored while unfocused. */
	void OnAdvancePressed();
	void OnSkipPressed();

	/**
	 * Window focus. Losing focus drops held input at once and ignores scene input until focus returns, so a mashed key
	 * held through a focus change cannot stick. Called by the activation delegate, and directly by tests.
	 */
	void SetWindowFocused(bool bFocused);
	bool IsWindowFocused() const { return bWindowFocused; }

	/** Binds the game mode's intercept run to the possessed skid, if there is one. Safe to call repeatedly. */
	void AttachInterceptRun();

	/** Locks gameplay input (the run's terminal state). Held input clears at once, so the skid coasts and fires nothing. */
	void SetGameplayInputLocked(bool bLocked);
	bool IsGameplayInputLocked() const { return bGameplayInputLocked; }

	/** Applies one frame of input: the scheme's intent or throttle, then the aim. Called by PlayerTick. */
	void ApplyFrameInput(const FSkidFrameInput& In);

	/**
	 * A scripted source supplies the frame in place of the devices (the capture hook). It returns false for a tick with no
	 * frame; that tick is neutral. While a source is set, device input, Reset, Quit, Tab, the settings scheme and Fire taps
	 * are ignored, so a capture run cannot be steered by hand.
	 */
	using FScriptedInputSource = TFunction<bool(FSkidFrameInput&)>;
	void SetScriptedInputSource(FScriptedInputSource Source);
	void ClearScriptedInputSource();
	bool IsScriptedInput() const;

	/** Switches scheme mid-run. Keeps velocity, heading, position and boost cap; clears held input; holds the aim. */
	UFUNCTION(BlueprintCallable, Category = "Controls")
	void SetControlScheme(ESkidControlScheme NewScheme);

	UFUNCTION(BlueprintCallable, Category = "Controls")
	void ToggleControlScheme();

	/** The runtime scheme when one was chosen, otherwise the game mode's effective scheme. */
	UFUNCTION(BlueprintPure, Category = "Controls")
	ESkidControlScheme GetActiveScheme() const;

	/** True while the game-mode override sets the scheme and no runtime choice has been made. */
	UFUNCTION(BlueprintPure, Category = "Controls")
	bool IsCourseOverrideActive() const;

	UFUNCTION(BlueprintPure, Category = "Controls")
	FVector2D GetAimPoint() const { return Aim.AimPoint; }

	UFUNCTION(BlueprintPure, Category = "Controls")
	bool HasAim() const { return Aim.bHasAim; }

	UFUNCTION(BlueprintPure, Category = "Controls")
	int32 GetSchemeSwitchCount() const { return SchemeSwitchCount; }

	const UInputMappingContext* GetClassicContext() const { return ClassicContext; }
	const UInputMappingContext* GetModernContext() const { return ModernContext; }
	/** The context currently added, or null before possession. */
	const UInputMappingContext* GetActiveContext() const;

	/** Nine actions: the eight movement, reset, quit and scheme actions, plus fire. */
	TArray<UInputAction*> GetSkidActions() const;
	/** The two scene actions, Advance and Skip. Kept apart from GetSkidActions. */
	TArray<UInputAction*> GetSceneActions() const;
	UInputAction* GetFireAction() const { return FireAction; }
	/** The gun on the possessed skid, or null before possession. */
	USkidCombatComponent* GetCombat() const;
	int32 CountBindingsFor(const UInputAction* Action) const;
	/** Counts this controller's contexts that are active in the local player's Enhanced Input subsystem. */
	int32 CountActiveMappingContexts() const;

protected:
	virtual void SetupInputComponent() override;

private:
	void BuildInput();
	/** Removes both contexts and adds the one for Scheme, with held keys rebuilt from device state. */
	void ApplyContextFor(ESkidControlScheme Scheme);
	void OnSettingsSchemeChanged(ESkidControlScheme NewScheme);
	const ASkidPatrolGameMode* GetSkidGameMode() const;
	/** The game mode's intercept run, or null on a practice course. */
	USkidInterceptRun* GetActiveRun() const;
	FSkidFrameInput SampleFrameInput() const;
	void OnFirePressed();
	/** The reset path: the pawn's reset and the gun's. Shared by the reset action and a scripted reset frame. */
	void DoReset();
	/** Adds the gun, its feedback presenter and the step binding to the pawn. Safe to call on every possession. */
	void EnsureCombatRig(ASkidPawn* Skid);
	/** Registers the game mode's practice drone with the gun. Cheap and repeatable. */
	void EnsureDroneRegistered();
	/** Retry: through the game mode when there is a run (it ends any scene first), otherwise the practice reset. */
	void RetryRun();
	/** True while the game mode holds the run for a scene. */
	bool IsRunHeld() const;
	void HandleActivationChanged(bool bActive);

	float ReadAxis(const UInputAction* Action) const;
	FVector2D ReadAxis2D(const UInputAction* Action) const;
	bool ReadButton(const UInputAction* Action) const;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ThrottleAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> SteerAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> AimStickAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> BoostAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ResetAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> QuitAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ToggleSchemeAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> FireAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> AdvanceAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> SkipAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> ClassicContext;
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> ModernContext;

	TWeakObjectPtr<UEnhancedInputComponent> BoundInputComponent;
	bool bInputBuilt = false;
	bool bSettingsBound = false;
	bool bContextApplied = false;
	ESkidControlScheme AppliedScheme = ESkidControlScheme::Classic;

	/** Set by Tab or the settings. Wins over the game mode's override from then on. */
	TOptional<ESkidControlScheme> RuntimeScheme;
	int32 SchemeSwitchCount = 0;
	FSkidAimState Aim;

	/** The cursor position seen on the last frame with a valid cursor, to tell a moved mouse from a resting one. */
	TOptional<FVector2D> LastCursorScreen;
	/** True while the mouse is the last device to set aim. The ray is then re-evaluated every frame (the camera moves under it). */
	bool bMouseAimActive = false;

	/** Set when the intercept run ends. Input is zeroed until the run restarts. */
	bool bGameplayInputLocked = false;

	/** False while the window is unfocused. Gameplay input is zeroed and scene input is ignored. */
	bool bWindowFocused = true;
	FDelegateHandle ActivationHandle;
	FScriptedInputSource ScriptedSource;
	/** Fire was held on the last scripted tick. A rising edge latches one fire tap, as the device action does. */
	bool bScriptedFirePrev = false;
};
