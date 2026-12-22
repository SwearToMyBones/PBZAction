// 防止头文件被重复包含
#pragma once
// 引入虚幻引擎核心基础头文件
#include "CoreMinimal.h"
// 引入 UDataAsset 基类，用于创建可在编辑器中配置和复用的数据资产
#include "Engine/DataAsset.h"
// 引入 UHT 自动生成的反射头文件，必须位于最后一条 #include
#include "PlumPoleMotionProfile.generated.h"

// 文件说明：定义梅花桩动作轨迹数据结构 FPlumPoleMotionTrack 与动作配置数据资产 UPlumPoleMotionProfile

// 前置声明动画序列类，减少头文件编译依赖
class UAnimSequence;
// 前置声明动画蓝图类，供编辑器辅助函数 ConfigureTraversalSlot 使用
class UAnimBlueprint;
// 前置声明骨骼网格类，用于引用舞狮狮头模型资产
class USkeletalMesh;

// 单条梅花桩动作轨道数据结构：
// 采样频率为每 1/120 游戏秒一个采样点。
// Samples 中每个 FVector4 的含义：X 为前向位移进度（0..1），Y 为横向偏移量（单位：厘米），
// Z 为竖直高度进度（0..1，同时在启用 bWarpToLand 时充当落点对齐权重），W 为对应的源动画/蒙太奇时间（秒）。
// 声明为蓝图可用的虚幻结构体
USTRUCT(BlueprintType)
struct FPlumPoleMotionTrack
{
    // 展开结构体反射所需的 UHT 样板代码
    GENERATED_BODY()
    // 该动作对应的源骨骼动画序列（UAnimSequence）资产
    UPROPERTY(EditAnywhere) TObjectPtr<UAnimSequence> Animation;
    // 按 120Hz 预烘焙的位移与时间采样数组（X=前向进度，Y=侧向厘米偏移，Z=竖直进度，W=源动画秒数）
    UPROPERTY(EditAnywhere) TArray<FVector4> Samples;
    // 仅当源蒙太奇片段对底层动画序列时间进行了重映射时才会填充，用于将采样点映射到实际片段播放时间
    UPROPERTY(EditAnywhere) TArray<float> ClipTimes;
    // 舞狮狮头（源自 weapon_r 骨骼轨迹）相对于重定向后右手骨骼（hand_r）的逐帧相对变换数组
    UPROPERTY(EditAnywhere) TArray<FTransform> LionHeadGrip;
    // 当前动作播完后自动衔接的下一条时间轴名称（例如 "Idle_L" 或 "Idle_R"），也用于确定落桩后的支撑脚
    UPROPERTY(EditAnywhere) FName NextTimeline;
    // 该动作轨道在游戏中的总播放时长（单位：秒）
    UPROPERTY(EditAnywhere) float Seconds = 0;
    // 源动画沿前向轴移动的距离（单位：厘米）；负值表示向后位移（如 JumpOff 后跳下桩）
    UPROPERTY(EditAnywhere) float ForwardDistance = 0;
    // 是否在落地平移窗口进行距离变形对齐：为 true 时先按源距离移动，再将目标距离差值叠加到 Z 曲线上
    UPROPERTY(EditAnywhere) bool bWarpToLand = false;
    // 连段/派生触发时间点（源动画秒数，负值表示禁用）：超过该时间后可立即消费缓冲输入或派生下一动作
    UPROPERTY(EditAnywhere) float ComboTime = -1;
    // 输入预缓冲起始时间点（源动画秒数，负值表示禁用）：超过该时间后的冲刺/攻击输入会被记录等待 ComboTime 触发
    UPROPERTY(EditAnywhere) float ActTime = -1;
    // 动作可取消时间点（源动画秒数，负值表示禁用）：超过该时间后可被移动、跳桩或下桩打断
    UPROPERTY(EditAnywhere) float CancelTime = -1;
    // 角色朝向插值结束的源动画时间点（秒）；为 0 时表示立刻对齐目标朝向
    UPROPERTY(EditAnywhere) float TurnEndTime = 0;
    // 动态蒙太奇淡入混合时长（秒），默认 0.25 秒
    UPROPERTY(EditAnywhere) float BlendIn = 0.25f;
    // 动态蒙太奇淡出混合时长（秒），默认 0.25 秒
    UPROPERTY(EditAnywhere) float BlendOut = 0.25f;
    // 是否使用圆弧缓入曲线（EAlphaBlendOption::CircularIn）作为淡入混合模式
    UPROPERTY(EditAnywhere) bool bCircularBlend = false;
    // 准备阶段冲刺打断时间窗口（X=窗口起点秒数，Y=窗口终点秒数；负值表示无打断窗口）
    UPROPERTY(EditAnywhere) FVector2D DashInterruptWindow = FVector2D(-1, -1);
};

// 梅花桩动作配置数据资产：集中管理普通状态与舞狮狮头状态的全部动作轨道及狮头模型配置
// 声明为蓝图可用的数据资产类
UCLASS(BlueprintType)
class PHANTOMZEROACTION_API UPlumPoleMotionProfile : public UDataAsset
{
    // 展开类反射所需的 UHT 样板代码
    GENERATED_BODY()
  public:
    // 启用舞狮模式时挂载到角色右手的狮头骨骼网格体资产
    UPROPERTY(EditAnywhere) TObjectPtr<USkeletalMesh> LionHeadMesh;
    // 角色处于地面常态时，狮头相对于右手插槽（hand_r）的默认握持相对变换
    UPROPERTY(EditAnywhere) FTransform GroundGrip;
    // 普通（无狮头）状态下，动作名称到梅花桩动作轨道数据的映射表
    UPROPERTY(EditAnywhere) TMap<FName, FPlumPoleMotionTrack> Tracks;
    // 持有狮头状态下，动作名称到专用梅花桩动作轨道数据的映射表（找不到时会回退到 Tracks）
    UPROPERTY(EditAnywhere) TMap<FName, FPlumPoleMotionTrack> LionHeadTracks;
// 以下两个工具函数仅在编辑器环境下参与编译，供导入脚本或蓝图批处理调用
#if WITH_EDITOR
    // 自动调整动画蓝图 AnimGraph 中 Slot 与 ControlRig 节点的串联顺序，避免地面 IK 干扰空中跑酷姿态
    UFUNCTION(BlueprintCallable, Category = "Import") static bool ConfigureTraversalSlot(UAnimBlueprint *Blueprint);
    // 通知动画数据控制器外部导入的骨骼轨道已填充完毕，刷新动画序列内部缓存
    UFUNCTION(BlueprintCallable, Category = "Import") static void FinalizeImportedTracks(UAnimSequence *Sequence);
    // 向动画序列写入浮点动画曲线（用于在不含 weapon_r 骨骼的简化网格上精确驱动武器相对手部轨迹）
    UFUNCTION(BlueprintCallable, Category = "Import") static void SetFloatCurveKeys(UAnimSequence *Sequence, FName CurveName, const TArray<float> &Times, const TArray<float> &Values);
// 结束编辑器条件编译块
#endif
};
