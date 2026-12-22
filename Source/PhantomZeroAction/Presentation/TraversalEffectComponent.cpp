#include "Presentation/TraversalEffectComponent.h"

UTraversalEffectComponent::UTraversalEffectComponent()
{
    SetAutoActivate(false);
}

void UTraversalEffectComponent::SetEmitting(bool bEnabled)
{
    if (bEmitting == bEnabled)
        return;
    bEmitting = bEnabled;
    if (bEnabled)
        Activate(true);
    else
        Deactivate();
}
