export const DISPLAY_MAX_WIDTH = 140;
export const DISPLAY_MAX_HEIGHT = 126;
export const CANDIDATE_MAX_WIDTH = 132;
export const CANDIDATE_MAX_HEIGHT = 108;
const FOREGROUND_CROP_CONCURRENCY = 12;

const loadedImageCache = new Map();

function loadImageElement(url) {
  if (!url) return Promise.resolve(null);
  if (loadedImageCache.has(url)) return loadedImageCache.get(url);
  const promise = new Promise((resolve) => {
    const image = new Image();
    image.decoding = "async";
    image.onload = () => {
      if (image.naturalWidth > 0 && image.naturalHeight > 0) {
        resolve(image);
      } else {
        loadedImageCache.delete(url);
        resolve(null);
      }
    };
    image.onerror = () => {
      loadedImageCache.delete(url);
      resolve(null);
    };
    image.src = url;
  });
  loadedImageCache.set(url, promise);
  return promise;
}

async function runWithConcurrency(items, concurrency, worker) {
  const limit = Math.max(1, Math.min(concurrency, items.length));
  let cursor = 0;
  const tasks = Array.from({ length: limit }, async () => {
    while (cursor < items.length) {
      const idx = cursor++;
      await worker(items[idx], idx);
    }
  });
  await Promise.all(tasks);
}

function computeAlphaBounds(image, canvas, ctx) {
  const width = image.naturalWidth || image.width;
  const height = image.naturalHeight || image.height;
  if (width <= 0 || height <= 0) return null;
  if (canvas.width !== width || canvas.height !== height) {
    canvas.width = width;
    canvas.height = height;
  } else {
    ctx.clearRect(0, 0, width, height);
  }
  ctx.drawImage(image, 0, 0);
  let pixels;
  try {
    pixels = ctx.getImageData(0, 0, width, height).data;
  } catch {
    return null;
  }

  let left = width;
  let top = height;
  let right = -1;
  let bottom = -1;
  for (let y = 0; y < height; ++y) {
    const rowOffset = y * width * 4;
    for (let x = 0; x < width; ++x) {
      if (pixels[rowOffset + x * 4 + 3] === 0) continue;
      if (x < left) left = x;
      if (x > right) right = x;
      if (y < top) top = y;
      if (y > bottom) bottom = y;
    }
  }
  if (right < left || bottom < top) return null;
  return { left, top, right, bottom, imageWidth: width, imageHeight: height };
}

function computePaddedUnionCrop(boundsList) {
  let left = Infinity;
  let top = Infinity;
  let right = -1;
  let bottom = -1;
  let imageWidth = 0;
  let imageHeight = 0;
  for (const bounds of boundsList) {
    if (!bounds) continue;
    if (bounds.left < left) left = bounds.left;
    if (bounds.top < top) top = bounds.top;
    if (bounds.right > right) right = bounds.right;
    if (bounds.bottom > bottom) bottom = bounds.bottom;
    imageWidth = Math.max(imageWidth, bounds.imageWidth);
    imageHeight = Math.max(imageHeight, bounds.imageHeight);
  }
  if (right < left || bottom < top || imageWidth <= 0 || imageHeight <= 0) {
    return null;
  }
  const contentWidth = right - left + 1;
  const contentHeight = bottom - top + 1;
  const padding = Math.max(
    2,
    Math.round(Math.max(contentWidth, contentHeight) * 0.04)
  );
  const cropLeft = Math.max(0, left - padding);
  const cropTop = Math.max(0, top - padding);
  const cropRight = Math.min(imageWidth - 1, right + padding);
  const cropBottom = Math.min(imageHeight - 1, bottom + padding);
  return {
    x: cropLeft,
    y: cropTop,
    width: cropRight - cropLeft + 1,
    height: cropBottom - cropTop + 1,
  };
}

function cropFrameCollection(
  frames,
  keyPrefix,
  getAsset,
  setAsset,
  imageByKey,
  boundsByKey,
  cropCanvas,
  cropCtx
) {
  const boundsList = [];
  for (const frame of frames) {
    const key = `${keyPrefix}:${frame.hash || getAsset(frame)}`;
    const bounds = boundsByKey.get(key);
    if (bounds) boundsList.push(bounds);
  }
  const crop = computePaddedUnionCrop(boundsList);
  if (!crop) return;

  const croppedAssetByKey = new Map();
  for (const frame of frames) {
    const key = `${keyPrefix}:${frame.hash || getAsset(frame)}`;
    const image = imageByKey.get(key);
    if (!image) continue;
    const naturalWidth = image.naturalWidth || image.width;
    const naturalHeight = image.naturalHeight || image.height;
    if (
      crop.x === 0
      && crop.y === 0
      && crop.width === naturalWidth
      && crop.height === naturalHeight
    ) {
      frame.width = naturalWidth;
      frame.height = naturalHeight;
      continue;
    }
    let croppedAsset = croppedAssetByKey.get(key);
    if (croppedAsset === undefined) {
      if (cropCanvas.width !== crop.width || cropCanvas.height !== crop.height) {
        cropCanvas.width = crop.width;
        cropCanvas.height = crop.height;
      } else {
        cropCtx.clearRect(0, 0, crop.width, crop.height);
      }
      cropCtx.drawImage(
        image,
        crop.x,
        crop.y,
        crop.width,
        crop.height,
        0,
        0,
        crop.width,
        crop.height
      );
      try {
        croppedAsset = cropCanvas.toDataURL("image/png");
      } catch {
        croppedAsset = null;
      }
      croppedAssetByKey.set(key, croppedAsset);
    }
    if (croppedAsset) {
      setAsset(frame, croppedAsset);
      frame.width = crop.width;
      frame.height = crop.height;
    }
  }
}

export async function cropGenericCreatureFrames(creature) {
  if (!creature) return;
  const scratchCanvas = document.createElement("canvas");
  const scratchCtx = scratchCanvas.getContext("2d", { willReadFrequently: true });
  const cropCanvas = document.createElement("canvas");
  const cropCtx = cropCanvas.getContext("2d");
  if (!scratchCtx || !cropCtx) return;

  const urlByKey = new Map();
  for (const mapFrame of creature.mapFrames || []) {
    if (!mapFrame.mapAsset) continue;
    const key = `map:${mapFrame.hash || mapFrame.mapAsset}`;
    if (!urlByKey.has(key)) urlByKey.set(key, mapFrame.mapAsset);
  }
  for (const group of creature.candidateGroups || []) {
    for (const frame of group.frames || []) {
      if (!frame.asset) continue;
      const key = `combat:${frame.hash || frame.asset}`;
      if (!urlByKey.has(key)) urlByKey.set(key, frame.asset);
    }
  }

  const imageByKey = new Map();
  await runWithConcurrency(
    [...urlByKey.entries()],
    FOREGROUND_CROP_CONCURRENCY,
    async ([key, url]) => {
      const image = await loadImageElement(url);
      if (image) imageByKey.set(key, image);
    }
  );

  const boundsByKey = new Map();
  for (const [key, image] of imageByKey.entries()) {
    const bounds = computeAlphaBounds(image, scratchCanvas, scratchCtx);
    if (bounds) boundsByKey.set(key, bounds);
  }

  cropFrameCollection(
    creature.mapFrames || [],
    "map",
    (frame) => frame.mapAsset,
    (frame, asset) => {
      frame.mapAsset = asset;
    },
    imageByKey,
    boundsByKey,
    cropCanvas,
    cropCtx
  );
  for (const group of creature.candidateGroups || []) {
    cropFrameCollection(
      group.frames || [],
      "combat",
      (frame) => frame.asset,
      (frame, asset) => {
        frame.asset = asset;
      },
      imageByKey,
      boundsByKey,
      cropCanvas,
      cropCtx
    );
  }
}

export function computeMapDisplayScale(
  creature,
  maxWidth = DISPLAY_MAX_WIDTH,
  maxHeight = DISPLAY_MAX_HEIGHT
) {
  let maxW = 1;
  let maxH = 1;
  for (const frame of creature?.mapFrames || []) {
    maxW = Math.max(maxW, Number(frame.width) || 1);
    maxH = Math.max(maxH, Number(frame.height) || 1);
  }
  return Math.min(maxWidth / maxW, maxHeight / maxH);
}

export function computeDefaultCombatScale(
  creature,
  maxWidth = DISPLAY_MAX_WIDTH,
  maxHeight = DISPLAY_MAX_HEIGHT
) {
  let maxW = 1;
  let maxH = 1;
  const frames = [];
  for (const group of creature?.candidateGroups || []) {
    frames.push(...(group.frames || []));
  }
  if (frames.length === 0) frames.push(...(creature?.mapFrames || []));
  for (const frame of frames) {
    maxW = Math.max(maxW, Number(frame.width) || 1);
    maxH = Math.max(maxH, Number(frame.height) || 1);
  }
  return Math.min(maxWidth / maxW, maxHeight / maxH);
}

export function computeMappedCombatDisplayScale(
  creature,
  lookup,
  effectiveMappingFn,
  maxWidth = DISPLAY_MAX_WIDTH,
  maxHeight = DISPLAY_MAX_HEIGHT
) {
  let maxW = 0;
  let maxH = 0;
  for (const mapFrame of creature?.mapFrames || []) {
    const mapping = effectiveMappingFn(creature, mapFrame);
    if (!mapping) continue;
    const source = lookup.get(`${mapping.group}:${mapping.frame}`);
    if (!source) continue;
    maxW = Math.max(maxW, Number(source.width) || 1);
    maxH = Math.max(maxH, Number(source.height) || 1);
  }
  if (maxW <= 0 || maxH <= 0) {
    return computeDefaultCombatScale(creature, maxWidth, maxHeight);
  }
  return Math.min(maxWidth / maxW, maxHeight / maxH);
}

export function computeCandidateGroupDisplayScale(
  group,
  maxWidth = CANDIDATE_MAX_WIDTH,
  maxHeight = CANDIDATE_MAX_HEIGHT
) {
  let maxW = 1;
  let maxH = 1;
  for (const frame of group?.frames || []) {
    maxW = Math.max(maxW, Number(frame.width) || 1);
    maxH = Math.max(maxH, Number(frame.height) || 1);
  }
  return Math.min(maxWidth / maxW, maxHeight / maxH);
}

export function spriteImageStyle(frame, scale) {
  if (!frame || scale === null || scale === undefined) return {};
  const width = Math.max(1, Math.round((Number(frame.width) || 1) * scale));
  const height = Math.max(1, Math.round((Number(frame.height) || 1) * scale));
  return { width: `${width}px`, height: `${height}px` };
}
