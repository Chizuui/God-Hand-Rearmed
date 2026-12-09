# tools/native: host-side checks of the native EE functions

The native functions (src/kamite/native, claude/native-next.md) and the shadow harness, checked without a Windows
build. Needs the recompiled functions, which come from the game's ELF (not in the repo): build ps2_recomp and run it on
a copy of recomp/ whose kamite.toml points at SLUS_215.03:

    cmake -G Ninja -S runtime/ps2xRecomp -B /tmp/recomp && ninja -C /tmp/recomp
    cp -r recomp /tmp/rc && cp <SLUS_215.03> /tmp/rc/
    sed -i 's|^input = .*|input = "SLUS_215.03"|; s|^output = .*|output = "/tmp/gen"|' /tmp/rc/kamite.toml
    (echo; cat /tmp/rc/fps60_reference.toml) >> /tmp/rc/kamite.toml   # the 60 FPS reference of live natives' originals
    (cd /tmp/rc && /tmp/recomp/ps2_recomp kamite.toml)

Then (INC = the include list in claude/workspace.md "Checks without a Windows build", plus -I/tmp/gen and a stub dir
with kamite/git_commit.h):

    F="sceVu0MulMatrix_0x30a2e0 sceVu0ApplyMatrix_0x30a2b0 _sceVu0ecossin_0x30a5d0 sceVu0RotMatrixX_0x30a700
       sceVu0RotMatrixY_0x30a7b8 sceVu0RotMatrixZ_0x30a650 sceVu0CopyMatrix_0x30a548 sceVu0UnitMatrix_0x30a5a0
       sceVu0MulVector_0x30a4d0 sceVu0ScaleVector_0x30a4e8 sceVu0OuterProduct_0x30a328 sceVu0Normalize_0x30a370
       sceVu0TransMatrix_0x30a508 sceVu0TransposeMatrix_0x30a3b0 sceVu0InversMatrix_0x30a3f8 sceVu0CameraMatrix_0x30a8c8
       sceVu0NormalLightMatrix_0x30a978 capVu0Length_0x1f7df8 Tramp_001F7DF8_00101E28_0x101e28 MtxCopy_0x147528
       MtxMultiply_0x147548 func_0014FF00_0x14ff00 func_0031A650_0x31a650 func_0031A600_0x31a600
       func_001503B8_0x1503b8 func_001F8DF8_0x1f8df8 func_002D7E50_0x2d7e50 func_002D8008_0x2d8008
       func_002D8070_0x2d8070 func_00150DC8_0x150dc8 func_00150F68_0x150f68 func_00151168_0x151168
       func_00155AE8_0x155ae8 func_00155BE8_0x155be8 func_00155C68_0x155c68 func_00155D60_0x155d60
       PostInc_D_00566E10_0015B0F0_15B0F0_0x15b0f0 cModel_getMeshPtr_0x14b6f8 ForwardNodeUpdate_14D768_0x14d768
       cModel_nodeLayerScreen_0x14be38 func_0014C5A0_0x14c5a0
       func_00151398_0x151398 func_00148BD8_0x148bd8 func_00151368_0x151368
       func_0014B9A0_0x14b9a0 func_00151630_0x151630 func_00151688_0x151688 func_00151990_0x151990
       func_00151CC0_0x151cc0 func_00151FA0_0x151fa0 Tim2CalcBufWidth_0x309c30 ps2___muldi3_0x31de10
       func_00148D30_0x148d30 func_00148690_0x148690 SearchDataByTwoNames_0x31cdc0 cIDBase_getSlotPtr_0x1522c0
       cModel_setNodeMaterial_0x14b4d0 ForwardAttackByMode_14B5D8_0x14b5d8 func_00154240_0x154240
       tanf_0x3a1ae8 ps2___kernel_tanf_0x3a4830 ps2___ieee754_rem_pio2f_0x3a3768 ps2___kernel_rem_pio2f_0x3a3dd8
       func_003A19D8_0x3a19d8 scalbnf_0x3a4e28 floorf_0x3a4d18 copysignf_0x3a4f88 func_0030AA40_0x30aa40
       func_0014C7E8_0x14c7e8 cModel_Tag_set_rate_0x14ac90 func_0014D0E8_0x14d0e8 func_00153B00_0x153b00
       func_002D81A0_0x2d81a0 cModel_nodeLayer_0x14bef8 func_0014B810_0x14b810 cModel_queuePacket_0x14c6b8
       cModel_Tag_set_scr_0x14aab8 Adjust_theta_vec_0x1f7da0 MtxInitTransVec_0x1476d0 MtxInitRotVec_0x147728
       MtxInitScaleVec_0x147a08 MtxMulRotVec_0x147b60 MtxMulScaleVec_0x147bf8 sceVu0RotMatrix_0x30a870
       MtxMulTransVec_0x147b18 MtxInitCoord_0x147a48 cParts_calcLocal_0x150138 MtxInverse_0x147568
       func_001501D0_0x1501d0 MtxInitRotQuaternion_0x1478a8 CopyVec3ToField30_147C40_0x147c40
       ForwardVec3At30_147C60_0x147c60 func_00150710_0x150710 Quaternion_SetRotationAxis_0x159fc8 capVu0Cos_0x1f7fb8
       sinf_0x3a19f8 ps2___kernel_cosf_0x3a3c80 ps2___kernel_sinf_0x3a4728 func_00156D70_0x156d70
       func_0015A6A0_0x15a6a0 func_0015A190_0x15a190 capVu0LengthSq_0x1f7e28 sceVu0ScaleVectorXYZ_0x30aba0
       capVu0Atan2_0x1f8180 cModel_calcParts_0x149eb8 cModel_calcWorldParts_0x14a038
       func_00156508_0x156508 func_00156550_0x156550 func_00158CD0_0x158cd0 func_00159AD0_0x159ad0
       RecDecode_readHeader_0x1599b0 QuantBox_decodeBounds_0x159da0 func_00158328_0x158328 func_00158FC8_0x158fc8
       GetField_2_158CC8_0x158cc8 func_00158FB8_0x158fb8 func_00159300_0x159300 func_00159490_0x159490
       capVu0Acos_0x1f8140 func_003A1B78_0x3a1b78 ps2___ieee754_asinf_0x3a2558 ps2___ieee754_sqrtf_0x3a3b48
       isnanf_0x3a4e00 MtxGetScaleVec_0x148160 func_00147C88_0x147c88 fptodp_0x31edd0 dptofp_0x31eae0 matherr_0x3a4ac8
       Obj0000_Get_D_003FA62C_3A4FB8_0x3a4fb8 ps2___unpack_f_0x31ec48 ps2___make_dp_0x31eab0 ps2___pack_d_0x31de78
       ps2___unpack_d_0x31dfa8 ps2___make_fp_0x31eda0 ps2___pack_f_0x31eb38 dpcmp_0x31e870 ps2___fpcmp_parts_d_0x31e758
       capVu0ApplyMatrixXYZ_0x1f8350 Quat_rotatePoint_0x15ada0 func_0015ABA0_0x15aba0 cModel_aimIkPart_0x153808
       func_00153158_0x153158 Circle_line2_0x15f2a8 drawArrow_0x15fb98 sceVu0InnerProduct_0x30a348
       func_00133948_0x133948 func_00133408_0x133408 func_00135EC8_0x135ec8 func_001361A0_0x1361a0
       HitProbe_probeHitPoint_0x1365b8 func_0012F288_0x12f288 func_0012F4C8_0x12f4c8 func_0012F600_0x12f600
       func_0012F750_0x12f750 func_00136030_0x136030 func_00136458_0x136458 func_00130700_0x130700
       func_0012ED60_0x12ed60 ChkLine_0x131e10 IK_InverseKinematics_0x152a20 func_001329C0_0x1329c0
       func_00135348_0x135348 SphereTriangle_0x135b18 SphereSquare_0x135d50 capVu0LengthSq_0x1f7e28
       sceVu0SubVector_0x30a4b8 sceVu0DivVector_0x30a468 func_0012FC20_0x12fc20 func_001311A0_0x1311a0
       func_001321D8_0x1321d8 Adjust_theta_0x1f7d48 capVu0Sin_0x1f7ef0 strcmp_0x3a5678 func_0015AF30_0x15af30
       func_00107C68_0x107c68 func_00107360_0x107360 func_00106218_0x106218 func_001067B8_0x1067b8
       func_00106BF8_0x106bf8 func_00104010_0x104010 fRand0_1_0x31d000 fRand1_1_0x31d020 func_0030F518_0x30f518
       func_0030F348_0x30f348 func_0030F2B0_0x30f2b0
       func_002FEC38_0x2fec38 func_002FE0D8_0x2fe0d8 func_002FE8A0_0x2fe8a0 func_002FDE60_0x2fde60
       func_002FDDA8_0x2fdda8 func_002FF748_0x2ff748 func_00307118_0x307118 func_002D5080_0x2d5080
       func_002B5E50_0x2b5e50 func_002B5E58_0x2b5e58 func_002B5E90_0x2b5e90 StoreVecFromFieldB0_2B6160_0x2b6160
       CallThenReturnPlusB0_002B6420_2B61B0_0x2b61b0 cNode_setLocalScale_0x2b61d8 CopyVec16From20_B62E0_0x2b62e0
       func_002B62F8_0x2b62f8 func_002B6328_0x2b6328 cNode_clearActiveRecursive_0x2b6370 func_002B6400_0x2b6400
       cNode_updateWorldMatrix_0x2b6420 func_002B64C0_0x2b64c0 func_002B6510_0x2b6510 sceVu0AddVector_0x30a4a0
       sceVu0FTOI4Vector_0x30a570
       Gp_draw_polyFT4_0x15bcf0 func_0015E0A0_0x15e0a0 func_0015E2E0_0x15e2e0 func_0015DDF8_0x15ddf8
       func_0015E510_0x15e510 func_0015E708_0x15e708 func_0015E8B8_0x15e8b8 sceVu0RotTransPers_0x30ab48
       func_00173E60_0x173e60 func_00174C28_0x174c28 func_0017A180_0x17a180 func_0017CA90_0x17ca90
       func_00181C98_0x181c98 func_00186E08_0x186e08 func_0018B718_0x18b718 func_0018C520_0x18c520
       func_0018D310_0x18d310 func_0018E0C8_0x18e0c8 func_00199440_0x199440 func_0019C9F8_0x19c9f8
       func_0019F528_0x19f528 func_001793D0_0x1793d0 func_00173EC0_0x173ec0 func_00174C88_0x174c88
       func_00179470_0x179470 func_0017A1E0_0x17a1e0 func_0017CAF0_0x17caf0 func_00181CF8_0x181cf8
       func_00186E68_0x186e68 func_0018B778_0x18b778 func_0018C580_0x18c580 func_0018D370_0x18d370
       func_0018E128_0x18e128 func_001994A0_0x1994a0 func_0019CA58_0x19ca58 func_0019F588_0x19f588
       cGameObjTurnB_stepTurn_0x1bc538 cGameObjTurn_stepTurn_0x1bc610 Turn_dest_dir_0x2da1f8
       cEmManage_Main_0x290250 func_0024C0F0_0x24c0f0 func_0025E600_0x25e600 cEm00_hitReaction_0x254450
       func_002FBED0_0x2fbed0 func_002FBFB0_0x2fbfb0 func_002FC1A0_0x2fc1a0 EspAnim_step_0x2fcac8
       StepObj_advanceFrame_0x2fc9a8 EspAnim2_stepLoop_0x2fcf88 func_002FD078_0x2fd078 func_002FD530_0x2fd530
       func_002FD610_0x2fd610 ScaleObj_applyScale_0x2fdd10 cFxBurst_releaseFromParent_0x2fcb88
       func_002FA350_0x2fa350 UpdateObjByIndexedOp_2FBE50_0x2fbe50 PushEsp_0x2fb020 func_002B5CF0_0x2b5cf0
       func_002B5D58_0x2b5d58 func_002B5EC0_0x2b5ec0 func_002B6080_0x2b6080 func_002B60D0_0x2b60d0
       func_002B6230_0x2b6230 cNode_setLocalTranslation_0x2b6288 func_002B6310_0x2b6310
       capVu0AddVectorXYZ_0x1f7ed8
       func_002EC398_0x2ec398 func_002EDF70_0x2edf70 func_002EDEA0_0x2edea0 cSpline_setBasePoint_0x2d4dc8
       cSpline_getPoint_0x2d4ef8 func_003002B0_0x3002b0 sceVu0ScaleVectorXYZ_0x30aba0
       func_002E1A08_0x2e1a08 func_002E4E70_0x2e4e70 func_002EAF70_0x2eaf70 func_002EAAA8_0x2eaaa8
       func_002F34B0_0x2f34b0 func_002F8F30_0x2f8f30
       func_002E7E10_0x2e7e10 UvScroll_step_0x2ea9f0 ScrollObj_advanceScroll_0x2ec310 func_002F5BF8_0x2f5bf8 func_003029C0_0x3029c0 func_003035D0_0x3035d0 func_003041B8_0x3041b8 func_00302918_0x302918
       func_002FA3E0_0x2fa3e0 func_0031D098_0x31d098 func_003005D8_0x3005d8 func_002B6350_0x2b6350"
    # three at a time: more runs the sandbox out of memory
    echo $F | tr ' ' '\n' | xargs -P 3 -I{} g++ -std=c++20 -O2 -msse4.1 -ffp-contract=off $INC -c /tmp/gen/{}.cpp -o /tmp/nt/{}.o
    g++ -std=c++20 -O2 -msse4.1 -ffp-contract=off $INC tools/native/shadow_test.cpp src/kamite/native/shadow.cpp \
        src/kamite/native/libvu0.cpp src/kamite/native/packet.cpp src/kamite/native/motion.cpp src/kamite/native/collision.cpp \
        src/kamite/native/cloth.cpp \
        src/kamite/native/recording.cpp src/kamite/game/frame_rate.cpp src/kamite/game/objects/om_modes.cpp \
        src/kamite/game/guest_call.cpp src/kamite/game/objects/cOmDoor.cpp src/kamite/game/enemies/cEmManage.cpp \
        src/kamite/game/step_hold.cpp src/kamite/game/enemies/cEm00_dispatch.cpp src/kamite/game/countdown_notes.cpp \
        src/kamite/game/enemies/cEm00_hitReaction.cpp src/kamite/game/effects/EspAnim.cpp src/kamite/game/effects/espEmitter.cpp src/kamite/game/effects/esp_steps.cpp \
        -Ithirdparty/minicoro \
        src/kamite/texture_slots.cpp src/kamite/model_detail.cpp runtime/ps2xRuntime/src/lib/ps2_ee_float.cpp \
        /tmp/nt/*.o -o /tmp/nt/shadow_test
    /tmp/nt/shadow_test 20000 /tmp/nt/vectors.bin    # natives, footprints, invisibility, detection; writes vectors
    /tmp/nt/shadow_test bench                        # ns per call (GCC: a hint only)
    KM_ONLY=<name> KM_BENCH_SETUPS=30 /tmp/nt/shadow_test bench   # one native, the mean over 30 setups (its paths)
    KM_BENCH_CALLS=20000 ...                             # runs per setup (default 2M; cModel_Tag_set_rate: 20000)
    KM_BENCH_NATIVE_CALLEES=1 ...                        # also the recompiled function with its callees' checked natives
    /tmp/nt/shadow_test rerun <case>.<rate>.native.bin   # a replay's saved mismatches, again here
    /tmp/nt/shadow_test vectors /tmp/nt/vectors.bin      # the maths vectors alone
    KM_ONLY=<name> KM_DIFF=1 /tmp/nt/shadow_test 3000   # one native's checks only, with the differing fields
    KM_ONLY=func_0018C580 KM_GUEST_DETECT=func_00173EC0 /tmp/nt/shadow_test 100   # a guest-call native (kGuestCalls:
        # fibers, parks, the lockstep harness) with another one's bodies: exit 0 = both checks caught it

The maths alone on every path (SSE, plain C++, NEON under qemu):

    g++ -std=c++20 -O2 -msse4.1 -ffp-contract=off -Isrc tools/native/libvu0_check.cpp -o c && ./c /tmp/nt/vectors.bin
    g++ -std=c++20 -O2 -ffp-contract=off -DKAMITE_VU_SCALAR -Isrc tools/native/libvu0_check.cpp -o c && ./c ...
    aarch64-linux-gnu-g++ -std=c++20 -O2 -ffp-contract=off -static -Isrc tools/native/libvu0_check.cpp -o c && qemu-aarch64 ./c ...

The cloth natives (rung 4 K1) use the runtime's own FPU / VU ops (cloth_core.h), so their check builds with the runtime's
headers on x86 only (no plain C++ or NEON build of those ops exists; vu_vec.h's parts they reuse are in the checks above):

    g++ -std=c++20 -O2 -msse4.1 -ffp-contract=off -DKAMITE_CHECK_CLOTH $INC tools/native/libvu0_check.cpp \
        runtime/ps2xRuntime/src/lib/ps2_ee_float.cpp -o c && ./c /tmp/nt/vectors.bin

A new native function: add its recompiled function to the build lines and to shadow_test's tables (the declarations,
main's recompiled list, setupBatch1 or its own setup for its arguments, the nested list if it calls another), and its
core maths to a vectors check. A native with a recorded footprint (footprint = nullptr) gets two more checks for free:
the recording run (ShadowEnv filled from RAM on first touch) must agree with the real run, and every byte the
recompiled function writes must lie in what the native recorded. KM_DIFF=1 prints the first mismatches' differing
context words and RAM.

Rung 3's batch 2 adds `<vectors>.b2` (the FPU scalar ops, VU0 max / min, cvt.w.s, VU0 mul by 1.0 / add, against the
runtime's own ops in the natives' domains). A constant 1.0 lets the compiler fold x * 1 to x (no flush of a denormal),
so the vectors take it through a volatile, as the game does from a register. Where the network refuses GitHub's archive
zips (the configure step fetches glslang, SPIRV-Headers, SPIRV-Tools and shaderc that way: thirdparty/pcsx2-gs/
shaderc.cmake), fetch each pinned commit / tag with git and pass -DFETCHCONTENT_SOURCE_DIR_KAMITE_<NAME>=<dir>.

## The decomp feed (rung 3+)

Every native has a line in `sources.csv`: where it came from, the decomp's matched C (file, decomp commit, a hash of the
function's C) or `asm` (the disassembly). Natives written from now on come from the decomp's C where it has one; print
the line with `decomp_watch.py <decomp> --record 0x<address>`. The weekly upstream watch runs

    git clone --depth 1 --filter=blob:none --sparse https://github.com/LucasPicoli/god-hand-decomp /tmp/decomp
    git -C /tmp/decomp sparse-checkout set config include src progress
    python3 -I tools/native/decomp_watch.py /tmp/decomp [--update]

(the checkout is input data: its own empty directory, nothing run inside it). "Matched" is the decomp's own count
(compile_config.json carved_funcs less INCLUDE_ASM, = progress/report.json matched_functions; the first line shows
both). It lists asm natives whose function is now matched (REWRITE: from the C, the harness proves it equal), decomp
natives whose C changed since their commit (CHANGED) or whose function the decomp no longer counts as matched
(DROPPED: the native is unchanged, its line is out of date), functions matched since `decomp_rung4.txt`'s commit in the rung-4
subsystems (RUNG4: motion, collision, cloth, effects, as tools/perf/subsystems.py classifies them; `--update` moves the
baseline), and natives missing from `sources.csv` (MANIFEST). `--show 0x<address>` prints one function's C.

## The relaxed bar (render path; K's answer 2 on the method, Nov 21)

`NativeFunction::flags`: `kRenderPath` compares what lasts (RAM outside the dead stack below the entry sp, v0 / v1's low
64 bits, f0, the callee-saved registers, the rest of the context, the cycles); scratch registers and the dead stack are
don't-care (native_function.h lastingContextByte / deadStackByte). `kChargeAtEnd` runs the native without mid-function
checkpoints: native.cpp and the harness set the env's `atEnd`, checkpoints only add up, `finish()` charges the sum once
(runNative); a call the original stopped at its own checkpoint is counted as `interrupted` (the .native.txt's comment
line per function), not compared. shadow_test covers both: relaxed detection cases (scratch / dead stack ignored, s0,
a live result and cycles caught) and twins of seven composites flagged both ways (checkNative + shadowed at a spare
address).

## The texture cache's misses (batches 3-4b, Nov 22)

func_00151398's miss (insert the entry, classify the file with func_00151630, run one of the four upload builders)
reads what it has just written (each queued upload's link reads the last link's writes; the game's pack is relocated in
place), so those natives run on a `Txn` (packet.cpp): reads see the writes made so far, nothing reaches RAM until
`commit()`, a decline midway changes nothing. shadow_test builds real TIM2 / TIM3 / TM / pack files and texture managers
for them (textureFile, textureManager), switches texture_slots per call (its hook is registered through stubs of the
runtime's patch flags), and fills Tim2CalcBufWidth's (0x309C30) jump table and the format tables from the ELF's values. A recorded
footprint past 256 ranges (a TM file of 256 pictures) is skipped, not compared. The cache tables end cleared to -1 down
to their boundary (textureTableEnd), as the game keeps them: the insert writes no new -1, so with a single -1 a second
lookup in one call (func_00148D30's meshes) scanned on into the RAM below and, now and then, past 0 (Nov 27).

## Txn compositions (rung 3 step a, Nov 22)

func_00148BD8 / 00148D30 / 00148690 are bodies on a caller's `Txn` (txnMeshTextures, txnNodeTextures,
txnNodeMaterial) plus thin wrappers that open their own. cModel_setNodeMaterial and ForwardAttackByMode open one Txn
(their 0x10 frame + the deepest callee's window) and run their callee's body inline, one jal charged for it.
cModel_alpha (setNodeMaterial's mode 3) uses divScalar / mulScalar for |tint.w| < 2^126 and declines outside, as
cModel_nodeLayerScreen does. shadow_test sets them up through their callees' setups (the special pass, or the other
path with the node's flag or D_00747AA8 clear, so a random name never reaches the cache).

## func_00154240, a node's lighting block (rung 3 step a, Nov 22)

Unmatched in the decomp (baee8f4): our C++ from the disassembly, its seven callees' bodies inline (the light rows by
four paths: fixed, MulVector, func_002D8008, func_002D7E50 with NormalLightMatrix; the env pass with two capVu0Length;
CopyMatrix; func_002D8070). It writes only the node's 0xD0-byte block and one packet word, so it runs on a `BlockTxn`
(packet.cpp): a snapshot of the block taking the writes, a halfword mask for commit, a quick plainRam answer for RAM
below the I/O range; the general Txn's per-write hashing made it slower than the original (GCC bench 410 vs 232 ns;
BlockTxn: 206 vs 457 ns over 30 setups; callgrind 22.5G vs 41.7G instructions). Its maths: `ExactOps` declines any op
past FLT_MAX - 1 ulp or a divide outside exponents 1-254 (the runtime's ps2ee cases); constants 1.0 / -1.0 go through a
volatile (`registerConstant`), else GCC folds x * 1.0 and a denormal escapes the flush (the first sandbox mismatch).
shadow_test's setup picks the four paths evenly, the env pass half the time (colour w = 1.0), all branches of the
packet tail; 17 planted bugs (one per path / branch, the cycles) all caught.

## tanf, func_0030AA40 and func_0014C7E8 (rung 3 step a, Nov 23)

tanf is the game's fdlibm float code op for op on ExactOps (never the host's tanf); rem_pio2f's medium / huge paths
(|x| past 3pi/4, a FOV of 270 degrees and up) decline. The original runs them on rem_pio2f's tables (two_over_pi
0x45EBD0, npio2_hw, init_jk, PIo2: the ELF's values to 0x45EFCB, a test region since Nov 28; zeros there sent the
original's kernel past its frame to a special address). func_0014C7E8 reads everything first, computes into locals (the
node list into a buffer) and writes at the end; it declines when a write would land on anything it read, on another
write or on the stack window, so the original's order of loads and stores can't show. Its two fixed CameraMatrix results
are constants: `shadow_test camera` prints them from the recompiled function. shadow_test's setups: tanf's argument at
each path's edges (pi/4, 0.6744, near pi/2, 3pi/4, tiny / denormal), the ELF's T table (sometimes wild); the model's
flags (0x2000 / 0x80000 / 0x1000000 each half the time), FOVs (90 exactly, past 270), 1-255 nodes in a shuffled chain,
outputs aliased over an input, unaligned or in the stack window (each declines).

## cModel_Tag_set_rate fused (rung 3 step a's last item, Nov 23)

A model's per-frame tagging with its whole subtree inline (no guest call): the countdowns (ForwardNodeUpdate /
func_00155D60), func_0014C7E8, func_00154240 per node, func_00155BE8, per node the box test (func_001F8DF8),
setNodeMaterial / ForwardAttackByMode, nodeLayerScreen, func_00155AE8 and the queue, func_0014C5A0, and the UV-scroll
pass (PostInc, func_0014B9A0). The callees read what earlier ones wrote, so it runs on a `Journal` (packet.cpp): each
write goes to RAM at once, in the original's order, with its old bytes kept; a decline rolls them back newest first.
Reads need no lookup, and the Txn / BlockTxn bodies run on it unchanged (their bodies are templated on the store:
setNodeMaterialBody, forwardAttackBody, nodeLightingBody; func_0014C7E8 / 0014B9A0 hand their writes to it). no_lod's
hook (km_no_lod, at the entry) is carried inside; getMeshPtr's observers run where each call would have entered it.
Its recorded footprint runs to thousands of ranges: NativeFunction::maxRanges raises the limit for it alone.
shadow_test builds it from the material callee's setup (node 0, the texture manager), func_0014C7E8's (the model, its
camera, its parts; ordinary screen values and the ELF's T table unless wild) and clones of node 0 (the same textures,
each its own flags), with each pass's flags at random. A lesson from it: func_001F8DF8's corners go through the frame's
copy of the world matrix, whose last row's xyz its own corner stores zero (+0x60..+0x6B).

## Rung 4: motion (M1, Nov 25)

src/kamite/native/motion.cpp + motion_core.h (claude/rung4-motion-map.md), switch KAMITE_NATIVE_MOTION; every motion
native kRenderPath | kChargeAtEnd with returns = 0, allowed per batch by `caller_scan.py <ELF> <repo> --rels <God Hand
Extract\dll\debugoptimize> <addr>...` (0 sites reading a scratch register after the call, ELF and the 81 DLLs).
setupMotion gives them angles / orders / aliasing / frames; MtxInitRotVec's jump table (0x41EA00) and Adjust_theta_vec's
table (0x3BF110) are test regions. `<vectors>.motion` (Adjust_theta_vec, MtxInitRotVec, MtxMulRotVec, MtxMulScaleVec,
MtxInverse from the recompiled functions) runs in libvu0_check on SSE / plain C++ / NEON. Batch 2's composites chain
batch 1's bodies in registers (motion.cpp multiplyStep / rotationStep, each step checked as its own native checks it);
func_001501D0's twist path (+0x154 & 0x800): "The twist path" below. checkNative counts a call as interrupted
only when the original's own checkpoint came due (its dueAt-th call), not on any differing pc: a native whose original
restores a frame it overwrote (another ra) is compared and fails (planted: MtxMulScaleVec's out in its frame).
New setups draw from g_rng only for their own functions: a draw for every native shifts all later inputs, and on a
shifted sequence a batch-3 setup drove the recompiled func_00151398 to a special address (the stub's abort, pc 0x1514E0)
in checkInvisible. M2 (batch 3) fuses cModel_calcParts / cModel_calcWorldParts: each callee runs
its own native on a scratch context over a JournalEnv (every access keeps its bytes; a decline puts them back, newest
first; an access in the pass's stack window declines). setupModel lays out a model and up to 8 parts as the game does
(pos = &mtx[12], anchors = &mtxLocal[12], parents earlier parts or the model); a pointer the original follows must lead
to plain RAM in the test (a random one aborts the recompiled run), so a short list ends in address 0, zeroed.

## The twist path (rung 4, Nov 26)

func_001501D0's partFlags 0x800 (the enemies' skeletons; `twist_survey.py` finds the models in a replay's snapshots)
runs in func_001501D0 and both passes. It was proven by shadowing `*_twist` variants (the same bodies) registered after
their checked selves at the same addresses (98add9b): the way to shadow a new path of a live native. native.cpp installs
in registry order, so in a replay the checked native is live and the variant is shadowed over it (its declines run the
recompiled code); one shadow slot per address (a second is left out). shadow_test keeps one slot per address too (the
later registration), and `checkLayered` runs each variant shadowed over its live checked native at a spare address
(whole runs, the relaxed bar; `KM_LAYERED=1 shadow_test <n>` runs those alone). The live native writes no frames, so B
is copied from A after each layered call: a later call with a lower sp would compare the stale dead stack as live RAM.
The twist setups (setupMotion's twistSetup: the join and both passes) add twist parts, angles (setTwistAngle: 0, -0, the
game's values, sinf's edges and past them) and the tables (setTwistTables: the axis 0x3BD8B0, capVu0Cos's 0x3BF140,
both test regions), and now and then the part moved onto the axis (0x3BD800: declined). `<vectors>.twist` (the scaled
path's product + the twist, from the recompiled func_001501D0) runs in libvu0_check.

## M3 batch 1: the Hermite track (rung 4, Nov 26)

func_00158CD0 (the pose's kind-1 interpolator: nearly every animated channel; kind 0, a constant, is the other) with
its half-float unpacks func_00156508 / 00156550 inline and as natives of their own. The pose calls the interpolators
through its table at 0x3BD910 (jalr): `caller_scan.py ... --table 3BD910:f <addr>[:returns]...` walks every jalr of the
functions that load the table (the pose, setMotionInfo, MotionGetParam, func_00139180). setupMotion gives the track real
Hermite tracks when `KM_TRACKS=<file>` names a pool (u32 n, u32 the motion's frames, u32 bytes, the track; written in the
sandbox by `make_tracks.py <out> <em00.dat> <pl00.dat>` from the game's files, never committed), else made-up ones; t at a key's time (the equal path),
between keys, x.5, before / past the ends, specials. An unaligned record or track, or a record in the frame (the saved
registers overwrite it before its offset is read), would make the original follow garbage: not set up. `<vectors>.track`
(trackSample against the recompiled function) runs in libvu0_check.

## M3 batch 2: the root channels' decode (rung 4, Nov 26)

func_00159AD0 (a cursor's value at t: setMotionInfo and the pose, for the motion's root channels at +0x1B4 / +0x1D4 /
+0x1F4), RecDecode_readHeader (start a cursor from a record) and QuantBox_decodeBounds (the bracketing keys' values and
tangents), each running the others and 0x156508 / 0x156550's bodies inline: motion_core.h's RecDecoder over a copy of
the cursor (its 0x20 bytes written once at the end), everything else read in place through a Mem that declines a read
outside plain RAM, on the cursor or in the stack window. In the game's em00 / pl00 the root records are kinds 0 and 1
only; 3 and 5 are set up made-up. setupDecode builds a block (a record at +8, its keys at the offset, after the last
key 0xFF bytes to the block's end, so any walk stops: a walk that never ends would hang the recompiled original) and a
cursor fresh, at a key, kind 0 or garbage; t at a key's time, between keys, x.5, before t0 (the reset), past the end,
specials (any float only when the cursor can't walk). Declines set up: readHeader's record in the stack window or over
the cursor, the keys in the window (0x159DA0 would read its own saves), 0x159DA0's src in its frame. Not set up: t past
0xFF00 frames (the only place a kind-1 walk's 16-bit sum wraps). `<vectors>.decode` (whole calls of func_00159AD0
against the recompiled one: f0 and the cursor after) runs in libvu0_check.

## M4: the pose fused (rung 4, Nov 26)

func_00158328 (an object's motion at +0x428 at the clock +0x430 into its root outputs and every part) runs its whole
subtree inline: the decode (func_00159AD0's native body), the table 0x3BD910's interpolators by the entry the record's
kind reaches (GetField_2 a load, 0x158CD0's and 0x158FC8's cores with the track read in place, 0x158FB8 / 0x159490 a 0,
anything else a decline) and Adjust_theta_vec, on a JournalEnv (writes keep their old bytes; `read()` keeps none). It is
installed under the features' three wrappers (frame_patches, game_options, style_pose): native.cpp's kUnderHooks puts
FunctionHooks' trampoline in its slot at boot (keepUnderHooks), so the wrappers wrap the trampoline and the native sits
behind its observers. func_00158FC8 (kind 3) is a native of its own too. shadow_test's setupPose builds an object, 16
parts (flags, partners +0x14C, anchors +0xD0, cursors) and a block: a real mtb3 block when `KM_BLOCKS=<file>` names a
pool (`make_tracks.py --blocks <out> <em00.dat> <pl00.dat>`, sandbox only), else made-up records and tracks (kinds 0 / 1
/ 3, rarely 2 / 5 / 6; the table's entries swapped now and then). Every cursor a record reaches starts from the
recompiled RecDecode_readHeader, and half the time a recompiled pose at another t walks them first. `<vectors>.kind3`
(kind3Sample against the recompiled func_00158FC8) runs in libvu0_check.

## M5 batch 1: matrix to Euler (rung 4, Nov 26)

func_00147C88 (66 callers: IK and the moves) turns a matrix into Euler angles by its rotation order: MtxGetScaleVec's row
lengths, then per order (its jump table 0x41EA20: a patched entry declines) two capVu0Atan2 and one asin clamped at +-1
(c.le.s) through the libm wrapper func_003A1B78, whose __ieee754_asinf and bit-by-bit __ieee754_sqrtf run as the decomp's
C on Exact (the DOMAIN path, |x| > 1, declines; _LIB_VERSION 0x45F024 read in place). capVu0Atan2, capVu0Acos, the
wrapper and MtxGetScaleVec are natives of their own too. shadow_test's setupEuler: TRS matrices, signed axis permutations
(the clamps at exactly +-1, atan2's 1e-5 paths), zero rows, wild words; orders 0-5 and past them; out on the matrix;
_LIB_VERSION 1 / -1 / 0 / 2; the scalar helpers' branch edges (edgeValue). The wrapper's DOMAIN path calls the soft-double
helpers (fptodp, dptofp, matherr, ...): in the build lines as callees. `<vectors>.euler` / `.asinf` run in libvu0_check.

## M5 batch 2: the IK leaves (rung 4, Nov 27)

capVu0ApplyMatrixXYZ (rows 0-2 of a matrix by v.xyz, every lane), Quat_rotatePoint (q (p, 0) conj(q) in the asm's FPU
order; v0 = out), func_0015ABA0 (a basis with z row b, x / y rows from b x a normalized by capVu0Length's root, into
func_0015A190's quaternion) and cModel_aimIkPart (IK_InverseKinematics' aim of a limb part: its world, its position
moved to the target, its local from the parent's inverse, the child's world by func_001501D0's native, on a JournalEnv:
each step reads what the earlier ones wrote). shadow_test's setupIk: TRS matrices, unit / scaled / edge quaternions,
parallel and zero directions (the lengths' 0 path), out on an input, inputs in the frame or a word off (declined);
aimIkPart on setupModel's model and parts (a part and its child, the position pointer sometimes the child's anchor or the
part's local translation, the target on the part's own words). `<vectors>.aim` (applyXyz, quatRotatePoint, lookQuat and
sceVu0InversMatrix's inversRigid against the recompiled functions) runs in libvu0_check.

## M5 batch 3: IK's two-bone solve (rung 4, Nov 27)

func_00153158 (IK_InverseKinematics' one site) fused: the reach |A - C| (capVu0LengthSq, sqrt.s), the law of cosines
against the bone lengths (A / B +0x158) and two capVu0Acos when bent, the bend axis (Quat_rotatePoint of (1, 0, 0) by A
+0x160, ApplyMatrixXYZ by A's rows, capVu0Length's normalize), the reach direction, func_0015ABA0's basis, two
quaternion products with SetRotationAxis, MtxInitRotQuaternion into A's and B's world matrices (A's position put back
between them) and sceVu0ApplyMatrix for B's position, on a JournalEnv. The debug bit 0x747A2C & 1 declines (the debug
draws Circle_line2 / drawArrow are empty stubs: callees in the build lines). shadow_test's setupIkSolve: three parts as
the game lays them out; C's reach 0 (declined), inside the fold, at |la - lb|, just under / exactly la + lb (an axis
reach whose root comes back exact), past it, mostly in between; A's rows zero; A's matrix over capVu0Cos's table;
pointers a word off, in the window or the frame copy (declined); B's anchor / out on A's rows, B = A, C = B; unaligned
parts. `<vectors>.ik` (whole calls in the standard layout, with the native's own decision in w[50]) runs in
libvu0_check.

## Rung 4: collision C1, the probes' leaves (Nov 27)

src/kamite/native/collision.cpp + collision_core.h (claude/rung4-collision-map.md), switch KAMITE_NATIVE_COLLISION; every
collision native kRenderPath | kChargeAtEnd as motion's, allowed by caller_scan.py (ELF + the 81 DLLs). C1: func_00133948
(vmini / vmax in place), func_00133408 (box overlap), func_00135EC8 (a segment against a plane), func_001361A0 (a point in
a quad), HitProbe_probeHitPoint (the two inline); sceVu0InnerProduct is libvu0.cpp's (the whole context: a caller reads
f6 after it). shadow_test's setupCollision: quads on axis-aligned and sloped planes (either winding, skewed, bent, a zero
edge), points inside / outside / on an edge / on a vertex / just outside (the 1e-6 tolerance), segments crossing,
stopping short, starting or ending on the plane (t = 0 / 1), parallel, reversed, zero-length; touching boxes, -0 / +0 and
denormals for the compares; pointers unaligned (lqc2 masks them), in the frames' window, out 0 / over an input / unaligned.
Its `g_collPlants` notes what each setup planted for a decline probe (a /tmp copy whose declines record their line).
`<vectors>.coll` (whole calls in the standard layout with the native's own decision in w[1]) runs in libvu0_check.

## Rung 4: collision C2, the grid (Nov 27)

func_0012F288 (the query box and its cell range), func_0012F4C8 / func_0012F600 (the seen bits over a cell range / one
cell), func_0012F750 (one polygon of a ChkLine query: the facing test, its box, 0x136458 or HitProbe) and the triangle
path func_00136458 / func_00136030 (claude/rung4-collision-map.md "C2"). The grid functions are collision_core.h bodies
templated on a guest memory (collision.cpp's GridMem: each access in the asm's order through the env; one misaligned,
outside plain RAM or in the frames' window declines; each write keeps its old bytes and a decline puts them back), so
they follow the original through aliasing; their callees run inline with their natives' checks. shadow_test's
setupGrid lays a room out at 0x40000 (the scroll, then its tables at the game's low address bits): a real one when
`KM_COLL=<file>` names a pool (the scroll D_005CAE50 and its tables copied out of the cases' guest RAM by a sandbox
script, never committed: u32 'COLL', u32 regions, then per region u32 kind, u32 address, u32 size, the bytes), three
times in four, else a made-up one (a small grid, quads and triangles on planes, degenerate ones, the game's normals,
cells listing the polygons their boxes touch). Each setup records its plants in g_collPlants (the decline probe's
ledger) and never lets an original walk past the tables (0x12F4C8's y1 / z1 registers are compared raw every turn:
only x0 / x1 / y0 / z0 get odd upper words). `<vectors>.grid` (whole calls in the standard layout: a made-up room, the
image before and after the recompiled function, the native's own decision) runs in libvu0_check through the same
bodies on the image. Every byte an original reads must lie in kRegions: outside them the two RAMs can differ
once other natives have run (a 0x12F750 setup that followed a polygon past its table read vertices past 1 MB: one
mismatch in the full run, none in KM_ONLY runs; Nov 28). The same for a polygon table misaligned (a garbage group id, a triangle's
0xFFFF as a vertex id): no longer a 0x12F750 plant (the C4 chat's full run, the nested check; `KM_FOREIGN` in a probe
copy, the RAM outside kRegions different in A and B, shows it in nested checks within a few thousand calls).

## Rung 4: collision C3, the solids and the query (Nov 28)

func_00130700 (the solids of the scroll's list +0x190: a board's face, a box's six, each with a facing test, HitProbe, the
hit list, the solids' outputs with a box's id searched first, a strictly closer hit's normal from the solid's corners) and
func_0012ED60 fused (a line query: the copies, dir through the thunk + capVu0Length, the query state, 0x12F288, 0x12F4C8,
the cells' polygons through 0x12F750, then 0x130700, the outputs; claude/rung4-collision-map.md "C3"). Both are
collision_core.h bodies on GridMem (solidsTest, queryTest) with every callee inline as its native's body. shadow_test's
setupSolids takes setupGrid's room and puts its solids right after the tables: the case's own (KM_COLL pools hold the
chain as kinds 9+ in chain order: boxes, 2-3 a room) three times in four when the room has some, plus made-up ones
(boxes of eight corners turned by a yaw or any turn, flat or with squares that underflow; boards from collQuad, either
winding, collinear now and then; inactive ones, other types, word-aligned ones; owners shared or 0), sometimes a row of
them along the segment (the solids' list fills, a box's id is searched past its first entry). The corner tables
0x41D630 / 0x41D640 are a test region, the ELF's values or now and then other corners. Segments aim at a solid's face
(its corners in the table's order), at a polygon (0x12ED60) or anywhere; the plants (an output in the window below the
live frames, misaligned, a zero edge, a corner or a vertex on the segment's line) go in g_collPlants. 0x12ED60's stack
arguments sit at the entry sp (the caller's frame). `<vectors>.solid` (whole calls in the standard layout: the room, its
solids, the outputs, then the stack 0x400 + the window past them; the image and the corner tables; the native's own
decision in w[1]) runs in libvu0_check through the same bodies.

## Rung 4: collision C4, ChkLine (Nov 28)

ChkLine 0x131E10 fused (claude/rung4-collision-map.md "C4"): the line query on D_005CAE50, whole (one func_0012ED60) or
stepped (the caller's byte +0x20: capVu0Length and the thunk, then segments of 8 / len of the line overlapping by 1% of
a step, each a func_0012ED60 query, until a hit or the segment that ends at 1). collision_core.h's chkLineTest on
GridMem runs 0x12ED60's body (queryBody) per segment with the arguments ChkLine keeps in its own frame passed as values
(QueryArgs: the segment's words, the outgoing stack words, the stepped byte; queryTest is 0x12ED60's own reads); the
schedule's FPU ops are chkLineStep / chkLineNext, which the setups use too. 4,096 segments at most (a 32 km line; past it
a decline: near 65,536 the count jumps by ~60 a length ulp, near 4,096 each count is reachable). shadow_test's
setupSolids takes ChkLine (the scroll moved to D_005CAE50, kRegions has it) with ChkLine's arguments (the caller's stack:
outCount, the solids' outputs, byte +0x20 stepped) and, stepped, the schedule's edges (chkSegment): zero lengths and
squares that underflow, lengths at and around each segment count's boundary (len 8 = the cap), hits in two segments'
overlap (aimed back from a face or polygon: at a segment's end, the next one's start, between), room-scale lines, the
bound (4,096 compared, 4,097 declined) on a line that misses the grid, outputs over what ChkLine re-reads per segment (the
caller's words, start). A stepped line the original would not end (a garbage or wild length) is set up only with a
checkpoint due (the original stops there); a stepped start / end in the window goes below ChkLine's own frame (its
prologue's saves would be the original's input). `<vectors>.chk` (whole calls in setupSolids' standard layout: the
room's image, the scroll's 0x1A0 bytes, the corner tables; the native's own decision in w[1]) runs in libvu0_check
through chkLineTest.
`KM_CHK_FRAME=1` (Nov 29): live ChkLine writes its dead frame as the original (chkLineWriteFrame: without it room
loads 30's chains moved, a later read of that stack); the harness compares [sp - 0x180, sp) byte for byte on every
accepted, uninterrupted call (100k: 65,223, 0 differ). F - 0x10 (the thunk's saved ra) only by the asm: here the
recompiled 0x12ED60's sq s0 lands on it, live C3's native writes no frame.

## IK fused: IK_InverseKinematics (rung 4, Nov 29)

IK_InverseKinematics 0x152A20 fused (claude/rung4-motion-map.md "IK fused"): the walk over the parts, per limb the target,
the ground ray (ChkLine inline as its native's body, chkLineRun in collision_mem.h, shared with collision.cpp), the hard or
smoothed ground step and the hit's lift (motion_core.h ikRayStart / ikRayEnd / ikGroundStep / ikGroundTarget / ikHitPoint
/ ikHitLift), then cModel_aimIkPart or MulMatrix + InversMatrix + MulMatrix, func_00153158, each bone's local from its
world (InversMatrix, MulMatrix, the anchor put back, 0x147C88, cParts_calcLocal), C's aim, the toe's calcLocal and
func_001501D0, all on one JournalEnv over the 0x550 below IK's frame. **The frame:** IK's own 0x1B0 frame is written in
place through the journal, every store the original makes there in the asm's order (the saves, the locals, the outgoing
words); each ray's ChkLine frame as ChkLine's native writes it (chkLineWriteFrame), after the commit. shadow_test's
setupIkFull: a model and its parts from `KM_IK=<file>` (a sandbox pool of the cases' models, never committed: u32 'IKMD',
u32 regions, then u32 kind (0 the model 0x4A0, 1 a part 0x230, 2 a pointer's target, 3 its case's room index in KM_COLL),
u32 address, u32 size, the bytes) three times in four, laid out at 0x20000 with their pointers moved, over their own
case's room; else made up (1-2 limbs among other parts). Plants in g_ikPlants (the decline probe's ledger). Every accepted,
uninterrupted call also checks its frame: [sp - 0x1B0, sp) byte for byte against the recompiled function, and all of the
test RAM, every dead-stack byte included, against the recompiled function run with its callees' checked natives (as in
play). The debug draws (drawLocator, drawArrow3D: real drawing) are returns in the harness (the native declines the debug
bit). `<vectors>.ikg` (whole calls up to the solve in the standard layout: the ray's ends, ChkLine on the room's image,
the ground step and the lift, against the recompiled function's F +0xA4 / +0xB4 / +0x84 and A +0x1B0) runs in
libvu0_check.

## C5: the floor func_001329C0 (rung 4, Nov 30)

func_001329C0 fused (claude/rung4-collision-map.md "C5"): the floor check of an object. collision_core.h's floorBody: the
ground move (*(obj +0xF0) - obj +0x490) in the ground plane, its length (capVu0LengthSq, the R5900's sqrt.s: an
exponent-0 input gives +0; the sqrtf after it never runs), dir by the thunk; 1.5 m and up a func_0012ED60 query (stepped
byte 1, queryTest) every 1.5 m from posA (4,096 at most: past it a decline), the ray's top following the floor (a hit's y
+ 1); then ChkLine (chkLineTest) from 1 m over the position to range below it. One GridMem over the callees' window
[F - 0x550, F): the floor's own 0x170 frame is written in place through it, every load and store in the asm's order; after
the commit (RealEnv) the thunk's saved ra (F - 0x10) and ChkLine's frame (chkLineWriteFrame, with the registers the floor
gives ChkLine), as their natives write them in play. shadow_test's setupFloor: a game object from `KM_WALL=<file>` (a
sandbox pool of the cases' objects, never committed: u32 'WALL', u32 regions, then u32 kind (0 the object 0x5B0, 3 its
case's room index in KM_COLL), u32 address, u32 size, the bytes) over its own case's room three times in four, else a
made-up one on a point of the room (the scroll at D_005CAE50, the solids as setupSolids'); the frame's move (none, short,
exactly 1.5 m and a few ulps either side, a step count's edges, room scale, the native's bound: 4,096 steps compared,
4,097 declined, underflowing squares, posA over another point of the room), the range (20 / 10, 0, negative, tiny,
1e4 / 4e4, wild), the outputs (0, the caller's block, obj + 0x480, over the floor's own frame slots: compared exactly,
misaligned, below the live frames in the window), the object misaligned, its pos pointer misaligned / in the window / on
a frame slot, wild words; an original that may not end (a wild ray or ground move) only with a checkpoint due. Plants in
g_collPlants (+ kFloorPlantSteps). Every accepted, uninterrupted call checks the floor's frame [sp - 0x170, sp) byte for
byte against the recompiled function, and all of the test RAM, every dead-stack byte included, against the recompiled
function run with its callees' checked natives (IK's check). `<vectors>.flr` (whole calls in setupFloor's standard
layout: the room's tables, its solids, the object, the outputs, the stack; the native's own decision in w[1]) runs in
libvu0_check through floorBody on the image (the window below the floor's frame not compared). `KM_FLOOR_TRACE=1` prints
one line per setup (the move, the plant, the range, the ground length, the checkpoint due): a slow or hung original shows
which. The C5 full run found an older setup: setupGrid's func_0012F600 misaligned-cell pick left the words after the
moved cell unset, so the original read past kRegions (invisibility: "the shadow harness changed the call's outcome");
fixed (the cell's words follow it; its 100k numbers unchanged).

## C5 W1: the sphere leaves and the VU leaves (rung 4, Nov 30)

The first round of ChkCollScrWall's tree (claude/rung4-collision-map.md "C5", "C5: grilled"). collision_core.h's
closestBody (func_00135348: the closest point of a triangle to a point, by regions; InnerProduct / OuterProduct inline
with their natives' checks), sphereTriangleBody (SphereTriangle: the centroid bound, then 0x135348 inline) and
sphereSquareBody (SphereSquare: 0x135348 twice inline, the nearer point), each a native of its own (collision.cpp's
sphereNative) on one GridMem with window 0: every frame byte, the callees' included, written in the asm's order (the
saved registers whole, as their 64-bit moves leave them); the epilogues reload the saved registers from the frames (an
out in a frame changes them, as in the original; a reloaded ra that is not the entry's declines; a vertex's region
reloads s0 in its branch's delay slot, before out). libvu0.cpp: capVu0LengthSq, sceVu0SubVector and sceVu0DivVector, the
whole context (DivVector: an ordinary divisor in [2^-63, 2^64), else a decline). shadow_test's setupSphere: a collQuad
polygon (three of its vertices or the four), a centre in every region of the test, on a vertex / an edge / the plane or
off it, far; radii as the sites pass, 0, negative, wild; out 0, the native's own slot, aliasing an input, in the frames'
window; inputs in the window, misaligned, word- but not quadword-aligned, repeated / collinear vertices, vf6.w exponent
255, a pointer register not sign-extended. setupVuLeaves: DivVector's divisor (lengths, 0, denormal, either side of
2^-63 / 2^64, wild) and the ledger for the three. Every accepted, uninterrupted sphere call checks its whole window [sp
- window, sp) (0x1A0 / 0x230 / 0x240) byte for byte against the recompiled function and all of the test RAM against the
recompiled function with its callees' checked natives. `<vectors>.sph` (the sphere leaves in setupSphere's standard
layout) and `<vectors>.vul` (the VU leaves) run in libvu0_check.

## C5 W2: the push, the solids and the wall query (rung 4, Dec 1)

The second round of ChkCollScrWall's tree (claude/rung4-collision-map.md "C5", "C5: grilled"). collision_core.h's
pushPolygonBody (func_0012FC20: one polygon against the scroll's sphere: its box, the cells by gridRange and the
re-clear when the range moved, 0x133408; the normal and the vertex directions by OuterProduct / Normalize / the thunk +
capVu0Length / InnerProduct; SphereTriangle / SphereSquare as W1's bodies with their frames; the push by SubVector /
ScaleVector / sqrt.s / DivVector, the result list), solidsBody (func_001311A0: the solids' boards and boxes by the
corner tables, SphereSquare, the push, the owner list +0x34 / +0x54) and wallQueryBody (func_001321D8: the sphere's box
and cells, the clear, per cell and class 0x12FC20 inline, then 0x1311A0 inline, the outputs; its debug circle declines),
each a native of its own (collision.cpp's wallNative) on one GridMem with window 0, as W1's: every frame byte, the
callees' included, in the asm's order; the saved registers tracked through every move the asm makes to them, so a
callee's saves see what the original's would; the epilogues reload them. shadow_test's setupWall: the room and solids as
setupFloor's (a KM_WALL object's own case's room three times in four), the solids' owner lists, a centre off a
polygon (along its normal by up to 1.5 radii), on a solid or a point of the room, radii as the sites pass and at the
limits; 0x1321D8 with ChkCollScrWall's arguments mostly (mask 1, capacity 0, outCount 0, the centre in its frame), the
rest varied (the centre the scroll's +0x100 / +0x120, out 0 / +0x120 / in its frame / misaligned, the list and the count
in its frame, the scroll's data word 0, the debug word); 0x12FC20 / 0x1311A0 alone with the scroll's sphere state as
0x1321D8 leaves it (the range words the sphere box's cells or a neighbour). Every accepted, uninterrupted call checks its
own frame (0x1E0 / 0x180 / 0xF0) byte for byte against the recompiled function and all of the test RAM against the
recompiled function with its callees' checked natives; "pushes" counts the calls that set the hit byte.
`<vectors>.wal` (setupWall's standard layout) runs in libvu0_check.

## Rung 4 cloth K1: the cloth step's helpers and leaves (Dec 1)

claude/rung4-cloth-map.md (the tech deck) has the maps. cloth.cpp (switch KAMITE_NATIVE_CLOTH) + cloth_core.h: the float
ops are the recompiled code's own (FPU_*_S, ps2FpuDivide / Sqrt, PS2_V*, ps2VuSqrt / Divide) on opaque() operands (a
volatile copy: GCC folds x + -0.0 and the like, which the game thread's DAZ does not), so no native declines on a float.
Adjust_theta, capVu0Sin (whole context), strcmp (kChargeAtEnd), func_0015AF30, func_00107C68, func_00107360,
func_00106218, func_001067B8 and func_00106BF8 (kRenderPath | kChargeAtEnd; ELF + 81 DLLs: 0 call sites read a scratch
register after them). The fused ones run on images of their frames (and 0x106218 of each record of the volume list
0x461600) copied back whole: every byte of their own frame and of their callees' dead frames as the original leaves it
(0x15AF30's 0xE0 frame under 0x1067B8 / 0x106BF8, capVu0Acos's and the thunk's ra). Everything is read before anything
is written; a read the original would make after one of its own writes to the same bytes declines up front.
func_00106BF8's tangent case (the libm asinf chain) declines up front, the whole call (K, Dec 1).

shadow_test: setupClothLeaves, setupStrcmp, setupRotDir, setupNodePose (setupClothFixture), setupSegment, setupVolumes,
setupBend (0x1067B8 and 0x106BF8); each accepted, uninterrupted call checks its own frame byte for byte against the
recompiled function and all of the test RAM against the recompiled function with its callees' checked natives.
`KM_CLOTH=<file>`: a sandbox pool of the cases' cloths (never committed: 'CLTL' u32 count + the volume list's 0xC0-byte
records as the game left them; 'CLTC' u32 bound, f32 scale, bound x (a part's +0x80 matrix, *(its +0xF0)), u32 descs +
0x30 each, u32 nodes + (u32 parent index, the node's +0x40 quadword) each), used three times in four: a real link (a node
and its parent) moved next to one of a real list's spheres, a real cloth's descriptions over its own parts' matrices. A
declined call on real data with nothing planted counts as unexplained (g_clothPlants / g_clothReal; the line comes from a
sandbox probe copy of cloth.cpp). `<vectors>.clo`: cloth_core.h's pieces against the recompiled leaves (capVu0Atan2 /
Acos, MtxInverse, OuterProduct, ApplyMatrix, capVu0Length / LengthSq, Adjust_theta, capVu0Sin), then whole segmentBody /
volumeEntry runs for another compiler's build to reproduce.

The effects' billboard and trail writers, func_002FEC38 and func_002EC398 (the effects rung), are not in the call loop either: `fx <rounds>
<case>.<rate>.snap.bin ...` (K's replays' RAM snapshots, never committed) draws every live particle of every snapshot by the
recompiled function on RAM A and by the native on RAM B: round 0 as the game has them, the others with their fields changed
at random; every call's context and cycles, all 32 MB after each round (KM_FX_EACH=1: after each call). Each drawn
particle's record also goes through effect_draws.cpp (made by the native, or read from the original's packet at its queue
call), and what it would send to the GS must be the packet's own register writes; so for the writers that stay recompiled
(esp01 / 03 / 08 / 22 / 37). tools/native/fx_cases.inc.

The 2D's quad writer, Gp_draw_polyFT4 (the 2D / HUD rung), has a mode of its own too: `hud <calls> <case>.<rate>.snap.bin ...`
calls it with the textures the snapshots hold and random points, attributes and lists, the recompiled function on RAM A,
the native on RAM B. tools/native/hud_cases.inc.

The cloth step itself, func_00104010 (rung 4 K2), is not in the call loop: its setups are whole guest RAMs. `k2
[sequences] [steps]` with `KM_K2=<dir>` (a sandbox's step_cases.py output, never committed: NN.ram, a case's 32 MB of
guest RAM, and NN.cloths, "self work model layout" per candidate cloth found by the step's callers' layouts) steps each
cloth from its case's state: per step a random pace (30 / 60 even / 60 odd), sp and callee-saved registers; on two
sequences in three (wild) the nodes, the twister's index, the descriptions' alignment, the flags' path bits and (one in
five) the model's alignment are nudged first. Each step runs the native (ShadowEnv, RealEnv one time in eight) on RAM B,
the recompiled step with ChkLine's native only on RAM A, and the recompiled step with every checked callee native (as
in play) on RAM D: B against A whole RAM, context and cycles; D against B outside the dead stack. `KM_K2_CLOTHS=1` adds a
line per cloth on its case's own data (steps run, the decline's line, the ns per step); KM_K2_PLAYONLY / PLAYEXCEPT
=<address> narrow the as-in-play run's natives (a bisection aid). The audit build (-DKAMITE_STEP_AUDIT, with
kmStepAuditMiss) checks every access of the generated body against stepCheck's inventory. -DKAMITE_STEP_NO_K1 runs every
K1 callee through its generated fallback. cloth_step_gen.inc is generated (the sandbox's step_gen.py from the recompiled
functions); a change to the step's asm or its hooks means regenerating it.

## The sweep (1): the dead-frames fill (Dec 2)

`KAMITE_NATIVE_FILL=<names, 0x addresses, subsystems, all>` (dev builds; claude/sweep-map.md (1)): before a listed live
native runs, [sp - reach, sp) (dead_frames.h kReach: its original's reach over its static call tree, from the ELF;
clamped to the guest thread's stack) gets tags 0xC4E5_ssaa (s = its slot, a = the word's address >> 2); what it writes
as the original overwrites them, a decline puts the bytes back. kKeep: words a native reads before writing them, as its
original does (IK's frame +0x70 / +0x90 quadwords), and the cloth step, are not filled. A replay that moves then shows a
read of a byte a native leaves unwritten (the sandbox's fill_read.py sorts the snapshot words: a tag at its own address,
a copied tag, anything else). Boot lines `[native] fill: slot N ...`; at exit the counts.

## The sweep (2): the lean memory layer (Dec 2-3)

src/kamite/native/undo_log.h: one undo log per thread, allocated once (262,144 entries, 4 MB), shared by GridMem
(collision_mem.h), JournalEnv (motion.cpp) and Journal (packet.cpp), which keep only their busy flags. A write saves its
old bytes (an entry and one copy; the common sizes as fixed-size copies); a decline rolls back to the layer's mark,
newest first, through the env's raw RAM (JournalEnv::rawAt: a rollback inside a logging env never logs); the log empties
when the outermost layer closes; a full log declines the native. GridMem's where() takes Journal::span's fast plain-RAM
path. K's A/B (Dec 3): the layers' share of the host thread 0.40% -> 0.19%; in play the log peaks at 5,645 entries.

## The sweep (3): the cheaper MSVC opaque() (Dec 3)

cloth_core.h opaque() on MSVC: an AND with g_opaqueMask (all ones, read at startup through a volatile: no optimizer,
LTCG included, knows it) instead of a volatile copy; bitwise, so the bits (denormals, NaNs) pass unchanged and nothing
folds. GCC / clang keep the empty asm. Sandbox: -DKAMITE_OPAQUE_MASK builds the MSVC path with GCC,
-DKAMITE_OPAQUE_VOLATILE the old one. K's A/B (Dec 3): no measurable difference (busy 19.35% vs 19.44%; the
cloth step ~0.08% of the host thread either way).


## Native 60 FPS: the game natives (src/kamite/game; claude/native-60-plan.md, Dec 5)

Readable C++ from the decomp's C, the frame rate read from one module (src/kamite/game/frame_rate.h: k, tick). Fields go
through views generated from the decomp's headers (src/kamite/game/view/, records listed in views.txt):

    python3 -I tools/native/views.py /tmp/decomp     # needs clang; regenerate at each decomp name import

It compiles every decomp header alone (mipsel layout, the EE's 64-bit long; the decomp's own layout checks must pass) and
writes each listed record's named fields; unkNNN spans stay out (a native reads them raw, with a comment). The views read
and write through the native's env (src/kamite/game/view/view.h), so RealEnv and ShadowEnv both work. Game natives
register from their own files (one registration line in native.cpp per file); decomp_watch.py reads their names there.

shadow_test: the om_modes natives (the breakables' mode 1, game/objects/om_modes.cpp) get setupOmModes: the object in
kRegions with its phase and +0x654 timer, the frame counter on the module's grid, and one of three regimes per call (30
FPS with the fps60 patches off, 60 FPS first half, 60 FPS second half: the recompiled function runs its
km_fps60_countdown_self hook, frame_patches.cpp's rule). Planted bugs it catches (Dec 5): stepping on second halves, a
missing back-edge charge, a missing store.

The effects' move pass (game/effects/EspAnim.cpp, Dec 6): setupEsp in esp_move_test.inc, the original's whole tree recompiled.
KM_ESP=<esp.pool> (the kit's scripts/esp_pool.py: the cases' live particles); KM_ESP_PURE=1: those particles as they are (a
decline there with ordinary values is a real one).
The emitters (espEmitter.cpp, fibers): setupEmitter in esp_emitter_test.inc; KM_EMIT=<em.pool> (scripts/em_pool.py).
The effects' 60 FPS rules (kRateFix): esp_rate_test.inc. The classes' own steps (esp_steps.cpp, fibers): esp_steps_test.inc.
