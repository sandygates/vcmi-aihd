<script setup>
import { nextTick, onBeforeUnmount, onMounted, ref, watch } from "vue";

const props = defineProps({
  open: { type: Boolean, default: false },
  x: { type: Number, default: 0 },
  y: { type: Number, default: 0 },
  items: { type: Array, default: () => [] },
});

const emit = defineEmits(["close", "select"]);
const menuRef = ref(null);
const posStyle = ref({ left: "8px", top: "8px" });

async function updatePosition() {
  if (!props.open) return;
  posStyle.value = { left: `${props.x}px`, top: `${props.y}px` };
  await nextTick();
  const el = menuRef.value;
  if (!el) return;
  const rect = el.getBoundingClientRect();
  const left = Math.max(8, Math.min(props.x, window.innerWidth - rect.width - 8));
  const top = Math.max(8, Math.min(props.y, window.innerHeight - rect.height - 8));
  posStyle.value = { left: `${left}px`, top: `${top}px` };
}

watch(() => [props.open, props.x, props.y, props.items.length], () => {
  void updatePosition();
});

function onDocumentPointerDown(event) {
  if (!props.open) return;
  if (menuRef.value && !menuRef.value.contains(event.target)) {
    emit("close");
  }
}

function onDocumentKeyDown(event) {
  if (props.open && event.key === "Escape") {
    event.preventDefault();
    emit("close");
  }
}

onMounted(() => {
  document.addEventListener("pointerdown", onDocumentPointerDown, true);
  document.addEventListener("keydown", onDocumentKeyDown);
});

onBeforeUnmount(() => {
  document.removeEventListener("pointerdown", onDocumentPointerDown, true);
  document.removeEventListener("keydown", onDocumentKeyDown);
});

function handleClick(item) {
  if (item.disabled) return;
  emit("close");
  if (typeof item.action === "function") {
    void item.action();
  }
  emit("select", item);
}
</script>

<template>
  <div
    v-if="open"
    ref="menuRef"
    class="context-menu"
    :style="posStyle"
    role="menu"
  >
    <template v-for="(item, idx) in items" :key="item.key || idx">
      <span v-if="item.type === 'separator'" class="menu-separator" />
      <span v-else-if="item.type === 'label'" class="menu-group-label">{{ item.label }}</span>
      <button
        v-else
        type="button"
        :class="{ 'danger-text': item.danger, 'is-active': item.active }"
        :disabled="Boolean(item.disabled)"
        :title="item.title || undefined"
        :aria-pressed="item.active !== undefined ? String(Boolean(item.active)) : undefined"
        @click="handleClick(item)"
      >
        {{ item.label }}
      </button>
    </template>
  </div>
</template>
