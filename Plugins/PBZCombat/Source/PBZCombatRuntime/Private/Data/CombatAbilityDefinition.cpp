#include "Data/CombatAbilityDefinition.h"
#include "Animation/AnimMontage.h"

void UCombatTimelineTask::ValidateTask(TArray<FString>& OutErrors) const
{
	if (StartTime < 0.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("Task [%s]: StartTime (%.3f) cannot be negative."), *TaskName.ToString(), StartTime));
	}
	if (EndTime < StartTime)
	{
		OutErrors.Add(FString::Printf(TEXT("Task [%s]: EndTime (%.3f) is earlier than StartTime (%.3f)."),
			*TaskName.ToString(), EndTime, StartTime));
	}
}

float UCombatAbilityDefinition::GetEffectiveDuration() const
{
	if (DurationOverride > 0.0f)
	{
		return DurationOverride;
	}

	if (Montage)
	{
		const float SafeRate = FMath::Max(0.05f, PlayRate);
		if (StartSection != NAME_None)
		{
			const int32 StartIdx = Montage->GetSectionIndex(StartSection);
			if (StartIdx != INDEX_NONE)
			{
				float StartPos = 0.0f;
				float EndPos = Montage->GetPlayLength();
				Montage->GetSectionStartAndEndTime(StartIdx, StartPos, EndPos);
				if (EndSection != NAME_None)
				{
					const int32 EndIdx = Montage->GetSectionIndex(EndSection);
					if (EndIdx != INDEX_NONE)
					{
						float DummyStart = 0.0f;
						Montage->GetSectionStartAndEndTime(EndIdx, DummyStart, EndPos);
					}
				}
				return FMath::Max(0.05f, (EndPos - StartPos) / SafeRate);
			}
		}
		return FMath::Max(0.05f, Montage->GetPlayLength() / SafeRate);
	}

	float MaxTrackEnd = 0.0f;
	for (const FCombatTimelineWindow& Win : Windows)
	{
		MaxTrackEnd = FMath::Max(MaxTrackEnd, Win.EndTime);
	}
	for (const FCombatTimelineEventPoint& Ev : Events)
	{
		MaxTrackEnd = FMath::Max(MaxTrackEnd, Ev.TriggerTime);
	}
	for (const TObjectPtr<UCombatTimelineTask>& Task : Tasks)
	{
		if (Task)
		{
			MaxTrackEnd = FMath::Max(MaxTrackEnd, Task->EndTime);
		}
	}
	return FMath::Max(0.1f, MaxTrackEnd);
}

bool UCombatAbilityDefinition::ValidateDefinition(TArray<FString>& OutErrors) const
{
	const int32 InitialErrorCount = OutErrors.Num();

	if (!AbilityTag.IsValid())
	{
		OutErrors.Add(FString::Printf(TEXT("[%s] AbilityTag is missing."), *GetName()));
	}

	if (!Montage && DurationOverride <= 0.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("[%s] Montage is null and DurationOverride <= 0."), *GetName()));
	}

	if (Montage)
	{
		if (StartSection != NAME_None && Montage->GetSectionIndex(StartSection) == INDEX_NONE)
		{
			OutErrors.Add(FString::Printf(TEXT("[%s] StartSection '%s' not found in Montage '%s'."),
				*GetName(), *StartSection.ToString(), *Montage->GetName()));
		}
		if (EndSection != NAME_None && Montage->GetSectionIndex(EndSection) == INDEX_NONE)
		{
			OutErrors.Add(FString::Printf(TEXT("[%s] EndSection '%s' not found in Montage '%s'."),
				*GetName(), *EndSection.ToString(), *Montage->GetName()));
		}
		if (bEnableCharge)
		{
			if (ChargeLoopSection != NAME_None && Montage->GetSectionIndex(ChargeLoopSection) == INDEX_NONE)
			{
				OutErrors.Add(FString::Printf(TEXT("[%s] ChargeLoopSection '%s' not found in Montage '%s'."),
					*GetName(), *ChargeLoopSection.ToString(), *Montage->GetName()));
			}
			if (ReleaseAttackSection != NAME_None && Montage->GetSectionIndex(ReleaseAttackSection) == INDEX_NONE)
			{
				OutErrors.Add(FString::Printf(TEXT("[%s] ReleaseAttackSection '%s' not found in Montage '%s'."),
					*GetName(), *ReleaseAttackSection.ToString(), *Montage->GetName()));
			}
		}
	}

	if (bEnableCharge && !ChargeSourceInputTag.IsValid())
	{
		OutErrors.Add(FString::Printf(TEXT("[%s] Charge enabled but ChargeSourceInputTag is invalid."), *GetName()));
	}

	for (int32 i = 0; i < Windows.Num(); ++i)
	{
		const FCombatTimelineWindow& Win = Windows[i];
		if (!Win.WindowTag.IsValid())
		{
			OutErrors.Add(FString::Printf(TEXT("[%s] Window[%d] '%s' has invalid WindowTag."),
				*GetName(), i, *Win.WindowName.ToString()));
		}
		if (Win.EndTime < Win.StartTime)
		{
			OutErrors.Add(FString::Printf(TEXT("[%s] Window[%d] '%s' EndTime (%.3f) < StartTime (%.3f)."),
				*GetName(), i, *Win.WindowName.ToString(), Win.EndTime, Win.StartTime));
		}
	}

	for (int32 i = 0; i < Events.Num(); ++i)
	{
		const FCombatTimelineEventPoint& Ev = Events[i];
		if (!Ev.EventTag.IsValid())
		{
			OutErrors.Add(FString::Printf(TEXT("[%s] Event[%d] '%s' has invalid EventTag."),
				*GetName(), i, *Ev.EventName.ToString()));
		}
	}

	for (int32 i = 0; i < Tasks.Num(); ++i)
	{
		if (!Tasks[i])
		{
			OutErrors.Add(FString::Printf(TEXT("[%s] Tasks[%d] is null."), *GetName(), i));
			continue;
		}
		Tasks[i]->ValidateTask(OutErrors);
	}

	return OutErrors.Num() == InitialErrorCount;
}
