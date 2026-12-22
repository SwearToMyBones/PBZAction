#pragma once

#include "AnimGraphNode_Base.h"
#include "Presentation/AnimNode_WeaponTransition.h"
#include "AnimGraphNode_WeaponTransition.generated.h"

UCLASS()
class UAnimGraphNode_WeaponTransition : public UAnimGraphNode_Base
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category=Settings)
    FAnimNode_WeaponTransition Node;

    virtual FText GetNodeTitle(ENodeTitleType::Type) const override
        { return NSLOCTEXT("WeaponLayer", "Title", "Weapon Transition (Arms)"); }
    virtual FString GetNodeCategory() const override { return TEXT("Weapon"); }
};
