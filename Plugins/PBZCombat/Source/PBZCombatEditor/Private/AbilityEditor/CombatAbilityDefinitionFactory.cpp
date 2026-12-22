#include "AbilityEditor/CombatAbilityDefinitionFactory.h"
#include "Data/CombatAbilityDefinition.h"
#include "Abilities/CombatGameplayAbility.h"

UCombatAbilityDefinitionFactory::UCombatAbilityDefinitionFactory()
{
	SupportedClass = UCombatAbilityDefinition::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UCombatAbilityDefinitionFactory::FactoryCreateNew(
	UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
	UObject* Context, FFeedbackContext* Warn)
{
	UCombatAbilityDefinition* Def = NewObject<UCombatAbilityDefinition>(InParent, InClass, InName, Flags);
	if (Def)
	{
		Def->AbilityClass = UCombatGameplayAbility::StaticClass();
	}
	return Def;
}
