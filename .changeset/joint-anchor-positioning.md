---
'@floating-ui/core': minor
'@floating-ui/dom': minor
---

feat: add joint anchor positioning for discontinuous selection fragments

Add a `jointAnchor` middleware, `JointAnchorController` and pure
`selectJointAnchor` geometry API. A popover bound to several discontinuous
elements/ranges now picks a single visible text line from each fragment's
clipped rects (never the union bounding rect), ranks `(fragment, placement)`
pairs with arrow targeting first and overflow minimization second, and keeps
the previous fragment on ties for scroll stability. The selected rect is
committed into the shared `rects` across lifecycle resets so `inline`,
`offset`, `flip`, `shift` and `arrow` all evaluate against the same fragment;
stale asynchronous measurements from changed fragment sets are discarded via
a generation guard, and an all-clipped set yields an explicit `hidden` result.

The DOM package adds `createDomJointAnchorFragments` /
`measureDomJointAnchorSource` to measure real `Element`s and `Range`s into line
boxes with per-fragment scroll-ancestor clip intersections, plus a
cross-line annotation demo at `/joint-anchor`.
