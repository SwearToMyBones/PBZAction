// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroActionGameMode.cpp
// 作用：实现基础游戏模式类 APhantomZeroActionGameMode 的构造函数。
// ============================================================================

// 引入对应的类声明头文件（置于首位，便于检测头文件自身是否缺少依赖）
#include "Core/PhantomZeroActionGameMode.h"

// 构造函数实现：当前为空壳（stub），默认角色/控制器/HUD 等资产引用在派生的蓝图 GameMode 中配置，
// 避免在 C++ 中硬编码内容资产路径
APhantomZeroActionGameMode::APhantomZeroActionGameMode()
{
	// 占位空实现，如需在 C++ 层统一指定 DefaultPawnClass 或 HUDClass 可在此处赋值
}
