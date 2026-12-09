# PBZAction (PhantomZeroAction)

基于 **Unreal Engine 5.8 (C++)** 实现的八套武侠动作地形交互与特殊位移系统架构原型，涵盖**梅花桩跳桩、武侠爬梯、多高度翻墙与蹬墙跑、横向连续跑墙与空中换墙、双向追命锁镰跨隙、刀插陡坡下滑、沙漠滑沙斜坡、平台间双向绳索摆荡**。

所有 59 个 C++ 源码文件均已按模块分层归类并附有**逐行中文注释**，配套 14 项引擎自动化回归测试（覆盖 30/60 FPS 确定性验证）与架构/验收文档。

> **说明**：本仓库为**轻量化代码与演示版**，已排除 `Content/` 二进制美术资产、编译缓存及外部解包目录；保留完整 C++ 源码、配置、离线烘焙/建图/测试脚本、架构文档以及自录 Manny 动作演示录像（`Reference/*.mp4`）。

---

## 核心架构亮点

1. **单一入口与无状态互斥调度（`UTraversalCoordinatorComponent`）**
   - 全部 8 套动作系统作为独立 `UActorComponent` 挂载到角色，组件间零直接耦合、不强转具体角色类。
   - `ActiveOn()` 实时轮询 8 个组件状态作为单一真相源，杜绝布尔锁残留导致的“卡死”故障。
   - HUD 提示（`APBZPlayerHUD::DrawHUD`）与按键触发（`TryInteract`）共用同一条 `QueryInteraction()` 优先级链，保证**屏幕显示什么 `[E]` 提示，按下就只执行对应动作，失败绝不穿透**；侧跑墙状态下支持特例放行凌空换墙。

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
PBZAction/
├── PhantomZeroAction.uproject          # UE 5.8 工程描述文件
├── Config/                             # 引擎与输入默认配置
├── Source/PhantomZeroAction/
│   ├── Core/                           # 角色入口、总协调器、HUD、GameMode、PlayerController
│   ├── Traversal/                      # 8 套完全解耦的地形交互子系统（每套独立目录）
│   │   ├── PlumPole/
│   │   ├── Ladder/
│   │   ├── Wall/
│   │   ├── SideWallRun/
│   │   ├── Gap/
│   │   ├── DownSlide/
│   │   ├── SlopeSlide/
│   │   └── RopeSwing/
│   └── Tests/                          # 10 个自动化测试源文件（14 项引擎回归用例）
├── Tools/                              # Python 离线烘焙/搭场/编码脚本 + TestTraversal.ps1 测试入口
├── Docs/                               # 架构全景、验证记录、资产工作流审查、锁镰专题文档
└── Reference/                          # 自录 Manny 演示录像（*.mp4）
```

---

## 文档与自动化测试

- **架构总览与代码阅读路线**：[Docs/TraversalArchitecture.md](Docs/TraversalArchitecture.md)
- **14 项自动化回归验证记录**：[Docs/TraversalVerification.md](Docs/TraversalVerification.md)
- **资产工作流与可接手性审查**：[Docs/TraversalAuthoringAudit.md](Docs/TraversalAuthoringAudit.md)
- **追命锁镰专题说明**：[Docs/GapTraversal.md](Docs/GapTraversal.md)
- **自动化测试脚本**：[Tools/TestTraversal.ps1](Tools/TestTraversal.ps1)（覆盖全部 8 套系统在 30 / 60 FPS 下的核心路径与异常打断回归）
