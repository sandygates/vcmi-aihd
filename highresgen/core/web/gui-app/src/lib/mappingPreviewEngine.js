import { t } from "./i18n.js";
import { previewCssImageRendering } from "./previewRendering.js";

export function createMappingPreviewEngine(ctx) {
  const {
    state,
    persisted,
    elements,
    imageApiUrl,
    resourceRefImageApiUrl,
    defPairingApiUrl,
    selectedMappingPair,
    mappingItem,
    isMappingPairUnmapped,
    externalMappingForFrame,
    externalMappingNames,
    mappingFrameLabel,
    mappingModeLabel,
    mappingPairKey,
    scheduleLayoutSave,
    scheduleViewStateSave,
    onMetaUpdated,
    onControlsUpdated,
  } = ctx;

  function mappingPreviewUrl(variant, item, frameIndex) {
    return imageApiUrl(item, frameIndex, { variant });
  }

  async function fetchMappingHdInfo(item, frameIndex) {
    const url = imageApiUrl(item, frameIndex, { variant: "hd-info" });
    if (!url) {
      return { available: false, scale: 0, scales: [], updatedAt: 0 };
    }
    try {
      const response = await fetch(url);
      if (!response.ok) {
        return { available: false, scale: 0, scales: [], updatedAt: 0 };
      }
      const payload = await response.json().catch(() => null);
      if (!payload || payload.ok === false || !payload.available) {
        return { available: false, scale: 0, scales: [], updatedAt: 0 };
      }
      return {
        available: true,
        scale: Number(payload.scale || 0),
        scales: Array.isArray(payload.scales) ? payload.scales : [],
        updatedAt: Number(payload.updatedAt || 0),
      };
    } catch {
      return { available: false, scale: 0, scales: [], updatedAt: 0 };
    }
  }

  function openStandaloneImagePopup(src, title) {
    if (!src) {
      return;
    }
    const previewWindow = window.open("", "_blank");
    if (!previewWindow) {
      return;
    }
    previewWindow.document.title = title || t("preview.hdPopoutTitle");
    const style = previewWindow.document.createElement("style");
    style.textContent =
      `html,body{margin:0;height:100%;background:#20262d}body{display:flex;overflow:auto}img{display:block;flex:none;margin:auto;max-width:none;image-rendering:${previewCssImageRendering()};outline:1px solid rgba(255,255,255,0.35)}`;
    previewWindow.document.head.append(style);
    const popupImage = previewWindow.document.createElement("img");
    popupImage.src = src;
    popupImage.alt = title || t("preview.hdPopoutTitle");
    previewWindow.document.body.append(popupImage);
  }

  function attachMappingTargetHdOverlay({
    leftFigure,
    leftLabel,
    targetHdInfo,
    targetHdSource,
    hdMode,
  }) {
    if (
      !targetHdInfo.available
      || !targetHdSource
      || hdMode === "original"
      || hdMode === "side-by-side"
    ) {
      return;
    }
    const surface = leftFigure.querySelector(".mapping-preview-surface");
    const baseImage = surface?.querySelector("img");
    if (!surface || !baseImage) {
      return;
    }

    const hdImage = document.createElement("img");
    hdImage.className = "mapping-preview-hd-image";
    hdImage.src = targetHdSource;
    hdImage.alt = `${leftLabel} HD`;
    hdImage.draggable = false;
    surface.append(hdImage);

    const updateCaptionWithHd = () => {
      if (!hdImage.naturalWidth || !hdImage.naturalHeight) {
        return;
      }
      leftFigure.dataset.hdResolutionLabel =
        `HD ${hdImage.naturalWidth} × ${hdImage.naturalHeight}`;
      const resEl = leftFigure._resolutionElement;
      if (resEl) {
        const w = Number(leftFigure.dataset.resolutionWidth || 0);
        const h = Number(leftFigure.dataset.resolutionHeight || 0);
        if (w && h) {
          setMappingPreviewResolution(leftFigure, w, h);
        } else {
          resEl.textContent = leftFigure.dataset.hdResolutionLabel;
        }
      }
    };
    if (hdImage.complete) {
      updateCaptionWithHd();
    } else {
      hdImage.addEventListener("load", updateCaptionWithHd, { once: true });
    }

    const canvas = leftFigure.querySelector(".mapping-preview-canvas");
    if (canvas) {
      canvas.addEventListener("dblclick", (event) => {
        if (event.target.closest(".mapping-target-split-divider")) {
          return;
        }
        openStandaloneImagePopup(targetHdSource, `${leftLabel} HD`);
      });
    }

    if (hdMode === "hd") {
      baseImage.style.opacity = "0";
      hdImage.style.clipPath = "none";
      return;
    }

    const divider = document.createElement("div");
    divider.className = "mapping-target-split-divider";
    divider.setAttribute("role", "slider");
    divider.setAttribute("aria-label", t("mapping.splitDividerAria"));
    divider.setAttribute("aria-valuemin", "0");
    divider.setAttribute("aria-valuemax", "100");
    divider.tabIndex = 0;
    divider.title = t("mapping.splitDividerTitle");

    const applyPercent = (rawPercent) => {
      const percent = Math.min(100, Math.max(0, Number(rawPercent)));
      persisted.mappingPreviewSplitPercent = percent;
      baseImage.style.clipPath = `inset(0 ${100 - percent}% 0 0)`;
      for (const overlayEl of surface.querySelectorAll(
        ".mapping-flagport-composed-overlay, .mapping-h3shadow-composed-overlay, .mapping-h3shadow-diagnostic-overlay, .mapping-composite-preview-overlay"
      )) {
        overlayEl.style.clipPath = `inset(0 ${100 - percent}% 0 0)`;
      }
      hdImage.style.clipPath = `inset(0 0 0 ${percent}%)`;
      divider.style.left = `${percent}%`;
      divider.setAttribute("aria-valuenow", percent.toFixed(0));
    };

    applyPercent(persisted.mappingPreviewSplitPercent ?? 50);

    let dragPointerId = null;
    const updateFromClientX = (clientX) => {
      const rect = surface.getBoundingClientRect();
      if (rect.width <= 0) {
        return;
      }
      const nextPercent = ((clientX - rect.left) / rect.width) * 100;
      applyPercent(nextPercent);
    };
    divider.addEventListener("pointerdown", (event) => {
      if (event.button !== 0) {
        return;
      }
      event.preventDefault();
      event.stopPropagation();
      dragPointerId = event.pointerId;
      divider.classList.add("dragging");
      divider.setPointerCapture?.(event.pointerId);
      updateFromClientX(event.clientX);
    });
    divider.addEventListener("pointermove", (event) => {
      if (dragPointerId !== event.pointerId) {
        return;
      }
      event.preventDefault();
      event.stopPropagation();
      updateFromClientX(event.clientX);
    });
    const finishSplitDrag = (event) => {
      if (dragPointerId !== event.pointerId) {
        return;
      }
      event.stopPropagation();
      dragPointerId = null;
      divider.classList.remove("dragging");
      if (divider.hasPointerCapture?.(event.pointerId)) {
        divider.releasePointerCapture(event.pointerId);
      }
      scheduleLayoutSave();
    };
    divider.addEventListener("pointerup", finishSplitDrag);
    divider.addEventListener("pointercancel", finishSplitDrag);
    divider.addEventListener("dblclick", (event) => {
      event.preventDefault();
      event.stopPropagation();
      applyPercent(50);
      scheduleLayoutSave();
    });
    divider.addEventListener("keydown", (event) => {
      if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") {
        return;
      }
      event.preventDefault();
      const step = event.shiftKey ? 10 : 2;
      const current = Number(persisted.mappingPreviewSplitPercent ?? 50);
      applyPercent(current + (event.key === "ArrowRight" ? step : -step));
      scheduleLayoutSave();
    });

    surface.append(divider);
  }

  function syncMappingHdModeButtons(hasTargetHd, activeMode) {
    if (elements.mappingPreviewHdModes) {
      elements.mappingPreviewHdModes.hidden = !hasTargetHd;
    }
    for (const button of elements.mappingPreviewHdButtons || []) {
      const mode = button.dataset.mappingHdMode;
      button.disabled = !hasTargetHd;
      button.classList.toggle("active", hasTargetHd && mode === activeMode);
    }
  }

  function cachedMappingPreviewImage(source) {
    if (!source) {
      return Promise.resolve("");
    }
    let entry = state.mappingPreviewImageCache.get(source);
    if (entry) {
      return entry.promise;
    }
    entry = { url: "", promise: null };
    entry.promise = fetch(source)
      .then((response) => {
        if (!response.ok) {
          throw new Error(`HTTP ${response.status}`);
        }
        return response.blob();
      })
      .then((blob) => {
        if (!blob.size) {
          throw new Error("Empty image response.");
        }
        entry.url = URL.createObjectURL(blob);
        return entry.url;
      })
      .catch(() => source);
    state.mappingPreviewImageCache.set(source, entry);
    return entry.promise;
  }

  function resolveEffectiveBackground(pair) {
    const proc = pair?.process || {};
    if (Object.prototype.hasOwnProperty.call(proc, "background")) {
      return String(proc.background || "").trim();
    }
    return String(state.mappingData?.documentProcess?.background || "").trim();
  }

  function isCleanTargetBackground(rawBg) {
    const lower = String(rawBg || "").trim().toLowerCase();
    return lower === "clean-target" || lower === "target";
  }

  function resolveMappingResourceBackground(pair) {
    const raw = resolveEffectiveBackground(pair);
    if (!raw || isCleanTargetBackground(raw)) {
      return "";
    }
    return raw;
  }

  function resolveEffectiveShadowMode(pair) {
    const proc = pair?.process || {};
    const hasPair = Object.prototype.hasOwnProperty.call(proc, "shadowMode");
    const raw = hasPair
      ? String(proc.shadowMode || "").trim().toLowerCase()
      : String(state.mappingData?.documentProcess?.shadowMode || "").trim().toLowerCase();
    return ["auto", "guide", "source", "none"].includes(raw) ? raw : "off";
  }

  function resolveEffectivePlacements(pair) {
    if (Array.isArray(pair?.process?.placements) && pair.process.placements.length) {
      return pair.process.placements;
    }
    if (
      Array.isArray(state.mappingData?.documentProcess?.placements)
      && state.mappingData.documentProcess.placements.length
    ) {
      return state.mappingData.documentProcess.placements;
    }
    return [];
  }

  function resolveEffectiveTrimThreshold(pair) {
    const parseTrim = (val) => {
      if (val === false || val === null || val === undefined) return null;
      const n = Number(val);
      if (Number.isInteger(n) && n >= 0 && n <= 255) return n;
      return null;
    };
    const proc = pair?.process || {};
    if (Object.prototype.hasOwnProperty.call(proc, "trim")) {
      return parseTrim(proc.trim);
    }
    return parseTrim(state.mappingData?.documentProcess?.trim);
  }

  function drawImageCoverCanvas(ctx, image, dx, dy, dw, dh) {
    const iw = image?.naturalWidth || image?.width || 0;
    const ih = image?.naturalHeight || image?.height || 0;
    if (!iw || !ih || dw <= 0 || dh <= 0) return;
    const srcAspect = iw / ih;
    const dstAspect = dw / dh;
    let sx = 0;
    let sy = 0;
    let sw = iw;
    let sh = ih;
    if (srcAspect > dstAspect) {
      sw = ih * dstAspect;
      sx = (iw - sw) / 2;
    } else if (srcAspect < dstAspect) {
      sh = iw / dstAspect;
      sy = (ih - sh) / 2;
    }
    ctx.drawImage(image, sx, sy, sw, sh, dx, dy, dw, dh);
  }

  function buildCompositePreviewCanvas({
    targetWidth,
    targetHeight,
    sourceImg,
    bgImg,
    bgIsCleanTarget,
    pair,
    placements,
    smooth,
  }) {
    if (!targetWidth || !targetHeight || !sourceImg?.naturalWidth || !sourceImg?.naturalHeight) {
      return null;
    }
    const srcW = sourceImg.naturalWidth;
    const srcH = sourceImg.naturalHeight;
    let effectiveSrc = sourceImg;
    let sx = 0;
    let sy = 0;
    let sw = srcW;
    let sh = srcH;

    const explicitCrop = mappingExplicitCrop(pair?.process, true);
    if (explicitCrop) {
      const cropped = document.createElement("canvas");
      cropped.width = explicitCrop.width;
      cropped.height = explicitCrop.height;
      const cCtx = cropped.getContext("2d");
      if (cCtx) {
        cCtx.clearRect(0, 0, explicitCrop.width, explicitCrop.height);
        cCtx.drawImage(sourceImg, -explicitCrop.x, -explicitCrop.y, srcW, srcH);
        effectiveSrc = cropped;
        sx = 0;
        sy = 0;
        sw = explicitCrop.width;
        sh = explicitCrop.height;
      }
    } else {
      const trimThr = resolveEffectiveTrimThreshold(pair);
      if (trimThr !== null) {
        const probe = extractPreviewPixels(sourceImg, false);
        const bounds = probe
          ? alphaBoundsFromPixels(probe.data, probe.width, probe.height, trimThr)
          : null;
        if (bounds && bounds.width > 0 && bounds.height > 0) {
          sx = bounds.x;
          sy = bounds.y;
          sw = bounds.width;
          sh = bounds.height;
        }
      }
    }

    const activePlacements = placements.length
      ? placements
      : [
        {
          x: 0,
          y: 0,
          width: targetWidth,
          height: targetHeight,
          flipX: pair?.process?.flipX === true,
        },
      ];

    let neededScale = Math.max(2, srcW / targetWidth, srcH / targetHeight);
    for (const item of activePlacements) {
      const bw = Math.max(0.25, Number(item.width) || 1);
      const bh = Math.max(0.25, Number(item.height) || 1);
      neededScale = Math.max(neededScale, sw / bw, sh / bh);
    }
    const maxScale = Math.max(
      1,
      Math.min(1024 / targetWidth, 1024 / targetHeight)
    );
    const renderScale = Math.min(maxScale, neededScale);
    const cw = Math.max(1, Math.round(targetWidth * renderScale));
    const ch = Math.max(1, Math.round(targetHeight * renderScale));

    const canvas = document.createElement("canvas");
    canvas.width = cw;
    canvas.height = ch;
    const ctx = canvas.getContext("2d");
    if (!ctx) return null;
    ctx.clearRect(0, 0, cw, ch);
    ctx.imageSmoothingEnabled = smooth;
    if (smooth) {
      ctx.imageSmoothingQuality = "high";
    }

    if (bgImg?.complete && bgImg.naturalWidth) {
      if (bgIsCleanTarget) {
        ctx.drawImage(bgImg, 0, 0, cw, ch);
      } else {
        drawImageCoverCanvas(ctx, bgImg, 0, 0, cw, ch);
      }
    }

    const defaultFit = String(
      pair?.process?.fit || state.mappingData?.documentProcess?.fit || "ASPECT_FIT"
    ).trim().toUpperCase();

    for (let index = 0; index < activePlacements.length; ++index) {
      const item = activePlacements[index];
      const bx = (Number(item.x) || 0) * renderScale;
      const by = (Number(item.y) || 0) * renderScale;
      const bw = Math.max(1, (Number(item.width) || targetWidth) * renderScale);
      const bh = Math.max(1, (Number(item.height) || targetHeight) * renderScale);
      const fitMode = String(item.fit || defaultFit).trim().toUpperCase();

      let drawSx = sx;
      let drawSy = sy;
      let drawSw = sw;
      let drawSh = sh;
      let drawW = bw;
      let drawH = bh;

      if (fitMode === "STRETCH" || fitMode === "FILL") {
        drawW = bw;
        drawH = bh;
      } else if (fitMode === "COVER" || fitMode === "CROP" || fitMode === "CROP_FIT") {
        const boxAspect = bw / bh;
        const srcAspect = sw / Math.max(1, sh);
        if (srcAspect > boxAspect) {
          const croppedW = sh * boxAspect;
          drawSx = sx + (sw - croppedW) / 2;
          drawSw = croppedW;
        } else {
          const croppedH = sw / boxAspect;
          drawSy = sy + (sh - croppedH) / 2;
          drawSh = croppedH;
        }
      } else {
        const scale = Math.min(bw / Math.max(1, sw), bh / Math.max(1, sh));
        drawW = sw * scale;
        drawH = sh * scale;
      }

      const opacity = Number.isFinite(Number(item.opacity))
        ? Math.max(0, Math.min(1, Number(item.opacity)))
        : 1;
      const rotateDeg = Number(item.rotate) || 0;
      const flipX = Object.prototype.hasOwnProperty.call(item, "flipX")
        ? Boolean(item.flipX)
        : (index === 0 && pair?.process?.flipX === true);
      const flipY = Boolean(item.flipY);

      ctx.save();
      ctx.globalAlpha = opacity;
      ctx.translate(bx + bw / 2, by + bh / 2);
      if (Math.abs(rotateDeg) > 1e-4) {
        ctx.rotate((rotateDeg * Math.PI) / 180);
      }
      ctx.scale(flipX ? -1 : 1, flipY ? -1 : 1);
      ctx.drawImage(
        effectiveSrc,
        drawSx,
        drawSy,
        drawSw,
        drawSh,
        -drawW / 2,
        -drawH / 2,
        drawW,
        drawH
      );
      ctx.restore();
    }
    return canvas;
  }

  function mappingPreviewFit(pair) {
    const process = pair?.process;
    const algorithm = String(process?.algorithm || "").trim();
    const cutout = String(process?.cutout || "").trim().toUpperCase();
    const explicitFit = String(process?.fit || "").trim();
    if (!explicitFit && algorithm === "special.upscale-crop-fit") {
      return { mode: "cover", label: "CROP FIT" };
    }
    if (
      !explicitFit
      && process?.crop
      && typeof process.crop === "object"
    ) {
      if (resolveMappingResourceBackground(pair)) {
        return { mode: "contain", label: "ASPECT FIT" };
      }
      return { mode: "fill", label: "CROP" };
    }
    if (!explicitFit && algorithm === "special.foreground" && cutout !== "MANUAL") {
      const rule = String(process?.metadata?.rule || "").trim().toLowerCase();
      if (rule === "imrl" || rule === "ilck") {
        if (process?.metadata?.preserveAspectRatio === true) {
          return { mode: "contain", label: "ASPECT FIT" };
        }
        return { mode: "width-fit", label: "WIDTH FIT" };
      }
    }
    const configured = explicitFit || "ASPECT_FIT";
    const normalized = configured
      .toUpperCase()
      .replaceAll("-", "_")
      .replaceAll(" ", "_");
    if (normalized === "STRETCH" || normalized === "FILL") {
      return { mode: "fill", label: "STRETCH" };
    }
    if (normalized === "WIDTH_FIT" || normalized === "FIT_WIDTH") {
      return { mode: "width-fit", label: "WIDTH FIT" };
    }
    if (
      normalized === "COVER"
      || normalized === "CROP"
      || normalized === "CROP_FIT"
    ) {
      return { mode: "cover", label: "COVER" };
    }
    if (
      typeof process?.trim === "number"
      && Number.isInteger(process.trim)
      && process.trim >= 0
      && process.trim <= 255
    ) {
      return { mode: "contain", label: "TRIM FIT" };
    }
    return { mode: "contain", label: "ASPECT FIT" };
  }

  function mappingProcessHasGeometry(process) {
    return Boolean(
      process
      && (
        process.flipX === true
        || (
          process.trim !== undefined
          && process.trim !== null
          && process.trim !== false
        )
        || (process.crop && typeof process.crop === "object")
      )
    );
  }

  function mappingProcessCropRect(image, process) {
    const width = image.naturalWidth;
    const height = image.naturalHeight;
    const crop = process?.crop;
    if (crop && typeof crop === "object") {
      const x = Math.max(0, Math.trunc(Number(crop.x)));
      const y = Math.max(0, Math.trunc(Number(crop.y)));
      const cropWidth = Math.trunc(Number(crop.width));
      const cropHeight = Math.trunc(Number(crop.height));
      if (
        Number.isFinite(x)
        && Number.isFinite(y)
        && Number.isFinite(cropWidth)
        && Number.isFinite(cropHeight)
        && cropWidth > 0
        && cropHeight > 0
        && x < width
        && y < height
      ) {
        return {
          x,
          y,
          width: Math.min(cropWidth, width - x),
          height: Math.min(cropHeight, height - y),
        };
      }
    }
    if (
      process?.trim !== undefined
      && process.trim !== null
      && process.trim !== false
    ) {
      const threshold = Math.max(
        0,
        Math.min(255, Math.trunc(Number(process.trim)))
      );
      if (Number.isFinite(threshold)) {
        const probe = document.createElement("canvas");
        probe.width = width;
        probe.height = height;
        const context = probe.getContext("2d", {
          willReadFrequently: true,
        });
        context.drawImage(image, 0, 0);
        const pixels = context.getImageData(0, 0, width, height).data;
        let left = width;
        let top = height;
        let right = -1;
        let bottom = -1;
        for (let y = 0; y < height; ++y) {
          for (let x = 0; x < width; ++x) {
            if (pixels[(y * width + x) * 4 + 3] <= threshold) {
              continue;
            }
            left = Math.min(left, x);
            top = Math.min(top, y);
            right = Math.max(right, x);
            bottom = Math.max(bottom, y);
          }
        }
        if (right >= left && bottom >= top) {
          return {
            x: left,
            y: top,
            width: right - left + 1,
            height: bottom - top + 1,
          };
        }
      }
    }
    return { x: 0, y: 0, width, height };
  }

  function loadPreviewImageElement(source) {
    return new Promise((resolve) => {
      if (!source) {
        resolve(null);
        return;
      }
      const img = new Image();
      const finish = () => {
        resolve(img.naturalWidth && img.naturalHeight ? img : null);
      };
      img.addEventListener("load", finish, { once: true });
      img.addEventListener("error", () => resolve(null), { once: true });
      img.src = source;
    });
  }

  function extractPreviewPixels(image, flipX = false) {
    const width = image.naturalWidth;
    const height = image.naturalHeight;
    if (!width || !height) {
      return null;
    }
    const probe = document.createElement("canvas");
    probe.width = width;
    probe.height = height;
    const context = probe.getContext("2d", { willReadFrequently: true });
    if (flipX) {
      context.translate(width, 0);
      context.scale(-1, 1);
    }
    context.drawImage(image, 0, 0);
    return {
      width,
      height,
      data: context.getImageData(0, 0, width, height).data,
    };
  }

  function detectStraightBlackBorderFromImage(image) {
    const probe = extractPreviewPixels(image, false);
    if (!probe) {
      return null;
    }
    const { width, height, data } = probe;
    const alphaThreshold = 128;
    const colorThreshold = 24;
    let bx0 = width;
    let by0 = height;
    let bx1 = 0;
    let by1 = 0;
    for (let y = 0; y < height; ++y) {
      for (let x = 0; x < width; ++x) {
        if (data[(y * width + x) * 4 + 3] < alphaThreshold) {
          continue;
        }
        if (x < bx0) bx0 = x;
        if (y < by0) by0 = y;
        if (x + 1 > bx1) bx1 = x + 1;
        if (y + 1 > by1) by1 = y + 1;
      }
    }
    if (bx1 <= bx0 || by1 <= by0) {
      return null;
    }
    const boxWidth = bx1 - bx0;
    const boxHeight = by1 - by0;
    if (boxWidth < 3 || boxHeight < 3) {
      return null;
    }
    const isBlackPixel = (x, y) => {
      const offset = (y * width + x) * 4;
      return data[offset + 3] >= alphaThreshold
        && data[offset] <= colorThreshold
        && data[offset + 1] <= colorThreshold
        && data[offset + 2] <= colorThreshold;
    };
    const isBlackRow = (y) => {
      for (let x = bx0; x < bx1; ++x) {
        if (!isBlackPixel(x, y)) return false;
      }
      return true;
    };
    const isBlackColumn = (x) => {
      for (let y = by0; y < by1; ++y) {
        if (!isBlackPixel(x, y)) return false;
      }
      return true;
    };
    const maxHorizontal = Math.floor(boxWidth / 3);
    const maxVertical = Math.floor(boxHeight / 3);
    let top = 0;
    while (top < maxVertical && isBlackRow(by0 + top)) top += 1;
    let bottom = 0;
    while (bottom < maxVertical && top + bottom < boxHeight && isBlackRow(by1 - 1 - bottom)) bottom += 1;
    let left = 0;
    while (left < maxHorizontal && isBlackColumn(bx0 + left)) left += 1;
    let right = 0;
    while (right < maxHorizontal && left + right < boxWidth && isBlackColumn(bx1 - 1 - right)) right += 1;
    if (left + right >= boxWidth || top + bottom >= boxHeight) {
      return null;
    }
    const hasBorder = left > 0 || right > 0 || top > 0 || bottom > 0;
    return hasBorder
      ? {
        width,
        height,
        boundsLeft: bx0,
        boundsTop: by0,
        boundsRight: bx1,
        boundsBottom: by1,
        left,
        right,
        top,
        bottom,
      }
      : null;
  }

  function updateMappingBlackBorderOverlay(
    rightSurface,
    cropOverlay,
    showCropWindow,
    leftImage
  ) {
    if (!rightSurface) {
      return;
    }
    const existing = rightSurface.querySelectorAll(".mapping-black-border-overlay");
    for (const node of existing) {
      node.remove();
    }
    if (!cropOverlay?.pair?.process?.keepBlackBorder || !leftImage?.complete) {
      return;
    }
    if (cropOverlay.cachedBlackBorder === undefined) {
      cropOverlay.cachedBlackBorder = detectStraightBlackBorderFromImage(leftImage);
    }
    const border = cropOverlay.cachedBlackBorder;
    if (!border) {
      return;
    }
    const host = showCropWindow && cropOverlay.window
      ? cropOverlay.window
      : rightSurface;
    const overlay = document.createElement("div");
    overlay.className = "mapping-black-border-overlay";
    overlay.setAttribute("aria-hidden", "true");
    const bx0 = (border.boundsLeft / border.width) * 100;
    const by0 = (border.boundsTop / border.height) * 100;
    const bw = ((border.boundsRight - border.boundsLeft) / border.width) * 100;
    const bh = ((border.boundsBottom - border.boundsTop) / border.height) * 100;
    const borderMode = String(cropOverlay?.pair?.process?.blackBorderMode || "color")
      .trim()
      .toLowerCase();
    const rawColor = String(cropOverlay?.pair?.process?.blackBorderColor || "#000000")
      .trim()
      .toLowerCase();
    const borderColor = /^#[0-9a-f]{6}$/.test(rawColor) ? rawColor : "#000000";
    const useOriginal = borderMode === "original";
    const addStrip = (left, top, width, height, sx, sy, sw, sh) => {
      const strip = document.createElement("span");
      strip.className = "mapping-black-border-strip";
      strip.style.left = `${left}%`;
      strip.style.top = `${top}%`;
      strip.style.width = `${width}%`;
      strip.style.height = `${height}%`;
      if (useOriginal && sw > 0 && sh > 0) {
        try {
          const canvas = document.createElement("canvas");
          canvas.width = Math.max(1, Math.round(sw));
          canvas.height = Math.max(1, Math.round(sh));
          const ctx = canvas.getContext("2d");
          if (ctx) {
            ctx.imageSmoothingEnabled = false;
            ctx.drawImage(leftImage, sx, sy, sw, sh, 0, 0, canvas.width, canvas.height);
            strip.style.background = "transparent";
            strip.style.backgroundImage = `url("${canvas.toDataURL("image/png")}")`;
            strip.style.backgroundSize = "100% 100%";
            strip.style.backgroundRepeat = "no-repeat";
            strip.style.imageRendering = "pixelated";
          }
        } catch {
          strip.style.background = "#000000";
        }
      } else {
        strip.style.background = borderColor;
      }
      overlay.append(strip);
    };
    if (border.top > 0) {
      addStrip(
        bx0,
        by0,
        bw,
        (border.top / border.height) * 100,
        border.boundsLeft,
        border.boundsTop,
        border.boundsRight - border.boundsLeft,
        border.top
      );
    }
    if (border.bottom > 0) {
      addStrip(
        bx0,
        ((border.boundsBottom - border.bottom) / border.height) * 100,
        bw,
        (border.bottom / border.height) * 100,
        border.boundsLeft,
        border.boundsBottom - border.bottom,
        border.boundsRight - border.boundsLeft,
        border.bottom
      );
    }
    if (border.left > 0) {
      addStrip(
        bx0,
        by0,
        (border.left / border.width) * 100,
        bh,
        border.boundsLeft,
        border.boundsTop,
        border.left,
        border.boundsBottom - border.boundsTop
      );
    }
    if (border.right > 0) {
      addStrip(
        ((border.boundsRight - border.right) / border.width) * 100,
        by0,
        (border.right / border.width) * 100,
        bh,
        border.boundsRight - border.right,
        border.boundsTop,
        border.right,
        border.boundsBottom - border.boundsTop
      );
    }
    host.append(overlay);
  }

  function alphaBoundsFromPixels(data, width, height, threshold) {
    let left = width;
    let top = height;
    let right = -1;
    let bottom = -1;
    for (let y = 0; y < height; ++y) {
      for (let x = 0; x < width; ++x) {
        if (data[(y * width + x) * 4 + 3] <= threshold) {
          continue;
        }
        if (x < left) left = x;
        if (y < top) top = y;
        if (x > right) right = x;
        if (y > bottom) bottom = y;
      }
    }
    if (right < left || bottom < top) {
      return null;
    }
    return {
      x: left,
      y: top,
      width: right - left + 1,
      height: bottom - top + 1,
    };
  }

  function mappingExplicitCrop(process, allowOutOfBounds = false) {
    const crop = process?.crop;
    if (!crop || typeof crop !== "object") {
      return null;
    }
    const x = Math.trunc(Number(crop.x));
    const y = Math.trunc(Number(crop.y));
    const width = Math.trunc(Number(crop.width));
    const height = Math.trunc(Number(crop.height));
    if (
      !Number.isFinite(x)
      || !Number.isFinite(y)
      || !Number.isFinite(width)
      || !Number.isFinite(height)
      || width <= 0
      || height <= 0
    ) {
      return null;
    }
    if (!allowOutOfBounds && (x < 0 || y < 0)) {
      return null;
    }
    return { x, y, width, height };
  }

  function resolveMappingSourceOverlay(
    pair,
    leftImage,
    rightImage,
    flagPortTargetFrameRect = null
  ) {
    const targetWidth = leftImage?.naturalWidth || 0;
    const targetHeight = leftImage?.naturalHeight || 0;
    const sourceWidth = rightImage?.naturalWidth || 0;
    const sourceHeight = rightImage?.naturalHeight || 0;
    if (!targetWidth || !targetHeight || !sourceWidth || !sourceHeight) {
      return null;
    }
    const process = pair?.process;
    const flipX = process?.flipX === true;
    const sourceFit = mappingPreviewFit(pair);

    if (
      process?.algorithm === "special.flagport"
      && state.mappingPreviewFlagPortGuide
      && flagPortTargetFrameRect
      && Number(flagPortTargetFrameRect.width) > 0
      && Number(flagPortTargetFrameRect.height) > 0
    ) {
      const rx = Number(flagPortTargetFrameRect.x);
      const ry = Number(flagPortTargetFrameRect.y);
      const rw = Number(flagPortTargetFrameRect.width);
      const rh = Number(flagPortTargetFrameRect.height);
      const orientedX = flipX ? sourceWidth - (rx + rw) : rx;
      return {
        showCropWindow: true,
        flipX,
        sourceScaleX: targetWidth / rw,
        sourceScaleY: targetHeight / rh,
        crop: {
          x: orientedX,
          y: ry,
          width: rw,
          height: rh,
        },
        cropResolution: {
          width: Math.max(1, Math.round(rw)),
          height: Math.max(1, Math.round(rh)),
        },
      };
    }

    const allowOutOfBounds = process?.algorithm !== "special.crop-upscaled";
    const explicitCrop = mappingExplicitCrop(process, allowOutOfBounds);
    const hasExplicitCrop = Boolean(explicitCrop);
    const hasTrim =
      process?.trim !== undefined
      && process.trim !== null
      && process.trim !== false;
    if (hasExplicitCrop || hasTrim) {
      let rect = null;
      if (hasExplicitCrop) {
        const raw = allowOutOfBounds
          ? explicitCrop
          : mappingProcessCropRect(rightImage, process);
        rect = {
          x: flipX ? sourceWidth - (raw.x + raw.width) : raw.x,
          y: raw.y,
          width: raw.width,
          height: raw.height,
        };
      } else {
        const threshold = Math.max(
          0,
          Math.min(255, Math.trunc(Number(process.trim)))
        );
        const pixels = Number.isFinite(threshold)
          ? extractPreviewPixels(rightImage, flipX)
          : null;
        rect = pixels
          ? alphaBoundsFromPixels(
            pixels.data,
            pixels.width,
            pixels.height,
            threshold
          )
          : null;
      }
      if (rect && rect.width > 0 && rect.height > 0) {
        let scaleX;
        let scaleY;
        if (sourceFit.mode === "fill") {
          scaleX = targetWidth / rect.width;
          scaleY = targetHeight / rect.height;
        } else if (sourceFit.mode === "cover") {
          const uniform = Math.max(
            targetWidth / rect.width,
            targetHeight / rect.height
          );
          scaleX = uniform;
          scaleY = uniform;
        } else if (sourceFit.mode === "width-fit") {
          scaleX = targetWidth / rect.width;
          scaleY = Math.min(targetHeight / rect.height, scaleX);
        } else {
          const uniform = Math.min(
            targetWidth / rect.width,
            targetHeight / rect.height
          );
          scaleX = uniform;
          scaleY = uniform;
        }
        const isFullSource =
          rect.x === 0
          && rect.y === 0
          && rect.width === sourceWidth
          && rect.height === sourceHeight;
        if (!isFullSource) {
          const useTargetAspectFrame =
            !hasExplicitCrop || sourceFit.mode === "cover";
          const frameWidth = useTargetAspectFrame
            ? targetWidth / scaleX
            : rect.width;
          const frameHeight = useTargetAspectFrame
            ? targetHeight / scaleY
            : rect.height;
          return {
            showCropWindow: true,
            flipX,
            sourceScaleX: scaleX,
            sourceScaleY: scaleY,
            crop: {
              x: rect.x + (rect.width - frameWidth) / 2,
              y: rect.y + (rect.height - frameHeight) / 2,
              width: frameWidth,
              height: frameHeight,
            },
            cropResolution: {
              width: rect.width,
              height: rect.height,
            },
          };
        }
      }
    }

    if (sourceFit.mode === "cover") {
      const targetAspect = targetWidth / targetHeight;
      const sourceAspect = sourceWidth / sourceHeight;
      if (Math.abs(sourceAspect / targetAspect - 1) >= 0.002) {
        const uniform = Math.max(
          targetWidth / sourceWidth,
          targetHeight / sourceHeight
        );
        const cropW = targetWidth / uniform;
        const cropH = targetHeight / uniform;
        return {
          showCropWindow: true,
          flipX,
          sourceScaleX: uniform,
          sourceScaleY: uniform,
          crop: {
            x: (sourceWidth - cropW) / 2,
            y: (sourceHeight - cropH) / 2,
            width: cropW,
            height: cropH,
          },
          cropResolution: null,
        };
      }
    }

    return flipX ? { showCropWindow: false, flipX: true } : null;
  }

  const MAPPING_PREVIEW_ZOOM_MIN = 25;
  const MAPPING_PREVIEW_ZOOM_MAX = 1000;
  const MAPPING_PREVIEW_ZOOM_AUTO_MIN = 5;
  const MAPPING_PREVIEW_ZOOM_WHEEL_LEVELS = [
    25, 50, 75, 100, 125, 150, 200, 250, 300, 400, 500, 600, 700, 800, 900, 1000,
  ];

  function normalizeMappingPreviewZoom(zoom, { allowBelowMin = false } = {}) {
    const numeric = Number(zoom);
    if (!Number.isFinite(numeric)) {
      return 100;
    }
    const minZoom = allowBelowMin
      ? MAPPING_PREVIEW_ZOOM_AUTO_MIN
      : MAPPING_PREVIEW_ZOOM_MIN;
    return Math.min(MAPPING_PREVIEW_ZOOM_MAX, Math.max(minZoom, Math.round(numeric)));
  }

  function setMappingPreviewZoom(zoom, options = undefined) {
    const normalized = normalizeMappingPreviewZoom(zoom, options);
    state.mappingPreviewZoom = normalized;
    const sliderVal = Math.min(
      MAPPING_PREVIEW_ZOOM_MAX,
      Math.max(MAPPING_PREVIEW_ZOOM_MIN, normalized)
    );
    if (elements.mappingPreviewZoom) {
      elements.mappingPreviewZoom.value = String(sliderVal);
    }
    if (elements.mappingPreviewZoomValue) {
      elements.mappingPreviewZoomValue.value = `${normalized}%`;
      elements.mappingPreviewZoomValue.textContent = `${normalized}%`;
    }
    return normalized;
  }

  function autoMappingPreviewZoom(
    totalWidth,
    imageHeight,
    availableWidth,
    availableHeight,
    dividerWidth = 2
  ) {
    if (
      !(totalWidth > 0)
      || !(imageHeight > 0)
      || !(availableWidth > 0)
      || !(availableHeight > 0)
    ) {
      return 100;
    }
    const usableW = Math.max(1, availableWidth - dividerWidth);
    const usableH = Math.max(1, availableHeight);
    const fitScale = Math.min(usableW / totalWidth, usableH / imageHeight);
    const fitPercent = Math.floor(fitScale * 100);
    return normalizeMappingPreviewZoom(fitPercent, { allowBelowMin: true });
  }

  let cachedScrollbarSize = 0;

  function nativeScrollbarSize() {
    if (cachedScrollbarSize > 0) {
      return cachedScrollbarSize;
    }
    const probe = document.createElement("div");
    probe.style.cssText =
      "position:fixed;top:-9999px;left:-9999px;width:100px;height:100px;overflow:scroll;visibility:hidden";
    document.body.append(probe);
    const measured = probe.offsetWidth - probe.clientWidth;
    probe.remove();
    cachedScrollbarSize = measured > 0 ? measured : 14;
    return cachedScrollbarSize;
  }

  function clamp01(value) {
    const numeric = Number(value);
    if (!Number.isFinite(numeric)) {
      return 0.5;
    }
    return Math.min(1, Math.max(0, numeric));
  }

  function computeDualPaneLayout(
    availW,
    availH,
    leftPanelW,
    leftPanelH,
    dividerW = 2,
    rightPanelW = leftPanelW,
    rightPanelH = leftPanelH,
    hasExtraLeft = false,
    rightPreferredW = rightPanelW,
    rightScrollThresholdW = rightPanelW,
    rightScrollThresholdH = rightPanelH
  ) {
    const sb = nativeScrollbarSize();
    const slot = sb + 2;
    const safeAvailW = Math.max(40, Math.floor(availW));
    const safeAvailH = Math.max(40, Math.floor(availH));
    const rightCapW = rightPreferredW > 0
      ? Math.min(rightPanelW, rightPreferredW)
      : rightPanelW;
    const rightMinNeedW = Math.min(rightCapW, Math.max(1, rightScrollThresholdW));
    const rightMinNeedH = Math.min(rightPanelH, Math.max(1, rightScrollThresholdH));
    const maxNeedH = Math.max(leftPanelH, rightMinNeedH);
    const totalDividerW = hasExtraLeft ? dividerW * 2 : dividerW;
    const totalNeedW = (hasExtraLeft ? leftPanelW * 2 : leftPanelW) + rightMinNeedW;
    let needX = totalNeedW + totalDividerW > safeAvailW;
    let needY = maxNeedH > safeAvailH;
    const computePanes = (contentW, contentH) => {
      const usableW = Math.max(hasExtraLeft ? 3 : 2, contentW - totalDividerW);
      let extraLeftPaneW = 0;
      let leftPaneW;
      let rightPaneW;
      if (hasExtraLeft) {
        const thirdW = Math.max(1, Math.floor(usableW / 3));
        if (leftPanelW * 2 + rightCapW <= usableW) {
          extraLeftPaneW = leftPanelW;
          leftPaneW = leftPanelW;
          rightPaneW = rightCapW;
        } else if (leftPanelW <= thirdW) {
          extraLeftPaneW = leftPanelW;
          leftPaneW = leftPanelW;
          rightPaneW = Math.min(
            rightCapW,
            Math.max(1, usableW - extraLeftPaneW - leftPaneW)
          );
        } else if (rightCapW <= thirdW) {
          rightPaneW = rightCapW;
          const remain = Math.max(2, usableW - rightPaneW);
          extraLeftPaneW = Math.min(
            leftPanelW,
            Math.max(1, Math.floor(remain / 2))
          );
          leftPaneW = Math.min(
            leftPanelW,
            Math.max(1, remain - extraLeftPaneW)
          );
        } else {
          extraLeftPaneW = thirdW;
          leftPaneW = thirdW;
          rightPaneW = Math.min(
            rightCapW,
            Math.max(1, usableW - extraLeftPaneW - leftPaneW)
          );
        }
      } else {
        const halfW = Math.max(1, Math.floor(usableW / 2));
        if (leftPanelW + rightCapW <= usableW) {
          leftPaneW = leftPanelW;
          rightPaneW = rightCapW;
        } else if (leftPanelW <= halfW) {
          leftPaneW = leftPanelW;
          rightPaneW = Math.min(rightCapW, Math.max(1, usableW - leftPaneW));
        } else if (rightCapW <= halfW) {
          rightPaneW = rightCapW;
          leftPaneW = Math.min(leftPanelW, Math.max(1, usableW - rightPaneW));
        } else {
          leftPaneW = halfW;
          rightPaneW = Math.min(rightCapW, Math.max(1, usableW - halfW));
        }
      }
      const leftPaneH = Math.min(leftPanelH, Math.max(1, contentH));
      const rightPaneH = Math.min(rightPanelH, Math.max(1, contentH));
      return { extraLeftPaneW, leftPaneW, leftPaneH, rightPaneW, rightPaneH };
    };
    let panes;
    for (let pass = 0; pass < 3; pass += 1) {
      const contentW = Math.max(20, safeAvailW - (needY ? slot : 0));
      const contentH = Math.max(20, safeAvailH - (needX ? slot : 0));
      panes = computePanes(contentW, contentH);
      needX = (hasExtraLeft && leftPanelW > panes.extraLeftPaneW)
        || leftPanelW > panes.leftPaneW
        || rightMinNeedW > panes.rightPaneW;
      needY = leftPanelH > panes.leftPaneH || rightMinNeedH > panes.rightPaneH;
    }
    const extraLeftMaxOffsetX = hasExtraLeft
      ? Math.max(0, leftPanelW - panes.extraLeftPaneW)
      : 0;
    const leftMaxOffsetX = Math.max(0, leftPanelW - panes.leftPaneW);
    const rightMaxOffsetX = Math.max(0, rightPanelW - panes.rightPaneW);
    const leftMaxOffsetY = Math.max(0, leftPanelH - panes.leftPaneH);
    const rightMaxOffsetY = Math.max(0, rightPanelH - panes.rightPaneH);
    return {
      paneW: Math.max(panes.extraLeftPaneW, panes.leftPaneW, panes.rightPaneW),
      paneH: Math.max(panes.leftPaneH, panes.rightPaneH),
      extraLeftPaneW: panes.extraLeftPaneW,
      leftPaneW: panes.leftPaneW,
      leftPaneH: panes.leftPaneH,
      rightPaneW: panes.rightPaneW,
      rightPaneH: panes.rightPaneH,
      extraLeftMaxOffsetX,
      leftMaxOffsetX,
      rightMaxOffsetX,
      leftMaxOffsetY,
      rightMaxOffsetY,
      maxOffsetX: Math.max(extraLeftMaxOffsetX, leftMaxOffsetX, rightMaxOffsetX),
      maxOffsetY: Math.max(leftMaxOffsetY, rightMaxOffsetY),
      totalDividerW,
      needX,
      needY,
      scrollbarSize: sb,
    };
  }

  function createDualPaneScrollbars() {
    const scrollY = document.createElement("div");
    scrollY.className = "side-by-side-scrollbar-y";
    scrollY.hidden = true;
    const spacerY = document.createElement("div");
    spacerY.className = "side-by-side-scrollbar-y-spacer";
    scrollY.append(spacerY);

    const scrollX = document.createElement("div");
    scrollX.className = "side-by-side-scrollbar-x";
    scrollX.hidden = true;
    const spacerX = document.createElement("div");
    spacerX.className = "side-by-side-scrollbar-x-spacer";
    scrollX.append(spacerX);

    return { scrollX, spacerX, scrollY, spacerY };
  }

  function offsetFromFocusedPan(pan, maxOffset, focusOffset) {
    if (maxOffset <= 0) {
      return 0;
    }
    const p = clamp01(pan);
    const f = Math.min(maxOffset, Math.max(0, focusOffset));
    if (p <= 0.5) {
      return Math.round(f * (p * 2));
    }
    return Math.round(f + (maxOffset - f) * ((p - 0.5) * 2));
  }

  function focusedPanFromOffset(offset, maxOffset, focusOffset) {
    if (maxOffset <= 0) {
      return 0.5;
    }
    const clamped = Math.min(maxOffset, Math.max(0, offset));
    const f = Math.min(maxOffset, Math.max(0, focusOffset));
    if (clamped <= f) {
      return f > 0 ? 0.5 * (clamped / f) : 0.5;
    }
    const tail = maxOffset - f;
    return tail > 0 ? 0.5 + 0.5 * ((clamped - f) / tail) : 1;
  }

  function attachDualPaneSync({
    stage,
    extraLeftPane = null,
    extraLeftSurface = null,
    extraLeftDivider = null,
    leftPane,
    rightPane,
    leftSurface,
    rightSurface,
    divider,
    scrollX,
    spacerX,
    scrollY,
    spacerY,
    getPan,
    setPan,
    onCtrlWheel,
  }) {
    const hasExtraLeft = Boolean(extraLeftPane && extraLeftSurface);
    const syncState = {
      paneW: 1,
      paneH: 1,
      leftPaneH: 1,
      rightPaneH: 1,
      panelW: 1,
      panelH: 1,
      extraLeftMaxOffsetX: 0,
      leftMaxOffsetX: 0,
      rightMaxOffsetX: 0,
      leftMaxOffsetY: 0,
      rightMaxOffsetY: 0,
      extraLeftFocusOffsetX: 0,
      leftFocusOffsetX: 0,
      rightFocusOffsetX: 0,
      leftFocusOffsetY: 0,
      rightFocusOffsetY: 0,
      leftFocusY: 0,
      rightFocusY: 0,
      alignFocusY: false,
      focusOffsetX: 0,
      focusOffsetY: 0,
      maxOffsetX: 0,
      maxOffsetY: 0,
      panX: 0.5,
      panY: 0.5,
      offsetX: 0,
      offsetY: 0,
      lastBarScrollX: -1,
      lastBarScrollY: -1,
    };

    const applyTransform = () => {
      const leftX = offsetFromFocusedPan(
        syncState.panX,
        syncState.leftMaxOffsetX,
        syncState.leftFocusOffsetX
      );
      const leftY = offsetFromFocusedPan(
        syncState.panY,
        syncState.leftMaxOffsetY,
        syncState.leftFocusOffsetY
      );
      const rightX = offsetFromFocusedPan(
        syncState.panX,
        syncState.rightMaxOffsetX,
        syncState.rightFocusOffsetX
      );
      const rightY = offsetFromFocusedPan(
        syncState.panY,
        syncState.rightMaxOffsetY,
        syncState.rightFocusOffsetY
      );
      if (hasExtraLeft) {
        const extraLeftX = offsetFromFocusedPan(
          syncState.panX,
          syncState.extraLeftMaxOffsetX,
          syncState.extraLeftFocusOffsetX
        );
        extraLeftSurface.style.transform = `translate(${-extraLeftX}px, ${-leftY}px)`;
      }
      leftSurface.style.transform = `translate(${-leftX}px, ${-leftY}px)`;
      rightSurface.style.transform = `translate(${-rightX}px, ${-rightY}px)`;

      if (syncState.alignFocusY) {
        const visibleLeftY = syncState.leftFocusY - leftY;
        const visibleRightY = syncState.rightFocusY - rightY;
        let leftMarginTop = 0;
        let rightMarginTop = 0;
        if (syncState.leftMaxOffsetY === 0 && syncState.rightMaxOffsetY === 0) {
          const topReach = Math.max(visibleLeftY, visibleRightY);
          leftMarginTop = Math.max(0, Math.round(topReach - visibleLeftY));
          rightMarginTop = Math.max(0, Math.round(topReach - visibleRightY));
        } else if (syncState.leftPaneH < syncState.rightPaneH) {
          leftMarginTop = Math.min(
            syncState.rightPaneH - syncState.leftPaneH,
            Math.max(0, Math.round(visibleRightY - visibleLeftY))
          );
        } else if (syncState.rightPaneH < syncState.leftPaneH) {
          rightMarginTop = Math.min(
            syncState.leftPaneH - syncState.rightPaneH,
            Math.max(0, Math.round(visibleLeftY - visibleRightY))
          );
        }
        if (hasExtraLeft) {
          extraLeftPane.style.marginTop = leftMarginTop > 0 ? `${leftMarginTop}px` : "";
        }
        leftPane.style.marginTop = leftMarginTop > 0 ? `${leftMarginTop}px` : "";
        rightPane.style.marginTop = rightMarginTop > 0 ? `${rightMarginTop}px` : "";
        if (extraLeftDivider) {
          extraLeftDivider.style.marginTop = leftMarginTop > 0 ? `${leftMarginTop}px` : "";
          extraLeftDivider.style.height = `${syncState.leftPaneH}px`;
        }
        if (divider) {
          const dividerHeight = Math.max(
            leftMarginTop + syncState.leftPaneH,
            rightMarginTop + syncState.rightPaneH
          );
          divider.style.marginTop = "";
          divider.style.height = `${dividerHeight}px`;
        }
      } else {
        if (hasExtraLeft) {
          extraLeftPane.style.marginTop = "";
        }
        leftPane.style.marginTop = "";
        rightPane.style.marginTop = "";
        if (extraLeftDivider) {
          extraLeftDivider.style.marginTop = "";
          extraLeftDivider.style.height = `${syncState.paneH}px`;
        }
        if (divider) {
          divider.style.marginTop = "";
          divider.style.height = `${syncState.paneH}px`;
        }
      }
    };

    const syncBarsFromOffset = () => {
      if (!scrollX.hidden) {
        const maxBarX = Math.max(0, scrollX.scrollWidth - scrollX.clientWidth);
        const targetX = syncState.maxOffsetX > 0
          ? Math.round((syncState.offsetX / syncState.maxOffsetX) * maxBarX)
          : 0;
        if (scrollX.scrollLeft !== targetX) {
          syncState.lastBarScrollX = targetX;
          scrollX.scrollLeft = targetX;
        }
      }
      if (!scrollY.hidden) {
        const maxBarY = Math.max(0, scrollY.scrollHeight - scrollY.clientHeight);
        const targetY = syncState.maxOffsetY > 0
          ? Math.round((syncState.offsetY / syncState.maxOffsetY) * maxBarY)
          : 0;
        if (scrollY.scrollTop !== targetY) {
          syncState.lastBarScrollY = targetY;
          scrollY.scrollTop = targetY;
        }
      }
    };

    const setOffset = (nextX, nextY, syncBars = true) => {
      syncState.offsetX = Math.min(
        syncState.maxOffsetX,
        Math.max(0, Math.round(nextX))
      );
      syncState.offsetY = Math.min(
        syncState.maxOffsetY,
        Math.max(0, Math.round(nextY))
      );
      const prevPan = getPan();
      syncState.panX = syncState.maxOffsetX > 0
        ? focusedPanFromOffset(
          syncState.offsetX,
          syncState.maxOffsetX,
          syncState.focusOffsetX
        )
        : clamp01(prevPan.x);
      syncState.panY = syncState.maxOffsetY > 0
        ? focusedPanFromOffset(
          syncState.offsetY,
          syncState.maxOffsetY,
          syncState.focusOffsetY
        )
        : clamp01(prevPan.y);
      setPan(syncState.panX, syncState.panY);
      applyTransform();
      if (syncBars) {
        syncBarsFromOffset();
      }
    };

    const layout = (availW, availH, panelW, panelH, options = {}) => {
      const rightPanelW = options.rightPanelW || panelW;
      const rightPanelH = options.rightPanelH || panelH;
      const dividerW = options.gapW ?? (divider ? 2 : 0);
      const rightPreferredW = options.rightAlignLeftX !== undefined
        ? Math.max(1, rightPanelW - Math.max(0, Math.round(options.rightAlignLeftX)))
        : rightPanelW;
      const rightScrollThresholdW = options.rightScrollThresholdW ?? rightPanelW;
      const rightScrollThresholdH = options.rightScrollThresholdH ?? rightPanelH;
      const metrics = computeDualPaneLayout(
        availW,
        availH,
        panelW,
        panelH,
        dividerW,
        rightPanelW,
        rightPanelH,
        hasExtraLeft,
        rightPreferredW,
        rightScrollThresholdW,
        rightScrollThresholdH
      );
      const leftFocusX = options.leftFocusX ?? panelW / 2;
      const leftFocusY = options.leftFocusY ?? panelH / 2;
      const rightFocusX = options.rightFocusX ?? rightPanelW / 2;
      const rightFocusY = options.rightFocusY ?? rightPanelH / 2;

      syncState.paneW = metrics.paneW;
      syncState.paneH = metrics.paneH;
      syncState.leftPaneH = metrics.leftPaneH;
      syncState.rightPaneH = metrics.rightPaneH;
      syncState.panelW = Math.max(panelW, rightPanelW);
      syncState.panelH = Math.max(panelH, rightPanelH);
      syncState.extraLeftMaxOffsetX = metrics.extraLeftMaxOffsetX;
      syncState.leftMaxOffsetX = metrics.leftMaxOffsetX;
      syncState.rightMaxOffsetX = metrics.rightMaxOffsetX;
      syncState.leftMaxOffsetY = metrics.leftMaxOffsetY;
      syncState.rightMaxOffsetY = metrics.rightMaxOffsetY;
      syncState.extraLeftFocusOffsetX = hasExtraLeft
        ? Math.min(
          metrics.extraLeftMaxOffsetX,
          Math.max(0, Math.round(leftFocusX - metrics.extraLeftPaneW / 2))
        )
        : 0;
      syncState.leftFocusOffsetX = Math.min(
        metrics.leftMaxOffsetX,
        Math.max(0, Math.round(leftFocusX - metrics.leftPaneW / 2))
      );
      syncState.rightFocusOffsetX = options.rightAlignLeftX !== undefined
        ? Math.min(
          metrics.rightMaxOffsetX,
          Math.max(0, Math.round(options.rightAlignLeftX))
        )
        : Math.min(
          metrics.rightMaxOffsetX,
          Math.max(0, Math.round(rightFocusX - metrics.rightPaneW / 2))
        );
      syncState.leftFocusOffsetY = Math.min(
        metrics.leftMaxOffsetY,
        Math.max(0, Math.round(leftFocusY - metrics.leftPaneH / 2))
      );
      syncState.rightFocusOffsetY = Math.min(
        metrics.rightMaxOffsetY,
        Math.max(0, Math.round(rightFocusY - metrics.rightPaneH / 2))
      );
      syncState.leftFocusY = leftFocusY;
      syncState.rightFocusY = rightFocusY;
      syncState.alignFocusY = Boolean(options.alignFocusY);
      syncState.maxOffsetX = metrics.maxOffsetX;
      syncState.maxOffsetY = metrics.maxOffsetY;
      if (
        metrics.rightMaxOffsetX >= metrics.leftMaxOffsetX
        && metrics.rightMaxOffsetX >= metrics.extraLeftMaxOffsetX
      ) {
        syncState.focusOffsetX = syncState.rightFocusOffsetX;
      } else if (metrics.extraLeftMaxOffsetX > metrics.leftMaxOffsetX) {
        syncState.focusOffsetX = syncState.extraLeftFocusOffsetX;
      } else {
        syncState.focusOffsetX = syncState.leftFocusOffsetX;
      }
      syncState.focusOffsetY =
        metrics.rightMaxOffsetY >= metrics.leftMaxOffsetY
          ? syncState.rightFocusOffsetY
          : syncState.leftFocusOffsetY;

      if (hasExtraLeft) {
        extraLeftPane.style.width = `${metrics.extraLeftPaneW}px`;
        extraLeftPane.style.height = `${metrics.leftPaneH}px`;
        extraLeftSurface.style.width = `${panelW}px`;
        extraLeftSurface.style.height = `${panelH}px`;
      }
      if (extraLeftDivider) {
        extraLeftDivider.style.height = `${metrics.paneH}px`;
      }
      leftPane.style.width = `${metrics.leftPaneW}px`;
      leftPane.style.height = `${metrics.leftPaneH}px`;
      rightPane.style.width = `${metrics.rightPaneW}px`;
      rightPane.style.height = `${metrics.rightPaneH}px`;
      leftSurface.style.width = `${panelW}px`;
      leftSurface.style.height = `${panelH}px`;
      rightSurface.style.width = `${rightPanelW}px`;
      rightSurface.style.height = `${rightPanelH}px`;
      if (divider) {
        divider.style.height = `${metrics.paneH}px`;
      }

      const pannable = metrics.needX || metrics.needY;
      stage.classList.toggle("is-pannable", pannable);

      const pan = getPan();
      syncState.panX = clamp01(pan.x);
      syncState.panY = clamp01(pan.y);
      syncState.offsetX = offsetFromFocusedPan(
        syncState.panX,
        syncState.maxOffsetX,
        syncState.focusOffsetX
      );
      syncState.offsetY = offsetFromFocusedPan(
        syncState.panY,
        syncState.maxOffsetY,
        syncState.focusOffsetY
      );
      applyTransform();

      const barW =
        metrics.extraLeftPaneW
        + metrics.leftPaneW
        + metrics.rightPaneW
        + metrics.totalDividerW;
      if (metrics.needX) {
        scrollX.hidden = false;
        scrollX.style.width = `${barW}px`;
        scrollX.style.height = `${metrics.scrollbarSize}px`;
        const widthRatio = Math.max(
          hasExtraLeft ? panelW / Math.max(1, metrics.extraLeftPaneW) : 0,
          panelW / Math.max(1, metrics.leftPaneW),
          rightPanelW / Math.max(1, metrics.rightPaneW)
        );
        spacerX.style.width = `${Math.max(
          barW + 1,
          Math.round(barW * widthRatio)
        )}px`;
      } else {
        scrollX.hidden = true;
      }

      if (metrics.needY) {
        scrollY.hidden = false;
        scrollY.style.width = `${metrics.scrollbarSize}px`;
        scrollY.style.height = `${metrics.paneH}px`;
        spacerY.style.height = `${Math.max(
          metrics.paneH + 1,
          panelH,
          rightPanelH
        )}px`;
      } else {
        scrollY.hidden = true;
      }

      syncBarsFromOffset();
      return metrics;
    };

    scrollX.addEventListener("scroll", () => {
      if (
        syncState.lastBarScrollX >= 0
        && Math.abs(scrollX.scrollLeft - syncState.lastBarScrollX) <= 2
      ) {
        syncState.lastBarScrollX = -1;
        return;
      }
      syncState.lastBarScrollX = -1;
      const maxBarX = Math.max(0, scrollX.scrollWidth - scrollX.clientWidth);
      if (maxBarX <= 0 || syncState.maxOffsetX <= 0) {
        return;
      }
      const ratio = clamp01(scrollX.scrollLeft / maxBarX);
      syncState.offsetX = Math.round(ratio * syncState.maxOffsetX);
      syncState.panX = focusedPanFromOffset(
        syncState.offsetX,
        syncState.maxOffsetX,
        syncState.focusOffsetX
      );
      setPan(syncState.panX, getPan().y);
      applyTransform();
    });

    scrollY.addEventListener("scroll", () => {
      if (
        syncState.lastBarScrollY >= 0
        && Math.abs(scrollY.scrollTop - syncState.lastBarScrollY) <= 2
      ) {
        syncState.lastBarScrollY = -1;
        return;
      }
      syncState.lastBarScrollY = -1;
      const maxBarY = Math.max(0, scrollY.scrollHeight - scrollY.clientHeight);
      if (maxBarY <= 0 || syncState.maxOffsetY <= 0) {
        return;
      }
      const ratio = clamp01(scrollY.scrollTop / maxBarY);
      syncState.offsetY = Math.round(ratio * syncState.maxOffsetY);
      syncState.panY = focusedPanFromOffset(
        syncState.offsetY,
        syncState.maxOffsetY,
        syncState.focusOffsetY
      );
      setPan(getPan().x, syncState.panY);
      applyTransform();
    });

    let drag = null;
    stage.addEventListener("pointerdown", (event) => {
      if (
        event.button !== 0
        || (syncState.maxOffsetX <= 0 && syncState.maxOffsetY <= 0)
      ) {
        return;
      }
      event.stopPropagation();
      drag = {
        x: event.clientX,
        y: event.clientY,
        offsetX: syncState.offsetX,
        offsetY: syncState.offsetY,
      };
      stage.classList.add("dragging");
      stage.setPointerCapture(event.pointerId);
    });
    stage.addEventListener("pointermove", (event) => {
      if (!drag) {
        return;
      }
      event.stopPropagation();
      setOffset(
        drag.offsetX - (event.clientX - drag.x),
        drag.offsetY - (event.clientY - drag.y)
      );
    });
    const finishDrag = (event) => {
      if (!drag) {
        return;
      }
      drag = null;
      stage.classList.remove("dragging");
      if (stage.hasPointerCapture(event.pointerId)) {
        stage.releasePointerCapture(event.pointerId);
      }
    };
    stage.addEventListener("pointerup", finishDrag);
    stage.addEventListener("pointercancel", finishDrag);

    stage.addEventListener("wheel", (event) => {
      if (event.ctrlKey) {
        if (typeof onCtrlWheel === "function") {
          onCtrlWheel(event);
        }
        return;
      }
      if (syncState.maxOffsetX <= 0 && syncState.maxOffsetY <= 0) {
        return;
      }
      event.preventDefault();
      event.stopPropagation();
      let dx = event.deltaX;
      let dy = event.deltaY;
      if (syncState.maxOffsetY <= 0 && syncState.maxOffsetX > 0 && dx === 0) {
        dx = dy;
        dy = 0;
      } else if (event.shiftKey && dx === 0) {
        dx = dy;
        dy = 0;
      }
      setOffset(syncState.offsetX + dx, syncState.offsetY + dy);
    }, { passive: false });

    return { layout, setOffset, state: syncState };
  }

  function mappingPreviewFigure(
    source,
    caption,
    className = "",
    fit = "fill",
    { unmapped = false, unmappedText = t("mapping.unmapped") } = {}
  ) {
    const figure = document.createElement("figure");
    figure.className = `mapping-preview-item ${className}`.trim();
    figure.classList.toggle("is-unmapped", unmapped);
    const canvas = document.createElement("div");
    canvas.className = "mapping-preview-canvas";
    const surface = document.createElement("div");
    surface.className = "mapping-preview-surface";
    if (unmapped) {
      const placeholder = document.createElement("div");
      placeholder.className = "mapping-preview-unmapped";
      placeholder.textContent = unmappedText;
      surface.append(placeholder);
    } else {
      const image = document.createElement("img");
      image.src = source;
      image.alt = caption;
      image.dataset.fit = fit;
      surface.append(image);
    }
    canvas.append(surface);
    figure.append(canvas);
    const captionItem = document.createElement("div");
    captionItem.className = `mapping-comparison-caption-item ${className}-caption`.trim();
    const captionText = document.createElement("span");
    captionText.className = "mapping-preview-caption";
    captionText.textContent = caption;
    captionText.title = caption;
    const resolution = document.createElement("span");
    resolution.className = "mapping-preview-resolution";
    captionItem.append(captionText, resolution);
    figure._captionElement = captionItem;
    figure._resolutionElement = resolution;
    return figure;
  }

  function disconnectMappingPreviewObserver() {
    if (state.mappingPreviewResizeObserver) {
      state.mappingPreviewResizeObserver.disconnect();
      state.mappingPreviewResizeObserver = null;
    }
    if (state.mappingPreviewProcessUrl) {
      URL.revokeObjectURL(state.mappingPreviewProcessUrl);
      state.mappingPreviewProcessUrl = "";
    }
    state.mappingPreviewFit = null;
    elements.mappingPreviewStage.classList.remove("is-zoomed");
  }

  function mappingImageDimensions(image) {
    if (image.complete) {
      return Promise.resolve(
        image.naturalWidth && image.naturalHeight
          ? { width: image.naturalWidth, height: image.naturalHeight }
          : null
      );
    }
    return new Promise((resolve) => {
      const finish = () => {
        image.removeEventListener("load", finish);
        image.removeEventListener("error", finish);
        resolve(
          image.naturalWidth && image.naturalHeight
            ? { width: image.naturalWidth, height: image.naturalHeight }
            : null
        );
      };
      image.addEventListener("load", finish);
      image.addEventListener("error", finish);
    });
  }

  function setMappingPreviewResolution(
    figure,
    width,
    height,
    original = null
  ) {
    const resolutionWidth = Math.max(0, Math.trunc(Number(width) || 0));
    const resolutionHeight = Math.max(0, Math.trunc(Number(height) || 0));
    if (!resolutionWidth || !resolutionHeight) {
      return;
    }
    figure.dataset.resolutionWidth = String(resolutionWidth);
    figure.dataset.resolutionHeight = String(resolutionHeight);
    const resolution = figure._resolutionElement
      || figure.querySelector(".mapping-preview-resolution");
    if (!resolution) {
      return;
    }
    const hdLabel = figure.dataset.hdResolutionLabel || "";
    resolution.textContent = hdLabel
      ? `${resolutionWidth} × ${resolutionHeight} px · ${hdLabel}`
      : `${resolutionWidth} × ${resolutionHeight} px`;
    const wasCropped = Boolean(
      original
      && (
        original.originalWidth !== resolutionWidth
        || original.originalHeight !== resolutionHeight
      )
    );
    const baseTitle = wasCropped
      ? `Cropped from ${original.originalWidth} × ${original.originalHeight} px`
      : `${resolutionWidth} × ${resolutionHeight} pixels`;
    resolution.title = hdLabel ? `${baseTitle} | ${hdLabel}` : baseTitle;
  }

  function fitMappingSideBySidePreview(
    viewport,
    comparison,
    dualSync,
    note,
    leftFigure,
    rightFigure,
    sourceFit,
    reuseCachedBounds = false,
    cropOverlay = null,
    hasHdPane = false
  ) {
    const leftImage = leftFigure.querySelector("img");
    const rightImage = rightFigure.querySelector("img");
    if (!leftImage || !note || !dualSync) {
      return;
    }
    const measureAvailable = () => {
      const viewportStyle = getComputedStyle(viewport);
      const horizontalPadding =
        (Number.parseFloat(viewportStyle.paddingLeft) || 0)
        + (Number.parseFloat(viewportStyle.paddingRight) || 0);
      const verticalPadding =
        (Number.parseFloat(viewportStyle.paddingTop) || 0)
        + (Number.parseFloat(viewportStyle.paddingBottom) || 0);
      return {
        availableWidth: Math.max(
          100,
          viewport.clientWidth - horizontalPadding - 2
        ),
        availableHeight: Math.max(
          80,
          viewport.clientHeight - verticalPadding - 2
        ),
      };
    };
    const resetRightImageRect = () => {
      if (!rightImage) {
        return;
      }
      const targets = [
        rightImage,
        ...rightFigure.querySelectorAll(".mapping-flagport-mask-overlay"),
      ];
      for (const el of targets) {
        el.style.left = "";
        el.style.top = "";
        el.style.right = "";
        el.style.bottom = "";
        el.style.width = "";
        el.style.height = "";
      }
    };
    const cachedBounds = state.mappingPreviewBounds;
    if (reuseCachedBounds && cachedBounds.width > 0 && cachedBounds.height > 0) {
      const { availableWidth, availableHeight } = measureAvailable();
      const cachedCrop = Boolean(cropOverlay && cachedBounds.hasCoverCrop);
      if (cropOverlay) {
        cropOverlay.stage.classList.toggle("has-cover-crop", cachedCrop);
        cropOverlay.window.hidden = !cachedCrop;
        if (cachedCrop && cachedBounds.cropRect) {
          cropOverlay.window.style.left = `${cachedBounds.cropRect.left}px`;
          cropOverlay.window.style.top = `${cachedBounds.cropRect.top}px`;
          cropOverlay.window.style.width = `${cachedBounds.cropRect.width}px`;
          cropOverlay.window.style.height = `${cachedBounds.cropRect.height}px`;
        }
      }
      dualSync.layout(
        availableWidth,
        availableHeight,
        cachedBounds.width,
        cachedBounds.height,
        {
          rightPanelW: cachedBounds.rightWidth || cachedBounds.width,
          rightPanelH: cachedBounds.rightHeight || cachedBounds.height,
          leftFocusX: cachedBounds.width / 2,
          leftFocusY: cachedBounds.height / 2,
          rightFocusX: cachedBounds.rightFocusX,
          rightFocusY: cachedBounds.rightFocusY,
          alignFocusY: cachedCrop,
          gapW: cachedCrop ? 2 : undefined,
        }
      );
    }
    const update = () => {
      const leftWidth = leftImage.naturalWidth;
      const leftHeight = leftImage.naturalHeight;
      const rightWidth = rightImage?.naturalWidth || 0;
      const rightHeight = rightImage?.naturalHeight || 0;
      if (!leftWidth || !leftHeight) {
        return;
      }
      setMappingPreviewResolution(leftFigure, leftWidth, leftHeight);

      const overlay = cropOverlay && rightImage
        ? resolveMappingSourceOverlay(
          cropOverlay.pair,
          leftImage,
          rightImage,
          cropOverlay.flagPortTargetFrameRect
        )
        : null;
      const showCropWindow = Boolean(
        cropOverlay && rightImage && overlay?.showCropWindow && overlay.crop
      );
      if (rightImage) {
        const syncedImgs = [
          rightImage,
          ...rightFigure.querySelectorAll(".mapping-flagport-mask-overlay"),
        ];
        for (const el of syncedImgs) {
          el.classList.toggle("is-flipped-x", Boolean(overlay?.flipX));
          el.dataset.fit = showCropWindow ? "fill" : sourceFit.mode;
        }
      }

      if (rightWidth > 0 && rightHeight > 0) {
        setMappingPreviewResolution(rightFigure, rightWidth, rightHeight);
        if (overlay?.cropResolution) {
          const resolution = rightFigure._resolutionElement
            || rightFigure.querySelector(".mapping-preview-resolution");
          if (resolution) {
            resolution.title =
              `Crop ${overlay.cropResolution.width} × ${overlay.cropResolution.height} px`
              + ` from ${rightWidth} × ${rightHeight} px`;
          }
        }
      }

      const leftAspect = leftWidth / leftHeight;
      let surfaceMinX = 0;
      let surfaceMinY = 0;
      let rightBaseWidth = leftWidth;
      let rightBaseHeight = leftHeight;
      let imgBaseWidth = leftWidth;
      let imgBaseHeight = leftHeight;
      let cropBaseLeft = 0;
      let cropBaseTop = 0;
      let cropBaseWidth = leftWidth;
      let cropBaseHeight = leftHeight;
      let alignedBaseHeight = leftHeight;

      if (showCropWindow) {
        imgBaseWidth = rightWidth * overlay.sourceScaleX;
        imgBaseHeight = rightHeight * overlay.sourceScaleY;
        const rawCropLeft = overlay.crop.x * overlay.sourceScaleX;
        const rawCropTop = overlay.crop.y * overlay.sourceScaleY;
        cropBaseWidth = overlay.crop.width * overlay.sourceScaleX;
        cropBaseHeight = overlay.crop.height * overlay.sourceScaleY;
        surfaceMinX = Math.min(0, rawCropLeft);
        surfaceMinY = Math.min(0, rawCropTop);
        const surfaceMaxX = Math.max(imgBaseWidth, rawCropLeft + cropBaseWidth);
        const surfaceMaxY = Math.max(imgBaseHeight, rawCropTop + cropBaseHeight);
        rightBaseWidth = Math.max(1, surfaceMaxX - surfaceMinX);
        rightBaseHeight = Math.max(1, surfaceMaxY - surfaceMinY);
        cropBaseLeft = rawCropLeft - surfaceMinX;
        cropBaseTop = rawCropTop - surfaceMinY;
        const rightFocusBaseY = cropBaseTop + cropBaseHeight / 2;
        alignedBaseHeight =
          Math.max(leftHeight / 2, rightFocusBaseY)
          + Math.max(leftHeight / 2, rightBaseHeight - rightFocusBaseY);
      }

      const { availableWidth, availableHeight } = measureAvailable();
      const rightAutoBaseWidth = showCropWindow
        ? Math.max(cropBaseWidth, rightBaseWidth - cropBaseLeft)
        : rightBaseWidth;
      const totalBaseWidth = hasHdPane
        ? leftWidth * 2 + rightAutoBaseWidth
        : leftWidth + rightAutoBaseWidth;
      const dividerWidth = hasHdPane ? 4 : 2;
      if (!state.mappingPreviewZoomManual) {
        setMappingPreviewZoom(
          autoMappingPreviewZoom(
            totalBaseWidth,
            Math.max(leftHeight, rightBaseHeight, alignedBaseHeight),
            availableWidth,
            availableHeight,
            dividerWidth
          ),
          { allowBelowMin: true }
        );
      }

      const scale = state.mappingPreviewZoom / 100;
      const displayWidth = Math.max(1, Math.round(leftWidth * scale));
      const displayHeight = Math.max(1, Math.round(leftHeight * scale));
      let rightDisplayPanelWidth = displayWidth;
      let rightDisplayPanelHeight = displayHeight;
      let rightFocusX = displayWidth / 2;
      let rightFocusY = displayHeight / 2;
      let cropRect = null;

      if (showCropWindow) {
        rightDisplayPanelWidth = Math.max(
          1,
          Math.round(rightBaseWidth * scale)
        );
        rightDisplayPanelHeight = Math.max(
          1,
          Math.round(rightBaseHeight * scale)
        );
        const imgOffsetX = Math.round(-surfaceMinX * scale);
        const imgOffsetY = Math.round(-surfaceMinY * scale);
        const imgDisplayW = Math.max(1, Math.round(imgBaseWidth * scale));
        const imgDisplayH = Math.max(1, Math.round(imgBaseHeight * scale));
        if (
          imgOffsetX !== 0
          || imgOffsetY !== 0
          || imgDisplayW !== rightDisplayPanelWidth
          || imgDisplayH !== rightDisplayPanelHeight
        ) {
          const syncedImgs = [
            rightImage,
            ...rightFigure.querySelectorAll(".mapping-flagport-mask-overlay"),
          ];
          for (const el of syncedImgs) {
            el.style.left = `${imgOffsetX}px`;
            el.style.top = `${imgOffsetY}px`;
            el.style.right = "auto";
            el.style.bottom = "auto";
            el.style.width = `${imgDisplayW}px`;
            el.style.height = `${imgDisplayH}px`;
          }
        } else {
          resetRightImageRect();
        }
        const cropLeft = Math.round(cropBaseLeft * scale);
        const cropTop = Math.round(cropBaseTop * scale);
        const cropW = Math.max(1, Math.round(cropBaseWidth * scale));
        const cropH = Math.max(1, Math.round(cropBaseHeight * scale));
        cropRect = {
          left: cropLeft,
          top: cropTop,
          width: cropW,
          height: cropH,
        };
        rightFocusX = cropLeft + cropW / 2;
        rightFocusY = cropTop + cropH / 2;
        cropOverlay.stage.classList.toggle("has-cover-crop", true);
        cropOverlay.window.hidden = false;
        cropOverlay.window.style.left = `${cropLeft}px`;
        cropOverlay.window.style.top = `${cropTop}px`;
        cropOverlay.window.style.width = `${cropW}px`;
        cropOverlay.window.style.height = `${cropH}px`;
        if (cropOverlay.resourceBgImage) {
          cropOverlay.resourceBgImage.hidden = false;
          cropOverlay.resourceBgImage.style.left = `${cropLeft}px`;
          cropOverlay.resourceBgImage.style.top = `${cropTop}px`;
          cropOverlay.resourceBgImage.style.right = "auto";
          cropOverlay.resourceBgImage.style.bottom = "auto";
          cropOverlay.resourceBgImage.style.width = `${cropW}px`;
          cropOverlay.resourceBgImage.style.height = `${cropH}px`;
        }
        if (cropOverlay.sourceBoundsWindow) {
          const sourceExtendsInsideSurface =
            imgOffsetX !== 0
            || imgOffsetY !== 0
            || imgDisplayW !== rightDisplayPanelWidth
            || imgDisplayH !== rightDisplayPanelHeight;
          cropOverlay.sourceBoundsWindow.hidden = !sourceExtendsInsideSurface;
          if (sourceExtendsInsideSurface) {
            cropOverlay.sourceBoundsWindow.style.left = `${imgOffsetX}px`;
            cropOverlay.sourceBoundsWindow.style.top = `${imgOffsetY}px`;
            cropOverlay.sourceBoundsWindow.style.width = `${imgDisplayW}px`;
            cropOverlay.sourceBoundsWindow.style.height = `${imgDisplayH}px`;
          }
        }
      } else {
        resetRightImageRect();
        if (cropOverlay) {
          cropOverlay.stage.classList.toggle("has-cover-crop", false);
          cropOverlay.window.hidden = true;
          if (cropOverlay.sourceBoundsWindow) {
            cropOverlay.sourceBoundsWindow.hidden = true;
          }
          if (cropOverlay.resourceBgImage) {
            cropOverlay.resourceBgImage.hidden = false;
            cropOverlay.resourceBgImage.style.left = "0";
            cropOverlay.resourceBgImage.style.top = "0";
            cropOverlay.resourceBgImage.style.right = "";
            cropOverlay.resourceBgImage.style.bottom = "";
            cropOverlay.resourceBgImage.style.width = "100%";
            cropOverlay.resourceBgImage.style.height = "100%";
          }
        }
      }
      updateMappingBlackBorderOverlay(
        rightFigure.querySelector(".mapping-preview-surface"),
        cropOverlay,
        showCropWindow,
        leftImage
      );

      state.mappingPreviewBounds = {
        width: displayWidth,
        height: displayHeight,
        rightWidth: rightDisplayPanelWidth,
        rightHeight: rightDisplayPanelHeight,
        rightFocusX,
        rightFocusY,
        cropRect,
        hasCoverCrop: showCropWindow,
      };
      const metrics = dualSync.layout(
        availableWidth,
        availableHeight,
        displayWidth,
        displayHeight,
        {
          rightPanelW: rightDisplayPanelWidth,
          rightPanelH: rightDisplayPanelHeight,
          leftFocusX: displayWidth / 2,
          leftFocusY: displayHeight / 2,
          rightFocusX,
          rightFocusY,
          rightAlignLeftX: showCropWindow ? cropRect.left : undefined,
          rightScrollThresholdW: showCropWindow ? cropRect.width : undefined,
          rightScrollThresholdH: showCropWindow ? cropRect.height : undefined,
          alignFocusY: showCropWindow,
          gapW: showCropWindow ? 2 : undefined,
        }
      );

      let appliedScaleX = 0;
      let appliedScaleY = 0;
      if (showCropWindow && overlay.sourceScaleX > 0 && overlay.sourceScaleY > 0) {
        appliedScaleX = overlay.sourceScaleX;
        appliedScaleY = overlay.sourceScaleY;
      } else if (rightWidth > 0 && rightHeight > 0) {
        if (sourceFit.mode === "fill") {
          appliedScaleX = leftWidth / rightWidth;
          appliedScaleY = leftHeight / rightHeight;
        } else if (sourceFit.mode === "width-fit") {
          appliedScaleX = leftWidth / rightWidth;
          appliedScaleY = Math.min(leftHeight / rightHeight, appliedScaleX);
        } else if (sourceFit.mode === "cover") {
          const uniform = Math.max(
            leftWidth / rightWidth,
            leftHeight / rightHeight
          );
          appliedScaleX = uniform;
          appliedScaleY = uniform;
        } else {
          const uniform = Math.min(
            leftWidth / rightWidth,
            leftHeight / rightHeight
          );
          appliedScaleX = uniform;
          appliedScaleY = uniform;
        }
      }
      if (!rightImage) {
        note.textContent = `Frame ${leftAspect.toFixed(2)}:1 | ${sourceFit.label || t("mapping.unmapped")}`;
        note.title = note.textContent;
        note.hidden = false;
      } else if (rightFigure.dataset.uniformScale) {
        note.textContent =
          `Frame ${leftAspect.toFixed(2)}:1 | `
          + `${sourceFit.label} | Scale ${rightFigure.dataset.uniformScale}x`;
        note.title = note.textContent;
        note.hidden = false;
      } else if (appliedScaleX > 0 && appliedScaleY > 0) {
        const xRatio = 1 / appliedScaleX;
        const yRatio = 1 / appliedScaleY;
        const isUniform =
          Math.abs(appliedScaleX - appliedScaleY)
          / Math.max(appliedScaleX, appliedScaleY) < 0.005;
        if (isUniform) {
          const uniformRatio = (xRatio + yRatio) / 2;
          const uniformScale = (appliedScaleX + appliedScaleY) / 2;
          note.textContent =
            `Frame ${leftAspect.toFixed(2)}:1 | `
            + `${sourceFit.label} | Scale ${uniformRatio.toFixed(2)}x`;
          note.title =
            `${note.textContent} (XY ${uniformScale.toFixed(2)}x)`;
        } else {
          note.textContent =
            `Frame ${leftAspect.toFixed(2)}:1 | `
            + `${sourceFit.label} | Scale X ${xRatio.toFixed(2)}x / Y ${yRatio.toFixed(2)}x`
            + t("mapping.scaleNoteXy", {
              x: appliedScaleX.toFixed(2),
              y: appliedScaleY.toFixed(2),
            });
          note.title =
            `${note.textContent}`
            + ` (X ${(appliedScaleX * 100).toFixed(1)}% / Y ${(appliedScaleY * 100).toFixed(1)}%)`;
        }
        note.hidden = false;
      } else {
        note.textContent = "";
        note.title = "";
        note.hidden = true;
      }
      elements.mappingPreviewStage.classList.toggle(
        "is-zoomed",
        metrics.needX || metrics.needY
      );
    };
    state.mappingPreviewFit = update;
    state.mappingPreviewResizeObserver = new ResizeObserver(update);
    state.mappingPreviewResizeObserver.observe(viewport);
    mappingImageDimensions(leftImage).then(update);
    if (rightImage) {
      mappingImageDimensions(rightImage).then(update);
    }
  }

  async function renderMappingPreview() {
    const renderToken = ++state.mappingPreviewRenderToken;
    const pair = selectedMappingPair();
    const unmapped = isMappingPairUnmapped(pair);
    const left = pair ? mappingItem("left", pair.leftId) : null;
    const right = pair && !unmapped ? mappingItem("right", pair.rightId) : null;
    const cutoutMode = String(pair?.cutoutMode || "none").toLowerCase();
    const hasCutout =
      !unmapped
      && Boolean(pair?.hasCutout)
      && cutoutMode !== "none"
      && cutoutMode !== "builtin";
    const isFlagPort =
      !unmapped
      && String(
        pair?.process?.algorithm || state.mappingData?.documentProcess?.algorithm || ""
      ).trim() === "special.flagport";
    const effectiveBg = !unmapped ? resolveEffectiveBackground(pair) : "";
    const usesCleanTargetBg = !unmapped && isCleanTargetBackground(effectiveBg);
    const effectivePlacements = !unmapped ? resolveEffectivePlacements(pair) : [];
    const hasCompositePreview =
      !unmapped && !isFlagPort && (effectivePlacements.length > 0 || usesCleanTargetBg);
    const effectiveShadowMode = !unmapped ? resolveEffectiveShadowMode(pair) : "off";
    const isH3Shadow =
      !unmapped
      && !isFlagPort
      && !hasCompositePreview
      && effectiveShadowMode !== "off";
    state.mappingPreviewMode = hasCutout
      ? persisted.preferredMappingPreviewMode
      : "original";
    if (elements.mappingPreviewCutoutToggle) {
      elements.mappingPreviewCutoutToggle.hidden = !hasCutout;
    }
    if (elements.mappingPreviewFlagPortComposedToggle) {
      elements.mappingPreviewFlagPortComposedToggle.hidden = !isFlagPort;
    }
    if (elements.mappingPreviewFlagPortMaskToggle) {
      elements.mappingPreviewFlagPortMaskToggle.hidden = !isFlagPort;
    }
    if (elements.mappingPreviewFlagPortGuideToggle) {
      elements.mappingPreviewFlagPortGuideToggle.hidden = !isFlagPort;
    }
    if (elements.mappingPreviewH3ShadowComposedToggle) {
      elements.mappingPreviewH3ShadowComposedToggle.hidden = !isH3Shadow;
    }
    if (elements.mappingPreviewH3ShadowOverlayToggle) {
      elements.mappingPreviewH3ShadowOverlayToggle.hidden = !isH3Shadow;
    }
    if (elements.mappingPreviewCompositeToggle) {
      elements.mappingPreviewCompositeToggle.hidden = !hasCompositePreview;
    }
    if (elements.mappingPreviewCutout) {
      elements.mappingPreviewCutout.checked =
        hasCutout && state.mappingPreviewMode === "cutout";
      elements.mappingPreviewCutout.disabled = !hasCutout;
    }
    if (!pair || !left || (!unmapped && !right)) {
      disconnectMappingPreviewObserver();
      state.mappingPreviewPairKey = "";
      state.mappingPreviewZoomManual = false;
      state.mappingPreviewBounds = { width: 0, height: 0 };
      if (elements.mappingPreviewHdModes) {
        elements.mappingPreviewHdModes.hidden = true;
      }
      elements.mappingPreviewStage.replaceChildren();
      elements.mappingPreviewTitle.textContent = t("mapping.previewNoneSelected");
      elements.mappingPreviewDetail.textContent = "";
      elements.mappingPreviewProcess.textContent = "";
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = state.mappingData
        ? t("mapping.previewEmpty")
        : t("mapping.previewEmptyNoMapping");
      elements.mappingPreviewStage.append(empty);
      return;
    }

    const previewMode = state.mappingPreviewMode;
    const external = pair.externalMapping
      || externalMappingForFrame(pair.leftId, pair.leftFrameIndex);
    const externalNames = externalMappingNames(external);
    const isExternalOnly = unmapped && Boolean(external);
    const leftLabel = `${left.name} ${mappingFrameLabel(left, pair.leftFrameIndex)}`;
    const rightLabel = isExternalOnly
      ? t("mapping.mappedBySource", {
        names: externalNames,
        source: external.sourceName || external.source || "-",
      })
      : unmapped
        ? t("mapping.unmapped")
        : `${right.name} ${mappingFrameLabel(right, pair.rightFrameIndex)}`;
    const rightDisplayLabel = !unmapped && previewMode === "cutout"
      ? `${rightLabel} | cutout`
      : rightLabel;
    const sourceFit = isExternalOnly
      ? { mode: "fill", label: t("mapping.mappedBy", { names: externalNames }) }
      : unmapped
        ? { mode: "fill", label: t("mapping.unmapped") }
        : mappingPreviewFit(pair);
    const resourceBgRef = !unmapped ? resolveMappingResourceBackground(pair) : "";
    const [leftSource, rightSource, targetHdInfo, resourceBgSource] = await Promise.all([
      cachedMappingPreviewImage(
        mappingPreviewUrl("original", left, pair.leftFrameIndex)
      ),
      unmapped
        ? Promise.resolve("")
        : cachedMappingPreviewImage(
          mappingPreviewUrl(
            previewMode === "cutout" ? "cutout" : "original",
            right,
            pair.rightFrameIndex
          )
        ),
      fetchMappingHdInfo(left, pair.leftFrameIndex),
      resourceBgRef && typeof resourceRefImageApiUrl === "function"
        ? cachedMappingPreviewImage(resourceRefImageApiUrl(resourceBgRef))
        : Promise.resolve(""),
    ]);
    if (renderToken !== state.mappingPreviewRenderToken) {
      return;
    }
    const hasTargetHd = Boolean(targetHdInfo.available);
    const activeHdMode = hasTargetHd
      ? (persisted.preferredMappingPreviewHdMode || "split")
      : "original";
    syncMappingHdModeButtons(hasTargetHd, activeHdMode);
    const targetHdSource = hasTargetHd && activeHdMode !== "original"
      ? await cachedMappingPreviewImage(
        imageApiUrl(left, pair.leftFrameIndex, {
          variant: "hd",
          scale: targetHdInfo.scale || undefined,
          v: targetHdInfo.updatedAt || undefined,
        })
      )
      : "";
    if (renderToken !== state.mappingPreviewRenderToken) {
      return;
    }
    disconnectMappingPreviewObserver();
    elements.mappingPreviewStage.replaceChildren();
    const hasHdSideBySide =
      hasTargetHd && activeHdMode === "side-by-side" && Boolean(targetHdSource);
    const scaleSuffix = targetHdInfo.scale ? ` ${targetHdInfo.scale}x` : "";
    const leftDisplayLabel = hasTargetHd && activeHdMode !== "original"
      ? hasHdSideBySide
        ? t("mapping.captionOrig", { label: leftLabel })
        : activeHdMode === "split"
          ? t("mapping.captionSplit", { label: leftLabel, scale: scaleSuffix })
          : t("mapping.captionHd", { label: leftLabel, scale: scaleSuffix })
      : leftLabel;
    const hdFigure = hasHdSideBySide
      ? mappingPreviewFigure(
        targetHdSource,
        t("mapping.captionHd", { label: leftLabel, scale: scaleSuffix }),
        "mapping-preview-hd",
        "fill"
      )
      : null;
    if (hdFigure) {
      const hdImage = hdFigure.querySelector("img");
      if (hdImage) {
        hdImage.classList.add("mapping-preview-hd-image");
        hdImage.draggable = false;
        const updateHdResolution = () => {
          if (hdImage.naturalWidth && hdImage.naturalHeight) {
            setMappingPreviewResolution(
              hdFigure,
              hdImage.naturalWidth,
              hdImage.naturalHeight
            );
          }
        };
        if (hdImage.complete) {
          updateHdResolution();
        } else {
          hdImage.addEventListener("load", updateHdResolution, { once: true });
        }
      }
      const hdCanvas = hdFigure.querySelector(".mapping-preview-canvas");
      if (hdCanvas) {
        hdCanvas.addEventListener("dblclick", () => {
          openStandaloneImagePopup(targetHdSource, `${leftLabel} HD`);
        });
      }
    }
    const leftFigure = mappingPreviewFigure(
      leftSource,
      leftDisplayLabel,
      "mapping-preview-low",
      "fill"
    );
    attachMappingTargetHdOverlay({
      leftFigure,
      leftLabel,
      targetHdInfo,
      targetHdSource,
      hdMode: activeHdMode,
    });
    const rightFigure = mappingPreviewFigure(
      rightSource,
      rightDisplayLabel,
      "mapping-preview-high",
      sourceFit.mode,
      {
        unmapped,
        unmappedText: isExternalOnly
          ? t("mapping.mappedBy", { names: externalNames })
          : t("mapping.unmapped"),
      }
    );
    let resourceBgImage = null;
    if (resourceBgSource && !unmapped) {
      resourceBgImage = document.createElement("img");
      resourceBgImage.className = "mapping-resource-bg-image";
      resourceBgImage.src = resourceBgSource;
      resourceBgImage.alt = "";
      resourceBgImage.draggable = false;
      resourceBgImage.setAttribute("aria-hidden", "true");
      rightFigure
        .querySelector(".mapping-preview-surface")
        .append(resourceBgImage);
    }
    const cropWindow = document.createElement("div");
    cropWindow.className = "mapping-cover-crop-window";
    cropWindow.hidden = true;
    cropWindow.setAttribute("aria-hidden", "true");
    const sourceBoundsWindow = document.createElement("div");
    sourceBoundsWindow.className = "mapping-source-bounds-window";
    sourceBoundsWindow.hidden = true;
    sourceBoundsWindow.setAttribute("aria-hidden", "true");
    rightFigure
      .querySelector(".mapping-preview-surface")
      .append(cropWindow, sourceBoundsWindow);
    rightFigure.classList.remove("is-processing");
    const currentPairKey = mappingPairKey(pair);
    const pendingPreview = persisted.pendingMapping;
    let isSamePair = currentPairKey === state.mappingPreviewPairKey;
    if (
      pendingPreview
      && (!pendingPreview.mappingName
        || pendingPreview.mappingName === state.mappingLoadedName)
      && pendingPreview.pairKey === currentPairKey
    ) {
      persisted.pendingMapping = null;
      state.mappingPreviewPairKey = currentPairKey;
      state.mappingPreviewZoomManual = Boolean(pendingPreview.zoomManual);
      if (state.mappingPreviewZoomManual && pendingPreview.zoom !== null) {
        setMappingPreviewZoom(pendingPreview.zoom);
      }
      state.mappingPreviewPanX =
        pendingPreview.panVersion === 2 && pendingPreview.panX !== null
          ? clamp01(pendingPreview.panX)
          : 0.5;
      state.mappingPreviewPanY =
        pendingPreview.panVersion === 2 && pendingPreview.panY !== null
          ? clamp01(pendingPreview.panY)
          : 0.5;
      state.mappingPreviewBounds = { width: 0, height: 0 };
      isSamePair = true;
    } else if (!isSamePair) {
      state.mappingPreviewPairKey = currentPairKey;
      state.mappingPreviewZoomManual = false;
      state.mappingPreviewPanX = 0.5;
      state.mappingPreviewPanY = 0.5;
      state.mappingPreviewBounds = { width: 0, height: 0 };
    }
    const viewport = document.createElement("div");
    viewport.className = "mapping-comparison-viewport";
    const comparison = document.createElement("div");
    comparison.className = "mapping-comparison side-by-side";
    const stage = document.createElement("div");
    stage.className = "mapping-comparison-stage";
    const divider = document.createElement("span");
    divider.className = "mapping-comparison-divider";
    divider.setAttribute("aria-hidden", "true");
    let hdDivider = null;
    if (hdFigure) {
      hdDivider = document.createElement("span");
      hdDivider.className = "mapping-comparison-divider";
      hdDivider.setAttribute("aria-hidden", "true");
      stage.append(hdFigure, hdDivider, leftFigure, divider, rightFigure);
    } else {
      stage.append(leftFigure, divider, rightFigure);
    }
    const { scrollX, spacerX, scrollY, spacerY } = createDualPaneScrollbars();
    comparison.append(stage, scrollY, scrollX);
    viewport.append(comparison);

    const dualSync = attachDualPaneSync({
      stage,
      extraLeftPane: hdFigure?.querySelector(".mapping-preview-canvas") || null,
      extraLeftSurface: hdFigure?.querySelector(".mapping-preview-surface") || null,
      extraLeftDivider: hdDivider,
      leftPane: leftFigure.querySelector(".mapping-preview-canvas"),
      rightPane: rightFigure.querySelector(".mapping-preview-canvas"),
      leftSurface: leftFigure.querySelector(".mapping-preview-surface"),
      rightSurface: rightFigure.querySelector(".mapping-preview-surface"),
      divider,
      scrollX,
      spacerX,
      scrollY,
      spacerY,
      getPan: () => ({
        x: state.mappingPreviewPanX,
        y: state.mappingPreviewPanY,
      }),
      setPan: (x, y) => {
        state.mappingPreviewPanX = x;
        state.mappingPreviewPanY = y;
        scheduleViewStateSave();
      },
      onCtrlWheel: (event) => {
        event.preventDefault();
        const currentPercent = Math.round(Number(state.mappingPreviewZoom) || 100);
        let nextZoom = currentPercent;
        if (event.deltaY < 0) {
          nextZoom = MAPPING_PREVIEW_ZOOM_WHEEL_LEVELS.find((p) => p > currentPercent)
            ?? MAPPING_PREVIEW_ZOOM_WHEEL_LEVELS[MAPPING_PREVIEW_ZOOM_WHEEL_LEVELS.length - 1];
        } else {
          for (let i = MAPPING_PREVIEW_ZOOM_WHEEL_LEVELS.length - 1; i >= 0; i -= 1) {
            if (MAPPING_PREVIEW_ZOOM_WHEEL_LEVELS[i] < currentPercent) {
              nextZoom = MAPPING_PREVIEW_ZOOM_WHEEL_LEVELS[i];
              break;
            }
          }
          if (nextZoom === currentPercent) {
            nextZoom = MAPPING_PREVIEW_ZOOM_WHEEL_LEVELS[0];
          }
        }
        state.mappingPreviewZoomManual = true;
        setMappingPreviewZoom(nextZoom);
        state.mappingPreviewFit?.();
        scheduleViewStateSave();
      },
    });

    const footer = document.createElement("div");
    footer.className = "mapping-comparison-footer";
    const captions = document.createElement("div");
    captions.className = "mapping-comparison-captions";
    if (hdFigure) {
      captions.classList.add("is-triple");
      captions.append(
        hdFigure._captionElement,
        leftFigure._captionElement,
        rightFigure._captionElement
      );
    } else {
      const footerDivider = document.createElement("span");
      footerDivider.className = "mapping-comparison-divider";
      footerDivider.setAttribute("aria-hidden", "true");
      captions.append(
        leftFigure._captionElement,
        rightFigure._captionElement,
        footerDivider
      );
    }
    const note = document.createElement("div");
    note.className = "mapping-scale-note";
    note.hidden = true;
    footer.append(captions, note);

    const cropOverlay = {
      pair,
      stage,
      window: cropWindow,
      sourceBoundsWindow,
      resourceBgImage,
      flagPortTargetFrameRect: null,
    };
    elements.mappingPreviewStage.append(viewport, footer);
    fitMappingSideBySidePreview(
      viewport,
      comparison,
      dualSync,
      note,
      leftFigure,
      rightFigure,
      sourceFit,
      isSamePair,
      unmapped ? null : cropOverlay,
      Boolean(hdFigure)
    );
    if (!unmapped) {
      if (isFlagPort && typeof defPairingApiUrl === "function") {
        const mappingName = state.mappingLoadedName || state.selectedMappingName || "";
        const docFlagPort = state.mappingData?.documentProcess?.flagport;
        const pairFlagPort = pair?.process?.flagport;
        const mergedOptions = {
          ...(docFlagPort && typeof docFlagPort === "object" ? docFlagPort : {}),
          ...(pairFlagPort && typeof pairFlagPort === "object" ? pairFlagPort : {}),
        };
        const cacheKey = [
          mappingName,
          pair.leftId,
          pair.leftFrameIndex,
          pair.rightId,
          pair.rightFrameIndex,
          JSON.stringify(mergedOptions),
        ].join(":");
        const loadFlagPortPreview = async () => {
          let payload = state.flagPortPreviewCache?.get(cacheKey);
          if (!payload) {
            const url = defPairingApiUrl("/mapping/def-pairing/api/flagport-preview", {
              mapping: mappingName,
            });
            const response = await fetch(url, {
              method: "POST",
              headers: { "Content-Type": "application/json" },
              body: JSON.stringify({
                leftId: pair.leftId,
                leftFrame: pair.leftFrameIndex,
                rightId: pair.rightId,
                rightFrame: pair.rightFrameIndex,
                options: mergedOptions,
              }),
            });
            if (!response.ok) return null;
            payload = await response.json().catch(() => null);
            if (!payload || payload.ok === false) return null;
            if (state.flagPortPreviewCache) {
              if (state.flagPortPreviewCache.size >= 64) {
                const oldest = state.flagPortPreviewCache.keys().next().value;
                if (oldest !== undefined) state.flagPortPreviewCache.delete(oldest);
              }
              state.flagPortPreviewCache.set(cacheKey, payload);
            }
          }
          return payload;
        };
        void loadFlagPortPreview().then((payload) => {
          if (!payload || renderToken !== state.mappingPreviewRenderToken) {
            return;
          }
          if (state.mappingPreviewFlagPortComposed && payload.composedDataUrl) {
            const leftSurface = leftFigure.querySelector(".mapping-preview-surface");
            if (leftSurface) {
              const composedImg = document.createElement("img");
              composedImg.className = "mapping-flagport-composed-overlay";
              composedImg.src = payload.composedDataUrl;
              composedImg.alt = `${leftLabel} FlagPort`;
              composedImg.draggable = false;
              if (hasTargetHd && activeHdMode === "hd") {
                composedImg.style.opacity = "0";
              } else if (hasTargetHd && activeHdMode === "split") {
                const pct = Math.min(100, Math.max(0, Number(persisted.mappingPreviewSplitPercent ?? 50)));
                composedImg.style.clipPath = `inset(0 ${100 - pct}% 0 0)`;
              }
              const hdImg = leftSurface.querySelector(".mapping-preview-hd-image");
              if (hdImg) {
                leftSurface.insertBefore(composedImg, hdImg);
              } else {
                leftSurface.append(composedImg);
              }
            }
          }
          if (state.mappingPreviewFlagPortMask && payload.maskOverlayDataUrl) {
            const rightSurface = rightFigure.querySelector(".mapping-preview-surface");
            if (rightSurface) {
              const baseRightImg = rightSurface.querySelector("img");
              const maskImg = document.createElement("img");
              maskImg.className = "mapping-flagport-mask-overlay";
              if (baseRightImg?.dataset?.fit) {
                maskImg.dataset.fit = baseRightImg.dataset.fit;
              }
              if (baseRightImg?.classList?.contains("is-flipped-x")) {
                maskImg.classList.add("is-flipped-x");
              }
              maskImg.src = payload.maskOverlayDataUrl;
              maskImg.alt = `${rightLabel} FlagPort mask`;
              maskImg.draggable = false;
              const cropWin = rightSurface.querySelector(".mapping-cover-crop-window");
              if (cropWin) {
                rightSurface.insertBefore(maskImg, cropWin);
              } else {
                rightSurface.append(maskImg);
              }
            }
          }
          if (cropOverlay) {
            cropOverlay.flagPortTargetFrameRect =
              !payload.metrics?.fallbackToGuide
                ? (payload.metrics?.targetFrameRect || null)
                : null;
          }
          state.mappingPreviewFit?.();
          if (payload.metrics && elements.mappingPreviewProcess) {
            const m = payload.metrics;
            const summary = m.fallbackToGuide
              ? t("mapping.flagportFallbackWarn")
              : t("mapping.flagportMetricsLine", {
                iou: (Number(m.alignmentIou || 0) * 100).toFixed(1),
                scale: Number(m.guideScale || 1).toFixed(2),
                placement: m.effectivePlacement === "iou"
                  ? t("mapping.flagportPlacementIou")
                  : t("mapping.flagportPlacementBounds"),
                flagPx: Number(m.flagPixels || 0),
                shadowPx: Number(m.shadowPixels || 0),
                fillPx: Number(m.filledPixels || 0),
              });
            elements.mappingPreviewProcess.textContent = elements.mappingPreviewProcess.textContent
              ? `${summary} | ${elements.mappingPreviewProcess.textContent}`
              : summary;
          }
        });
      } else if (isH3Shadow && typeof defPairingApiUrl === "function") {
        const mappingName = state.mappingLoadedName || state.selectedMappingName || "";
        const explicitCrop = mappingExplicitCrop(pair?.process, true);
        const trimVal = !explicitCrop ? resolveEffectiveTrimThreshold(pair) : null;
        const fitVal = String(
          pair?.process?.fit || state.mappingData?.documentProcess?.fit || "ASPECT_FIT"
        ).trim() || "ASPECT_FIT";
        const reqPayload = {
          leftId: pair.leftId,
          leftFrame: pair.leftFrameIndex,
          rightId: pair.rightId,
          rightFrame: pair.rightFrameIndex,
          shadowMode: effectiveShadowMode,
          flipX: pair?.process?.flipX === true,
          fit: fitVal,
          ...(effectiveBg ? { background: effectiveBg } : {}),
          ...(explicitCrop ? { crop: explicitCrop } : {}),
          ...(trimVal !== null ? { trim: trimVal } : {}),
          previewScale: 4,
        };
        const cacheKey = `${mappingName}:${JSON.stringify(reqPayload)}`;
        const loadH3ShadowPreview = async () => {
          let payload = state.h3ShadowPreviewCache?.get(cacheKey);
          if (!payload) {
            const url = defPairingApiUrl("/mapping/def-pairing/api/h3shadow-preview", {
              mapping: mappingName,
            });
            const response = await fetch(url, {
              method: "POST",
              headers: { "Content-Type": "application/json" },
              body: JSON.stringify(reqPayload),
            });
            if (!response.ok) return null;
            payload = await response.json().catch(() => null);
            if (!payload || payload.ok === false) return null;
            if (state.h3ShadowPreviewCache) {
              if (state.h3ShadowPreviewCache.size >= 64) {
                const oldest = state.h3ShadowPreviewCache.keys().next().value;
                if (oldest !== undefined) state.h3ShadowPreviewCache.delete(oldest);
              }
              state.h3ShadowPreviewCache.set(cacheKey, payload);
            }
          }
          return payload;
        };
        void loadH3ShadowPreview().then((payload) => {
          if (!payload || renderToken !== state.mappingPreviewRenderToken) {
            return;
          }
          const leftSurface = leftFigure.querySelector(".mapping-preview-surface");
          const applyLeftOverlayStyle = (el) => {
            if (hasTargetHd && activeHdMode === "hd") {
              el.style.opacity = "0";
            } else if (hasTargetHd && activeHdMode === "split") {
              const pct = Math.min(100, Math.max(0, Number(persisted.mappingPreviewSplitPercent ?? 50)));
              el.style.clipPath = `inset(0 ${100 - pct}% 0 0)`;
            }
          };
          if (leftSurface) {
            const hdImg = leftSurface.querySelector(".mapping-preview-hd-image");
            if (state.mappingPreviewH3ShadowComposed && payload.composedDataUrl) {
              const composedImg = document.createElement("img");
              composedImg.className = "mapping-h3shadow-composed-overlay";
              composedImg.src = payload.composedDataUrl;
              composedImg.alt = `${leftLabel} H3 shadow`;
              composedImg.draggable = false;
              applyLeftOverlayStyle(composedImg);
              leftSurface.classList.add("has-algorithm-preview");
              if (hdImg) {
                leftSurface.insertBefore(composedImg, hdImg);
              } else {
                leftSurface.append(composedImg);
              }
            }
            if (state.mappingPreviewH3ShadowOverlay && payload.shadowOverlayDataUrl) {
              const diagImg = document.createElement("img");
              diagImg.className = "mapping-h3shadow-diagnostic-overlay";
              diagImg.src = payload.shadowOverlayDataUrl;
              diagImg.alt = `${leftLabel} H3 shadow mask`;
              diagImg.draggable = false;
              applyLeftOverlayStyle(diagImg);
              if (hdImg) {
                leftSurface.insertBefore(diagImg, hdImg);
              } else {
                leftSurface.append(diagImg);
              }
            }
          }
          if (payload.metrics && elements.mappingPreviewProcess) {
            const m = payload.metrics;
            const eff = String(m.effectiveMode || "none");
            const modeLabel = eff === "projected"
              ? t("mapping.h3ShadowModeProjected")
              : eff === "guide"
                ? t("mapping.h3ShadowModeGuide")
                : eff === "source"
                  ? t("mapping.h3ShadowModeSource")
                  : t("mapping.h3ShadowModeNone");
            const summary = eff === "projected" && m.fitValid
              ? t("mapping.h3ShadowMetricsLineIou", {
                mode: modeLabel,
                iou: (Number(m.iou || 0) * 100).toFixed(1),
                guidePx: Number(m.guideShadowPixels || 0),
                outPx: Number(m.outputShadowPixels || 0),
              })
              : t("mapping.h3ShadowMetricsLine", {
                mode: modeLabel,
                guidePx: Number(m.guideShadowPixels || 0),
                outPx: Number(m.outputShadowPixels || 0),
              });
            elements.mappingPreviewProcess.textContent = elements.mappingPreviewProcess.textContent
              ? `${summary} | ${elements.mappingPreviewProcess.textContent}`
              : summary;
          }
        });
      } else if (hasCompositePreview && state.mappingPreviewComposite) {
        const mappingName = state.mappingLoadedName || state.selectedMappingName || "";
        const loadCleanBgPayload = async () => {
          if (!usesCleanTargetBg || typeof defPairingApiUrl !== "function") {
            return null;
          }
          const cacheKey = `${mappingName}:${pair.leftId}:${pair.leftFrameIndex}`;
          let payload = state.cleanBgPreviewCache?.get(cacheKey);
          if (!payload) {
            const url = defPairingApiUrl("/mapping/def-pairing/api/clean-background-preview", {
              mapping: mappingName,
            });
            const response = await fetch(url, {
              method: "POST",
              headers: { "Content-Type": "application/json" },
              body: JSON.stringify({
                leftId: pair.leftId,
                leftFrame: pair.leftFrameIndex,
              }),
            });
            if (!response.ok) return null;
            payload = await response.json().catch(() => null);
            if (!payload || payload.ok === false) return null;
            if (state.cleanBgPreviewCache) {
              if (state.cleanBgPreviewCache.size >= 64) {
                const oldest = state.cleanBgPreviewCache.keys().next().value;
                if (oldest !== undefined) state.cleanBgPreviewCache.delete(oldest);
              }
              state.cleanBgPreviewCache.set(cacheKey, payload);
            }
          }
          return payload;
        };
        const renderCompositeOverlay = async () => {
          const [targetImgEl, sourceImgEl, cleanBgPayload, resBgImgEl] = await Promise.all([
            loadPreviewImageElement(leftSource),
            loadPreviewImageElement(rightSource),
            loadCleanBgPayload(),
            resourceBgSource ? loadPreviewImageElement(resourceBgSource) : Promise.resolve(null),
          ]);
          if (renderToken !== state.mappingPreviewRenderToken) {
            return;
          }
          const cleanBgImgEl = cleanBgPayload?.cleanBackgroundDataUrl
            ? await loadPreviewImageElement(cleanBgPayload.cleanBackgroundDataUrl)
            : null;
          if (renderToken !== state.mappingPreviewRenderToken) {
            return;
          }
          if (!targetImgEl || !sourceImgEl) {
            return;
          }
          const smooth = elements.mappingPreviewStage?.dataset?.previewRendering === "smooth";
          const compositeCanvas = buildCompositePreviewCanvas({
            targetWidth: targetImgEl.naturalWidth,
            targetHeight: targetImgEl.naturalHeight,
            sourceImg: sourceImgEl,
            bgImg: cleanBgImgEl || resBgImgEl,
            bgIsCleanTarget: Boolean(cleanBgImgEl),
            pair,
            placements: effectivePlacements,
            smooth,
          });
          if (!compositeCanvas) {
            return;
          }
          compositeCanvas.className = "mapping-composite-preview-overlay";
          compositeCanvas.setAttribute("aria-hidden", "true");
          if (hasTargetHd && activeHdMode === "hd") {
            compositeCanvas.style.opacity = "0";
          } else if (hasTargetHd && activeHdMode === "split") {
            const pct = Math.min(100, Math.max(0, Number(persisted.mappingPreviewSplitPercent ?? 50)));
            compositeCanvas.style.clipPath = `inset(0 ${100 - pct}% 0 0)`;
          }
          const leftSurface = leftFigure.querySelector(".mapping-preview-surface");
          if (leftSurface) {
            leftSurface.classList.add("has-algorithm-preview");
            const hdImg = leftSurface.querySelector(".mapping-preview-hd-image");
            if (hdImg) {
              leftSurface.insertBefore(compositeCanvas, hdImg);
            } else {
              leftSurface.append(compositeCanvas);
            }
          }
          if (cleanBgPayload?.metrics && elements.mappingPreviewProcess) {
            const m = cleanBgPayload.metrics;
            const summary = t("mapping.cleanBgMetricsLine", {
              frames: Number(m.candidateFrames || 1),
              inpainted: Number(m.inpaintedPixels || 0),
            });
            elements.mappingPreviewProcess.textContent = elements.mappingPreviewProcess.textContent
              ? `${summary} | ${elements.mappingPreviewProcess.textContent}`
              : summary;
          }
        };
        void renderCompositeOverlay();
      }
    }
    elements.mappingPreviewTitle.textContent =
      `${leftLabel} -> ${rightDisplayLabel}`;
    elements.mappingPreviewDetail.textContent = isExternalOnly
      ? t("mapping.detailExternal", {
        names: externalNames,
        mapping: state.mappingData.mappingName || "",
      })
      : unmapped
        ? t("mapping.detailUnmapped", {
          mapping: state.mappingData.mappingName || "",
        })
        : external
          ? t("mapping.detailConflict", {
            names: externalNames,
            mode: mappingModeLabel(pair),
            mapping: state.mappingData.mappingName || "",
          })
          : t("mapping.detailNormal", {
            mode: mappingModeLabel(pair),
            mapping: state.mappingData.mappingName || "",
            revision: state.mappingData.maskRevision || 0,
          });
    const process = isExternalOnly
      ? t("mapping.processExternal", {
        source: external.source || external.sourceName || "-",
        names: externalNames,
      })
      : unmapped
        ? t("mapping.unmapped")
        : pair.process && Object.keys(pair.process).length
          ? Object.entries(pair.process)
            .map(([key, value]) => (
              `${key}=`
              + (value && typeof value === "object"
                ? JSON.stringify(value)
                : value)
            ))
            .join(", ")
          : t("mapping.processNone");
    elements.mappingPreviewProcess.textContent = process;
  }


  const _origSyncHd = syncMappingHdModeButtons;
  const _origRender = renderMappingPreview;

  async function render() {
    await _origRender();
    onControlsUpdated?.();
    onMetaUpdated?.();
  }

  return {
    renderMappingPreview: render,
    mappingPreviewFit,
    setMappingPreviewZoom,
    normalizeMappingPreviewZoom,
    disconnectMappingPreviewObserver,
    MAPPING_PREVIEW_ZOOM_MIN,
    MAPPING_PREVIEW_ZOOM_MAX,
    clearImageCache() {
      for (const entry of state.mappingPreviewImageCache.values()) {
        if (entry.url && entry.url.startsWith("blob:")) {
          URL.revokeObjectURL(entry.url);
        }
      }
      state.mappingPreviewImageCache.clear();
      state.flagPortPreviewCache?.clear();
      state.h3ShadowPreviewCache?.clear();
      state.cleanBgPreviewCache?.clear();
    },
  };
}
