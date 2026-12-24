# highresgen 设计文档导航

本目录集中存放 VCMI AI 高清 Mod 生成工具（`highresgen`）的中文设计与规范文档。

## 文档总览

| 文档 | 内容范围 | 状态 |
| --- | --- | --- |
| [architecture.md](architecture.md) | **系统架构设计**：进程拓扑、CMake 分层依赖、跨进程协议、流水线与推理后端、配置与产物布局、演进边界 | 已完成 |
| [model-comparison.md](model-comparison.md) | **高清化模型对比、选型与商用合规记录（单一事实来源）**：传统缩放、22+ 套 X4 超分模型、视频时序路线、精修/编辑模型全量实测（含 6 模型 Apache-2.0 替代横评）、人脸修复、抠图分割、SVG 探索、VLM 质检、最终路由策略与许可证/商用合规审计 | 已完成（持续维护） |
| [mapping-quality.md](mapping-quality.md) | **清晰源图映射（Mapping）画质提升评测记录**：各类映射分组相对原图直出的全量 `quality_eval` 量化数据、VLM 审计结论、目视提升与边缘短板清单（已收录 `Adventure Frame Mappings` 141 项全量实测） | 持续维护 |
| `pipeline.md` | 新一代流水线核心设计（目前位于 [../pipeline_next/DESIGN.md](../pipeline_next/DESIGN.md)） | 待迁移整理 |
| `pipeline-batching.md` | 批处理与远程推理适配器设计（目前位于 [../pipeline_next/batching/DESIGN.md](../pipeline_next/batching/DESIGN.md)） | 待迁移整理 |
| `generation-api.md` | 生成器分层 API 与命名管道协议（目前位于 [../realesrgan_mvp/API.md](../realesrgan_mvp/API.md)） | 待迁移整理 |
| `manifest-spec.md` | Manifest v1、打包、映射与校验规范（目前位于 [../realesrgan_mvp/manifest/MANIFEST.md](../realesrgan_mvp/manifest/MANIFEST.md)） | 待迁移整理 |
| `image-processing.md` | 图像算法、特化合成规则、H3 调色板、缓存与耗时估算（目前分散在 [../core/README.md](../core/README.md)） | 待拆分整理 |
| `web-workspace.md` | Web 服务、HTML 主页面与轮廓/DEF 配对编辑器设计（目前位于 [../core/web/MAIN_PAGE_DESIGN.md](../core/web/MAIN_PAGE_DESIGN.md) 与 [../core/web/README.md](../core/web/README.md)） | 待整合整理 |

## 推荐阅读顺序

1. 先读 [architecture.md](architecture.md)，掌握整个子系统的进程结构、模块依赖与核心数据流。
2. 关注流水线与推理扩展，读 `pipeline_next` 设计文档与 `API.md` / `MANIFEST.md`。
3. 关注资源映射与 Web 交互工作区，读 `MAIN_PAGE_DESIGN.md` 与 `core/web/README.md`。
4. 关注具体 H3 图形资产（技能图标、FlagPort、地形、调色板等）的处理规则，读 `core/README.md`。
