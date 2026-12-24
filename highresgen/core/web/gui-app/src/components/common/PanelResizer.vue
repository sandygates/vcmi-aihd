<script setup>
import { ref } from "vue";

const props = defineProps({
  ariaLabel: { type: String, default: "" },
  resizerClass: { type: String, default: "" },
});

const emit = defineEmits(["drag-start", "drag-move", "drag-end", "keyboard-step"]);
const dragging = ref(false);

function onPointerDown(event) {
  if (event.button !== 0) return;
  event.preventDefault();
  dragging.value = true;
  event.currentTarget.setPointerCapture(event.pointerId);
  emit("drag-start", event);
}

function onPointerMove(event) {
  if (!dragging.value) return;
  emit("drag-move", event);
}

function onPointerUp(event) {
  if (!dragging.value) return;
  dragging.value = false;
  if (event.currentTarget.hasPointerCapture?.(event.pointerId)) {
    event.currentTarget.releasePointerCapture(event.pointerId);
  }
  emit("drag-end", event);
}

function onKeyDown(event) {
  if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") return;
  event.preventDefault();
  emit("keyboard-step", event.key === "ArrowRight" ? 24 : -24);
}
</script>

<template>
  <div
    class="column-resizer"
    :class="[resizerClass, { dragging }]"
    role="separator"
    :aria-label="ariaLabel"
    aria-orientation="vertical"
    tabindex="0"
    @pointerdown="onPointerDown"
    @pointermove="onPointerMove"
    @pointerup="onPointerUp"
    @pointercancel="onPointerUp"
    @keydown="onKeyDown"
  />
</template>
