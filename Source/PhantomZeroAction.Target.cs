// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroAction.Target.cs
// 作用：定义游戏的「运行时构建目标（Game Target）」配置规则。
//      Unreal Build Tool (UBT) 在打包或编译独立游戏客户端时会读取此文件。
// ============================================================================

// 引入 UnrealBuildTool 命名空间，提供 TargetRules、TargetInfo、TargetType 等构建规则基类与枚举
using UnrealBuildTool;
// 引入 C# 泛型集合命名空间（如 List<T>，供 ExtraModuleNames 等列表属性使用）
using System.Collections.Generic;

// 定义游戏构建目标类，必须继承自 TargetRules，且类名需遵循「<目标名>Target」的 UBT 命名约定
public class PhantomZeroActionTarget : TargetRules
{
	// 构造函数：接收 UBT 传入的当前平台/配置信息 Target，并转发给基类 TargetRules 构造函数
	public PhantomZeroActionTarget(TargetInfo Target) : base(Target)
	{
		// 指定构建目标类型为 Game（独立运行的玩家端游戏程序，不包含编辑器功能）
		Type = TargetType.Game;
		// 使用 V7 版本的默认构建设置，自动启用新版 UE5 的推荐编译器和链接器参数
		DefaultBuildSettings = BuildSettingsVersion.V7;
		// 指定头文件包含顺序版本为 Unreal 5.8，决定引擎头文件严格包含（IWYU）的兼容性策略
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		// 将主游戏模块 "PhantomZeroAction" 加入需要编译和链接的模块列表
		ExtraModuleNames.Add("PhantomZeroAction");
	}
}
