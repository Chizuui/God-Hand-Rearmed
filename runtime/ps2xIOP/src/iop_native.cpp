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
