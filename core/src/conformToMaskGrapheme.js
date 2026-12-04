import {placeholderChar as defaultPlaceholderChar} from './constants.js'
import {
  splitGraphemes,
  graphemeLayout,
  utf16OffsetToClusterPosition,
  validateGraphemeMask
} from './grapheme.js'

const emptyArray = []
const emptyString = ''

// Grapheme-cluster counterpart of `conformToMask`.
//
// The algorithm below is a line-by-line cluster-space adaptation of the UTF-16
// code-unit algorithm in `conformToMask.js`. Every mask slot is one extended
// grapheme cluster:
//   * a RegExp slot is tested against the complete cluster string
//     (`mask[i].test(rawCluster)`),
//   * a string literal slot is exactly one cluster (validated up front),
//   * `placeholderChar` is exactly one cluster.
// All strings produced here are ordinary UTF-16 strings built from the exact
// cluster substrings of the raw value; nothing is normalized or rebuilt.
// Caret indices handled by the caller stay UTF-16; this function only consumes
// `currentCaretPosition` as a UTF-16 offset and converts it to cluster
// coordinates for its edit-range math.
export default function conformToMaskGrapheme(rawValue = emptyString, mask = emptyArray, config = {}) {
  // These configurations tell us how to conform the mask
  const {
    guide = true,
    previousConformedValue = emptyString,
    placeholderChar = defaultPlaceholderChar,
    currentCaretPosition,
    keepCharPositions
  } = config

  // The mask must already be resolved to an array (function masks and caret
  // traps are processed by `conformToMask` / `createTextMaskInputElement`).
  // Validation throws on invalid grapheme configuration before any output is built.
  validateGraphemeMask(mask, placeholderChar)

  // The configs below indicate that the user wants the algorithm to work in *no guide* mode
  const suppressGuide = guide === false && previousConformedValue !== undefined

  // One placeholder cluster per mask slot. Regex slots are filled with the
  // placeholder cluster; literal slots keep their own literal cluster.
  const placeholderClusters = mask.map((slot) => {
    return (slot instanceof RegExp) ? placeholderChar : slot
  })

  // Cluster sequences for the raw and previous conformed values. The raw
  // layout is retained so UTF-16 caret offsets can be mapped into cluster space.
  const rawLayout = graphemeLayout(rawValue)
  const rawClusters = rawLayout.map((entry) => entry.cluster)
  const previousConformedClusters = splitGraphemes(previousConformedValue)

  // Calculate cluster counts once for performance
  const rawValueLength = rawClusters.length
  const previousConformedValueLength = previousConformedClusters.length
  const placeholderLength = placeholderClusters.length
  const maskLength = mask.length

  // This tells us the number of edited clusters and the direction in which they were edited (+/-)
  const editDistance = rawValueLength - previousConformedValueLength

  // In *no guide* mode, we need to know if the user is trying to add a cluster or not
  const isAddition = editDistance > 0

  // Convert the DOM's UTF-16 caret offset into a cluster-coordinate position.
  const caretClusterPosition = utf16OffsetToClusterPosition(rawValue, currentCaretPosition).position

  // Tells us the index of the first change in cluster coordinates. For a paste
  // of three clusters at the end with `currentCaretPosition` at the end, this
  // is 0; for a deletion the caret sits at the deletion boundary.
  const indexOfFirstChange = caretClusterPosition + (isAddition ? -editDistance : 0)

  // We're also gonna need the index of last change, which we can derive as follows...
  const indexOfLastChange = indexOfFirstChange + Math.abs(editDistance)

  // If `conformToMask` is configured to keep character positions, that is, for mask 111, previous
  // value _2_ and raw value 3_2_, the new conformed value should be 32_, not 3_2 (default behavior).
  // That's in the case of addition. And in the case of deletion, previous value _23, raw value _3,
  // the new conformed string should be __3, not _3_ (default behavior)
  //
  // The next block of logic handles keeping character positions for the case of deletion. (Keeping
  // character positions for the case of addition is further down since it is handled differently.)
  // To do this, we want to compensate for all clusters that were deleted
  let workingClusters = rawClusters.map((cluster, i) => ({
    cluster,
    isNew: i >= indexOfFirstChange && i < indexOfLastChange
  }))

  if (keepCharPositions === true && !isAddition) {
    // We will be storing the new placeholder clusters in this variable.
    const compensatingPlaceholderClusters = []

    // For every cluster that was deleted from a placeholder position, we add a placeholder cluster
    for (let i = indexOfFirstChange; i < indexOfLastChange; i++) {
      if (placeholderClusters[i] === placeholderChar) {
        compensatingPlaceholderClusters.push(placeholderChar)
      }
    }

    // Now we trick our algorithm by inserting the additional placeholder
    // clusters into the raw cluster sequence at the change point. That way when
    // the we start laying the clusters again on the mask, it will keep the
    // non-deleted clusters in their positions.
    workingClusters.splice(
      indexOfFirstChange,
      0,
      ...compensatingPlaceholderClusters.map((cluster) => ({cluster, isNew: true}))
    )
  }

  // The loop below removes masking clusters from user input. For example, for mask
  // `00 (111)`, the placeholder would be `00 (___)`. If user input is `00 (234)`, the loop below
  // would remove all clusters but `234` from the working sequence. The rest of the algorithm
  // then would lay `234` on top of the available placeholder positions in the mask.
  //
  // Note: when deletion compensation inserted placeholder clusters, the loop still
  // iterates over the original raw cluster count (mirroring the UTF-16 algorithm
  // which keeps `rawValueLength` from before compensation); inserted placeholder
  // entries are skipped by the `cluster !== placeholderChar` guard anyway.
  const strippingLength = (keepCharPositions === true && !isAddition)
    ? rawValueLength
    : workingClusters.length

  for (let i = strippingLength - 1; i >= 0; i--) {
    const entry = workingClusters[i]

    if (entry === undefined) {
      continue
    }

    const {cluster} = entry

    if (cluster !== placeholderChar) {
      const shouldOffset = i >= indexOfFirstChange && previousConformedValueLength === maskLength

      if (cluster === placeholderClusters[(shouldOffset) ? i - editDistance : i]) {
        workingClusters.splice(i, 1)
      }
    }
  }

  // This is the variable that we will be filling with clusters as we figure them out
  const conformedClusters = []
  let someCharsRejected = false

  // Ok, so first we loop through the placeholder looking for placeholder clusters to fill up.
  placeholderLoop: for (let i = 0; i < placeholderLength; i++) {
    const clusterInPlaceholder = placeholderClusters[i]

    // We see one. Let's find out what we can put in it.
    if (clusterInPlaceholder === placeholderChar) {
      // But before that, do we actually have any user clusters that need a place?
      if (workingClusters.length > 0) {
        // We will keep chipping away at user input until either we run out of clusters
        // or we find at least one cluster that we can map.
        while (workingClusters.length > 0) {
          // Let's retrieve the first user cluster in the queue of clusters we have left
          const {cluster: rawCluster, isNew} = workingClusters.shift()

          // If the cluster we got from the user input is a placeholder cluster (which happens
          // regularly because user input could be something like (540) 90_----, which includes
          // a bunch of `_` which are placeholder clusters) and we are not in *no guide* mode,
          // then we map this placeholder cluster to the current spot in the placeholder
          if (rawCluster === placeholderChar && suppressGuide !== true) {
            conformedClusters.push(placeholderChar)

            // And we go to find the next placeholder cluster that needs filling
            continue placeholderLoop

          // Else if, the cluster we got from the user input is not a placeholder, let's see
          // if the current position in the mask can accept it. The regex sees the complete
          // extended grapheme cluster.
          } else if (mask[i].test(rawCluster)) {
            // we map the cluster differently based on whether we are keeping character positions or not.
            // If any of the conditions below are met, we simply map the raw cluster to the
            // placeholder position.
            if (
              keepCharPositions !== true ||
              isNew === false ||
              previousConformedValue === emptyString ||
              guide === false ||
              !isAddition
            ) {
              conformedClusters.push(rawCluster)
            } else {
              // We enter this block of code if we are trying to keep character positions and none of the conditions
              // above is met. In this case, we need to see if there's an available spot for the raw cluster
              // to be mapped to. If we couldn't find a spot, we will discard the cluster.
              //
              // For example, for mask `1111`, previous conformed value `_2__`, raw value `942_2__`. We can map the
              // `9`, to the first available placeholder position, but then, there are no more spots available for the
              // `4` and `2`. So, we discard them and end up with a conformed value of `92__`.
              const workingClustersLength = workingClusters.length
              let indexOfNextAvailablePlaceholderCluster = null

              // Let's loop through the remaining raw clusters. We are looking for either a suitable spot, ie,
              // a placeholder cluster or a non-suitable spot, ie, a non-placeholder cluster that is not new.
              // If we see a suitable spot first, we store its position and exit the loop. If we see a non-suitable
              // spot first, we exit the loop and our `indexOfNextAvailablePlaceholderCluster` will stay as `null`.
              for (let j = 0; j < workingClustersLength; j++) {
                const clusterData = workingClusters[j]

                if (clusterData.cluster !== placeholderChar && clusterData.isNew === false) {
                  break
                }

                if (clusterData.cluster === placeholderChar) {
                  indexOfNextAvailablePlaceholderCluster = j
                  break
                }
              }

              // If `indexOfNextAvailablePlaceholderCluster` is not `null`, that means the cluster is not blocked.
              // We can map it. And to keep the cluster positions, we remove the placeholder cluster
              // from the remaining clusters
              if (indexOfNextAvailablePlaceholderCluster !== null) {
                conformedClusters.push(rawCluster)
                workingClusters.splice(indexOfNextAvailablePlaceholderCluster, 1)

              // If `indexOfNextAvailablePlaceholderCluster` is `null`, that means the cluster is blocked. We have to
              // discard it.
              } else {
                i--
              }
            }

            // Since we've mapped this placeholder position. We move on to the next one.
            continue placeholderLoop
          } else {
            someCharsRejected = true
          }
        }
      }

      // We reach this point when we've mapped all the user input clusters to placeholder
      // positions in the mask. In *guide* mode, we append the left over clusters in the
      // placeholder to the `conformedString`, but in *no guide* mode, we don't wanna do that.
      //
      // That is, for mask `(111)` and user input `2`, we want to return `(2`, not `(2__)`.
      if (suppressGuide === false) {
        conformedClusters.push(...placeholderClusters.slice(i, placeholderLength))
      }

      // And we break
      break

    // Else, the clusterInPlaceholder is not a placeholderChar. That is, we cannot fill it
    // with user input. So we just map it to the final output
    } else {
      conformedClusters.push(clusterInPlaceholder)
    }
  }

  let conformedValue = conformedClusters.join(emptyString)

  // The following logic is needed to deal with the case of deletion in *no guide* mode.
  //
  // Consider the silly mask `(111) /// 1`. What if user tries to delete the last placeholder
  // position? Something like `(589) /// `. We want to conform that to `(589`. Not `(589) /// `.
  // That's why the logic below finds the last filled placeholder cluster, and removes everything
  // from that point on.
  if (suppressGuide && isAddition === false) {
    let indexOfLastFilledPlaceholderCluster = null

    // Find the last placeholder position present in the conformed cluster sequence and substring
    // from there
    for (let i = 0; i < conformedClusters.length; i++) {
      if (placeholderClusters[i] === placeholderChar) {
        indexOfLastFilledPlaceholderCluster = i
      }
    }

    if (indexOfLastFilledPlaceholderCluster !== null) {
      // We keep the clusters from the beginning until the position after the last placeholder cluster.
      conformedValue = conformedClusters
        .slice(0, indexOfLastFilledPlaceholderCluster + 1)
        .join(emptyString)
    } else {
      // If we couldn't find `indexOfLastFilledPlaceholderCluster` that means the user deleted
      // the first cluster in the mask. So we return an empty string.
      conformedValue = emptyString
    }
  }

  return {conformedValue, meta: {someCharsRejected}}
}
