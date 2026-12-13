<script setup>
import {
  computed,
  onBeforeUnmount,
  onMounted,
  ref,
} from "vue";
import { Link2, Plus, Search, WandSparkles } from "@lucide/vue";
import {
  frameLabel,
  framePairKey,
  frameThumbnailAtlasStyle,
  subscribeThumbnailAtlases,
} from "../lib/api";

const props = defineProps({
  leftItem: {
    type: Object,
    default: null,
  },
  rightById: {
    type: Map,
    required: true,
  },
  pairs: {
    type: Map,
    required: true,
  },
  selectedCandidateId: {
    type: Number,
    default: null,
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
});

const emit = defineEmits([
  "select-candidate",
  "bind",
  "add",
  "auto-map",
  "select-frame",
]);

const search = ref("");
const mappedFilter = ref("all");
const atlasVersion = ref(0);
let unsubscribeAtlases = null;

const assignedRightFrames = computed(() => {
  return new Set([...props.pairs.values()].map((pair) => {
    return framePairKey(pair.rightId, pair.rightFrameIndex);
  }));
});

const mappedRightIds = computed(() => {
  return new Set([...props.pairs.values()].map((pair) => pair.rightId));
});

function hasUnmappedFrames(item) {
  const frameCount = Math.max(1, Number(item?.sourceFrameCount || 1));
  for (let frame = 0; frame < frameCount; ++frame) {
    if (!assignedRightFrames.value.has(framePairKey(item.id, frame))) {
      return true;
    }
  }
  return false;
}

function frameCountFor(item) {
  return Math.max(1, Number(item?.sourceFrameCount || 1));
}

function isFrameMapped(item, frame) {
  return assignedRightFrames.value.has(framePairKey(item.id, frame));
}

function mappedFrameCount(item) {
  let count = 0;
  const frameCount = frameCountFor(item);
  for (let frame = 0; frame < frameCount; ++frame) {
    if (isFrameMapped(item, frame)) {
      count += 1;
    }
  }
  return count;
}

function visibleFrameIndices(item) {
  const frames = [];
  const frameCount = frameCountFor(item);
  for (let frame = 0; frame < frameCount; ++frame) {
    const mapped = isFrameMapped(item, frame);
    if (
      mappedFilter.value === "all"
      || (mappedFilter.value === "mapped" && mapped)
      || (mappedFilter.value === "unmapped" && !mapped)
    ) {
      frames.push(frame);
    }
  }
  return frames;
}

function frameRowsForCandidate(candidate) {
  return visibleFrameIndices(candidate.item);
}

function thumbnailStyle(item, frameIndex) {
  atlasVersion.value;
  return frameThumbnailAtlasStyle(
    "right",
    item,
    frameIndex,
    props.cacheKey,
  );
}

function selectMappedFilter(nextFilter) {
  mappedFilter.value = nextFilter;
  const item = props.rightById.get(props.selectedCandidateId);
  if (item) {
    const frames = visibleFrameIndices(item);
    if (frames.length) {
      emit("select-frame", { side: "right", frame: frames[0] });
    }
  }
}

const candidates = computed(() => {
  const result = new Map();
  for (const candidate of props.leftItem?.candidates || []) {
    const item = props.rightById.get(candidate.id);
    if (item) {
      result.set(candidate.id, {
        ...candidate,
        item,
      });
    }
  }
  for (const pair of props.pairs.values()) {
    const item = props.rightById.get(pair.rightId);
    if (item && !result.has(pair.rightId)) {
      result.set(pair.rightId, {
        id: pair.rightId,
        score: pair.score,
        item,
        leftId: pair.leftId,
      });
    }
  }
  return [...result.values()];
});

const filteredCandidates = computed(() => {
  const query = search.value.trim().toLocaleLowerCase();
  return candidates.value.filter((candidate) => {
    if (
      query
      && !candidate.item.name.toLocaleLowerCase().includes(query)
    ) {
      return false;
    }
    const mapped = mappedRightIds.value.has(candidate.id);
    if (mappedFilter.value === "mapped") {
      return mapped;
    }
    if (mappedFilter.value === "unmapped") {
      return hasUnmappedFrames(candidate.item);
    }
    return true;
  });
});

function selectFrame(candidate, frame) {
  emit("select-candidate", candidate.id);
  emit("select-frame", { side: "right", frame });
}

function selectCandidate(candidate) {
  emit("select-candidate", candidate.id);
  const frames = visibleFrameIndices(candidate.item);
  const frame = frames.find((frameIndex) => {
    return isFrameMapped(candidate.item, frameIndex);
  }) ?? frames[0];
  if (frame !== undefined) {
    emit("select-frame", { side: "right", frame });
  }
}

onMounted(() => {
  unsubscribeAtlases = subscribeThumbnailAtlases(() => {
    atlasVersion.value += 1;
  });
});

onBeforeUnmount(() => {
  unsubscribeAtlases?.();
});
</script>

<template>
  <section class="pane candidate-pane" aria-label="待选">
    <div class="wire-heading">
      <strong>待选</strong>
      <div class="wire-heading-actions">
        <button
          class="button button-secondary compact-button"
          type="button"
          :disabled="!leftItem"
          title="按当前文件、帧和相似度重新生成自动映射"
          @click="emit('auto-map')"
        >
          <WandSparkles />
          自动映射
        </button>
        <button
          class="button button-secondary compact-button"
          type="button"
          @click="emit('add')"
        >
          <Plus />
          添加
        </button>
        <button
          class="button button-secondary compact-button"
          type="button"
          :disabled="selectedCandidateId === null"
          @click="emit('bind', selectedCandidateId)"
        >
          <Link2 />
          绑定
        </button>
      </div>
    </div>

    <div class="mapping-toolbar candidate-toolbar">
      <label class="search-field">
        <Search />
        <input
          v-model="search"
          type="search"
          placeholder="path"
        >
      </label>
      <div class="segmented">
        <button
          v-for="option in [
            ['all', '全部'],
            ['unmapped', '未映射'],
            ['mapped', '已映射'],
          ]"
          :key="option[0]"
          type="button"
          :class="{ 'is-active': mappedFilter === option[0] }"
          @click="selectMappedFilter(option[0])"
        >
          {{ option[1] }}
        </button>
      </div>
    </div>

    <div class="candidate-table-wrap">
      <table class="candidate-sheet">
        <thead>
          <tr>
            <th class="path-column">path</th>
            <th class="frame-column">frame</th>
            <th class="pic-column">pic</th>
          </tr>
        </thead>
        <tbody>
          <template v-for="candidate in filteredCandidates" :key="candidate.id">
            <tr
              class="candidate-row"
              :class="{
                'is-active': candidate.id === selectedCandidateId,
                'is-low': candidate.score < lowConfidence,
              }"
              @click="selectCandidate(candidate)"
            >
              <td
                v-if="candidate.item.animation"
                class="path-cell"
              >
                <strong>{{ candidate.item.name }}</strong>
              </td>
              <td
                v-else
                class="path-cell"
                colspan="2"
              >
                <strong>{{ candidate.item.name }}</strong>
              </td>
              <td
                v-if="candidate.item.animation"
                class="frame-pic-cell"
                colspan="2"
              >
                <span class="frame-count-badge">
                  {{ mappedFrameCount(candidate.item) }}
                  / {{ frameCountFor(candidate.item) }}
                </span>
              </td>
              <td
                v-else
                class="pic-cell"
              />
            </tr>
            <tr
              v-for="frameIndex in frameRowsForCandidate(candidate)"
              :key="`${candidate.id}-frame-${frameIndex}`"
              :data-right-id="candidate.id"
              :data-frame-index="frameIndex"
              class="frame-row"
              :class="{
                'is-active': selectedFrame === frameIndex,
                'is-mapped': assignedRightFrames.has(
                  framePairKey(candidate.id, frameIndex)
                ),
              }"
              @click.stop="selectFrame(candidate, frameIndex)"
            >
              <td class="path-cell" />
              <td class="frame-cell">
                {{ frameLabel(candidate.item, frameIndex) }}
              </td>
              <td class="pic-cell">
                <span class="sheet-thumb tiny">
                  <span
                    class="atlas-thumb"
                    :style="thumbnailStyle(candidate.item, frameIndex)"
                  />
                </span>
              </td>
            </tr>
          </template>
          <tr v-if="filteredCandidates.length === 0">
            <td colspan="3" class="table-empty">没有匹配文件</td>
          </tr>
        </tbody>
      </table>
    </div>
  </section>
</template>
