#ifndef VOICE_CHANGE_H
#define VOICE_CHANGE_H

#include <atomic>

struct Voice;

using uint = unsigned int;


enum class VChangeState {
    Reset,
    Stop,
    Play,
    Pause,
    Restart
};
struct VoiceChange {
    Voice *mOldVoice{nullptr};
    Voice *mVoice{nullptr};
    uint mSourceID{0};
    VChangeState mState{};
    /** Whether this playback change resets the source's active output frame
     * clock (a new playback), as opposed to resuming a paused one.
     */
    bool mResetClock{false};

    std::atomic<VoiceChange*> mNext{nullptr};
};

#endif /* VOICE_CHANGE_H */
