from __future__ import annotations

import argparse
import time
from pathlib import Path

import numpy as np
import onnxruntime as ort
from PIL import Image
from rembg import remove
from rembg.sessions.birefnet_general import BiRefNetSessionGeneral


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Generate precomputed CPRSMALL alpha masks with BiRefNet."
    )
    parser.add_argument("--source-dir", type=Path, required=True)
    parser.add_argument("--guide-dir", type=Path, required=True)
    parser.add_argument("--portrait-model", type=Path, required=True)
    parser.add_argument("--secondary-model", type=Path, required=True)
    parser.add_argument("--work-dir", type=Path, required=True)
    parser.add_argument("--atlas", type=Path, required=True)
    parser.add_argument("--frames", default="0-150")
    parser.add_argument("--columns", type=int, default=16)
    parser.add_argument("--resume", action="store_true")
    parser.add_argument("--reuse-predictions", action="store_true")
    return parser.parse_args()


def parse_frames(value: str) -> list[int]:
    frames: list[int] = []
    for part in value.split(","):
        if "-" in part:
            start, end = part.split("-", 1)
            frames.extend(range(int(start), int(end) + 1))
        else:
            frames.append(int(part))
    return frames


def resize_centered(
    image: Image.Image,
    size: tuple[int, int],
    resample: Image.Resampling,
) -> Image.Image:
    source_aspect = image.width / image.height
    target_aspect = size[0] / size[1]
    left = top = 0
    right = image.width
    bottom = image.height
    if source_aspect > target_aspect:
        width = max(1, round(image.height * target_aspect))
        left = (image.width - width) // 2
        right = left + width
    elif source_aspect < target_aspect:
        height = max(1, round(image.width / target_aspect))
        top = (image.height - height) // 2
        bottom = top + height
    return image.crop((left, top, right, bottom)).resize(size, resample)


def make_session(
    model_path: Path,
    providers: list[str] | None = None,
) -> BiRefNetSessionGeneral:
    class LocalBiRefNetSession(BiRefNetSessionGeneral):
        @classmethod
        def download_models(cls, *args, **kwargs):
            return model_path

    return LocalBiRefNetSession(
        model_path.stem,
        ort.SessionOptions(),
        providers=providers or ["DmlExecutionProvider", "CPUExecutionProvider"],
    )


def predict_mask(
    session: BiRefNetSessionGeneral,
    source: Image.Image,
) -> Image.Image:
    return remove(
        source,
        session=session,
        only_mask=True,
        post_process_mask=True,
    ).convert("L")


def predict_with_fallback(
    session: BiRefNetSessionGeneral,
    fallback: BiRefNetSessionGeneral | None,
    model_path: Path,
    source: Image.Image,
) -> tuple[Image.Image, BiRefNetSessionGeneral | None]:
    try:
        return predict_mask(session, source), fallback
    except Exception:
        if fallback is None:
            fallback = make_session(model_path, providers=["CPUExecutionProvider"])
        return predict_mask(fallback, source), fallback


def compose_mask(
    frame: int,
    portrait: Image.Image,
    secondary: Image.Image,
    guide: Image.Image,
    source: Image.Image,
) -> Image.Image:
    portrait_foreground = np.asarray(portrait) >= 128
    secondary_foreground = np.asarray(secondary) >= 128
    guide_alpha = np.asarray(
        resize_centered(
            guide.getchannel("A"),
            source.size,
            Image.Resampling.NEAREST,
        ),
        dtype=np.uint8,
    )
    support = guide_alpha >= 128
    if np.count_nonzero(portrait_foreground) < 1000:
        final_foreground = secondary_foreground & support
    else:
        final_foreground = (portrait_foreground | secondary_foreground) & support
    if np.count_nonzero(final_foreground) < 1000:
        final_foreground = support
    if frame in (0, 1) or np.count_nonzero(final_foreground) < 1000:
        final_foreground[:] = False
    return Image.fromarray(
        final_foreground.astype(np.uint8) * 255,
        mode="L",
    )


def main() -> None:
    args = parse_args()
    frames = parse_frames(args.frames)
    args.work_dir.mkdir(parents=True, exist_ok=True)
    portrait_session = (
        None
        if args.reuse_predictions
        else make_session(args.portrait_model)
    )
    secondary_session = (
        None
        if args.reuse_predictions
        else make_session(args.secondary_model)
    )
    portrait_fallback = None
    secondary_fallback = None

    masks: dict[int, Image.Image] = {}
    tile_size: tuple[int, int] | None = None
    start_time = time.monotonic()
    for completed, frame in enumerate(frames, start=1):
        portrait_path = args.work_dir / f"portrait-{frame:05d}.png"
        secondary_path = args.work_dir / f"secondary-{frame:05d}.png"
        final_path = args.work_dir / f"mask-{frame:05d}.png"
        source = Image.open(
            args.source_dir / f"000_{frame:05d}.PNG"
        ).convert("RGB")
        guide = Image.open(
            args.guide_dir / f"000_{frame:05d}.PNG"
        ).convert("RGBA")

        if (
            args.resume
            and final_path.exists()
            and not args.reuse_predictions
        ):
            final = Image.open(final_path).convert("L")
        elif (
            args.reuse_predictions
            and portrait_path.exists()
            and secondary_path.exists()
        ):
            portrait = Image.open(portrait_path).convert("L")
            secondary = Image.open(secondary_path).convert("L")
            final = compose_mask(
                frame,
                portrait,
                secondary,
                guide,
                source,
            )
            final.save(final_path)
        else:
            if portrait_session is None or secondary_session is None:
                raise RuntimeError(
                    f"Missing cached predictions for frame {frame}."
                )
            portrait, portrait_fallback = predict_with_fallback(
                portrait_session,
                portrait_fallback,
                args.portrait_model,
                source,
            )
            secondary, secondary_fallback = predict_with_fallback(
                secondary_session,
                secondary_fallback,
                args.secondary_model,
                source,
            )
            portrait.save(portrait_path)
            secondary.save(secondary_path)
            final = compose_mask(
                frame,
                portrait,
                secondary,
                guide,
                source,
            )
            final.save(final_path)

        if final.size != 0:
            if tile_size is None:
                tile_size = final.size
            elif final.size != tile_size:
                raise RuntimeError(
                    f"Frame {frame} mask size {final.size} differs from {tile_size}."
                )
        masks[frame] = final
        elapsed = time.monotonic() - start_time
        average = elapsed / completed
        remaining = average * (len(frames) - completed)
        coverage = np.count_nonzero(np.asarray(final) >= 128) / (
            final.width * final.height
        )
        print(
            f"[{completed}/{len(frames)}] frame={frame}"
            f" coverage={coverage:.3f}"
            f" elapsed={elapsed:.1f}s remaining={remaining:.1f}s",
            flush=True,
        )

    if tile_size is None:
        raise RuntimeError("No masks were generated.")
    rows = (max(frames) + args.columns) // args.columns
    atlas = Image.new(
        "L",
        (args.columns * tile_size[0], rows * tile_size[1]),
        color=0,
    )
    for frame, mask in masks.items():
        x = (frame % args.columns) * tile_size[0]
        y = (frame // args.columns) * tile_size[1]
        atlas.paste(mask, (x, y))
    args.atlas.parent.mkdir(parents=True, exist_ok=True)
    atlas.save(args.atlas, optimize=True)
    print(f"Saved {args.atlas} ({atlas.width}x{atlas.height})")


if __name__ == "__main__":
    main()
