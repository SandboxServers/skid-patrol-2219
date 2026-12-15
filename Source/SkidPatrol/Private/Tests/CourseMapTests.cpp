// Skid Patrol 2219

#include "Engine/GameInstance.h"
#include "Engine/Level.h"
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

	static FVector BoundsSize(const AActor& Actor)
	{
		FVector Origin, Extent;
		Actor.GetActorBounds(false, Origin, Extent);
		return Extent * 2.0;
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
		const FVector Size = BoundsSize(*Walls[0]);
		TestTrue(FString::Printf(TEXT("Wall at least 60 m long (%.1f m)"), FMath::Max(Size.X, Size.Y) / 100.0), FMath::Max(Size.X, Size.Y) >= 6000.0);
	}

	const TArray<AActor*> Boxes = WithTag(*World, TEXT("Course.BrakingBox"));
	if (TestEqual(TEXT("One braking box"), Boxes.Num(), 1))
	{
		const FVector Size = BoundsSize(*Boxes[0]);
		const double Short = FMath::Min(Size.X, Size.Y);
		const double Long = FMath::Max(Size.X, Size.Y);
		TestTrue(FString::Printf(TEXT("Braking box 6 x 10 m (%.2f x %.2f m)"), Short / 100.0, Long / 100.0), FMath::IsNearlyEqual(Short, 600.0, 10.0) && FMath::IsNearlyEqual(Long, 1000.0, 10.0));
	}

	TestEqual(TEXT("One bend"), WithTag(*World, TEXT("Course.Bend")).Num(), 1);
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
