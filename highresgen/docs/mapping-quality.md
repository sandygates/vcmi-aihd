# 清晰源图映射（Mapping）画质提升评测记录

本文档汇总 `highresgen` 中各类**清晰源图映射替换（Mapping）**相对“低清原图直接超分（Direct）”的画质提升实测结果、量化指标、VLM 审计结论、已知边缘短板与启用决策。

---

## 1. 评测方法与口径

- **评测工具**：统一使用 [`highresgen/tools/quality_eval/`](../tools/quality_eval/STANDARDS.md) 的 `--mode mapping` 模式（关闭逐像素反投影红线，启用前景轮廓重合度 `mapping_fg_iou`、质心偏移 `mapping_centroid_shift`、Lab 主色调相关性 `mapping_hist_corr`、洁净度、透明度与动画时序闪烁门控）。
- **语义复核**：默认启用 `--vlm-mode auto`（本地 `Qwen3-VL-8B-Instruct`），对高风险/高分歧项进行语义材质与身份一致性审计，并结合关键样本（代表生物、低 IoU 红线项、客观分直出胜出项）人工目视复核。
- **对比原则**：同一超分模型与同版本管线下，严格对照 **Direct（关闭映射，低清原图直出 X4）** vs **Mapped（启用映射，由高清源图裁剪/合成）**。

---

## 2. 映射分组评估总览

| 映射分组 | 目标 → 源图关系 | 条目数（帧数） | 实测模型 | 画质提升结论 | 启用决策 |
| --- | --- | ---: | --- | --- | --- |
| **`Adventure Frame Mappings`** | 大地图 64×64 生物动画 ← 高清战斗生物动画 | 141（3,627 帧 / 727 唯一帧） | `Kandinsky-ImageSR-2.0 Flash` | **代差级质变提升**（VLM 24/24 一致胜出，VETO 腰斩，闪烁降 26.5%） | **强烈建议默认启用**（仅 2 项体型偏小待微调裁剪框） |
| `Hero Portraits` | 48×32 英雄小头像 ← 58×64 英雄大头像 | 163 | — | 待补全量 `quality_eval` 专项记录 | 已启用 |
| `Creature Small Portraits` | 32×32 生物小头像 ← 58×64 生物大头像（抠图合成） | 151 | — | 抠图基准见 [model-comparison.md](model-comparison.md#71-全量-148-帧生物小头像twcrport--cprsmall人工真值定量评测)，待补直出对照 | 已启用 |
| `Hero Specialty Icons` | 32×32 / 44×44 英雄特长图标 | 284 | — | 待补全量 `quality_eval` 专项记录 | 已启用 |
| `Secondary Skill Icons` | 辅助技能图标（`SECSK32`/`SECSKILL`/`SSKILBON`） | 252 | — | 待补全量 `quality_eval` 专项记录 | 已启用 |
| `Dwelling Portraits` (`FlagPort`) | 50×50 生物巢穴图标 ← 大地图巢穴 | 74 | — | 待补全量 `quality_eval` 专项记录 | 已启用 |
| `Resource Icons` | 各尺寸资源小图标 ← `RESOUR82` 等大图 | 64 | — | 待补全量 `quality_eval` 专项记录（金币组见 `out/gold-mapping-eval-20261224/`） | 已启用 |
| `Luck Icons` / `Morale Icons` / `Primary Skill Icons` / `Creature Backgrounds` | 运气 / 士气 / 主属性 / 城镇生物背景 | 35 / 21 / 14 / 10 | — | 待补全量 `quality_eval` 专项记录 | 已启用 |

---

## 3. `Adventure Frame Mappings` 专项评测（`ImageSR-2-Flash`，2026-12-24）

### 3.1 评测范围与产物

- **测试对象**：`Adventure Frame Mappings` 覆盖的全部 **141 个大地图生物动画**（本体 118 + 资料片 23；共 3,627 帧，去重重复待机帧后为 **727 个唯一动画帧**，原图 `64×64` → 高清 `256×256`）。
- **对照模型**：`Kandinsky-ImageSR-2.0 Flash (X4)` 同版本管线（未映射直出 vs 启用 `Adventure Frame Mappings`）。
- **评测报告**：`out/eval-imagesr2-adventure-mapping/index.html`（含 `eval_data.json`、`summary.csv`、`vlm_sheets/`）。

### 3.2 全量量化指标与 VLM 审计汇总

| 指标 / 维度 | Direct（未映射直出） | Mapped（Adventure 映射） | 变化与解读 |
| --- | ---: | ---: | --- |
| **综合均分** | 36.6 | **40.5** | `+3.9` |
| **`PASS` 通过数** | 1 (0.7%) | **4 (2.8%)** | 均受单帧超分闪烁影响，但映射组预警替代否决显著增多 |
| **`WARN` 预警数** | 16 (11.3%) | **73 (51.8%)** | 大量原 VETO 生物成功降级为可用 WARN |
| **`VETO` 红线否决数** | **124 (87.9%)** | **64 (45.4%)** | **VETO 几乎腰斩（↓ 48.4%）** |
| **自动胜出 (`auto_wins`)** | 14\* | **63** | Mapped 4.5× 领先（其余 64 项为双 VETO 平局） |
| **动画光流闪烁 `warped_flicker`（均 / 中位）** | 28.04 / 27.96 | **20.60 / 19.42** | **均值下降 26.5%**，闪烁超红线数 `122 → 62` |
| **动画静止区闪烁 `static_flicker`（均 / 中位）** | 18.36 / 17.98 | **17.32 / 15.59** | 静止区抖动同步改善 |
| **平坦区噪声 `flat_noise_sigma`（均 / 中位）** | 4.13 / 4.09 | **4.11 / 3.94** | 洁净度略优 |
| **前景轮廓重合度 `mapping_fg_iou`（均 / 中位）** | 0.974 / 0.976 | 0.653 / 0.666 | 战斗帧与大地图帧姿态/肢体角度存在自然差异 |
| **前景质心偏移 `mapping_centroid_shift`（均 / 中位）** | 0.005 / 0.004 | 0.035 / 0.030 | 整体居中稳定，远低于 `0.14` 预警线 |
| **主色调相关性 `mapping_hist_corr`（均 / 中位）** | 0.969 / 0.973 | 0.871 / 0.897 | 整体色系一致（141 项中仅 4 项偏低预警） |
| **本地 `Qwen3-VL-8B` 审计（24 项高风险）** | **23/24 材质语义错乱 VETO**、3 项严重伪影、1 项人脸畸变 | **24/24 一致判定显著更优，0 项 VLM VETO** | 语义层面一边倒胜出 |

> \*注：客观分上 `Direct` 胜出的 14 项（如 `AVWFBIRD` 火鸟、`AVWICEE` 冰元素、`AVWDEVL0` 恶魔、`AVWSHARP` 幻影射手、`AVWMONX0` 祭司、`AVWBEHL0` 邪眼）均因双方均未触发 VETO，而直出图在 `mapping_fg_iou`（约 `0.97` vs `0.54~0.75`）上占天然优势。经逐一肉眼复核确认：**实际画质上仍是 `Mapped` 全面碾压 `Direct`**（见下方实看复核图）。

![客观分 Direct 胜出项实看复核](images/mapping-quality/adventure-mapping-direct-wins.png)

### 3.3 目视核心提升点

![Adventure Frame Mappings 核心画质提升对比](images/mapping-quality/adventure-mapping-highlights.png)

原版大地图 64×64 生物画布中，角色主体往往仅占 `20~45` 像素（头脸仅 `3×4` 像素），单靠 AI 直接超分缺少可恢复的高频线索，极易陷入盲猜脑补；启用 `Adventure Frame Mappings` 改用尺寸大得多的战斗高清帧后，带来三类决定性提升：

1. **五官、头盔与装备结构从“融化色块”恢复为清晰 1999 3D 模型**
   - **`AVWARCH`（大天使）**：直出图头部完全融化成无法辨认的黑金甲壳块；映射后清晰还原人脸、须发、盔甲、盾牌、长剑与羽翼细节。
   - **`AVWCVLR0`（骑士）、`AVWSWRD0`（剑士）、`AVWPIKE`（枪兵）、`AVWELFW0`（精灵）、`AVWHARP0`（鹰身女妖）**：直出普遍出现人脸变形、骑手头盔消失、武器歪曲成噪点条；映射后人物五官、盔甲、枪剑直线与纹章全部清晰利落。
2. **彻底消除材质误判与语义幻觉**
   - **`AVWCDRG`（水晶龙）**：直出图将低清多面体误判成满身红黄凸点疙瘩的生物表皮；映射后完整还原锐利的**几何多面体水晶切面**。
   - **`AVWPHX`（凤凰） / `AVWFBIRD`（火鸟）**：直出图只剩一团橙黄噪点火焰，难以分辨鸟形；映射后头喙、双眼、火羽和展翼姿态清晰可辨。
   - **`AVWSKEL0`（骷髅） / `AVWTITN0`（泰坦） / `AVWVAMP0`（吸血鬼）**：直出图骨骼与肌理呈泥状杂斑；映射后颅骨、肋骨、锁子甲与石像肌理干净明确。
3. **动画帧间稳定性显著增强**
   - 因战斗源帧本身结构明确，`ImageSR-2-Flash` 逐帧推理时不再随机乱猜局部纹理，光流对齐闪烁均值由 `28.04` 降至 `20.60`（下降 **26.5%**），触发闪烁 VETO 的生物数量几乎腰斩（`122 → 62`）。

### 3.4 已知边缘短板与后续微调清单

![Adventure Frame Mappings 边缘短板与低 IoU 对照](images/mapping-quality/adventure-mapping-edge-cases.png)

尽管整体收益极大，评测与肉眼排查也定位出 4 类具体短板（均适合通过微调个别映射参数或时序管线解决，**不应因此关闭映射**）：

1. **少数生物映射后体型明显缩水 / 姿态变化（需微调 `MAPPING.JSON` 裁剪框）**
   - 全量 7 项触发 `mapping_fg_iou <= 0.45` 红线的生物中，经目视逐一核查：
     - **确认存在真实观感退化（2 项）**：
       - **`AVWOGRE0`（食人魔，`fg_iou=0.35`）**：映射自 `COGRE` 后高度约缩水至原图 60–65%，站姿由微蹲变直立扛棒，在地图格内偏小。
       - **`AVWUNIX0`（独角兽，`fg_iou=0.38`）**：原版为大尺寸扬蹄奔腾姿态，映射自 `CWUNIC` 后改为四足站立且整体缩小约 30%。
     - **非实质退化（5 项）**：`AVWDFLY`（龙蝇，`0.27`）、`AVWDFIR`（烈火龙蝇，`0.37`）、`AVWPIKX0`（戟兵，`0.40`）、`AVWHARP0`（鹰身女妖，`0.41`）、`AVWNRG`（能量元素，`0.42`）主要是细长翅膀/武器位置偏移导致像素 IoU 偏低，实际清晰度与完整度仍大幅胜过直出。
2. **个别生物受战斗帧光照调色板影响出现轻度色偏**
   - 如 **`AVWGRIF`（狮鹫）** 由原版大地图暖金黄略偏向战斗帧的橄榄黄；全量 141 项的 `mapping_hist_corr` 中位数仍高达 `0.897`，整体色系一致。
3. **脚底地面投射阴影略变窄**
   - 原版 64×64 精灵带较宽的斜向地面黑影，映射战斗帧后脚底阴影更紧实（因此指标里 `alpha_edge_darkening` 偏高，实际观感干净无脏边，仅阴影范围略小）。
4. **仍有 62 项动画光流闪烁高于阈值**
   - 源于 `ImageSR-2-Flash` 对多帧动画采用逐帧独立推理，不含跨帧时序约束；映射已将闪烁 VETO 减半，若需进一步消抖需结合视频/时序超分路线。

### 3.5 复现与交互复核命令

```powershell
# 查看离线交互对比报告
start out\eval-imagesr2-adventure-mapping\index.html

# 启动带持久化人工复核的本地对比服务
python -m highresgen.tools.quality_eval.ui.server --dir out\eval-imagesr2-adventure-mapping --port 8790
```
