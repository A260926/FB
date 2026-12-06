import { jQuery } from "../core.js";
import { nodeName } from "../core/nodeName.js";

// Prefer a tbody over its parent table for containing new rows
export function manipulationTarget( elem, content ) {
	if ( nodeName( elem, "table" ) &&
		nodeName( content.nodeType !== 11 ? content : content.firstChild, "tr" ) ) {

		return jQuery( elem ).children( "tbody" )[ 0 ] || elem;
	}

	return elem;
}
