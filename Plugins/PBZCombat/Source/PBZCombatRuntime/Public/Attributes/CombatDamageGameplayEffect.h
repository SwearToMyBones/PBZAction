#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "CombatDamageGameplayEffect.generated.h"

class UAbilitySystemComponent;

/**
 * 统一战斗伤害结算 GE（Instant）。
 * 通过 SetByCaller 接收 Combat.Data.HealthDamage 与 Combat.Data.PostureDamage，
 * 分别加到目标的 IncomingHealthDamage / IncomingPostureDamage Meta 属性上结算。
 */
UCLASS()
class PBZCOMBATRUNTIME_API UCombatDamageGameplayEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UCombatDamageGameplayEffect();

	/** 便捷 C++ / 蓝图结算入口：向目标 ASC 施加一次生命 + 架势伤害。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Damage")
	static bool ApplyCombatDamage(UAbilitySystemComponent* SourceASC, UAbilitySystemComponent* TargetASC,
		float HealthDamage, float PostureDamage, AActor* Instigator = nullptr);
};
