#pragma once
// Deltas for operations routed through xrMemory after diagnostic activation.
// Signed counters allow a block created before the start to be freed later.
struct GammaHeapTotals {
    long long bytes[3]{};
    long long blocks=0;
    unsigned long long allocated=0,freed=0,resized=0,failed=0;
};
XRCORE_API GammaHeapTotals GammaReadHeap();
XRCORE_API bool GammaHeapBoundary(unsigned closed,unsigned total);
