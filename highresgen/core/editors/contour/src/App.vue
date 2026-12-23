<template>
  <main>
    <section class="workbench">
      <aside class="sidebar">
        <mapping-panel
          class="mapping-browser"
          show-filters="false"
          show-actions="false"
        ></mapping-panel>

        <section class="panel edit-panel">
          <div class="panel-heading">
            <h2>编辑</h2>
            <button
              class="button button-primary save-contour"
              id="saveButton"
              type="button"
            >
              保存
            </button>
          </div>
          <div
            class="segmented"
            role="radiogroup"
            aria-label="绘制工具"
          >
            <button
              class="is-active"
              id="traceModeButton"
              type="button"
              role="radio"
              aria-checked="true"
            >
              画线
            </button>
            <button
              id="eraserModeButton"
              type="button"
              role="radio"
              aria-checked="false"
            >
              橡皮
            </button>
          </div>
          <div class="button-grid">
            <button
              class="button button-secondary"
              id="undoTraceButton"
              type="button"
              title="撤销最近一次画线、擦除或节点调整"
            >
              撤销
            </button>
            <button
              class="button button-secondary"
              id="redoButton"
              type="button"
              title="恢复刚刚撤销的操作"
            >
              重做
            </button>
          </div>
          <div class="field auto-cutout-field">
            <span class="field-label">自动抠图</span>
            <div
              class="auto-cutout-grid"
              id="autoCutoutGroup"
              role="group"
              aria-label="自动抠图方案"
            >
              <button
                class="button button-secondary auto-cutout-button"
                type="button"
                data-cutout-scheme="birefnet-portrait"
                title="BiRefNet 肖像：人像/发丝与头肩轮廓优先（MIT）"
              >
                BiRefNet 肖像
              </button>
              <button
                class="button button-secondary auto-cutout-button"
                type="button"
                data-cutout-scheme="birefnet-general"
                title="BiRefNet 通用：通用生物/武器/道具轮廓（MIT）"
              >
                BiRefNet 通用
              </button>
              <button
                class="button button-secondary auto-cutout-button"
                type="button"
                data-cutout-scheme="birefnet-union"
                title="BiRefNet 联合：肖像与通用并集，减少配饰漏抠（MIT）"
              >
                BiRefNet 联合
              </button>
              <button
                class="button button-secondary auto-cutout-button"
                type="button"
                data-cutout-scheme="projection"
                title="投影抠图：内置 C++ 投影与背景分离（零显存）"
              >
                投影抠图
              </button>
              <button
                class="button button-secondary auto-cutout-button"
                type="button"
                data-cutout-scheme="grabcut"
                title="GrabCut：内置 C++ 图割前景分离（零显存）"
              >
                GrabCut
              </button>
              <button
                class="button button-secondary auto-cutout-button auto-cutout-ai"
                type="button"
                data-cutout-scheme="vlm-select"
                title="AI 智能优选：Qwen3-VL-8B 自动对比多路抠图结果并择优（Apache-2.0/MIT）"
              >
                AI 智能优选
              </button>
              <button
                class="button button-secondary auto-cutout-button auto-cutout-ai auto-cutout-span"
                type="button"
                data-cutout-scheme="vlm-sam2"
                title="VLM+SAM2 闭环：Qwen3-VL-8B 定位 + SAM 2.1 分割 + BiRefNet 细边 + VLM 自检修补（Apache-2.0/MIT）"
              >
                VLM+SAM2 闭环精抠
              </button>
            </div>
            <div
              class="auto-cutout-status"
              id="autoCutoutStatus"
              role="status"
            ></div>
          </div>
          <div class="contour-legend" aria-hidden="true">
            <span><i class="legend-guide"></i>待确认引导线</span>
            <span><i class="legend-open"></i>未闭合绘制线</span>
            <span><i class="legend-closed"></i>闭合绘制线</span>
            <span><i class="legend-node pending"></i>未连接端点</span>
            <span><i class="legend-node connected"></i>已连接端点</span>
          </div>
        </section>

        <section class="panel display-panel">
          <h2>显示</h2>
          <div class="view-tabs" role="group" aria-label="预览方式">
            <button
              class="is-active"
              id="viewOriginalButton"
              type="button"
              aria-pressed="true"
            >
              合成图
            </button>
            <button
              id="viewCutoutButton"
              type="button"
              aria-pressed="false"
            >
              抠图
            </button>
            <button
              id="viewMaskButton"
              type="button"
              aria-pressed="false"
            >
              蒙版
            </button>
          </div>
          <div class="field">
            <span class="field-label">画布缩放</span>
            <div class="zoom-group" role="group" aria-label="画布缩放">
              <button data-zoom="1" type="button" aria-pressed="false">
                1×
              </button>
              <button
                class="is-active"
                data-zoom="2"
                type="button"
                aria-pressed="true"
              >
                2×
              </button>
              <button data-zoom="3" type="button" aria-pressed="false">
                3×
              </button>
              <button data-zoom="4" type="button" aria-pressed="false">
                4×
              </button>
            </div>
          </div>
        </section>

        <section class="panel adjustment-panel">
          <h2>调节</h2>
          <div class="field adjustment-eraser">
            <span class="field-label">橡皮大小</span>
            <div class="range-row">
              <input
                id="eraserRadius"
                type="range"
                min="2"
                max="24"
                step="1"
                value="8"
              >
              <span class="readout" id="eraserRadiusValue">8 px</span>
            </div>
          </div>
          <div class="field">
            <span class="field-label">搜索距离</span>
            <div class="range-row">
              <input
                id="snapRadius"
                type="range"
                min="2"
                max="24"
                step="1"
                value="7"
              >
              <span class="readout" id="snapRadiusValue">7 px</span>
            </div>
          </div>
          <div class="field">
            <span class="field-label">贴近原线</span>
            <div class="range-row">
              <input
                id="snapBias"
                type="range"
                min="0"
                max="20"
                step="1"
                value="4"
              >
              <span class="readout" id="snapBiasValue">4</span>
            </div>
          </div>
        </section>
      </aside>

      <section class="workspace loading" id="workspace">
        <div class="canvas-layout">
          <div class="viewport" id="viewport">
            <h2 class="preview-title">画布</h2>
            <div class="canvas-viewport">
              <div class="canvas-stage" id="canvasStage">
                <canvas id="imageCanvas" width="232" height="256"></canvas>
                <canvas id="overlayCanvas" width="234" height="258"></canvas>
              </div>
            </div>
          </div>
          <aside class="reference-stack" aria-label="参考图">
            <section
              class="reference-panel"
              aria-labelledby="lowReferenceTitle"
            >
              <h2 id="lowReferenceTitle">低清图 64 × 64</h2>
              <div class="reference-preview">
                <canvas id="lowCanvas" width="232" height="256"></canvas>
              </div>
              <label class="check-row">
                <input id="showLowOverlay" type="checkbox">
                叠加到主图
              </label>
            </section>
            <section
              class="reference-panel"
              aria-labelledby="factionBackgroundTitle"
            >
              <h2 id="factionBackgroundTitle">同阵营背景</h2>
              <div class="reference-preview">
                <canvas
                  id="factionBackgroundCanvas"
                  width="232"
                  height="256"
                ></canvas>
              </div>
              <label class="check-row">
                <input id="showFactionOverlay" type="checkbox">
                叠加到主图
              </label>
            </section>
          </aside>
        </div>
        <div class="workspace-footer">
          <span id="frameSummary">第 8 帧</span>
          <span id="contourSummary">轮廓节点 0</span>
          <span
            class="status"
            id="status"
            role="status"
            aria-live="polite"
          ></span>
        </div>
      </section>
    </section>

    <div hidden aria-hidden="true">
      <button id="previousButton" type="button">上一帧</button>
      <input id="frameInput" type="number" min="0" max="150" step="1" value="8">
      <button id="nextButton" type="button">下一帧</button>
      <div id="issueGrid"></div>
      <button id="drawModeButton" type="button"></button>
      <button id="dragModeButton" type="button"></button>
      <button id="deleteNodeButton" type="button"></button>
    </div>
  </main>
</template>
