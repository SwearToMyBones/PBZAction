#include "AbilityEditor/AssetDefinition_CombatAbilityDefinition.h"
#include "AbilityEditor/CombatAbilityEditorToolkit.h"
#include "Data/CombatAbilityDefinition.h"

#define LOCTEXT_NAMESPACE "PBZCombatEditor"

FText UAssetDefinition_CombatAbilityDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("CombatAbilityDefName", "Combat Ability Definition");
}

FLinearColor UAssetDefinition_CombatAbilityDefinition::GetAssetColor() const
{
	return FLinearColor(0.90f, 0.36f, 0.24f);
}

TSoftClassPtr<UObject> UAssetDefinition_CombatAbilityDefinition::GetAssetClass() const
{
	return UCombatAbilityDefinition::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_CombatAbilityDefinition::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = {
		FAssetCategoryPath(LOCTEXT("PBZCombatCategory", "PBZ Combat"))
	};
	return Categories;
}

EAssetCommandResult UAssetDefinition_CombatAbilityDefinition::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	const EToolkitMode::Type Mode = OpenArgs.GetToolkitMode();
	for (UCombatAbilityDefinition* Asset : OpenArgs.LoadObjects<UCombatAbilityDefinition>())
	{
		if (Asset)
		{
			TSharedRef<FCombatAbilityEditorToolkit> Editor = MakeShared<FCombatAbilityEditorToolkit>();
			Editor->InitAbilityEditor(Mode, OpenArgs.ToolkitHost, Asset);
		}
	}
	return EAssetCommandResult::Handled;
}

#undef LOCTEXT_NAMESPACE
