# 八套地形交互与动作系统的架构全景与学习路线

> 这里保留重构前的实现与测试记录。当前能力、输入、资产归属和验证方法请读 [GAS 版本交接说明](TraversalGAS.md)。

学习前请先读[资产工作流与可接手性审查](TraversalAuthoringAudit.md)。下文记录当前实现，其中部分做法仅适合验证原型。

2026-12-06 · UE 5.8.3 · 单机第三人称训练关（`L_TraversalTest`） · [验证记录](TraversalVerification.md) · [全景交互教程 HTML](../Traversal_Tutorial.html)

> **交互式可视化教程导航**：
> - [Traversal_Tutorial.html](../Traversal_Tutorial.html) — **八大系统总览 + 翻墙 / 侧跑 / 追命锁镰 / 插坡下滑 / 滑沙斜坡 / 绳索摆荡 交互实验室与演示视频**
> - [PlumPole_Tutorial.html](../PlumPole_Tutorial.html) — 梅花桩跳桩与舞狮头双形态独立专题
> - [Ladder_Tutorial.html](../Ladder_Tutorial.html) — 改进后武侠爬梯系统独立专题

---

## 结论与架构总览

本项目已完整组合并验证 **8 套源自《影之刃零》（PBZ）的地形交互与特殊位移系统**：

1. **梅花桩跳桩与舞狮头双形态**（`PlumPoleTraversalComponent` / `PlumPoleActor`）
2. **武侠快爬与滑降爬梯**（`LadderTraversalComponent` / `LadderActor`）
3. **墙体翻越与向上蹬墙跑**（`WallTraversalComponent`）
4. **横向连续跑墙与空中换墙**（`SideWallRunComponent`）
5. **追命锁镰固定缺口跨隙**（`GapTraversalComponent` / `GapTetherComponent` / `GapTraversalPoint` · 详见 [GapTraversal.md](GapTraversal.md)）
6. **刀插陡坡下滑（双路线）**（`DownSlideComponent`）
7. **沙漠滑沙斜坡（顺滑出弯 + 悬崖起跳）**（`SlopeSlideComponent` / `SlopeSlideTrack`）
8. **平台间双向绳索摆荡（双风格 + 实时单摆）**（`RopeSwingComponent` / `RopeSwingActor`）

**核心工程骨架**：所有 8 个组件全部作为 `UActorComponent` 挂在 [APBZPlayerCharacter](../Source/PhantomZeroAction/Core/PBZPlayerCharacter.h) 上，由 [UTraversalCoordinatorComponent](../Source/PhantomZeroAction/Core/TraversalCoordinatorComponent.cpp) 统一管理**当前活动动作互斥（`ActiveOn`）**、**统一 `[E]` 键交互优先级查询（`QueryInteraction` / `TryInteract`）**以及 **HUD 提示渲染（[APBZPlayerHUD](../Source/PhantomZeroAction/Core/PBZPlayerHUD.cpp)）**。各组件均去除了对具体玩家类的强转，保留各自独立的局部状态机与退出清理逻辑。

---

## 一、运行时分层与调用链

| 层次 | 当前实现 | 关键设计要点 |
|---|---|---|
| **玩家输入入口** | [PBZPlayerCharacter.cpp](../Source/PhantomZeroAction/Core/PBZPlayerCharacter.cpp) | 分发移动（`DoMove` 同时喂给 `Ladder` 爬升与 `SlopeSlide` 左右切沙）、`E`（交由协调组件）、`Space`（按当前动作分发 `SideWallRun` / `DownSlide` / `SlopeSlide` 跳离或 `PlumPole` 下桩）、`Shift` 冲刺、`H` 切换舞狮头 |
| **交互调度与互斥** | [TraversalCoordinatorComponent.cpp](../Source/PhantomZeroAction/Core/TraversalCoordinatorComponent.cpp) | `ActiveOn()` 实时轮询 8 个组件状态（避免锁残留）；`QueryInteraction()` 统一供 HUD 与 `[E]` 键调用，保证「屏幕显示什么提示，按 E 就只尝试执行什么动作」 |
| **场景标记物与几何** | `PlumPoleActor`、`LadderActor`、`GapTraversalPoint`、`SlopeSlideTrack`（样条）、`RopeSwingActor`（双锚点 + 12 段物理绳）、Tag 墙体（`TraversalWall` / `SideRunWall` / `DownSlideWall`） | 局部空间锚点 + 运行时射线/落面校验结合；Tag 只负责候选筛选，尺寸、朝向、净空与落面支撑全部实时复检 |
| **离线动作烘焙** | `Tools/Build*Course.py` + `Tools/TraversalTiming.py` | 离线解析 PBZ 导出的 `LGATimeline`（`SkipSection`、分段 Cubic `Rate` 曲线、`Montage` 片段速率、事件标签），按 **120 Hz** 采样骨骼根轨迹与源动画时间 |
| **运行时零速率驱动** | 8 个动作组件各自 `TickComponent` | 将动态 Montage 播放速率设为 `0`，每帧用 `Clock` 查 120 Hz 表同步设置 `Montage_SetPosition(SourceTime)` 与胶囊位移，使动画姿势、事件触发、地形贴合在 30 / 60 / 120 FPS 下完全一致 |
| **实时挂件与物理表现** | `GapTetherComponent`（锁镰链条）、`DownSlideComponent`（钢刀与火花）、`SlopeSlideComponent`（扬沙条纹）、`RopeSwingActor`（`TG_PostPhysics` 手绳锁定 + 阻尼单摆） | 视觉道具在骨骼刷新后读取实时插槽位置（如 `hand_r` / `hand_l` / `ball_l`），实现 `0.00 cm` 级贴合 |

### 运行时交互与调度流图

```mermaid
flowchart TD
    I[玩家输入 WASD / E / Space / Shift] --> C[APBZPlayerCharacter]
    C -->|方向 / 冲刺| P[梅花桩 PlumPole]
    C -->|自动入坡检测 Idle Tick| SL[滑沙斜坡 SlopeSlide]
    C -->|按 E 重新查询| Q[UTraversalCoordinatorComponent]
    H[APBZPlayerHUD] -->|每帧只读查询| Q

    Q -->|侧跑中仅允许换墙| S0[SideWallRun 换墙]
    Q -->|1. 最高优先| L[梯子 Ladder]
    Q -->|2. 其次| S[侧向跑墙 SideWallRun]
    Q -->|3. 其次| D[插坡下滑 DownSlide]
    Q -->|4. 其次| R[绳索摆荡 RopeSwing]
    Q -->|5. 其次| G[追命锁镰 Gap]
    Q -->|6. 最后| W[翻墙 / 上跑墙 Wall]

    C -->|Space 跳离分支| J[SideWallRun / DownSlide / SlopeSlide / PlumPole]

    P & SL & L & S & D & R & G & W --> M[接管胶囊移动 + 0 速率动态 Montage]
    M --> V[TG_PostPhysics 道具与单摆同步]
```

> **两条易混 API 的区别**：
> - `GetActiveAction()` 回答「**此刻是谁拥有角色控制权**」（8 个动作任一活跃即返回对应枚举，否则 `None`）。
> - `QueryInteraction(Anchor)` 回答「**此刻按 E 会触发什么交互以及 E 图标画在哪里**」（非空闲时除 `SideWallRun` 换墙外一律返回 `None`；空闲时按 `Ladder → SideWallRun → DownSlide → RopeSwing → Gap → Wall` 顺序返回首个有效候选）。

---

## 二、训练关 `L_TraversalTest` 区域地图

打开 [/Game/Traversal/Maps/L_TraversalTest](../Content/Traversal/Maps/L_TraversalTest.umap)，8 大系统按分区无遮挡排布在同一训练关中，互不干扰：

| 区域 | Outliner 目录 | 世界坐标范围（cm） | 核心体验内容 | 演示录像 |
|---|---|---|---|---|
| **梅花桩** | `Traversal/PlumPole` | 原点周边 `X ≈ 0, Y ≈ 0` | 多高度梅花桩跳跃、`Shift` 冲刺跳、`H` 切换舞狮头 | [PlumPoleCourse_PBZ.mp4](../Reference/PlumPoleCourse_PBZ.mp4) |
| **爬梯** | `Traversal/Ladder` | `X ≈ 800..1600` | 标准梯 + 超长梯，6 方位上梯、背面绕杆、快速上爬与滑降 | [Manny_LadderCourse.mp4](../Reference/Manny_LadderCourse.mp4) |
| **翻墙与上跑墙** | `Traversal/Wall` | `Y ≈ -1400, X = 0..3900` | 1m 跨越、1.5m/2m/2.5m 翻越、3.9m `UpMid` 与 7m `UpHigh` 蹬墙跑 | [Manny_WallTraversal.mp4](../Reference/Manny_WallTraversal.mp4) |
| **横向跑墙** | `Traversal/SideWallRun` | `X ≈ 2200, Y ≈ 0..1800` | 爬梯上台 → `[E]` 左墙侧跑 → 途中 `[E]` 凌空换右墙 → 跳落终点台 | [Manny_SideWallRun.mp4](../Reference/Manny_SideWallRun.mp4) |
| **追命锁镰** | `Traversal/Gap` | 出生点正后方坡道上方 | 12m 断崖双向固定缺口（去程 `Gap - Crossing` + 返程 `Gap - Return` `+80 cm` 上坡），`[E]` 甩出锁镰往返飞渡 | [Manny_GapTraversal.mp4](../Reference/Manny_GapTraversal.mp4) |
| **插坡下滑 R1** | `Traversal/DownSlide` | `X = 3400, Y = 1100..2950, Z = 1851` | 爬 32 阶梯登顶 → `[E]` 刀插 **78° / 18.51m** 玄武岩陡坡（双手→单手→180°落地） | [Manny_DownSlide.mp4](../Reference/Manny_DownSlide.mp4) |
| **插坡下滑 R2** | `Traversal/DownSlideOpposite` | `X = 4800, Y = 1100..2400, Z = 1751` | 站对面高台 → `[E]` 跨越 **3.5m 裂谷 + 360° 空中回旋** → 插进 **90° / 20.6m** 绝壁 | [Manny_DownSlide_OppositeWall.mp4](../Reference/Manny_DownSlide_OppositeWall.mp4) |
| **滑沙斜坡 A** | `Traversal/SlopeSlide` | `X = -2600, Y = 1100..5866, Z = 1851` | 无需按 E，冲下 **37m S 弯 30° 沙谷**，支持 `A/D` 切沙与高速平滑起身冲刺 | [Manny_SlopeSlide.mp4](../Reference/Manny_SlopeSlide.mp4) |
| **滑沙斜坡 B** | `Traversal/SlopeSlideCliff` | `X = -4200, Y = 1100..5252, Z = 1653` | **23m 30° 悬崖沙坡**，滑至 5m 断崖口自动腾空前空翻着陆 | [Manny_SlopeSlide_CliffLaunch.mp4](../Reference/Manny_SlopeSlide_CliffLaunch.mp4) |
| **绳索摆荡** | `Traversal/RopeSwing` | `Y = -3000, X = -50..3160, Z = 762..812` | 平台 A → 绳索 1（`StyleA`）→ 平台 B → 绳索 2（`StyleB` 倒立前空翻）→ `+50cm` 高台 C，均支持双向回荡 | [Manny_RopeSwing.mp4](../Reference/Manny_RopeSwing.mp4) |

---

## 三、八套系统核心原理与代码阅读入口

### 1. 梅花桩（PlumPole）
- **源码**：[PlumPoleTraversalComponent.cpp](../Source/PhantomZeroAction/Traversal/PlumPole/PlumPoleTraversalComponent.cpp) · [PlumPoleActor.cpp](../Source/PhantomZeroAction/Traversal/PlumPole/PlumPoleActor.cpp)
- **学习重点**：10 态 FSM、方向锥 + 距离评分选桩、左右支撑脚交替、`Land Warp` 落点误差分摊、提前输入缓冲、`H` 键舞狮头变体切换与 Foot IK 隔离。详见 [梅花桩独立教程](../PlumPole_Tutorial.html)。

### 2. 爬梯（Ladder）
- **源码**：[LadderTraversalComponent.cpp](../Source/PhantomZeroAction/Traversal/Ladder/LadderTraversalComponent.cpp) · [LadderActor.cpp](../Source/PhantomZeroAction/Traversal/Ladder/LadderActor.cpp)
- **学习重点**：5 态 FSM（`Ground → Entering → Holding / Climbing → Exiting → Ground`）、局部空间 6 方位进梯与背面绕杆防穿模、剩余梯级均分算法、极速滑降随时刹停，以及外部 Montage 中断安全脱梯恢复。详见 [爬梯独立教程](../Ladder_Tutorial.html)。

### 3. 墙体翻越与向上跑墙（Wall / UpRunning）
- **源码**：[WallTraversalComponent.cpp](../Source/PhantomZeroAction/Traversal/Wall/WallTraversalComponent.cpp) · [BuildWallCourse.py](../Tools/BuildWallCourse.py) · [FitWallContacts.py](../Tools/FitWallContacts.py)
- **高度分段**（按脚底到实测顶面高度，单位 cm）：
  - `80 ~ <150`：`Vault`（薄墙跨越，背面地差 ≤ 8 cm）或 `Low`（低台翻上）
  - `150 ~ <265`：`High`（中墙翻越，225 cm 以上启用蹬墙补高曲线 + 离线手臂 IK 贴合）
  - `265 ~ <480`：`UpMid`（中段向上跑墙 `GA_SpecialMove_UpRunning`）
  - `480 ~ 780`：`UpHigh`（高段 7m 向上跑墙）

### 4. 横向连续跑墙（SideWallRun）
- **源码**：[SideWallRunComponent.cpp](../Source/PhantomZeroAction/Traversal/SideWallRun/SideWallRunComponent.cpp) · [BuildSideWallRunCourse.py](../Tools/BuildSideWallRunCourse.py)
- **学习重点**：4 态 FSM（`Idle / Running / Switching / JumpOut`）。将胶囊运动拆为**沿墙切向、离墙法向、竖直高度**三分量；跑墙途中 `QueryInteraction` 单独开放换墙提示，按 `[E]` 触发 `L_To_R` / `R_To_L` 凌空跨隙换墙并重建目标墙坐标系；按 `Space` 可随时向墙外跳离。

### 5. 追命锁镰固定缺口（Gap）
- **源码**：[GapTraversalComponent.cpp](../Source/PhantomZeroAction/Traversal/Gap/GapTraversalComponent.cpp) · [GapTetherComponent.cpp](../Source/PhantomZeroAction/Traversal/Gap/GapTetherComponent.cpp) · [GapTraversalPoint.h](../Source/PhantomZeroAction/Traversal/Gap/GapTraversalPoint.h)
- **学习重点**：3 段拼接（`Start → Flight 2.2x → End_01 1.2x`）并在拼接处扣除各段首帧偏移，以 `End_01` 约 `0.30s` 的接触根位置为基准对齐 `LandArea` 落面；`GapTetherComponent` 在姿势刷新后连接 Manny 左手与对岸 `GrabPoint` 绘制链条。详见 [GapTraversal.md](GapTraversal.md)。

### 6. 插坡下滑（DownSlide / 刀插坡）
- **源码**：[DownSlideComponent.cpp](../Source/PhantomZeroAction/Traversal/DownSlide/DownSlideComponent.cpp) · [BuildDownSlideCourse.py](../Tools/BuildDownSlideCourse.py)
- **状态机**：`Idle → Entering → TwoHands → Switching → OneHand → Landing → Idle`。
- **关键算法**：
  - **双入口模式**：支持 `CliffEdge`（立于陡坡顶部直接翻入）与 `OppositeWall`（立于对面高台，跨越 3.5m 裂谷并完成 360° 空中回旋插壁）。
  - **严格沿坡面法向约束**：记录坡面顶缘、外法线 `SurfaceNormal`、沿坡向下方向 `DownDir` 与斜度 `SlopeAngleDeg`；通过 `StartWarpDrop = 235 cm` + `StartBiteDrop = 60 cm` 保证举过头顶的右手刀尖完全插在岩面之下而不探出顶缘；`WallStandOff = 45 cm` 让脚掌（实测 `OneHandFootGap = 0.04 cm`）与钢刀紧贴岩壁；最后 `OneHandLength = 500 cm` 自动切换单手姿态并执行 180° 蹬墙落地（支持 `Space` 中途跳离）。
  - **实时道具与火花**：程序化生成短刀（刀身/护手/刀柄）绑定至 `hand_r`，在刀尖插壁处沿切向喷射高温自发光火星条纹。

### 7. 滑沙斜坡（SlopeSlide / 滑沙）
- **源码**：[SlopeSlideComponent.cpp](../Source/PhantomZeroAction/Traversal/SlopeSlide/SlopeSlideComponent.cpp) · [SlopeSlideTrack.cpp](../Source/PhantomZeroAction/Traversal/SlopeSlide/SlopeSlideTrack.cpp) · [BuildSlopeSlideCourse.py](../Tools/BuildSlopeSlideCourse.py)
- **状态机**：`Idle → Entering (GroundEnter/FallEnter) → Sliding (Loop) → GroundExiting / CliffLaunching / JumpingOut → Idle`。
- **关键算法**：
  - **免按 E 自动触发**：`Idle` 状态下自动检测角色靠近 `ASlopeSlideTrack` 样条入口并有下坡趋势即无感滑入。
  - **原版 `DA_SlopeSlide_Common` 物理参数**：初速 `500 cm/s`、加速度 `600 cm/s²`、极速 `1500 cm/s`、居中回正刚度 `1.0`，支持 `A/D` 横向切沙（带身体 Roll 侧倾与 Yaw 偏移）及 `Space` 中途跃出。
  - **原生 30° 姿势减差贴地**：`Hun_HuaSha_Loop` 本身按 30° 斜坡制作，运行时只叠加 `-(ActualSlopeDeg - 30°)` 残差俯仰并实时射线贴地（实测 `FootGap = 0.01 cm`）。
  - **双出口分支**：`RunOut` 路线使用步进安全墙体检测（避免高帧率下被斜坡接缝卡住）顺滑过渡到高速奔跑；`CliffLaunch` 路线在断崖口触发 `Hun_Huasha_End_ToJump` 向上抛射（峰值 `Z = 666.7 cm`）空中翻滚着陆。

### 8. 平台间绳索摆荡（RopeSwing）
- **源码**：[RopeSwingComponent.cpp](../Source/PhantomZeroAction/Traversal/RopeSwing/RopeSwingComponent.cpp) · [RopeSwingActor.cpp](../Source/PhantomZeroAction/Traversal/RopeSwing/RopeSwingActor.cpp) · [BuildRopeSwingCourse.py](../Tools/BuildRopeSwingCourse.py)
- **状态机**：`Idle → Swinging → Idle`（单段完整时间线内按原版 `RopeSwing.Grab` / `RopeSwing.Release` / `Interrupt.Cancel` 三个精准事件驱动）。
- **关键算法**：
  - **双向平台锚点与跨隙变形**：`ARopeSwingActor` 对齐原版 `BP_ASM_RopeSwing_Base` 的 `AnchorA ↔ AnchorB` 双端触发，起荡时自动射线探测目标平台真实高度，将 `StartRootWorld → DestRootWorld` 的水平跨距与高低差（例如 Rope 2 的 `+50 cm` 爬升）平滑映射到动画原始弧线，保留完整下沉与腾空曲线。
  - **双风格动作**：`StyleA`（`Hun_Rope_Swing_1`，`Grab=2.161s / Release=3.263s`）为凌空前荡；`StyleB`（`Hun_Rope_Swing_2`，`Grab=1.862s / Release=2.818s`）为倒立摆荡后空中前空翻。
  - **`TG_PostPhysics` 零误差手绳锁定 + 真实单摆**：抓绳期间 `ARopeSwingActor` 在骨骼更新后将第 10 段主绳末端直接锁定到 `(hand_r + hand_l) * 0.5`（实测 `MaxGrabGap = 0.00 cm`）；触发 `ReleaseGrab()` 时按蹬离反作用力衰减前冲角速度并平滑恢复静息绳长，随后交由阻尼单摆 ODE（`α = -(g/L)·sin(θ) - c·ω`）自然回摆。

---

## 四、与 PBZ 原作数据对照表

| 系统 | 本地可核对的 PBZ 导出资产 | 本工程已精确还原 | 训练工程本地适配 |
|---|---|---|---|
| **梅花桩** | `GA_StandingOnPole`（14 条 `LGATimeline` + `MotionWarping`） | Land 窗口、转向、衔接窗口、狮头 9 条变体 | 选桩锥角/排序权重与胶囊防叠 |
| **爬梯** | `GA_SpecialMove_ClimLadder`（30 条动画 + `Loop_Up_1` 等） | 14 条烘焙片段、Rate 曲线、左右手交替 | 快速上下策略、键盘 E 与剩余梯级均分 |
| **翻墙 / 上跑墙** | `GA_SpecialMove_Mantle` / `UpRunning` | SkipSection、Rate 曲线、取消窗口与多段资源 | 高度分界、2.5m 补高与离线手臂 IK 贴合 |
| **横向跑墙** | `GA_SpecialMove_SideRunning`（含 `L_To_R` / `R_To_L`） | 跳段、Rate 曲线、双墙切换与跳离 | 贴墙偏移、换墙坐标重建与 1.15s 续播 |
| **追命锁镰** | `GapBlocker` 逻辑 + 5 条锁镰地形序列 + 参考视频 | Start / Flight `2.2x` / End_01 `1.2x` 节奏与取消窗 | 链条实例化几何与落面 ContactRoot 对齐 |
| **插坡下滑** | `GA_SpecialMove_DownSliding`（`OneHandLength=500`、`Start_Far_Run`、4 段 `Knife_DownHill`） | 全部 Rate 曲线、Montage Z 缩放 `1.4x`、双手→单手→落地状态机 | `StartWarpDrop=235` 防刀尖探顶、程序化短刀与火星 |
| **滑沙斜坡** | `GA_SpecialMove_SlopeSlide` + `DA_SlopeSlide_Common` + 5 条 `HuaSha` 序列 | `500→1500 cm/s`、`600 cm/s²`、`CenteringStiffness=1.0`、双出口时间线 | `ASlopeSlideTrack` 样条生成、低矮侧坎与步进防卡缝 |
| **绳索摆荡** | `GA_ASM_RopeSwing` + `BP_ASM_RopeSwing_Base` + `Hun_Rope_Swing_1/2/CutOff` | `SkipSection`、Cubic Rate、`Grab`/`Release`/`Cancel` 精准时刻、双端双向开关 | 12 段麻绳视觉、`TG_PostPhysics` 手锁与松手阻尼单摆 |

---

## 五、架构审查结论与渐进优化方向

1. **已落地改进**：
   - 统一 8 套系统的协调互斥与 `[E]` 键查询（`UTraversalCoordinatorComponent`），消除 HUD 与按键优先级分叉。
   - 修复梯子外部中断卡死（`LadderInterrupt` 测试固化）以及滑沙 60 FPS 下斜坡接缝卡住（`GroundExiting` 改用抬高步进墙体检测）。
   - `DownSlide` / `SlopeSlide` / `RopeSwing` 均采用强类型样本结构（`FDownSlideSample` / `FSlopeSlideSample` / `FRopeSwingSample`），替代早期靠 `FVector4` 分量隐式约定源时间的做法。
2. **后续可继续演进的方向**：
   - 将直接 `BindKey(E/H/Shift)` 逐步迁移至 `Enhanced Input`（`IA_Interact` 等），便于手柄与键位重映射。
   - 将 `Wall` / `SideWallRun` / `DownSlide` / `SlopeSlide` / `RopeSwing` 写入角色蓝图的 `Motions` Map 抽离为独立 `UDataAsset`（对齐 `PlumPole` 与 `Ladder`），便于多人协作与角色复用。
   - 抽出公共 120 Hz 采样播放与安全退出基类/工具，统一动作编号防异步回调串扰与 `SideWallRun` 换墙途中的第三方障碍 Sweep 检测。

---

## 六、建议的学习实战练习

1. **交互优先级实战**：打开 [TraversalCoordinatorComponent.cpp](../Source/PhantomZeroAction/Core/TraversalCoordinatorComponent.cpp)，在 `QueryInteraction` 下断点，观察当角色站在梯子、绳索、墙体交界处时 `GetActiveAction()` 与 `QueryInteraction()` 的不同返回值。
2. **120 Hz 双时间轴对比**：对比 [BuildRopeSwingCourse.py](../Tools/BuildRopeSwingCourse.py) 中的 `StyleA` 与 [BuildSlopeSlideCourse.py](../Tools/BuildSlopeSlideCourse.py) 中的 `GroundExit`（含多段 Montage 速率映射），画出「实际播放秒数 → 120 Hz 索引 → `SourceTime`」三轴映射图。
3. **Tick 依赖与零误差贴合**：在 [RopeSwingActor.cpp](../Source/PhantomZeroAction/Traversal/RopeSwing/RopeSwingActor.cpp) 中将 `PrimaryActorTick.TickGroup` 临时从 `TG_PostPhysics` 改为 `TG_PrePhysics`，运行 `PlayRopeSwing` 观察 `MaxGrabGap` 从 `0.00 cm` 飙升到约 `10 cm` 的一帧滞后现象，再改回体会 `TG_PostPhysics` + `AddTickPrerequisiteComponent` 的威力。
4. **帧率无关碰撞排查**：阅读 [SlopeSlideComponent.cpp](../Source/PhantomZeroAction/Traversal/SlopeSlide/SlopeSlideComponent.cpp#L460-L470) 中 `GroundExiting` 的步进墙体检测，理解为何原生 `bSweep = true` 在 30 FPS 恰好跨过斜坡接缝、而在 60 FPS 小步长下会被卡住。
