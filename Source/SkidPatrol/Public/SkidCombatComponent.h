// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SkidCombatFeedback.h"
#include "SkidShotTarget.h"
#include "SkidWeaponHeat.h"
#include "SkidWeaponTrigger.h"
#include "UObject/ScriptInterface.h"
#include "UObject/WeakInterfacePtr.h"
#include "SkidCombatComponent.generated.h"

class ASkidPawn;
class USkidCourierRoute;
class USkidHoverMovementComponent;

DECLARE_MULTICAST_DELEGATE(FSkidCombatResetNative);

/**
 * The skid's gun. It runs on the movement component's fixed step, so cadence and heat agree at any frame rate.
 * Each step: heat (fire decision), then the shot, then overheat and ready events, then the practice targets.
 */
UCLASS(ClassGroup = (Skid), meta = (BlueprintSpawnableComponent))
class SKIDPATROL_API USkidCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USkidCombatComponent();

	UPROPERTY(EditAnywhere, Category = "Weapon")
	FSkidWeaponSpec WeaponSpec;

	/** Fire button held this frame. Sampled once per frame; the fixed steps that follow read it. */
	void SetFireHeld(bool bHeld);

	/** A press event. Fires on the next step even if the press was shorter than a frame. */
	void LatchFireTap();

	/** Classic aims along the heading. Modern passes bUseAimPoint and the aim point on the hover plane. */
	void SetAimSource(bool bUseAimPoint, FVector2D InAimPoint);

	/** Adds a shot target. Duplicates are ignored. Practice drones and the courier both register here. */
	void RegisterTarget(TScriptInterface<ISkidShotTarget> Target);
	void UnregisterTarget(TScriptInterface<ISkidShotTarget> Target);

	/**
	 * The course the lane rule reads. Held weakly. Null means no gating, so the practice course is unchanged. Set by the
	 * intercept run; the practice course leaves it null.
	 */
	void SetLaneContext(const USkidCourierRoute* Route);

	/** Subscribes to the movement's fixed step. Binding again replaces the old subscription. */
	void BindToStepSource(USkidHoverMovementComponent* Source);
	void UnbindFromStepSource();

	/**
	 * Subscribes to the pawn's reset broadcast so a moved skid drops its trigger and fire latch. Binding again replaces
	 * the old subscription. Heat is not touched here; ResetCombat clears it.
	 */
	void BindToPawnReset(ASkidPawn* Skid);

	/** Clears heat, the overheat lock, the trigger, the shot log and the blocked-cue clock, then resets the drones. */
	void ResetCombat();

	const FSkidWeaponHeat& GetHeat() const { return Heat; }
	const FSkidWeaponSpec& GetSpec() const { return WeaponSpec; }
	int64 GetStepsSeen() const { return StepsSeen; }
	int32 GetShotCount() const { return ShotCount; }
	/** Shots that hit a lane-gated target from outside its lane. Counts every blocked shot, whether or not it raised a cue. */
	int32 GetShotBlockedCount() const { return ShotBlockedCount; }
	const TArray<int64>& GetShotStepLog() const { return ShotStepLog; }
	AActor* GetLastShotHit() const { return LastShotHit.Get(); }

	static constexpr int32 MaxShotLogEntries = 256;

	/** At most one ShotBlocked cue per this many simulated seconds. Counted on the fixed step, so it agrees at any FPS. */
	UPROPERTY(EditAnywhere, Category = "Weapon", meta = (ClampMin = "0.0"))
	float ShotBlockedMinIntervalSeconds = 0.5f;

	FSkidCombatFeedbackNative OnFeedbackNative;
	FSkidCombatResetNative OnCombatReset;

	UPROPERTY(BlueprintAssignable, Category = "Weapon")
	FSkidCombatFeedbackDynamic OnFeedback;

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void HandleFixedStep(float StepSeconds, int64 StepIndex);
	void HandlePawnReset();
	void FireShot(int64 StepIndex);
	void Raise(ESkidCombatFeedback Event);
	void RaiseShotBlocked();

	UPROPERTY(VisibleAnywhere, Category = "Weapon")
	FSkidWeaponHeat Heat;

	FSkidWeaponTrigger Trigger;
	TArray<TWeakInterfacePtr<ISkidShotTarget>> Targets;
	TWeakObjectPtr<const USkidCourierRoute> LaneRoute;
	float BlockedCueCooldownSeconds = 0.f;
	int32 ShotBlockedCount = 0;
	TWeakObjectPtr<USkidHoverMovementComponent> StepSource;
	FDelegateHandle StepHandle;
	TWeakObjectPtr<ASkidPawn> ResetSource;
	FDelegateHandle ResetHandle;
	TWeakObjectPtr<AActor> LastShotHit;
	FVector2D AimPoint = FVector2D::ZeroVector;
	bool bUseAimPoint = false;
	bool bFirstStepPending = false;
	int64 StepsSeen = 0;
	int32 ShotCount = 0;
	TArray<int64> ShotStepLog;
};
