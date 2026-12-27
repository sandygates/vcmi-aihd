<script setup>
import { computed, nextTick, reactive, ref, watch } from "vue";
import {
  Copy,
  ExternalLink,
  FileCode2,
  Folder,
  Layers,
  Plus,
  RefreshCw,
  RotateCcw,
  Save,
  SlidersHorizontal,
  Star,
  Trash2,
  X,
} from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import { VALID_PROCESSING_ASSET_FILTERS } from "../../lib/persistence.js";
import {
  showTemporaryNotice,
  studioState,
} from "../../stores/studioStore.js";
import {
  artworkState,
  assignProcessingProfileForTarget,
  createProcessingProfile,
  deleteProcessingProfile,
  previewImageUrl,
  refreshProcessingProfiles,
  resolveInheritedProcessingForResource,
  saveProcessingProfile,
} from "../../stores/artworkStore.js";
import {
  deleteImageProcess,
  imageProcessState,
  openImageProcessTab,
  refreshImageProcesses,
} from "../../stores/imageProcessStore.js";
import { dialogs } from "../../stores/dialogsStore.js";
import StudioPanel from "../common/StudioPanel.vue";
import SearchBox from "../common/SearchBox.vue";
import PanelResizer from "../common/PanelResizer.vue";

const emit = defineEmits(["layout-save", "view-state-save", "jump-to-resource"]);

const workspaceRef = ref(null);
const profileListRef = ref(null);
const assetListRef = ref(null);
const leftWidth = ref(280);
const rightWidth = ref(410);
let dragState = null;

// "__ALL__" for global overview, or a named profile name (filename stem without .json).
const selectedProfileName = ref("");
const profileSearch = ref("");
const assetSearch = ref("");
const assetFilter = ref("scoped"); // "scoped" | "direct" | "all"
const selectedAssetIds = ref(new Set());
const activeAssetId = ref("");
const folderToAddId = ref("");
const loadingList = ref(false);
let processingHydrated = false;
let pendingRestoredProfileName = "";

const form = reactive({
  saving: false,
  error: "",
  dirty: false,
  name: "",
  isDefault: false,
  quantMode: "source",
  quantBits: 8,
  denoiseEnabled: true,
  denoiseRadius: 2,
  denoiseSpatialSigma: 1.8,
  denoiseColorSigma: 18.0,
});

const workspaceStyle = computed(() => ({
  "--processing-left-column": `${leftWidth.value}px`,
  "--processing-right-column": `${rightWidth.value}px`,
}));

function setWidths(nextLeft, nextRight) {
  const el = workspaceRef.value;
  if (!el || el.clientWidth <= 32) return;
  const usable = el.clientWidth - 32;
  const minLeft = 220;
  const minCenter = 320;
  const minRight = 340;
  const maxLeft = Math.max(minLeft, usable - minCenter - minRight);
  const clampedLeft = Math.min(maxLeft, Math.max(minLeft, Math.round(nextLeft)));
  const maxRight = Math.max(minRight, usable - minCenter - clampedLeft);
  const clampedRight = Math.min(maxRight, Math.max(minRight, Math.round(nextRight)));
  leftWidth.value = clampedLeft;
  rightWidth.value = clampedRight;
}

function beginResize(side, event) {
  const el = workspaceRef.value;
  if (!el) return;
  const leftEl = el.querySelector(".processing-scope-panel");
  const rightEl = el.querySelector(".processing-editor-panel");
  dragState = {
    side,
    startX: event.clientX,
    startLeft: leftEl?.getBoundingClientRect().width || leftWidth.value,
    startRight: rightEl?.getBoundingClientRect().width || rightWidth.value,
  };
}

function moveResize(event) {
  if (!dragState) return;
  const delta = event.clientX - dragState.startX;
  const nextLeft = dragState.side === "left" ? dragState.startLeft + delta : dragState.startLeft;
  const nextRight = dragState.side === "right" ? dragState.startRight - delta : dragState.startRight;
  setWidths(nextLeft, nextRight);
}

function endResize() {
  if (!dragState) return;
  dragState = null;
  emit("layout-save");
}

function stepResize(side, delta) {
  setWidths(
    leftWidth.value + (side === "left" ? delta : 0),
    rightWidth.value - (side === "right" ? delta : 0)
  );
  emit("layout-save");
}

function summarizeConfig(proc) {
  if (!proc) {
    return t("processing.summaryClean");
  }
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

function folderPathSegments(nodeId) {
  const parts = [];
  let cursor = nodeId;
  while (cursor) {
    const node = artworkState.nodes.get(cursor);
    if (!node || node.virtualRoot || node.configuredRoot || node.virtualGroup || node.id === "root") {
      break;
    }
    parts.unshift(node.name || "");
    cursor = artworkState.parents.get(cursor);
  }
  return parts;
}

function folderBreadcrumb(nodeId) {
  return folderPathSegments(nodeId).join(" / ");
}

const profiles = computed(() => studioState.processingProfiles || []);

const filteredProfiles = computed(() => {
  const q = profileSearch.value.trim().toLocaleLowerCase();
  return profiles.value.filter((p) => {
    if (!q) return true;
    const hay = `${p.name || ""} ${summarizeConfig(p)}`.toLocaleLowerCase();
    return hay.includes(q);
  });
});

const isAllOverview = computed(() => selectedProfileName.value === "__ALL__");

const activeProfile = computed(() => {
  if (isAllOverview.value || !selectedProfileName.value) return null;
  return profiles.value.find(
    (p) => p.name.toLocaleLowerCase() === selectedProfileName.value.toLocaleLowerCase()
  ) || null;
});

const allFolders = computed(() => {
  void artworkState.treeVersion;
  const list = [];
  for (const node of artworkState.nodes.values()) {
    if (node.virtualRoot || node.configuredRoot || node.virtualGroup || node.id === "root") {
      continue;
    }
    const segs = folderPathSegments(node.id);
    list.push({
      id: node.id,
      name: node.name || "",
      segments: segs,
      breadcrumb: segs.join(" / "),
      groupIndex: Number(node.groupIndex),
      path: Array.isArray(node.path) ? [...node.path] : [],
      processingProfile: node.processingProfile || "",
      totalCount: node.totalCount || 0,
    });
  }
  return list;
});

const folderByKey = computed(() => {
  const map = new Map();
  for (const item of allFolders.value) {
    map.set(JSON.stringify(item.segments), item);
  }
  return map;
});

const boundFoldersOfActive = computed(() => {
  const p = activeProfile.value;
  if (!p) return [];
  return (p.folders || []).map((segs) => {
    const key = JSON.stringify(segs);
    const match = folderByKey.value.get(key) || null;
    return {
      key,
      segments: segs,
      label: segs.join(" / "),
      node: match,
    };
  });
});

const availableFoldersToAdd = computed(() => {
  const p = activeProfile.value;
  if (!p) return [];
  const boundKeys = new Set((p.folders || []).map((s) => JSON.stringify(s)));
  return allFolders.value.filter((item) => !boundKeys.has(JSON.stringify(item.segments)));
});

function isDiffusionAlgorithm(alg) {
  const s = String(alg || "").toLowerCase();
  return s === "seedvr2-3b" || s === "kandinsky-imagesr-2.0-flash";
}

const schemeDisplayNames = computed(() => {
  const map = new Map();
  for (const scheme of artworkState.schemes || []) {
    if (scheme?.algorithm && scheme?.name) {
      map.set(scheme.algorithm, scheme.name);
    }
  }
  return map;
});

function algorithmLabel(alg) {
  if (!alg) {
    return "-";
  }
  if (alg === "none") {
    return t("tree.schemeSkip");
  }
  return schemeDisplayNames.value.get(alg) || alg;
}

function effectiveProcessingForAsset(resource) {
  if (!resource) {
    return { sourceKind: "default", sourceName: "", profileName: "", processing: null };
  }
  if (resource.processing) {
    return {
      sourceKind: "resource",
      sourceName: resource.fileName || resource.name || "",
      profileName: resource.processingProfile || "",
      processing: resource.processing,
    };
  }
  const inherited = resolveInheritedProcessingForResource(resource.id);
  return {
    sourceKind: inherited.sourceKind,
    sourceName: inherited.sourceName,
    profileName: inherited.profileName || "",
    processing: inherited.processing,
  };
}

function assetStatusLabel(resource) {
  const eff = effectiveProcessingForAsset(resource);
  const pName = eff.profileName;
  if (eff.sourceKind === "resource") {
    return {
      tag: pName
        ? t("processing.tabBadgeResourceNamed", { profile: pName })
        : t("processing.tabBadgeResource"),
      detail: summarizeConfig(eff.processing),
      kind: "resource",
      profileName: pName,
    };
  }
  if (eff.sourceKind === "folder") {
    return {
      tag: pName
        ? t("processing.tabBadgeFolderNamed", { profile: pName, name: eff.sourceName })
        : t("processing.tabBadgeFolder", { name: eff.sourceName }),
      detail: summarizeConfig(eff.processing),
      kind: "folder",
      profileName: pName,
    };
  }
  if (eff.sourceKind === "plan") {
    if (isDiffusionAlgorithm(resource.algorithm)) {
      return {
        tag: t("processing.tabBadgeDiffusionSkip"),
        detail: t("processing.summaryClean"),
        kind: "skip",
        profileName: "",
      };
    }
    return {
      tag: pName
        ? t("processing.tabBadgePlanNamed", { profile: pName })
        : t("processing.tabBadgePlan"),
      detail: summarizeConfig(eff.processing),
      kind: "plan",
      profileName: pName,
    };
  }
  return {
    tag: t("processing.tabBadgeDefault"),
    detail: t("processing.summaryClean"),
    kind: "default",
    profileName: "",
  };
}

const scopedAssets = computed(() => {
  void artworkState.treeVersion;
  void artworkState.filesVersion;
  const allRes = Array.from(artworkState.resources.values()).filter((r) => r && !r.duplicate);
  const p = activeProfile.value;
  const q = assetSearch.value.trim().toLocaleLowerCase();

  return allRes.filter((res) => {
    const status = assetStatusLabel(res);
    if (p && !isAllOverview.value) {
      if (assetFilter.value === "direct") {
        if ((res.processingProfile || "").toLocaleLowerCase() !== p.name.toLocaleLowerCase()) {
          return false;
        }
      } else if (assetFilter.value === "scoped") {
        if (status.profileName.toLocaleLowerCase() !== p.name.toLocaleLowerCase()) {
          return false;
        }
      }
    } else if (isAllOverview.value) {
      if (assetFilter.value === "direct" && !res.processingProfile) {
        return false;
      }
      if (assetFilter.value === "scoped" && !status.profileName) {
        return false;
      }
    }
    if (!q) return true;
    const folderId = artworkState.resourceNodeIds.get(res.id) || "";
    const hay = `${res.fileName || ""} ${res.path || ""} ${res.algorithm || ""} ${algorithmLabel(res.algorithm)} ${status.profileName} ${folderBreadcrumb(folderId)}`.toLocaleLowerCase();
    return hay.includes(q);
  });
});

const previewAsset = computed(() => {
  if (activeAssetId.value && artworkState.resources.has(activeAssetId.value)) {
    return artworkState.resources.get(activeAssetId.value);
  }
  return null;
});

const activeScopeSubtle = computed(() => {
  if (activeProfile.value) return activeProfile.value.name;
  if (isAllOverview.value) return t("processing.tabAllAssetsOverview");
  return "";
});

const editorSubtle = computed(() => {
  const parts = [];
  if (activeProfile.value) {
    parts.push(`${activeProfile.value.name}.json`);
  }
  if (previewAsset.value) {
    parts.push(
      previewAsset.value.path
      || previewAsset.value.fileName
      || previewAsset.value.name
      || ""
    );
  }
  return parts.filter(Boolean).join(" · ");
});

const previewAssetOrigUrl = computed(() => {
  const res = previewAsset.value;
  if (!res) return "";
  return previewImageUrl(res.id, "original", 0, 0);
});

const previewAssetHdUrl = computed(() => {
  const res = previewAsset.value;
  if (!res || !res.hasGeneratedFiles) return "";
  return previewImageUrl(res.id, "ai", 0, 0, res.generatedUpdatedAt || "");
});

function populateFormFromProfile(profile) {
  form.error = "";
  form.dirty = false;
  if (!profile) {
    form.name = "";
    form.isDefault = false;
    form.quantMode = "source";
    form.quantBits = 8;
    form.denoiseEnabled = true;
    form.denoiseRadius = 2;
    form.denoiseSpatialSigma = 1.8;
    form.denoiseColorSigma = 18.0;
    return;
  }
  const q = profile.quantization || {};
  const d = profile.denoise || {};
  form.name = profile.name || "";
  form.isDefault = Boolean(profile.isDefault);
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
}

function selectProfile(name, { preserveAssets = false, emitSave = true } = {}) {
  pendingRestoredProfileName = "";
  selectedProfileName.value = name;
  if (!preserveAssets) {
    selectedAssetIds.value = new Set();
    activeAssetId.value = "";
  }
  folderToAddId.value = "";
  const found = profiles.value.find(
    (p) => p.name.toLocaleLowerCase() === String(name || "").toLocaleLowerCase()
  );
  populateFormFromProfile(found || null);
  if (emitSave) {
    processingHydrated = true;
    emit("view-state-save");
  }
}

function ensureValidSelection() {
  if (pendingRestoredProfileName) {
    if (pendingRestoredProfileName === "__ALL__") {
      selectedProfileName.value = "__ALL__";
      populateFormFromProfile(null);
      pendingRestoredProfileName = "";
      processingHydrated = true;
      return;
    }
    const restoredMatch = profiles.value.find(
      (p) => p.name.toLocaleLowerCase() === pendingRestoredProfileName.toLocaleLowerCase()
    );
    if (restoredMatch) {
      selectedProfileName.value = restoredMatch.name;
      if (!form.dirty) populateFormFromProfile(restoredMatch);
      pendingRestoredProfileName = "";
      processingHydrated = true;
      return;
    }
    if (!processingHydrated) {
      return;
    }
    pendingRestoredProfileName = "";
  }
  if (selectedProfileName.value === "__ALL__") return;
  if (selectedProfileName.value) {
    const match = profiles.value.find(
      (p) => p.name.toLocaleLowerCase() === selectedProfileName.value.toLocaleLowerCase()
    );
    if (match) {
      if (!form.dirty) populateFormFromProfile(match);
      return;
    }
  }
  if (profiles.value.length > 0) {
    const def = profiles.value.find((p) => p.isDefault) || profiles.value[0];
    selectProfile(def.name, { emitSave: false });
  } else if (processingHydrated) {
    selectedProfileName.value = "__ALL__";
    populateFormFromProfile(null);
  }
}

async function refreshPlanProcessing() {
  loadingList.value = true;
  try {
    await Promise.all([
      refreshProcessingProfiles(),
      refreshImageProcesses().catch(() => {}),
    ]);
    processingHydrated = true;
    ensureValidSelection();
  } catch (error) {
    form.error = error?.message || String(error);
  } finally {
    loadingList.value = false;
  }
}

async function createNewImageProcessPreset() {
  const rawPath = await dialogs.prompt({
    title: t("imageProcess.createPromptTitle"),
    message: t("imageProcess.createPromptMessage"),
    placeholder: "DATA/GAMSELBK.PCX",
    value: "",
  });
  if (rawPath === null) return;
  openImageProcessTab({
    sourcePath: String(rawPath || "").trim(),
  });
}

async function removeImageProcessPreset(preset) {
  if (!preset?.name) return;
  const ok = await dialogs.confirm({
    title: t("imageProcess.deleteTitle"),
    message: t("imageProcess.deleteConfirm", { name: preset.name }),
    confirmText: t("common.delete"),
    danger: true,
  });
  if (!ok) return;
  try {
    await deleteImageProcess(preset.name);
    showTemporaryNotice(t("imageProcess.deletedNotice", { name: preset.name }));
  } catch (error) {
    form.error = error?.message || String(error);
  }
}

async function createNewProfile(copyFrom = "") {
  const title = copyFrom
    ? t("processing.duplicateTitle", { name: copyFrom })
    : t("processing.createTitle");
  const defaultValue = copyFrom ? `${copyFrom}-copy` : "";
  const rawName = await dialogs.prompt({
    title,
    message: t("processing.createPrompt"),
    placeholder: t("processing.createPlaceholder"),
    value: defaultValue,
  });
  const trimmed = String(rawName || "").trim();
  if (!trimmed) return;
  try {
    const data = await createProcessingProfile({
      name: trimmed,
      copyFrom: copyFrom || undefined,
    });
    const createdName = data?.profile?.name || trimmed;
    selectProfile(createdName);
    showTemporaryNotice(t("processing.createdNotice", { name: createdName }));
  } catch (error) {
    form.error = error?.message || String(error);
  }
}

async function removeProfile(profile) {
  if (!profile) return;
  const confirmed = await dialogs.confirm({
    title: t("processing.deleteTitle"),
    message: t("processing.deleteConfirm", { name: profile.name }),
    confirmText: t("common.delete"),
    danger: true,
  });
  if (!confirmed) return;
  try {
    await deleteProcessingProfile(profile.name);
    if (selectedProfileName.value.toLocaleLowerCase() === profile.name.toLocaleLowerCase()) {
      selectedProfileName.value = "";
    }
    ensureValidSelection();
    showTemporaryNotice(t("processing.deletedNotice", { name: profile.name }));
  } catch (error) {
    form.error = error?.message || String(error);
  }
}

function markDirty() {
  form.dirty = true;
}

function applyPresetClassic() {
  form.quantMode = "source";
  form.quantBits = 8;
  form.denoiseEnabled = true;
  form.denoiseRadius = 2;
  form.denoiseSpatialSigma = 1.8;
  form.denoiseColorSigma = 18.0;
  form.dirty = true;
}

function applyPresetClean() {
  form.quantMode = "none";
  form.quantBits = 8;
  form.denoiseEnabled = false;
  form.dirty = true;
}

function currentConfigPayload() {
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

const previewJson = computed(() => {
  const p = activeProfile.value;
  if (!p) return "";
  const doc = {};
  if (form.isDefault || form.name.trim().toLowerCase() === "processing") {
    doc.default = Boolean(form.isDefault);
  }
  const cfg = currentConfigPayload();
  doc.quantization = cfg.quantization;
  doc.denoise = cfg.denoise;
  if ((p.folders || []).length > 0) {
    doc.folders = p.folders;
  }
  if ((p.resourceIds || []).length > 0) {
    doc.resources = p.resourceIds.map((id) => {
      const res = artworkState.resources.get(id);
      return res ? { name: res.path || res.name } : { id };
    });
  }
  return JSON.stringify(doc, null, 4);
});

async function saveCurrent() {
  const p = activeProfile.value;
  if (!p || form.saving) return;
  const nextName = form.name.trim();
  if (!nextName) {
    form.error = t("processing.nameRequired");
    return;
  }
  form.saving = true;
  form.error = "";
  try {
    const cfg = currentConfigPayload();
    const data = await saveProcessingProfile({
      name: p.name,
      newName: nextName,
      isDefault: Boolean(form.isDefault),
      quantization: cfg.quantization,
      denoise: cfg.denoise,
    });
    const savedName = data?.profile?.name || nextName;
    selectedProfileName.value = savedName;
    form.dirty = false;
    populateFormFromProfile(data?.profile || activeProfile.value);
    showTemporaryNotice(t("processing.savedProfileNotice", { name: savedName }));
  } catch (error) {
    form.error = error?.message || String(error);
  } finally {
    form.saving = false;
  }
}

async function bindSelectedFolderToActive() {
  const p = activeProfile.value;
  if (!p || !folderToAddId.value) return;
  const folder = allFolders.value.find((f) => f.id === folderToAddId.value);
  if (!folder) return;
  try {
    await assignProcessingProfileForTarget(
      {
        kind: "folder",
        nodeId: folder.id,
        groupIndex: folder.groupIndex,
        path: folder.path,
      },
      { profileName: p.name }
    );
    folderToAddId.value = "";
    showTemporaryNotice(t("processing.boundFolderNotice", { folder: folder.breadcrumb, profile: p.name }));
  } catch (error) {
    form.error = error?.message || String(error);
  }
}

async function unbindFolderFromActive(item) {
  const p = activeProfile.value;
  if (!p || !item) return;
  try {
    if (item.node) {
      await assignProcessingProfileForTarget(
        {
          kind: "folder",
          nodeId: item.node.id,
          groupIndex: item.node.groupIndex,
          path: item.node.path,
        },
        { clear: true }
      );
    } else {
      const nextFolders = (p.folders || []).filter((s) => JSON.stringify(s) !== item.key);
      const cfg = currentConfigPayload();
      await saveProcessingProfile({
        name: p.name,
        isDefault: Boolean(p.isDefault),
        quantization: p.quantization || cfg.quantization,
        denoise: p.denoise || cfg.denoise,
        folders: nextFolders,
      });
    }
    showTemporaryNotice(t("processing.unboundFolderNotice", { folder: item.label }));
  } catch (error) {
    form.error = error?.message || String(error);
  }
}

function onProfileItemClick(name) {
  selectProfile(name);
  profileListRef.value?.focus({ preventScroll: true });
}

const PROCESSING_NAV_KEYS = new Set([
  "ArrowUp",
  "ArrowDown",
  "Home",
  "End",
  "PageUp",
  "PageDown",
]);

function onProfileListKeyDown(event) {
  if (event.altKey || event.ctrlKey || event.metaKey) return;
  const key = event.key;
  if (!PROCESSING_NAV_KEYS.has(key)) return;
  const order = ["__ALL__", ...filteredProfiles.value.map((p) => p.name)];
  if (!order.length) return;
  event.preventDefault();
  const currentKey = isAllOverview.value ? "__ALL__" : (activeProfile.value?.name || "__ALL__");
  const currentIndex = order.indexOf(currentKey);
  const pageSize = Math.max(
    1,
    Math.floor((profileListRef.value?.clientHeight || 320) / 56)
  );
  let nextIndex;
  if (currentIndex < 0) {
    nextIndex = key === "ArrowUp" || key === "End" ? order.length - 1 : 0;
  } else if (key === "ArrowUp") {
    nextIndex = Math.max(0, currentIndex - 1);
  } else if (key === "ArrowDown") {
    nextIndex = Math.min(order.length - 1, currentIndex + 1);
  } else if (key === "Home") {
    nextIndex = 0;
  } else if (key === "End") {
    nextIndex = order.length - 1;
  } else if (key === "PageUp") {
    nextIndex = Math.max(0, currentIndex - pageSize);
  } else {
    nextIndex = Math.min(order.length - 1, currentIndex + pageSize);
  }
  const targetName = order[nextIndex];
  if (targetName && targetName !== currentKey) {
    selectProfile(targetName);
  }
  nextTick(() => {
    const activeEl = profileListRef.value?.querySelector(".processing-scope-item.active");
    activeEl?.scrollIntoView({ block: "nearest" });
  });
}

function scrollActiveAssetIntoView(assetId) {
  if (!assetId || !assetListRef.value) return;
  const row = assetListRef.value.querySelector(
    `[data-asset-id="${CSS.escape(assetId)}"]`
  );
  row?.scrollIntoView({ block: "nearest" });
}

function onAssetListKeyDown(event) {
  const key = event.key;
  const ctrl = event.ctrlKey || event.metaKey;
  if (ctrl && key.toLowerCase() === "a") {
    if (!scopedAssets.value.length) return;
    event.preventDefault();
    selectedAssetIds.value = new Set(scopedAssets.value.map((r) => r.id));
    if (!activeAssetId.value || !selectedAssetIds.value.has(activeAssetId.value)) {
      activeAssetId.value = scopedAssets.value[0].id;
    }
    processingHydrated = true;
    emit("view-state-save");
    return;
  }
  if (event.altKey || ctrl) return;
  if (!PROCESSING_NAV_KEYS.has(key)) return;
  const list = scopedAssets.value;
  if (!list.length) return;
  event.preventDefault();
  const currentIndex = list.findIndex((r) => r.id === activeAssetId.value);
  const pageSize = Math.max(
    1,
    Math.floor((assetListRef.value?.clientHeight || 360) / 42)
  );
  let nextIndex;
  if (currentIndex < 0) {
    nextIndex = key === "ArrowUp" || key === "End" ? list.length - 1 : 0;
  } else if (key === "ArrowUp") {
    nextIndex = Math.max(0, currentIndex - 1);
  } else if (key === "ArrowDown") {
    nextIndex = Math.min(list.length - 1, currentIndex + 1);
  } else if (key === "Home") {
    nextIndex = 0;
  } else if (key === "End") {
    nextIndex = list.length - 1;
  } else if (key === "PageUp") {
    nextIndex = Math.max(0, currentIndex - pageSize);
  } else {
    nextIndex = Math.min(list.length - 1, currentIndex + pageSize);
  }
  const target = list[nextIndex];
  if (!target) return;
  const next = new Set(event.shiftKey ? selectedAssetIds.value : []);
  if (event.shiftKey && currentIndex >= 0) {
    const [lo, hi] = currentIndex < nextIndex ? [currentIndex, nextIndex] : [nextIndex, currentIndex];
    for (let i = lo; i <= hi; ++i) next.add(list[i].id);
  } else {
    next.add(target.id);
  }
  selectedAssetIds.value = next;
  activeAssetId.value = target.id;
  processingHydrated = true;
  emit("view-state-save");
  nextTick(() => scrollActiveAssetIntoView(target.id));
}

function onAssetRowClick(event, resource) {
  const next = new Set(selectedAssetIds.value);
  if (event.ctrlKey || event.metaKey) {
    if (next.has(resource.id)) next.delete(resource.id);
    else next.add(resource.id);
  } else if (event.shiftKey && activeAssetId.value) {
    const list = scopedAssets.value;
    const startIdx = list.findIndex((r) => r.id === activeAssetId.value);
    const endIdx = list.findIndex((r) => r.id === resource.id);
    if (startIdx >= 0 && endIdx >= 0) {
      const [lo, hi] = startIdx < endIdx ? [startIdx, endIdx] : [endIdx, startIdx];
      for (let i = lo; i <= hi; ++i) next.add(list[i].id);
    } else {
      next.clear();
      next.add(resource.id);
    }
  } else {
    next.clear();
    next.add(resource.id);
  }
  selectedAssetIds.value = next;
  activeAssetId.value = resource.id;
  processingHydrated = true;
  emit("view-state-save");
  assetListRef.value?.focus({ preventScroll: true });
}

async function bindSelectedAssetsToActive() {
  const p = activeProfile.value;
  const ids = Array.from(selectedAssetIds.value);
  if (!p || ids.length === 0) return;
  try {
    await assignProcessingProfileForTarget(
      { kind: "resources", ids },
      { profileName: p.name }
    );
    showTemporaryNotice(t("processing.boundAssetsNotice", { count: ids.length, profile: p.name }));
  } catch (error) {
    form.error = error?.message || String(error);
  }
}

async function unbindSelectedAssets() {
  const ids = Array.from(selectedAssetIds.value);
  if (ids.length === 0) return;
  try {
    await assignProcessingProfileForTarget(
      { kind: "resources", ids },
      { clear: true }
    );
    showTemporaryNotice(t("processing.clearedResourceOverride", { count: ids.length }));
  } catch (error) {
    form.error = error?.message || String(error);
  }
}

function jumpToArtwork(resource) {
  if (!resource) return;
  emit("jump-to-resource", {
    resourceId: resource.id,
    name: resource.fileName || resource.name || "",
    resourcePath: resource.sourceEntry || resource.path || "",
    sourcePath: resource.sourcePath || "",
  });
}

function getLayoutState() {
  return {
    leftWidth: leftWidth.value,
    rightWidth: rightWidth.value,
  };
}

function applyLayoutState(saved) {
  if (!saved || typeof saved !== "object") return;
  if (Number.isFinite(saved.leftWidth) && saved.leftWidth > 0) {
    leftWidth.value = Math.round(saved.leftWidth);
  }
  if (Number.isFinite(saved.rightWidth) && saved.rightWidth > 0) {
    rightWidth.value = Math.round(saved.rightWidth);
  }
}

function getViewState() {
  if (!processingHydrated && !pendingRestoredProfileName) {
    return null;
  }
  return {
    selectedProfileName: pendingRestoredProfileName || selectedProfileName.value || "",
    profileSearch: profileSearch.value || "",
    assetSearch: assetSearch.value || "",
    assetFilter: VALID_PROCESSING_ASSET_FILTERS.has(assetFilter.value)
      ? assetFilter.value
      : "scoped",
    activeAssetId: activeAssetId.value || "",
    selectedAssetIds: [...selectedAssetIds.value],
  };
}

function applyViewState(saved) {
  if (!saved || typeof saved !== "object") return;
  profileSearch.value = typeof saved.profileSearch === "string" ? saved.profileSearch : "";
  assetSearch.value = typeof saved.assetSearch === "string" ? saved.assetSearch : "";
  assetFilter.value = VALID_PROCESSING_ASSET_FILTERS.has(saved.assetFilter)
    ? saved.assetFilter
    : "scoped";
  const ids = Array.isArray(saved.selectedAssetIds)
    ? saved.selectedAssetIds.filter((id) => typeof id === "string" && id)
    : [];
  selectedAssetIds.value = new Set(ids);
  activeAssetId.value = typeof saved.activeAssetId === "string" ? saved.activeAssetId : "";
  if (typeof saved.selectedProfileName === "string" && saved.selectedProfileName) {
    pendingRestoredProfileName = saved.selectedProfileName;
    selectedProfileName.value = saved.selectedProfileName;
    if (profiles.value.length > 0 || saved.selectedProfileName === "__ALL__") {
      ensureValidSelection();
    }
  }
}

watch(
  [profileSearch, assetSearch, assetFilter],
  () => {
    if (processingHydrated) {
      emit("view-state-save");
    }
  }
);

watch(
  () => studioState.processingProfiles,
  (list) => {
    if (studioState.loaded || (Array.isArray(list) && list.length > 0)) {
      processingHydrated = true;
    }
    ensureValidSelection();
  },
  { immediate: true }
);

defineExpose({
  refreshPlanProcessing,
  selectProfile,
  getLayoutState,
  applyLayoutState,
  getViewState,
  applyViewState,
});
</script>

<template>
  <main ref="workspaceRef" class="processing-workspace" :style="workspaceStyle">
    <!-- 左栏：Processing/*.json 命名配置列表 -->
    <StudioPanel
      panel-class="processing-scope-panel"
      :title="t('processing.tabProfilesPanelTitle')"
      :count="t('processing.tabProfilesCount', { count: profiles.length })"
    >
      <template #controls>
        <div class="panel-controls-stack">
          <SearchBox
            id="processing-scope-search"
            v-model="profileSearch"
            :placeholder="t('processing.tabProfileSearchPlaceholder')"
            :clear-title="t('common.clear')"
          />
          <div class="panel-toolbar">
            <button
              class="button primary compact"
              type="button"
              @click="createNewProfile('')"
            >
              <Plus class="button-icon" :size="13" aria-hidden="true" />
              <span>{{ t("processing.tabNewProfile") }}</span>
            </button>
            <button
              class="button secondary compact"
              type="button"
              :disabled="loadingList"
              @click="refreshPlanProcessing"
            >
              <RefreshCw class="button-icon" :size="13" aria-hidden="true" />
              <span>{{ t("common.refresh") }}</span>
            </button>
          </div>
        </div>
      </template>

      <div
        ref="profileListRef"
        class="processing-scope-list"
        tabindex="0"
        @keydown="onProfileListKeyDown"
      >
        <div
          class="processing-scope-item is-plan"
          :class="{ active: isAllOverview }"
          role="button"
          tabindex="-1"
          @click="onProfileItemClick('__ALL__')"
          @keydown.enter.prevent="onProfileItemClick('__ALL__')"
        >
          <div class="processing-scope-item-head">
            <Layers class="processing-scope-icon" :size="14" />
            <strong>{{ t("processing.tabAllAssetsOverview") }}</strong>
          </div>
          <div class="processing-scope-item-meta">
            {{
              studioState.defaultProcessingName
                ? t("processing.tabDefaultSummary", { name: studioState.defaultProcessingName })
                : t("processing.tabNoDefaultSummary")
            }}
          </div>
        </div>

        <div class="processing-scope-group-title">
          {{ t("processing.tabProfilesGroup", { count: filteredProfiles.length }) }}
        </div>
        <div v-if="filteredProfiles.length === 0" class="processing-scope-empty">
          {{ t("processing.tabNoProfiles") }}
        </div>
        <div
          v-for="item in filteredProfiles"
          :key="item.name"
          class="processing-scope-item"
          :class="{ active: !isAllOverview && activeProfile?.name === item.name }"
          role="button"
          tabindex="-1"
          @click="onProfileItemClick(item.name)"
          @keydown.enter.prevent="onProfileItemClick(item.name)"
        >
          <div class="processing-scope-item-head">
            <FileCode2 class="processing-scope-icon" :size="14" />
            <span class="processing-scope-name" :title="item.path">{{ item.name }}</span>
            <span v-if="item.isDefault" class="processing-status-pill is-active">
              {{ t("processing.tabDefaultBadge") }}
            </span>
          </div>
          <div class="processing-scope-item-meta">
            {{ summarizeConfig(item) }}
          </div>
          <div class="processing-scope-item-submeta">
            <span>{{ t("processing.tabProfileBindings", { folders: (item.folders || []).length, resources: (item.resourceIds || []).length }) }}</span>
            <span class="processing-scope-item-actions" @click.stop>
              <button
                class="icon-button-mini"
                type="button"
                :title="t('processing.duplicateBtn')"
                @click="createNewProfile(item.name)"
              >
                <Copy :size="12" />
              </button>
              <button
                class="icon-button-mini is-danger"
                type="button"
                :title="t('common.delete')"
                @click="removeProfile(item)"
              >
                <Trash2 :size="12" />
              </button>
            </span>
          </div>
        </div>

        <div class="processing-scope-group-title imgproc-group-header">
          <span>{{ t("imageProcess.sectionTitle", { count: imageProcessState.presets.length }) }}</span>
          <button
            class="icon-button-mini"
            type="button"
            :title="t('imageProcess.newBtn')"
            @click="createNewImageProcessPreset"
          >
            <Plus :size="12" />
          </button>
        </div>
        <div v-if="imageProcessState.presets.length === 0" class="processing-scope-empty">
          {{ t("imageProcess.sectionEmpty") }}
        </div>
        <div
          v-for="preset in imageProcessState.presets"
          :key="`imgproc-${preset.name}`"
          class="processing-scope-item"
          role="button"
          tabindex="-1"
          @click="openImageProcessTab({ name: preset.name, title: preset.title || preset.name })"
          @keydown.enter.prevent="openImageProcessTab({ name: preset.name, title: preset.title || preset.name })"
        >
          <div class="processing-scope-item-head">
            <SlidersHorizontal class="processing-scope-icon" :size="14" />
            <span class="processing-scope-name" :title="preset.filePath">{{ preset.title || preset.name }}</span>
            <span class="processing-status-pill">{{ preset.itemCount }}</span>
          </div>
          <div v-if="preset.firstSource" class="processing-scope-item-meta">
            {{ preset.firstSource }}{{ preset.firstTarget && preset.firstTarget !== preset.firstSource ? ` → ${preset.firstTarget}` : "" }}
          </div>
          <div class="processing-scope-item-submeta">
            <span>{{ (preset.operationTypes || []).join(", ") || t("imageProcess.openTabHint") }}</span>
            <span class="processing-scope-item-actions" @click.stop>
              <button
                class="icon-button-mini"
                type="button"
                :title="t('imageProcess.openTabHint')"
                @click="openImageProcessTab({ name: preset.name, title: preset.title || preset.name })"
              >
                <ExternalLink :size="12" />
              </button>
              <button
                class="icon-button-mini is-danger"
                type="button"
                :title="t('common.delete')"
                @click="removeImageProcessPreset(preset)"
              >
                <Trash2 :size="12" />
              </button>
            </span>
          </div>
        </div>
      </div>
    </StudioPanel>

    <PanelResizer
      resizer-class="mapping-panel-resizer"
      :aria-label="t('processing.tabResizeLeft')"
      @drag-start="beginResize('left', $event)"
      @drag-move="moveResize"
      @drag-end="endResize"
      @keyboard-step="stepResize('left', $event)"
    />

    <!-- 中栏：已绑定目录 + 受影响素材列表 -->
    <StudioPanel
      panel-class="processing-assets-panel"
      :title="t('processing.tabAssetsPanelTitle')"
      :count="t('processing.tabAssetsCount', { count: scopedAssets.length })"
      :subtle="activeScopeSubtle"
      :subtle-title="activeProfile?.path || activeScopeSubtle"
    >
      <template #controls>
        <div class="panel-controls-stack">
          <div v-if="activeProfile" class="processing-folder-bind-bar">
            <div class="processing-folder-chips">
              <span class="processing-chips-label">
                <Folder :size="12" />
                {{ t("processing.tabBoundFoldersLabel") }}
              </span>
              <span v-if="boundFoldersOfActive.length === 0" class="subtle">
                {{ t("processing.tabNoBoundFolders") }}
              </span>
              <span
                v-for="bf in boundFoldersOfActive"
                :key="bf.key"
                class="processing-folder-chip"
                :title="bf.label"
              >
                <span>{{ bf.label }}</span>
                <button
                  type="button"
                  :title="t('processing.tabUnbindFolder')"
                  @click="unbindFolderFromActive(bf)"
                >
                  <X :size="11" />
                </button>
              </span>
            </div>
            <div class="processing-folder-add-row">
              <select v-model="folderToAddId" class="processing-folder-select">
                <option value="">{{ t("processing.tabAddFolderPlaceholder") }}</option>
                <option
                  v-for="f in availableFoldersToAdd"
                  :key="f.id"
                  :value="f.id"
                >
                  {{ f.breadcrumb }}{{ f.processingProfile ? ` (${f.processingProfile})` : "" }}
                </option>
              </select>
              <button
                class="button secondary compact"
                type="button"
                :disabled="!folderToAddId"
                @click="bindSelectedFolderToActive"
              >
                <Plus class="button-icon" :size="12" />
                <span>{{ t("processing.tabBindFolderBtn") }}</span>
              </button>
            </div>
          </div>

          <SearchBox
            id="processing-asset-search"
            v-model="assetSearch"
            :placeholder="t('processing.tabAssetSearchPlaceholder')"
            :clear-title="t('common.clear')"
          />

          <div class="panel-toolbar">
            <div class="segmented" role="group">
              <button
                class="segment"
                :class="{ active: assetFilter === 'scoped' }"
                type="button"
                @click="assetFilter = 'scoped'"
              >
                {{ activeProfile ? t("processing.tabFilterEffective") : t("processing.tabFilterHasRule") }}
              </button>
              <button
                class="segment"
                :class="{ active: assetFilter === 'direct' }"
                type="button"
                @click="assetFilter = 'direct'"
              >
                {{ t("processing.tabFilterDirect") }}
              </button>
              <button
                class="segment"
                :class="{ active: assetFilter === 'all' }"
                type="button"
                @click="assetFilter = 'all'"
              >
                {{ t("common.all") }}
              </button>
            </div>
            <button
              v-if="activeProfile && selectedAssetIds.size > 0"
              class="button primary compact"
              type="button"
              @click="bindSelectedAssetsToActive"
            >
              {{ t("processing.tabBindAssetsBtn", { count: selectedAssetIds.size, profile: activeProfile.name }) }}
            </button>
            <button
              v-if="selectedAssetIds.size > 0"
              class="button secondary compact"
              type="button"
              @click="unbindSelectedAssets"
            >
              {{ t("processing.tabUnbindAssetsBtn", { count: selectedAssetIds.size }) }}
            </button>
          </div>
        </div>
      </template>

      <div class="processing-assets-table">
        <div class="processing-assets-header">
          <span>{{ t("files.colFile") }}</span>
          <span>{{ t("processing.tabColAlgorithm") }}</span>
          <span>{{ t("processing.tabColEffective") }}</span>
        </div>
        <div
          ref="assetListRef"
          class="processing-assets-body"
          tabindex="0"
          @keydown="onAssetListKeyDown"
        >
          <div v-if="scopedAssets.length === 0" class="processing-scope-empty">
            {{ t("processing.tabNoMatchingAssets") }}
          </div>
          <div
            v-for="res in scopedAssets"
            :key="res.id"
            class="processing-asset-row"
            :class="{ active: selectedAssetIds.has(res.id) }"
            :data-asset-id="res.id"
            @click="onAssetRowClick($event, res)"
          >
            <div class="processing-asset-name-cell">
              <strong :title="res.path">{{ res.fileName || res.name }}</strong>
              <span class="subtle" :title="res.path">{{ res.path }}</span>
            </div>
            <span class="processing-asset-alg" :title="algorithmLabel(res.algorithm)">{{ algorithmLabel(res.algorithm) }}</span>
            <div class="processing-asset-effective">
              <span
                class="processing-eff-badge"
                :data-kind="assetStatusLabel(res).kind"
              >
                {{ assetStatusLabel(res).tag }}
              </span>
              <span class="processing-eff-detail">{{ assetStatusLabel(res).detail }}</span>
            </div>
          </div>
        </div>
      </div>
    </StudioPanel>

    <PanelResizer
      resizer-class="mapping-panel-resizer"
      :aria-label="t('processing.tabResizeRight')"
      @drag-start="beginResize('right', $event)"
      @drag-move="moveResize"
      @drag-end="endResize"
      @keyboard-step="stepResize('right', $event)"
    />

    <!-- 右栏：当前命名配置参数编辑 -->
    <StudioPanel
      panel-class="processing-editor-panel"
      :title="t('processing.tabEditorTitleEmpty')"
      :count="form.dirty ? t('processing.tabUnsaved') : ''"
      :subtle="editorSubtle"
    >
      <div class="processing-editor-body">
        <template v-if="activeProfile">
          <div class="processing-editor-status-bar">
            <span
              class="processing-status-pill"
              :class="{ 'is-active': form.isDefault }"
            >
              {{ form.isDefault ? t("processing.tabDefaultBadge") : t("processing.tabNamedBadge") }}
            </span>
            <button
              v-if="previewAsset"
              class="button secondary compact"
              type="button"
              @click="jumpToArtwork(previewAsset)"
            >
              <ExternalLink class="button-icon" :size="12" aria-hidden="true" />
              <span>{{ t("processing.tabLocateInResources") }}</span>
            </button>
          </div>

          <div class="processing-field-row">
            <label for="tab-proc-profile-name">{{ t("processing.profileNameLabel") }}</label>
            <input
              id="tab-proc-profile-name"
              v-model="form.name"
              class="processing-text-input"
              type="text"
              :placeholder="t('processing.createPlaceholder')"
              @input="markDirty"
            >
          </div>

          <div v-if="activeProfile.path" class="processing-path-row" :title="activeProfile.path">
            <span>{{ t("processing.filePath") }}</span>
            <code>{{ activeProfile.path }}</code>
          </div>

          <div class="processing-master-row">
            <label class="processing-check">
              <input v-model="form.isDefault" type="checkbox" @change="markDirty">
              <Star :size="13" />
              <strong>{{ t("processing.setAsDefaultLabel") }}</strong>
            </label>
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

          <p class="processing-scope-note">
            {{ t("processing.multiProfileNote") }}
          </p>

          <div class="processing-sections">
            <fieldset class="processing-card">
              <legend>{{ t("processing.quantizationTitle") }}</legend>
              <div class="processing-field-row">
                <label for="tab-proc-quant-mode">{{ t("processing.quantMode") }}</label>
                <select id="tab-proc-quant-mode" v-model="form.quantMode" @change="markDirty">
                  <option value="source">{{ t("processing.quantModeSource") }}</option>
                  <option value="fixed">{{ t("processing.quantModeFixed") }}</option>
                  <option value="none">{{ t("processing.quantModeNone") }}</option>
                </select>
              </div>
              <div class="processing-field-row">
                <label for="tab-proc-quant-bits">{{ t("processing.quantBits") }}</label>
                <div class="processing-range-control">
                  <input
                    id="tab-proc-quant-bits"
                    v-model.number="form.quantBits"
                    type="range"
                    min="1"
                    max="8"
                    step="1"
                    :disabled="form.quantMode === 'none'"
                    @input="markDirty"
                  >
                  <input
                    v-model.number="form.quantBits"
                    class="processing-num-input"
                    type="number"
                    min="1"
                    max="8"
                    step="1"
                    :disabled="form.quantMode === 'none'"
                    @input="markDirty"
                  >
                </div>
              </div>
              <p class="processing-field-hint">{{ t("processing.quantHint") }}</p>
            </fieldset>

            <fieldset class="processing-card">
              <legend>{{ t("processing.denoiseTitle") }}</legend>
              <label class="processing-check">
                <input v-model="form.denoiseEnabled" type="checkbox" @change="markDirty">
                <span>{{ t("processing.denoiseEnable") }}</span>
              </label>
              <div class="processing-field-row">
                <label for="tab-proc-denoise-radius">{{ t("processing.denoiseRadius") }}</label>
                <div class="processing-range-control">
                  <input
                    id="tab-proc-denoise-radius"
                    v-model.number="form.denoiseRadius"
                    type="range"
                    min="0"
                    max="8"
                    step="1"
                    :disabled="!form.denoiseEnabled"
                    @input="markDirty"
                  >
                  <input
                    v-model.number="form.denoiseRadius"
                    class="processing-num-input"
                    type="number"
                    min="0"
                    max="8"
                    step="1"
                    :disabled="!form.denoiseEnabled"
                    @input="markDirty"
                  >
                </div>
              </div>
              <div class="processing-field-row">
                <label for="tab-proc-denoise-spatial">{{ t("processing.denoiseSpatial") }}</label>
                <div class="processing-range-control">
                  <input
                    id="tab-proc-denoise-spatial"
                    v-model.number="form.denoiseSpatialSigma"
                    type="range"
                    min="0.1"
                    max="10"
                    step="0.1"
                    :disabled="!form.denoiseEnabled"
                    @input="markDirty"
                  >
                  <input
                    v-model.number="form.denoiseSpatialSigma"
                    class="processing-num-input"
                    type="number"
                    min="0.05"
                    max="50"
                    step="0.1"
                    :disabled="!form.denoiseEnabled"
                    @input="markDirty"
                  >
                </div>
              </div>
              <div class="processing-field-row">
                <label for="tab-proc-denoise-color">{{ t("processing.denoiseColor") }}</label>
                <div class="processing-range-control">
                  <input
                    id="tab-proc-denoise-color"
                    v-model.number="form.denoiseColorSigma"
                    type="range"
                    min="1"
                    max="100"
                    step="0.5"
                    :disabled="!form.denoiseEnabled"
                    @input="markDirty"
                  >
                  <input
                    v-model.number="form.denoiseColorSigma"
                    class="processing-num-input"
                    type="number"
                    min="0.5"
                    max="255"
                    step="0.5"
                    :disabled="!form.denoiseEnabled"
                    @input="markDirty"
                  >
                </div>
              </div>
            </fieldset>
          </div>

          <div v-if="previewAsset" class="processing-asset-preview-card">
            <div class="processing-asset-preview-head">
              <SlidersHorizontal :size="12" />
              <span>{{ previewAsset.fileName || previewAsset.name }}</span>
              <span v-if="previewAsset.width && previewAsset.height" class="subtle">
                {{ previewAsset.width }}×{{ previewAsset.height }}
              </span>
            </div>
            <div class="processing-asset-preview-imgs">
              <div class="processing-preview-slot">
                <span>{{ t("processing.tabPreviewOriginal") }}</span>
                <img :src="previewAssetOrigUrl" alt="" loading="lazy">
              </div>
              <div v-if="previewAssetHdUrl" class="processing-preview-slot">
                <span>{{ t("processing.tabPreviewHd") }}</span>
                <img :src="previewAssetHdUrl" alt="" loading="lazy">
              </div>
            </div>
          </div>

          <details class="processing-json-preview">
            <summary>{{ t("processing.jsonPreview") }}</summary>
            <pre>{{ previewJson }}</pre>
          </details>

          <div v-if="form.error" class="modal-error">
            {{ form.error }}
          </div>

          <div class="processing-editor-actions">
            <button
              class="button danger compact"
              type="button"
              :disabled="form.saving"
              @click="removeProfile(activeProfile)"
            >
              <Trash2 class="button-icon" :size="13" aria-hidden="true" />
              <span>{{ t("common.delete") }}</span>
            </button>
            <span class="processing-actions-spacer" />
            <button
              class="button secondary"
              type="button"
              :disabled="!form.dirty || form.saving"
              @click="populateFormFromProfile(activeProfile)"
            >
              {{ t("processing.tabReset") }}
            </button>
            <button
              class="button primary"
              type="button"
              :disabled="form.saving"
              @click="saveCurrent"
            >
              <Save class="button-icon" :size="13" aria-hidden="true" />
              <span>{{ form.saving ? t("common.saving") : t("common.save") }}</span>
            </button>
          </div>
        </template>

        <template v-else>
          <div v-if="studioState.processingDirectory" class="processing-path-row" :title="studioState.processingDirectory">
            <span>{{ t("processing.directoryPath") }}</span>
            <code>{{ studioState.processingDirectory }}</code>
          </div>
          <p class="processing-scope-note">
            {{ t("processing.tabOverviewHint") }}
          </p>
          <div v-if="previewAsset" class="processing-asset-preview-card">
            <div class="processing-asset-preview-head">
              <SlidersHorizontal :size="12" />
              <span>{{ previewAsset.fileName || previewAsset.name }}</span>
              <button
                class="button secondary compact"
                type="button"
                style="margin-left: auto"
                @click="jumpToArtwork(previewAsset)"
              >
                <ExternalLink class="button-icon" :size="12" aria-hidden="true" />
                <span>{{ t("processing.tabLocateInResources") }}</span>
              </button>
            </div>
            <div class="processing-asset-preview-imgs">
              <div class="processing-preview-slot">
                <span>{{ t("processing.tabPreviewOriginal") }}</span>
                <img :src="previewAssetOrigUrl" alt="" loading="lazy">
              </div>
              <div v-if="previewAssetHdUrl" class="processing-preview-slot">
                <span>{{ t("processing.tabPreviewHd") }}</span>
                <img :src="previewAssetHdUrl" alt="" loading="lazy">
              </div>
            </div>
          </div>
          <button
            class="button primary"
            type="button"
            @click="createNewProfile('')"
          >
            <Plus class="button-icon" :size="13" />
            <span>{{ t("processing.tabNewProfile") }}</span>
          </button>
        </template>
      </div>
    </StudioPanel>
  </main>
</template>
