---
name: hd-image-quality-eval
description: >-
  Use this skill automatically whenever comparing HD upscaled images, evaluating AI
  upscaling models or parameters (e.g. Real-ESRGAN, SeedVR2, Kandinsky ImageSR, xBRZ),
  comparing direct upscaling vs clearer-source mapped replacement, inspecting animation
  flicker or portrait face quality, or generating visual image comparison pages/reports
  in this repository.
---

# HD Image Quality Evaluation Workflow

Always use the project's unified evaluation toolbox at `highresgen/tools/quality_eval/` instead of writing one-off comparison scripts or custom HTML pages.

## Standards Reference

- Read [`highresgen/tools/quality_eval/STANDARDS.md`](../../../highresgen/tools/quality_eval/STANDARDS.md) for the four-layer evaluation rubric and redline veto definitions.
- Machine-readable category weights and `WARN`/`VETO` thresholds live in [`highresgen/tools/quality_eval/standards.json`](../../../highresgen/tools/quality_eval/standards.json).

## Step-by-Step Procedure

1. **Choose the evaluation mode**:
   - `multi-model`: Same low-res input processed by different AI models, parameters, seeds, or post-processing pipelines. Enforces strict pixel-aligned back-projection (`Lab ΔE p95`, `GMSD`, `Alpha Halo/IoU`, `Face ROI`, `Static + Warped Flicker`, `Flat Noise σ`, `Ringing`).
   - `mapping`: Comparing direct upscaling of a low-res asset against replacement from a clearer mapped source. Automatically disables pixel-strict back-projection vetoes and gates on coarse alignment (`Fg IoU`, centroid shift, Lab histogram correlation), intrinsic cleanliness/detail, and temporal stability.

2. **Run the evaluation CLI**:
   - From directories:
     ```powershell
     python -m highresgen.tools.quality_eval.runner `
       --title "<comparison title>" `
       --mode multi-model `
       --orig <orig_dir> `
       --candidate ModelA=<dir_a> `
       --candidate ModelB=<dir_b> `
       --link-assets `
       --output <out_dir>
     ```
   - From an explicit manifest (supports mixed categories and multi-frame animations):
     ```powershell
     python -m highresgen.tools.quality_eval.runner --manifest <manifest.json> --output <out_dir>
     ```
   - From an existing `comparison_data.json`:
     ```powershell
     python -m highresgen.tools.quality_eval.runner --from-dataset <comparison_data.json> --link-assets --output <out_dir>
     ```

3. **Automatic Local VLM & Optional IQA**:
   - `--vlm-mode auto` (default) automatically discovers `D:\AI\local-vlm\vlm_config.json` (Qwen3-VL-8B via portable `llama-server.exe`), starts the server on demand to audit high-risk items/portraits/high-disagreement cases for facial distortion and material hallucination, and stops it on exit to free VRAM. Override with `--vlm-limit N`, `--vlm-mode all`, or `--vlm-mode off`.
   - Add `--enable-iqa` if `pyiqa` or `lpips` is installed in the Python environment (enables `DISTS` + `TOPIQ-NR`).

4. **Serve or open the reusable UI workbench**:
   - Offline: open `<out_dir>/index.html` directly (loads `eval_data.js`).
   - With persistent human review saving (`review_decisions.json`):
     ```powershell
     python -m highresgen.tools.quality_eval.ui.server --dir <out_dir> --port 8790
     ```

5. **Report results to the user**:
   - Always report per-candidate `avg_score`, `PASS / WARN / VETO` counts, and `auto_wins`.
   - Explicitly highlight **improvements**, **degradations**, and any **VETO redlines** (especially portrait face anomalies, material hallucinations, alpha edge darkening, animation flicker, and mapping misalignment).
   - Never rank models solely by raw PSNR or Laplacian energy.

6. **Record new models / schemes into repository docs**:
   - Whenever an evaluation introduces or compares a new AI model, algorithm, or parameter/processing scheme, persist the detailed findings to `highresgen/docs/model-comparison.md` and synchronously update the 2D summary matrix & changelog in `highresgen/docs/model-product-matrix.md`.
