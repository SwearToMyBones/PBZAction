#pragma once

#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "WeaponEquipmentComponent.generated.h"

class UEnhancedInputComponent;
class UCombatWeaponDefinition;

/** 所有装备请求共用一次校验。角色保留原有蓝图字段和调用接口。 */
UCLASS()
class PHANTOMZEROACTION_API UWeaponEquipmentComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    void EquipInitialWeapon();
    void BindInput(UEnhancedInputComponent& Input);
    bool EquipByIndex(int32 Index);
    bool EquipByTag(FGameplayTag WeaponTag);
    bool CycleNext();
    bool EquipDefinition(UCombatWeaponDefinition* Definition);

private:
    void SelectSlot(int32 Index) { EquipByIndex(Index); }
    void CycleSlot() { CycleNext(); }
    bool bChangingWeapon = false;
};
