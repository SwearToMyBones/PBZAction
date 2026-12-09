// ============================================================================
// 文件说明：GapTraversalPoint.cpp
// 功能概述：实现场景沟壑跨越点 Actor（AGapTraversalPoint）的组件层级初始化、
//          编辑器构造期锚点圆环网格生成，以及角色脚底坐标的入口盒体包含判定。
// ============================================================================

// 引入对应的类声明头文件（UE 规范要求 .cpp 第一行必须包含自身对应的 .h）
#include "Traversal/Gap/GapTraversalPoint.h"
// 引入绳索视觉组件头文件（复用其中的静态工具函数 AppendRing 来生成圆环实例变换）
#include "Traversal/Gap/GapTetherComponent.h"
// 引入盒体组件头文件（用于配置 EntryArea 与 LandArea 的尺寸和碰撞属性）
#include "Components/BoxComponent.h"
// 引入静态网格体资源类（用于加载引擎内置的基础立方体网格）
#include "Engine/StaticMesh.h"
// 引入构造函数资源查找辅助工具 ConstructorHelpers::FObjectFinder
#include "UObject/ConstructorHelpers.h"

// 构造函数：搭建组件树并设置起跳区、落地区、抓钩点与锚点标识的默认空间布局
AGapTraversalPoint::AGapTraversalPoint()
{
    // 创建一个空的 USceneComponent 作为根组件（命名为 Origin），代表起跳边缘基准原点
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Origin")));
    // 创建起跳入口区域盒体组件
    EntryArea = CreateDefaultSubobject<UBoxComponent>(TEXT("EntryArea"));
    // 将入口盒体挂接到根组件下
    EntryArea->SetupAttachment(RootComponent);
    // 设置入口盒体的半尺寸（Half Extent）：X=155cm（前后共 310cm）、Y=210cm（左右共 420cm）、Z=85cm
    EntryArea->SetBoxExtent(FVector(155, 210, 85));
    // 将入口盒体相对原点向后偏移 70cm，使其覆盖起跳边缘稍后方的站立起跳区
    EntryArea->SetRelativeLocation(FVector(-70, 0, 0));
    // 创建对岸落地区域盒体组件
    LandArea = CreateDefaultSubobject<UBoxComponent>(TEXT("LandArea"));
    // 将落地盒体挂接到根组件下
    LandArea->SetupAttachment(RootComponent);
    // 设置落地盒体的半尺寸：X=100cm、Y=100cm、Z=50cm（Z 决定了垂直地面射线的上下探测范围）
    LandArea->SetBoxExtent(FVector(100, 100, 50));
    // 默认将落地区放在前方 1200cm、下方 80cm 处（关卡设计师可在编辑器中自由调整）
    LandArea->SetRelativeLocation(FVector(1200, 0, -80));
    // 批量关闭入口盒体与落地盒体的物理碰撞和重叠事件，它们仅作纯数学空间范围标记使用，零物理开销
    for (auto *Box : {EntryArea.Get(), LandArea.Get()})
    {
        // 完全禁用碰撞查询与物理模拟
        Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        // 禁止触发 BeginOverlap / EndOverlap 事件
        Box->SetGenerateOverlapEvents(false);
    }
    // 创建绳索抓钩锚点组件
    GrabPoint = CreateDefaultSubobject<USceneComponent>(TEXT("GrabPoint"));
    // 将抓钩锚点挂接到根组件下
    GrabPoint->SetupAttachment(RootComponent);
    // 默认放置在前方 1010cm、右侧 135cm、上方 30cm 的半空位置
    GrabPoint->SetRelativeLocation(FVector(1010, 135, 30));
    // 创建用于绘制锚点圆环的实例化静态网格体组件（命名为 AnchorRing）
    Marker = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("AnchorRing"));
    // 将圆环组件挂接到 GrabPoint 下，使其始终跟随抓钩锚点移动
    Marker->SetupAttachment(GrabPoint);
    // 禁用圆环装饰物的碰撞，防止阻挡角色或射线检测
    Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    // 在构造阶段静态查找并加载虚幻引擎内置的 100x100x100 cm 基础立方体网格资源
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    // 将基础立方体设置为实例化组件使用的网格体（后续每个实例通过缩放拼接成环段）
    Marker->SetStaticMesh(Cube.Object);
}

// 构造回调：每次在编辑器移动/修改属性或运行时构建该 Actor 时刷新锚点圆环几何体
void AGapTraversalPoint::OnConstruction(const FTransform &Transform)
{
    // 调用父类 AActor 的默认构造逻辑
    Super::OnConstruction(Transform);
    // 准备用于存放圆环各小段局部变换（旋转、位置、缩放）的临时数组
    TArray<FTransform> Parts;
    // 复用 UGapTetherComponent::AppendRing 生成一个由 20 根小柱体拼成的竖直正圆环：
    //   中心 = 局部原点，环平面基轴 = RightVector 与 UpVector（即垂直于前进方向 +X 的 YZ 平面），
    //   长宽直径 = 60cm x 60cm，环体粗细 = 7cm，分段数 = 20 边
    UGapTetherComponent::AppendRing(Parts, FVector::ZeroVector, FVector::RightVector, FVector::UpVector, 60, 60, 7, 20);
    // 清空旧的实例，避免反复构造时实例叠加堆积
    Marker->ClearInstances();
    // 批量提交全部 20 个立方体实例（参数：变换数组、不返回索引、使用局部空间变换、不更新世界空间包围盒标志）
    Marker->AddInstances(Parts, false, false, false);
}

// 判断给定的角色脚底世界坐标 Feet 是否处于入口检测盒体 EntryArea 内部
bool AGapTraversalPoint::ContainsFeet(const FVector &Feet) const
{
    // 将世界坐标 Feet 逆变换到 EntryArea 的局部坐标系（自动包含位置、旋转与缩放），再取各轴绝对值
    const FVector Local = EntryArea->GetComponentTransform().InverseTransformPosition(Feet).GetAbs();
    // 获取盒体未缩放的局部半尺寸（因上面逆变换已消除了组件缩放，故此处使用 UnscaledBoxExtent 保持一致）
    const FVector Extent = EntryArea->GetUnscaledBoxExtent();
    // 只要局部坐标在 X、Y、Z 三个轴上的绝对值均不超过对应半尺寸，即说明脚底在盒体内部
    return Local.X <= Extent.X && Local.Y <= Extent.Y && Local.Z <= Extent.Z;
}
