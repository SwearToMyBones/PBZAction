# 动作系统验证记录（14 项全量回归）

> 这里保留重构前的实现与测试记录。当前能力、输入、资产归属和验证方法请读 [GAS 版本交接说明](TraversalGAS.md)。

2026-12-06 · [返回八大系统架构全景](TraversalArchitecture.md) · [全景交互教程 HTML](../Traversal_Tutorial.html) · [首轮原始日志摘录](TraversalAudit.log.txt)

---

## 2026-12-06 最新 14 项全量验证（八大地形交互系统）

在最新关卡 [/Game/Traversal/Maps/L_TraversalTest](../Content/Traversal/Maps/L_TraversalTest.umap) 上，通过 [Tools/TestTraversal.ps1](../Tools/TestTraversal.ps1) 以**独立进程 + 固定步长 60 FPS + NullRHI** 逐一运行全部 **14 项自动化测试**，**14 / 14 全部通过**（完整日志目录：`Saved/Logs/Traversal-20261206-173426-415-60fps`）。同时，全部新增玩法路线（锁镰、插坡双路线、滑沙双路线、绳索摆荡）均在 30 FPS 完整渲染管线下完成逐帧录屏、人工目检与 H.264 压片验证。

| 序号 | 测试名 | 源码 | 60 FPS 结果 | 核心验证范围与实测硬指标 |
|---|---|---|---|---|
| 1 | `Migration` | [TraversalMigrationTest.cpp](../Source/PhantomZeroAction/Tests/TraversalMigrationTest.cpp) | **PASS** | 角色、HUD、关卡与蓝图 CoreRedirects 软引用加载校验 |
| 2 | `LadderInterrupt` | [LadderInterruptProbe.cpp](../Source/PhantomZeroAction/Tests/LadderInterruptProbe.cpp) | **PASS** | 挂梯静止时强制 `Montage_Stop(0)`，验证自动脱梯、恢复移动、解除碰撞忽略与镜头复位 |
| 3 | `PlayCourse` | [PlumPoleCourseTest.cpp](../Source/PhantomZeroAction/Tests/PlumPoleCourseTest.cpp) | **PASS** | 梅花桩上桩、接续跳、站姿、舞狮头双形态切换、桩上攻击与下桩 |
| 4 | `PlayLadder` | [LadderCourseTest.cpp](../Source/PhantomZeroAction/Tests/LadderCourseTest.cpp) | **PASS** | 接梯、快速上下、停留接触、换向、顶底退出 |
| 5 | `ExtendedLadder` | [LadderCourseTest.cpp](../Source/PhantomZeroAction/Tests/LadderCourseTest.cpp) | **PASS** | 超长梯与跨多级快爬循环 |
| 6 | `LadderEntryVariants` | [LadderCourseTest.cpp](../Source/PhantomZeroAction/Tests/LadderCourseTest.cpp) | **PASS** | 6 方位进梯变体、背面绕杆防穿模与挂梯姿态 |
| 7 | `PlayWalls` | [WallCourseTest.cpp](../Source/PhantomZeroAction/Tests/WallCourseTest.cpp) | **PASS** | 14 条翻越与上跑墙路线（`0.05 ~ 4.55 cm` 贴合）+ 梯墙重叠交互优先测试 |
| 8 | `PlaySideWallRun` | [SideWallRunTest.cpp](../Source/PhantomZeroAction/Tests/SideWallRunTest.cpp) | **PASS** | 爬梯上台 → 左墙侧跑 → 途中 `[E]` 凌空换右墙 → `Space` 跳落终点平台 |
| 9 | `PlayGap` | [GapCourseTest.cpp](../Source/PhantomZeroAction/Tests/GapCourseTest.cpp) | **PASS** | 追命锁镰去程（完整收势/落地接跑/缺落面/重复 E/空中停播/动态阻挡）+ 返程 `Gap - Return`（`+80 cm` 稳落原平台 `Z=518.00`） |
| 10 | `PlayDownSlide` | [DownSlideTest.cpp](../Source/PhantomZeroAction/Tests/DownSlideTest.cpp) | **PASS** | 刀插坡 Route 1（78° / 18.51m 陡岩），五阶段全经历，`OneHandFootGap = 0.04 cm` |
| 11 | `PlayDownSlideOpposite` | [DownSlideTest.cpp](../Source/PhantomZeroAction/Tests/DownSlideTest.cpp) | **PASS** | 刀插坡 Route 2（跨 3.5m 裂谷 360° 回旋插 90° / 20.6m 绝壁），`OneHandFootGap = 0.04 cm` |
| 12 | `PlaySlopeSlideRunOut` | [SlopeSlideTest.cpp](../Source/PhantomZeroAction/Tests/SlopeSlideTest.cpp) | **PASS** | 沙漠滑沙 Route A（37m S 弯自动入坡），极速 `1500 cm/s`、`A/D` 切沙、`FootGap = 0.01 cm` |
| 13 | `PlaySlopeSlideCliffLaunch` | [SlopeSlideTest.cpp](../Source/PhantomZeroAction/Tests/SlopeSlideTest.cpp) | **PASS** | 沙漠滑沙 Route B（23m 断崖 5m 跃空前空翻），`PeakLaunchZ = 666.7 cm` 稳落底面 |
| 14 | `PlayRopeSwing` | [RopeSwingTest.cpp](../Source/PhantomZeroAction/Tests/RopeSwingTest.cpp) | **PASS** | 连续双绳 `StyleA + StyleB` 跨隙（含 `+50 cm` 抬升），`GrabFrames = 88`，`MaxGrabGap = 0.00 cm`，摆角 `40.3°` |

---

## 典型工程缺陷复盘（实测定位与修复）

### 案例 1 · 爬梯外部停播导致控制权残留（`LadderInterrupt`）
1. 在隔离测试进程中让角色挂梯静止进入 `Holding`，强制调用 `Montage_Stop(0.f)` 模拟外部打断。
2. 修复前 `ULadderTraversalComponent::TickComponent` 只检查梯子与 `AnimInstance` 是否有效，导致状态停在 `Holding`、持续禁止普通移动且未解除碰撞忽略。
3. **修复**：在 [LadderTraversalComponent.cpp](../Source/PhantomZeroAction/Traversal/Ladder/LadderTraversalComponent.cpp) 中校验本动作创建的 `Montage` 是否仍然 `Montage_IsActive`，失效立即走统一 `Release()` 释放控制权与镜头参数。

### 案例 2 · 滑沙 60 FPS 下 `GroundExiting` 被斜坡底端接缝卡住（`PlaySlopeSlideRunOut`）
1. 在 30 FPS 录屏中 `PlaySlopeSlideRunOut` 一次通过，但在 60 FPS 回归测试中，角色于 `Y = 5186`（斜坡底端接平地处）提前停步，未滑至 `Y > 5300`。
2. **根因**：`GroundExiting` 原先使用 `SetActorLocationAndRotation(..., /*bSweep=*/true)`，30 FPS 单步跨距约 `36 cm` 恰好越过 2 cm 接缝，而 60 FPS 半步跨距 `18 cm` 使胶囊半球面撞上接缝阻挡并静默丢弃后续位移。
3. **修复**：在 [SlopeSlideComponent.cpp](../Source/PhantomZeroAction/Traversal/SlopeSlide/SlopeSlideComponent.cpp#L460-L470) 中改为抬高 `+18 cm` 做胶囊墙体扫掠，仅拦截 `ImpactNormal.Z < 0.45f` 的真竖墙，地面高度由 `TraceSandFloor` 精确贴合。修复后 30 / 60 FPS 均顺利冲出至 `Y = 5866.08, Z = 98.15`。

### 案例 3 · 绳索摆荡 `MaxGrabGap` 滞后与倒立翻滚穿腿（`PlayRopeSwing`）
1. 首轮测试中，`FAutomationLatentCommand::Update()` 在 `TG_PostPhysics` 之前读取 `CurrentGrabWorld`，比当前帧骨骼慢 1 帧导致出现 `10.15 cm` 假性脱手误差；同时 `StyleB` 倒立松手时绳索保留完整正向角速度，在空翻第 175 帧掠过角色腿部。
2. **修复**：在 [RopeSwingActor.cpp](../Source/PhantomZeroAction/Traversal/RopeSwing/RopeSwingActor.cpp) 中于 `BeginGrab()` 立即首帧贴合 `HandMid`，在 `TG_PostPhysics` 完成绳段布局后直接度量第 10 段主绳末端与 `HandMid` 的真实渲染距离（实测 `0.00 cm`）；`ReleaseGrab()` 按牛顿第三定律蹬离反作用力将前冲角速度衰减至 `0.15x` 并平滑插值恢复静息绳长，逐帧复查确认倒立前空翻全程绳腿彻底分离。

---

## 本地一键复跑命令

在工程根目录 PowerShell 中运行：

```powershell
# 1. 增量编译 Editor
& 'D:/ue5/UE_5.8/Engine/Build/BatchFiles/Build.bat' PhantomZeroActionEditor Win64 Development "-Project=$pwd/PhantomZeroAction.uproject" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }

# 2. 全量 14 项独立进程验证（默认 60 FPS）
& ./Tools/TestTraversal.ps1 -Fps 60

# 3. 单独复跑指定用例（示例：绳索摆荡 + 滑沙 + 插坡）
& ./Tools/TestTraversal.ps1 -Fps 60 -Cases PlayRopeSwing,PlaySlopeSlideRunOut,PlaySlopeSlideCliffLaunch,PlayDownSlide,PlayDownSlideOpposite
```

## 验收边界说明

- `TestTraversal.ps1` 使用 `-NullRHI` 固定步长验证逻辑状态机、骨骼贴合距离、落点坐标与控制权释放；视觉穿模、镜头构图与材质光照需配合各系统的 `-*Capture` 录屏命令与压片脚本（`Tools/Encode*.py`）逐帧目检。
- 当前均针对单机静态场景验证；若后续扩展至联网多人同步、动态移动平台或战斗受击强打断，需在此基础上补齐根运动预测与动作版本号校验。
