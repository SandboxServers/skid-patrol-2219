// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SkidPatrolSettings.h"
#include "SkidCombatCueSet.h"
#include "SkidPatrolGameMode.generated.h"

class ASkidPracticeDrone;
class ASkidCourier;
class ASkidGateMarker;
class USkidCourierRoute;
class USkidInterceptRun;

UCLASS()
class SKIDPATROL_API ASkidPatrolGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASkidPatrolGameMode();

	virtual void StartPlay() override;

	/**
	 * Starts the intercept run for Route: spawns the courier and markers, takes the practice drone out of the level and
	 * attaches the run to every possessed skid. Returns false, and starts nothing, when the route is missing or invalid.
	 */
	UFUNCTION(BlueprintCallable, Category = "Intercept")
	bool StartIntercept(USkidCourierRoute* Route);

	/** The intercept run for this course, or null on a practice course. */
	UFUNCTION(BlueprintPure, Category = "Intercept")
	USkidInterceptRun* GetInterceptRun() const;

	/** The course's intercept route. Unset keeps the course on the practice drone. */
	UPROPERTY(EditAnywhere, Category = "Intercept")
	TSoftObjectPtr<USkidCourierRoute> CourierRoute;

	UPROPERTY(EditAnywhere, Category = "Intercept")
	TSubclassOf<ASkidCourier> CourierClass;

	UPROPERTY(EditAnywhere, Category = "Intercept")
	TSubclassOf<ASkidGateMarker> GateMarkerClass;

	/** The practice drone for this course. Spawned once in StartPlay and never respawned on reset. Null before play, and null while an intercept run exists. */
	UFUNCTION(BlueprintPure, Category = "Practice")
	ASkidPracticeDrone* GetPracticeDrone() const;

	/** The combat cue set, loaded on demand. Null while unassigned, which keeps the feedback silent. */
	USkidCombatCueSet* LoadCombatCues() const;

	UPROPERTY(EditAnywhere, Category = "Practice")
	TSubclassOf<ASkidPracticeDrone> PracticeDroneClass;

	/** Offset from the first PlayerStart to the practice drone, in cm. */
	UPROPERTY(EditAnywhere, Category = "Practice")
	FVector PracticeDroneOffset = FVector(2000.f, 0.f, 0.f);

	/** Assigned in the editor once DA_PracticeCombatCues exists in Lore. Unset is silent, not an error. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	TSoftObjectPtr<USkidCombatCueSet> CombatCues;

private:
	void SpawnPracticeDroneIfMissing();

	mutable TWeakObjectPtr<ASkidPracticeDrone> PracticeDrone;

	/** Owned here, so the run lives as long as the course. Null on a practice course. */
	UPROPERTY(Transient)
	TObjectPtr<USkidInterceptRun> InterceptRun;

public:
	/** This course runs Classic regardless of the project default. Settings are never written. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Controls")
	bool bOverrideControlScheme = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Controls", meta = (EditCondition = "bOverrideControlScheme"))
	ESkidControlScheme ControlSchemeOverride = ESkidControlScheme::Classic;

	/** The override when set, otherwise the project's ControlScheme. Read-only. */
	UFUNCTION(BlueprintPure, Category = "Controls")
	ESkidControlScheme GetEffectiveControlScheme() const;
};
