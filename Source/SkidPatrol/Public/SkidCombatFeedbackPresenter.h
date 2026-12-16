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

/** The shape an event's icon takes. Each event has its own, so no two read alike. */
enum class ESkidCueShape : uint8
{
	Dot,
	Ring,
	Square,
	Cross,
	Tick,
	Diamond,
	Bar
};

/** An event's icon and blink rhythm. Pure data: a player reads it with sound off and without colour. */
struct SKIDPATROL_API FSkidCueGlyph
{
	ESkidCueShape Shape = ESkidCueShape::Dot;
	/** Blinks in one burst. */
	int32 Blinks = 1;
	/** Seconds per blink, on and off together. */
	float BlinkSeconds = 0.1f;

	bool operator==(const FSkidCueGlyph& Other) const
	{
		return Shape == Other.Shape && Blinks == Other.Blinks && BlinkSeconds == Other.BlinkSeconds;
	}
};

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
	/** How long the heat bar flashes when the weapon locks. */
	static constexpr float OverheatFlashSeconds = 0.3f;
	/** How long the ready tick shows on the heat bar when the lock clears. */
	static constexpr float ReadyTickSeconds = 0.2f;

	/** The cue set to play from. Null means silent; this is logged once at Bind. */
	void SetCueSet(USkidCombatCueSet* InCueSet);

	/** Subscribes to a combat component. Binding again replaces the old subscription. */
	void Bind(USkidCombatComponent* Source);
	void Unbind();

	/** Stops every cue and hides the muzzle flash. Runs on combat reset. */
	void StopAll();

	/** Plays the cue for one event. Returns false when no cue is set for it. */
	bool Play(ESkidCombatFeedback Event);

	/** The icon and rhythm for one event. Pure: no state, no world. Every event returns a distinct value. */
	static FSkidCueGlyph GlyphFor(ESkidCombatFeedback Event);

	bool IsMuzzleVisible() const;

	/** Seconds left of the heat bar's overheat flash. Zero when idle. Presentation only. */
	float GetOverheatFlashSeconds() const { return OverheatFlashRemaining; }
	/** Seconds left of the heat bar's ready tick. Zero when idle. Presentation only. */
	float GetReadyTickSeconds() const { return ReadyTickRemaining; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void OnFeedback(ESkidCombatFeedback Event);
	void ShowMuzzle();
	void HideMuzzle();
	void EnsureMuzzle();
	/** Ticks only while a timer is running, so an idle presenter costs nothing. */
	void UpdateTickEnabled();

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
	float OverheatFlashRemaining = 0.f;
	float ReadyTickRemaining = 0.f;
	bool bLoggedNoCueSet = false;
};
