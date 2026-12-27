<script setup>
import {
  nextTick,
  onMounted,
  ref,
  watch,
} from "vue";
import {
  useDefPairingApi,
} from "../lib/api";
import "../shared/MappingPanel.js";

const api = useDefPairingApi();

const props = defineProps({
  items: {
    type: Array,
    required: true,
  },
  allCount: {
    type: Number,
    required: true,
  },
  rightById: {
    type: Map,
    required: true,
  },
  pairs: {
    type: Map,
    required: true,
  },
  externalPairs: {
    type: Map,
    default: () => new Map(),
  },
  animations: {
    type: Map,
    default: () => new Map(),
  },
  selectedId: {
    type: Number,
    default: null,
  },
  filter: {
    type: String,
    default: "mapped",
  },
  search: {
    type: String,
    default: "",
  },
  deduplicateFrames: {
    type: Boolean,
    default: false,
  },
  lowConfidence: {
    type: Number,
    required: true,
  },
  cacheKey: {
    type: Number,
    default: 0,
  },
  selectedFrame: {
    type: Number,
    default: 0,
  },
  saveStatus: {
    type: Object,
    default: () => ({ kind: "", text: "" }),
  },
  pairingsPath: {
    type: String,
    default: "",
  },
  copiedConfig: {
    type: Object,
    default: null,
  },
});

const emit = defineEmits([
  "select",
  "update:filter",
  "update:search",
  "update:deduplicate-frames",
  "add",
  "paste-config",
  "multi-select-change",
  "edit-config",
  "open-animation",
  "open-main",
  "clear",
  "select-frame",
]);

const panel = ref(null);

function createFrameImageResolver() {
  return (kind, item) => api.frameThumbnailAtlasUrl(item);
}

function syncPanel() {
  const element = panel.value;
  if (!element) {
    return;
  }
  element.setData({
    items: props.items,
    rightById: props.rightById,
    pairs: props.pairs,
    externalPairs: props.externalPairs,
    animations: props.animations,
    selectedId: props.selectedId,
    selectedFrame: props.selectedFrame,
    filter: props.filter || "mapped",
    search: props.search || "",
    deduplicateFrames: Boolean(props.deduplicateFrames),
    lowConfidence: props.lowConfidence,
    cacheKey: props.cacheKey,
    showFilters: true,
    showSearch: true,
    showActions: true,
    enableMultiSelect: true,
    copiedConfig: props.copiedConfig,
    saveStatus: props.saveStatus,
    pairingsPath: props.pairingsPath,
  });
}

onMounted(() => {
  void nextTick(() => {
    panel.value?.setFrameImageResolver(createFrameImageResolver());
    syncPanel();
  });
});

watch(
  () => [
    props.items,
    props.rightById,
    props.pairs,
    props.externalPairs,
    props.animations,
    props.selectedId,
    props.selectedFrame,
    props.filter,
    props.search,
    props.deduplicateFrames,
    props.lowConfidence,
    props.cacheKey,
    props.saveStatus,
    props.pairingsPath,
    props.copiedConfig,
  ],
  syncPanel
);

function onSelect(event) {
  if (!event.detail?.fromFrame) {
    emit("select", event.detail.id);
  }
}

function revealSelectedFrame() {
  return Boolean(panel.value?.revealSelected?.());
}

defineExpose({
  syncPanel,
  revealSelectedFrame,
});
</script>

<template>
  <mapping-panel
    ref="panel"
    class="mapping-panel-host"
    @select="onSelect"
    @select-frame="emit('select-frame', $event.detail)"
    @filter-change="emit('update:filter', $event.detail.filter)"
    @search-change="emit('update:search', $event.detail.search)"
    @dedupe-change="emit('update:deduplicate-frames', Boolean($event.detail.deduplicateFrames))"
    @add="emit('add')"
    @paste-config="emit('paste-config', $event.detail)"
    @multi-select-change="emit('multi-select-change', $event.detail)"
    @edit-config="emit('edit-config')"
    @open-animation="emit('open-animation', $event.detail)"
    @row-dblclick="emit('open-main', $event.detail)"
    @clear="emit('clear', $event.detail)"
  />
</template>
