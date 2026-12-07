// Async translation path for tAsync(). It mirrors Interpolator.interpolate/nest and
// Translator.translate/extendTranslation, but every custom formatter (services.formatter.add)
// and every nested $t() lookup may return a Promise. Nothing is stringified or HTML-escaped
// until the whole format chain and every nesting has settled, so a Promise or an intermediate
// value can never end up in the returned text.
//
// Language and interpolation configuration (delimiters, escapeValue, ...) are snapshotted when
// the call starts: changing the instance language while a call is pending does not change the
// language of the remaining nested lookups, and per-call delimiters never leak into another call.
import {
  getPathWithDefaults,
  deepFind,
  regexEscape,
  makeString,
  isString,
} from './utils.js';
import keysFromSelector from './selector.js';

// the values inside the `{ ... }` options of a `$t(key, { ... })`, escaped for a JSON string
const escapeNestingOptionsValue = (value) =>
  makeString(value).replace(
    // eslint-disable-next-line no-control-regex
    /["'\\&<>\u0000-\u001f]/g,
    (c) => `\\u${c.charCodeAt(0).toString(16).padStart(4, '0')}`,
  );

const isZeroCount = (count) => count === 0 || (typeof count === 'bigint' && !count);

// A private, call-scoped copy of the interpolation settings. Built once per tAsync() call and
// reused for every nested $t() of that call, so concurrent calls cannot affect each other.
const makeFrozenInterpolation = (interpolator, callInterpolation = {}) => {
  const merged = { ...interpolator.options.interpolation, ...callInterpolation };
  const cfg = {
    escape: merged.escape !== undefined ? merged.escape : interpolator.escape,
    escapeValue: merged.escapeValue !== undefined ? merged.escapeValue : interpolator.escapeValue,
    useRawValueToEscape:
      merged.useRawValueToEscape !== undefined
        ? merged.useRawValueToEscape
        : interpolator.useRawValueToEscape,
    prefixText: merged.prefix || '{{',
    suffixText: merged.suffix || '}}',
    prefix: regexEscape(merged.prefix || '{{'),
    suffix: regexEscape(merged.suffix || '}}'),
    formatSeparator: merged.formatSeparator || ',',
    unescapePrefix: merged.unescapeSuffix ? '' : merged.unescapePrefix ? regexEscape(merged.unescapePrefix) : '-',
    unescapeSuffix: merged.unescapeSuffix ? regexEscape(merged.unescapeSuffix) : '',
    nestingPrefixText: merged.nestingPrefix || '$t(',
    nestingPrefix: regexEscape(merged.nestingPrefix || '$t('),
    nestingSuffix: regexEscape(merged.nestingSuffix || ')'),
    nestingOptionsSeparator: merged.nestingOptionsSeparator || ',',
    maxReplaces: merged.maxReplaces || 1000,
    alwaysFormat: merged.alwaysFormat !== undefined ? merged.alwaysFormat : false,
    skipOnVariables: merged.skipOnVariables,
    defaultVariables: merged.defaultVariables,
    keySeparator: interpolator.options.keySeparator,
    ignoreJSONStructure: interpolator.options.ignoreJSONStructure,
  };
  cfg.regexp = new RegExp(`${cfg.prefix}(.+?)${cfg.suffix}`, 'g');
  cfg.regexpUnescape = new RegExp(
    `${cfg.prefix}${cfg.unescapePrefix}(.+?)${cfg.unescapeSuffix}${cfg.suffix}`,
    'g',
  );
  cfg.nestingRegexp = new RegExp(
    `${cfg.nestingPrefix}((?:[^()"']|"[^"]*"|'[^']*'|\\((?:[^()"']|"[^"]*"|'[^']*')*\\))*?)${cfg.nestingSuffix}`,
    'g',
  );
  return cfg;
};

class AsyncRunner {
  constructor(translator, lng, frozenInterpolation) {
    this.translator = translator;
    this.interpolator = translator.interpolator;
    this.formatter = translator.formatter;
    this.lng = lng;
    this.cfg = frozenInterpolation;
  }

  deepFindWithDefaults(data, defaultData, key) {
    let path = getPathWithDefaults(data, defaultData, key);
    if (path == null && this.cfg.ignoreJSONStructure !== false && isString(key)) {
      path = deepFind(data, key, this.cfg.keySeparator);
      if (path === undefined) path = deepFind(defaultData, key, this.cfg.keySeparator);
    }
    return path;
  }

  // runs one formatted interpolation value (e.g. `amount, quote, currency(USD)`), awaiting
  // every formatter so the resolved raw value of one stage reaches the next
  async handleFormat(matchedKey, data, defaultData, lng, options) {
    if (!matchedKey.includes(this.cfg.formatSeparator)) {
      const path = this.deepFindWithDefaults(data, defaultData, matchedKey);
      if (!this.cfg.alwaysFormat) return path;
      return this.runFormatter(path, undefined, lng, {
        ...options,
        ...data,
        interpolationkey: matchedKey,
      });
    }

    const p = matchedKey.split(this.cfg.formatSeparator);
    const k = p.shift().trim();
    const f = p.join(this.cfg.formatSeparator).trim();
    const raw = this.deepFindWithDefaults(data, defaultData, k);
    return this.runFormatter(raw, f, lng, { ...options, ...data, interpolationkey: k });
  }

  // formatter service when present (Promise-aware), else the interpolator's sync format hook
  runFormatter(value, format, lng, options) {
    if (this.formatter) return this.formatter.formatAsync(value, format, lng, options);
    return Promise.resolve(this.interpolator.format(value, format, lng, options));
  }

  // async port of Interpolator.interpolate(); escaping happens only on fully settled values.
  // `escapeOverride` is used for the `{ ... }` option block of a nesting (JSON escaping),
  // exactly like the sync interpolate()'s last argument.
  async interpolate(str, data, lng, options, escapeOverride) {
    if (!isString(str) || !str.includes(this.cfg.prefixText)) return str;

    const defaultData = this.cfg.defaultVariables || {};

    // The `{ ... }` options of a `$t(key, { ... })` are left for nest(), which fills them in
    // escaped for JSON: split the option blocks out and interpolate only the pieces between.
    if (!escapeOverride && isString(str) && str.includes(this.cfg.nestingPrefixText)) {
      const nestingRegexp = new RegExp(this.cfg.nestingRegexp);
      const optionsRegexp = new RegExp(
        `${regexEscape(this.cfg.nestingOptionsSeparator)}[ ]*{`,
      );
      let out = '';
      let lastEnd = 0;
      let nesting;
      while ((nesting = nestingRegexp.exec(str))) {
        const inner = nesting.index + this.cfg.nestingPrefixText.length;
        const opts = optionsRegexp.exec(nesting[1]);
        const start = opts ? inner + opts.index + opts[0].length - 1 : -1;
        // nest() takes the options up to the last `}` (formatters may follow)
        const end = inner + nesting[1].lastIndexOf('}') + 1;
        // `$t(key, {{- options}})`: the options are a variable, filled in here
        if (start !== -1 && end > start && !str.startsWith(this.cfg.prefixText, start)) {
          out +=
            (await this.interpolate(str.slice(lastEnd, start), data, lng, options)) +
            str.slice(start, end);
          lastEnd = end;
        }
      }
      if (lastEnd) {
        return out + (await this.interpolate(str.slice(lastEnd), data, lng, options));
      }
    }

    const missingInterpolationHandler = options?.missingInterpolationHandler;
    const skipOnVariables =
      options?.interpolation?.skipOnVariables !== undefined
        ? options.interpolation.skipOnVariables
        : this.cfg.skipOnVariables;
    const escape = escapeOverride || ((val) => (this.cfg.escapeValue ? this.cfg.escape(val) : val));

    const todos = [
      { regex: new RegExp(this.cfg.regexpUnescape), safeValue: (val) => val, unescape: true },
      { regex: new RegExp(this.cfg.regexp), safeValue: escape, unescape: false },
    ];
    // skipOnVariables: the escape pass skips the unescaped values, offset by its own edits
    const unescapedValues = [];
    let shift = 0;

    for (const todo of todos) {
      let replaces = 0;
      let match;
      while ((match = todo.regex.exec(str))) {
        const at = match.index - shift;
        const written = unescapedValues.find(([start, end]) => at >= start && at < end);
        if (written) {
          todo.regex.lastIndex = written[1] + shift;
          continue;
        }
        const matchedVar = match[1].trim();
        let value = await this.handleFormat(matchedVar, data, defaultData, lng, options);
        if (value === undefined) {
          if (typeof missingInterpolationHandler === 'function') {
            const temp = missingInterpolationHandler(str, match, options);
            value = isString(temp) ? temp : '';
          } else if (
            options &&
            Object.prototype.hasOwnProperty.call(
              options,
              matchedVar.split(this.cfg.formatSeparator)[0].trim(),
            )
          ) {
            value = ''; // undefined becomes empty string
          } else if (skipOnVariables) {
            value = match[0];
            continue; // keep the literal placeholder, as in the sync path
          } else {
            this.interpolator.logger.warn(
              `missed to pass in variable ${matchedVar} for interpolating ${str}`,
            );
            value = '';
          }
        } else if (!isString(value) && !this.cfg.useRawValueToEscape) {
          value = makeString(value);
        }
        // all formatters and nested values are settled before any escaping/stringification
        const safeValue = makeString(todo.safeValue(value));
        str = str.slice(0, match.index) + safeValue + str.slice(match.index + match[0].length);
        if (skipOnVariables) {
          if (todo.unescape) {
            unescapedValues.push([match.index, match.index + safeValue.length]);
          } else {
            shift += safeValue.length - match[0].length;
          }
          todo.regex.lastIndex += safeValue.length;
          todo.regex.lastIndex -= match[0].length;
        } else {
          todo.regex.lastIndex = 0;
        }
        replaces++;
        if (replaces >= this.cfg.maxReplaces) break;
      }
    }
    return str;
  }

  // fills the variables inside a nesting's `{ ... }` options and parses the JSON
  async parseNestingOptions(template, inheritedOptions, options) {
    const optionsString = await this.interpolate(
      template,
      inheritedOptions,
      options.lng,
      options,
      escapeNestingOptionsValue,
    );
    const matchedSingleQuotes = optionsString.match(/'/g);
    const matchedDoubleQuotes = optionsString.match(/"/g);
    let normalized = optionsString;
    if (
      ((matchedSingleQuotes?.length ?? 0) % 2 === 0 && !matchedDoubleQuotes) ||
      (matchedDoubleQuotes?.length ?? 0) % 2 !== 0
    ) {
      normalized = optionsString.replace(/'/g, '"');
    }
    return { parsed: JSON.parse(normalized), optionsString };
  }

  // async port of Interpolator.nest(); each $t() goes through the same async translate path
  async nest(str, options = {}, lastKey) {
    if (!isString(str) || !str.includes(this.cfg.nestingPrefixText)) return str;

    const nestingRegexp = new RegExp(this.cfg.nestingRegexp);
    let out = '';
    let lastEnd = 0;
    let match;
    while ((match = nestingRegexp.exec(str))) {
      let formatters = [];
      let clonedOptions = { ...options };
      clonedOptions =
        clonedOptions.replace && !isString(clonedOptions.replace)
          ? clonedOptions.replace
          : clonedOptions;
      clonedOptions.applyPostProcessor = false; // avoid post processing on nested lookup
      delete clonedOptions.defaultValue; // avoid an endless defaultValue loop

      // split the nested key from its option block and trailing formatter chain
      const keyEndIndex = /{.*}/s.test(match[1])
        ? match[1].lastIndexOf('}') + 1
        : match[1].indexOf(this.cfg.formatSeparator);
      if (keyEndIndex !== -1) {
        formatters = match[1]
          .slice(keyEndIndex)
          .split(this.cfg.formatSeparator)
          .map((elem) => elem.trim())
          .filter(Boolean);
        match[1] = match[1].slice(0, keyEndIndex);
      }

      let nestedKey = match[1].trim();

      // parse the `, { ... }` option block (its variables are interpolated here, awaited)
      if (nestedKey.includes(this.cfg.nestingOptionsSeparator)) {
        const sep = this.cfg.nestingOptionsSeparator;
        const c = nestedKey.split(new RegExp(`${regexEscape(sep)}[ ]*{`));
        if (c.length > 1) {
          const template = `{${c.slice(1).join(`${sep} {`)}`;
          nestedKey = c[0];
          let parsed;
          let optionsString = template;
          try {
            const result = await this.parseNestingOptions(template, clonedOptions, options);
            parsed = result.parsed;
            optionsString = result.optionsString;
          } catch (e) {
            this.interpolator.logger.warn(
              `failed parsing options string in nesting for key ${nestedKey}`,
              e,
            );
            // keep the unparsed text literal, like the sync nest() fallback
            nestedKey = `${nestedKey}${sep}${optionsString}`;
            parsed = undefined;
          }
          if (parsed) {
            // defaultValue*/joinArrays stay verbatim in the sync path when escaping is on
            const verbatim = this.cfg.escapeValue
              ? Object.keys(parsed).filter(
                  (k) => k.startsWith('defaultValue') || k === 'joinArrays',
                )
              : [];
            if (verbatim.length) {
              const escapedString = await this.interpolate(
                template,
                clonedOptions,
                options.lng,
                options,
                (val) => escapeNestingOptionsValue(this.cfg.escape(val)),
              );
              const parsedEscaped = JSON.parse(escapedString);
              verbatim.forEach((k) => {
                parsed[k] = parsedEscaped[k];
              });
            }
            clonedOptions = clonedOptions ? { ...clonedOptions, ...parsed } : parsed;
          }
        }
      }

      let value;
      if (lastKey?.[0] === nestedKey && !options.context) {
        this.interpolator.logger.warn(
          `It seems you are nesting recursively key: ${nestedKey} in key: ${lastKey[0]}`,
        );
        value = '';
      } else {
        value = await this.translate(nestedKey, clonedOptions, lastKey);
      }

      // is only the nesting key (key1 = '$(key2)') return the value without stringify
      if (value && match[0] === str && !isString(value)) return value;

      if (!isString(value)) value = makeString(value);
      if (!value) {
        this.interpolator.logger.warn(`missed to resolve ${match[1]} for nesting ${str}`);
        value = '';
      }

      if (formatters.length) {
        // $t(item, quote, badge): the settled nested result is itself run through the chain
        value = await formatters.reduce(
          (p, f) =>
            p.then((v) =>
              this.runFormatter(v, f, options.lng, {
                ...options,
                interpolationkey: match[1].trim(),
              }),
            ),
          Promise.resolve(value.trim()),
        );
      }

      out += str.slice(lastEnd, match.index) + makeString(value);
      lastEnd = nestingRegexp.lastIndex;
    }
    return lastEnd ? out + str.slice(lastEnd) : str;
  }

  // picks the default value the same way the sync translate() does (plural/context forms)
  pickDefaultValue(opt, lng) {
    const translator = this.translator;
    const needsPluralHandling = opt.count !== undefined && !isString(opt.count);
    const sep = translator.options.pluralSeparator;
    const defaultValueSuffix = needsPluralHandling
      ? translator.pluralResolver.getSuffix(lng, opt.count, opt)
      : '';
    const defaultValueSuffixOrdinalFallback =
      opt.ordinal && needsPluralHandling
        ? translator.pluralResolver.getSuffix(lng, opt.count, { ordinal: false })
        : '';
    const needsZeroSuffixLookup =
      needsPluralHandling && !opt.ordinal && isZeroCount(opt.count);
    const otherDefaultValue =
      opt.defaultValue ??
      (needsPluralHandling
        ? opt[`defaultValue${opt.ordinal ? `${sep}ordinal${sep}` : sep}other`]
        : undefined);
    const countDefaultValue =
      opt[`defaultValue${defaultValueSuffix}`] ??
      opt[`defaultValue${defaultValueSuffixOrdinalFallback}`] ??
      otherDefaultValue;
    return (
      (needsZeroSuffixLookup ? opt[`defaultValue${sep}zero`] : undefined) ?? countDefaultValue
    );
  }

  // async port of Translator.translate(): same key/ns/fallback/count/context resolution, but
  // the resolved string is interpolated and nested through the async path
  async translate(keys, o = {}, lastKey) {
    const translator = this.translator;
    let opt = typeof o === 'object' ? { ...o } : o;
    if (typeof opt !== 'object' && translator.options.overloadTranslationOptionHandler) {
      opt = translator.options.overloadTranslationOptionHandler(arguments);
    }
    if (typeof opt === 'object') opt = { ...opt };
    if (!opt) opt = {};

    if (keys == null) return '';
    if (typeof keys === 'function') {
      keys = keysFromSelector(keys, { ...translator.options, ...opt });
    }
    if (!Array.isArray(keys)) keys = [String(keys)];
    keys = keys.map((k) =>
      typeof k === 'function' ? keysFromSelector(k, { ...translator.options, ...opt }) : String(k),
    );

    const returnDetails =
      opt.returnDetails !== undefined ? opt.returnDetails : translator.options.returnDetails;

    // the language of this call, snapshotted: opt.lng wins, else the language at call start.
    // Assigned onto the (copied) options before any await, so resource resolution and every
    // nested $t() keep using it even if the instance changes language while we are pending.
    const lng = opt.lng || this.lng;
    opt.lng = lng;

    // cimode: no resources needed, mirrors the sync branch
    if (lng?.toLowerCase() === 'cimode') {
      const { key, namespaces } = translator.extractFromKey(keys[keys.length - 1], opt);
      const namespace = namespaces[namespaces.length - 1];
      let nsSeparator =
        opt.nsSeparator !== undefined ? opt.nsSeparator : translator.options.nsSeparator;
      if (nsSeparator === undefined) nsSeparator = ':';
      const appendNamespaceToCIMode =
        opt.appendNamespaceToCIMode || translator.options.appendNamespaceToCIMode;
      const res = appendNamespaceToCIMode ? `${namespace}${nsSeparator}${key}` : key;
      if (returnDetails) {
        return {
          res,
          usedKey: key,
          exactUsedKey: key,
          usedLng: lng,
          usedNS: namespace,
          usedParams: translator.getUsedParamsDetails(opt),
        };
      }
      return res;
    }

    // resolve from the store exactly like the sync path (plural/context/fallback included)
    const resolved = translator.resolve(keys, opt);
    let res = resolved?.res;
    const key = resolved?.usedKey || keys[keys.length - 1];

    const joinArrays =
      opt.joinArrays !== undefined ? opt.joinArrays : translator.options.joinArrays;
    if (isString(joinArrays) && Array.isArray(res)) {
      res = res.join(joinArrays);
    } else if (res != null && typeof res === 'object') {
      // tAsync only promises string results; an object resource is returned resolved as-is
      if (returnDetails) {
        resolved.res = res;
        resolved.usedParams = translator.getUsedParamsDetails(opt);
        return resolved;
      }
      return res;
    }

    let usedKey = false;
    if (!translator.isValidLookup(res)) {
      const defaultValue = this.pickDefaultValue(opt, lng);
      if (defaultValue !== undefined) {
        res = defaultValue;
      } else {
        usedKey = true;
        res = key;
      }
    }

    res = await this.extendTranslation(res, keys, opt, resolved, lastKey);

    if (usedKey && res === key && translator.options.appendNamespaceToMissingKey) {
      const { namespaces } = translator.extractFromKey(key, opt);
      const namespace = namespaces[namespaces.length - 1];
      let nsSeparator =
        opt.nsSeparator !== undefined ? opt.nsSeparator : translator.options.nsSeparator;
      if (nsSeparator === undefined) nsSeparator = ':';
      res = `${namespace}${nsSeparator}${key}`;
    }
    if (usedKey && translator.options.parseMissingKeyHandler) {
      res = translator.options.parseMissingKeyHandler(res, undefined, opt);
    }

    if (returnDetails) {
      resolved.res = res;
      resolved.usedParams = translator.getUsedParamsDetails(opt);
      return resolved;
    }
    return res;
  }

  // async port of Translator.extendTranslation(): interpolate, then nest, then post-process once
  async extendTranslation(res, keys, opt, resolved, lastKey) {
    if (this.translator.i18nFormat?.parse) {
      // a custom i18nFormat stays on the sync path
      res = this.translator.i18nFormat.parse(
        res,
        { ...this.translator.options.interpolation.defaultVariables, ...opt },
        opt.lng || this.lng || resolved.usedLng,
        resolved.usedNS,
        resolved.usedKey,
        { resolved },
      );
    } else if (!opt.skipInterpolation) {
      const skipOnVariables =
        isString(res) &&
        (opt?.interpolation?.skipOnVariables !== undefined
          ? opt.interpolation.skipOnVariables
          : this.cfg.skipOnVariables);

      let nestBef = 0;
      if (skipOnVariables && res.includes(this.cfg.nestingPrefixText)) {
        nestBef = (res.match(new RegExp(this.cfg.nestingRegexp)) || []).length;
      }

      let data = opt.replace && !isString(opt.replace) ? opt.replace : opt;
      if (this.cfg.defaultVariables) data = { ...this.cfg.defaultVariables, ...data };

      res = await this.interpolate(res, data, opt.lng || this.lng || resolved.usedLng, opt);

      // skipOnVariables: a nesting introduced by a variable is not resolved again
      let nest = true;
      if (skipOnVariables && res.includes(this.cfg.nestingPrefixText)) {
        const nestAft = (res.match(new RegExp(this.cfg.nestingRegexp)) || []).length;
        if (nestBef < nestAft) nest = false;
      }
      if (!opt.lng && resolved && resolved.res) opt.lng = this.lng || resolved.usedLng;
      if (nest && opt.nest !== false) {
        res = await this.nest(res, opt, keys);
      }
    }

    // post process once, only on the fully completed string
    const postProcess = opt.postProcess || this.translator.options.postProcess;
    const postProcessorNames = isString(postProcess) ? [postProcess] : postProcess;
    if (res != null && postProcessorNames?.length && opt.applyPostProcessor !== false) {
      const ppOptions = this.translator.options?.postProcessPassResolved
        ? {
            i18nResolved: {
              ...resolved,
              usedParams: this.translator.getUsedParamsDetails(opt),
            },
            ...opt,
          }
        : opt;
      postProcessorNames.forEach((name) => {
        const processor = this.translator.postProcessors?.[name];
        if (!processor) {
          this.interpolator.logger.once(
            `postProcess:${name}`,
            'warn',
            `postProcess: '${name}' is not registered on this i18next instance; call use() with it on this instance`,
          );
          return;
        }
        res = processor.process(res, keys, ppOptions, this.translator) ?? res;
      });
    }

    return res;
  }
}

// entry point used by I18n.tAsync(); forwards every positional argument (key, options or
// defaultValue string, tDescription) exactly like Translator.translate()
export const translateAsync = async (translator, ...args) => {
  // snapshot the language and interpolation settings at the moment the call starts.
  // args[1] is the options object when given, but may be a defaultValue string, so guard it.
  const callLng = args[1]?.lng || translator.language;
  const frozen = makeFrozenInterpolation(translator.interpolator, args[1]?.interpolation);
  const runner = new AsyncRunner(translator, callLng, frozen);
  return runner.translate(...args);
};
