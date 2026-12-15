// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidFixedStepClock.h"
#include "SkidFrameScript.h"
#include "SkidHoverMovementComponent.h"
#include "SkidModernControls.h"
#include "SkidMovementModel.h"
#include "SkidPawn.h"
#include "SkidTestWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr float ModernStartZ = 200.f;
	constexpr float ModernToleranceCm = 10.f;
	constexpr float ModernHeadingToleranceDeg = 0.1f;
	constexpr float HoverZ = 200.f;

	/** Single-precision and double-precision values mix freely here. Reports both numbers on failure. */
	bool ExpectNear(FAutomationTestBase& Test, const TCHAR* What, double Actual, double Expected, double Tolerance)
	{
		const bool bOk = FMath::Abs(Actual - Expected) <= Tolerance;
		Test.TestTrue(FString::Printf(TEXT("%s (actual %.6f, expected %.6f)"), What, Actual, Expected), bOk);
		return bOk;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidModernAimNeverSteers, "SkidPatrol.Skid.Modern.AimNeverSteers", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidModernAimNeverSteers::RunTest(const FString& Parameters)
{
	// Two identical worlds with the same held intent. Run B also sweeps aim every frame. Aim must not change the result.
	const FVector2D Intent(0.70710678, 0.70710678);
	const int32 Frames = 120;
	const float FrameSeconds = 1.f / 60.f;

	FSkidTestWorld WorldA;
	ASkidPawn* PawnA = WorldA.SpawnSkid(FVector(0.f, 0.f, ModernStartZ), 0.f);
	USkidHoverMovementComponent* MoveA = PawnA->GetSkidMovement();

	FSkidTestWorld WorldB;
	ASkidPawn* PawnB = WorldB.SpawnSkid(FVector(0.f, 0.f, ModernStartZ), 0.f);
	USkidHoverMovementComponent* MoveB = PawnB->GetSkidMovement();

	FSkidAimState Aim;
	for (int32 I = 0; I < Frames; ++I)
	{
		MoveA->SetModernInput(Intent, false);
		MoveA->AdvanceFrame(FrameSeconds);

		// Sweep the aim a full turn per 60 frames, alternating cursor and stick.
		const float Angle = FMath::DegreesToRadians(static_cast<float>(I) * 6.f);
		const FVector2D SkidXY(MoveB->GetSimLocation().X, MoveB->GetSimLocation().Y);
		if (I % 2 == 0)
		{
			const FVector Dir(FMath::Cos(Angle) * 0.70710678f, FMath::Sin(Angle) * 0.70710678f, -0.70710678f);
			Aim.UpdateFromCursor(true, FVector(0.f, 0.f, 1000.f), Dir, HoverZ, SkidXY);
		}
		else
		{
			Aim.UpdateFromStick(FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)), SkidXY);
		}

		MoveB->SetModernInput(Intent, false);
		MoveB->AdvanceFrame(FrameSeconds);
	}

	TestTrue(TEXT("aim was actually swept"), Aim.bHasAim);
	ExpectNear(*this, TEXT("heading is unchanged by aim"), MoveB->GetHeadingDeg(), MoveA->GetHeadingDeg(), 0.0);
	ExpectNear(*this, TEXT("velocity X is unchanged by aim"), MoveB->GetSkidVelocity().X, MoveA->GetSkidVelocity().X, 0.0);
	ExpectNear(*this, TEXT("velocity Y is unchanged by aim"), MoveB->GetSkidVelocity().Y, MoveA->GetSkidVelocity().Y, 0.0);
	ExpectNear(*this, TEXT("position X is unchanged by aim"), MoveB->GetSimLocation().X, MoveA->GetSimLocation().X, 0.0);
	ExpectNear(*this, TEXT("position Y is unchanged by aim"), MoveB->GetSimLocation().Y, MoveA->GetSimLocation().Y, 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidModernDiagonalUnit, "SkidPatrol.Skid.Modern.DiagonalUnit", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidModernDiagonalUnit::RunTest(const FString& Parameters)
{
	const FVector2D Diagonal = FSkidModernControls::ShapeMoveIntent(FVector2D(1.0, 1.0));
	ExpectNear(*this, TEXT("diagonal magnitude is 1"), Diagonal.Size(), 1.0, 1e-5);
	ExpectNear(*this, TEXT("diagonal points at 45 degrees"), FMath::RadiansToDegrees(FMath::Atan2(Diagonal.Y, Diagonal.X)), 45.0, 1e-3);

	const FVector2D Axis = FSkidModernControls::ShapeMoveIntent(FVector2D(1.0, 0.0));
	ExpectNear(*this, TEXT("axis magnitude is 1"), Axis.Size(), 1.0, 1e-5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidModernAnalogMagnitude, "SkidPatrol.Skid.Modern.AnalogMagnitude", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidModernAnalogMagnitude::RunTest(const FString& Parameters)
{
	// Rescaled as (|v| - dz) / (1 - dz): 0.625 -> 0.5, 1.0 -> 1.0.
	ExpectNear(*this, TEXT("0.625 deflection maps to 0.5"), FSkidModernControls::ShapeMoveIntent(FVector2D(0.625, 0.0)).Size(), 0.5, 1e-5);
	ExpectNear(*this, TEXT("full deflection maps to 1"), FSkidModernControls::ShapeMoveIntent(FVector2D(1.0, 0.0)).Size(), 1.0, 1e-5);

	const double JustOutside = FSkidModernControls::ShapeMoveIntent(FVector2D(0.26, 0.0)).Size();
	TestTrue(FString::Printf(TEXT("just outside the dead zone is near 0 (%.4f)"), JustOutside), JustOutside > 0.0 && JustOutside < 0.05);
	ExpectNear(*this, TEXT("inside the dead zone is 0"), FSkidModernControls::ShapeMoveIntent(FVector2D(0.2, 0.0)).Size(), 0.0, 1e-6);

	// Direction is kept: (0.3, 0.4) has length 0.5, so it scales to length (0.5 - 0.25) / 0.75 = 1/3 in the same direction.
	const FVector2D Shaped = FSkidModernControls::ShapeMoveIntent(FVector2D(0.3, 0.4));
	ExpectNear(*this, TEXT("shaped magnitude is one third"), Shaped.Size(), 1.0 / 3.0, 1e-5);
	ExpectNear(*this, TEXT("shaped direction matches the raw direction (x)"), Shaped.X / Shaped.Size(), 0.6, 1e-5);
	ExpectNear(*this, TEXT("shaped direction matches the raw direction (y)"), Shaped.Y / Shaped.Size(), 0.8, 1e-5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidModernDeadZoneHoldsAim, "SkidPatrol.Skid.Modern.DeadZoneHoldsAim", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidModernDeadZoneHoldsAim::RunTest(const FString& Parameters)
{
	FSkidAimState Aim;
	const FVector2D SkidXY = FVector2D::ZeroVector;
	Aim.UpdateFromStick(FVector2D(0.0, 1.0), SkidXY);
	TestTrue(TEXT("a stick past the dead zone sets aim"), Aim.bHasAim);
	ExpectNear(*this, TEXT("aim points up (Y)"), Aim.AimDirection.Y, 1.0, 1e-5);

	Aim.UpdateFromStick(FVector2D(0.1, 0.0), SkidXY);
	ExpectNear(*this, TEXT("inside the dead zone holds aim (X)"), Aim.AimDirection.X, 0.0, 1e-5);
	ExpectNear(*this, TEXT("inside the dead zone holds aim (Y)"), Aim.AimDirection.Y, 1.0, 1e-5);

	Aim.UpdateFromStick(FVector2D::ZeroVector, SkidXY);
	Aim.UpdateFromStick(FVector2D(0.2, -0.1), SkidXY);
	ExpectNear(*this, TEXT("centre and near-centre hold aim"), Aim.AimDirection.Y, 1.0, 1e-5);

	// A cursor ray that is parallel to the hover plane, or that points away from it, must hold the last aim.
	const FVector2D HeldPoint = Aim.AimPoint;
	Aim.UpdateFromCursor(true, FVector(0.f, 0.f, 1000.f), FVector(1.f, 0.f, 0.f), HoverZ, SkidXY);
	ExpectNear(*this, TEXT("parallel cursor ray holds aim (X)"), Aim.AimPoint.X, HeldPoint.X, 1e-3);
	ExpectNear(*this, TEXT("parallel cursor ray holds aim (Y)"), Aim.AimPoint.Y, HeldPoint.Y, 1e-3);

	Aim.UpdateFromCursor(true, FVector(0.f, 0.f, 1000.f), FVector(1.f, 0.f, 1.f).GetSafeNormal(), HoverZ, SkidXY);
	ExpectNear(*this, TEXT("cursor ray away from the plane holds aim (X)"), Aim.AimPoint.X, HeldPoint.X, 1e-3);
	ExpectNear(*this, TEXT("cursor ray away from the plane holds aim (Y)"), Aim.AimPoint.Y, HeldPoint.Y, 1e-3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidModernHoverPlaneAim, "SkidPatrol.Skid.Modern.HoverPlaneAim", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidModernHoverPlaneAim::RunTest(const FString& Parameters)
{
	const FVector Dir = FVector(1.f, 0.f, -1.f).GetSafeNormal();
	FVector2D Point;
	TestTrue(TEXT("a downward ray hits the hover plane"), FSkidModernControls::IntersectHoverPlane(FVector(0.f, 0.f, 1000.f), Dir, HoverZ, Point));
	ExpectNear(*this, TEXT("hit X is 800"), Point.X, 800.0, 1e-2);
	ExpectNear(*this, TEXT("hit Y is 0"), Point.Y, 0.0, 1e-2);

	// Moving the origin along the ray changes nothing.
	const FVector Shifted = FVector(0.f, 0.f, 1000.f) + Dir * 500.0;
	FVector2D ShiftedPoint;
	TestTrue(TEXT("shifted origin still hits"), FSkidModernControls::IntersectHoverPlane(Shifted, Dir, HoverZ, ShiftedPoint));
	ExpectNear(*this, TEXT("shifted origin hits the same point (X)"), ShiftedPoint.X, Point.X, 1e-2);
	ExpectNear(*this, TEXT("shifted origin hits the same point (Y)"), ShiftedPoint.Y, Point.Y, 1e-2);

	FVector2D Parallel;
	TestFalse(TEXT("a ray parallel to the plane misses"), FSkidModernControls::IntersectHoverPlane(FVector(0.f, 0.f, 1000.f), FVector(1.f, 0.f, 0.f), HoverZ, Parallel));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidModernCameraRelative, "SkidPatrol.Skid.Modern.CameraRelative", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidModernCameraRelative::RunTest(const FString& Parameters)
{
	const FVector2D Yaw0 = FSkidModernControls::CameraToWorld(FVector2D(0.0, 1.0), 0.f);
	ExpectNear(*this, TEXT("yaw 0: screen-up is world +X"), Yaw0.X, 1.0, 1e-5);
	ExpectNear(*this, TEXT("yaw 0: screen-up has no Y"), Yaw0.Y, 0.0, 1e-5);

	const FVector2D Yaw90 = FSkidModernControls::CameraToWorld(FVector2D(0.0, 1.0), 90.f);
	ExpectNear(*this, TEXT("yaw 90: screen-up is world +Y (X)"), Yaw90.X, 0.0, 1e-5);
	ExpectNear(*this, TEXT("yaw 90: screen-up is world +Y (Y)"), Yaw90.Y, 1.0, 1e-5);

	const FVector2D Mixed = FSkidModernControls::CameraToWorld(FVector2D(0.6, 0.8), 37.f);
	ExpectNear(*this, TEXT("camera rotation preserves magnitude"), Mixed.Size(), 1.0, 1e-5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidModernAlignedThrustMatchesClassic, "SkidPatrol.Skid.Modern.AlignedThrustMatchesClassic", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidModernAlignedThrustMatchesClassic::RunTest(const FString& Parameters)
{
	// Pure model: Classic full throttle along heading 0 against Modern intent (1, 0) at heading 0. Same thrust, same result.
	const FSkidMovementParams Params;
	const float Dt = static_cast<float>(FSkidFixedStepClock::StepSeconds);

	FSkidMovementState Classic;
	FSkidMovementState Modern;
	FVector2D ClassicPos = FVector2D::ZeroVector;
	FVector2D ModernPos = FVector2D::ZeroVector;

	FSkidMovementInput ClassicIn;
	ClassicIn.Scheme = ESkidControlScheme::Classic;
	ClassicIn.Throttle = 1.f;
	FSkidMovementInput ModernIn;
	ModernIn.Scheme = ESkidControlScheme::Modern;
	ModernIn.MoveIntent = FVector2D(1.0, 0.0);

	for (int32 I = 0; I < 120; ++I)
	{
		Classic = FSkidMovementModel::Step(Classic, ClassicIn, Params, Dt);
		Modern = FSkidMovementModel::Step(Modern, ModernIn, Params, Dt);
		ClassicPos += Classic.Velocity * Dt;
		ModernPos += Modern.Velocity * Dt;
	}

	const double PosGap = FVector2D::Distance(ClassicPos, ModernPos);
	const double SpeedGap = FMath::Abs(Classic.Velocity.Size() - Modern.Velocity.Size());
	TestTrue(FString::Printf(TEXT("1 s position within 10 cm (%.3f)"), PosGap), PosGap <= ModernToleranceCm);
	TestTrue(FString::Printf(TEXT("1 s speed within 1 cm/s (%.3f)"), SpeedGap), SpeedGap <= 1.0);

	// Boost-drift for 3 s: both cap at MaxSpeed * BoostMultiplier.
	ClassicIn.bBoostDrift = true;
	ModernIn.bBoostDrift = true;
	for (int32 I = 0; I < 360; ++I)
	{
		Classic = FSkidMovementModel::Step(Classic, ClassicIn, Params, Dt);
		Modern = FSkidMovementModel::Step(Modern, ModernIn, Params, Dt);
	}
	const double Cap = static_cast<double>(Params.MaxSpeed) * Params.BoostMultiplier;
	ExpectNear(*this, TEXT("Classic boost caps at 3600 cm/s"), Classic.Velocity.Size(), Cap, 1.0);
	ExpectNear(*this, TEXT("Modern boost caps at 3600 cm/s"), Modern.Velocity.Size(), Cap, 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidModernHullTurnsTowardIntent, "SkidPatrol.Skid.Modern.HullTurnsTowardIntent", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidModernHullTurnsTowardIntent::RunTest(const FString& Parameters)
{
	FSkidMovementParams Params;
	Params.TurnRateDeg = 120.f;
	const float Dt = static_cast<float>(FSkidFixedStepClock::StepSeconds);

	FSkidMovementState State;
	FSkidMovementInput Input;
	Input.Scheme = ESkidControlScheme::Modern;
	Input.MoveIntent = FVector2D(0.0, 1.0);

	float MaxHeading = 0.f;
	for (int32 I = 0; I < 200; ++I)
	{
		State = FSkidMovementModel::Step(State, Input, Params, Dt);
		MaxHeading = FMath::Max(MaxHeading, State.HeadingDeg);
	}
	ExpectNear(*this, TEXT("hull turns to face the intent (90 degrees)"), State.HeadingDeg, 90.0, 0.01);
	TestTrue(FString::Printf(TEXT("hull never overshoots (max %.4f)"), MaxHeading), MaxHeading <= 90.01f);

	// Zero intent holds the heading.
	FSkidMovementInput Released;
	Released.Scheme = ESkidControlScheme::Modern;
	for (int32 I = 0; I < 50; ++I)
	{
		State = FSkidMovementModel::Step(State, Released, Params, Dt);
	}
	ExpectNear(*this, TEXT("zero intent holds the heading"), State.HeadingDeg, 90.0, 0.01);
	return true;
}

namespace
{
	struct FModernRun
	{
		FVector Location = FVector::ZeroVector;
		float HeadingDeg = 0.f;
	};

	/** Phase 1: intent along +X. Phase 2: constant diagonal intent with boost. Constant intent keeps the schedule rate-free. */
	FModernRun RunModernScript(double Fps)
	{
		FSkidTestWorld W;
		ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, ModernStartZ), 0.f);
		USkidHoverMovementComponent* Move = Pawn->GetSkidMovement();

		const TArray<FSkidScriptFrame> Script = SkidFrameScript::BuildFrameScript(Fps);
		SkidFrameScript::RunScript(Move, Script, [Move](bool bPhaseTwo)
			{
			if (bPhaseTwo)
			{
				Move->SetModernInput(FVector2D(0.70710678, 0.70710678), true);
			}
			else
			{
				Move->SetModernInput(FVector2D(1.0, 0.0), false);
			} });

		FModernRun Out;
		Out.Location = Move->GetSimLocation();
		Out.HeadingDeg = Move->GetHeadingDeg();
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidModernRateAgreement, "SkidPatrol.Skid.Modern.RateAgreement", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidModernRateAgreement::RunTest(const FString& Parameters)
{
	const TArray<double> Rates = {30.0, 60.0, 120.0, 144.0};
	TArray<FModernRun> Runs;
	for (const double Fps : Rates)
	{
		Runs.Add(RunModernScript(Fps));
	}

	for (int32 I = 0; I < Runs.Num(); ++I)
	{
		for (int32 J = I + 1; J < Runs.Num(); ++J)
		{
			const float Dist = FVector::Dist2D(Runs[I].Location, Runs[J].Location);
			const float Turn = FMath::Abs(Runs[I].HeadingDeg - Runs[J].HeadingDeg);
			TestTrue(FString::Printf(TEXT("%.0f vs %.0f FPS: position within 10 cm (%.3f)"), Rates[I], Rates[J], Dist), Dist <= ModernToleranceCm);
			TestTrue(FString::Printf(TEXT("%.0f vs %.0f FPS: heading within 0.1 deg (%.4f)"), Rates[I], Rates[J], Turn), Turn <= ModernHeadingToleranceDeg);
		}
	}
	return true;
}

#endif
