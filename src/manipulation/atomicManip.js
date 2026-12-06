import { jQuery } from "../core.js";
import { flat } from "../var/flat.js";
import { isArrayLike } from "../core/isArrayLike.js";
import { rscriptType } from "./var/rscriptType.js";
import { getAll } from "./getAll.js";
import { buildFragment } from "./buildFragment.js";
import { manipulationTarget } from "./manipulationTarget.js";
import { disableScript, restoreScript } from "./var/scriptToggle.js";
import { dataPriv } from "../data/var/dataPriv.js";
import { DOMEval } from "../core/DOMEval.js";

// Node types an element or DocumentFragment host accepts through
// appendChild/insertBefore. Anything else (attributes, documents, ...)
// makes the native call throw a HierarchyRequestError.
var insertableNodeTypes = {
	1: true,  // Element
	3: true,  // Text
	4: true,  // CDATASection
	7: true,  // ProcessingInstruction
	8: true,  // Comment
	11: true  // DocumentFragment
};

function hierarchyError( message ) {

	// Match the native DOM exception name so callers can branch on it
	// the same way they would on a thrown HierarchyRequestError.
	var error = new Error( message );
	error.name = "HierarchyRequestError";
	return error;
}

// Whether `node` is `container` itself or one of its descendants.
// Node#contains cannot see nodes rooted in a DocumentFragment, so the
// parent chain is walked in that case.
function containsOrEquals( container, node ) {
	var parent;

	if ( container === node ) {
		return true;
	}

	if ( container.nodeType !== 11 && node.nodeType !== 11 &&
			typeof container.contains === "function" ) {
		return container.contains( node );
	}

	parent = node.parentNode;
	while ( parent ) {
		if ( parent === container ) {
			return true;
		}
		parent = parent.parentNode;
	}
	return false;
}

// Collect, in argument order, every node the content will consist of.
//
// Live node references are returned as-is (they are neither moved nor
// adopted here); nodes that are part of the target collection are skipped
// because buildFragment ignores them too (trac-4087). String and number
// arguments are pre-parsed into detached probe nodes so their node types
// take part in the structural preflight as well. No script is evaluated
// and the probe nodes are discarded afterwards.
function collectValidationNodes( elems, collection, context ) {
	var i, elem, probe, result = [];

	for ( i = 0; i < elems.length; i++ ) {
		elem = elems[ i ];

		if ( !elem && elem !== 0 ) {
			continue;
		}

		if ( typeof elem === "object" &&
				( elem.nodeType || isArrayLike( elem ) ) ) {
			if ( elem.nodeType ) {
				if ( jQuery.inArray( elem, collection ) < 0 ) {
					result.push( elem );
				}
			} else {
				jQuery.merge(
					result,
					collectValidationNodes( elem, collection, context )
				);
			}
		} else {
			probe = buildFragment( [ elem ], context, false, [] );
			while ( probe.firstChild ) {
				result.push( probe.removeChild( probe.firstChild ) );
			}
		}
	}

	return result;
}

// Structural preflight for one target against the untouched, pre-call
// tree. Returns the resolved host when the operation is viable, null when
// it is a no-op (before/after on a node without a parent). Throws a
// HierarchyRequestError-named error when the DOM call would predictably
// fail.
function validateTarget( target, sourceNodes, operation ) {
	var host, ref, i, node, c, child, elementCount = 0;

	if ( operation === "append" || operation === "prepend" ) {

		// Resolve the host the real callback would use; a tr appended to
		// a table lands in its tbody instead of the table itself.
		host = target.nodeType === 9 ?
			target : manipulationTarget( target, sourceNodes[ 0 ] || target );
		ref = operation === "prepend" ? host.firstChild : null;

		// Only elements, fragments (including shadow roots) and documents
		// can host child nodes. Other node types (text, comment, ...) are
		// silently skipped, matching the nodeType guard of the regular
		// append/prepend callbacks.
		if ( host.nodeType !== 1 && host.nodeType !== 11 &&
				host.nodeType !== 9 ) {
			return null;
		}
	} else {

		// before / after: a target without a parent node is a no-op,
		// matching the non-atomic methods.
		host = target.parentNode;
		if ( !host ) {
			return null;
		}
		ref = operation === "before" ? target : target.nextSibling;
	}

	for ( i = 0; i < sourceNodes.length; i++ ) {
		node = sourceNodes[ i ];

		// Inserting a node into itself or one of its descendants is the
		// classic HierarchyRequestError condition. A reference node equal
		// to the inserted node is legal natively (insertBefore(node, node)
		// is a no-op), so only a genuine descendant reference is rejected.
		if ( containsOrEquals( node, host ) ||
				( ref && ref !== node && containsOrEquals( node, ref ) ) ) {
			throw hierarchyError(
				"The node to be inserted is an ancestor of the insertion point."
			);
		}

		if ( host.nodeType === 9 ) {

			// A document accepts comments, processing instructions, at
			// most one doctype and at most one element root; text nodes
			// and shadow roots are rejected.
			if ( node.nodeType === 11 ) {
				if ( node.host ) {
					throw hierarchyError(
						"A shadow root cannot be inserted into another node."
					);
				}
				for ( c = 0; c < node.childNodes.length; c++ ) {
					child = node.childNodes[ c ];
					if ( child.nodeType === 1 ) {
						elementCount++;
					} else if ( child.nodeType === 10 ) {
						if ( host.doctype ) {
							throw hierarchyError(
								"The document already has a document type."
							);
						}
					} else if ( child.nodeType !== 7 && child.nodeType !== 8 ) {
						throw hierarchyError(
							"The operation would yield an invalid document tree."
						);
					}
				}
			} else if ( node.nodeType === 1 ) {
				elementCount++;
			} else if ( node.nodeType === 10 ) {
				if ( host.doctype ) {
					throw hierarchyError(
						"The document already has a document type."
					);
				}
			} else if ( node.nodeType !== 7 && node.nodeType !== 8 ) {
				throw hierarchyError(
					"The operation would yield an invalid document tree."
				);
			}

			if ( elementCount > 1 ||
					( elementCount === 1 && host.documentElement ) ) {
				throw hierarchyError(
					"The operation would yield an invalid document tree."
				);
			}
		} else if ( node.nodeType === 11 && node.host ) {
			throw hierarchyError(
				"A shadow root cannot be inserted into another node."
			);
		} else if ( !insertableNodeTypes[ node.nodeType ] ) {
			throw hierarchyError(
				"The node type cannot be inserted into the target."
			);
		}
	}

	return host;
}

// Evaluate the executable scripts of the inserted nodes following the exact
// domManip rules, only once every insertion has succeeded.
function evalScripts( scripts, hasScripts ) {
	var i, node, doc;

	if ( !hasScripts ) {
		return;
	}

	doc = scripts[ scripts.length - 1 ].ownerDocument;

	// Re-enable scripts
	jQuery.map( scripts, restoreScript );

	// Evaluate executable scripts on first document insertion
	for ( i = 0; i < hasScripts; i++ ) {
		node = scripts[ i ];
		if ( rscriptType.test( node.type || "" ) &&
				!dataPriv.get( node, "globalEval" ) &&
				jQuery.contains( doc, node ) ) {

			if ( node.src && ( node.type || "" ).toLowerCase() !== "module" ) {

				// Optional AJAX dependency, but won't run scripts if not present
				if ( jQuery._evalUrl && !node.noModule ) {
					jQuery._evalUrl( node.src, {
						nonce: node.nonce,
						crossOrigin: node.crossOrigin
					}, doc );
				}
			} else {
				DOMEval( node.textContent, node, doc );
			}
		}
	}
}

// Perform one planned insertion with the exact reference-node semantics of
// the regular append/prepend/before/after callbacks, so repeated targets
// keep the same resulting order.
function commitInsertion( target, node, operation ) {
	var host;

	if ( operation === "append" ) {
		host = manipulationTarget( target, node );
		host.appendChild( node );
	} else if ( operation === "prepend" ) {
		host = manipulationTarget( target, node );
		host.insertBefore( node, host.firstChild );
	} else if ( operation === "before" ) {
		target.parentNode.insertBefore( node, target );
	} else {
		target.parentNode.insertBefore( node, target.nextSibling );
	}
}

/**
 * Atomic counterpart of domManip for append/prepend/before/after.
 *
 * All targets are structurally validated against the untouched, pre-call
 * DOM tree before any source node is adopted or inserted. When a target
 * would make the underlying DOM call throw a predictable
 * HierarchyRequestError (e.g. inserting a node into its own descendant,
 * an uninsertable node type or an invalid document insertion), no target
 * is modified and every source node keeps its original position, order,
 * data and event bindings. On success the regular multi-target cloning
 * and data/event copying conventions apply, and fragment scripts run only
 * after every insertion succeeded.
 *
 * The guarantee is limited to predictable DOM structure errors. Side
 * effects that are not structural DOM changes - custom element lifecycle
 * callbacks fired by a successful insertion and anything an executed
 * script does on its own - are not rolled back.
 */
export function atomicManip( collection, args, operation ) {

	// Flatten any nested arrays
	args = flat( args );

	var l = collection.length,
		value = args[ 0 ],
		valueIsFunction = typeof value === "function",
		context, sourceNodes, hosts, i, targetDoc, fragment, first,
		scripts, hasScripts, pairs, node;

	if ( valueIsFunction ) {
		return collection.each( function( index ) {
			var self = collection.eq( index );
			args[ 0 ] = value.call( this, index, self.html() );
			atomicManip( self, args, operation );
		} );
	}

	if ( !l ) {
		return collection;
	}

	context = collection[ 0 ].nodeType === 9 ?
		collection[ 0 ] : collection[ 0 ].ownerDocument;
	sourceNodes = collectValidationNodes( args, collection, context );
	hosts = [];

	// All targets have to belong to one document; a single fragment cannot
	// be inserted into more than one.
	for ( i = 0; i < l; i++ ) {
		targetDoc = collection[ i ].nodeType === 9 ?
			collection[ i ] : collection[ i ].ownerDocument;
		if ( targetDoc !== context ) {
			throw hierarchyError(
				"The targets belong to different documents."
			);
		}
	}

	// 1. Preflight every target on the unmodified tree. No node is adopted
	// or inserted here, so a failure leaves the whole document untouched.
	// Repeated targets are validated more than once but that only repeats
	// the same answer; each occurrence still gets its own insertion later.
	for ( i = 0; i < l; i++ ) {
		hosts.push( validateTarget(
			collection[ i ], sourceNodes, operation
		) );
	}

	// Every target was a no-op (e.g. before/after on detached nodes only):
	// do not adopt or move any source node.
	if ( jQuery.inArray( null, hosts ) === 0 &&
			jQuery.grep( hosts, function( host ) {
				return host !== null;
			} ).length === 0 ) {
		return collection;
	}

	// 2. Adopt cross-document nodes into the target document. The preflight
	// already passed against the original tree and the target ancestor
	// chains live in the target document, so adoption cannot invalidate it.
	for ( i = 0; i < sourceNodes.length; i++ ) {
		if ( sourceNodes[ i ].ownerDocument !== context ) {
			context.adoptNode( sourceNodes[ i ] );
		}
	}

	// 3. Build the content fragment. From here on source nodes move into
	// the fragment, but every structural check has already succeeded.
	fragment = buildFragment( args, context, false, collection );
	first = fragment.firstChild;

	// Require new content to invoke any insertion, matching domManip.
	if ( !first ) {
		return collection;
	}

	if ( fragment.childNodes.length === 1 ) {
		fragment = first;
	}

	// 4. Prepare the node each target receives. Cloning follows the same
	// rule as domManip: the last collection entry always gets the original
	// fragment, earlier entries get deep clones with data and events copied.
	scripts = jQuery.map( getAll( fragment, "script" ), disableScript );
	hasScripts = scripts.length;
	pairs = [];

	for ( i = 0; i < l; i++ ) {
		node = fragment;

		if ( i !== l - 1 ) {
			node = jQuery.clone( node, true, true );

			// Keep references to cloned scripts for later restoration
			if ( hasScripts ) {
				jQuery.merge( scripts, getAll( node, "script" ) );
			}
		}

		// Skip no-op targets but keep the clone/original allocation above.
		if ( hosts[ i ] ) {
			pairs.push( {
				target: collection[ i ],
				node: node
			} );
		}
	}

	// 5. Commit. The preflight proved every call satisfies the DOM's
	// structural preconditions, so no target is left half-modified.
	for ( i = 0; i < pairs.length; i++ ) {
		commitInsertion( pairs[ i ].target, pairs[ i ].node, operation );
	}

	// 6. Only now, after every insertion succeeded, run the scripts.
	evalScripts( scripts, hasScripts );

	return collection;
}
