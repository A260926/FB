/**
 * Structured clipboard support for Tagify's "mix" mode.
 *
 * Copying a non-empty selection inside the editable root writes both plain text
 * and a JSON fragment to the clipboard. Pasting that fragment rebuilds tags from
 * ordinary data through the target instance's own rules.
 */
import {getSetTagData, isNodeTag, placeCaretAfterNode, getUID} from './helpers'
import {ZERO_WIDTH_CHAR} from './constants'

export const FRAGMENT_MIME = 'application/x-tagify-fragment+json'
const FRAGMENT_VERSION = 1

const TEXT_NODE = 3
const ELEMENT_NODE = 1

function isInsideRoot(tagify, node){
    return !!node && tagify.DOM.input.contains(node)
}

function getTagAncestor(tagify, node){
    if( !node ) return null

    var elm = node.nodeType == ELEMENT_NODE ? node : node.parentNode

    while( elm && elm !== tagify.DOM.input ){
        if( isNodeTag.call(tagify, elm) )
            return elm

        elm = elm.parentNode
    }

    return null
}

function hasReadonly(tagElm){
    var data = getSetTagData(tagElm)

    return !!((data && data.readonly) || tagElm.hasAttribute?.('readonly'))
}

/**
 * Builds a linear model of the editable root: text characters, atomic tags and
 * line-breaks. Every DOM node is mapped to its [start,end) span so a Range
 * endpoint can be translated into a position in that model.
 */
function buildContentModel(tagify){
    var root = tagify.DOM.input,
        units = [],
        positions = new Map(),
        position = 0,
        lastRootChild = root.lastChild

    function addUnit(unit, node){
        unit.start = position

        if( unit.kind == 'text' )
            position += unit.text.length
        else
            position += 1

        unit.end = position
        units.push(unit)

        if( node )
            positions.set(node, {start:unit.start, end:unit.end})
    }

    function walk(node){
        var start = position

        node.childNodes.forEach(child => {
            if( child.nodeType == TEXT_NODE ){
                addUnit({kind:'text', node:child, text:child.nodeValue || ''}, child)
                return
            }

            if( child.nodeType != ELEMENT_NODE )
                return

            if( isNodeTag.call(tagify, child) ){
                addUnit({kind:'tag', node:child}, child)
                return
            }

            if( child.nodeName == 'BR' ){
                // the final <br> is a caret placeholder added by Tagify; it is
                // not editable content and must not leak into copies
                if( child !== lastRootChild )
                    addUnit({kind:'break', node:child, text:'\n'}, child)
                else
                    positions.set(child, {start:position, end:position})

                return
            }

            // inline wrappers and block wrappers created by browsers are transparent
            walk(child)
        })

        positions.set(node, {start, end:position})
    }

    walk(root)

    return {units, positions, length:position}
}

function positionOfEndpoint(model, container, offset){
    if( container.nodeType == TEXT_NODE ){
        var textPos = model.positions.get(container)
        return textPos ? textPos.start + Math.min(offset, container.nodeValue.length) : 0
    }

    var containerPos = model.positions.get(container)

    if( !containerPos ) return 0

    if( offset < container.childNodes.length ){
        var childPos = model.positions.get(container.childNodes[offset])
        if( childPos ) return childPos.start
    }

    return containerPos.end
}

/**
 * An endpoint inside a tag pulls the whole tag into the range: tags are atomic
 * whenever any part of them is selected.
 */
function normalizeRange(tagify, range){
    var startTag = getTagAncestor(tagify, range.startContainer),
        endTag = getTagAncestor(tagify, range.endContainer),
        startContainer = range.startContainer,
        startOffset = range.startOffset,
        endContainer = range.endContainer,
        endOffset = range.endOffset

    if( startTag ){
        startContainer = startTag.parentNode
        startOffset = Array.prototype.indexOf.call(startTag.parentNode.childNodes, startTag)
    }

    if( endTag ){
        endContainer = endTag.parentNode
        endOffset = Array.prototype.indexOf.call(endTag.parentNode.childNodes, endTag) + 1
    }

    var normalized = document.createRange()
    normalized.setStart(startContainer, startOffset)
    normalized.setEnd(endContainer, endOffset)

    return normalized
}

function collectSelection(tagify, range){
    var model = buildContentModel(tagify),
        startPos = positionOfEndpoint(model, range.startContainer, range.startOffset),
        endPos = positionOfEndpoint(model, range.endContainer, range.endOffset),
        selectedTags = []

    if( startPos > endPos ){
        var tmp = startPos
        startPos = endPos
        endPos = tmp
    }

    // a collapsed caret replaces nothing, so no tag is pulled into the range
    if( startPos !== endPos ){
        model.units.forEach(unit => {
            if( unit.kind == 'tag' && unit.start < endPos && unit.end > startPos )
                selectedTags.push(unit.node)
        })
    }

    return {model, startPos, endPos, selectedTags}
}

function getSelectedTagElms(tagify, range){
    return collectSelection(tagify, range).selectedTags
}

function cleanTagData(data){
    var cleaned = {}

    if( !data || typeof data != 'object' )
        return cleaned

    for( var prop in data )
        if( Object.prototype.hasOwnProperty.call(data, prop) && prop.slice(0, 2) != '__' )
            cleaned[prop] = data[prop]

    return cleaned
}

function normalizeNewlines(text){
    return (text || '').replace(/\r\n?/g, '\n')
}

function cleanText(text){
    return normalizeNewlines(String(text)).split(ZERO_WIDTH_CHAR).join('')
}

function getTagDisplayText(tagify, tagData){
    var textProp = tagify.settings.tagTextProp,
        value = tagData && (tagData[textProp] !== undefined ? tagData[textProp] : tagData.value)

    return value === undefined || value === null ? '' : String(value)
}

function buildFragment(tagify, range){
    var collected = collectSelection(tagify, range),
        units = collected.model.units,
        parts = [],
        plainText = '',
        textBuffer = ''

    function flushText(){
        if( textBuffer ){
            parts.push({type:'text', text:textBuffer})
            plainText += textBuffer
        }

        textBuffer = ''
    }

    units.forEach(unit => {
        var from = Math.max(collected.startPos, unit.start),
            to = Math.min(collected.endPos, unit.end)

        if( from >= to ) return

        if( unit.kind == 'text' ){
            var text = cleanText(unit.text.slice(from - unit.start, to - unit.start))
            textBuffer += text
            return
        }

        if( unit.kind == 'break' ){
            textBuffer += '\n'
            return
        }

        // a tag intersecting the selection is copied as a whole
        var tagData = getSetTagData(unit.node)

        flushText()
        parts.push({type:'tag', data:cleanTagData(tagData)})
        plainText += cleanText(getTagDisplayText(tagify, tagData))
    })

    flushText()

    return {parts, plainText, selectedTags:collected.selectedTags}
}

function writeClipboard(clipboardData, parts, plainText){
    if( !clipboardData || typeof clipboardData.setData != 'function' )
        return false

    try {
        clipboardData.setData('text/plain', plainText)
        clipboardData.setData(FRAGMENT_MIME, JSON.stringify({version:FRAGMENT_VERSION, parts}))
    }
    catch(err){
        return false
    }

    return true
}

function setCaretToRange(range){
    var sel = window.getSelection()

    if( !sel ) return

    sel.removeAllRanges()
    sel.addRange(range)
}

function isStructuredSession(tagify){
    return tagify.settings.structuredClipboard && tagify.settings.mode == 'mix'
}

/**
 * Handles the control's own `copy` and `cut` events.
 */
export function handleCopyCut(tagify, e, isCut){
    if( !isStructuredSession(tagify) || tagify.state.editing || tagify.state.composing )
        return

    var sel = window.getSelection(),
        clipboardData = e.clipboardData || window.clipboardData

    if( !sel || !sel.rangeCount || !clipboardData )
        return

    var range = sel.getRangeAt(0)

    // only non-empty selections fully inside this instance's editable root
    if( range.collapsed ||
        !isInsideRoot(tagify, range.startContainer) ||
        !isInsideRoot(tagify, range.endContainer) )
        return

    var normalizedRange = normalizeRange(tagify, range),
        fragment = buildFragment(tagify, normalizedRange)

    if( isCut ){
        e.preventDefault()

        // a read-only tag can never be removed: such a cut is a complete no-op
        // which keeps the whole original content (copy remains available)
        if( fragment.selectedTags.some(hasReadonly) )
            return

        // write first; the content is only removed once the clipboard accepted it
        if( !writeClipboard(clipboardData, fragment.parts, fragment.plainText) )
            return

        normalizedRange.deleteContents()
        tagify.updateValueByDOMTags()
        setCaretToRange(normalizedRange)
        return
    }

    e.preventDefault()
    writeClipboard(clipboardData, fragment.parts, fragment.plainText)
}

function parseFragment(clipboardData){
    if( !clipboardData || typeof clipboardData.getData != 'function' )
        return {status:'none'}

    var raw = clipboardData.getData(FRAGMENT_MIME)

    if( !raw )
        return {status:'none'}

    var data

    try {
        data = JSON.parse(raw)
    }
    catch(err){
        return {status:'invalid'}
    }

    if( !data || typeof data != 'object' || Array.isArray(data) ||
        data.version !== FRAGMENT_VERSION || !Array.isArray(data.parts) )
        return {status:'invalid'}

    for( var part of data.parts ){
        if( !part || typeof part != 'object' || Array.isArray(part) )
            return {status:'invalid'}

        if( part.type == 'text' ){
            if( typeof part.text != 'string' )
                return {status:'invalid'}
        }
        else if( part.type == 'tag' ){
            if( !part.data || typeof part.data != 'object' || Array.isArray(part.data) ||
                part.data.value === undefined || part.data.value === null )
                return {status:'invalid'}
        }
        else
            return {status:'invalid'}
    }

    return {status:'valid', parts:data.parts}
}

function validateAgainstValue(tagify, candidate, shadow){
    var realValue = tagify.value

    // "validateTag" reads `this.value` for duplicate checks, so expose the
    // provisional value (existing tags minus the removed selection plus tags
    // already accepted from this fragment)
    tagify.value = shadow

    try {
        return tagify.validateTag(candidate)
    }
    finally {
        tagify.value = realValue
    }
}

/**
 * Applies a valid fragment over the target range.
 * @returns {Boolean} true if the content was replaced
 */
function insertFragment(tagify, range, parts){
    var _s = tagify.settings,
        maxTags = _s.maxTags,
        selectedTags = getSelectedTagElms(tagify, range)

    // a read-only tag in the replaced range prevents any modification
    if( selectedTags.some(hasReadonly) )
        return false

    var selectedData = selectedTags.map(tagElm => getSetTagData(tagElm)),
        selectedIds = selectedData.map(data => data && data.__tagId),
        // tags the range will actually delete stop counting towards capacity/duplicates
        shadow = tagify.value.filter(item =>
            !selectedData.includes(item) &&
            !(item && item.__tagId !== undefined && selectedIds.includes(item.__tagId))
        ),
        entries = [],
        textBuffer = ''

    function flushText(){
        if( textBuffer ){
            entries.push({type:'text', text:textBuffer})
            textBuffer = ''
        }
    }

    for( var part of parts ){
        if( part.type == 'text' ){
            textBuffer += cleanText(part.text)
            continue
        }

        // only ordinary business data crosses instances; fresh local identity is assigned later
        var sourceData = cleanTagData(part.data),
            displayText = cleanText(getTagDisplayText(tagify, sourceData)),
            candidate = {},
            prop

        for( prop in sourceData )
            if( Object.prototype.hasOwnProperty.call(sourceData, prop) )
                candidate[prop] = sourceData[prop]

        try {
            _s.transformTag.call(tagify, candidate)
        }
        catch(err){
            candidate = null
        }

        if( candidate ){
            // a local temporary identity lets duplicate checks distinguish each
            // accepted tag from the ones already reserved in the shadow value;
            // "createTagElem" later assigns the final identity
            candidate.__tagId = getUID()
        }

        var validation = candidate ? validateAgainstValue(tagify, candidate, shadow) : false,
            hasCapacity = shadow.length < maxTags,
            accepted = validation === true && hasCapacity

        if( accepted ){
            candidate.__isValid = true
            // reserve the spot now, so later parts see it in both duplicate and capacity checks
            shadow.push(candidate)
            flushText()
            entries.push({type:'tag', data:candidate})
        }
        else {
            // a rejected tag degrades to its display text and is never silently dropped,
            // keeping the exact text flow of the source fragment
            textBuffer += displayText
        }
    }

    flushText()

    // build all nodes first; a failure here must not leave a half-modified DOM
    var nodes = entries.map(entry => entry.type == 'text'
        ? document.createTextNode(entry.text)
        : tagify.createTagElem(entry.data)
    )

    range.deleteContents()

    var fragment = document.createDocumentFragment()

    nodes.forEach(node => fragment.appendChild(node))

    var lastNode = nodes[nodes.length - 1]

    if( lastNode )
        range.insertNode(fragment)

    tagify.updateValueByDOMTags()

    if( lastNode )
        placeCaretAfterNode(lastNode)
    else
        setCaretToRange(range)

    return true
}

/**
 * Handles the control's own `paste` event.
 *
 * @returns {Boolean|undefined} true when the event is fully handled, false when
 * the event must be consumed but the content kept untouched, undefined when the
 * regular plain-text paste path should take over.
 */
export function handlePaste(tagify, e){
    var clipboardData = e.clipboardData || window.clipboardData

    if( !isStructuredSession(tagify) || !clipboardData || !tagify.settings.userInput )
        return undefined

    var parsed = parseFragment(clipboardData)

    // unsupported version / broken JSON / malformed parts: the whole gesture
    // falls back to the existing plain-text paste path
    if( parsed.status != 'valid' )
        return undefined

    // a valid fragment is handled exclusively, but only when its target is this
    // instance's editable root and no tag-edit / composition session is active
    if( tagify.state.editing || tagify.state.composing )
        return false

    var sel = window.getSelection()

    if( !sel || !sel.rangeCount )
        return false

    var range = sel.getRangeAt(0)

    if( !isInsideRoot(tagify, range.startContainer) ||
        !isInsideRoot(tagify, range.endContainer) )
        return false

    if( insertFragment(tagify, normalizeRange(tagify, range), parsed.parts) )
        return true

    // valid fragment but not applicable (read-only tag in range / unexpected error)
    return false
}
