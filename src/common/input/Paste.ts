/**
 * Copyright (c) 2016 The xterm.js authors. All rights reserved.
 * @license MIT
 */

/**
 * Prepares text to be pasted into the terminal by normalizing the line endings.
 * This must be applied at the moment the paste is actually sent, not when it is
 * approved, since the approval may be asynchronous.
 * @param text The pasted text that needs processing before inserting into the terminal
 */
export function prepareTextForTerminal(text: string): string {
  return text.replace(/\r?\n/g, '\r');
}

/**
 * Bracket text for paste, if necessary, as per https://cirw.in/blog/bracketed-paste
 * @param text The pasted text to bracket
 */
export function bracketTextForPaste(text: string, bracketedPasteMode: boolean): string {
  if (!bracketedPasteMode) {
    return text;
  }
  // Sanitize pasted text to prevent injected escape sequences (e.g. exiting bracketed paste)
  // by replacing ESC (\x1b) with its visible representation U+241B (␛).
  const sanitizedText = text.replace(/\x1b/g, '␛');
  return `\x1b[200~${sanitizedText}\x1b[201~`;
}

/**
 * Applies the standard paste transformations: line ending normalization followed
 * by bracketed paste wrapping when the terminal is in that mode.
 * @param text The raw pasted text
 * @param bracketedPasteMode Whether bracketed paste is enabled at send time
 */
export function preparePasteForSend(text: string, bracketedPasteMode: boolean): string {
  return bracketTextForPaste(prepareTextForTerminal(text), bracketedPasteMode);
}
