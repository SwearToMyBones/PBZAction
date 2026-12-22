#pragma once

#include "Components/ActorComponent.h"
#include "GameplayAbilitySpecHandle.h"
#include "TraversalActionComponent.generated.h"

class UTraversalGameplayAbility;

UCLASS(Abstract)
class PHANTOMZEROACTION_API UTraversalActionComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UTraversalActionComponent();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    UPROPERTY(EditDefaultsOnly, Category="Traversal|GAS")
    TSubclassOf<UTraversalGameplayAbility> AbilityClass;

protected:
    bool RequestTraversal();
    void CompleteTraversal();
    virtual bool StartTraversal() { return true; }
    virtual void AbortTraversal() PURE_VIRTUAL(UTraversalActionComponent::AbortTraversal, );

private:
    friend class UTraversalGameplayAbility;
    FGameplayAbilitySpecHandle Spec;
    TWeakObjectPtr<UTraversalGameplayAbility> ActiveAbility;
    bool bRequesting = false;
};
