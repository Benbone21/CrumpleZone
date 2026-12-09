#pragma once
#include <atomic>
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "mathx.h"
#include "celllists.h"
#include "celltiles.h"
#include "plants.h"
#include "rivers.h"

struct SectionFile;  // (sectionfile.h)

// Oriented static box (ramps, walls, poles, bumps).
struct Box {
    V3 c, h;      // center, half extents
    V3 ax[3];     // local axes in world space
    float col[3];
    double bound; // bounding-sphere radius
    bool hidden = false;  // collision only (drawn some other way)
    bool solid = true;    // false = drawn only (the collider is something else, e.g. a pole)
    bool rock = false;    // a rock slab: drawn as rock, grips like rock
};

// A rock's orientation when it isn't left to chance (World::addRock): its long axis (the first half-size) runs along
// `yaw` (radians, the game's: 0 = +X, pi/2 = -Z) climbing `pitch`, and the rock is rolled `roll` about that axis (right-handed).
struct RockPose {
    double yaw = 0, pitch = 0, roll = 0;
    int scan = -1;  // with scanned rocks on: exactly this one of the library (its own proportions; the half-sizes just scale it), not whichever fits
};

// Boulder: an irregular convex rock (the hull of points scattered over a squashed,
// tilted ellipsoid), collided with exactly as it's drawn.
struct Rock {
    V3 c;           // bounding-sphere center
    double r = 0;   // bounding radius
    float tint = 1;
    uint32_t seed = 0;
    std::vector<V3> v;                  // corners (world)
    std::vector<std::array<int, 3>> f;  // faces, wound outward
    std::vector<V3> fn;                 // face normals
    std::vector<double> fd;             // plane offsets: dot(fn, p) == fd on the face
    // A scanned rock (props::activeRockScans() was on when it was added): its hull in the
    // library, and the scan's model frame in the world (world = origin + axis * model, the
    // axes scaled), which the renderer draws the scan's mesh with. -1: a code-made rock.
    int scan = -1;
    V3 axis[3], origin;
    // A big scanned rock the single hull above overstates (a convex hull bridges a lumpy scan's hollows, tens of cm once scaled up):
    // the convex pieces it is really made of (each with its own c, r, v, f, fn, fd; none with parts). What is hit and driven on is
    // these; the hull above stays as the whole's bound and its look-alike for everything else. Empty: the hull is the rock.
    std::vector<Rock> parts;
    bool partsDue = false;  // (placed while its world was being made: the world cuts it at the end, World::splitPendingRocks)
    V3 at;  // the point its pose turns it about (code-made: the middle of its points; scanned: the scan's middle)
};
// Scenery boulders scattered over the big map's grown country (onemapbuild.cpp: growRegionCountry) are added with seeds from kWholeRockSeeds on:
// their single hull is what they are to the physics too (not cut into convex pieces: a few dm of slack in a hollow, off the trails, for a
// fraction of the memory). Said by the seed, so a world from the cache and one built fresh agree.
constexpr uint32_t kWholeRockSeeds = 0x40000000u;
inline bool rockCutsIntoPieces(const Rock& k) { return k.scan >= 0 && k.r > 1.2 && (k.seed < kWholeRockSeeds || k.seed >= kWholeRockSeeds + 0x1000000u); }

// Fallen log: a capsule from a to b.
struct Log {
    V3 a, b;
    double r;
};

// A lake: flat water at height y within r of (x, z); the shore is wherever the
// basin carved under it rises above y.
struct Water {
    double x, z, r, y;
};

// Man-made and odd bits of scenery, drawn by the renderer. Whatever is solid about
// them is added separately as boxes, poles or logs.
enum PropKind { PROP_FENCE, PROP_CABIN, PROP_SIGN, PROP_MAPBOARD, PROP_TABLE, PROP_STUMP, PROP_GARAGE, PROP_MARKER, PROP_CAIRN };
struct Prop {
    PropKind kind;
    V3 a, b;          // position (fences: from a to b)
    double yaw = 0;   // facing (radians, 0 = +X)
    float col[3] = {0, 0, 0};  // signs: the difficulty color
};

// A code-made model (modelkit.h, src/models/) placed on the map: drawn only; whatever is solid
// about it is added separately as boxes or poles. Drawn as picked in the model lab.
struct Placed {
    std::string id;
    V3 p;                    // its origin, on the ground
    double yaw = 0;          // facing (radians, 0 = +X)
    V3 scale{1, 1, 1};       // (front, up, left)
    std::vector<std::pair<std::string, double>> set;  // its own params: a sign's rating, a crate opened
    int variant = -1;        // (the model lab: this design, not the picked one)
    bool oriented = false;   // turned any way at all (things in your hands): its front, up and left
    V3 ax[3];
    bool bare = false;       // a part fitted in a car (carparts.h): built without the stand it's shown on (cached)
    bool sunlit = false;     // lit as if out in the sun, whatever shades it (a truck's load, under its roof: trunk.h)
    // A damaged part (carparts.h): 1 bent, 2 broken (the lit shader tints it and rims it hot), 3 dead (sooty).
    uint8_t wear = 0;
    // Only this stretch of the model along its X is drawn (a snapped shaft's halves: the cut end is capped by another model).
    bool clip = false;
    float clipLo = -1e9f, clipHi = 1e9f;
};

// A spawn pad (spawnpad.h): the slab vehicles start on. A rectangle in its own frame: u ahead of p (the
// way you face) from -back to +front, v to the left +-half, then a ramp `ramp` m long down to the ground
// ahead (`drop` m lower at its end).
struct SpawnPad {
    V3 p;                      // the point vehicles start on (slot 0), on the slab
    double yaw = 0;
    double back = 0, front = 0, half = 0, ramp = 0, drop = 0;
    int slots = 1, cols = 1;
    double openAhead = 0;      // m of lane past the front kept clear of trees and rocks (a map's start: so it leads somewhere)
    bool drawn = true;         // false: it was a concrete paddock already (nothing was changed or drawn)
};

// A repair station: a concrete pad under an open shed. Park on it, stop, and the crew
// fixes whatever is broken.
struct Station {
    V3 p;              // pad center (on the ground)
    double yaw = 0;    // the shed's open side faces this way
    const char* name = "";
    double r = 7.5;    // how far from the center counts as on the pad
};

// Scenery only (no collision).
struct Bush {
    V3 p;
    double r;
    float tint;
    int kind = 0;  // PlantKind (plants.h): 0 the round leafy shrub, then sage, juniper, ferns, reeds, cacti...
};

// A bush of the kind that grows in `habitat` (plants.h): `u` in [0, 1) sizes it within its kind's range, `edge`: at the edge of a wood.
// The kind comes from a hash of the spot, not from the map's random numbers (so a scatter's layout doesn't depend on the kinds).
Bush growBush(const V3& p, int habitat, bool edge, double u, float tint);

// Vertical cylinder obstacle: poles and tree trunks. Cars test both their nodes and
// their panel edges against these, so thin obstacles can't slip between nodes.
struct Pole {
    double x, z, y0, y1, r;
};

struct Tree {
    V3 base;
    double height, radius;
    float tint;
    int kind = 0;  // 0 pine, 1 broadleaf, 2 dead snag, 3 dry-country (forest.h DrylandDesign: juniper, pinyon, cottonwood, tamarisk)
    int design = -1;  // its model's variant (forest.h designFor; -1: worked out when drawn)
    // The generated species (plantgen.h: a tree's id) a classic tree (kind 0..3) grows as, settled when it is planted from the plant
    // biome it stands in (World::plant, forest.h settleSpecies): its height and crown are then that species' (a mesquite stands short
    // of the pine it was planted as) and its Pole its stem. -1: none (the classic model's trunk). Part of the world: the same on every
    // machine, whatever the player's --classic-plants says (that only picks which model is drawn on it).
    int species = -1;
};

enum Surface : uint8_t {
    SURF_PAVED, SURF_GRASS, SURF_DIRT, SURF_ROCK, SURF_SCREE,
    SURF_GRAVEL, SURF_SAND, SURF_MUD, SURF_SNOW, SURF_ICE, SURF_WET,
    SURF_COUNT
};
// How a surface treats a tire.
//   grip     peak friction, as a share of dry pavement
//   bite     how quickly grip builds with slip: loose ground shears and gives (a soft,
//            progressive slide), pavement and ice bite at a few degrees
//   keep     grip left when sliding well past the peak: pavement lets go (~70%), loose
//            stuff piles up in front of the tire and keeps pushing back (~95-100%)
//   rolling  rolling resistance (share of the load): sand and mud drag you down
//   sink     how deep a tire can sink into it (m): sand, mud and snow give under the
//            load, deeper with high pressure and spinning wheels, less at speed
//   dust     color of what the tires throw up (r, g, b)
struct SurfaceInfo {
    const char* name;
    double grip, bite, keep, rolling, sink;
    float dust[3];
};
const SurfaceInfo& surfaceInfo(Surface s);
// Tire grip on each surface, as a share of dry pavement.
inline double surfaceGrip(Surface s) { return surfaceInfo(s).grip; }

// MAP_WILDS is the clean ground that obstacle-section levels are set in: natural country with nothing laid out on it (no
// course, pad, yard or park), dressed as one of the WildsKinds (World::wildsKind when it's built). Not on the map list: only levels use it.
// MAP_PROCEDURAL is the endless seeded world (procworld.h, wip/procworld: its id, 6, is kept for it here; without it a World(6) is
// the proving ground). MAP_REAL (7): a real place's elevation model made into a map (realterrain.h, docs/real-terrain.md): the one
// active real terrain.
enum MapId { MAP_PROVING_GROUND, MAP_MOUNTAIN, MAP_FREEWAY, MAP_FRONTIER, MAP_BACKCOUNTRY, MAP_WILDS, MAP_PROCEDURAL, MAP_REAL, MAP_COUNT };
// What the wilds look like: which ground and growth surround the obstacle (the section's biome, biome.h).
enum WildsKind { WILDS_MEADOW, WILDS_DESERT, WILDS_FOREST, WILDS_CANYON, WILDS_WETLAND, WILDS_UPLAND, WILDS_COUNT };
const char* wildsKindName(int kind);
// The plant biomes (docs/procedural-plants.md "Biomes"): which vegetation palette (assets/maps/vegetation/NAME.txt) grows on a piece of
// ground. A map's builder marks its areas (World::plantZones); PZ_NONE: not marked (forest.cpp reads the ground there).
enum PlantZone : uint8_t { PZ_NONE, PZ_TEMPERATE, PZ_HOT_DESERT, PZ_HIGH_DESERT, PZ_PRAIRIE, PZ_RIPARIAN, PZ_MONTANE, PZ_SUBALPINE, PZ_COUNT };
const char* plantZoneName(int zone);  // its palette file's name ("" for PZ_NONE)
const char* mapName(int map);  // as the menu shows it
// A map as a pick on the map list: the Mountain, the Frontier and the Open Country are start points on the Backcountry's big map now
// (onemap.h): "BACKCOUNTRY: MOUNTAIN".
std::string mapPickName(int map);
// The map whose music and ambience a map uses (the wilds sound like the proving ground's open country).
inline int soundMap(int map) { return map == MAP_WILDS ? (int)MAP_PROVING_GROUND : map; }
// The maps on offer (menus, hosting, the editor): just the proving ground, where everything in
// the game is laid out to look at and try, while the world is rebuilt. (The others are still
// built here, for the tests and --map.)
const std::vector<int>& listedMaps();
bool mapListed(int map);
// The hand-made maps a career world can be on ("BUILT MAPS"): the listed ones less the procedural world and a real terrain.
const std::vector<int>& careerMaps();
// The custom worlds a career can be on ("CUSTOM WORLD"): the procedural world, made from the seed the career world keeps (its
// crates are kept by seed and place id, career.cpp). A real terrain is not offered: its land comes from outside the save.
const std::vector<int>& customWorldMaps();
// A built map or a custom world.
bool careerMap(int map);
inline bool mapForLevels(int map) { return map == MAP_WILDS || mapListed(map); }  // (levels can be on a listed map or on the wilds)
int nextListedMap(int map, int dir);  // the next one on the list (from any map)

// Catmull-Rom spline through control points, sampled every ~2 m.
std::vector<V3> splinePoints(const std::vector<V3>& pts, bool closed);
// Where a named feature of the mountain map is (crawl lanes start at their south end):
// twister, boulders, ledges, logs, notch, dome, trailhead, summit.
V3 mountainFeature(const char* name);
std::vector<V3> mountainTrail();  // the summit trail's center line, trailhead to lookout
// The Frontier's features (start, mesa, mesaclimb, wall, garden, summit, tarn, lake, bog,
// delta, bowl, ford1-4, track, outpost, lakeside, hut), and its race circuit's center line.
V3 frontierFeature(const char* name);
const std::vector<V3>& frontierTrack();
// Whether the Frontier's features its build searches the land for (THE WALL, the summit, the boulder garden) came out where
// frontierFeature has them without a build (after a World(MAP_FRONTIER) on this process). `why`: the ones that didn't, exactly.
bool frontierFeatureTable(std::string* why = nullptr);
// The Backcountry's places and trails (see backcountry.cpp): trailhead, creekcrawl, creekend, mine,
// slab, ridgeend, deepcrossing, ford, farside, sawmill, hillclimb, hilltop, dunes, wash, mudstart,
// bog1-4, shelf, shelfend, wreck, pass, passhut, firetower, cabin, ...
V3 backcountryFeature(const char* name);
// The Backcountry's land before anything is laid on it: n x n heights, half-size `half` (backcountry.cpp).
void backcountryLand(double half, int n, std::vector<float>& out);
// A trail's center line, ~1 m apart, in the direction of travel: "creek", "ridge", "mud", "wash",
// "hill", "ridgeroad", "shelf", "pass", "tower", "river", "cabin".
const std::vector<V3>& backcountryTrail(const char* name);
// The marked trail network round Elk Valley (bctrails.cpp): each trail's name, rating (0 green, 1 blue, 2 black, 3 red, 4 a faint
// two-track) and its center line, ~1 m apart in the direction it was laid; and the named spots on them (the pass's obstacles:
// notch, creek, scree, switchbacks, shelf, slab, choke, saddle, peak, ...). An unknown name: an empty line / (0, 0, 0).
struct BcTrailInfo {
    std::string name;
    int rating = 0;
    double maxGrade = 0.12;
};
const std::vector<BcTrailInfo>& bcTrails();
const std::vector<V3>& bcTrailLine(const std::string& name);
V3 bcTrailFeature(const char* name);
// The obstacle trails built from the proving ground's sections, out in their own country (bctrails.cpp): where each starts and ends.
struct BcSetPiece {
    const char* id;
    const char* name;
    const char* cacheId;
    const char* cacheName;
    int cash;
    V3 entry, exit;  // (x, z: the first section's entry and the last one's exit)
    double heading;  // the game's yaw
    std::vector<int> types;  // SectionType, in order
};
const std::vector<BcSetPiece>& bcSetPieces();

struct Contact {
    V3 n;            // surface normal, pointing out of the obstacle
    double pen = 0;  // penetration depth (> 0 when touching)
    Surface surface = SURF_PAVED;
};

// What the ground looks like at a point, for the terrain shader.
enum Paint : uint8_t { PAINT_NONE, PAINT_ROAD, PAINT_TRAIL, PAINT_ROCK, PAINT_GRAVEL, PAINT_PAD, PAINT_SCREE,
                      PAINT_SAND, PAINT_MUD, PAINT_SNOW, PAINT_ICE, PAINT_WET, PAINT_FREEWAY,
                      PAINT_TRACK, PAINT_DESERT, PAINT_REDROCK };
struct RoadInfo {
    bool near = false;  // within a few meters of a road (or painted: trail, rock, gravel)
    uint8_t paint = PAINT_NONE;
    float lateral = 0;  // signed distance from the center line (m)
    float along = 0;    // distance along the road (m), for dashed lines
};

class World {
    friend struct WorldIO;  // (worldcache.cpp: a built map saved and loaded whole)
public:
    // How far the map reaches from its middle each way (m): the terrain grid runs from -halfSize() to +halfSize() on both axes at
    // 1 m, so gridSize() is 2 * halfSize() + 1. Each map has its own (halfSizeFor); every map is kDefaultHalfSize for now.
    static constexpr double kDefaultHalfSize = 600.0;
    static double halfSizeFor(int map);
    // Tests: every map built on this thread is this big instead (0: as the map has it). Per thread, like withShowcase.
    static inline thread_local double halfSizeOverride = 0;
    // Whether the Backcountry is built as the big map, with the Mountain, the Frontier and the Open Country stitched on round it
    // (onemap.h, docs/plans/one-map.md); off, it's the 6 km map alone. Per thread, like withShowcase (tests that only need the old map).
    static inline thread_local bool stitchRegions = true;
    // Whether the Backcountry gets its trail network (bctrails.cpp): tools/trailroute routes the network over the land without it.
    static inline thread_local bool withTrailNetwork = true;
    static int gridSizeFor(int map) { return (int)(2 * halfSizeFor(map) / kRes) + 1; }
    double halfSize() const { return half; }
    static constexpr double kPadRadius = 140.0;
    // The proving ground's test pad: a flat, paved, gridded rectangle (x0, x1, z0, z1) holding the course, the ramps and the model yard;
    // the land rises to the hills over kZoneRamp m beyond its edge. padOutside: how far (x, z) is outside it (negative inside).
    static constexpr double kZoneX0 = -230, kZoneX1 = 150, kZoneZ0 = -185, kZoneZ1 = 140, kZoneRamp = 60;
    static double padOutside(double x, double z);
    static constexpr double kRoadHalfWidth = 5.0;

    std::vector<Box> boxes;
    std::vector<V3> loopRoad;       // center line of the loop road, ~2 m spacing (closed)
    std::vector<double> loopAlong;  // distance along the loop at each sample
    double loopLength = 0;
    std::vector<Tree> trees;
    std::vector<Pole> poles;
    // The plant biome areas, as the map's builder marked them: a grid over the map, kZoneRes m a cell (zoneN a side; empty: none
    // marked). Marked before anything is planted: a tree's species (and so its trunk) comes from it.
    static constexpr double kZoneRes = 16.0;
    std::vector<uint8_t> plantZones;
    int zoneN = 0;
    int plantZone(double x, double z) const {  // PZ_NONE: not marked there
        if (plantZones.empty()) return PZ_NONE;
        const int i = std::min(std::max((int)std::floor((x + half) / kZoneRes), 0), zoneN - 1), j = std::min(std::max((int)std::floor((z + half) / kZoneRes), 0), zoneN - 1);
        return plantZones[(size_t)i * zoneN + j];
    }
    // Marks the cells whose middles lie in the rectangle: zone(x, z) gives each one's PlantZone (below 0: left as it is).
    template <class F> void markPlantZones(double x0, double z0, double x1, double z1, F zone) {
        if (plantZones.empty()) zoneN = std::max(1, (int)std::ceil(2 * half / kZoneRes)), plantZones.assign((size_t)zoneN * zoneN, PZ_NONE);
        const int i0 = std::max(0, (int)std::floor((x0 + half) / kZoneRes)), i1 = std::min(zoneN - 1, (int)std::floor((x1 + half) / kZoneRes));
        const int j0 = std::max(0, (int)std::floor((z0 + half) / kZoneRes)), j1 = std::min(zoneN - 1, (int)std::floor((z1 + half) / kZoneRes));
        for (int i = i0; i <= i1; i++)
            for (int j = j0; j <= j1; j++) {
                const int v = zone(-half + (i + 0.5) * kZoneRes, -half + (j + 0.5) * kZoneRes);
                if (v >= 0 && v < PZ_COUNT) plantZones[(size_t)i * zoneN + j] = (uint8_t)v;
            }
    }
    template <class F> void markPlantZones(F zone) { markPlantZones(-half, -half, half, half, zone); }
    std::vector<Rock> rocks;
    std::vector<Log> logs;
    std::vector<Bush> bushes;
    std::vector<Water> waters;
    std::vector<Prop> fixtures;  // fences, cabins, signs, tables, stumps
    std::vector<Placed> models;  // code-made models (modelkit.h)
    // Names shown over things when you're near (the proving ground's model yard).
    struct Tag {
        std::string text;
        V3 p;
    };
    std::vector<Tag> tags;
    // Whether the proving ground gets its showcase, the model yard and the section park (everything
    // the game makes, laid out to look at and try): the game turns it on; the tests keep the pad as
    // it always was. (Per thread: the tests build both kinds side by side.)
    static inline thread_local bool withShowcase = false;
    // Whether the park's sections are built from the player's own saved edits of those levels (sectionfile.h: editedSectionFor), else all
    // from the generator. Off in multiplayer: the others build the proving ground from their own files, so the edits would desync it.
    static inline std::atomic<bool> useLocalEdits{true};
    bool parkEdited = false;      // some park section came from a saved edit
    // The park sections built from an edit: (SectionType, its .czs text). A host sends them to whoever joins
    // (net.h, MSG_SECTIONS), so everyone drives the same park.
    std::vector<std::pair<int, std::string>> editedSections;
    // A guest's worlds are built with the host's edited sections in place of the generator's (with useLocalEdits off).
    // Set it before building; empty: the generator's.
    static void setSessionSections(const std::vector<std::pair<int, std::string>>& sections);
    static bool sessionSection(int type, SectionFile& out);
    uint64_t editStamp = 0;       // levelFilesStamp() when the park was built
    // MAP_PROCEDURAL (procworld.h): its seed and where this window of it is (global metres: its middle, a chunk corner), and where
    // the world started. The next one built on this thread is made from procSeed round procOriginX/Z (procOriginSet false: round
    // the seed's start).
    struct ProcInfo {
        uint64_t seed = 0;
        int64_t ox = 0, oz = 0;
        int64_t startX = 0, startZ = 0;
    } proc;
    static inline thread_local uint64_t procSeed = 1;
    static inline thread_local bool procOriginSet = false;
    static inline thread_local int64_t procOriginX = 0, procOriginZ = 0;
    // The WildsKind the next MAP_WILDS is built as (a level's `terrain`: see levelWorld in level.h). Per thread, like withShowcase.
    static inline thread_local int wildsKind = WILDS_MEADOW;
    // Set on the threads that build the big map's regions (onemapbuild.cpp): a part of a map, not a map, so its plants are fitted to the
    // biomes once, with the big map's (forest::fitToBiomes).
    static inline thread_local bool regionPart = false;
    // The park's obstacle sections (sections.h), in the order they're driven: where each starts.
    struct SectionSpot {
        std::string name;
        int type = 0;         // SectionType
        V3 entry, exit;       // on the ground
        double heading = 0;   // radians, the game's yaw
        V3 spawn;             // where a vehicle starts to drive it: on its spawn pad, a little before the entry
        double spawnYaw = 0;
    };
    std::vector<SectionSpot> sections;
    std::vector<Station> stations;
    // Water surface height at (x, z), or -1e9 where there's none.
    double waterLevel(double x, double z) const {
        if (!waterY.empty()) {
            const int i = (int)std::lround((x + half) / kRes), j = (int)std::lround((z + half) / kRes);
            if (i < 0 || j < 0 || i >= hN || j >= hN) return -1e9;
            return waterY[i * hN + j];
        }
        for (const Water& wt : waters)
            if ((x - wt.x) * (x - wt.x) + (z - wt.z) * (z - wt.z) < wt.r * wt.r) return wt.y;
        return -1e9;
    }
    // Which way the water there flows, and how fast (m/s): rivers push you downstream.
    V3 waterFlow(double x, double z) const {
        if (flowX.empty()) return V3();
        const int i = (int)std::lround((x + half) / kRes), j = (int)std::lround((z + half) / kRes);
        if (i < 0 || j < 0 || i >= hN || j >= hN) return V3();
        return V3(flowX[i * hN + j], 0, flowZ[i * hN + j]);
    }
    bool hasWater() const { return !waters.empty() || !waterY.empty(); }
    // Its rivers as laid out (rivers.h: class, depth, width, current and bed every few metres) and the waterfalls on them.
    std::vector<River> rivers;
    std::vector<Falls> falls;
    // Maps with rivers keep their water on the height grid: level (-1e9 dry) and flow.
    CellTiles<float> waterY, flowX, flowZ;  // (kept only in the tiles with water: celltiles.h)
    int gridSize() const { return hN; }
    double frontierHeight(double x, double z) const;  // the Frontier's land before anything's carved into it

    int map = MAP_PROVING_GROUND;
    V3 spawn;                    // where the player starts (on the ground)
    double spawnYaw = 0;
    std::vector<SpawnPad> spawnPads;  // the slabs vehicles start on (spawnpad.h): the map's start, its parking, a level's start
    // Slot k of the pad at the map's start (or the level's): where the kth vehicle starts and which way it faces. False
    // when there's no such pad or it has no kth slot.
    bool spawnSlot(int k, V3& p, double& yaw) const;
    std::vector<V3> parking;     // where the other vehicles start, facing parkingYaw
    double parkingYaw = M_PI / 2;
    // The big map's regions' own starts (onemap.h): where each old map started you, and its parked vehicles, moved over. Starting at
    // one (startAtRegion) makes it the map's start.
    struct RegionStart {
        int map = 0;
        V3 spawn;
        double yaw = 0;
        std::vector<V3> parking;
        double parkingYaw = M_PI / 2;
    };
    std::vector<RegionStart> regionStarts;
    // The gravel roads from the Backcountry into each region (onemapbuild.cpp), as laid: a point every metre, at the road's height.
    std::vector<std::vector<V3>> regionRoads;
    // The trails to follow (the Backcountry's, bctrails.cpp), for the M map: a point every ~8 m at the tread's height.
    struct MarkedTrail {
        std::string name;
        int rating = 0;  // 0 green, 1 blue, 2 black, 3 red, 4 a faint two-track
        std::vector<V3> pts;
    };
    std::vector<MarkedTrail> trails;
    bool startAtRegion(int oldMap);  // false: not a region of this map
    bool crashProps = true;      // crash boxes and barriers (the proving ground)
    // The freeway repeats every wrapPeriod meters along x (0: the map doesn't). The sim
    // shifts everything back by a period as you drive on, so it never ends.
    double wrapPeriod = 0;
    // How thick the grass grows at (x, z), 0..1 (the renderer's grass blades).
    float grassDensity(double x, double z) const;
    // Adds a boulder at (x, z): half-sizes (along, up, across), `top` of it showing above
    // the ground, turned to a random yaw and tipped a little. Returns it. With scanned hulls
    // on (props::activeRockScans()) it's the scan whose proportions fit best, scaled to the
    // half-sizes; else a code-made hull.
    // With `pose` it isn't turned or tipped at random but as asked (a ledge's row of rocks, a ramp): the first half-size
    // lies along the pose's yaw, and `top` is then its highest point's height over the ground at (x, z).
    Rock& addRock(double x, double z, const V3& radii, double top, uint32_t seed, float tint = 1, const RockPose* pose = nullptr);
    // The rock addRock would add, not added (anything about the world it reads, it only reads: rocks can be made on several threads,
    // with the thread's scanned rocks (props::activeRockScans) the same as the world's builder's).
    Rock makeRock(double x, double z, const V3& radii, double top, uint32_t seed, float tint = 1, const RockPose* pose = nullptr) const;
    // A code-made rock that is the convex hull of these points (world coordinates): a slab of rock shaped to fit, such as the face of a
    // sandstone ledge (realterrainbuild.cpp). Never a scan; collided with exactly as drawn.
    // While a map is built: only the scans whose names start with one of these make its rocks (empty: any). A real map's
    // `rock_scans` (Moab: its sandstone-coloured boulders, none of the grey granite).
    std::vector<std::string> rockScanFilter;
    Rock& addHullRock(const std::vector<V3>& pts, uint32_t seed, float tint = 1);
    // Indices of poles whose cylinders may overlap the box [mn, mx] (appended to out).
    void polesNear(const V3& mn, const V3& mx, std::vector<int>& out) const;
    // Every solid whose lookup cells touch the rectangle [x0, x1] x [z0, z1]: indices into
    // poles, boxes, rocks and logs, each once. A superset (the lookup cells are coarse), found
    // without walking the whole map; what the autopilot's sensors cast their rays against.
    struct NearbySolids {
        std::vector<int> poles, boxes, rocks, logs;
        void clear() { poles.clear(), boxes.clear(), rocks.clear(), logs.clear(); }
    };
    void solidsNear(double x0, double z0, double x1, double z1, NearbySolids& out) const;
    bool hasGrid() const { return gridN > 0; }  // (buildGrid has run: solidsNear finds what's there)

    explicit World(int map = MAP_PROVING_GROUND);
    // Big scanned rocks placed while the world is being made get their pieces (Rock::parts) all together at the end of it.
    bool deferRockSplits = false;
    void splitPendingRocks();
    void cutCachedRocks();  // a world read from the cache: gives its big scanned rocks their convex pieces again
    double height(double x, double z) const;  // terrain only (baked grid, bilinear)
    V3 normal(double x, double z) const;
    RoadInfo roadAt(double x, double z) const;
    Surface surfaceAt(double x, double z) const;
    // The proving ground's surface course: which strip (x, z) is on (-1 none), and where
    // a strip starts (its west end, facing east).
    int courseSurface(double x, double z) const;
    V3 courseStart(int surface) const;
    // Deepest contact of a sphere of radius R (axis == nullptr), or of a wheel:
    // a disc of radius R and half-width hw spinning about `axis`.
    // (poles = false: leaves out the poles and tree trunks.)
    bool contact(const V3& c, double R, const V3* axis, double hw, Contact& out, bool poles = true) const;
    // Lowest height at (x, z) where a 1 m sphere fits without touching anything. overPoles = false:
    // a pole or a trunk doesn't count (nothing can stand on one: next to a tree, the ground, not
    // the top of the trunk 10 m up).
    double clearY(double x, double z, bool overPoles = true) const;
    double clearYFrom(double x, double z, double y0) const;  // (the same, looking up from y0 rather than the ground: a resumed spot on a bridge's deck, clear of a rock that's grown there since)
    // Whether any pole or trunk stands inside the rectangle centered on (x, z) along `fwd` (level,
    // unit) from a0 to a1 and across it (fwd turned left) from l0 to l1, `margin` clear of its
    // edges, reaching between heights y0 and y1.
    bool poleInside(double x, double z, const V3& fwd, double a0, double a1, double l0, double l1, double y0, double y1, double margin) const;
    // The same rectangle, but anything a car can't drive through: poles and trunks, and the boxes, rocks and logs that stand
    // more than `step` above whichever is higher of the ground under them and `floorY` (what a tire just rolls over doesn't
    // count, nor the slab a car stands on). For a way out: the corridor a car would drive along.
    bool solidInside(double x, double z, const V3& fwd, double a0, double a1, double l0, double l1, double y0, double y1, double margin,
                     double floorY, double step) const;

private:
    // Terrain baked to a 1 m grid with the roads carved in.
    static constexpr double kRes = 1.0;
    double half = kDefaultHalfSize;  // halfSize()
    int hN = 0;
    std::vector<float> hgrid;
    CellTiles<float> roadLat, roadAlong;  // (kept only in the tiles with a road or trail: celltiles.h)
    CellTiles<uint8_t> roadNear;
    double baseHeight(double x, double z) const;  // analytic hills before roads
    void bakeTerrain();
    double gridAt(int i, int j) const { return hgrid[i * hN + j]; }
    std::vector<uint8_t> surf, paint;  // baked surface and paint (mountain); empty = worked out
    void buildProvingGround();
    void buildFreeway();
    void buildFrontier();
    void buildBackcountry();
    void buildWilds();       // the clean open country for obstacle sections (world.cpp)
    void buildProcedural();  // a window of the endless world (procworld.cpp)
    void buildModelYard();   // every model laid out on the proving ground (world.cpp)
    void buildLapLine();     // the lap timer's start/finish gate on the loop road (world.cpp)
    void buildSectionPark(); // the obstacle sections laid out outside the loop road (world.cpp)
    void buildMountain();
    void buildReal();        // MAP_REAL: the active real terrain (realterrainbuild.cpp)
    double mountainHeight(double x, double z) const;
    // The big map (onemapbuild.cpp): the regions' old maps, built on workers while the Backcountry's land is made; their land laid
    // into it with the seams blended (before the Backcountry paints and plants, so its growth follows the seams; `keep` marks the
    // regions' cores, where it grows nothing), then the rest of each: surfaces, roads, water, everything on it, stations and starts.
    struct RegionBuild;
    static std::vector<RegionBuild*> startRegionBuilds();
    static void finishRegionBuilds(std::vector<RegionBuild*>& builds);
    void stitchRegionLand(const std::vector<RegionBuild*>& builds, CellTiles<uint8_t>& keep);
    void stitchRegionContent(const std::vector<RegionBuild*>& builds);
    // (`wetLater`: where the Backcountry's rivers and lakes will be, which aren't on the land yet when the roads are laid.)
    void layRegionRoads(const std::vector<RegionBuild*>& builds, CellTiles<uint8_t>& keep, const std::function<bool(double, double)>& wetLater);
    // The Backcountry's trail network and what's along it (bctrails.cpp): laid after the old map's own growth, before the new country's.
    void layBackcountryTrails(CellTiles<uint8_t>& keep, CellTiles<float>& edge);
    // ...and after the new country's growth: its rock features, the rocks, bushes, trees and logs that fill the open country between, the
    // places the trails lead to (the fire lookout, the cabins), the obstacle trails' signs.
    void dressBackcountryTrails(CellTiles<uint8_t>& keep, CellTiles<float>& edge);
    CellTiles<uint8_t> roadMask;  // (while the big map is built: the cells the roads above took, which the regions' own ground doesn't)
    // The regions' grown country (docs/plans/regions2.md, onemapbuild.cpp): the marked trails between their places and the Mountain's
    // pass (laid with the roads, into regionRoads after them), the growth and rock of their country (after the Backcountry's own), and
    // at the end the trails' markers, signs and the pass's obstacles.
    struct RegionWay {
        std::vector<V3> pts;  // as laid: a point a metre, at the tread's height
        int kind = 0;         // 0 an easy trail, 1 a harder one, 2 the Mountain's pass
        std::vector<std::pair<double, double>> steps;  // (the pass) its ledges: (metres along, rise)
        std::vector<std::pair<double, double>> camber; // (the pass) off-camber stretches: (from, to) metres along
        double screeFrom = -1, screeTo = -1;           // (the pass) its scree climb
    };
    std::vector<RegionWay> regionWays;
    size_t linkRoads = 0;  // (how many of regionRoads are the roads in from the Backcountry; the trails come after)
    struct WayStyle {
        double half = 3.5, blend = 12, maxGrade = 0.12;
        int window = 15;       // the land under it smoothed over this many metres either side
        uint8_t paint = PAINT_ROAD, surface = SURF_GRAVEL;
    };
    // Lays a way (from findWay's cells, smoothed into a curve) on the land: cut and filled to the style's grade, eased into the land
    // either side, painted. `shape` may change its heights before it's laid (steps); `tilt` gives its tread a cross-slope (metres up per
    // metre left) at a point along it. Returns it as laid (a point a metre).
    std::vector<V3> layWay(const std::vector<V3>& way, const WayStyle& st, CellTiles<uint8_t>& keep, const std::vector<V3>& pads, int thin,
                           const std::function<void(std::vector<double>&)>& shape = nullptr, const std::function<double(double)>& tilt = nullptr);
    void layRegionTrails(const std::vector<RegionBuild*>& builds, CellTiles<uint8_t>& keep, const std::function<bool(double, double)>& wetLater);
    void growRegionCountry(CellTiles<uint8_t>& keep);  // (after the Backcountry's growth: the 64 m cells past its 6 km square)
    void dressRegionTrails();                          // (the very end)
    void scatterScenery(uint32_t seed);  // bushes and rocks between the trees
    // Digs a lake basin `depth` deep at (x, z) radius r, banks rising at ~1:4, and fills it.
    void addLake(double x, double z, double r, double depth);

    static constexpr double kRockCell = 4.0;
    int rockN = 0;
    CellLists rockGrid, logGrid;
    int rockCellOf(double v) const;

    static constexpr double kCell = 16.0;
    int gridN = 0;
    CellLists grid, poleGrid;

    int cellOf(double v) const;

public:
    void addRamp(V3 from, V3 to, double width, double thick, V3 col);
    // For tests and anything that adds obstacles after the map is built: add, then
    // rebuild the lookup grids.
    void addBox(V3 c, V3 h, double yaw, double pitch, double roll, V3 col);
    void buildGrid();
    uint64_t stamp = 0;  // changes with every buildGrid(): anything cached about the map is stale
    // A repair station on flat ground at p: the pad, the open drive-through shed (its
    // corner posts are solid) and its sign.
    void addStation(V3 p, double yaw, const char* name);
    // Puts a code-made model (modelkit.h) here, if there is one by that id: whether there was.
    // (Map builders use it to draw a model over the plain boxes that stood in for it, keeping
    // the boxes as its collider.)
    bool placeModel(const std::string& id, V3 p, double yaw, std::vector<std::pair<std::string, double>> set = {}, V3 scale = V3(1, 1, 1));
    // ...and hides boxes [from, end) behind it if it was placed.
    bool standIn(size_t fromBox, const std::string& id, V3 p, double yaw, std::vector<std::pair<std::string, double>> set = {});

    // ---- Editing: level files and the world editor ------------------------------------
    // The terrain is a 1 m grid of cells over the whole map (gridSize() a side); each has
    // a height, a surface (how it grips) and a paint (how it looks).
    int cellIndex(double x, double z) const;  // the cell under (x, z), -1 off the map
    V3 cellCenter(int id) const;              // (x, its height, z)
    float cellHeight(int id) const { return hgrid[id]; }
    void setCellHeight(int id, float h) { hgrid[id] = h, cellEdits++; }
    uint64_t cellEdits = 0;  // counts the cells changed by hand (heights, surfaces, water): what's cached about how they look is stale
    uint8_t cellSurface(int id) const;
    uint8_t cellPaint(int id) const;
    void setCellSurface(int id, uint8_t surface, uint8_t paintLook);
    void setCellWater(int id, float level);   // -1e9: dry
    // A tree (with its trunk to hit) and a log, as the maps add them.
    void addTree(double x, double z, double height, int kind, float tint = 1);
    // A tree made up elsewhere (base, height, radius, tint, kind): its design settled, and (a classic kind) the species it grows as in
    // the plant biome there, which may make it shorter; its trunk's Pole stood up, as thick and as tall as that stem.
    void plant(Tree t);
    void addLog(V3 a, V3 b, double r);
    // Removes whatever object is nearest (x, z) within r: rocks, trees, logs, boxes,
    // stations. Returns what it removed ("" nothing).
    // onlyKind: only that kind of thing counts (0 rock, 1 tree, 2 log, 3 box, 4 fixture, 6 bush) and distance is to its centre; -1 any.
    std::string removeNear(double x, double z, double r, int onlyKind = -1);
    // A hash of what the map is: every cell's height and water level to 1 cm and its surface, and where every tree, rock,
    // log, box, model and station stands (to 1 cm). Two machines with the same hash have built the same map (the
    // multiplayer world check; the tests' "the map didn't change"). A few ms on today's maps.
    uint64_t landHash() const;
    // The dedicated server's copy (it runs no physics or drawing, only puts a joining player down by the start): what's only drawn
    // (paint, bushes, labels) and the big rocks' convex pieces (their hulls do for that) go. The land hash is the same.
    void trimForServer();
};
