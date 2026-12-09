// Every node of vehicle argv[1] (default 8): index, rest position in the car's frame, mass, and
// whether it's a body node; for diffing two builds (e.g. with CZ_NO_CG_RESTORE=1).
#define private public
#include "../../../tests/harness.h"
#undef private
#include "../../../src/vehicles.h"
#include <cstdio>
#include <cstdlib>
int main(int argc, char** argv) {
    const int v = argc > 1 ? atoi(argv[1]) : 8;
    Sim sim;
    Ctx ctx(sim);
    Car& c = ctx.add(vehicleCatalog()[v], 0, -50, 0);
    for (size_t i = 0; i < c.nodes.size(); i++)
        std::printf("%4zu %+.3f %+.3f %+.3f %8.3f %d\n", i, c.restLocal[i].x, c.restLocal[i].y, c.restLocal[i].z, c.nodes[i].m, (int)i < c.bodyNodes);
}
