import { InputChoice } from './input-choice';
import { StringUntrusted } from './string-untrusted';

export interface InputGroup {
  id?: number;
  active?: boolean;
  disabled?: boolean;
  label?: StringUntrusted | string;
  /**
   * Stable identifier used to remember whether a group is collapsed by the user.
   * Groups without a groupKey keep the classic, always-expanded behaviour.
   * The label is intentionally not used as an identifier so that two groups
   * sharing a label remain independent.
   */
  groupKey?: string;
  value: string;
  choices: InputChoice[];
}
