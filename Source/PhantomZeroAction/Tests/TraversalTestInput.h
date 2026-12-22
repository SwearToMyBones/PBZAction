#pragma once

#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "TimerManager.h"

namespace TraversalTests
{
// Enhanced Input evaluates accumulated key values during the next player input tick.
// Keep a real key down across that tick, including at the 30 Hz test rate.
inline void Tap(APlayerController* PC, FKey Key)
{
    PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1));
    FTimerHandle Handle;
    PC->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(PC, [PC, Key]()
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0));
    }), 0.075f, false);
}
}
