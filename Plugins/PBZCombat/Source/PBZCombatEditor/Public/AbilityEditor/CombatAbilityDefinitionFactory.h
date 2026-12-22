#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "CombatAbilityDefinitionFactory.generated.h"

/** 允许在 Content Browser 右键 -> PBZ Combat 直接新建 DA_Ability_* 技能资产。 */
UCLASS()
class PBZCOMBATEDITOR_API UCombatAbilityDefinitionFactory : public UFactory
{
	GENERATED_BODY()

public:
	UCombatAbilityDefinitionFactory();

	virtual UObject* FactoryCreateNew(
		UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
};
