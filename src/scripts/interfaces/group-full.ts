// eslint-disable-next-line import/no-cycle
import { ChoiceFull } from './choice-full';

export interface GroupFull {
  id: number;
  active: boolean;
  disabled: boolean;
  label?: string;
  /**
   * Stable identifier used for collapse state. Supplied either through the
   * `groupKey` property of an InputGroup or through `data-group-key` on a
   * native <optgroup>. Groups without it can not be collapsed.
   */
  groupKey?: string;
  element?: HTMLOptGroupElement;
  groupEl?: HTMLElement;
  groupHeadingEl?: HTMLElement;
  choices: ChoiceFull[];
}
