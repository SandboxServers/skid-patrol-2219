// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidTestWorld.h"
#include "EngineUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr float SkidStartZ = 200.f;
	constexpr float SkidRadius = 100.f;

	FVector2D Fwd(float HeadingDeg)
	{
		return FSkidMovementModel::Forward(HeadingDeg);
	}

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPawnAltitude, "SkidPatrol.Skid.Pawn.Altitude", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPawnAltitude::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	// Arena walls so the mixed input hits something.
	W.SpawnBox(FVector(1500.f, 0.f, 0.f), FVector(10.f, 1500.f, 500.f), 0.f);
	W.SpawnBox(FVector(-1500.f, 0.f, 0.f), FVector(10.f, 1500.f, 500.f), 0.f);
	W.SpawnBox(FVector(0.f, 1500.f, 0.f), FVector(1500.f, 10.f, 500.f), 0.f);
	W.SpawnBox(FVector(0.f, -1500.f, 0.f), FVector(1500.f, 10.f, 500.f), 0.f);

	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
	if (!TestNotNull(TEXT("skid spawns"), Pawn))
	{
		return false;
	}
	USkidHoverMovementComponent* M = Pawn->GetSkidMovement();
	const float StartZ = Pawn->GetActorLocation().Z;
	const float Dt = 1.f / 60.f;
	float MaxZError = 0.f;
	int32 Resets = 0;

	// Ten seconds of scripted input in half-second blocks.
	const int32 Steps = FMath::RoundToInt(10.f / Dt);
	for (int32 I = 0; I < Steps; ++I)
	{
		const int32 Block = (I / 30) % 5;
		const float Time = I * Dt;
		switch (Block)
		{
			case 0:
				W.Step(Pawn, 1.f, 0.f, true, Dt);
				break;
			case 1:
				W.Step(Pawn, -1.f, 0.f, false, Dt);
				break;
			case 2:
				W.Step(Pawn, 1.f, 1.f, false, Dt);
				break;
			case 3:
				W.Step(Pawn, 1.f, -1.f, true, Dt);
				break;
			default:
				W.Step(Pawn, 0.f, 0.f, false, Dt);
				break;
		}
		if (Time >= 2.f * (Resets + 1) && Resets < 3)
		{
			Pawn->RequestReset();
			++Resets;
		}
		MaxZError = FMath::Max(MaxZError, FMath::Abs(Pawn->GetActorLocation().Z - StartZ));
	}

	TestTrue(TEXT("Z stays within 0.01 cm over 10 s of mixed input"), MaxZError <= 0.01f);
	TestEqual(TEXT("hover Z unchanged"), M->GetHoverZ(), SkidStartZ);
	TestEqual(TEXT("three resets were issued"), Resets, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPawnForwardReverse, "SkidPatrol.Skid.Pawn.ForwardReverse", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPawnForwardReverse::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
	USkidHoverMovementComponent* M = Pawn->GetSkidMovement();
	const float Dt = 1.f / 60.f;

	// Forward: held W for 10 s.
	float MaxSpeedNoBoost = 0.f;
	for (int32 I = 0; I < 600; ++I)
	{
		W.Step(Pawn, 1.f, 0.f, false, Dt);
		MaxSpeedNoBoost = FMath::Max(MaxSpeedNoBoost, M->GetSpeed());
	}
	const FVector2D Forward = M->GetSkidVelocity();
	TestTrue(TEXT("forward moves along +X"), Forward.X > 0.f);
	TestTrue(TEXT("no sideways drift going straight"), FMath::Abs(Forward.Y) < 1.f);
	TestTrue(TEXT("forward reaches 2400 cm/s"), FMath::Abs(M->GetSpeed() - 2400.f) <= 1.f);
	TestTrue(TEXT("never above 2400 cm/s without boost"), MaxSpeedNoBoost <= 2401.f);
	TestTrue(TEXT("pawn yaw equals the model heading"), FMath::Abs(FRotator::NormalizeAxis(Pawn->GetActorRotation().Yaw - M->GetHeadingDeg())) < 0.1f);

	// Reverse: held S for 4 s. Velocity should come round to point opposite heading.
	float MaxSpeedReverse = 0.f;
	for (int32 I = 0; I < 240; ++I)
	{
		W.Step(Pawn, -1.f, 0.f, false, Dt);
		MaxSpeedReverse = FMath::Max(MaxSpeedReverse, M->GetSpeed());
	}
	const FVector2D Reversed = M->GetSkidVelocity();
	TestTrue(TEXT("reverse drives velocity opposite to heading"), FVector2D::DotProduct(Reversed, Fwd(M->GetHeadingDeg())) < -2399.f);
	TestTrue(TEXT("X decreases under reverse"), Reversed.X < 0.f);
	TestTrue(TEXT("reverse reaches 2400 cm/s and no more"), FMath::Abs(M->GetSpeed() - 2400.f) <= 1.f && MaxSpeedReverse <= 2401.f);

	// Boost: held W + boost for 10 s. Cap is 3600.
	Pawn->RequestReset();
	float MaxSpeedBoost = 0.f;
	for (int32 I = 0; I < 600; ++I)
	{
		W.Step(Pawn, 1.f, 0.f, true, Dt);
		MaxSpeedBoost = FMath::Max(MaxSpeedBoost, M->GetSpeed());
	}
	TestTrue(TEXT("boost reaches 3600 cm/s"), FMath::Abs(M->GetSpeed() - 3600.f) <= 1.f);
	TestTrue(TEXT("never above 3600 cm/s with boost"), MaxSpeedBoost <= 3601.f);

	// Turning at zero speed works: the model allows it.
	Pawn->RequestReset();
	W.Drive(Pawn, 0.f, 1.f, false, 0.5f, Dt);
	TestTrue(TEXT("turning at zero speed changes heading"), FMath::Abs(M->GetHeadingDeg() - 110.f) < 2.f);
	TestTrue(TEXT("turning at zero speed keeps zero velocity"), M->GetSkidVelocity().IsNearlyZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPawnBoostContact, "SkidPatrol.Skid.Pawn.BoostContact", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPawnBoostContact::RunTest(const FString& Parameters)
{
	// Each run: accelerate on boost to the 3600 cm/s cap, then meet a 20 cm barrier head-on.
	struct FRun
	{
		const TCHAR* Name;
		float Dt;
		bool bHitch;
	};
	const FRun Runs[] = {
		{TEXT("30 fps"), 1.f / 30.f, false},
		{TEXT("60 fps"), 1.f / 60.f, false},
		{TEXT("60 fps with one 0.25 s hitch"), 1.f / 60.f, true},
	};

	for (const FRun& Run : Runs)
	{
		FSkidTestWorld W;
		ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
		USkidHoverMovementComponent* M = Pawn->GetSkidMovement();

		// Accelerate on boost until at cap.
		for (int32 I = 0; I < 300 && M->GetSpeed() < 3599.f; ++I)
		{
			FSkidTestWorld::Step(Pawn, 1.f, 0.f, true, Run.Dt);
		}
		TestTrue(FString::Printf(TEXT("%s: reached boost cap before contact"), Run.Name), M->GetSpeed() >= 3599.f);

		// Barrier: 20 cm thick. Hitch runs put it 6 m ahead, so the 9 m hitch move would overshoot it.
		const float Ahead = Run.bHitch ? 600.f : 2000.f;
		const float NearFace = Pawn->GetActorLocation().X + Ahead;
		const float FarFace = NearFace + 20.f;
		W.SpawnBox(FVector(NearFace + 10.f, 0.f, 0.f), FVector(10.f, 4000.f, 500.f), 0.f);

		bool bMadeContact = false;
		float WorstCentreOverrun = -TNumericLimits<float>::Max();
		float WorstIntoWall = 0.f;
		const int32 Steps = FMath::RoundToInt(3.f / Run.Dt);
		for (int32 I = 0; I < Steps; ++I)
		{
			const float StepDt = (Run.bHitch && I == 0) ? 0.25f : Run.Dt;
			FSkidTestWorld::Step(Pawn, 1.f, 0.f, true, StepDt);

			const float CentreX = Pawn->GetActorLocation().X;
			WorstCentreOverrun = FMath::Max(WorstCentreOverrun, CentreX - (NearFace + 100.f));
			TestTrue(FString::Printf(TEXT("%s: never past the barrier"), Run.Name), CentreX < FarFace);
			TestTrue(FString::Printf(TEXT("%s: never overlaps the barrier's near face (centre %.2f, near face %.2f)"), Run.Name, CentreX, NearFace),
				CentreX <= NearFace - SkidRadius + 0.5f);

			if (M->GetLastStepHitCount() > 0)
			{
				bMadeContact = true;
			}
			// The write-back contract covers steps that register contact. A step before contact can
			// carry approach speed across a sub-2 cm gap, so it is not measured here.
			if (M->GetLastStepHitCount() > 0)
			{
				WorstIntoWall = FMath::Max(WorstIntoWall, M->GetSkidVelocity().X);
			}
		}

		TestTrue(FString::Printf(TEXT("%s: the barrier was hit"), Run.Name), bMadeContact);
		TestTrue(FString::Printf(TEXT("%s: centre never past near face + 100 cm"), Run.Name), WorstCentreOverrun <= 0.5f);
		TestTrue(FString::Printf(TEXT("%s: speed into the wall after contact <= 1 cm/s (%.3f)"), Run.Name, WorstIntoWall), WorstIntoWall <= 1.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPawnWallSlide, "SkidPatrol.Skid.Pawn.WallSlide", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPawnWallSlide::RunTest(const FString& Parameters)
{
	const float Dt = 1.f / 60.f;

	// (a) 30 degree glancing hit at 2400 cm/s.
	// Face normal toward the skid N = (-0.5, 0.866): the velocity meets the face at 30 degrees.
	// Tangent t = (0.866, 0.5), so the wall box yaw is 30 degrees.
	{
		FSkidTestWorld W;
		const FVector2D N(-0.5f, 0.866025f);
		const FVector2D T(0.866025f, 0.5f);
		const FVector2D SurfacePoint = -101.f * N; // skid is 101 cm from the face: contact in the first step
		W.SpawnBox(FVector(SurfacePoint.X, SurfacePoint.Y, 0.f), FVector(2000.f, 10.f, 500.f), 30.f);

		ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
		USkidHoverMovementComponent* M = Pawn->GetSkidMovement();
		M->SetSkidVelocity(FVector2D(2400.f, 0.f));

		FSkidTestWorld::Step(Pawn, 0.f, 0.f, false, Dt);
		TestTrue(TEXT("glancing hit makes contact in the first step"), M->GetLastStepHitCount() > 0);
		const FVector2D V = M->GetSkidVelocity();
		const float Along = FVector2D::DotProduct(V, T);
		TestTrue(FString::Printf(TEXT("tangential speed ~2078 (+/-10%%), got %.1f"), Along), FMath::Abs(Along - 2078.f) <= 207.8f);
		TestTrue(TEXT("no component into the wall after contact"), FVector2D::DotProduct(V, N) > -1.f);
	}

	// (b) Thrust held into a wall for 2 s: no creep, no speed into the wall.
	{
		FSkidTestWorld W;
		W.SpawnBox(FVector(300.f, 0.f, 0.f), FVector(10.f, 4000.f, 500.f), 0.f);
		ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
		USkidHoverMovementComponent* M = Pawn->GetSkidMovement();
		const float FaceX = 290.f;
		float WorstNormalSpeed = 0.f;
		float WorstPenetration = -TNumericLimits<float>::Max();
		bool bMadeContact = false;
		for (int32 I = 0; I < 120; ++I)
		{
			FSkidTestWorld::Step(Pawn, 1.f, 0.f, false, Dt);
			if (M->GetLastStepHitCount() > 0)
			{
				bMadeContact = true;
				WorstNormalSpeed = FMath::Max(WorstNormalSpeed, M->GetSkidVelocity().X);
			}
			WorstPenetration = FMath::Max(WorstPenetration, Pawn->GetActorLocation().X - (FaceX - SkidRadius));
		}
		TestTrue(TEXT("thrust into the wall registers contact"), bMadeContact);
		TestTrue(FString::Printf(TEXT("normal speed <= 1 cm/s on contact steps (%.3f)"), WorstNormalSpeed), WorstNormalSpeed <= 1.f);
		TestTrue(FString::Printf(TEXT("no creep past 0.5 cm (%.3f)"), WorstPenetration), WorstPenetration <= 0.5f);
	}

	// (c) 90 degree inside V-corner: driven into the corner, ends stopped and still.
	{
		FSkidTestWorld W;
		W.SpawnBox(FVector(300.f, 0.f, 0.f), FVector(10.f, 4000.f, 500.f), 0.f); // face X = 290
		W.SpawnBox(FVector(0.f, 300.f, 0.f), FVector(4000.f, 10.f, 500.f), 0.f); // face Y = 290
		ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
		USkidHoverMovementComponent* M = Pawn->GetSkidMovement();

		// Turn to 45 degrees at zero speed, then drive into the corner.
		FSkidTestWorld::Drive(Pawn, 0.f, 1.f, false, 45.f / 220.f, Dt);
		FSkidTestWorld::Drive(Pawn, 1.f, 0.f, false, 2.f, Dt);
		TestTrue(TEXT("corner reached: speed is ~0"), M->GetSpeed() < 1.f);

		int32 MovingFrames = 0;
		for (int32 I = 0; I < 60; ++I)
		{
			const FVector Before = Pawn->GetActorLocation();
			FSkidTestWorld::Step(Pawn, 1.f, 0.f, false, Dt);
			const float Moved = FVector::Dist(Before, Pawn->GetActorLocation());
			if (Moved >= 1.f)
			{
				++MovingFrames;
			}
		}
		TestEqual(TEXT("no jitter: no frame moves 1 cm or more for 1 s in the corner"), MovingFrames, 0);
		TestTrue(TEXT("final speed is ~0"), M->GetSpeed() < 1.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPawnReset, "SkidPatrol.Skid.Pawn.Reset", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPawnReset::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	W.SpawnBox(FVector(1500.f, 0.f, 0.f), FVector(10.f, 4000.f, 500.f), 0.f); // wall face at X = 1490
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
	USkidHoverMovementComponent* M = Pawn->GetSkidMovement();
	const float Dt = 1.f / 60.f;

	int32 PawnCountBefore = 0;
	for (TActorIterator<ASkidPawn> It(W.World); It; ++It)
	{
		++PawnCountBefore;
	}
	TestEqual(TEXT("one pawn in the world"), PawnCountBefore, 1);

	const FVector StartLocation(-1500.f, 0.f, SkidStartZ);
	bool bBoostedIntoWall = false;
	for (int32 I = 0; I < 10; ++I)
	{
		// Every run starts well short of the wall so the approach can build speed.
		Pawn->SetActorLocation(StartLocation, false, nullptr, ETeleportType::TeleportPhysics);

		if (I % 2 == 0)
		{
			// Boost into the wall. Record the speed just before the step that makes contact.
			for (int32 Step = 0; Step < 360 && !bBoostedIntoWall; ++Step)
			{
				const float SpeedBefore = M->GetSpeed();
				FSkidTestWorld::Step(Pawn, 1.f, 0.f, true, Dt);
				if (M->GetLastStepHitCount() > 0)
				{
					bBoostedIntoWall = SpeedBefore >= 3000.f;
					break;
				}
			}
		}
		else
		{
			// Coast with a little velocity.
			FSkidTestWorld::Drive(Pawn, 1.f, 0.f, false, 0.5f, Dt);
		}

		const FVector Before = Pawn->GetActorLocation();
		Pawn->RequestReset();
		TestTrue(FString::Printf(TEXT("reset %d keeps location"), I + 1), Before.Equals(Pawn->GetActorLocation(), 0.01f));
		TestFalse(FString::Printf(TEXT("reset %d clears boost"), I + 1), M->IsBoosting());

		// One zero-input step after the reset: velocity is exactly zero.
		FSkidTestWorld::Step(Pawn, 0.f, 0.f, false, Dt);
		TestTrue(FString::Printf(TEXT("reset %d: velocity exactly zero"), I + 1), M->GetSkidVelocity() == FVector2D::ZeroVector);
		TestTrue(FString::Printf(TEXT("reset %d keeps Z"), I + 1), FMath::IsNearlyEqual(Pawn->GetActorLocation().Z, SkidStartZ, 0.01f));
	}

	TestTrue(TEXT("at least one reset was at boost speed against a wall"), bBoostedIntoWall);
	TestEqual(TEXT("ResetCount is 10"), Pawn->ResetCount, 10);

	int32 PawnCountAfter = 0;
	ASkidPawn* Found = nullptr;
	for (TActorIterator<ASkidPawn> It(W.World); It; ++It)
	{
		++PawnCountAfter;
		Found = *It;
	}
	TestEqual(TEXT("still one pawn after 10 resets"), PawnCountAfter, 1);
	TestTrue(TEXT("the same pawn instance survives the resets"), Found == Pawn);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPawnDisplay, "SkidPatrol.Skid.Pawn.Display", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPawnDisplay::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("arrow hidden at 49 cm/s"), ASkidPawn::ArrowVisibleForSpeed(49.f));
	TestTrue(TEXT("arrow visible at 51 cm/s"), ASkidPawn::ArrowVisibleForSpeed(51.f));
	TestTrue(FString::Printf(TEXT("arrow 460 cm at 2400 cm/s (got %.1f)"), ASkidPawn::ArrowLengthForSpeed(2400.f)),
		FMath::IsNearlyEqual(ASkidPawn::ArrowLengthForSpeed(2400.f), 460.f, 0.01f));

	// While drifting the velocity points away from the nose: arrow yaw differs from heading.
	const float Heading = 0.f;
	const float ArrowYaw = ASkidPawn::ArrowYawForVelocity(FVector2D(1000.f, 600.f));
	TestTrue(FString::Printf(TEXT("drift arrow points away from the nose (%.1f deg off)"), ArrowYaw - Heading), FMath::Abs(ArrowYaw - Heading) > 20.f);

	const FLinearColor Nose = ASkidPawn::NoseColor();
	const FLinearColor Body = ASkidPawn::BodyColor();
	const FLinearColor Arrow = ASkidPawn::ArrowColor();
	TestFalse(TEXT("nose and body differ"), Nose.Equals(Body, 0.01f));
	TestFalse(TEXT("arrow and body differ"), Arrow.Equals(Body, 0.01f));
	TestFalse(TEXT("nose and arrow differ"), Nose.Equals(Arrow, 0.01f));
	TestFalse(TEXT("nose is not cyan"), Nose.Equals(Body, 0.5f));
	TestFalse(TEXT("arrow is not cyan"), Arrow.Equals(Body, 0.5f));

	// Body footprint is longer than it is wide.
	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, SkidStartZ), 0.f);
	TestNotNull(TEXT("skid spawns"), Pawn);
	TInlineComponentArray<UStaticMeshComponent*> Meshes(Pawn);
	const UStaticMeshComponent* BodyMesh = nullptr;
	for (UStaticMeshComponent* Mesh : Meshes)
	{
		if (Mesh->GetFName() == TEXT("Body"))
		{
			BodyMesh = Mesh;
		}
	}
	if (TestNotNull(TEXT("body mesh exists"), BodyMesh))
	{
		const FVector Scale = BodyMesh->GetRelativeScale3D();
		TestTrue(TEXT("body is longer than it is wide"), Scale.X > Scale.Y);
	}
	return true;
}

#endif
