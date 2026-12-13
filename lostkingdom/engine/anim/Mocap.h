// AGR Engine — baked motion capture clips (assets/anim/mocap.lka, written by tools/import_mocap.py).
//  * Each clip holds one pelvis offset and one local rotation per bone per frame (30 fps), already retargeted onto
//    the game skeleton, so sampling is a lerp between two frames.
//  * Gait cycles (loop) start at the left heel strike and are played phase-locked to the locomotion phase.
//  * Action clips replace hand-keyed clips of the same name (see bakeIntoClip).
#pragma once
#include "Animation.h"
#include <vector>
#include <string>
#include <cstdint>

namespace agr {

struct MocapClip {
    enum : uint8_t { LOOP = 1, BODY = 2, OWN_DURATION = 4, TRAVEL = 8 };
    std::string name;
    uint8_t flags = 0;
    float fps = 30.f;
    int frames = 0, bones = 0;
    float anchor = -1.f;   // normalised time of the key moment (the blow, the impact), -1 none
    float stride = 0.f;    // metres per gait cycle (reference leg 0.85 m)
    float swing = 0.f;     // chest yaw change from the start to the anchor (radians)
    std::vector<vec3> root;   // frames
    std::vector<quat> rot;    // frames * bones
    float duration() const { return frames / fps; }
    // u: normalised time (wraps when looping). Writes the bones whose mask entry is non-zero (all when mask is null),
    // blending by the mask weight over what `out` holds.
    void sample(float u, Pose& out, int nBones, const float* mask = nullptr, bool withRoot = true) const;
};

class MocapLibrary {
public:
    bool load(const std::vector<uint8_t>& bytes);
    const MocapClip* find(const std::string& name) const;
    const std::vector<MocapClip>& clips() const { return list; }
    bool empty() const { return list.empty(); }
private:
    std::vector<MocapClip> list;
};

// Replaces the channels of `c` with the capture: the capture is time-warped so its anchor lands on `anchorTo`
// (normalised time in c, e.g. the middle of the hit window), keeping c's duration, hit window, events and root motion.
// boneMask (size nBones, may be null) selects the bones taken from the capture; the others keep c's channels.
// keepRoot: replace the pelvis keys too. Returns false when the clip is unusable.
bool bakeIntoClip(const MocapClip& m, Clip& c, int nBones, const float* boneMask, float anchorTo, bool keepRoot);

}  // namespace agr
