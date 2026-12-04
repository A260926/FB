import {
  splitGraphemes,
  graphemeLayout,
  utf16OffsetToClusterPosition,
  clusterPositionToUtf16Offset
} from './grapheme.js'

const defaultArray = []
const emptyString = ''

// Grapheme-cluster counterpart of `adjustCaretPosition`.
//
// Coordinate contract (do not mix the two systems):
//   * Every value coming in from the DOM / mask callback / pipe is a UTF-16
//     offset: `currentCaretPosition` is `inputElement.selectionEnd`, and
//     `indexesOfPipedChars` index the UTF-16 string `conformedValue`.
//   * `caretTrapIndexes` are mask-array slot coordinates produced by
//     `processCaretTraps`; each index `k` is the boundary after `k` mask slots.
//   * The returned caret position is a UTF-16 offset into `conformedValue` and
//     is always snapped to an extended-grapheme-cluster boundary, so the caret
//     can never be left inside a surrogate pair, combining sequence or ZWJ
//     sequence.
//
// The tracking strategy mirrors `adjustCaretPosition.js` but counts and tracks
// whole clusters instead of UTF-16 code units.
export default function adjustCaretPositionGrapheme({
  previousConformedValue = emptyString,
  previousPlaceholder = emptyString,
  currentCaretPosition = 0,
  conformedValue,
  rawValue,
  placeholderChar,
  placeholder,
  indexesOfPipedChars = defaultArray,
  caretTrapIndexes = defaultArray
}) {
  if (currentCaretPosition === 0 || !rawValue.length) { return 0 }

  // Cluster sequences and UTF-16 layouts for the strings involved.
  const rawClusters = splitGraphemes(rawValue)
  const previousConformedClusters = splitGraphemes(previousConformedValue)
  const placeholderClusters = splitGraphemes(placeholder)
  const previousPlaceholderClusters = splitGraphemes(previousPlaceholder)
  const conformedClusters = splitGraphemes(conformedValue)
  const conformedLayout = graphemeLayout(conformedValue)

  // The DOM caret is a UTF-16 offset; map it to a cluster-coordinate position.
  const caretClusterPosition = utf16OffsetToClusterPosition(rawValue, currentCaretPosition).position

  // Store cluster counts for faster performance?
  const rawValueLength = rawClusters.length
  const previousConformedValueLength = previousConformedClusters.length
  const placeholderLength = placeholderClusters.length
  const conformedValueLength = conformedClusters.length

  // This tells us how long the edit is in clusters. If user modified input from
  // `a-b_` to `a-bc`, we know the user added one cluster.
  const editLength = rawValueLength - previousConformedValueLength

  // If the edit length is positive, that means the user is adding clusters, not deleting.
  const isAddition = editLength > 0

  // The UTF-16 caret offset is converted to a cluster boundary before any math.
  // Unlike the UTF-16 algorithm, multi-cluster deletions do not bail out: the
  // cluster tracker below handles selection / whole-cluster edits and the final
  // position is mapped back to a UTF-16 cluster boundary.

  // A mask like `[_]`... if the `previousConformedValue` is `_` and user attempts
  // to enter a rejected cluster so the new `conformedValue` is the same, we handle
  // this case differently for caret positioning.
  const possiblyHasRejectedChar = isAddition && (
    previousConformedValue === conformedValue ||
    conformedValue === placeholder
  )

  let startingSearchIndex = 0
  let trackRightCharacter
  let targetChar

  if (possiblyHasRejectedChar) {
    startingSearchIndex = caretClusterPosition - editLength
  } else {
    // At this point in the algorithm, we want to know where the caret is right before the raw input
    // has been conformed, and then see if we can find that same spot in the conformed input.
    //
    // We do that by seeing what cluster lies immediately before the caret, and then look for that
    // same cluster in the conformed input and place the caret there.

    // First, we need to normalize the inputs so that letter capitalization between raw input and
    // conformed input wouldn't matter.
    const normalizedConformedClusters = conformedClusters.map((cluster) => cluster.toLowerCase())
    const normalizedRawClusters = rawClusters.map((cluster) => cluster.toLowerCase())

    // Take all clusters that come before where the caret currently is. When the
    // UTF-16 offset lands inside a cluster, that whole intersecting cluster is
    // included so cluster-atomic edits are tracked correctly.
    const leftHalfClusters = []
    const rawLayout = graphemeLayout(rawValue)
    for (let clusterIndex = 0; clusterIndex < rawLayout.length; clusterIndex += 1) {
      const clusterLayoutEntry = rawLayout[clusterIndex]
      if (clusterLayoutEntry.start < currentCaretPosition || clusterLayoutEntry.end <= currentCaretPosition) {
        leftHalfClusters.push(normalizedRawClusters[clusterIndex])
      }
    }

    // Now we find all the clusters in the left half that exist in the conformed input
    // This step ensures that we don't look for a cluster that was filtered out or rejected by `conformToMask`.
    const intersection = leftHalfClusters.filter((cluster) => normalizedConformedClusters.indexOf(cluster) !== -1)

    // The last cluster in the intersection is the cluster we want to look for in the conformed
    // value and the one we want to adjust the caret close to
    targetChar = intersection[intersection.length - 1]

    // Calculate the number of mask literal clusters in the previous placeholder
    // from the start of the string up to the place where the caret is
    const previousLeftMaskChars = previousPlaceholderClusters
      .slice(0, intersection.length)
      .filter((cluster) => cluster !== placeholderChar)
      .length

    // Calculate the number of mask literal clusters in the current placeholder
    // from the start of the string up to the place where the caret is
    const leftMaskChars = placeholderClusters
      .slice(0, intersection.length)
      .filter((cluster) => cluster !== placeholderChar)
      .length

    // Has the number of mask clusters up to the caret changed?
    const masklengthChanged = leftMaskChars !== previousLeftMaskChars

    // Detect if `targetChar` is a mask literal cluster and has moved to the left
    const targetIsMaskMovingLeft = (
      previousPlaceholderClusters[intersection.length - 1] !== undefined &&
      placeholderClusters[intersection.length - 2] !== undefined &&
      previousPlaceholderClusters[intersection.length - 1] !== placeholderChar &&
      previousPlaceholderClusters[intersection.length - 1] !== placeholderClusters[intersection.length - 1] &&
      previousPlaceholderClusters[intersection.length - 1] === placeholderClusters[intersection.length - 2]
    )

    // If deleting and the `targetChar` `is a mask character and `masklengthChanged` is true
    // or the mask is moving to the left, we can't use the selected `targetChar` any longer
    // if we are not at the end of the string.
    // In this case, change tracking strategy and track the cluster to the right of the caret.
    if (
      !isAddition &&
      (masklengthChanged || targetIsMaskMovingLeft) &&
      previousLeftMaskChars > 0 &&
      placeholderClusters.indexOf(targetChar) > -1 &&
      rawClusters[caretClusterPosition] !== undefined
    ) {
      trackRightCharacter = true
      targetChar = rawClusters[caretClusterPosition]
    }

    // It is possible that `targetChar` will appear multiple times in the conformed value.
    // We need to know not to select a cluster that looks like our target cluster from the placeholder or
    // the piped clusters, so we inspect the piped clusters and the placeholder to see if they contain
    // clusters that match our target cluster.

    // If the `conformedValue` got piped, we need to know which clusters were piped in so that when we look for
    // our `targetChar`, we don't select a piped cluster by mistake. `indexesOfPipedChars` are UTF-16
    // offsets into `conformedValue`; map each to the cluster containing that offset.
    const pipedClusters = indexesOfPipedChars.map((utf16Index) => {
      const {position} = utf16OffsetToClusterPosition(conformedValue, utf16Index)
      // An index pointing at the start of a cluster maps to that cluster; an index
      // inside a cluster maps to the cluster at `position` (the left-edge mapping).
      const layoutEntry = conformedLayout[position]
      if (layoutEntry && utf16Index < layoutEntry.end && utf16Index >= layoutEntry.start) {
        return conformedClusters[position]
      }
      return conformedClusters[Math.min(position, conformedClusters.length - 1)]
    })

    // We need to know how many times the `targetChar` occurs in the piped clusters.
    const countTargetCharInPipedChars = pipedClusters.filter((cluster) => cluster === targetChar).length

    // We need to know how many times it occurs in the intersection
    const countTargetCharInIntersection = intersection.filter((cluster) => cluster === targetChar).length

    // We need to know if the placeholder contains clusters that look like
    // our `targetChar`, so we don't select one of those by mistake.
    const indexOfFirstPlaceholderCluster = placeholderClusters.indexOf(placeholderChar)
    const countTargetCharInPlaceholder = placeholderClusters
      .slice(0, indexOfFirstPlaceholderCluster === -1 ? placeholderLength : indexOfFirstPlaceholderCluster)
      .filter((cluster, index) => (
        // Check if `cluster` is the same as our `targetChar`, so we account for it
        cluster === targetChar &&

        // but also make sure that both the `rawValue` and placeholder don't have the same cluster at the same
        // cluster index because if they are equal, that means we are already counting those clusters in
        // `countTargetCharInIntersection`
        rawClusters[index] !== cluster
      ))
      .length

    // The number of times we need to see occurrences of the `targetChar` before we know it is the one we're looking
    // for is:
    const requiredNumberOfMatches = (
      countTargetCharInPlaceholder +
      countTargetCharInIntersection +
      countTargetCharInPipedChars +
      // The cluster to the right of the caret isn't included in `intersection`
      // so add one if we are tracking the cluster to the right
      (trackRightCharacter ? 1 : 0)
    )

    // Now we start looking for the location of the `targetChar`.
    // We keep looping forward and store the cluster position in every iteration. Once we have encountered
    // enough occurrences of the target cluster, we break out of the loop
    // If are searching for the second `1` in `1214`, `startingSearchIndex` will point at `4`.
    let numberOfEncounteredMatches = 0
    for (let i = 0; i < conformedValueLength; i++) {
      const conformedCluster = normalizedConformedClusters[i]

      startingSearchIndex = i + 1

      if (conformedCluster === targetChar) {
        numberOfEncounteredMatches++
      }

      if (numberOfEncounteredMatches >= requiredNumberOfMatches) {
        break
      }
    }
  }

  // `startingSearchIndex` is a cluster-coordinate boundary. The loops below
  // resolve the final cluster boundary, which is then mapped to a UTF-16 offset
  // in `conformedValue`.
  let adjustedClusterPosition

  // In case of addition, we fast forward.
  if (isAddition) {
    // We want to remember the last placeholder cluster encountered so that if the mask
    // contains more clusters after the last placeholder cluster, we don't forward the caret
    // that far to the right. Instead, we stop it at the last encountered placeholder cluster.
    let lastPlaceholderCluster = startingSearchIndex

    for (let i = startingSearchIndex; i <= placeholderLength; i++) {
      if (placeholderClusters[i] === placeholderChar) {
        lastPlaceholderCluster = i
      }

      if (
        // If we're adding, we can position the caret at the next placeholder cluster.
        placeholderClusters[i] === placeholderChar ||

        // If a caret trap was set by a mask function, we need to stop at the trap. Trap
        // indexes are slot-boundary coordinates, identical to cluster positions here.
        caretTrapIndexes.indexOf(i) !== -1 ||

        // This is the end of the placeholder. We cannot move any further. Let's put the caret there.
        i === placeholderLength
      ) {
        adjustedClusterPosition = lastPlaceholderCluster
        break
      }
    }
  } else {
    // In case of deletion, we rewind.
    if (trackRightCharacter) {
      // Searching for the cluster that was to the right of the caret
      // We start at `startingSearchIndex` - 1 because it includes one cluster extra to the right
      for (let i = startingSearchIndex - 1; i >= 0; i--) {
        // If tracking the cluster to the right of the cursor, we move to the left until
        // we found the cluster and then place the caret right before it

        if (
          // `targetChar` should be in `conformedValue`, since it was in `rawValue`, just
          // to the right of the caret
          conformedClusters[i] === targetChar ||

          // If a caret trap was set by a mask function, we need to stop at the trap.
          caretTrapIndexes.indexOf(i) !== -1 ||

          // This is the beginning of the placeholder. We cannot move any further.
          // Let's put the caret there.
          i === 0
        ) {
          adjustedClusterPosition = i
          break
        }
      }
    } else {
      // Searching for the first placeholder or caret trap to the left

      for (let i = startingSearchIndex; i >= 0; i--) {
        // If we're deleting, we stop the caret right before the placeholder cluster.
        // For example, for mask `(111) 11`, current conformed input `(456) 86`. If user
        // modifies input to `(456 86`. That is, they deleted the `)`, we place the caret
        // right after the first `6`

        if (
          // If we're deleting, we can position the caret right before the placeholder cluster
          placeholderClusters[i - 1] === placeholderChar ||

          // If a caret trap was set by a mask function, we need to stop at the trap.
          caretTrapIndexes.indexOf(i) !== -1 ||

          // This is the beginning of the placeholder. We cannot move any further.
          // Let's put the caret there.
          i === 0
        ) {
          adjustedClusterPosition = i
          break
        }
      }
    }
  }

  if (adjustedClusterPosition === undefined) {
    adjustedClusterPosition = startingSearchIndex
  }

  // Map the chosen cluster boundary to a UTF-16 offset in the value the DOM will display.
  return clusterPositionToUtf16Offset(conformedValue, adjustedClusterPosition)
}
