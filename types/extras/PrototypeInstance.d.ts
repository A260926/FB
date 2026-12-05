import { Transform } from '../core/Transform.js';

/**
 * A shared placement of a prototype subtree.
 *
 * The instance only carries its own local transform and a fixed reference to
 * the source subtree. It never owns physical children - composition lives
 * inside the source, which can be referenced from any number of instances.
 */
export class PrototypeInstance extends Transform {
    readonly isPrototypeInstance: true;

    /** Fixed reference to the source Transform subtree. */
    readonly source: Transform;

    constructor(source: Transform);

    /** Instances cannot hold physical children and always throw. */
    addChild(): never;
}
