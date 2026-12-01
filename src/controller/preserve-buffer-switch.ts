import type { MediaFragment } from '../loader/fragment';
import type { LevelDetails } from '../loader/level-details';
import type { Level } from '../types/level';
import type { BufferTimeRange } from '../utils/buffer-helper';

/**
 * Estimated time (seconds) until a target segment can be fetched and reach
 * the switch boundary. The estimate uses the candidate segment's own
 * duration (not the old playlist's average):
 *
 *   T = 1 + ttfbEstimate/1000
 *       + maxBitrate * duration / (bandwidthEstimate * abrBandWidthUpFactor)
 *
 * The leading `1` second is the same fixed safety delay used by the legacy
 * optimal switch point calculation.
 */
export function estimatePreserveSwitchFetchDelay(params: {
  maxBitrate: number;
  duration: number;
  bandwidthEstimate: number;
  ttfbEstimate: number;
  abrBandWidthUpFactor: number;
}): number {
  const {
    maxBitrate,
    duration,
    bandwidthEstimate,
    ttfbEstimate,
    abrBandWidthUpFactor,
  } = params;
  const ttfbSeconds = Number.isFinite(ttfbEstimate) ? ttfbEstimate / 1000 : 0;
  return (
    1 +
    ttfbSeconds +
    (maxBitrate * duration) /
      (bandwidthEstimate * abrBandWidthUpFactor)
  );
}

export type PreserveSwitchRejectReason =
  | 'invalid-bandwidth'
  | 'invalid-up-factor'
  | 'invalid-target-bitrate'
  | 'invalid-current-time'
  | 'invalid-playback-rate'
  | 'no-old-fragment'
  | 'no-playhead-buffer-range'
  | 'no-eligible-candidate'
  | 'no-feasible-candidate';

export interface PreserveCandidateEvaluation {
  /** Target fragment start on the shared timeline — the candidate boundary b. */
  boundary: number;
  /** The target playlist fragment whose start is the candidate boundary. */
  fragment: MediaFragment;
  /** Candidate segment duration in seconds. */
  duration: number;
  /** Estimated fetch/arrival delay T in seconds for this candidate. */
  delay: number;
  /** Playhead position when the candidate segment is expected to arrive. */
  arrivalPlayhead: number;
  /** Passes the structural constraints (prefix preservation, raw buffer continuity, cc). */
  eligible: boolean;
  /** Passes the timing constraint (`currentTime + rate * T <= b`). */
  feasible: boolean;
  /** Why the candidate was rejected, when not eligible/feasible. */
  reason?: string;
}

export interface PreserveSwitchDecision {
  /** Earliest feasible candidate boundary b. */
  boundary: number;
  targetFragment: MediaFragment;
  oldFragment: MediaFragment;
  /** Delay T for the selected candidate. */
  delay: number;
  /** Playhead position at estimated arrival for the selected candidate. */
  arrivalPlayhead: number;
}

export interface PreserveSwitchEvaluation {
  decision: PreserveSwitchDecision | null;
  reason: PreserveSwitchRejectReason | null;
  /** Every target fragment considered, in playlist (timeline) order. */
  candidates: PreserveCandidateEvaluation[];
}

export interface PreserveSwitchInput {
  /** Current media playhead in seconds. */
  currentTime: number;
  /** Current playback rate (e.g. 1 or 2). */
  playbackRate: number;
  /** Whether the media element is paused (playback advancement is zero). */
  paused: boolean;
  /** Bandwidth estimate in bits/s. */
  bandwidthEstimate: number;
  /** Time-to-first-byte estimate in milliseconds. */
  ttfbEstimate: number;
  /** ABR bandwidth up factor (config.abrBandWidthUpFactor). */
  abrBandWidthUpFactor: number;
  /** The target level being switched to. */
  targetLevel: Level;
  /** Parsed details of the target level playlist. */
  targetDetails: LevelDetails;
  /** The old-level fragment currently playing at the playhead. */
  oldFragment: MediaFragment;
  /**
   * Raw contiguous `buffered` TimeRanges of the active buffer output, as
   * reported by the SourceBuffer/media element. These must NOT be the
   * BufferHelper ranges merged across small holes.
   */
  bufferedRanges: BufferTimeRange[];
}

function isPositiveFinite(value: number): boolean {
  return Number.isFinite(value) && value > 0;
}

/**
 * Selects the earliest target segment boundary `b` at which a level switch
 * can preserve the continuous playback prefix.
 *
 * Candidate boundaries are the timeline-aligned start points of the target
 * playlist fragments (the two playlists are never matched by equal SN).
 *
 * Structural constraints for a candidate b:
 *  - b is not earlier than the end of the currently playing old fragment
 *    (the old fragment covering the playhead is preserved in full);
 *  - b lies inside the single raw contiguous buffered range that contains the
 *    playhead (candidates across holes or in another raw range are rejected;
 *    hole-merging by BufferHelper is intentionally not used);
 *  - the target fragment at b has the same continuity counter as the old
 *    playing fragment (candidates crossing a discontinuity are rejected).
 *
 * Timing constraint per candidate using its own duration:
 *  - playing: `currentTime + playbackRate * T <= b`;
 *  - paused:  playback advancement is zero, so `currentTime <= b`.
 *
 * Only finite, positive bandwidth / up-factor / bitrate / segment durations
 * are considered; illegal estimates yield no decision (the caller must not
 * flush).
 */
export function evaluatePreserveBufferSwitch(
  input: PreserveSwitchInput,
): PreserveSwitchEvaluation {
  const candidates: PreserveCandidateEvaluation[] = [];
  const {
    currentTime,
    playbackRate,
    paused,
    bandwidthEstimate,
    ttfbEstimate,
    abrBandWidthUpFactor,
    targetLevel,
    targetDetails,
    oldFragment,
    bufferedRanges,
  } = input;

  const fail = (reason: PreserveSwitchRejectReason): PreserveSwitchEvaluation => ({
    decision: null,
    reason,
    candidates,
  });

  // Illegal estimates must never trigger a buffer flush.
  if (!isPositiveFinite(bandwidthEstimate)) {
    return fail('invalid-bandwidth');
  }
  if (!isPositiveFinite(abrBandWidthUpFactor)) {
    return fail('invalid-up-factor');
  }
  if (!isPositiveFinite(targetLevel.maxBitrate)) {
    return fail('invalid-target-bitrate');
  }
  if (!Number.isFinite(currentTime)) {
    return fail('invalid-current-time');
  }
  if (!paused && (!Number.isFinite(playbackRate) || playbackRate < 0)) {
    return fail('invalid-playback-rate');
  }
  if (!oldFragment || !isPositiveFinite(oldFragment.duration) || !Number.isFinite(oldFragment.start)) {
    return fail('no-old-fragment');
  }

  const oldEnd = oldFragment.start + oldFragment.duration;
  const advanceRate = paused ? 0 : playbackRate;

  // Locate the real (unmerged) continuous buffered interval containing the
  // playhead. Sort a copy so range lookup is independent of browser order.
  const ranges = (bufferedRanges || [])
    .filter((range) => range && Number.isFinite(range.start) && Number.isFinite(range.end))
    .slice()
    .sort((a, b) => a.start - b.start || b.end - a.end);
  const playheadRange = ranges.find(
    (range) => currentTime >= range.start && currentTime <= range.end,
  );
  if (!playheadRange) {
    return fail('no-playhead-buffer-range');
  }

  let hasEligible = false;
  let selected: PreserveCandidateEvaluation | null = null;

  for (const fragment of targetDetails.fragments) {
    if (!fragment) {
      continue;
    }
    const boundary = fragment.start;
    const duration = fragment.duration;
    const row: PreserveCandidateEvaluation = {
      boundary,
      fragment,
      duration,
      delay: Number.NaN,
      arrivalPlayhead: Number.NaN,
      eligible: false,
      feasible: false,
    };
    candidates.push(row);

    if (!Number.isFinite(boundary) || !isPositiveFinite(duration)) {
      row.reason = 'invalid-segment-duration';
      continue;
    }
    // Preserve the currently playing old fragment: the flush boundary must
    // not fall inside or before it.
    if (boundary < oldEnd) {
      row.reason = 'before-current-old-fragment-end';
      continue;
    }
    // The boundary must stay inside the same raw continuous buffer interval
    // as the playhead (no hole crossing, no merged-with-tolerance ranges).
    if (boundary < playheadRange.start || boundary > playheadRange.end) {
      row.reason = 'outside-playhead-continuous-buffer-range';
      continue;
    }
    // Do not cross a discontinuity relative to the old playing fragment.
    if (fragment.cc !== oldFragment.cc) {
      row.reason = 'cc-mismatch';
      continue;
    }

    const delay = estimatePreserveSwitchFetchDelay({
      maxBitrate: targetLevel.maxBitrate,
      duration,
      bandwidthEstimate,
      ttfbEstimate,
      abrBandWidthUpFactor,
    });
    if (!Number.isFinite(delay) || delay <= 0) {
      row.reason = 'invalid-fetch-delay';
      continue;
    }
    const arrivalPlayhead = currentTime + advanceRate * delay;
    row.delay = delay;
    row.arrivalPlayhead = arrivalPlayhead;
    row.eligible = true;
    hasEligible = true;

    if (arrivalPlayhead <= boundary) {
      row.feasible = true;
      // Fragments are in timeline order; keep the earliest feasible boundary.
      if (!selected || boundary < selected.boundary) {
        selected = row;
      }
    } else {
      row.reason = 'arrives-after-boundary';
    }
  }

  if (selected) {
    return {
      decision: {
        boundary: selected.boundary,
        targetFragment: selected.fragment,
        oldFragment,
        delay: selected.delay,
        arrivalPlayhead: selected.arrivalPlayhead,
      },
      reason: null,
      candidates,
    };
  }

  return {
    decision: null,
    reason: hasEligible ? 'no-feasible-candidate' : 'no-eligible-candidate',
    candidates,
  };
}
