#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Combo/CombatComboTypes.h"
#include "CombatComboConfig.generated.h"

class UDataTable;
class UInputAction;

/**
 * 技能注册表资产（对应视频中的 DA_AbilityRegistry）。
 * 维护 AbilityTag -> UCombatAbilityDefinition (DA_Ability_*) 的唯一映射，供连招表与全局技能栏引用。
 */
UCLASS(BlueprintType)
class PBZCOMBATRUNTIME_API UCombatAbilityRegistry : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Registry")
	TArray<FCombatAbilityRegistryEntry> Entries;

	UFUNCTION(BlueprintPure, Category = "Combat|Registry")
	UCombatAbilityDefinition* FindDefinition(FGameplayTag AbilityTag) const;

	UFUNCTION(BlueprintCallable, Category = "Combat|Validation")
	bool ValidateRegistry(TArray<FString>& OutErrors) const;
};

/**
 * 连招总配置资产（对应视频中的 DA_Combo_Default）。
 * 绑定连招数据表（DT_ComboDefinitions）、技能注册表（DA_AbilityRegistry）、预输入缓存、移动取消与全局反应技能。
 */
UCLASS(BlueprintType)
class PBZCOMBATRUNTIME_API UCombatComboConfig : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 连招状态跳转表（行结构必须为 FCombatComboNodeRow）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo")
	TObjectPtr<UDataTable> NodesTable = nullptr;

	/** 技能注册表：将 AbilityTag 解析为具体技能定义资产。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo")
	TObjectPtr<UCombatAbilityRegistry> AbilityRegistry = nullptr;

	/** 初始空闲根节点标签（默认 CombatCombo.Node.Entry）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo", meta = (Categories = "CombatCombo.Node"))
	FGameplayTag EntryComboTag;

	/** 允许收集预输入缓冲的窗口标签（默认 CombatCombo.Window.Preinput）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Buffer", meta = (Categories = "CombatCombo.Window"))
	FGameplayTag PreinputWindowTag;

	/** 预输入缓存最长保留时间（秒，默认 0.3s）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Buffer", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float InputBufferSeconds = 0.3f;

	/** 允许触发移动取消（MovingCancel）的输入动作引用。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cancel")
	TObjectPtr<UInputAction> MoveCancelInputAction = nullptr;

	/** 允许触发跳跃取消的输入动作引用。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cancel")
	TObjectPtr<UInputAction> JumpCancelInputAction = nullptr;

	/** 独立于连招树的全局与反应技能列表（闪避、格挡、完美弹反、破防、重受击等）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "GlobalAbilities")
	TArray<FCombatGlobalAbilityEntry> GlobalAbilities;

	UCombatComboConfig();

	/** 查找指定 ComboTag 对应的连招节点行。 */
	const FCombatComboNodeRow* FindNodeRow(FGameplayTag ComboTag) const;

	/** 全量静态校验：检查 Entry 节点、断链 TargetComboTag、注册表缺失、技能资产合法性。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Validation")
	bool ValidateComboConfig(TArray<FString>& OutErrors) const;
};
