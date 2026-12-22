#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "CombatComboConfigFactory.generated.h"

/** Content Browser 右键 -> PBZ Combat 直接新建 DA_Combo_* 连招总配置。 */
UCLASS()
class PBZCOMBATEDITOR_API UCombatComboConfigFactory : public UFactory
{
	GENERATED_BODY()

public:
	UCombatComboConfigFactory();

	virtual UObject* FactoryCreateNew(
		UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
};
