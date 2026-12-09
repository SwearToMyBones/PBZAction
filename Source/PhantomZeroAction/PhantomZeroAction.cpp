// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroAction.cpp
// 作用：主游戏模块的入口源文件，负责向引擎注册主游戏模块并定义项目日志分类。
// ============================================================================

// 包含本模块对应的头文件（按 UE 规范，.cpp 的第一个 #include 应为同名头文件）
#include "PhantomZeroAction.h"
// 引入模块管理器头文件，提供 IMPLEMENT_PRIMARY_GAME_MODULE 宏与 FDefaultGameModuleImpl 默认模块实现
#include "Modules/ModuleManager.h"

// 向 Unreal Engine 注册主游戏模块：
// - FDefaultGameModuleImpl：使用引擎自带的默认模块生命周期实现（无需自定义启动/关闭钩子）
// - PhantomZeroAction：C++ 模块符号名称
// - "PhantomZeroAction"：供编辑器与日志系统识别的游戏项目名称字符串
IMPLEMENT_PRIMARY_GAME_MODULE( FDefaultGameModuleImpl, PhantomZeroAction, "PhantomZeroAction" );

// 与头文件中 DECLARE_LOG_CATEGORY_EXTERN 配对，在编译单元中实际分配并定义 LogPhantomZeroAction 日志分类对象
DEFINE_LOG_CATEGORY(LogPhantomZeroAction)