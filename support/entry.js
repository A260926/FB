import Sortable from '../src/Sortable.js';
import AutoScroll from '../plugins/AutoScroll/AutoScroll.js';
import {RemoveOnSpill, RevertOnSpill} from '../plugins/OnSpill/OnSpill.js';
Sortable.mount(new AutoScroll());
Sortable.mount(RemoveOnSpill, RevertOnSpill);
export default Sortable;
