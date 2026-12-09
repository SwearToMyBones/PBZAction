// ============================================================================
// 文件说明：PBZPlayerHUD.h
// 作用：声明玩家屏幕抬头显示（HUD）类 APBZPlayerHUD。
//      用于在 3D 场景中的可交互穿越锚点上方，实时绘制世界空间投影的「E」按键提示图标。
// ============================================================================

// 防止头文件在同一编译单元中被重复包含
#pragma once

// 引入 UE 核心最小头文件集
#include "CoreMinimal.h"
// 引入 AHUD 基类（提供每帧 2D Canvas 绘制回调 DrawHUD 及 DrawRect / DrawText 等快捷方法）
#include "GameFramework/HUD.h"
// 引入 UHT 自动生成的反射代码头文件（必须为最后一个 #include）
#include "PBZPlayerHUD.generated.h"

// 注册为 UE 反射类，PHANTOMZEROACTION_API 用于模块符号导出
UCLASS()
class PHANTOMZEROACTION_API APBZPlayerHUD : public AHUD
{
    // UE 反射代码生成宏
    GENERATED_BODY()
  public:
    // 重写 AHUD::DrawHUD：每帧渲染完 3D 场景后由引擎自动调用，在 2D 屏幕上绘制交互提示图标
    virtual void DrawHUD() override;
};
