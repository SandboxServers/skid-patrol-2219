// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidWeaponHeat.generated.h"

/** Fire rate and heat for one weapon. Overheating locks the weapon until it cools to the restart level. */
USTRUCT(BlueprintType)
struct SKIDPATROLWEAPONS_API FSkidWeaponSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon")
	float FireInterval = 0.12f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon")
	float HeatPerShot = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon")
	float MaxHeat = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon")
	float CoolPerSecond = 35.f;
	/** Fraction of MaxHeat the weapon must cool to after overheating. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon")
	float RestartFraction = 0.4f;
};

USTRUCT(BlueprintType)
struct SKIDPATROLWEAPONS_API FSkidWeaponHeat
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	float Heat = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	float Cooldown = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	bool bOverheated = false;

	/** Fires if the weapon is ready; returns whether it fired. */
	bool TryFire(const FSkidWeaponSpec& Spec);

	void Tick(const FSkidWeaponSpec& Spec, float DeltaSeconds);
};
