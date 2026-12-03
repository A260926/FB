/* eslint-disable
    no-empty,
*/
import { callDocumentMethodOn, removeNode } from "./helpers/index.js"

import DocumentView from "../views/document_view.js"
import Document from "../models/document.js"
import HTMLParser from "../models/html_parser.js"
import HTMLSanitizer from "../models/html_sanitizer.js"

const unserializableElementSelector = "[data-trix-serialize=false]"
const unserializableAttributeNames = [
  "contenteditable",
  "data-trix-id",
  "data-trix-store-key",
  "data-trix-mutable",
  "data-trix-placeholder",
  "tabindex",
]
const serializedAttributesAttribute = "data-trix-serialized-attributes"
const serializedAttributesSelector = `[${serializedAttributesAttribute}]`

const serializers = {
  "application/json": function(serializable) {
    let document
    if (serializable instanceof Document) {
      document = serializable
    } else if (serializable instanceof HTMLElement) {
      document = HTMLParser.parse(serializable.innerHTML).getDocument()
    } else {
      throw new Error("unserializable object")
    }

    return document.toSerializableDocument().toJSONString()
  },

  "text/html": function(serializable) {
    let element
    if (serializable instanceof Document) {
      element = DocumentView.render(serializable)
    } else if (serializable instanceof HTMLElement) {
      element = serializable.cloneNode(true)
    } else {
      throw new Error("unserializable object")
    }

    // Remove unserializable elements
    Array.from(element.querySelectorAll(unserializableElementSelector)).forEach((el) => {
      removeNode(el)
    })

    // Remove unserializable attributes
    unserializableAttributeNames.forEach((attribute) => {
      Array.from(element.querySelectorAll(`[${attribute}]`)).forEach((el) => {
        el.removeAttribute(attribute)
      })
    })

    // Rewrite elements with serialized attribute overrides
    const attributeIsAllowed = HTMLSanitizer.createAttributeValidator()
    Array.from(element.querySelectorAll(serializedAttributesSelector)).forEach((el) => {
      try {
        const attributes = JSON.parse(el.getAttribute(serializedAttributesAttribute))
        el.removeAttribute(serializedAttributesAttribute)
        for (const name in attributes) {
          const value = String(attributes[name])
          if (attributeIsAllowed(el, name, value)) {
            el.setAttribute(name, value)
          }
        }
      } catch (error) {}
    })

    // Strip Trix's block boundary markers structurally, as comment nodes. A
    // string replace over serialized HTML cannot tell Trix's own <!--block-->
    // comment nodes from the identical byte sequence sitting in a text node
    // (e.g. inside a raw-text <style> element), where removing it corrupts
    // benign content and can fuse inert text into real markup.
    const walker = callDocumentMethodOn(element.ownerDocument, "createTreeWalker", element, NodeFilter.SHOW_COMMENT)
    const markers = []
    while (walker.nextNode()) {
      if (walker.currentNode.data === "block") {
        markers.push(walker.currentNode)
      }
    }
    markers.forEach((node) => node.remove())

    return element.innerHTML
  },
}

const deserializers = {
  "application/json": function(string) {
    return Document.fromJSONString(string)
  },

  "text/html": function(string) {
    return HTMLParser.parse(string).getDocument()
  },
}

export const serializeToContentType = function(serializable, contentType) {
  const serializer = serializers[contentType]
  if (serializer) {
    return serializer(serializable)
  } else {
    throw new Error(`unknown content type: ${contentType}`)
  }
}

export const deserializeFromContentType = function(string, contentType) {
  const deserializer = deserializers[contentType]
  if (deserializer) {
    return deserializer(string)
  } else {
    throw new Error(`unknown content type: ${contentType}`)
  }
}
