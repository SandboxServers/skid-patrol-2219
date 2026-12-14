// Skid Patrol 2219

using UnrealBuildTool;

public class SkidPatrolSkid : ModuleRules
{
	public SkidPatrolSkid(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "SkidPatrolCore" });
		PrivateDependencyModuleNames.AddRange(new string[] {  });
	}
}
