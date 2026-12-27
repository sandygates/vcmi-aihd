# 高清化（AIHD）模型对比与选型记录

> **全局二维总表**：按「全量已调研/实测模型方案 × 产品 10 大需求方向（D1–D10）× 模型本身擅长方向」汇总的对比与推荐总表见 [model-product-matrix.md](model-product-matrix.md)。后续每次新增模型或方案对比，需同步更新本文档与该总表。

## 1. 概述与测试基准

本文档汇总了 VCMI（《英雄无敌 3》）独立高清资源生成器（`highresgen`）在 2026 年 11 月至 12 月研发过程中，围绕 **X4 图像超分、动画时序一致性、语义精修（AI Refine）、人脸专项修复、前景抠图（AI Matting）、矢量化探索及自动质检（VLM）** 对比、实测与调研过的全部模型、量化结论与最终落地选型。

### 统一本地测试硬件环境

- **GPU**：NVIDIA GeForce RTX 4060 Laptop GPU（8 GB 独显，8188 MiB）
- **CPU**：Intel Core i9-13900HX（24 核 / 32 线程）
- **内存**：32 GB（31.75 GiB）
- **系统与运行时**：Windows、CUDA 12.6、PyTorch 2.9–2.14 / ComfyUI `--lowvram` / ncnn-Vulkan / ONNX Runtime DirectML 1.18.1

### 最终落地选型总览

| 环节 | 最终采用模型 | 协议 | 运行时 | 核心定位 |
| --- | --- | --- | --- | --- |
| **轻量快速超分（内置）** | `Real-ESRGAN x4plus` | BSD-3-Clause | 进程内 ncnn / Vulkan | 速度最快、动画闪烁最少；用于地图英雄、主菜单、法术等级、部分战斗特效及无独显/快速批处理 |
| **平衡主力超分** | `Kandinsky-ImageSR-2.0 Flash (2B Q8_0)` | MIT（VAE: Apache-2.0） | 独立 Python Diffusers + GGUF | 8 GB 显存零溢出，综合评分第 1；用于生物/英雄头像、战斗动画、地图物体、巢穴、宝物、技能/按钮图标等 |
| **大场景与建筑超分** | `SeedVR2-3B INT8` | Apache-2.0 | 独立 Python Worker（DiT + 3D VAE） | 建筑结构与大场景纹理还原度极强；用于城镇背景、城镇建筑、攻城背景/对象、界面面板、野外战场背景 |
| **地形无缝超分（内置）** | `Terrain Seam HD`（`xBRZ` + 细颗粒 + 接缝混合） | GPL-2.0+（VCMI） | 进程内 C++ CPU | 保持原版调色板与平铺无缝边界，消除 AI 对地形块产生重复接缝和色差 |
| **人脸后处理（可选）** | `GFPGANv1.4`（+ `libfacedetection`） | **商用高风险**（主仓库 Apache-2.0 不含第三方 StyleGAN2 NVIDIA 非商用协议与 DFDNet CC BY-NC-SA 4.0） | ONNX Runtime DirectML / CPU | 仅挂接在 Real-ESRGAN 路线用于英雄大头像（65% 融合）；**商用版本需移除/禁用** |
| **局部/轮廓语义精修（主力）** | `FLUX.2-Klein 4B (Q4_K_M)` | **Apache-2.0**（模型 / Qwen3-4B / FLUX.2 VAE 均 Apache-2.0） | 共享 ComfyUI（GPL-3.0）+ GGUF | 默认精修主力：大场景（`TBCSBACK`）与人物头像全能且最快（4 步），无风格漂移 |
| **人物/魔物高精度精修（可商用补充）** | `Qwen-Image-Edit-2511 + Lightning 8s (Q4_K_M)`（备选 `FireRed-Image-Edit-1.1`） | **Apache-2.0** | 共享 ComfyUI（GPL-3.0）+ GGUF | 人物五官、金属头盔与暗黑魔物纹理最锐利，原生支持多图参考；仅用于角色/生物，不用于大风景背景 |
| **双参考轮廓锁定迁移（待替换）** | `Qwen-Image-2.1 Turbo (Q4_K_M)` | **不可商用（`qwen-research` 仅限科研评估）** | 共享 ComfyUI（GPL-3.0）+ GGUF | 地图精灵双图迁移实测曾达 `IoU 0.860`，但受非商用限制且现行 15 项精修配置均未启用；**商用前必须移除，并修正代码中误标为 Apache-2.0 的文案** |
| **前景抠图（AI Matting）** | `BiRefNet`（`portrait` + `general`）+ `SAM 2.1 Hiera-Small` + `Qwen3-VL-8B` | MIT / Apache-2.0 | 进程内 ONNX CPU / `transformers` CPU(0 显存) / 本地 VLM | 轮廓编辑器 7 方案一键抠图（含 `AI 智能优选` 与 `VLM+SAM2 闭环精抠`）与批处理自动流水线 |
| **自动质检审计（VLM）** | `Qwen3-VL-8B-Instruct (Q4_K_M)` | Apache-2.0 | 本地 Vulkan `llama-server.exe` | 按需启停、用完释放显存，对 `quality_eval` 高风险人脸/材质幻觉进行漏斗式语义复核 |

---

## 2. 传统非 AI 缩放与预放大算法对照（5 种）

在早期的直出对比以及 `SeedVR2` 预放大输入对比（大天使 `58×64 → 232×256`、`TwCrPort` 肖像、地形与 UI 边框）中，对比了 5 种传统算法：

| 算法 | 直出表现 | 作为扩散模型（SeedVR2）预放大输入表现 | 落地用途 |
| --- | --- | --- | --- |
| **Nearest（最近邻）** | 严格保留 4×4 像素块，锯齿最重 | 硬方块干扰扩散模型轮廓理解，导致手臂扭曲、头发胡须糊成块 | 仅作对比基准 |
| **Bilinear（双线性）** | 过渡柔和但整体模糊，对比度衰减明显 | 能出正常五官，但线条偏粗软，细节锐度不如 Bicubic / Lanczos | 未采用 |
| **Bicubic（双三次）** | 紧实自然，几乎无振铃 | 与 Lanczos 非常接近，五官、卷发与金属质感稳定 | 备选预放大 |
| **Lanczos（Lanczos-3）** | 连续插值中局部反差和锐度最高，极轻微振铃 | **最优预放大输入**：高频线索保留最充分，重建的卷发、胡须与高光最锐利干净 | **SeedVR2 预放大默认算法**、精修后缩回 |
| **xBRZ** | 不靠 AI 即可平滑阶梯锯齿，色彩和网格绝对忠实，但无法补全真实五官/材质细节 | **不适合喂给扩散模型**：会把像素级卷发/胡须噪点抹成光滑色块，导致 SeedVR2 将大天使头部重建成黑色兜帽/头盔 | **用于 `Terrain Seam HD` 地形基线、透明精灵 4× Alpha 超采重采样** |

---

## 3. 核心 X4 图像超分模型横评

### 3.1 22 套实测方案同口径基准（12 类 HoMM3 素材）

核心选型实验（`out/ai-upscale-selection-20261215`）覆盖 12 类代表性 HoMM3 原版 RGBA 素材：城堡大厅建筑（`216×171`）、大厅建筑列表（`194×168`）、城堡地图外形（`186×154`）、生物巢穴（`79×58`）、金矿（`96×62`）、宝物图标（`44×44`）、英雄大头像（`58×64`）、生物头像-大天使/狮鹫/剑士（`58×64`）、城堡城镇背景（`800×374`）、大天使战斗帧（`80×112`），共 22 套 AI 方案 + 1 套最近邻基准 = **264 张原生 X4 PNG**。

质量分采用原生像素人工复核口径（细节重构 45% + 洁净度 30% + 结构保真 25%）；任一关键图存在不可接受瑕疵即在人工审核中否决整个方案。

#### A. 扩散式超分 / 复原模型（6 套）

| 模型 | 架构 / 量化 | 后端 | 12 图耗时 | 峰值分配显存 | 质量分 | 人工审核 | 协议 | 实测结论 |
| --- | --- | --- | ---: | ---: | ---: | --- | --- | --- |
| **Kandinsky-ImageSR-2.0 (4B Q8_0)** | Kandinsky 5 DiT 4B + FLUX VAE | Diffusers + GGUF | 150.13 s | 7772.8 MB（共享溢 2638 MB） | **93.4**（第 1） | 保留 | MIT | 画质天花板，但 8 GB 独显严重溢共享内存，3200×1496 单图 63.2 s，不适合全量批处理 |
| **Kandinsky-ImageSR-2.0 (4B W4A8)** | Kandinsky 5 DiT 4B (W4A8 ConvRot) + FLUX VAE | Diffusers + comfy_kitchen | 147.33 s | 5895.6 MB（独显 7.29 GB / 共享 142 MB） | **93.0**（第 2） | 保留 | MIT | 画质几乎等同 4B Q8（均值 PSNR 27.65 dB）且基本不溢显存；因 Windows 无 Triton 退回 eager 仍比 Flash 慢 6.7×，仅作静态大图精修备选 |
| **Kandinsky-ImageSR-2.0 Flash (2B Q8_0)** | Kandinsky 5 Flash DiT 2B + FLUX VAE + 小波保色 | Diffusers + GGUF | **21.99 s** | **5329.9 MB**（独显 6.23 GB / 零溢出） | **92.3**（第 3） | **保留（主力）** | MIT | **“质量好且快”第 1、“综合最好”第 1**；大背景 13.7 s、小图 0.56 s；狮鹫/剑士/英雄头像全面胜过 SeedVR2-3B |
| **SeedVR2-3B INT8** | SeedVR2-3B INT8 ConvRot + EMA 3D VAE | ComfyUI / 独立 Worker | 46.73 s | 1890 MB（lowvram） | **90.6** | **保留（主力）** | Apache-2.0 | 单步扩散结构与大场景纹理还原极强；`INT8` 与 `FP16` 肉眼几乎无差异；部分小生物头像（如狮鹫嘴、英雄脸颊斑点）略逊于 Kandinsky |
| **SeedVR2-7B INT8** | SeedVR2-7B INT8 ConvRot + EMA 3D VAE | ComfyUI | 57.59 s | 3488 MB（需 BlockSwap 24/36） | 92.3 | 否决（大天使） | Apache-2.0 | 盔甲厚重感和狮鹫羽毛好于 3B，但在 58×64 极小头盔遮挡脸上更容易脑补出“眼镜框”，且 8 GB 显存吞吐低 |
| **DiffBIR v2.1 Stable** | SwinIR + SD 2.1 IRControlNet（20 步, CFG 1） | 独立 DiffBIR | 1358.99 s | — | 51.4 | 否决（地图城镇） | Apache-2.0 | 耗时高出两个数量级；UI 边框出现假斜纹幻觉、宽长图异常耗时（64–82 s/张）、小头像重绘五官。早期已验证 `10-step` 与 `Stable` 两档并接入过管线，后被单步扩散路线取代 |

#### B. GAN / ESRGAN 家族超分模型（9 套）

| 模型 | 架构 | 后端 | 12 图耗时 | 峰值分配显存 | 质量分 | 人工审核 | 协议 | 实测结论 |
| --- | --- | --- | ---: | ---: | ---: | --- | --- | --- |
| **RealESRGAN x4plus** | ESRGAN RRDBNet | Spandrel / ncnn | 2.58 s | 544.4 MB | 65.5 | **保留（内置主力）** | BSD-3-Clause | 唯一未在 12 图复核中被否决的 GAN；通用均衡、边缘干净、帧间最稳，可内置进程内 Vulkan 运行，无需 Python 环境 |
| **4x-AnimeSharp** | ESRGAN RRDBNet | Spandrel | 2.45 s | 544.4 MB | **70.0** | 否决（地图城镇） | OpenModelDB | GAN 组质量最高、“快且质量好”第 1；线条硬朗，但在地图城镇出现瑕疵，且上游原仓库曾下架 |
| **4x-Remacri** | ESRGAN RRDBNet（`4x_foolhardy_Remacri`） | Spandrel | 2.43 s | 544.4 MB | 69.3 | 否决（大天使） | OpenModelDB | “快且质量好”第 2，材质偏柔和，但小头像五官无法还原 |
| **4x-UltraSharp** | ESRGAN RRDBNet | Spandrel | 2.57 s | 544.4 MB | 67.3 | 否决（大天使） | OpenModelDB | Upscayl 热门锐化模型，纹理锐利但头像结构与过锐问题明显 |
| **RealESRGAN x4plus Anime 6B** | ESRGAN RRDBNet (6 blocks) | Spandrel | 1.17 s | 521.0 MB | 62.5 | 否决（城堡大厅建筑） | BSD-3-Clause | 速度快、适合平涂动漫线稿，但对 H3 预渲染 3D 建筑和极小人脸涂抹成空白色块 |
| **4x-NMKD-Siax 200k** | ESRGAN RRDBNet | Spandrel | 2.45 s | 544.4 MB | 62.2 | 否决（大天使） | OpenModelDB | 纹理克制，适合干净图，但头像表现不及格 |
| **BSRGAN** | ESRGAN RRDBNet | Spandrel | 2.45 s | 544.4 MB | 60.6 | 否决（城堡大厅建筑） | Apache-2.0 | 经典盲超分基线，建筑细节模糊偏涂抹 |
| **RealESRNet x4plus** | ESRGAN RRDBNet (L1 PSNR) | Spandrel | 2.47 s | 544.4 MB | 53.1 | 否决（金矿） | BSD-3-Clause | 去掉 GAN 损失后过于保守偏糊 |
| **Upscayl High Fidelity (4xHFA2k)** | ESRGAN RRDBNet | Spandrel | 2.42 s | 544.4 MB | 53.0 | 否决（城堡大厅建筑） | CC-BY-4.0 | 面向动漫帧训练，H3 建筑纹理失真明显 |

> 注：`HighResAlgorithmCatalog.cpp` 中曾为 Upscayl 生态预留了 `Upscayl Standard`、`4x-UltraMix Balanced`、`Upscayl Digital Art`、`Upscayl Lite` 等扩展槽位，其底层均属同代 ESRGAN/SRVGGNet 家族，选型验证以原权重对照为主。

#### C. 轻量 CNN / 二次元模型（4 套）

| 模型 | 架构 | 后端 | 12 图耗时 | 峰值分配显存 | 质量分 | 人工审核 | 协议 | 实测结论 |
| --- | --- | --- | ---: | ---: | ---: | --- | --- | --- |
| **RealESRGAN General x4v3** | SRVGGNetCompact (~5 MB) | Spandrel | **0.66 s**（最快） | **34.8 MB** | 58.3 | 否决（地图城镇） | BSD-3-Clause | 全场最快、显存极低，但纹理偏软、小建筑失真 |
| **realesr-animevideov3-x4** | SRVGGNetCompact | ncnn / Vulkan | 9.24 s | — | 58.5 | 否决（金矿） | BSD-3-Clause | 轻量动画模型，但对游戏 3D 静态物体表现偏弱 |
| **Real-CUGAN x4 Conservative** | Real-CUGAN Pro（曾试 `se`/`pro`/`nose`） | ncnn / Vulkan | 13.12 s | — | 60.2 | 否决（地图城镇） | MIT | 面向二次元线条，对 H3 复古写实像素图提升有限 |
| **waifu2x**（早期专项实测） | `upconv_7_photo` / `upconv_7_anime` / `cunet` | ncnn / Vulkan | — | — | 未进终选 | 淘汰 | MIT | 早期 `experimental-upscalers` 对比英雄头像 `HPL016RN`，细节恢复与边缘清晰度明显落后于 Real-ESRGAN 及后续扩散模型 |

#### D. Transformer（PSNR / 注意力）模型（4 套）

| 模型 | 架构 | 后端 | 12 图耗时 | 峰值分配显存 | 质量分 | 人工审核 | 协议 | 实测结论 |
| --- | --- | --- | ---: | ---: | ---: | --- | --- | --- |
| **DAT x4** | Dual Aggregation Transformer（96px tile） | Spandrel | 14.79 s | 305.5 MB | 65.5 | 否决（大天使） | Apache-2.0 | Transformer 中得分最高，但仍属 PSNR 路线，无法重建 58×64 缺失五官 |
| **SwinIR-M x4 Classical** | SwinIR（DIV2K + 早期 real-world ONNX） | Spandrel / ONNX | 9.10 s | 326.3 MB | 63.8 | 否决（英雄头像） | Apache-2.0 | 偏保真少幻觉，但画面软、无语义细节补全 |
| **Swin2SR Classical x4** | Swin2SR | Transformers | 9.27 s | 354.7 MB | 63.0 | 否决（大天使） | Apache-2.0 | 与 SwinIR 结论一致，效率与观感均不如扩散与主力 GAN |
| **HAT-L x4** | Hybrid Attention Transformer（96px tile） | Spandrel | 27.83 s | 521.4 MB | 51.8 | 否决（大天使） | Apache-2.0 | 8 GB 下分块开销大、速度慢且在游戏低清图上过平滑 |

#### E. 调研评估但未纳入本地 8 GB 实测的超分候选（10 套）

| 模型 | 状态 | 排除原因 |
| --- | --- | --- |
| **SUPIR** | 显存超限 | 官方减显存模式仍需 12 GB（扩散）+ 16 GB（LLaVA），超出 8 GB 独显 |
| **StableSR** | 显存超限 | 默认链路约需 18 GB，最小 512 瓦片仍需叠加 SD 2.1 + VQGAN + 文本编码器 |
| **CCSR** | 显存/工程成本过高 | 需叠加 SD 2.1 + ControlNet + VAE + 特征提取器并做大量 offload |
| **DiffIR** | 未纳入 | 权重仅通过 Google Drive 分发且依赖独立 BasicSR 环境，性价比不如单步扩散 |
| **Restormer** | 领域不符 | 官方权重面向去噪/去雨/去模糊等同分辨率复原，无官方 X4 超分权重 |
| **StarSRGAN** | 无可用权重 | 仓库指向 WSCG 2023，仅提供训练脚本，无公开预训练推理权重 |
| **4x-RetroAkai / 4x-PixelArt** | 无可核验官方权重 | Upscayl v2.15 模型树及 OpenModelDB/HF 镜像均无对应官方模型 |
| **SR3+ / GhostSR (2026) / HDcube (Venomalia)** | 无可核验对应项目或权重 | 核验无对应 2026 现成 X4 权重或官方仓库，不采信来源不明文件 |

---

### 3.2 三大主力全量 Mod 横向评测（10,640 项未修图）

在 `Real-ESRGAN`、`Kandinsky-ImageSR-2.0 Flash`、`SeedVR2-3B` 均落地后，使用 `highresgen/tools/quality_eval/`（Layer 1 客观指标 + Layer 3a 人脸门控 + Layer 3b `Qwen3-VL-8B` Top 20 审计）对三套完整生成 Mod 的全部未修图（排除 15 张已人工精修图，覆盖 32,775 张 PNG → **10,640 项逻辑条目**）进行了全量横评（`out/eval-real-imagesr-seedvr2-unrefined`）：

| 方案 | 全量均值分 | PASS 通过数（通过率） | WARN 预警 | VETO 红线 | 自动胜出数 | 核心特征 |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| **Real-ESRGAN** | **59.3** | **4,366 (41.0%)** | 3,173 | **3,101** | **3,574** | 动画帧间最稳（静态闪烁 VETO 仅 547 项），小图标与高对比边缘最不容易色偏/跳变 |
| **ImageSR-2.0-Flash** | 53.6 | 3,250 (30.5%) | 3,381 | 4,009 | 767 | 城镇背景均分最高（**88.9** vs SeedVR2 85.6 vs Real 82.4），生物/英雄头像观感自然、色差和振铃红线明显少于 SeedVR2；但单帧独立推理在多帧动画上触发较多闪烁红线（静态 2,262 / 光流 2,249） |
| **SeedVR2-3B** | 52.5 | 3,021 (28.4%) | 3,367 | 4,252 | 872 | 建筑与大场景结构质感极强（大厅列表均分 75.6 最高），但局部色差（1,796 项）与振铃（771 项）红线多于 ImageSR |

> **选型落地意义**：全量客观指标与人工复核共同证明——**不存在单一模型在所有 HoMM3 资产类型上通吃**。这直接促成了 `config/aihd/data/Optimal/category.json` 的混合路由策略（详见第 8 节）。

### 3.3 Kandinsky-ImageSR-2.0 Flash 1999 抖动麻点前置预处理对比（2026-12-23）

针对 `Kandinsky-ImageSR-2.0 Flash` 在 1999 年 256 色抖动素材上容易将微弱 1×1 像素抖动放大成大面积华夫格/蜂窝/鳞片状“麻点图案”的问题（典型如 `AVXSCHL0` 学者长袍、`AVGLZRD0` 蜥蜴巢穴、`AVLDUN20` 沙丘、`CMAGOG`/`CGOG` 战斗生物皮肤），从全量 `AIHD-ImageSR-2-Flash` 自动筛出 9 张典型大面积麻点重灾图 + 2 张锐度回归保护图（`AVLSWTR4` 沼泽棕榈、`HPL016RN` 英雄头像），用 `quality_eval` + 本地 `Qwen3-VL-8B` 全量审计完成两轮参数横评（`out/imagesr2-dedither-eval-20261223`、`out/imagesr2-speckle-decisive-20261223`）：

| 方案 | 1× 预处理 / 参数 | 11 图均分 | `PASS / WARN / VETO` | 自动胜出 | VLM 评为最优 | 实测结论 |
| --- | --- | ---: | :---: | ---: | :---: | --- |
| **`Bilateral1x_s36`（默认落地）** | **1× Alpha 感知 3×3 双边滤波 (`r=1, σc=36, σs=1.0`, 单遍) + `creativity=4`** | **69.3** | **5 / 5 / 1*** | **6** | **8 / 11** | **全场综合最优**：均分较基线 **`+14.6`**，学者长袍与玛戈/哥格全身麻点基本消除，沙丘/蜥蜴巢噪声腰斩且振铃降超 50%，棕榈树叶与英雄五官零糊化（`HPL016RN` GMSD `0.0767 → 0.0753`），单图几乎零额外耗时 |
| `FlatBinomial1x_T40` | 1× 平顶门控二项式 (`T=40`, 单遍) + `c=4` | 59.3 | 3 / 6 / 2 | 0 | 0 / 11 | 10/11 图上平坦区噪声与振铃略逊于 `Bilateral1x_s36` |
| `FlatBinomial1x_T28` | 1× 平顶门控二项式 (`T=28`, 单遍) + `c=4` | 58.1 | 3 / 6 / 2 | 0 | 0 / 11 | 阈值偏弱，生物大腿与沙丘仍有明显网点 |
| `Bilateral1x_s24` | 1× 双边滤波 (`σc=24`, 单遍) + `c=4` | 56.7 | 3 / 5 / 3 | 0 | 0 / 11 | 力度偏弱，重度抖动区域残留明显 |
| *`IS2_Baseline`（原默认）* | *无预处理 + `c=4`* | *54.7* | *2 / 6 / 3* | *0* | *1 / 11* | 沙丘触发噪声超红线 VETO（`9.67`），长袍/生物皮肤大面积华夫格伪影显著 |
| `FlatBinomial2x_T36` | 1× 平顶门控二项式 (`T=36`, 两遍 2-pass) + `c=4` | 52.0 | 2 / 5 / 4 | 1 | 1 / 11 | 极端沙丘/泥屋肉眼最净，但 2-pass 扩至 5×5 导致全员 GMSD 上升、硫磺矿色差压线 VETO（`32.04`）与小怪微细节偏软 |
| *首轮对照：`creativity=7` / `Bilin+c6`* | *调高单步 `creativity` 至 6–7* | *52.8 / 58.9* | *0/7/2 / 3/4/2* | *0* | — | **证实单调 `creativity` 无法消除抖动麻点**，反而引发人脸色差 VETO（`HPL037AL` 45.14）与结构畸变 |

> \*注：`Bilateral1x_s36` 唯一 1 项 VETO 为 `Qwen3-VL-8B` 对 `AVXSCHL0` 全黑兜帽（原图无人脸）的全员误报，其余 10 图均为 **0 VETO**。

#### 3.3.1 2026-12-26 进阶修复：YCbCr 有界色度去杂点 + 亮度/色度解耦双遍去抖动（`AVXKEY30` 等 256 色偏色杂点）

在 `AIHD-ImageSR-2-Flash` 实图核查中发现，以 `AVXKEY30`（蓝帐篷）、`AVXKEY20`（红帐篷）、`AVXKEY40`（棕帐篷）、`AVXKEY60`（白帐篷）为代表的强 256 色偏色量化素材，即使经过原版单遍 RGB 双边滤波（`Bilateral1x_s36`），在 `Kandinsky-ImageSR-2.0 Flash` 放大后仍会出现明显**青/绿/粉彩色麻点与暗面脏斑**。根因有三点：
1. **单遍双边滤波无法去除孤立偏色杂点**：当像素本身为 256 色量化产生的同亮度偏色杂点（如蓝顶中 `[156,96,168]` 粉点、`[41,70,97]` 青点，与周围蓝布距离 `>40`）时，以中心像素为基准的双边权重会把杂点当成“边缘”保护下来；
2. **RGB 耦合滤波对暗区/色度抖动抑制度不足**：单遍中心权重 `1.0` 对 2 像素抖动团块残留 40%+ 振幅，在 `creativity=4`（`t=0.244`）下被扩散模型重新放大为彩色斑块；
3. **宽色度核易误伤高饱和小特征**：第一轮宽色度核（`σC=64–80`）虽然洗净了帐篷，但会将 `AVLSWTR4` 绿叶中的 1px 红花、`ARTIFACT` 火焰剑与 `AVMSULF0` 硫磺矿的 `Lab ΔE p95` 推高 `+2~3` 触发红线。

针对上述机理，在 15 项扩展基准（4 张帐篷 `AVXKEY30/20/40/60` + 6 张经典麻点图 + 5 张锐度与高饱和小细节保护图：`AVLSWTR4`、`HPL016RN`、`AVTCRYS0`、`ARTIFACT`、`AVTGOLD0`）上完成了两轮 11 套方案对比与 `quality_eval` + 本地 `Qwen3-VL-8B` 复核（产物位于 `out/avxkey30-imagesr-clean-20261226/`）：

| 方案 | 1× 预处理 / 参数 | Layer 1 15 图均分 | Layer 1 `PASS/WARN/VETO` | `AVXKEY30` 平坦噪声 / 振铃 | VLM 7 项复核 / 跨品类 7 图回归 | 实测结论 |
| --- | --- | ---: | :---: | :---: | :---: | --- |
| **`Adapt_24_14_c3`（最终默认落地）** | **1× Alpha 感知 YCbCr 三段式（有界色度去杂点 `ΔC∈(12,54]` + 亮度非对称两遍 `σY1=24 → σY2=14, σCY=26, cw=1.0` + 亮度引导色度双边 `σYg=22, σC=36`）+ `creativity=3` (`t=0.2255`)** | — | **跨品类 7 图 `0 VETO`（均分 `74.7`）** | **0.95 / 0.04** (`-34% / -33%`) | 城镇背景 `87.1` / 建筑 `79.2` / 大天使 `69.3` **全面反超旧版**；狮鹫 `70.4`（眼睛与金羽零破坏） | **全品类综合最优**：第 2 遍窄亮度核（`σY2=14`）与 `cw=1.0` 只收低对比暗面抖动，彻底保住狮鹫眼睛/金羽鳞片、英雄头盔浮雕、瓦片与战斗帧微细节，同时清除 `AVXKEY30` 等彩色麻点 |
| `YCC_SafeDual_c3`（强平滑对照） | 同上但两遍等强 `σY=26+26, cw=0.85, σCY=28, σYg=24, σC=38` + `c=3` | 57.3* | **15 图 2 / 13 / 0** | **0.82 / 0.02** (`-43% / -67%`) | 15 图 VLM 3/7 最优；跨品类 7 图均分 `69.0`（0 VETO） | 帐篷/沙丘/泥屋布面最平滑，但在 58×64 狮鹫眼睛与金羽、英雄头盔浮雕与战斗帧小脸上微质感略偏柔 |
| `YCC_SafeDualM_c3` | 加宽至 `σY=28+28, cw=0.80, σC=42` + `c=3` | 54.8* | 1 / 14 / 0 | 0.78 / 0.02 | 15 图 VLM 4/7 最优（蓝/红/白帐篷/玛戈） | 肉眼洁净度极高，但小图细节最软（`CMAGOG` 降至 WARN） |
| `YCC_Safe1P_c3` | 仅 1 遍亮度双边 + 2 遍色度双边 + `c=3` | 68.4 | 7 / 8 / 0 | 1.21 / 0.04 | VLM 0/7 最优；5 项 VETO | 消除了彩色斑点，但暗蓝墙面与沙丘/蜥蜴巢仍残留单色斑驳抖动 |
| *`Current_Bil1x36`（旧默认）* | *1× RGB 双边 (`σc=36`, 单遍) + `c=4`* | *70.7** | *7 / 7 / 1* | *1.43 / 0.06* | *VLM **0/7 最优（5/7 垫底）**；跨品类 7 图均分 `78.7`* | *蓝/红帐篷满布青绿粉麻点、沙丘 GMSD 超红线 VETO；Layer 1 均分偏高系原图 1× 抖动噪点被 4× 锐化后虚刷 `texture_detail_gain`* |
| *消融：`Cur+PostChroma` / `YCC+PostChroma`* | *仅在 4× 后处理加色度双边 (`r=2`)* | *70.6 / 60.4* | *7/7/1 / 7/4/4* | *1.43 / 1.21* | — | **证实 4× 后处理无法消除已被扩散模型生成的彩色麻点**，必须在 1× 进模型前彻底剥离 |

> \*注：原图自带重度 1× 抖动噪点时，Layer 1 `texture_detail_gain` 会把保留并锐化抖动麻点误判为“4× 中频细节增益”，导致旧默认 `Current_Bil1x36` 在 15 图 Layer 1 虚高；但在 **`Qwen3-VL-8B` 视觉复核中，旧默认 0/7 胜出且 5/7 项垫底**。随后在跨品类 7 图 4× 回归（`out/avxkey30-crosscat-regression-20261226/`：`TBCSBACK`、`TBCSHAL2`、`HPL048HR`、`TWCRPORT` 大天使/狮鹫、`CRANGL`、`AVXKEY30`）中发现等强双遍 `YCC_SafeDual_c3` 会轻微柔化 58×64 狮鹫眼睛与金属羽毛，而收窄第 2 遍亮度核的 **`Adapt_24_14_c3`** 兼顾了全品类锐度与帐篷洁净度，经人工复核选定为最终默认方案。
>
> **落地实现**：已将 `deditherBilateral1x` 升级为 `Adapt_24_14` 三段式 Alpha 感知 YCbCr 非对称双遍去抖动（`highresgen/realesrgan_mvp/src/ImageCodec.cpp`），在 `SeedVr2Backend.cpp` 与 `vcmi_kandinsky_sr_worker.py` 中将 Kandinsky 默认 `creativity` 设为 `3`（`t=0.2255`），并在 `MvpStages.cpp` 的 `seedVr2CacheKey` 中将 Kandinsky 缓存版本标识更新为 `:ycc2414c3:` 自动失效旧缓存。

### 3.4 Stable Diffusion 全代际（1.5 / 2.1 / SDXL / 3.5）与主力超分 6 图同口径对比（2026-12-24）

为实证通用 Stable Diffusion 各代模型（在 RTX 4060 8 GB + ComfyUI `--lowvram` 下采用各自推荐精度/量化）用于 HoMM3 4× 高清化时的真实差距，在 6 组跨类别代表素材（`town-bg-castle` 800×374→3200×1496 3 分块余弦羽化、`town-building`、`hero-portrait`、`creature-portrait` 大天使、`creature-portrait-griffin` 狮鹫、`creature-battle-frame` 透明大天使战斗帧）上，将 6 个 SD 版本与三大主力超分同口径接入 `quality_eval` 评测（产物与交互报告位于 `out/sd-version-compare-20261224/`）：

| 模型 | 量化 / 精度与参数 | 6 图耗时 | 峰值显存 | `quality_eval` 均分 | `PASS / WARN / VETO` | 自动胜出 | 实测与目视结论 |
| --- | --- | ---: | ---: | ---: | :---: | ---: | --- |
| **Real-ESRGAN x4plus** | FP16（Spandrel / ncnn） | **2.22 s** | **0.54 GB** | **73.3** | **4 / 2 / 0** | 0 | 速度最快、显存极低、边缘与结构保真极稳；人像皮肤略偏油画光滑 |
| **Kandinsky ImageSR-2.0 Flash** | GGUF `Q8_0` | **17.41 s** | 5.33 GB | **70.8** | **3 / 3 / 0** | 0 | **目视综合最佳**：英雄五官、狮鹫金属羽毛、大天使羽翼、建筑瓦片与全景悬崖均锐利且忠实原画，0 VETO |
| **SeedVR2-3B INT8** | `INT8 ConvRot` + 3D VAE | 34.02 s | 1.89 GB* | **70.2** | **4 / 1 / 1** | **3** | **场景与建筑霸榜**：包揽 `TBCSBACK`（84.3）、`TBCSHAL2`（81.9）、`CRANGL`（83.0）三项胜出；仅狮鹫边缘黑边压线 VETO（25.07） |
| **SD 2.1 (768)** | FP16 (`denoise=0.38`, 25 步) | 124.1 s | 5.14 GB | 62.7 | 2 / 4 / 0 | 1 | 客观分在 SD 家族中最高，主因是低 denoise 下保留原图模糊低频导致反投影偏差小；目视头像/羽毛明显发糊 |
| **SDXL 1.0** | FP16 (`denoise=0.38`, 25 步) | 177.7 s | 7.82 GB | 60.7 | 2 / 4 / 0 | 0 | 8 GB 显存接近满载；肖像与战斗帧仍偏软，建筑窗格与全景村庄小屋开始出现轻微变形 |
| **SD 1.5** | FP16 (`denoise=0.38`, 25 步) | 98.9 s | 4.22 GB | 59.9 | 2 / 4 / 0 | 0 | SD 家族中最快最省显存，但细节重建能力最弱，小图普遍模糊发虚 |
| **SD 3.5 Large** | GGUF `Q4_0` (`denoise=0.40`, 24 步) | 448.7 s | 7.51 GB | 51.5 | 0 / 6 / 0 | 0 | **全场最慢**（比 ImageSR 慢 25×）；在 58×64 极小头像上会把原版马赛克格子当成“像素画”保留下来，大场景则重排房屋并多长松树 |
| **SD 3.5 Medium** | GGUF `Q8_0` (`denoise=0.40`, 24 步) | 257.2 s | 7.45 GB | 51.3 | 0 / 6 / 0 | 0 | **SD 家族内目视质感最好**（英雄人脸、狮鹫羽毛、建筑瓦片最接近高清），但仍明显软于 `ImageSR-2.0`，且全景村庄结构改写严重（`TBCSBACK` 仅 37.5） |
| **SD 3.5 Large Turbo** | GGUF `Q4_0` (`denoise=0.45`, 8 步) | 290.7 s | 7.69 GB | **42.6** | **0 / 5 / 1** | 0 | **全场垫底**：大场景 `TBCSBACK` 出现灾难性语义幻觉——**直接抹掉原版砂岩悬崖与瀑布并凭空画出一座中世纪城堡**；狮鹫黑边超红线 VETO（29.32） |

> **核心结论（永久否决通用 SD 作为超分路线）**：
> 1. **截至 2026-12 无官方 Stable Diffusion 4**；官方最新开源版本为 SD 3.5（Medium / Large / Large Turbo），且 Stability AI Community License 附带商业营收门槛。
> 2. **全部通用 SD 版本（SD 1.5 / 2.1 / SDXL / 3.5）均不适合游戏像素素材 4× 超分**，人工复核已确认以下典型失败模式：
>    - **SD 1.5 / 2.1 / SDXL**：低 `denoise` 下无真正高频重建、观感约等于模糊插值；调高 `denoise` 则迅速改写结构。
>    - **SD 3.5 Medium (`Q8_0`)**：房前凭空多出一堆杂物/围栏，结构被篡改。
>    - **SD 3.5 Large (`Q4_0`)**：房子位置错位、绿坡大量多长树，小头像则保留像素马赛克且耗时慢于 `ImageSR-2.0-Flash` 25×。
>    - **SD 3.5 Large Turbo (`Q4_0`)**：房子连片、整张画面重画（甚至抹掉悬崖瀑布改为城堡），完全不可用。
> 3. **机制根因**：通用文生图模型未经「低清↔高清」成对超分训练，只能靠 `img2img` 加噪重画；SD 3.5 的 Rectified Flow 时间偏移放大了同等 `denoise` 的破坏力，8× VAE 压缩把低清小房子压成 2–3 个潜空间点，配合 T5-XXL 强提示词服从与分块推理（及 Turbo 激进大跨度步进），必然引发移位、连片与脑补添物。即便外挂 ControlNet Tile 也无法在速度、像素级保真与动画稳定性上媲美专用单步扩散超分 **`ImageSR-2.0-Flash`** / **`SeedVR2-3B`** 与 **`Real-ESRGAN`**，后续不再重复探索通用 SD 超分路线。

---

## 4. 视频超分与动画时序一致性对比（4 种路线）

针对 H3 战斗生物动画、大地图动画与魔法特效在逐帧超分时出现的“闪烁/头部随机变形”问题，专项对比了 4 种时序路线：

| 路线 / 模型 | 测试对象 | 实测效果与量化指标 | 结论 |
| --- | --- | --- | --- |
| **BasicVSR++**（`basicvsr_plusplus_reds4.pth`） | 11 组战斗/地图/英雄动画（`out/video-sr-animation-test`） | 基于 REDS 实拍视频训练，对带硬 Alpha 透明边的低清像素精灵边缘泛化弱，细节与边缘清晰度不及主力方案 | 淘汰 |
| **VRT**（`001_VRT_videosr_bi_REDS_6frames.pth`） | 同上调研 | 下载源码与 6 帧权重调研，显存/计算开销大且同样面向自然视频退化 | 淘汰 |
| **Real-ESRGAN + 时序融合（Temporal Fusion）** | 同上 11 组动画 | 帧间抖动降幅极微弱（如 `CANGEL g0` 仅从 `0.242` 降至 `0.237`，降约 2%），性价比低 | 未采用 |
| **SeedVR2-3B 视频模式 + 紧裁剪 + 暗灰底 + 8×→4× 超采** | `CVAMP`（吸血鬼 8 帧）及 `CRANGL`/`CADRGN`/`CZEALT`/`ADVMWIND`/`SP01_` 5 类资产 | 解决 3 大根因：① 用紧裁剪+中性暗底替换全画布 BFS Voronoi 扩边，彻底消除“机械头盔”语义错乱并提速 3–5×；② 开启真视频模式（`b5`/`b9` + `overlap=1` + 强制 `vae_tile=512`），静止区抖动下降 **20%–65%**；③ `8×→4×` 超采解决 VAE 8× 下采样导致的极小双眼粘连（`CVAMP` PSNR `+4.35 dB`，抖动降 **64%**） | **采纳为 SeedVR2 动画管线**（同时识别出 `SP01_` 类稀疏点阵特效需豁免纯暗底或走 Real-ESRGAN） |

---

## 5. 图像生成 / 编辑与局部精修模型（AI Refine）对比

对于极低像素原图导致超分后仍出现局部语义崩坏的场景（如 `TBCSBACK` 远景山脉糊化、`TwCrPort #9` 剑士 6×8 像素头盔遮挡侧脸、或 `AVWPIKE` 地图精灵参考战斗高清帧），先后开展了三轮生成/编辑模型对比。

### 5.1 第一阶段：24 组本地生成与编辑模型普查（枪兵 / 狮鹫 / 天使，`464×512`）

在 `out/model-comparison-three-20261127` 中，于 RTX 4060 8 GB 上对本地可运行的 24 组模型及链式组合进行了完整摸底：

| 模型系列 | 实测模型列表 | 8 GB 可运行性 | 实测结论 |
| --- | --- | --- | --- |
| **SeedVR2（对照）** | `SeedVR2-3B INT8`、`SeedVR2-7B INT8`、`Real-ESRGAN → SeedVR2-3B/7B` | 好（3B 热态 0.96–1.53 s；7B 1.31–2.51 s） | 构图还原度最高；链式先跑 Real-ESRGAN 对 7B 增益有限且增伪影风险 |
| **FLUX.2 / FLUX.3** | `FLUX.2 Klein 4B`（图生图 + `Clean BG` 实验）、`FLUX.2 Klein 9B`、`FLUX.3 Image Klein Q4_K_M`、`Real-ESRGAN → FLUX.2 4B/9B` | 可 | **4B 图生图可通过 `denoise`/局部遮罩平衡保真与修复，入选精修主力**；9B 为高自由度参考生成，易改写布衣为铁甲、改变翅膀；Clean BG 参考式造型漂移更明显 |
| **FLUX.1 系列** | `FLUX.1 dev (Q4_K_M)`、`FLUX.1 schnell (Q4_K_M)`、`FLUX.1 Krea dev (Q4_K_M)`、`FLUX.1 Kontext dev (Q4_K_M)` | 可 | `Krea` 细节较好；`Kontext Q4` 在该低清输入上修复力度偏弱；整体速度与可控性不如 `FLUX.2 Klein 4B` |
| **Qwen-Image 系列** | `Qwen-Image 2.1 Turbo (Q4_K_M)`、`Qwen-Image 2512 (Q2_K)`、`Qwen-Image Edit 2511 (Q2_K)`、`Qwen-Image Edit (Q2_K)` | 可（20B 依赖 offload） | `2.1 Turbo` 单图 `denoise=1` 会重画构图，但**双图参考任务极强**（见 5.2）；`Edit 2511` 可用但重；早期 `Qwen-Image Edit Q2_K` 明显发糊淘汰 |
| **其他开源编辑/文生图** | `Fibo 2.0 Edit Turbo (INT8)`、`LongCat Image (Q4_K_M)`、`LongCat Image Edit (Q4_K_M)`、`Z-Image Turbo (Q4_K_M)`、`SD 3.5 Large (Q4_0)`、`SD 3.5 Large Turbo (Q4_0)`、`HiDream-I1 Full (Q2_K)`、`Kolors (FP16 UNet + ChatGLM3 4-bit)` | 可 | `Z-Image Turbo` 为纯文生图无图像条件；`Fibo 2.0`、`SD 3.5`、`HiDream-I1`、`Kolors` 在直接重绘时轮廓改写幅度过大、一致性不足 |

**同期调研未纳入本地生成的模型（含 2026-12 补充核查）**：
- **显存/内存超限**：
  - `HunyuanImage-3.0-Instruct`（腾讯，~83B 总参 / 13B 激活 MoE，即便社区 NF4 4-bit 仍需 48 GB 显存；且遵循 **Tencent Hunyuan Community License**，**禁止在欧盟/英国/韩国使用与分发**并带 1 亿 MAU 限制，全球商用不友好）。
  - `CogView4-6B`（BF16 约 29 GB，推荐 ≥16 GB 显存且缺现成 ComfyUI int8 加载器）、`MiniMax-H3-Image`（33B DiT + ~25 GB Qwen3-VL-32B 编码器，超出 8 GB + 32 GB 机器上限）、`GLM-Image`（显存远超 8 GB 且无 ComfyUI 原生加载）。
  - *注：此前预判 8 GB 显存难以运行的 `Step1X-Edit v1.1`（Apache-2.0）、`HiDream-E1.1`（MIT）与 `BAGEL-7B-MoT`（Apache-2.0）已于 2026-12-23 通过两阶段编码与 FP8 逐块流式卸载在 RTX 4060 8 GB 上完成真机实测，结论全部记入 [5.3 节](#53-第三阶段局部轮廓遮罩--分块精修与可商用替代横评)。*
- **无可用本地编辑权重**：
  - `Z-Image (6B)`（阿里通义实验室 `Tongyi-MAI`，Apache-2.0）：仅已发布纯文生图 `Z-Image-Turbo`（2026-11-27~28 已实测于 `out/model-comparison-three-20261127`，无原生图像条件）与 `Z-Image` Base；编辑版 `Z-Image-Edit` / `Z-Image-Omni-Base` 核查 HuggingFace 与 ModelScope 均尚未公开发布权重（持续关注）。
  - `Janus-Pro-7B`（DeepSeek，代码 MIT / 权重 DeepSeek Model License 允许商用但带用途限制）：仅支持多模态理解与纯文生图（T2I），**无原生图生图/图像编辑能力**，且离散 VQ 输出分辨率锁死在 `384×384`（细节远不如 `FLUX.2-Klein 4B` / `Qwen-Image-Edit-2511`）；看图质检方面 `384×384` SigLIP 输入也全面弱于当前本地动态高分辨率 `Qwen3-VL-8B`。
  - `ERNIE-Image` / `ERNIE-Image-Turbo`（百度 PaddlePaddle，**Apache-2.0**，8B 单流 DiT + Ministral 3B + FLUX.2 VAE，ModelScope 已有 GGUF/ComfyUI 权重、8 GB 可跑）：强项在文生图排版与多语种文字渲染，但目前**仅发布纯文生图（T2I）版本，尚无原生图像编辑（Edit / Reference）权重**，无法胜任轮廓锁定的语义修补；若后续官方发布 `ERNIE-Image-Edit` 值得优先实测。
  - **仅云端 API（无本地权重）**：`Qwen-Image-2.0`、`Qwen-Image-2.0-Pro`、`Wan2.7-Image`、`Wan2.7-Image-Pro`（均可通过官方/合规云端 API 付费商用，但无法离线内置到本地生成器）。
- **非图像生成/修复类**：`VajraV1`、`SAM 3`、`Florence-2`、`UVDoc`（检测/分割/描述/文档校正）。

### 5.2 第二阶段：双参考图轮廓锁定 + 纹理迁移对比（`AVWPIKE 0:0`）

针对大地图超小精灵（`AVWPIKE 0:0`）希望**严格锁定地图帧轮廓与站位、同时迁移战斗高清帧 `SeedVR2(CPKMAN 2:0)` 的 1999 预渲染 3D 材质**这一任务，以云端 `Nano Banana` 基线（IoU `0.850`）为参照，横向实测 6 组本地模型（`512×512 → 256×256`）：

| 模型配置 | 耗时 | 前景轮廓 IoU ↑ | 实测表现 |
| --- | ---: | ---: | --- |
| 云端基线（Nano Banana） | 云端 | `0.850` | 参考基线 |
| **`Qwen-Image-2.1 Turbo (Q4_K_M)`（原像素作图 1）** | **~29 s（热态）** | **`0.860`** | **唯一精准锁住 `AVWPIKE` 轮廓（上下边距 0 像素误差）并准确还原 1999 3D 光照、棕木枪杆与纹章的本地模型，已集成 Qt 方案** |
| `Qwen-Image-2.1 Turbo`（`SeedVR2(AVWPIKE)` 作图 1） | 28.9 s | `0.827` | 头部略顺滑，但受图 1 影响把棕木枪杆染回灰白锯齿 |
| `Fibo-2.0-Edit-Turbo (INT8 ConvRot)` | 57.8 s | `0.581` | 照搬战斗帧姿势，未能跟随地图帧轮廓 |
| `FLUX.2-Klein 4B` / `9B (Q4_K_M)` | 14 s / 26 s | `0.197` / `0.163` | 站位严重漂移、质感退化为塑料块 |
| `Qwen-Image-Edit-2511 (Q2_K, 16步)` | 347 s | `0.163` | 极慢且直接居中放大战斗帧 |

### 5.3 第三阶段：局部轮廓遮罩 / 分块精修与可商用替代横评（9 模型）

在 `TBCSBACK`（3200×1496 城堡背景山脉双分块精修）和 14 帧 `TwCrPort` 生物头像面部/羽翼局部精修中，首先验证了 **`FLUX.2-Klein 4B (Q4_K_M)`**：
- 对比**整图精修**（缩至 `1536×704`，村庄发糊且前景草地脑补出瀑布/巨石）与**山脉双分块局部 ROI 精修**（2 tiles + 320px 余弦羽化，仅缩小 1.15×），后者完全锁住非遮罩区原生 4× 清晰度，无拼接接缝；
- 在 `TwCrPort #9`（剑士）上，4 步推理（约 15–24 s）彻底消除了小脸“双正眼/护目镜”畸变。

随后为寻找可完全商用（Apache-2.0 / MIT）且兼顾局部精修质量的替代方案，基于 VCMI 现行全部 **15 项精修配置**（`DATA/TBCSBACK` 1 张 + `SPRITES/TWCRPORT` 14 帧；输入为未精修原始 SeedVR2 / ImageSR-2.0-Flash X4 超分图；产物与评测页位于 `E:\VCMI\tmp\refine-model-compare`，含 15 项全量报告 `report/index.html` 与 9 模型 6 项全类别代表集报告 `report-9models/index.html`）完成了 **9 模型同口径真机横评**（采用“先批量编码并释放文本编码器 → 再单载 DiT 采样”的两阶段架构；对官方无 8 GB GGUF 的 `Step1X-Edit v1.1` 与 `BAGEL-7B-MoT`，采用本地流式转 FP8 + 逐块 BF16 流式上卡方案在 RTX 4060 8 GB 上无 OOM 跑通）：

#### （1）15 项全量横评（7 模型，均完成 15/15）

| 模型 | 商用协议 | 步数 / CFG | `quality_eval` 均分 | `PASS / WARN / VETO` | `TBCSBACK` 耗时 | `TWCRPORT` 均耗（中位） | 峰值显存 | 全量实测与目视结论 |
| --- | --- | --- | ---: | :---: | ---: | ---: | ---: | --- |
| *Pre-Refine（未精修基线）* | — | — | *69.4* | *8 / 7 / 0* | — | — | — | 含原图已知伪影/畸变（`quality_eval` 像素反投影偏向未改动像素） |
| **FLUX.2-Klein 4B (Q4_K_M)** | **Apache-2.0** | 4 / 1.0 | **58.5** | **6 / 6 / 3** | **54.5 s** | **15.8 s** (15.4 s) | **5.20 GB** | **S 级（首选默认主力）**：速度最快（比其余快 5–25×）、显存低；**`TBCSBACK` 全场最佳**（彻底消除山坡虫状伪影且完全保留原画写实风格、零幻觉）；14 帧 `TWCRPORT` 全部稳定无崩坏（仅恶魔/魔童质感略光滑） |
| **Qwen-Image-Edit-2511 + Lightning 8s (Q4_K_M)** | **Apache-2.0** | 8 / 1.0 | **57.7** | **5 / 7 / 3** | 222.7 s | 101.4 s (98.8 s) | 6.14 GB | **A+ 级（最佳可商用人物/魔物补充）**：14 帧 `TWCRPORT` 五官、十字军铆钉大桶盔、狮鹫羽毛与暗黑魔物纹理全场顶级，且 `TBCSBACK` 未触发 VETO、`f009` 色差稳于 FireRed；但 `TBCSBACK` 略偏手绘插画风，大场景不如 FLUX.2-Klein |
| **FireRed-Image-Edit-1.1 + Lightning 8s (Q4_K_M)** | **Apache-2.0** | 8 / 1.0 | 54.4 | 4 / 7 / 4 | 220.9 s | 102.8 s (99.9 s) | 6.13 GB | **A+ 级（人物/魔物同级备选）**：14 帧 `TWCRPORT` 极锐利传神，与 `QwenEdit-2511` 难分伯仲；但 `f009` 触发色差 VETO（`36.39`），且 `TBCSBACK` 同样偏插画风 |
| **Step1X-Edit v1.1 (FP8 逐块流式)** | **Apache-2.0** | 28 / 6.0 | 59.3 | 5 / 8 / 2 | 563.8 s | 189.9 s (139.3 s) | **5.30 GB**（肖像 4.00 GB） | **B 级（不建议采用）**：工程上虽可通过两阶段 + FP8 逐块流式在 8 GB 显存跑通（且 `f010` 金属头盔金纹极锐利），但存在**强烈 2D 粗黑描边/卡通化画风漂移**——`TBCSBACK` 砂岩变卡通泥块并带轮廓暗晕（Lab 色差 VETO `29.18`）、`f007` 狮鹫羽毛变黑边金属鳞片、`f038` 法师变 2D 漫画风、`f046` 红魔变灰褐鼠脸；且速度慢于 `FLUX.2-Klein` 9–10× |
| *Qwen-Image-2.1 Turbo (Q4_K_M)* | **不可商用（`qwen-research`）** | 8 / 1.0 | 59.8 | 7 / 5 / 3 | 589.5 s | 55.2 s (54.3 s) | 6.31 GB | **A- 级（确认可淘汰移除）**：`TBCSBACK` 极慢（近 10 分钟）且山坡泥泞杂点未清干净；`TWCRPORT` 表现已全面被 `FLUX.2-Klein 4B` 与 `QwenEdit-2511` 覆盖或超越，无不可替代价值 |
| **LongCat-Image-Edit-Turbo (Q4_K_M)** | **Apache-2.0** | 8 / 1.0 | 56.0 | 6 / 5 / 4 | 171.7 s | 116.8 s (114.8 s) | 4.94 GB | **B- 级（不建议采用）**：`TBCSBACK` 风格忠实但草地偏糊；`TWCRPORT` 出现多帧严重退化（`f042` 娜迦女王面部黑块崩坏、`f007` 狮鹫背景城堡错改为黑尖塔、`f045` 小恶魔变青蛙脸） |
| **OmniGen2 (FP16)** | **Apache-2.0** | 20 / 5.0 | 45.4 | 1 / 8 / 6 | 316.1 s | 153.7 s (153.7 s) | 6.00 GB | **D 级（直接淘汰）**：空间对齐全面失控——`TBCSBACK` 凭空长出房屋与双瀑布（VETO）；`TWCRPORT` 半数以上帧面部缺失/强行放大/错位/黑块（6 项红线 VETO） |

#### （2）9 模型 6 项全类别代表集对照（补充实测 `HiDream-E1.1` 与 `BAGEL-7B-MoT`）

针对推理耗时高达 5–16 分钟/项的超重模型 `HiDream-E1.1`（MIT）与 `BAGEL-7B-MoT`（Apache-2.0），在覆盖全部资产类型的 **6 项代表集**（城堡大场景 `TBCSBACK` + 狮鹫 `f007` + 十字军头盔 `f010` + 飞马女精灵人脸 `f023` + 大法师人脸 `f038` + 魔童恶魔 `f046`）上与其余 7 模型完成同口径评测：

| 模型 | 商用协议 | 步数 / CFG | 6 项均分 | `PASS / WARN / VETO` | `TBCSBACK` 耗时 | 肖像中位耗时 | 峰值显存 | 代表集实测与目视结论 |
| --- | --- | --- | ---: | :---: | ---: | ---: | ---: | --- |
| *FLUX.2-Klein 4B（对照）* | Apache-2.0 | 4 / 1.0 | **53.2** | **2 / 2 / 2** | **54.5 s** | **15.4 s** | 5.20 GB | `TBCSBACK` 无 VETO 全场最佳；肖像全员稳定 |
| *QwenEdit-2511 8s（对照）* | Apache-2.0 | 8 / 1.0 | **53.1** | **2 / 2 / 2** | 222.7 s | 98.8 s | 6.14 GB | 5 张肖像综合最优，`TBCSBACK` 无 VETO |
| *Step1X-Edit v1.1（对照）* | Apache-2.0 | 28 / 6.0 | 53.6 | 2 / 2 / 2 | 563.8 s | 139.3 s | **5.30 GB** | `TBCSBACK` VETO（29.18），多帧 2D 漫画粗描边漂移 |
| **HiDream-E1.1 (Q4_K_M + 4 编码器)** | **MIT** | 20 / Dual 3.0+1.5 | 48.8 | 1 / 3 / 2 | **966.8 s** | **419.4 s** | 6.83 GB | **C 级（淘汰）**：全场最慢（单肖像 7 分钟、大场景 16 分钟，磁盘占 28.5 GB）；**结构保真与人脸稳定性严重不足**——`TBCSBACK` 抹掉瀑布并脑补平滑高山草甸与湖泊村庄（VETO `34.83`）、`f023` 女精灵五官扭曲塌陷、`f007` 狮鹫背景脑补蓝天尖塔（VETO `60.29` / GMSD `0.2435`）；仅 `f038` 法师脸与 `f010` 头盔尚可 |
| **BAGEL-7B-MoT (FP8 逐层流式)** | **Apache-2.0** | 50 / Dual 4.0+2.0 | 44.7 | 1 / 2 / 3 | **830.1 s** | **303.5 s** | 5.18 GB | **D 级（淘汰）**：单肖像 5 分钟、大场景 13.8 分钟，**幻觉与拼接崩坏最严重之一**——`TBCSBACK` 左块凭空画蓝湖删瀑布、右块变黑边火山岩且中缝硬断层（VETO `47.62` + 振铃 `0.3371`）、`f046` 恶魔头变亮黄扁平卡通哥布林（人脸区色差 VETO `45.8`）、`f007` 羽毛变毛绒（VETO `59.49`）、`f038` 胡须发蓝糊化；仅 `f023` 女精灵人脸较自然 |

#### （3）原图自动提色入词与后处理锁色 A/B 实测（狮鹫 `f007` & `f008`）

针对精修后易偏色问题，在普通狮鹫（`TWCRPORT_f007`，1x 原图实为暗橄榄青铜金 `#876C23`/`#503B1E`，而非原手写词里的亮暖琥珀）与皇家狮鹫（`TWCRPORT_f008`，暖石炭灰 `#6A6866` + 浅银灰 `#AFAAA6` + 银白 `#EBEAE4`）上，使用 `FLUX.2-Klein 4B` 与 `Qwen-Image-Edit-2511` 对比了 4 种色彩控制手段（产物位于 `E:\VCMI\tmp\refine-model-compare\griffin_color_ab`）：

| 方案 | `f007` 状态 / 分数（Lab p95） | `f008` 状态 / 分数（Lab p95） | 实测结论 |
| --- | :---: | :---: | --- |
| **FLUX2 Baseline（原手写 Prompt）** | VETO `19.3`（Lab `49.5`） | VETO `21.7`（Lab `38.3`） | 羽毛锐利，但 `f007` 偏暖橙奶油白、`f008` 偏纯白平滑 |
| **FLUX2 + AutoColorPrompt（全像素提色入词）** | VETO `20.7`（Lab `43.5`） | VETO `20.1`（Lab `54.1`） | 证明模型能响应自然语言主色词，但**未过滤阴影暗部**（将 22%–29% 阴影黑/深褐写入 Prompt）会导致 `f008` 白胸被画成“白头黑身海雕” |
| **FLUX2 + AutoColor + Lab65** | VETO `23.7`（Lab `32.6`） | VETO `21.4`（Lab `41.3`） | 拉回大方向色相，但无法完全抵消暗部入词造成的胸羽偏暗 |
| **FLUX2 + AutoColor + Wavelet（`preserveColor`）** | **WARN `50.3`（0 VETO）** | **WARN `48.3`（0 VETO）** | **全场最还原原版**：`f007` 精准恢复暗橄榄青铜金 + 锐利鹰羽，`f008` 恢复银白胸羽 + 深灰翼影，红线 VETO 全部清零 |
| **Qwen2511 + AutoColor + Wavelet** | VETO `23.1`（Lab `32.6`） | VETO `24.4`（Lab `30.3`） | 羽片质感最精细，Lab 色差较基线大降 `12–13`，逼近 `30` 阈值 |

> **提色与保色实操规范**：
> - 从原图自动提取颜色写入 Prompt 时，**必须先剔除低亮度阴影像素（如仅对 `L* > 35` 像素做 Lab K-Means）**，避免将立体阴影/羽缝误当物体固有色；
> - 对“原图色相本身正确、只需去伪影/修材质”的精修（如狮鹫、风景），结合现有 `preserveColor`（Wavelet 低频色彩锁定）可同时保住高频新细节与原版色彩；对“纠错型改色”（如 `f010` 错脸改黑盔）则不可开启 `preserveColor` 或从错误区提色。

> **关键工程教训（已踩坑并验证）**：
> 1. `Qwen-Image-Edit-2511`、`FireRed-Image-Edit-1.1`、`LongCat-Turbo` 在 ComfyUI 中的条件编码节点（`TextEncodeQwenImageEditPlus` / `TextEncodeQwenImageEdit`）内部会将参考图缩放到 ~`1024×1024` 编码 `reference_latents`；若对 `232×256` 小图直接传原生小尺寸 `latent`，会因 4× 分辨率错配导致严重模糊和偏移。必须保持采样 `latent` 与 `reference_latents` 空间尺寸严格一致。
> 2. 20B 模型（`13 GB` GGUF + `9.4 GB` Qwen2.5-VL-7B）在 8 GB 独显 + 32 GB 内存机器上，若同循环交替挂载 CLIP 与 UNet，或存在外部占显存进程（如后台 `llama-server.exe`），会触发 Windows WDDM 共享内存换页（单步退化到 20+ 分钟）。采用**两阶段（先批量编码并彻底释放 CLIP，再加载 UNet 推理）**并在 `cfg=1.0` 时跳过无效负向编码，可将单图稳定压回 ~100 s。
> 3. **Windows `safetensors 0.8.0` 大文件 mmap 崩溃**：在 Windows 上对 >16 GB 的单文件 `.safetensors`（如 `Step1X-Edit` 24.9 GB、`BAGEL` 29.2 GB）调用 `safe_open` / `load_file` 会触发 `torch/storage.py` 访问冲突（access violation）。实测通过纯 Python 顺序文件读取并离线流式转为 FP8 权重（13.0 GB / 15.8 GB），配合逐块 BF16 流式上卡（并设 `TORCHDYNAMO_DISABLE=1` 绕过 Windows 缺失 Triton），即可将 19B `Step1X-Edit` 与 14B `BAGEL` 的峰值显存分别压到 **4.0–5.3 GB** 与 **4.7–5.2 GB**。
> 4. **最终精修选型决策（9 模型横评定案）**：彻底移除非商用的 `Qwen-Image-2.1 Turbo`；`Step1X-Edit v1.1`、`HiDream-E1.1`、`BAGEL-7B-MoT`、`LongCat-Turbo`、`OmniGen2` 均在速度、画风保真或空间一致性上明显弱于现有冠亚军，全部不予纳入；日常与大场景精修默认锁定 **`FLUX.2-Klein 4B`（Apache-2.0）**，人物/魔物高精度局部修补按需可选 **`Qwen-Image-Edit-2511 + Lightning 8s`（Apache-2.0）**。

### 5.4 SD 全代际（1.5 / 2.1 / SDXL / 3.5）作为超分后局部精修评测（狮鹫羽毛 `#7/#8` + 剑士/十字军/天使脸部 `#9/#10/#15/#16`，2026-12-25）

针对“是否可用通用 Stable Diffusion 各代模型（`img2img` `denoise=0.55` + 精确 1× 局部 `contours` 遮罩回贴）作为超分后的局部精修后端”这一问题，基于未精修的 `ImageSR-2-Flash` 4× 输入（含 `Bilateral1x_s36` 去抖动），在 **2 帧狮鹫羽毛**（`#7` 狮鹫、`#8` 皇家狮鹫，均同步对照无锁色 Raw 与 Wavelet `preserveColor` 锁色）与 **4 帧城堡兵种脸部/头盔**（`#9` 剑士、`#10` 十字军、`#15` 天使、`#16` 大天使）上，将 6 个 SD 版本与现行主力 `FLUX.2-Klein 4B` 完成同口径实测与 `quality_eval` 评测（产物与交互报告位于 `out/sd-local-refine-20261225/`，含 `report/index.html`、`contact_griffins_raw_vs_locked.png`、`contact_faces_zoom.png`）：

| 模型 | 协议 | 工作分辨率 / 参数 | 6 图总耗时（单图均值） | 峰值显存 | `quality_eval` 均分 (`PASS/WARN/VETO`) | 狮鹫羽毛 (`#7/#8`) 目视表现 | 脸部/头盔 (`#9/#10/#15/#16`) 目视表现 |
| --- | :---: | --- | ---: | ---: | :---: | --- | --- |
| *Pre-Refine (ImageSR-2-Flash)* | — | 原 4× 未精修输入 | — | — | *73.0 (`5/1/0`)* | 鳞片/麻点皮肤质感明显 | `#9` 歪脸黑线、`#10` 拟人金属嘴、`#15` 僵尸陷颊紫眼、`#16` 泥泞糊眼 |
| **`FLUX.2-Klein 4B (Q4_K_M)`** | **Apache-2.0** | `576×640`, 4 步, CFG 1.0 | 118.5 s（**19.7 s**） | 3.37 GB | 66.5 (`3/3/0`) | **全场第 1**：配合 `preserveColor` 羽片边缘最锐利立体且 0 色偏（Raw 会偏暗绿/偏暖） | **断层第 1（4/4 完美）**：`#9` 自然右侧脸、`#10` 干净中世纪大桶盔、`#15` 圣洁古典天使脸、`#16` 锐利英气大天使侧脸 |
| **SD 3.5 Large Turbo (`Q4_0`)** | Stability Community* | `896×1024`, 8 步, CFG 1.0, `d=0.55` | 121.0 s（20.2 s） | 4.95 GB | 66.2 (`3/3/0`) | **SD 家族羽毛最佳**：`#7/#8` 层叠鹰羽规整立体、逼近 FLUX.2，且 Raw 原生色相已很准 | **脸部明显翻车**：`#10` 残留拟人怪脸、`#15` 变诡异咧嘴方下巴反派笑、`#9/#16` 朝向/眼神失真 |
| **SD 3.5 Medium (`Q8_0`)** | Stability Community* | `896×1024`, 24 步, CFG 4.5, `d=0.55` | 167.9 s（28.0 s） | 4.53 GB | 66.0 (`3/3/0`) | **SD 家族最柔和自然**：`#8` 白羽蓬松写实、`#7` 羽毛柔和自然，Raw 色相忠实 | **SD 家族脸部综合最好但仍明显弱于 FLUX.2**：`#9` 帅气自然、`#10` 尚可；但 `#15` 偏糙且额头乱发、`#16` 眼眶黑糊 |
| **SD 3.5 Large (`Q4_0`)** | Stability Community* | `896×1024`, 24 步, CFG 4.5, `d=0.55` | 418.4 s（69.7 s） | 5.17 GB | 66.8 (`3/3/0`) | `#8` 白羽不错，但 `#7` 羽片偏宽块散乱，且慢 3.5× | `#10` 改画成铁笼孔面罩、`#15` 变漫画方下巴笑、`#16` 眼部糊黑 |
| **SDXL 1.0 (`FP16`)** | OpenRAIL++ | `896×1024`, 25 步, CFG 7.0, `d=0.55` | 96.1 s（16.0 s） | 5.35 GB | 66.8 (`3/3/0`) | `#8` 白羽尚可，`#7` 羽毛偏糊泥泞、缺乏锐利羽边 | 仅 `#15` 较端正（略冷平）；`#9` 留假镜框、`#10` 面罩歪斜、`#16` 眼睛发黑糊化 |
| **SD 1.5 (`FP16`)** | OpenRAIL++ | `576×640`, 25 步, CFG 7.0, `d=0.55` | **25.4 s（4.2 s）** | **2.58 GB** | 66.3 (`3/3/0`) | 最快且能去掉鳞片，但毛羽偏杂乱毛躁、羽片边界不清晰 | `#9` 歪脸黑眼、`#10` 变无眼黑铁块、`#15` 偏女性化、`#16` 糊眼 |
| **SD 2.1 (`768 FP16`)** | OpenRAIL++ | `704×768`, 25 步, CFG 7.0, `d=0.55` | 37.2 s（6.2 s） | 2.95 GB | 67.7 (`3/3/0`) | **最差**：`#7` 翼颈长出漩涡状怪纹、`#8` 偏毛皮非羽片 | **全面翻车**：`#9` 畸变黑脸、`#10` 金属人脸、`#15` 蜡像脸、`#16` 糊眼 |

> \*注：全部 7 模型在局部 `contours` 遮罩 + `#7/#8` Wavelet 锁色约束下均达到 **0 VETO**；`quality_eval` 客观分对未修正原图（`Pre-Refine`）天然偏高，最终胜负以目视审查为准。
>
> **局部精修结论（区分直接超分与高清化后精修）**：
> 1. **高清化后局部精修适用性与生物精修备案**：不同于 §3.4 的 `1× → 4×` 直接超分，对已经 4× 高清化后的图片做局部遮罩精修时，**`SD 3.5 Large Turbo (Q4_0)`、`SD 3.5 Medium (Q8_0)`、`SD 3.5 Large (Q4_0)` 与 `SDXL 1.0 (FP16)` 均具备实用精修能力**。经用户实图目视复核，**`SD 3.5 Large` 系列（尤以 `SD 3.5 Large Turbo Q4_0` 为佳）精修的这批生物头像（`TWCRPORT` `#7` 狮鹫、`#8` 皇家狮鹫、`#9` 剑士、`#10` 十字军、`#15` 天使、`#16` 大天使）整体可用，正式记为“生物局部精修备案”**：
>    - 留档产物路径：`out/sd-local-refine-20261225/candidates/sd35_large_turbo_q4/`、`out/sd-local-refine-20261225/candidates/sd35_large_q4/`（局部遮罩成品）及 `out/sd-local-refine-20261225/griffin_raw_nocolorlock/`（狮鹫未锁色原生输出，原色自然）；
>    - 适用定位：在狮鹫羽毛等材质精修及部分生物肖像上可作为 `FLUX.2-Klein 4B` 的视觉备案/备选路线（`SD 3.5 Medium` 白羽柔和；`SDXL 1.0` 具 OpenRAIL++ 无营收门槛优势），详见产品矩阵 [model-product-matrix.md](model-product-matrix.md)。`SD 1.5` 与 `SD 2.1` 则因畸变与漩涡幻觉不建议采用。
> 2. **默认主力与工程取舍**：日常默认仍锁定 **`FLUX.2-Klein 4B`（Apache-2.0）**（无需额外加载 ~10 GB 的 SD 3.5 + T5-XXL 权重、无 Stability AI 社区营收门槛、且大场景/极小结构纠错最稳定）；`SD 3.5 Large`（含 `Large Turbo`）/ `Medium` / `SDXL 1.0` 保留为高清化后生物/材质局部精修的备案方案，按需启用。
> 3. **纯提示词无遮罩对照验证（`out/sd-prompt-only-refine-20261226/`，2026-12-26）**：去掉局部 `contours` 遮罩与 `preserveColor` 后，全部 6 个 SD 版本及 `FLUX.2-Klein 4B` 在 `denoise=0.55` 下均出现明显的背景城堡扁平化/误伤纹章与剑刃（`quality_eval` 均分从 `66.0–67.7 / 0 VETO` 跌至 `33.1–52.7`，多模型触发 1–5 项 VETO）；将 `SD 3.5 Large Turbo` 降至 `denoise=0.40` 虽可保住 `0 VETO`（均分 `59.4`），但蓝天仍出现菱形网格且脸部/羽毛修不动。**证实无论采用 SD 还是 FLUX.2，高清化后精修都必须配合局部 `contours` 羽化遮罩回贴。**

### 5.5 双图跨帧参考重绘评测（`AVWPIKE 0:0` 轮廓锁定 + `SeedVR2(CPKMAN 2:0)` 质感搬运，7 套模型 / 10 组变体）

针对“大地图低清兵种帧（`AVWPIKE.DEF 0:0`, `64×64`）精确锁死轮廓姿态 + 搬运高清战斗帧（`SeedVR2(CPKMAN 2:0)`）1999 预渲染 3D 质感”的跨视角双图任务，在 RTX 4060 8 GB 上对 7 套模型（含 `FLUX.2-Klein 4B` 低 `denoise`、`FLUX.1-Fill Q4_0 + ACE++ Subject/Local LoRA`、`Ada-RefSR`、`flux-3-image-klein`、`FireRed-1.1 Q4`、`Qwen-Edit-2511 Q4` 与 `Qwen-Image-2.1-Turbo` 基线）统一经 `BiRefNet` 抠图回缩 `256×256` 同口径实测（产物与 `quality_eval` 报告位于 `E:\VCMI\tmp\dual-image-bench\`）：

| 模型与参数变体 | 协议 | 单图耗时 (8 GB) | 前景 IoU ↑ | 实际视觉与结构表现 | 选型结论 |
| --- | :---: | ---: | ---: | --- | --- |
| **`FLUX.2-Klein 4B` (`SeedVR2(AVWPIKE)` + `denoise=0.75` + `ReferenceLatent`)** | **Apache-2.0** | **9.1 s** | **0.918** | **全场综合冠军**：1 像素级锁死 `AVWPIKE` 姿态与斜枪轮廓（bbox `[104,29,249,256]` vs 原图 `[104,28,248,256]`），笔直木枪杆与银色单耳枪头、白袍蓝日徽、蓝黄条纹全部准确无锯齿；`multi-model` 质检 VLM 给 **98 分**（0 畸变）；唯一轻微不足是表面略偏平滑，且相对原始灰枪 `AVWPIKE` 的回投 Lab ΔE 偏高（属预期纠色） | **入选首选（商用安全 + 极速 + 零新依赖）** |
| **`FLUX.2-Klein 4B`（原图 `AVWPIKE` + `denoise=0.65`）** | **Apache-2.0** | 10.8 s | 0.875 | 轮廓紧贴，但直接用近邻放大像素原图做 `latent` 初值会残留枪头与靴底锯齿，明显弱于先过 `SeedVR2(AVWPIKE)` 再精修 | 仅作对比，不推荐直输近邻像素图 |
| **`Qwen-Image-2.1-Turbo`（原图 + `CPKMAN` 基线）** | **非商用 (`qwen-research`)** | 29.0 s | 0.892 | 1999 预渲染 3D 金属/布料旧质感最贴近 `CPKMAN`，`multi-model` 0 VETO（WARN `63.6`）；但不可商用且耗时为 Klein 4B 的 3.2× | 非商用参考基线，**商用禁用** |
| **`FireRed-Image-Edit-1.1 Q4 + Lightning 8s`（`512×512` 匹配 + `denoise=0.80`）** | **Apache-2.0** | 88.4 s | 0.835 | 轮廓干净、长枪笔直无锯齿，但画风偏现代扁平/卡通 3D，缺少 1999 预渲染 3D 质感，且耗时约 Klein 4B 的 10× | 可商用备选，性价比低于 Klein 4B |
| **`FLUX.1-Fill Q4_0 + ACE++ Local / Subject LoRA`**（`1024×512` 并排 Mask 硬锁） | **非商用 (`FLUX.1-dev`)** | 73–177 s | 0.828 / 0.693 | 虽成功搬运 1999 质感，但长枪受 Mask 与参考图锯齿影响出现严重疙瘩断节，头盔护面出现黑块伪影、胸口日徽糊化，且 `Subject LoRA` 人物偏小 | **淘汰**（视觉伪影重 + 慢 + 非商用） |
| **`flux-3-image-klein Q4_K_M`**（`denoise=0.75` / `1.0`） | 待核查 | 14–19 s | 0.738 / 0.168 | `d1.0` 彻底跑飞；`d0.75` 长枪呈严重锯齿状且面部重影 | **淘汰** |
| **`Qwen-Image-Edit-2511 Q4 + Lightning 8s`**（`512×512` 匹配 + `denoise=0.80` / `1.0`） | Apache-2.0 | 115–136 s | 0.643 / 0.169 | 即使修复 `reference_latents` 分辨率匹配，双图注意力仍被更清晰的 `CPKMAN` 吸走姿态，发生明显偏移与长枪锯齿 | **不适合跨视角双图**（仅限单图精修） |
| **`Ada-RefSR`（S3Diff + SD-Turbo + AICG）** | **非商用 (`sd-turbo`)** | 21.1 s *(10.87 GB 溢出)* | 0.971 *(伪高分)* | **典型“高 IoU/PSNR 陷阱”**：即使移出 RAM/DAPE 仍飙至 **10.87 GB** 峰值显存溢出 8 GB 卡；面对 `64×64` 像素精灵与跨视角参考图，AICG 门控几乎拒绝搬运 `CPKMAN` 纹理，直接残留原图马赛克或 `SeedVR2` 灰断枪（VLM 仅 68 分、面部严重畸变） | **淘汰**（无法跨视角迁移 + 显存溢出 + 非商用） |

> **双图跨帧关键发现**：
> - `FLUX.2-Klein 4B` 此前在 `EmptyLatent`（`denoise=1.0`）下 IoU 仅 `0.197`，但改为 **`SeedVR2(AVWPIKE)` 预消除像素锯齿 → `VAEEncode` 初值（`denoise=0.75`）+ 双 `ReferenceLatent`** 后，IoU 一举跃升至 **`0.918`**、单张仅 **`9.1 s`**，在速度、轮廓锁死和商用合规（Apache-2.0）三方面同时全面反超 `Qwen-Image-2.1-Turbo`、`FLUX.1-Fill + ACE++` 与 `Ada-RefSR`。
> - 实测同时暴露 `8B` 量化 VLM 在 6 格小图拼图上偶发标签错位（同一批图在 `multi-model` 与 `mapping` 两次审计中胜出标签波动），以及像素回投指标对“未修改原图”的 `Ada-RefSR` 给出虚假高分——高价值决策必须以“客观指标 + VLM + 实图目视”三方交叉核验为准。

### 5.6 SD 全系列“先高清化后处理”评测（`SeedVR2(AVWPIKE)` + SD 1.5 / 2.1 / XL + IP-Adapter Plus / 3.5，10 组变体）

为验证“先用 `SeedVR2` 高清化 `AVWPIKE 0:0`，再交由 Stable Diffusion 各代际（含 `IP-Adapter Plus` 注入 `SeedVR2(CPKMAN 2:0)` 参考图）做后处理修复”的可行性，在 RTX 4060 8 GB 上对 **SD 1.5 / SD 2.1 (768) / SDXL 1.0 (+ IP-Adapter Plus ViT-H) / SD 3.5 Medium Q8 / SD 3.5 Large-Turbo Q4** 共 10 组变体同口径实测，并与 `FLUX.2-Klein 4B`（`SeedVR2` + `d0.75`）同台经 `BiRefNet` 抠图与 `quality_eval` 对比（产物位于 `E:\VCMI\tmp\dual-image-bench\sd_outputs\` 与 `sd_quality_eval_report\`）：

| 模型与参数变体 | 参考机制 | 耗时 (8 GB) | 前景 IoU ↑ | `quality_eval` 规则分 / 状态 | 实际视觉表现与淘汰根因 |
| --- | --- | ---: | ---: | :---: | --- |
| **对照：`FLUX.2-Klein 4B` (`d=0.75`)** | 原生双 `ReferenceLatent` | **9.1 s** | **0.918** | `27.9` *(VETO 仅因灰枪→棕木枪纠色 Lab ΔE 59.4)* | **全场唯一兼顾轮廓锁死与 1999 质感搬运**：木枪杆笔直、单耳银枪头、白袍蓝日徽、头盔全对 |
| **`SD 1.5` (`img2img d=0.60`)** | 仅 Prompt | 2.7 s | 0.853 | — | 彻底丢失白袍与蓝日徽（改画成蓝铁甲），枪头变形为怪异圆盘 |
| **`SD 1.5 + IP-Adapter Plus` (`d=0.65 / 0.80`)** | CLIP-ViT-H 语义注入 | 2.3–2.8 s | 0.791 / 0.592 | `24.5` (VETO) | `d=0.65` 长枪畸变为**棕色串珠糖葫芦 + 漂浮残缺蓝白斧头**；`d=0.80` 分裂成双武器并丢姿态 |
| **`SD 2.1 (768)` (`img2img d=0.60`)** | 仅 Prompt | 9.3 s | 0.891 | `26.7` (VETO) | 头盔与脸部塌缩为畸形棕色兜帽矮人，长枪仍是灰管 |
| **`SDXL 1.0` (`img2img d=0.60`)** | 仅 Prompt | 83.2 s *(冷启)* | 0.884 | — | 保留了 `SeedVR2` 灰扭曲断枪，丢失白袍/日徽，头盔变绿褐色 |
| **`SDXL 1.0 + IP-Adapter Plus` (`d=0.65 / 0.80`)** | CLIP-ViT-H 语义注入 | 21.7–23.5 s | 0.855 / 0.598 | `27.1` (VETO) | SD 家族中最接近：`IP-Adapter` 带回了白胸蓝日徽与配色，但 `d=0.65` **长枪变金属串珠疙瘩、背后凭空长出灰色方盒、头盔变鸭舌帽**；`d=0.80` **长出双武器（左白法杖 + 右棕串珠棒）**且彻底偏离轮廓 |
| **`SD 3.5 Medium Q8_0` (`d=0.65`)** | 仅 Prompt *(无原生双图)* | 16.1 s | 0.797 | `22.8` (VETO) | SD 中长枪最笔直，但因看不到 `CPKMAN` 参考图，画风直接漂移成现代写实中世纪棉甲兵，丢掉白袍与太阳徽 |
| **`SD 3.5 Large-Turbo Q4_0` (`d=0.65 / 0.75`)** | 仅 Prompt *(无原生双图)* | 13.8 / 9.3 s | 0.827 / 0.623 | `21.0` (VETO) | 同上，`d=0.65` 丢白袍/日徽变成写实棉甲老兵；`d=0.75` 直接丢姿态变成站立摄影卫兵 |

> **SD 先高清化后处理实测定论**：即使前置 `SeedVR2` 消除了低清像素块，**SD 1.5 / 2.1 / XL / 3.5（含 `SD 3.5 Large`、`Medium`、`Large-Turbo`）全代际在跨帧轮廓锁定 + 质感搬运任务上仍全面落后于 `FLUX.2-Klein 4B`**：老代际（1.5/XL）外挂 `IP-Adapter Plus` 因 CLIP 向量无像素级空间对齐，必然引发斜长枪串珠畸变与高 denoise 双武器穿帮；**`SD 3.5 Large` 本体与 `Medium / Large-Turbo` 一样原生不支持多图参考（无 `ReferenceLatent`）**，单图 `img2img` 无法读取 `CPKMAN` 参考图导致角色外观与 1999 3D 风格彻底漂移（第三方虽有 `InstantX/SD3.5-Large-IP-Adapter`，但仍属 `SigLIP` 语义向量注入而非像素级潜空间参考，需额外装节点与编码器、仅支持 `Large`、单图 ~70 s+ 且受 Stability 社区营收限制）。**维持淘汰结论，全部不予纳入 `highresgen` 管线。**

### 5.7 OminiControl（FLUX.1-schnell）双图跨帧评测与 FLUX.1 多参考生态调研（2026-12-26）

为验证基于 Apache-2.0 底座 `FLUX.1-schnell` 的轻量化多条件注入方案 **`OminiControl`**（`Yuanshi/OminiControl`，`subject_512.safetensors` + `experimental/canny.safetensors`）能否替代或超越 `FLUX.2-Klein 4B`，在相同 D7 基准（`AVWPIKE 0:0` 轮廓锁定 + `SeedVR2(CPKMAN 2:0)` 质感搬运）与 RTX 4060 8 GB 下（采用 `flux1-schnell-Q4_K_M.gguf` + diffusers `leaf_level` 逐层卸载，峰值分配显存 `0.77 GB`；全量常驻 `7.23 GB` 在 8 GB WDDM 下会触发共享内存换页）完成了 7 组变体同口径实测，统一经 `BiRefNet` 抠图回缩 `256×256` 并使用 `quality_eval`（`multi-model` 与 `mapping` 双模式）评估（产物位于 `E:\VCMI\tmp\dual-image-bench\outputs\omini_*`、`omini_quality_eval_report\` 与 `omini_quality_eval_mapping_report\`）：

- **许可证核查结果**：
  - `OminiControl` 代码仓库（`Yuanshi9815/OminiControl`）为 **Apache-2.0**，`FLUX.1-schnell` 底座为 **Apache-2.0**；但 HuggingFace 权重仓库 `Yuanshi/OminiControl` **未声明模型权重许可证**（商用合规待确认，记为黄灯 🟡），且 `experimental/canny.safetensors` 官方示例基于非商用的 `FLUX.1-dev` 训练。
  - 同期复核 `Qwen-Image-2.1` 协议，再次确认为 **`qwen-research` 非商用许可**，维持原有红灯淘汰结论。

| 模型与参数变体 | 条件组合 | 单图耗时 (8 GB) | 前景 IoU ↑ | `quality_eval` (`multi` / `mapping`) | 实际视觉与结构表现 | 选型结论 |
| --- | --- | ---: | ---: | :---: | --- | --- |
| **对照：`FLUX.2-Klein 4B` (`SVR d=0.75`)** | 双 `ReferenceLatent` | **9.1 s** | 0.918 | `27.9` (VETO) / **`83.3` (PASS)** | **全场视觉断层第 1**：笔直棕木枪杆、平滑银色单耳枪头、洁白战袍与清晰深蓝太阳徽、1999 3D 质感与 1 px 轮廓锁死兼具 | **维持首选** |
| `FLUX.1-schnell` 无条件对照 (`SVR d=0.75`) | 仅 Prompt | 21.6 s | 0.875 | `24.9` (VETO) / — | 残留方块像素风，长枪锯齿，战袍变为长蓝黄条纹袍且丢白袍/太阳徽 | 对照基线 |
| `OminiControl subject_512`（纯文生图 T2I） | 仅 `subject` (`CPKMAN`) | 45.1 s | **0.302** | `17.6` (VETO) / — | 1999 3D 外观、头盔、白袍日徽与棕木枪还原度不错，但无姿态约束直接照搬 `CPKMAN` 站姿，严重偏离 `AVWPIKE` 轮廓 | **淘汰**（丢姿态） |
| `OminiControl subject_512` (`SVR d=0.75`, `cs=1.0 / 1.3`) | `subject` + `SVR` 初值 | 33.9–34.0 s | 0.885 / 0.881 | `25.5 / 22.9` (VETO) / `77.6` (PASS) | 成功带回 1999 3D 人物与头盔，但斜长枪受 `SVR` 像素台阶影响出现灰金属串珠锯齿，白袍偏灰、日徽略糊；调大 `condition_scale=1.3` 无改善 | 备选对照（`SVR` 初值较保守） |
| `OminiControl subject_512` (`SVR d=0.875`) | `subject` + `SVR` 初值 | 39.3 s | 0.788 | `20.5` (VETO) / — | 枪杆略微回棕但仍有串珠、枪头锯齿，且脚部与手臂偏离轮廓（IoU 跌破 0.80） | 不推荐（轮廓松动） |
| `OminiControl subject_512 + canny`（纯噪声 T2I） | `subject` + `canny(SVR)` | 62.7 s | 0.925 | `26.9` (VETO) / `81.1` (PASS) | 无初值下凭 Canny 即可锁死轮廓并带回 1999 3D 头盔/人物/棕木色；不足是 Canny 把低清斜枪锯齿烘焙成节结与上握把细断口，肩部略有斑驳，耗时慢 `FLUX.2-Klein 4B` **6.9×** | **保留备选（需核许可）** |
| `OminiControl subject_512 + canny` (`SVR d=0.875`) | `subject` + `canny` + `SVR` | 55.0 s | **0.963** | `28.2` (VETO) / `83.1` (PASS) | 轮廓贴合度全场最高（IoU **0.963**）、1999 3D 人物质感较好；不足是斜枪呈灰白金属链节并在左手上方有断口、白袍偏灰，耗时慢 **6.0×** | **保留备选（强锁轮廓，需核许可）** |

> **OminiControl 与 FLUX.1 多参考生态结论**：
> - **`OminiControl`（`FLUX.1-schnell` + `subject_512` / `canny`）列为 D7 备选方案**（用户目视认可其 1999 3D 外观迁移与高轮廓锁定能力，留作后续备选）：首选仍为 `FLUX.2-Klein 4B`（9.1 s、笔直木枪、Apache-2.0 全链路清晰）；若后续需要比 `FLUX.2-Klein 4B` 更强的边缘硬锁定，可优先调用 `subject_512 + canny`（IoU `0.925–0.963`，单图 `55–63 s`），但商用落地前须向作者确认 HF LoRA 权重许可，并注意 `experimental/canny` 原基于非商用 `FLUX.1-dev` 训练（或改用自行基于 `FLUX.1-schnell` 训练的 Canny LoRA）。
> - **同期调研排除的 FLUX.1-dev 多参考框架**：`UNO`、`DreamO`、`USO`、`InstantCharacter` 均以非商用的 **`FLUX.1-dev`**（12B）为底座，存在商用合规红线与 8 GB 显存吞吐瓶颈（同类 `FLUX.1-Fill + ACE++` 已实测长枪断节且耗时 73–177 s），不纳入本地实测与商用管线。

### 5.8 地图树木植被重度抖动素材专项高清化评测（`AVLAUTR0` 等 6 树种，7 方案，2026-12-26）

针对大地图树木障碍物（如 `AVLAUTR0` 秋季树 `64×64`、`AVLAUTR3` 秋季树林 `128×96`、`AVLPNTR0` 松树 `64×64`、`AVLSPTR0` 阔叶树 `64×64`、`AVLSNTR0` 雪松 `64×64`、`AVLSWTR4` 沼泽棕榈林 `128×128`）单棵树冠仅约 20 px、叶片全由 256 色高对比抖动噪点构成导致直出超分普遍出现“亮黄彩灯斑点 / 死黑洞 / 迷彩色块”的痛点，在 RTX 4060 8 GB 上对 **7 套方案**（3 套现行直出基线 + `SeedVR2-3B 8×→4×` + 3 套“不透明树体 Alpha 内缩羽化遮罩 + Wavelet `preserveColor` 锁色 + 半透明阴影原封保留”的生成式精修）完成同口径实测、`quality_eval` 客观评测及 4 强全量 `Qwen3-VL-8B` 语义审计（产物位于 `out/tree-hd-20261226/`，含 `report/`、`report_vlm4/`、`contact_sheet.png`、`zoom_all6.png`）：

| 方案 | 参数与思路 | 6 图耗时 / 单图均值 | 客观均分 (`P/W/V`) | `Alpha IoU` / `Halo` | 4 强 VLM 胜率 (`Qwen3-VL-8B`) | 实际目视表现与结论 |
| --- | --- | ---: | :---: | :---: | :---: | --- |
| `Real-ESRGAN x4plus` | 现行轻量基线 | 极快 | `39.1` (`0/5/1`) | `0.94–0.98` / `0.000` | — | 无亮斑但树冠糊成水彩/迷彩色块，暗部树干与阴影粘连 |
| `ImageSR-2-Flash`（现行 `Optimal`） | 现行 `Bilateral1x_s36` 基线 | 极快 | **`70.2`** (`1/5/0`) | `0.94–0.98` / `0.000` | `0/6` *(92–95)* | 雪松（`AVLSNTR0`）与大尺寸棕榈（`AVLSWTR4`）清晰可用；但 `AVLAUTR0/3`、`AVLPNTR0`、`AVLSPTR0` 出现刺眼亮黄/亮绿斑点（松树呈“圣诞彩灯”效果）与死黑洞 |
| `SeedVR2-3B` | 现行 4× 基线 | 较快 | `65.7` (`1/4/1`) | `0.94–0.98` / `0.000` | — | 油画感高光斑块明显、整体偏暗，松树与秋树同样存在亮斑 |
| `SeedVR2-3B 8×→4×` | 透明 BFS 填充 → 8× 超分 → Lanczos 缩 4× | 473.4 s *(78.9 s)* | `64.7` (`1/4/1`) | `0.94–0.98` / `0.000` | — | **实测淘汰（典型指标伪高分）**：在 `AVLPNTR0` 凭保留马赛克方块拿到唯一客观 `PASS 78.5`，实际画面残留方块像素块、`AVLAUTR0` 树干底部出红蓝伪影、`AVLAUTR3` 左侧出横向拖影，且耗时偏长 |
| **`ImageSR + FLUX.2-Klein 4B`（推荐首选）** | **`ReferenceLatent` 4 步 `768` + 树体 `α=255` 内缩 2 px 羽化遮罩 + Wavelet 锁色 + 阴影直通** | **183.6 s（30.6 s）**<br>峰显存 3.72 GB | `28.2` (`0/1/5`)* | `0.94–0.98` / `0.000` | **`6/6` 全胜**<br>*(98–100，0 幻觉)* | **全场视觉断层第 1**：彻底洗净 `AVLAUTR0/3`、`AVLPNTR0`、`AVLSPTR0` 的彩灯斑点与死黑洞，重建出细腻连贯的落叶簇与层叠针叶松枝；精准锁死轮廓、树干与半透明阴影且零人脸/材质幻觉；仅 `AVLSWTR4` 在 `768` 分辨率下微反差略柔于原图与 SD3.5 Turbo |
| `ImageSR + SD 3.5 Large Turbo` | `img2img d=0.50` 8 步 `1024` + 同遮罩/锁色 | 358.1 s *(稳态 ~22.7 s)*<br>峰显存 4.87 GB | `32.2` (`0/1/5`)* | `0.94–0.98` / `0.000` | `0/6` *(88–92)* | **大尺幅棕榈/雪松强互补**：`AVLSWTR4` 棕榈羽叶锐利明快、`AVLSNTR0` 积雪立体；但因 `denoise=0.50` 从 `ImageSR` 潜空间起跳，`AVLPNTR0` 仍残留亮黄点、`AVLAUTR0` 叶片偏块状 |
| `ImageSR + SDXL 1.0` | `img2img d=0.50` 25 步 `1024` + 同遮罩/锁色 | 327.0 s *(稳态 ~17.7 s)*<br>峰显存 5.26 GB | `32.9` (`0/1/5`)* | `0.94–0.98` / `0.000` | `0/6` *(78–90)* | 树冠仍偏泥泞油画块且未洗掉 `AVLPNTR0`/`AVLSPTR0` 亮斑，整体弱于 `FLUX.2-Klein 4B` 与 `SD 3.5 Turbo` |

> \*注（**为何 3 套精修在 `multi-model` 客观门控下均触发 5 项 `Lab ΔE p95 ≥ 34.0` VETO**）：原图 1×1 像素网格中纯黑影点与高饱和亮黄点紧邻抖动，`SeedVR2 8×→4×` 因照搬方块马赛克在 `AVLPNTR0` 拿到极低 `ΔE p95 = 20.20`（`PASS 78.5`），而 `FLUX.2-Klein 4B` 正是因为**成功抹除了 1×1 假黄点并重绘成自然连贯针叶**，在逐像素下采样反投影时顶部 5% 噪点像素产生 `ΔE p95 = 35.4–45.1`。同期 `Qwen3-VL-8B` 4 强全量审计给出 **`ImageSR + FLUX.2-Klein 4B` 6/6 全胜（98–100 分，0 人脸/材质幻觉）**，与人工目视结论完全一致。
>
> **树木植被落地策略建议**：
> 1. **分类分流**：将重度抖动小树/密林（`AVLAUTR*`、`AVLPNTR*`、`AVLSPTR*`、`AVLTR*` 等）纳入 `Optimal` 的树木精修流程，统一采用 **`ImageSR-2-Flash` 底图 → `FLUX.2-Klein 4B`（自动提取 `α=255` 树体遮罩内缩 2 px 羽化 + Wavelet `preserveColor` 锁色 + 64/128 阴影像素直通 + 同树种固定 Seed/Prompt）**；无需人工手画轮廓遮罩即可批量落地。
> 2. **例外保留**：原图尺幅较大、本身抖动少且直出已很锐利的雪松（`AVLSNTR*`）与大型沼泽棕榈（`AVLSWTR*`），可直接沿用 `ImageSR-2-Flash`（配合新版 `YCC_SafeDual_c3` 去抖动），或在追求极限棕榈锐度时将 `FLUX.2` 工作分辨率提至 `1024`。
> 3. **明确淘汰**：`SeedVR2-3B 8×→4×` 不适用于静态低清重抖动树木素材（产生马赛克与色斑伪影）。
> 4. **与官方 `HD Edition (3×)` 横向对比（本体 5 树种 `AVLAUTR0`/`AVLAUTR3`/`AVLPNTR0`/`AVLSPTR0`/`AVLSNTR0`，`AVLSWTR4` 为资料片无对应；产物位于 `out/tree-hd-20261226/zoom_all6_with_hd.png` 与 `report_vs_hd/`）**：
>    - **`quality_eval --mode mapping` + `Qwen3-VL-8B`（5/5 全审）**：`HD Edition (3×)` 客观均分 `58.2`（`0 PASS / 4 WARN / 1 VETO`，`AVLSNTR0` 因细碎白雪点触发平坦区噪声 σ `22.47 >= 8.5` 假 VETO；前景 IoU `0.724–0.877`）、VLM `92–95` 分（`0/5` 胜）；`ImageSR-2-Flash` 客观 `87.1`（`4/1/0`）；`ImageSR + SD 3.5 Turbo` 客观 `84.0`（`5/0/0`）；**`ImageSR + FLUX.2-Klein 4B`** 客观 `74.7`（`0/5/0`，IoU `0.937–0.980`）、**VLM `98–100` 分（`5/5` 全胜，0 幻觉）**。
>    - **肉眼关键差异与后续突破点**：`ImageSR + FLUX.2-Klein 4B` 在 **4× 分辨率、全资料片覆盖、原版浓郁秋色与构图忠实度**（尤其 `AVLAUTR3`）上胜过或持平 `HD Edition`；但 **`HD Edition` 放弃了 1× 粗块轮廓、重绘出带自然叶隙的细碎羽状外边缘**（因此 `AVLAUTR0`/`AVLSPTR0`/`AVLSNTR0` 视觉更轻盈透气），这暴露了我们当前方案的最后短板——强行沿用 1× 放大的硬块 Alpha 剪影。
> 5. **进阶实测：开放外缘 + `1024px BiRefNet` 重抠去底色 + 软阴影重构（追平/超越 `HD Edition` 专项，2026-12-26）**：
>    为攻克稀疏/简单树木的外轮廓“剪纸块状感”，将不透明树体（剥离原阴影）置于高对比棚拍纯色底板（普通树 `(205,210,205)`、雪松 `(110,128,146)`），取消 1× 轮廓裁剪，让模型在 `1024px` 下自由长出羽状细碎叶片/松针，随后在 `1024px` 原分辨率直接跑 **`BiRefNet`** 提取羽状 Alpha，并执行**数学去底色（Color Decontamination）+ 预乘 Lanczos 缩 4× 超采样 + 归一化卷积弱锁色 + 原版软阴影独立回叠**，在 5 树种上同台对决 `HD Edition (3×)`（产物位于 `out/tree-hd-20261226/zoom_open_vs_hd.png`、`halo_check_avlautr0.png`、`report_open_vs_hd/`）：
>
>    | 开放外缘方案 | 协议 | 单图耗时 (8 GB) | `mapping` 均分 (`P/W/V`, 胜场) | 多地形边缘去底色 | 与 `HD Edition (3×)` 肉眼终极对比结论 |
>    | --- | :---: | ---: | :---: | :---: | --- |
>    | *对照：`HD Edition (官方 3×)`* | 专有 | — | `58.8` (`0/4/1`, 胜 1) | 极净 | 羽状外缘轻盈自然，但仅 3×、无资料片，且改树种/偏冷雾 |
>    | **`Qwen-Image-Edit-2511 + Lightning 8s`（开放外缘 + BiRefNet）** | **Apache-2.0** | ~108 s *(两阶段)* | `52.2` (**`2/1/2`**, **胜 2**)* | **草地/暗沼泽/亮沙地/雪地 0 光晕** | **全场画质天花板，全面追平并超越 `HD Edition (3×)`**：`AVLAUTR0`（`PASS 88.0`）、`AVLSPTR0`（`PASS 85.7`）、`AVLPNTR0`、`AVLSNTR0` 全部长出 razor-sharp 细碎叶片与松针外缘，4× 清晰度与浓郁秋色保真度胜过 HD Edition；需注意去掉过紧的 `+10 px` 包络硬裁（避免 `AVLAUTR3` 左侧小树平顶） |
>    | `FLUX.2-Klein 4B`（开放外缘 + BiRefNet） | Apache-2.0 | **~30 s** | `39.2` (`0/2/3`, 胜 0) | 无明显光晕 | 开放轮廓后结构自由度失控：`AVLSPTR0` 吞掉左下小树改画粗弯树干（IoU 跌至 `0.519` VETO）、`AVLPNTR0` 枝条偏灰软 |
>    | `SD 3.5 Large Turbo`（`Real-ESRGAN` 底图 `d=0.68` + BiRefNet） | Stability Community | ~26 s | — | 干净 | 退化成光滑低多边形卡通色块，丢失细腻叶片，**淘汰** |
>
>    > \*注：`report_open_vs_hd` 中 `QwenEdit-2511` 在 `AVLAUTR3` / `AVLSNTR0` 的 2 项 VETO 经全分辨率原图人工目视核查确认属于 `Qwen3-VL-8B` 对密集树冠拼图的“伪文字”误报（原图零文字且边缘极净）；仅发现 `AVLAUTR3` 左缘因 `+10 px` 包络硬裁造成平顶，以及 `AVLSNTR0` 左侧两棵小雪松合并为一棵（原阴影残点可通过改用树体 Alpha 投射软阴影解决）。
>    > **最终树木分层落地路线**：① **稀疏/简单/重抖动树种**（`AVLAUTR0–2`、`AVLPNTR*`、`AVLSPTR*`、`AVLSNTR*`、`AVLTR*` 等）采用 **`Qwen-Image-Edit-2511 + Lightning 8s`（开放外缘 + 1024px BiRefNet 去底色重抠 + 软阴影重构）**，离线 ~1 小时批量产出可追平/超越 HD Edition 的 4× 资产；② **致密大丛林/多树精灵**（`AVLSWTR*`、`AVLAUTR3` 等）视速度预算选用 `ImageSR-2-Flash` 直出或 **`FLUX.2-Klein 4B` 锁轮廓（v1，~30 s/图）**。

### 5.9 地图英雄多方向动画双参考图后处理专项评测（`AH00_.DEF` 45 帧 ← `CH00.DEF`，2026-12-26）

地图/英雄（`AH00_.DEF`–`AH17_.DEF`，`96×64`，5 方向待机 + 5 方向×8 帧奔跑 = 45 帧）无法像大地图生物那样直接用战斗/英雄（`CH00.DEF`–`CH17.DEF`，`150×175`，仅 1 个斜前东南视角且无奔跑帧）做帧替换；但 18 套编号与战斗英雄出自同一套 3D 骑马模型。为验证**大模型双参考图后处理**能否解决传统超分（`Real-ESRGAN`）人头糊成色块的问题，同时克服单帧扩散的奔跑闪烁与背面长脸幻觉，在 `AH00_.DEF` 全部 45 帧（`384×256`，主体紧裁剪 `256×256`、`Real-ESRGAN x4plus` 4× 为底图、4× `ImageSR(CH00 0:0)` 紧裁剪置于中性灰底 `(118,120,124)` 作 `ReferenceLatent`、剥离并直通原版半透明地面阴影、锁定 4× 原 Alpha 以保证与 `AF00`–`AF07` 旗帜像素对齐）上，对比了 **基线 + 5 组 `FLUX.2-Klein 4B (Q4_K_M)`（Apache-2.0）方案**（产物与报告位于 `out/hero-ah00-postproc-eval-20261226/`，含 `report/`、`report_all8/`、`final_showcase_5dirs.png` 与 5 方向对比动图 `preview_gifs/`）：

| 方案（底图均为 4× `Real-ESRGAN`） | 推理模式 / 步数 | 45 帧耗时（单帧均耗） | 峰显存 | 光流闪烁 `warped_flicker` ↓ | 静止区闪烁 `static_flicker` ↓ | `Lab ΔE p95` / `Alpha IoU` | 目视与综合结论 |
| --- | :--- | ---: | ---: | ---: | ---: | :---: | :--- |
| **基线：`Real-ESRGAN x4plus`** *(现行 `Optimal` 地图英雄默认)* | 逐帧超分 | <1 s | 0.54 GB | `17.78` *(g6 超线 1 项)* | **`5.18`** | `14.6` / `0.984` | 轮廓与旗杆稳、帧间平滑，但五官/头盔融化成糊斑、铠甲呈白块、马头无细节 |
| `FLUX2-Sheet-d050` / `FLUX2-Frame-d050` | `steps=4, d=0.50` *(2 步)* | `34.8 s` / `148.7 s` | 3.59 GB | `18.30` / `19.22` | `7.02` / `7.83` | `16.0–17.0` / `0.947` | 去噪强度过弱，几乎未脱离底图糊斑，提升极有限 |
| `FLUX2-Frame-d075`（逐帧独立双图） | 单帧 `512×512`, 45 次, `d=0.75` *(3 步)* | `212.9 s` (`4.73 s/f`) | 3.59 GB | `28.84` *(5/5 全超红线)* | `30.17` *(严重闪烁)* | `56.9` / `0.947` | **不推荐**：单帧漂移导致 `g1`/`g3`/`g8` 出现严重灰边光晕、`g4`/`g9` 把木旗杆改画成银剑、奔跑帧间马尾变白/盔甲跳变剧烈 |
| `FLUX2-Sheet-d075`（4×2 奔跑 + 3×2 混向待机） | 6 张拼图, `d=0.75` *(3 步)* | **`43.7 s`** (`0.97 s/f`) | 3.59 GB | `21.05` *(4/5 轻超线)* | `18.51` | `39.3` / `0.947` | 4×2 奔跑拼图画质极佳、0 灰边、0 背面长脸；但 3×2 混向待机图漏精修 `g1`（东北向） |
| **`FLUX2-Sheet3x3-d075`（同方向 3×3 联合：1 待机 + 8 奔跑）** | **5 张 `768×768`**, `d=0.75` *(3 步)* | **纯推理 ~36 s** *(含载模 85.1 s)* | **3.72 GB** | **`16.74` *(0/5 超红线，低于 Real-ESRGAN!)*** | **`14.34`** *(较逐帧降 52.5%)* | `38.6` / `0.947` | **全场断层最佳（强烈推荐离线精修路线）**：5 方向 45 帧**全员 0 漏修、0 灰边、0 背面长脸、0 旗杆改剑**；还原清晰骑士五官/头盔、银金板甲、白马眼睛鬃毛与深蓝镶金马衣，且待机↔奔跑过渡完全无缝 |

> **关键工程发现**：
> 1. **同方向 3×3 联合拼图（1 待机 + 8 奔跑 = 9 帧）是小精灵多帧扩散精修的杀手级范式**：单靠 `FLUX.2-Klein 4B` DiT 全局自注意力就让 9 帧共享同一套盔甲反光、马衣花纹与光照，相比逐帧独立推理，不仅速度加快 **5×**（全量 18 职业 810 帧仅需 **~11–13 分钟**离线跑完）、彻底消除单帧轮廓漂移灰边与“木旗杆变银剑”幻觉，还将光流闪烁压低 **42%**（`28.84 → 16.74`，甚至优于基线 `Real-ESRGAN` 的 `17.78`，`0/5` 触发光流 VETO）、静止区闪烁压降 **52.5%**（`30.17 → 14.34`）。
> 2. **为何 `multi-model` 客观分偏低**：`FLUX2-Sheet3x3-d075` 触发的 `Lab ΔE p95`（均值 `38.6`）源于把原图 1× 棕黑糊斑修复为银金板甲与深蓝马衣，属预期正向纠错（与 §5.5 `AVWPIKE`、§5.8 树木一致）；`quality_eval` 客观平滑指标（`flat_noise_sigma=0.81`、`alpha_edge_darkening=11.5 < 12.0`、`alpha_iou=0.947`）均干净健康，同期 `Qwen3-VL-8B` 全量审计给予 **0 人脸/0 材质/0 严重伪影 VETO**。
> 3. **背景板与方向提示词要点**：针对“白马 + 黑马衣”高对比主体，采用**无色相中性中灰 `(118,120,124)`** 底板可同时拉开亮暗边缘且杜绝彩色渗边；北/东北朝向在 Prompt 中显式约束 `strictly rear view, no face visible` 即可完全杜绝正面 `CH*` 参考图诱发的背面长脸幻觉。
> 4. **4 异构职业泛化 A/B 验证（`AH06_` 地狱恶魔 / `AH09_` 亡灵巫师 / `AH14_` 要塞驯兽师 / `AH16_` 元素行者，共 180 帧，产物位于 `out/hero-4classes-gen-eval-20261226/`）**：
>    - **纯通用词 (`Generic`, 零职业描述)** vs **1 行职业描述词 (`ClassPrompt`)** 对照结果（40 项：20 待机 + 20×8 帧奔跑，单职业稳态耗时 **`41.4 s` / 峰显存 `3.72 GB`**）：
>      - `Real-ESRGAN` 基线：`warped_flicker=11.37`（0/20 VETO）、`static_flicker=5.13`、`alpha_edge_darkening=4.6`；
>      - `FLUX2-Sheet3x3-Generic`：`warped_flicker=11.68`（0/20 VETO）、`static_flicker=8.02`、`dE95=27.1`——`AH09_`（`g2/g3`）与 `AH14_`（`g2/g3`）有效，但 `AH06_` 几乎原地踏步、`AH16_` 仅局部生效，且 **`AH14_` 蜥蜴人在正南向 `g4` 被通用词误画成人脸**；
>      - **`FLUX2-Sheet3x3-ClassPrompt`（胜出）**：`warped_flicker=13.53`（**0/20 光流 VETO**）、`static_flicker=11.81`、`alpha_iou=0.957`、`alpha_edge_darkening=9.5`（<12 预警线，暗色主体零灰边）、`flat_noise_sigma=0.56`——**4 个异构职业全部质变**：`AH06_` 清晰还原弯曲羊角盔/银金胸甲/暗棕战马，`AH09_` 5 方向精准还原骷髅脸/破烂兜帽/露骨肋排，`AH14_` 彻底修复 `g4` 误画人脸（全 5 方向纯正蜥蜴人头冠与鳞甲），`AH16_` 全面恢复炽热火焰人发光质感。
>    - **多职业批跑显存纪律**：必须采用**两阶段（先批编码全部职业×5 方向 Prompt 并彻底卸载 CLIP，再加载 UNet + VAE 连续采样）**，否则在 8 GB 卡上把 CLIP 编码混入 UNet 循环会触发 WDDM 共享内存换页（由 `2.3 s/步` 退化至 `67 s/步`）。

---

## 6. 人脸专项修复模型对比（2 套）

在 `Real-ESRGAN` 路线的英雄大头像（`HPL000EL`、`HPL001EL`、`HPL016RN`、`HPL088WL`，`58×64 → 232×256`，512×512 对齐人脸，65% 融合）上，专项基准对比了 `GFPGANv1.4` 与 `CodeFormer`（`out/face-model-benchmark` 与 `out/hero-portrait-method-comparison`）：

| 指标 | GFPGANv1.4 (`GFPGANv1.4.onnx`) | CodeFormer (`codeformer.onnx`, fidelity=0.9) |
| --- | ---: | ---: |
| 模型体积 | **324.5 MiB** | 359.3 MiB |
| DirectML 稳态推理 | **444.5 ms** | 503.1 ms |
| CPU 回退推理 | **2330 ms** | 4222 ms |
| DirectML 峰值显存增量 | ~1503 MiB | **~1126 MiB** |
| DirectML 兼容性 | 无警告 | 部分 shape 节点回退 CPU 产生警告 |
| 协议 | **商用高风险**：主仓库 Apache-2.0 明确排除第三方组件，[GFPGAN-LICENSE.txt](../core/GFPGAN-LICENSE.txt) 内含 StyleGAN2（NVIDIA 非商用协议第 3.3 条）与 DFDNet（CC BY-NC-SA 4.0） | S-Lab License 1.0（**限非商用**） |
| 视觉观感 | 改善眼部与嘴部清晰度，65% 融合下身份漂移可控 | 轮廓略更干净，但皮肤易显磨皮/蜡质感 |
| **最终结论** | 仅限非商用个人/社区场景（Real-ESRGAN 路线可选）；**商用构建必须移除/禁用**（主力方案 `Kandinsky-ImageSR-2.0` / `Optimal` 均已不依赖 GFPGAN） | 仅保留手动识别兼容，不随包分发 |

> **局限性说明**：在 `58×64` 且被头盔半遮挡的生物小脸上（如剑士 `TwCrPort #9`，面部仅约 `6×8` 像素），`libfacedetection` 无法检出人脸，GFPGAN 不会触发；此类资产需由 `Kandinsky-ImageSR-2.0` / `SeedVR2` 或 `FLUX.2` 局部精修解决。

---

## 7. 前景抠图与轮廓分割模型对比（12 个权重/变体）

在清晰源图映射（特别是 `CPRSMALL` 生物小头像从高清 `TWCRPORT` 抠像）、轮廓编辑器一键自动抠图以及 AI 精修后透明精灵去背场景中，对比测试了多套前景分割、Trimap 软边精修与提示式分割模型：

| 模型 / 权重 | 位置 / 格式 | 实测定位与结论 |
| --- | --- | --- |
| **BEN2 (`PramaLLC/BEN2`, `BEN2_Base.onnx`)** | `build/ai-matting-models/ben2-base/BEN2_Base.onnx`（ONNX, 222.9 MB, **MIT**）；常驻 Worker `onnxruntime-gpu` CUDA EP（Arena Shrinkage）+ CPU 兜底 | 新一代高精度二分前景抠图模型；**RTX 4060 CUDA 实测**（`512×512` 样本）：冷启动+首推 **`2.81 s`**、稳态热推 **`0.41 s`**（比单路 BiRefNet `0.60 s` 更快、且 1024×1024 纯 `[0,1]` RGB 输入）；毛发与复杂前景边缘清晰，**已接入轮廓编辑器一键自动抠图（`ben2`）并作为 ViTMatte 默认粗蒙版来源之一** |
| **ViTMatte-Small (`hustvl/vitmatte-small-composition-1k`)** | `build/ai-matting-models/vitmatte-small/`（Safetensors, 103.3 MB, **Apache-2.0**）；常驻 Worker `transformers.VitMatteForImageMatting` CUDA FP16 + CPU 兜底 | 专注 Trimap 未知边缘带（0/128/255）的软边/发丝 Alpha 精修模型；**RTX 4060 CUDA 实测**（`512×512`）：冷启动+首推 **`3.75 s`**、稳态热推 **`0.38 s`**、峰值显存仅 **`178.5 MB`**；支持直接基于画布当前轮廓（或无轮廓时自动以 BEN2/BiRefNet 生成粗蒙版）构造形态学 Trimap 进行精细修边，**已接入轮廓编辑器一键精修（`vitmatte`）** |
| **SAM 2.1 Hiera-Small (`sam2.1-hiera-small`)** | `build/ai-matting-models/sam2.1-hiera-small/`（Safetensors, 175.8 MB, **Apache-2.0**） | 通过 `transformers.Sam2Model` 运行，支持框选+正负点提示式分割；交互点选常驻 Worker 默认走 **CUDA FP16**（显存仅增 **~143–380 MB**，热编码 **`79 ms`** / 点选解码 **`20–174 ms`** / 边缘图 **`27 ms`**）；与 `Qwen3-VL-8B` 共驻时自动切回 CPU（`0 MB` 显存，加载 `0.20 s` / 推理 `1.46 s`）；**入选交互智能点选、`VLM+SAM2 闭环精抠` 与批处理自动流水线** |
| **BiRefNet Portrait (`birefnet-portrait-fp16.onnx`)** | 常驻 Worker `onnxruntime-gpu 1.23.2` CUDA EP（`cudnn_conv_use_max_workspace=0` + `memory.enable_memory_arena_shrinkage=gpu:0`，MIT）+ 进程内 C++ ORT CPU 兜底（双会话缓存） | 对人型/肖像前景边缘贴合极佳；**RTX 4060 CUDA 实测**：冷加载+首推 `4.0 s`、稳态 **`0.60 s`**（较原 CPU `15–17 s` 提速 **~28×**），开启 Arena Shrinkage 后单会话常驻显存仅 **`+582–669 MB`**（未开启时高达 `7.1 GB`）；无 Python/CUDA 环境时自动回退 C++ ONNX CPU |
| **BiRefNet General (`birefnet-general-fp16.onnx`)** | 常驻 Worker `onnxruntime-gpu 1.23.2` CUDA EP（MIT）+ 进程内 C++ ORT CPU 兜底 | 对非人型怪物（龙、狮鹫、元素、武器等）覆盖稳健；与 `portrait` 双会话共驻 CUDA 显存总增量仅 **`~1.25 GB`**，**`BiRefNet 联合` 热推仅 `1.21 s`（同帧缓存命中 `1–3 ms`）**，较原 CPU 反复卸载/重载（`~42 s`）提速 **~35×**；**入选轮廓编辑器一键抠图与 `VLM+SAM2` 细边融合** |
| **BiRefNet General Lite (`birefnet-general-lite.onnx`)** | ONNX | 轻量版对比，精细边缘不如完整版 |
| **BiRefNet DIS (`birefnet-dis-fp16.onnx`)** | ONNX | 二分细粒度分割分支对比，部分复杂游戏背景误检高于 `portrait + general` 组合 |
| **BiRefNet (`birefnet.safetensors`, 424 MiB)** | ComfyUI 共享运行时 | GPU 推理 `<1 s/图`，保留细长武器（如长枪）轮廓且无阶梯锯齿，**入选 Qt 运行时 AI Matting 方案** |
| **RMBG-1.4 (`rmbg14.onnx` / `bria-rmbg.onnx`)** | ONNX (`rembg` / `ai-matting-models`) | 经典背景移除基线，细武器与半透明阴影边界清晰度弱于 BiRefNet |
| **RMBG-2.0** | 调研评估 | 商业许可受限，且 BiRefNet (MIT) 质量已满足需求，未纳入打包 |
| **IS-Net (`isnet-general-use.onnx`)** & **U²-Net (`u2net.onnx`)** | ONNX (`matting-rembg`) | 早期 `rembg` 对照基线，在复古低对比度游戏精灵上漏抠/残边多，被 BiRefNet 淘汰 |
| **Lucida (`lucida.safetensors`, 844 MiB)** | ComfyUI `background_removal` | 背景移除对照模型，体积约为 BiRefNet 的 2 倍，未替代 BiRefNet |

### 7.1 全量 148 帧生物小头像（`TWCRPORT → CPRSMALL`）人工真值定量评测

使用 148 份手工真值蒙版（`232×256`，`TWCRPORT` 第 `2`～`150` 帧不含 `#133`）对全部 7 套抠图方案同口径评测（产物 `out/benchmark-cutout-cprsmall-148/`）：

| 方案 | 均 IoU ↑ | 中位 IoU | P10 最差10% | 均 Recall (防漏抠) | 均 Precision (防残留) | 边界 BF1@2px | 可用率 (IoU≥0.85 & Rec≥0.90) | 严重失败 (<0.70) | 单帧胜出 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **BiRefNet 联合** | **80.7%** | **85.8%** | **57.6%** | **87.0%** | 92.2% | **59.4%** | **70 / 148 (47.3%)** | **25** | **52** |
| **AI 智能优选 (`vlm-select`)** | 79.2% | 84.1% | 55.5% | 85.2% | 92.2% | 57.1% | 64 / 148 (43.2%) | 31 | 0 |
| **BiRefNet 通用** | 76.4% | 85.6% | 35.7% | 81.5% | 93.2% | 58.6% | 68 / 148 (45.9%) | 35 | 44 |
| **BiRefNet 肖像** | 72.5% | 82.7% | 23.6% | 75.6% | **95.6%** | 51.4% | 54 / 148 (36.5%) | 48 | 24 |
| **GrabCut** | 60.3% | 67.0% | 16.8% | 66.3% | 88.0% | 35.0% | 14 / 148 (9.5%) | 83 | 14 |
| **VLM+SAM2 闭环 (`vlm-sam2`)** | 50.6% | 47.3% | 14.7% | 52.4% | 94.2% | 34.9% | 18 / 148 (12.2%) | 102 | 11 |
| **投影抠图** | 40.5% | 40.3% | 17.1% | 51.7% | 68.5% | 26.0% | 0 / 148 (0.0%) | 138 | 3 |

> **关键发现**：① **`BiRefNet 联合` 是综合最稳的默认起步方案**；② 7 方案理论上限（Oracle）为均 IoU `83.7%`（`≥0.85` 占 `84/148`），受复古低对比背景融合限制，适合“一键生成底稿 + 人工微调”而非完全免审覆盖；③ `VLM+SAM2` 精确率极高（`94.2%`）但在 72/148 帧出现“只抠出头部/局部、未包全身”导致 Recall 仅 `52.4%`（`multimask` 取最高 IoU 偏向局部且 VLM 负点过近），但在 BiRefNet 严重失效的暗色怪兽帧（如 `#94` 从 `3.2%` 救回 `75.0%`）有独特互补价值；④ 8B 量化 VLM 在 `vlm-select` 中对局部漏抠偏乐观（`PASS` 100 帧中 40 帧真达标），更适合做候选辅助与难帧兜底而非无条件自动放行。

---

## 8. 另类路线与自动质检模型

### 8.1 栅格矢量化路线：`Unlimited-SVG`

在 `D:\DEV\src\Unlimited-SVG-runs` 中，使用基于 DeepSeek-V2 架构的 **Unlimited-SVG** 模型对 4 类 VCMI 资产进行了“直接转高清矢量 SVG”路线验证（`1024×1024` viewBox）：

| 测试素材 | 推理耗时 | 输出体积 | Path 数量 | 颜色数 | 实测结论 |
| --- | ---: | ---: | ---: | ---: | --- |
| 城堡全景（`01-castle`） | **693.8 s**（11.6 分钟） | 42.6 KB | 305 | 281 | 风格强烈扁平矢量重绘，丢失 1999 预渲染 3D 光影材质 |
| 城镇建筑（`02-building`） | 317.5 s（5.3 分钟） | 22.0 KB | 194 | 199 | 同上，单图分钟级耗时无法支撑数千张游戏资产批处理 |
| 英雄头像（`03-hero`） | 399.3 s（6.7 分钟） | 26.7 KB | 195 | 175 | 人物神态与写实纹理损失过大 |
| 生物（`04-creature`） | 330.5 s（5.5 分钟） | 21.8 KB | 191 | 173 | 仅具探索意义，**不适合作为 H3 高清化主力路线** |

### 8.2 自动化质量评估模型（`highresgen/tools/quality_eval/`）

为摆脱单一 PSNR / Laplacian 误判（例如头像背景高分掩盖人脸畸变），质量评测工具箱引入了分层质检模型：
- **本地视觉大模型审计（Layer 3b）**：`Qwen3-VL-8B-Instruct`（`Qwen3VL-8B-Instruct-Q4_K_M.gguf` + `mmproj-Qwen3VL-8B-Instruct-Q8_0.gguf`，由 `D:\AI\local-vlm\bin\llama-server.exe` Vulkan 驱动）。采用 `--vlm-mode auto` 漏斗式审计高风险人脸/材质图，评测结束后自动退出释放至 0 MB 显存占用。
- **可选感知 IQA 模型（Layer 2）**：通过 `pyiqa` / `lpips` 可选接入有参考指标 **DISTS**、**LPIPS** 及无参考指标 **TOPIQ-NR**、**MUSIQ**。

---

## 9. 最终落地的配置方案与资产路由（`config/aihd/data/`）

基于上述所有实验，仓库在 `config/aihd/data/` 下沉淀了 4 套标准配置方案，其中 **`Optimal`** 综合吸收了各模型的长板：

| 方案目录 | 核心算法组合 | 特点与适用场景 |
| --- | --- | --- |
| **`Real-ESRGAN`** | `realesrgan`（84 目录）+ `gfpgan`（4 目录）+ `terrain-seam-hd`（1 目录）+ `none`（10 目录） | 零 Python 依赖、速度最快、显存门槛最低、动画帧间最稳；开启 `processing.json` 源色深量化与双边降噪 |
| **`SeedVR2`** | `seedvr2-3b`（80 目录）+ `realesrgan`（4 目录）+ `terrain-seam-hd`（1 目录）+ `none`（14 目录）+ 局部 `FLUX.2` 精修 | 省略量化/降噪以输出完整 8-bit 色彩；建筑与大场景细节极强，生成耗时较长 |
| **`ImageSR-2.0-Flash`** | `kandinsky-imagesr-2.0-flash`（80 目录）+ `realesrgan`（4 目录）+ `terrain-seam-hd`（1 目录）+ `none`（14 目录）+ 局部精修 | 8 GB 显存零溢出、速度较 SeedVR2 快 2–3×，人物/生物头像与通用小图表现均衡优异 |
| **`Optimal`（推荐混合）** | `kandinsky-imagesr-2.0-flash`（58 目录）+ `seedvr2-3b`（20 目录）+ `realesrgan`（6 目录）+ `terrain-seam-hd`（1 目录）+ `none`（14 目录）+ 局部精修 | **按资产特性分流取优**（具体路由见下表） |

### `Optimal` 混合方案资产路由明细

- **`SeedVR2-3B`（20 目录）**：城镇背景、城镇建筑、大厅建筑列表、魔法行会界面、生物背景、地图城镇、攻城背景、攻城对象、野外战斗背景、界面面板（本体 + 资料片）——充分发挥其大尺幅建筑结构与环境材质重构优势。
- **`Kandinsky-ImageSR-2.0 Flash`（58 目录）**：英雄大/小头像、生物头像、生物战斗动画、生物地图动画、地图建筑/巢穴/资源矿/宝物/物件/地表装饰/传送门/船只、界面选项按钮/法术书/旗帜、战斗施法/效果/英雄、战役背景/奖励/资源等——充分发挥其五官保真、无斑点幻觉、低色差与 8 GB 零溢出高吞吐优势。
- **`Real-ESRGAN x4plus`（6 目录）**：地图英雄（本体 + 资料片）、主页菜单、法术等级、战斗动画特效（本体 + 资料片）——保证极小高频动画与界面元素不闪烁、不偏色。
- **`Terrain Seam HD`（1 目录）**：地图地表地块——保持无缝平铺与原版色彩体系。
- **`none` 跳过（14 目录）**：建筑边框区域、藏宝图、光标、边框、镶边、战斗格子、旗帜、战役地图区域、替代显示等无需或不宜 AI 重绘的规则掩码/界面元素。

---

## 10. 商用合规与许可证审计汇总（2026-12-23 核查）

任何模型或第三方组件纳入工程前，**必须同时核查代码协议、权重协议与第三方先验/数据集约束**。当前仓库的商用合规分级如下：

### 10.1 红灯：禁止商用 / 高风险（商用前必须移除或替换）

| 模型 / 组件 | 实际协议与风险根因 | 当前仓库位置与处理建议 |
| --- | --- | --- |
| **`Qwen-Image-2.1 Turbo`**（主模型与 VAE） | **Qwen Research License (`qwen-research`)**：仅限非商业科研/评估，禁止商用（仅配套的 `Qwen3-VL-8B` 为 Apache-2.0）。 | `highresgen/gui/schemes/HighResSchemeManager.cpp:1060` **存在协议误标**（误写为 `Apache-2.0`）；现行配置均未启用，商用前应直接移除或替换为 `Qwen-Image-Edit-2511`（Apache-2.0）。 |
| **`GFPGANv1.4`** | 主仓库 Apache-2.0 明确排除第三方组件，`highresgen/core/GFPGAN-LICENSE.txt` 内含 **StyleGAN2（NVIDIA 非商用协议第 3.3 条）** 与 **DFDNet（CC BY-NC-SA 4.0）**，商业合规普遍判定不可商用。 | `config/aihd/data/Real-ESRGAN/category.json` 中仍有 4 处引用，其余主力方案未用；商用前应禁用/移除，并可一并移除配套的 `DirectML.dll`。 |
| *历史调研已排除的非商用模型* | `CodeFormer`（S-Lab 非商用）、`FLUX.2-dev` / `FLUX.1-dev` / `FLUX.1-Fill-dev` / `FLUX.1-Kontext-dev` 及基于 `FLUX.1-dev` 的多参考框架 `UNO` / `DreamO` / `USO` / `InstantCharacter`（FLUX 非商用）、`Ada-RefSR`（依赖 `stabilityai/sd-turbo` 非商用社区许可）、`RMBG-2.0`（商业受限）。 | 严禁重新引入商用管线。 |

### 10.2 黄灯：允许商用，但受 Copyleft（强开源传染）或专有分发条款约束

| 组件 | 协议 | 商用边界说明 |
| --- | --- | --- |
| **VCMI 本体** | `GPL-2.0-or-later` | 允许商用收费，但对外分发衍生软件必须公开全部源码，不可闭源。 |
| **`xBRZ`**（`client/filters/xBRZ`） | `GPL-3.0` | 已静态链接进 `vcmiHighResImageCore` / `highres_realesrgan_runtime`，与 VCMI 合并后整体按 **GPL-3.0** 生效；做闭源商业软件时必须替换为 MIT/BSD 像素缩放算法。 |
| **`ComfyUI`** | `GPL-3.0` | 被 `vcmi_flux2_refine_worker.py` 进程内直接 `import` 调用；做闭源商业软件时需改用 Apache-2.0 的 `diffusers` 管线加载 `FLUX.2-Klein 4B` / `Qwen-Image-Edit-2511` / `BiRefNet`。 |
| **`Qt 5.15` / `FFmpeg` / `libiconv`** | `LGPL-3.0` / `LGPL-2.1`（部分编译选项为 GPL） | 闭源场景必须动态链接 DLL、允许用户替换库并确认 FFmpeg 未启用 `--enable-gpl`。 |
| **`Microsoft DirectML` (`DirectML.dll`)** | 微软专有软件许可 | 允许随 Windows/Xbox 商业软件免费分发（不可单独售卖、不可逆向、需保留声明）；与 GPL 混布存在合规争议，移除 GFPGAN 后可直接去掉。 |

### 10.3 绿灯：宽松开源，可直接商用（保留版权与声明即可）

- **AI 超分 / 精修 / 抠图 / 质检 / 生成式视频模型**：`Real-ESRGAN x4plus`（BSD-3-Clause）、`Kandinsky-ImageSR-2.0 Flash`（MIT + FLUX.1-schnell VAE Apache-2.0）、`SeedVR2-3B INT8`（Apache-2.0，含 `numz/ComfyUI-SeedVR2_VideoUpscaler` Apache-2.0）、`FLUX.2-Klein 4B` + `Qwen3-4B` + `FLUX.2 VAE`（均 Apache-2.0）、`Wan2.2-TI2V-5B` + `Wan2.2 VAE` + `UMT5-XXL`（均 Apache-2.0）、`Qwen-Image-Edit-2511`（Apache-2.0）、`FireRed-Image-Edit-1.1`（Apache-2.0）、`Step1X-Edit v1.1`（Apache-2.0，实测未入选）、`HiDream-E1.1`（MIT，实测未入选）、`BAGEL-7B-MoT`（Apache-2.0，实测未入选）、`LongCat-Image-Edit-Turbo`（Apache-2.0，实测未入选）、`OmniGen2`（Apache-2.0，实测淘汰）、`BiRefNet`（MIT）、`BEN2`（MIT）、`ViTMatte-Small`（Apache-2.0）、`SAM 2.1 Hiera-Small`（Apache-2.0）、`Qwen3-VL-8B`（Apache-2.0）、`ComfyUI-GGUF`（Apache-2.0）。
- **推理与基础依赖**：`ncnn`（BSD-3-Clause）、`realsr-ncnn-vulkan`（MIT）、`ONNX Runtime`（MIT）、`libfacedetection`（BSD-3-Clause）、`cpp-httplib`（MIT）、`stb_image`（MIT/PD）、`Vue 3` / `Vite`（MIT）、`PyTorch`（BSD-3-Clause）、`diffusers` / `transformers` / `safetensors` / `gguf`（Apache-2.0 / MIT）、`SDL3` / `zlib` / `minizip`（zlib）、`Boost`（BSL-1.0）、`LuaJIT`（MIT）、`oneTBB`（Apache-2.0）。

### 10.4 独立于代码/模型协议的素材版权边界

- 《英雄无敌 3》（Heroes of Might and Magic III）原版美术素材版权归 **Ubisoft** 所有。即使全部代码与 AI 模型均满足商用许可，**也不得直接售卖基于原版素材生成的高清贴图包/Mod**；合规边界是仅分发工具软件本身（由用户对其合法拥有的原版游戏文件在本地生成），或将工具用于自有版权资产。

---

## 11. 生成式游戏启动动画专项实测（`FLUX.2-Klein 4B` + `Wan2.2-TI2V-5B`，2026-12-27）

为验证在消费级 **RTX 4060 Laptop（8 GB 显存 / 32 GB 内存）** 上离线基于游戏自带视频（`H3INTRO.BIK`、`H3X1intr.bik`、`NWCLOGO.BIK`）生成高质量、多风格 VCMI 启动动画（VP9+Opus `.webm`）的完整工程管线，采用 **ComfyUI 0.46.0 进程内调用 + 两阶段文本编码卸载 + 独立子进程显存隔离**，完成累计 **183 项 GPU 任务（0 报错）** 的系统横评与全风格实测（产物与交互对比页位于 `out/intro-video-overnight-20261227/index.html`）。

### 11.1 模型栈与 8 GB 显存实测性能基准

| 模型组件 | 协议 | 典型任务规格 | 实测耗时 (8 GB) | 峰值显存 | 说明 |
| --- | :---: | --- | ---: | ---: | --- |
| **`FLUX.2-Klein 4B (Q4_K_M)`**（两阶段先编 `qwen_3_4b` 再卸载） | Apache-2.0 | `832×480` / `1280×704`, 4 步 | **6.5 s / 13.3 s** | **3.35 / 4.31 GiB** | 须包裹 `torch.inference_mode()` 避免每图泄漏 ~1.8 GiB；两阶段卸载后无模型换出，极速稳健 |
| **`UMT5-XXL FP8`**（一次性批量预编缓存 `.pt`） | Apache-2.0 | 38 条视频提示词 | 402 s *(一次性)* | CPU/低显存卸载 | 编码落盘后彻底卸载，后续多小时视频生成零文本编码开销 |
| **`Wan2.2-TI2V-5B (Q4_K_M)`** + `wan2.2_vae`（I2V, 20 步） | **Apache-2.0** | `832×480 × 81f / 97f / 121f` @ 24fps | **194 s / 234 s / 309 s** | **4.94 / 5.03 / 4.52 GiB** | 快速多风格探索主力，单套 4 镜 14.8s 片头仅 ~15.5 分钟 |
| **`Wan2.2-TI2V-5B (Q4_K_M)`**（**原生 720p I2V**, 20 步） | **Apache-2.0** | **`1280×704 × 81f / 97f`** @ 24fps | **533–547 s (9.0m) / 671 s** | **5.10 / 5.41 GiB** | 搭配 `VAEDecodeTiled` 稳压 5.1 GiB；**4 镜完整 720p 电影片头仅 ~36 分钟** |
| **`Wan2.2-TI2V-5B (Q4_K_M)`**（FLF 首尾帧锚定转场） | Apache-2.0 | `832×480 × 81f`, 20 步 | ~195 s | ~4.94 GiB | 潜空间同时锚定首尾帧 `noise_mask=0`，实测可跑通一镜到底无缝形变串联 |
| **`Wan2.2-TI2V-5B (Q4_K_M)`**（V2V 视频重绘） | Apache-2.0 | `832×480 × 49f / 81f` @ 16fps | 121 s / 199 s | 5.11 / 4.84 GiB | 仅适用慢速人物近景（`d≈0.58`）；高速/低模怪兽镜头各档 `denoise` 均易扭曲 |
| **`SeedVR2-3B INT8`**（整片 480p→720p 视频超分） | Apache-2.0 | `1280×720 × 81f / 355f`（17f 分块） | 334 s / 1437 s (**4.05 s/f**) | 4.65–4.83 GiB | 单镜清晰锐利，但对已叠化整片跨镜交界处偶发绿色色斑；总耗时与原生 720p 基本打平 |

### 11.2 四项关键技术路线横评结论

1. **老游戏 CG 必经 `FLUX.2` 首帧重绘**：直接把原版 `360p` 帧或 `SeedVR2` `720p` 帧送入 `Wan2.2` I2V，均因 1999 低多边形解剖结构不足导致黑龙等主体严重崩坏；先经 `FLUX.2-Klein 4B`（6.5–13.3 s）重绘现代结构与光影后再走 `Wan2.2 I2V`，质量跃升两个代差。
2. **720p 生产路线首选 `Wan2.2 原生 1280×704`**：在 8 GB 显卡上，原生 `1280×704 × 81f`（537 s）与 `480p (194 s) + SeedVR2-3B 720p (334 s) = 528 s` 耗时几乎持平，但原生 720p 光影层次与胶片质感更自然、无切模型开销、且规避了 `SeedVR2` 跨镜头叠化分块色斑。若需用 `SeedVR2` 超分多镜成片，必须“先逐镜超分再叠化”。
3. **风格与参数边界**：
   - 8 大实测风格（`S1` 1999 复古重制、`S2` 3A 写实大片、`S3` 史诗厚涂油画、`S4` 暗黑哥特剧场动画、`S5` 传奇金箔史书浮雕、`S6` 东方暗黑水墨朱砂、`S7` HD-2D 高清像素、`S8` 魂系灰烬史诗）全部在 `480p` 与 `原生 720p` 下验证通过，并产出 `6 镜原生 720p 导演剪辑版`（17.96 s）、`NWCLOGO` 原生 720p 重制及 `FLF 一镜到底` 原型；
   - 高饱和油画风格（`S3`）在 `cfg=5.0` 下偶发火焰过曝白斑，降至 `cfg=4.0–4.2` 即可彻底消除；`S5` 金箔雕花边框需在正/负向提示词显式禁字以防自发拼错拉丁字母；
   - `12 步 / cfg=4.5` 极速档可提速 34%（128 s vs 194 s），适合快速草稿预览；正式出片锁定 `20 步 / shift=8.0 / uni_pc / simple`。
4. **工程交付形态**：全部产物通过 `PyAV` 混入原版 `H3INTRO.BIK` / `NWCLOGO.BIK` 交响音轨并编码为 VCMI 原生兼容的 **VP9 + Opus `.webm`**，无需改动引擎即可通过 Mod `Content/Video/H3INTRO.webm`（及 `NWCLOGO.webm`）直接加载。
