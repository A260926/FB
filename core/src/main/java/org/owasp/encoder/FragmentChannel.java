// Copyright (c) 2026 OWASP Encoder contributors
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
//
//     * Redistributions of source code must retain the above
//       copyright notice, this list of conditions and the following
//       disclaimer.
//
//     * Redistributions in binary form must reproduce the above
//       copyright notice, this list of conditions and the following
//       disclaimer in the documentation and/or other materials
//       provided with the distribution.
//
//     * Neither the name of the OWASP nor the names of its
//       contributors may be used to endorse or promote products
//       derived from this software without specific prior written
//       permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
// FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
// COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT,
// INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
// (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
// HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT,
// STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED
// OF THE POSSIBILITY OF SUCH DAMAGE.
package org.owasp.encoder;

import java.io.IOException;
import java.io.Writer;
import java.util.Map;
import java.util.TreeMap;

/**
 * FragmentChannel -- a context-fixed, order-preserving channel for numbered
 * plain-text fragments that arrive from different threads.
 *
 * <p>A channel is bound to exactly one encoding context at construction time
 * (for example {@link Encoders#HTML_CONTENT} for HTML body text or
 * {@link Encoders#HTML_ATTRIBUTE} for a quoted attribute value).  Every
 * fragment accepted by the channel is encoded with that one context through a
 * single shared {@link EncodedWriter}; the encoder is never reset between
 * fragments or submissions, so a UTF-16 surrogate pair split across two
 * submissions (even across two adjacent numbered slots) is encoded in its
 * original order as one code point.</p>
 *
 * <p>The business obtains numbered {@link FragmentSlot} handles with
 * {@link #slot(int)}.  A slot may receive its text in multiple
 * {@link FragmentSlot#append(CharSequence) submissions} and is marked complete
 * with {@link FragmentSlot#complete()}.  Submissions and completions may happen
 * in any order -- a higher-numbered slot can be fully submitted before the
 * first slot arrives.  The channel buffers out-of-order slots and writes the
 * encoded text to the underlying writer strictly in ascending slot-number
 * order (slot {@code 1}, then {@code 2}, ...).</p>
 *
 * <p>The backlog is bounded at construction by two independent limits:
 * {@code maxPendingSlots} (the number of distinct numbered slots held while
 * waiting for earlier numbers) and {@code maxPendingChars} (the total number
 * of UTF-16 code units held in those slots).  A submission that would cross
 * either limit is rejected with a {@link SubmitResult.Status#QUOTA_EXCEEDED}
 * result and leaves the backlog and the remaining quota unchanged; the caller
 * may continue submitting to other slots afterwards.  Once an in-order slot is
 * completed and emitted, its quota is released.</p>
 *
 * <p>All operations are thread-safe.  The channel does not close the underlying
 * {@link Writer}: the application owns its lifecycle and closes it after the
 * channel is finished.  {@link #close()} emits every remaining slot in numeric
 * order and calls {@link EncodedWriter#finish()} to write the encoder tail
 * (end-of-input processing of any retained lookahead).  Closing a channel
 * twice yields {@link CloseResult#ALREADY_CLOSED} rather than throwing.</p>
 *
 * <p>If a write to the underlying writer fails, the channel enters the failed
 * state, retains the first {@link IOException} via {@link #failure()}, and
 * performs no further writes -- subsequent submissions and closes return
 * {@link SubmitResult.Status#CHANNEL_FAILED} / {@link CloseResult#FAILED}
 * without retrying or re-sending an already emitted prefix.</p>
 *
 * @author OWASP Encoder contributors
 * @see FragmentSlot
 * @see EncodedWriter
 * @see Encoders
 */
public final class FragmentChannel {

    /**
     * The outcome of a fragment submission or slot completion.
     */
    public enum Status {
        /**
         * The submission was accepted into the ordered backlog (or the slot
         * completion triggered an ordered flush).
         */
        ACCEPTED,
        /**
         * The submission would exceed the configured slot-count or
         * character-count backlog limit.  Nothing was retained and the
         * remaining quota is unchanged.
         */
        QUOTA_EXCEEDED,
        /**
         * The slot number is not usable (for example non-positive).
         */
        UNKNOWN_SLOT,
        /**
         * The slot was already marked complete and cannot receive more text.
         */
        SLOT_COMPLETED,
        /**
         * The numbered slot has already been emitted in order; late fragments
         * for it cannot be appended.
         */
        SLOT_EMITTED,
        /**
         * The channel has been finalized with {@link #close()} and accepts no
         * more fragments.
         */
        CHANNEL_CLOSED,
        /**
         * The channel was terminated by an underlying write failure; the first
         * error is available from {@link FragmentChannel#failure()}.
         */
        CHANNEL_FAILED
    }

    /**
     * The result of a {@link FragmentSlot#append(CharSequence)} or
     * {@link FragmentSlot#complete()} call.
     */
    public static final class SubmitResult {
        private final Status _status;
        private final int _slotId;
        private final int _acceptedChars;

        private SubmitResult(Status status, int slotId, int acceptedChars) {
            _status = status;
            _slotId = slotId;
            _acceptedChars = acceptedChars;
        }

        static SubmitResult accepted(int slotId, int acceptedChars) {
            return new SubmitResult(Status.ACCEPTED, slotId, acceptedChars);
        }

        static SubmitResult rejected(Status status, int slotId) {
            return new SubmitResult(status, slotId, 0);
        }

        /**
         * @return the outcome status
         */
        public Status status() {
            return _status;
        }

        /**
         * @return the numbered slot the call referred to
         */
        public int slotId() {
            return _slotId;
        }

        /**
         * @return the number of UTF-16 code units accepted by this call; zero
         *         for every rejected result
         */
        public int acceptedChars() {
            return _acceptedChars;
        }

        /**
         * @return {@code true} if the call was accepted
         */
        public boolean isAccepted() {
            return _status == Status.ACCEPTED;
        }

        @Override
        public String toString() {
            return "SubmitResult[" + _status + ", slot=" + _slotId
                    + ", acceptedChars=" + _acceptedChars + ']';
        }
    }

    /**
     * The result of calling {@link FragmentChannel#close()}.
     */
    public enum CloseResult {
        /**
         * The channel was finalized: all remaining slots were emitted in order
         * and the encoder tail was flushed.  The underlying writer was not
         * closed.
         */
        FINISHED,
        /**
         * {@link #close()} was called again after the channel had already
         * been finalized successfully.
         */
        ALREADY_CLOSED,
        /**
         * The channel is failed or a write failed during finalization; the
         * retained first error is available from {@link FragmentChannel#failure()}.
         * No further writes were attempted.
         */
        FAILED
    }

    /**
     * The writer receiving the encoded output.
     */
    private final Writer _out;

    /**
     * The single streaming encoder used for every fragment of this channel.
     */
    private final EncodedWriter _encodedWriter;

    /**
     * Maximum number of distinct slots held in the backlog.
     */
    private final int _maxPendingSlots;

    /**
     * Maximum total UTF-16 code units held in the backlog.
     */
    private final int _maxPendingChars;

    /**
     * Lock guarding all channel state and all calls into {@link #_encodedWriter}.
     */
    private final Object _lock = new Object();

    /**
     * Pending slot states keyed by ascending slot number.  Emitted slots are
     * removed.
     */
    private final TreeMap<Integer, SlotState> _slots = new TreeMap<Integer, SlotState>();

    /**
     * The next slot number expected for in-order emission.
     */
    private int _nextId = 1;

    /**
     * Total UTF-16 code units currently held in {@link #_slots}.
     */
    private int _pendingChars;

    /**
     * Whether {@link #close()} completed successfully.
     */
    private boolean _closed;

    /**
     * Whether the channel has been terminated by a write failure.
     */
    private boolean _failed;

    /**
     * The first IOException observed from the underlying writer, retained for
     * the lifetime of the channel.
     */
    private IOException _firstError;

    /**
     * Creates a channel for the named context.
     *
     * @param out the writer that receives the encoded output; the channel does
     *            not close it
     * @param contextName the case-sensitive context name accepted by
     *            {@link Encoders#forName(String)} (for example
     *            {@link Encoders#HTML_CONTENT} or {@link Encoders#HTML_ATTRIBUTE})
     * @param maxPendingSlots the maximum number of distinct numbered slots that
     *            may be held in the backlog; must be at least {@code 1}
     * @param maxPendingChars the maximum number of UTF-16 code units that may
     *            be held in the backlog; must be at least {@code 1}
     * @throws NullPointerException if {@code out} or {@code contextName} is null
     * @throws UnsupportedContextException if {@code contextName} is not recognized
     * @throws IllegalArgumentException if either backlog limit is less than {@code 1}
     */
    public FragmentChannel(Writer out, String contextName,
            int maxPendingSlots, int maxPendingChars) {
        this(out, Encoders.forName(contextName), maxPendingSlots, maxPendingChars);
    }

    /**
     * Creates a channel for an explicit encoder (typically one of the shared
     * singletons from {@link Encoders}).
     *
     * @param out the writer that receives the encoded output; the channel does
     *            not close it
     * @param encoder the context encoder to use for the channel's whole stream
     * @param maxPendingSlots the maximum number of distinct numbered slots that
     *            may be held in the backlog; must be at least {@code 1}
     * @param maxPendingChars the maximum number of UTF-16 code units that may
     *            be held in the backlog; must be at least {@code 1}
     * @throws NullPointerException if {@code out} or {@code encoder} is null
     * @throws IllegalArgumentException if either backlog limit is less than {@code 1}
     */
    public FragmentChannel(Writer out, Encoder encoder,
            int maxPendingSlots, int maxPendingChars) {
        if (out == null) {
            throw new NullPointerException("out must not be null");
        }
        if (encoder == null) {
            throw new NullPointerException("encoder must not be null");
        }
        if (maxPendingSlots < 1) {
            throw new IllegalArgumentException("maxPendingSlots must be at least 1");
        }
        if (maxPendingChars < 1) {
            throw new IllegalArgumentException("maxPendingChars must be at least 1");
        }
        _out = out;
        _encodedWriter = new EncodedWriter(out, encoder);
        _maxPendingSlots = maxPendingSlots;
        _maxPendingChars = maxPendingChars;
    }

    /**
     * Returns the numbered write slot with the given id.  Slot ids are positive
     * and define the output order: the channel emits slot {@code 1}, then
     * {@code 2}, and so on.  The returned handle is a lightweight view; all
     * ordering, quota and encoding state lives in this channel.  Calling this
     * method twice with the same id returns two handles for the same slot.
     *
     * @param id the positive slot number
     * @return the slot handle
     * @throws IllegalArgumentException if {@code id} is not positive
     */
    public FragmentSlot slot(int id) {
        if (id < 1) {
            throw new IllegalArgumentException("slot id must be positive: " + id);
        }
        return new FragmentSlot(this, id);
    }

    /**
     * @return the configured maximum number of pending slots
     */
    public int maxPendingSlots() {
        return _maxPendingSlots;
    }

    /**
     * @return the configured maximum number of pending UTF-16 code units
     */
    public int maxPendingChars() {
        return _maxPendingChars;
    }

    /**
     * @return the number of distinct slots currently held in the backlog
     */
    public int pendingSlots() {
        synchronized (_lock) {
            return _slots.size();
        }
    }

    /**
     * @return the total number of UTF-16 code units currently held in the backlog
     */
    public int pendingChars() {
        synchronized (_lock) {
            return _pendingChars;
        }
    }

    /**
     * @return {@code true} if {@link #close()} completed successfully
     */
    public boolean isClosed() {
        synchronized (_lock) {
            return _closed;
        }
    }

    /**
     * @return {@code true} if the channel was terminated by a write failure
     */
    public boolean isFailed() {
        synchronized (_lock) {
            return _failed;
        }
    }

    /**
     * @return the first IOException retained from an underlying write failure,
     *         or {@code null} if no failure has occurred
     */
    public IOException failure() {
        synchronized (_lock) {
            return _firstError;
        }
    }

    /**
     * Finalizes the channel.
     *
     * <p>Any slots not yet marked complete are treated as complete.  Every
     * remaining slot is encoded and written in ascending slot-number order,
     * after which the shared {@link EncodedWriter} is finished so that its
     * end-of-input tail (including any retained surrogate or lookahead
     * character) is written.  The underlying writer is <strong>not</strong>
     * closed; the caller closes it.</p>
     *
     * <p>This method never throws for an underlying write failure: the failure
     * is retained and reported as {@link CloseResult#FAILED} (see
     * {@link #failure()}).  Calling it again after successful finalization
     * returns {@link CloseResult#ALREADY_CLOSED}; calling it after a failure
     * returns {@link CloseResult#FAILED} without issuing further writes.</p>
     *
     * @return the distinct close outcome
     */
    public CloseResult close() {
        synchronized (_lock) {
            if (_failed) {
                return CloseResult.FAILED;
            }
            if (_closed) {
                return CloseResult.ALREADY_CLOSED;
            }
            try {
                // All business fragments have arrived: close out any slots the
                // caller did not explicitly complete.
                for (SlotState state : _slots.values()) {
                    state.completed = true;
                }
                // Drain whatever remains in numeric order (normal contiguous
                // flows were already emitted by complete()).
                while (!_slots.isEmpty()) {
                    Map.Entry<Integer, SlotState> first = _slots.firstEntry();
                    emitLocked(first.getKey().intValue(), first.getValue());
                }
                // Write the encoder tail with end-of-input semantics.
                _encodedWriter.finish();
                _closed = true;
                return CloseResult.FINISHED;
            } catch (IOException ex) {
                failLocked(ex);
                return CloseResult.FAILED;
            }
        }
    }

    /**
     * Appends a plain-text fragment to a numbered slot.
     *
     * @param id the slot number
     * @param text the fragment text; must not be null
     * @return the distinct submission result
     * @throws NullPointerException if {@code text} is null
     */
    SubmitResult append(int id, CharSequence text) {
        if (text == null) {
            throw new NullPointerException("text must not be null");
        }
        final int length = text.length();
        synchronized (_lock) {
            if (_failed) {
                return SubmitResult.rejected(Status.CHANNEL_FAILED, id);
            }
            if (_closed) {
                return SubmitResult.rejected(Status.CHANNEL_CLOSED, id);
            }
            if (id < _nextId) {
                return SubmitResult.rejected(Status.SLOT_EMITTED, id);
            }
            SlotState state = _slots.get(Integer.valueOf(id));
            if (state == null) {
                // A new slot consumes one slot of backlog capacity; check the
                // slot limit before creating any state.
                if (_slots.size() >= _maxPendingSlots) {
                    return SubmitResult.rejected(Status.QUOTA_EXCEEDED, id);
                }
                // The character limit is checked against the whole chunk
                // atomically so a rejection never partially consumes quota.
                if (_pendingChars + length > _maxPendingChars) {
                    return SubmitResult.rejected(Status.QUOTA_EXCEEDED, id);
                }
                state = new SlotState(id);
                _slots.put(Integer.valueOf(id), state);
            } else {
                if (state.completed) {
                    return SubmitResult.rejected(Status.SLOT_COMPLETED, id);
                }
                if (_pendingChars + length > _maxPendingChars) {
                    return SubmitResult.rejected(Status.QUOTA_EXCEEDED, id);
                }
            }
            state.text.append(text);
            state.chars += length;
            _pendingChars += length;
            return SubmitResult.accepted(id, length);
        }
    }

    /**
     * Marks a numbered slot complete and pumps any contiguous completed prefix
     * through the encoder.
     *
     * @param id the slot number
     * @return the completion result
     */
    SubmitResult complete(int id) {
        synchronized (_lock) {
            if (_failed) {
                return SubmitResult.rejected(Status.CHANNEL_FAILED, id);
            }
            if (_closed) {
                return SubmitResult.rejected(Status.CHANNEL_CLOSED, id);
            }
            if (id < _nextId) {
                return SubmitResult.rejected(Status.SLOT_EMITTED, id);
            }
            SlotState state = _slots.get(Integer.valueOf(id));
            if (state == null) {
                // Completing a slot that was never appended to still registers
                // an empty slot, subject to the slot-count limit.
                if (_slots.size() >= _maxPendingSlots) {
                    return SubmitResult.rejected(Status.QUOTA_EXCEEDED, id);
                }
                state = new SlotState(id);
                _slots.put(Integer.valueOf(id), state);
            }
            if (state.completed) {
                return SubmitResult.rejected(Status.SLOT_COMPLETED, id);
            }
            state.completed = true;
            try {
                pumpLocked();
            } catch (IOException ex) {
                failLocked(ex);
                return SubmitResult.rejected(Status.CHANNEL_FAILED, id);
            }
            return SubmitResult.accepted(id, 0);
        }
    }

    /**
     * Emits all completed slots starting at {@link #_nextId} while the next
     * slot is present and complete.  Must hold {@link #_lock}.
     *
     * @throws IOException if the underlying writer fails
     */
    private void pumpLocked() throws IOException {
        while (true) {
            SlotState state = _slots.get(Integer.valueOf(_nextId));
            if (state == null || !state.completed) {
                return;
            }
            emitLocked(_nextId, state);
            _nextId++;
        }
    }

    /**
     * Encodes one slot's accumulated text through the shared
     * {@link EncodedWriter} and removes it from the backlog.  Must hold
     * {@link #_lock}.
     *
     * @param id the slot number
     * @param state the slot state
     * @throws IOException if the underlying writer fails
     */
    private void emitLocked(int id, SlotState state) throws IOException {
        // One EncodedWriter for the whole channel: its internal lookahead
        // (including split surrogate pairs) carries across slot boundaries.
        _encodedWriter.write(state.text.toString());
        _slots.remove(Integer.valueOf(id));
        _pendingChars -= state.chars;
    }

    /**
     * Records the first write failure and moves the channel to the failed
     * state.  Must hold {@link #_lock}.
     *
     * @param ex the observed failure
     */
    private void failLocked(IOException ex) {
        if (!_failed) {
            _failed = true;
            _firstError = ex;
        }
    }

    /**
     * Mutable state of one numbered slot.
     */
    private static final class SlotState {
        /**
         * The slot number (kept for diagnostics).
         */
        final int id;

        /**
         * All accepted fragment text in submission order.
         */
        final StringBuilder text = new StringBuilder();

        /**
         * Number of UTF-16 code units accumulated in {@link #text}.
         */
        int chars;

        /**
         * Whether the business has finished submitting this slot.
         */
        boolean completed;

        SlotState(int id) {
            this.id = id;
        }
    }
}
