// Skid Patrol 2219

#include "Capture/SkidCaptureSimState.h"
#include "Capture/SkidSimStateHasher.h"
#include "SkidHoverMovementComponent.h"
#include "SkidCombatComponent.h"
#include "SkidPawn.h"
#include "SkidPracticeDrone.h"
#include "SkidDamageModel.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace SkidCapture
{
	bool HashSimState(const UWorld* World, const ASkidPawn* Skid, int64 StepsSinceOpen, FString& OutHash, FString& OutError)
	{
		if (!World || !Skid)
		{
			OutError = TEXT("no world or skid to hash");
			return false;
		}

		FSkidSimStateHasher Hasher;
		const USkidHoverMovementComponent* Movement = Skid->GetSkidMovement();
		const USkidCombatComponent* Combat = Skid->FindComponentByClass<USkidCombatComponent>();

		const FVector2D Velocity = Movement->GetSkidVelocity();
		Hasher.AddSkid(Movement->GetSimLocation(), FVector(Velocity.X, Velocity.Y, 0.f), Movement->GetHeadingDeg(),
			Movement->IsBoosting() ? 1.f : 0.f, Combat ? Combat->GetHeat().Heat : 0.f);
		Hasher.AddSteps(StepsSinceOpen);

		TArray<ASkidPracticeDrone*> Drones;
		for (TActorIterator<ASkidPracticeDrone> It(World); It; ++It)
		{
			Drones.Add(*It);
		}
		// Insertion sort by stable name: a handful of drones, and it keeps the hash independent of iteration order.
		for (int32 I = 1; I < Drones.Num(); ++I)
		{
			for (int32 J = I; J > 0 && FCString::Strcmp(*Drones[J - 1]->GetName(), *Drones[J]->GetName()) > 0; --J)
			{
				Swap(Drones[J - 1], Drones[J]);
			}
		}

		for (const ASkidPracticeDrone* Drone : Drones)
		{
			const FSkidDamageState& Damage = Drone->GetDamageState();
			Hasher.AddActor(Drone->GetFName(), Drone->GetActorLocation(), Damage.Shield + Damage.Armour, Damage.bDestroyed ? 1 : 0);
		}

		if (Hasher.HasError())
		{
			OutError = Hasher.GetError();
			return false;
		}
		OutHash = Hasher.HexDigest();
		return true;
	}
}
