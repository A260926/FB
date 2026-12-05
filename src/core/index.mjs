/*!
 * 核心库 ESM 桶入口（Node ESM / 现代构建工具使用）。
 * 浏览器页面通过 index.html 的经典 <script> 直接加载同目录 UMD 模块（window.TS），
 * Node CJS 测试通过 require('./Station.js') 等使用；本文件为 ESM 命名导入提供稳定入口。
 *
 * 用法：
 *   import { Station, normalizeAxis, radialDeadzone, Scenarios } from './src/core/index.mjs';
 */
import mathApi from './math.js';
import sourcesApi from './sources.js';
import holdApi from './HoldRegistry.js';
import bindingApi from './BindingMap.js';
import actionsApi from './Actions.js';
import deviceApi from './DeviceManager.js';
import pipelineApi from './InputPipeline.js';
import recorderApi from './Recorder.js';
import stationApi from './Station.js';
import scenariosApi from './Scenarios.js';

export const {
  clamp, lerp, roundTo, finiteOr,
  normalizeStandard, normalizeAxis, calibrationFromSamples,
  applyAxisTransform, radialDeadzone, classifyDirection, processStick, SECTOR_LABEL
} = mathApi;

export const {
  normalizeKeyName, keyboardSource, padNamespace, padButtonSource, padAxisSource,
  padStickDirSource, virtualSource, parseSourceId, describeSource, KEY_LABELS
} = sourcesApi;

export const { HoldRegistry } = holdApi;
export const { BindingMap, RebindSession } = bindingApi;
export const {
  ACTION_DEFS, ACTION_MAP, DIRECTION_ACTIONS, LIGHT_ACTIONS,
  DEFAULT_KEYBOARD_BINDINGS, DEFAULT_VIRTUAL_BINDINGS, DPAD_BUTTONS, LIGHT_BUTTONS, DIR_KEYS,
  defaultPadBindings, staticDefaultBindings
} = actionsApi;
export const { DeviceManager, normalizeButtons, normalizeAxes } = deviceApi;
export const { InputPipeline, DEFAULT_OPTIONS } = pipelineApi;
export const { Recorder, ReplayPlayer, buildTimeline, cloneJSON, TRACE_VERSION } = recorderApi;
export const { Station, ManualFeed } = stationApi;
export const {
  FIXTURE_SAMPLE, ECC_CAL_X, ECC_CAL_Y, ECC_FP,
  SCENARIOS, applyStep, runScript, runScenarioVerification
} = scenariosApi;

export {
  mathApi as math,
  sourcesApi as Sources,
  holdApi as HoldRegistryModule,
  bindingApi as BindingMapModule,
  actionsApi as Actions,
  deviceApi as DeviceManagerModule,
  pipelineApi as InputPipelineModule,
  recorderApi as RecorderModule,
  stationApi as StationModule,
  scenariosApi as Scenarios
};

export default {
  math: mathApi,
  Sources: sourcesApi,
  HoldRegistry: holdApi.HoldRegistry,
  BindingMap: bindingApi.BindingMap,
  RebindSession: bindingApi.RebindSession,
  Actions: actionsApi,
  DeviceManager: deviceApi.DeviceManager,
  InputPipeline: pipelineApi.InputPipeline,
  Recorder: recorderApi.Recorder,
  ReplayPlayer: recorderApi.ReplayPlayer,
  Station: stationApi.Station,
  Scenarios: scenariosApi
};
