# PBZCombat — UE 5.8 基于 GAS 的动作战斗插件设计文档

2026-12-21 · UE 5.8 · 插件目录：`Plugins/PBZCombat/` · 模块：`PBZCombatRuntime` + `PBZCombatEditor`

## 当前工程入口

[地形与战斗接入](ActionIntegration.md)记录主模块与插件之间的边界、装备入口、测试及资产交接。以下阶段表保留最早黑魔伤版本的开发记录。现在六把武器共用同一战斗插件，技能目录有 141 份定义、107 个 Montage，运行时任务新增 GravityScale，共九类。任务类型数量不表示每招都启用全部轨道。

## 1. 目标与核心架构原则

参考 XXIEM「GAS 类怪猎连招框架」与视频展示的动作战斗插件思路，将动作战斗拆解为**彻底解耦的三层运行时骨架 + 两套可视化 Slate 编辑器**：

```text
Enhanced Input (IA_Light / IA_Heavy / IA_Dodge / IA_Guard / IA_SkillE)
   │  绑定为原始标签 CombatInput.Source.*
   ▼
[Layer 1 · Input Resolver]  UCombatInputConfig (DA_Input_Combo) + UCombatInputResolverComponent
   │  逐帧按 TriggerEvent / Priority / 组合键窗口 仲裁出唯一 CombatInput.Intent.*
   ▼
[Layer 2 · Combo State Machine]  UCombatComboConfig (DA_Combo_Default)
   │                              ↔ DT_ComboDefinitions (FCombatComboNodeRow)
   │                              + UCombatAbilityRegistry (DA_AbilityRegistry)
   │                              + UCombatComboComponent
   │  状态跳转: CurrentNode + Intent/Event + ActiveWindows + ASC Tags → TargetNode & AbilityTag
   │  含: 预输入缓存 (0.3s) + 移动/跳跃取消 + 独立全局/反应技能栏 (闪避/格挡/弹反/破防/受击)
   ▼
[Layer 3 · Ability Timeline & Settlement]  UCombatAbilityDefinition (DA_Ability_*)
                                           + UCombatGameplayAbility
                                           + UCombatTimelineTask (多轨任务)
                                           + UCombatAttributeSet (生命 Health / 架势 Posture)
```

### 与当前 `PhantomZeroAction` 地形交互 GAS 的共生边界
- 本插件**零依赖主游戏模块 `PhantomZeroAction`**，保持完全独立、可迁移到任意 UE 5.8 项目。
- 复用宿主角色（如 `APBZPlayerCharacter`）已有的 `UAbilitySystemComponent`（ASC）。
- 战斗 GA 持有 `Combat.State.Active`，主工程的地形能力通过 ActivationBlockedTags 读取它。地形 GA 持有 `CharacterState.Forbid.Combat`，插件在提交连招前和战斗 GA 激活时检查此限制。技能定义里的 BlockedOwnerTags 继续生效。
- 输入、装备和 Manny 的曲线挂点由宿主接入。迁移插件时需要另外提供项目的技能、连招表、输入与动画资产。

---

## 2. 模块与目录结构

```text
Plugins/PBZCombat/
├── PBZCombat.uplugin
└── Source/
    ├── PBZCombatRuntime/
    │   ├── PBZCombatRuntime.Build.cs
    │   ├── Public/
    │   │   ├── PBZCombatRuntimeModule.h
    │   │   ├── CombatTags.h                      # 全部 Native GameplayTags 声明
    │   │   ├── Attributes/
    │   │   │   ├── CombatAttributeSet.h          # Health / MaxHealth / Posture / MaxPosture + Meta Damage
    │   │   │   └── CombatDamageGameplayEffect.h  # SetByCaller 生命/架势统一结算 GE
    │   │   ├── Input/
    │   │   │   ├── CombatInputTypes.h            # TriggerEvent / Binding / IntentConfig / CombinationConfig
    │   │   │   ├── CombatInputConfig.h           # UCombatInputConfig (DA_Input_Combo)
    │   │   │   └── CombatInputResolverComponent.h# 逐帧意图仲裁 + 组合键 + 按住态查询
    │   │   ├── Data/
    │   │   │   └── CombatAbilityDefinition.h     # UCombatAbilityDefinition (DA_Ability_*) + Window/Event/Task 基类
    │   │   ├── Combo/
    │   │   │   ├── CombatComboTypes.h            # Transition / NodeRow / RegistryEntry / GlobalAbilityEntry
    │   │   │   ├── CombatComboConfig.h           # UCombatAbilityRegistry + UCombatComboConfig (DA_Combo_Default)
    │   │   │   └── CombatComboComponent.h        # 连招状态机、窗口镜像、预输入缓冲、全局反应、移动取消
    │   │   └── Abilities/
    │   │       └── CombatGameplayAbility.h       # 数据驱动的统一战斗 GA 基类
    │   └── Private/
    │       └── Tests/
    │           └── PBZCombatPhase12Tests.cpp     # 阶段 1+2 自动化回归测试套件
    └── PBZCombatEditor/
        ├── PBZCombatEditor.Build.cs              # 阶段 4 技能时间轴编辑器 + 阶段 5 连招树编辑器模块
        ├── Public/PBZCombatEditorModule.h
        └── Private/PBZCombatEditorModule.cpp
```

---

## 3. GameplayTag 命名规范（单一命名空间，无冲突）

| 分类 | 标签前缀 | 核心标签示例 |
| :--- | :--- | :--- |
| **原始输入** | `CombatInput.Source.*` | `Light` / `Heavy` / `Dodge` / `Guard` / `SkillE` / `Move` / `Jump` |
| **仲裁意图** | `CombatInput.Intent.*` | `Light` / `Heavy` / `Dodge` / `Guard` / `SkillE` / `LightHeavy` / `Move` / `Jump` |
| **连招节点** | `CombatCombo.Node.*` | `Entry`（业务层按角色武器扩展如 `AttackA`、`AttackAA`、`Dash01`、`AirAttackA`） |
| **时间轴窗口** | `CombatCombo.Window.*` | `Combo` / `Preinput` / `AttackTurn` / `MovingCancel` / `DodgeCancel` / `HyperArmor` / `Parry` |
| **战斗状态** | `Combat.State.*` | `Active` / `InAir` / `AirAttackUsed` / `Guarding` / `GuardBroken` / `HitStun` / `HyperArmor` / `Dead` |
| **战斗事件** | `Combat.Event.*` | `GuardSuccess` / `GuardBreak` / `HeavyHit` / `LightHit` / `Death` |
| **伤害参数** | `Combat.Data.*` | `HealthDamage` / `PostureDamage`（供 `SetByCaller` GE 传递） |

---

## 4. 五阶段实施里程碑

| 阶段 | 交付范围 | 验收标准 |
| :--- | :--- | :--- |
| **阶段 1（已完成）** | 插件骨架 + `CombatTags` + `UCombatAttributeSet` + `UCombatDamageGameplayEffect` + `UCombatInputConfig` + `UCombatInputResolverComponent` | UE 5.8 编译通过；自动化测试验证同帧优先级仲裁、按住抑制、组合键窗口、生命/架势扣减与破防事件触发 |
| **阶段 2（已完成）** | `UCombatAbilityDefinition`（含校验）+ `DT_ComboDefinitions` / `UCombatAbilityRegistry` / `UCombatComboConfig` + `UCombatComboComponent` + `UCombatGameplayAbility` | 自动化测试验证多分支连招跳转、空中条件门控、预输入缓冲自动触发、闪避/移动取消、破防事件打断、配置校验器 |
| **阶段 3（已完成）** | 技能多轨时间轴运行时执行器 + 8 类内置 `UCombatTimelineTask` + 25 个原版黑魔伤/唐刀重定向动画（含三锚点 `weapon_r` 轨迹）+ `SM_HeiMoShang` 实装 + 防穿模软分离与半平面防过冲 + 木桩实战演示视频 | `PBZCombat.*` 4/4 与 `PlayHeiMoShangArena` 全绿，274 帧实录验收无穿模、无飞剑 |
| **阶段 4（已完成）** | `PBZCombatEditor` 自定义可视化技能时间轴编辑器（`FAssetEditorToolkit` + 3D 预览视口/Manny+黑魔伤/250cm 木桩/判定胶囊与吸附线绘制 + 剪映式多轨拖拽时间轴 + 实时校验与 30 FPS 帧数总览） | 双击 `DA_Ability_*` 打开完整编辑器，`SkillTimelineEditorWorkflow` 与实拍 UI 验收通过 |
| **阶段 5（已完成）** | `PBZCombatEditor` 可视化连招树编辑器（`UEdGraph` 双向同步 `DT_ComboDefinitions`、自动紫色引用节点、循环 A/B 预设、独立全局/反应技能栏、PIE 实时高亮追踪）+ `PBZ Combat Monitor` 独立调试监视面板 | `ComboTreeAndMonitorWorkflow` 与实拍 UI 验收通过（21 正式节点 / 19 紫色引用 / 38 连线 / 5 全局技能，双向直写 DataTable） |
