#include "Abilities/CombatGameplayAbility.h"
#include "Abilities/AbilityTask_CombatTimeline.h"
#include "Combo/CombatComboComponent.h"
#include "Data/CombatAbilityDefinition.h"
#include "CombatTags.h"
#include "AbilitySystemComponent.h"

UCombatGameplayAbility::UCombatGameplayAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	ActivationOwnedTags.AddTag(PBZCombatTags::State_Active);
	ActivationBlockedTags.AddTag(PBZCombatTags::BlockActivation);
}

const UCombatAbilityDefinition* UCombatGameplayAbility::GetAbilityDefinition() const
{
	if (CurrentActorInfo && CurrentSpecHandle.IsValid())
	{
		return Cast<UCombatAbilityDefinition>(GetSourceObject(CurrentSpecHandle, CurrentActorInfo));
	}
	return nullptr;
}

float UCombatGameplayAbility::GetCurrentTimelineTime() const
{
	return TimelineTask.IsValid() ? TimelineTask->GetCurrentTime() : 0.0f;
}

bool UCombatGameplayAbility::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	const UCombatAbilityDefinition* Def = Cast<UCombatAbilityDefinition>(GetSourceObject(Handle, ActorInfo));
	if (Def && ActorInfo && ActorInfo->AbilitySystemComponent.IsValid())
	{
		FGameplayTagContainer OwnedTags;
		ActorInfo->AbilitySystemComponent->GetOwnedGameplayTags(OwnedTags);

		if (!Def->RequiredOwnerTags.IsEmpty() && !OwnedTags.HasAll(Def->RequiredOwnerTags))
		{
			return false;
		}
		if (!Def->BlockedOwnerTags.IsEmpty() && OwnedTags.HasAny(Def->BlockedOwnerTags))
		{
			return false;
		}
	}

	return true;
}

void UCombatGameplayAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	ConfirmedHitCount = 0;
	const UCombatAbilityDefinition* Def = Cast<UCombatAbilityDefinition>(GetSourceObject(Handle, ActorInfo));
	AppliedDefinitionOwnedTags.Reset();

	if (Def && ActorInfo && ActorInfo->AbilitySystemComponent.IsValid() && !Def->ActivationOwnedTags.IsEmpty())
	{
		ActorInfo->AbilitySystemComponent->AddLooseGameplayTags(Def->ActivationOwnedTags);
		AppliedDefinitionOwnedTags = Def->ActivationOwnedTags;
	}

	if (ActorInfo && ActorInfo->AvatarActor.IsValid())
	{
		if (UCombatComboComponent* ComboComp = ActorInfo->AvatarActor->FindComponentByClass<UCombatComboComponent>())
		{
			CachedComboComponent = ComboComp;
			ComboComp->NotifyAbilityActivated(this, Def);
		}
	}

	// 仅在拥有可执行的时间轴定义且处于有效 World 中时启动多轨时间轴任务
	if (Def)
	{
		UAbilityTask_CombatTimeline* NewTimeline = UAbilityTask_CombatTimeline::CreateCombatTimelineTask(this, Def);
		if (NewTimeline)
		{
			TimelineTask = NewTimeline;
			NewTimeline->OnCompleted.AddDynamic(this, &UCombatGameplayAbility::HandleTimelineCompleted);
			NewTimeline->OnInterrupted.AddDynamic(this, &UCombatGameplayAbility::HandleTimelineInterrupted);
			NewTimeline->ReadyForActivation();
		}
	}
}

void UCombatGameplayAbility::HandleTimelineCompleted()
{
	FinishCombatAbility(/*bWasCancelled=*/false);
}

void UCombatGameplayAbility::HandleTimelineInterrupted()
{
	FinishCombatAbility(/*bWasCancelled=*/true);
}

void UCombatGameplayAbility::FinishCombatAbility(bool bWasCancelled)
{
	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, bWasCancelled);
	}
}

void UCombatGameplayAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility, bool bWasCancelled)
{
	TimelineTask.Reset();

	if (!AppliedDefinitionOwnedTags.IsEmpty() && ActorInfo && ActorInfo->AbilitySystemComponent.IsValid())
	{
		ActorInfo->AbilitySystemComponent->RemoveLooseGameplayTags(AppliedDefinitionOwnedTags);
	}
	AppliedDefinitionOwnedTags.Reset();

	if (UCombatComboComponent* ComboComp = CachedComboComponent.Get())
	{
		CachedComboComponent.Reset();
		ComboComp->NotifyAbilityEnded(this, bWasCancelled);
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
