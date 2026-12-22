#pragma once

#include "Modules/ModuleManager.h"

DECLARE_LOG_CATEGORY_EXTERN(LogPBZCombatEditor, Log, All);

class FCombatComboGraphNodeFactory;
class FCombatComboPinConnectionFactory;

class FPBZCombatEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void RegisterMenus();

	TSharedPtr<FCombatComboGraphNodeFactory> ComboNodeFactory;
	TSharedPtr<FCombatComboPinConnectionFactory> ComboConnectionFactory;
};
