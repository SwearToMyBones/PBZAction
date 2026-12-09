// 文件说明：实现 APlumPoleActor 梅花桩的默认组件构建、尺寸自适应更新以及站立点世界坐标查询
// 首先包含本文件对应的头文件（UE 编译规范要求每个 .cpp 第一行包含其同名 .h）
#include "Traversal/PlumPole/PlumPoleActor.h"
// 引入静态网格体组件类 UStaticMeshComponent 的完整定义
#include "Components/StaticMeshComponent.h"
// 引入静态网格资产类 UStaticMesh 的定义
#include "Engine/StaticMesh.h"
// 引入构造期资产查找辅助工具 ConstructorHelpers::FObjectFinder
#include "UObject/ConstructorHelpers.h"

// 梅花桩构造函数：创建默认子组件并配置基础圆柱模型和碰撞响应
APlumPoleActor::APlumPoleActor()
{
    // 创建一个空的 USceneComponent 作为根组件（命名为 "Base"），代表桩底中心锚点
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Base")));
    // 创建用于显示桩体外观和承载碰撞的静态网格体组件（命名为 "PoleMesh"）
    PoleMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PoleMesh"));
    // 将桩体网格体挂载到根组件下，使其相对位置和缩放以桩底为基准
    PoleMesh->SetupAttachment(RootComponent);
    // 在构造阶段静态查找引擎内置的基础圆柱网格体（默认直径 100cm 即半径 50cm，高度 100cm）
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder"));
    // 将查找到的圆柱网格体资产赋给 PoleMesh 组件
    PoleMesh->SetStaticMesh(Cylinder.Object);
    // 将碰撞对相机通道（ECC_Camera）设为忽略（ECR_Ignore），防止第三人称相机弹簧臂撞到梅花桩而突然拉近镜头
    PoleMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    // 创建顶部站立点标记组件（命名为 "StandPoint"）
    StandPoint = CreateDefaultSubobject<USceneComponent>(TEXT("StandPoint"));
    // 将站立点标记组件同样挂载到根组件下
    StandPoint->SetupAttachment(RootComponent);
}

// 构造脚本：每当属性（如 Height、Radius）在编辑器中变更或 Actor 放置/生成时更新网格和站立点
void APlumPoleActor::OnConstruction(const FTransform& Transform)
{
    // 调用父类 AActor::OnConstruction，保证引擎基础构造逻辑正常执行
    Super::OnConstruction(Transform);
    // 按目标半径和高度计算相对缩放：引擎默认圆柱半径为 50cm、高为 100cm，因此 X/Y 除以 50，Z 除以 100
    PoleMesh->SetRelativeScale3D(FVector(Radius / 50.f, Radius / 50.f, Height / 100.f));
    // 引擎默认圆柱的轴心在几何体正中心，向上平移 Height * 0.5f 使圆柱底面刚好贴合根组件（Z = 0）
    PoleMesh->SetRelativeLocation(FVector(0, 0, Height * 0.5f));
    // 将顶部站立点移动到桩体正上方（Z = Height），即圆柱顶面中心位置
    StandPoint->SetRelativeLocation(FVector(0, 0, Height));
}

// 返回顶部站立点组件当前的世界空间三维坐标
FVector APlumPoleActor::GetStandPoint() const
{
    // 直接读取 StandPoint 场景组件的世界位置（自动包含了 Actor 自身的平移、旋转与缩放）
    return StandPoint->GetComponentLocation();
}
