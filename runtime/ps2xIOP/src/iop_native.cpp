#include "ps2x/iop/iop_native.h"

namespace ps2x::iop
{
    namespace
    {
        std::vector<NativeModule> &registry()
        {
            static std::vector<NativeModule> modules;
            return modules;
        }
        SifDmaObserver g_sifDmaObserver = nullptr; // set before the guest boots (the shadow's switch)
    }

    void setSifDmaObserver(SifDmaObserver observer)
    {
        g_sifDmaObserver = observer;
    }

    SifDmaObserver sifDmaObserver()
    {
        return g_sifDmaObserver;
    }

    void registerNativeModule(NativeModule module)
    {
        registry().push_back(std::move(module));
    }

    const std::vector<NativeModule> &nativeModules()
    {
        return registry();
    }
}
