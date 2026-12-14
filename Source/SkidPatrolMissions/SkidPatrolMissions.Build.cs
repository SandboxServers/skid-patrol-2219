// Skid Patrol 2219

using UnrealBuildTool;

public class SkidPatrolMissions : ModuleRules
{
	public SkidPatrolMissions(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "SkidPatrolCore" });
		PrivateDependencyModuleNames.AddRange(new string[] {  });
	}
}
