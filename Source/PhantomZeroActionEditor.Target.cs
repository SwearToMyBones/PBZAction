// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroActionEditor.Target.cs
// 作用：定义项目的「编辑器构建目标（Editor Target）」配置规则。
//      UBT 在编译 Unreal Editor 插件/项目模块（供编辑器内开发与 PIE 测试）时读取此文件。
// ============================================================================

// 引入 UnrealBuildTool 命名空间，提供 TargetRules、TargetInfo、TargetType 等构建规则类型
using UnrealBuildTool;
// 引入 C# 泛型集合命名空间，用于操作模块列表等集合类型
using System.Collections.Generic;

// 定义编辑器构建目标类，继承自 TargetRules，类名需与文件名前缀一致并以 Target 结尾
public class PhantomZeroActionEditorTarget : TargetRules
{
	// 构造函数：接收 UBT 传入的目标平台与构建配置信息 Target，并传递给基类构造函数
	public PhantomZeroActionEditorTarget(TargetInfo Target) : base(Target)
	{
		// 指定构建目标类型为 Editor（包含 Unreal Editor 编辑器工具、蓝图编译与关卡编辑功能）
		Type = TargetType.Editor;
		// 使用 V7 版本的默认构建设置，采用现代 UE5 的默认编译选项
		DefaultBuildSettings = BuildSettingsVersion.V7;
		// 指定引擎头文件包含顺序为 Unreal 5.8，确保遵循 UE5.8 的头文件依赖规范
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		// 注册需要随编辑器目标一起编译的主游戏模块 "PhantomZeroAction"
		ExtraModuleNames.AddRange(new[] { "PhantomZeroAction", "PhantomZeroActionEditor" });
	}
}
