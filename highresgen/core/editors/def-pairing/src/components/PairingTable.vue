<script setup>
import {
  nextTick,
  onBeforeUnmount,
  onMounted,
  ref,
  watch,
} from "vue";
import {
  getThumbnailAtlasObjectUrl,
  subscribeThumbnailAtlases,
} from "../lib/api";
import "../shared/MappingPanel.js";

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
});

const emit = defineEmits([
  "select",
  "update:filter",
  "update:search",
  "add",
  "edit-config",
  "clear",
  "select-frame",
]);

const panel = ref(null);
let unsubscribeAtlases = null;

function createFrameImageResolver() {
  return (kind, item, frameIndex) => {
    const side = kind === "source" ? "right" : "left";
    return getThumbnailAtlasObjectUrl(
      side,
      item,
      props.cacheKey
    );
  };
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
    selectedId: props.selectedId,
    selectedFrame: props.selectedFrame,
    filter: props.filter || "mapped",
    search: props.search || "",
    lowConfidence: props.lowConfidence,
    cacheKey: props.cacheKey,
    showFilters: true,
    showSearch: true,
    showActions: true,
    expandSelectedOnly: true,
    saveStatus: props.saveStatus,
    pairingsPath: props.pairingsPath,
  });
}

onMounted(() => {
  void nextTick(() => {
    panel.value?.setFrameImageResolver(createFrameImageResolver());
    syncPanel();
  });
  unsubscribeAtlases = subscribeThumbnailAtlases(() => {
    panel.value?.refresh();
  });
});

onBeforeUnmount(() => {
  unsubscribeAtlases?.();
});

watch(
  () => [
    props.items,
    props.rightById,
    props.pairs,
    props.selectedId,
    props.selectedFrame,
    props.filter,
    props.search,
    props.lowConfidence,
    props.cacheKey,
    props.saveStatus,
    props.pairingsPath,
  ],
  syncPanel,
  { deep: true }
);
</script>

<template>
  <mapping-panel
    ref="panel"
    class="mapping-panel-host"
    @select="emit('select', $event.detail.id)"
    @select-frame="emit('select-frame', $event.detail)"
    @filter-change="emit('update:filter', $event.detail.filter)"
    @search-change="emit('update:search', $event.detail.search)"
    @add="emit('add')"
    @edit-config="emit('edit-config')"
    @clear="emit('clear', $event.detail)"
  />
</template>
