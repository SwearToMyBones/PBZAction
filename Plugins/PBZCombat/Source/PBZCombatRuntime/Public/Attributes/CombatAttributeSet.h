#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "CombatAttributeSet.generated.h"

#define PBZ_ATTRIBUTE_ACCESSORS(ClassName, PropertyName) \
	GAMEPLAYATTRIBUTE_PROPERTY_GETTER(ClassName, PropertyName) \
	GAMEPLAYATTRIBUTE_VALUE_GETTER(PropertyName) \
	GAMEPLAYATTRIBUTE_VALUE_SETTER(PropertyName) \
	GAMEPLAYATTRIBUTE_VALUE_INITTER(PropertyName)

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnCombatAttributeValueChanged, float, OldValue, float, NewValue, float, MaxValue, AActor*, Instigator);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCombatVitalDepleted, AActor*, Instigator);

/**
 * 动作战斗核心属性集：生命（Health）+ 架势（Posture），配 Meta 伤害通道。
 * 当架势降为 0 时自动向宿主 ASC 发送 Combat.Event.GuardBreak 事件；
 * 当生命降为 0 时自动向宿主 ASC 发送 Combat.Event.Death 事件。
 */
UCLASS()
class PBZCOMBATRUNTIME_API UCombatAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UCombatAttributeSet();

	// 当前生命值
	UPROPERTY(BlueprintReadOnly, Category = "Combat|Attributes")
	FGameplayAttributeData Health;
	PBZ_ATTRIBUTE_ACCESSORS(UCombatAttributeSet, Health)

	// 最大生命值
	UPROPERTY(BlueprintReadOnly, Category = "Combat|Attributes")
	FGameplayAttributeData MaxHealth;
	PBZ_ATTRIBUTE_ACCESSORS(UCombatAttributeSet, MaxHealth)

	// 当前架势值（格挡/受击消耗，归零触发破防 GuardBreak）
	UPROPERTY(BlueprintReadOnly, Category = "Combat|Attributes")
	FGameplayAttributeData Posture;
	PBZ_ATTRIBUTE_ACCESSORS(UCombatAttributeSet, Posture)

	// 最大架势值
	UPROPERTY(BlueprintReadOnly, Category = "Combat|Attributes")
	FGameplayAttributeData MaxPosture;
	PBZ_ATTRIBUTE_ACCESSORS(UCombatAttributeSet, MaxPosture)

	// Meta 属性：本次 GE 传入的生命伤害（执行后立即清零并结算到 Health）
	UPROPERTY(BlueprintReadOnly, Category = "Combat|MetaAttributes")
	FGameplayAttributeData IncomingHealthDamage;
	PBZ_ATTRIBUTE_ACCESSORS(UCombatAttributeSet, IncomingHealthDamage)

	// Meta 属性：本次 GE 传入的架势伤害（执行后立即清零并结算到 Posture）
	UPROPERTY(BlueprintReadOnly, Category = "Combat|MetaAttributes")
	FGameplayAttributeData IncomingPostureDamage;
	PBZ_ATTRIBUTE_ACCESSORS(UCombatAttributeSet, IncomingPostureDamage)

	// 生命值变化委托（供 HUD 飘字与血条绑定）
	UPROPERTY(BlueprintAssignable, Category = "Combat|Attributes")
	FOnCombatAttributeValueChanged OnHealthChanged;

	// 架势值变化委托（供 HUD 架势条绑定）
	UPROPERTY(BlueprintAssignable, Category = "Combat|Attributes")
	FOnCombatAttributeValueChanged OnPostureChanged;

	// 架势归零破防委托
	UPROPERTY(BlueprintAssignable, Category = "Combat|Attributes")
	FOnCombatVitalDepleted OnPostureBroken;

	// 生命归零死亡委托
	UPROPERTY(BlueprintAssignable, Category = "Combat|Attributes")
	FOnCombatVitalDepleted OnDeath;

	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;
};
