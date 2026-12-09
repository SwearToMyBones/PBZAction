// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroActionGameMode.h
// 作用：声明第三人称动作游戏的基础游戏模式类（GameMode）。
//      GameMode 负责定义关卡的核心规则，例如默认玩家角色（DefaultPawnClass）、
//      玩家控制器（PlayerControllerClass）以及 HUD 类等（通常在派生蓝图中配置）。
// ============================================================================

// 防止头文件在同一编译单元中被重复包含
#pragma once

// 引入 UE 核心最小头文件，包含基础类型与常用宏
#include "CoreMinimal.h"
// 引入 AGameModeBase 基类头文件，它是 UE 中所有游戏模式的轻量级基类
#include "GameFramework/GameModeBase.h"
// 引入 UHT 自动生成的反射代码头文件（UE 强制要求 *.generated.h 必须是最后一个 #include）
#include "PhantomZeroActionGameMode.generated.h"

// 将该类标记为 UE 反射类，abstract 说明符表示这是一个抽象基类：
// 不能直接在关卡中直接实例化，必须由 C++ 子类或蓝图类继承后再指定默认 Pawn/HUD 等配置
UCLASS(abstract)
class APhantomZeroActionGameMode : public AGameModeBase
{
	// UE 反射代码注入宏，自动生成类元数据、Super 别名、StaticClass() 等基础反射支持
	GENERATED_BODY()

public:
	
	// 构造函数：用于设置该游戏模式的默认属性（目前为占位实现，具体配置交由派生蓝图完成）
	APhantomZeroActionGameMode();
};



