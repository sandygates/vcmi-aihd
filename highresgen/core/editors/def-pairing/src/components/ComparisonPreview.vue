<script setup>
import {
  computed,
  nextTick,
  onBeforeUnmount,
  onMounted,
  ref,
  watch,
} from "vue";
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
  guiTarget: {
    type: Object,
    default: null,
  },
  guiSource: {
    type: Object,
    default: null,
  },
  guiRevision: {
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
const leftWell = ref(null);
const diffCanvas = ref(null);
const sourceFit = ref("contain");
const showCutout = ref(false);
const showEdges = ref(false);
const targetBox = ref({ width: 0, height: 0 });
const targetNaturalSize = ref({ width: 0, height: 0 });
const sourceNaturalSize = ref({ width: 0, height: 0 });
let resizeObserver = null;

const sourceFitModes = [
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

const previewLeft = computed(() => {
  if (props.leftItem) {
    return {
      ...props.leftItem,
      source: "pairing",
    };
  }
  if (!props.guiTarget?.set || !props.guiTarget.previewCount) {
    return null;
  }
  return {
    id: `gui-target-${props.guiRevision}`,
    name: props.guiTarget.resourceName,
    previewCount: props.guiTarget.previewCount,
    sourceFrameCount: props.guiTarget.sourceFrameCount,
    animation: props.guiTarget.animation,
    source: "gui",
  };
});

const previewRight = computed(() => {
  if (props.rightItem) {
    return {
      ...props.rightItem,
      source: "pairing",
    };
  }
  if (!props.guiSource?.set || !props.guiSource.previewCount) {
    return null;
  }
  return {
    id: `gui-source-${props.guiRevision}`,
    name: props.guiSource.resourceName,
    previewCount: props.guiSource.previewCount,
    sourceFrameCount: props.guiSource.sourceFrameCount,
    animation: props.guiSource.animation,
    source: "gui",
  };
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
  if (previewLeft.value.source === "gui") {
    const previewIndex =
      displayLeftFrame.value % (previewLeft.value.previewCount || 1);
    return `api/gui-preview/target/${previewIndex}?v=${props.guiRevision}`;
  }
  return frameUrl(
    "left",
    previewLeft.value.id,
    displayLeftFrame.value,
    props.cacheKey
  );
});

const rightSource = computed(() => {
  if (!previewRight.value) {
    return "";
  }
  if (previewRight.value.source === "gui") {
    const previewIndex =
      displayRightFrame.value % (previewRight.value.previewCount || 1);
    return `api/gui-preview/source/${previewIndex}?v=${props.guiRevision}`;
  }
  if (showCutout.value && hasCutout.value) {
    return cutoutUrl(
      "right",
      previewRight.value.id,
      displayRightFrame.value,
      props.cacheKey
    );
  }
  return frameUrl(
    "right",
    previewRight.value.id,
    displayRightFrame.value,
    props.cacheKey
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
    "right",
    previewRight.value.id,
    displayRightFrame.value,
    props.cacheKey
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

const showCoverCrop = computed(() => {
  return Boolean(
    showSourceFitControls.value
      && sourceFit.value === "cover"
      && targetBox.value.width
      && targetBox.value.height
  );
});

const targetBoxStyle = computed(() => ({
  width: targetBox.value.width ? `${targetBox.value.width}px` : "100%",
  height: targetBox.value.height ? `${targetBox.value.height}px` : "100%",
}));

const sourcePreviewBoxStyle = computed(() => {
  if (
    !showCoverCrop.value
    || !targetBox.value.width
    || !targetBox.value.height
  ) {
    return targetBoxStyle.value;
  }

  if (sourceAspect.value > targetAspect.value) {
    return {
      width: `${targetBox.value.height * sourceAspect.value}px`,
      height: `${targetBox.value.height}px`,
    };
  }
  return {
    width: `${targetBox.value.width}px`,
    height: `${targetBox.value.width / sourceAspect.value}px`,
  };
});

const cropWindowStyle = computed(() => ({
  width: targetBox.value.width ? `${targetBox.value.width}px` : "100%",
  height: targetBox.value.height ? `${targetBox.value.height}px` : "100%",
}));

function updateTargetBox() {
  const well = leftWell.value;
  const image = leftImage.value;
  if (
    !well
    || !image?.naturalWidth
    || !image?.naturalHeight
    || !well.clientWidth
    || !well.clientHeight
  ) {
    targetBox.value = { width: 0, height: 0 };
    return;
  }
  const scale = Math.min(
    well.clientWidth / image.naturalWidth,
    well.clientHeight / image.naturalHeight
  );
  targetBox.value = {
    width: Math.max(1, Math.floor(image.naturalWidth * scale)),
    height: Math.max(1, Math.floor(image.naturalHeight * scale)),
  };
}

function handleTargetLoad() {
  syncNaturalSizes();
  updateTargetBox();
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
    localStorage.setItem("defPairing.sourceFit", fit);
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
      updateTargetBox();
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
    updateTargetBox();
    updateDiff();
  });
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
    const savedFit = localStorage.getItem("defPairing.sourceFit");
    if (sourceFitModes.some((option) => option.value === savedFit)) {
      sourceFit.value = savedFit;
    }
  } catch {
    // Keep the default fit mode.
  }
  resizeObserver = new ResizeObserver(updateTargetBox);
  if (leftWell.value) {
    resizeObserver.observe(leftWell.value);
  }
  void nextTick(() => {
    syncNaturalSizes();
    updateTargetBox();
    updateDiff();
  });
});

onBeforeUnmount(() => {
  resizeObserver?.disconnect();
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
            :disabled="!pair"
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
        <div ref="leftWell" class="image-well screenshot-well">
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
        <div class="image-well screenshot-well">
          <div
            v-if="rightSource"
            class="target-preview-box source-preview-box"
            :style="sourcePreviewBoxStyle"
          >
            <img
              ref="rightImage"
              class="source-preview-image source-fit-image"
              :data-fit="sourceFit"
              :src="rightSource"
              alt=""
              @load="handleSourceLoad"
            >
            <img
              v-if="edgeSource"
              class="cutout-edge-image source-fit-image"
              :src="edgeSource"
              :data-fit="sourceFit"
              alt=""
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
