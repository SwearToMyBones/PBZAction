#pragma once
#include "Kismet/BlueprintFunctionLibrary.h"
#include "WeaponAnimationTools.generated.h"

class UCombatWeaponDefinition;
class UAnimSequence;
class UAnimBlueprint;

UCLASS()
class UWeaponAnimationTools : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category="Weapon|Editor")
    static bool BakeTransfer(UAnimSequence* Source, UAnimSequence* Target, UCombatWeaponDefinition* Weapon, bool bStow);
    UFUNCTION(BlueprintCallable, Category="Weapon|Editor")
    static bool InstallTransitionLayer(UAnimBlueprint* Blueprint);
};
