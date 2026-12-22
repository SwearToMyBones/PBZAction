#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AbilitySystemInterface.h"
#include "GameplayTagContainer.h"
#include "CombatDummyCharacter.generated.h"

class UAbilitySystemComponent;
class UCombatAttributeSet;
class UCombatComboComponent;
class UCombatComboConfig;

/**
 * 可对战测试木桩角色（带完整 ASC + 生命/架势属性集 + 受击/破防/弹反反应能力）。
 * 用于在测试关卡与自动化回归测试中验证真实近战命中、扣血、扣架势、格挡、完美弹反与破防反应。
 */
UCLASS(Blueprintable)
class PBZCOMBATRUNTIME_API ACombatDummyCharacter : public ACharacter, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	ACombatDummyCharacter();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<UAbilitySystemComponent> AbilitySystem;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<UCombatAttributeSet> CombatAttributes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<UCombatComboComponent> ComboComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	float InitialHealth = 200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	float InitialPosture = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	TObjectPtr<UCombatComboConfig> ReactionComboConfig = nullptr;

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override { return AbilitySystem; }
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;

	UFUNCTION(BlueprintCallable, Category = "Combat|Dummy")
	void ResetVitals();

	UFUNCTION(BlueprintCallable, Category = "Combat|Dummy")
	void SetGuarding(bool bEnableGuard);

	UFUNCTION(BlueprintCallable, Category = "Combat|Dummy")
	void SetParryWindowOpen(bool bEnableParry);

	UFUNCTION(BlueprintPure, Category = "Combat|Dummy")
	float GetHealth() const;

	UFUNCTION(BlueprintPure, Category = "Combat|Dummy")
	float GetPosture() const;

	UFUNCTION(BlueprintPure, Category = "Combat|Dummy")
	int32 GetHitCount() const { return ReceivedHitCount; }

	UFUNCTION(BlueprintPure, Category = "Combat|Dummy")
	int32 GetGuardBreakCount() const { return GuardBreakCount; }

	UFUNCTION(BlueprintPure, Category = "Combat|Dummy")
	int32 GetParrySuccessCount() const { return ParrySuccessCount; }

private:
	UFUNCTION()
	void HandleHealthChanged(float OldVal, float NewVal, float MaxVal, AActor* InstigatorActor);

	UFUNCTION()
	void HandlePostureBroken(AActor* InstigatorActor);

	void HandleParrySuccessEvent(const struct FGameplayEventData* Payload);

	int32 ReceivedHitCount = 0;
	int32 GuardBreakCount = 0;
	int32 ParrySuccessCount = 0;
	bool bIsGuarding = false;
	bool bIsParryOpen = false;
};
