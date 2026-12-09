// 防止头文件在同一次编译中被重复包含
#pragma once

// 引入虚幻引擎核心基础类型与宏定义
#include "CoreMinimal.h"
// 引入 AActor 基类定义
#include "GameFramework/Actor.h"
// 引入 UHT 自动生成的反射代码头文件，必须放在最后一行 #include
#include "LadderActor.generated.h"

// 文件说明：定义程序化生成的梯子场景对象 ALadderActor，提供横档、竖杆与顶部平台构建及攀爬抓点/落点坐标计算

// 前置声明实例化静态网格体组件（用于批量高效渲染多根横档与两根竖杆）
class UInstancedStaticMeshComponent;
// 前置声明普通静态网格体组件（用于顶部平台甲板）
class UStaticMeshComponent;

// 声明为虚幻引擎反射类：梯子 Actor 类，继承自 AActor
UCLASS()
class PHANTOMZEROACTION_API ALadderActor : public AActor
{
    // 展开 UHT 反射与构造样板代码
    GENERATED_BODY()
  public:
    // 构造函数：创建根组件、横档/竖杆实例化网格体组件与顶部平台组件，并配置默认基础几何体与碰撞
    ALadderActor();
    // 构造脚本回调：依据 Steps 与 RungSpacing 动态生成两侧竖杆、所有横档实例并摆放顶部平台
    virtual void OnConstruction(const FTransform &Transform) override;
    // 梯子有效攀爬台阶（横档步数）总数，限制在 2 到 60 之间，默认 28 级
    UPROPERTY(EditAnywhere, Category = "Ladder", meta = (ClampMin = "2", ClampMax = "60")) int32 Steps = 28;
    // 相邻两级横档之间的竖直间距（单位：厘米），限制在 30 到 60 之间，默认 49.5cm
    UPROPERTY(EditAnywhere, Category = "Ladder", meta = (ClampMin = "30", ClampMax = "60")) float RungSpacing = 49.5f;
    // 横档实例化静态网格体组件（一次 DrawCall 绘制所有横向圆柱阶梯）
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UInstancedStaticMeshComponent> Rungs;
    // 两侧竖杆实例化静态网格体组件（绘制左右两根竖直方柱扶手）
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UInstancedStaticMeshComponent> Rails;
    // 梯子顶部连接的水平落脚平台静态网格体组件
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UStaticMeshComponent> Deck;

    // 计算顶部平台顶面相对于梯子底部的总高度（单位：厘米）：
    // 72cm 为第 0 级初始握持基准高度 + Steps * RungSpacing 全部台阶跨度 + 195cm 顶部越出高度余量
    float DeckHeight() const
    {
        return 72.f + Steps * RungSpacing + 195.f;
    }
    // 计算指定阶梯索引 Step 对应的角色攀爬握持基准点（世界坐标，位于梯子正面 -X 侧）
    FVector Hold(int32 Step) const;
    // 计算梯子顶部（bTop = true）或底部（bTop = false）进出梯子时的标准地面/平台落点世界坐标
    FVector Landing(bool bTop) const;
};
