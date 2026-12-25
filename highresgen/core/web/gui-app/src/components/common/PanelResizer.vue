<script setup>
import { computed, ref } from "vue";

const props = defineProps({
  ariaLabel: { type: String, default: "" },
  resizerClass: { type: String, default: "" },
  orientation: { type: String, default: "vertical" },
  title: { type: String, default: "" },
});

const emit = defineEmits(["drag-start", "drag-move", "drag-end", "keyboard-step", "reset"]);
const dragging = ref(false);
const isHorizontal = computed(() => props.orientation === "horizontal");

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
  if (isHorizontal.value) {
    if (event.key !== "ArrowUp" && event.key !== "ArrowDown") return;
    event.preventDefault();
    emit("keyboard-step", event.key === "ArrowUp" ? 24 : -24);
    return;
  }
  if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") return;
  event.preventDefault();
  emit("keyboard-step", event.key === "ArrowRight" ? 24 : -24);
}
</script>

<template>
  <div
    :class="[isHorizontal ? 'row-resizer' : 'column-resizer', resizerClass, { dragging }]"
    role="separator"
    :aria-label="ariaLabel"
    :aria-orientation="isHorizontal ? 'horizontal' : 'vertical'"
    :title="title || undefined"
    tabindex="0"
    @pointerdown="onPointerDown"
    @pointermove="onPointerMove"
    @pointerup="onPointerUp"
    @pointercancel="onPointerUp"
    @dblclick="emit('reset')"
    @keydown="onKeyDown"
  />
</template>
