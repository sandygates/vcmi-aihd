<script setup>
import { computed, onBeforeUnmount, onMounted, reactive, watch } from "vue";
import { ExternalLink, RotateCcw, SlidersHorizontal, X } from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import {
  showTemporaryNotice,
  studioState,
} from "../../stores/studioStore.js";
import {
  assignProcessingProfileForTarget,
  refreshProcessingProfiles,
  saveProcessingProfile,
} from "../../stores/artworkStore.js";
import { switchToTabId } from "../../stores/shellTabsStore.js";

const target = computed(() => studioState.processingTarget);
const isOpen = computed(() => Boolean(target.value));
const isPlan = computed(() => target.value?.kind === "plan");
const profiles = computed(() => studioState.processingProfiles || []);

const form = reactive({
  loading: false,
  saving: false,
  error: "",
  // "__inherit__" (or "__none__" for plan), "__new__", or an existing profile name
  selectedMode: "__inherit__",
  newProfileName: "",
  editExistingParams: false,
  quantMode: "source",
  quantBits: 8,
  denoiseEnabled: true,
  denoiseRadius: 2,
  denoiseSpatialSigma: 1.8,
  denoiseColorSigma: 18.0,
});

function populateFieldsFromConfig(proc) {
  if (proc && typeof proc === "object") {
    const q = proc.quantization || {};
    const d = proc.denoise || {};
    form.quantMode = ["source", "fixed", "none"].includes(q.mode) ? q.mode : "source";
    form.quantBits = Math.min(8, Math.max(1, Math.round(Number(q.bits) || 8)));
    form.denoiseEnabled = Boolean(d.enabled);
    form.denoiseRadius = Math.min(8, Math.max(0, Math.round(Number(d.radius ?? 2))));
    form.denoiseSpatialSigma = Number.isFinite(Number(d.spatialSigma)) && Number(d.spatialSigma) > 0
      ? Number(d.spatialSigma)
      : 1.8;
    form.denoiseColorSigma = Number.isFinite(Number(d.colorSigma)) && Number(d.colorSigma) > 0
      ? Number(d.colorSigma)
      : 18.0;
  } else {
    form.quantMode = "source";
    form.quantBits = 8;
    form.denoiseEnabled = true;
    form.denoiseRadius = 2;
    form.denoiseSpatialSigma = 1.8;
    form.denoiseColorSigma = 18.0;
  }
}

function summarizeConfig(proc) {
  if (!proc) return t("processing.summaryClean");
  const q = proc.quantization || {};
  const d = proc.denoise || {};
  const qPart = q.mode === "none"
    ? t("processing.summaryQuantNone")
    : q.mode === "fixed"
      ? t("processing.summaryQuantFixed", { bits: q.bits || 8 })
      : t("processing.summaryQuantSource", { bits: q.bits || 8 });
  const dPart = d.enabled
    ? t("processing.summaryDenoiseOn", { radius: d.radius ?? 2 })
    : t("processing.summaryDenoiseOff");
  return `${qPart} / ${dPart}`;
}

const modalTitle = computed(() => {
  const cur = target.value;
  if (!cur || cur.kind === "plan") return t("processing.title");
  if (cur.kind === "folder") return t("processing.titleFolder", { name: cur.name });
  if (cur.count > 1) return t("processing.titleBatch", { count: cur.count });
  return t("processing.titleResource", { name: cur.label });
});

const inheritedSummaryText = computed(() => {
  const cur = target.value;
  if (!cur || cur.kind === "plan") return "";
  const detail = summarizeConfig(cur.inheritedProcessing);
  if (cur.inheritedSourceKind === "folder") {
    return t("processing.inheritFromFolder", {
      name: cur.inheritedSourceName,
      detail,
    });
  }
  if (cur.inheritedSourceKind === "plan") {
    return t("processing.inheritFromPlanNamed", {
      profile: cur.inheritedProfileName || "processing",
      detail,
    });
  }
  return t("processing.inheritFromDefault", { detail });
});

const selectedProfile = computed(() => {
  if (form.selectedMode === "__inherit__" || form.selectedMode === "__new__") {
    return null;
  }
  return profiles.value.find(
    (p) => p.name.toLocaleLowerCase() === form.selectedMode.toLocaleLowerCase()
  ) || null;
});

const fieldsEditable = computed(() => (
  form.selectedMode === "__new__"
  || (Boolean(selectedProfile.value) && form.editExistingParams)
));

const activePathDisplay = computed(() => {
  if (selectedProfile.value?.path) return selectedProfile.value.path;
  if (form.selectedMode === "__new__" && studioState.processingDirectory) {
    const stem = form.newProfileName.trim() || "<name>";
    return `${studioState.processingDirectory}\\${stem}.json`;
  }
  return studioState.processingDirectory || "";
});

async function hydrateForTarget(cur) {
  form.error = "";
  form.newProfileName = "";
  form.editExistingParams = false;
  if (!cur) return;

  form.loading = true;
  try {
    await refreshProcessingProfiles();
  } catch {
    // Use already cached profiles from bootstrap.
  } finally {
    form.loading = false;
  }

  if (cur.kind === "plan") {
    const def = profiles.value.find((p) => p.isDefault) || null;
    form.selectedMode = def ? def.name : "__inherit__";
    populateFieldsFromConfig(def);
    return;
  }

  if (cur.currentProfileName) {
    form.selectedMode = cur.currentProfileName;
    const match = profiles.value.find(
      (p) => p.name.toLocaleLowerCase() === cur.currentProfileName.toLocaleLowerCase()
    );
    populateFieldsFromConfig(match || cur.currentProcessing);
  } else {
    form.selectedMode = "__inherit__";
    populateFieldsFromConfig(cur.inheritedProcessing || null);
  }
}

function onModeChange() {
  form.error = "";
  form.editExistingParams = false;
  if (selectedProfile.value) {
    populateFieldsFromConfig(selectedProfile.value);
  } else if (form.selectedMode === "__new__") {
    populateFieldsFromConfig(target.value?.inheritedProcessing || null);
  }
}

function applyPresetClassic() {
  if (selectedProfile.value) form.editExistingParams = true;
  form.quantMode = "source";
  form.quantBits = 8;
  form.denoiseEnabled = true;
  form.denoiseRadius = 2;
  form.denoiseSpatialSigma = 1.8;
  form.denoiseColorSigma = 18.0;
}

function applyPresetClean() {
  if (selectedProfile.value) form.editExistingParams = true;
  form.quantMode = "none";
  form.quantBits = 8;
  form.denoiseEnabled = false;
}

function currentPayload() {
  const spatial = Math.round(Math.max(0.05, Number(form.denoiseSpatialSigma) || 1.8) * 100) / 100;
  const color = Math.round(Math.max(0.5, Number(form.denoiseColorSigma) || 18.0) * 100) / 100;
  return {
    quantization: {
      mode: form.quantMode,
      bits: Math.min(8, Math.max(1, Math.round(Number(form.quantBits) || 8))),
    },
    denoise: {
      enabled: Boolean(form.denoiseEnabled),
      radius: Math.min(8, Math.max(0, Math.round(Number(form.denoiseRadius ?? 2)))),
      spatialSigma: spatial,
      colorSigma: color,
    },
  };
}

function closeModal() {
  if (form.saving) return;
  studioState.processingTarget = null;
}

function openInProcessingTab() {
  studioState.processingTarget = null;
  switchToTabId("processing");
}

async function save() {
  const cur = target.value;
  if (!cur || form.saving) return;
  form.saving = true;
  form.error = "";
  try {
    const isNew = form.selectedMode === "__new__";
    const chosenName = isNew ? form.newProfileName.trim() : form.selectedMode;
    if (isNew && !chosenName) {
      form.error = t("processing.nameRequired");
      form.saving = false;
      return;
    }

    if (cur.kind === "plan") {
      if (form.selectedMode === "__inherit__") {
        const currentDef = profiles.value.find((p) => p.isDefault);
        if (currentDef) {
          await saveProcessingProfile({
            name: currentDef.name,
            isDefault: false,
            quantization: currentDef.quantization,
            denoise: currentDef.denoise,
          });
        }
        showTemporaryNotice(t("processing.clearedPlanDefaultNotice"));
      } else {
        const cfg = (isNew || form.editExistingParams)
          ? currentPayload()
          : {
              quantization: selectedProfile.value.quantization,
              denoise: selectedProfile.value.denoise,
            };
        await saveProcessingProfile({
          name: chosenName,
          isDefault: true,
          quantization: cfg.quantization,
          denoise: cfg.denoise,
        });
        showTemporaryNotice(t("processing.setPlanDefaultNotice", { name: chosenName }));
      }
      studioState.processingTarget = null;
      return;
    }

    if (form.selectedMode === "__inherit__") {
      await assignProcessingProfileForTarget(cur, { clear: true });
      showTemporaryNotice(
        cur.kind === "folder"
          ? t("processing.clearedFolderOverride", { name: cur.name })
          : t("processing.clearedResourceOverride", { count: cur.count })
      );
    } else {
      await assignProcessingProfileForTarget(cur, {
        profileName: chosenName,
        processing: (isNew || form.editExistingParams) ? currentPayload() : null,
        updateProfile: Boolean(form.editExistingParams),
      });
      showTemporaryNotice(
        cur.kind === "folder"
          ? t("processing.boundFolderNotice", { folder: cur.name, profile: chosenName })
          : t("processing.boundAssetsNotice", { count: cur.count, profile: chosenName })
      );
    }
    studioState.processingTarget = null;
  } catch (error) {
    form.error = error?.message || String(error);
  } finally {
    form.saving = false;
  }
}

watch(
  target,
  (next) => {
    if (next) void hydrateForTarget(next);
  },
  { immediate: true }
);

function onKeyDown(event) {
  if (!isOpen.value) return;
  if (event.key === "Escape") {
    event.preventDefault();
    closeModal();
  }
}

onMounted(() => document.addEventListener("keydown", onKeyDown));
onBeforeUnmount(() => document.removeEventListener("keydown", onKeyDown));
</script>

<template>
  <div
    v-if="isOpen"
    class="modal-backdrop open"
    role="dialog"
    aria-modal="true"
    :aria-label="modalTitle"
    @click.self="closeModal"
  >
    <div class="modal-dialog processing-modal">
      <header>
        <div class="processing-modal-title">
          <SlidersHorizontal :size="15" />
          <strong>{{ modalTitle }}</strong>
        </div>
        <button
          class="icon-button"
          type="button"
          :title="t('common.close')"
          :aria-label="t('common.close')"
          :disabled="form.saving"
          @click="closeModal"
        >
          <X class="button-icon" />
        </button>
      </header>

      <div v-if="activePathDisplay" class="processing-path-row" :title="activePathDisplay">
        <span>{{ t("processing.filePath") }}</span>
        <code>{{ activePathDisplay }}</code>
      </div>

      <div v-if="!isPlan && inheritedSummaryText" class="processing-path-row">
        <span>{{ t("processing.inheritLabel") }}</span>
        <code>{{ inheritedSummaryText }}</code>
      </div>

      <p v-if="target?.mixed" class="processing-scope-note">
        {{ t("processing.mixedHint") }}
      </p>

      <div v-if="form.loading" class="processing-loading">
        {{ t("common.loading") }}...
      </div>

      <template v-else>
        <div class="processing-field-row">
          <label for="proc-modal-profile-select">{{ t("processing.selectProfileLabel") }}</label>
          <select
            id="proc-modal-profile-select"
            v-model="form.selectedMode"
            @change="onModeChange"
          >
            <option value="__inherit__">
              {{ isPlan ? t("processing.optionNoPlanDefault") : t("processing.optionInherit") }}
            </option>
            <option
              v-for="p in profiles"
              :key="p.name"
              :value="p.name"
            >
              {{ p.name }}{{ p.isDefault ? ` (${t("processing.tabDefaultBadge")})` : "" }} · {{ summarizeConfig(p) }}
            </option>
            <option value="__new__">
              + {{ t("processing.optionCreateNew") }}
            </option>
          </select>
        </div>

        <div v-if="form.selectedMode === '__new__'" class="processing-field-row">
          <label for="proc-modal-new-name">{{ t("processing.profileNameLabel") }}</label>
          <input
            id="proc-modal-new-name"
            v-model="form.newProfileName"
            class="processing-text-input"
            type="text"
            :placeholder="t('processing.createPlaceholder')"
          >
        </div>

        <div v-if="selectedProfile" class="processing-master-row">
          <label class="processing-check">
            <input v-model="form.editExistingParams" type="checkbox">
            <span>{{ t("processing.editProfileParamsToggle", { name: selectedProfile.name }) }}</span>
          </label>
          <div v-if="fieldsEditable" class="processing-presets">
            <button class="button secondary compact" type="button" @click="applyPresetClassic">
              <RotateCcw class="button-icon" :size="12" />
              {{ t("processing.presetClassic") }}
            </button>
            <button class="button secondary compact" type="button" @click="applyPresetClean">
              {{ t("processing.presetCleanExplicit") }}
            </button>
          </div>
        </div>

        <div v-else-if="form.selectedMode === '__new__'" class="processing-master-row">
          <span class="subtle">{{ t("processing.newProfileHint") }}</span>
          <div class="processing-presets">
            <button class="button secondary compact" type="button" @click="applyPresetClassic">
              <RotateCcw class="button-icon" :size="12" />
              {{ t("processing.presetClassic") }}
            </button>
            <button class="button secondary compact" type="button" @click="applyPresetClean">
              {{ t("processing.presetCleanExplicit") }}
            </button>
          </div>
        </div>

        <div
          v-if="form.selectedMode !== '__inherit__'"
          class="processing-sections"
          :class="{ 'is-disabled': !fieldsEditable }"
        >
          <fieldset class="processing-card" :disabled="!fieldsEditable">
            <legend>{{ t("processing.quantizationTitle") }}</legend>
            <div class="processing-field-row">
              <label for="proc-quant-mode">{{ t("processing.quantMode") }}</label>
              <select id="proc-quant-mode" v-model="form.quantMode">
                <option value="source">{{ t("processing.quantModeSource") }}</option>
                <option value="fixed">{{ t("processing.quantModeFixed") }}</option>
                <option value="none">{{ t("processing.quantModeNone") }}</option>
              </select>
            </div>
            <div class="processing-field-row">
              <label for="proc-quant-bits">{{ t("processing.quantBits") }}</label>
              <div class="processing-range-control">
                <input
                  id="proc-quant-bits"
                  v-model.number="form.quantBits"
                  type="range"
                  min="1"
                  max="8"
                  step="1"
                  :disabled="!fieldsEditable || form.quantMode === 'none'"
                >
                <input
                  v-model.number="form.quantBits"
                  class="processing-num-input"
                  type="number"
                  min="1"
                  max="8"
                  step="1"
                  :disabled="!fieldsEditable || form.quantMode === 'none'"
                >
              </div>
            </div>
          </fieldset>

          <fieldset class="processing-card" :disabled="!fieldsEditable">
            <legend>{{ t("processing.denoiseTitle") }}</legend>
            <label class="processing-check">
              <input v-model="form.denoiseEnabled" type="checkbox">
              <span>{{ t("processing.denoiseEnable") }}</span>
            </label>
            <div class="processing-field-row">
              <label for="proc-denoise-radius">{{ t("processing.denoiseRadius") }}</label>
              <div class="processing-range-control">
                <input
                  id="proc-denoise-radius"
                  v-model.number="form.denoiseRadius"
                  type="range"
                  min="0"
                  max="8"
                  step="1"
                  :disabled="!fieldsEditable || !form.denoiseEnabled"
                >
                <input
                  v-model.number="form.denoiseRadius"
                  class="processing-num-input"
                  type="number"
                  min="0"
                  max="8"
                  step="1"
                  :disabled="!fieldsEditable || !form.denoiseEnabled"
                >
              </div>
            </div>
            <div class="processing-field-row">
              <label for="proc-denoise-spatial">{{ t("processing.denoiseSpatial") }}</label>
              <div class="processing-range-control">
                <input
                  id="proc-denoise-spatial"
                  v-model.number="form.denoiseSpatialSigma"
                  type="range"
                  min="0.1"
                  max="10"
                  step="0.1"
                  :disabled="!fieldsEditable || !form.denoiseEnabled"
                >
                <input
                  v-model.number="form.denoiseSpatialSigma"
                  class="processing-num-input"
                  type="number"
                  min="0.05"
                  max="50"
                  step="0.1"
                  :disabled="!fieldsEditable || !form.denoiseEnabled"
                >
              </div>
            </div>
            <div class="processing-field-row">
              <label for="proc-denoise-color">{{ t("processing.denoiseColor") }}</label>
              <div class="processing-range-control">
                <input
                  id="proc-denoise-color"
                  v-model.number="form.denoiseColorSigma"
                  type="range"
                  min="1"
                  max="100"
                  step="0.5"
                  :disabled="!fieldsEditable || !form.denoiseEnabled"
                >
                <input
                  v-model.number="form.denoiseColorSigma"
                  class="processing-num-input"
                  type="number"
                  min="0.5"
                  max="255"
                  step="0.5"
                  :disabled="!fieldsEditable || !form.denoiseEnabled"
                >
              </div>
            </div>
          </fieldset>
        </div>

        <div v-if="form.error" class="modal-error">
          {{ form.error }}
        </div>

        <footer class="processing-modal-footer">
          <button
            class="button secondary compact"
            type="button"
            style="margin-right: auto"
            @click="openInProcessingTab"
          >
            <ExternalLink class="button-icon" :size="12" />
            <span>{{ t("processing.manageInTabBtn") }}</span>
          </button>
          <button
            class="button secondary"
            type="button"
            :disabled="form.saving"
            @click="closeModal"
          >
            {{ t("common.cancel") }}
          </button>
          <button
            class="button primary"
            type="button"
            :disabled="form.saving"
            @click="save"
          >
            {{ form.saving ? t("common.saving") : t("common.save") }}
          </button>
        </footer>
      </template>
    </div>
  </div>
</template>
