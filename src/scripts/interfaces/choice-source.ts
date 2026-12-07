/**
 * A flat choice record accepted by `setChoiceSource`.
 *
 * Only non-empty string `value` and `label` are allowed together with an
 * optional boolean `disabled` flag. `selected` is intentionally not part of
 * the shape: selection is owned by the user, not by an individual source.
 */
export interface ChoiceSourceRecord {
  value: string;
  label: string;
  disabled?: boolean;
}
