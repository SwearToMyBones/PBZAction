// ============================================================================
// 文件说明：GapTraversalPoint.h
// 功能概述：声明关卡中用于标记“沟壑/间隙跨越点”的场景 Actor（AGapTraversalPoint）。
//          关卡设计师将其摆放在起跳边缘，即可通过可视化的盒体与锚点组件定义
//          允许起跳的入口区域、对岸落点区域、绳索抓钩锚点以及程序化生成的锚环标识。
// ============================================================================

// 防止同一个头文件在单次编译单元中被重复包含
#pragma once

// 引入虚幻引擎核心基础类型
#include "CoreMinimal.h"
// 引入可放置于关卡中的场景实体基类 AActor
#include "GameFramework/Actor.h"
// 引入 UHT 自动生成的反射代码头文件（必须位于所有 #include 的最后一行）
#include "GapTraversalPoint.generated.h"

// 前向声明：盒体区域组件（用于界定起跳区域和落地探测区域）
class UBoxComponent;
// 前向声明：实例化静态网格体组件（用于高效绘制由多个小方块拼成的锚点圆环标记）
class UInstancedStaticMeshComponent;

// 摆放约定：请将本 Actor 的原点放置在起跳边缘处，其局部 +X 轴方向指向跨越沟壑的前进方向
UCLASS()
class PHANTOMZEROACTION_API AGapTraversalPoint : public AActor
{
    // 虚幻类反射宏
    GENERATED_BODY()
  public:
    // 构造函数：创建并初始化根节点、起跳区、落地区、抓钩点与锚环可视化组件
    AGapTraversalPoint();
    // 构造脚本回调：在编辑器拖拽修改或关卡加载构造时重新生成抓钩锚点处的圆环实例网格
    virtual void OnConstruction(const FTransform &Transform) override;

    // 入口检测盒体：定义角色脚底必须处于此范围内才能触发该沟壑跨越点（蓝图只读，编辑器可见）
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Gap")
    TObjectPtr<UBoxComponent> EntryArea;
    // 落点检测盒体：定义对岸着陆区的中心与垂直探测范围（实际落脚高度会通过射线检测地面修正）
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Gap")
    TObjectPtr<UBoxComponent> LandArea;
    // 绳索抓钩锚点场景组件：绳索/锁链伸展的目标空间点，同时也是锚点圆环的父节点
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Gap")
    TObjectPtr<USceneComponent> GrabPoint;
    // 锚点圆环视觉标识组件：使用实例化网格体在 GrabPoint 处渲染一个环形提示物
    UPROPERTY(VisibleAnywhere, Category="Gap")
    TObjectPtr<UInstancedStaticMeshComponent> Marker;

    // 判定给定的角色脚底世界坐标 Feet 是否落在起跳入口盒体 EntryArea 内部
    bool ContainsFeet(const FVector &Feet) const;
};
