// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroAction.h
// 作用：主游戏模块的公共头文件，声明整个项目共用的日志分类（Log Category）。
// ============================================================================

// 头文件防重包含指令，确保本头文件在同一次编译单元中只被展开一次
#pragma once

// 引入 UE 核心最小头文件集，提供基础类型（FString、FVector 等）及日志宏基础定义
#include "CoreMinimal.h"

// 声明跨文件共享的外部日志分类 LogPhantomZeroAction：
// - 参数1：日志分类名称，之后可通过 UE_LOG(LogPhantomZeroAction, ...) 输出带该标签的日志
// - 参数2（Log）：默认运行期输出详细级别为 Log
// - 参数3（All）：编译期允许保留所有日志级别（从 Fatal 到 VeryVerbose），不会被编译裁剪
DECLARE_LOG_CATEGORY_EXTERN(LogPhantomZeroAction, Log, All);