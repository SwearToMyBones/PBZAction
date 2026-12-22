#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Input/CombatInputTypes.h"
#include "CombatInputConfig.generated.h"

class UInputMappingContext;

/**
 * 战斗输入配置资产（对应视频中的 DA_Input_Combo / Combat Input Config）。
 * 负责定义 Enhanced Input -> CombatInput.Source.* -> CombatInput.Intent.* 的映射与仲裁规则。
 */
UCLASS(BlueprintType)
class PBZCOMBATRUNTIME_API UCombatInputConfig : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mapping")
	TObjectPtr<UInputMappingContext> DefaultMappingContext = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mapping")
	int32 MappingPriority = 10;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TArray<FCombatInputBinding> InputBindings;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputIntent")
	TArray<FCombatInputIntentConfig> InputIntentConfigs;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "InputIntent")
	TArray<FCombatInputCombinationConfig> InputCombinationConfigs;
};
