<script setup>
import { computed } from "vue";
import {
  FileJson,
  Plus,
  Search,
  Unlink,
} from "@lucide/vue";
import {
  frameLabel,
  framePairKey,
  frameUrl,
  sourceLabel,
} from "../lib/api";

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
    required: true,
  },
  search: {
    type: String,
    required: true,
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

const saveStatusClass = computed(() => {
  return props.saveStatus?.kind
    ? `is-${props.saveStatus.kind}`
    : "";
});
const saveStatusTitle = computed(() => {
  return props.pairingsPath
    ? `保存至 ${props.pairingsPath}`
    : "保存当前配对";
});

function pairFor(leftId, leftFrame = props.selectedFrame) {
  return props.pairs.get(framePairKey(leftId, leftFrame)) || null;
}

function rightFor(leftId, leftFrame = props.selectedFrame) {
  const pair = pairFor(leftId, leftFrame);
  return pair ? props.rightById.get(pair.rightId) || null : null;
}

function isLowItem(leftId) {
  for (const pair of props.pairs.values()) {
    if (pair.leftId === leftId && pair.score < props.lowConfidence) {
      return true;
    }
  }
  return false;
}

function frameCountFor(item) {
  return Math.max(1, Number(item?.sourceFrameCount || 1));
}

function mappedFrameCount(item) {
  let count = 0;
  const frameCount = frameCountFor(item);
  for (let frame = 0; frame < frameCount; ++frame) {
    if (pairFor(item.id, frame)) {
      count += 1;
    }
  }
  return count;
}

function visibleFrameIndices(item) {
  const frames = [];
  const frameCount = frameCountFor(item);
  for (let frame = 0; frame < frameCount; ++frame) {
    const pair = pairFor(item.id, frame);
    if (
      props.filter === "all"
      || (props.filter === "unpaired" && !pair)
          || (props.filter === "mapped" && pair)
      || (
        props.filter === "low"
        && pair
        && pair.score < props.lowConfidence
      )
    ) {
      frames.push(frame);
    }
  }
  return frames;
}

function frameRowsForItem(item) {
  return item.id === props.selectedId ? visibleFrameIndices(item) : [];
}

const selectedPair = computed(() => pairFor(
  props.selectedId,
  props.selectedFrame
));
const selectedItem = computed(() => {
  return props.items.find((item) => item.id === props.selectedId) || null;
});
const unbindTitle = computed(() => {
  return selectedItem.value && selectedPair.value
    ? `解绑 ${selectedItem.value.name} 帧 ${props.selectedFrame + 1}`
    : "解绑选中的映射";
});

function clearSelected() {
  if (props.selectedId !== null && selectedPair.value) {
    emit("clear", {
      leftId: props.selectedId,
      leftFrame: props.selectedFrame,
    });
  }
}

</script>

<template>
  <section class="pane mapping-pane" aria-label="映射">
    <div class="wire-heading">
      <strong>映射</strong>
      <div class="wire-heading-actions">
        <span
          class="save-status inline-save-status"
          :class="saveStatusClass"
          :title="saveStatusTitle"
        >
          {{ saveStatus?.text || "未保存" }}
        </span>
        <button
          class="button button-secondary compact-button"
          type="button"
          title="直接编辑映射配置 JSON"
          @click="emit('edit-config')"
        >
          <FileJson />
          JSON
        </button>
        <button
          class="button button-secondary compact-button"
          type="button"
          :disabled="allCount === 0"
          @click="emit('add')"
        >
          <Plus />
          添加
        </button>
        <button
          class="button button-secondary compact-button"
          type="button"
          :title="unbindTitle"
          :disabled="!selectedPair"
          @click="clearSelected"
        >
          <Unlink />
          解绑
        </button>
      </div>
    </div>

    <div class="mapping-toolbar">
      <label class="search-field">
        <Search />
        <input
          :value="search"
          type="search"
          placeholder="path"
          @input="emit('update:search', $event.target.value)"
        >
      </label>
      <div class="segmented">
        <button
          v-for="option in [
            ['all', '全部'],
            ['unpaired', '未映射'],
            ['mapped', '已映射'],
          ]"
          :key="option[0]"
          type="button"
          :class="{ 'is-active': filter === option[0] }"
          @click="emit('update:filter', option[0])"
        >
          {{ option[1] }}
        </button>
      </div>
    </div>

    <div class="sheet-wrap">
      <table class="pairing-sheet">
        <thead>
          <tr>
            <th class="path-column">path</th>
            <th class="frame-column">frame</th>
            <th class="pic-column">pic</th>
            <th class="source-column">source</th>
          </tr>
        </thead>
        <tbody>
          <template v-for="item in items" :key="item.id">
            <tr
              class="pair-row"
              :data-left-id="item.id"
              :class="{
                'is-active': item.id === selectedId,
                'is-low': isLowItem(item.id),
              }"
              @click="emit('select', item.id)"
            >
              <td
                v-if="item.animation"
                class="path-cell"
              >
                <strong>{{ item.name }}</strong>
              </td>
              <td
                v-else
                class="path-cell"
                colspan="2"
              >
                <strong>{{ item.name }}</strong>
              </td>
              <td
                v-if="item.animation"
                class="frame-pic-cell"
                colspan="2"
              >
                <span class="frame-count-badge">
                  {{ mappedFrameCount(item) }}
                  / {{ frameCountFor(item) }}
                </span>
              </td>
              <td
                v-else
                class="pic-cell"
              />
              <td class="source-cell" />
            </tr>

            <tr
              v-for="frameIndex in frameRowsForItem(item)"
              :key="`${item.id}-frame-${frameIndex}`"
              :data-left-id="item.id"
              :data-frame-index="frameIndex"
              class="frame-row"
              :class="{ 'is-active': selectedFrame === frameIndex }"
              @click.stop="emit('select-frame', {
                side: 'left',
                frame: frameIndex,
              })"
            >
              <td class="path-cell" />
              <td class="frame-cell">
                {{ frameLabel(item, frameIndex) }}
              </td>
              <td class="pic-cell">
                <span class="sheet-thumb tiny">
                  <img
                    :src="frameUrl('left', item.id, frameIndex, cacheKey)"
                    alt=""
                    loading="lazy"
                  >
                </span>
              </td>
              <td class="source-cell frame-source-cell">
                <template v-if="
                  rightFor(item.id, frameIndex)
                  && pairFor(item.id, frameIndex).rightFrameIndex
                    < rightFor(item.id, frameIndex).sourceFrameCount
                ">
                  <div class="source-summary">
                    <span class="sheet-thumb tiny">
                      <img
                        :src="frameUrl(
                          'right',
                          rightFor(item.id, frameIndex).id,
                          pairFor(item.id, frameIndex).rightFrameIndex,
                          cacheKey
                        )"
                        alt=""
                        loading="lazy"
                      >
                    </span>
                    <span class="source-copy">
                      <strong>
                        {{ sourceLabel(
                          rightFor(item.id, frameIndex),
                          pairFor(item.id, frameIndex).rightFrameIndex
                        ) }}
                      </strong>
                    </span>
                  </div>
                </template>
                <span v-else class="nested-frame-label">-</span>
              </td>
            </tr>
          </template>
        </tbody>
      </table>
    </div>
  </section>
</template>
