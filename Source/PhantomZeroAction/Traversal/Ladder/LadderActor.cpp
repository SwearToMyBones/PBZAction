// 文件说明：实现 ALadderActor 的程序化几何组装以及握持点（Hold）和顶部/底部落点（Landing）坐标换算
// 首先包含本文件对应的头文件
#include "Traversal/Ladder/LadderActor.h"
// 引入实例化静态网格体组件类定义
#include "Components/InstancedStaticMeshComponent.h"
// 引入静态网格体组件类定义
#include "Components/StaticMeshComponent.h"
// 引入构造期资产查找辅助工具 ConstructorHelpers::FObjectFinder
#include "UObject/ConstructorHelpers.h"
// 引入静态网格体资产类 UStaticMesh
#include "Engine/StaticMesh.h"

// 梯子构造函数：搭建组件层级、赋予基础几何网格并配置阻挡碰撞与忽略相机
ALadderActor::ALadderActor()
{
    // 创建空场景组件作为梯子底部中心根节点（命名为 "Base"）
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Base")));
    // 创建横档实例化网格组件（命名为 "Rungs"）
    Rungs = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Rungs"));
    // 创建两侧竖杆实例化网格组件（命名为 "Rails"）
    Rails = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Rails"));
    // 创建顶部落脚平台网格组件（命名为 "TopPlatform"）
    Deck = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TopPlatform"));
    // 查找引擎内置的 100x100x100cm 基础立方体网格（用于竖杆和顶部平台）
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Box(TEXT("/Engine/BasicShapes/Cube"));
    // 查找引擎内置的直径 100cm、高 100cm 基础圆柱网格（用于横向踏杆）
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder"));
    // 统一配置三个网格子组件的挂载、默认网格与碰撞属性
    for (UStaticMeshComponent *Part : TArray<UStaticMeshComponent *>{Rungs, Rails, Deck})
    {
        // 挂载到根组件下，统一受梯子 Actor 变换控制
        Part->SetupAttachment(RootComponent);
        // 先统一赋值为基础立方体网格
        Part->SetStaticMesh(Box.Object);
        // 使用 "BlockAll" 碰撞预设，保证角色站立在顶部平台及梯体周围时具有实体阻挡
        Part->SetCollisionProfileName(TEXT("BlockAll"));
        // 忽略相机通道（ECC_Camera），防止第三人称镜头贴近梯子时被细长横档/竖杆触发异常缩放
        Part->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    }
    // 将横档组件的网格体替换为圆柱体，使踏杆呈现圆形管状外观
    Rungs->SetStaticMesh(Cylinder.Object);
}

// 构造脚本：根据当前 Steps 与 RungSpacing 重新生成所有竖杆、横档实例并定位顶部平台
void ALadderActor::OnConstruction(const FTransform &Transform)
{
    // 调用父类构造脚本
    Super::OnConstruction(Transform);
    // 将台阶数强制钳制在安全区间 [2, 60] 内，防止非法数值导致生成异常
    Steps = FMath::Clamp(Steps, 2, 60);
    // 清空旧的竖杆与横档实例，准备按最新参数重新填充
    Rails->ClearInstances();
    Rungs->ClearInstances();
    // 计算顶部平台顶面所在的总高度
    const float Height = DeckHeight();
    // 竖杆最高只延伸到平台顶面（Height），使平台边缘以上的攀爬侧保持畅通，便于顶部进出梯子。
    // 在左右两侧 Y = -40cm 和 Y = +40cm 处各添加一根竖杆（中心 Z = Height/2，截面 7cm × 8cm，总高 Height）
    for (float Y : {-40.f, 40.f})
        Rails->AddInstance(
            FTransform(FRotator::ZeroRotator, FVector(0, Y, Height / 2), FVector(.07, .08, Height / 100)));
    // 从第一级基准点下方一档（72 - RungSpacing）开始，以 RungSpacing 为步长向上每隔一档铺设一根水平圆柱横档；
    // FRotator(0, 0, 90) 将默认竖直的圆柱绕 X 轴横滚 90 度使其沿 Y 轴横置，缩放 (.055, .055, .8) 对应直径 5.5cm、宽 80cm
    for (float Z = 72.f - RungSpacing; Z < Height; Z += RungSpacing)
        Rungs->AddInstance(FTransform(FRotator(0, 0, 90), FVector(0, 0, Z), FVector(.055, .055, .8)));
    // 摆放顶部平台：基础立方体缩放 (6.24, 6.24, 0.16) 对应 624cm × 624cm、厚 16cm；
    // 中心放在 (315, 0, Height - 8) 使得平台顶面刚好齐平 Z = Height，且前缘位于 X = 315 - 312 = +3cm（紧贴梯子后侧）
    Deck->SetRelativeLocation(FVector(315, 0, Height - 8));
    Deck->SetRelativeScale3D(FVector(6.24, 6.24, .16));
}

// 计算第 Step 级横档对应的角色攀爬抓持点世界坐标
FVector ALadderActor::Hold(int32 Step) const
{
    // 局部坐标 X = -43.5cm（梯子正面攀爬侧前移 43.5cm），Y = 0（居中），Z = 72 + Step * RungSpacing，
    // 通过 TransformPosition 转换到世界坐标系返回
    return GetActorTransform().TransformPosition(FVector(-43.5f, 0, 72.f + Step * RungSpacing));
}

// 计算顶部（bTop = true）或底部（bTop = false）的进出站立落点世界坐标
FVector ALadderActor::Landing(bool bTop) const
{
    // 顶部落点位于平台内侧局部坐标 (78, 0, DeckHeight())；底部落点位于梯子正前方地面局部坐标 (-112, 0, 0)
    return GetActorTransform().TransformPosition(bTop ? FVector(78, 0, DeckHeight()) : FVector(-112, 0, 0));
}
