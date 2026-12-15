// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SkidCombatFeedback.h"
#include "SkidCombatFeedbackPresenter.generated.h"

class UAudioComponent;
class UStaticMeshComponent;
class USkidCombatCueSet;
class USkidCombatComponent;

/**
 * Plays the combat cues and shows the muzzle flash. Presentation only: it reads feedback and never changes state.
 * Each event has one audio slot; a new cue for the same event stops the old one first.
 */
UCLASS(ClassGroup = (Skid), meta = (BlueprintSpawnableComponent))
class SKIDPATROL_API USkidCombatFeedbackPresenter : public UActorComponent
{
	GENERATED_BODY()

public:
	USkidCombatFeedbackPresenter();

	static constexpr float MuzzleSeconds = 0.05f;

	/** The cue set to play from. Null means silent; this is logged once at Bind. */
	void SetCueSet(USkidCombatCueSet* InCueSet);

	/** Subscribes to a combat component. Binding again replaces the old subscription. */
	void Bind(USkidCombatComponent* Source);
	void Unbind();

	/** Stops every cue and hides the muzzle flash. Runs on combat reset. */
	void StopAll();

	/** Plays the cue for one event. Returns false when no cue is set for it. */
	bool Play(ESkidCombatFeedback Event);

	bool IsMuzzleVisible() const;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void OnFeedback(ESkidCombatFeedback Event);
	void ShowMuzzle();
	void HideMuzzle();
	void EnsureMuzzle();

	UPROPERTY(Transient)
	TObjectPtr<USkidCombatCueSet> CueSet;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Muzzle;

	TWeakObjectPtr<USkidCombatComponent> Source;
	FDelegateHandle FeedbackHandle;
	FDelegateHandle ResetHandle;

	/** One audio slot per event, keyed by the enum value. */
	TMap<uint8, TWeakObjectPtr<UAudioComponent>> Playing;

	float MuzzleSecondsRemaining = 0.f;
	bool bLoggedNoCueSet = false;
};
