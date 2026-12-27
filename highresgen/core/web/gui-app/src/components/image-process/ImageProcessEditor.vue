<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from "vue";
import {
  ArrowDown,
  ArrowUp,
  Copy,
  Crop,
  FlipHorizontal2,
  FolderOpen,
  Layers,
  Maximize2,
  PaintBucket,
  Plus,
  RotateCw,
  Save,
  Square,
  Trash2,
  ZoomIn,
  ZoomOut,
} from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import { artworkState } from "../../stores/artworkStore.js";
import { showTemporaryNotice } from "../../stores/studioStore.js";
import { dialogs } from "../../stores/dialogsStore.js";
import {
  deleteImageProcess,
  findMatchingImageProcessPreset,
  imageProcessAssetUrl,
  imageProcessState,
  loadImageProcess,
  normalizeImageProcessMatchKey,
  refreshImageProcesses,
  saveImageProcess,
} from "../../stores/imageProcessStore.js";

const props = defineProps({
  params: { type: Object, default: () => ({}) },
  isActive: { type: Function, default: () => true },
  onMetaChange: { type: Function, default: () => {} },
  onDataChanged: { type: Function, default: () => {} },
  onCloseSelf: { type: Function, default: () => {} },
});

const DARK_BORDER_MAX_RGB = 24;
const DARK_BORDER_MIN_ALPHA = 240;

const ALL_OP_CATALOG = [
  { type: "crop", icon: Crop },
  { type: "menu-keying", icon: Layers },
  { type: "keep-black-border", icon: Square },
  { type: "flip", icon: FlipHorizontal2 },
  { type: "rotate", icon: RotateCw },
  { type: "fit", icon: Maximize2 },
  { type: "fill-color", icon: PaintBucket },
];

const presetName = ref("");
const savedPresetName = ref("");
const description = ref("");
const items = ref([]);
const selectedItemIndex = ref(0);
const itemSearch = ref("");
const saving = ref(false);
const loading = ref(false);
const errorText = ref("");
const dirty = ref(false);
const showJsonPreview = ref(false);

const viewMode = ref("split"); // "split" | "compare" | "edit" | "result"
const keyingPreviewMode = ref("after"); // "after" | "mask" | "before"
const compareLeftSource = ref("target-hd"); // "target-hd" | "target-orig" | "before-hd"
const compareSplitPercent = ref(50);
const preferHd = ref(true);
const frameIndex = ref(0);
const zoomMode = ref("fit"); // "fit" | "manual"
const manualZoom = ref(1);
const keyingOverlayOpacity = ref(1);

const sourceImg = ref(null);
const sourceOrigImg = ref(null);
const sourceIsHd = ref(false);
const targetOrigImg = ref(null);
const targetHdImg = ref(null);
const targetIsHd = ref(false);
const bgImg = ref(null);
const bgOrigImg = ref(null);
const bgIsHd = ref(false);

const resultCanvasRef = ref(null);
const editCanvasRef = ref(null);
const compareLeftCanvasRef = ref(null);
const compareRightCanvasRef = ref(null);
const stageWrapRef = ref(null);
const stageSize = ref({ width: 800, height: 520 });

const editCanvasDisplaySize = ref({ width: 0, height: 0 });
const resultCanvasDisplaySize = ref({ width: 0, height: 0 });
const compareCanvasDisplaySize = ref({ width: 0, height: 0 });
const resultNaturalSize = ref({ width: 0, height: 0 });
const editNaturalSize = ref({ width: 0, height: 0 });

const detectedBorder = ref({ top: 0, right: 0, bottom: 0, left: 0, hasBorder: false });
const exactMatchState = ref(null); // null | true | false
const keyingMaskStats = ref(null); // { fgPercent, bgPercent }

let dragOp = null;
let loadToken = 0;
let resizeObserver = null;

function makeDefaultItem(sourcePath = "", targetPath = "") {
  return {
    source: sourcePath || "",
    target: targetPath || sourcePath || "",
    selfTarget: !targetPath || targetPath === sourcePath,
    scope: "resource",
    enabled: true,
    operations: [],
  };
}

function normalizeItem(raw) {
  const src = String(raw?.source || "").trim();
  const tgt = String(raw?.target || "").trim();
  const ops = Array.isArray(raw?.operations)
    ? raw.operations.map((op) => ({
        enabled: op?.enabled !== false,
        ...op,
      }))
    : [];
  return {
    source: src,
    target: tgt || src,
    selfTarget: !tgt || tgt.toLowerCase() === src.toLowerCase(),
    scope: raw?.scope || "resource",
    enabled: raw?.enabled !== false,
    operations: ops,
  };
}

const currentItem = computed(() => items.value[selectedItemIndex.value] || null);

const selectedItemPathLabel = computed(() => {
  const item = currentItem.value;
  if (!item) return "";
  const src = String(item.source || "").trim();
  const tgt = String(item.target || "").trim();
  if (!item.selfTarget && tgt && tgt !== src) {
    return src ? `${src} → ${tgt}` : tgt;
  }
  return src;
});

const filteredItems = computed(() => {
  const q = itemSearch.value.trim().toLowerCase();
  return items.value
    .map((item, idx) => ({ item, idx }))
    .filter(({ item }) => {
      if (!q) return true;
      return `${item.source} ${item.target}`.toLowerCase().includes(q);
    });
});

const resourcePathOptions = computed(() => {
  void artworkState.filesVersion;
  const list = [];
  const seen = new Set();
  for (const res of artworkState.resources.values()) {
    if (!res || res.duplicate) continue;
    const p = res.path || res.sourceEntry || res.name || "";
    if (!p || seen.has(p.toLowerCase())) continue;
    seen.add(p.toLowerCase());
    list.push(p);
  }
  list.sort();
  return list;
});

function findOp(type) {
  const item = currentItem.value;
  if (!item) return null;
  if (type === "fit") {
    return item.operations.find((op) => op.type === "fit" || op.type === "resize") || null;
  }
  return item.operations.find((op) => op.type === type) || null;
}

function isOpActive(type) {
  const op = findOp(type);
  return Boolean(op && op.enabled !== false);
}

function defaultOpPayload(type) {
  const sw = sourceOrigImg.value?.naturalWidth || 100;
  const sh = sourceOrigImg.value?.naturalHeight || 100;
  const tw = targetOrigImg.value?.naturalWidth || sw;
  const th = targetOrigImg.value?.naturalHeight || sh;
  if (type === "crop") {
    return { type: "crop", x: 0, y: 0, width: Math.min(sw, tw), height: Math.min(sh, th), requireExactMatch: false, enabled: true };
  }
  if (type === "keep-black-border") {
    return { type: "keep-black-border", mode: "color", color: "#000000", enabled: true };
  }
  if (type === "menu-keying") {
    return { type: "menu-keying", background: "DATA/GAMSELBK.PCX", x: 400, y: 300, horizontal: true, vertical: true, threshold: 48, enabled: true };
  }
  if (type === "flip") {
    return { type: "flip", horizontal: true, vertical: false, enabled: true };
  }
  if (type === "rotate") {
    return { type: "rotate", angle: 90, enabled: true };
  }
  if (type === "fit") {
    return { type: "fit", fit: "ASPECT_FIT", width: tw, height: th, enabled: true };
  }
  if (type === "fill-color") {
    return { type: "fill-color", mode: "background", color: "#000000", width: 1, opacity: 1, enabled: true };
  }
  return { type, enabled: true };
}

function toggleOpEnabled(type, checked) {
  const item = currentItem.value;
  if (!item) return;
  const existing = findOp(type);
  if (checked) {
    if (existing) {
      existing.enabled = true;
    } else {
      item.operations.push(defaultOpPayload(type));
    }
  } else if (existing) {
    existing.enabled = false;
  }
  markDirty();
  if (type === "menu-keying") {
    void reloadCurrentImages();
  }
}

const orderedOpSlots = computed(() => {
  const item = currentItem.value;
  if (!item) return [];
  const enabledSlots = [];
  const disabledSlots = [];
  const seenTypes = new Set();

  // First: existing operations in their actual execution order.
  item.operations.forEach((op, idx) => {
    const canonicalType = op.type === "resize" ? "fit" : op.type;
    seenTypes.add(canonicalType);
    const meta = ALL_OP_CATALOG.find((c) => c.type === canonicalType) || { type: canonicalType, icon: Crop };
    const slot = {
      key: `${canonicalType}-${idx}`,
      type: canonicalType,
      icon: meta.icon,
      op,
      opIndex: idx,
      active: op.enabled !== false,
    };
    if (slot.active) {
      enabledSlots.push(slot);
    } else {
      disabledSlots.push(slot);
    }
  });

  // Then: remaining available operations (OFF by default, toggleable with 1 click).
  for (const meta of ALL_OP_CATALOG) {
    if (seenTypes.has(meta.type)) continue;
    disabledSlots.push({
      key: `avail-${meta.type}`,
      type: meta.type,
      icon: meta.icon,
      op: null,
      opIndex: -1,
      active: false,
    });
  }

  return [...enabledSlots, ...disabledSlots];
});

const activeCropOp = computed(() => {
  const item = currentItem.value;
  if (!item) return null;
  return item.operations.find((op) => op.enabled !== false && op.type === "crop") || null;
});

const activeMenuKeyingOp = computed(() => {
  const item = currentItem.value;
  if (!item) return null;
  return item.operations.find((op) => op.enabled !== false && op.type === "menu-keying") || null;
});

const activeOpsSummary = computed(() => {
  const item = currentItem.value;
  if (!item) return "";
  const active = item.operations.filter((op) => op.enabled !== false);
  if (!active.length) return t("imageProcess.summaryNone");
  return active.map((op) => {
    if (op.type === "crop") {
      return `${opLabel("crop")} (${op.x},${op.y} ${op.width}×${op.height}${op.requireExactMatch ? " · " + t("imageProcess.exactShort") : ""})`;
    }
    if (op.type === "menu-keying") {
      return `${opLabel("menu-keying")} @ (${op.x},${op.y}) ±${op.threshold || 48}`;
    }
    if (op.type === "keep-black-border") {
      return `${opLabel("keep-black-border")} (${op.mode === "original" ? t("imageProcess.borderOriginal") : (op.color || "#000000")})`;
    }
    if (op.type === "flip") {
      const dirs = [op.horizontal ? "H" : "", op.vertical ? "V" : ""].filter(Boolean).join("+");
      return `${opLabel("flip")}${dirs ? `(${dirs})` : ""}`;
    }
    if (op.type === "rotate") {
      return `${opLabel("rotate")}(${op.angle || 0}°)`;
    }
    if (op.type === "fit" || op.type === "resize") {
      return `${opLabel("fit")}(${op.width}×${op.height})`;
    }
    if (op.type === "fill-color") {
      return `${opLabel("fill-color")}(${op.color || "#000000"})`;
    }
    return opLabel(op.type);
  }).join(" → ");
});

const detectedBorderLabel = computed(() => {
  const b = detectedBorder.value;
  if (!b?.hasBorder) return t("imageProcess.borderNone");
  if (b.top === b.bottom && b.top === b.left && b.top === b.right) {
    return `${b.top}px`;
  }
  const parts = [];
  if (b.top > 0) parts.push(`T${b.top}`);
  if (b.right > 0) parts.push(`R${b.right}`);
  if (b.bottom > 0) parts.push(`B${b.bottom}`);
  if (b.left > 0) parts.push(`L${b.left}`);
  return parts.join(" ");
});

function buildDocument() {
  return {
    version: 1,
    name: presetName.value.trim() || savedPresetName.value || "Untitled",
    ...(description.value.trim() ? { description: description.value.trim() } : {}),
    items: items.value.map((item) => {
      const out = {
        source: String(item.source || "").trim(),
        target: item.selfTarget
          ? String(item.source || "").trim()
          : String(item.target || item.source || "").trim(),
      };
      if (item.scope && item.scope !== "resource") {
        out.scope = item.scope;
      }
      if (item.enabled === false) {
        out.enabled = false;
      }
      // Only persist enabled operations (disabled toggles are omitted to keep JSON clean).
      out.operations = item.operations
        .filter((op) => op.enabled !== false)
        .map((op) => {
          const clean = { ...op };
          delete clean.enabled;
          return clean;
        });
      return out;
    }),
  };
}

const jsonPreview = computed(() => JSON.stringify(buildDocument(), null, 4));

function syncTabMeta() {
  const title = presetName.value.trim()
    || savedPresetName.value
    || currentItem.value?.source?.split(/[\\/|]/).pop()
    || t("imageProcess.untitled");
  props.onMetaChange({
    title,
    subtitle: currentItem.value?.source || "",
    dirty: dirty.value,
  });
}

function markDirty() {
  dirty.value = true;
  syncTabMeta();
  scheduleRender();
}

function loadImage(url) {
  return new Promise((resolve) => {
    if (!url) {
      resolve(null);
      return;
    }
    const img = new Image();
    img.crossOrigin = "anonymous";
    img.onload = () => resolve(img);
    img.onerror = () => resolve(null);
    img.src = url;
  });
}

function detectStraightBlackBorder(img) {
  if (!img || !img.naturalWidth || !img.naturalHeight) {
    return { top: 0, right: 0, bottom: 0, left: 0, hasBorder: false };
  }
  const w = img.naturalWidth;
  const h = img.naturalHeight;
  const canvas = document.createElement("canvas");
  canvas.width = w;
  canvas.height = h;
  const ctx = canvas.getContext("2d", { willReadFrequently: true });
  ctx.drawImage(img, 0, 0);
  const data = ctx.getImageData(0, 0, w, h).data;
  const isDark = (x, y) => {
    const i = (y * w + x) * 4;
    return (
      data[i + 3] >= DARK_BORDER_MIN_ALPHA
      && data[i] <= DARK_BORDER_MAX_RGB
      && data[i + 1] <= DARK_BORDER_MAX_RGB
      && data[i + 2] <= DARK_BORDER_MAX_RGB
    );
  };
  const maxY = Math.max(0, Math.floor(h / 4));
  const maxX = Math.max(0, Math.floor(w / 4));
  let top = 0;
  for (let y = 0; y < maxY; y++) {
    let ok = true;
    for (let x = 0; x < w; x++) {
      if (!isDark(x, y)) { ok = false; break; }
    }
    if (!ok) break;
    top++;
  }
  let bottom = 0;
  for (let y = h - 1; y >= h - maxY; y--) {
    let ok = true;
    for (let x = 0; x < w; x++) {
      if (!isDark(x, y)) { ok = false; break; }
    }
    if (!ok) break;
    bottom++;
  }
  let left = 0;
  for (let x = 0; x < maxX; x++) {
    let ok = true;
    for (let y = 0; y < h; y++) {
      if (!isDark(x, y)) { ok = false; break; }
    }
    if (!ok) break;
    left++;
  }
  let right = 0;
  for (let x = w - 1; x >= w - maxX; x--) {
    let ok = true;
    for (let y = 0; y < h; y++) {
      if (!isDark(x, y)) { ok = false; break; }
    }
    if (!ok) break;
    right++;
  }
  if (top + bottom >= h || left + right >= w) {
    return { top: 0, right: 0, bottom: 0, left: 0, hasBorder: false };
  }
  return {
    top,
    right,
    bottom,
    left,
    hasBorder: top > 0 || right > 0 || bottom > 0 || left > 0,
  };
}

// Mirrors C++ SpecializedMapping.cpp buildMenuContentMask (threshold + 3x3 dilate + small hole fill)
function computeMenuContentMask1x(srcOrig, bgOrig, left, top, threshold = 48) {
  if (!srcOrig || !bgOrig) return null;
  const w = srcOrig.naturalWidth;
  const h = srcOrig.naturalHeight;
  if (w <= 0 || h <= 0) return null;
  if (left < 0 || top < 0 || left + w > bgOrig.naturalWidth || top + h > bgOrig.naturalHeight) {
    return null;
  }
  const c1 = document.createElement("canvas");
  c1.width = w;
  c1.height = h;
  const ctx1 = c1.getContext("2d", { willReadFrequently: true });
  ctx1.drawImage(srcOrig, 0, 0);
  const srcData = ctx1.getImageData(0, 0, w, h).data;

  const c2 = document.createElement("canvas");
  c2.width = w;
  c2.height = h;
  const ctx2 = c2.getContext("2d", { willReadFrequently: true });
  ctx2.drawImage(bgOrig, left, top, w, h, 0, 0, w, h);
  const bgData = ctx2.getImageData(0, 0, w, h).data;

  const n = w * h;
  const fg = new Uint8Array(n);
  const thr = Math.max(1, Math.min(255, Math.round(Number(threshold) || 48)));
  for (let i = 0; i < n; i++) {
    const o = i * 4;
    if (srcData[o + 3] === 0) continue;
    const diff = Math.max(
      Math.abs(srcData[o] - bgData[o]),
      Math.abs(srcData[o + 1] - bgData[o + 1]),
      Math.abs(srcData[o + 2] - bgData[o + 2])
    );
    if (diff >= thr) fg[i] = 255;
  }

  // 3x3 dilate
  const dilated = new Uint8Array(fg);
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      if (fg[y * w + x] === 0) continue;
      for (let dy = -1; dy <= 1; dy++) {
        const ny = y + dy;
        if (ny < 0 || ny >= h) continue;
        for (let dx = -1; dx <= 1; dx++) {
          const nx = x + dx;
          if (nx < 0 || nx >= w) continue;
          dilated[ny * w + nx] = 255;
        }
      }
    }
  }

  // Fill small interior holes
  const maxHole = Math.max(64, Math.min(256, Math.floor(n / 320)));
  const visited = new Uint8Array(n);
  const queue = new Int32Array(n);
  for (let start = 0; start < n; start++) {
    if (dilated[start] !== 0 || visited[start]) continue;
    let head = 0;
    let tail = 0;
    queue[tail++] = start;
    visited[start] = 1;
    let touchesBorder = false;
    while (head < tail) {
      const idx = queue[head++];
      const x = idx % w;
      const y = (idx - x) / w;
      if (x === 0 || y === 0 || x === w - 1 || y === h - 1) touchesBorder = true;
      if (x > 0 && dilated[idx - 1] === 0 && !visited[idx - 1]) { visited[idx - 1] = 1; queue[tail++] = idx - 1; }
      if (x + 1 < w && dilated[idx + 1] === 0 && !visited[idx + 1]) { visited[idx + 1] = 1; queue[tail++] = idx + 1; }
      if (y > 0 && dilated[idx - w] === 0 && !visited[idx - w]) { visited[idx - w] = 1; queue[tail++] = idx - w; }
      if (y + 1 < h && dilated[idx + w] === 0 && !visited[idx + w]) { visited[idx + w] = 1; queue[tail++] = idx + w; }
    }
    if (!touchesBorder && tail <= maxHole) {
      for (let k = 0; k < tail; k++) dilated[queue[k]] = 255;
    }
  }
  return { mask: dilated, width: w, height: h };
}

function checkExactMatch() {
  const crop = activeCropOp.value;
  const sImg = sourceOrigImg.value;
  const tImg = targetOrigImg.value;
  if (!crop || !sImg || !tImg) {
    exactMatchState.value = null;
    return;
  }
  const cx = Math.round(Number(crop.x) || 0);
  const cy = Math.round(Number(crop.y) || 0);
  const cw = Math.round(Number(crop.width) || 0);
  const ch = Math.round(Number(crop.height) || 0);
  if (
    cw !== tImg.naturalWidth
    || ch !== tImg.naturalHeight
    || cx < 0
    || cy < 0
    || cx + cw > sImg.naturalWidth
    || cy + ch > sImg.naturalHeight
  ) {
    exactMatchState.value = false;
    return;
  }
  const c1 = document.createElement("canvas");
  c1.width = cw;
  c1.height = ch;
  const ctx1 = c1.getContext("2d", { willReadFrequently: true });
  ctx1.drawImage(sImg, cx, cy, cw, ch, 0, 0, cw, ch);
  const d1 = ctx1.getImageData(0, 0, cw, ch).data;

  const c2 = document.createElement("canvas");
  c2.width = cw;
  c2.height = ch;
  const ctx2 = c2.getContext("2d", { willReadFrequently: true });
  ctx2.drawImage(tImg, 0, 0);
  const d2 = ctx2.getImageData(0, 0, cw, ch).data;

  for (let i = 0; i < d1.length; i++) {
    if (d1[i] !== d2[i]) {
      exactMatchState.value = false;
      return;
    }
  }
  exactMatchState.value = true;
}

async function reloadCurrentImages() {
  const token = ++loadToken;
  const item = currentItem.value;
  if (!item || !item.source) {
    sourceImg.value = null;
    sourceOrigImg.value = null;
    targetOrigImg.value = null;
    targetHdImg.value = null;
    targetIsHd.value = false;
    bgImg.value = null;
    bgOrigImg.value = null;
    detectedBorder.value = { top: 0, right: 0, bottom: 0, left: 0, hasBorder: false };
    exactMatchState.value = null;
    keyingMaskStats.value = null;
    scheduleRender();
    return;
  }
  const f = Math.max(0, Math.trunc(Number(frameIndex.value) || 0));
  const tgtPath = item.selfTarget ? item.source : (item.target || item.source);
  const sameSrcTgt = tgtPath.toLowerCase() === item.source.toLowerCase();
  const mk = activeMenuKeyingOp.value;
  const bgPath = mk ? (mk.background || "DATA/GAMSELBK.PCX") : "";

  const [origS, hdS, origT, hdT, origBg, hdBg] = await Promise.all([
    loadImage(imageProcessAssetUrl(item.source, "original", f)),
    preferHd.value ? loadImage(imageProcessAssetUrl(item.source, "ai", f)) : Promise.resolve(null),
    sameSrcTgt
      ? Promise.resolve(null)
      : loadImage(imageProcessAssetUrl(tgtPath, "original", f)),
    sameSrcTgt
      ? Promise.resolve(null)
      : loadImage(imageProcessAssetUrl(tgtPath, "ai", f)),
    bgPath ? loadImage(imageProcessAssetUrl(bgPath, "original", 0)) : Promise.resolve(null),
    bgPath && preferHd.value ? loadImage(imageProcessAssetUrl(bgPath, "ai", 0)) : Promise.resolve(null),
  ]);
  if (token !== loadToken) return;

  sourceOrigImg.value = origS;
  sourceImg.value = hdS || origS;
  sourceIsHd.value = Boolean(hdS);
  targetOrigImg.value = origT || origS;
  targetHdImg.value = sameSrcTgt ? hdS : hdT;
  targetIsHd.value = Boolean(targetHdImg.value);
  bgOrigImg.value = origBg;
  bgImg.value = hdBg || origBg;
  bgIsHd.value = Boolean(hdBg);
  detectedBorder.value = detectStraightBlackBorder(targetOrigImg.value);
  checkExactMatch();
  scheduleRender();
}

function sourceScaleFactor() {
  const s = sourceImg.value;
  const o = sourceOrigImg.value;
  if (!s || !o || !o.naturalWidth) return 1;
  return Math.max(1, s.naturalWidth / o.naturalWidth);
}

function bgScaleFactor() {
  const b = bgImg.value;
  const bo = bgOrigImg.value;
  if (!b || !bo || !bo.naturalWidth) return 1;
  return Math.max(1, b.naturalWidth / bo.naturalWidth);
}

function computeDisplayDims(natW, natH, paneCount) {
  if (!natW || !natH) return { width: 0, height: 0 };
  if (zoomMode.value === "manual") {
    return {
      width: Math.max(1, Math.round(natW * manualZoom.value)),
      height: Math.max(1, Math.round(natH * manualZoom.value)),
    };
  }
  const availW = Math.max(240, (stageSize.value.width - 36 - (paneCount > 1 ? 20 : 0)) / paneCount);
  const availH = Math.max(220, stageSize.value.height - 56);
  const scale = Math.min(availW / natW, availH / natH, 4);
  return {
    width: Math.max(1, Math.round(natW * scale)),
    height: Math.max(1, Math.round(natH * scale)),
  };
}

const effectiveZoomPercent = computed(() => {
  if (zoomMode.value === "manual") {
    return Math.round(manualZoom.value * 100);
  }
  const nat = editNaturalSize.value.width;
  const disp = editCanvasDisplaySize.value.width;
  if (!nat || !disp) return 100;
  return Math.round((disp / nat) * 100);
});

function renderPipelineCanvas() {
  const item = currentItem.value;
  const sImg = sourceImg.value;
  const oImg = sourceOrigImg.value;
  if (!item || !sImg || !oImg) return null;

  const scale = sourceScaleFactor();
  const mk = activeMenuKeyingOp.value;
  if (mk && bgImg.value && bgOrigImg.value) {
    const bImg = bgImg.value;
    const bOrig = bgOrigImg.value;
    const bScale = bgScaleFactor();
    let left = Math.round(Number(mk.x) || 0);
    let top = Math.round(Number(mk.y) || 0);
    if (mk.horizontal) left -= Math.floor(oImg.naturalWidth / 2);
    if (mk.vertical) top -= Math.floor(oImg.naturalHeight / 2);

    const maskInfo = computeMenuContentMask1x(oImg, bOrig, left, top, mk.threshold ?? 48);
    if (maskInfo) {
      let fgCount = 0;
      for (let i = 0; i < maskInfo.mask.length; i++) {
        if (maskInfo.mask[i] !== 0) fgCount++;
      }
      const total = Math.max(1, maskInfo.mask.length);
      keyingMaskStats.value = {
        fgPercent: Math.round((fgCount / total) * 100),
        bgPercent: Math.round(((total - fgCount) / total) * 100),
      };
    } else {
      keyingMaskStats.value = null;
    }

    // Render zoomed local crop around the button (with small context margin on background)
    const pad = 16;
    const cropLeft = Math.max(0, left - pad);
    const cropTop = Math.max(0, top - pad);
    const cropRight = Math.min(bOrig.naturalWidth, left + oImg.naturalWidth + pad);
    const cropBottom = Math.min(bOrig.naturalHeight, top + oImg.naturalHeight + pad);
    const outW = Math.max(1, Math.round((cropRight - cropLeft) * bScale));
    const outH = Math.max(1, Math.round((cropBottom - cropTop) * bScale));

    const out = document.createElement("canvas");
    out.width = outW;
    out.height = outH;
    const ctx = out.getContext("2d", { willReadFrequently: true });
    ctx.drawImage(
      bImg,
      cropLeft * bScale,
      cropTop * bScale,
      outW,
      outH,
      0,
      0,
      outW,
      outH
    );

    const btnW = Math.max(1, Math.round(oImg.naturalWidth * bScale));
    const btnH = Math.max(1, Math.round(oImg.naturalHeight * bScale));
    const btnX = Math.round((left - cropLeft) * bScale);
    const btnY = Math.round((top - cropTop) * bScale);

    // Prepare button pixels at background scale
    const btnCanvas = document.createElement("canvas");
    btnCanvas.width = btnW;
    btnCanvas.height = btnH;
    const btnCtx = btnCanvas.getContext("2d", { willReadFrequently: true });
    btnCtx.drawImage(sImg, 0, 0, btnW, btnH);

    if (keyingPreviewMode.value === "before" || !maskInfo) {
      ctx.drawImage(btnCanvas, btnX, btnY);
      // Draw subtle dashed box showing raw button rectangle
      ctx.save();
      ctx.strokeStyle = "rgba(248, 113, 113, 0.85)";
      ctx.lineWidth = Math.max(1, bScale * 0.6);
      ctx.setLineDash([4 * bScale, 3 * bScale]);
      ctx.strokeRect(btnX, btnY, btnW, btnH);
      ctx.restore();
      return out;
    }

    const bgPatch = ctx.getImageData(btnX, btnY, btnW, btnH);
    const btnImgData = btnCtx.getImageData(0, 0, btnW, btnH);
    const bd = btnImgData.data;
    const pd = bgPatch.data;
    const mask = maskInfo.mask;
    const mw = maskInfo.width;
    const mh = maskInfo.height;

    for (let y = 0; y < btnH; y++) {
      const my = Math.min(mh - 1, Math.floor((y * mh) / btnH));
      for (let x = 0; x < btnW; x++) {
        const mx = Math.min(mw - 1, Math.floor((x * mw) / btnW));
        const isFg = mask[my * mw + mx] !== 0;
        const o = (y * btnW + x) * 4;
        if (keyingPreviewMode.value === "mask") {
          if (isFg) {
            // Green tint = kept foreground button content
            bd[o] = Math.round(bd[o] * 0.55 + 34 * 0.45);
            bd[o + 1] = Math.round(bd[o + 1] * 0.55 + 197 * 0.45);
            bd[o + 2] = Math.round(bd[o + 2] * 0.55 + 94 * 0.45);
          } else {
            // Red tint = background-like area replaced by HD GAMSELBK
            bd[o] = Math.round(bd[o] * 0.45 + 239 * 0.55);
            bd[o + 1] = Math.round(bd[o + 1] * 0.45 + 68 * 0.55);
            bd[o + 2] = Math.round(bd[o + 2] * 0.45 + 68 * 0.55);
          }
        } else if (!isFg) {
          // "after": replace background-like pixels with HD background crop
          bd[o] = pd[o];
          bd[o + 1] = pd[o + 1];
          bd[o + 2] = pd[o + 2];
        }
      }
    }
    btnCtx.putImageData(btnImgData, 0, 0);
    ctx.drawImage(btnCanvas, btnX, btnY);
    if (keyingPreviewMode.value === "mask") {
      ctx.save();
      ctx.strokeStyle = "rgba(250, 204, 21, 0.9)";
      ctx.lineWidth = Math.max(1, bScale * 0.6);
      ctx.strokeRect(btnX, btnY, btnW, btnH);
      ctx.restore();
    }
    return out;
  }

  keyingMaskStats.value = null;
  let cur = document.createElement("canvas");
  cur.width = sImg.naturalWidth;
  cur.height = sImg.naturalHeight;
  cur.getContext("2d").drawImage(sImg, 0, 0);
  let curScale = scale;

  for (const op of item.operations) {
    if (op.enabled === false) continue;
    if (op.type === "crop") {
      const cx = Math.round((Number(op.x) || 0) * curScale);
      const cy = Math.round((Number(op.y) || 0) * curScale);
      const cw = Math.max(1, Math.round((Number(op.width) || 1) * curScale));
      const ch = Math.max(1, Math.round((Number(op.height) || 1) * curScale));
      const next = document.createElement("canvas");
      next.width = cw;
      next.height = ch;
      next.getContext("2d").drawImage(cur, cx, cy, cw, ch, 0, 0, cw, ch);
      cur = next;
    } else if (op.type === "flip") {
      const next = document.createElement("canvas");
      next.width = cur.width;
      next.height = cur.height;
      const ctx = next.getContext("2d");
      ctx.translate(op.horizontal ? cur.width : 0, op.vertical ? cur.height : 0);
      ctx.scale(op.horizontal ? -1 : 1, op.vertical ? -1 : 1);
      ctx.drawImage(cur, 0, 0);
      cur = next;
    } else if (op.type === "rotate") {
      const rad = ((Number(op.angle) || 0) * Math.PI) / 180;
      const cos = Math.abs(Math.cos(rad));
      const sin = Math.abs(Math.sin(rad));
      const nw = Math.max(1, Math.round(cur.width * cos + cur.height * sin));
      const nh = Math.max(1, Math.round(cur.width * sin + cur.height * cos));
      const next = document.createElement("canvas");
      next.width = nw;
      next.height = nh;
      const ctx = next.getContext("2d");
      ctx.translate(nw / 2, nh / 2);
      ctx.rotate(rad);
      ctx.drawImage(cur, -cur.width / 2, -cur.height / 2);
      cur = next;
    } else if (op.type === "resize" || op.type === "fit") {
      const tw = Math.max(1, Math.round((Number(op.width) || (targetOrigImg.value?.naturalWidth || 64)) * scale));
      const th = Math.max(1, Math.round((Number(op.height) || (targetOrigImg.value?.naturalHeight || 64)) * scale));
      const mode = String(op.fit || "STRETCH").toUpperCase();
      const next = document.createElement("canvas");
      next.width = tw;
      next.height = th;
      const ctx = next.getContext("2d");
      if (op.type === "resize" || mode === "STRETCH") {
        ctx.drawImage(cur, 0, 0, tw, th);
      } else if (mode === "COVER") {
        const sRatio = cur.width / cur.height;
        const tRatio = tw / th;
        let sx = 0, sy = 0, sw = cur.width, sh = cur.height;
        if (sRatio > tRatio) {
          sw = cur.height * tRatio;
          sx = (cur.width - sw) / 2;
        } else {
          sh = cur.width / tRatio;
          sy = (cur.height - sh) / 2;
        }
        ctx.drawImage(cur, sx, sy, sw, sh, 0, 0, tw, th);
      } else {
        const ratio = Math.min(tw / cur.width, th / cur.height);
        const dw = cur.width * ratio;
        const dh = cur.height * ratio;
        ctx.drawImage(cur, (tw - dw) / 2, (th - dh) / 2, dw, dh);
      }
      cur = next;
      curScale = scale;
    } else if (op.type === "fill-color") {
      const color = /^#[0-9a-f]{6}$/i.test(op.color || "") ? op.color : "#000000";
      const opacity = Math.min(1, Math.max(0, Number(op.opacity ?? 1)));
      const mode = String(op.mode || "background").toLowerCase();
      const next = document.createElement("canvas");
      next.width = cur.width;
      next.height = cur.height;
      const ctx = next.getContext("2d");
      if (mode === "background") {
        ctx.save();
        ctx.globalAlpha = opacity;
        ctx.fillStyle = color;
        ctx.fillRect(0, 0, next.width, next.height);
        ctx.restore();
        ctx.drawImage(cur, 0, 0);
      } else if (mode === "border") {
        ctx.drawImage(cur, 0, 0);
        const tPx = Math.max(1, Math.round((Number(op.width) || 1) * scale));
        ctx.save();
        ctx.globalAlpha = opacity;
        ctx.fillStyle = color;
        ctx.fillRect(0, 0, next.width, tPx);
        ctx.fillRect(0, next.height - tPx, next.width, tPx);
        ctx.fillRect(0, 0, tPx, next.height);
        ctx.fillRect(next.width - tPx, 0, tPx, next.height);
        ctx.restore();
      } else {
        ctx.drawImage(cur, 0, 0);
        ctx.save();
        ctx.globalCompositeOperation = "source-atop";
        ctx.globalAlpha = opacity;
        ctx.fillStyle = color;
        ctx.fillRect(0, 0, next.width, next.height);
        ctx.restore();
      }
      cur = next;
    } else if (op.type === "keep-black-border") {
      const b = detectedBorder.value;
      const tImg = targetOrigImg.value;
      if (b?.hasBorder && tImg) {
        const ctx = cur.getContext("2d");
        const sx = cur.width / tImg.naturalWidth;
        const sy = cur.height / tImg.naturalHeight;
        const topPx = Math.round(b.top * sy);
        const botPx = Math.round(b.bottom * sy);
        const leftPx = Math.round(b.left * sx);
        const rightPx = Math.round(b.right * sx);
        if (op.mode === "original") {
          ctx.imageSmoothingEnabled = false;
          if (topPx > 0) ctx.drawImage(tImg, 0, 0, tImg.naturalWidth, b.top, 0, 0, cur.width, topPx);
          if (botPx > 0) ctx.drawImage(tImg, 0, tImg.naturalHeight - b.bottom, tImg.naturalWidth, b.bottom, 0, cur.height - botPx, cur.width, botPx);
          if (leftPx > 0) ctx.drawImage(tImg, 0, 0, b.left, tImg.naturalHeight, 0, 0, leftPx, cur.height);
          if (rightPx > 0) ctx.drawImage(tImg, tImg.naturalWidth - b.right, 0, b.right, tImg.naturalHeight, cur.width - rightPx, 0, rightPx, cur.height);
        } else {
          ctx.fillStyle = /^#[0-9a-f]{6}$/i.test(op.color || "") ? op.color : "#000000";
          if (topPx > 0) ctx.fillRect(0, 0, cur.width, topPx);
          if (botPx > 0) ctx.fillRect(0, cur.height - botPx, cur.width, botPx);
          if (leftPx > 0) ctx.fillRect(0, 0, leftPx, cur.height);
          if (rightPx > 0) ctx.fillRect(cur.width - rightPx, 0, rightPx, cur.height);
        }
      }
    }
  }
  return cur;
}

function renderCompareLeftCanvas(resWidth, resHeight) {
  const out = document.createElement("canvas");
  out.width = Math.max(1, resWidth);
  out.height = Math.max(1, resHeight);
  const ctx = out.getContext("2d");

  const mk = activeMenuKeyingOp.value;
  if (mk && bgImg.value && bgOrigImg.value && sourceImg.value && sourceOrigImg.value) {
    // For menu-keying, left comparison side shows the raw button (no background replacement)
    // using either HD or 1x original depending on compareLeftSource.
    const useOrig = compareLeftSource.value === "target-orig";
    const bRef = useOrig ? bgOrigImg.value : bgImg.value;
    const sRef = useOrig ? sourceOrigImg.value : sourceImg.value;
    const bOrig = bgOrigImg.value;
    const oImg = sourceOrigImg.value;
    const bScale = useOrig ? 1 : bgScaleFactor();
    let left = Math.round(Number(mk.x) || 0);
    let top = Math.round(Number(mk.y) || 0);
    if (mk.horizontal) left -= Math.floor(oImg.naturalWidth / 2);
    if (mk.vertical) top -= Math.floor(oImg.naturalHeight / 2);
    const pad = 16;
    const cropLeft = Math.max(0, left - pad);
    const cropTop = Math.max(0, top - pad);
    const cropRight = Math.min(bOrig.naturalWidth, left + oImg.naturalWidth + pad);
    const cropBottom = Math.min(bOrig.naturalHeight, top + oImg.naturalHeight + pad);
    const srcW = Math.max(1, Math.round((cropRight - cropLeft) * bScale));
    const srcH = Math.max(1, Math.round((cropBottom - cropTop) * bScale));
    ctx.imageSmoothingEnabled = !useOrig;
    ctx.drawImage(bRef, cropLeft * bScale, cropTop * bScale, srcW, srcH, 0, 0, out.width, out.height);
    const sx = out.width / (cropRight - cropLeft);
    const sy = out.height / (cropBottom - cropTop);
    ctx.drawImage(
      sRef,
      (left - cropLeft) * sx,
      (top - cropTop) * sy,
      oImg.naturalWidth * sx,
      oImg.naturalHeight * sy
    );
    return out;
  }

  let refImg = null;
  if (compareLeftSource.value === "target-hd") {
    refImg = targetHdImg.value || targetOrigImg.value;
  } else if (compareLeftSource.value === "target-orig") {
    refImg = targetOrigImg.value;
  } else {
    refImg = sourceImg.value || sourceOrigImg.value;
  }
  if (refImg) {
    ctx.imageSmoothingEnabled = compareLeftSource.value !== "target-orig";
    ctx.drawImage(refImg, 0, 0, out.width, out.height);
  }
  return out;
}

let renderRaf = 0;
function scheduleRender() {
  cancelAnimationFrame(renderRaf);
  renderRaf = requestAnimationFrame(() => {
    checkExactMatch();
    const paneCount = viewMode.value === "split" ? 2 : 1;
    const resCanvas = renderPipelineCanvas();
    if (resCanvas) {
      resultNaturalSize.value = { width: resCanvas.width, height: resCanvas.height };
      resultCanvasDisplaySize.value = computeDisplayDims(resCanvas.width, resCanvas.height, paneCount);
      if (resultCanvasRef.value) {
        resultCanvasRef.value.width = resCanvas.width;
        resultCanvasRef.value.height = resCanvas.height;
        const ctx = resultCanvasRef.value.getContext("2d");
        ctx.clearRect(0, 0, resCanvas.width, resCanvas.height);
        ctx.drawImage(resCanvas, 0, 0);
      }
      if (compareRightCanvasRef.value && compareLeftCanvasRef.value) {
        compareRightCanvasRef.value.width = resCanvas.width;
        compareRightCanvasRef.value.height = resCanvas.height;
        compareRightCanvasRef.value.getContext("2d").drawImage(resCanvas, 0, 0);

        const leftCanvas = renderCompareLeftCanvas(resCanvas.width, resCanvas.height);
        compareLeftCanvasRef.value.width = leftCanvas.width;
        compareLeftCanvasRef.value.height = leftCanvas.height;
        compareLeftCanvasRef.value.getContext("2d").drawImage(leftCanvas, 0, 0);

        compareCanvasDisplaySize.value = computeDisplayDims(resCanvas.width, resCanvas.height, 1);
      }
    }
    if (editCanvasRef.value) {
      const mk = activeMenuKeyingOp.value;
      const base = mk && bgImg.value ? bgImg.value : sourceImg.value;
      if (base) {
        editCanvasRef.value.width = base.naturalWidth;
        editCanvasRef.value.height = base.naturalHeight;
        const ctx = editCanvasRef.value.getContext("2d");
        ctx.clearRect(0, 0, base.naturalWidth, base.naturalHeight);
        ctx.drawImage(base, 0, 0);
        if (mk && sourceImg.value && sourceOrigImg.value) {
          const bScale = bgScaleFactor();
          let left = Number(mk.x) || 0;
          let top = Number(mk.y) || 0;
          if (mk.horizontal) left -= Math.floor(sourceOrigImg.value.naturalWidth / 2);
          if (mk.vertical) top -= Math.floor(sourceOrigImg.value.naturalHeight / 2);
          ctx.save();
          ctx.globalAlpha = keyingOverlayOpacity.value;
          ctx.drawImage(
            sourceImg.value,
            left * bScale,
            top * bScale,
            sourceOrigImg.value.naturalWidth * bScale,
            sourceOrigImg.value.naturalHeight * bScale
          );
          ctx.restore();
        }
        editNaturalSize.value = { width: base.naturalWidth, height: base.naturalHeight };
        editCanvasDisplaySize.value = computeDisplayDims(base.naturalWidth, base.naturalHeight, paneCount);
      }
    }
  });
}

// Interactive crop & menu-keying overlay geometry (in native 1x coordinates)
const editLogicalSize = computed(() => {
  if (activeMenuKeyingOp.value && bgOrigImg.value) {
    return {
      width: bgOrigImg.value.naturalWidth,
      height: bgOrigImg.value.naturalHeight,
    };
  }
  if (sourceOrigImg.value) {
    return {
      width: sourceOrigImg.value.naturalWidth,
      height: sourceOrigImg.value.naturalHeight,
    };
  }
  return { width: 1, height: 1 };
});

const keyingBoxStyle = computed(() => {
  const mk = activeMenuKeyingOp.value;
  const o = sourceOrigImg.value;
  const logical = editLogicalSize.value;
  if (!mk || !o || !logical.width || !logical.height) return null;
  let left = Number(mk.x) || 0;
  let top = Number(mk.y) || 0;
  if (mk.horizontal) left -= Math.floor(o.naturalWidth / 2);
  if (mk.vertical) top -= Math.floor(o.naturalHeight / 2);
  return {
    left: `${(left / logical.width) * 100}%`,
    top: `${(top / logical.height) * 100}%`,
    width: `${(o.naturalWidth / logical.width) * 100}%`,
    height: `${(o.naturalHeight / logical.height) * 100}%`,
  };
});

const cropBoxStyle = computed(() => {
  const crop = activeCropOp.value;
  const logical = editLogicalSize.value;
  if (!crop || activeMenuKeyingOp.value || !logical.width || !logical.height) return null;
  return {
    left: `${((Number(crop.x) || 0) / logical.width) * 100}%`,
    top: `${((Number(crop.y) || 0) / logical.height) * 100}%`,
    width: `${((Number(crop.width) || 1) / logical.width) * 100}%`,
    height: `${((Number(crop.height) || 1) / logical.height) * 100}%`,
  };
});

function zoomIn() {
  const cur = effectiveZoomPercent.value / 100;
  zoomMode.value = "manual";
  manualZoom.value = Math.min(8, +(cur * 1.25).toFixed(2));
  scheduleRender();
}

function zoomOut() {
  const cur = effectiveZoomPercent.value / 100;
  zoomMode.value = "manual";
  manualZoom.value = Math.max(0.1, +(cur / 1.25).toFixed(2));
  scheduleRender();
}

function zoomFit() {
  zoomMode.value = "fit";
  scheduleRender();
}

function zoomActual() {
  zoomMode.value = "manual";
  manualZoom.value = 1;
  scheduleRender();
}

function startCropDrag(mode, event) {
  const crop = activeCropOp.value;
  const canvasEl = editCanvasRef.value;
  if (!crop || !canvasEl) return;
  event.preventDefault();
  event.stopPropagation();
  const rect = canvasEl.getBoundingClientRect();
  dragOp = {
    kind: "crop",
    mode,
    startClientX: event.clientX,
    startClientY: event.clientY,
    rectWidth: rect.width,
    rectHeight: rect.height,
    logicalW: editLogicalSize.value.width,
    logicalH: editLogicalSize.value.height,
    orig: {
      x: Number(crop.x) || 0,
      y: Number(crop.y) || 0,
      w: Number(crop.width) || 1,
      h: Number(crop.height) || 1,
    },
  };
}

function startKeyingDrag(event) {
  const mk = activeMenuKeyingOp.value;
  const canvasEl = editCanvasRef.value;
  if (!mk || !canvasEl) return;
  event.preventDefault();
  event.stopPropagation();
  const rect = canvasEl.getBoundingClientRect();
  dragOp = {
    kind: "keying",
    startClientX: event.clientX,
    startClientY: event.clientY,
    rectWidth: rect.width,
    rectHeight: rect.height,
    logicalW: editLogicalSize.value.width,
    logicalH: editLogicalSize.value.height,
    origX: Number(mk.x) || 0,
    origY: Number(mk.y) || 0,
  };
}

function startCompareDrag(event) {
  const box = event.currentTarget;
  if (!box) return;
  event.preventDefault();
  const rect = box.getBoundingClientRect();
  const updateFromClientX = (clientX) => {
    const pct = ((clientX - rect.left) / Math.max(1, rect.width)) * 100;
    compareSplitPercent.value = Math.round(Math.max(0, Math.min(100, pct)));
  };
  updateFromClientX(event.clientX);
  dragOp = {
    kind: "compare",
    updateFromClientX,
  };
}

function onPointerMove(event) {
  if (!dragOp) return;
  if (dragOp.kind === "compare") {
    dragOp.updateFromClientX(event.clientX);
    return;
  }
  const dx = Math.round(((event.clientX - dragOp.startClientX) / Math.max(1, dragOp.rectWidth)) * dragOp.logicalW);
  const dy = Math.round(((event.clientY - dragOp.startClientY) / Math.max(1, dragOp.rectHeight)) * dragOp.logicalH);
  if (dragOp.kind === "keying" && activeMenuKeyingOp.value) {
    activeMenuKeyingOp.value.x = dragOp.origX + dx;
    activeMenuKeyingOp.value.y = dragOp.origY + dy;
    markDirty();
  } else if (dragOp.kind === "crop" && activeCropOp.value) {
    const c = activeCropOp.value;
    const o = dragOp.orig;
    if (dragOp.mode === "move") {
      c.x = Math.max(0, Math.min(dragOp.logicalW - o.w, o.x + dx));
      c.y = Math.max(0, Math.min(dragOp.logicalH - o.h, o.y + dy));
    } else {
      let nx = o.x, ny = o.y, nw = o.w, nh = o.h;
      if (dragOp.mode.includes("w")) {
        const delta = Math.min(o.w - 1, Math.max(-o.x, dx));
        nx = o.x + delta;
        nw = o.w - delta;
      }
      if (dragOp.mode.includes("e")) {
        nw = Math.max(1, Math.min(dragOp.logicalW - o.x, o.w + dx));
      }
      if (dragOp.mode.includes("n")) {
        const delta = Math.min(o.h - 1, Math.max(-o.y, dy));
        ny = o.y + delta;
        nh = o.h - delta;
      }
      if (dragOp.mode.includes("s")) {
        nh = Math.max(1, Math.min(dragOp.logicalH - o.y, o.h + dy));
      }
      c.x = nx;
      c.y = ny;
      c.width = nw;
      c.height = nh;
    }
    markDirty();
  }
}

function onPointerUp() {
  dragOp = null;
}

function addItem() {
  const cur = currentItem.value;
  items.value.push(makeDefaultItem(cur?.source || "", cur?.target || ""));
  selectedItemIndex.value = items.value.length - 1;
  markDirty();
  void reloadCurrentImages();
}

function duplicateItem(idx) {
  const src = items.value[idx];
  if (!src) return;
  const copy = JSON.parse(JSON.stringify(src));
  items.value.splice(idx + 1, 0, copy);
  selectedItemIndex.value = idx + 1;
  markDirty();
}

function removeItem(idx) {
  if (items.value.length <= 1) return;
  items.value.splice(idx, 1);
  selectedItemIndex.value = Math.min(selectedItemIndex.value, items.value.length - 1);
  markDirty();
  void reloadCurrentImages();
}

function moveOperation(idx, delta) {
  const item = currentItem.value;
  if (!item || idx < 0) return;
  const next = idx + delta;
  if (next < 0 || next >= item.operations.length) return;
  const [moved] = item.operations.splice(idx, 1);
  item.operations.splice(next, 0, moved);
  markDirty();
}

function alignCrop(anchor) {
  const crop = activeCropOp.value;
  const s = sourceOrigImg.value;
  const tgt = targetOrigImg.value;
  if (!crop || !s) return;
  const tw = tgt ? Math.min(s.naturalWidth, tgt.naturalWidth) : (Number(crop.width) || s.naturalWidth);
  const th = tgt ? Math.min(s.naturalHeight, tgt.naturalHeight) : (Number(crop.height) || s.naturalHeight);
  if (anchor === "target-size") {
    crop.width = tw;
    crop.height = th;
  } else if (anchor === "top-left") {
    crop.x = 0;
    crop.y = 0;
  } else if (anchor === "center") {
    crop.x = Math.max(0, Math.floor((s.naturalWidth - (Number(crop.width) || tw)) / 2));
    crop.y = Math.max(0, Math.floor((s.naturalHeight - (Number(crop.height) || th)) / 2));
  } else if (anchor === "right-center") {
    crop.width = tw;
    crop.height = th;
    crop.x = Math.max(0, s.naturalWidth - tw);
    crop.y = Math.max(0, Math.floor((s.naturalHeight - th) / 2));
  }
  markDirty();
}

function opLabel(type) {
  const key = `imageProcess.op.${type}`;
  const label = t(key);
  return label === key ? type : label;
}

function opDesc(type) {
  const key = `imageProcess.opDesc.${type}`;
  const label = t(key);
  return label === key ? "" : label;
}

async function save() {
  if (saving.value) return false;
  const name = presetName.value.trim();
  if (!name) {
    errorText.value = t("imageProcess.nameRequired");
    return false;
  }
  saving.value = true;
  errorText.value = "";
  try {
    const data = await saveImageProcess(savedPresetName.value || name, buildDocument(), name);
    savedPresetName.value = data.name || name;
    presetName.value = data.name || name;
    dirty.value = false;
    syncTabMeta();
    props.onDataChanged();
    showTemporaryNotice(t("imageProcess.savedNotice", { name: savedPresetName.value }));
    return true;
  } catch (err) {
    errorText.value = err?.message || String(err);
    return false;
  } finally {
    saving.value = false;
  }
}

async function removePreset() {
  if (!savedPresetName.value) {
    props.onCloseSelf();
    return;
  }
  const ok = await dialogs.confirm({
    title: t("imageProcess.deleteTitle"),
    message: t("imageProcess.deleteConfirm", { name: savedPresetName.value }),
    confirmText: t("common.delete"),
    danger: true,
  });
  if (!ok) return;
  try {
    await deleteImageProcess(savedPresetName.value);
    dirty.value = false;
    syncTabMeta();
    props.onDataChanged();
    showTemporaryNotice(t("imageProcess.deletedNotice", { name: savedPresetName.value }));
    props.onCloseSelf();
  } catch (err) {
    errorText.value = err?.message || String(err);
  }
}

async function hydrateFromParams(nextParams) {
  const p = nextParams || props.params || {};
  errorText.value = "";
  try {
    await refreshImageProcesses();
  } catch {
    // Ignore preset list preload error.
  }

  let targetPresetName = String(p.name || "").trim();
  const focusPath = String(p.focusPath || p.sourcePath || "").trim();
  if (!targetPresetName && focusPath) {
    const matched = findMatchingImageProcessPreset(focusPath);
    if (matched?.preset?.name) {
      targetPresetName = matched.preset.name;
    }
  }

  if (targetPresetName) {
    loading.value = true;
    try {
      const data = await loadImageProcess(targetPresetName);
      const doc = data.document || {};
      savedPresetName.value = data.name || targetPresetName;
      presetName.value = doc.name || data.name || targetPresetName;
      description.value = doc.description || "";
      const loadedItems = Array.isArray(doc.items) && doc.items.length
        ? doc.items.map(normalizeItem)
        : [makeDefaultItem(p.sourcePath || "", p.targetPath || "")];
      items.value = loadedItems;

      let matchIdx = 0;
      const focusKey = normalizeImageProcessMatchKey(focusPath);
      if (focusKey) {
        const targetHit = loadedItems.findIndex(
          (it) => normalizeImageProcessMatchKey(it.target || it.source) === focusKey
        );
        if (targetHit >= 0) {
          matchIdx = targetHit;
        } else {
          const sourceHit = loadedItems.findIndex(
            (it) => normalizeImageProcessMatchKey(it.source) === focusKey
          );
          if (sourceHit >= 0) matchIdx = sourceHit;
        }
      }
      selectedItemIndex.value = matchIdx;
      dirty.value = false;
    } catch (err) {
      errorText.value = err?.message || String(err);
      savedPresetName.value = "";
      presetName.value = targetPresetName;
      items.value = [makeDefaultItem(p.sourcePath || "", p.targetPath || "")];
      selectedItemIndex.value = 0;
    } finally {
      loading.value = false;
    }
  } else {
    savedPresetName.value = "";
    const src = String(p.sourcePath || "").trim();
    const tgt = String(p.targetPath || "").trim();
    const stem = src ? src.split(/[\\/|]/).pop().replace(/\.[^.]+$/, "") : "";
    presetName.value = stem ? `${stem} Process` : "";
    description.value = "";
    items.value = [makeDefaultItem(src, tgt)];
    selectedItemIndex.value = 0;
    dirty.value = false;
  }
  zoomMode.value = "fit";
  syncTabMeta();
  await reloadCurrentImages();
}

async function onSwitchPreset(event) {
  const nextName = String(event.target.value || "").trim();
  if (!nextName || nextName === savedPresetName.value) return;
  if (dirty.value) {
    const ok = await dialogs.confirm({
      title: t("tabs.dirtyTitle"),
      message: t("imageProcess.switchDirtyConfirm"),
      confirmText: t("common.confirm"),
    });
    if (!ok) {
      event.target.value = savedPresetName.value;
      return;
    }
  }
  await hydrateFromParams({ name: nextName });
}

function onKeyDown(event) {
  if (!props.isActive()) return;
  if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "s") {
    event.preventDefault();
    void save();
    return;
  }
  const tag = String(event.target?.tagName || "").toUpperCase();
  if (tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT") return;
  const mk = activeMenuKeyingOp.value;
  if (mk && ["ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown"].includes(event.key)) {
    event.preventDefault();
    const step = event.shiftKey ? 10 : 1;
    if (event.key === "ArrowLeft") mk.x = (Number(mk.x) || 0) - step;
    if (event.key === "ArrowRight") mk.x = (Number(mk.x) || 0) + step;
    if (event.key === "ArrowUp") mk.y = (Number(mk.y) || 0) - step;
    if (event.key === "ArrowDown") mk.y = (Number(mk.y) || 0) + step;
    markDirty();
  }
}

watch(selectedItemIndex, () => {
  frameIndex.value = 0;
  syncTabMeta();
  void reloadCurrentImages();
});

watch([preferHd, frameIndex], () => {
  void reloadCurrentImages();
});

watch([viewMode, keyingOverlayOpacity, keyingPreviewMode, compareLeftSource], () => {
  scheduleRender();
});

onMounted(() => {
  window.addEventListener("pointermove", onPointerMove);
  window.addEventListener("pointerup", onPointerUp);
  window.addEventListener("keydown", onKeyDown);
  if (stageWrapRef.value && typeof ResizeObserver !== "undefined") {
    resizeObserver = new ResizeObserver((entries) => {
      for (const entry of entries) {
        const w = Math.round(entry.contentRect.width);
        const h = Math.round(entry.contentRect.height);
        if (w > 0 && h > 0) {
          stageSize.value = { width: w, height: h };
          scheduleRender();
        }
      }
    });
    resizeObserver.observe(stageWrapRef.value);
  }
  void hydrateFromParams(props.params);
});

onBeforeUnmount(() => {
  cancelAnimationFrame(renderRaf);
  resizeObserver?.disconnect();
  window.removeEventListener("pointermove", onPointerMove);
  window.removeEventListener("pointerup", onPointerUp);
  window.removeEventListener("keydown", onKeyDown);
});

defineExpose({
  save,
  updateParams: hydrateFromParams,
});
</script>

<template>
  <div class="image-process-editor">
    <datalist id="imgproc-resource-paths">
      <option v-for="p in resourcePathOptions" :key="p" :value="p" />
    </datalist>

    <!-- Top toolbar -->
    <header class="imgproc-topbar">
      <div class="imgproc-topbar-fields">
        <label v-if="imageProcessState.presets.length" class="imgproc-field-inline">
          <span>{{ t("imageProcess.switchPreset") }}</span>
          <select
            class="imgproc-select preset-picker"
            :value="savedPresetName"
            @change="onSwitchPreset"
          >
            <option value="">{{ t("imageProcess.newPresetOption") }}</option>
            <option v-for="pr in imageProcessState.presets" :key="pr.name" :value="pr.name">
              {{ pr.title || pr.name }} ({{ pr.itemCount }})
            </option>
          </select>
        </label>
        <label class="imgproc-field-inline">
          <span>{{ t("imageProcess.presetName") }}</span>
          <input
            v-model="presetName"
            type="text"
            class="imgproc-input name"
            :placeholder="t('imageProcess.presetNamePlaceholder')"
            @input="markDirty"
          />
        </label>
        <label class="imgproc-field-inline grow">
          <span>{{ t("imageProcess.description") }}</span>
          <input
            v-model="description"
            type="text"
            class="imgproc-input"
            :placeholder="t('imageProcess.descriptionPlaceholder')"
            @input="markDirty"
          />
        </label>
      </div>
      <div class="imgproc-topbar-actions">
        <span v-if="dirty" class="imgproc-dirty-badge">{{ t("imageProcess.unsaved") }}</span>
        <button class="button primary compact" type="button" :disabled="saving" @click="save">
          <Save :size="14" />
          <span>{{ saving ? t("common.saving") : t("common.save") }}</span>
        </button>
        <button
          v-if="savedPresetName"
          class="button danger compact"
          type="button"
          @click="removePreset"
        >
          <Trash2 :size="14" />
          <span>{{ t("common.delete") }}</span>
        </button>
      </div>
    </header>

    <div v-if="errorText" class="imgproc-error">{{ errorText }}</div>

    <!-- 3-column body -->
    <div class="imgproc-body">
      <!-- Left: Item list -->
      <aside class="imgproc-left">
        <div class="imgproc-panel-head">
          <strong>{{ t("imageProcess.itemsTitle") }} ({{ items.length }})</strong>
          <button class="button secondary compact" type="button" @click="addItem">
            <Plus :size="13" />
            <span>{{ t("imageProcess.addItem") }}</span>
          </button>
        </div>
        <div class="imgproc-search-wrap">
          <input
            v-model="itemSearch"
            type="search"
            class="imgproc-input"
            :placeholder="t('imageProcess.searchItems')"
          />
        </div>
        <div class="imgproc-item-list">
          <div
            v-for="{ item, idx } in filteredItems"
            :key="idx"
            class="imgproc-item-row"
            :class="{ active: idx === selectedItemIndex }"
            @click="selectedItemIndex = idx"
          >
            <div class="imgproc-item-title">
              <span class="imgproc-item-src" :title="item.source">{{ item.source || t("imageProcess.noPath") }}</span>
              <span v-if="item.selfTarget" class="imgproc-pill self">{{ t("imageProcess.selfBadge") }}</span>
            </div>
            <div v-if="!item.selfTarget && item.target" class="imgproc-item-sub" :title="item.target">
              → {{ item.target }}
            </div>
            <div class="imgproc-item-ops">
              <span
                v-for="(op, oi) in item.operations.filter(o => o.enabled !== false)"
                :key="oi"
                class="imgproc-op-chip"
              >
                {{ opLabel(op.type) }}
              </span>
              <span v-if="!item.operations.some(o => o.enabled !== false)" class="imgproc-op-chip empty">
                {{ t("imageProcess.noOps") }}
              </span>
            </div>
            <div class="imgproc-item-actions" @click.stop>
              <button class="icon-button-mini" type="button" :title="t('imageProcess.duplicateItem')" @click="duplicateItem(idx)">
                <Copy :size="12" />
              </button>
              <button
                class="icon-button-mini danger"
                type="button"
                :disabled="items.length <= 1"
                :title="t('common.delete')"
                @click="removeItem(idx)"
              >
                <Trash2 :size="12" />
              </button>
            </div>
          </div>
        </div>
      </aside>

      <!-- Center: Path controls + Interactive Stage -->
      <section v-if="currentItem" class="imgproc-center">
        <div class="imgproc-path-bar">
          <label class="imgproc-path-field">
            <span>{{ t("imageProcess.sourcePath") }}</span>
            <input
              v-model="currentItem.source"
              list="imgproc-resource-paths"
              type="text"
              class="imgproc-input"
              placeholder="DATA/GAMSELBK.PCX"
              @change="if (currentItem.selfTarget) currentItem.target = currentItem.source; markDirty(); reloadCurrentImages();"
            />
          </label>
          <label class="imgproc-path-field">
            <span>{{ t("imageProcess.targetPath") }}</span>
            <input
              v-model="currentItem.target"
              list="imgproc-resource-paths"
              type="text"
              class="imgproc-input"
              :disabled="currentItem.selfTarget"
              placeholder="DATA/MAINMENU.PCX"
              @change="markDirty(); reloadCurrentImages();"
            />
          </label>
          <label class="imgproc-check-inline">
            <input
              v-model="currentItem.selfTarget"
              type="checkbox"
              @change="if (currentItem.selfTarget) currentItem.target = currentItem.source; markDirty(); reloadCurrentImages();"
            />
            <span>{{ t("imageProcess.inPlaceTarget") }}</span>
          </label>
        </div>

        <!-- Active summary banner so user immediately sees what is happening -->
        <div class="imgproc-summary-bar">
          <span class="imgproc-summary-label">{{ t("imageProcess.currentFlow") }}:</span>
          <strong class="imgproc-summary-text">{{ activeOpsSummary }}</strong>
          <span
            v-if="activeCropOp && exactMatchState !== null"
            class="imgproc-meta-pill"
            :class="exactMatchState ? 'ok' : 'warn'"
          >
            {{ exactMatchState ? t("imageProcess.exactMatchOk") : t("imageProcess.exactMatchDiff") }}
          </span>
          <span v-if="activeMenuKeyingOp && keyingMaskStats" class="imgproc-meta-pill ok">
            {{ t("imageProcess.keyingStats", keyingMaskStats) }}
          </span>
        </div>

        <div class="imgproc-stage-toolbar">
          <div class="imgproc-seg">
            <button type="button" :class="{ active: viewMode === 'split' }" @click="viewMode = 'split'">
              {{ t("imageProcess.viewSideBySide") }}
            </button>
            <button type="button" :class="{ active: viewMode === 'compare' }" @click="viewMode = 'compare'">
              {{ t("imageProcess.viewCompareSlider") }}
            </button>
            <button type="button" :class="{ active: viewMode === 'edit' }" @click="viewMode = 'edit'">
              {{ t("imageProcess.viewEdit") }}
            </button>
            <button type="button" :class="{ active: viewMode === 'result' }" @click="viewMode = 'result'">
              {{ t("imageProcess.viewResult") }}
            </button>
          </div>
          <label class="imgproc-check-inline">
            <input v-model="preferHd" type="checkbox" />
            <span>{{ t("imageProcess.preferHd") }}</span>
          </label>
          <span v-if="sourceOrigImg" class="imgproc-meta-pill" :class="sourceIsHd ? 'ok' : ''">
            {{ t("imageProcess.srcShort") }}: {{ sourceIsHd ? t("imageProcess.hdBadge") : t("imageProcess.origBadge") }}
            {{ sourceImg ? `${sourceImg.naturalWidth}×${sourceImg.naturalHeight}` : `${sourceOrigImg.naturalWidth}×${sourceOrigImg.naturalHeight}` }}
          </span>
          <span v-if="targetOrigImg" class="imgproc-meta-pill" :class="targetIsHd ? 'ok' : ''">
            {{ t("imageProcess.tgtShort") }}: {{ targetIsHd ? t("imageProcess.hdBadge") : t("imageProcess.origBadge") }}
            {{ targetHdImg ? `${targetHdImg.naturalWidth}×${targetHdImg.naturalHeight}` : `${targetOrigImg.naturalWidth}×${targetOrigImg.naturalHeight}` }}
          </span>
          <div class="imgproc-zoom-controls">
            <button class="icon-button-mini" type="button" @click="zoomOut">
              <ZoomOut :size="13" />
            </button>
            <span>{{ effectiveZoomPercent }}%</span>
            <button class="icon-button-mini" type="button" @click="zoomIn">
              <ZoomIn :size="13" />
            </button>
            <button class="imgproc-mini-btn" :class="{ active: zoomMode === 'fit' }" type="button" @click="zoomFit">
              {{ t("imageProcess.zoomFit") }}
            </button>
            <button class="imgproc-mini-btn" :class="{ active: zoomMode === 'manual' && manualZoom === 1 }" type="button" @click="zoomActual">
              1:1
            </button>
          </div>
        </div>

        <div ref="stageWrapRef" class="imgproc-stage-wrap">
          <div v-if="!sourceImg" class="imgproc-empty-stage">
            <FolderOpen :size="28" />
            <p>{{ t("imageProcess.emptyStageHint") }}</p>
          </div>

          <div v-else class="imgproc-stage-panes" :class="`mode-${viewMode}`">
            <div v-show="viewMode === 'edit' || viewMode === 'split'" class="imgproc-pane">
              <div class="imgproc-pane-label">
                <span>{{ activeMenuKeyingOp ? t("imageProcess.keyingCanvasLabel") : t("imageProcess.sourceCanvasLabel") }}</span>
                <label v-if="activeMenuKeyingOp" class="imgproc-opacity-slider">
                  <span>{{ t("imageProcess.overlayOpacity") }}</span>
                  <input v-model.number="keyingOverlayOpacity" type="range" min="0.1" max="1" step="0.05" />
                </label>
              </div>
              <div
                class="imgproc-canvas-box"
                :style="{
                  width: editCanvasDisplaySize.width ? `${editCanvasDisplaySize.width}px` : 'auto',
                  height: editCanvasDisplaySize.height ? `${editCanvasDisplaySize.height}px` : 'auto',
                }"
              >
                <canvas ref="editCanvasRef" class="imgproc-canvas checkerboard" />
                <!-- Interactive Crop Box -->
                <div
                  v-if="cropBoxStyle"
                  class="imgproc-crop-box"
                  :style="cropBoxStyle"
                  @pointerdown="startCropDrag('move', $event)"
                >
                  <span class="imgproc-crop-handle nw" @pointerdown="startCropDrag('nw', $event)" />
                  <span class="imgproc-crop-handle n" @pointerdown="startCropDrag('n', $event)" />
                  <span class="imgproc-crop-handle ne" @pointerdown="startCropDrag('ne', $event)" />
                  <span class="imgproc-crop-handle e" @pointerdown="startCropDrag('e', $event)" />
                  <span class="imgproc-crop-handle se" @pointerdown="startCropDrag('se', $event)" />
                  <span class="imgproc-crop-handle s" @pointerdown="startCropDrag('s', $event)" />
                  <span class="imgproc-crop-handle sw" @pointerdown="startCropDrag('sw', $event)" />
                  <span class="imgproc-crop-handle w" @pointerdown="startCropDrag('w', $event)" />
                </div>
                <!-- Interactive Menu-Keying Draggable Box -->
                <div
                  v-if="keyingBoxStyle"
                  class="imgproc-keying-box"
                  :style="keyingBoxStyle"
                  :title="t('imageProcess.dragKeyingHint')"
                  @pointerdown="startKeyingDrag($event)"
                />
              </div>
            </div>

            <div v-show="viewMode === 'compare'" class="imgproc-pane">
              <div class="imgproc-pane-label">
                <span>{{ t("imageProcess.compareLeftLabel") }}</span>
                <div class="imgproc-seg small">
                  <button
                    type="button"
                    :class="{ active: compareLeftSource === 'target-hd' }"
                    @click="compareLeftSource = 'target-hd'"
                  >
                    {{ targetIsHd ? t("imageProcess.compareTargetHd") : t("imageProcess.compareTargetHdFallback") }}
                  </button>
                  <button
                    type="button"
                    :class="{ active: compareLeftSource === 'target-orig' }"
                    @click="compareLeftSource = 'target-orig'"
                  >
                    {{ t("imageProcess.compareTargetOrig") }}
                  </button>
                  <button
                    v-if="!activeMenuKeyingOp"
                    type="button"
                    :class="{ active: compareLeftSource === 'before-hd' }"
                    @click="compareLeftSource = 'before-hd'"
                  >
                    {{ t("imageProcess.compareSourceHd") }}
                  </button>
                </div>
                <span class="imgproc-meta-pill">VS {{ t("imageProcess.resultCanvasLabel") }}</span>
                <input
                  v-model.number="compareSplitPercent"
                  type="range"
                  min="0"
                  max="100"
                  step="1"
                  class="imgproc-compare-range"
                />
                <span>{{ compareSplitPercent }}%</span>
              </div>
              <div
                class="imgproc-canvas-box imgproc-compare-box"
                :style="{
                  width: compareCanvasDisplaySize.width ? `${compareCanvasDisplaySize.width}px` : 'auto',
                  height: compareCanvasDisplaySize.height ? `${compareCanvasDisplaySize.height}px` : 'auto',
                }"
                @pointerdown="startCompareDrag"
              >
                <canvas ref="compareRightCanvasRef" class="imgproc-canvas checkerboard" />
                <div
                  class="imgproc-compare-clip"
                  :style="{ clipPath: `inset(0 ${100 - compareSplitPercent}% 0 0)` }"
                >
                  <canvas ref="compareLeftCanvasRef" class="imgproc-canvas checkerboard" />
                </div>
                <div
                  class="imgproc-compare-divider"
                  :style="{ left: `${compareSplitPercent}%` }"
                />
                <span class="imgproc-compare-tag left">
                  {{
                    compareLeftSource === "target-orig"
                      ? t("imageProcess.compareTargetOrig")
                      : compareLeftSource === "before-hd"
                        ? t("imageProcess.compareSourceHd")
                        : (targetIsHd ? t("imageProcess.compareTargetHd") : t("imageProcess.compareTargetOrig"))
                  }}
                </span>
                <span class="imgproc-compare-tag right">{{ t("imageProcess.resultCanvasLabel") }}</span>
              </div>
            </div>

            <div v-show="viewMode === 'result' || viewMode === 'split'" class="imgproc-pane">
              <div class="imgproc-pane-label">
                <span>
                  {{ activeMenuKeyingOp ? t("imageProcess.keyingResultLabel") : t("imageProcess.resultCanvasLabel") }}
                  <template v-if="resultNaturalSize.width">
                    ({{ resultNaturalSize.width }}×{{ resultNaturalSize.height }})
                  </template>
                </span>
                <div v-if="activeMenuKeyingOp" class="imgproc-seg small">
                  <button
                    type="button"
                    :class="{ active: keyingPreviewMode === 'after' }"
                    @click="keyingPreviewMode = 'after'"
                  >
                    {{ t("imageProcess.keyingModeAfter") }}
                  </button>
                  <button
                    type="button"
                    :class="{ active: keyingPreviewMode === 'mask' }"
                    @click="keyingPreviewMode = 'mask'"
                  >
                    {{ t("imageProcess.keyingModeMask") }}
                  </button>
                  <button
                    type="button"
                    :class="{ active: keyingPreviewMode === 'before' }"
                    @click="keyingPreviewMode = 'before'"
                  >
                    {{ t("imageProcess.keyingModeBefore") }}
                  </button>
                </div>
              </div>
              <div
                class="imgproc-canvas-box"
                :style="{
                  width: resultCanvasDisplaySize.width ? `${resultCanvasDisplaySize.width}px` : 'auto',
                  height: resultCanvasDisplaySize.height ? `${resultCanvasDisplaySize.height}px` : 'auto',
                }"
              >
                <canvas ref="resultCanvasRef" class="imgproc-canvas checkerboard" />
              </div>
            </div>
          </div>
        </div>
      </section>

      <!-- Right: Toggleable Operation Switches & Config -->
      <aside v-if="currentItem" class="imgproc-right">
        <div class="imgproc-panel-head">
          <div class="imgproc-panel-head-title">
            <strong>{{ t("imageProcess.pipelineTitle") }}</strong>
            <span class="imgproc-meta-pill">
              {{ currentItem.operations.filter(o => o.enabled !== false).length }} / {{ ALL_OP_CATALOG.length }}
            </span>
          </div>
          <span
            v-if="selectedItemPathLabel"
            class="imgproc-panel-subtle"
            :title="selectedItemPathLabel"
          >
            {{ selectedItemPathLabel }}
          </span>
        </div>

        <div class="imgproc-op-list">
          <div
            v-for="slot in orderedOpSlots"
            :key="slot.key"
            class="imgproc-op-card"
            :class="{ 'is-active': slot.active, disabled: !slot.active }"
          >
            <div class="imgproc-op-card-head">
              <label class="imgproc-switch-label">
                <input
                  type="checkbox"
                  class="imgproc-toggle-input"
                  :checked="slot.active"
                  @change="toggleOpEnabled(slot.type, $event.target.checked)"
                />
                <span class="imgproc-toggle-track" />
                <component :is="slot.icon" :size="13" />
                <strong>{{ opLabel(slot.type) }}</strong>
              </label>
              <div v-if="slot.active && slot.opIndex >= 0" class="imgproc-op-card-btns">
                <button
                  class="icon-button-mini"
                  type="button"
                  :disabled="slot.opIndex === 0"
                  @click="moveOperation(slot.opIndex, -1)"
                >
                  <ArrowUp :size="12" />
                </button>
                <button
                  class="icon-button-mini"
                  type="button"
                  :disabled="slot.opIndex === currentItem.operations.length - 1"
                  @click="moveOperation(slot.opIndex, 1)"
                >
                  <ArrowDown :size="12" />
                </button>
              </div>
            </div>

            <div v-if="opDesc(slot.type)" class="imgproc-op-desc">{{ opDesc(slot.type) }}</div>

            <!-- Expanded config form when toggle is ON -->
            <template v-if="slot.active && slot.op">
              <!-- Crop fields -->
              <div v-if="slot.type === 'crop'" class="imgproc-op-fields">
                <div class="imgproc-grid-4">
                  <label>X <input v-model.number="slot.op.x" type="number" class="imgproc-num" @input="markDirty" /></label>
                  <label>Y <input v-model.number="slot.op.y" type="number" class="imgproc-num" @input="markDirty" /></label>
                  <label>W <input v-model.number="slot.op.width" type="number" min="1" class="imgproc-num" @input="markDirty" /></label>
                  <label>H <input v-model.number="slot.op.height" type="number" min="1" class="imgproc-num" @input="markDirty" /></label>
                </div>
                <div class="imgproc-quick-row">
                  <button class="imgproc-mini-btn" type="button" @click="alignCrop('target-size')">{{ t("imageProcess.alignTargetSize") }}</button>
                  <button class="imgproc-mini-btn" type="button" @click="alignCrop('top-left')">{{ t("imageProcess.alignTopLeft") }}</button>
                  <button class="imgproc-mini-btn" type="button" @click="alignCrop('center')">{{ t("imageProcess.alignCenter") }}</button>
                  <button class="imgproc-mini-btn" type="button" @click="alignCrop('right-center')">{{ t("imageProcess.alignRightCenter") }}</button>
                </div>
                <label class="imgproc-check-inline">
                  <input v-model="slot.op.requireExactMatch" type="checkbox" @change="markDirty" />
                  <span>{{ t("imageProcess.requireExactMatch") }}</span>
                </label>
              </div>

              <!-- Keep Black Border fields -->
              <div v-else-if="slot.type === 'keep-black-border'" class="imgproc-op-fields">
                <div class="imgproc-border-row">
                  <span class="imgproc-meta-pill">{{ t("imageProcess.detectedBorder") }}: {{ detectedBorderLabel }}</span>
                  <div class="imgproc-seg small">
                    <button
                      type="button"
                      :class="{ active: slot.op.mode === 'original' }"
                      @click="slot.op.mode = 'original'; markDirty();"
                    >
                      {{ t("imageProcess.borderOriginal") }}
                    </button>
                    <button
                      type="button"
                      :class="{ active: slot.op.mode !== 'original' }"
                      @click="slot.op.mode = 'color'; markDirty();"
                    >
                      {{ t("imageProcess.borderColor") }}
                    </button>
                  </div>
                  <input
                    v-if="slot.op.mode !== 'original'"
                    v-model="slot.op.color"
                    type="color"
                    class="imgproc-color"
                    @input="markDirty"
                  />
                </div>
              </div>

              <!-- Menu-Keying fields -->
              <div v-else-if="slot.type === 'menu-keying'" class="imgproc-op-fields">
                <label class="imgproc-path-field">
                  <span>{{ t("imageProcess.keyingBackground") }}</span>
                  <input
                    v-model="slot.op.background"
                    list="imgproc-resource-paths"
                    type="text"
                    class="imgproc-input"
                    placeholder="DATA/GAMSELBK.PCX"
                    @change="markDirty(); reloadCurrentImages();"
                  />
                </label>
                <div class="imgproc-grid-2">
                  <label>X <input v-model.number="slot.op.x" type="number" class="imgproc-num" @input="markDirty" /></label>
                  <label>Y <input v-model.number="slot.op.y" type="number" class="imgproc-num" @input="markDirty" /></label>
                </div>
                <div class="imgproc-quick-row">
                  <label class="imgproc-check-inline">
                    <input v-model="slot.op.horizontal" type="checkbox" @change="markDirty" />
                    <span>{{ t("imageProcess.centerHorizontal") }}</span>
                  </label>
                  <label class="imgproc-check-inline">
                    <input v-model="slot.op.vertical" type="checkbox" @change="markDirty" />
                    <span>{{ t("imageProcess.centerVertical") }}</span>
                  </label>
                </div>
                <label class="imgproc-slider-row">
                  <span>{{ t("imageProcess.keyingThreshold") }}: <strong>{{ slot.op.threshold ?? 48 }}</strong></span>
                  <input
                    :value="slot.op.threshold ?? 48"
                    type="range"
                    min="4"
                    max="160"
                    step="1"
                    @input="slot.op.threshold = Number($event.target.value); markDirty();"
                  />
                </label>
              </div>

              <!-- Flip fields -->
              <div v-else-if="slot.type === 'flip'" class="imgproc-op-fields">
                <div class="imgproc-quick-row">
                  <label class="imgproc-check-inline">
                    <input v-model="slot.op.horizontal" type="checkbox" @change="markDirty" />
                    <span>{{ t("imageProcess.flipHorizontal") }}</span>
                  </label>
                  <label class="imgproc-check-inline">
                    <input v-model="slot.op.vertical" type="checkbox" @change="markDirty" />
                    <span>{{ t("imageProcess.flipVertical") }}</span>
                  </label>
                </div>
              </div>

              <!-- Rotate fields -->
              <div v-else-if="slot.type === 'rotate'" class="imgproc-op-fields">
                <div class="imgproc-quick-row">
                  <button class="imgproc-mini-btn" type="button" @click="slot.op.angle = 90; markDirty();">90°</button>
                  <button class="imgproc-mini-btn" type="button" @click="slot.op.angle = 180; markDirty();">180°</button>
                  <button class="imgproc-mini-btn" type="button" @click="slot.op.angle = 270; markDirty();">270°</button>
                  <input v-model.number="slot.op.angle" type="number" step="1" class="imgproc-num" @input="markDirty" />
                </div>
              </div>

              <!-- Resize / Fit fields -->
              <div v-else-if="slot.type === 'fit'" class="imgproc-op-fields">
                <div class="imgproc-grid-2">
                  <label>W <input v-model.number="slot.op.width" type="number" min="1" class="imgproc-num" @input="markDirty" /></label>
                  <label>H <input v-model.number="slot.op.height" type="number" min="1" class="imgproc-num" @input="markDirty" /></label>
                </div>
                <div class="imgproc-quick-row">
                  <select v-model="slot.op.fit" class="imgproc-select" @change="markDirty">
                    <option value="ASPECT_FIT">{{ t("imageProcess.fitContain") }}</option>
                    <option value="COVER">{{ t("imageProcess.fitCover") }}</option>
                    <option value="STRETCH">{{ t("imageProcess.fitStretch") }}</option>
                  </select>
                  <button
                    v-if="targetOrigImg"
                    class="imgproc-mini-btn"
                    type="button"
                    @click="slot.op.width = targetOrigImg.naturalWidth; slot.op.height = targetOrigImg.naturalHeight; markDirty();"
                  >
                    {{ t("imageProcess.useTargetSize") }}
                  </button>
                </div>
              </div>

              <!-- Fill Color fields -->
              <div v-else-if="slot.type === 'fill-color'" class="imgproc-op-fields">
                <div class="imgproc-quick-row">
                  <select v-model="slot.op.mode" class="imgproc-select" @change="markDirty">
                    <option value="background">{{ t("imageProcess.fillBackground") }}</option>
                    <option value="border">{{ t("imageProcess.fillBorder") }}</option>
                    <option value="tint">{{ t("imageProcess.fillTint") }}</option>
                  </select>
                  <input v-model="slot.op.color" type="color" class="imgproc-color" @input="markDirty" />
                </div>
                <div class="imgproc-grid-2">
                  <label v-if="slot.op.mode === 'border'">
                    {{ t("imageProcess.borderWidth") }}
                    <input v-model.number="slot.op.width" type="number" min="1" class="imgproc-num" @input="markDirty" />
                  </label>
                  <label>
                    {{ t("imageProcess.opacity") }} ({{ Math.round((slot.op.opacity ?? 1) * 100) }}%)
                    <input v-model.number="slot.op.opacity" type="range" min="0" max="1" step="0.05" @input="markDirty" />
                  </label>
                </div>
              </div>
            </template>
          </div>
        </div>

        <details
          :open="showJsonPreview"
          class="imgproc-json-details"
          @toggle="showJsonPreview = $event.target.open"
        >
          <summary>{{ t("imageProcess.jsonPreview") }}</summary>
          <pre class="imgproc-json-pre">{{ jsonPreview }}</pre>
        </details>
      </aside>
    </div>
  </div>
</template>
