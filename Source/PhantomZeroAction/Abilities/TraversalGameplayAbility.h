#pragma once

#include "Abilities/GameplayAbility.h"
#include "TraversalGameplayAbility.generated.h"

class UTraversalActionComponent;

// Each spec carries its own executor as SourceObject. One activation spans all local phases.
UCLASS()
class PHANTOMZEROACTION_API UTraversalGameplayAbility : public UGameplayAbility
{
    GENERATED_BODY()
public:
    UTraversalGameplayAbility();
    void Complete();

protected:
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo Activation, const FGameplayEventData* Event) override;
    virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo Activation, bool bReplicate, bool bCancelled) override;

private:
    TWeakObjectPtr<UTraversalActionComponent> Executor;
};
