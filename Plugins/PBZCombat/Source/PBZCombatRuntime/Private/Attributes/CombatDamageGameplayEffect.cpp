#include "Attributes/CombatDamageGameplayEffect.h"
#include "Attributes/CombatAttributeSet.h"
#include "CombatTags.h"
#include "AbilitySystemComponent.h"

UCombatDamageGameplayEffect::UCombatDamageGameplayEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;

	// Modifier 1: SetByCaller(Combat.Data.HealthDamage) -> IncomingHealthDamage
	{
		FGameplayModifierInfo HealthMod;
		HealthMod.Attribute = UCombatAttributeSet::GetIncomingHealthDamageAttribute();
		HealthMod.ModifierOp = EGameplayModOp::Additive;
		FSetByCallerFloat HealthCaller;
		HealthCaller.DataTag = PBZCombatTags::Data_HealthDamage;
		HealthMod.ModifierMagnitude = FGameplayEffectModifierMagnitude(HealthCaller);
		Modifiers.Add(HealthMod);
	}

	// Modifier 2: SetByCaller(Combat.Data.PostureDamage) -> IncomingPostureDamage
	{
		FGameplayModifierInfo PostureMod;
		PostureMod.Attribute = UCombatAttributeSet::GetIncomingPostureDamageAttribute();
		PostureMod.ModifierOp = EGameplayModOp::Additive;
		FSetByCallerFloat PostureCaller;
		PostureCaller.DataTag = PBZCombatTags::Data_PostureDamage;
		PostureMod.ModifierMagnitude = FGameplayEffectModifierMagnitude(PostureCaller);
		Modifiers.Add(PostureMod);
	}
}

bool UCombatDamageGameplayEffect::ApplyCombatDamage(UAbilitySystemComponent* SourceASC,
	UAbilitySystemComponent* TargetASC, float HealthDamage, float PostureDamage, AActor* Instigator)
{
	if (!TargetASC)
	{
		return false;
	}

	UAbilitySystemComponent* EffectiveSource = SourceASC ? SourceASC : TargetASC;
	FGameplayEffectContextHandle Context = EffectiveSource->MakeEffectContext();
	if (Instigator)
	{
		Context.AddInstigator(Instigator, Instigator);
	}

	FGameplayEffectSpecHandle SpecHandle = EffectiveSource->MakeOutgoingSpec(StaticClass(), 1.f, Context);
	if (!SpecHandle.IsValid() || !SpecHandle.Data.IsValid())
	{
		return false;
	}

	SpecHandle.Data->SetSetByCallerMagnitude(PBZCombatTags::Data_HealthDamage, FMath::Max(0.f, HealthDamage));
	SpecHandle.Data->SetSetByCallerMagnitude(PBZCombatTags::Data_PostureDamage, FMath::Max(0.f, PostureDamage));

	EffectiveSource->ApplyGameplayEffectSpecToTarget(*SpecHandle.Data.Get(), TargetASC);
	return true;
}
