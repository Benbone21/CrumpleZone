// Which body nodes each wheel's suspension bolts to (spring top, arm pivots, bump stop, tie rod),
// with their rest positions and masses: vehicle argv[1] (default 8).
#define private public
#include "../../../tests/harness.h"
#undef private
#include "../../../src/vehicles.h"
#include <cstdio>
#include <cstdlib>
#include <set>
int main(int argc, char** argv) {
    const int v = argc > 1 ? atoi(argv[1]) : 8;
    Sim sim;
    Ctx ctx(sim);
    Car& c = ctx.add(vehicleCatalog()[v], 0, -50, 0);
    for (const Wheel& w : c.wheels) {
        std::set<int> as(w.assembly.begin(), w.assembly.end());
        std::set<int> body;
        for (const Beam& b : c.beams) {
            const bool ia = as.count(b.a), ib = as.count(b.b);
            if (ia == ib) continue;
            body.insert(ia ? b.b : b.a);
        }
        std::printf("%s %s: assembly %zu nodes;", w.front ? "front" : "rear", w.left ? "left" : "right", w.assembly.size());
        for (int n : body) std::printf(" %d(%+.2f,%+.2f,%+.2f %.1fkg)", n, c.restLocal[n].x, c.restLocal[n].y, c.restLocal[n].z, c.nodes[n].m);
        std::printf("\n");
    }
    int n0 = c.bodyNodes;
    double em = 0;
    for (size_t i = n0; i < c.nodes.size(); i++) em += c.nodes[i].m;
    std::printf("non-body nodes: %zu, %.1f kg\n", c.nodes.size() - n0, em);
}
