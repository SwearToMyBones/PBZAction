#include "Attributes/CombatAttributeSet.h"
#include "CombatTags.h"
#include "GameplayEffectExtension.h"

UCombatAttributeSet::UCombatAttributeSet()
{
	InitMaxHealth(100.f);
	InitHealth(100.f);
	InitMaxPosture(100.f);
	InitPosture(100.f);
	InitIncomingHealthDamage(0.f);
	InitIncomingPostureDamage(0.f);
}

void UCombatAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetHealthAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.f, GetMaxHealth());
	}
	else if (Attribute == GetPostureAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.f, GetMaxPosture());
	}
	else if (Attribute == GetMaxHealthAttribute())
	{
		NewValue = FMath::Max(NewValue, 1.f);
	}
	else if (Attribute == GetMaxPostureAttribute())
	{
		NewValue = FMath::Max(NewValue, 1.f);
	}
}

void UCombatAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	const FGameplayEffectContextHandle Context = Data.EffectSpec.GetContext();
	AActor* Instigator = Context.GetOriginalInstigator();
	UAbilitySystemComponent* TargetASC = &Data.Target;

	// 1. 结算生命伤害 Meta 属性
	if (Data.EvaluatedData.Attribute == GetIncomingHealthDamageAttribute())
	{
		const float DamageDone = GetIncomingHealthDamage();
		SetIncomingHealthDamage(0.f);

		if (DamageDone > 0.f)
		{
			const float OldHealth = GetHealth();
			const float NewHealth = FMath::Clamp(OldHealth - DamageDone, 0.f, GetMaxHealth());
			SetHealth(NewHealth);
			OnHealthChanged.Broadcast(OldHealth, NewHealth, GetMaxHealth(), Instigator);

			if (OldHealth > 0.f && NewHealth <= 0.f)
			{
				OnDeath.Broadcast(Instigator);
				if (TargetASC)
				{
					FGameplayEventData EventData;
					EventData.EventTag = PBZCombatTags::Event_Death;
					EventData.Instigator = Instigator;
					EventData.Target = TargetASC->GetAvatarActor();
					EventData.EventMagnitude = DamageDone;
					TargetASC->HandleGameplayEvent(PBZCombatTags::Event_Death, &EventData);
				}
			}
		}
	}
	// 2. 结算架势伤害 Meta 属性（架势清零触发破防 GuardBreak 事件）
	else if (Data.EvaluatedData.Attribute == GetIncomingPostureDamageAttribute())
	{
		const float PostureDmg = GetIncomingPostureDamage();
		SetIncomingPostureDamage(0.f);

		if (PostureDmg > 0.f)
		{
			const float OldPosture = GetPosture();
			const float NewPosture = FMath::Clamp(OldPosture - PostureDmg, 0.f, GetMaxPosture());
			SetPosture(NewPosture);
			OnPostureChanged.Broadcast(OldPosture, NewPosture, GetMaxPosture(), Instigator);

			if (OldPosture > 0.f && NewPosture <= 0.f)
			{
				OnPostureBroken.Broadcast(Instigator);
				if (TargetASC)
				{
					FGameplayEventData EventData;
					EventData.EventTag = PBZCombatTags::Event_GuardBreak;
					EventData.Instigator = Instigator;
					EventData.Target = TargetASC->GetAvatarActor();
					EventData.EventMagnitude = PostureDmg;
					TargetASC->HandleGameplayEvent(PBZCombatTags::Event_GuardBreak, &EventData);
				}
			}
		}
	}
}
