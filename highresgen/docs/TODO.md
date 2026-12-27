# highresgen 待办清单（TODO）

记录 `highresgen` 高清化工具后续规划与待落地事项。

---

## 1. 双图姿势迁移生成能力（图 A 姿势 + 图 B 外观 → 新高清图）

- **状态**：已完成本地原型实测（2026-12-27），待工程化接入
- **核心路线**：`FLUX.2-Klein 4B (Q4_K_M)`（Apache-2.0，RTX 4060 8 GB 稳跑，单图 512×512 约 16–22 s）+ `BiRefNet`（MIT）按需抠图；详见 [model-product-matrix.md](model-product-matrix.md)（D7 / D5）与 [model-comparison.md](model-comparison.md)（§5.5 / §5.9）
- **实测双档规律**：
  - **高自由重绘档（`denoise = 0.90–1.0`，`EmptyLatent` + 双 `ReferenceLatent`）**：适合图标、头像、独立静态素材（如 `UN44:0:36` 44×44 仰射弩车姿势 ← `SMBAL:2:0` 水平弩车外观），可彻底摆脱极低清原图模糊，同时准确继承姿势角度与高清材质。
  - **严格锁轮廓档（`denoise = 0.70–0.80`，预超分姿势图 `VAEEncode` 初值 + 双 `ReferenceLatent`）**：适合大地图精灵与动画帧（如 `AVWPIKE ← CPKMAN`、地图英雄 `AH* ← CH*`），可实现 1 px 级轮廓锁死，避免帧间闪烁与错位。
- **待办任务**：
  - [ ] **Worker 补齐 `denoise` 与初值潜变量**：改造 `highresgen/realesrgan_mvp/src/seedvr2/vcmi_flux2_refine_worker.py` 中 `FLUX.2-Klein 4B` 分支，支持透传 `denoise` 参数；`denoise < 1.0` 时改用 `VAEEncode(姿势图)` 初值并经 `SplitSigmasDenoise` 截断 `Flux2Scheduler` 的 `sigmas`，同时支持配置是否将姿势图一并注入 `ReferenceLatent`（双 Ref / 仅外观 Ref）。
  - [ ] **Manifest 与后端协议贯通**：在 `Manifest`、`HighResGenerationTypes`、`SeedVr2Backend`、`HighResGenerationWebApi` 透传 `denoise` 与双图模式配置；扩展已有 `referenceImage` 字段支持直接解析 LOD/DEF 帧引用（而不仅限磁盘文件路径）。
  - [ ] **Web 工作台交互入口**：在映射/精修工作台增加「姿势图 + 外观参考图 + 档位预设（高自由重绘 / 严格锁轮廓）+ `denoise` 滑块 + 朝向提示词 + 实时对比 + `BiRefNet` 抠图合底」能力；支持在 `def-pairing` 找不到同姿势清晰源帧时一键转双图 AI 生成。
  - [ ] **多帧动画批量迁移（后续）**：将已验证的同方向 3×3 拼图双图管线（`AH* ← CH*`）接入批处理，采用“先批编 CLIP 卸载、再加载 UNet 采样”的两阶段显存纪律，保障 8 GB 显卡零换页。

---

## 2. 英雄特长弩车图标朝向修正（`UN32` / `UN44` → `SMBAL.DEF:14:2`）

- **状态**：已定位原版自带高清仰射帧，待应用配置
- **背景**：`UN32.DEF` / `UN44.DEF` 中全部 6 个弩车特长帧（`#6`、`#36`、`#54`、`#81`、`#97`、`#118`，像素一致）均为斜右上约 45° 仰射姿势；现行配置映射至水平朝右的 `SMBAL.DEF:2:0`，导致方向不一致。`SMBAL.DEF:14:2`（`SHOOT_UP` 组 14 帧 2）与原图标姿态完全吻合，去阴影主体尺寸 `95×89`。
- **待办任务**：
  - [ ] 批量更新 4 套方案（`Real-ESRGAN`、`ImageSR-2-Flash`、`Optimal`、`SeedVR2`）下 `config/aihd/data/*/Mapping/Hero Specialty Icons/MAPPING.JSON` 的全部 12 条弩车映射（`UN32` / `UN44` × 6 帧），将源帧改为 `DATA/H3SPRITE.LOD|SMBAL.DEF:14:2`，裁剪框更新为 `{"x": 161, "y": 171, "width": 103, "height": 103}`。
  - [ ] 同步检查并更新旧版直连回退配置 `config/highres-un-specialty-frame-mappings.json` 中的 `UN32BALL`（`group: 14, sourceFrame: 2`）。
