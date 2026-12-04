(function () {
    'use strict';

    /* Helpers and internal variables that don't need to be members of actual paste handler */

    var pasteBinDefaultContent = '%ME_PASTEBIN%',
        lastRange = null,
        keyboardPasteEditable = null,
        stopProp = function (event) {
            event.stopPropagation();
        };

    /*jslint regexp: true*/
    /**
        jslint does not allow character negation, because the negation
        will not match any unicode characters. In the regexes in this
        block, negation is used specifically to match the end of an html
        tag, and in fact unicode characters *should* be allowed.
    */
    function createReplacements() {
        return [
            // Remove anything but the contents within the BODY element
            [new RegExp(/^[\s\S]*<body[^>]*>\s*|\s*<\/body[^>]*>[\s\S]*$/g), ''],

            // cleanup comments added by Chrome when pasting html
            [new RegExp(/<!--StartFragment-->|<!--EndFragment-->/g), ''],

            // Trailing BR elements
            [new RegExp(/<br>$/i), ''],

            // replace two bogus tags that begin pastes from google docs
            [new RegExp(/<[^>]*docs-internal-guid[^>]*>/gi), ''],
            [new RegExp(/<\/b>(<br[^>]*>)?$/gi), ''],

             // un-html spaces and newlines inserted by OS X
            [new RegExp(/<span class="Apple-converted-space">\s+<\/span>/g), ' '],
            [new RegExp(/<br class="Apple-interchange-newline">/g), '<br>'],

            // replace google docs italics+bold with a span to be replaced once the html is inserted
            [new RegExp(/<span[^>]*(font-style:italic;font-weight:(bold|700)|font-weight:(bold|700);font-style:italic)[^>]*>/gi), '<span class="replace-with italic bold">'],

            // replace google docs italics with a span to be replaced once the html is inserted
            [new RegExp(/<span[^>]*font-style:italic[^>]*>/gi), '<span class="replace-with italic">'],

            //[replace google docs bolds with a span to be replaced once the html is inserted
            [new RegExp(/<span[^>]*font-weight:(bold|700)[^>]*>/gi), '<span class="replace-with bold">'],

             // replace manually entered b/i/a tags with real ones
            [new RegExp(/&lt;(\/?)(i|b|a)&gt;/gi), '<$1$2>'],

             // replace manually a tags with real ones, converting smart-quotes from google docs
            [new RegExp(/&lt;a(?:(?!href).)+href=(?:&quot;|&rdquo;|&ldquo;|"|“|”)(((?!&quot;|&rdquo;|&ldquo;|"|“|”).)*)(?:&quot;|&rdquo;|&ldquo;|"|“|”)(?:(?!&gt;).)*&gt;/gi), '<a href="$1">'],

            // Newlines between paragraphs in html have no syntactic value,
            // but then have a tendency to accidentally become additional paragraphs down the line
            [new RegExp(/<\/p>\n+/gi), '</p>'],
            [new RegExp(/\n+<p/gi), '<p'],

            // Microsoft Word makes these odd tags, like <o:p></o:p>
            [new RegExp(/<\/?o:[a-z]*>/gi), ''],

            // Microsoft Word adds some special elements around list items
            [new RegExp(/<!\[if !supportLists\]>(((?!<!).)*)<!\[endif]\>/gi), '$1']
        ];
    }
    /*jslint regexp: false*/

    /**
     * Gets various content types out of the Clipboard API. It will also get the
     * plain text using older IE and WebKit API.
     *
     * @param {event} event Event fired on paste.
     * @param {win} reference to window
     * @param {doc} reference to document
     * @return {Object} Object with mime types and data for those mime types.
     */
    function getClipboardContent(event, win, doc) {
        var dataTransfer = event.clipboardData || win.clipboardData || doc.dataTransfer,
            data = {};

        if (!dataTransfer) {
            return data;
        }

        // Use old WebKit/IE API
        if (dataTransfer.getData) {
            var legacyText = dataTransfer.getData('Text');
            if (legacyText && legacyText.length > 0) {
                data['text/plain'] = legacyText;
            }
        }

        if (dataTransfer.types) {
            for (var i = 0; i < dataTransfer.types.length; i++) {
                var contentType = dataTransfer.types[i];
                data[contentType] = dataTransfer.getData(contentType);
            }
        }

        return data;
    }

    var PasteHandler = MediumEditor.Extension.extend({
        /* Paste Options */

        /* forcePlainText: [boolean]
         * Forces pasting as plain text.
         */
        forcePlainText: true,

        /* cleanPastedHTML: [boolean]
         * cleans pasted content from different sources, like google docs etc.
         */
        cleanPastedHTML: false,

        /* preCleanReplacements: [Array]
         * custom pairs (2 element arrays) of RegExp and replacement text to use during past when
         * __forcePlainText__ or __cleanPastedHTML__ are `true` OR when calling `cleanPaste(text)` helper method.
         * These replacements are executed before any medium editor defined replacements.
         */
        preCleanReplacements: [],

        /* cleanReplacements: [Array]
         * custom pairs (2 element arrays) of RegExp and replacement text to use during paste when
         * __forcePlainText__ or __cleanPastedHTML__ are `true` OR when calling `cleanPaste(text)` helper method.
         * These replacements are executed after any medium editor defined replacements.
         */
        cleanReplacements: [],

        /* cleanAttrs:: [Array]
         * list of element attributes to remove during paste when __cleanPastedHTML__ is `true` or when
         * calling `cleanPaste(text)` or `pasteHTML(html, options)` helper methods.
         */
        cleanAttrs: ['class', 'style', 'dir'],

        /* cleanTags: [Array]
         * list of element tags to remove during paste when __cleanPastedHTML__ is `true` or when
         * calling `cleanPaste(text)` or `pasteHTML(html, options)` helper methods.
         */
        cleanTags: ['meta'],

        /* unwrapTags: [Array]
         * list of element tag names to unwrap (remove the element tag but retain its child elements)
         * during paste when __cleanPastedHTML__ is `true` or when
         * calling `cleanPaste(text)` or `pasteHTML(html, options)` helper methods.
         */
        unwrapTags: [],

        init: function () {
            MediumEditor.Extension.prototype.init.apply(this, arguments);

            this.pendingUndo = null;

            if (this.forcePlainText || this.cleanPastedHTML) {
                this.subscribe('editableKeydown', this.handleKeydown.bind(this));
                // We need access to the full event data in paste
                // so we can't use the editablePaste event here
                this.getEditorElements().forEach(function (element) {
                    this.on(element, 'paste', this.handlePaste.bind(this));
                    // Native undo/redo arrives as an input event; use it to restore the
                    // pre-paste selection so one undo reverses the whole structural edit.
                    this.on(element, 'input', this.handleHistoryInput.bind(this));
                }, this);
                this.subscribe('addElement', this.handleAddElement.bind(this));
            }
        },

        handleAddElement: function (event, editable) {
            this.on(editable, 'paste', this.handlePaste.bind(this));
            this.on(editable, 'input', this.handleHistoryInput.bind(this));
        },

        // Modern browsers report undo/redo through InputEvent.inputType. When an undo
        // returns an editable to its pre-paste content, restore the selection captured
        // before the structural paste ran.
        handleHistoryInput: function (event) {
            if (!this.pendingUndo || event.inputType !== 'historyUndo') {
                return;
            }

            // A raw DOM listener only receives the event; the editable is currentTarget.
            var editable = event.currentTarget;
            if (editable === this.pendingUndo.editable &&
                    editable.innerHTML === this.pendingUndo.contentBefore) {
                var state = this.pendingUndo.selectionBefore;
                this.pendingUndo = null;
                if (state) {
                    MediumEditor.selection.importSelection(state, editable, this.document);
                }
            }
        },

        destroy: function () {
            // Make sure pastebin is destroyed in case it's still around for some reason
            if (this.forcePlainText || this.cleanPastedHTML) {
                this.removePasteBin();
            }
        },

        handlePaste: function (event, editable) {
            if (event.defaultPrevented) {
                return;
            }

            var clipboardContent = getClipboardContent(event, this.window, this.document),
                pastedHTML = clipboardContent['text/html'],
                pastedPlain = clipboardContent['text/plain'];

            if (this.window.clipboardData && event.clipboardData === undefined && !pastedHTML) {
                // If window.clipboardData exists, but event.clipboardData doesn't exist,
                // we're probably in IE. IE only has two possibilities for clipboard
                // data format: 'Text' and 'URL'.
                //
                // For IE, we'll fallback to 'Text' for text/html
                pastedHTML = pastedPlain;
            }

            if (pastedHTML || pastedPlain) {
                event.preventDefault();

                this.doPaste(pastedHTML, pastedPlain, editable);
            }
        },

        doPaste: function (pastedHTML, pastedPlain, editable) {
            var paragraphs,
                html = '',
                p;

            if (this.cleanPastedHTML && pastedHTML) {
                return this.cleanPaste(pastedHTML);
            }

            if (!pastedPlain) {
                return;
            }

            if (!(this.getEditorOption('disableReturn') || (editable && editable.getAttribute('data-disable-return')))) {
                paragraphs = pastedPlain.split(/[\r\n]+/g);
                // If there are no \r\n in data, don't wrap in <p>
                if (paragraphs.length > 1) {
                    for (p = 0; p < paragraphs.length; p += 1) {
                        if (paragraphs[p] !== '') {
                            html += '<p>' + MediumEditor.util.htmlEntities(paragraphs[p]) + '</p>';
                        }
                    }
                } else {
                    html = MediumEditor.util.htmlEntities(paragraphs[0]);
                }
            } else {
                html = MediumEditor.util.htmlEntities(pastedPlain);
            }
            this.runStructuredPaste(html);
        },

        handlePasteBinPaste: function (event) {
            if (event.defaultPrevented) {
                this.removePasteBin();
                return;
            }

            var clipboardContent = getClipboardContent(event, this.window, this.document),
                pastedHTML = clipboardContent['text/html'],
                pastedPlain = clipboardContent['text/plain'],
                editable = keyboardPasteEditable;

            // If we have valid html already, or we're not in cleanPastedHTML mode
            // we can ignore the paste bin and just paste now
            if (!this.cleanPastedHTML || pastedHTML) {
                event.preventDefault();
                this.removePasteBin();
                this.doPaste(pastedHTML, pastedPlain, editable);

                // The event handling code listens for paste on the editable element
                // in order to trigger the editablePaste event.  Since this paste event
                // is happening on the pastebin, the event handling code never knows about it
                // So, we have to trigger editablePaste manually
                this.trigger('editablePaste', { currentTarget: editable, target: editable }, editable);
                return;
            }

            // We need to look at the paste bin, so do a setTimeout to let the paste
            // fall through into the paste bin
            setTimeout(function () {
                // Only look for HTML if we're in cleanPastedHTML mode
                if (this.cleanPastedHTML) {
                    // If clipboard didn't have HTML, try the paste bin
                    pastedHTML = this.getPasteBinHtml();
                }

                // If we needed the paste bin, we're done with it now, remove it
                this.removePasteBin();

                // Handle the paste with the html from the paste bin
                this.doPaste(pastedHTML, pastedPlain, editable);

                // The event handling code listens for paste on the editable element
                // in order to trigger the editablePaste event.  Since this paste event
                // is happening on the pastebin, the event handling code never knows about it
                // So, we have to trigger editablePaste manually
                this.trigger('editablePaste', { currentTarget: editable, target: editable }, editable);
            }.bind(this), 0);
        },

        handleKeydown: function (event, editable) {
            // if it's not Ctrl+V, do nothing
            if (!(MediumEditor.util.isKey(event, MediumEditor.util.keyCode.V) && MediumEditor.util.isMetaCtrlKey(event))) {
                return;
            }

            event.stopImmediatePropagation();

            this.removePasteBin();
            this.createPasteBin(editable);
        },

        createPasteBin: function (editable) {
            var rects,
                range = MediumEditor.selection.getSelectionRange(this.document),
                top = this.window.pageYOffset;

            keyboardPasteEditable = editable;

            if (range) {
                rects = range.getClientRects();

                // on empty line, rects is empty so we grab information from the first container of the range
                if (rects.length) {
                    top += rects[0].top;
                } else if (range.startContainer.getBoundingClientRect !== undefined) {
                    top += range.startContainer.getBoundingClientRect().top;
                } else {
                    top += range.getBoundingClientRect().top;
                }
            }

            lastRange = range;

            var pasteBinElm = this.document.createElement('div');
            pasteBinElm.id = this.pasteBinId = 'medium-editor-pastebin-' + (+Date.now());
            pasteBinElm.setAttribute('style', 'border: 1px red solid; position: absolute; top: ' + top + 'px; width: 10px; height: 10px; overflow: hidden; opacity: 0');
            pasteBinElm.setAttribute('contentEditable', true);
            pasteBinElm.innerHTML = pasteBinDefaultContent;

            this.document.body.appendChild(pasteBinElm);

            // avoid .focus() to stop other event (actually the paste event)
            this.on(pasteBinElm, 'focus', stopProp);
            this.on(pasteBinElm, 'focusin', stopProp);
            this.on(pasteBinElm, 'focusout', stopProp);

            pasteBinElm.focus();

            MediumEditor.selection.selectNode(pasteBinElm, this.document);

            if (!this.boundHandlePaste) {
                this.boundHandlePaste = this.handlePasteBinPaste.bind(this);
            }

            this.on(pasteBinElm, 'paste', this.boundHandlePaste);
        },

        removePasteBin: function () {
            if (null !== lastRange) {
                MediumEditor.selection.selectRange(this.document, lastRange);
                lastRange = null;
            }

            if (null !== keyboardPasteEditable) {
                keyboardPasteEditable = null;
            }

            var pasteBinElm = this.getPasteBin();
            if (!pasteBinElm) {
                return;
            }

            if (pasteBinElm) {
                this.off(pasteBinElm, 'focus', stopProp);
                this.off(pasteBinElm, 'focusin', stopProp);
                this.off(pasteBinElm, 'focusout', stopProp);
                this.off(pasteBinElm, 'paste', this.boundHandlePaste);
                pasteBinElm.parentElement.removeChild(pasteBinElm);
            }
        },

        getPasteBin: function () {
            return this.document.getElementById(this.pasteBinId);
        },

        getPasteBinHtml: function () {
            var pasteBinElm = this.getPasteBin();

            if (!pasteBinElm) {
                return false;
            }

            // WebKit has a nice bug where it clones the paste bin if you paste from for example notepad
            // so we need to force plain text mode in this case
            if (pasteBinElm.firstChild && pasteBinElm.firstChild.id === 'mcepastebin') {
                return false;
            }

            var pasteBinHtml = pasteBinElm.innerHTML;

            // If paste bin is empty try using plain text mode
            // since it is better than nothing right
            if (!pasteBinHtml || pasteBinHtml === pasteBinDefaultContent) {
                return false;
            }

            return pasteBinHtml;
        },

        cleanPaste: function (text) {
            var i, elList, tmp, workEl,
                multiline = /<p|<br|<div/.test(text),
                replacements = [].concat(
                    this.preCleanReplacements || [],
                    createReplacements(),
                    this.cleanReplacements || []);

            for (i = 0; i < replacements.length; i += 1) {
                text = text.replace(replacements[i][0], replacements[i][1]);
            }

            if (!multiline) {
                return this.pasteHTML(text);
            }

            // create a temporary div to cleanup block elements
            tmp = this.document.createElement('div');

            // double br's aren't converted to p tags, but we want paragraphs.
            tmp.innerHTML = '<p>' + text.split('<br><br>').join('</p><p>') + '</p>';

            // block element cleanup
            elList = tmp.querySelectorAll('a,p,div,br');
            for (i = 0; i < elList.length; i += 1) {
                workEl = elList[i];

                // Microsoft Word replaces some spaces with newlines.
                // While newlines between block elements are meaningless, newlines within
                // elements are sometimes actually spaces.
                workEl.innerHTML = workEl.innerHTML.replace(/\n/gi, ' ');

                switch (workEl.nodeName.toLowerCase()) {
                    case 'p':
                    case 'div':
                        this.filterCommonBlocks(workEl);
                        break;
                    case 'br':
                        this.filterLineBreak(workEl);
                        break;
                }
            }

            this.pasteHTML(tmp.innerHTML);
        },

        pasteHTML: function (html, options) {
            options = MediumEditor.util.defaults({}, options, {
                cleanAttrs: this.cleanAttrs,
                cleanTags: this.cleanTags,
                unwrapTags: this.unwrapTags
            });

            var elList, workEl, i, fragmentBody, pasteBlock = this.document.createDocumentFragment();

            pasteBlock.appendChild(this.document.createElement('body'));

            fragmentBody = pasteBlock.querySelector('body');
            fragmentBody.innerHTML = html;

            this.cleanupSpans(fragmentBody);

            elList = fragmentBody.querySelectorAll('*');
            for (i = 0; i < elList.length; i += 1) {
                workEl = elList[i];

                if ('a' === workEl.nodeName.toLowerCase() && this.getEditorOption('targetBlank')) {
                    MediumEditor.util.setTargetBlank(workEl);
                }

                MediumEditor.util.cleanupAttrs(workEl, options.cleanAttrs);
                MediumEditor.util.cleanupTags(workEl, options.cleanTags);
                MediumEditor.util.unwrapTags(workEl, options.unwrapTags);
            }

            // Same cleanup configuration as before, but the sanitized fragment now goes through
            // the structured inserter so list nesting and paragraph block boundaries are kept.
            this.runStructuredPaste(fragmentBody);
        },

        /* -----------------------------------------------------------------
         * Structured paste
         *
         * A cleaned fragment becomes one structural edit at the current selection:
         *  - content before/after the selection, including inline styling, is kept,
         *  - nested ul/ol stay attached to their owning <li>,
         *  - paragraphs split along block boundaries, never wrapping a ul/ol in a <p>,
         *  - unselected sibling list items are preserved and ordered lists keep
         *    continuous numbering,
         *  - the browser's repeated input/selectionchange notifications collapse into
         *    a single editableInput, and a single native undo restores content plus
         *    the previous selection.
         * ----------------------------------------------------------------- */

        runStructuredPaste: function (source) {
            var doc = this.document,
                range = MediumEditor.selection.getSelectionRange(doc);

            if (!range) {
                return MediumEditor.util.insertHTMLCommand(doc, this.fragmentToHtml(source));
            }

            var editable = MediumEditor.util.traverseUp(range.commonAncestorContainer, function (el) {
                    return MediumEditor.util.isMediumEditorElement(el);
                });

            if (!editable) {
                return MediumEditor.util.insertHTMLCommand(doc, this.fragmentToHtml(source));
            }

            // Remember the exact pre-paste state so a single native undo restores both the
            // content and the original selection (forward, backward or cross-item ranges).
            var contentBefore = editable.innerHTML,
                selectionBefore = MediumEditor.selection.exportSelection(editable, doc);

            // A backward selection is normalized to forward before any DOM is touched.
            if (range.collapsed === false &&
                    range.startContainer === range.endContainer &&
                    range.startOffset > range.endOffset) {
                var normalized = doc.createRange();
                normalized.setStart(range.endContainer, range.endOffset);
                normalized.setEnd(range.startContainer, range.startOffset);
                range = normalized;
            }

            var fragment = this.toFragment(source);
            // The legacy path serialized with .replace(/&nbsp;/g, ' '); keep that behavior
            // by normalizing non-breaking spaces inside the parsed fragment.
            this.normalizeNonBreakingSpaces(fragment);
            this.flattenBogusBlocks(fragment);
            this.normalizeLists(fragment);

            var span = this.describeListSpan(range);

            if (!span) {
                var blockPlan = this.buildBlockInsertion(range, editable, fragment);
                if (blockPlan) {
                    this.insertAsSingleEdit(editable, function () {
                        var selectRange = doc.createRange();
                        selectRange.selectNode(blockPlan.block);
                        MediumEditor.selection.selectRange(doc, selectRange);
                        doc.execCommand('insertHTML', false, blockPlan.html);

                        var marker = editable.querySelector('[data-mepaste-caret]');
                        if (marker) {
                            this.placeCaretAtMarker(marker);
                        } else {
                            this.placeCaretAtEnd(editable);
                        }
                    }.bind(this));
                    this.rememberUndoState(editable, contentBefore, selectionBefore);
                    return;
                }

                // Last resort: let the native command handle contexts we don't model.
                this.insertAsSingleEdit(editable, function () {
                    MediumEditor.util.insertHTMLCommand(doc, this.fragmentToHtml(fragment));
                }.bind(this));
                this.rememberUndoState(editable, contentBefore, selectionBefore);
                return;
            }

            var plan = this.buildListReplacement(span, fragment);
            this.insertAsSingleEdit(editable, function () {
                // Replacing the whole enclosing list through one execCommand call keeps the
                // edit atomic for native undo: intermediate cleanup states are never exposed.
                var selectRange = doc.createRange();
                selectRange.selectNode(span.list);
                MediumEditor.selection.selectRange(doc, selectRange);
                doc.execCommand('insertHTML', false, plan.html);

                var marker = editable.querySelector('[data-mepaste-caret]');
                if (marker) {
                    this.placeCaretAtMarker(marker);
                } else {
                    this.placeCaretAtEnd(editable);
                }
            }.bind(this));
            this.rememberUndoState(editable, contentBefore, selectionBefore);
        },

        // Fallback caret placement: end of the editable's visible text.
        placeCaretAtEnd: function (editable) {
            var doc = this.document,
                walker = this.createTextWalker(editable, false),
                last = null,
                textNode;
            while ((textNode = walker.nextNode())) {
                last = textNode;
            }
            var range = doc.createRange();
            if (last) {
                range.setStart(last, last.nodeValue.length);
            } else {
                range.selectNodeContents(editable);
                range.collapse(false);
            }
            range.collapse(true);
            MediumEditor.selection.selectRange(doc, range);
        },

        rememberUndoState: function (editable, contentBefore, selectionBefore) {
            this.pendingUndo = {
                editable: editable,
                contentBefore: contentBefore,
                selectionBefore: selectionBefore
            };
        },

        // Put the caret at the logical end of the inserted content. The marker sits inside
        // the final replacement li; prefer a position right after its preceding text node so
        // the selection reports a real text position rather than an element boundary.
        placeCaretAtMarker: function (marker) {
            var doc = this.document,
                range = doc.createRange(),
                previous = marker.previousSibling;

            if (previous && previous.nodeType === 3) {
                range.setStart(previous, previous.nodeValue.length);
            } else if (previous && previous.nodeType === 1) {
                var leaf = this.deepestLastTextNode(previous);
                if (leaf) {
                    range.setStart(leaf, leaf.nodeValue.length);
                } else {
                    range.setStartBefore(marker);
                }
            } else {
                range.setStartBefore(marker);
            }
            range.collapse(true);
            MediumEditor.selection.selectRange(doc, range);
            marker.parentNode.removeChild(marker);
        },

        deepestLastTextNode: function (el) {
            var node = el;
            while (node.lastChild) {
                node = node.lastChild;
            }
            return node.nodeType === 3 ? node : null;
        },

        // Disable editableInput while the DOM is being rearranged, then emit exactly one
        // editableInput for the whole paste and refresh the internal content cache.
        insertAsSingleEdit: function (editable, work) {
            var events = this.base && this.base.events,
                wasDisabled = events && events.disabledEvents &&
                    events.disabledEvents.editableInput !== undefined;

            if (events && !wasDisabled) {
                events.disableCustomEvent('editableInput');
            }

            try {
                work();
            } finally {
                if (events && !wasDisabled) {
                    events.enableCustomEvent('editableInput');
                    events.triggerCustomEvent(
                        'editableInput',
                        { target: editable, currentTarget: editable },
                        editable
                    );
                    if (events.contentCache) {
                        events.contentCache[editable.getAttribute('medium-editor-index')] = editable.innerHTML;
                    }
                }
            }
        },

        /* --------------------------- list span analysis --------------------------- */

        // If the range lives inside one or more <li> of the same enclosing list, return
        // the structural description of the selected span; otherwise null.
        describeListSpan: function (range) {
            var startLi = this.closestListItem(range.startContainer),
                endLi = this.closestListItem(range.endContainer);

            if (!startLi || !endLi) {
                return null;
            }

            var list = startLi.parentNode;
            if (!list || (list.nodeName.toLowerCase() !== 'ul' && list.nodeName.toLowerCase() !== 'ol')) {
                return null;
            }
            if (endLi.parentNode !== list) {
                return null;
            }

            // Measure against the li's own text only, mirroring findTextPoint, so a nested
            // list's text never shifts the split offsets.
            var startOffset = this.liTextOffset(startLi, range.startContainer, range.startOffset),
                endOffset = this.liTextOffset(endLi, range.endContainer, range.endOffset);

            // Backward and cross-item selections are normalized to document order so every
            // caller works with a forward span.
            if (startLi !== endLi &&
                    (startLi.compareDocumentPosition(endLi) & Node.DOCUMENT_POSITION_PRECEDING)) {
                var liTmp = startLi;
                startLi = endLi;
                endLi = liTmp;
                var offsetTmp = startOffset;
                startOffset = endOffset;
                endOffset = offsetTmp;
            } else if (startLi === endLi && endOffset < startOffset) {
                var tmp = startOffset;
                startOffset = endOffset;
                endOffset = tmp;
            }

            return {
                list: list,
                startLi: startLi,
                endLi: endLi,
                startOffset: startOffset,
                endOffset: endOffset,
                collapsed: range.collapsed
            };
        },

        closestListItem: function (node) {
            if (node && node.nodeType === 3) {
                node = node.parentNode;
            }
            while (node && node.nodeType === 1) {
                if (node.nodeName.toLowerCase() === 'li') {
                    return node;
                }
                node = node.parentNode;
            }
            return null;
        },

        liTextOffset: function (root, container, offset) {
            var doc = this.document,
                walker = this.createLiTextWalker(root),
                total = 0,
                textNode;

            while ((textNode = walker.nextNode())) {
                if (textNode === container) {
                    return total + offset;
                }
                total += textNode.nodeValue.length;
            }

            // Fallback for points not on a li-owned text node (e.g. an element boundary).
            var pre = doc.createRange();
            pre.selectNodeContents(root);
            pre.setEnd(container, offset);
            return pre.toString().length;
        },

        // Walker over the li's own text, skipping any text contributed by nested lists.
        createLiTextWalker: function (root) {
            return this.createTextWalker(root, true);
        },

        // Text walker for a block container. When skipListText is true, text inside nested
        // ul/ol does not contribute to the measured character offsets.
        createTextWalker: function (root, skipListText) {
            var doc = this.document;
            return doc.createTreeWalker(root, NodeFilter.SHOW_TEXT, {
                acceptNode: function (textNode) {
                    if (!skipListText) {
                        return NodeFilter.FILTER_ACCEPT;
                    }
                    var parent = textNode.parentNode;
                    while (parent && parent !== root) {
                        if (parent.nodeName && (parent.nodeName.toLowerCase() === 'ul' ||
                                parent.nodeName.toLowerCase() === 'ol')) {
                            return NodeFilter.FILTER_REJECT;
                        }
                        parent = parent.parentNode;
                    }
                    return NodeFilter.FILTER_ACCEPT;
                }
            }, false);
        },

        /* --------------------------- list replacement --------------------------- */

        // Build the HTML for the new enclosing list: untouched sibling items first, then
        // the replacement items for the selected span, then the remaining siblings.
        buildListReplacement: function (span, fragment) {
            var doc = this.document,
                list = span.list,
                newList = doc.createElement(list.nodeName.toLowerCase()),
                items = Array.prototype.slice.call(list.children),
                startIndex = items.indexOf(span.startLi),
                endIndex = items.indexOf(span.endLi);

            // Siblings before the selected span are reused verbatim.
            for (var i = 0; i < startIndex; i += 1) {
                newList.appendChild(items[i].cloneNode(true));
            }

            // The replacement region is assembled from: before-part, pasted blocks, after-part.
            var replacement = this.buildReplacementItems(span, fragment);
            replacement.items.forEach(function (item) {
                newList.appendChild(item);
            });

            // Siblings after the selected span are reused verbatim, so unselected items and
            // continuous ordered-list numbering are both preserved.
            for (i = endIndex + 1; i < items.length; i += 1) {
                newList.appendChild(items[i].cloneNode(true));
            }

            var marker = doc.createElement('span');
            marker.setAttribute('data-mepaste-caret', 'true');
            replacement.caretHost.appendChild(marker);

            var wrapper = doc.createElement('div');
            wrapper.appendChild(newList);
            return { html: wrapper.innerHTML };
        },

        /* ------------------------- generic block insertion ------------------------- */

        // Handle a selection inside a normal block (p, heading, ...) rather than an li.
        // Rebuild the block so the selected part is replaced by the pasted block sequence,
        // with paragraphs split at block boundaries and lists never wrapped in a paragraph.
        buildBlockInsertion: function (range, editable, fragment) {
            var doc = this.document,
                block = MediumEditor.util.getClosestBlockContainer(range.startContainer),
                endBlock = MediumEditor.util.getClosestBlockContainer(range.endContainer);

            if (!block || block === editable || MediumEditor.util.isMediumEditorElement(block)) {
                return null;
            }
            if (block.nodeName.toLowerCase() === 'li' || (block.closest && block.closest('li'))) {
                return null;
            }
            // Selections spanning two different blocks are left to the native command,
            // which already splits them correctly.
            if (endBlock !== block) {
                return null;
            }

            var startOffset = this.blockTextOffset(block, range.startContainer, range.startOffset),
                endOffset = this.blockTextOffset(block, range.endContainer, range.endOffset);

            if (endOffset < startOffset) {
                var swap = startOffset;
                startOffset = endOffset;
                endOffset = swap;
            }

            var startParts = this.splitBlockParts(block, startOffset, true),
                endParts = this.splitBlockParts(block, endOffset, false),
                output = [],
                tagName = block.nodeName.toLowerCase(),
                current = doc.createElement(tagName);

            output.push(current);
            this.appendFragment(current, startParts.inline);

            var caretHost = current;
            this.collectBlocks(fragment).forEach(function (pasted, index) {
                var name = pasted.nodeName.toLowerCase();

                if (name === 'ul' || name === 'ol') {
                    // Lists become block siblings of paragraphs, never children of one.
                    output.push(pasted);
                    current = doc.createElement(tagName);
                    output.push(current);
                    caretHost = pasted;
                    return;
                }

                if (name === 'li') {
                    // A stray li cannot live outside a list; re-home it inside a fresh ul.
                    var wrapperList = doc.createElement('ul');
                    wrapperList.appendChild(pasted);
                    output.push(wrapperList);
                    current = doc.createElement(tagName);
                    output.push(current);
                    caretHost = wrapperList;
                    return;
                }

                // Paragraph-like block: the first continues the current block, further ones
                // open a new sibling of the same kind.
                if (index === 0 && this.isBlockEmpty(current)) {
                    this.appendBlockInline(current, pasted);
                } else {
                    current = doc.createElement(name);
                    this.appendBlockInline(current, pasted);
                    output.push(current);
                }
                caretHost = current;
            }, this);

            if (this.fragmentHasContent(endParts.inline)) {
                if (this.isBlockEmpty(current)) {
                    this.appendFragment(current, endParts.inline);
                } else {
                    var tail = doc.createElement(tagName);
                    this.appendFragment(tail, endParts.inline);
                    output.push(tail);
                }
            }

            // Drop empty scratch blocks, keeping blocks that carry a list or real content.
            output = output.filter(function (node) {
                if (node.nodeName.toLowerCase() === 'ul' || node.nodeName.toLowerCase() === 'ol') {
                    return true;
                }
                if (node.textContent.trim() === '' && !node.querySelector('ul,ol,a,img')) {
                    // Keep the block that hosts the caret marker.
                    return node === caretHost;
                }
                return true;
            });

            if (!output.length) {
                current = doc.createElement(tagName);
                output.push(current);
                caretHost = current;
            }

            output.forEach(this.pruneEmptyInlineElements, this);

            // A marker cannot be a direct child of a list; anchor it inside the last li.
            if (caretHost.nodeName.toLowerCase() === 'ul' || caretHost.nodeName.toLowerCase() === 'ol') {
                var lastItem = caretHost.lastElementChild;
                caretHost = lastItem || caretHost;
            }

            var marker = doc.createElement('span');
            marker.setAttribute('data-mepaste-caret', 'true');
            caretHost.appendChild(marker);

            var wrapper = doc.createElement('div');
            output.forEach(function (node) {
                wrapper.appendChild(node);
            });

            return { block: block, html: wrapper.innerHTML };
        },

        isBlockEmpty: function (block) {
            return block.textContent.trim() === '' && !block.querySelector('ul,ol');
        },

        findBlockTextPoint: function (root, offset) {
            var walker = this.createTextWalker(root, false),
                current = 0,
                textNode;

            while ((textNode = walker.nextNode())) {
                var next = current + textNode.nodeValue.length;
                if (offset <= next) {
                    return { node: textNode, offset: offset - current };
                }
                current = next;
            }

            textNode = root.lastChild;
            while (textNode && textNode.nodeType !== 3) {
                textNode = textNode.lastChild;
            }
            if (textNode) {
                return { node: textNode, offset: textNode.nodeValue.length };
            }
            return { node: root, offset: root.childNodes.length };
        },

        blockTextOffset: function (root, container, offset) {
            var walker = this.createTextWalker(root, false),
                total = 0,
                textNode;

            while ((textNode = walker.nextNode())) {
                if (textNode === container) {
                    return total + offset;
                }
                total += textNode.nodeValue.length;
            }

            var pre = this.document.createRange();
            pre.selectNodeContents(root);
            pre.setEnd(container, offset);
            return pre.toString().length;
        },

        splitBlockParts: function (block, offset, isStart) {
            var doc = this.document,
                clone = block.cloneNode(true),
                point = this.findBlockTextPoint(clone, offset),
                range = doc.createRange(),
                inline = doc.createDocumentFragment();

            if (isStart) {
                range.selectNodeContents(clone);
                range.setEnd(point.node, point.offset);
            } else {
                range.selectNodeContents(clone);
                range.setStart(point.node, point.offset);
            }

            var part = range.extractContents();
            while (part.firstChild) {
                inline.appendChild(part.firstChild);
            }
            return { inline: inline };
        },

        buildReplacementItems: function (span, fragment) {
            var doc = this.document,
                startParts = this.splitListItemParts(span.startLi, span.startOffset, true),
                endParts = this.splitListItemParts(span.endLi, span.endOffset, false),
                items = [],
                current = doc.createElement('li'),
                caretHost = current;

            items.push(current);
            this.appendFragment(current, startParts.inline);

            // Nested lists before the selection stay attached to the before-part li. They
            // are added first so placeBlock knows the li already carries block content and
            // opens a fresh li for the pasted paragraph instead of merging into it.
            startParts.nested.forEach(function (nested) {
                current.appendChild(nested);
            });

            var blocks = this.collectBlocks(fragment);
            blocks.forEach(function (block, index) {
                current = this.placeBlock(items, current, block, index === 0);
                // The caret must land at the logical end of the *pasted* content, which is
                // the item that received the last pasted block - not the unselected tail.
                caretHost = current;
            }, this);

            // The unselected tail of the span becomes the final replacement item.
            if (this.fragmentHasContent(endParts.inline) || endParts.nested.length) {
                var tail = current;
                if (current.textContent !== '' || current.querySelector('ul,ol')) {
                    tail = doc.createElement('li');
                    items.push(tail);
                }
                this.appendFragment(tail, endParts.inline);
                endParts.nested.forEach(function (nested) {
                    tail.appendChild(nested);
                });
            }

            // A leading placeholder li is dropped only for a real selection: for a collapsed
            // caret the before/after text still needs the item to exist. Pasted empty li are
            // unaffected because they arrive through normalizeLists inside their own list.
            if (!span.collapsed && items.length > 1) {
                var first = items[0];
                if (first.textContent === '' && !first.querySelector('ul,ol')) {
                    items.shift();
                    if (caretHost === first) {
                        caretHost = items[0];
                    }
                }
            }

            if (!items.length) {
                items.push(doc.createElement('li'));
                caretHost = items[0];
            }

            // Selected-only inline wrappers (e.g. a <b> around the replaced text) survive as
            // empty elements; drop those while keeping genuinely pasted empty list items.
            items.forEach(this.pruneEmptyInlineElements, this);

            return { items: items, caretHost: caretHost };
        },

        pruneEmptyInlineElements: function (root) {
            var inlineNames = ['b', 'strong', 'i', 'em', 'u', 's', 'a', 'span'];
            Array.prototype.forEach.call(root.querySelectorAll(inlineNames.join(',')), function (el) {
                if (el.textContent === '' && el.children.length === 0 && el.parentNode) {
                    el.parentNode.removeChild(el);
                }
            });
        },

        // Split an li at a character offset. Work on a clone so the original DOM and the
        // start/end offsets of a range inside the same li stay valid across both splits.
        splitListItemParts: function (li, offset, isStart) {
            var doc = this.document,
                clone = li.cloneNode(true),
                point = this.findTextPoint(clone, offset),
                range = doc.createRange(),
                inline = doc.createDocumentFragment(),
                nested = [];

            if (isStart) {
                range.selectNodeContents(clone);
                range.setEnd(point.node, point.offset);
            } else {
                range.selectNodeContents(clone);
                range.setStart(point.node, point.offset);
            }

            var part = range.extractContents();
            while (part.firstChild) {
                var child = part.firstChild;
                part.removeChild(child);
                if (child.nodeType === 1 && (child.nodeName.toLowerCase() === 'ul' || child.nodeName.toLowerCase() === 'ol')) {
                    nested.push(child);
                } else {
                    inline.appendChild(child);
                }
            }

            return { inline: inline, nested: nested };
        },

        // Place one pasted block relative to the current replacement li. The first paragraph
        // continues the current li (block boundaries start a new li); lists nest in the li.
        placeBlock: function (items, current, block, isFirst) {
            var doc = this.document,
                name = block.nodeName.toLowerCase();

            if (name === 'ul' || name === 'ol') {
                // A nested list belongs to the current li and, per HTML5, is its last child.
                current.appendChild(block);
                return current;
            }

            if (name === 'li') {
                var liItem = doc.createElement('li');
                while (block.firstChild) {
                    liItem.appendChild(block.firstChild);
                }
                items.push(liItem);
                return liItem;
            }

            // Void blocks (hr, img) have no inline children to merge; keep them intact.
            if (!block.firstChild) {
                var voidLi = doc.createElement('li');
                voidLi.appendChild(block);
                items.push(voidLi);
                return voidLi;
            }

            // Semantic flow blocks other than paragraphs keep their tag (li permits flow
            // content) and occupy their own replacement li at the block boundary.
            if (name !== 'p' && name !== 'div') {
                var blockLi = doc.createElement('li');
                blockLi.appendChild(block);
                items.push(blockLi);
                return blockLi;
            }

            // Paragraphs are block boundaries. The first one continues the current li
            // (which holds the text before the selection); every further one opens a fresh
            // li, unless the current li is still an empty shell.
            if ((isFirst && !current.querySelector('ul,ol')) ||
                    (current.textContent === '' && !current.querySelector('ul,ol'))) {
                this.appendBlockInline(current, block);
                return current;
            }

            var nextLi = doc.createElement('li');
            this.appendBlockInline(nextLi, block);
            items.push(nextLi);
            return nextLi;
        },

        appendBlockInline: function (li, block) {
            while (block.firstChild) {
                li.appendChild(block.firstChild);
            }
        },

        /* ------------------------------ normalization ------------------------------ */

        // Flatten block wrappers that cannot legally nest (ul/ol/p/div inside p, or div
        // wrapping blocks), and turn inline-only divs into paragraphs.
        flattenBogusBlocks: function (root) {
            var self = this;

            var findOffender = function () {
                var all = root.querySelectorAll('p, div');
                for (var i = 0; i < all.length; i += 1) {
                    if (all[i].querySelector('p,div,ul,ol,li,h1,h2,h3,h4,h5,h6,blockquote,pre,table')) {
                        return all[i];
                    }
                }
                return null;
            };

            var offender = findOffender();
            while (offender) {
                var parent = offender.parentNode;
                while (offender.firstChild) {
                    parent.insertBefore(offender.firstChild, offender);
                }
                parent.removeChild(offender);
                offender = findOffender();
            }

            Array.prototype.forEach.call(root.querySelectorAll('div'), function (div) {
                if (self.hasOnlyInlineContent(div)) {
                    var p = self.document.createElement('p');
                    while (div.firstChild) {
                        p.appendChild(div.firstChild);
                    }
                    div.parentNode.replaceChild(p, div);
                }
            });
        },

        hasOnlyInlineContent: function (el) {
            for (var node = el.firstChild; node; node = node.nextSibling) {
                if (node.nodeType === 1 && MediumEditor.util.isBlockContainer(node)) {
                    return false;
                }
            }
            return true;
        },

        // Enforce legal list shape: lists contain only li, nested lists live inside an li
        // and are its last child, and empty li are retained rather than silently dropped.
        normalizeLists: function (root) {
            var self = this;

            // Re-home stray li elements (not contained by a list) inside a fresh ul.
            Array.prototype.forEach.call(root.querySelectorAll('li'), function (item) {
                var parent = item.parentNode;
                if (parent && parent.nodeName.toLowerCase() !== 'li' &&
                        parent.nodeName.toLowerCase() !== 'ul' && parent.nodeName.toLowerCase() !== 'ol') {
                    var list = self.document.createElement('ul');
                    parent.insertBefore(list, item);
                    list.appendChild(item);
                }
            });

            Array.prototype.forEach.call(root.querySelectorAll('ul,ol'), function (list) {
                var parent = list.parentNode;
                if (parent && (parent.nodeName.toLowerCase() === 'ul' || parent.nodeName.toLowerCase() === 'ol')) {
                    var wrapperLi = self.document.createElement('li');
                    parent.insertBefore(wrapperLi, list);
                    wrapperLi.appendChild(list);
                }

                var child = list.firstChild;
                while (child) {
                    var next = child.nextSibling;
                    if (child.nodeType === 1 && child.nodeName.toLowerCase() !== 'li') {
                        var item = self.document.createElement('li');
                        list.insertBefore(item, child);
                        item.appendChild(child);
                    } else if (child.nodeType === 3 && child.nodeValue.trim() !== '') {
                        var textItem = self.document.createElement('li');
                        list.insertBefore(textItem, child);
                        textItem.appendChild(child);
                    }
                    child = next;
                }
            });

            // Nested lists become the final child of their owning li. Snapshot the children
            // first: appending a node to its own parent mutates the live collection.
            Array.prototype.forEach.call(root.querySelectorAll('li'), function (item) {
                Array.prototype.slice.call(item.children).forEach(function (child) {
                    if (child.nodeName.toLowerCase() === 'ul' || child.nodeName.toLowerCase() === 'ol') {
                        item.appendChild(child);
                    }
                });
            });
        },

        /* -------------------------------- fragments -------------------------------- */

        // Match the legacy pasteHTML behavior of turning every &nbsp; into a plain space.
        normalizeNonBreakingSpaces: function (root) {
            var walker = this.document.createTreeWalker(root, NodeFilter.SHOW_TEXT, null, false),
                textNode;
            while ((textNode = walker.nextNode())) {
                if (textNode.nodeValue.indexOf('\u00A0') !== -1) {
                    textNode.nodeValue = textNode.nodeValue.replace(/\u00A0/g, ' ');
                }
            }
        },

        toFragment: function (source) {
            if (!source) {
                return this.document.createDocumentFragment();
            }
            if (source.nodeType === 11) {
                return source.cloneNode(true);
            }
            if (source.nodeType === 1 && source.nodeName.toLowerCase() === 'body') {
                var bodyFragment = this.document.createDocumentFragment();
                while (source.firstChild) {
                    bodyFragment.appendChild(source.firstChild);
                }
                return bodyFragment;
            }
            if (source.nodeType === 1) {
                var elementFragment = this.document.createDocumentFragment();
                elementFragment.appendChild(source.cloneNode(true));
                return elementFragment;
            }
            // HTML string fallback.
            var div = this.document.createElement('div');
            div.innerHTML = source;
            var stringFragment = this.document.createDocumentFragment();
            while (div.firstChild) {
                stringFragment.appendChild(div.firstChild);
            }
            return stringFragment;
        },

        fragmentToHtml: function (source) {
            var div = this.document.createElement('div');
            div.appendChild(this.toFragment(source).cloneNode(true));
            return div.innerHTML;
        },

        // Top-level block sequence of the fragment. Loose inline runs become paragraphs so
        // block splitting has one uniform shape.
        collectBlocks: function (fragment) {
            var blocks = [],
                inlineRun = null;

            var flushInline = function () {
                if (inlineRun && inlineRun.childNodes.length) {
                    blocks.push(inlineRun);
                }
                inlineRun = null;
            };

            for (var node = fragment.firstChild; node; node = node.nextSibling) {
                if (node.nodeType === 1 && MediumEditor.util.isBlockContainer(node)) {
                    flushInline();
                    blocks.push(node);
                } else if (node.nodeType === 1 || (node.nodeType === 3 && node.nodeValue.trim() !== '')) {
                    if (!inlineRun) {
                        inlineRun = this.document.createElement('p');
                    }
                    inlineRun.appendChild(node.cloneNode(true));
                }
            }
            flushInline();

            return blocks;
        },

        appendFragment: function (el, fragment) {
            while (fragment.firstChild) {
                el.appendChild(fragment.firstChild);
            }
        },

        // A fragment counts as empty when it only holds whitespace text nodes (a collapsed
        // range extraction leaves such a node behind).
        fragmentHasContent: function (fragment) {
            for (var node = fragment.firstChild; node; node = node.nextSibling) {
                if (node.nodeType === 1) {
                    return true;
                }
                if (node.nodeType === 3 && node.nodeValue.trim() !== '') {
                    return true;
                }
            }
            return false;
        },

        // Walk the visible text of a container and return the (text node, offset) point at
        // the given character offset, ignoring text inside nested lists.
        findTextPoint: function (root, offset) {
            var walker = this.createLiTextWalker(root),
                current = 0,
                textNode;

            while ((textNode = walker.nextNode())) {
                var next = current + textNode.nodeValue.length;
                if (offset <= next) {
                    return { node: textNode, offset: offset - current };
                }
                current = next;
            }

            textNode = root.lastChild;
            while (textNode && textNode.nodeType !== 3) {
                textNode = textNode.lastChild;
            }
            if (textNode) {
                return { node: textNode, offset: textNode.nodeValue.length };
            }
            return { node: root, offset: root.childNodes.length };
        },

        // TODO (6.0): Make this an internal helper instead of member of paste handler
        isCommonBlock: function (el) {
            return (el && (el.nodeName.toLowerCase() === 'p' || el.nodeName.toLowerCase() === 'div'));
        },

        // TODO (6.0): Make this an internal helper instead of member of paste handler
        filterCommonBlocks: function (el) {
            if (/^\s*$/.test(el.textContent) && el.parentNode) {
                el.parentNode.removeChild(el);
            }
        },

        // TODO (6.0): Make this an internal helper instead of member of paste handler
        filterLineBreak: function (el) {
            if (this.isCommonBlock(el.previousElementSibling)) {
                // remove stray br's following common block elements
                this.removeWithParent(el);
            } else if (this.isCommonBlock(el.parentNode) && (el.parentNode.firstChild === el || el.parentNode.lastChild === el)) {
                // remove br's just inside open or close tags of a div/p
                this.removeWithParent(el);
            } else if (el.parentNode && el.parentNode.childElementCount === 1 && el.parentNode.textContent === '') {
                // and br's that are the only child of elements other than div/p
                this.removeWithParent(el);
            }
        },

        // TODO (6.0): Make this an internal helper instead of member of paste handler
        // remove an element, including its parent, if it is the only element within its parent
        removeWithParent: function (el) {
            if (el && el.parentNode) {
                if (el.parentNode.parentNode && el.parentNode.childElementCount === 1) {
                    el.parentNode.parentNode.removeChild(el.parentNode);
                } else {
                    el.parentNode.removeChild(el);
                }
            }
        },

        // TODO (6.0): Make this an internal helper instead of member of paste handler
        cleanupSpans: function (containerEl) {
            var i,
                el,
                newEl,
                spans = containerEl.querySelectorAll('.replace-with'),
                isCEF = function (el) {
                    return (el && el.nodeName !== '#text' && el.getAttribute('contenteditable') === 'false');
                };

            for (i = 0; i < spans.length; i += 1) {
                el = spans[i];
                newEl = this.document.createElement(el.classList.contains('bold') ? 'b' : 'i');

                if (el.classList.contains('bold') && el.classList.contains('italic')) {
                    // add an i tag as well if this has both italics and bold
                    newEl.innerHTML = '<i>' + el.innerHTML + '</i>';
                } else {
                    newEl.innerHTML = el.innerHTML;
                }
                el.parentNode.replaceChild(newEl, el);
            }

            spans = containerEl.querySelectorAll('span');
            for (i = 0; i < spans.length; i += 1) {
                el = spans[i];

                // bail if span is in contenteditable = false
                if (MediumEditor.util.traverseUp(el, isCEF)) {
                    return false;
                }

                // remove empty spans, replace others with their contents
                MediumEditor.util.unwrap(el, this.document);
            }
        }
    });

    MediumEditor.extensions.paste = PasteHandler;
}());
