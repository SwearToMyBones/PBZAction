#pragma once

#include "NiagaraComponent.h"
#include "TraversalEffectComponent.generated.h"

// Persistent components authored on the character Blueprint. Sockets follow the evaluated pose.
UCLASS()
class PHANTOMZEROACTION_API UTraversalEffectComponent : public UNiagaraComponent
{
    GENERATED_BODY()
public:
    UTraversalEffectComponent();
    void SetEmitting(bool bEnabled);
private:
    bool bEmitting = false;
};

UCLASS()
class PHANTOMZEROACTION_API USandTrailComponent : public UTraversalEffectComponent
{
    GENERATED_BODY()
};

UCLASS()
class PHANTOMZEROACTION_API USurfaceContactComponent : public UTraversalEffectComponent
{
    GENERATED_BODY()
};
