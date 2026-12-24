"""Unit tests for the HD upscale & mapping quality evaluation toolbox."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from highresgen.tools.quality_eval.algo import (
    compute_basic_metrics,
    compute_face_metrics,
    compute_temporal_metrics,
    detect_face_roi,
    evaluate_item,
    infer_category,
    load_standards,
)
from highresgen.tools.quality_eval.algo.vlm_judge import _normalize_vlm_result
from highresgen.tools.quality_eval.runner import run_evaluation


def _make_sprite(size: int = 64, shift_x: int = 0, border_dark: bool = False) -> Image.Image:
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(im)
    pad = size // 4
    box = (pad + shift_x, pad, size - pad + shift_x, size - pad)
    fill = (180, 140, 100, 255)
    outline = (10, 10, 10, 255) if border_dark else (210, 175, 130, 255)
    draw.ellipse(box, fill=fill, outline=outline, width=max(1, size // 16))
    return im


def _make_portrait(size: int = 64, distort_face: bool = False, noisy: bool = False) -> Image.Image:
    arr = np.full((size, size, 4), (70, 95, 120, 255), dtype=np.uint8)
    im = Image.fromarray(arr, "RGBA")
    draw = ImageDraw.Draw(im)
    # Face oval in upper-center
    draw.ellipse((size * 0.25, size * 0.14, size * 0.75, size * 0.68), fill=(224, 182, 150, 255))
    # Eyes
    r = max(2, size // 18)
    if distort_face:
        draw.rectangle((size * 0.28, size * 0.22, size * 0.72, size * 0.56), fill=(30, 210, 40, 255))
    else:
        draw.ellipse((size * 0.36 - r, size * 0.34 - r, size * 0.36 + r, size * 0.34 + r), fill=(40, 35, 30, 255))
        draw.ellipse((size * 0.64 - r, size * 0.34 - r, size * 0.64 + r, size * 0.34 + r), fill=(40, 35, 30, 255))
        draw.line((size * 0.42, size * 0.54, size * 0.58, size * 0.54), fill=(150, 80, 75, 255), width=max(1, size // 32))
    if noisy:
        rng = np.random.default_rng(7)
        a = np.asarray(im, dtype=np.int16)
        noise = rng.integers(-45, 46, size=(size, size, 3))
        a[:, :, :3] = np.clip(a[:, :, :3] + noise, 0, 255)
        im = Image.fromarray(a.astype(np.uint8), "RGBA")
    return im


class QualityEvalTest(unittest.TestCase):
    def setUp(self) -> None:
        self.standards = load_standards()

    def test_category_inference(self) -> None:
        self.assertEqual(infer_category("HPL001EL.PCX", 58, 64, False), "portrait")
        self.assertEqual(infer_category("AVWPIKE.DEF", 64, 64, True, is_animation=True), "sprite_anim")
        self.assertEqual(infer_category("TBCSBACK.PCX", 800, 374, False), "scene_bg")
        self.assertEqual(infer_category("SECSK32.DEF", 32, 32, False), "ui_icon")

    def test_clean_upscale_beats_noisy_and_distorted_portrait(self) -> None:
        clean_x4 = _make_portrait(256)
        orig = clean_x4.resize((64, 64), Image.Resampling.BOX)
        noisy_x4 = _make_portrait(256, noisy=True)
        bad_face_x4 = _make_portrait(256, distort_face=True)

        roi = detect_face_roi(clean_x4, "portrait")
        self.assertIsNotNone(roi)

        metrics = {}
        for name, im in (("Clean", clean_x4), ("Noisy", noisy_x4), ("BadFace", bad_face_x4)):
            m = compute_basic_metrics(orig, im)
            m.update(compute_face_metrics(orig, im, roi))
            metrics[name] = m

        ev = evaluate_item("portrait", metrics, self.standards, eval_mode="multi-model")
        self.assertEqual(ev["auto_winner"], "Clean")
        self.assertEqual(ev["candidates"]["Clean"]["status"], "PASS")
        self.assertEqual(ev["candidates"]["Noisy"]["status"], "VETO")
        self.assertEqual(ev["candidates"]["BadFace"]["status"], "VETO")
        self.assertGreater(metrics["Noisy"]["flat_noise_sigma"], metrics["Clean"]["flat_noise_sigma"] + 10.0)

    def test_alpha_halo_and_mapping_misalignment_trigger_veto(self) -> None:
        good = _make_sprite(256, shift_x=0, border_dark=False)
        orig = good.resize((64, 64), Image.Resampling.BOX)
        dark_edge = _make_sprite(256, shift_x=0, border_dark=True)
        shifted = _make_sprite(256, shift_x=72, border_dark=False)

        m_good = compute_basic_metrics(orig, good)
        m_dark = compute_basic_metrics(orig, dark_edge)
        m_shift = compute_basic_metrics(orig, shifted)

        self.assertGreater(m_dark["alpha_edge_darkening"], m_good["alpha_edge_darkening"] + 20.0)
        self.assertLess(m_shift["mapping_fg_iou"], 0.6)

        ev = evaluate_item(
            "sprite_static",
            {"Good": m_good, "DarkEdge": m_dark, "Shifted": m_shift},
            self.standards,
            eval_mode="mapping",
        )
        self.assertEqual(ev["auto_winner"], "Good")
        self.assertEqual(ev["candidates"]["Shifted"]["status"], "VETO")

    def test_temporal_flicker_detects_static_jitter(self) -> None:
        orig_frames = [_make_sprite(64) for _ in range(3)]
        stable_frames = [_make_sprite(256) for _ in range(3)]

        rng = np.random.default_rng(123)
        flicker_frames = []
        for f in stable_frames:
            arr = np.asarray(f, dtype=np.int16)
            fg = arr[:, :, 3] > 200
            noise = rng.integers(-40, 41, size=(256, 256, 3))
            arr[fg, :3] = np.clip(arr[fg, :3] + noise[fg], 0, 255)
            flicker_frames.append(Image.fromarray(arr.astype(np.uint8), "RGBA"))

        m_stable = compute_temporal_metrics(orig_frames, stable_frames)
        m_flicker = compute_temporal_metrics(orig_frames, flicker_frames)
        self.assertLess(m_stable["static_flicker"], 1.0)
        self.assertGreater(m_flicker["static_flicker"], 15.0)

    def test_vlm_veto_integration(self) -> None:
        clean_x4 = _make_portrait(256)
        orig = clean_x4.resize((64, 64), Image.Resampling.BOX)
        m = compute_basic_metrics(orig, clean_x4)
        vlm_res = {
            "winner": "tie",
            "summary": "CandA 脸部眼神不协调且羽毛变成皮肤纹理",
            "candidates": {
                "CandA": {
                    "face_anomaly": 2,
                    "material_hallucination": 2,
                    "mapping_mismatch": 0,
                    "artifact_severity": 1,
                    "visual_score": 40,
                    "pros": [],
                    "cons": ["眼神不协调", "羽毛变成皮肤纹理"],
                }
            },
        }
        ev = evaluate_item("portrait", {"CandA": m}, self.standards, eval_mode="multi-model", vlm_result=vlm_res)
        self.assertEqual(ev["candidates"]["CandA"]["status"], "VETO")
        self.assertLessEqual(ev["candidates"]["CandA"]["final_score"], 20.0)
        self.assertTrue(any("人脸/五官畸变" in r for r in ev["candidates"]["CandA"]["veto_reasons"]))
        self.assertTrue(any("材质语义错乱" in r for r in ev["candidates"]["CandA"]["veto_reasons"]))

    def test_text_hallucination_and_face_anomaly_heavy_penalties(self) -> None:
        clean_x4 = _make_portrait(256)
        orig = clean_x4.resize((64, 64), Image.Resampling.BOX)
        m = compute_basic_metrics(orig, clean_x4)

        vlm_res = _normalize_vlm_result(
            {
                "winner": "ImageSR-2-<flash>",
                "summary": "SeedVR2 右侧岩石出现伪文字条带幻觉",
                "candidates": {
                    "ImageSR-2-<flash>": {
                        "face_anomaly": 0,
                        "text_hallucination": 0,
                        "material_hallucination": 0,
                        "artifact_severity": 0,
                        "visual_score": 92,
                    },
                    "MildText": {
                        "face_anomaly": 0,
                        "text_hallucination": 1,
                        "material_hallucination": 0,
                        "artifact_severity": 0,
                        "visual_score": 88,
                    },
                    "Seedr2-3B": {
                        "face_anomaly": 0,
                        "text_hallucination": 2,
                        "material_hallucination": 1,
                        "artifact_severity": 1,
                        "visual_score": 45,
                    },
                },
            },
            ["ImageSR-2-Flash", "MildText", "SeedVR2-3B"],
        )
        self.assertIn("ImageSR-2-Flash", vlm_res["candidates"])
        self.assertIn("SeedVR2-3B", vlm_res["candidates"])
        self.assertEqual(vlm_res["winner"], "ImageSR-2-Flash")

        ev = evaluate_item(
            "scene_bg",
            {"ImageSR-2-Flash": m, "MildText": m, "SeedVR2-3B": m},
            self.standards,
            eval_mode="multi-model",
            vlm_result=vlm_res,
        )
        self.assertEqual(ev["auto_winner"], "ImageSR-2-Flash")
        self.assertEqual(ev["candidates"]["MildText"]["status"], "WARN")
        self.assertGreater(
            ev["candidates"]["ImageSR-2-Flash"]["final_score"],
            ev["candidates"]["MildText"]["final_score"] + 15.0,
        )
        self.assertEqual(ev["candidates"]["SeedVR2-3B"]["status"], "VETO")
        self.assertLessEqual(ev["candidates"]["SeedVR2-3B"]["final_score"], 20.0)
        self.assertTrue(any("伪文字/乱码/文字条带幻觉" in r for r in ev["candidates"]["SeedVR2-3B"]["veto_reasons"]))

    def test_detailed_texture_beats_blurred_smear_upscale(self) -> None:
        # High-frequency textured tile (stone/grass pattern) downsampled to 1x,
        # compared against crisp ground-truth 4x vs blurred/smeared 4x.
        y, x = np.mgrid[0:256, 0:256].astype(np.float32)
        base = 120.0 + 28.0 * np.sin(x * 0.12) * np.cos(y * 0.12)
        fine = 18.0 * np.sin(x * 0.85 + y * 0.35) + 12.0 * np.cos(y * 0.95 - x * 0.25)
        img_f = np.clip(base + fine, 20, 235)
        rgb = np.stack([img_f, np.clip(img_f * 0.95, 0, 255), np.clip(img_f * 0.85, 0, 255)], axis=2).astype(np.uint8)
        crisp_x4 = Image.fromarray(rgb, "RGB").convert("RGBA")
        orig = crisp_x4.resize((64, 64), Image.Resampling.BOX)
        blurred_x4 = orig.resize((256, 256), Image.Resampling.BICUBIC)

        m_crisp = compute_basic_metrics(orig, crisp_x4)
        m_blur = compute_basic_metrics(orig, blurred_x4)
        self.assertTrue(m_crisp["has_texture_zone"])
        self.assertGreater(m_crisp["hf_texture_gain"], m_blur["hf_texture_gain"] + 0.8)

        ev = evaluate_item("scene_bg", {"Crisp": m_crisp, "Blurred": m_blur}, self.standards, eval_mode="multi-model")
        self.assertEqual(ev["auto_winner"], "Crisp")
        self.assertGreater(ev["candidates"]["Crisp"]["final_score"], ev["candidates"]["Blurred"]["final_score"] + 15.0)

    def test_end_to_end_runner_generates_ui_and_reports(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            orig_p = root / "orig.png"
            good_p = root / "good.png"
            bad_p = root / "bad.png"
            good_im = _make_portrait(256)
            good_im.resize((64, 64), Image.Resampling.BOX).save(orig_p)
            good_im.save(good_p)
            _make_portrait(256, distort_face=True).save(bad_p)

            out_dir = root / "report"
            report = run_evaluation(
                title="Smoke Eval",
                eval_mode="multi-model",
                cand_names=["Good", "Bad"],
                raw_items=[
                    {
                        "id": "hero_01",
                        "title": "HPL001EL.PCX",
                        "category": "portrait",
                        "is_animation": False,
                        "orig_path": orig_p,
                        "candidate_paths": {"Good": good_p, "Bad": bad_p},
                    }
                ],
                out_dir=out_dir,
                vlm_mode="off",
            )
            self.assertEqual(report["summary"]["total_items"], 1)
            self.assertEqual(report["summary"]["veto_items"], 1)
            for fname in ("index.html", "styles.css", "app.js", "eval_data.json", "eval_data.js", "summary.csv"):
                self.assertTrue((out_dir / fname).is_file(), f"Missing output file: {fname}")


if __name__ == "__main__":
    unittest.main()
