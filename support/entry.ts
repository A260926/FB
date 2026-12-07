import Quill from '../packages/quill/src/core';
import Image from '../packages/quill/src/formats/image';
Quill.register({'formats/image': Image});
export default Quill;
export {Delta, Range} from '../packages/quill/src/core';
