// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Containers/StaticArray.h"

/**
 * SHA-256 (FIPS 180-4). In-repo because the engine's FSHA1 does not meet the manifest contract. Streaming:
 * Update any number of times, then Finalize once. Output is lowercase hex.
 */
struct SKIDPATROLCORE_API FSkidSha256
{
	FSkidSha256();

	void Update(TConstArrayView<uint8> Bytes);
	TStaticArray<uint8, 32> Finalize();
	FString FinalizeHex();

	/** One-shot digest of a byte buffer as 64 lowercase hex characters. */
	static FString HexOf(TConstArrayView<uint8> Bytes);

private:
	void Compress(const uint8* Block);

	uint32 State[8];
	uint8 Buffer[64];
	int32 BufferLength = 0;
	uint64 TotalBytes = 0;
};
