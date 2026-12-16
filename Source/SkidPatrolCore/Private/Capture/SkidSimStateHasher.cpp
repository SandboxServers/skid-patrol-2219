// Skid Patrol 2219

#include "Capture/SkidSimStateHasher.h"
#include "Capture/SkidSha256.h"
#include "Misc/CString.h"

namespace
{
	constexpr int64 NonFiniteSentinel = INT64_MIN;
	constexpr double MaxQuantised = 9.0e18;
	constexpr uint8 DumpVersion = 1;

	/** Rounds Value * Scale to the nearest integer. Non-finite values return the sentinel. */
	int64 Quantise(double Value, double Scale)
	{
		if (!FMath::IsFinite(Value))
		{
			return NonFiniteSentinel;
		}
		const double Scaled = FMath::Clamp(FMath::RoundToDouble(Value * Scale), -MaxQuantised, MaxQuantised);
		return static_cast<int64>(Scaled);
	}

	/** Angle in [0, 360) rounded to 0.01 degree, wrapped so 360.00 and 0.00 match. */
	int64 QuantiseAngle(double DegreesValue)
	{
		if (!FMath::IsFinite(DegreesValue))
		{
			return NonFiniteSentinel;
		}
		double Wrapped = FMath::Fmod(DegreesValue, 360.0);
		if (Wrapped < 0.0)
		{
			Wrapped += 360.0;
		}
		const int64 Hundredths = Quantise(Wrapped, 100.0);
		return ((Hundredths % 36000) + 36000) % 36000;
	}

	void AppendByte(TArray<uint8>& Dump, uint8 Value)
	{
		Dump.Add(Value);
	}

	void AppendU32(TArray<uint8>& Dump, uint32 Value)
	{
		for (int32 I = 0; I < 4; ++I)
		{
			Dump.Add(static_cast<uint8>(Value >> (8 * I)));
		}
	}

	void AppendI64(TArray<uint8>& Dump, int64 Value)
	{
		const uint64 Bits = static_cast<uint64>(Value);
		for (int32 I = 0; I < 8; ++I)
		{
			Dump.Add(static_cast<uint8>(Bits >> (8 * I)));
		}
	}

	bool Utf8Less(const TArray<uint8>& A, const TArray<uint8>& B)
	{
		const int32 Common = FMath::Min(A.Num(), B.Num());
		for (int32 I = 0; I < Common; ++I)
		{
			if (A[I] != B[I])
			{
				return A[I] < B[I];
			}
		}
		return A.Num() < B.Num();
	}
}

void FSkidSimStateHasher::AddSkid(FVector PosCm, FVector VelCmPerS, float HeadingDeg, float Boost, float Heat)
{
	if (bSkidSet && Error.IsEmpty())
	{
		Error = TEXT("skid added twice");
	}
	bSkidSet = true;

	SkidPos[0] = Quantise(PosCm.X, 10.0);
	SkidPos[1] = Quantise(PosCm.Y, 10.0);
	SkidPos[2] = Quantise(PosCm.Z, 10.0);
	SkidVel[0] = Quantise(VelCmPerS.X, 10.0);
	SkidVel[1] = Quantise(VelCmPerS.Y, 10.0);
	SkidVel[2] = Quantise(VelCmPerS.Z, 10.0);
	SkidHeading = QuantiseAngle(static_cast<double>(HeadingDeg));
	SkidBoost = Quantise(static_cast<double>(Boost), 1000.0);
	SkidHeat = Quantise(static_cast<double>(Heat), 1000.0);
}

void FSkidSimStateHasher::AddSteps(int64 TotalSteps)
{
	Steps = TotalSteps;
}

void FSkidSimStateHasher::AddActor(FName StableId, FVector PosCm, float Health, uint8 State)
{
	FActorEntry Entry;
	Entry.Id = StableId.ToString();
	const FTCHARToUTF8 Utf8(*Entry.Id);
	Entry.IdUtf8.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());

	for (const FActorEntry& Existing : Actors)
	{
		if (Existing.Id == Entry.Id)
		{
			if (Error.IsEmpty())
			{
				Error = FString::Printf(TEXT("duplicate actor id \"%s\""), *Entry.Id);
			}
			break;
		}
	}

	Entry.Pos[0] = Quantise(PosCm.X, 10.0);
	Entry.Pos[1] = Quantise(PosCm.Y, 10.0);
	Entry.Pos[2] = Quantise(PosCm.Z, 10.0);
	Entry.Health = Quantise(static_cast<double>(Health), 1000.0);
	Entry.State = State;
	Actors.Add(Entry);
}

FString FSkidSimStateHasher::HexDigest() const
{
	TArray<FActorEntry> Sorted = Actors;
	Sorted.StableSort([](const FActorEntry& A, const FActorEntry& B)
		{ return Utf8Less(A.IdUtf8, B.IdUtf8); });

	TArray<uint8> Dump;
	AppendByte(Dump, DumpVersion);

	AppendByte(Dump, 'S');
	for (int32 I = 0; I < 3; ++I)
	{
		AppendI64(Dump, SkidPos[I]);
	}
	for (int32 I = 0; I < 3; ++I)
	{
		AppendI64(Dump, SkidVel[I]);
	}
	AppendI64(Dump, SkidHeading);
	AppendI64(Dump, SkidBoost);
	AppendI64(Dump, SkidHeat);

	AppendByte(Dump, 'T');
	AppendI64(Dump, Steps);

	AppendByte(Dump, 'A');
	AppendU32(Dump, static_cast<uint32>(Sorted.Num()));
	for (const FActorEntry& Actor : Sorted)
	{
		AppendU32(Dump, static_cast<uint32>(Actor.IdUtf8.Num()));
		Dump.Append(Actor.IdUtf8);
		for (int32 I = 0; I < 3; ++I)
		{
			AppendI64(Dump, Actor.Pos[I]);
		}
		AppendI64(Dump, Actor.Health);
		AppendByte(Dump, Actor.State);
	}

	return FSkidSha256::HexOf(Dump);
}
