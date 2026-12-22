#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CombatInputTypes.generated.h"

class UInputAction;

/** 映射自 EnhancedInput ETriggerEvent 的可配置输入触发时机。 */
UENUM(BlueprintType)
enum class ECombatInputTriggerEvent : uint8
{
	Started UMETA(DisplayName = "Started"),
	Triggered UMETA(DisplayName = "Triggered"),
	Ongoing UMETA(DisplayName = "Ongoing"),
	Completed UMETA(DisplayName = "Completed"),
	Canceled UMETA(DisplayName = "Canceled")
};

/** 单个 Enhanced Input Action 到原始输入标签（CombatInput.Source.*）的绑定项。 */
USTRUCT(BlueprintType)
struct PBZCOMBATRUNTIME_API FCombatInputBinding
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input", meta = (Categories = "CombatInput.Source"))
	FGameplayTag InputTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> InputAction = nullptr;
};

/** 单键输入意图规则：SourceInputTag + TriggerEvent -> InputIntentTag（带优先级与按住抑制）。 */
USTRUCT(BlueprintType)
struct PBZCOMBATRUNTIME_API FCombatInputIntentConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputIntent", meta = (Categories = "CombatInput.Source"))
	FGameplayTag SourceInputTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputIntent")
	ECombatInputTriggerEvent TriggerEvent = ECombatInputTriggerEvent::Started;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputIntent", meta = (Categories = "CombatInput.Intent"))
	FGameplayTag InputIntentTag;

	/** 同帧冲突仲裁优先级，数值越高越优先胜出。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputIntent")
	int32 Priority = 100;

	/** 按住期间是否允许重复输出该意图；关闭时同一轮按压只触发一次，防止连发穿透。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputIntent")
	bool bAllowRepeatedWhileHeld = false;
};

/** 组合键（Chord）意图规则：多个 SourceInputTag 在短时间窗内同时按下时输出高优先级意图。 */
USTRUCT(BlueprintType)
struct PBZCOMBATRUNTIME_API FCombatInputCombinationConfig
{
	GENERATED_BODY()

	/** 需要同时按下的原始输入标签列表（至少 2 个）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputCombination", meta = (Categories = "CombatInput.Source"))
	TArray<FGameplayTag> RequiredSourceTags;

	/** 判定为“同时按下”的最大时间容差（秒）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputCombination", meta = (ClampMin = "0.01", ClampMax = "0.5"))
	float MaxChordWindowSeconds = 0.08f;

	/** 组合键命中后输出的玩家意图标签。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputCombination", meta = (Categories = "CombatInput.Intent"))
	FGameplayTag OutputIntentTag;

	/** 默认高于普通单键（100），确保同帧组合键胜过单键。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputCombination")
	int32 Priority = 200;
};
