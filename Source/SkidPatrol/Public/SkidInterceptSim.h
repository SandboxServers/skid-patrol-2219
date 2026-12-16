// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidDamageModel.h"

class USkidCourierRoute;

/**
 * Scripted pilots that play the Harborline intercept headlessly. They measure par and exercise the win and loss paths.
 * They are test and tuning tools, not player AI.
 */
enum class ESkidReferencePilot : uint8
{
	/** Never chases. The courier escapes through the gate. */
	Idle,
	/** Service lane, boost-drift through the route's drift window. The par pilot. */
	ServiceLaneClean,
	/** Main channel, no drift. */
	MainChannel,
	/** Service lane, no drift, and a stall at the drift entry for the route's BotchedStallSeconds. */
	ServiceLaneBotched
};

/**
 * Pilot-variant knobs for the par sweep. Test and tuning tooling only: they never ship in play. The defaults reproduce
 * the reference runs exactly, so a run with a default variant is the same run as one without it.
 */
struct SKIDPATROL_API FSkidInterceptSimVariant
{
	/** The pilot holds still until this many sim seconds have run. The run clock starts on the first fixed step. */
	double LateStartSeconds = 0.0;
	/**
	 * Control error, per fixed step. Steering is turned by up to this many radians and thrust is scaled by up to this
	 * fraction, each a fresh uniform draw on every step. Zero turns error off and draws nothing.
	 */
	double ControlErrorMagnitude = 0.0;
	/** Seeds the per-step error draws. The same seed replays the same run; a different seed gives a different one. */
	uint64 Seed = 0;
};

/** What one headless run of the intercept produced. */
struct SKIDPATROL_API FSkidInterceptSimResult
{
	bool bWon = false;
	bool bGateCrossed = false;
	/** Sim seconds at the objective's terminal step. Zero when the run never ended. */
	double TerminalSeconds = 0.0;
	int32 ShotsFired = 0;
	int32 HitsLanded = 0;
	/** Sim seconds at the first shot fired. Zero when nothing fired. */
	double FirstShotSeconds = 0.0;
	/** Sim seconds at which the pilot first had the courier in weapon range. Zero when it never did. */
	double FirstInRangeSeconds = 0.0;
	/** Fingerprint of the pilot's position on every fixed step. Equal runs have equal traces; zero without a pilot. */
	uint64 PilotTraceHash = 0;
};

/** Headless intercept runner. Fixed step, frame-rate independent: the frame time only decides how steps are grouped. */
struct SKIDPATROL_API FSkidInterceptSim
{
	/** The run stops here if nothing has ended it. Comfortably past the gate at 65 s and the 90 s clear. */
	static constexpr double MaxSimSeconds = 120.0;

	/** The courier's shield and armour: 80 and 80, so twenty 8-damage hits stop it. Route-level data is a follow-up. */
	static FSkidDamageSpec CourierDamageSpec();

	/** Runs Pilot on Route. FrameSeconds must be above zero; the sim runs whole fixed steps within each frame. */
	static FSkidInterceptSimResult Run(const USkidCourierRoute* Route, ESkidReferencePilot Pilot, double FrameSeconds, const FSkidInterceptSimVariant& Variant = FSkidInterceptSimVariant());

	/**
	 * Par, as the design defines it: the clean service-lane stop, rounded up to a whole second. Zero when the clean pilot
	 * does not stop the courier.
	 */
	static float MeasurePar(const USkidCourierRoute* Route);
};
