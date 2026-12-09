// 防止头文件在同一次编译中被重复包含
#pragma once

// 引入虚幻引擎核心基础头文件
#include "CoreMinimal.h"
// 引入 UDataAsset 基类，用于创建梯子动作配置数据资产
#include "Engine/DataAsset.h"
// 引入 UHT 自动生成的反射头文件，必须放在最后一行 #include
#include "LadderMotionProfile.generated.h"

// 文件说明：定义梯子单段动作轨迹结构 FLadderMotionClip 与动作配置资产 ULadderMotionProfile

// 前置声明骨骼动画序列类
class UAnimSequence;

// 声明为虚幻引擎反射结构体：梯子单段动作剪辑数据结构体，封装动画资产、预烘焙采样点及状态流转元数据
USTRUCT()
struct FLadderMotionClip
{
    // 展开结构体反射所需的 UHT 样板代码
    GENERATED_BODY()
    // 该梯子动作对应的源骨骼动画序列（UAnimSequence）资产
    UPROPERTY(EditAnywhere) TObjectPtr<UAnimSequence> Animation;
    // 按均匀游戏时间间隔预烘焙的采样数组，每个 FVector4 四个分量依次为：
    // X = 水平前向进度（0..1），Y = 竖直高度进度（0..1），Z = 根骨骼偏航角偏移（Yaw，度），W = 对应源动画时间（秒）。
    UPROPERTY(EditAnywhere) TArray<FVector4> Samples;
    // 该动作剪辑在游戏中的总播放时长（单位：秒）
    UPROPERTY(EditAnywhere) float Duration = 0.f;
    // 背面绕侧上梯时的收尾归中时间窗口（X=窗口起止源时间，用于将侧向偏移 Local.Y 平滑收拢回梯子中心线 Y=0）
    UPROPERTY(EditAnywhere) FVector2D FinishWindow = FVector2D::ZeroVector;
    // 该动作结束时是否为左手/左脚位于高位（true 对应后续衔接 IdleL / FastUpL / ExitTopL，false 对应 R 侧）
    UPROPERTY(EditAnywhere) bool bLeftHighAtEnd = true;
    // 下梯/出梯动作可提前被移动输入打断取消的源动画时间点（秒；负值表示不可提前取消）
    UPROPERTY(EditAnywhere) float CancelTime = -1.f;
    // 源动画中录制的竖直爬升/下降净高度（单位：厘米），用于推算单次循环跨越的横档数及背面入梯的起始档位
    UPROPERTY(EditAnywhere) float SourceRise = 0.f;
    // 播放动态蒙太奇时的淡入混合时长（秒），默认 0.15 秒
    UPROPERTY(EditAnywhere) float BlendIn = 0.15f;
    // 播放或停止动态蒙太奇时的淡出混合时长（秒），默认 0.15 秒
    UPROPERTY(EditAnywhere) float BlendOut = 0.15f;

    // 根据已播放的游戏时间 Time，在均匀采样数组 Samples 中做线性插值并返回对应的 FVector4 采样结果
    FVector4 Sample(float Time) const
    {
        // 将归一化播放进度（钳制在 [0, 1]）乘以最大索引 (Num - 1) 得到连续浮点下标
        const double Index = FMath::Clamp(Time / Duration, 0.f, 1.f) * (Samples.Num() - 1);
        // 向下取整得到左端点下标 I，并限制不超过 Num - 2 以保证访问 I + 1 安全不越界
        const int32 I = FMath::Min(FMath::FloorToInt(Index), Samples.Num() - 2);
        // 按小数权重 (Index - I) 在相邻两个采样点之间线性插值返回
        return FMath::Lerp(Samples[I], Samples[I + 1], Index - I);
    }
};

// 声明为虚幻引擎反射数据资产类：梯子动作配置数据资产，通过名称映射表集中保存上下梯、背面入梯、左右待机与快爬等全部动作片段
UCLASS()
class PHANTOMZEROACTION_API ULadderMotionProfile : public UDataAsset
{
    // 展开类反射所需的 UHT 样板代码
    GENERATED_BODY()
  public:
    // 动作剪辑名称（如 "EnterBottom"、"FastUpL"、"IdleR"、"ExitTopL" 等）到 FLadderMotionClip 的映射表
    UPROPERTY(EditAnywhere) TMap<FName, FLadderMotionClip> Clips;
};
