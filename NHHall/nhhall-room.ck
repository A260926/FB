// nhhall-room.ck -- NHHall with the optional 2D rectangular room mode
//
// The room mode adds four first-order mirror-image reflections per
// source/listener pair (2 dry channels x 2 listening points x 4 walls =
// 16 paths) in front of NHHall's original early diffusion, output routing
// and single shared late reverb. The original NHHall parameters and the
// whole late tail are untouched; when roomEnable(0) is called the exact
// original NHHall signal path is used.
//
// Build the chugin first (from the repository root):
//     bash task_room/run_tests.sh          # builds task_room/build/NHHall.chug
//   or, in NHHall/: make mac
//
// Run with an explicitly loaded chugin (no install needed):
//     chuck --chugin:task_room/build/NHHall.chug NHHall/nhhall-room.ck
//
// API (all methods are added to the existing NHHall ChucK class):
//
//   int roomEnable(int enable)                 // 1 = room mode on, 0 = original
//   int roomEnabled()
//   int roomPrepare(float maxDistanceMeters)   // prepare history capacity;
//                                              // call once before submits
//   int roomSubmit(
//       float width, float depth, float speed,        // room size [m], c [m/s]
//       float wallLeft, float wallRight,              // wall coeffs in [0,1]:
//       float wallBottom, float wallTop,              // x=0,x=W,y=0,y=D
//       float source0x, float source0y,               // source for dry L
//       float source1x, float source1y,               // source for dry R
//       float listenerLeftX, float listenerLeftY,     // left listening point
//       float listenerRightX, float listenerRightY,   // right listening point
//       int transitionFrames)                         // 0/1 immediate, N>=2
//       -> 0 (ROOM_OK) or a negative ROOM_ERR_* code
//   int roomTransitionActive()                 // 1 while an N-frame ramp runs
//   int roomTransitionK()                      // current k=0..N-1
//   int roomTransitionTotal()                  // N
//   int roomLastStatus()                       // last submit status code
//   float roomEarlyL(), roomEarlyR()           // PRE-diffusion geometric early
//
// Transition rule (N >= 2), for the next N output samples k = 0..N-1:
//     new weight = k / (N-1),  old weight = 1 - k/(N-1)
// A submit while a transition is running is rejected (negative status) and
// the running transition continues. Invalid geometry is rejected atomically:
// the previous room and transition are preserved.

// ---------------------------------------------------------------------------
// Helper: submit the whole room in one atomic call. Returns the status.
// ---------------------------------------------------------------------------
fun int submitRoom(
    NHHall verb,
    float width, float depth, float speed,
    float wl, float wr, float wb, float wt,
    float s0x, float s0y, float s1x, float s1y,
    float lLx, float lLy, float lRx, float lRy,
    int frames)
{
    return verb.roomSubmit(
        width, depth, speed,
        wl, wr, wb, wt,
        s0x, s0y, s1x, s1y,
        lLx, lLy, lRx, lRy,
        frames);
}

// ---------------------------------------------------------------------------
// Patch: two-channel audio in -> room NHHall -> stereo out.
// (Use adc for live input; replace with stereo oscillators/players as needed.)
// ---------------------------------------------------------------------------
adc => NHHall room => dac;

// --- original NHHall musical settings (same defaults as nhhall-help.ck) ---
1.0    => room.rt60;
0.5    => room.stereo;
200.0  => room.lowFreq;
0.5    => room.lowRatio;
4000.0 => room.hiFreq;
0.5    => room.hiRatio;
0.5    => room.earlyDiffusion;
0.5    => room.lateDiffusion;
0.2    => room.modRate;
0.3    => room.modDepth;

// --- prepare the source-history ring for paths up to 40 m ---
room.roomPrepare(40.0) => int prep;
<<< "roomPrepare:", prep, "(1 = ok)" >>>;

// --- initial 10 m x 8 m room, sound speed 343 m/s, fairly reflective walls ---
// Dry left channel originates at (2, 3); dry right at (8, 5).
// Left ear at (4, 2); right ear starts at (6, 6).
room.roomEnable(1) => int enabled;
submitRoom(room,
    10.0, 8.0, 343.0,
    0.90, 0.85, 0.90, 0.80,
    2.0, 3.0,
    8.0, 5.0,
    4.0, 2.0,
    6.0, 6.0,
    0) => int status0;
<<< "initial roomSubmit status:", status0, "(0 = ROOM_OK)" >>>;
<<< "room enabled:", room.roomEnabled(),
    " transition active:", room.roomTransitionActive() >>>;

// ---------------------------------------------------------------------------
// Move the RIGHT listening point back and forth. Each move is an atomic
// re-submission with a 512-sample crossfade (~10.7 ms at 48 kHz). The left
// listening point and both sources stay fixed, so the left geometric early
// channel is unaffected; the single late reverb never resets.
// ---------------------------------------------------------------------------
fun void moveRightListener(NHHall verb, float x, float y, int frames) {
    submitRoom(verb,
        10.0, 8.0, 343.0,
        0.90, 0.85, 0.90, 0.80,
        2.0, 3.0,
        8.0, 5.0,
        4.0, 2.0,      // left listener fixed
        x, y,          // right listener moves
        frames) => int st;
    <<< "move right listener to (", x, ", ", y, ") submit status:", st,
        " busy:", verb.roomTransitionActive(),
        " N:", verb.roomTransitionTotal() >>>;
}

while (true) {
    // Right ear moves close to the bottom wall (shorter, brighter reflections).
    moveRightListener(room, 7.5, 2.5, 512);
    300::ms => now;

    // While the 512-frame ramp is still running, another submit would be
    // rejected with ROOM_ERR_BUSY (-1); demonstrate the guard after the ramp
    // has finished by waiting long enough above. Here we move it back.
    moveRightListener(room, 6.0, 6.0, 512);
    300::ms => now;

    // Observe the pre-diffusion geometric early taps (last sample values).
    <<< "geometric early L/R:", room.roomEarlyL(), room.roomEarlyR() >>>;
}
