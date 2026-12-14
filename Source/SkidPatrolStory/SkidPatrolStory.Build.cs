// Skid Patrol 2219

using UnrealBuildTool;

public class SkidPatrolStory : ModuleRules
{
	public SkidPatrolStory(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "SkidPatrolCore" });
		PrivateDependencyModuleNames.AddRange(new string[] {  });
	}
}
