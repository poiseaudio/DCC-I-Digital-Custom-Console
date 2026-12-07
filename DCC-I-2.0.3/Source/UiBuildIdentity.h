#pragma once
// Retained bytes identify compiled UI translation units without depending on
// localized labels, short IDs, string pooling or optimizer choices.
#ifndef DCCI_UI_BUILD_HASH
 #error DCCI_UI_BUILD_HASH must be supplied by the DCC-I CMake configuration
#endif
#if defined(__APPLE__)
 #define DCCI_UI_RETAIN __attribute__((used))
#elif defined(__has_attribute)
 #if __has_attribute(retain)
  #define DCCI_UI_RETAIN __attribute__((used, retain))
 #else
  #define DCCI_UI_RETAIN __attribute__((used))
 #endif
#else
 #define DCCI_UI_RETAIN
#endif
#define DCCI_UI_BUILD_IDENTITY(unit) \
    namespace { DCCI_UI_RETAIN const char dcciUiIdentity_##unit[] = "dcci-ui-v1:" #unit ":" DCCI_UI_BUILD_HASH; }
