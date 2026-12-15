// Skid Patrol 2219

#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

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
	for (const TCHAR* Key : {TEXT("GameDefaultMap"), TEXT("EditorStartupMap")})
	{
		FString Value;
		GConfig->GetString(TEXT("/Script/EngineSettings.GameMapsSettings"), Key, Value, GEngineIni);
		TestEqual(FString::Printf(TEXT("%s is the course"), Key), FSoftObjectPath(Value), Course);
	}
	return true;
}

#endif
