using UnrealBuildTool;

public class PBZCombatEditor : ModuleRules
{
	public PBZCombatEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"PBZCombatRuntime"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore",
			"InputCore",
			"ApplicationCore",
			"UnrealEd",
			"AssetDefinition",
			"AssetTools",
			"AdvancedPreviewScene",
			"PropertyEditor",
			"GraphEditor",
			"ToolMenus",
			"EditorWidgets",
			"WorkspaceMenuStructure",
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTagsEditor",
			"Niagara",
			"RenderCore",
			"RHI"
		});
	}
}
