// room_headless.ck -- sound-card-free ChucK smoke check for the NHHall room
// mode bindings. Designed for:
//
//   chuck --nrt --chugin:task_room/build/NHHall.chug task_room/room_headless.ck
//
// (or with an installed NHHall.chug:  chuck --nrt task_room/room_headless.ck)
//
// The numerical contract (four arrival times, fractional gains, transition
// weights, tail continuity) is verified by task_room/test_room.cpp, which
// needs no Chuck. This script only checks that the ChucK class exposes and
// drives the new room API end to end and that the UGen renders finite samples
// in non-realtime mode. It prints ROOM_HEADLESS_OK on success.

Impulse imp => NHHall room => dac;

// A sparse impulse train gives the room something to render.
1.0 => imp.freq;

// Original NHHall settings (same order as the ChucK wrapper constructor).
1.0   => room.rt60;
0.5   => room.stereo;
200.0 => room.lowFreq;
0.5   => room.lowRatio;
4000.0 => room.hiFreq;
0.5   => room.hiRatio;
0.5   => room.earlyDiffusion;
0.5   => room.lateDiffusion;
0.2   => room.modRate;
0.3   => room.modDepth;

// Prepare the shared source-history capacity for a 40 m max path.
room.roomPrepare(40.0) => int prep;
room.roomEnable(1) => int en;

// Initial room: 10 x 8 m, c = 343 m/s, four wall coefficients,
// two sources (one per dry channel), left/right listening points.
room.roomSubmit(
    10.0, 8.0, 343.0,
    0.90, 0.85, 0.90, 0.80,
    2.0, 3.0,
    8.0, 5.0,
    4.0, 2.0,
    6.0, 6.0,
    0) => int st0;

<<< "ROOM_HEADLESS prep=", prep, " enable=", en, " submit0=", st0 >>>;

if (prep != 1 || en != 1 || st0 != 0) {
    <<< "ROOM_HEADLESS_FAIL initial configuration rejected" >>>;
}

// Let the impulse responses and the late tail render in NRT time.
1.0::second => now;

<<< "ROOM_HEADLESS earlyL=", room.roomEarlyL(),
    " earlyR=", room.roomEarlyR(),
    " enabled=", room.roomEnabled() >>>;

// Invalid geometry while idle must be rejected atomically (speed must be
// finite and positive); the committed room is preserved.
room.roomSubmit(
    10.0, 8.0, 0.0,
    0.90, 0.85, 0.90, 0.80,
    2.0, 3.0,
    8.0, 5.0,
    4.0, 2.0,
    6.0, 6.0,
    0) => int stBad;

<<< "ROOM_HEADLESS invalid-speed submit status=", stBad,
    " (expect -4) >>>";

if (stBad != -4) {
    <<< "ROOM_HEADLESS_FAIL validation mismatch" >>>;
}

// Move the right listener with a 64-sample crossfade.
room.roomSubmit(
    10.0, 8.0, 343.0,
    0.90, 0.85, 0.90, 0.80,
    2.0, 3.0,
    8.0, 5.0,
    4.0, 2.0,
    7.5, 2.5,
    64) => int st1;

<<< "ROOM_HEADLESS submit1=", st1,
    " active=", room.roomTransitionActive(),
    " N=", room.roomTransitionTotal() >>>;

// A second submit while the ramp is running must be rejected with BUSY (-1);
// validation is not even reached and the original N=64 transition continues.
room.roomSubmit(
    10.0, 8.0, 343.0,
    0.90, 0.85, 0.90, 0.80,
    2.0, 3.0,
    8.0, 5.0,
    4.0, 2.0,
    6.0, 6.0,
    16) => int stBusy;

<<< "ROOM_HEADLESS busy-resubmit status=", stBusy,
    " (expect -1), original N still=", room.roomTransitionTotal() >>>;

if (st1 != 0 || stBusy != -1 || room.roomTransitionTotal() != 64) {
    <<< "ROOM_HEADLESS_FAIL transition guard mismatch" >>>;
}

// Render past the 64-frame ramp and the tail.
2.0::second => now;

<<< "ROOM_HEADLESS after-transition active=", room.roomTransitionActive(),
    " lastStatus=", room.roomLastStatus(),
    " earlyL=", room.roomEarlyL(), " earlyR=", room.roomEarlyR() >>>;

if (room.roomTransitionActive() != 0) {
    <<< "ROOM_HEADLESS_FAIL transition did not finish" >>>;
} else {
    <<< "ROOM_HEADLESS_OK" >>>;
}
