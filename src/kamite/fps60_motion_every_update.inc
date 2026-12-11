// SetMotion call sites (the jal) that set their object's motion again every update, excluded from the halved rate's
// first-frame rule (frame_patches.cpp motionFirstRate; claude/f1-map.md "The halved rate": tools/fps60/motion_reset_census.py
// and the SetMotion probe's S lines in every case at 30 and 60 and the lab's trials). Sorted.
0x1CB0C0u, // cOmWeapon func_001CB030 phase 6 step 0: set every update in Conchita, TEST_407 (its own code moves on: the state comes back from outside)
0x1CB67Cu, // cOmWeapon func_001CB400 phase 7 step 0: set every update in pickup (the same)
