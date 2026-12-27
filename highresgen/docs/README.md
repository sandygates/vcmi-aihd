# highresgen 设计文档导航

本目录集中存放 VCMI AI 高清 Mod 生成工具（`highresgen`）的中文设计与规范文档。

## 文档总览

| 文档 | 内容范围 | 状态 |
| --- | --- | --- |
| [architecture.md](architecture.md) | **系统架构设计**：进程拓扑、CMake 分层依赖、跨进程协议、流水线与推理后端、配置与产物布局、演进边界 | 已完成 |
| [model-product-matrix.md](model-product-matrix.md) | **AI 模型方案 × 产品方向对比推荐总表**：以「全部调研/实测模型方案 × 产品 10 大需求方向（D1–D10）× 模型自身擅长方向」呈现的全局二维矩阵、按方向反查推荐表、商用合规路线与持续维护记录 | 持续维护（与 `model-comparison.md` 同步） |
| [model-comparison.md](model-comparison.md) | **高清化模型对比、选型与商用合规记录（单一事实来源）**：传统缩放、22+ 套 X4 超分模型、视频时序路线、精修/编辑模型全量实测（含 9 模型与 SD 全代际横评）、双图跨帧迁移、人脸修复、抠图分割、SVG 探索、VLM 质检、最终路由策略与许可证/商用合规审计 | 已完成（持续维护） |
| [mapping-quality.md](mapping-quality.md) | **清晰源图映射（Mapping）画质提升评测记录**：各类映射分组相对原图直出的全量 `quality_eval` 量化数据、VLM 审计结论、目视提升与边缘短板清单（已收录 `Adventure Frame Mappings` 141 项全量实测） | 持续维护 |
| [hd-edition-comparison.md](hd-edition-comparison.md) | **ImageSR-2 Flash vs 官方 HD Edition 高清资源对比评测**：全 99 分类覆盖率对照、480 组同图量化指标、代表资产人工实看三联对比（含山脉/传送门/战斗生物/攻城/大地图映射生物/宝物/资源/火堆等）与后续优化清单 | 已完成（持续维护） |
| `pipeline.md` | 新一代流水线核心设计（目前位于 [../pipeline_next/DESIGN.md](../pipeline_next/DESIGN.md)） | 待迁移整理 |
| `pipeline-batching.md` | 批处理与远程推理适配器设计（目前位于 [../pipeline_next/batching/DESIGN.md](../pipeline_next/batching/DESIGN.md)） | 待迁移整理 |
| `generation-api.md` | 生成器分层 API 与命名管道协议（目前位于 [../realesrgan_mvp/API.md](../realesrgan_mvp/API.md)） | 待迁移整理 |
| `manifest-spec.md` | Manifest v1、打包、映射与校验规范（目前位于 [../realesrgan_mvp/manifest/MANIFEST.md](../realesrgan_mvp/manifest/MANIFEST.md)） | 待迁移整理 |
| `image-processing.md` | 图像算法、特化合成规则、H3 调色板、缓存与耗时估算（目前分散在 [../core/README.md](../core/README.md)） | 待拆分整理 |
| [web-workspace.md](web-workspace.md) | **Web 工作区与页面设计**：统一 Vite 8 + Vue 3.5 前端架构、离线静态资源与 i18n 规范、主工作区（游戏素材 / 配图替换）布局、4 个原生 Shadow DOM 子编辑器与后端 API 协议 | 已完成 |
| [TODO.md](TODO.md) | **待办清单（TODO）**：后续功能演进与资产修复待办（含双图姿势迁移能力接入、弩车特长图标朝向修正等） | 持续维护 |

## 推荐阅读顺序

1. 先读 [architecture.md](architecture.md)，掌握整个子系统的进程结构、模块依赖与核心数据流。
2. 关注流水线与推理扩展，读 `pipeline_next` 设计文档与 `API.md` / `MANIFEST.md`。
3. 关注资源映射与 Web 交互工作区，读 [web-workspace.md](web-workspace.md)（底层服务与轮廓细节可参阅 `core/web/README.md`）。
4. 关注具体 H3 图形资产（技能图标、FlagPort、地形、调色板等）的处理规则，读 `core/README.md`。
