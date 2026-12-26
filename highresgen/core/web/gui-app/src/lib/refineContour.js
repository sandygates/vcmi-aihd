import { t } from "./i18n.js";

export function hasFixedSeedValue(value) {
  return typeof value === "number" && Number.isInteger(value) && value >= 0;
}

export function parseSeedInputText(raw) {
  const text = String(raw ?? "").trim();
  if (!text) {
    return null;
  }
  if (!/^\d+$/.test(text)) {
    throw new Error(t("aiConfig.errorSeedInvalid"));
  }
  const parsed = Number(text);
  if (!Number.isSafeInteger(parsed) || parsed < 0 || parsed > 2147483647) {
    throw new Error(t("aiConfig.errorSeedRange"));
  }
  return parsed;
}

export function parseIntInRange(rawValue, fallback, minVal, maxVal) {
  const text = String(rawValue ?? "").trim();
  if (!text) {
    return fallback;
  }
  const numeric = Number(text);
  if (!Number.isFinite(numeric)) {
    return fallback;
  }
  return Math.max(minVal, Math.min(maxVal, Math.round(numeric)));
}

export function normalizedResourceFrameSeeds(resource) {
  const raw = resource?.frameSeeds;
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) {
    return {};
  }
  const result = {};
  for (const [key, value] of Object.entries(raw)) {
    const frameNumber = Number(key);
    if (Number.isInteger(frameNumber) && frameNumber >= 1 && hasFixedSeedValue(value)) {
      result[String(frameNumber)] = value;
    }
  }
  return result;
}

export function fixedFrameSeedEntries(resource) {
  const map = normalizedResourceFrameSeeds(resource);
  return Object.entries(map)
    .map(([key, value]) => [Number(key), value])
    .filter(([frameNumber, value]) =>
      Number.isInteger(frameNumber) && frameNumber >= 1 && hasFixedSeedValue(value)
    )
    .sort((a, b) => a[0] - b[0]);
}

export function normalizeRefineContours(rawContours) {
  if (!Array.isArray(rawContours)) {
    return [];
  }
  const result = [];
  for (const entry of rawContours) {
    if (!entry || typeof entry !== "object" || !Array.isArray(entry.points)) {
      continue;
    }
    const points = [];
    for (const pair of entry.points) {
      if (!Array.isArray(pair) || pair.length !== 2) {
        continue;
      }
      const x = Number(pair[0]);
      const y = Number(pair[1]);
      if (Number.isFinite(x) && Number.isFinite(y)) {
        points.push([Math.round(x * 100) / 100, Math.round(y * 100) / 100]);
      }
    }
    if (points.length >= 3) {
      result.push({
        include: entry.include !== false,
        points,
      });
    }
  }
  return result;
}

export function cloneRefineContours(contours) {
  return (contours || []).map((contour) => ({
    include: contour.include !== false,
    points: (contour.points || []).map(([x, y]) => [x, y]),
  }));
}

export function normalizedSingleRefine(raw, defaultRefineSeed = 42) {
  if (!raw || typeof raw !== "object") {
    return null;
  }
  const prompt = String(raw.prompt ?? "").trim();
  if (!prompt) {
    return null;
  }
  const seed = hasFixedSeedValue(raw.seed) ? raw.seed : defaultRefineSeed;
  const model = String(raw.model || "flux2-klein-4b");
  const defaultSteps =
    model === "qwen-image-2.1-turbo" || model === "qwen-image-edit-2511" ? 8 : 4;
  return {
    prompt,
    seed,
    model,
    steps: Number.isInteger(raw.steps) ? raw.steps : defaultSteps,
    cfg: typeof raw.cfg === "number" ? raw.cfg : 1.0,
    resolution: Number.isInteger(raw.resolution) ? raw.resolution : 640,
    tiled: Boolean(raw.tiled),
    tileOverlap: Number.isInteger(raw.tileOverlap) ? raw.tileOverlap : 256,
    contextPadding: Number.isInteger(raw.contextPadding) ? raw.contextPadding : 160,
    feather: Number.isInteger(raw.feather) ? raw.feather : 16,
    matting: Boolean(raw.matting),
    preserveColor: Boolean(raw.preserveColor),
    referenceImage: String(raw.referenceImage || ""),
    contours: normalizeRefineContours(raw.contours),
  };
}

export function normalizedResourceFrameRefines(resource, defaultRefineSeed = 42) {
  const raw = resource?.frameRefines;
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) {
    return {};
  }
  const result = {};
  for (const [key, value] of Object.entries(raw)) {
    const frameNumber = Number(key);
    const parsed = normalizedSingleRefine(value, defaultRefineSeed);
    if (Number.isInteger(frameNumber) && frameNumber >= 1 && parsed) {
      result[String(frameNumber)] = parsed;
    }
  }
  return result;
}

export function fixedFrameRefineEntries(resource, defaultRefineSeed = 42) {
  const map = normalizedResourceFrameRefines(resource, defaultRefineSeed);
  return Object.entries(map)
    .map(([key, value]) => [Number(key), value])
    .sort((a, b) => a[0] - b[0]);
}

export function parseFloatInRange(rawValue, fallback, minVal, maxVal) {
  const text = String(rawValue ?? "").trim();
  if (!text) {
    return fallback;
  }
  const numeric = Number(text);
  if (!Number.isFinite(numeric)) {
    return fallback;
  }
  return Math.round(Math.max(minVal, Math.min(maxVal, numeric)) * 100) / 100;
}

export function normalizedSingleEdgeFeather(raw) {
  if (!raw || typeof raw !== "object") {
    return null;
  }
  const contours = normalizeRefineContours(raw.contours);
  if (!contours.some((c) => c.include)) {
    return null;
  }
  const width = parseFloatInRange(raw.width, 2.0, 0.5, 32.0);
  return {
    width,
    background: String(raw.background || ""),
    offsetX: Number.isInteger(raw.offsetX) ? raw.offsetX : null,
    offsetY: Number.isInteger(raw.offsetY) ? raw.offsetY : null,
    contours,
  };
}

export function normalizedResourceFrameEdgeFeathers(resource) {
  const raw = resource?.frameEdgeFeathers;
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) {
    return {};
  }
  const result = {};
  for (const [key, value] of Object.entries(raw)) {
    const frameNumber = Number(key);
    const parsed = normalizedSingleEdgeFeather(value);
    if (Number.isInteger(frameNumber) && frameNumber >= 1 && parsed) {
      result[String(frameNumber)] = parsed;
    }
  }
  return result;
}

export function fixedFrameEdgeFeatherEntries(resource) {
  const map = normalizedResourceFrameEdgeFeathers(resource);
  return Object.entries(map)
    .map(([key, value]) => [Number(key), value])
    .sort((a, b) => a[0] - b[0]);
}

function computeRefineAxisSpans(start, length, resolution, overlap) {
  const maxTile = Math.max(64, Math.round(resolution * 1.15));
  if (length <= maxTile) {
    return [[start, start + length]];
  }
  const effOverlap = Math.min(Math.max(0, overlap), Math.floor(maxTile / 2));
  const stride = Math.max(1, maxTile - effOverlap);
  const count = Math.max(2, Math.ceil((length - effOverlap) / stride));
  const tileLen = Math.min(
    length,
    Math.max(64, Math.ceil((length + (count - 1) * effOverlap) / count))
  );
  const step = (length - tileLen) / (count - 1);
  const spans = [];
  for (let idx = 0; idx < count; idx += 1) {
    let a = start + Math.round(idx * step);
    const b = Math.min(start + length, a + tileLen);
    a = Math.max(start, b - tileLen);
    spans.push([a, b]);
  }
  return spans;
}

export function computeRefinePreviewTiles({
  sourceWidth,
  sourceHeight,
  generatedFactor,
  resolution,
  tiled,
  tileOverlap,
  contextPadding,
  contours,
}) {
  const srcW = Number(sourceWidth || 0);
  const srcH = Number(sourceHeight || 0);
  if (!srcW || !srcH) {
    return { tiles: [], cols: 0, rows: 0 };
  }
  const outScale = Math.max(2, Number(generatedFactor || 4));
  const origW = srcW * outScale;
  const origH = srcH * outScale;
  const res = parseIntInRange(resolution, 640, 256, 1536);
  const overlap = parseIntInRange(tileOverlap, 256, 0, 1024);
  const padding = parseIntInRange(contextPadding, 160, 0, 2048);

  const includePts = [];
  for (const c of contours || []) {
    if (c.include) {
      for (const [x, y] of c.points || []) {
        includePts.push([x * outScale, y * outScale]);
      }
    }
  }
  let rx0 = 0;
  let ry0 = 0;
  let rx1 = origW;
  let ry1 = origH;
  if (includePts.length > 0) {
    const minX = Math.min(...includePts.map((p) => p[0]));
    const maxX = Math.max(...includePts.map((p) => p[0]));
    const minY = Math.min(...includePts.map((p) => p[1]));
    const maxY = Math.max(...includePts.map((p) => p[1]));
    rx0 = Math.max(0, Math.floor(minX) - padding);
    ry0 = Math.max(0, Math.floor(minY) - padding);
    rx1 = Math.min(origW, Math.ceil(maxX) + padding);
    ry1 = Math.min(origH, Math.ceil(maxY) + padding);
  }
  if (!tiled) {
    return {
      tiles: [[rx0 / outScale, ry0 / outScale, rx1 / outScale, ry1 / outScale]],
      cols: 1,
      rows: 1,
    };
  }
  const xs = computeRefineAxisSpans(rx0, Math.max(1, rx1 - rx0), res, overlap);
  const ys = computeRefineAxisSpans(ry0, Math.max(1, ry1 - ry0), res, overlap);
  const tiles = [];
  for (const [y0, y1] of ys) {
    for (const [x0, x1] of xs) {
      tiles.push([x0 / outScale, y0 / outScale, x1 / outScale, y1 / outScale]);
    }
  }
  return { tiles, cols: xs.length, rows: ys.length };
}
