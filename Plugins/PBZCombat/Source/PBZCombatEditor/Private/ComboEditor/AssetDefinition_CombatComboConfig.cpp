#include "ComboEditor/AssetDefinition_CombatComboConfig.h"
#include "ComboEditor/CombatComboEditorToolkit.h"
#include "Combo/CombatComboConfig.h"

#define LOCTEXT_NAMESPACE "PBZCombatEditor"

FText UAssetDefinition_CombatComboConfig::GetAssetDisplayName() const
{
	return LOCTEXT("CombatComboConfigName", "Combat Combo Tree Config");
}

FLinearColor UAssetDefinition_CombatComboConfig::GetAssetColor() const
{
	return FLinearColor(0.22f, 0.72f, 0.88f);
}

TSoftClassPtr<UObject> UAssetDefinition_CombatComboConfig::GetAssetClass() const
{
	return UCombatComboConfig::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_CombatComboConfig::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = {
		FAssetCategoryPath(LOCTEXT("PBZCombatCategory", "PBZ Combat"))
	};
	return Categories;
}

EAssetCommandResult UAssetDefinition_CombatComboConfig::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	const EToolkitMode::Type Mode = OpenArgs.GetToolkitMode();
	for (UCombatComboConfig* Asset : OpenArgs.LoadObjects<UCombatComboConfig>())
	{
		if (Asset)
		{
			TSharedRef<FCombatComboEditorToolkit> Editor = MakeShared<FCombatComboEditorToolkit>();
			Editor->InitComboEditor(Mode, OpenArgs.ToolkitHost, Asset);
		}
	}
	return EAssetCommandResult::Handled;
}

#undef LOCTEXT_NAMESPACE
