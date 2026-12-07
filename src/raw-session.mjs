// Original synthetic application: the existing plain-text editing session.
export function openRawSession(initialText) {
  let text = initialText;
  return {
    snapshot() { return { text }; },
    replace(next) { if (typeof next !== 'string') throw new TypeError('text required'); text = next; return this.snapshot(); },
    serialize() { return text; }
  };
}
