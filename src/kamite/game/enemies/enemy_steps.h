#pragma once

class PS2Runtime;

namespace kamite::game::enemies
{
    // The hooks that give the enemies' rate-free per-frame steps their share of an update (enemy_steps.cpp).
    void registerEnemySteps();
    // The functions replaced for the same reason (after the runtime has its functions).
    void installEnemySteps(PS2Runtime &runtime);
}
