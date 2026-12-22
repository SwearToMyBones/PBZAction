#include "Abilities/TraversalGameplayAbility.h"
#include "Abilities/TraversalActionComponent.h"
#include "Abilities/TraversalTags.h"
#include "CombatTags.h"

UTraversalGameplayAbility::UTraversalGameplayAbility()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
    ActivationOwnedTags.AddTag(TraversalTags::Active);
    ActivationOwnedTags.AddTag(PBZCombatTags::BlockActivation);
    ActivationOwnedTags.AddTag(TraversalTags::BlockWeaponSwitch);
    ActivationBlockedTags.AddTag(PBZCombatTags::State_Active);
    ActivationBlockedTags.AddTag(TraversalTags::Active);
    ActivationBlockedTags.AddTag(TraversalTags::BlockTraversal);
    ActivationOwnedTags.AddTag(TraversalTags::BlockMove);
    ActivationOwnedTags.AddTag(TraversalTags::BlockJump);
    ActivationOwnedTags.AddTag(TraversalTags::BlockDash);
}

void UTraversalGameplayAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* Info, FGameplayAbilityActivationInfo Activation, const FGameplayEventData* Event)
{
    auto* Action = Cast<UTraversalActionComponent>(GetSourceObject(Handle, Info));
    // Ground probes prepare context synchronously. Reject direct grants without a valid request.
    if (!Action || !Action->bRequesting || !CommitAbility(Handle, Info, Activation))
    {
        EndAbility(Handle, Info, Activation, false, true);
        return;
    }
    Executor = Action;
    Action->ActiveAbility = this;
    if (!Action->StartTraversal() && IsActive())
        Complete();
}

void UTraversalGameplayAbility::Complete()
{
    if (IsActive())
        EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
}

void UTraversalGameplayAbility::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo Activation, bool bReplicate, bool bCancelled)
{
    if (auto* Action = Executor.Get())
    {
        Executor.Reset();
        Action->ActiveAbility.Reset();
        if (bCancelled)
            Action->AbortTraversal();
    }
    Super::EndAbility(Handle, Info, Activation, bReplicate, bCancelled);
}
