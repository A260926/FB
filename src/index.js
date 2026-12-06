import i18next from './i18next.js';

export { default as keyFromSelector } from './selector.js';
export { isSafeLanguageCode } from './utils.js';
export {
  default as LanguageSwitchSession,
  LanguageSwitchCancelledError,
  LANGUAGE_SWITCH_PENDING,
  LANGUAGE_SWITCH_COMMITTED,
  LANGUAGE_SWITCH_CANCELLED,
  LANGUAGE_SWITCH_FAILED,
  LANGUAGE_SWITCH_REASON_SUPERSEDED,
  LANGUAGE_SWITCH_REASON_DESTROYED,
  LANGUAGE_SWITCH_REASON_SIGNAL_ABORTED,
  LANGUAGE_SWITCH_REASON_USER_CANCELLED,
} from './LanguageSwitchSession.js';

// Alias spelling for the session class/error.
export { default as LanguageChangeSession } from './LanguageSwitchSession.js';
export { LanguageSwitchCancelledError as LanguageChangeCancelledError } from './LanguageSwitchSession.js';

export default i18next;

export const createInstance = i18next.createInstance;

export const dir = i18next.dir;
export const init = i18next.init;
export const loadResources = i18next.loadResources;
export const reloadResources = i18next.reloadResources;
export const use = i18next.use;
export const changeLanguage = i18next.changeLanguage;
export const changeLanguageSession = i18next.changeLanguageSession;
export const createLanguageSwitchSession = i18next.createLanguageSwitchSession;
export const createLanguageChangeSession = i18next.createLanguageChangeSession;
export const languageChangeSession = i18next.languageChangeSession;
export const changeLanguageWithSession = i18next.changeLanguageWithSession;
export const cancelLanguageSwitch = i18next.cancelLanguageSwitch;
export const destroy = i18next.destroy;
export const getFixedT = i18next.getFixedT;
export const t = i18next.t;
export const exists = i18next.exists;
export const setDefaultNamespace = i18next.setDefaultNamespace;
export const hasLoadedNamespace = i18next.hasLoadedNamespace;
export const loadNamespaces = i18next.loadNamespaces;
export const loadLanguages = i18next.loadLanguages;
