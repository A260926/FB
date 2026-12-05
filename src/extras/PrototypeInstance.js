import { Transform } from '../core/Transform.js';

/**
 * A shared placement of a prototype subtree.
 *
 * The instance only carries its own local transform and a fixed reference to
 * the source subtree. It never owns physical children - all composition lives
 * inside the source, so the same source can be referenced from any number of
 * instances without duplicating the Transform tree.
 */
export class PrototypeInstance extends Transform {
    constructor(source) {
        super();
        if (!source) throw new Error('PrototypeInstance: a source Transform subtree is required');

        this.isPrototypeInstance = true;

        // Fixed reference: the source of an instance is not reassignable.
        this.source = source;
    }

    addChild() {
        throw new Error(
            'PrototypeInstance cannot hold physical children; compose the shared source subtree instead'
        );
    }
}
