// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

/**
 * Hashes simulation state for the determinism check.
 *
 * Quantisation: positions and velocities (cm, cm/s) round to 1 mm (round(cm * 10)). Angles normalise to [0, 360)
 * and round to 0.01 degree (round(deg * 100), wrapped so 360.00 equals 0.00). Boost, heat and health round to
 * 0.001. NaN and infinity encode as INT64_MIN.
 *
 * Canonical dump, the bytes that are hashed, in order. Integers are little-endian, two's complement:
 *   u8   version = 1
 *   u8   'S'                 then skid: pos x,y,z (i64 mm), vel x,y,z (i64 mm/s), heading (i64 0.01 deg),
 *                            boost (i64 0.001), heat (i64 0.001)
 *   u8   'T'                 then steps (i64)
 *   u8   'A'                 then count (u32), then each actor sorted by StableId.ToString() in UTF-8 byte order:
 *                              id (u32 length, then UTF-8 bytes), pos x,y,z (i64 mm), health (i64 0.001), state (u8)
 * Digest is FSkidSha256 of the dump, as 64 lowercase hex characters.
 *
 * Two actors with the same id are both kept and HasError() reports it, so they never silently collapse.
 */
struct SKIDPATROLCORE_API FSkidSimStateHasher
{
	void AddSkid(FVector PosCm, FVector VelCmPerS, float HeadingDeg, float Boost, float Heat);
	void AddSteps(int64 TotalSteps);
	void AddActor(FName StableId, FVector PosCm, float Health, uint8 State);

	FString HexDigest() const;

	bool HasError() const { return !Error.IsEmpty(); }
	const FString& GetError() const { return Error; }

private:
	struct FActorEntry
	{
		FString Id;
		TArray<uint8> IdUtf8;
		int64 Pos[3] = {0, 0, 0};
		int64 Health = 0;
		uint8 State = 0;
	};

	int64 SkidPos[3] = {0, 0, 0};
	int64 SkidVel[3] = {0, 0, 0};
	int64 SkidHeading = 0;
	int64 SkidBoost = 0;
	int64 SkidHeat = 0;
	bool bSkidSet = false;
	int64 Steps = 0;
	TArray<FActorEntry> Actors;
	FString Error;
};
