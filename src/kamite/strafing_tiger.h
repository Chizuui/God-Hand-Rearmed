#pragma once

#include <atomic>

class PS2Runtime;

// Strafing Tiger (a control style: Controls > Control Style, F2 > Controls tunes it; later.md "Strafing Tiger", the
// tech deck's strafing-tiger.md): in Modern's free camera, Gene faces where the camera points and the left stick moves him relative to the camera without turning
// him. Step 2: his own walk / run / back-pedal keep playing (the game's states, sounds and timing; straight ahead and
// straight back his own, K Nov 27) and the side-steps (strafe_motions.h, built from the disc) are blended on top by the
// stick's angle, locked to his steps; the root delta is the same blend, so he goes where the stick points with his feet
// planted. Off = nothing changes.
namespace kamite::strafing_tiger
{
    // On while it is the control style in effect (K, Nov 29: a style per device, Rambler's rows and values with it;
    // [Game] PadStrafingTiger / KbmControlStyle=tiger): modern_controls' pad filter sets it every sample from the
    // device used last. KAMITE_STRAFING_TIGER=1: both devices (a case's, a test's).
    std::atomic<bool> &setting();
    bool enabled();

    // Window thread (modern_controls' pad filter): where the stick points, in radians from his facing (his yaw's sense:
    // + = his left, +-pi straight back; the game is fed his walk / run forward or, by backPedal, his back-pedal), and
    // offset = the stick's frame (the camera) less his facing; or no move at all.
    void setSlide(float angle, float offset = 0.0f);
    // Window thread: his back-pedal for the stick at `stick` (radians from the camera's forward, + = right), judged on
    // the angle the blend draws (K, Nov 28); never sprinting.
    bool backPedal(float stick, bool sprinting);
    // Window thread: the deflection the game gets would run (its x^2 + y^2 >= 10000), for the back-pedal's step rhythm.
    void setRunStick(bool run);
    void clearSlide();
    // Window thread: Gene sprints (a dash, phase 6, and the run it carries into until he stops or walks): no
    // strafing, he runs where the camera points (K, Nov 26).
    void setSprint(bool sprint);
    // F2 (K, Nov 27; live, not saved): the run toward 3 / 9. His run turns toward the stick up to `turn`, then the side
    // stride takes over by 3 / 9: the side-run (K's generated clip, its own body) or the side-steps (7).
    // Speed and pace at 3 / 9 are shares of his run's (12 o'clock); the defaults play the side-run at its own pace and
    // step length. Arms / torso: 1 = the side-run's own, 0 = cell 7's ready posture.
    struct RunStrafe
    {
        std::atomic<int> legs{0};          // 0 = the side-run, 1 = the side-steps
        std::atomic<float> speed{0.48f};   // 3 / 9 speed, a share of his run's (K's, Nov 27; 0.17 / 0.43: the clip's own)
        std::atomic<float> pace{0.88f};    // 3 / 9 step pace, a share of his run's
        std::atomic<float> bounce{1.0f};   // the hips' up-down swing (1 = as animated)
        std::atomic<float> hips{0.0f};     // the hips lowered, cm
        std::atomic<float> arms{1.0f};     // the side-run's arms (1) toward 7's ready posture (0)
        std::atomic<float> torso{1.0f};    // ... its spine, neck and head
        std::atomic<float> turn{45.0f};    // his run turned toward the stick up to this (deg; K: good up to 45)
        std::atomic<int> flip{1};          // the side-step played backward, mirrored: the other shoulder leads (K's pick)
        std::atomic<int> sprintTurn{1};    // sprinting: his run turned toward the stick up to `turn` too (K, Nov 27)
        std::atomic<float> walkPace{1.3f}; // walking: 7's step pace at 3 / 9 x this (K, Nov 27: quicker, shorter steps;
                                           // 1.3: x0.98 its own stride)
        // Running past 3 / 9 (K, Nov 29: the side-run gave way to the slower back diagonals right after 3 / 9): the side
        // step turned on toward the back up to this (deg, as his run's turn ahead), his back-pedal after it (the split
        // 22.5 past its end, at most 160; 0 = before: the split at 112.5).
        std::atomic<float> backTurn{40.0f};
        // The back attacks (K, Nov 29): an attack button going down with the stick more than this from ahead (deg) is a
        // back attack, less is not, whatever the game's own state (it sees the stick that way for 150 ms).
        std::atomic<float> backAttack{112.5f};
        void reset()
        {
            legs = 0, speed = 0.48f, pace = 0.88f, bounce = 1.0f, hips = 0.0f, arms = 1.0f, torso = 1.0f, turn = 45.0f, flip = 1;
            walkPace = 1.3f, sprintTurn = 1, backTurn = 40.0f, backAttack = 112.5f;
        }
    };
    RunStrafe &runStrafe();
    bool sideRunBuilt(); // false: the side-run didn't build (the side-steps play)
    // Every F2 Tiger value back to its default (the run's above).
    void resetTuning();
    // The read-out at 3 / 9 from his last run (0 = not run yet): the legs' pace (x its own, at 1 frame per 30 FPS
    // frame) and their step length (x its own).
    float readPace();
    float readSteps();

    // Hooks cObjBase_addNullSpeed (0x14F928) and the motion pose (0x158328). Install before every other wrapper of
    // the pose (main.cpp: before style_presets), so its wrapper is the innermost: the arm swing stays on top and the
    // 60 FPS half frames smooth the blend. Builds the side motions from the disc (after PS2Runtime::setIoPaths).
    void install(PS2Runtime &runtime);
}
