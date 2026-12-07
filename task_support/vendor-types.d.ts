// The published Transform declarations strip this upstream @internal method.
// Transaction subclasses it in the preserved source. This is a type-only bridge.
import {Node} from 'prosemirror-model';
import {Step} from 'prosemirror-transform';
declare module 'prosemirror-transform' { interface Transform { addStep(step: Step, doc: Node): void } }
