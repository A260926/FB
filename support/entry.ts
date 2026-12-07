import Quill from '../packages/quill/src/core';
import Image from '../packages/quill/src/formats/image';
import Bold from '../packages/quill/src/formats/bold';
Quill.register({'formats/image': Image});
Quill.register({'formats/bold': Bold});
export default Quill;
export {Delta, Range} from '../packages/quill/src/core';
