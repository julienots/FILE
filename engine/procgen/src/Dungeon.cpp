#include "agr/procgen/Dungeon.hpp"

#include <algorithm>
#include <deque>
#include <memory>

#include "agr/procgen/Noise.hpp"

namespace agr::procgen {

namespace {

struct Node {
    i32 x, y, w, h;
    std::unique_ptr<Node> a, b;
    i32 room = -1;
};

class Builder {
public:
    Builder(const DungeonSettings& s, Dungeon& d) : m_s(s), m_d(d), m_rng(s.seed, 0xD06E0Du) {}

    void split(Node& n, i32 depth) {
        const i32 minLeaf = m_s.minRoom + 3;  // room + walls + a cell of margin
        if (depth >= m_s.maxDepth || (n.w < minLeaf * 2 && n.h < minLeaf * 2)) return;
        bool horizontal = m_rng.chance(0.5f);
        if (n.w > n.h * 5 / 4) horizontal = false;
        else if (n.h > n.w * 5 / 4) horizontal = true;
        const i32 extent = horizontal ? n.h : n.w;
        if (extent < minLeaf * 2) {
            horizontal = !horizontal;
            if ((horizontal ? n.h : n.w) < minLeaf * 2) return;
        }
        const i32 e = horizontal ? n.h : n.w;
        const i32 cut = m_rng.rangeInt(minLeaf, e - minLeaf);
        if (horizontal) {
            n.a = std::make_unique<Node>(Node{n.x, n.y, n.w, cut, nullptr, nullptr, -1});
            n.b = std::make_unique<Node>(Node{n.x, n.y + cut, n.w, n.h - cut, nullptr, nullptr, -1});
        } else {
            n.a = std::make_unique<Node>(Node{n.x, n.y, cut, n.h, nullptr, nullptr, -1});
            n.b = std::make_unique<Node>(Node{n.x + cut, n.y, n.w - cut, n.h, nullptr, nullptr, -1});
        }
        split(*n.a, depth + 1);
        split(*n.b, depth + 1);
    }

    void makeRooms(Node& n) {
        if (n.a) {
            makeRooms(*n.a);
            makeRooms(*n.b);
            return;
        }
        const i32 maxW = std::min(m_s.maxRoom, n.w - 2), maxH = std::min(m_s.maxRoom, n.h - 2);
        if (maxW < m_s.minRoom || maxH < m_s.minRoom) {
            // Tiny leaf: still give it a small room so the partition is not wasted.
            if (n.w < 5 || n.h < 5) return;
        }
        const i32 w = m_rng.rangeInt(std::min(m_s.minRoom, std::max(3, maxW)), std::max(3, maxW));
        const i32 h = m_rng.rangeInt(std::min(m_s.minRoom, std::max(3, maxH)), std::max(3, maxH));
        const i32 x = n.x + m_rng.rangeInt(1, std::max(1, n.w - w - 1));
        const i32 y = n.y + m_rng.rangeInt(1, std::max(1, n.h - h - 1));
        n.room = static_cast<i32>(m_d.rooms.size());
        m_d.rooms.push_back({x, y, w, h});
        for (i32 yy = y; yy < y + h; ++yy)
            for (i32 xx = x; xx < x + w; ++xx) set(xx, yy, DungeonCell::Floor);
    }

    /// A room of the subtree (random leaf), for connecting partitions.
    i32 anyRoom(const Node& n) {
        if (!n.a) return n.room;
        const bool first = m_rng.chance(0.5f);
        i32 r = anyRoom(first ? *n.a : *n.b);
        if (r < 0) r = anyRoom(first ? *n.b : *n.a);
        return r;
    }

    void connect(Node& n) {
        if (!n.a) return;
        connect(*n.a);
        connect(*n.b);
        const i32 ra = closestRoomTo(*n.a, *n.b), rb = closestRoomTo(*n.b, *n.a);
        if (ra >= 0 && rb >= 0) corridor(m_d.rooms[ra], m_d.rooms[rb]);
    }

    /// The room of `from` nearest to the centre of `to` (short, natural corridors).
    i32 closestRoomTo(const Node& from, const Node& to) {
        std::vector<i32> rooms;
        collect(from, rooms);
        const i32 cx = to.x + to.w / 2, cy = to.y + to.h / 2;
        i32 best = -1, bestD = 1 << 30;
        for (i32 r : rooms) {
            const DungeonRoom& R = m_d.rooms[r];
            const i32 d = std::abs(R.centerX() - cx) + std::abs(R.centerY() - cy);
            if (d < bestD) bestD = d, best = r;
        }
        return best;
    }

    void collect(const Node& n, std::vector<i32>& out) {
        if (!n.a) {
            if (n.room >= 0) out.push_back(n.room);
            return;
        }
        collect(*n.a, out);
        collect(*n.b, out);
    }

    void corridor(const DungeonRoom& A, const DungeonRoom& B) {
        i32 x0 = A.centerX(), y0 = A.centerY();
        const i32 x1 = B.centerX(), y1 = B.centerY();
        const bool horizontalFirst = m_rng.chance(0.5f);
        auto carveH = [&](i32 xa, i32 xb, i32 y) {
            for (i32 x = std::min(xa, xb); x <= std::max(xa, xb); ++x) carve(x, y);
        };
        auto carveV = [&](i32 ya, i32 yb, i32 x) {
            for (i32 y = std::min(ya, yb); y <= std::max(ya, yb); ++y) carve(x, y);
        };
        if (horizontalFirst) {
            carveH(x0, x1, y0);
            carveV(y0, y1, x1);
        } else {
            carveV(y0, y1, x0);
            carveH(x0, x1, y1);
        }
        (void)x0;
    }

    void carve(i32 x, i32 y) {
        const i32 w = std::clamp(m_s.corridorWidth, 1, 3);
        for (i32 dy = 0; dy < w; ++dy)
            for (i32 dx = 0; dx < w; ++dx) {
                const i32 cx = x + dx - (w - 1) / 2, cy = y + dy - (w - 1) / 2;
                if (cx < 1 || cy < 1 || cx >= m_d.width - 1 || cy >= m_d.height - 1) continue;
                if (get(cx, cy) == DungeonCell::Empty) set(cx, cy, DungeonCell::Corridor);
            }
    }

    DungeonCell get(i32 x, i32 y) const { return m_d.at(x, y); }
    void set(i32 x, i32 y, DungeonCell c) {
        if (x >= 0 && y >= 0 && x < m_d.width && y < m_d.height) m_d.cells[static_cast<usize>(y) * m_d.width + x] = c;
    }

    const DungeonSettings& m_s;
    Dungeon& m_d;
    Random m_rng;
};

bool inRoom(const DungeonRoom& r, i32 x, i32 y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

} // namespace

std::vector<i32> dungeonDistances(const Dungeon& d, i32 fx, i32 fy) {
    std::vector<i32> dist(d.cells.size(), -1);
    if (!Dungeon::walkable(d.at(fx, fy))) return dist;
    std::deque<std::array<i32, 2>> q;
    dist[static_cast<usize>(fy) * d.width + fx] = 0;
    q.push_back({fx, fy});
    static constexpr i32 kOff[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    while (!q.empty()) {
        const auto [x, y] = q.front();
        q.pop_front();
        const i32 base = dist[static_cast<usize>(y) * d.width + x];
        for (const auto& o : kOff) {
            const i32 nx = x + o[0], ny = y + o[1];
            if (!Dungeon::walkable(d.at(nx, ny))) continue;
            i32& nd = dist[static_cast<usize>(ny) * d.width + nx];
            if (nd >= 0) continue;
            nd = base + 1;
            q.push_back({nx, ny});
        }
    }
    return dist;
}

bool dungeonConnected(const Dungeon& d) {
    if (d.rooms.empty()) return false;
    const DungeonRoom& s = d.rooms[static_cast<usize>(d.startRoom)];
    const auto dist = dungeonDistances(d, s.centerX(), s.centerY());
    for (usize i = 0; i < d.cells.size(); ++i)
        if (Dungeon::walkable(d.cells[i]) && dist[i] < 0) return false;
    return true;
}

Dungeon generateDungeon(const DungeonSettings& in) {
    DungeonSettings s = in;
    s.width = std::clamp(s.width, 8, 512);
    s.height = std::clamp(s.height, 8, 512);
    s.minRoom = std::clamp(s.minRoom, 3, 64);
    s.maxRoom = std::clamp(s.maxRoom, s.minRoom, 64);
    s.maxDepth = std::clamp(s.maxDepth, 1, 10);
    Dungeon d;
    d.width = s.width, d.height = s.height;
    d.cells.assign(static_cast<usize>(d.width) * d.height, DungeonCell::Empty);
    Builder b(s, d);
    Node root{0, 0, d.width, d.height, nullptr, nullptr, -1};
    b.split(root, 0);
    b.makeRooms(root);
    if (d.rooms.empty()) {  // map too small for the settings: one room filling it
        const DungeonRoom r{1, 1, d.width - 2, d.height - 2};
        d.rooms.push_back(r);
        for (i32 y = r.y; y < r.y + r.h; ++y)
            for (i32 x = r.x; x < r.x + r.w; ++x) b.set(x, y, DungeonCell::Floor);
    }
    b.connect(root);
    // Extra loops: join some rooms to their nearest non-adjacent neighbour.
    Random rng(s.seed, 0x100Fu);
    const i32 extra = static_cast<i32>(static_cast<float>(d.rooms.size()) * std::clamp(s.loops, 0.0f, 1.0f) + 0.5f);
    for (i32 k = 0; k < extra && d.rooms.size() > 2; ++k) {
        const i32 a = rng.rangeInt(0, static_cast<i32>(d.rooms.size()) - 1);
        i32 best = -1, bestD = 1 << 30;
        for (i32 j = 0; j < static_cast<i32>(d.rooms.size()); ++j) {
            if (j == a) continue;
            const i32 dd = std::abs(d.rooms[j].centerX() - d.rooms[a].centerX()) + std::abs(d.rooms[j].centerY() - d.rooms[a].centerY());
            if (dd < bestD && rng.chance(0.7f)) bestD = dd, best = j;
        }
        if (best >= 0) b.corridor(d.rooms[static_cast<usize>(a)], d.rooms[static_cast<usize>(best)]);
    }
    // Doors: corridor cells touching a room floor, at the room's border.
    for (i32 y = 1; y < d.height - 1; ++y)
        for (i32 x = 1; x < d.width - 1; ++x) {
            if (d.at(x, y) != DungeonCell::Corridor) continue;
            const bool hFloor = d.at(x - 1, y) == DungeonCell::Floor || d.at(x + 1, y) == DungeonCell::Floor;
            const bool vFloor = d.at(x, y - 1) == DungeonCell::Floor || d.at(x, y + 1) == DungeonCell::Floor;
            // A doorway sits between two walls (or room edges), not in the open.
            const bool hWalls = !Dungeon::walkable(d.at(x, y - 1)) && !Dungeon::walkable(d.at(x, y + 1));
            const bool vWalls = !Dungeon::walkable(d.at(x - 1, y)) && !Dungeon::walkable(d.at(x + 1, y));
            if ((hFloor && hWalls) || (vFloor && vWalls)) b.set(x, y, DungeonCell::Door);
        }
    // Walls around everything walkable (8 neighbours).
    for (i32 y = 0; y < d.height; ++y)
        for (i32 x = 0; x < d.width; ++x) {
            if (d.at(x, y) != DungeonCell::Empty) continue;
            bool near = false;
            for (i32 dy = -1; dy <= 1 && !near; ++dy)
                for (i32 dx = -1; dx <= 1 && !near; ++dx) near = Dungeon::walkable(d.at(x + dx, y + dy));
            if (near) b.set(x, y, DungeonCell::Wall);
        }
    // Start: the room nearest a corner; exit: the farthest room by walking distance.
    i32 bestStart = 0, bestCorner = 1 << 30;
    for (i32 i = 0; i < static_cast<i32>(d.rooms.size()); ++i) {
        const i32 c = d.rooms[i].centerX() + d.rooms[i].centerY();
        if (c < bestCorner) bestCorner = c, bestStart = i;
    }
    d.startRoom = d.exitRoom = bestStart;
    const auto dist = dungeonDistances(d, d.rooms[bestStart].centerX(), d.rooms[bestStart].centerY());
    i32 far = -1;
    for (i32 i = 0; i < static_cast<i32>(d.rooms.size()); ++i) {
        const i32 dd = dist[static_cast<usize>(d.rooms[i].centerY()) * d.width + d.rooms[i].centerX()];
        if (dd > far) far = dd, d.exitRoom = i;
    }
    // Spawns: random free floor cells of each room (not the start), a treasure in dead-end-ish rooms.
    Random sr(s.seed, 0x59A3u);
    for (i32 i = 0; i < static_cast<i32>(d.rooms.size()); ++i) {
        if (i == d.startRoom) continue;
        const DungeonRoom& r = d.rooms[i];
        const i32 count = std::max(i == d.exitRoom ? 2 : 0, static_cast<i32>(static_cast<float>(r.w * r.h) * std::max(0.0f, s.spawnDensity) + sr.uniform()));
        for (i32 k = 0; k < count; ++k) {
            const i32 x = sr.rangeInt(r.x + 1, std::max(r.x + 1, r.x + r.w - 2)), y = sr.rangeInt(r.y + 1, std::max(r.y + 1, r.y + r.h - 2));
            bool taken = false;
            for (const DungeonSpawn& sp : d.spawns) taken |= sp.x == x && sp.y == y;
            if (!taken && inRoom(r, x, y)) d.spawns.push_back({x, y, i, k == 0 && sr.chance(0.35f)});
        }
    }
    return d;
}

} // namespace agr::procgen
