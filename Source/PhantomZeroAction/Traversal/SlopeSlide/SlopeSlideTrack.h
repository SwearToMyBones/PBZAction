// ============================================================================
// 文件名：SlopeSlideTrack.h
// 功能说明：定义滑沙/斜坡滑行赛道关卡 Actor（ASlopeSlideTrack）及其终点退出类型枚举。
// 设计对照：还原《影之刃零》（PBZ）中 BP_SpecialMove_SlopeSlide（样条路径 + 退出方式）
//           与数据资产 DA_SlopeSlide_Common 的物理参数配置。
// 使用方式：在关卡中放置该 Actor，并沿山坡地形编辑其 Spline 样条点；
//           角色挂载的 USlopeSlideComponent 会在运行时自动检测并吸附到该赛道上滑行。
// ============================================================================

// 防止头文件在同一个编译单元中被重复包含
#pragma once
// 引入 UE5 核心最小头文件，提供基础数值类型、FVector、TObjectPtr 等常用定义
#include "CoreMinimal.h"
// 引入 AActor 基类头文件，因为 ASlopeSlideTrack 继承自可在关卡中摆放的 AActor
#include "GameFramework/Actor.h"
// 引入由 Unreal Header Tool (UHT) 自动生成的反射胶水代码（UE 规定必须放在最后一个 #include）
#include "SlopeSlideTrack.generated.h"

// 前向声明样条组件类，避免在头文件中直接包含重型头文件，减少编译依赖
class USplineComponent;

// 定义滑沙赛道终点退出方式枚举；BlueprintType 允许在蓝图和细节面板中作为变量类型使用
UENUM(BlueprintType)
enum class ESlopeSlideExitType : uint8
{
    // 平地滑出：到达坡底后播放 GroundExit 站立减速冲刺动作，衔接正常地面行走
    RunOut,
    // 悬崖飞跃：到达坡底后播放 CliffExit 腾空起跳动作，从悬崖/跳台跃向空中
    CliffLaunch
};

// 滑沙赛道 Actor 类；Blueprintable 允许美术或策划在编辑器中创建蓝图子类以扩展视觉表现
// Mirrors PBZ BP_SpecialMove_SlopeSlide (Spline + ExitType) and DA_SlopeSlide_Common physics.
UCLASS(Blueprintable)
class PHANTOMZEROACTION_API ASlopeSlideTrack : public AActor
{
    // UE 反射系统宏：生成类静态元信息、序列化与默认构造函数所需的样板代码
    GENERATED_BODY()
  public:
    // 默认构造函数：禁用每帧 Tick，并创建样条组件设为根组件
    ASlopeSlideTrack();

    // 赛道中心轨迹样条线组件（根组件）：用于在编辑器中描出从坡顶到坡底的滑行中轴线
    // VisibleAnywhere：在编辑器细节面板可见并可编辑内部样条点，但不允许替换组件指针；BlueprintReadOnly：蓝图只读
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SlopeSlide")
    TObjectPtr<USplineComponent> Spline;

    // 赛道终点退出类型：决定角色滑到样条末端时执行平地滑出（RunOut）还是悬崖飞跃（CliffLaunch）
    // EditAnywhere：支持在蓝图类默认值和关卡实例中分别修改；BlueprintReadWrite：蓝图可读写
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SlopeSlide")
    ESlopeSlideExitType ExitType = ESlopeSlideExitType::RunOut;

    // 赛道横向总宽度（单位：厘米 cm，默认 540 cm = 5.4 米）
    // 进入检测与滑行左右转向限幅都会基于该值的半宽（TrackWidth * 0.5）扣除安全边距进行约束
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SlopeSlide")
    float TrackWidth = 540.f;

    // 以下四项物理参数严格对标 PBZ 数据资产 DA_SlopeSlide_Common 的默认值
    // Exact PBZ DA_SlopeSlide_Common defaults.
    // 最小滑行速度（单位：cm/s，默认 500 cm/s = 5 m/s）：进入赛道时的保底速度下限
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SlopeSlide|Physics")
    float MinSlideSpeed = 500.f;

    // 最大滑行速度（单位：cm/s，默认 1500 cm/s = 15 m/s）：持续加速后的极速上限
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SlopeSlide|Physics")
    float MaxSlideSpeed = 1500.f;

    // 顺坡滑行加速度（单位：cm/s²，默认 600 cm/s²）：每帧按 CurrentSpeed += SlideAcceleration * Delta 加速
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SlopeSlide|Physics")
    float SlideAcceleration = 600.f;

    // 样条自动回中刚度（无量纲插值强度系数，默认 1.0）：玩家松开左右转向键后，将角色拉回样条中心线的回弹快慢
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SlopeSlide|Physics")
    float CenteringStiffness = 1.0f;
};
