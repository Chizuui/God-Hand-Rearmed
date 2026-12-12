// halved_rate_census.py --inc: the stores to +0x5A8 the halved-rate record notes (game/halved_rate.h), sorted by
// address: {site, the object's register, the value's FPR, kind (0 GetSpeedRate, 1 a copy of the source register's
// object, 2 the same or GetSpeedRate when it is 0, 3 anything else), the source register}
constexpr HalvedStoreSite kHalvedStoreSites[] = {
    {0x1A5574u, 17, 0, 0, 0}, // func_001A5540
    {0x1AA1FCu, 17, 0, 0, 0}, // func_001AA188
    {0x1ADC88u, 16, 0, 0, 0}, // EmPhaseScroll_update
    {0x1AEE68u, 16, 0, 0, 0}, // UpdatePhaseWithScroll
    {0x1AF0C4u, 17, 0, 0, 0}, // func_001AF098
    {0x1B0FCCu, 16, 0, 0, 0}, // ModeDispatch_tickWithHitStop
    {0x1B837Cu, 16, 1, 0, 0}, // func_001B8338
    {0x1B9358u, 16, 0, 0, 0}, // EmPhaseCollOff_update
    {0x1C80C4u, 16, 0, 1, 2}, // func_001C8020
    {0x1C98E8u, 16, 2, 0, 0}, // func_001C9860
    {0x1CB05Cu, 16, 0, 2, 2}, // func_001CB030
    {0x1CB42Cu, 16, 0, 2, 2}, // func_001CB400
    {0x1CB850u, 16, 0, 0, 0}, // func_001CB828
    {0x1CB8E8u, 16, 0, 0, 0}, // func_001CB8C0
    {0x1CB9B8u, 16, 0, 0, 0}, // func_001CB990
    {0x1CEF54u, 16, 21, 0, 0}, // func_001CEF28
    {0x27BBC4u, 17, 0, 2, 19}, // func_0027BB78
    {0x27E0F0u, 16, 0, 0, 0}, // EmPhase_updateNearPlayer
    {0x27F1F4u, 16, 0, 0, 0}, // func_0027F1B0
    {0x280904u, 16, 0, 1, 2}, // func_002808D8
    {0x2819ACu, 16, 0, 0, 0}, // func_00281968
    {0x282BDCu, 16, 0, 1, 2}, // func_00282BB0
    {0x2A7398u, 16, 0, 3, 0}, // cGameObj
    {0x2A7430u, 4, 0, 3, 0}, // func_002A73F0
};
