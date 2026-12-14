// Skid Patrol 2219

using UnrealBuildTool;

public class SkidPatrol : ModuleRules
{
	public SkidPatrol(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "SkidPatrolCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "SkidPatrolSkid", "SkidPatrolWeapons", "SkidPatrolAI", "SkidPatrolMissions", "SkidPatrolStory" });
	}
}
