/**
 * 交互控制面板 —— 把 DOM 事件翻译成不可变 state 变更。
 * 所有物理计算都在 jones.js / ellipse-view.js 中完成，这里不复制任何公式。
 */

import {
  propagate,
  sourceJones,
  getSourcePreset,
  getElementMeta,
  getPreset,
  ELEMENT_TYPES,
} from './jones.js';

let stageSequence = 0;

export function createStage(type, angleDeg = null) {
  stageSequence += 1;
  const meta = getElementMeta(type);
  return {
    uid: `stage-${stageSequence}-${Math.random().toString(36).slice(2, 7)}`,
    type,
    angleDeg: angleDeg === null ? meta.defaultAngleDeg : normalizeInputAngle(angleDeg),
    locked: false,
  };
}

export const DEFAULT_STATE = {
  sourcePresetId: 'horizontal',
  globalPhaseDeg: 0,
  stages: [],
  activeStageUid: null,
};

export function updateState(state, mutate) {
  const draft = {
    ...state,
    stages: state.stages.map((stage) => ({ ...stage }),
    ),
  };
  mutate(draft);
  const stillExists = draft.stages.some((stage) => stage.uid === draft.activeStageUid);
  if (!stillExists) {
    draft.activeStageUid = draft.stages.length ? draft.stages[0].uid : null;
  }
  return draft;
}

export function createAppState() {
  return {
    ...DEFAULT_STATE,
    stages: [],
  };
}

export function clearStages(state) {
  return updateState(state, (draft) => {
    draft.stages = [];
    draft.activeStageUid = null;
  });
}

export function addStage(state, type, angleDeg = null, position = 'end') {
  getElementMeta(type);
  return updateState(state, (draft) => {
    const stage = createStage(type, angleDeg);
    if (position === 'start') {
      draft.stages.unshift(stage);
    } else if (typeof position === 'number' && Number.isFinite(position)) {
      const index = Math.max(0, Math.min(draft.stages.length, Math.round(position)));
      draft.stages.splice(index, 0, stage);
    } else {
      draft.stages.push(stage);
    }
    draft.activeStageUid = stage.uid;
  });
}

export function removeStage(state, uid) {
  return updateState(state, (draft) => {
    draft.stages = draft.stages.filter((stage) => stage.uid !== uid);
  });
}

export function moveStage(state, uid, direction) {
  return updateState(state, (draft) => {
    const index = draft.stages.findIndex((stage) => stage.uid === uid);
    if (index < 0) return;
    const target = index + direction;
    if (target < 0 || target >= draft.stages.length) return;
    const [stage] = draft.stages.splice(index, 1);
    draft.stages.splice(target, 0, stage);
    draft.activeStageUid = uid;
  });
}

export function setStageAngle(state, uid, angleDeg) {
  return updateState(state, (draft) => {
    const stage = draft.stages.find((candidate) => candidate.uid === uid);
    if (!stage) return;
    stage.angleDeg = normalizeInputAngle(angleDeg);
    draft.activeStageUid = uid;
  });
}

export function setStageType(state, uid, type) {
  return updateState(state, (draft) => {
    const stage = draft.stages.find((candidate) => candidate.uid === uid);
    if (!stage) return;
    getElementMeta(type);
    stage.type = type;
    draft.activeStageUid = uid;
  });
}

export function setActiveStage(state, uid) {
  return updateState(state, (draft) => {
    if (draft.stages.some((stage) => stage.uid === uid)) draft.activeStageUid = uid;
  });
}

export function setSourcePreset(state, presetId) {
  getSourcePreset(presetId);
  return updateState(state, (draft) => {
    draft.sourcePresetId = presetId;
  });
}

export function setGlobalPhase(state, phaseDeg) {
  const value = Number(phaseDeg);
  if (!Number.isFinite(value)) return state;
  return {
    ...state,
    globalPhaseDeg: ((value % 360) + 360) % 360,
  };
}

export function normalizeInputAngle(value) {
  const numeric = Number(value);
  if (!Number.isFinite(numeric)) return 0;
  let angle = ((numeric % 180) + 180) % 180;
  if (Math.abs(angle - 180) < 1e-9) angle = 0;
  return angle;
}

/* ------------------------------------------------------------------ */
/* 预设加载                                                            */
/* ------------------------------------------------------------------ */

function loadStageSpecs(specs) {
  return specs.map((spec) => {
    stageSequence += 1;
    return {
      uid: `stage-${stageSequence}-${Math.random().toString(36).slice(2, 7)}`,
      type: spec.type,
      angleDeg: normalizeInputAngle(spec.angleDeg),
      locked: false,
    };
  });
}

export function loadPreset(state, presetId, variant = 'primary') {
  const preset = getPreset(presetId);
  const specs = variant === 'alternate' && preset.alternateElements
    ? preset.alternateElements
    : preset.elements;
  return updateState(state, (draft) => {
    draft.sourcePresetId = preset.sourcePresetId;
    draft.globalPhaseDeg = 0;
    draft.stages = loadStageSpecs(specs);
    draft.activeStageUid = draft.stages[0]?.uid ?? null;
  });
}

/* ------------------------------------------------------------------ */
/* 视图计算                                                            */
/* ------------------------------------------------------------------ */

export function computeScene(state) {
  const jones = sourceJones(state.sourcePresetId, state.globalPhaseDeg);
  const result = propagate(state.stages, jones);
  return { jones, result, elements: state.stages };
}

/* ------------------------------------------------------------------ */
/* 拖拽放置                                                            */
/* ------------------------------------------------------------------ */

export const ELEMENT_MIME = 'application/x-polarization-element';

export function attachPaletteDragSource(element, type) {
  element.draggable = true;
  element.dataset.elementType = type;
  element.addEventListener('dragstart', (event) => {
    if (!event.dataTransfer) return;
    event.dataTransfer.effectAllowed = 'copy';
    event.dataTransfer.setData(ELEMENT_MIME, type);
    event.dataTransfer.setData('text/plain', type);
    element.classList.add('is-dragging');
    document.body.classList.add('dragging-element');
  });
  element.addEventListener('dragend', () => {
    element.classList.remove('is-dragging');
    document.body.classList.remove('dragging-element');
  });
}

export function attachDropTarget(container, handlers) {
  const { onDrop, onDragStateChange = () => {} } = handlers;
  const hasElementData = (event) => {
    const types = Array.from(event.dataTransfer?.types || []);
    return types.includes(ELEMENT_MIME) || types.includes('text/plain');
  };

  container.addEventListener('dragover', (event) => {
    if (!hasElementData(event)) return;
    event.preventDefault();
    event.dataTransfer.dropEffect = 'copy';
    container.classList.add('is-drop-target');
    onDragStateChange({ active: true, event });
  });

  container.addEventListener('dragenter', (event) => {
    if (!hasElementData(event)) return;
    event.preventDefault();
    container.classList.add('is-drop-target');
  });

  container.addEventListener('dragleave', (event) => {
    if (event.relatedTarget && container.contains(event.relatedTarget)) return;
    container.classList.remove('is-drop-target');
    onDragStateChange({ active: false, event });
  });

  container.addEventListener('drop', (event) => {
    event.preventDefault();
    container.classList.remove('is-drop-target');
    onDragStateChange({ active: false, event });
    const type = event.dataTransfer?.getData(ELEMENT_MIME)
      || event.dataTransfer?.getData('text/plain')
      || '';
    if (!ELEMENT_TYPES[type]) return;
    onDrop(type, event);
  });
}
