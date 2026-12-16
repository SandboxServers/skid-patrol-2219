// Skid Patrol 2219

#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Components/PrimitiveComponent.h"
#include "Components/BillboardComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "CollisionQueryParams.h"
#include "Engine/StaticMeshActor.h"
#include "Misc/PackageName.h"
#include "SkidGameTestWorld.h"
#include "SkidHoverMovementComponent.h"
#include "SkidPawn.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidPatrolCourseTest
{
	static const TCHAR* CoursePackage = TEXT("/Game/Maps/L_Harborline_Course");
	static const TCHAR* CourseObjectPath = TEXT("/Game/Maps/L_Harborline_Course.L_Harborline_Course");

	static UWorld* LoadCourse()
	{
		UPackage* Package = LoadPackage(nullptr, CoursePackage, LOAD_None);
		return Package ? UWorld::FindWorldInPackage(Package) : nullptr;
	}

	static TArray<AActor*> WithTag(const UWorld& World, FName Tag)
	{
		TArray<AActor*> Found;
		for (AActor* Actor : World.PersistentLevel->Actors)
		{
			if (Actor && Actor->ActorHasTag(Tag))
			{
				Found.Add(Actor);
			}
		}
		return Found;
	}

	/**
	 * Size of an actor's primitives, valid without registration.
	 * The package is only loaded, never added to a world: components are not registered, their attach parents are
	 * not restored and their cached world transforms are not trustworthy (the bend measured 90 x 110 m for a 22 m
	 * arc, because its root sat at the actor's world position while its segments were still in actor space).
	 * Size does not depend on where the actor is, so the actor's location is dropped and every primitive is placed
	 * from its serialized relative transform, with the root contributing only its rotation and scale.
	 * Segments are assumed attached directly to the root, which has no rotation or scale here.
	 * Axis-aligned: a rotated segment inflates its own box, as in the real arc.
	 */
	static bool BoundsSize(const AActor& Actor, FVector& OutSize)
	{
		FBox Box(ForceInit);
		TInlineComponentArray<UPrimitiveComponent*> Prims(&Actor);
		for (const UPrimitiveComponent* Comp : Prims)
		{
			// Editor billboards are not course geometry.
			if (Comp->IsA<UBillboardComponent>())
			{
				continue;
			}
			// The package is loaded unregistered, so attach parents are not restored and cached world
			// transforms are untrustworthy: place each primitive from its relative transform.
			FTransform Placed = Comp->GetRelativeTransform();
			if (Comp == Actor.GetRootComponent())
			{
				Placed.SetLocation(FVector::ZeroVector);
			}
			Box += Comp->CalcBounds(Placed).GetBox();
		}
		OutSize = Box.IsValid ? Box.GetSize() : FVector::ZeroVector;
		return Box.IsValid != 0;
	}

	/** Size-only form of BoundsSize; zero when the actor has no primitives. */
	static FVector BoundsSize(const AActor& Actor)
	{
		FVector Size = FVector::ZeroVector;
		BoundsSize(Actor, Size);
		return Size;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseLayout, "SkidPatrol.Game.Course.Layout", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCourseLayout::RunTest(const FString& Parameters)
{
	using namespace SkidPatrolCourseTest;
	UWorld* World = LoadCourse();
	if (!TestNotNull(TEXT("Course map loads"), World))
	{
		return false;
	}

	int32 StartCount = 0;
	for (AActor* Actor : World->PersistentLevel->Actors)
	{
		StartCount += Cast<APlayerStart>(Actor) ? 1 : 0;
	}
	TestEqual(TEXT("One PlayerStart"), StartCount, 1);

	const TArray<AActor*> Pylons = WithTag(*World, TEXT("Course.Pylon"));
	if (TestEqual(TEXT("Two pylons"), Pylons.Num(), 2))
	{
		const double Apart = FVector::Dist(Pylons[0]->GetActorLocation(), Pylons[1]->GetActorLocation());
		TestTrue(FString::Printf(TEXT("Pylons 40 m +/- 2 m apart (%.1f m)"), Apart / 100.0), FMath::IsNearlyEqual(Apart, 4000.0, 200.0));
	}

	const TArray<AActor*> Walls = WithTag(*World, TEXT("Course.Wall"));
	if (TestEqual(TEXT("One wall"), Walls.Num(), 1))
	{
		FVector Size;
		TestTrue(TEXT("Wall has primitive bounds"), BoundsSize(*Walls[0], Size));
		TestTrue(FString::Printf(TEXT("Wall at least 60 m long (%.1f m)"), FMath::Max(Size.X, Size.Y) / 100.0), FMath::Max(Size.X, Size.Y) >= 6000.0);
	}

	const TArray<AActor*> Boxes = WithTag(*World, TEXT("Course.BrakingBox"));
	if (TestEqual(TEXT("One braking box"), Boxes.Num(), 1))
	{
		FVector Size;
		TestTrue(TEXT("Braking box has primitive bounds"), BoundsSize(*Boxes[0], Size));
		const double Short = FMath::Min(Size.X, Size.Y);
		const double Long = FMath::Max(Size.X, Size.Y);
		TestTrue(FString::Printf(TEXT("Braking box 6 x 10 m (%.2f x %.2f m)"), Short / 100.0, Long / 100.0), FMath::IsNearlyEqual(Short, 600.0, 10.0) && FMath::IsNearlyEqual(Long, 1000.0, 10.0));
	}

	const TArray<AActor*> Bends = WithTag(*World, TEXT("Course.Bend"));
	if (TestEqual(TEXT("One bend"), Bends.Num(), 1))
	{
		// 90 degree bend: 12 m inner radius + 10 m channel = 22 m outer radius, so the arc's
		// bounds are about 22 m square. An inner radius off by more than 1 m moves this past the band.
		FVector Size;
		TestTrue(TEXT("Bend has primitive bounds"), BoundsSize(*Bends[0], Size));
		TestTrue(FString::Printf(TEXT("Bend 22 m square for a 12 m inner radius (%.1f x %.1f m)"), Size.X / 100.0, Size.Y / 100.0),
			FMath::IsNearlyEqual(Size.X, 2200.0, 150.0) && FMath::IsNearlyEqual(Size.Y, 2200.0, 150.0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseBoot, "SkidPatrol.Game.Course.Boot", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCourseBoot::RunTest(const FString& Parameters)
{
	using namespace SkidPatrolCourseTest;
	const FSoftObjectPath Course(CourseObjectPath);

	// GameDefaultMap is read from the unpackaged default, DefaultEngine.ini. Config/Windows overrides it to the packaged
	// E1M01 for Windows builds, and that override also applies to the editor, so the effective value is not the default.
	// FConfigFile::Read returns nothing; a missing file or key leaves the value empty and the course check below fails.
	FConfigFile DefaultEngine;
	DefaultEngine.Read(FPaths::ProjectConfigDir() / TEXT("DefaultEngine.ini"));
	FString DefaultGameMap;
	DefaultEngine.GetString(TEXT("/Script/EngineSettings.GameMapsSettings"), TEXT("GameDefaultMap"), DefaultGameMap);
	TestEqual(TEXT("GameDefaultMap in DefaultEngine.ini is the course"), FSoftObjectPath(DefaultGameMap), Course);

	// The editor still opens the course: its effective EditorStartupMap is checked as it is loaded.
	FString EditorStartupMap;
	GConfig->GetString(TEXT("/Script/EngineSettings.GameMapsSettings"), TEXT("EditorStartupMap"), EditorStartupMap, GEngineIni);
	TestEqual(TEXT("EditorStartupMap is the course"), FSoftObjectPath(EditorStartupMap), Course);
	return true;
}

namespace SkidPatrolCourseTest
{
	constexpr float SkidRadius = 100.f;
	constexpr float BoostSpeed = 3600.f;
	constexpr float Dt = 1.f / 60.f;

	/**
	 * Copies the course's actors that can collide into a fresh world, so the loaded package is never
	 * initialised. Static meshes and the PlayerStart copy through SpawnActor's Template. Actors built from
	 * editor-added (instance) components, like the bend's edge pieces, get those components duplicated onto
	 * a plain root. Returns how many actors with the given tag were copied.
	 */
	static void CopyCourse(const UWorld& Source, FSkidGameWorld& Dest)
	{
		for (AActor* Actor : Source.PersistentLevel->Actors)
		{
			if (!Actor || Actor->IsA<AWorldSettings>())
			{
				continue;
			}
			TInlineComponentArray<UStaticMeshComponent*> MeshComps(Actor);
			const bool bTemplated = Actor->IsA<AStaticMeshActor>() || Actor->IsA<APlayerStart>();
			if (!bTemplated && MeshComps.Num() == 0)
			{
				continue;
			}

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Copy = nullptr;
			if (bTemplated)
			{
				// The template carries the root's relative transform and SpawnActor composes it with the
				// spawn transform, so pass identity or the actor lands at double its distance from the origin.
				Params.Template = Actor;
				const FTransform Identity = FTransform::Identity;
				Copy = Dest.World->SpawnActor(Actor->GetClass(), &Identity, Params);
			}
			else
			{
				Copy = Dest.World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
				USceneComponent* Root = NewObject<USceneComponent>(Copy, TEXT("CopyRoot"));
				// Static pieces cannot attach to a movable root, so the root takes the course's mobility.
				Root->SetMobility(EComponentMobility::Static);
				Copy->SetRootComponent(Root);
				Root->RegisterComponent();
				if (const USceneComponent* SourceRoot = Actor->GetRootComponent())
				{
					Root->SetRelativeTransform(SourceRoot->GetRelativeTransform());
				}
				Copy->Tags = Actor->Tags;
			}

			if (!Copy)
			{
				continue;
			}
			TInlineComponentArray<UStaticMeshComponent*> CopyComps(Copy);
			for (const UStaticMeshComponent* Comp : MeshComps)
			{
				const bool bPresent = CopyComps.ContainsByPredicate([Comp](const UStaticMeshComponent* C)
					{ return C->GetFName() == Comp->GetFName(); });
				if (bPresent || !Copy->GetRootComponent())
				{
					continue;
				}
				UStaticMeshComponent* Dup = DuplicateObject<UStaticMeshComponent>(Comp, Copy);
				Dup->SetupAttachment(Copy->GetRootComponent());
				Dup->SetRelativeTransform(Comp->GetRelativeTransform());
				Copy->AddInstanceComponent(Dup);
				Dup->RegisterComponent();
			}
		}
	}

	/** Which compass directions give a sphere sweep toward the actor whose first blocking hit is that actor. */
	static bool FindApproach(UWorld& World, const AActor& Target, float Z, FVector& OutStart, FVector& OutDir, float& OutDistToContact)
	{
		FVector Origin, Extent;
		Target.GetActorBounds(false, Origin, Extent);
		const FVector Centre(Origin.X, Origin.Y, Z);
		for (const FVector2D& Dir2D : {FVector2D(1, 0), FVector2D(-1, 0), FVector2D(0, 1), FVector2D(0, -1)})
		{
			const FVector Dir(Dir2D.X, Dir2D.Y, 0.f);
			const float HalfAlong = FMath::Abs(Dir.X) * Extent.X + FMath::Abs(Dir.Y) * Extent.Y;
			const FVector Start = Centre - Dir * (HalfAlong + 1500.f);
			FHitResult Hit;
			if (World.SweepSingleByChannel(Hit, Start, Centre, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(SkidRadius)) && Hit.GetActor() == &Target && !Hit.bStartPenetrating)
			{
				OutStart = Start;
				OutDir = Dir;
				OutDistToContact = Hit.Distance;
				return true;
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseMapPossession, "SkidPatrol.Game.Possession.CourseMap", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCourseMapPossession::RunTest(const FString& Parameters)
{
	using namespace SkidPatrolCourseTest;
	if (!FPackageName::DoesPackageExist(CoursePackage))
	{
		AddWarning(TEXT("Course map L_Harborline_Course is not in this workspace (a Lore asset); CourseMap skipped."));
		return true;
	}
	UWorld* Source = LoadCourse();
	if (!TestNotNull(TEXT("Course map loads"), Source))
	{
		return false;
	}

	FSkidGameWorld W;
	CopyCourse(*Source, W);
	if (!TestTrue(TEXT("the course PlayerStart spawns the skid through the game mode"), W.Start()))
	{
		return false;
	}
	ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
	if (!TestNotNull(TEXT("the possessed pawn is a skid"), Skid))
	{
		return false;
	}

	FVector StartLocation = FVector::ZeroVector;
	for (AActor* Actor : Source->PersistentLevel->Actors)
	{
		if (Cast<APlayerStart>(Actor))
		{
			StartLocation = Actor->GetActorLocation();
		}
	}
	const float HoverZ = Skid->GetSkidMovement()->GetHoverZ();

	TestTrue(TEXT("skid spawns at the PlayerStart"), FVector2D::Distance(FVector2D(Skid->GetActorLocation()), FVector2D(StartLocation)) < 1.f);
	TestTrue(TEXT("skid sits on the hover plane"), FMath::IsNearlyEqual(Skid->GetActorLocation().Z, HoverZ, 0.01f));
	if (FMath::Abs(HoverZ - StartLocation.Z) > 0.5f)
	{
		AddError(FString::Printf(TEXT("MAP DEFECT: PlayerStart Z %.1f is below the hover Z %.1f the movement component expects; it would be lifted at spawn."), StartLocation.Z, HoverZ));
	}

	FCollisionQueryParams IgnoreSkid(NAME_None, false, Skid);
	TestFalse(TEXT("hover Z clears the floor: nothing blocks the skid where it spawns"), W.World->OverlapBlockingTestByChannel(Skid->GetActorLocation(), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(SkidRadius), IgnoreSkid));

	// Planar sweep along the floor for a long way: the ground must never block it.
	FHitResult GroundHit;
	const FVector Here = Skid->GetActorLocation();
	for (const FVector& Dir : {FVector(1, 0, 0), FVector(0, 1, 0)})
	{
		const bool bBlocked = W.World->SweepSingleByChannel(GroundHit, Here, Here + Dir * 300.f, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(SkidRadius), IgnoreSkid);
		if (bBlocked)
		{
			TestTrue(TEXT("a planar sweep from the start is blocked only by a wall, never the ground"), FMath::Abs(GroundHit.ImpactNormal.Z) < 0.3f);
		}
	}

	// The copy must hold every tagged piece of the course, or the probes below would pass on nothing.
	for (const TCHAR* Tag : {TEXT("Course.Wall"), TEXT("Course.Pylon"), TEXT("Course.Bend"), TEXT("Course.BrakingBox")})
	{
		TestEqual(FString::Printf(TEXT("%s copied into the test world"), Tag), WithTag(*W.World, Tag).Num(), WithTag(*Source, Tag).Num());
		TestTrue(FString::Printf(TEXT("%s exists in the course"), Tag), WithTag(*Source, Tag).Num() > 0);
	}

	// Boost at each barrier and require the skid to stop on the near side.
	auto ProbeBarrier = [&](AActor* Target, const FString& Label, bool bExpectStop)
	{
		FVector Start, Dir;
		float DistToContact = 0.f;
		if (!FindApproach(*W.World, *Target, HoverZ, Start, Dir, DistToContact))
		{
			// A barrier that does not stop a skid is a map defect and fails the test; the message keeps
			// the numbers a content fix needs.
			FVector Origin, Extent;
			Target->GetActorBounds(false, Origin, Extent);
			AddError(FString::Printf(TEXT("MAP DEFECT: %s does not stop a skid. It spans Z %.0f to %.0f cm; the skid's sphere spans Z %.0f to %.0f cm at hover Z %.0f."),
				*Label, Origin.Z - Extent.Z, Origin.Z + Extent.Z, HoverZ - SkidRadius, HoverZ + SkidRadius, HoverZ));
			return;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
		ASkidPawn* Probe = W.World->SpawnActor<ASkidPawn>(ASkidPawn::StaticClass(), Start, FRotator(0.f, Yaw, 0.f), Params);
		if (!TestNotNull(*FString::Printf(TEXT("%s probe skid spawns"), *Label), Probe))
		{
			return;
		}
		USkidHoverMovementComponent* Move = Probe->GetSkidMovement();
		Move->SetSkidHeadingDeg(Yaw);
		Move->SetSkidVelocity(FVector2D(Dir.X, Dir.Y) * BoostSpeed);
		float MaxTravel = 0.f;
		int32 ContactFrames = 0;
		bool bEverInside = false;
		FCollisionQueryParams IgnoreProbe(NAME_None, false, Probe);
		for (int32 Frame = 0; Frame < 240; ++Frame)
		{
			Probe->SetSkidInput(1.f, 0.f, true);
			Move->StepSkid(Dt);
			ContactFrames += Move->GetLastStepHitCount() > 0 ? 1 : 0;
			MaxTravel = FMath::Max(MaxTravel, static_cast<float>(FVector::DotProduct(Probe->GetActorLocation() - Start, Dir)));
			bEverInside |= W.World->OverlapBlockingTestByChannel(Probe->GetActorLocation(), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(SkidRadius - 1.f), IgnoreProbe);
		}
		TestTrue(FString::Printf(TEXT("%s: the boosting skid made contact"), *Label), ContactFrames > 0);
		TestFalse(FString::Printf(TEXT("%s: the skid never ended a frame inside the barrier"), *Label), bEverInside);
		if (bExpectStop)
		{
			const FVector2D Velocity = Move->GetSkidVelocity();
			const float Into = FVector2D::DotProduct(Velocity, FVector2D(Dir.X, Dir.Y));
			TestTrue(FString::Printf(TEXT("%s stops a boosting skid (travelled %.1f of %.1f cm to contact)"), *Label, MaxTravel, DistToContact), MaxTravel <= DistToContact + 1.f);
			TestTrue(FString::Printf(TEXT("%s: speed into the barrier after contact is %.2f cm/s"), *Label, Into), Into <= 1.f);
		}
		TestTrue(FString::Printf(TEXT("%s: the skid stayed on the hover plane"), *Label), FMath::IsNearlyEqual(Probe->GetActorLocation().Z, HoverZ, 0.01f));
		Probe->Destroy();
	};

	for (AActor* Wall : WithTag(*W.World, TEXT("Course.Wall")))
	{
		ProbeBarrier(Wall, TEXT("wall"), true);
	}
	for (AActor* Pylon : WithTag(*W.World, TEXT("Course.Pylon")))
	{
		ProbeBarrier(Pylon, TEXT("pylon"), true);
	}
	// The bend edge is an arc: a boosting skid meets it at an angle and slides along it, so the check is
	// that it made contact and never got inside, not that it stopped.
	for (AActor* Bend : WithTag(*W.World, TEXT("Course.Bend")))
	{
		ProbeBarrier(Bend, TEXT("bend edge"), false);
	}

	// The braking box is a ground marking: a sphere sweep right across it must not be blocked by it.
	for (AActor* Box : WithTag(*W.World, TEXT("Course.BrakingBox")))
	{
		FVector Origin, Extent;
		Box->GetActorBounds(false, Origin, Extent);
		TArray<FHitResult> Hits;
		const FVector From(Origin.X - Extent.X - 300.f, Origin.Y, HoverZ);
		const FVector To(Origin.X + Extent.X + 300.f, Origin.Y, HoverZ);
		W.World->SweepMultiByChannel(Hits, From, To, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(SkidRadius));
		bool bBoxBlocks = false;
		for (const FHitResult& Hit : Hits)
		{
			bBoxBlocks |= Hit.bBlockingHit && Hit.GetActor() == Box;
		}
		TestFalse(TEXT("braking box does not block the skid"), bBoxBlocks);
	}
	return true;
}

// The map probes need no Lore asset here: synthetic pylons stand in, so the failure path is exercised on every run.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCoursePylonProbe, "SkidPatrol.Game.Course.PylonProbe", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCoursePylonProbe::RunTest(const FString& Parameters)
{
	using namespace SkidPatrolCourseTest;
	FSkidGameWorld W;
	W.SpawnFloor();
	W.SpawnPlayerStart(FVector(0.f, 0.f, 105.f));
	// Grounded pylon (Z 0..750) and the reported defect (Z 250..750), 40 m apart.
	AActor* Grounded = W.SpawnBox(FVector(3000.f, 0.f, 375.f), FVector(100.f, 100.f, 375.f));
	AActor* Floating = W.SpawnBox(FVector(3000.f, 4000.f, 500.f), FVector(100.f, 100.f, 250.f));
	if (!TestTrue(TEXT("game starts"), W.Start()))
	{
		return false;
	}
	ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
	if (!TestNotNull(TEXT("skid spawned"), Skid))
	{
		return false;
	}
	const float HoverZ = Skid->GetSkidMovement()->GetHoverZ();

	TestTrue(FString::Printf(TEXT("a PlayerStart at Z 105 needs no lift (hover Z %.2f)"), HoverZ), FMath::Abs(HoverZ - 105.f) <= 0.5f);

	FVector Start, Dir;
	float Dist = 0.f;
	TestTrue(TEXT("a pylon from Z 0 to 750 is the first hit for a sphere at hover Z"), FindApproach(*W.World, *Grounded, HoverZ, Start, Dir, Dist));
	TestFalse(TEXT("a pylon from Z 250 to 750 is flown under: the probe finds no approach"), FindApproach(*W.World, *Floating, HoverZ, Start, Dir, Dist));

	// The skid's sphere spans Z 5 to 205 and the floating pylon's lower face is at 250.
	FCollisionQueryParams IgnoreSkid(NAME_None, false, Skid);
	FHitResult Hit;
	const FVector From(1000.f, 4000.f, HoverZ);
	TestFalse(TEXT("a sphere at hover Z passes under the floating pylon"), W.World->SweepSingleByChannel(Hit, From, From + FVector(4000.f, 0.f, 0.f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(SkidRadius), IgnoreSkid));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseBoostBound, "SkidPatrol.Game.Course.BoostBound", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCourseBoostBound::RunTest(const FString& Parameters)
{
	using namespace SkidPatrolCourseTest;
	const FSkidMovementParams Defaults;
	TestTrue(FString::Printf(TEXT("the course probe speed %.0f is at least the skid's boost top speed %.0f"), BoostSpeed, Defaults.MaxSpeed * Defaults.BoostMultiplier), BoostSpeed >= Defaults.MaxSpeed * Defaults.BoostMultiplier);

	// A boosting skid at that speed is stopped by a grounded pylon and ends no frame inside it.
	FSkidGameWorld W;
	W.SpawnFloor();
	W.SpawnPlayerStart(FVector(0.f, 0.f, 105.f));
	W.SpawnBox(FVector(3000.f, 0.f, 375.f), FVector(100.f, 100.f, 375.f));
	if (!TestTrue(TEXT("game starts"), W.Start()))
	{
		return false;
	}
	ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
	if (!TestNotNull(TEXT("skid spawned"), Skid))
	{
		return false;
	}
	USkidHoverMovementComponent* Move = Skid->GetSkidMovement();
	Move->SetSkidHeadingDeg(0.f);
	Move->SetSkidVelocity(FVector2D(BoostSpeed, 0.f));
	FCollisionQueryParams IgnoreSkid(NAME_None, false, Skid);
	bool bInside = false;
	for (int32 Frame = 0; Frame < 240; ++Frame)
	{
		Skid->SetSkidInput(1.f, 0.f, true);
		Move->StepSkid(Dt);
		bInside |= W.World->OverlapBlockingTestByChannel(Skid->GetActorLocation(), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(SkidRadius - 1.f), IgnoreSkid);
	}
	TestFalse(TEXT("boosting skid never ends a frame inside the pylon"), bInside);
	TestTrue(FString::Printf(TEXT("boosting skid stopped short of the pylon face at X 2900 (X %.1f)"), Skid->GetActorLocation().X), Skid->GetActorLocation().X <= 2800.f + 1.f);
	return true;
}

#endif
