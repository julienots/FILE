// LOST KINGDOM — the continuous open world: regions, terrain field, water, roads, settlements,
// points of interest and chunk streaming.
#pragma once
#include "../engine/core/Math.h"
#include "../engine/core/Noise.h"
#include "../engine/gfx/GL.h"
#include "../engine/gfx/MeshBuilder.h"
#include <vector>
#include <algorithm>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <atomic>
#include <thread>
#include <condition_variable>
#include <deque>
#include <atomic>
#include <functional>

namespace lk {
using namespace agr;

constexpr float WORLD_SIZE = 7680.f;   // 3.0.0: 6144 -> 7680 m (the Titan Mountains in the east); 2.4.0: 4608 -> 6144; old coordinates kept
constexpr float OLD_WORLD_SIZE = 6144.f;   // 3.0.0 the size before the Titans (old coastlines, old save grids)
// 2.4.0 the land is no longer the whole square: the old kingdom plus an eastern strip, and a south-eastern block;
// the south-west stays open sea (the Coral Coast keeps its shore). Distance (m) from (x, z) into the sea border.
inline float landEdgeDistance(float x, float z) {
    float a = std::min(std::min(x, z), std::min(OLD_WORLD_SIZE - x, 4608.f - z));              // north: whole width, down to the old south shore
    float b = std::min(std::min(x - 3500.f, z - 2600.f), std::min(OLD_WORLD_SIZE - x, OLD_WORLD_SIZE - z));   // south-east block
    // 2.8.0 the Lands of Aurora: a big island in the south-west sea, joined to the Coral Coast by a wide isthmus
    // (west of Port-Azur, so the harbour and the lighthouse keep their shore)
    float c = std::min(std::min(x - 200.f, z - 4840.f), std::min(3450.f - x, OLD_WORLD_SIZE - 110.f - z));
    float d = std::min(std::min(x - 740.f, z - 4300.f), std::min(1420.f - x, 5400.f - z));
    // 3.0.0 the Titan Mountains: a long range east of the steppes and of the jungle (one coast with them)
    float e = std::min(std::min(x - 5500.f, z - 260.f), std::min(7470.f - x, 5980.f - z));   // starts well inside the old land: no channel at the seam
    // 3.3.0 the Scarlet Canyons: the southern sea strip, below the jungle and the Titans (one coast with them)
    float f = std::min(std::min(x - 3600.f, z - 5600.f), std::min(7470.f - x, 7460.f - z));
    return std::max(std::max(std::max(a, b), std::max(c, d)), std::max(e, f));
}
constexpr float CHUNK = 32.f;
constexpr int CHUNKS = (int)(WORLD_SIZE / CHUNK);
constexpr float SEA_LEVEL = 0.f;
constexpr float SKY_ISLAND_R = 9.f;   // 2.8.0 radius of a floating island's deck

enum Region : uint8_t { R_GREENHAVEN = 0, R_FROSTHEIM, R_ASHEN, R_ELDERWOOD, R_SHADOWS, R_HIGHCROWNS, R_AMBER, R_CORAL, R_STEPPE, R_JUNGLE, R_AURORA, R_TITANS, R_CANYON /* 3.3.0 */, R_COUNT };   // 3.0.0 + Monts Titans   // 2.8.0 + Terres d'Aurore   // 2.4.0 + Steppes, Jungle
const char* regionName(int r);
const char* regionSubtitle(int r);

struct RegionWeights { float w[R_COUNT]; int dominant; };

enum class PoiType : uint8_t { Village, Castle, Ruins, Cave, Tower, Shrine, Camp, BossArena, Mine, Monastery, Graveyard, ElvenRuins, Farm, Mill, Lake, Volcano, Bridge, Waystone, Temple };

struct Poi {
    std::string id, name;
    PoiType type;
    vec2 pos;
    float radius;          // flattened area
    float height = 0;      // flattened height (computed)
    int region;
    int dungeon = -1;      // entrance to dungeon index
    int boss = -1;         // boss index for arenas
    bool discovered = false;
    bool coastal = false;  // 2.0.0 harbour: kept low so the sea stays where the piers are
    bool hostile = false;  // 3.0.0 enemy fortress: a garrison of the Iron Legion holds it until its warlord falls
    bool city = false;     // 3.0.0 walled city: avenues, alleys, market square, ramparts (see buildPlan)
    bool noLevel = false;  // 3.12.0 not levelled by the terrain (the Faille fortress stands on its own rock spur)
    bool faille = false;   // 3.12.0 the fortress of the Faille du Roi Perdu: its own layout (see buildPlan)
};

struct Road { std::vector<vec2> pts; float width; bool cobble; };
struct River { std::vector<vec2> pts; std::vector<float> surf; float width; };
struct Lake { vec2 c; float r; float level; bool lava; bool frozen; };

// Static collider (in the XZ plane). Circles and oriented boxes.
struct Collider {
    vec2 c; float r = 0;          // circle if hx == 0
    float hx = 0, hz = 0, rot = 0; // oriented box half extents
    float top = 4.f;               // height above base (for jumping onto low things)
    float base = 0;
    uint8_t climb = 0;             // 1 = can be vaulted / climbed
    uint8_t plant = 0;             // 3.13.0 1 = a tree or plant: the camera passes through it (the see-through dither hides it)
};

// A building or structure placed by the world plan (settlements, castles, ruins...).
struct Structure {
    int kind;      // StructureKind (Props.h)
    vec2 pos;
    float rot;
    float scale = 1;
    int variant = 0;
    int region;
    int poi = -1;
    float baseY = -1e9f;   // 2.2.1 levelled ground height under the building (the terrain is flattened to it); -1e9: not levelled
};

// Harvestable / interactive node spawned with chunks.
enum class NodeType : uint8_t { Tree, Rock, IronOre, CopperOre, RareOre, Herb, Crystal, Chest, FishingSpot, Relic, Mushroom, Berries,
    // 2.3.5 more resources
    GoldOre, SilverOre, Coal, Cactus, Shells, Flax, AmberRock, FireRoot, AuroraCrystal /* 2.8.0 */,
    Totem, Orb /* 3.2.0 totems of power, ancient orbs */, NodeTypeCount };
struct NodeSpawn { NodeType type; vec3 pos; float rot; uint32_t uid; int tier; };
// 3.6.0 a tree that can be felled: its slot in the scatter (uid), where it stands and how it was stamped
struct TreeRef { uint32_t uid; vec3 pos; int kind, var; float rot, scale; vec3 tint; };

// 3.13.0 per-chunk index lists (57 600 chunks, most of them empty): one pointer per chunk instead of a
// 24-byte vector header (about 5 MB less for the five tables). Read like a vector of vectors.
class ChunkLists {
public:
    void reset(size_t n) { lists.clear(); lists.shrink_to_fit(); lists.resize(n); }
    size_t size() const { return lists.size(); }
    const std::vector<int>& operator[](size_t i) const { const auto& p = lists[i]; return p ? *p : empty(); }
    void add(size_t i, int v) { auto& p = lists[i]; if (!p) p = std::make_unique<std::vector<int>>(); p->push_back(v); }
    template <class Pred> void removeIf(Pred pred) {
        for (auto& p : lists) if (p) { p->erase(std::remove_if(p->begin(), p->end(), pred), p->end()); if (p->empty()) p.reset(); }
    }
    size_t bytes() const { size_t t = lists.capacity() * sizeof(lists[0]); for (auto& p : lists) if (p) t += sizeof(*p) + p->capacity() * sizeof(int); return t; }
private:
    std::vector<std::unique_ptr<std::vector<int>>> lists;
    static const std::vector<int>& empty() { static const std::vector<int> e; return e; }
};

struct ChunkKey {
    int x, z;
    bool operator==(const ChunkKey& o) const { return x == o.x && z == o.z; }
};
struct ChunkKeyHash { size_t operator()(const ChunkKey& k) const { return (size_t)((uint32_t)k.x * 73856093u) ^ (size_t)((uint32_t)k.z * 19349663u); } };   // 3.13.0 unsigned: the signed product overflowed (UB) past chunk 29

// CPU-side chunk data produced by worker threads.
struct ChunkBuild {
    ChunkKey key;
    int lod = 0;
    MeshBuilder terrain, props, foliage, water, lava;  // foliage = wind-animated batch
    std::vector<InstanceData> grass, flowers, grassNear;   // grassNear: extra clumps drawn only near the hero
    std::vector<InstanceData> tallGrass;                   // 1.9.1 waist-high meadow patches (bend around characters)
    std::vector<InstanceData> wheat;                       // 2.9.1 wheat fields around villages (part around the body)
    std::vector<Collider> colliders;
    std::vector<NodeSpawn> nodes;
    std::vector<TreeRef> trees;    // 3.6.0 trees that can be felled (near LOD)
    std::vector<vec4> lights;      // xyz + kind (lanterns, braziers, lava glow)
    std::vector<vec4> emitters;    // xyz + kind (chimney smoke, fire, waterfall mist, fireflies)
    int region = 0;
    float snow = 0;
    bool liteProps = false;        // use mid-distance prop templates
    std::vector<std::pair<int, mat4>> models;   // imported building models (propModel index, transform)
};

struct Chunk {
    ChunkKey key;
    int lod = -1;
    bool ready = false;
    Mesh terrain, props, foliage, water, lava, grass, flowers, grassNear, tallGrass, wheat, grassFar;
    std::vector<Collider> colliders;
    std::vector<NodeSpawn> nodes;
    std::vector<TreeRef> trees;
    std::vector<vec4> lights, emitters;
    std::vector<std::pair<int, mat4>> models;
    AABB bounds;
    int region = 0;
    float snow = 0;
    double lastUsed = 0;
    void destroy();
};

class World {
public:
    World();
    ~World();
    void buildPlan();  // deterministic: POIs, roads, rivers, lakes, structures (fast)

    // ---- terrain field (thread-safe, pure functions of position) ------------------------------
    RegionWeights regionAt(float x, float z) const;
    int regionId(float x, float z) const { return regionAt(x, z).dominant; }
    float baseHeight(float x, float z, const RegionWeights& rw) const;   // without roads / pois
    float height(float x, float z) const;                                 // final terrain height
    vec3 normal(float x, float z) const;
    float waterLevel(float x, float z, bool* lava = nullptr, bool* frozen = nullptr, vec2* flow = nullptr) const;  // -1e9 if none
    float roadInfluence(float x, float z, bool* cobble = nullptr) const;
    // 1.9.1 tall grass meadows: 0 (none) .. 1 (dense), same answer for the chunk builder and for gameplay
    float tallGrassAmount(float x, float z) const;
    float wheatAmount(float x, float z) const;   // 2.9.1 0..1: inside a wheat field (parcels around the villages of the plains)
    float forestAt(float x, float z) const;   // 1.13.0 tree cover 0..1 (the scatter density), for the forest atmosphere
    // Ground height including walkable structures (bridges, docks)
    float groundHeight(float x, float z) const;
    // 2.8.0 floating islands: the deck under a character at p (only from above: walking under an island does not
    // put you on it). Returns false when p is not over an island deck.
    bool skyDeck(vec3 p, float& deckY) const;
    int geyserNear(vec2 p, float r, float y = 1e9f) const;   // index of a launch geyser within r metres, -1 if none (3.2.0: y picks the deck geysers of the sky islands)
    // 1.11.2 one deck profile for the bridge mesh, the walkable ground and the railings: `along` in metres from
    // the centre (-halfLen..halfLen), returns the world height of the deck top. It meets the road at both ends.
    static float bridgeHalfLen(const Structure& s) { return 8.f * s.scale + 4.f; }
    float bridgeDeck(const Structure& s, float along) const;

    // ---- streaming --------------------------------------------------------------------------
    void startWorkers(int n);
    void stopWorkers();
    void update(vec3 focus, float viewRadius, int uploadBudget, double now);  // main thread
    void forEachVisibleChunk(const std::function<void(Chunk&)>& fn);
    Chunk* chunkAt(float x, float z);
    // fraction (0..1) of the chunks within `radius` of `focus` that are generated and uploaded (cinematics wait
    // for their scenery before fading in)
    float areaReady(vec3 focus, float radius) const;
    size_t loadedChunks() const { return chunks.size(); }
    size_t pendingChunks();
    // 1.9.2 runtime additions (the player's domain): a POI and structures added after the plan was built.
    // Workers are paused while the tables change; the chunks around are rebuilt in place (old meshes stay
    // visible until the new ones are uploaded).
    int addRuntimePoi(const Poi& p);
    int addRuntimeStructure(const Structure& s);
    void resetRuntime();                        // back to the generated plan (new game / load)
    void refreshArea(vec2 c, float r);
    // 3.6.0 felled trees: a stump stands in their place until they grow back
    bool isFelled(uint32_t uid) const { std::shared_lock<std::shared_mutex> l(felledMtx); return felled.count(uid) > 0; }
    void fell(uint32_t uid, float when, vec2 at) { { std::unique_lock<std::shared_mutex> l(felledMtx); felled[uid] = {when, at}; } refreshArea(at, 2.f); }
    int regrowTrees(float now, float after);   // trees felled before now - after grow back
    std::string saveFelled() const;
    void loadFelled(const std::string& line);
    void clearFelled() { std::unique_lock<std::shared_mutex> l(felledMtx); felled.clear(); }
    struct Felled { float when; vec2 at; };
    std::unordered_map<uint32_t, Felled> felled;
    mutable std::shared_mutex felledMtx;
    // 2.4.0 diggable ground: a sparse offset layer over the procedural terrain (1 m grid, one 33x33 grid per
    // chunk that has been dug). Shovel strikes and explosions carve it; height() reads it; saved with the game.
    struct DigGrid { float h[33 * 33] = {}; };
    float digOffset(float x, float z) const;
    float heightNoDig(float x, float z) const;
    bool dig(vec2 c, float radius, float depth, bool explosion);   // false if the ground can't be dug there
    bool canDig(vec2 c, float radius) const;
    std::string saveDigs() const;
    void loadDigs(const std::string& line);   // one "digs" save line
    void clearDigs();
    int dugChunks() const;
    int plannedPois = -1, plannedStructures = -1, workerCount = 0;
    float grassDensity = 1.f;
    bool detailedFoliage = true;   // leaf cards on near trees (off on low-end profiles)
    void unloadAll();
    size_t cpuBytes();
    // 3.13.0 low memory: drops the chunks kept only for hysteresis (beyond the view radius of the last update),
    // never one that can be seen; returns how many were unloaded
    int trimToView();
    vec3 lastFocus{0, 0, 0}; float lastViewRadius = -1.f;   // 3.13.0 estimate of the CPU memory of the loaded chunks, pending builds and plan tables
    void generateChunkSync(ChunkKey k, int lod, ChunkBuild& out) const;
    static void uploadBuild(ChunkBuild& b, Chunk& c);   // 2.2.2 meshes of a build into any chunk (realm scenery)   // used by tests and workers

    // ---- collision ------------------------------------------------------------------------
    // Pushes a circle (pos.xz, radius) out of static colliders; returns true if collided.
    bool collide(vec3& pos, float radius, float feetY, float* stepHeight = nullptr) const;
    bool lineBlocked(vec3 a, vec3 b) const;  // line of sight across structures (AI)
    // Camera collision: is the point inside a building-sized box collider (walls, houses, towers)?
    // Trees, rocks, fences and low props are ignored (the see-through shader fades those instead).
    bool cameraBlocked(vec3 p, float margin) const;
    // 1.6.1: coarse relief of the whole island (and the sea around it) for the horizon, drawn beyond the
    // detailed chunks so mountains are seen from afar. Lowered slightly so it never pokes through them.
    void buildFarMesh(MeshBuilder& out, int res) const;

    // ---- world plan ---------------------------------------------------------------------------
    std::vector<Poi> pois;
    std::vector<Road> roads;
    std::vector<River> rivers;
    std::vector<Lake> lakes;
    std::vector<Structure> structures;
    // 3.2.0 hidden treasures planned once for the whole world: totems of power, ancient orbs, sky chests
    struct Special { uint8_t type; vec3 pos; uint32_t uid; int reward; int region; bool sky = false; };   // type 0 totem, 1 orb, 2 sky chest
    std::vector<Special> specials;
    void planTreasures();
    void settleTreasures();
    ChunkLists chunkStructures;   // per chunk index -> structures
    ChunkLists chunkRoads;        // per chunk index -> road segment ids (packed road<<16|seg)
    const Poi* poiById(const std::string& id) const;
    int nearestPoi(vec2 p, float maxDist, PoiType* typeFilter = nullptr) const;

    // Minimap / world map colour image (generated in the background).
    std::vector<uint8_t> mapImage; int mapRes = 768; std::atomic<bool> mapReady{false};
    void generateMapImage();

    // Modified world state (harvested nodes, opened chests) - owned by save system
    std::unordered_map<uint32_t, double> harvested;  // uid -> respawn time (game seconds), 0 = never
    bool nodeAvailable(uint32_t uid, double gameTime) const;

    // statistics
    std::atomic<int> chunksGenerated{0};
    double genMsTotal = 0;

private:
    std::unordered_map<ChunkKey, std::unique_ptr<Chunk>, ChunkKeyHash> chunks;
    mutable std::shared_mutex digMtx;
    std::unordered_map<int, std::unique_ptr<DigGrid>> digs;      // chunk index -> grid
    std::vector<std::atomic<uint8_t>> digFlag = std::vector<std::atomic<uint8_t>>(CHUNKS * CHUNKS);   // fast path: 0 = never dug
    // job queue
    std::vector<std::thread> workers;
    std::mutex qmtx;
    std::condition_variable qcv;
    std::deque<std::pair<ChunkKey, int>> jobs;
    std::unordered_set<ChunkKey, ChunkKeyHash> inFlight;
    std::deque<std::unique_ptr<ChunkBuild>> done;
    std::atomic<bool> running{false};
    void workerLoop();
    void uploadChunk(ChunkBuild& b);
    float riverInfluence(float x, float z, float& surf, vec2& flow) const;
    float poiFlatten(float x, float z, float h, float& weight) const;
    ChunkLists chunkPois;
    ChunkLists chunkRivers;
    void indexPlan();
    ChunkLists chunkLevel;   // 2.2.1 per chunk: buildings whose levelled pad reaches it
    bool levelReady = false;
    void levelBuildings();
    void resolvePlacement();   // 1.12.0 buildings off the roads, no two buildings in each other
};

// World helpers
inline ChunkKey chunkOf(float x, float z) { return {(int)std::floor(x / CHUNK), (int)std::floor(z / CHUNK)}; }
void addChunkTreasures(const World& w, ChunkKey k, ChunkBuild& out);   // 3.2.0 (Treasures.cpp)
inline int chunkIndex(int cx, int cz) { return (cx < 0 || cz < 0 || cx >= CHUNKS || cz >= CHUNKS) ? -1 : cz * CHUNKS + cx; }
float distToSegment(vec2 p, vec2 a, vec2 b, float* t = nullptr);

}  // namespace lk
