const DEF_PAIRING_API = "/mapping/def-pairing";

export const CANDIDATE_GROUP_NAMES = [
  "MOVING",
  "MOUSEON",
  "HOLDING",
  "HITTED",
  "DEFENCE",
  "DEATH",
  "DEATH_RANGED",
  "TURN_L",
  "TURN_R",
  "UNUSED_9",
  "UNUSED_10",
  "ATTACK_UP",
  "ATTACK_FRONT",
  "ATTACK_DOWN",
  "SHOOT_UP",
  "SHOOT_FRONT",
  "SHOOT_DOWN",
  "SPECIAL_UP",
  "SPECIAL_FRONT",
  "SPECIAL_DOWN",
  "MOVE_START",
  "MOVE_END",
];

export function defPairingUrl(endpoint, mod = "data", config = "", mapping = "") {
  const params = new URLSearchParams();
  params.set("mod", mod || "data");
  if (config) params.set("config", config);
  if (mapping) params.set("mapping", mapping);
  return `${DEF_PAIRING_API}/${endpoint}?${params.toString()}`;
}

export function normalizeDefBaseName(name) {
  return String(name || "").trim().replace(/\.def$/i, "").toUpperCase();
}

export function genericFrameReference(item, frameIndex) {
  const reference = item?.frames?.[frameIndex];
  return {
    group: Number(reference?.group ?? 0),
    frame: Number(reference?.frame ?? frameIndex),
  };
}

export function genericImageUrl(mod, item, frameIndex) {
  const reference = genericFrameReference(item, frameIndex);
  const resource = `${item.resourcePath}*${reference.group}_${reference.frame}`;
  return `/api/images/${encodeURIComponent(mod)}/${encodeURIComponent(resource)}?variant=original`;
}

export function buildGenericCreature(context, { dedupe = true } = {}) {
  const { mod, leftItem, rightItem, animation, pairs } = context;
  const singleLeftFrameIndex = Number.isInteger(context.singleLeftFrameIndex)
    ? context.singleLeftFrameIndex
    : null;
  const leftFrames = Array.isArray(leftItem.frames) && leftItem.frames.length
    ? leftItem.frames
    : [{ group: 0, frame: 0 }];
  const rightFrames = Array.isArray(rightItem.frames) && rightItem.frames.length
    ? rightItem.frames
    : [{ group: 0, frame: 0 }];
  const leftHashes = Array.isArray(leftItem.frameHashes)
    ? leftItem.frameHashes
    : [];
  const rightHashes = Array.isArray(rightItem.frameHashes)
    ? rightItem.frameHashes
    : [];
  const relatedPairs = pairs.filter((pair) => {
    if (Number(pair.leftId) !== Number(leftItem.id)) return false;
    if (singleLeftFrameIndex !== null) {
      return Number(pair.leftFrameIndex) === singleLeftFrameIndex;
    }
    return Number(pair.rightId) === Number(rightItem.id);
  });

  const mapFrames = [];
  const targetByHash = new Map();
  if (singleLeftFrameIndex !== null) {
    const safeIndex = Math.max(
      0,
      Math.min(leftFrames.length - 1, singleLeftFrameIndex)
    );
    const reference = genericFrameReference(leftItem, safeIndex);
    const hash = leftHashes[safeIndex] || `index:${safeIndex}`;
    const matchedPair =
      relatedPairs.find(
        (pair) =>
          Number(pair.leftFrameIndex) === safeIndex
          && Number(pair.rightId) === Number(rightItem.id)
      )
      || relatedPairs[0]
      || null;
    const sourceIndex = matchedPair ? Number(matchedPair.rightFrameIndex) : -1;
    mapFrames.push({
      key: `${reference.group}:${reference.frame}`,
      mapFrame: reference.frame,
      mapGroup: reference.group,
      mapFrames: [reference.frame],
      entries: [
        { group: reference.group, frame: reference.frame, frameIndex: safeIndex },
      ],
      hash,
      mapAsset: genericImageUrl(mod, leftItem, safeIndex),
      width: Math.max(1, Number(leftItem.width) || 1),
      height: Math.max(1, Number(leftItem.height) || 1),
      isIdle: false,
      current:
        matchedPair
        && Number(matchedPair.rightId) === Number(rightItem.id)
        && sourceIndex >= 0
        && sourceIndex < rightFrames.length
          ? genericFrameReference(rightItem, sourceIndex)
          : null,
    });
  } else {
    for (let index = 0; index < leftFrames.length; ++index) {
      const reference = genericFrameReference(leftItem, index);
      const hash = dedupe ? (leftHashes[index] || `index:${index}`) : `index:${index}`;
      let mapFrame = targetByHash.get(hash);
      if (!mapFrame) {
        mapFrame = {
          key: `${reference.group}:${reference.frame}`,
          mapFrame: reference.frame,
          mapGroup: reference.group,
          mapFrames: [],
          entries: [],
          hash,
          mapAsset: genericImageUrl(mod, leftItem, index),
          width: Math.max(1, Number(leftItem.width) || 1),
          height: Math.max(1, Number(leftItem.height) || 1),
          isIdle: false,
          current: null,
        };
        targetByHash.set(hash, mapFrame);
        mapFrames.push(mapFrame);
      }
      mapFrame.mapFrames.push(reference.frame);
      mapFrame.entries.push({
        group: reference.group,
        frame: reference.frame,
        frameIndex: index,
      });
    }
    if (dedupe && mapFrames.length) {
      const idle = mapFrames.reduce(
        (best, candidate) =>
          candidate.mapFrames.length > best.mapFrames.length ? candidate : best,
        mapFrames[0]
      );
      idle.isIdle = true;
    }
    for (const pair of relatedPairs) {
      const targetIndex = Number(pair.leftFrameIndex);
      const sourceIndex = Number(pair.rightFrameIndex);
      if (
        targetIndex < 0
        || targetIndex >= leftFrames.length
        || sourceIndex < 0
        || sourceIndex >= rightFrames.length
      ) {
        continue;
      }
      const hash = dedupe
        ? (leftHashes[targetIndex] || `index:${targetIndex}`)
        : `index:${targetIndex}`;
      const mapFrame = targetByHash.get(hash);
      if (mapFrame && mapFrame.current === null) {
        mapFrame.current = genericFrameReference(rightItem, sourceIndex);
      }
    }
  }

  const occurrencesByHash = new Map();
  for (let index = 0; index < rightFrames.length; ++index) {
    const reference = genericFrameReference(rightItem, index);
    const hash = rightHashes[index] || `index:${index}`;
    if (!occurrencesByHash.has(hash)) occurrencesByHash.set(hash, []);
    occurrencesByHash.get(hash).push({
      index,
      group: reference.group,
      frame: reference.frame,
    });
  }
  const framesByGroup = new Map();
  for (let index = 0; index < rightFrames.length; ++index) {
    const reference = genericFrameReference(rightItem, index);
    const hash = rightHashes[index] || `index:${index}`;
    const duplicates = (occurrencesByHash.get(hash) || [])
      .filter((occ) => occ.index !== index)
      .map((occ) => ({ group: occ.group, frame: occ.frame }));
    if (!framesByGroup.has(reference.group)) framesByGroup.set(reference.group, []);
    framesByGroup.get(reference.group).push({
      frame: reference.frame,
      hash,
      width: Math.max(1, Number(rightItem.width) || 1),
      height: Math.max(1, Number(rightItem.height) || 1),
      asset: genericImageUrl(mod, rightItem, index),
      duplicates,
    });
  }
  const candidateGroups = [...framesByGroup.entries()]
    .sort(([a], [b]) => a - b)
    .map(([group, frames]) => ({
      group,
      name: CANDIDATE_GROUP_NAMES[group] || String(group),
      frames,
    }));

  const horizontalFlip = singleLeftFrameIndex !== null
    ? Boolean(relatedPairs[0]?.process?.flipX)
    : Boolean(animation?.process?.flipX)
      || relatedPairs.some((pair) => Boolean(pair.process?.flipX));
  const mapAnimation = leftItem.name.replace(/\.DEF$/i, "");
  const combatAnimation = rightItem.name.replace(/\.DEF$/i, "");
  const singleRef = singleLeftFrameIndex !== null
    ? genericFrameReference(
      leftItem,
      Math.max(0, Math.min(leftFrames.length - 1, singleLeftFrameIndex))
    )
    : null;
  return {
    id: singleLeftFrameIndex !== null ? singleLeftFrameIndex : leftItem.id,
    name: singleRef ? `${mapAnimation} #${singleLeftFrameIndex}` : mapAnimation,
    mapAnimation: singleRef
      ? `${mapAnimation} ${singleRef.group}:${singleRef.frame}`
      : mapAnimation,
    combatAnimation,
    combatGroup: candidateGroups[0]?.group ?? 0,
    status: "ok",
    score: Number(animation?.score ?? 1),
    directionConfidence: 1,
    horizontalFlip,
    singleFrame: singleLeftFrameIndex !== null,
    singleLeftFrameIndex,
    flags: [],
    configOnly: false,
    mapFrames,
    candidateGroups,
  };
}

export function listGenericSchemeEntries(selection) {
  const leftItems = selection?.leftItems || [];
  const rightItems = selection?.rightItems || [];
  const leftById = new Map(leftItems.map((item) => [Number(item.id), item]));
  const rightById = new Map(rightItems.map((item) => [Number(item.id), item]));
  const animations = selection?.animations || [];
  const pairs = selection?.pairs || [];

  const entries = [];
  const animLeftIds = new Set();

  for (const anim of animations) {
    const left = leftById.get(Number(anim.leftId));
    const right = rightById.get(Number(anim.rightId));
    if (!left || !right) continue;
    const leftBase = String(left.name || "").replace(/\.DEF$/i, "");
    const rightBase = String(right.name || "").replace(/\.DEF$/i, "");
    animLeftIds.add(Number(left.id));
    entries.push({
      key: `anim:${left.id}:${right.id}`,
      kind: "animation",
      leftId: Number(left.id),
      rightId: Number(right.id),
      leftName: left.name,
      rightName: right.name,
      leftFrameIndex: null,
      flipX: Boolean(anim.process?.flipX),
      label: `${leftBase} → ${rightBase}`,
    });
  }

  const seenSingle = new Set();
  for (const pair of pairs) {
    const leftId = Number(pair.leftId);
    if (animLeftIds.has(leftId)) continue;
    const left = leftById.get(leftId);
    const right = rightById.get(Number(pair.rightId));
    if (!left || !right) continue;
    const rightFrameCount = Number(right.sourceFrameCount || right.frames?.length || 0);
    if (rightFrameCount <= 1) continue;
    const leftFrameIndex = Number(pair.leftFrameIndex);
    const key = `single:${leftId}:${leftFrameIndex}`;
    if (seenSingle.has(key)) continue;
    seenSingle.add(key);
    const ref = genericFrameReference(left, leftFrameIndex);
    const leftBase = String(left.name || "").replace(/\.DEF$/i, "");
    const rightBase = String(right.name || "").replace(/\.DEF$/i, "");
    entries.push({
      key,
      kind: "single",
      leftId,
      rightId: Number(right.id),
      leftName: left.name,
      rightName: right.name,
      leftFrameIndex,
      group: ref.group,
      frame: ref.frame,
      flipX: Boolean(pair.process?.flipX),
      label: `${leftBase} ${ref.group}:${ref.frame} → ${rightBase}`,
    });
  }

  return entries;
}

export function findGenericSingleFrame(
  selection,
  { leftName = "", rightName = "", leftId = NaN, rightId = NaN, leftFrameIndex = NaN } = {}
) {
  const leftItems = selection.leftItems || [];
  const rightItems = selection.rightItems || [];
  const leftById = new Map(leftItems.map((item) => [Number(item.id), item]));
  const rightById = new Map(rightItems.map((item) => [Number(item.id), item]));
  const pairs = selection.pairs || [];

  const targetLeftName = normalizeDefBaseName(leftName);
  const targetRightName = normalizeDefBaseName(rightName);
  let leftItem = targetLeftName
    ? leftItems.find((item) => normalizeDefBaseName(item.name) === targetLeftName) || null
    : null;
  if (!leftItem && Number.isFinite(leftId)) {
    leftItem = leftById.get(Number(leftId)) || null;
  }
  if (!leftItem) {
    return {
      animation: null,
      leftItems,
      rightItems,
      leftItem: null,
      rightItem: null,
      singleLeftFrameIndex: null,
      singleFrameEntries: [],
    };
  }

  const singleFrameEntries = pairs
    .filter((pair) => Number(pair.leftId) === Number(leftItem.id))
    .map((pair) => {
      const right = rightById.get(Number(pair.rightId));
      if (!right || Number(right.sourceFrameCount || right.frames?.length || 0) <= 1) {
        return null;
      }
      const ref = genericFrameReference(leftItem, Number(pair.leftFrameIndex));
      return {
        leftFrameIndex: Number(pair.leftFrameIndex),
        group: ref.group,
        frame: ref.frame,
        rightId: Number(right.id),
        rightName: right.name,
        flipX: Boolean(pair.process?.flipX),
        score: Number(pair.score ?? 1),
        process: pair.process || {},
      };
    })
    .filter(Boolean)
    .sort((a, b) => a.leftFrameIndex - b.leftFrameIndex);

  let resolvedIndex = Number.isInteger(leftFrameIndex) ? leftFrameIndex : NaN;
  let matchedEntry = Number.isInteger(resolvedIndex)
    ? singleFrameEntries.find((entry) => entry.leftFrameIndex === resolvedIndex) || null
    : null;
  if (!Number.isInteger(resolvedIndex)) {
    matchedEntry = singleFrameEntries[0] || null;
    resolvedIndex = matchedEntry ? matchedEntry.leftFrameIndex : 0;
  }

  let rightItem = matchedEntry
    ? rightById.get(Number(matchedEntry.rightId)) || null
    : null;
  if (!rightItem && targetRightName) {
    rightItem = rightItems.find(
      (item) => normalizeDefBaseName(item.name) === targetRightName
    ) || null;
  }
  if (!rightItem && Number.isFinite(rightId)) {
    rightItem = rightById.get(Number(rightId)) || null;
  }

  return {
    animation: rightItem
      ? {
        leftId: Number(leftItem.id),
        rightId: Number(rightItem.id),
        score: Number(matchedEntry?.score ?? 1),
        process: matchedEntry?.process || {},
      }
      : null,
    leftItems,
    rightItems,
    leftItem,
    rightItem,
    singleLeftFrameIndex: resolvedIndex,
    singleFrameEntries,
  };
}

export function findGenericAnimation(
  selection,
  { leftName = "", rightName = "", leftId = NaN, rightId = NaN } = {}
) {
  const leftItems = selection.leftItems || [];
  const rightItems = selection.rightItems || [];
  const leftById = new Map(leftItems.map((item) => [Number(item.id), item]));
  const rightById = new Map(rightItems.map((item) => [Number(item.id), item]));
  const animations = selection.animations || [];

  const targetLeftName = normalizeDefBaseName(leftName);
  const targetRightName = normalizeDefBaseName(rightName);
  let animation = null;
  if (targetLeftName) {
    if (targetRightName) {
      animation = animations.find((entry) => {
        const left = leftById.get(Number(entry.leftId));
        const right = rightById.get(Number(entry.rightId));
        return (
          normalizeDefBaseName(left?.name) === targetLeftName
          && normalizeDefBaseName(right?.name) === targetRightName
        );
      }) || null;
    }
    if (!animation) {
      animation = animations.find((entry) => {
        const left = leftById.get(Number(entry.leftId));
        return normalizeDefBaseName(left?.name) === targetLeftName;
      }) || null;
    }
  }
  if (!animation && Number.isFinite(leftId)) {
    animation = animations.find(
      (entry) =>
        Number(entry.leftId) === leftId
        && (!Number.isFinite(rightId) || Number(entry.rightId) === rightId)
    ) || null;
  }
  if (!animation && Number.isFinite(leftId)) {
    animation = animations.find((entry) => Number(entry.leftId) === leftId) || null;
  }
  if (!animation && animations.length) animation = animations[0];

  return {
    animation,
    leftItems,
    rightItems,
    leftItem: animation ? leftById.get(Number(animation.leftId)) || null : null,
    rightItem: animation ? rightById.get(Number(animation.rightId)) || null : null,
  };
}

export function syncGenericContextSelection(genericContext, selection, savedPairEntries) {
  if (!genericContext || !selection) return;
  const isSingleFrame = Number.isInteger(genericContext.singleLeftFrameIndex);
  const matched = isSingleFrame
    ? findGenericSingleFrame(selection, {
      leftName: genericContext.leftItem?.name || "",
      rightName: genericContext.rightItem?.name || "",
      leftId: Number(genericContext.leftItem?.id),
      rightId: Number(genericContext.rightItem?.id),
      leftFrameIndex: genericContext.singleLeftFrameIndex,
    })
    : findGenericAnimation(selection, {
      leftName: genericContext.leftItem?.name || "",
      rightName: genericContext.rightItem?.name || "",
      leftId: Number(genericContext.leftItem?.id),
      rightId: Number(genericContext.rightItem?.id),
    });
  const leftItems = matched.leftItems;
  const rightItems = matched.rightItems;
  const leftByName = new Map(
    leftItems.map((item) => [String(item.name || "").toUpperCase(), item])
  );
  const rightByName = new Map(
    rightItems.map((item) => [String(item.name || "").toUpperCase(), item])
  );
  const nextPairs = [];
  for (const entry of savedPairEntries || []) {
    const left = leftByName.get(String(entry.left || "").toUpperCase());
    const right = rightByName.get(String(entry.right || "").toUpperCase());
    if (!left || !right) continue;
    nextPairs.push({
      leftId: Number(left.id),
      leftFrameIndex: Number(entry.leftFrameIndex),
      rightId: Number(right.id),
      rightFrameIndex: Number(entry.rightFrameIndex),
      score: Number(entry.score || 0),
      locked: Boolean(entry.locked),
      cutoutMode: entry.cutoutMode || "none",
      process: entry.process || {},
    });
  }
  genericContext.data = { ...selection, pairs: nextPairs };
  genericContext.pairs = nextPairs;
  genericContext.leftItems = leftItems;
  genericContext.rightItems = rightItems;
  if (matched.leftItem) genericContext.leftItem = matched.leftItem;
  if (matched.rightItem) genericContext.rightItem = matched.rightItem;
  if (matched.animation) genericContext.animation = matched.animation;
  if (isSingleFrame && Array.isArray(matched.singleFrameEntries)) {
    genericContext.singleFrameEntries = matched.singleFrameEntries;
  }
}

export function buildGenericPairsPayload(
  genericContext,
  creature,
  effectiveMappingFn,
  selectionOverride = null
) {
  if (!genericContext) return { pairs: [] };
  const sourceData = selectionOverride || genericContext.data;
  const leftItems = sourceData?.leftItems || genericContext.leftItems || [];
  const rightItems = sourceData?.rightItems || genericContext.rightItems || [];
  const leftById = new Map(leftItems.map((item) => [Number(item.id), item]));
  const rightById = new Map(rightItems.map((item) => [Number(item.id), item]));
  const activeLeftName = normalizeDefBaseName(genericContext.leftItem?.name);
  const activeRightName = normalizeDefBaseName(genericContext.rightItem?.name);
  const activeLeftItem =
    leftItems.find((item) => normalizeDefBaseName(item.name) === activeLeftName)
    || leftById.get(Number(genericContext.leftItem?.id))
    || genericContext.leftItem;
  const activeRightItem =
    rightItems.find((item) => normalizeDefBaseName(item.name) === activeRightName)
    || rightById.get(Number(genericContext.rightItem?.id))
    || genericContext.rightItem;
  const activeLeftId = Number(activeLeftItem.id);
  const activeRightId = Number(activeRightItem.id);

  const makePairEntry = ({
    left,
    leftFrameIndex,
    right,
    rightFrameIndex,
    score,
    cutoutMode,
    process,
  }) => {
    if (!left || !right || leftFrameIndex < 0 || rightFrameIndex < 0) return null;
    const leftRef = genericFrameReference(left, leftFrameIndex);
    const rightRef = genericFrameReference(right, rightFrameIndex);
    return {
      left: left.name,
      leftFrameIndex,
      leftGroup: leftRef.group,
      leftFrame: leftRef.frame,
      right: right.name,
      rightFrameIndex,
      rightGroup: rightRef.group,
      rightFrame: rightRef.frame,
      score: Number(score || 0),
      locked: false,
      cutoutMode: cutoutMode || "none",
      process: process || {},
    };
  };

  const sourcePairs = sourceData?.pairs || [];
  const isSingleFrame = Number.isInteger(genericContext.singleLeftFrameIndex);
  const singleTargetFrameIndex = isSingleFrame
    ? genericContext.singleLeftFrameIndex
    : null;
  const activePairs = [];

  if (creature) {
    const existingForActive = sourcePairs.filter((pair) => {
      if (Number(pair.leftId) !== activeLeftId) return false;
      if (isSingleFrame) {
        return Number(pair.leftFrameIndex) === singleTargetFrameIndex;
      }
      return Number(pair.rightId) === activeRightId;
    });
    const existingByFrame = new Map(
      existingForActive.map((pair) => [Number(pair.leftFrameIndex), pair])
    );
    const templatePair = existingForActive[0] || null;
    const defaultAlgorithm = String(
      sourceData?.documentProcess?.algorithm || ""
    ).trim();
    const defaultCutoutMode = defaultAlgorithm.startsWith("special.")
      ? "builtin"
      : "none";

    for (const mapFrame of creature.mapFrames) {
      const mapping = effectiveMappingFn(creature, mapFrame);
      if (!mapping) continue;
      for (const entry of mapFrame.entries || []) {
        const rightFrameIndex = (activeRightItem.frames || []).findIndex(
          (ref) =>
            Number(ref.group ?? 0) === Number(mapping.group)
            && Number(ref.frame ?? 0) === Number(mapping.frame)
        );
        if (rightFrameIndex < 0) continue;
        const existing = existingByFrame.get(Number(entry.frameIndex));
        const process = { ...(existing?.process || templatePair?.process || {}) };
        if (
          isSingleFrame
          && existing
          && (
            Number(existing.rightId) !== activeRightId
            || Number(existing.rightFrameIndex) !== rightFrameIndex
          )
        ) {
          delete process.crop;
        }
        if (creature.horizontalFlip) process.flipX = true;
        const pairEntry = makePairEntry({
          left: activeLeftItem,
          leftFrameIndex: Number(entry.frameIndex),
          right: activeRightItem,
          rightFrameIndex,
          score:
            existing?.score
            ?? templatePair?.score
            ?? genericContext.animation?.score
            ?? 1,
          cutoutMode:
            existing?.cutoutMode
            || templatePair?.cutoutMode
            || defaultCutoutMode,
          process,
        });
        if (pairEntry) activePairs.push(pairEntry);
      }
    }
  }

  const payload = [];
  let insertedActive = false;
  for (const pair of sourcePairs) {
    const matchesTarget = isSingleFrame
      ? Number(pair.leftId) === activeLeftId
        && Number(pair.leftFrameIndex) === singleTargetFrameIndex
      : Number(pair.leftId) === activeLeftId;
    if (matchesTarget) {
      if (!insertedActive) {
        payload.push(...activePairs);
        insertedActive = true;
      }
      continue;
    }
    const pairEntry = makePairEntry({
      left: leftById.get(Number(pair.leftId)),
      leftFrameIndex: Number(pair.leftFrameIndex),
      right: rightById.get(Number(pair.rightId)),
      rightFrameIndex: Number(pair.rightFrameIndex),
      score: pair.score,
      cutoutMode: pair.cutoutMode,
      process: pair.process,
    });
    if (pairEntry) payload.push(pairEntry);
  }
  if (!insertedActive) payload.push(...activePairs);
  return { mapping: genericContext.mapping || "", pairs: payload };
}
