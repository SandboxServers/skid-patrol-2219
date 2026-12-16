// Skid Patrol 2219

using UnrealBuildTool;

public class SkidPatrol : ModuleRules
{
	public SkidPatrol(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// Skid and Weapons types appear in this module's public headers (the combat component, the drone).
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "SkidPatrolCore", "SkidPatrolSkid", "SkidPatrolWeapons", "SkidPatrolMissions" });
		// Missions types (courier route, lane rule) appear in public headers: the shot-target interface and the run.
		PrivateDependencyModuleNames.AddRange(new string[] { "SkidPatrolAI", "SkidPatrolStory", "ImageWrapper", "RenderCore" });
	}
}
