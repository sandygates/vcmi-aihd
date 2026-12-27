# 渐进式合成映射 JSON 配置规范

本文档定义 `config/aihd/<mod>/<config>/Mapping/<方案>/MAPPING.JSON` 中**多图/多次放置合成映射**的渐进式 JSON 格式规范及其底层 DAG（有向无环图）编译规则。

设计原则：
- **简单处理，配置简单**：普通 1 对 1 替换无需任何额外样板；单源多次贴放无需重复声明 `inputs`。
- **复杂处理，按需展开**：单次放置独立处理（镜像、旋转、透明度、适配方式、裁切）直接写在对应 `placements[i]` 上；多图片源（`sources`）与一源多片段（`parts`）按需引入。
- **100% 向后兼容**：完全兼容现有 `MAPPING.JSON`（`version: 1`）与旧的 `inputs: [{ role: "foregroundN", ... }]` 写法。

---

## 一、四级渐进式写法

### 第 0 级：简单 1 对 1 替换

与现有格式完全一致，不需要写 `sources`、`parts` 或 `placements`：

```json
{
  "source": "DATA/H3SPRITE.LOD|IMRL82.DEF:0:1",
  "target": "DATA/H3SPRITE.LOD|IMRL42.DEF:0:1",
  "process": {
    "fit": "COVER"
  }
}
```

### 第 1 级：同一小图多次贴放（如 `IMRL22 0:0`）

只需填写 `placements` 数组，数组顺序即为**从底到顶的先后叠放顺序**（后一项覆盖前一项）。底层只对 `source` 执行一次超分、抠图与裁边，然后复用到所有放置框：

```json
{
  "source": "DATA/H3SPRITE.LOD|IMRL82.DEF:0:2",
  "target": "DATA/H3SPRITE.LOD|IMRL22.DEF:0:0",
  "process": {
    "background": "clean-target",
    "cutout": "MANUAL",
    "placements": [
      { "x": 0, "y": 1, "width": 13, "height": 10 },
      { "x": 4, "y": 1, "width": 13, "height": 10 },
      { "x": 9, "y": 1, "width": 13, "height": 10 }
    ]
  }
}
```

> 若目标图本身是透明底板，**省略 `"background"`** 即可，默认在透明画布上按顺序贴放。

### 第 2 级：单次放置的独立处理

任意 `placements[i]` 均可附加独立的几何/显示属性，互不影响：

```json
"placements": [
  { "x": 0, "y": 1, "width": 13, "height": 10 },
  { "x": 4, "y": 1, "width": 13, "height": 10, "flipX": true, "opacity": 0.85 },
  { "x": 9, "y": 1, "width": 13, "height": 10, "fit": "COVER", "rotate": -8 }
]
```

### 第 3 级：多图片源与一源多片段（预留扩展格式）

当一张成品需要引用**多个图片源**，或从**同一源图拆分出多个片段**时，按需添加可选的 `sources` 与 `parts`（目前编辑器 UI 暂未开放，但后端解析器已预留兼容）：

```json
{
  "source": "DATA/H3SPRITE.LOD|IMRL82.DEF:0:2",
  "target": "DATA/H3SPRITE.LOD|EXAMPLE.DEF:0:0",
  "process": {
    "sources": {
      "main": "DATA/H3SPRITE.LOD|IMRL82.DEF:0:2",
      "frame": "DATA/H3SPRITE.LOD|BORDER.DEF:0:0"
    },
    "parts": {
      "wing": {
        "source": "main",
        "cutout": "MANUAL",
        "mask": "mask/DATA/H3SPRITE.LOD/IMRL82.DEF/0_2_wing.PNG",
        "trim": 16
      },
      "head": {
        "source": "main",
        "crop": { "x": 10, "y": 0, "width": 40, "height": 40 },
        "cutout": "MANUAL",
        "mask": "mask/DATA/H3SPRITE.LOD/IMRL82.DEF/0_2_head.PNG"
      }
    },
    "background": "clean-target",
    "placements": [
      { "part": "wing", "x": 0, "y": 1, "width": 13, "height": 10 },
      { "part": "wing", "x": 9, "y": 1, "width": 13, "height": 10, "flipX": true },
      { "part": "head", "x": 4, "y": 0, "width": 14, "height": 12 },
      { "source": "frame", "x": 0, "y": 0, "width": 22, "height": 12, "fit": "STRETCH" }
    ]
  }
}
```

---

## 二、字段参考

### 2.1 `process` 顶层合成相关字段

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `background` | `"transparent"` / `"none"` / `"clean-target"` / `"target"` | 省略（透明画布） | 仅在启用 `placements` 时决定底板来源：`clean-target` 从目标图跨帧去前景重建干净底图并超分；省略或 `transparent` / `none` 则创建与目标同尺寸的透明画布 |
| `placements` | `Placement[]` | 无 | 按先后顺序叠放到目标画布上的放置列表；数组非空时启用合成模式 |
| `sources` | `Record<string, string>` | 隐式 `{ "main": entry.source }` | 预留多图片源字典（键为别名，值为 VCMI 物理资源引用） |
| `parts` | `Record<string, PartSpec>` | 隐式默认片段 | 预留片段字典：从 `sources` 派生多个可复用片段 |

### 2.2 `Placement` 字段

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `x`, `y` | `number` | `0` | 放置框左上角在目标 1× 坐标系下的位置（支持整数与小数，如 `4.25`） |
| `width`, `height` | `number` (> 0) | 必填 | 放置框在目标 1× 坐标系下的宽高（支持整数与小数） |
| `fit` | `"ASPECT_FIT"` / `"COVER"` / `"STRETCH"` | 继承顶层 `process.fit`（默认 `ASPECT_FIT`） | 本次放置如何将片段适配进放置框 |
| `crop` | `{ x, y, width, height }` | 无 | 仅对本次放置额外裁切（片段源 1× 坐标系） |
| `flipX` | `boolean` | `false`（第 0 项兼容继承 `process.flipX`） | 水平镜像 |
| `flipY` | `boolean` | `false` | 垂直镜像 |
| `rotate` | `number` | `0` | 顺时针旋转角度（单位：度，绕放置框中心旋转） |
| `opacity` | `number` (`0..1`) | `1.0` | 本次放置的不透明度 |
| `part` | `string` | 隐式默认片段 | 预留：引用 `process.parts` 中定义的片段 ID |
| `source` | `string` | 无 | 预留：直接引用 `process.sources` 中的源别名或资源路径 |

### 2.3 `PartSpec` 字段（预留）

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `source` | `string` | `"main"` | 引用 `process.sources` 的键（或直接写资源引用） |
| `cutout` | `"NONE"` / `"MANUAL"` | 继承 `process.cutout` | 该片段的抠图方式（历史 `"AUTO"` 自动按 `"MANUAL"` 处理） |
| `mask` | `string` | 按源图在顶层 `masks` 中查找 | 手工遮罩 PNG 的相对路径 |
| `crop` | `{ x, y, width, height }` | 无 | 源图 1× 坐标系裁切框 |
| `trim` | `0..255` / `false` / `null` | 继承 `process.trim` | 裁去透明边的 Alpha 阈值 |

### 2.4 隐式默认与向后兼容规则

当 `placements[i]` 未指定 `part` 或 `source` 时，按以下优先级解析输入：
1. 若存在旧格式 `inputs` 中的 `foreground{i}`（`i >= 1`），沿用该输入图层（与旧版行为一致）。
2. 否则复用顶层 `source` 经片段阶段（超分 + 抠图 + 裁边）生成的默认片段，避免重复超分与抠图。

---

## 三、底层 DAG 执行模型（`operations[]`）

`HighResMappingModel` 在生成执行清单时，将上述 JSON 统一编译为带可选 `output` 节点名的 `ManifestMappingOperation` 序列，交给 `MappingProcessor` 执行：

1. **DAG 节点输出（`output`）**：每个算子新增可选字段 `output`。省略时原地覆盖输入层（兼容全部旧清单）；填写时将结果写入 `images[output]`，支持任意中间结果复用与分叉。
2. **新增通用算子与参数**：
   - `blank`：创建指定尺寸的透明画布写入 `output`（支持 `scaleWithOutput`）。
   - `rotate`：按 `angle`（顺时针度数）绕中心双线性旋转图像，输出扩展外接框。
   - `composite` 新增 `opacity`（`0..1`）与 `anchor: "box-center"`（便于旋转后依然以放置框中心对齐），几何字段支持小数坐标并按 `outputScale` 缩放取整。
3. **典型编译结果（`IMRL22 0:0`）**：
   - 底板：`clean-background(target) -> upscale -> resize(22x12, scaleWithOutput) -> output: "bg"`
   - 共享片段（只算一次）：`upscale(source) -> mask(mask) -> trim(16) -> output: "part:main"`
   - 3 次放置（每次从 `"part:main"` 分叉）：
     - `fit("part:main", 13x10, output: "placement:0") -> composite("placement:0" onto "bg" at 0, 1)`
     - `fit("part:main", 13x10, output: "placement:1") -> composite("placement:1" onto "bg" at 4, 1)`
     - `fit("part:main", 13x10, output: "placement:2") -> composite("placement:2" onto "bg" at 9, 1)`
