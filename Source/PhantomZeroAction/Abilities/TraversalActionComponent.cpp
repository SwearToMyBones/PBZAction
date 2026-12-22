#include "Abilities/TraversalActionComponent.h"
#include "Abilities/TraversalGameplayAbility.h"
#include "AbilitySystemComponent.h"

UTraversalActionComponent::UTraversalActionComponent()
{
    AbilityClass = UTraversalGameplayAbility::StaticClass();
}

void UTraversalActionComponent::BeginPlay()
{
    Super::BeginPlay();
    auto* ASC = GetOwner()->FindComponentByClass<UAbilitySystemComponent>();
    if (ASC && AbilityClass && GetOwner()->HasAuthority())
        Spec = ASC->GiveAbility(FGameplayAbilitySpec(AbilityClass, 1, INDEX_NONE, this));
}

bool UTraversalActionComponent::RequestTraversal()
{
    auto* ASC = GetOwner()->FindComponentByClass<UAbilitySystemComponent>();
    if (!ASC || !Spec.IsValid() || ActiveAbility.IsValid() || bRequesting)
        return false;
    TGuardValue<bool> Guard(bRequesting, true);
    return ASC->TryActivateAbility(Spec, false) && ActiveAbility.IsValid();
}

void UTraversalActionComponent::CompleteTraversal()
{
    if (auto* Ability = ActiveAbility.Get())
        Ability->Complete();
}

void UTraversalActionComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    CompleteTraversal();
    if (auto* ASC = GetOwner()->FindComponentByClass<UAbilitySystemComponent>(); ASC && Spec.IsValid())
        ASC->ClearAbility(Spec);
    Spec = {};
    Super::EndPlay(Reason);
}
