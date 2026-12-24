# 高清图片质量评判标准与通用工具箱

本目录提供 VCMI / `highresgen` 通用的**高清超分与映射替换质量评判工具箱**，拆分为**标准定义**、**分层算法引擎（`algo/`）**与**通用交互对比 UI（`ui/`）**，适用于任意多 AI 模型 X4 横向选型、单模型参数调优，以及“清晰图映射替换后高清 vs 原图直出高清”评比。

---

## 一、核心评判哲学：分层评价 + 红线一票否决

传统的平均分（或单一 PSNR / Laplacian）容易把致命缺陷平均掉（例如：英雄头像背景 95 分、人脸畸变 15 分，平均分仍高达 75 分，但对玩家而言完全不可用）。本标准采用**硬门控 + 分维度加权**：

$$\text{FinalScore}(x) = G_{\text{veto}}(x) \times \sum_{k} w_{c,k} \cdot S_k(x)$$

- **状态分级**：
  - `PASS`：所有红线通过，按综合分排名。
  - `WARN`：触发预警阈值（需在 UI 中人工复核或送 VLM 二次审计），普通预警按超阈值幅度施加平滑递增扣分（`2~12` 分）；**人眼高度敏感项（人脸/五官异常或伪文字/文字条带幻觉）即使仅触发 1 级预警也施加 `-18` 分大权重重扣**。
  - `VETO`：触发不可接受红线，强制降级（普通红线综合分封顶 `35.0`；**人脸畸变或伪文字/乱码条带 2~3 级强红线从严封顶 `20.0`**），不参与最优推荐，必须在人工确认前拦截。

---

## 二、评判维度拆解

### 1. 哪些方面代表“有效提升”
1. **有效高频重建（`detail`）**：同时衡量强轮廓边缘清晰度（`detail_gain`）与**面内中频微纹理 4× 重建增益**（`hf_texture_gain`、`texture_detail_gain`），将真实材质微纹理与“强边缘硬抠 + 面内水彩涂抹发糊”（如双边滤波/保守 ESRGAN）清晰区分开，同时在合理重建区间（~2.0×）饱和以防过度锐化颗粒刷分。
2. **结构保真与轮廓清晰（`structure`）**：回缩到 1× 后与原图的梯度结构相似性（GMSD）和 MS-SSIM 保持高一致，建筑窗格、盔甲线条、符号几何不弯曲。
3. **色彩与明暗一致（`fidelity`）**：CIELAB 色差 $\Delta E$（均值与 95 分位）处于安全范围，无整体发灰、过饱和或色温漂移。
4. **画面洁净度（`cleanliness`）**：平坦区（梯度阈值封顶 `14.0` 以防把石墙/草地误判为平坦区）无颗粒噪点放大（Donoho-Johnstone 鲁棒噪声标准差 `flat_noise_sigma` 低）、强边缘无过锐振铃白边/黑边（`ringing_overshoot` 低）；同时禁止靠“全图涂抹成平色”虚刷洁净度高分。
5. **清晰源图映射的信息跃升**：在保持前景轮廓、质心位置与主色调一致的前提下，获得原图低分辨率无法推导的真实五官/装备细节。

### 2. 哪些属于“不可接受红线”（Veto Rules）
| 红线代码 | 现象 | 检测层 | 敏感度 |
| --- | --- | --- | --- |
| `face_distortion` | 人脸五官不对称、眼神空洞/错位、融化、恐怖斑点，或非人脸区意外长出怪脸 | Layer 3a 人脸 ROI 门控 + Layer 3b VLM（大权重重扣 / VETO 封顶 `20.0`） | **极高（优先）** |
| `text_hallucination` | 把乱石/裂纹/树叶/墙砖/建筑纹饰脑补成类似文字、字母笔画、书法条带或乱码符文，或原图正常文字被画成乱码 | Layer 3b VLM（含局部高分歧放大审计，大权重重扣 / VETO 封顶 `20.0`） | **极高（优先）** |
| `material_hallucination` | 语义材质错乱（如羽毛变皮肤、植被变肉块、建筑窗格融化） | Layer 3b VLM 语义审计 | 高 |
| `mapping_mismatch` | 映射替换后身份/姿态/朝向错位，前景轮廓或色系脱节 | Layer 1 映射对齐指标 + Layer 3b VLM | 高 |
| `alpha_halo` | 透明精灵黑边/白边（Halo）、阴影丢失、轮廓被抠缺 | Layer 1 Alpha 边界变暗/变亮 & IoU | 高 |
| `temporal_flicker` | 多帧动画静止区抖动或运动躯干纹理跳变 | Layer 1 静止区闪烁 + 光流对齐闪烁 | 高 |
| `noise_ringing` | 平坦区重度颗粒噪点、锐化振铃双影 | Layer 1 平坦区噪点比 & 边缘过冲 | 中高 |
| `tile_seam` | 地形平铺边界或大图分块推理出现明显接缝 | Layer 1 跨缝梯度跳变比 | 中高 |

---

## 三、四层算法引擎（`algo/`）

| 层级 | 模块 | 依赖 | 耗时 | 职责 |
| --- | --- | --- | --- | --- |
| **Layer 1** | `metrics_basic.py` | 仅 `numpy + PIL + cv2` | 毫秒级/图 | CIELAB $\Delta E$、GMSD、SSIM、有效细节 vs 平坦噪点/振铃分离、Alpha 黑边与 IoU、映射轮廓对齐、静止+光流闪烁、平铺接缝 |
| **Layer 2** | `metrics_iqa.py` | 可选 `pyiqa` / `lpips` / `torch` | 百毫秒级/图 | DISTS / LPIPS 有参考感知距离、TOPIQ-NR / MUSIQ 无参考清晰度（透明精灵自动裁剪前景贴中性灰底） |
| **Layer 3a** | `face_gate.py` | `cv2`（内置级联检测器） | 毫秒级/图 | 自动定位人脸 ROI，对人脸区域单独执行更严格的 GMSD / Lab $\Delta E$ / 平坦区噪点门控 |
| **Layer 3b** | `vlm_judge.py` | OpenAI 兼容视觉 API（本地或云端） | 秒级/图 | 漏斗式审计高风险图与人脸图，把原图 4× + 多候选图 + 局部放大裁剪拼图送入 VLM 输出结构化红线判定与中文评语 |
| **Layer 4** | `scoring.py` | 标准库 | 微秒级 | 按资产类别（`portrait` / `sprite_anim` / `sprite_static` / `scene_bg` / `ui_icon`）执行红线门控、优缺点总结与跨候选排序 |

所有阈值与分类权重集中维护在 [standards.json](standards.json)，无需修改代码即可微调。

---

## 四、通用交互对比 UI（`ui/`）

与算法层解耦，仅消费统一的 `eval_data.js` / `eval_data.json` 数据契约，支持**任意数量（2~N）候选方案**，不再写死模型名：

- **概览与自动排雷**：各方案综合分、通过/预警/否决统计，一键过滤 `VETO 红线`、`WARN 预警`、`仅人脸`、`仅多帧动画`、`分歧最大`、`未人工复核`。
- **对比舞台**：并排对比 / A-B 卷帘（任选左右方案）/ 原位瞬切（数字键 `0`~`9`）/ 差异热力图 / 同步缩放与平移 / 5 种透明底色 / 多帧动画同步播放与步进 / 盲测模式 / 人脸 ROI 框叠层。
- **质量诊断卡**：每个候选直接展示状态徽章、红线原因、↑ 提升点、↓ 退化点、完整指标表与 VLM 评语。
- **双模式运行**：
  - 直接双击打开输出目录下的 `index.html`（通过 `eval_data.js` 纯离线运行，人工复核保存在 `localStorage` 并支持导出 JSON/CSV）；
  - 或运行 `python -m highresgen.tools.quality_eval.ui.server --dir <report_dir> --port 8790` 启动本地服务，人工复核和红线标签实时持久化到 `review_decisions.json`。

---

## 五、快速使用

```powershell
# 1. 多模型目录横评（任意数量候选）
python -m highresgen.tools.quality_eval.runner `
  --title "HoMM3 X4 多模型评比" `
  --mode multi-model `
  --orig path\to\orig `
  --candidate RealESRGAN=path\to\real `
  --candidate SeedVR2=path\to\seed `
  --candidate ImageSR=path\to\imagesr `
  --output out\eval-report

# 2. 映射替换前后对比（标明映射对照模式，自动启用轮廓/质心/色系对齐门控）
python -m highresgen.tools.quality_eval.runner `
  --title "ImageSR 原图直出 vs 映射后高清" `
  --mode mapping `
  --orig path\to\orig `
  --candidate Direct=path\to\direct `
  --candidate Mapped=path\to\mapped `
  --output out\eval-mapping-report

# 3. 直接对现有 comparison_data.json 跑评测并生成新版 UI
python -m highresgen.tools.quality_eval.runner `
  --from-dataset out\real-vs-seed-x4-compare-20261219\comparison_data.json `
  --output out\eval-real-vs-seed

# 4. 本地大模型 VLM 漏斗审计（默认 --vlm-mode auto：自动检测 D:\AI\local-vlm\vlm_config.json，按需启动 Qwen3-VL-8B 并在结束后释放显存）
python -m highresgen.tools.quality_eval.runner `
  --from-dataset out\real-vs-seed-x4-compare-20261219\comparison_data.json `
  --vlm-mode auto --vlm-limit 20 `
  --output out\eval-with-vlm

# 5. 启动本地对比 UI 服务（支持持久化人工复核结论）
python -m highresgen.tools.quality_eval.ui.server --dir out\eval-real-vs-seed --port 8790
```
