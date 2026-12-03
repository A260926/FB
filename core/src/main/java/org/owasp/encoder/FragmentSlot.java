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

/**
 * FragmentSlot -- a numbered write slot owned by a {@link FragmentChannel}.
 *
 * <p>A slot only accepts plain-text fragments for its channel's fixed context;
 * the context cannot be changed through the slot.  Text may be submitted in
 * multiple {@link #append(CharSequence)} calls and is concatenated in
 * submission order.  Call {@link #complete()} once all fragments for the slot
 * have been submitted; the channel then emits the slot in its numbered
 * position as soon as all preceding slots are complete.</p>
 *
 * <p>Instances are obtained from {@link FragmentChannel#slot(int)} and are
 * safe to hand to worker threads; all state is synchronized by the channel.</p>
 *
 * @author OWASP Encoder contributors
 * @see FragmentChannel
 */
public final class FragmentSlot {

    /**
     * The channel that owns this slot.
     */
    private final FragmentChannel _channel;

    /**
     * The fixed slot number; output is ordered by ascending id.
     */
    private final int _id;

    FragmentSlot(FragmentChannel channel, int id) {
        _channel = channel;
        _id = id;
    }

    /**
     * @return the slot's fixed number (positive; slots are emitted in ascending
     *         number order)
     */
    public int id() {
        return _id;
    }

    /**
     * Submits one plain-text fragment to this slot.  Multiple calls append in
     * call order; a Unicode surrogate pair may be split across calls and is
     * encoded in original order by the channel's shared encoder.
     *
     * @param text the fragment text; must not be {@code null}
     * @return the submission result; inspect
     *         {@link FragmentChannel.SubmitResult#status()} for quota, closed or
     *         failed outcomes
     * @throws NullPointerException if {@code text} is null
     */
    public FragmentChannel.SubmitResult append(CharSequence text) {
        return _channel.append(_id, text);
    }

    /**
     * Marks this slot complete.  After completion no further fragments may be
     * appended (a repeated completion returns
     * {@link FragmentChannel.Status#SLOT_COMPLETED}).  The channel emits the
     * slot as part of the contiguous numbered prefix once earlier slots are
     * also complete.
     *
     * @return the completion result
     */
    public FragmentChannel.SubmitResult complete() {
        return _channel.complete(_id);
    }

    @Override
    public String toString() {
        return "FragmentSlot#" + _id;
    }
}
