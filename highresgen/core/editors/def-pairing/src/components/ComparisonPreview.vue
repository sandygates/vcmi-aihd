<script setup>
import {
  computed,
  nextTick,
  onBeforeUnmount,
  onMounted,
  ref,
  watch,
} from "vue";
import { LocateFixed } from "@lucide/vue";
import { cutoutEdgeUrl, cutoutUrl, frameUrl } from "../lib/api";

const props = defineProps({
  leftItem: {
    type: Object,
    default: null,
  },
  rightItem: {
    type: Object,
    default: null,
  },
  pair: {
    type: Object,
    default: null,
  },
  leftFrame: {
    type: Number,
    default: 0,
  },
  rightFrame: {
    type: Number,
    default: 0,
  },
  cacheKey: {
    type: Number,
    default: 0,
  },
});

const emit = defineEmits(["cutout-mode"]);

const mode = ref("side");
const leftImage = ref(null);
const rightImage = ref(null);
const diffCanvas = ref(null);
const sourceFit = ref("original");
const zoom = ref(100);
const showCutout = ref(false);
const showEdges = ref(false);
const targetNaturalSize = ref({ width: 0, height: 0 });
const sourceNaturalSize = ref({ width: 0, height: 0 });
const leftPan = ref({ x: 0, y: 0 });
const rightPan = ref({ x: 0, y: 0 });
const overlayPan = ref({ x: 0, y: 0 });
const panningSide = ref("");
let panState = null;

const sourceFitModes = [
  {
    value: "original",
    label: "原始",
    title: "按原始像素尺寸显示，不缩放",
  },
  {
    value: "contain",
    label: "填充适配",
    title: "Aspect Fit：等比缩放至能放入目标矩形内的最大图片，不裁剪",
  },
  {
    value: "fill",
    label: "拉伸",
    title: "Stretch：忽略原始宽高比，强制缩放到指定宽高",
  },
  {
    value: "cover",
    label: "裁剪适配",
    title: "Cover：等比缩放覆盖目标区域，再居中裁剪至精确尺寸",
  },
];

const cutoutModes = [
  { value: "none", label: "不抠图" },
  { value: "auto", label: "自动抠图" },
  { value: "manual", label: "手工抠图" },
];

const hasFixedProcess = computed(() => {
  const algorithm = props.pair?.process?.algorithm;
  return typeof algorithm === "string" && algorithm.startsWith("special.");
});

const previewLeft = computed(() => {
  return props.leftItem
    ? {
      ...props.leftItem,
      source: "pairing",
    }
    : null;
});

const previewRight = computed(() => {
  return props.rightItem
    ? {
      ...props.rightItem,
      source: "pairing",
    }
    : null;
});

const leftFrameCount = computed(() => {
  return previewLeft.value?.sourceFrameCount
    || previewLeft.value?.previewCount
    || 0;
});

const rightFrameCount = computed(() => {
  return previewRight.value?.sourceFrameCount
    || previewRight.value?.previewCount
    || 0;
});

const displayLeftFrame = computed(() => {
  const count = previewLeft.value?.sourceFrameCount
    || previewLeft.value?.previewCount
    || 0;
  return count > 0
    ? Math.max(0, Math.min(count - 1, Number(props.leftFrame || 0)))
    : 0;
});

const displayRightFrame = computed(() => {
  const count = previewRight.value?.sourceFrameCount
    || previewRight.value?.previewCount
    || 0;
  return count > 0
    ? Math.max(0, Math.min(count - 1, Number(props.rightFrame || 0)))
    : 0;
});

const leftSource = computed(() => {
  if (!previewLeft.value) {
    return "";
  }
  return frameUrl(
    "left",
    previewLeft.value,
    displayLeftFrame.value,
  );
});

const rightSource = computed(() => {
  if (!previewRight.value) {
    return "";
  }
  if (showCutout.value && hasCutout.value) {
    return cutoutUrl(
      previewRight.value,
      displayRightFrame.value,
    );
  }
  return frameUrl(
    "right",
    previewRight.value,
    displayRightFrame.value,
  );
});

const hasCutout = computed(() => {
  return Boolean(
    props.pair?.hasCutout
      && previewRight.value?.source === "pairing"
      && Number(props.pair.rightId) === Number(previewRight.value.id)
      && Number(props.pair.rightFrameIndex) === displayRightFrame.value
  );
});

const edgeSource = computed(() => {
  if (!showEdges.value || !hasCutout.value || !previewRight.value) {
    return "";
  }
  return cutoutEdgeUrl(
    previewRight.value,
    displayRightFrame.value,
  );
});

const targetAspect = computed(() => {
  return targetNaturalSize.value.width && targetNaturalSize.value.height
    ? targetNaturalSize.value.width / targetNaturalSize.value.height
    : 0;
});

const sourceAspect = computed(() => {
  return sourceNaturalSize.value.width && sourceNaturalSize.value.height
    ? sourceNaturalSize.value.width / sourceNaturalSize.value.height
    : 0;
});

const aspectRatiosMatch = computed(() => {
  if (!targetAspect.value || !sourceAspect.value) {
    return false;
  }
  return Math.abs(targetAspect.value / sourceAspect.value - 1) < 0.002;
});

const showSourceFitControls = computed(() => {
  return Boolean(
    previewRight.value
      && targetAspect.value
      && sourceAspect.value
      && !aspectRatiosMatch.value
  );
});

const previewScale = computed(() => {
  const percent = Math.min(400, Math.max(25, Number(zoom.value) || 100));
  return percent / 100;
});

const targetDisplaySize = computed(() => ({
  width: targetNaturalSize.value.width * previewScale.value,
  height: targetNaturalSize.value.height * previewScale.value,
}));

const sourceOriginalDisplaySize = computed(() => ({
  width: sourceNaturalSize.value.width * previewScale.value,
  height: sourceNaturalSize.value.height * previewScale.value,
}));

const effectiveSourceFit = computed(() => {
  if (!showSourceFitControls.value) {
    return "original";
  }
  return sourceFitModes.some((option) => option.value === sourceFit.value)
    ? sourceFit.value
    : "original";
});

const showCoverCrop = computed(() => {
  return Boolean(
    showSourceFitControls.value
      && effectiveSourceFit.value === "cover"
      && targetDisplaySize.value.width
      && targetDisplaySize.value.height
  );
});

function displayStyle(size) {
  return {
    width: `${Math.max(1, Number(size?.width) || 1)}px`,
    height: `${Math.max(1, Number(size?.height) || 1)}px`,
  };
}

function activePan(side) {
  if (mode.value === "overlay") {
    return overlayPan.value;
  }
  return side === "left" ? leftPan.value : rightPan.value;
}

function positionedBoxStyle(size, side) {
  const pan = activePan(side);
  return {
    ...displayStyle(size),
    "--pan-x": `${pan.x}px`,
    "--pan-y": `${pan.y}px`,
  };
}

const targetBoxStyle = computed(() => {
  return positionedBoxStyle(targetDisplaySize.value, "left");
});

const sourceDisplaySize = computed(() => {
  const fit = effectiveSourceFit.value;
  if (fit === "original") {
    return sourceOriginalDisplaySize.value;
  }
  const target = targetDisplaySize.value;
  if (
    fit === "cover"
    && showCoverCrop.value
    && sourceAspect.value > 0
  ) {
    if (sourceAspect.value > targetAspect.value) {
      return {
        width: target.height * sourceAspect.value,
        height: target.height,
      };
    }
    return {
      width: target.width,
      height: target.width / sourceAspect.value,
    };
  }
  return target;
});

const sourcePreviewBoxStyle = computed(() => {
  return positionedBoxStyle(sourceDisplaySize.value, "right");
});

const cropWindowStyle = computed(() => {
  return displayStyle(targetDisplaySize.value);
});

function setActivePan(side, next) {
  if (mode.value === "overlay") {
    overlayPan.value = next;
  } else if (side === "left") {
    leftPan.value = next;
  } else {
    rightPan.value = next;
  }
}

function clamp(value, minimum, maximum) {
  return Math.min(maximum, Math.max(minimum, value));
}

function startPan(side, event) {
  if (event.pointerType === "mouse" && event.button !== 0) {
    return;
  }
  const well = event.currentTarget;
  const box = well?.querySelector(".target-preview-box");
  if (!well || !box) {
    return;
  }
  event.preventDefault();
  const startPanOffset = { ...activePan(side) };
  panState = {
    side,
    well,
    box,
    pointerId: event.pointerId,
    startX: event.clientX,
    startY: event.clientY,
    startPan: startPanOffset,
    startRect: box.getBoundingClientRect(),
  };
  panningSide.value = side;
  well.setPointerCapture?.(event.pointerId);
}

function movePan(event) {
  if (!panState || event.pointerId !== panState.pointerId) {
    return;
  }
  event.preventDefault();
  const wellRect = panState.well.getBoundingClientRect();
  const startRect = panState.startRect;
  const visibleX = Math.min(24, startRect.width / 2);
  const visibleY = Math.min(24, startRect.height / 2);
  const minShiftX = wellRect.left + visibleX - startRect.right;
  const maxShiftX = wellRect.right - visibleX - startRect.left;
  const minShiftY = wellRect.top + visibleY - startRect.bottom;
  const maxShiftY = wellRect.bottom - visibleY - startRect.top;
  const rawShiftX = event.clientX - panState.startX;
  const rawShiftY = event.clientY - panState.startY;
  setActivePan(panState.side, {
    x: panState.startPan.x + clamp(rawShiftX, minShiftX, maxShiftX),
    y: panState.startPan.y + clamp(rawShiftY, minShiftY, maxShiftY),
  });
}

function stopPan(event) {
  if (
    !panState
    || (event?.pointerId !== undefined && event.pointerId !== panState.pointerId)
  ) {
    return;
  }
  const { well, pointerId } = panState;
  panState = null;
  panningSide.value = "";
  if (well.hasPointerCapture?.(pointerId)) {
    well.releasePointerCapture(pointerId);
  }
}

function resetPan() {
  stopPan();
  leftPan.value = { x: 0, y: 0 };
  rightPan.value = { x: 0, y: 0 };
  overlayPan.value = { x: 0, y: 0 };
}

function handleTargetLoad() {
  syncNaturalSizes();
  void updateDiff();
}

function handleSourceLoad() {
  syncNaturalSizes();
  void updateDiff();
}

function syncNaturalSizes() {
  if (leftImage.value?.naturalWidth && leftImage.value?.naturalHeight) {
    targetNaturalSize.value = {
      width: leftImage.value.naturalWidth,
      height: leftImage.value.naturalHeight,
    };
  }
  if (rightImage.value?.naturalWidth && rightImage.value?.naturalHeight) {
    sourceNaturalSize.value = {
      width: rightImage.value.naturalWidth,
      height: rightImage.value.naturalHeight,
    };
  }
}

function selectSourceFit(fit) {
  sourceFit.value = fit;
  try {
    localStorage.setItem("defPairing.sourceFitV2", fit);
  } catch {
    // The selected fit remains active when storage is unavailable.
  }
}

function selectCutoutMode(mode) {
  if (props.pair) {
    emit("cutout-mode", mode);
  }
}

function drawContained(context, image, size) {
  if (!image?.complete || !image.naturalWidth || !image.naturalHeight) {
    return false;
  }
  const scale = Math.min(
    size / image.naturalWidth,
    size / image.naturalHeight
  );
  const width = image.naturalWidth * scale;
  const height = image.naturalHeight * scale;
  context.drawImage(
    image,
    (size - width) / 2,
    (size - height) / 2,
    width,
    height
  );
  return true;
}

function updateDiff() {
  if (mode.value !== "diff" || !diffCanvas.value) {
    return;
  }
  const size = diffCanvas.value.width;
  const context = diffCanvas.value.getContext("2d", {
    willReadFrequently: true,
  });
  context.clearRect(0, 0, size, size);
  context.fillStyle = "#12171d";
  context.fillRect(0, 0, size, size);

  const leftCanvas = document.createElement("canvas");
  const rightCanvas = document.createElement("canvas");
  leftCanvas.width = size;
  leftCanvas.height = size;
  rightCanvas.width = size;
  rightCanvas.height = size;
  const leftContext = leftCanvas.getContext("2d", {
    willReadFrequently: true,
  });
  const rightContext = rightCanvas.getContext("2d", {
    willReadFrequently: true,
  });
  if (
    !drawContained(leftContext, leftImage.value, size)
    || !drawContained(rightContext, rightImage.value, size)
  ) {
    return;
  }

  const leftPixels = leftContext.getImageData(0, 0, size, size);
  const rightPixels = rightContext.getImageData(0, 0, size, size);
  const output = context.createImageData(size, size);
  for (let index = 0; index < output.data.length; index += 4) {
    const red = Math.abs(leftPixels.data[index] - rightPixels.data[index]);
    const green = Math.abs(
      leftPixels.data[index + 1] - rightPixels.data[index + 1]
    );
    const blue = Math.abs(
      leftPixels.data[index + 2] - rightPixels.data[index + 2]
    );
    const alpha = Math.max(
      leftPixels.data[index + 3],
      rightPixels.data[index + 3]
    );
    const difference = Math.min(
      255,
      Math.round((red + green + blue) / 3 * 1.8)
    );
    output.data[index] = 255;
    output.data[index + 1] = Math.max(70, 255 - difference);
    output.data[index + 2] = Math.max(
      30,
      120 - Math.round(difference / 2)
    );
    output.data[index + 3] = alpha;
  }
  context.putImageData(output, 0, 0);
}

function selectMode(nextMode) {
  mode.value = nextMode;
  void nextTick(updateDiff);
}

watch(
  () => [previewLeft.value?.id, previewRight.value?.id],
  () => {
    targetNaturalSize.value = { width: 0, height: 0 };
    sourceNaturalSize.value = { width: 0, height: 0 };
    void nextTick(() => {
      syncNaturalSizes();
      updateDiff();
    });
  }
);

watch([mode, displayLeftFrame, displayRightFrame], () => {
  void nextTick(updateDiff);
});

watch([leftSource, rightSource], () => {
  void nextTick(() => {
    syncNaturalSizes();
    updateDiff();
  });
});

watch(zoom, (value) => {
  try {
    localStorage.setItem("defPairing.previewZoomV2", String(value));
  } catch {
    // The zoom remains active when storage is unavailable.
  }
});

watch(
  () => [
    props.pair?.leftId,
    props.pair?.leftFrameIndex,
    props.pair?.rightId,
    props.pair?.rightFrameIndex,
  ],
  () => {
    if (!hasCutout.value) {
      showCutout.value = false;
      showEdges.value = false;
    }
  }
);

watch(hasCutout, (available) => {
  if (!available) {
    showCutout.value = false;
    showEdges.value = false;
  }
});

onMounted(() => {
  try {
    const savedFit = localStorage.getItem("defPairing.sourceFitV2");
    if (sourceFitModes.some((option) => option.value === savedFit)) {
      sourceFit.value = savedFit;
    }
    const storedZoom = localStorage.getItem("defPairing.previewZoomV2");
    const savedZoom = storedZoom === null ? Number.NaN : Number(storedZoom);
    if (Number.isFinite(savedZoom)) {
      zoom.value = Math.min(400, Math.max(25, Math.round(savedZoom)));
    }
  } catch {
    // Keep the default fit mode and zoom.
  }
  void nextTick(() => {
    syncNaturalSizes();
    updateDiff();
  });
});

onBeforeUnmount(() => {
  stopPan();
});
</script>

<template>
  <div class="preview-content">
    <div class="wire-heading preview-wire-heading">
      <strong>对比</strong>
      <div class="preview-top-actions">
        <div class="segmented preview-control-group">
          <button
            v-for="option in [
              ['side', '并排'],
              ['overlay', '叠加'],
              ['diff', '差分'],
            ]"
            :key="option[0]"
            type="button"
            :class="{ 'is-active': mode === option[0] }"
            @click="selectMode(option[0])"
          >
            {{ option[1] }}
          </button>
        </div>
        <label
          v-if="mode !== 'diff'"
          class="preview-zoom-control preview-control-group"
          title="对比图缩放比例"
        >
          <span>Zoom</span>
          <input
            v-model.number="zoom"
            type="range"
            min="25"
            max="400"
            step="25"
            aria-label="对比图缩放比例"
          >
          <output>{{ zoom }}%</output>
        </label>
        <button
          v-if="mode !== 'diff'"
          class="preview-position-reset preview-control-group"
          type="button"
          title="恢复对比图默认位置"
          @click="resetPan"
        >
          <LocateFixed />
          复位位置
        </button>
        <div
          v-if="showSourceFitControls && mode !== 'diff'"
          class="source-fit-toolbar preview-control-group"
          role="group"
          aria-label="source 图片适配方式"
        >
          <button
            v-for="option in sourceFitModes"
            :key="option.value"
            type="button"
            :class="{ 'is-active': sourceFit === option.value }"
            :title="option.title"
            @click="selectSourceFit(option.value)"
          >
            {{ option.label }}
          </button>
        </div>
        <div
          class="segmented preview-control-group"
          role="group"
          aria-label="抠图方式"
        >
          <button
            v-for="option in cutoutModes"
            :key="option.value"
            type="button"
            :disabled="!pair || hasFixedProcess"
            :class="{ 'is-active': (pair?.cutoutMode || 'none') === option.value }"
            @click="selectCutoutMode(option.value)"
          >
            {{ option.label }}
          </button>
        </div>
      </div>
    </div>

    <div v-if="hasCutout" class="preview-image-toolbar">
      <span class="preview-image-status">抠图文件可用</span>
      <button
        class="preview-image-toggle"
        :class="{ 'is-active': showCutout }"
        type="button"
        :aria-pressed="showCutout"
        @click="showCutout = !showCutout"
      >
        抠图结果
      </button>
      <button
        class="preview-image-toggle"
        :class="{ 'is-active': showEdges }"
        type="button"
        :aria-pressed="showEdges"
        @click="showEdges = !showEdges"
      >
        显示边缘
      </button>
    </div>

    <div class="comparison-stage screenshot-stage" :data-mode="mode">
      <div class="comparison-side screenshot-side">
        <div class="comparison-label image-caption">
          <span class="caption-kind">target.pic</span>
          <span class="caption-name">{{ previewLeft?.name || "未选择" }}</span>
          <span class="caption-meta">
            frame {{ leftFrameCount ? displayLeftFrame + 1 : 0 }} / {{ leftFrameCount }}
          </span>
          <span
            v-if="targetNaturalSize.width && targetNaturalSize.height"
            class="caption-meta"
          >
            {{ targetNaturalSize.width }} x {{ targetNaturalSize.height }}
          </span>
        </div>
        <div
          class="image-well screenshot-well"
          :class="{ 'is-panning': panningSide === 'left' }"
          title="按住拖动图片位置"
          @pointerdown="startPan('left', $event)"
          @pointermove="movePan"
          @pointerup="stopPan"
          @pointercancel="stopPan"
          @lostpointercapture="stopPan"
          @dragstart.prevent
        >
          <div
            v-if="leftSource"
            class="target-preview-box"
            :style="targetBoxStyle"
          >
            <img
              ref="leftImage"
              class="target-preview-image"
              :src="leftSource"
              alt=""
              draggable="false"
              @load="handleTargetLoad"
            >
          </div>
        </div>
      </div>

      <div class="comparison-side screenshot-side">
        <div class="comparison-label image-caption">
          <span class="caption-kind">source.pic</span>
          <span class="caption-name">{{ previewRight?.name || "未选择" }}</span>
          <span class="caption-meta">
            frame {{ rightFrameCount ? displayRightFrame + 1 : 0 }} / {{ rightFrameCount }}
          </span>
          <span
            v-if="sourceNaturalSize.width && sourceNaturalSize.height"
            class="caption-meta"
          >
            {{ sourceNaturalSize.width }} x {{ sourceNaturalSize.height }}
          </span>
        </div>
        <div
          class="image-well screenshot-well"
          :class="{ 'is-panning': panningSide === 'right' }"
          title="按住拖动图片位置"
          @pointerdown="startPan('right', $event)"
          @pointermove="movePan"
          @pointerup="stopPan"
          @pointercancel="stopPan"
          @lostpointercapture="stopPan"
          @dragstart.prevent
        >
          <div
            v-if="rightSource"
            class="target-preview-box source-preview-box"
            :style="sourcePreviewBoxStyle"
          >
            <img
              ref="rightImage"
              class="source-preview-image source-fit-image"
              :data-fit="effectiveSourceFit"
              :src="rightSource"
              alt=""
              draggable="false"
              @load="handleSourceLoad"
            >
            <img
              v-if="edgeSource"
              class="cutout-edge-image source-fit-image"
              :src="edgeSource"
              :data-fit="effectiveSourceFit"
              alt=""
              draggable="false"
            >
            <div
              v-if="showCoverCrop"
              class="cover-crop-window"
              :style="cropWindowStyle"
              aria-hidden="true"
            />
          </div>
        </div>
      </div>

      <canvas
        ref="diffCanvas"
        v-show="mode === 'diff'"
        width="420"
        height="420"
      />

    </div>

  </div>
</template>
