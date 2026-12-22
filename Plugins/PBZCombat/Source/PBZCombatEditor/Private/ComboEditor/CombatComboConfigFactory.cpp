#include "ComboEditor/CombatComboConfigFactory.h"
#include "Combo/CombatComboConfig.h"

UCombatComboConfigFactory::UCombatComboConfigFactory()
{
	SupportedClass = UCombatComboConfig::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UCombatComboConfigFactory::FactoryCreateNew(
	UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
	UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UCombatComboConfig>(InParent, InClass, InName, Flags);
}
