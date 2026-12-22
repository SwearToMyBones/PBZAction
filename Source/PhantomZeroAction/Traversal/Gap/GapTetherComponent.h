// ============================================================================
// 文件说明：GapTetherComponent.h
// 功能概述：声明沟壑跨越期间用于纯视觉表现的“锁链/绳索”渲染组件（UGapTetherComponent）。
//          相互扣接的锁链外观，并在骨骼动画姿态解算完成后更新，确保手部起端零延迟贴合。
// ============================================================================

// 防止同一个头文件在单次编译单元中被重复包含
#pragma once

// 引入虚幻引擎核心基础类型
#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
// 引入 UHT 自动生成的反射代码头文件（必须位于所有 #include 的最后一行）
#include "GapTetherComponent.generated.h"

// 仅负责视觉表现，不参与物理模拟；应在角色当帧骨骼动画姿态评估完毕后再执行更新
UCLASS()
class PHANTOMZEROACTION_API UGapTetherComponent : public UInstancedStaticMeshComponent
{
    // 虚幻类反射宏
    GENERATED_BODY()
  public:
    UGapTetherComponent();
    // 显示或更新锁链：指定角色手部骨骼插槽名、抓钩锚点世界坐标，以及当前伸展比例（0~1）
    void ShowLine(FName Socket, FVector Target, float Fraction);
    // 隐藏锁链：关闭每帧 Tick 并清空当前所有网格体实例
    void HideLine();
    // 每帧更新回调：读取手部插槽最新世界坐标，重新计算并批量提交整条锁链的实例变换
    virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick) override;
    UPROPERTY(EditDefaultsOnly, Category="Spacing", meta=(ClampMin="1"))
    float LinkSpacing = 13.f;
    UPROPERTY(EditDefaultsOnly, Category="Spacing", meta=(ClampMin="1"))
    float LinkWidth = 6.f;
  private:
    // 锁链起端绑定的角色骨骼网格体插槽名（如 hand_l）
    FName Hand;
    // 锁链末端指向的场景抓钩锚点世界坐标
    FVector Anchor = FVector::ZeroVector;
    // 当前锁链伸展比例：0 表示完全缩回不可见，1 表示完全延伸至锚点
    float Extension = 0;
    TArray<FTransform> Transforms;
};
