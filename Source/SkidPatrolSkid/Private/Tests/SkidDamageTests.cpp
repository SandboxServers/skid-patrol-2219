// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidDamageModel.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr float Tol = 1.e-3f;
	constexpr float Inf = std::numeric_limits<float>::infinity();
	constexpr float NaN = std::numeric_limits<float>::quiet_NaN();

	FSkidDamageSpec MakeSpec(float Shield, float Armour, float Regen, float Delay)
	{
		FSkidDamageSpec S;
		S.MaxShield = Shield;
		S.MaxArmour = Armour;
		S.ShieldRegenPerSecond = Regen;
		S.ShieldRegenDelay = Delay;
		return S;
	}

	FSkidDamageState MakeState(float Shield, float Armour)
	{
		FSkidDamageState S;
		S.Shield = Shield;
		S.Armour = Armour;
		return S;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDamageDefaults, "SkidPatrol.Skid.Damage.SpecDefaults", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDamageDefaults::RunTest(const FString& Parameters)
{
	const FSkidDamageSpec Spec;
	TestEqual(TEXT("MaxShield"), Spec.MaxShield, 100.f);
	TestEqual(TEXT("MaxArmour"), Spec.MaxArmour, 100.f);
	TestEqual(TEXT("Regen/s"), Spec.ShieldRegenPerSecond, 20.f);
	TestEqual(TEXT("Delay"), Spec.ShieldRegenDelay, 4.f);

	const FSkidDamageState Fresh = FSkidDamageModel::MakeInitialState(Spec);
	TestEqual(TEXT("fresh shield full"), Fresh.Shield, 100.f);
	TestEqual(TEXT("fresh armour full"), Fresh.Armour, 100.f);
	TestFalse(TEXT("fresh not destroyed"), Fresh.bDestroyed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDamageOverflow, "SkidPatrol.Skid.Damage.Overflow", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDamageOverflow::RunTest(const FString& Parameters)
{
	const FSkidDamageSpec Spec;
	FSkidDamageState S = MakeState(10.f, 50.f);
	const FSkidDamageResult R = S.ApplyDamage(Spec, 25.f);
	TestEqual(TEXT("shield emptied"), S.Shield, 0.f);
	TestEqual(TEXT("overflow into armour"), S.Armour, 35.f);
	TestEqual(TEXT("shield damage reported"), R.ShieldDamage, 10.f);
	TestEqual(TEXT("armour damage reported"), R.ArmourDamage, 15.f);
	TestFalse(TEXT("not destroyed"), R.bDestroyedThisHit);

	FSkidDamageState Small = MakeState(40.f, 50.f);
	Small.ApplyDamage(Spec, 25.f);
	TestEqual(TEXT("small hit leaves armour"), Small.Armour, 50.f);
	TestEqual(TEXT("small hit costs shield"), Small.Shield, 15.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDamageRegenTiming, "SkidPatrol.Skid.Damage.RegenTiming", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDamageRegenTiming::RunTest(const FString& Parameters)
{
	const FSkidDamageSpec Spec = MakeSpec(100.f, 100.f, 20.f, 4.f);
	FSkidDamageState S = FSkidDamageModel::MakeInitialState(Spec);
	S.ApplyDamage(Spec, 60.f); // shield 40

	S.Tick(Spec, 3.9f);
	TestEqual(TEXT("no regen before delay"), S.Shield, 40.f, Tol);

	S.Tick(Spec, 1.1f); // 4.0 -> 5.0: one second of regen
	TestEqual(TEXT("regen starts after delay at spec rate"), S.Shield, 60.f, Tol);

	S.ApplyDamage(Spec, 10.f); // shield 50, delay restarts
	S.Tick(Spec, 3.f);
	TestEqual(TEXT("second hit restarts delay"), S.Shield, 50.f, Tol);
	S.Tick(Spec, 2.f); // 1s past delay
	TestEqual(TEXT("regen resumes after restarted delay"), S.Shield, 70.f, Tol);

	S.Tick(Spec, 1000.f);
	TestEqual(TEXT("shield clamps to max"), S.Shield, 100.f, Tol);
	S.Tick(Spec, FLT_MAX);
	TestEqual(TEXT("huge tick still clamps"), S.Shield, 100.f, Tol);

	// A hit on an already empty shield resets the delay.
	FSkidDamageState Empty = MakeState(0.f, 100.f);
	Empty.SecondsSinceLastHit = 10.f;
	Empty.ApplyDamage(Spec, 5.f);
	TestEqual(TEXT("hit on empty shield resets timer"), Empty.SecondsSinceLastHit, 0.f);

	// A large single tick must not regen for time inside the delay.
	FSkidDamageState Big = MakeState(0.f, 100.f);
	Big.SecondsSinceLastHit = 0.f;
	Big.Tick(Spec, 5.f);
	TestEqual(TEXT("large tick regens only past delay"), Big.Shield, 20.f, Tol);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDamageTickSplit, "SkidPatrol.Skid.Damage.RegenIndependentOfTickSplit", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDamageTickSplit::RunTest(const FString& Parameters)
{
	const FSkidDamageSpec Spec = MakeSpec(100.f, 100.f, 20.f, 4.f);
	FSkidDamageState One = MakeState(100.f, 100.f);
	One.ApplyDamage(Spec, 80.f);
	FSkidDamageState Many = One;

	One.Tick(Spec, 6.f);
	for (int32 i = 0; i < 600; ++i)
	{
		Many.Tick(Spec, 0.01f);
	}
	TestEqual(TEXT("same shield either way"), Many.Shield, One.Shield, 0.05f);
	TestEqual(TEXT("expected value"), One.Shield, 60.f, Tol);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDamageArmourNoRegen, "SkidPatrol.Skid.Damage.ArmourNeverRegens", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDamageArmourNoRegen::RunTest(const FString& Parameters)
{
	const FSkidDamageSpec Spec;
	const float Steps[] = {0.016f, 1.f, 1000.f};
	for (const float Dt : Steps)
	{
		FSkidDamageState Full = MakeState(Spec.MaxShield, 35.f);
		Full.Tick(Spec, Dt);
		TestEqual(FString::Printf(TEXT("armour unchanged, full shield, dt %g"), Dt), Full.Armour, 35.f);

		FSkidDamageState Empty = MakeState(0.f, 35.f);
		Empty.SecondsSinceLastHit = 0.f;
		Empty.Tick(Spec, Dt);
		TestEqual(FString::Printf(TEXT("armour unchanged, empty shield, dt %g"), Dt), Empty.Armour, 35.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDamageDestroyedOnce, "SkidPatrol.Skid.Damage.DestroyedOnce", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDamageDestroyedOnce::RunTest(const FString& Parameters)
{
	const FSkidDamageSpec Spec;
	FSkidDamageState S = MakeState(10.f, 20.f);

	const FSkidDamageResult Nonlethal = S.ApplyDamage(Spec, 29.f);
	TestFalse(TEXT("armour 1 is not destroyed"), Nonlethal.bDestroyedThisHit);
	TestFalse(TEXT("state not destroyed"), S.bDestroyed);

	const FSkidDamageResult Lethal = S.ApplyDamage(Spec, 5.f);
	TestTrue(TEXT("lethal hit reports destroyed"), Lethal.bDestroyedThisHit);
	TestTrue(TEXT("state destroyed"), S.bDestroyed);
	TestEqual(TEXT("armour at 0"), S.Armour, 0.f);
	TestEqual(TEXT("overkill discarded"), Lethal.ArmourDamage, 1.f);

	const FSkidDamageState Before = S;
	const FSkidDamageResult Later = S.ApplyDamage(Spec, 50.f);
	TestFalse(TEXT("later hit does not report"), Later.bDestroyedThisHit);
	TestEqual(TEXT("later hit shield damage"), Later.ShieldDamage, 0.f);
	TestEqual(TEXT("later hit armour damage"), Later.ArmourDamage, 0.f);
	TestEqual(TEXT("shield unchanged"), S.Shield, Before.Shield);
	TestEqual(TEXT("armour unchanged"), S.Armour, Before.Armour);
	TestEqual(TEXT("timer unchanged"), S.SecondsSinceLastHit, Before.SecondsSinceLastHit);

	S.Tick(Spec, 100.f);
	TestEqual(TEXT("destroyed skid does not regen"), S.Shield, 0.f);

	FSkidDamageState InfSkid = MakeState(10.f, 20.f);
	const FSkidDamageResult InfHit = InfSkid.ApplyDamage(Spec, Inf);
	TestTrue(TEXT("+infinity is lethal"), InfHit.bDestroyedThisHit);
	TestEqual(TEXT("no NaN shield"), InfSkid.Shield, 0.f);
	TestEqual(TEXT("no NaN armour"), InfSkid.Armour, 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDamageInvalid, "SkidPatrol.Skid.Damage.InvalidDamage", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDamageInvalid::RunTest(const FString& Parameters)
{
	const FSkidDamageSpec Spec;
	const float Bad[] = {0.f, -0.f, -5.f, -Inf, NaN};
	for (const float Damage : Bad)
	{
		FSkidDamageState S = MakeState(30.f, 40.f);
		S.SecondsSinceLastHit = 2.5f;
		const FSkidDamageResult R = S.ApplyDamage(Spec, Damage);
		TestEqual(TEXT("shield unchanged"), S.Shield, 30.f);
		TestEqual(TEXT("armour unchanged"), S.Armour, 40.f);
		TestEqual(TEXT("timer unchanged"), S.SecondsSinceLastHit, 2.5f);
		TestFalse(TEXT("not destroyed"), S.bDestroyed);
		TestFalse(TEXT("nothing reported"), R.bDestroyedThisHit);
	}

	// Bad tick deltas are ignored too.
	const float BadDt[] = {0.f, -1.f, NaN, Inf};
	for (const float Dt : BadDt)
	{
		FSkidDamageState S = MakeState(30.f, 40.f);
		S.SecondsSinceLastHit = 10.f;
		S.Tick(Spec, Dt);
		TestEqual(TEXT("tick shield unchanged"), S.Shield, 30.f);
		TestEqual(TEXT("tick timer unchanged"), S.SecondsSinceLastHit, 10.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDamageZeroArmour, "SkidPatrol.Skid.Damage.ZeroArmourIsDestroyed", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDamageZeroArmour::RunTest(const FString& Parameters)
{
	// Zero and negative armour specs must not produce a live skid with 0 armour.
	const FSkidDamageSpec ZeroArmour = MakeSpec(100.f, 0.f, 20.f, 4.f);
	const FSkidDamageState Zero = FSkidDamageModel::MakeInitialState(ZeroArmour);
	TestEqual(TEXT("zero-armour initial armour 0"), Zero.Armour, 0.f);
	TestTrue(TEXT("zero-armour initial is destroyed"), Zero.bDestroyed);
	TestEqual(TEXT("zero-armour initial shield 0"), Zero.Shield, 0.f);

	const FSkidDamageSpec NegArmour = MakeSpec(100.f, -10.f, 20.f, 4.f);
	const FSkidDamageState Neg = FSkidDamageModel::MakeInitialState(NegArmour);
	TestEqual(TEXT("negative-armour initial armour 0"), Neg.Armour, 0.f);
	TestTrue(TEXT("negative-armour initial is destroyed"), Neg.bDestroyed);

	// A living skid carried into a zero-armour mission is destroyed, not left at 0 armour alive.
	const FSkidDamageState Live = MakeState(10.f, 55.f);
	const FSkidDamageState Carried = FSkidDamageModel::MakeNextMissionState(ZeroArmour, Live);
	TestEqual(TEXT("carried armour clamps to 0"), Carried.Armour, 0.f);
	TestTrue(TEXT("carried into zero-armour spec is destroyed"), Carried.bDestroyed);
	TestEqual(TEXT("carried shield 0"), Carried.Shield, 0.f);

	// Positive armour is still alive.
	const FSkidDamageState Normal = FSkidDamageModel::MakeInitialState(MakeSpec(100.f, 1.f, 20.f, 4.f));
	TestFalse(TEXT("1 armour initial is alive"), Normal.bDestroyed);

	// Invariant across the factories: armour 0 implies destroyed.
	const FSkidDamageSpec Specs[] = {MakeSpec(100.f, 0.f, 20.f, 4.f), MakeSpec(0.f, 0.f, 0.f, 0.f), MakeSpec(100.f, 100.f, 20.f, 4.f)};
	for (const FSkidDamageSpec& Spec : Specs)
	{
		const FSkidDamageState Initial = FSkidDamageModel::MakeInitialState(Spec);
		TestTrue(TEXT("armour 0 implies destroyed (initial)"), Initial.Armour > 0.f || Initial.bDestroyed);
		const FSkidDamageState Next = FSkidDamageModel::MakeNextMissionState(Spec, Live);
		TestTrue(TEXT("armour 0 implies destroyed (next)"), Next.Armour > 0.f || Next.bDestroyed);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDamageCarryOver, "SkidPatrol.Skid.Damage.CarryOver", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDamageCarryOver::RunTest(const FString& Parameters)
{
	const FSkidDamageSpec Spec = MakeSpec(100.f, 100.f, 20.f, 4.f);
	FSkidDamageState Prev = MakeState(12.f, 55.f);
	Prev.SecondsSinceLastHit = 1.f;
	const FSkidDamageState PrevCopy = Prev;

	const FSkidDamageState Next = FSkidDamageModel::MakeNextMissionState(Spec, Prev);
	TestEqual(TEXT("armour kept"), Next.Armour, 55.f);
	TestEqual(TEXT("shield refilled"), Next.Shield, 100.f);
	TestEqual(TEXT("timer reset to ready"), Next.SecondsSinceLastHit, FSkidDamageState::RegenReadySeconds);
	TestFalse(TEXT("not destroyed"), Next.bDestroyed);

	TestEqual(TEXT("input shield untouched"), Prev.Shield, PrevCopy.Shield);
	TestEqual(TEXT("input armour untouched"), Prev.Armour, PrevCopy.Armour);
	TestEqual(TEXT("input timer untouched"), Prev.SecondsSinceLastHit, PrevCopy.SecondsSinceLastHit);

	const FSkidDamageSpec Light = MakeSpec(60.f, 40.f, 15.f, 3.f);
	const FSkidDamageState Clamped = FSkidDamageModel::MakeNextMissionState(Light, Prev);
	TestEqual(TEXT("armour clamped to next max"), Clamped.Armour, 40.f);
	TestEqual(TEXT("shield uses next max"), Clamped.Shield, 60.f);

	const FSkidDamageSpec Heavy = MakeSpec(150.f, 200.f, 25.f, 6.f);
	const FSkidDamageState Bigger = FSkidDamageModel::MakeNextMissionState(Heavy, Prev);
	TestEqual(TEXT("bigger class repairs nothing"), Bigger.Armour, 55.f);

	FSkidDamageState Dead = MakeState(0.f, 0.f);
	Dead.bDestroyed = true;
	const FSkidDamageState DeadNext = FSkidDamageModel::MakeNextMissionState(Spec, Dead);
	TestTrue(TEXT("destroyed stays destroyed"), DeadNext.bDestroyed);
	TestEqual(TEXT("destroyed armour 0"), DeadNext.Armour, 0.f);
	TestEqual(TEXT("destroyed shield 0"), DeadNext.Shield, 0.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
