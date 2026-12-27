<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import {
  ArrowDown,
  ArrowUp,
  Check,
  Copy,
  Crop,
  Eye,
  FlipHorizontal2,
  FolderOpen,
  Layers,
  Maximize2,
  PaintBucket,
  Plus,
  RotateCw,
  Save,
  Sliders,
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

const viewMode = ref("edit"); // "edit" | "result" | "split"
const preferHd = ref(true);
const frameIndex = ref(0);
const zoom = ref(1);
const keyingOverlayOpacity = ref(1);

const sourceImg = ref(null);
const sourceOrigImg = ref(null);
const sourceIsHd = ref(false);
const targetOrigImg = ref(null);
const bgImg = ref(null);
const bgIsHd = ref(false);

const resultCanvasRef = ref(null);
const editCanvasRef = ref(null);
const stageWrapRef = ref(null);

const detectedBorder = ref({ top: 0, right: 0, bottom: 0, left: 0, hasBorder: false });
const exactMatchState = ref(null); // null | true | false

let dragOp = null;
let loadToken = 0;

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
      out.operations = item.operations.map((op) => {
        const clean = { ...op };
        if (clean.enabled !== false) {
          delete clean.enabled;
        }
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
    bgImg.value = null;
    detectedBorder.value = { top: 0, right: 0, bottom: 0, left: 0, hasBorder: false };
    exactMatchState.value = null;
    scheduleRender();
    return;
  }
  const f = Math.max(0, Math.trunc(Number(frameIndex.value) || 0));
  const tgtPath = item.selfTarget ? item.source : (item.target || item.source);
  const mk = activeMenuKeyingOp.value;
  const bgPath = mk ? (mk.background || "DATA/GAMSELBK.PCX") : "";

  const [origS, hdS, origT, origBg, hdBg] = await Promise.all([
    loadImage(imageProcessAssetUrl(item.source, "original", f)),
    preferHd.value ? loadImage(imageProcessAssetUrl(item.source, "ai", f)) : Promise.resolve(null),
    tgtPath.toLowerCase() === item.source.toLowerCase()
      ? Promise.resolve(null)
      : loadImage(imageProcessAssetUrl(tgtPath, "original", f)),
    bgPath ? loadImage(imageProcessAssetUrl(bgPath, "original", 0)) : Promise.resolve(null),
    bgPath && preferHd.value ? loadImage(imageProcessAssetUrl(bgPath, "ai", 0)) : Promise.resolve(null),
  ]);
  if (token !== loadToken) return;

  sourceOrigImg.value = origS;
  sourceImg.value = hdS || origS;
  sourceIsHd.value = Boolean(hdS);
  targetOrigImg.value = origT || origS;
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
  if (!b) return 1;
  // Standard H3 GAMSELBK is 800x600; infer scale from source scale or ratio.
  if (bgIsHd.value && b.naturalWidth >= 1600) {
    return Math.max(1, Math.round(b.naturalWidth / 800));
  }
  return 1;
}

function renderPipelineCanvas() {
  const item = currentItem.value;
  const sImg = sourceImg.value;
  const oImg = sourceOrigImg.value;
  if (!item || !sImg || !oImg) return null;

  const scale = sourceScaleFactor();
  const mk = activeMenuKeyingOp.value;
  if (mk && bgImg.value) {
    const bImg = bgImg.value;
    const bScale = bgScaleFactor();
    const out = document.createElement("canvas");
    out.width = bImg.naturalWidth;
    out.height = bImg.naturalHeight;
    const ctx = out.getContext("2d");
    ctx.drawImage(bImg, 0, 0);
    let left = Number(mk.x) || 0;
    let top = Number(mk.y) || 0;
    if (mk.horizontal) left -= Math.floor(oImg.naturalWidth / 2);
    if (mk.vertical) top -= Math.floor(oImg.naturalHeight / 2);
    ctx.save();
    ctx.globalAlpha = keyingOverlayOpacity.value;
    ctx.drawImage(
      sImg,
      left * bScale,
      top * bScale,
      oImg.naturalWidth * bScale,
      oImg.naturalHeight * bScale
    );
    ctx.restore();
    return out;
  }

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

let renderRaf = 0;
function scheduleRender() {
  cancelAnimationFrame(renderRaf);
  renderRaf = requestAnimationFrame(() => {
    checkExactMatch();
    const resCanvas = renderPipelineCanvas();
    if (resultCanvasRef.value && resCanvas) {
      resultCanvasRef.value.width = resCanvas.width;
      resultCanvasRef.value.height = resCanvas.height;
      const ctx = resultCanvasRef.value.getContext("2d");
      ctx.clearRect(0, 0, resCanvas.width, resCanvas.height);
      ctx.drawImage(resCanvas, 0, 0);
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
      }
    }
  });
}

// Interactive crop & menu-keying overlay geometry (in native 1x coordinates)
const editLogicalSize = computed(() => {
  if (activeMenuKeyingOp.value && bgImg.value) {
    const bScale = bgScaleFactor();
    return {
      width: Math.round(bgImg.value.naturalWidth / bScale),
      height: Math.round(bgImg.value.naturalHeight / bScale),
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

function onPointerMove(event) {
  if (!dragOp) return;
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

function addOperation(type) {
  const item = currentItem.value;
  if (!item) return;
  const sw = sourceOrigImg.value?.naturalWidth || 100;
  const sh = sourceOrigImg.value?.naturalHeight || 100;
  const tw = targetOrigImg.value?.naturalWidth || sw;
  const th = targetOrigImg.value?.naturalHeight || sh;
  let op;
  if (type === "crop") {
    op = { type: "crop", x: 0, y: 0, width: Math.min(sw, tw), height: Math.min(sh, th), requireExactMatch: false, enabled: true };
  } else if (type === "keep-black-border") {
    op = { type: "keep-black-border", mode: "color", color: "#000000", enabled: true };
  } else if (type === "menu-keying") {
    op = { type: "menu-keying", background: "DATA/GAMSELBK.PCX", x: 400, y: 300, horizontal: true, vertical: true, enabled: true };
  } else if (type === "flip") {
    op = { type: "flip", horizontal: true, vertical: false, enabled: true };
  } else if (type === "rotate") {
    op = { type: "rotate", angle: 90, enabled: true };
  } else if (type === "fit") {
    op = { type: "fit", fit: "ASPECT_FIT", width: tw, height: th, enabled: true };
  } else if (type === "fill-color") {
    op = { type: "fill-color", mode: "background", color: "#000000", width: 1, opacity: 1, enabled: true };
  } else {
    return;
  }
  item.operations.push(op);
  markDirty();
  if (type === "menu-keying") {
    void reloadCurrentImages();
  }
}

function moveOperation(idx, delta) {
  const item = currentItem.value;
  if (!item) return;
  const next = idx + delta;
  if (next < 0 || next >= item.operations.length) return;
  const [moved] = item.operations.splice(idx, 1);
  item.operations.splice(next, 0, moved);
  markDirty();
}

function removeOperation(idx) {
  const item = currentItem.value;
  if (!item) return;
  const removed = item.operations[idx];
  item.operations.splice(idx, 1);
  markDirty();
  if (removed?.type === "menu-keying") {
    void reloadCurrentImages();
  }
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

watch([viewMode, keyingOverlayOpacity], () => {
  scheduleRender();
});

onMounted(() => {
  window.addEventListener("pointermove", onPointerMove);
  window.addEventListener("pointerup", onPointerUp);
  window.addEventListener("keydown", onKeyDown);
  void hydrateFromParams(props.params);
});

onBeforeUnmount(() => {
  cancelAnimationFrame(renderRaf);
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
              <span v-for="(op, oi) in item.operations" :key="oi" class="imgproc-op-chip" :class="{ disabled: op.enabled === false }">
                {{ opLabel(op.type) }}
              </span>
              <span v-if="!item.operations.length" class="imgproc-op-chip empty">{{ t("imageProcess.noOps") }}</span>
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

        <div class="imgproc-stage-toolbar">
          <div class="imgproc-seg">
            <button type="button" :class="{ active: viewMode === 'edit' }" @click="viewMode = 'edit'">
              {{ t("imageProcess.viewEdit") }}
            </button>
            <button type="button" :class="{ active: viewMode === 'result' }" @click="viewMode = 'result'">
              {{ t("imageProcess.viewResult") }}
            </button>
            <button type="button" :class="{ active: viewMode === 'split' }" @click="viewMode = 'split'">
              {{ t("imageProcess.viewSideBySide") }}
            </button>
          </div>
          <label class="imgproc-check-inline">
            <input v-model="preferHd" type="checkbox" />
            <span>{{ t("imageProcess.preferHd") }}</span>
          </label>
          <span v-if="sourceOrigImg" class="imgproc-meta-pill">
            {{ sourceIsHd ? t("imageProcess.hdBadge") : t("imageProcess.origBadge") }}
            {{ sourceOrigImg.naturalWidth }}×{{ sourceOrigImg.naturalHeight }}
            <template v-if="sourceImg && sourceIsHd">({{ sourceImg.naturalWidth }}×{{ sourceImg.naturalHeight }})</template>
          </span>
          <span
            v-if="activeCropOp && exactMatchState !== null"
            class="imgproc-meta-pill"
            :class="exactMatchState ? 'ok' : 'warn'"
          >
            {{ exactMatchState ? t("imageProcess.exactMatchOk") : t("imageProcess.exactMatchDiff") }}
          </span>
          <div class="imgproc-zoom-controls">
            <button class="icon-button-mini" type="button" @click="zoom = Math.max(0.25, +(zoom - 0.25).toFixed(2))">
              <ZoomOut :size="13" />
            </button>
            <span>{{ Math.round(zoom * 100) }}%</span>
            <button class="icon-button-mini" type="button" @click="zoom = Math.min(8, +(zoom + 0.25).toFixed(2))">
              <ZoomIn :size="13" />
            </button>
            <button class="icon-button-mini" type="button" @click="zoom = 1">1:1</button>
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
                {{ activeMenuKeyingOp ? t("imageProcess.keyingCanvasLabel") : t("imageProcess.sourceCanvasLabel") }}
                <label v-if="activeMenuKeyingOp" class="imgproc-opacity-slider">
                  <span>{{ t("imageProcess.overlayOpacity") }}</span>
                  <input v-model.number="keyingOverlayOpacity" type="range" min="0.1" max="1" step="0.05" />
                </label>
              </div>
              <div class="imgproc-canvas-box" :style="{ transform: `scale(${zoom})`, transformOrigin: 'top left' }">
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

            <div v-show="viewMode === 'result' || viewMode === 'split'" class="imgproc-pane">
              <div class="imgproc-pane-label">{{ t("imageProcess.resultCanvasLabel") }}</div>
              <div class="imgproc-canvas-box" :style="{ transform: `scale(${zoom})`, transformOrigin: 'top left' }">
                <canvas ref="resultCanvasRef" class="imgproc-canvas checkerboard" />
              </div>
            </div>
          </div>
        </div>
      </section>

      <!-- Right: Operation Pipeline -->
      <aside v-if="currentItem" class="imgproc-right">
        <div class="imgproc-panel-head">
          <strong>{{ t("imageProcess.pipelineTitle") }}</strong>
        </div>

        <div class="imgproc-add-ops">
          <button class="imgproc-add-btn" type="button" @click="addOperation('crop')">
            <Crop :size="12" /> {{ opLabel("crop") }}
          </button>
          <button class="imgproc-add-btn" type="button" @click="addOperation('keep-black-border')">
            <Square :size="12" /> {{ opLabel("keep-black-border") }}
          </button>
          <button class="imgproc-add-btn" type="button" @click="addOperation('menu-keying')">
            <Layers :size="12" /> {{ opLabel("menu-keying") }}
          </button>
          <button class="imgproc-add-btn" type="button" @click="addOperation('flip')">
            <FlipHorizontal2 :size="12" /> {{ opLabel("flip") }}
          </button>
          <button class="imgproc-add-btn" type="button" @click="addOperation('rotate')">
            <RotateCw :size="12" /> {{ opLabel("rotate") }}
          </button>
          <button class="imgproc-add-btn" type="button" @click="addOperation('fit')">
            <Maximize2 :size="12" /> {{ opLabel("fit") }}
          </button>
          <button class="imgproc-add-btn" type="button" @click="addOperation('fill-color')">
            <PaintBucket :size="12" /> {{ opLabel("fill-color") }}
          </button>
        </div>

        <div class="imgproc-op-list">
          <div v-if="!currentItem.operations.length" class="imgproc-empty-ops">
            {{ t("imageProcess.emptyPipelineHint") }}
          </div>

          <div
            v-for="(op, idx) in currentItem.operations"
            :key="idx"
            class="imgproc-op-card"
            :class="{ disabled: op.enabled === false }"
          >
            <div class="imgproc-op-card-head">
              <label class="imgproc-check-inline">
                <input
                  type="checkbox"
                  :checked="op.enabled !== false"
                  @change="op.enabled = $event.target.checked; markDirty();"
                />
                <strong>{{ idx + 1 }}. {{ opLabel(op.type) }}</strong>
              </label>
              <div class="imgproc-op-card-btns">
                <button class="icon-button-mini" type="button" :disabled="idx === 0" @click="moveOperation(idx, -1)">
                  <ArrowUp :size="12" />
                </button>
                <button class="icon-button-mini" type="button" :disabled="idx === currentItem.operations.length - 1" @click="moveOperation(idx, 1)">
                  <ArrowDown :size="12" />
                </button>
                <button class="icon-button-mini danger" type="button" @click="removeOperation(idx)">
                  <Trash2 :size="12" />
                </button>
              </div>
            </div>

            <!-- Crop fields -->
            <div v-if="op.type === 'crop'" class="imgproc-op-fields">
              <div class="imgproc-grid-4">
                <label>X <input v-model.number="op.x" type="number" class="imgproc-num" @input="markDirty" /></label>
                <label>Y <input v-model.number="op.y" type="number" class="imgproc-num" @input="markDirty" /></label>
                <label>W <input v-model.number="op.width" type="number" min="1" class="imgproc-num" @input="markDirty" /></label>
                <label>H <input v-model.number="op.height" type="number" min="1" class="imgproc-num" @input="markDirty" /></label>
              </div>
              <div class="imgproc-quick-row">
                <button class="imgproc-mini-btn" type="button" @click="alignCrop('target-size')">{{ t("imageProcess.alignTargetSize") }}</button>
                <button class="imgproc-mini-btn" type="button" @click="alignCrop('top-left')">{{ t("imageProcess.alignTopLeft") }}</button>
                <button class="imgproc-mini-btn" type="button" @click="alignCrop('center')">{{ t("imageProcess.alignCenter") }}</button>
                <button class="imgproc-mini-btn" type="button" @click="alignCrop('right-center')">{{ t("imageProcess.alignRightCenter") }}</button>
              </div>
              <label class="imgproc-check-inline">
                <input v-model="op.requireExactMatch" type="checkbox" @change="markDirty" />
                <span>{{ t("imageProcess.requireExactMatch") }}</span>
              </label>
            </div>

            <!-- Keep Black Border fields -->
            <div v-else-if="op.type === 'keep-black-border'" class="imgproc-op-fields">
              <div class="imgproc-border-row">
                <span class="imgproc-meta-pill">{{ t("imageProcess.detectedBorder") }}: {{ detectedBorderLabel }}</span>
                <div class="imgproc-seg small">
                  <button
                    type="button"
                    :class="{ active: op.mode === 'original' }"
                    @click="op.mode = 'original'; markDirty();"
                  >
                    {{ t("imageProcess.borderOriginal") }}
                  </button>
                  <button
                    type="button"
                    :class="{ active: op.mode !== 'original' }"
                    @click="op.mode = 'color'; markDirty();"
                  >
                    {{ t("imageProcess.borderColor") }}
                  </button>
                </div>
                <input
                  v-if="op.mode !== 'original'"
                  v-model="op.color"
                  type="color"
                  class="imgproc-color"
                  @input="markDirty"
                />
              </div>
            </div>

            <!-- Menu-Keying fields -->
            <div v-else-if="op.type === 'menu-keying'" class="imgproc-op-fields">
              <label class="imgproc-path-field">
                <span>{{ t("imageProcess.keyingBackground") }}</span>
                <input
                  v-model="op.background"
                  list="imgproc-resource-paths"
                  type="text"
                  class="imgproc-input"
                  placeholder="DATA/GAMSELBK.PCX"
                  @change="markDirty(); reloadCurrentImages();"
                />
              </label>
              <div class="imgproc-grid-2">
                <label>X <input v-model.number="op.x" type="number" class="imgproc-num" @input="markDirty" /></label>
                <label>Y <input v-model.number="op.y" type="number" class="imgproc-num" @input="markDirty" /></label>
              </div>
              <div class="imgproc-quick-row">
                <label class="imgproc-check-inline">
                  <input v-model="op.horizontal" type="checkbox" @change="markDirty" />
                  <span>{{ t("imageProcess.centerHorizontal") }}</span>
                </label>
                <label class="imgproc-check-inline">
                  <input v-model="op.vertical" type="checkbox" @change="markDirty" />
                  <span>{{ t("imageProcess.centerVertical") }}</span>
                </label>
              </div>
            </div>

            <!-- Flip fields -->
            <div v-else-if="op.type === 'flip'" class="imgproc-op-fields">
              <div class="imgproc-quick-row">
                <label class="imgproc-check-inline">
                  <input v-model="op.horizontal" type="checkbox" @change="markDirty" />
                  <span>{{ t("imageProcess.flipHorizontal") }}</span>
                </label>
                <label class="imgproc-check-inline">
                  <input v-model="op.vertical" type="checkbox" @change="markDirty" />
                  <span>{{ t("imageProcess.flipVertical") }}</span>
                </label>
              </div>
            </div>

            <!-- Rotate fields -->
            <div v-else-if="op.type === 'rotate'" class="imgproc-op-fields">
              <div class="imgproc-quick-row">
                <button class="imgproc-mini-btn" type="button" @click="op.angle = 90; markDirty();">90°</button>
                <button class="imgproc-mini-btn" type="button" @click="op.angle = 180; markDirty();">180°</button>
                <button class="imgproc-mini-btn" type="button" @click="op.angle = 270; markDirty();">270°</button>
                <input v-model.number="op.angle" type="number" step="1" class="imgproc-num" @input="markDirty" />
              </div>
            </div>

            <!-- Resize / Fit fields -->
            <div v-else-if="op.type === 'fit' || op.type === 'resize'" class="imgproc-op-fields">
              <div class="imgproc-grid-2">
                <label>W <input v-model.number="op.width" type="number" min="1" class="imgproc-num" @input="markDirty" /></label>
                <label>H <input v-model.number="op.height" type="number" min="1" class="imgproc-num" @input="markDirty" /></label>
              </div>
              <div class="imgproc-quick-row">
                <select v-model="op.fit" class="imgproc-select" @change="markDirty">
                  <option value="ASPECT_FIT">{{ t("imageProcess.fitContain") }}</option>
                  <option value="COVER">{{ t("imageProcess.fitCover") }}</option>
                  <option value="STRETCH">{{ t("imageProcess.fitStretch") }}</option>
                </select>
                <button
                  v-if="targetOrigImg"
                  class="imgproc-mini-btn"
                  type="button"
                  @click="op.width = targetOrigImg.naturalWidth; op.height = targetOrigImg.naturalHeight; markDirty();"
                >
                  {{ t("imageProcess.useTargetSize") }}
                </button>
              </div>
            </div>

            <!-- Fill Color fields -->
            <div v-else-if="op.type === 'fill-color'" class="imgproc-op-fields">
              <div class="imgproc-quick-row">
                <select v-model="op.mode" class="imgproc-select" @change="markDirty">
                  <option value="background">{{ t("imageProcess.fillBackground") }}</option>
                  <option value="border">{{ t("imageProcess.fillBorder") }}</option>
                  <option value="tint">{{ t("imageProcess.fillTint") }}</option>
                </select>
                <input v-model="op.color" type="color" class="imgproc-color" @input="markDirty" />
              </div>
              <div class="imgproc-grid-2">
                <label v-if="op.mode === 'border'">
                  {{ t("imageProcess.borderWidth") }}
                  <input v-model.number="op.width" type="number" min="1" class="imgproc-num" @input="markDirty" />
                </label>
                <label>
                  {{ t("imageProcess.opacity") }} ({{ Math.round((op.opacity ?? 1) * 100) }}%)
                  <input v-model.number="op.opacity" type="range" min="0" max="1" step="0.05" @input="markDirty" />
                </label>
              </div>
            </div>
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
