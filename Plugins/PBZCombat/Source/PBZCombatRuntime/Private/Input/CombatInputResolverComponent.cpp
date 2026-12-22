#include "Input/CombatInputResolverComponent.h"
#include "Input/CombatInputConfig.h"
#include "Combo/CombatComboComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

UCombatInputResolverComponent::UCombatInputResolverComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void UCombatInputResolverComponent::ApplyDefaultMappingContext(APlayerController* PlayerController) const
{
	if (!PlayerController || !InputConfig || !InputConfig->DefaultMappingContext)
	{
		return;
	}

	if (ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			Subsystem->AddMappingContext(InputConfig->DefaultMappingContext, InputConfig->MappingPriority);
		}
	}
}

void UCombatInputResolverComponent::BindEnhancedInput(UEnhancedInputComponent* EnhancedInputComp)
{
	UnbindEnhancedInput();

	if (!EnhancedInputComp || !InputConfig)
	{
		return;
	}

	BoundInputComp = EnhancedInputComp;

	for (const FCombatInputBinding& Binding : InputConfig->InputBindings)
	{
		if (!Binding.InputAction || !Binding.InputTag.IsValid())
		{
			continue;
		}

		auto BindOne = [&](ETriggerEvent UEEvent, ECombatInputTriggerEvent CombatEvent)
		{
			const FEnhancedInputActionEventBinding& Handle = EnhancedInputComp->BindAction(
				Binding.InputAction.Get(),
				UEEvent,
				this,
				&UCombatInputResolverComponent::HandleEnhancedInputEvent,
				Binding.InputTag,
				CombatEvent);
			BoundActionHandles.Add(Handle.GetHandle());
		};

		BindOne(ETriggerEvent::Started, ECombatInputTriggerEvent::Started);
		BindOne(ETriggerEvent::Triggered, ECombatInputTriggerEvent::Triggered);
		BindOne(ETriggerEvent::Ongoing, ECombatInputTriggerEvent::Ongoing);
		BindOne(ETriggerEvent::Completed, ECombatInputTriggerEvent::Completed);
		BindOne(ETriggerEvent::Canceled, ECombatInputTriggerEvent::Canceled);
	}
}

void UCombatInputResolverComponent::UnbindEnhancedInput()
{
	if (UEnhancedInputComponent* EnhancedInputComp = BoundInputComp.Get())
	{
		for (uint32 Handle : BoundActionHandles)
		{
			EnhancedInputComp->RemoveBindingByHandle(Handle);
		}
	}
	BoundActionHandles.Reset();
	BoundInputComp.Reset();
}

void UCombatInputResolverComponent::HandleEnhancedInputEvent(FGameplayTag SourceTag, ECombatInputTriggerEvent TriggerEvent)
{
	NotifySourceInput(SourceTag, TriggerEvent);
}

double UCombatInputResolverComponent::GetCurrentTimeSeconds() const
{
	if (const UWorld* World = GetWorld())
	{
		return World->GetTimeSeconds();
	}
	return ManualClockSeconds;
}

void UCombatInputResolverComponent::AdvanceManualClock(double DeltaSeconds)
{
	ManualClockSeconds += FMath::Max(0.0, DeltaSeconds);
}

bool UCombatInputResolverComponent::IsSourceInputHeld(FGameplayTag SourceTag) const
{
	return SourceTag.IsValid() && HeldSourceTags.HasTagExact(SourceTag);
}

void UCombatInputResolverComponent::NotifySourceInput(FGameplayTag SourceTag, ECombatInputTriggerEvent TriggerEvent)
{
	if (!SourceTag.IsValid())
	{
		return;
	}

	const double Now = GetCurrentTimeSeconds();

	// 1. 维护原始按键按住状态与时间戳
	if (TriggerEvent == ECombatInputTriggerEvent::Started)
	{
		const bool bWasHeld = HeldSourceTags.HasTagExact(SourceTag);
		HeldSourceTags.AddTag(SourceTag);
		SourcePressTimestamps.Add(SourceTag, Now);
		if (!bWasHeld)
		{
			OnCombatSourceInputChanged.Broadcast(SourceTag, true);
		}
	}
	else if (TriggerEvent == ECombatInputTriggerEvent::Completed || TriggerEvent == ECombatInputTriggerEvent::Canceled)
	{
		const bool bWasHeld = HeldSourceTags.HasTagExact(SourceTag);
		HeldSourceTags.RemoveTag(SourceTag);

		// 释放该按键后，重置与该按键关联的防连发标记与组合键消费标记
		if (InputConfig)
		{
			for (int32 i = 0; i < InputConfig->InputIntentConfigs.Num(); ++i)
			{
				if (InputConfig->InputIntentConfigs[i].SourceInputTag == SourceTag)
				{
					ConsumedNonRepeatingRuleIndices.Remove(i);
				}
			}
			for (int32 i = 0; i < InputConfig->InputCombinationConfigs.Num(); ++i)
			{
				if (InputConfig->InputCombinationConfigs[i].RequiredSourceTags.Contains(SourceTag))
				{
					ConsumedChordIndices.Remove(i);
				}
			}
		}

		if (bWasHeld)
		{
			OnCombatSourceInputChanged.Broadcast(SourceTag, false);
		}
	}

	if (!InputConfig)
	{
		return;
	}

	// 2. 匹配单键意图规则
	for (int32 i = 0; i < InputConfig->InputIntentConfigs.Num(); ++i)
	{
		const FCombatInputIntentConfig& Rule = InputConfig->InputIntentConfigs[i];
		if (Rule.SourceInputTag != SourceTag || Rule.TriggerEvent != TriggerEvent || !Rule.InputIntentTag.IsValid())
		{
			continue;
		}

		if (!Rule.bAllowRepeatedWhileHeld && ConsumedNonRepeatingRuleIndices.Contains(i))
		{
			continue;
		}

		if (!Rule.bAllowRepeatedWhileHeld)
		{
			ConsumedNonRepeatingRuleIndices.Add(i);
		}

		PendingCandidates.Add({ Rule.InputIntentTag, Rule.Priority, ++CandidateSequence });
	}

	// 3. 匹配组合键规则（在 Started 时检查所有组成键是否均于 MaxChordWindowSeconds 内按下）
	if (TriggerEvent == ECombatInputTriggerEvent::Started)
	{
		for (int32 i = 0; i < InputConfig->InputCombinationConfigs.Num(); ++i)
		{
			if (ConsumedChordIndices.Contains(i))
			{
				continue;
			}

			const FCombatInputCombinationConfig& Chord = InputConfig->InputCombinationConfigs[i];
			if (Chord.RequiredSourceTags.Num() < 2 || !Chord.OutputIntentTag.IsValid() ||
				!Chord.RequiredSourceTags.Contains(SourceTag))
			{
				continue;
			}

			bool bAllPressedInWindow = true;
			for (const FGameplayTag& ReqTag : Chord.RequiredSourceTags)
			{
				const double* PressTime = SourcePressTimestamps.Find(ReqTag);
				if (!PressTime || !HeldSourceTags.HasTagExact(ReqTag) ||
					(Now - *PressTime) > static_cast<double>(Chord.MaxChordWindowSeconds))
				{
					bAllPressedInWindow = false;
					break;
				}
			}

			if (bAllPressedInWindow)
			{
				ConsumedChordIndices.Add(i);
				PendingCandidates.Add({ Chord.OutputIntentTag, Chord.Priority, ++CandidateSequence });
			}
		}
	}
}

FGameplayTag UCombatInputResolverComponent::FlushPendingIntents()
{
	if (PendingCandidates.IsEmpty())
	{
		return FGameplayTag();
	}

	// 逐帧仲裁：选出 Priority 最高的唯一意图（同优先级按输入顺序较晚者优先）
	const FPendingIntentCandidate* Best = &PendingCandidates[0];
	for (int32 i = 1; i < PendingCandidates.Num(); ++i)
	{
		const FPendingIntentCandidate& Cand = PendingCandidates[i];
		if (Cand.Priority > Best->Priority || (Cand.Priority == Best->Priority && Cand.Order > Best->Order))
		{
			Best = &Cand;
		}
	}

	const FGameplayTag WinnerIntent = Best->IntentTag;
	PendingCandidates.Reset();
	LastResolvedIntent = WinnerIntent;

	OnCombatIntentResolved.Broadcast(WinnerIntent);

	if (bAutoForwardToComboComponent)
	{
		if (AActor* Owner = GetOwner())
		{
			if (UCombatComboComponent* ComboComp = Owner->FindComponentByClass<UCombatComboComponent>())
			{
				ComboComp->TryHandleIntent(WinnerIntent);
			}
		}
	}

	return WinnerIntent;
}

void UCombatInputResolverComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	FlushPendingIntents();
}

void UCombatInputResolverComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindEnhancedInput();
	Super::EndPlay(EndPlayReason);
}
