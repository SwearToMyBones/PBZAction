// ============================================================================
// 文件名：SlopeSlideTrack.cpp
// 功能说明：实现滑沙赛道 Actor（ASlopeSlideTrack）的构造逻辑。
//           赛道本身仅承载样条几何与物理参数配置，不主动执行每帧计算。
// ============================================================================

// 引入自身对应的头文件（UE IWYU 规范要求 .cpp 文件首行必须包含自身匹配头文件）
#include "Traversal/SlopeSlide/SlopeSlideTrack.h"
// 引入样条组件完整定义，用于创建 USplineComponent 默认子对象
#include "Components/SplineComponent.h"

// 构造函数：在对象实例或类默认对象（CDO）构造时初始化组件树与 Tick 开关
ASlopeSlideTrack::ASlopeSlideTrack()
{
    // 赛道本身是静态空间参考与参数容器，无需每帧 Tick，关闭可节省 CPU 性能开销
    PrimaryActorTick.bCanEverTick = false;
    // 使用 UE 构造函数专用工厂 API 创建名为 "Spline" 的默认样条子组件
    Spline = CreateDefaultSubobject<USplineComponent>(TEXT("Spline"));
    // 将样条组件设为该 Actor 的根组件，使 Actor 的世界坐标与旋转直接锚定在样条起点
    RootComponent = Spline;
}
