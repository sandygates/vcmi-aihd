#!/usr/bin/env python3

import argparse
import csv
import json
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont


CHECKER_LIGHT = (196, 196, 196, 255)
CHECKER_DARK = (148, 148, 148, 255)
PANEL = (32, 35, 39, 255)
TEXT = (236, 239, 243, 255)


def checkerboard(size, cell=16):
    image = Image.new("RGBA", size, CHECKER_LIGHT)
    draw = ImageDraw.Draw(image)
    for y in range(0, size[1], cell):
        for x in range(0, size[0], cell):
            if ((x // cell) + (y // cell)) % 2:
                draw.rectangle((x, y, x + cell - 1, y + cell - 1), fill=CHECKER_DARK)
    return image


def on_checker(image):
    image = image.convert("RGBA")
    background = checkerboard(image.size)
    background.alpha_composite(image)
    return background.convert("RGB")


def load_image(path):
    image = Image.open(path).convert("RGBA")
    image.load()
    return image


def image_pixels(image):
    get_flattened_data = getattr(image, "get_flattened_data", None)
    return list(get_flattened_data() if get_flattened_data else image.getdata())


def fit_tile(image, size, nearest=False):
    image = image.convert("RGBA")
    scale = min(size[0] / image.width, size[1] / image.height)
    resized = image.resize(
        (max(1, round(image.width * scale)), max(1, round(image.height * scale))),
        Image.Resampling.NEAREST if nearest else Image.Resampling.LANCZOS,
    )
    tile = checkerboard(size)
    tile.alpha_composite(resized, ((size[0] - resized.width) // 2, (size[1] - resized.height) // 2))
    return tile


def diff_image(old, new):
    if old.size != new.size:
        new = new.resize(old.size, Image.Resampling.LANCZOS)
    difference = ImageChops.difference(old, new)
    channels = difference.split()
    intensity = ImageChops.lighter(ImageChops.lighter(channels[0], channels[1]), channels[2])
    intensity = ImageChops.lighter(intensity, channels[3])
    amplified = intensity.point(lambda value: min(255, value * 4))
    heat = Image.new("RGBA", old.size, (0, 0, 0, 255))
    heat.putalpha(amplified)
    heat.putdata(
        [
            (min(255, alpha * 2), 20, max(20, 220 - alpha), alpha)
            for red, green, blue, alpha in image_pixels(heat)
        ]
    )
    background = on_checker(old).convert("RGBA")
    background.alpha_composite(heat)
    return background.convert("RGB")


def compare_pixels(old, new):
    if old.size != new.size:
        new = new.resize(old.size, Image.Resampling.LANCZOS)
    old_data = image_pixels(old)
    new_data = image_pixels(new)
    alpha_changed = 0
    color_changed = 0
    total_delta = 0
    maximum_delta = 0
    for old_pixel, new_pixel in zip(old_data, new_data):
        alpha_delta = abs(old_pixel[3] - new_pixel[3])
        color_delta = max(abs(old_pixel[index] - new_pixel[index]) for index in range(3))
        delta = max(alpha_delta, color_delta)
        alpha_changed += alpha_delta != 0
        color_changed += color_delta != 0 and old_pixel[3] != 0 and new_pixel[3] != 0
        total_delta += delta
        maximum_delta = max(maximum_delta, delta)
    pixel_count = len(old_data)
    return {
        "alpha_changed_pixels": alpha_changed,
        "color_changed_pixels": color_changed,
        "changed_ratio": (alpha_changed + color_changed) / max(1, pixel_count),
        "mean_delta": total_delta / max(1, pixel_count),
        "max_delta": maximum_delta,
    }


def font(size):
    path = Path("C:/Windows/Fonts/segoeui.ttf")
    if path.exists():
        return ImageFont.truetype(str(path), size)
    return ImageFont.load_default()


def make_sheet(rows, output, title):
    tile = (430, 360)
    label_width = 230
    header_height = 70
    row_height = tile[1] + 62
    width = label_width + tile[0] * 4
    height = header_height + row_height * len(rows)
    sheet = Image.new("RGBA", (width, height), PANEL)
    draw = ImageDraw.Draw(sheet)
    title_font = font(28)
    header_font = font(18)
    label_font = font(17)
    detail_font = font(14)
    draw.text((24, 18), title, fill=TEXT, font=title_font)
    headers = ("LOW RESOLUTION", "BASELINE", "MERGED", "DIFF x4")
    for index, header in enumerate(headers):
        x = label_width + index * tile[0] + 10
        draw.text((x, 38), header, fill=TEXT, font=header_font)

    for row_index, row in enumerate(rows):
        y = header_height + row_index * row_height
        draw.text((18, y + 12), row["name"], fill=TEXT, font=label_font)
        detail = row["detail"]
        for line_index, line in enumerate(detail.splitlines()):
            draw.text((18, y + 44 + line_index * 19), line, fill=(178, 186, 195, 255), font=detail_font)
        images = (
            row["low"],
            row["baseline"],
            row["merged"],
            row["diff"],
        )
        for column, image in enumerate(images):
            x = label_width + column * tile[0] + 10
            sheet.alpha_composite(image, (x, y))
            draw.rectangle(
                (x - 1, y - 1, x + tile[0] - 10, y + tile[1] - 1),
                outline=(78, 84, 92, 255),
                width=1,
            )
    sheet.convert("RGB").save(output, quality=95)


def output_paths(resource_path, baseline_root, merged_root, low_frames):
    if resource_path.startswith("DATA/"):
        stem = resource_path[5:]
        return (
            low_frames[:1],
            [baseline_root / "content" / "DATA2X" / f"{stem}.PNG"],
            [merged_root / "content" / "DATA2X" / f"{stem}.PNG"],
        )
    stem = resource_path[8:]
    baseline_frames = sorted((baseline_root / "content" / "SPRITES2X" / stem).glob("*_*.PNG"))
    merged_frames = sorted((merged_root / "content" / "SPRITES2X" / stem).glob("*_*.PNG"))
    return low_frames, baseline_frames, merged_frames


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--lowres", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--merged", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)

    selected = [
        "DATA/ADSTATHR",
        "DATA/MAINMENU",
        "SPRITES/ILCK22",
        "SPRITES/ILCK30",
        "SPRITES/IMRL30",
        "SPRITES/RESOURCE",
        "SPRITES/SMALRES",
        "SPRITES/CPRSMALL",
        "SPRITES/FLAGPORT",
    ]
    metrics = []
    sheets = []
    low_directories = sorted(directory for directory in args.lowres.iterdir() if directory.is_dir())
    for low_directory in low_directories:
        resource = low_directory.name.replace("_", "/", 1)
        low_frames = sorted(low_directory.glob("frame-*.PNG"))
        lows, baselines, mergeds = output_paths(resource, args.baseline, args.merged, low_frames)
        count = min(len(lows), len(baselines), len(mergeds))
        resource_metrics = []
        for frame_index in range(count):
            low = load_image(lows[frame_index])
            baseline = load_image(baselines[frame_index])
            merged = load_image(mergeds[frame_index])
            statistics = compare_pixels(baseline, merged)
            metric = {
                "resource": resource,
                "frame": frame_index,
                "baseline": str(baselines[frame_index]),
                "merged": str(mergeds[frame_index]),
                **statistics,
            }
            metrics.append(metric)
            resource_metrics.append(metric)

        if resource in selected and count:
            representative = max(
                resource_metrics,
                key=lambda item: item["changed_ratio"],
            )
            frame_index = representative["frame"]
            low = load_image(lows[frame_index])
            baseline = load_image(baselines[frame_index])
            merged = load_image(mergeds[frame_index])
            statistics = compare_pixels(baseline, merged)
            row = {
                "name": f"{resource} frame {frame_index}",
                "detail": (
                    f"alpha px: {statistics['alpha_changed_pixels']}\n"
                    f"color px: {statistics['color_changed_pixels']}\n"
                    f"max delta: {statistics['max_delta']}"
                ),
                "low": fit_tile(low, (420, 350), nearest=True),
                "baseline": fit_tile(baseline, (420, 350)),
                "merged": fit_tile(merged, (420, 350)),
                "diff": fit_tile(diff_image(baseline, merged).convert("RGBA"), (420, 350)),
            }
            sheets.append(row)
            make_sheet([row], args.output / f"{resource.replace('/', '_')}-comparison.png", resource)

    make_sheet(sheets, args.output / "overview-comparison.png", "Cutout algorithm merge: baseline vs merged")

    with (args.output / "comparison-metrics.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=metrics[0].keys())
        writer.writeheader()
        writer.writerows(metrics)

    summary = {
        "resource_count": len(low_directories),
        "frame_count": len(metrics),
        "alpha_changed_frames": sum(item["alpha_changed_pixels"] > 0 for item in metrics),
        "color_changed_frames": sum(item["color_changed_pixels"] > 0 for item in metrics),
        "max_delta": max((item["max_delta"] for item in metrics), default=0),
        "mean_changed_ratio": sum(item["changed_ratio"] for item in metrics) / max(1, len(metrics)),
    }
    (args.output / "comparison-summary.json").write_text(
        json.dumps(summary, indent=2),
        encoding="utf-8",
    )
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
