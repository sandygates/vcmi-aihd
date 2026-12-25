# Highresgen Guidelines

## Image Comparison & Quality Evaluation (Mandatory Default)

Do not create ad-hoc Python comparison scripts or one-off HTML comparison pages when comparing upscaled images, model/parameter variants, post-processing changes, or mapped replacement outputs.

Always use `highresgen/tools/quality_eval/`:

1. **Standards**: Follow [`tools/quality_eval/STANDARDS.md`](tools/quality_eval/STANDARDS.md) and [`tools/quality_eval/standards.json`](tools/quality_eval/standards.json). Adjust thresholds in `standards.json` rather than hardcoding values in scripts.
2. **Algorithm & Runner**: Run `python -m highresgen.tools.quality_eval.runner`:
   - Use `--mode multi-model` when comparing different AI models, seeds, or post-processing settings on the same low-res input.
   - Use `--mode mapping` when comparing direct upscaling against clearer-source mapped replacement (switches pixel-strict back-projection vetoes to coarse silhouette/centroid/color alignment + intrinsic cleanliness/detail gating).
   - `--vlm-mode auto` is enabled by default: `runner.py` automatically detects `D:\AI\local-vlm\vlm_config.json` (or `VLM_BASE_URL` / `VLM_MODEL`), launches `llama-server.exe` on demand for high-risk/portrait semantic auditing, and terminates it on exit so 0 MB VRAM stays occupied. Pass `--vlm-mode off` only when GPU VRAM is actively needed by another heavy generator. Add `--enable-iqa` when `pyiqa`/`lpips` is available.
3. **UI Workbench**: Present visual comparisons via the generated `index.html` (offline-compatible via `eval_data.js`) or `python -m highresgen.tools.quality_eval.ui.server --dir <report_dir> --port <port>` (persists human review verdicts and redline veto tags to `review_decisions.json`).
4. **Reporting**: Summarize per-candidate `PASS / WARN / VETO` counts, average score, specific veto reasons (especially high-sensitivity portrait face issues, alpha halos, and animation flicker), and concrete improvements vs degradations.

## Model & Scheme Comparison Recording (Mandatory)

Whenever a new AI model, traditional algorithm, preprocessing/postprocessing variant, or pipeline scheme is surveyed or benchmarked in `highresgen/`:

1. Record detailed benchmark metrics, visual observations, hardware/VRAM behavior, and commercial license verification in [`docs/model-comparison.md`](docs/model-comparison.md).
2. Synchronously update the 2D summary matrix in [`docs/model-product-matrix.md`](docs/model-product-matrix.md) (add/update the entry in Table 1A or Table 1B with its suitable direction, commercial compliance, 8 GB status, and D1–D10 product-direction ratings; update Table 2 if recommendations change; append a dated row to the Changelog).
