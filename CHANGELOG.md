## Unreleased

* Add optional keyed coalescing broadcast entry points for replaceable device
  status state: `BroadcastCoalesced`, `BroadcastCoalescedFilter`,
  `BroadcastBinaryCoalesced`, `BroadcastBinaryCoalescedFilter` and
  deadline-aware variants, plus `Session.WriteCoalesced` /
  `WriteBinaryCoalesced`.
* Replace the per-session buffered channel with an ordered `writeQueue` that
  supports in-place same-key replacement within a barrier-delimited interval
  (`A1, A2, C, A3 -> A2, C, A3`), capacity counted by waiting entries,
  defensive payload copies, atomic pop/unindex and guaranteed close frames.
  Ordinary `Write`/`Broadcast` semantics are unchanged.
* Add a device-status demo under `demo/device_status` and comprehensive
  coalescing tests (queue semantics, scripted blocking write end, `net.Pipe`
  end-to-end checks, fast/slow connection isolation, callback truthfulness).

## 2025-10-28 (v1.4.0)

* Support per-message write deadlines by @troutowicz (PR-100)

## 2025-06-08 (v1.3.0)

* Refactor and simplify hub by @TheSven73 (PR-98).

## 2022-09-12 (v1.1.0)

* Create Go module.
* Update examples.
* Fix concurrent panic (PR-65).
* Add `Sessions` to get all sessions (PR-53).
* Add `LocalAddr` and `RemoteAddr` (PR-55).

## 2017-05-18

* Fix `HandleSentMessageBinary`.

## 2017-04-11

* Allow any origin by default.
* Add `BroadcastMultiple`.

## 2017-04-09

* Add control message support.
* Add `IsClosed` to Session.

## 2017-02-10

* Return errors for some exposed methods.
* Add `HandleRequestWithKeys`.
* Add `HandleSentMessage` and `HandleSentMessageBinary`.

## 2017-01-20

* Add `Len()` to fetch number of connected sessions.

## 2016-12-09

* Add metadata management for sessions.

## 2016-05-09

* Add method `HandlePong` to melody instance.

## 2015-10-07

* Add broadcast methods for binary messages.

## 2015-09-03

* Add `Close` method to melody instance.

### 2015-06-10

* Support for binary messages.
* BroadcastOthers method.
