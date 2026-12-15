// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidFixedStepClock.h"
#include "SkidFrameScript.h"
#include "SkidHoverMovementComponent.h"
#include "SkidPawn.h"
#include "SkidTestWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr float SkidStartZ = 200.f;
	constexpr float PositionToleranceCm = 10.f;
	constexpr float HeadingToleranceDeg = 0.1f;

	struct FScriptRun
	{
		FVector Location = FVector::ZeroVector;
		float HeadingDeg = 0.f;
		int32 Steps = 0;
	};

	/** Classic script: phase 1 full throttle; phase 2 throttle, steer right and boost-drift. Optional coast with input released. */
	FScriptRun RunClassicScript(double Fps, double HitchAt = -1.0, double HitchSeconds = 0.0, double CoastSeconds = 0.0, float BoostBleedSeconds = 0.f)
	{
		FSkidTestWorld W;
		ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
		USkidHoverMovementComponent* Move = Pawn->GetSkidMovement();
		Move->Params.BoostBleedSeconds = BoostBleedSeconds;

		FScriptRun Out;
		const TArray<FSkidScriptFrame> Script = SkidFrameScript::BuildFrameScript(Fps, HitchAt, HitchSeconds);
		Out.Steps = SkidFrameScript::RunScript(Move, Script, [Move](bool bPhaseTwo)
			{ Move->SetSkidInput(1.f, bPhaseTwo ? 1.f : 0.f, bPhaseTwo); });

		if (CoastSeconds > 0.0)
		{
			Move->SetSkidInput(0.f, 0.f, false);
			const int32 CoastFrames = FMath::RoundToInt(CoastSeconds * Fps);
			for (int32 I = 0; I < CoastFrames; ++I)
			{
				Out.Steps += Move->AdvanceFrame(static_cast<float>(1.0 / Fps));
			}
		}

		Out.Location = Move->GetSimLocation();
		Out.HeadingDeg = Move->GetHeadingDeg();
		return Out;
	}

	/** Pairwise agreement of final positions and headings across runs. */
	bool RunsAgree(FAutomationTestBase& Test, const TArray<FScriptRun>& Runs, const TArray<double>& Rates)
	{
		bool bOk = true;
		for (int32 I = 0; I < Runs.Num(); ++I)
		{
			for (int32 J = I + 1; J < Runs.Num(); ++J)
			{
				const float Dist = FVector::Dist2D(Runs[I].Location, Runs[J].Location);
				const float Turn = FMath::Abs(Runs[I].HeadingDeg - Runs[J].HeadingDeg);
				bOk &= Test.TestTrue(FString::Printf(TEXT("%.0f vs %.0f FPS: position within 10 cm (%.3f)"), Rates[I], Rates[J], Dist), Dist <= PositionToleranceCm);
				bOk &= Test.TestTrue(FString::Printf(TEXT("%.0f vs %.0f FPS: heading within 0.1 deg (%.4f)"), Rates[I], Rates[J], Turn), Turn <= HeadingToleranceDeg);
			}
		}
		return bOk;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFixedStepStepCountExact, "SkidPatrol.Skid.FixedStep.StepCountExact", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFixedStepStepCountExact::RunTest(const FString& Parameters)
{
	for (const double Fps : {30.0, 60.0, 120.0, 144.0})
	{
		FSkidFixedStepClock Clock;
		int32 Total = 0;
		int32 AtBoundary = -1;
		for (const FSkidScriptFrame& Frame : SkidFrameScript::BuildFrameScript(Fps))
		{
			Total += Clock.Advance(Frame.Seconds);
			if (!Frame.bPhaseTwo)
			{
				AtBoundary = Total;
			}
		}
		TestEqual(*FString::Printf(TEXT("%.0f FPS: total steps over 2 s"), Fps), Total, 240);
		TestEqual(*FString::Printf(TEXT("%.0f FPS: steps at the 1 s boundary"), Fps), AtBoundary, 120);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFixedStepLeftover, "SkidPatrol.Skid.FixedStep.Leftover", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFixedStepLeftover::RunTest(const FString& Parameters)
{
	const double Step = FSkidFixedStepClock::StepSeconds;
	{
		FSkidFixedStepClock Clock;
		TestEqual(TEXT("10 ms runs one step"), Clock.Advance(0.010), 1);
		TestEqual(TEXT("then 7 ms runs one step"), Clock.Advance(0.007), 1);
		TestTrue(TEXT("leftover is about 0.33 ms"), FMath::Abs(Clock.GetAccumulator() - (0.017 - 2.0 * Step)) < 1e-6);
	}
	{
		FSkidFixedStepClock Clock;
		TestEqual(TEXT("7 ms runs no step"), Clock.Advance(0.007), 0);
		TestEqual(TEXT("then 10 ms runs two steps"), Clock.Advance(0.010), 2);
		TestTrue(TEXT("leftover is about 0.33 ms"), FMath::Abs(Clock.GetAccumulator() - (0.017 - 2.0 * Step)) < 1e-6);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFixedStepCatchUpBound, "SkidPatrol.Skid.FixedStep.CatchUpBound", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFixedStepCatchUpBound::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
	USkidHoverMovementComponent* Move = Pawn->GetSkidMovement();

	// One warning is expected for the clamp, and no other.
	AddExpectedMessage(TEXT("sim catch-up clamped"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);

	const int32 Big = Move->AdvanceFrame(1.0f);
	TestEqual(TEXT("a 1 s frame runs 30 steps"), Big, 30);
	TestTrue(TEXT("the clock reports the clamp"), Move->GetClock().WasClampedLastFrame());
	TestEqual(TEXT("the accumulator is zero after a clamp"), Move->GetClock().GetAccumulator(), 0.0);

	const int32 Next = Move->AdvanceFrame(1.f / 60.f);
	TestTrue(FString::Printf(TEXT("the next 1/60 s frame runs at most 2 steps (%d)"), Next), Next <= 2);
	TestFalse(TEXT("the next frame is not clamped"), Move->GetClock().WasClampedLastFrame());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFixedStepHitch, "SkidPatrol.Skid.FixedStep.Hitch", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFixedStepHitch::RunTest(const FString& Parameters)
{
	const FScriptRun Reference = RunClassicScript(60.0);
	TestEqual(TEXT("reference runs 240 steps"), Reference.Steps, 240);

	// The hitch run: one 100 ms frame at t = 0.5 s, all other frames at 144 FPS.
	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
	USkidHoverMovementComponent* Move = Pawn->GetSkidMovement();
	int32 HitchSteps = -1;
	int32 Total = 0;
	for (const FSkidScriptFrame& Frame : SkidFrameScript::BuildFrameScript(144.0, 0.5, 0.1))
	{
		Move->SetSkidInput(1.f, Frame.bPhaseTwo ? 1.f : 0.f, Frame.bPhaseTwo);
		const int32 Steps = Move->AdvanceFrame(static_cast<float>(Frame.Seconds));
		Total += Steps;
		if (FMath::Abs(Frame.Seconds - 0.1) < 1e-9)
		{
			HitchSteps = Steps;
		}
	}
	TestEqual(TEXT("steps are 240 with the hitch"), Total, 240);
	TestEqual(TEXT("the hitch frame runs 12 steps"), HitchSteps, 12);

	const float Dist = FVector::Dist2D(Move->GetSimLocation(), Reference.Location);
	TestTrue(FString::Printf(TEXT("final position within 10 cm of the 60 FPS result (%.3f)"), Dist), Dist <= PositionToleranceCm);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFixedStepRateAgreement, "SkidPatrol.Skid.FixedStep.RateAgreement", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFixedStepRateAgreement::RunTest(const FString& Parameters)
{
	const TArray<double> Rates = {30.0, 60.0, 120.0, 144.0};
	TArray<FScriptRun> Runs;
	for (const double Fps : Rates)
	{
		const FScriptRun Run = RunClassicScript(Fps);
		TestEqual(*FString::Printf(TEXT("%.0f FPS: 240 steps"), Fps), Run.Steps, 240);
		Runs.Add(Run);
	}
	return RunsAgree(*this, Runs, Rates);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFixedStepWithBleed, "SkidPatrol.Skid.FixedStep.WithBleed", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFixedStepWithBleed::RunTest(const FString& Parameters)
{
	// The rate script, then 0.5 s with boost released, under a 0.3 s bleed. Rate must not change the result.
	const TArray<double> Rates = {30.0, 60.0, 120.0, 144.0};
	TArray<FScriptRun> Runs;
	for (const double Fps : Rates)
	{
		Runs.Add(RunClassicScript(Fps, -1.0, 0.0, 0.5, 0.3f));
	}
	return RunsAgree(*this, Runs, Rates);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFixedStepInputHeldPerFrame, "SkidPatrol.Skid.FixedStep.InputHeldPerFrame", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFixedStepInputHeldPerFrame::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	ASkidPawn* Frame3 = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
	ASkidPawn* Stepped = W.SpawnSkid(FVector(0.f, 5000.f, SkidStartZ), 0.f);
	USkidHoverMovementComponent* A = Frame3->GetSkidMovement();
	USkidHoverMovementComponent* B = Stepped->GetSkidMovement();

	// One frame spanning three steps applies the same held input to all three.
	A->SetSkidInput(1.f, 0.f, false);
	const int32 Steps = A->AdvanceFrame(3.f / 120.f);
	TestEqual(TEXT("a 3-step frame runs 3 steps"), Steps, 3);

	B->SetSkidInput(1.f, 0.f, false);
	for (int32 I = 0; I < 3; ++I)
	{
		B->StepSkid(static_cast<float>(FSkidFixedStepClock::StepSeconds));
	}
	TestTrue(TEXT("frame equals three steps with the same input"), (A->GetSkidVelocity() - B->GetSkidVelocity()).Size() < 1e-3);

	// Changing input between frames takes effect on the next frame's first step: steer, then release steer.
	ASkidPawn* Turner = W.SpawnSkid(FVector(0.f, 10000.f, SkidStartZ), 0.f);
	USkidHoverMovementComponent* C = Turner->GetSkidMovement();
	C->SetSkidInput(0.f, 1.f, false);
	C->AdvanceFrame(3.f / 120.f);
	const float Turned = C->GetHeadingDeg();
	TestTrue(FString::Printf(TEXT("steering turns the hull (%.2f deg)"), Turned), Turned > 1.f);
	C->SetSkidInput(0.f, 0.f, false);
	C->AdvanceFrame(1.f / 120.f);
	TestTrue(TEXT("the next frame's first step uses the released input"), FMath::Abs(C->GetHeadingDeg() - Turned) < 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFixedStepPresentationInterpolates, "SkidPatrol.Skid.FixedStep.PresentationInterpolates", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFixedStepPresentationInterpolates::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
	USkidHoverMovementComponent* Move = Pawn->GetSkidMovement();

	// Constant velocity along +X with no input: drag only slows it, so the visible pose must move every frame at 144 FPS.
	Move->SetSkidVelocity(FVector2D(1000.f, 0.f));
	Move->SetSkidInput(0.f, 0.f, false);
	const float FrameSeconds = 1.f / 144.f;
	for (int32 I = 0; I < 10; ++I)
	{
		Move->AdvanceFrame(FrameSeconds);
	}

	float Last = Move->GetPresentationLocation().X;
	bool bAlwaysForward = true;
	bool bBetweenPoses = true;
	const float MaxStepCm = 1000.f * static_cast<float>(FSkidFixedStepClock::StepSeconds) + 0.5f;
	for (int32 I = 0; I < 144; ++I)
	{
		Move->AdvanceFrame(FrameSeconds);
		const float Now = Move->GetPresentationLocation().X;
		bAlwaysForward &= Now > Last;
		Last = Now;
		const float SimX = Move->GetSimLocation().X;
		// Between the previous sim pose (at most one step behind) and the current one.
		bBetweenPoses &= Now <= SimX + 1e-3f && Now >= SimX - MaxStepCm;
	}
	TestTrue(TEXT("presentation moves forward on every 144 FPS frame"), bAlwaysForward);
	TestTrue(TEXT("presentation lies between the previous and current sim pose"), bBetweenPoses);
	TestTrue(TEXT("collision root equals the sim pose"), (Pawn->GetActorLocation() - Move->GetSimLocation()).Size() < 0.1);
	return true;
}

#endif
