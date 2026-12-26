import { reactive } from "vue";

export const ALL_NODE_ID = "__all__";

export const animationChangesState = reactive({
  open: false,
  sourceLabel: "",
  totalDefCount: 0,
  classifiedCount: 0,
  skippedCount: 0,
  changes: [],
  treeRoot: null,
  selectedNodeId: ALL_NODE_ID,
  expandedIds: new Set(),
  search: "",
  directionFilter: "all",
  currentFileId: "",
  selectedIds: new Set(),
  busy: false,
  error: "",
  loadError: "",
  previewDetail: null,
  loadingPreview: false,
  previewFrame: 0,
  previewPlaying: false,
  previewFrameSrc: "",
});

export const animationChangesCallbacks = {
  loadDetail: null,
  frameImageUrl: null,
  onConfirm: null,
  onLocate: null,
};

function expandAllNodes(nodes, targetSet) {
  for (const node of nodes || []) {
    if (node.children?.length) {
      targetSet.add(node.id);
      expandAllNodes(node.children, targetSet);
    }
  }
}

export function buildFilteredChangeTree(treeRoot, changeIdSet, t) {
  const matchedIds = new Set();
  const visit = (node, parentPath) => {
    if (!node) return null;
    const isFileStructureRoot = Boolean(
      node.virtualGroup
      && !node.duplicateNode
      && (!Array.isArray(node.path) || node.path.length === 0)
    );
    const builtIn = Boolean(
      node.configuredRoot
      || node.virtualRoot
      || isFileStructureRoot
      || node.duplicateNode
    );
    const name = isFileStructureRoot
      ? t("tree.fileStructure")
      : String(node.name || "");
    const path = parentPath ? `${parentPath} / ${name}` : name;
    const directIds = [];
    for (const id of node.fileIds || []) {
      if (changeIdSet.has(id)) {
        directIds.push(id);
        matchedIds.add(id);
      }
    }
    const children = [];
    const subtreeIds = new Set(directIds);
    for (const child of node.children || []) {
      const filteredChild = visit(child, path);
      if (filteredChild) {
        children.push(filteredChild);
        for (const id of filteredChild.subtreeIds) {
          subtreeIds.add(id);
        }
      }
    }
    if (!subtreeIds.size) return null;
    return {
      id: String(node.id || path),
      name,
      path,
      builtIn,
      count: directIds.length,
      totalCount: subtreeIds.size,
      subtreeIds,
      children,
    };
  };

  const roots = [];
  if (treeRoot) {
    if (treeRoot.virtualRoot || treeRoot.configuredRoot) {
      const directRootIds = (treeRoot.fileIds || []).filter((id) => {
        if (changeIdSet.has(id)) {
          matchedIds.add(id);
          return true;
        }
        return false;
      });
      if (directRootIds.length) {
        roots.push({
          id: String(treeRoot.id || "root"),
          name: String(treeRoot.name || t("tree.rootFallback")),
          path: String(treeRoot.name || t("tree.rootFallback")),
          builtIn: true,
          count: directRootIds.length,
          totalCount: directRootIds.length,
          subtreeIds: new Set(directRootIds),
          children: [],
        });
      }
      for (const child of treeRoot.children || []) {
        const filtered = visit(child, "");
        if (filtered) roots.push(filtered);
      }
    } else {
      const filtered = visit(treeRoot, "");
      if (filtered) roots.push(filtered);
    }
  }

  const unmatchedIds = [...changeIdSet].filter((id) => !matchedIds.has(id));
  if (unmatchedIds.length) {
    const otherLabel = t("animationChanges.otherResources");
    roots.push({
      id: "__other__",
      name: otherLabel,
      path: otherLabel,
      builtIn: true,
      count: unmatchedIds.length,
      totalCount: unmatchedIds.length,
      subtreeIds: new Set(unmatchedIds),
      children: [],
    });
  }
  return roots;
}

export function openAnimationChangesPanel(options = {}, t = (k) => k) {
  animationChangesCallbacks.loadDetail = options.loadDetail || null;
  animationChangesCallbacks.frameImageUrl = options.frameImageUrl || null;
  animationChangesCallbacks.onConfirm = options.onConfirm || null;
  animationChangesCallbacks.onLocate = options.onLocate || null;

  animationChangesState.sourceLabel = String(options.sourceLabel || "");
  animationChangesState.totalDefCount = Number(options.totalDefCount || 0);
  animationChangesState.classifiedCount = Number(options.classifiedCount || 0);
  animationChangesState.skippedCount = Number(options.skippedCount || 0);
  animationChangesState.changes = Array.isArray(options.changes)
    ? options.changes.map((item) => ({ ...item }))
    : [];
  animationChangesState.treeRoot = options.treeRoot || null;
  animationChangesState.selectedNodeId = ALL_NODE_ID;
  animationChangesState.search = "";
  animationChangesState.directionFilter = "all";
  animationChangesState.selectedIds = new Set(
    animationChangesState.changes.map((item) => item.id)
  );
  animationChangesState.busy = false;
  animationChangesState.error = "";
  animationChangesState.loadError = "";
  animationChangesState.previewDetail = null;
  animationChangesState.loadingPreview = false;
  animationChangesState.previewFrame = 0;
  animationChangesState.previewPlaying = false;
  animationChangesState.previewFrameSrc = "";

  const changeIdSet = new Set(animationChangesState.changes.map((item) => item.id));
  const filteredGroups = buildFilteredChangeTree(
    animationChangesState.treeRoot,
    changeIdSet,
    t
  );
  const expanded = new Set();
  expandAllNodes(filteredGroups, expanded);
  animationChangesState.expandedIds = expanded;
  animationChangesState.currentFileId = animationChangesState.changes[0]?.id || "";
  animationChangesState.open = true;
}

export function closeAnimationChangesPanel() {
  if (animationChangesState.busy) return;
  animationChangesState.open = false;
}
