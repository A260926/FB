import { HTML_NS } from "./ns";
import { vnode, VNode } from "./vnode";
import { htmlDomApi, DOMAPI } from "./htmldomapi";

/**
 * Transforms the given attribute name into a valid dataset property key
 * according to https://developer.mozilla.org/en-US/docs/Web/API/HTMLElement/dataset#name_conversion
 *
 * @param attributeName data- attribute name, must start with data-
 */
function datasetKey(attributeName: string) {
  return attributeName
    .slice(5)
    .replace(/-([a-z])/g, (_, ch) => ch.toUpperCase());
}

function elementName(node: Element): string {
  const localName = (node as any).localName;
  if (typeof localName === "string" && localName !== "") return localName;
  return (node as any).nodeName ?? node.tagName;
}

/**
 * The namespace of an element as the DOM reports it, without treating the
 * HTML namespace as "none". `toVNode` must keep real namespaces so that the
 * first patch after takeover cannot re-guess a name (and, for instance,
 * rewrite an SVG `linearGradient` as HTML).
 */
function elementNamespace(node: Element): string | undefined {
  const namespaceURI = node.namespaceURI;
  if (namespaceURI == null) return undefined;
  return namespaceURI;
}

export function toVNode(node: Node, domApi?: DOMAPI): VNode {
  const api: DOMAPI = domApi !== undefined ? domApi : htmlDomApi;
  let text: string;
  if (api.isElement(node)) {
    const namespaceURI = elementNamespace(node);
    const id = node.id ? "#" + node.id : "";
    const cn = node.getAttribute("class")?.match(/[^\t\r\n\f ]+/g);
    const c = cn ? "." + cn.join(".") : "";
    // Keep the document's real name; only HTML names are case insensitive.
    // SVG names such as `linearGradient` and `clipPath` depend on their case.
    const name = elementName(node);
    const sel =
      (namespaceURI === HTML_NS || namespaceURI == null
        ? name.toLowerCase()
        : name) + id + c;
    const attrs: any = {};
    const dataset: Record<string, string> = {};
    const data: Record<string, any> = {};

    const children: VNode[] = [];
    let attribute: string;
    let i: number, n: number;
    const elmAttrs = node.attributes;
    const elmChildren = node.childNodes;
    for (i = 0, n = elmAttrs.length; i < n; i++) {
      attribute = elmAttrs[i].nodeName;
      if (attribute.startsWith("data-")) {
        dataset[datasetKey(attribute)] = elmAttrs[i].nodeValue || "";
      } else if (attribute !== "id" && attribute !== "class") {
        attrs[attribute] = elmAttrs[i].nodeValue;
      }
    }
    for (i = 0, n = elmChildren.length; i < n; i++) {
      children.push(toVNode(elmChildren[i], domApi));
    }

    if (Object.keys(attrs).length > 0) data.attrs = attrs;
    if (Object.keys(dataset).length > 0) data.dataset = dataset;
    // The namespace comes from the DOM, so the vnode renders back into the
    // same namespace on the first update after takeover.
    if (namespaceURI !== undefined) data.ns = namespaceURI;

    return vnode(sel, data, children, undefined, node);
  } else if (api.isText(node)) {
    text = api.getTextContent(node) as string;
    return vnode(undefined, undefined, undefined, text, node);
  } else if (api.isComment(node)) {
    text = api.getTextContent(node) as string;
    return vnode("!", {}, [], text, node as any);
  } else {
    return vnode("", {}, [], undefined, node as any);
  }
}
