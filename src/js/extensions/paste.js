(function () {
    'use strict';

    /* Helpers and internal variables that don't need to be members of actual paste handler */

    var pasteBinDefaultContent = '%ME_PASTEBIN%',
        lastRange = null,
        keyboardPasteEditable = null,
        stopProp = function (event) {
            event.stopPropagation();
        },
        // One execCommand wrapper per document, shared by every paste extension instance.
        // Programmatic undo/redo (and headless drivers) bypass beforeinput, so custom paste
        // transactions are restored through this shared hook.
        execCommandRegistry = [];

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

            // Custom (non-native) paste transactions keep their own undo/redo bookkeeping.
            // The stacks are per editable and are flushed as soon as a native edit happens,
            // so the browser history cannot diverge from what undo restores.
            this.customHistory = {};
            this.boundHandleBeforeInput = this.handleBeforeInput.bind(this);
            this.boundFlushHistory = this.flushCustomHistory.bind(this);

            if (this.forcePlainText || this.cleanPastedHTML) {
                this.subscribe('editableKeydown', this.handleKeydown.bind(this));
                // We need access to the full event data in paste
                // so we can't use the editablePaste event here
                this.getEditorElements().forEach(function (element) {
                    this.attachEditorListeners(element);
                }, this);
                this.subscribe('addElement', this.handleAddElement.bind(this));

                // Only intercept native history commands when we may own custom transactions.
                this.installExecCommandWrapper();
            }
        },

        attachEditorListeners: function (element) {
            this.on(element, 'paste', this.handlePaste.bind(this));
            // cancelable beforeinput (Input Events Level 2) carries historyUndo/redo
            this.on(element, 'beforeinput', this.boundHandleBeforeInput, true);
            // any genuine native edit invalidates the custom paste history
            this.on(element, 'input', this.boundFlushHistory, true);
        },

        handleAddElement: function (event, editable) {
            this.attachEditorListeners(editable);
        },

        destroy: function () {
            // Make sure pastebin is destroyed in case it's still around for some reason
            if (this.forcePlainText || this.cleanPastedHTML) {
                this.removePasteBin();
            }
            this.uninstallExecCommandWrapper();
            this.customHistory = {};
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
            MediumEditor.util.insertHTMLCommand(this.document, html);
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
            // since that is better than nothing right
            if (!pasteBinHtml || pasteBinHtml === pasteBinDefaultContent) {
                return false;
            }

            return pasteBinHtml;
        },

        cleanPaste: function (text) {
            // Every cleaned paste goes through the structured editing path. When the cleaned
            // content contains no list structure, that path inserts the cleaned fragment with
            // the same native command the legacy implementation used, so existing behavior is
            // preserved while list-heavy pastes get deterministic block handling.
            this.structuredPaste(text);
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

            MediumEditor.util.insertHTMLCommand(this.document, fragmentBody.innerHTML.replace(/&nbsp;/g, ' '));
        },

        /*
         * Structured, single-transaction paste path. It reuses the exact cleanPaste
         * configuration (replacements, cleanAttrs, cleanTags, unwrapTags, span cleanup) and
         * turns the result into a valid block sequence:
         *
         *  - nested ul/ol stay attached to their owning <li>
         *  - paragraphs are split at block boundaries and never wrap a list
         *  - list items outside the selection are left in place, so ordered lists keep their
         *    numbering and no item is swallowed or duplicated
         *  - the inline content before/after the selection keeps its original formatting
         *
         * The cleanup happens in a detached document. The live editable is only touched once,
         * via direct DOM mutation inside a custom transaction, so undo restores the previous
         * content and selection in a single step without exposing cleanup intermediates.
         */
        structuredPaste: function (text) {
            var doc = this.document,
                range = MediumEditor.selection.getSelectionRange(doc),
                cleaned,
                pasteRoot,
                blocks,
                editable;

            if (!range) {
                // No active selection: fall back to the legacy command-based insertion, which
                // itself no-ops safely when nothing can receive the paste.
                cleaned = this.buildCleanedPasteBody(text);
                return this.insertCleanedBody(cleaned);
            }

            // Clean on detached nodes only: no live mutation (and therefore no undo entry)
            // exists before the final replacement.
            cleaned = this.buildCleanedPasteBody(text);

            editable = MediumEditor.util.getContainerEditorElement(range.startContainer);
            if (!editable) {
                return this.insertCleanedBody(cleaned);
            }

            if (!this.elementContainsBlockStructure(cleaned)) {
                // Pure inline content (e.g. a single bold run): native command insertion keeps
                // the legacy single-step behavior and leaves the caret inside the run. This must
                // run before normalizePasteBlocks, which moves the cleaned nodes into blocks.
                return this.insertCleanedBody(cleaned);
            }

            // Normalize the detached fragment into a linear sequence of well-formed blocks.
            pasteRoot = this.normalizePasteBlocks(cleaned);
            blocks = this.collectBlocks(pasteRoot);

            if (!blocks.length) {
                return;
            }

            // Snapshot before touching the live tree so one custom undo step restores both the
            // markup and the real selection. Cleanup so far only touched detached nodes, so no
            // intermediate state can appear in the browser's undo history.
            var snapshot = {
                html: editable.innerHTML,
                selection: this.base.exportSelection()
            };

            this.base.events.disableCustomEvent('editableInput');
            var lastNode;
            try {
                lastNode = this.applyBlocksAtSelection(range, editable, blocks);
            } finally {
                this.base.events.enableCustomEvent('editableInput');
            }

            if (lastNode) {
                this.placeCaretAtEnd(lastNode);
            }

            // Exactly one consolidated edit notification, regardless of how many input or
            // selectionchange events the browser emits around the mutation.
            this.base.checkContentChanged(editable);

            this.pushCustomHistory(editable, snapshot, {
                html: editable.innerHTML,
                selection: this.base.exportSelection()
            });
        },

        /*
         * Runs the configured replacements and the attribute/tag cleanup against a clipboard
         * HTML string and returns the detached <body> holding the result. This is the same
         * configuration cleanPaste/pasteHTML have always used rather than a sample-specific
         * parser.
         */
        buildCleanedPasteBody: function (text) {
            var i, elList, workEl,
                multiline = /<p|<br|<div/.test(text),
                replacements = [].concat(
                    this.preCleanReplacements || [],
                    createReplacements(),
                    this.cleanReplacements || []),
                options = MediumEditor.util.defaults({}, null, {
                    cleanAttrs: this.cleanAttrs,
                    cleanTags: this.cleanTags,
                    unwrapTags: this.unwrapTags
                }),
                holder = this.document.createElement('div');

            for (i = 0; i < replacements.length; i += 1) {
                text = text.replace(replacements[i][0], replacements[i][1]);
            }

            if (multiline) {
                // double br's aren't converted to p tags, but we want paragraphs.
                holder.innerHTML = '<p>' + text.split('<br><br>').join('</p><p>') + '</p>';

                elList = holder.querySelectorAll('a,p,div,br');
                for (i = 0; i < elList.length; i += 1) {
                    workEl = elList[i];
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
            } else {
                holder.innerHTML = text;
            }

            var pasteBlock = this.document.createDocumentFragment();
            pasteBlock.appendChild(this.document.createElement('body'));
            var fragmentBody = pasteBlock.querySelector('body');
            while (holder.firstChild) {
                fragmentBody.appendChild(holder.firstChild);
            }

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

            return fragmentBody;
        },

        /*
         * True when the cleaned fragment carries any block-level content that must be split at
         * block boundaries rather than inserted inline.
         */
        elementContainsBlockStructure: function (root) {
            return !!(root && root.querySelector &&
                root.querySelector('p,div,h1,h2,h3,h4,h5,h6,blockquote,pre,ul,ol,li,br'));
        },

        insertCleanedBody: function (body) {
            MediumEditor.util.insertHTMLCommand(this.document, body.innerHTML.replace(/&nbsp;/g, ' '));
        },

        /*
         * Rewrites a cleaned paste body into a container whose direct children are only
         * well-formed blocks (p, ul, ol). Inline runs adjacent to blocks are grouped into
         * paragraphs; nested lists remain inside their owning <li>; any block found inside a
         * paragraph is hoisted out, so a ul/ol can never be serialized inside a p.
         */
        normalizePasteBlocks: function (body) {
            var doc = this.document,
                root = doc.createElement('div'),
                inlineBuffer = doc.createElement('p');

            function flushInlineBuffer() {
                if (inlineBuffer.childNodes.length) {
                    root.appendChild(inlineBuffer);
                    inlineBuffer = doc.createElement('p');
                }
            }

            Array.prototype.slice.call(body.childNodes).forEach(function (node) {
                if (node.nodeType === 3) {
                    if (node.nodeValue !== '') {
                        inlineBuffer.appendChild(node);
                    }
                    return;
                }

                if (node.nodeType !== 1) {
                    return;
                }

                var tag = node.nodeName.toLowerCase();

                if (tag === 'ul' || tag === 'ol') {
                    flushInlineBuffer();
                    this.appendNormalizedBlocks(root, this.normalizeList(node));
                    return;
                }

                if (this.isStructuredBlock(tag)) {
                    flushInlineBuffer();
                    this.appendNormalizedBlocks(root, this.normalizeParagraph(node));
                    return;
                }

                if (tag === 'br') {
                    flushInlineBuffer();
                    return;
                }

                if (this.isInlineElement(tag)) {
                    // Inline element (a, strong, b, em, ...): buffer it into the current paragraph
                    inlineBuffer.appendChild(node);
                    return;
                }

                // Unknown element: treat it as a block rather than risk nesting a block inside a
                // paragraph. Flush any buffered inline content and keep the element as its own block.
                flushInlineBuffer();
                root.appendChild(node);
            }, this);

            flushInlineBuffer();
            this.dropEmptyParagraphs(root);
            return root;
        },

        appendNormalizedBlocks: function (root, nodes) {
            var list = nodes.nodeType ? Array.prototype.slice.call(nodes.nodeType === 11 ? nodes.childNodes : [nodes]) : nodes;
            list.forEach(function (node) {
                root.appendChild(node);
            });
        },

        isStructuredBlock: function (tag) {
            return tag === 'p' || tag === 'div' || /^h[1-6]$/.test(tag) ||
                tag === 'blockquote' || tag === 'pre';
        },

        /*
         * The inline element set that may legitimately live directly inside a paragraph or an
         * li's text run. Anything else is treated as a block to avoid illegal block-in-p HTML.
         */
        isInlineElement: function (tag) {
            return tag === 'a' || tag === 'abbr' || tag === 'b' || tag === 'bdi' || tag === 'bdo' ||
                tag === 'br' || tag === 'cite' || tag === 'code' || tag === 'data' || tag === 'dfn' ||
                tag === 'em' || tag === 'i' || tag === 'kbd' || tag === 'mark' || tag === 'q' ||
                tag === 'rp' || tag === 'rt' || tag === 'ruby' || tag === 's' || tag === 'samp' ||
                tag === 'small' || tag === 'span' || tag === 'strong' || tag === 'sub' || tag === 'sup' ||
                tag === 'time' || tag === 'u' || tag === 'var' || tag === 'wbr' ||
                tag === 'img' || tag === 'input' || tag === 'hr';
        },

        /*
         * Copies a source list into a new ul/ol containing only li children. Nested lists stay
         * attached to an li and empty li elements are preserved as structural items.
         */
        normalizeList: function (listEl) {
            var doc = this.document,
                list = doc.createElement(listEl.nodeName.toLowerCase()),
                currentLi = null;

            Array.prototype.slice.call(listEl.childNodes).forEach(function (node) {
                if (node.nodeType === 3) {
                    if (node.nodeValue.trim() !== '' && currentLi) {
                        currentLi.appendChild(doc.createTextNode(node.nodeValue.replace(/^\s+|\s+$/g, ' ')));
                    }
                    return;
                }

                if (node.nodeType !== 1) {
                    return;
                }

                var tag = node.nodeName.toLowerCase();

                if (tag === 'li') {
                    currentLi = doc.createElement('li');
                    this.appendLiContent(currentLi, node);
                    list.appendChild(currentLi);
                    return;
                }

                if (tag === 'ul' || tag === 'ol') {
                    var nested = this.normalizeList(node);
                    if (!currentLi) {
                        currentLi = doc.createElement('li');
                        list.appendChild(currentLi);
                    }
                    currentLi.appendChild(nested);
                    return;
                }

                if (!currentLi) {
                    currentLi = doc.createElement('li');
                    list.appendChild(currentLi);
                }
                this.appendBlockContent(currentLi, node);
            }, this);

            return list;
        },

        /*
         * Copies the content of a source li into a target li. Paragraph-like children are
         * hoisted into inline content plus nested lists so the item never holds a p/div.
         */
        appendLiContent: function (targetLi, sourceLi) {
            Array.prototype.slice.call(sourceLi.childNodes).forEach(function (node) {
                this.appendBlockContent(targetLi, node);
            }, this);
        },

        appendBlockContent: function (container, node) {
            if (node.nodeType === 3) {
                container.appendChild(node.cloneNode(true));
                return;
            }

            if (node.nodeType !== 1) {
                return;
            }

            var tag = node.nodeName.toLowerCase();

            if (tag === 'ul' || tag === 'ol') {
                container.appendChild(this.normalizeList(node));
                return;
            }

            if (this.isStructuredBlock(tag)) {
                Array.prototype.slice.call(node.childNodes).forEach(function (child) {
                    this.appendBlockContent(container, child);
                }, this);
                return;
            }

            if (tag === 'br') {
                return;
            }

            container.appendChild(node.cloneNode(true));
        },

        /*
         * Normalizes a paragraph-like block into a fragment of inline-only paragraphs plus
         * sibling list/block elements, guaranteeing no block element stays nested in a p.
         */
        normalizeParagraph: function (blockEl) {
            var doc = this.document,
                fragment = doc.createDocumentFragment(),
                paragraph = doc.createElement('p');

            Array.prototype.slice.call(blockEl.childNodes).forEach(function (node) {
                if (node.nodeType === 1) {
                    var tag = node.nodeName.toLowerCase();
                    if (tag === 'ul' || tag === 'ol') {
                        if (paragraph.childNodes.length) {
                            fragment.appendChild(paragraph);
                            paragraph = doc.createElement('p');
                        }
                        fragment.appendChild(this.normalizeList(node));
                        return;
                    }
                    if (this.isStructuredBlock(tag)) {
                        if (paragraph.childNodes.length) {
                            fragment.appendChild(paragraph);
                            paragraph = doc.createElement('p');
                        }
                        this.appendNormalizedBlocks(fragment, this.normalizeParagraph(node));
                        return;
                    }
                }
                paragraph.appendChild(node.cloneNode(true));
            }, this);

            fragment.appendChild(paragraph);
            this.dropEmptyParagraphs(fragment);
            return fragment;
        },

        dropEmptyParagraphs: function (root) {
            var paragraphs = root.querySelectorAll('p');
            Array.prototype.slice.call(paragraphs).forEach(function (p) {
                if (p.parentNode && /^\s*$/.test(p.textContent) && !p.querySelector('br,img,hr,input')) {
                    p.parentNode.removeChild(p);
                }
            });
        },

        collectBlocks: function (root) {
            return Array.prototype.slice.call(root.childNodes).filter(function (node) {
                return node.nodeType === 1;
            });
        },

        /*
         * Replaces the current selection with the normalized block sequence. The selection
         * itself may be collapsed, reversed, or span two list items: range.deleteContents()
         * removes exactly the selected content and leaves the surviving inline runs around
         * the caret, which are then re-homed into split list items / paragraphs.
         */
        applyBlocksAtSelection: function (range, editable, blocks) {
            var doc = this.document,
                onlyList = blocks.length === 1 && this.isListElement(blocks[0]);

            // Remove the selected content through the native range operation. Unselected
            // sibling items are never touched by deleteContents.
            range.deleteContents();

            // The selection collapses at the insertion point after deletion.
            var caretRange = doc.getSelection().rangeCount ? doc.getSelection().getRangeAt(0) : range;
            var caretNode = caretRange.startContainer,
                listItem = MediumEditor.util.getClosestTag(caretNode, 'li');

            this.pruneEmptyLists(editable);

            if (listItem && editable.contains(listItem)) {
                var insertedNode = this.insertBlocksInListItem(caretRange, listItem, blocks, onlyList);
                this.pruneEmptyLists(editable);
                return insertedNode;
            }

            // A selection spanning two items collapses on the list element itself (between its
            // li children). Splitting there keeps every surviving item in a real list instead
            // of serializing <li> nodes inside a paragraph.
            var listEl = this.findCaretListElement(caretNode, editable);
            if (listEl) {
                var node = this.insertBlocksInList(caretRange, listEl, blocks);
                this.pruneEmptyLists(editable);
                return node;
            }

            var block = MediumEditor.util.getClosestBlockContainer(caretNode);
            if (block && block !== editable && editable.contains(block)) {
                var paragraphNode = this.insertBlocksInParagraph(caretRange, block, blocks);
                this.pruneEmptyLists(editable);
                return paragraphNode;
            }

            return this.insertBlocksAtRange(caretRange, blocks);
        },

        /*
         * Returns the ul/ol that directly owns the caret when the selection is positioned at
         * the list's child boundary rather than inside an li.
         */
        findCaretListElement: function (caretNode, editable) {
            var node = caretNode;
            while (node && node !== editable) {
                if (node.nodeType === 1) {
                    var tag = node.nodeName.toLowerCase();
                    if (tag === 'ul' || tag === 'ol') {
                        return node;
                    }
                    if (tag === 'li') {
                        return null;
                    }
                }
                node = node.parentNode;
            }
            return null;
        },

        /*
         * Splits a list at a caret boundary that sits between items. Items before the boundary
         * keep a same-type head list, items after it keep a continuation list, and the pasted
         * blocks are inserted as siblings at the same level. The boundary items emptied by the
         * selection are dropped, while unselected items are moved (never cloned) so they keep
         * their content and are not duplicated.
         */
        insertBlocksInList: function (caretRange, listEl, blocks) {
            var doc = this.document,
                parent = listEl.parentNode,
                anchor = listEl.nextSibling,
                listTag = listEl.nodeName.toLowerCase(),
                // The caret offset counts all child nodes (including whitespace text), so locate
                // the boundary element by reference instead of treating the offset as an li index.
                boundaryChild = (caretRange.startContainer === listEl) ?
                    listEl.childNodes[caretRange.startOffset] : null,
                children = Array.prototype.filter.call(listEl.children, function (child) {
                    return child.nodeName.toLowerCase() === 'li';
                }),
                boundaryIndex;

            // A whitespace text node can sit between items; resolve to the next element instead.
            if (boundaryChild && boundaryChild.nodeType === 3) {
                boundaryChild = boundaryChild.nextElementSibling;
            }
            boundaryIndex = children.indexOf(boundaryChild);

            var headItems, tailItems,
                sequence = doc.createDocumentFragment();
            if (boundaryIndex === -1) {
                // No element boundary (caret at the very end): everything stays in the head list.
                headItems = children.slice();
                tailItems = [];
            } else {
                headItems = children.slice(0, boundaryIndex);
                tailItems = children.slice(boundaryIndex);
            }

            // Boundary items consumed by the cross-item selection are emptied; trim them from
            // the seam without touching items that still hold unselected content.
            while (headItems.length && this.isEmptyListItem(headItems[headItems.length - 1])) {
                headItems.pop();
            }
            while (tailItems.length && this.isEmptyListItem(tailItems[0])) {
                tailItems.shift();
            }

            if (headItems.length) {
                var headList = doc.createElement(listTag);
                headItems.forEach(function (li) { headList.appendChild(li); });
                sequence.appendChild(headList);
            }

            blocks.forEach(function (block) {
                sequence.appendChild(block);
            });

            if (tailItems.length) {
                var tailList = doc.createElement(listTag);
                tailItems.forEach(function (li) { tailList.appendChild(li); });
                sequence.appendChild(tailList);
            }

            parent.removeChild(listEl);
            var lastNode = null;
            Array.prototype.slice.call(sequence.childNodes).forEach(function (node) {
                parent.insertBefore(node, anchor);
                lastNode = node;
            });
            return blocks[blocks.length - 1] || lastNode;
        },

        isEmptyListItem: function (li) {
            if (li.nodeName.toLowerCase() !== 'li') {
                return false;
            }
            if (li.querySelector('ul,ol,img,hr,table')) {
                return false;
            }
            return li.textContent.trim() === '';
        },

        isListElement: function (node) {
            return node && node.nodeType === 1 &&
                (node.nodeName.toLowerCase() === 'ul' || node.nodeName.toLowerCase() === 'ol');
        },

        /*
         * Removes ul/ol elements that lost every item during range deletion so they cannot
         * leave invalid, empty list shells behind.
         */
        pruneEmptyLists: function (editable) {
            var lists = editable.querySelectorAll('ul,ol');
            Array.prototype.slice.call(lists).forEach(function (list) {
                if (!list.querySelector('li') && list.parentNode) {
                    list.parentNode.removeChild(list);
                }
            });
        },

        /*
         * Splits the list item owning the caret around the paste blocks:
         *
         *  - a single-list paste stays inside the same <li> as a nested list, so the item and
         *    the surrounding ordered-list numbering are preserved exactly
         *  - a paste containing paragraph blocks splits the item into a head item (inline
         *    content before the selection) and a continuation list holding the tail content and
         *    every later item, which is moved rather than cloned so no item is duplicated
         */
        insertBlocksInListItem: function (caretRange, listItem, blocks, onlyList) {
            var doc = this.document,
                listEl = listItem.parentNode,
                listTag = listEl.nodeName.toLowerCase(),
                beforeFragment = this.extractItemSide(listItem, caretRange, true),
                afterFragment = this.extractItemSide(listItem, caretRange, false),
                itemIndex = Array.prototype.indexOf.call(listEl.children, listItem),
                laterItems = Array.prototype.slice.call(listEl.children, itemIndex + 1);

            if (onlyList) {
                // Keep the existing item: surviving inline text wraps a single nested list,
                // which remains owned by this <li>. Nested lists that were not part of the
                // selection stay attached as well. Nothing else in the list is disturbed.
                var survivingLists = Array.prototype.slice.call(listItem.querySelectorAll('ul,ol'));
                this.emptyElement(listItem);
                this.appendFragment(listItem, beforeFragment);
                listItem.appendChild(blocks[0]);
                survivingLists.forEach(function (nested) {
                    listItem.appendChild(nested);
                });
                this.appendFragment(listItem, afterFragment);
                return blocks[0];
            }

            // Mixed paragraph/list paste: rebuild around the current item while moving the
            // surviving items instead of cloning them.
            var sequence = doc.createDocumentFragment(),
                headItem = null;

            if (this.fragmentHasContent(beforeFragment)) {
                headItem = doc.createElement('li');
                this.appendFragment(headItem, beforeFragment);
                listEl.insertBefore(headItem, listItem);
            }

            blocks.forEach(function (block) {
                sequence.appendChild(block);
            });

            if (this.fragmentHasContent(afterFragment) || laterItems.length) {
                var tailList = doc.createElement(listTag),
                    tailItem = null;
                if (this.fragmentHasContent(afterFragment)) {
                    tailItem = doc.createElement('li');
                    this.appendFragment(tailItem, afterFragment);
                    tailList.appendChild(tailItem);
                }
                laterItems.forEach(function (li) {
                    tailList.appendChild(li);
                });
                sequence.appendChild(tailList);
            }

            listEl.removeChild(listItem);
            this.insertFragmentBesideList(listEl, sequence);
            // The caret belongs at the end of the last pasted block, not inside the moved
            // surviving items that follow it.
            return blocks[blocks.length - 1];
        },

        fragmentHasContent: function (fragment) {
            return Array.prototype.some.call(fragment.childNodes, function (node) {
                if (node.nodeType === 1) {
                    return true;
                }
                return node.nodeType === 3 && node.nodeValue.trim() !== '';
            });
        },

        emptyElement: function (el) {
            while (el.firstChild) {
                el.removeChild(el.firstChild);
            }
        },

        /*
         * Extracts (without removing) the inline content of a list item on one side of the
         * caret. Nested lists are dropped because list normalization keeps item text flat.
         */
        extractItemSide: function (listItem, caretRange, before) {
            var doc = this.document,
                sideRange = doc.createRange();

            if (before) {
                sideRange.setStart(listItem, 0);
                sideRange.setEnd(caretRange.startContainer, caretRange.startOffset);
            } else {
                sideRange.setStart(caretRange.startContainer, caretRange.startOffset);
                sideRange.setEnd(listItem, listItem.childNodes.length);
            }

            var fragment = sideRange.cloneContents();
            Array.prototype.slice.call(fragment.querySelectorAll('ul,ol')).forEach(function (list) {
                if (list.parentNode) {
                    list.parentNode.removeChild(list);
                }
            });
            return fragment;
        },

        /*
         * Inserts a fragment immediately after a list element at the latter's parent level.
         * An emptied head list is removed first. Returns the last inserted node.
         */
        insertFragmentBesideList: function (listEl, fragment) {
            var parent = listEl.parentNode,
                anchor = listEl.nextSibling;

            if (!listEl.querySelector('li')) {
                parent.removeChild(listEl);
            }

            var lastNode = null;
            Array.prototype.slice.call(fragment.childNodes).forEach(function (node) {
                parent.insertBefore(node, anchor);
                lastNode = node;
            });
            return lastNode;
        },

        /*
         * Splits the paragraph-like block owning the caret around the paste blocks while
         * preserving the inline runs on both sides of the selection.
         */
        insertBlocksInParagraph: function (caretRange, block, blocks) {
            var doc = this.document,
                beforeRange = doc.createRange(),
                afterRange = doc.createRange();

            beforeRange.setStart(block, 0);
            beforeRange.setEnd(caretRange.startContainer, caretRange.startOffset);
            var beforeFragment = beforeRange.cloneContents();

            afterRange.setStart(caretRange.startContainer, caretRange.startOffset);
            afterRange.setEnd(block, block.childNodes.length);
            var afterFragment = afterRange.cloneContents();

            var parent = block.parentNode,
                anchor = block.nextSibling,
                tailParagraph = null,
                lastNode;

            if (afterFragment.childNodes.length) {
                tailParagraph = doc.createElement('p');
                this.appendFragment(tailParagraph, afterFragment);
            }

            while (block.firstChild) {
                block.removeChild(block.firstChild);
            }
            this.appendFragment(block, beforeFragment);

            var insertion = doc.createDocumentFragment();
            blocks.forEach(function (b) {
                insertion.appendChild(b);
            });
            if (tailParagraph) {
                insertion.appendChild(tailParagraph);
            }

            if (!block.querySelector('*') && /^\s*$/.test(block.textContent)) {
                anchor = block.nextSibling;
                parent.removeChild(block);
            }

            lastNode = null;
            Array.prototype.slice.call(insertion.childNodes).forEach(function (node) {
                parent.insertBefore(node, anchor);
                lastNode = node;
            });
            return lastNode;
        },

        insertBlocksAtRange: function (caretRange, blocks) {
            var lastNode = null;
            blocks.forEach(function (block) {
                caretRange.insertNode(block);
                caretRange.setStartAfter(block);
                caretRange.collapse(true);
                lastNode = block;
            });
            return lastNode;
        },

        appendFragment: function (target, fragment) {
            Array.prototype.slice.call(fragment.childNodes).forEach(function (node) {
                target.appendChild(node);
            });
        },

        /*
         * Places the real selection at the logical end of the inserted content: the deepest
         * selectable position inside the final block, collapsing to a caret.
         */
        placeCaretAtEnd: function (node) {
            var doc = this.document,
                range = doc.createRange(),
                deepest = node;

            while (deepest.lastChild) {
                deepest = deepest.lastChild;
            }

            if (deepest.nodeType === 3) {
                range.setStart(deepest, deepest.nodeValue.length);
            } else if (deepest.nodeName.toLowerCase() === 'li') {
                // Empty list item: keep the caret inside the item rather than after it.
                range.setStart(deepest, 0);
            } else {
                range.setStartAfter(deepest);
            }
            range.collapse(true);
            MediumEditor.selection.selectRange(doc, range);
        },

        /* ---- Custom, single-step undo/redo for structured paste transactions ---- */

        historyKey: function (editable) {
            return editable.getAttribute('medium-editor-index') || ('editable-' + this.base.elements.indexOf(editable));
        },

        getHistory: function (editable) {
            var key = this.historyKey(editable);
            if (!this.customHistory[key]) {
                this.customHistory[key] = { undo: [], redo: [] };
            }
            return this.customHistory[key];
        },

        pushCustomHistory: function (editable, before, after) {
            var history = this.getHistory(editable);
            history.undo.push({ before: before, after: after });
            // A new transaction invalidates any redo branch.
            history.redo = [];
        },

        flushCustomHistory: function (event) {
            // A genuine browser edit (native input event) supersedes custom transactions.
            if (event && event.target && this.customHistory[this.historyKey(event.target)]) {
                this.customHistory[this.historyKey(event.target)] = { undo: [], redo: [] };
            }
        },

        handleBeforeInput: function (event) {
            if (!event || (event.inputType !== 'historyUndo' && event.inputType !== 'historyRedo')) {
                return;
            }

            var editable = MediumEditor.util.getContainerEditorElement(event.target);
            if (!editable) {
                return;
            }

            if (this.applyHistoryEntry(editable, event.inputType === 'historyUndo')) {
                event.preventDefault();
            }
        },

        /*
         * Restores one custom paste transaction. Returns true when a custom entry existed and
         * was applied (so callers can cancel the browser's own history handling), false when
         * native undo/redo should run instead.
         */
        applyHistoryEntry: function (editable, isUndo) {
            var history = this.getHistory(editable),
                entry = isUndo ?
                    history.undo[history.undo.length - 1] :
                    history.redo[history.redo.length - 1];

            if (!entry) {
                return false;
            }

            var target = isUndo ? entry.before : entry.after;
            editable.innerHTML = target.html;
            this.base.importSelection(target.selection);
            this.base.checkContentChanged(editable);

            if (isUndo) {
                history.undo.pop();
                history.redo.push(entry);
            } else {
                history.redo.pop();
                history.undo.push(entry);
            }
            return true;
        },

        /*
         * Keyboard undo/redo arrives as cancelable beforeinput events (handled above), but
         * programmatic document.execCommand('undo'/'redo') and some headless drivers bypass
         * beforeinput. A single per-document wrapper restores the custom paste transaction in
         * one step while every other command keeps flowing through the native implementation
         * (and through MediumEditor's own execCommand wrapper, if present). Multiple editor
         * instances share the wrapper through a registry and it is unwrapped on last teardown.
         */
        installExecCommandWrapper: function () {
            var doc = this.document;
            if (!doc.execCommand || execCommandRegistry.some(function (entry) {
                return entry.doc === doc && entry.handlers.indexOf(this) !== -1;
            }, this)) {
                return;
            }

            var entry = execCommandRegistry.filter(function (item) {
                return item.doc === doc;
            })[0];

            if (!entry) {
                var previous = doc.execCommand,
                    handler = this;
                var wrapped = function () {
                    var command = String(arguments[0] || '').toLowerCase();
                    if (command === 'undo' || command === 'redo') {
                        var current = handler.findHistoryOwner(doc);
                        if (current && current.applyHistoryEntry(current.historyEditable, command === 'undo')) {
                            // Mirror the native boolean return and notify execCommand listeners.
                            if (typeof previous.callListeners === 'function') {
                                previous.callListeners(Array.prototype.slice.call(arguments), true);
                            }
                            return true;
                        }
                    }
                    return previous.apply(this, arguments);
                };
                // Preserve MediumEditor's wrapper contract (.orig/.listeners/.callListeners).
                wrapped.orig = previous.orig || previous;
                if (previous.listeners) {
                    wrapped.listeners = previous.listeners;
                }
                if (typeof previous.callListeners === 'function') {
                    wrapped.callListeners = previous.callListeners;
                }

                doc.execCommand = wrapped;
                entry = { doc: doc, wrapper: wrapped, original: previous, handlers: [] };
                execCommandRegistry.push(entry);
            }

            entry.handlers.push(this);
        },

        uninstallExecCommandWrapper: function () {
            var doc = this.document,
                index = -1,
                entry = execCommandRegistry.filter(function (item, i) {
                    if (item.doc === doc) {
                        index = i;
                        return true;
                    }
                    return false;
                })[0];

            if (!entry) {
                return;
            }

            var handlerIndex = entry.handlers.indexOf(this);
            if (handlerIndex !== -1) {
                entry.handlers.splice(handlerIndex, 1);
            }

            if (!entry.handlers.length) {
                if (doc.execCommand === entry.wrapper) {
                    doc.execCommand = entry.original;
                }
                execCommandRegistry.splice(index, 1);
            }
        },

        /*
         * Resolves which extension instance (and its editable) currently owns a custom
         * transaction for an undo/redo command targeting the given document.
         */
        findHistoryOwner: function (doc) {
            var active = this.base.getFocusedElement() ||
                MediumEditor.selection.getSelectionElement(this.window);
            if (!active) {
                return null;
            }

            var owner = null;
            execCommandRegistry.forEach(function (entry) {
                if (entry.doc !== doc || owner) {
                    return;
                }
                entry.handlers.forEach(function (handler) {
                    if (!owner && handler.base.elements.indexOf(active) !== -1) {
                        owner = { handler: handler, editable: active };
                    }
                });
            });

            if (!owner) {
                return null;
            }
            return {
                applyHistoryEntry: function (editable, isUndo) {
                    return owner.handler.applyHistoryEntry(editable, isUndo);
                },
                historyEditable: owner.editable
            };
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
