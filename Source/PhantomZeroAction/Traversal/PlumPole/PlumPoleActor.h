// 防止头文件在同一次编译中被重复包含（头文件保护指令）
#pragma once
// 引入虚幻引擎最核心的基础类型与宏定义（如 FVector、FName、UCLASS、UPROPERTY 等）
#include "CoreMinimal.h"
// 引入 AActor 基类定义，表示可放置在关卡世界中的场景对象
#include "GameFramework/Actor.h"
// 引入 UHT（Unreal Header Tool）自动生成的反射代码头文件，必须放在所有 #include 的最后一行
#include "PlumPoleActor.generated.h"

// 文件说明：定义梅花桩（及退出平台）场景对象 APlumPoleActor，负责生成圆柱桩体网格、提供顶部站立点并记录桩体玩法属性

// 声明为虚幻引擎反射类，支持在编辑器和蓝图中派生与配置；PHANTOMZEROACTION_API 宏用于将符号导出给其他模块链接
UCLASS()
class PHANTOMZEROACTION_API APlumPoleActor : public AActor
{
    // 展开 UHT 自动生成的反射、序列化和构造函数所需样板代码
    GENERATED_BODY()
public:
    // 构造函数：在对象创建时初始化根组件、桩体静态网格和顶部站立标记点
    APlumPoleActor();
    // 构造脚本回调：在编辑器中修改属性或移动物体、以及运行时生成时自动调用，用于同步网格尺寸与站立点高度
    virtual void OnConstruction(const FTransform& Transform) override;
    // 获取该梅花桩顶部中心站立点在世界坐标系下的位置（const 表示不会修改对象状态）
    FVector GetStandPoint() const;

    // 梅花桩的唯一标识名称；当多根桩距离完全相同时，也会用其字典序作为稳定决胜条件
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Pole") FName PoleId;
    // 是否作为退出平台使用：为 true 时不能从地面直接起跳进入，但从桩上跳到它上面后会触发下桩回到地面状态
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Pole") bool bExitPlatform = false;
    // 是否允许角色从这根桩主动跳下地面或发动跳出攻击（默认为允许）
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Pole") bool bAllowJumpOut = true;
    // 是否处于“采青/白菜机关激活”状态：激活后跳向该桩会强制使用远跳/冲刺动作并衔接更紧凑的起跳时机
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Pole") bool bCabbageActivated = false;
    // 占用标记：为 true 表示当前已被某位角色预约或站立，防止其他角色同时选择同一根桩
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Pole") bool bOccupied = false;
    // 梅花桩的高度（单位：厘米），编辑器中限制最小值为 1，默认 145cm
    UPROPERTY(EditAnywhere, Category="Pole", meta=(ClampMin="1")) float Height = 145.f;
    // 梅花桩的底面半径（单位：厘米），编辑器中限制最小值为 1，默认 42cm
    UPROPERTY(EditAnywhere, Category="Pole", meta=(ClampMin="1")) float Radius = 42.f;
    // 桩体的静态网格体组件指针，用于在场景中渲染圆柱外观并提供物理碰撞
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Pole") TObjectPtr<UStaticMeshComponent> PoleMesh;
    // 顶部站立点场景组件指针，用来精确标示角色双脚应落到桩顶的位置
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Pole") TObjectPtr<USceneComponent> StandPoint;
};
