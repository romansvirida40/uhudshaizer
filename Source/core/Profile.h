#pragma once
#include <JuceHeader.h>

// Optional timing of message-thread work (compiled in only for the test build, UHUD_PROFILE=1).
namespace uhud::prof
{
   #if UHUD_PROFILE
    inline double slots[16] {};
    inline int calls[16] {};
    struct Scope
    {
        int i; double t0 = juce::Time::getMillisecondCounterHiRes();
        explicit Scope (int index) : i (index) {}
        ~Scope() { slots[i] += juce::Time::getMillisecondCounterHiRes() - t0; ++calls[i]; }
    };
    #define UHUD_PROF(i) uhud::prof::Scope uhudProfScope##__LINE__ (i)
   #else
    #define UHUD_PROF(i)
   #endif
}
