import { clamp01 } from "./format.js";

let cachedScrollbarSize = 0;

function nativeScrollbarSize() {
  if (cachedScrollbarSize > 0) {
    return cachedScrollbarSize;
  }
  const probe = document.createElement("div");
  probe.style.cssText =
    "position:absolute;top:-9999px;width:100px;height:100px;overflow:scroll;visibility:hidden;";
  document.body.append(probe);
  const measured = probe.offsetWidth - probe.clientWidth;
  probe.remove();
  cachedScrollbarSize = measured > 0 ? measured : 14;
  return cachedScrollbarSize;
}

export function computeDualPaneLayout(
  availW,
  availH,
  leftPanelW,
  leftPanelH,
  dividerW = 2,
  rightPanelW = leftPanelW,
  rightPanelH = leftPanelH,
  hasExtraLeft = false
) {
  const sb = nativeScrollbarSize();
  const slot = sb + 2;
  const safeAvailW = Math.max(40, Math.floor(availW));
  const safeAvailH = Math.max(40, Math.floor(availH));
  const maxPanelH = Math.max(leftPanelH, rightPanelH);
  const totalDividerW = hasExtraLeft ? dividerW * 2 : dividerW;
  const totalPanelW = (hasExtraLeft ? leftPanelW * 2 : leftPanelW) + rightPanelW;
  let needX = totalPanelW + totalDividerW > safeAvailW;
  let needY = maxPanelH > safeAvailH;
  const computePanes = (contentW, contentH) => {
    const usableW = Math.max(hasExtraLeft ? 3 : 2, contentW - totalDividerW);
    let extraLeftPaneW = 0;
    let leftPaneW;
    let rightPaneW;
    if (hasExtraLeft) {
      const thirdW = Math.max(1, Math.floor(usableW / 3));
      if (leftPanelW * 2 + rightPanelW <= usableW) {
        extraLeftPaneW = leftPanelW;
        leftPaneW = leftPanelW;
        rightPaneW = rightPanelW;
      } else if (leftPanelW <= thirdW) {
        extraLeftPaneW = leftPanelW;
        leftPaneW = leftPanelW;
        rightPaneW = Math.min(
          rightPanelW,
          Math.max(1, usableW - extraLeftPaneW - leftPaneW)
        );
      } else if (rightPanelW <= thirdW) {
        rightPaneW = rightPanelW;
        const remain = Math.max(2, usableW - rightPaneW);
        extraLeftPaneW = Math.min(
          leftPanelW,
          Math.max(1, Math.floor(remain / 2))
        );
        leftPaneW = Math.min(
          leftPanelW,
          Math.max(1, remain - extraLeftPaneW)
        );
      } else {
        extraLeftPaneW = thirdW;
        leftPaneW = thirdW;
        rightPaneW = Math.max(1, usableW - extraLeftPaneW - leftPaneW);
      }
    } else {
      const halfW = Math.max(1, Math.floor(usableW / 2));
      if (leftPanelW + rightPanelW <= usableW) {
        leftPaneW = leftPanelW;
        rightPaneW = rightPanelW;
      } else if (leftPanelW <= halfW) {
        leftPaneW = leftPanelW;
        rightPaneW = Math.min(rightPanelW, Math.max(1, usableW - leftPaneW));
      } else if (rightPanelW <= halfW) {
        rightPaneW = rightPanelW;
        leftPaneW = Math.min(leftPanelW, Math.max(1, usableW - rightPaneW));
      } else {
        leftPaneW = halfW;
        rightPaneW = Math.max(1, usableW - halfW);
      }
    }
    const leftPaneH = Math.min(leftPanelH, Math.max(1, contentH));
    const rightPaneH = Math.min(rightPanelH, Math.max(1, contentH));
    return { extraLeftPaneW, leftPaneW, leftPaneH, rightPaneW, rightPaneH };
  };
  let panes;
  for (let pass = 0; pass < 3; pass += 1) {
    const contentW = Math.max(20, safeAvailW - (needY ? slot : 0));
    const contentH = Math.max(20, safeAvailH - (needX ? slot : 0));
    panes = computePanes(contentW, contentH);
    needX = (hasExtraLeft && leftPanelW > panes.extraLeftPaneW)
      || leftPanelW > panes.leftPaneW
      || rightPanelW > panes.rightPaneW;
    needY = leftPanelH > panes.leftPaneH || rightPanelH > panes.rightPaneH;
  }
  const extraLeftMaxOffsetX = hasExtraLeft
    ? Math.max(0, leftPanelW - panes.extraLeftPaneW)
    : 0;
  const leftMaxOffsetX = Math.max(0, leftPanelW - panes.leftPaneW);
  const rightMaxOffsetX = Math.max(0, rightPanelW - panes.rightPaneW);
  const leftMaxOffsetY = Math.max(0, leftPanelH - panes.leftPaneH);
  const rightMaxOffsetY = Math.max(0, rightPanelH - panes.rightPaneH);
  return {
    paneW: Math.max(panes.extraLeftPaneW, panes.leftPaneW, panes.rightPaneW),
    paneH: Math.max(panes.leftPaneH, panes.rightPaneH),
    extraLeftPaneW: panes.extraLeftPaneW,
    leftPaneW: panes.leftPaneW,
    leftPaneH: panes.leftPaneH,
    rightPaneW: panes.rightPaneW,
    rightPaneH: panes.rightPaneH,
    extraLeftMaxOffsetX,
    leftMaxOffsetX,
    rightMaxOffsetX,
    leftMaxOffsetY,
    rightMaxOffsetY,
    maxOffsetX: Math.max(extraLeftMaxOffsetX, leftMaxOffsetX, rightMaxOffsetX),
    maxOffsetY: Math.max(leftMaxOffsetY, rightMaxOffsetY),
    totalDividerW,
    needX,
    needY,
    scrollbarSize: sb,
  };
}

export function createDualPaneScrollbars() {
  const scrollY = document.createElement("div");
  scrollY.className = "side-by-side-scrollbar-y";
  scrollY.hidden = true;
  const spacerY = document.createElement("div");
  spacerY.className = "side-by-side-scrollbar-y-spacer";
  scrollY.append(spacerY);

  const scrollX = document.createElement("div");
  scrollX.className = "side-by-side-scrollbar-x";
  scrollX.hidden = true;
  const spacerX = document.createElement("div");
  spacerX.className = "side-by-side-scrollbar-x-spacer";
  scrollX.append(spacerX);

  return { scrollX, spacerX, scrollY, spacerY };
}

function offsetFromFocusedPan(pan, maxOffset, focusOffset) {
  if (maxOffset <= 0) {
    return 0;
  }
  const p = clamp01(pan);
  const f = Math.min(maxOffset, Math.max(0, focusOffset));
  if (p <= 0.5) {
    return Math.round(f * (p * 2));
  }
  return Math.round(f + (maxOffset - f) * ((p - 0.5) * 2));
}

function focusedPanFromOffset(offset, maxOffset, focusOffset) {
  if (maxOffset <= 0) {
    return 0.5;
  }
  const clamped = Math.min(maxOffset, Math.max(0, offset));
  const f = Math.min(maxOffset, Math.max(0, focusOffset));
  if (clamped <= f) {
    return f > 0 ? 0.5 * (clamped / f) : 0.5;
  }
  const tail = maxOffset - f;
  return tail > 0 ? 0.5 + 0.5 * ((clamped - f) / tail) : 1;
}

export function attachDualPaneSync({
  stage,
  extraLeftPane = null,
  extraLeftSurface = null,
  extraLeftDivider = null,
  leftPane,
  rightPane,
  leftSurface,
  rightSurface,
  divider,
  scrollX,
  spacerX,
  scrollY,
  spacerY,
  getPan,
  setPan,
  onCtrlWheel,
}) {
  const hasExtraLeft = Boolean(extraLeftPane && extraLeftSurface);
  const syncState = {
    paneW: 1,
    paneH: 1,
    leftPaneH: 1,
    rightPaneH: 1,
    panelW: 1,
    panelH: 1,
    extraLeftMaxOffsetX: 0,
    leftMaxOffsetX: 0,
    rightMaxOffsetX: 0,
    leftMaxOffsetY: 0,
    rightMaxOffsetY: 0,
    extraLeftFocusOffsetX: 0,
    leftFocusOffsetX: 0,
    rightFocusOffsetX: 0,
    leftFocusOffsetY: 0,
    rightFocusOffsetY: 0,
    leftFocusY: 0,
    rightFocusY: 0,
    alignFocusY: false,
    focusOffsetX: 0,
    focusOffsetY: 0,
    maxOffsetX: 0,
    maxOffsetY: 0,
    panX: 0.5,
    panY: 0.5,
    offsetX: 0,
    offsetY: 0,
    lastBarScrollX: -1,
    lastBarScrollY: -1,
  };

  const applyTransform = () => {
    const leftX = offsetFromFocusedPan(
      syncState.panX,
      syncState.leftMaxOffsetX,
      syncState.leftFocusOffsetX
    );
    const leftY = offsetFromFocusedPan(
      syncState.panY,
      syncState.leftMaxOffsetY,
      syncState.leftFocusOffsetY
    );
    const rightX = offsetFromFocusedPan(
      syncState.panX,
      syncState.rightMaxOffsetX,
      syncState.rightFocusOffsetX
    );
    const rightY = offsetFromFocusedPan(
      syncState.panY,
      syncState.rightMaxOffsetY,
      syncState.rightFocusOffsetY
    );
    if (hasExtraLeft) {
      const extraLeftX = offsetFromFocusedPan(
        syncState.panX,
        syncState.extraLeftMaxOffsetX,
        syncState.extraLeftFocusOffsetX
      );
      extraLeftSurface.style.transform = `translate(${-extraLeftX}px, ${-leftY}px)`;
    }
    leftSurface.style.transform = `translate(${-leftX}px, ${-leftY}px)`;
    rightSurface.style.transform = `translate(${-rightX}px, ${-rightY}px)`;

    if (syncState.alignFocusY) {
      const visibleLeftY = syncState.leftFocusY - leftY;
      const visibleRightY = syncState.rightFocusY - rightY;
      let leftMarginTop = 0;
      let rightMarginTop = 0;
      if (syncState.leftMaxOffsetY === 0 && syncState.rightMaxOffsetY === 0) {
        const topReach = Math.max(visibleLeftY, visibleRightY);
        leftMarginTop = Math.max(0, Math.round(topReach - visibleLeftY));
        rightMarginTop = Math.max(0, Math.round(topReach - visibleRightY));
      } else if (syncState.leftPaneH < syncState.rightPaneH) {
        leftMarginTop = Math.min(
          syncState.rightPaneH - syncState.leftPaneH,
          Math.max(0, Math.round(visibleRightY - visibleLeftY))
        );
      } else if (syncState.rightPaneH < syncState.leftPaneH) {
        rightMarginTop = Math.min(
          syncState.leftPaneH - syncState.rightPaneH,
          Math.max(0, Math.round(visibleLeftY - visibleRightY))
        );
      }
      if (hasExtraLeft) {
        extraLeftPane.style.marginTop = leftMarginTop > 0 ? `${leftMarginTop}px` : "";
      }
      leftPane.style.marginTop = leftMarginTop > 0 ? `${leftMarginTop}px` : "";
      rightPane.style.marginTop = rightMarginTop > 0 ? `${rightMarginTop}px` : "";
    } else {
      if (hasExtraLeft) {
        extraLeftPane.style.marginTop = "";
      }
      leftPane.style.marginTop = "";
      rightPane.style.marginTop = "";
    }
  };

  const syncBarsFromOffset = () => {
    if (!scrollX.hidden) {
      const maxBarX = Math.max(0, scrollX.scrollWidth - scrollX.clientWidth);
      const targetX = syncState.maxOffsetX > 0
        ? Math.round((syncState.offsetX / syncState.maxOffsetX) * maxBarX)
        : 0;
      if (scrollX.scrollLeft !== targetX) {
        syncState.lastBarScrollX = targetX;
        scrollX.scrollLeft = targetX;
      }
    }
    if (!scrollY.hidden) {
      const maxBarY = Math.max(0, scrollY.scrollHeight - scrollY.clientHeight);
      const targetY = syncState.maxOffsetY > 0
        ? Math.round((syncState.offsetY / syncState.maxOffsetY) * maxBarY)
        : 0;
      if (scrollY.scrollTop !== targetY) {
        syncState.lastBarScrollY = targetY;
        scrollY.scrollTop = targetY;
      }
    }
  };

  const setOffset = (nextX, nextY, syncBars = true) => {
    syncState.offsetX = Math.min(
      syncState.maxOffsetX,
      Math.max(0, Math.round(nextX))
    );
    syncState.offsetY = Math.min(
      syncState.maxOffsetY,
      Math.max(0, Math.round(nextY))
    );
    const prevPan = getPan();
    syncState.panX = syncState.maxOffsetX > 0
      ? focusedPanFromOffset(
        syncState.offsetX,
        syncState.maxOffsetX,
        syncState.focusOffsetX
      )
      : clamp01(prevPan.x);
    syncState.panY = syncState.maxOffsetY > 0
      ? focusedPanFromOffset(
        syncState.offsetY,
        syncState.maxOffsetY,
        syncState.focusOffsetY
      )
      : clamp01(prevPan.y);
    setPan(syncState.panX, syncState.panY);
    applyTransform();
    if (syncBars) {
      syncBarsFromOffset();
    }
  };

  const layout = (availW, availH, panelW, panelH, options = {}) => {
    const rightPanelW = options.rightPanelW || panelW;
    const rightPanelH = options.rightPanelH || panelH;
    const dividerW = options.gapW ?? (divider ? 2 : 0);
    const metrics = computeDualPaneLayout(
      availW,
      availH,
      panelW,
      panelH,
      dividerW,
      rightPanelW,
      rightPanelH,
      hasExtraLeft
    );
    const leftFocusX = options.leftFocusX ?? panelW / 2;
    const leftFocusY = options.leftFocusY ?? panelH / 2;
    const rightFocusX = options.rightFocusX ?? rightPanelW / 2;
    const rightFocusY = options.rightFocusY ?? rightPanelH / 2;

    syncState.paneW = metrics.paneW;
    syncState.paneH = metrics.paneH;
    syncState.leftPaneH = metrics.leftPaneH;
    syncState.rightPaneH = metrics.rightPaneH;
    syncState.panelW = Math.max(panelW, rightPanelW);
    syncState.panelH = Math.max(panelH, rightPanelH);
    syncState.extraLeftMaxOffsetX = metrics.extraLeftMaxOffsetX;
    syncState.leftMaxOffsetX = metrics.leftMaxOffsetX;
    syncState.rightMaxOffsetX = metrics.rightMaxOffsetX;
    syncState.leftMaxOffsetY = metrics.leftMaxOffsetY;
    syncState.rightMaxOffsetY = metrics.rightMaxOffsetY;
    syncState.extraLeftFocusOffsetX = hasExtraLeft
      ? Math.min(
        metrics.extraLeftMaxOffsetX,
        Math.max(0, Math.round(leftFocusX - metrics.extraLeftPaneW / 2))
      )
      : 0;
    syncState.leftFocusOffsetX = Math.min(
      metrics.leftMaxOffsetX,
      Math.max(0, Math.round(leftFocusX - metrics.leftPaneW / 2))
    );
    syncState.rightFocusOffsetX = Math.min(
      metrics.rightMaxOffsetX,
      Math.max(0, Math.round(rightFocusX - metrics.rightPaneW / 2))
    );
    syncState.leftFocusOffsetY = Math.min(
      metrics.leftMaxOffsetY,
      Math.max(0, Math.round(leftFocusY - metrics.leftPaneH / 2))
    );
    syncState.rightFocusOffsetY = Math.min(
      metrics.rightMaxOffsetY,
      Math.max(0, Math.round(rightFocusY - metrics.rightPaneH / 2))
    );
    syncState.leftFocusY = leftFocusY;
    syncState.rightFocusY = rightFocusY;
    syncState.alignFocusY = Boolean(options.alignFocusY);
    syncState.maxOffsetX = metrics.maxOffsetX;
    syncState.maxOffsetY = metrics.maxOffsetY;
    if (
      metrics.rightMaxOffsetX >= metrics.leftMaxOffsetX
      && metrics.rightMaxOffsetX >= metrics.extraLeftMaxOffsetX
    ) {
      syncState.focusOffsetX = syncState.rightFocusOffsetX;
    } else if (metrics.extraLeftMaxOffsetX > metrics.leftMaxOffsetX) {
      syncState.focusOffsetX = syncState.extraLeftFocusOffsetX;
    } else {
      syncState.focusOffsetX = syncState.leftFocusOffsetX;
    }
    syncState.focusOffsetY =
      metrics.rightMaxOffsetY >= metrics.leftMaxOffsetY
        ? syncState.rightFocusOffsetY
        : syncState.leftFocusOffsetY;

    if (hasExtraLeft) {
      extraLeftPane.style.width = `${metrics.extraLeftPaneW}px`;
      extraLeftPane.style.height = `${metrics.leftPaneH}px`;
      extraLeftSurface.style.width = `${panelW}px`;
      extraLeftSurface.style.height = `${panelH}px`;
    }
    if (extraLeftDivider) {
      extraLeftDivider.style.height = `${metrics.paneH}px`;
    }
    leftPane.style.width = `${metrics.leftPaneW}px`;
    leftPane.style.height = `${metrics.leftPaneH}px`;
    rightPane.style.width = `${metrics.rightPaneW}px`;
    rightPane.style.height = `${metrics.rightPaneH}px`;
    leftSurface.style.width = `${panelW}px`;
    leftSurface.style.height = `${panelH}px`;
    rightSurface.style.width = `${rightPanelW}px`;
    rightSurface.style.height = `${rightPanelH}px`;
    if (divider) {
      divider.style.height = `${metrics.paneH}px`;
    }

    const pannable = metrics.needX || metrics.needY;
    stage.classList.toggle("is-pannable", pannable);

    const pan = getPan();
    syncState.panX = clamp01(pan.x);
    syncState.panY = clamp01(pan.y);
    syncState.offsetX = offsetFromFocusedPan(
      syncState.panX,
      syncState.maxOffsetX,
      syncState.focusOffsetX
    );
    syncState.offsetY = offsetFromFocusedPan(
      syncState.panY,
      syncState.maxOffsetY,
      syncState.focusOffsetY
    );
    applyTransform();

    const barW =
      metrics.extraLeftPaneW
      + metrics.leftPaneW
      + metrics.rightPaneW
      + metrics.totalDividerW;
    if (metrics.needX) {
      scrollX.hidden = false;
      scrollX.style.width = `${barW}px`;
      scrollX.style.height = `${metrics.scrollbarSize}px`;
      const widthRatio = Math.max(
        hasExtraLeft ? panelW / Math.max(1, metrics.extraLeftPaneW) : 0,
        panelW / Math.max(1, metrics.leftPaneW),
        rightPanelW / Math.max(1, metrics.rightPaneW)
      );
      spacerX.style.width = `${Math.max(
        barW + 1,
        Math.round(barW * widthRatio)
      )}px`;
    } else {
      scrollX.hidden = true;
    }

    if (metrics.needY) {
      scrollY.hidden = false;
      scrollY.style.width = `${metrics.scrollbarSize}px`;
      scrollY.style.height = `${metrics.paneH}px`;
      spacerY.style.height = `${Math.max(
        metrics.paneH + 1,
        panelH,
        rightPanelH
      )}px`;
    } else {
      scrollY.hidden = true;
    }

    syncBarsFromOffset();
    return metrics;
  };

  scrollX.addEventListener("scroll", () => {
    if (
      syncState.lastBarScrollX >= 0
      && scrollX.scrollLeft === syncState.lastBarScrollX
    ) {
      syncState.lastBarScrollX = -1;
      return;
    }
    syncState.lastBarScrollX = -1;
    const maxBarX = Math.max(0, scrollX.scrollWidth - scrollX.clientWidth);
    if (maxBarX <= 0 || syncState.maxOffsetX <= 0) {
      return;
    }
    const ratio = clamp01(scrollX.scrollLeft / maxBarX);
    syncState.offsetX = Math.round(ratio * syncState.maxOffsetX);
    syncState.panX = focusedPanFromOffset(
      syncState.offsetX,
      syncState.maxOffsetX,
      syncState.focusOffsetX
    );
    setPan(syncState.panX, getPan().y);
    applyTransform();
  });

  scrollY.addEventListener("scroll", () => {
    if (
      syncState.lastBarScrollY >= 0
      && scrollY.scrollTop === syncState.lastBarScrollY
    ) {
      syncState.lastBarScrollY = -1;
      return;
    }
    syncState.lastBarScrollY = -1;
    const maxBarY = Math.max(0, scrollY.scrollHeight - scrollY.clientHeight);
    if (maxBarY <= 0 || syncState.maxOffsetY <= 0) {
      return;
    }
    const ratio = clamp01(scrollY.scrollTop / maxBarY);
    syncState.offsetY = Math.round(ratio * syncState.maxOffsetY);
    syncState.panY = focusedPanFromOffset(
      syncState.offsetY,
      syncState.maxOffsetY,
      syncState.focusOffsetY
    );
    setPan(getPan().x, syncState.panY);
    applyTransform();
  });

  let drag = null;
  stage.addEventListener("pointerdown", (event) => {
    if (
      event.button !== 0
      || (syncState.maxOffsetX <= 0 && syncState.maxOffsetY <= 0)
    ) {
      return;
    }
    event.stopPropagation();
    drag = {
      x: event.clientX,
      y: event.clientY,
      offsetX: syncState.offsetX,
      offsetY: syncState.offsetY,
    };
    stage.classList.add("dragging");
    stage.setPointerCapture(event.pointerId);
  });
  stage.addEventListener("pointermove", (event) => {
    if (!drag) {
      return;
    }
    event.stopPropagation();
    setOffset(
      drag.offsetX - (event.clientX - drag.x),
      drag.offsetY - (event.clientY - drag.y)
    );
  });
  const finishDrag = (event) => {
    if (!drag) {
      return;
    }
    drag = null;
    stage.classList.remove("dragging");
    if (stage.hasPointerCapture(event.pointerId)) {
      stage.releasePointerCapture(event.pointerId);
    }
  };
  stage.addEventListener("pointerup", finishDrag);
  stage.addEventListener("pointercancel", finishDrag);

  stage.addEventListener("wheel", (event) => {
    if (event.ctrlKey) {
      if (typeof onCtrlWheel === "function") {
        onCtrlWheel(event);
      }
      return;
    }
    if (syncState.maxOffsetX <= 0 && syncState.maxOffsetY <= 0) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    let dx = event.deltaX;
    let dy = event.deltaY;
    if (syncState.maxOffsetY <= 0 && syncState.maxOffsetX > 0 && dx === 0) {
      dx = dy;
      dy = 0;
    } else if (event.shiftKey && dx === 0) {
      dx = dy;
      dy = 0;
    }
    setOffset(syncState.offsetX + dx, syncState.offsetY + dy);
  }, { passive: false });

  return { layout, setOffset, state: syncState };
}
