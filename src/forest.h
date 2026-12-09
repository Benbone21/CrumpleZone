// The forest as instances: every distinct tree model (its kind's design, seed and snow) is built
// once, and each tree is one copy of it (where it stands, its turn, size and tint). Far trees draw
// the models' plainer far copies. No OpenGL here: treedraw.cpp draws them.
#pragma once
#include <cstdint>
#include <vector>

#include "modelkit.h"
#include "occlusion.h"
#include "world.h"

namespace forest {

constexpr int kKinds = 5;       // World::Tree::kind: 0 pine, 1 broadleaf, 2 dead snag, 3 dry-country (its design says which: below), 4 generated
// A generated tree (plantgen.h): World::Tree::design is its species' id. A vegetation palette with `plants procedural` grows them.
constexpr int kGenKind = 4;
// A Look whose design is this or more is a generated species (design - kGenDesign its id): every kind-4 tree, and with
// plantgen::everywhere() the classic trees whose design a species `replaces` (the look keeps the tree's own kind, so the far forest
// still finds the pines' pictures).
constexpr int kGenDesign = 100;
// The dry-country model's designs (kind 3: a vegetation palette names them, vegetation.h).
enum DrylandDesign { DRY_JUNIPER, DRY_PINYON, DRY_COTTONWOOD, DRY_TAMARISK };
const char* modelId(int kind);  // tree_pine, tree_broadleaf, tree_snag, tree_dryland, tree_gen
double modelHeight(int kind);   // what a model is built to (10 m; a snag 8): a tree's scale is its height over this

// The design (the model's variant) a tree of `kind` gets: the one picked in the model lab, with some of
// the kind's others mixed in when that's the first (spruce among the tall firs, aspen groves among the
// oaks, broken and burnt snags), by its seed and where it stands.
int designFor(int kind, uint32_t seed, double x, double z, double height);
// How thick the drawn trunk is 1 m off the ground on a tree `height` tall: what its Pole is.
double trunkRadius(int kind, int design, double height);

// ---- Plant biomes (docs/procedural-plants.md "Biomes") ----
// The plant biome (world.h PlantZone, never PZ_NONE) a plant at (x, z) grows in: the ground's own say (in or by water, on mud: riparian;
// on snow: subalpine), else the area the map's builder marked (World::plantZones), else by what the ground is made of. `h`, the plant's
// own hash: the spot read is up to 13 m off by it, so two biomes mix at a border. plantBiome: at the very spot.
int plantBiomeAt(const World& w, double x, double z, uint32_t h);
int plantBiome(const World& w, double x, double z);
// A plant's hash from where it stands in the world (the same in every window of the procedural world, whatever its place in a list).
uint32_t plantHash(const World& w, double x, double z);
// World::plant: the species a classic tree (kind 0..3) grows as where it stands, from its biome's palette (`stand` lines; a share
// of them dead ones), by its plantHash. Sets Tree::species and makes the tree that species' height (`stand_scale` of what it was
// planted as) and its crown as much smaller. Nothing where no palette or species file is found (the classic tree stays).
void settleSpecies(const World& w, Tree& t);
// The height a settled tree was planted as (its height over its species' `stand_scale`): what to plant again to get this tree back
// (a level's tree object made from a tree of the map: World::addTree settles it once more).
double plantedHeight(const Tree& t);
// The seven palettes' text and every species file's, hashed (0: no species files found): what the worlds' trees and their trunks
// are made from. Two machines must agree on it to build the same world (the world cache's key, multiplayer's welcome).
uint64_t standHash();
// A hand-made map once built (World's constructor; not the procedural world or a real map, which plant by their own climate and
// cover): its plants fitted to the biome areas its builder marked, by the palettes' `stand_trees` (the share of the trees planted
// there that stay; their Poles go with them) and `stand_shrubs` (shrubs a hectare the ground carries at least: topped up where the
// builder planted fewer). Maps planted before the biomes had a forest's trees on a prairie and next to nothing in a desert.
void fitToBiomes(World& w);

// Far copies: 0 the full model, 1 and 2 the models' own plainer ones (the "lod" param: fewer sides, small
// bits left out), 3 the plainest of those boiled down (simplify) for trees far off.
constexpr int kLods = 4;
double lodReach(int lod);  // a tree nearer than this draws at `lod` (else a coarser one), at detail 1

struct Look {
    int kind = 0, design = 0, seed = 1;
    bool snow = false;
    int classic = 0;  // (unused: 0)
};
struct Shape {
    Look look;
    mk::Mesh lod[kLods];  // an empty one: the next finer is drawn instead
    float reach = 1, top = 1;  // round its base (model units, before the instance's scale), and its height
};
struct Inst {
    float x, y, z, yaw;  // its base and turn
    float scale, tint, warm;  // size (model units to m), brightness, and the foliage's hue (-1 bluer .. 1 yellower)
    float stretch = 1;   // up, over the scale (a bush a little taller or squatter)
    float reach = 0;     // drawn out to this far (m, at detail 1), fading out over its last 15%; 0: as far as it can be seen
    int shape, tree;     // Set::shapes, World::trees (bushes: World::bushes)
};
struct Set {
    std::vector<Shape> shapes;
    std::vector<Inst> inst;  // one per tree drawn
    float lodAt[kLods] = {1e9f, 1e9f, 1e9f, 1e9f};  // nearer than lodAt[l]: LOD l (at detail 1)
    float maxReach = 0;  // the farthest any instance's reach goes (0: one has none)
    size_t vertices() const;  // in all the shapes' meshes (every LOD)
    size_t bakedVertices() const;  // what baking every tree into one mesh at full detail would take
};
// `skipPines`, `skipSnags`: drawn by the scanned props instead.
void build(const World& w, bool skipPines, bool skipSnags, Set& out);
// The bushes and small plants (World::bushes, the "bush" model) as instances: a model for each kind, seed
// and dry or not (they're a few dozen triangles: no far copies). Each is drawn out to a reach by its size.
// A generated shrub (a kind from plantgen::kShrubKindBase up, or with plantgen::everywhere() a kind a species `replaces`) has more
// to it, and two plainer copies for further off (kBushLodAt).
void buildBushes(const World& w, Set& out);
// Generated trees: full nearer than 8 m, then each far copy (classic trees: lodReach). The near copy (a couple of thousand triangles)
// only to 22 m: in a dense wood the trees from 28 to 36 m in it cost 4.7 ms a frame, and in a ponderosa stand the near copies from
// 22 to 30 m and the far ones from 80 to 100 m another 2.3 ms (Backcountry -2112,1088 at drive height: vegetation 17.5 -> 15.2 ms GPU).
constexpr float kGenLodAt[3] = {8, 22, 80};
constexpr float kBushLodAt[2] = {8, 22};  // a generated shrub nearer than these (m, at detail 1): its full model, its near copy; further its far one
// A plainer copy of a mesh: its corners within `cell` of each other (by material) drawn together into one,
// the triangles left with no size dropped.
mk::Mesh simplify(const mk::Mesh& m, double cell);

// Which instances a view draws, and at what LOD: the 64 m cells in view, then each instance's own sphere
// against the view's planes, its reach and LOD by its distance from the eye. No OpenGL (treedraw.cpp draws).
struct View {
    M4 vp;              // what it sees
    V3 eye;             // where distances are from
    double detail = 1;  // LOD distances and reaches scaled by this (the scenery quality)
    int lodBias = 0;    // coarser than the distance says (a shadow cascade)
    bool shadow = false;  // shadows: no fades (an instance fading out casts while it's over half there)
    double reach = 1;   // the instances' reaches scaled by this too (shadows: only the near bushes cast)
    const TerrainOcclusion* hidden = nullptr;  // main pass only: cells behind the ground are skipped (occlusion.h)
    double maxDist = 0;  // nothing farther (m; faded out over its last 15%): a big map's distant forest is left to the fog (0: no limit)
    // Pictures take over from here (m, at detail 1; treedraw.h drawImpostors): the meshes fade out over the band before it (a shadow
    // pass: they stop at it). 0: no pictures.
    double impostorFrom = 0, impostorBand = 30;
};
struct Pick {
    int inst;
    float fade;  // 1 solid .. 0 gone (dithered away)
};
class Picker {
public:
    void build(const Set& s);
    // Fills buckets[shape * kLods + lod] (cleared first) nearest cells first.
    void pick(const Set& s, const View& v, std::vector<std::vector<Pick>>& buckets);
    struct Cell {
        V3 lo, hi;  // round all its instances
        std::vector<int> inst;
    };
    const std::vector<Cell>& cells() const { return cells_; }
    // The cells in the view whose boxes come within [dmin, dmax) of the eye (the view's maxDist, if any, ignored), and aren't behind
    // the ground (v.hidden): what pick() would look through, without its per-instance work.
    void visibleCells(const View& v, double dmin, double dmax, std::vector<int>& out) const;
    // An instance's bounding sphere (world): its middle and radius.
    static void sphere(const Set& s, const Inst& in, V3& c, double& r);

private:
    std::vector<Cell> cells_;
    // The cells 8 x 8 at a go (512 m), each block's box round its cells': a big map's cells are passed over a block at a time.
    struct Block {
        V3 lo = V3(1e30, 1e30, 1e30), hi = V3(-1e30, -1e30, -1e30);
        std::vector<int> cells;
    };
    std::vector<Block> blocks_;
    std::vector<std::pair<double, int>> order_;
};

// A fallen log's mesh, in the world (its Log is the capsule a to b): rough ridged bark, darker underneath,
// mossy on top in the woods and by water (snowy on snow), each end sawn (rings) or snapped (splinters),
// a stub or two of branch. All of it inside the capsule, but the stubs.
void logMesh(const World& w, const Log& g, uint32_t seed, mk::Mesh& out);

}  // namespace forest
