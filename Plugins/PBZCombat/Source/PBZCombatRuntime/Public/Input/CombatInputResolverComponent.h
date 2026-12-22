#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Input/CombatInputTypes.h"
#include "CombatInputResolverComponent.generated.h"

class UCombatInputConfig;
class UEnhancedInputComponent;
class APlayerController;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCombatIntentResolved, FGameplayTag, IntentTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatSourceInputChanged, FGameplayTag, SourceTag, bool, bIsHeld);

/**
 * 第 1 层：输入意图逐帧仲裁组件（Input Resolver）。
 * - 接收 Enhanced Input 或程序化注入的原始输入（CombatInput.Source.*）。
 * - 在同一帧内收集所有命中的单键意图与组合键意图，仅输出 Priority 最高的唯一 Intent，彻底避免逻辑穿透。
 * - 只输出“玩家想干嘛”，不耦合任何具体技能与动画。
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class PBZCOMBATRUNTIME_API UCombatInputResolverComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCombatInputResolverComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Input")
	TObjectPtr<UCombatInputConfig> InputConfig = nullptr;

	/** 仲裁出意图后，是否自动转发给同宿主上的 UCombatComboComponent。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Input")
	bool bAutoForwardToComboComponent = true;

	/** 每帧最终胜出的唯一玩家意图广播。 */
	UPROPERTY(BlueprintAssignable, Category = "Combat|Input")
	FOnCombatIntentResolved OnCombatIntentResolved;

	/** 原始按键按下/松开状态变化广播（供蓄力释放、格挡松手等读取）。 */
	UPROPERTY(BlueprintAssignable, Category = "Combat|Input")
	FOnCombatSourceInputChanged OnCombatSourceInputChanged;

	/** 为本地玩家控制器加载 InputConfig 中的 DefaultMappingContext。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Input")
	void ApplyDefaultMappingContext(APlayerController* PlayerController) const;

	/** 将 InputConfig->InputBindings 自动绑定到增强输入组件。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Input")
	void BindEnhancedInput(UEnhancedInputComponent* EnhancedInputComp);

	/** 解绑先前由本组件注册的输入回调。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Input")
	void UnbindEnhancedInput();

	/** 注入一次原始输入事件（EnhancedInput 回调、自动化测试与 AI 均走此统一入口）。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Input")
	void NotifySourceInput(FGameplayTag SourceTag, ECombatInputTriggerEvent TriggerEvent);

	/** 立即结算当前帧累计的候选意图，返回胜出的最高优先级 Intent（无候选则返回空 Tag）。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Input")
	FGameplayTag FlushPendingIntents();

	/** 查询某个原始按键当前是否处于按住状态（蓄力/格挡使用）。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Input")
	bool IsSourceInputHeld(FGameplayTag SourceTag) const;

	/** 获取最近一次仲裁胜出的意图标签（供 Monitor 调试面板读取）。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Input")
	FGameplayTag GetLastResolvedIntent() const { return LastResolvedIntent; }

	/** 供无 World 的单元测试推进内部逻辑时钟（秒）。 */
	void AdvanceManualClock(double DeltaSeconds);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FPendingIntentCandidate
	{
		FGameplayTag IntentTag;
		int32 Priority = 0;
		int32 Order = 0;
	};

	void HandleEnhancedInputEvent(FGameplayTag SourceTag, ECombatInputTriggerEvent TriggerEvent);
	double GetCurrentTimeSeconds() const;

	TWeakObjectPtr<UEnhancedInputComponent> BoundInputComp;
	TArray<uint32> BoundActionHandles;

	/** 当前按住的原始输入集合。 */
	FGameplayTagContainer HeldSourceTags;
	/** 每个原始输入最近一次 Started 的时间戳（用于组合键窗口判定）。 */
	TMap<FGameplayTag, double> SourcePressTimestamps;
	/** 已在本次按住周期内触发过且禁止连发的规则索引。 */
	TSet<int32> ConsumedNonRepeatingRuleIndices;
	/** 当前按住周期内已触发过的组合键索引。 */
	TSet<int32> ConsumedChordIndices;

	/** 本帧待仲裁的候选意图队列。 */
	TArray<FPendingIntentCandidate> PendingCandidates;
	int32 CandidateSequence = 0;
	FGameplayTag LastResolvedIntent;
	double ManualClockSeconds = 0.0;
};
