# PhantomZeroAction

UE 5.8 单机动作学习工程。Manny 在同一个 `L_TraversalTest` 关卡中使用八套地形动作和六套武器。角色持有一个 AbilitySystemComponent，主模块负责地形、装备和输入接入，PBZCombat 插件提供战斗执行和编辑器工具。

- **先读调用链**　[动作系统交接说明](Docs/ActionIntegration.md) · [Gameplay Tag 归属](Docs/TraversalTags.md)
- **修改战斗**　[战斗插件与编辑器](Docs/CombatPluginDesign.md) · [插件源码](Plugins/PBZCombat/Source)
- **修改穿越**　[地形能力与资产](Docs/TraversalGAS.md) · [地形组件](Source/PhantomZeroAction/Traversal)
- **恢复工程**　Git 管理代码、玩法配置、蓝图及测试地图。动画、模型等本地依赖另行保存，按[恢复步骤](Docs/ActionIntegration.md#恢复工程)准备后再打开地图。
- **回归**　[战斗与编辑器](Tools/TestCombat.ps1) · [穿越与交叉场景](Tools/TestTraversal.ps1)

## 战斗与装备

普通攻击、特殊技和受击反应沿输入意图或事件、连招节点、技能注册表、GAS 能力、时间轴任务执行。修改技能时双击 `DA_Ability_*`，修改连招时双击 `DA_Combo_*`。当前配置包括黑魔伤、炽刃、白影、白山风雷剑、绝影双刃和亡命斩马刀。

| 默认输入 | 行为 |
| --- | --- |
| 左键、右键、左右组合 | 轻击、重击、组合技 |
| Shift、Q、R | 闪避、格挡、武器技能 |
| 1 到 6、Tab | 按槽位选择、轮换武器 |
| E、H | 地形交互、切换狮头 |
| 桩上 Shift、鼠标 | 远跳、桩上攻击或跳出攻击 |

### Manny 收刀与拔刀

[六套武器收拔与换装慢放](Reference/Manny_WeaponTransfers.mp4) · [翻墙落地接重击实机回放](Reference/Wall_ImmediateHeavy.mp4) · [动画资产与手臂混合说明](Docs/ActionIntegration.md#manny-收刀拔刀与换装) · [交叉测试脚本](Tools/TestWeaponTerrain.ps1)

## 地形交互

1. **协调器与能力分工**
   - HUD 与交互键共享 `QueryInteraction`。协调器读取局部状态来选择交互目标，GAS 在激活时检查限制，直接请求和自动触发也要通过检查。
   - 角色允许桩上和侧跑墙等动作在一个能力内继续执行，局部动作不重复申请能力。

2. **多源环境感知与动态分档**
   - **通用地形（翻墙 / 侧跑墙 / 插坡）**：基于 Actor Tag + 多射线实测墙面法线、头顶净空、净高 `Rise`、墙体厚度与落点胶囊净空，自动分档匹配动作。
   - **定点关卡机关（绳索 / 锁镰 / 梯子 / 梅花桩）**：局部锚点组件 + 运行时垂直射线地板校准，兼容任意平台高低差与双向通行。

3. **120 Hz 确定性轨迹驱动与自定义 Motion Warping**
   - 离线 Python 脚本将动作时间线（含变速曲线、跳段、抓/放/取消事件）按 120 Hz 烘焙为轨迹样本表。
   - 运行时冻结动态蒙太奇播速为 `0`，由 C++ 逐帧查表同步 `Montage_SetPosition` 与胶囊体位移，并在空中窗口内按进度 `u` 与 `SmoothStep` 平滑分摊起终点跨度差与高度差、同时保留原动画弧线残差，实现 30/60/120 FPS 下轨迹一致与助跑前段帧动态裁剪。

4. **零滞后道具同步（`TG_PostPhysics` + Tick 依赖链）**
   - 通过 `AddTickPrerequisiteComponent` 建立 `CharacterMovement → 动作组件 → SkeletalMesh → TG_PostPhysics 绳索/锁链` 的严格帧内更新顺序，绳索抓握点与锁镰链条端点在骨骼刷新后读取最新 `hand_r / hand_l` 坐标，实现 `0.00 cm` 手部贴合与脱手后阻尼单摆物理模拟。

---

## 八大地形交互系统一览

| 系统 | 核心源码 | 核心特性 | 演示视频 |
| :--- | :--- | :--- | :--- |
| **1. 梅花桩跳桩** | [`Traversal/PlumPole/`](Source/PhantomZeroAction/Traversal/PlumPole/) | 10 态状态机、方向锥评分选桩、左右支撑脚交替、冲刺跳、`H` 键舞狮头切换 | [PlumPoleCourse_PBZ.mp4](Reference/PlumPoleCourse_PBZ.mp4) |
| **2. 武侠爬梯** | [`Traversal/Ladder/`](Source/PhantomZeroAction/Traversal/Ladder/) | 5 态状态机、6 方位入梯与背面绕杆、梯级均分、极速滑降随时刹停 | [Manny_LadderCourse.mp4](Reference/Manny_LadderCourse.mp4) |
| **3. 翻墙与上跑墙** | [`Traversal/Wall/`](Source/PhantomZeroAction/Traversal/Wall/) | 5 射线 / 7 闸门判定、薄墙跨越 / 2.5m 翻越 / 3.9m 与 7m 蹬墙跑、助跑裁剪 | [Manny_WallTraversal.mp4](Reference/Manny_WallTraversal.mp4) |
| **4. 横向连续跑墙** | [`Traversal/SideWallRun/`](Source/PhantomZeroAction/Traversal/SideWallRun/) | 左/右墙入墙贴合、跑墙途中 `[E]` 凌空跨隙换对面墙、双轴解耦 Warp、`Space` 跳出 | [Manny_SideWallRun.mp4](Reference/Manny_SideWallRun.mp4) |
| **5. 双向追命锁镰** | [`Traversal/Gap/`](Source/PhantomZeroAction/Traversal/Gap/) | 双向缺口跨隙（支持上坡返回 `+80 cm`）、3 段拼接轨迹 Warp、锁链伸缩同步 | [Manny_GapTraversal.mp4](Reference/Manny_GapTraversal.mp4) |
| **6. 刀插陡坡下滑** | [`Traversal/DownSlide/`](Source/PhantomZeroAction/Traversal/DownSlide/) | 6 态状态机、78° 陡坡与裂谷 360° 空翻插 90° 绝壁双路线、双手切单手、刹车火花 | [Manny_DownSlide.mp4](Reference/Manny_DownSlide.mp4) |
| **7. 沙漠滑沙斜坡** | [`Traversal/SlopeSlide/`](Source/PhantomZeroAction/Traversal/SlopeSlide/) | 样条轨道自动入坡、`A/D` 切沙、高速平滑起身冲刺、悬崖口自动腾空空翻着陆 | [Manny_SlopeSlide.mp4](Reference/Manny_SlopeSlide.mp4) |
| **8. 双向绳索摆荡** | [`Traversal/RopeSwing/`](Source/PhantomZeroAction/Traversal/RopeSwing/) | A/B 双向触发、双风格自动交替、两段式弧线 Warp、`TG_PostPhysics` 手锁与单摆 ODE | [Manny_RopeSwing.mp4](Reference/Manny_RopeSwing.mp4) |

---

## 目录结构

```text
PhantomZeroAction/
├── PhantomZeroAction.uproject          # UE 5.8 工程描述文件
├── Config/                             # 引擎与输入默认配置
├── Plugins/PBZCombat/                  # Runtime 与 Editor
├── Content/                            # 地形、战斗、地图与本地依赖
├── Source/PhantomZeroAction/
│   ├── Abilities/                      # 地形 GAS 基类与标签
│   ├── Equipment/                      # 武器请求、校验、配置切换
│   ├── Presentation/                   # 武器挂点、地形表现
│   ├── Core/                           # 角色入口、总协调器、HUD、GameMode、PlayerController
│   ├── Traversal/                      # 8 套地形交互子系统（每套独立目录）
│   │   ├── PlumPole/
│   │   ├── Ladder/
│   │   ├── Wall/
│   │   ├── SideWallRun/
│   │   ├── Gap/
│   │   ├── DownSlide/
│   │   ├── SlopeSlide/
│   │   └── RopeSwing/
│   └── Tests/                          # 实机战斗、地形和交叉场景回归
├── Tools/                              # Python 离线烘焙/搭场/编码脚本 + TestTraversal.ps1 测试入口
├── Docs/                               # 架构全景、验证记录、资产工作流审查、锁镰专题文档
└── Reference/                          # 自录 Manny 演示录像（*.mp4）
```

---

## 文档与自动化测试

- **架构总览与代码阅读路线**：[Docs/TraversalArchitecture.md](Docs/TraversalArchitecture.md)
- **早期穿越回归验证记录**：[Docs/TraversalVerification.md](Docs/TraversalVerification.md)
- **资产工作流与可接手性审查**：[Docs/TraversalAuthoringAudit.md](Docs/TraversalAuthoringAudit.md)
- **追命锁镰专题说明**：[Docs/GapTraversal.md](Docs/GapTraversal.md)
- **自动化测试脚本**：[Tools/TestTraversal.ps1](Tools/TestTraversal.ps1)（覆盖全部 8 套系统在 30 / 60 FPS 下的核心路径与异常打断回归）
