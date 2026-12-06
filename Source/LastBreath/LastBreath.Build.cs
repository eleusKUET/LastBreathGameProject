using UnrealBuildTool;

public class LastBreath : ModuleRules
{
	public LastBreath(ReadOnlyTargetRules target) : base(target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "GameplayAbilities" });
		PrivateDependencyModuleNames.AddRange(new[] { "AnimGraphRuntime", "BlendStack", "EnhancedInput", "PoseSearch" });
		if (Target.Configuration != UnrealTargetConfiguration.Shipping)
		{
			PrivateDependencyModuleNames.AddRange(new[] { "ApplicationCore", "InputCore", "SlateCore" });
		}
	}
}
