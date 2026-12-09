// ============================================================================
// 文件说明：GapMotionProfile.h
// 功能概述：定义“沟壑/间隙绳索跨越（Gap Traversal）”动作的数据资产结构。
//          包含单帧姿态根位移采样（FGapPoseSample）、单阶段动画片段采样表
//          （FGapMotionClip）以及整合起跳/飞行/落地三阶段与绳索伸缩时机的
//          数据资产类（UGapMotionProfile）。
// ============================================================================

// 防止同一个头文件在单次编译单元中被重复包含
#pragma once

// 引入虚幻引擎核心基础类型与数学库
#include "CoreMinimal.h"
// 引入数据资产基类 UDataAsset（允许在内容浏览器中创建可复用的配置资产）
#include "Engine/DataAsset.h"
// 引入 UHT 自动生成的反射代码头文件（必须位于所有 #include 的最后一行）
#include "GapMotionProfile.generated.h"

// 前向声明：动画序列资源类
class UAnimSequence;

// 单个时间点上的根骨骼位移与源动画时间采样结构（蓝图可见类型）
USTRUCT(BlueprintType)
struct FGapPoseSample
{
    // 虚幻结构体反射宏
    GENERATED_BODY()
    // 从起跳瞬间起算的连续根骨骼累计位移（单位：cm）：
    //   X = 沿跨越前进方向（along）
    //   Y = 沿横向偏移方向（across）
    //   Z = 沿竖直向上方向（up）
    UPROPERTY(EditAnywhere) FVector Root = FVector::ZeroVector;
    // 该采样点对应的源动画序列播放时间（单位：秒 s）
    UPROPERTY(EditAnywhere) float SourceTime = 0;
};

// 跨越动作单个阶段（起跳、飞行或落地）的动画序列与离线采样数据集合
USTRUCT(BlueprintType)
struct FGapMotionClip
{
    // 虚幻结构体反射宏
    GENERATED_BODY()
    // 该阶段要播放的源动画序列资源
    UPROPERTY(EditAnywhere) TObjectPtr<UAnimSequence> Animation;
    // 该阶段在运行时持续播放的总时长（单位：秒 s）
    UPROPERTY(EditAnywhere) float Duration = 0;
    // 按均匀时间步长预采样的根位移与源动画时间序列（至少需要 2 个点才能插值）
    UPROPERTY(EditAnywhere) TArray<FGapPoseSample> Samples;

    // 校验当前动作片段数据是否完整可用：动画有效、时长大于 0 且至少有 2 个采样点
    bool Ready() const { return Animation && Duration > 0 && Samples.Num() >= 2; }
    // 根据当前阶段已经流逝的时间（Seconds），在线性插值后返回对应时刻的根位移与源动画时间
    FGapPoseSample Sample(float Seconds) const
    {
        // 将流逝时间归一化到 [0, 1]，再映射到采样数组的有效浮点下标范围 [0, Num - 1]
        const float Index = FMath::Clamp(Seconds / Duration, 0.f, 1.f) * (Samples.Num() - 1);
        // 向下取整得到插值左端点索引，上限限制在 Num - 2 以保证 I + 1 永不越界
        const int32 I = FMath::Min(FMath::FloorToInt(Index), Samples.Num() - 2);
        // 构造待返回的插值结果结构体
        FGapPoseSample Result;
        // 对相邻两个采样点的三维根位移做线性插值（小数部分 Index - I 转为 double 匹配 FVector 精度）
        Result.Root = FMath::Lerp(Samples[I].Root, Samples[I + 1].Root, double(Index - I));
        // 对相邻两个采样点的源动画播放时间做线性插值
        Result.SourceTime = FMath::Lerp(Samples[I].SourceTime, Samples[I + 1].SourceTime, Index - I);
        // 返回插值后的姿态采样点
        return Result;
    }
};

// 沟壑跨越动作配置数据资产：继承自 UDataAsset，可在编辑器中制作多套不同风格的跨越配置
UCLASS(BlueprintType)
class PHANTOMZEROACTION_API UGapMotionProfile : public UDataAsset
{
    // 虚幻类反射宏
    GENERATED_BODY()
  public:
    // 第一阶段（起跳/抛绳准备）动画与轨迹采样数据
    UPROPERTY(EditAnywhere, Category="Motion") FGapMotionClip Start;
    // 第二阶段（空中荡跃/飞行）动画与轨迹采样数据
    UPROPERTY(EditAnywhere, Category="Motion") FGapMotionClip Flight;
    // 第三阶段（落脚/缓冲恢复）动画与轨迹采样数据
    UPROPERTY(EditAnywhere, Category="Motion") FGapMotionClip Landing;
    // 动画原始录制中角色双脚接触落点（Contact）时的累计根位移，用于把轨迹运动扭曲（Warp）到实际落点
    UPROPERTY(EditAnywhere, Category="Motion") FVector ContactRoot = FVector::ZeroVector;
    // 以下为基于 Manny 骨骼动画调校的时间节点参数（单位均为对应阶段的源动画时间，秒）：
    // 落地阶段达到该源动画时间后，若玩家推摇杆/按方向键即可提前打断收尾动作恢复自由移动
    UPROPERTY(EditAnywhere, Category="Timing") float ResumeTime = .46f;
    // 起跳阶段中锁链/绳索开始从手部向外伸出的源动画时间（秒）
    UPROPERTY(EditAnywhere, Category="Timing") float ExtendStart = .34f;
    // 起跳阶段中锁链/绳索完全伸展到达抓钩锚点的源动画时间（秒）
    UPROPERTY(EditAnywhere, Category="Timing") float ExtendEnd = .52f;
    // 飞行阶段中锁链/绳索开始从锚点收回的源动画时间（秒）
    UPROPERTY(EditAnywhere, Category="Timing") float RetractStart = .53f;
    // 飞行阶段中锁链/绳索完全收回消失的源动画时间（秒）
    UPROPERTY(EditAnywhere, Category="Timing") float RetractEnd = .78f;
    // 绳索/锁链视觉特效在角色骨骼网格体上的挂接插槽名（默认为左手 "hand_l"）
    UPROPERTY(EditAnywhere, Category="Visual") FName HandSocket = TEXT("hand_l");

    // 校验整套配置资产是否就绪：三段动作片段均有效，且接触点前向位移 ContactRoot.X > 1cm（避免除零）
    bool Ready() const { return Start.Ready() && Flight.Ready() && Landing.Ready() && ContactRoot.X > 1.; }
};
