#include "Equipment/WeaponEquipmentComponent.h"

#include "Abilities/TraversalTags.h"
#include "AbilitySystemComponent.h"
#include "Combo/CombatComboComponent.h"
#include "Combo/CombatComboConfig.h"
#include "Combo/CombatWeaponDefinition.h"
#include "Core/PBZPlayerCharacter.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "Presentation/WeaponPresentationComponent.h"

void UWeaponEquipmentComponent::EquipInitialWeapon()
{
    const auto* Player = GetOwner<APBZPlayerCharacter>();
    if (Player && !Player->WeaponLoadout.IsEmpty())
        EquipByIndex(Player->WeaponLoadout.IsValidIndex(Player->CurrentWeaponIndex) ? Player->CurrentWeaponIndex : 0);
}

void UWeaponEquipmentComponent::BindInput(UEnhancedInputComponent& Input)
{
    const auto* Player = GetOwner<APBZPlayerCharacter>();
    if (!Player)
        return;
    for (int32 Index = 0; Index < Player->WeaponSlotActions.Num(); ++Index)
        if (const UInputAction* Action = Player->WeaponSlotActions[Index])
            Input.BindAction(Action, ETriggerEvent::Started, this, &UWeaponEquipmentComponent::SelectSlot, Index);

    if (Player->CycleWeaponAction)
        Input.BindAction(Player->CycleWeaponAction, ETriggerEvent::Started, this, &UWeaponEquipmentComponent::CycleSlot);
}

bool UWeaponEquipmentComponent::EquipByIndex(int32 Index)
{
    const auto* Player = GetOwner<APBZPlayerCharacter>();
    return Player && Player->WeaponLoadout.IsValidIndex(Index) && EquipDefinition(Player->WeaponLoadout[Index]);
}

bool UWeaponEquipmentComponent::EquipByTag(FGameplayTag WeaponTag)
{
    const auto* Player = GetOwner<APBZPlayerCharacter>();
    if (!Player || !WeaponTag.IsValid())
        return false;
    for (UCombatWeaponDefinition* Weapon : Player->WeaponLoadout)
        if (Weapon && Weapon->WeaponTag == WeaponTag)
            return EquipDefinition(Weapon);
    return false;
}

bool UWeaponEquipmentComponent::CycleNext()
{
    const auto* Player = GetOwner<APBZPlayerCharacter>();
    if (!Player)
        return false;
    const int32 Count = Player->WeaponLoadout.Num();
    for (int32 Offset = 1; Offset <= Count; ++Offset)
    {
        const int32 Index = (Player->CurrentWeaponIndex + Offset) % Count;
        if (Player->WeaponLoadout[Index] && Player->WeaponLoadout[Index] != Player->ActiveWeaponDef)
            return EquipByIndex(Index);
    }
    return false;
}

bool UWeaponEquipmentComponent::EquipDefinition(UCombatWeaponDefinition* Definition)
{
    auto* Player = GetOwner<APBZPlayerCharacter>();
    if (bChangingWeapon || !Player || !IsValid(Definition) || !Definition->RightHandMesh ||
        !Definition->ComboConfig || !Definition->ComboConfig->NodesTable || !Definition->ComboConfig->AbilityRegistry ||
        !Player->CombatCombo || !Player->WeaponPresentation || !Player->WeaponMesh ||
        !Player->LeftWeaponMesh || !Player->GetMesh())
        return false;

    const auto* ASC = Player->GetAbilitySystemComponent();
    if (!ASC || ASC->HasMatchingGameplayTag(TraversalTags::BlockWeaponSwitch) ||
        ASC->HasMatchingGameplayTag(TraversalTags::Active))
        return false;

    // 切换配置会同步广播事件。拒绝回调重入，失败时保留原槽位和外观。
    TGuardValue<bool> ChangingWeapon(bChangingWeapon, true);
    if (!Player->CombatCombo->SwitchComboConfig(Definition->ComboConfig))
        return false;

    Player->CurrentWeaponIndex = Player->WeaponLoadout.IndexOfByKey(Definition);
    Player->ActiveWeaponDef = Definition;
    Player->WeaponPresentation->ApplyWeapon(*Definition, *Player->GetMesh(), *Player->WeaponMesh, *Player->LeftWeaponMesh);
    return true;
}
