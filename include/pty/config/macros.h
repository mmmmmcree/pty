#pragma once

#if defined(LCF_PTY_BUILDING_MODULE)
    #define LCF_PTY_EXPORT export
#else
    #define LCF_PTY_EXPORT
#endif
