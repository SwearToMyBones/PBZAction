#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CombatWeaponDefinition.generated.h"

class UCombatComboConfig;
class UStaticMesh;
class UAnimSequence;

/**
 * 武器战斗配置资产（Weapon Definition DataAsset）。
 * 将一把武器的「连招总配置（DA_Combo）+ 右手/左手实体武器模型 + 静止待机握姿 + 刀柄安全段 + 主题色」
 * 封装为单一数据资产，支持角色在运行时通过 WeaponLoadout 列表实现零泄漏热切换（1/2/3/4/Tab）。
 */
UCLASS(BlueprintType)
class PBZCOMBATRUNTIME_API UCombatWeaponDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 武器唯一标签（如 Combat.Weapon.HeiMoShang / Combat.Weapon.ChiRen / Combat.Weapon.BaiYing）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
	FGameplayTag WeaponTag;

	/** 武器中文/UI 显示名称（如 炽刃、白影）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
	FText DisplayName;

	/** 该武器绑定的连招树 + 技能注册表总配置（DA_Combo_*）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
	TObjectPtr<UCombatComboConfig> ComboConfig = nullptr;

	/** 主手（右手 weapon_r）武器静态网格体。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Mesh")
	TObjectPtr<UStaticMesh> RightHandMesh = nullptr;

	/** 副手（左手 weapon_l）武器静态网格体（双刀/双刃武器填写，单武器留空）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Mesh")
	TObjectPtr<UStaticMesh> LeftHandMesh = nullptr;

	/** 无蒙太奇曲线播放时，主手武器相对 hand_r 的默认待机握持位置。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Grip")
	FVector RightIdleGripLocation = FVector(-8.6591f, 3.4260f, 1.4383f);

	/** 无蒙太奇曲线播放时，主手武器相对 hand_r 的默认待机握持旋转。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Grip")
	FRotator RightIdleGripRotation = FQuat(-0.258855, -0.352326, 0.578309, 0.688781).GetNormalized().Rotator();

	/** 无蒙太奇曲线播放时，副手武器相对 hand_l 的默认待机握持位置。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Grip")
	FVector LeftIdleGripLocation = FVector(8.6591f, -3.4260f, -1.4383f);

	/** 无蒙太奇曲线播放时，副手武器相对 hand_l 的默认待机握持旋转。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Grip")
	FRotator LeftIdleGripRotation = FRotator::ZeroRotator;

	/** 双手用于攀爬等动作时的收纳挂点。由宿主提供骨骼或 Socket，None 保留原持握方式。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Carry")
	FName CarrySocket = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Carry")
	FTransform RightCarryTransform;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Carry")
	FTransform LeftCarryTransform;

	/** 宿主动画蓝图在手臂层采样。空值保留直接交接。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Carry")
	TObjectPtr<UAnimSequence> SheatheAnimation;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Carry")
	TObjectPtr<UAnimSequence> DrawAnimation;

	/** 武器手柄沿局部 +Z 轴的物理可握持范围 [HandleMinZ, HandleMaxZ]（cm），供双持长柄/QA 审计使用。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Grip")
	float HandleMinZ = -65.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Grip")
	float HandleMaxZ = 10.0f;

	/** HUD 徽章与编辑器预览的主题强调色。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|UI")
	FLinearColor ThemeColor = FLinearColor(0.92f, 0.78f, 0.34f, 1.0f);
};
