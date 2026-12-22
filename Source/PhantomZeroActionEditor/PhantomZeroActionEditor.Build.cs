using UnrealBuildTool;

public class PhantomZeroActionEditor : ModuleRules
{
    public PhantomZeroActionEditor(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "UnrealEd", "AnimGraph", "BlueprintGraph",
            "AnimationCore", "PhantomZeroAction", "PBZCombatRuntime", "KismetCompiler"
        });
    }
}
