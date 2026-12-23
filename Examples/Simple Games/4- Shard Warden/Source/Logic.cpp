#include "Logic.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace ShardWarden {

namespace {
const float PI_F = 3.14159265358979f;

const EnemyArchetype ARCHETYPES[(int)EnemyKind::Count] = {
    //  name       hp atk spd  vis rng xp  color
    {"Grunt",      3, 1, 100,  6, 1, 2, 0xff4a5a},
    {"Skitter",    2, 1, 150,  8, 1, 2, 0xffa030},
    {"Brute",      7, 3,  60,  5, 1, 5, 0xb060ff},
    {"Spitter",    3, 2, 100,  8, 6, 3, 0x50f090},
    {"Shieldbearer",5, 2, 80,  6, 1, 5, 0x5aa0ff},
    {"Splitter",   3, 1, 100,  6, 1, 4, 0xff60c8},
    {"Lurker",     3, 2, 100,  7, 1, 4, 0x30e0d0},
    {"Spiker",     5, 1,  70,  5, 1, 5, 0xe8e040},
    {"Blinker",    2, 2, 100,  8, 1, 4, 0xd8d8ff},
    {"Nest",       8, 0, 100,  6, 0, 10, 0xb02840},
    {"Duelist",    4, 2, 100,  7, 1, 5, 0xff7050},
    {"Anchor",     6, 1,  60,  6, 1, 6, 0x90a8c0},
};

const Vec2i DIAG4[4] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

Vec2i dominantDir(Vec2i d) {
    if(d.x == 0 && d.y == 0) return {-1, 0};
    return std::abs(d.x) >= std::abs(d.y) ? Vec2i{(d.x > 0) - (d.x < 0), 0} : Vec2i{0, (d.y > 0) - (d.y < 0)};
}

const Vec2i DIRS4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

int manhattan(Vec2i a, Vec2i b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y); }

int sign(int v) { return (v > 0) - (v < 0); }

float approach(float k, float dt) { return 1.f - std::exp(-k * dt); }
} // namespace

const EnemyArchetype &Archetype(EnemyKind k) { return ARCHETYPES[(int)k]; }

const char *UpgradeName(Upgrade u) {
    switch(u) {
    case Upgrade::MultiShot: return "Multi Shot";
    case Upgrade::Vampiric:  return "Vampiric Shards";
    case Upgrade::Lance:     return "Lance";
    case Upgrade::HeavyBolts: return "Heavy Bolts";
    case Upgrade::Shrapnel:  return "Shrapnel";
    case Upgrade::Momentum:  return "Momentum";
    default: return "?";
    }
}

const char *UpgradeDesc(Upgrade u) {
    switch(u) {
    case Upgrade::MultiShot: return "Auto-fire adds diagonals; further ranks add bolt damage";
    case Upgrade::Vampiric:  return "Regenerate +1 HP per melee kill (stacks)";
    case Upgrade::Lance:     return "Pierce through +1 extra enemy per bump";
    case Upgrade::HeavyBolts: return "+1 damage for your Space-volley bolts";
    case Upgrade::Shrapnel:  return "Kills chip & daze neighbours (never kills)";
    case Upgrade::Momentum:  return "Pierce speed bonus lasts longer and is stronger";
    default: return "";
    }
}

int Player::PierceCount() const { return 1 + upgrades[(int)Upgrade::Lance]; }

// ============================================================================
Game::Game(unsigned seed) : rng(seed) {
    ClearArena(12, 10);
}

int Game::rnd(int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); }
float Game::rndf(float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); }

void Game::message(const std::string &m) {
    lastMessage = m;
    messageTimer = 2.5f;
}

Tile Game::At(Vec2i p) const {
    if(!InBounds(p)) return Tile::Wall;
    return tiles[p.y * w + p.x];
}

void Game::SetTile(Vec2i p, Tile t) {
    if(InBounds(p)) tiles[p.y * w + p.x] = t;
}

bool Game::Walkable(Vec2i p) const { return InBounds(p) && At(p) != Tile::Wall; }

Enemy *Game::EnemyAt(Vec2i p) {
    for(auto &e : enemies)
        if(e.alive && e.pos == p) return &e;
    return nullptr;
}

Enemy *Game::EnemyById(int id) {
    for(auto &e : enemies)
        if(e.id == id) return &e;
    return nullptr;
}

int Game::AliveEnemies() const {
    int n = 0;
    for(auto &e : enemies) n += e.alive ? 1 : 0;
    return n;
}

bool Game::LineOfSight(Vec2i a, Vec2i b) const {
    int dx = std::abs(b.x - a.x), dy = -std::abs(b.y - a.y);
    int sx = a.x < b.x ? 1 : -1, sy = a.y < b.y ? 1 : -1;
    int err = dx + dy;
    Vec2i p = a;
    while(p != b) {
        int e2 = 2 * err;
        if(e2 >= dy) { err += dy; p.x += sx; }
        if(e2 <= dx) { err += dx; p.y += sy; }
        if(p != b && At(p) == Tile::Wall) return false;
    }
    return true;
}

bool Game::CanSee(const Enemy &e, Vec2i target) const {
    int dx = target.x - e.pos.x, dy = target.y - e.pos.y;
    if(dx * dx + dy * dy > e.vision * e.vision) return false;
    return LineOfSight(e.pos, target);
}

void Game::RefreshAwareness() {
    for(auto &e : enemies) e.seesPlayer = e.alive && CanSee(e, player.pos);
}

std::vector<const Enemy *> Game::AlertedEnemies() const {
    std::vector<const Enemy *> out;
    for(auto &e : enemies)
        if(e.alive && e.seesPlayer) out.push_back(&e);
    return out;
}

// ---------------------------------------------------------------------------
void Game::ClearArena(int aw, int ah) {
    w = aw; h = ah;
    tiles.assign(w * h, Tile::Floor);
    for(int x = 0; x < w; ++x) { SetTile({x, 0}, Tile::Wall); SetTile({x, h - 1}, Tile::Wall); }
    for(int y = 0; y < h; ++y) { SetTile({0, y}, Tile::Wall); SetTile({w - 1, y}, Tile::Wall); }
    enemies.clear();
    bullets.clear();
    particles.clear();
    debris.clear();
    pendingSpawns.clear();
    rallyActive = false;
    rallyTurns = 0;
    lastAlarmSoundTurn = -1000;
    phase = Phase::Play;
    SetPlayerPos({1, 1});
}

void Game::SetPlayerPos(Vec2i p) {
    player.pos = p;
    player.vis = {(float)p.x, (float)p.y};
    camera.center = camera.target = {p.x + 0.5f, p.y + 0.5f};
    RefreshAwareness();
}

Enemy &Game::SpawnEnemy(EnemyKind kind, Vec2i pos) {
    const auto &a = Archetype(kind);
    Enemy e;
    e.id = nextId++;
    e.kind = kind;
    e.pos = pos;
    e.hp = e.maxHp = a.hp + (depth > 3 ? (depth - 3) / 2 : 0);
    e.atk = a.atk;
    e.speed = a.speed;
    e.vision = a.vision;
    e.range = a.range;
    e.vis = {(float)pos.x, (float)pos.y};
    e.facing = dominantDir(player.pos - pos);
    enemies.push_back(e);
    enemies.back().seesPlayer = CanSee(enemies.back(), player.pos);
    return enemies.back();
}

void Game::NewRun() {
    player = Player();
    depth = 1;
    turn = 0;
    pendingLevelUps = 0;
    bounceCount = pierceCount = infightCount = 0;
    reportCount = 0;
    phase = Phase::Play;
    GenerateFloor();
    message("Depth 1 - pierce them all!");
}

void Game::GenerateFloor() {
    const int count = EnemyCountForFloor();
    // Bigger crowds get a bigger arena.
    const int extra = std::max(0, count - 15);
    ClearArena(30 + extra / 2, 22 + extra / 3);
    // Pillar blobs (density kept constant as the map grows)
    int blobs = (26 + rnd(0, 10)) * (w * h) / (30 * 22);
    for(int i = 0; i < blobs; ++i) {
        int bw = rnd(1, 3), bh = rnd(1, 3);
        int bx = rnd(2, w - 3 - bw), by = rnd(2, h - 3 - bh);
        for(int y = by; y < by + bh; ++y)
            for(int x = bx; x < bx + bw; ++x) SetTile({x, y}, Tile::Wall);
    }
    Vec2i start{rnd(2, 4), rnd(3, h - 4)};
    for(int y = -1; y <= 1; ++y)
        for(int x = -1; x <= 1; ++x)
            if(InBounds(start + Vec2i{x, y}) && start.x + x > 0 && start.y + y > 0 &&
               start.x + x < w - 1 && start.y + y < h - 1)
                SetTile(start + Vec2i{x, y}, Tile::Floor);

    // Flood fill: unreachable floor becomes wall; remember distances
    std::vector<int> dist(w * h, -1);
    std::queue<Vec2i> q;
    q.push(start);
    dist[start.y * w + start.x] = 0;
    Vec2i far = start;
    while(!q.empty()) {
        Vec2i c = q.front(); q.pop();
        if(dist[c.y * w + c.x] > dist[far.y * w + far.x]) far = c;
        for(auto d : DIRS4) {
            Vec2i n = c + d;
            if(Walkable(n) && dist[n.y * w + n.x] < 0) {
                dist[n.y * w + n.x] = dist[c.y * w + c.x] + 1;
                q.push(n);
            }
        }
    }
    std::vector<Vec2i> spawnable;
    for(int y = 0; y < h; ++y)
        for(int x = 0; x < w; ++x) {
            int d = dist[y * w + x];
            if(At({x, y}) == Tile::Floor && d < 0) SetTile({x, y}, Tile::Wall);
            else if(d >= 7) spawnable.push_back({x, y});
        }
    SetTile(far, Tile::Stairs);
    SetPlayerPos(start);
    player.speedBonus = 0;
    player.speedBonusTurns = 0;

    std::shuffle(spawnable.begin(), spawnable.end(), rng);
    for(int i = 0; i < count && i < (int)spawnable.size(); ++i) {
        if(spawnable[i] == far) continue;
        auto weight = [&](EnemyKind k) -> int {
            const int d = depth;
            switch(k) {
            case EnemyKind::Grunt:        return 40;
            case EnemyKind::Skitter:      return 18 + d * 3;
            case EnemyKind::Brute:        return d >= 2 ? 8 + d * 4 : 0;
            case EnemyKind::Spitter:      return 14 + d * 3;
            case EnemyKind::Shieldbearer: return d >= 4 ? 6 + d * 2 : 0;
            case EnemyKind::Splitter:     return d >= 6 ? 6 + d * 2 : 0;
            case EnemyKind::Lurker:       return d >= 8 ? 5 + d * 2 : 0;
            case EnemyKind::Spiker:       return d >= 10 ? 4 + d * 2 : 0;
            case EnemyKind::Blinker:      return d >= 12 ? 4 + d * 2 : 0;
            // Speed counters: show up more the more reach you've built.
            case EnemyKind::Duelist:      return d >= 9 ? 4 + d * 2 + std::max(0, player.speed - 2) * 8 : 0;
            case EnemyKind::Anchor:       return d >= 11 ? 3 + d + std::max(0, player.speed - 2) * 6 : 0;
            default:                      return 0; // Nests are placed separately
            }
        };
        int total = 0;
        for(int k = 0; k < (int)EnemyKind::Count; ++k) total += weight((EnemyKind)k);
        int r = rnd(0, total - 1);
        EnemyKind kind = EnemyKind::Grunt;
        for(int k = 0; k < (int)EnemyKind::Count; ++k) {
            r -= weight((EnemyKind)k);
            if(r < 0) { kind = (EnemyKind)k; break; }
        }
        SpawnEnemy(kind, spawnable[i]);
    }
    // Nests hide out of sight of the entrance, deep in the floor.
    if(depth >= 15) {
        int nests = std::min(4, 1 + (depth - 15) / 5), placed = 0;
        for(int pass = 0; pass < 2 && placed < nests; ++pass)
            for(int j = std::min(count, (int)spawnable.size()); j < (int)spawnable.size() && placed < nests; ++j) {
                Vec2i p = spawnable[j];
                if(p == far || EnemyAt(p)) continue;
                if(pass == 0 && (LineOfSight(start, p) || dist[p.y * w + p.x] < 12)) continue;
                SpawnEnemy(EnemyKind::Nest, p);
                placed++;
            }
    }
    RefreshAwareness();
    camera.zoom = camera.targetZoom = 1.f;
}

int Game::EnemyCountForFloor() const {
    // Scales with both dungeon depth and the player's level so a strong build
    // keeps facing a crowd.
    return std::min(5 + depth * 2 + (player.level - 1) * 3, 45);
}

// ---------------------------------------------------------------------------
TurnReport Game::Move(Vec2i dir) {
    TurnReport rep;
    if(phase != Phase::Play) return rep;
    if(!Walkable(player.pos + dir)) return rep; // bumping walls costs nothing

    // Reach: the first enemy within SPEED tiles along a clear line can be attacked.
    const int reach = Reach();
    Enemy *e = nullptr;
    int dist = 0;
    for(int k = 1; k <= reach; ++k) {
        Vec2i t = player.pos + dir * k;
        if(!Walkable(t)) break;
        if((e = EnemyAt(t))) { dist = k; break; }
    }
    Vec2i target = e ? e->pos : player.pos + dir;

    rep.acted = true;
    if(e && e->kind == EnemyKind::Duelist && dist >= 2 && e->stun == 0) {
        // Parry: long lunges are read and countered. Close the distance first.
        player.bounce = 1.f;
        player.bounceDir = dir;
        player.bounceDist = (dist - 1) + 0.45f;
        camera.shake = std::max(camera.shake, 0.55f);
        e->hitFlash = 0.5f;
        e->lunge = 1.f;
        e->lungeDir = Vec2i{-dir.x, -dir.y};
        burst({e->pos.x + 0.5f - dir.x * 0.4f, e->pos.y + 0.5f - dir.y * 0.4f}, 0xff9070, 14, 3.f, 0.4f);
        rep.bounced = true;
        bounceCount++;
        Sound(Sfx::Block);
        damagePlayer(e->atk, rep);
        message("Parried! Duelists must be fought up close");
    } else if(e && ShieldBlocks(*e, dir)) {
        // Shield up and facing us: the lunge glances off, no damage.
        player.bounce = 1.f;
        player.bounceDir = dir;
        player.bounceDist = (dist - 1) + 0.45f;
        camera.shake = std::max(camera.shake, 0.5f);
        e->hitFlash = 0.5f;
        burst({e->pos.x + 0.5f - dir.x * 0.4f, e->pos.y + 0.5f - dir.y * 0.4f}, 0xb0d8ff, 12, 3.f, 0.4f);
        rep.bounced = true;
        bounceCount++;
        Sound(Sfx::Block);
        if(++e->shieldCracks >= SHIELD_CRACKS_TO_BREAK) {
            // Guard break: the shield shatters for a few turns.
            e->shieldCracks = 0;
            e->shieldDown = SHIELD_BROKEN_TURNS + 1; // +1: survives this turn's tick
            burst({e->pos.x + 0.5f, e->pos.y + 0.5f}, 0xb0d8ff, 30, 5.f, 0.7f);
            Sound(Sfx::Shatter);
            message("Shield broken!");
        }
    } else if(e) {
        // Lunge + bump attack
        const bool thorny = e->kind == EnemyKind::Spiker;
        damageEnemy(*e, player.atk, -1, true);
        if(thorny) damagePlayer(ThornDamage(), rep);
        if(e->alive) {
            // Not lethal: bounce back to the tile we lunged from
            player.bounce = 1.f;
            player.bounceDir = dir;
            player.bounceDist = (dist - 1) + 0.45f;
            camera.shake = std::max(camera.shake, 0.45f);
            rep.bounced = true;
            bounceCount++;
            Sound(Sfx::Bounce);
        } else {
            // Lethal: pierce through, possibly through several enemies
            rep.pierced = true;
            rep.kills++;
            pierceCount++;
            Sound(Sfx::Pierce);
            // Carry through up to REACH tiles behind the victim.
            Vec2i landing = target;
            int piercesLeft = player.PierceCount() - 1;
            Vec2i next = target + dir;
            for(int step = 0; step < reach; ++step) {
                if(!Walkable(next)) break;
                Enemy *n = EnemyAt(next);
                if(!n) { landing = next; next = next + dir; continue; }
                if(piercesLeft <= 0) break;
                if(ShieldBlocks(*n, dir) || (n->kind == EnemyKind::Duelist && n->stun == 0)) { camera.shake = std::max(camera.shake, 0.4f); break; }
                const bool thornyN = n->kind == EnemyKind::Spiker;
                damageEnemy(*n, player.atk, -1, true);
                if(thornyN) damagePlayer(ThornDamage(), rep);
                if(n->alive) { camera.shake = std::max(camera.shake, 0.3f); break; }
                rep.kills++;
                piercesLeft--;
                landing = next;
                next = next + dir;
                step = -1; // carry REACH tiles past the latest victim
            }
            player.pos = landing;
            int mom = player.upgrades[(int)Upgrade::Momentum];
            player.speedBonus = 1 + mom;
            player.speedBonusTurns = 3 + 2 * mom;
            camera.shake = std::max(camera.shake, 0.15f);
        }
    } else {
        player.pos = target;
        Sound(Sfx::Step);
    }
    flushSpawns(); // e.g. Splitter fragments burst out around where we landed

    if(player.hp > 0 && At(player.pos) == Tile::Stairs) {
        depth++;
        GenerateFloor();
        Sound(Sfx::Descend);
        message("Depth " + std::to_string(depth));
        return rep;
    }
    worldTurn(rep, false); // moving never fires
    return rep;
}

TurnReport Game::Wait() {
    TurnReport rep;
    if(phase != Phase::Play) return rep;
    rep.acted = true;
    worldTurn(rep, true); // standing still (Space) fires the cross volley
    return rep;
}

void Game::worldTurn(TurnReport &rep, bool volley) {
    advanceBullets(rep);
    enemiesAct(rep);
    flushSpawns();
    if(volley && autoFire && player.hp > 0) autoFireVolley();
    if(rallyActive && --rallyTurns <= 0) rallyActive = false;
    if(player.speedBonusTurns > 0 && --player.speedBonusTurns == 0) player.speedBonus = 0;
    cleanup();
    turn++;
    RefreshAwareness();
    if(player.hp <= 0) {
        player.hp = 0;
        phase = Phase::Dead;
        Sound(Sfx::Death);
        burst({player.pos.x + 0.5f, player.pos.y + 0.5f}, 0x40e0ff, 60, 5.f, 1.2f);
        message("You shattered...");
    } else if(pendingLevelUps > 0 && phase == Phase::Play) {
        if(AutoPickActive()) AutoLevelUp();            // no pause: keep the rhythm
        else phase = Phase::ChooseStat;
    }
}

void Game::cleanup() {
    enemies.erase(std::remove_if(enemies.begin(), enemies.end(), [](const Enemy &e) { return !e.alive; }),
                  enemies.end());
    bullets.erase(std::remove_if(bullets.begin(), bullets.end(), [](const Bullet &b) { return !b.alive; }),
                  bullets.end());
}

// ---------------------------------------------------------------------------
// Bullets: everything moves only when the world takes a turn.
namespace {
} // namespace

void Game::advanceBullets(TurnReport &rep) {
    auto checkHit = [&](Bullet &b) -> bool {
        if(b.ownerId == -1) {
            if(Enemy *e = EnemyAt(b.pos)) {
                damageEnemy(*e, b.damage, -1, true, true);
                b.alive = false;
                return true;
            }
        } else {
            if(b.pos == player.pos) {
                damagePlayer(b.damage, rep);
                b.alive = false;
                return true;
            }
            Enemy *e = EnemyAt(b.pos);
            if(e && e->id != b.ownerId) {
                damageEnemy(*e, b.damage, b.ownerId, false, true);
                b.alive = false;
                return true;
            }
        }
        return false;
    };
    // Index loop: hits may shatter enemies but never add bullets.
    for(size_t i = 0; i < bullets.size(); ++i) {
        Bullet &b = bullets[i];
        if(!b.alive) continue;
        if(checkHit(b)) continue; // something walked into the bolt
        for(int s = 0; s < b.speed && b.alive; ++s) {
            Vec2i n = b.pos + b.dir;
            if(!Walkable(n)) {
                b.alive = false;
                burst({n.x + 0.5f - b.dir.x * 0.5f, n.y + 0.5f - b.dir.y * 0.5f}, 0xffe0a0, 4, 2.f, 0.3f);
                break;
            }
            b.pos = n;
            checkHit(b); // bolts fly until they hit a wall or a body
        }
    }
}

void Game::autoFireVolley() {
    std::vector<Vec2i> dirs(DIRS4, DIRS4 + 4);
    int ms = player.upgrades[(int)Upgrade::MultiShot];
    if(ms >= 1) {
        dirs.push_back({1, 1}); dirs.push_back({1, -1});
        dirs.push_back({-1, 1}); dirs.push_back({-1, -1});
    }
    // Bolt damage is independent of ATK (ATK is a melee-only stat).
    int dmg = 1 + std::max(0, ms - 1) + player.upgrades[(int)Upgrade::HeavyBolts];
    Sound(Sfx::Shoot);
    for(auto d : dirs) {
        Vec2i first = player.pos + d;
        if(!Walkable(first)) continue;
        Bullet b;
        b.id = nextId++;
        b.pos = first;
        b.dir = d;
        b.ownerId = -1;
        b.damage = dmg;
        b.speed = 2;
        b.vis = {player.pos.x + d.x * 0.4f, player.pos.y + d.y * 0.4f};
        if(Enemy *e = EnemyAt(first)) {
            damageEnemy(*e, dmg, -1, true, true);
            burst({first.x + 0.5f, first.y + 0.5f}, 0x80fff0, 6, 2.5f, 0.3f);
            continue;
        }
        bullets.push_back(b);
    }
}

// ---------------------------------------------------------------------------
void Game::enemiesAct(TurnReport &rep) {
    const int pspd = ENEMY_TEMPO;
    for(size_t i = 0; i < enemies.size(); ++i) {
        if(!enemies[i].alive) continue;
        if(enemies[i].blinkCd > 0) enemies[i].blinkCd--;
        if(enemies[i].shieldTurnCd > 0) enemies[i].shieldTurnCd--;
        if(enemies[i].shieldDown > 0) enemies[i].shieldDown--;
        if(enemies[i].stun > 0) {
            enemies[i].stun--;
            enemies[i].energy = 0;
            continue;
        }
        enemies[i].energy += enemies[i].speed;
        int actions = 0;
        while(enemies[i].alive && player.hp > 0 && enemies[i].energy >= pspd && actions < 3) {
            enemies[i].energy -= pspd;
            enemyAct(enemies[i], rep);
            actions++;
        }
    }
}

void Game::enemyAct(Enemy &e, TurnReport &rep) {
    if(e.kind == EnemyKind::Nest) {
        // Immobile hive: a Skitter every 4 turns, at most 4 alive children.
        if(++e.spawnTimer >= 4) {
            e.spawnTimer = 0;
            int children = 0;
            for(auto &o : enemies) children += (o.alive && o.parentId == e.id) ? 1 : 0;
            for(auto &p : pendingSpawns) children += p.parentId == e.id ? 1 : 0;
            if(children < 4 && AliveEnemies() + (int)pendingSpawns.size() < 70) {
                pendingSpawns.push_back({EnemyKind::Skitter, e.pos, false, e.id, 0});
                if(e.seesPlayer) Sound(Sfx::NestSpawn);
                e.lunge = 0.6f;
                e.lungeDir = {0, -1};
            }
        }
        return;
    }
    Enemy *foe = nullptr;
    if(e.aggroId >= 0) {
        foe = EnemyById(e.aggroId);
        if(!foe || !foe->alive) { e.aggroId = -1; foe = nullptr; }
    }
    Vec2i goal;
    bool seen;
    if(foe) {
        goal = foe->pos;
        seen = true;
    } else {
        goal = player.pos;
        seen = CanSee(e, player.pos);
    }
    if(!seen) {
        if(rallyActive && manhattan(e.pos, rallyPos) > 1) {
            // Answer the alarm: converge on the reporter's location.
            if(e.kind == EnemyKind::Lurker) enemyStepDiagonal(e, rallyPos);
            else enemyStepToward(e, rallyPos, false);
            return;
        }
        if(rnd(0, 99) < 30) {
            Vec2i d = DIRS4[rnd(0, 3)];
            Vec2i n = e.pos + d;
            if(Walkable(n) && !EnemyAt(n) && n != player.pos) e.pos = n;
        }
        return;
    }

    if(e.kind == EnemyKind::Shieldbearer) turnShield(e, goal);
    if(e.kind == EnemyKind::Blinker && !foe && tryBlink(e)) return;
    if(e.kind == EnemyKind::Lurker) {
        Vec2i d = goal - e.pos;
        if(std::abs(d.x) == 1 && std::abs(d.y) == 1) {
            e.lunge = 1.f;
            e.lungeDir = d;
            if(foe) damageEnemy(*foe, e.atk, e.id, false);
            else damagePlayer(e.atk, rep);
            return;
        }
        enemyStepDiagonal(e, goal);
        return;
    }

    int dist = manhattan(e.pos, goal);
    if(e.range <= 1) {
        if(dist == 1) {
            e.lunge = 1.f;
            e.lungeDir = goal - e.pos;
            if(foe) damageEnemy(*foe, e.atk, e.id, false);
            else damagePlayer(e.atk, rep);
            return;
        }
        enemyStepToward(e, goal, false);
        return;
    }
    // Ranged: shoot along a cardinal line if aligned, in range and unobstructed by walls.
    bool aligned = (e.pos.x == goal.x) != (e.pos.y == goal.y);
    if(aligned && dist <= e.range && LineOfSight(e.pos, goal)) {
        Bullet b;
        b.id = nextId++;
        b.pos = e.pos;
        b.dir = {sign(goal.x - e.pos.x), sign(goal.y - e.pos.y)};
        b.ownerId = e.id;
        b.damage = e.atk;
        b.speed = 2;
        b.vis = {(float)e.pos.x, (float)e.pos.y};
        bullets.push_back(b);
        Sound(Sfx::EnemyShoot);
        e.lunge = 0.6f;
        e.lungeDir = b.dir;
        return;
    }
    enemyStepToward(e, goal, true);
}

const std::vector<int> &Game::distanceField(Vec2i goal) {
    if(flowCacheTurn != turn) { flowCache.clear(); flowCacheTurn = turn; }
    int key = goal.y * w + goal.x;
    auto it = flowCache.find(key);
    if(it != flowCache.end()) return it->second;
    std::vector<int> d(size_t(w * h), -1);
    std::vector<Vec2i> q;
    q.reserve(size_t(w * h));
    if(InBounds(goal)) { d[size_t(key)] = 0; q.push_back(goal); }
    for(size_t qi = 0; qi < q.size(); ++qi) {
        Vec2i p = q[qi];
        for(auto dir : DIRS4) {
            Vec2i n = p + dir;
            if(!InBounds(n) || !Walkable(n) || d[size_t(n.y * w + n.x)] >= 0) continue;
            d[size_t(n.y * w + n.x)] = d[size_t(p.y * w + p.x)] + 1;
            q.push_back(n);
        }
    }
    return flowCache.emplace(key, std::move(d)).first->second;
}

bool Game::pathStep(Enemy &e, Vec2i goal) {
    const auto &d = distanceField(goal);
    auto at = [&](Vec2i p) { return InBounds(p) ? d[size_t(p.y * w + p.x)] : -1; };
    int cur = at(e.pos);
    if(cur < 0) return false;                          // unreachable: nothing sensible to do
    Vec2i best = e.pos, side = e.pos;
    int bestD = cur, sideCount = 0;
    int order[4] = {0, 1, 2, 3};
    std::shuffle(order, order + 4, rng);
    for(int i : order) {
        Vec2i n = e.pos + DIRS4[i];
        int nd = at(n);
        if(nd < 0 || EnemyAt(n) || n == player.pos) continue;
        if(nd < bestD) { bestD = nd; best = n; }
        else if(nd == cur && ++sideCount == 1) side = n; // flow around allies blocking the way
    }
    if(best != e.pos) { e.pos = best; return true; }
    // Blocked by allies: sometimes sidestep so crowds don't jam a corridor.
    if(side != e.pos && cur > 1 && rnd(0, 99) < 50) { e.pos = side; return true; }
    return false;
}

void Game::enemyStepToward(Enemy &e, Vec2i goal, bool ranged) {
    if(!ranged) { pathStep(e, goal); return; }
    auto score = [&](Vec2i p) {
        int dx = std::abs(goal.x - p.x), dy = std::abs(goal.y - p.y);
        if(!ranged) return dx + dy;
        // Ranged: line up on a row/column at a comfortable distance.
        return std::min(dx, dy) * 3 + std::abs((dx + dy) - 4);
    };
    int best = score(e.pos);
    Vec2i bestPos = e.pos;
    int order[4] = {0, 1, 2, 3};
    std::shuffle(order, order + 4, rng);
    // Prefer the dominant axis first for melee so movement looks purposeful
    if(!ranged) {
        Vec2i d = goal - e.pos;
        Vec2i primary = std::abs(d.x) >= std::abs(d.y) ? Vec2i{sign(d.x), 0} : Vec2i{0, sign(d.y)};
        for(int i = 0; i < 4; ++i)
            if(DIRS4[order[i]] == primary) std::swap(order[0], order[i]);
    }
    for(int i : order) {
        Vec2i n = e.pos + DIRS4[i];
        if(!Walkable(n) || EnemyAt(n) || n == player.pos) continue;
        int s = score(n);
        if(s < best) { best = s; bestPos = n; }
    }
    if(bestPos == e.pos && !LineOfSight(e.pos, goal)) { pathStep(e, goal); return; } // stuck behind a wall
    e.pos = bestPos;
}

bool Game::ShieldBlocks(const Enemy &e, Vec2i attackDir) const {
    // The shield faces the attacker when it points back along the attack direction.
    return e.alive && e.kind == EnemyKind::Shieldbearer && e.stun == 0 &&
           e.shieldDown == 0 && e.facing == Vec2i{-attackDir.x, -attackDir.y};
}

void Game::turnShield(Enemy &e, Vec2i goal) {
    Vec2i want = dominantDir(goal - e.pos);
    if(want == e.facing || e.shieldTurnCd > 0) return; // still swinging round: flank it now
    e.facing = want;
    e.shieldTurnCd = SHIELD_TURN_COOLDOWN;
}

void Game::enemyStepDiagonal(Enemy &e, Vec2i goal) {
    Vec2i before = e.pos;
    enemyStepDiagonalImpl(e, goal);
    if(e.pos == before && manhattan(e.pos, goal) > 2) pathStep(e, goal); // walled in: route around
}

void Game::enemyStepDiagonalImpl(Enemy &e, Vec2i goal) {
    // Aim for a diagonal-adjacent tile. Diagonal steps keep (dx+dy) parity, so an
    // orthogonal step is allowed only to fix parity.
    auto score = [&](Vec2i p) {
        int dx = std::abs(goal.x - p.x), dy = std::abs(goal.y - p.y);
        return std::abs(dx - 1) + std::abs(dy - 1);
    };
    int dx0 = std::abs(goal.x - e.pos.x), dy0 = std::abs(goal.y - e.pos.y);
    std::vector<Vec2i> moves(DIAG4, DIAG4 + 4);
    if((dx0 + dy0) % 2 == 1) moves.insert(moves.end(), DIRS4, DIRS4 + 4);
    std::shuffle(moves.begin(), moves.end(), rng);
    int best = score(e.pos);
    Vec2i bestPos = e.pos;
    for(auto m : moves) {
        Vec2i n = e.pos + m;
        if(!Walkable(n) || EnemyAt(n) || n == player.pos) continue;
        int s = score(n);
        if(s < best) { best = s; bestPos = n; }
    }
    e.pos = bestPos;
}

bool Game::tryBlink(Enemy &e) {
    Vec2i d = player.pos - e.pos;
    bool aligned = (d.x == 0) != (d.y == 0);
    int dist = std::abs(d.x) + std::abs(d.y);
    if(e.blinkCd > 0 || !aligned || dist > std::max(1, player.EffectiveSpeed()) || !LineOfSight(e.pos, player.pos))
        return false;
    std::vector<Vec2i> spots;
    for(int y = -4; y <= 4; ++y)
        for(int x = -4; x <= 4; ++x) {
            Vec2i p = e.pos + Vec2i{x, y};
            if(!Walkable(p) || EnemyAt(p) || p == player.pos) continue;
            if(p.x == player.pos.x || p.y == player.pos.y) continue; // out of your lines
            spots.push_back(p);
        }
    if(spots.empty()) return false; // boxed in: vulnerable
    burst({e.pos.x + 0.5f, e.pos.y + 0.5f}, 0xd8d8ff, 14, 3.f, 0.5f);
    e.pos = spots[rnd(0, (int)spots.size() - 1)];
    e.vis = {(float)e.pos.x, (float)e.pos.y};
    burst({e.pos.x + 0.5f, e.pos.y + 0.5f}, 0xd8d8ff, 14, 3.f, 0.5f);
    e.blinkCd = 3;
    Sound(Sfx::Blink);
    return true;
}

void Game::witnessDeath(const Enemy &dead) {
    for(auto &o : enemies) {
        if(!o.alive || o.id == dead.id || !CanSee(o, dead.pos)) continue;
        if(++o.witnessed >= WITNESS_TO_REPORT) report(o);
    }
}

void Game::report(Enemy &witness) {
    witness.witnessed = 0;
    witness.alarmFlash = 1.f;
    rallyActive = true;
    rallyPos = witness.pos;
    rallyTurns = RALLY_TURNS;
    reportCount++;
    if(turn - lastAlarmSoundTurn >= ALARM_SOUND_COOLDOWN) { // re-reports rally silently
        Sound(Sfx::Alarm);
        lastAlarmSoundTurn = turn;
    }
    camera.shake = std::max(camera.shake, 0.2f);
    message(std::string("ALARM! A ") + Archetype(witness.kind).name + " reported you - enemies converge!");
}

void Game::flushSpawns() {
    std::vector<PendingSpawn> pend;
    pend.swap(pendingSpawns);
    for(auto &ps : pend) {
        Vec2i c = ps.aroundPlayer ? player.pos : ps.origin;
        std::vector<Vec2i> spots;
        for(int r = 1; r <= 3 && spots.empty(); ++r)
            for(int y = -r; y <= r; ++y)
                for(int x = -r; x <= r; ++x) {
                    if(std::max(std::abs(x), std::abs(y)) != r) continue;
                    Vec2i p = c + Vec2i{x, y};
                    if(Walkable(p) && !EnemyAt(p) && p != player.pos && At(p) != Tile::Stairs) spots.push_back(p);
                }
        if(spots.empty()) continue;
        Vec2i p = spots[rnd(0, (int)spots.size() - 1)];
        Enemy &n = SpawnEnemy(ps.kind, p);
        n.parentId = ps.parentId;
        n.stun = ps.stun;
        n.vis = {(float)ps.origin.x, (float)ps.origin.y}; // burst out of the origin
        burst({p.x + 0.5f, p.y + 0.5f}, Archetype(ps.kind).color, 8, 2.5f, 0.4f);
    }
}

// ---------------------------------------------------------------------------
void Game::damageEnemy(Enemy &e, int dmg, int sourceId, bool byPlayer, bool fromBolt) {
    if(!e.alive) return;
    e.hp -= dmg;
    e.hitFlash = 1.f;
    if(fromBolt && byPlayer) Sound(Sfx::BoltHit);
    if(!fromBolt) {
        e.stun = std::max(e.stun, 1); // bump/melee attacks: lose the next turn
        e.timesStunned++;
    } else {
        // Bolts only stun after a few hits, or when they leave the target badly hurt.
        e.boltHits++;
        if(e.boltHits >= BOLT_HITS_TO_STUN || (e.hp > 0 && e.hp * 3 <= e.maxHp)) {
            e.stun = std::max(e.stun, 1);
            e.timesStunned++;
            e.boltHits = 0;
        }
    }
    if(sourceId >= 0 && sourceId != e.id) {
        // Infighting: the victim turns on its attacker, and they fight each other.
        e.aggroId = sourceId;
        if(Enemy *src = EnemyById(sourceId)) {
            if(src->alive) src->aggroId = e.id;
        }
        infightCount++;
    }
    burst({e.pos.x + 0.5f, e.pos.y + 0.5f}, Archetype(e.kind).color, 5, 2.f, 0.35f);
    if(e.hp <= 0)
        killEnemy(e, byPlayer, byPlayer, player.pos == e.pos ? Vec2i{1, 0} : e.pos - player.pos, byPlayer && !fromBolt);
}

void Game::killEnemy(Enemy &e, bool byPlayer, bool doShatter, Vec2i dir, bool melee) {
    e.alive = false;
    Vec2i nd{sign(dir.x), sign(dir.y)};
    if(doShatter) { shatter(e, nd); Sound(Sfx::Shatter); }
    else { burst({e.pos.x + 0.5f, e.pos.y + 0.5f}, Archetype(e.kind).color, 16, 3.f, 0.6f); Sound(Sfx::Explode); }
    witnessDeath(e);
    if(e.kind == EnemyKind::Splitter && melee) {
        // Pierced Splitters burst into two (dazed) Skitters around where you land.
        pendingSpawns.push_back({EnemyKind::Skitter, e.pos, true, -1, 1});
        pendingSpawns.push_back({EnemyKind::Skitter, e.pos, true, -1, 1});
        Sound(Sfx::Split);
    }
    if(!byPlayer) return;
    player.kills++;
    gainXp(Archetype(e.kind).xp);
    int vamp = player.upgrades[(int)Upgrade::Vampiric];
    if(vamp > 0 && melee) player.hp = std::min(player.maxHp, player.hp + vamp);
    int shr = player.upgrades[(int)Upgrade::Shrapnel];
    if(shr > 0 && doShatter) {
        Vec2i at = e.pos;
        for(int y = -1; y <= 1; ++y)
            for(int x = -1; x <= 1; ++x) {
                if(!x && !y) continue;
                // Chip + daze only: never kills, so it can't chain-react through a crowd.
                if(Enemy *n = EnemyAt(at + Vec2i{x, y}); n && n->alive && n->hp > 1) {
                    n->hp = std::max(1, n->hp - shr);
                    n->hitFlash = 0.4f;
                    n->stun = std::max(n->stun, 1);
                }
            }
    }
}

void Game::damagePlayer(int dmg, TurnReport &rep) {
    if(player.hp <= 0) return;
    player.hp -= dmg;
    player.hurtFlash = 1.f;
    Sound(Sfx::Hurt);
    camera.shake = std::max(camera.shake, 0.35f);
    rep.damageTaken += dmg;
    burst({player.pos.x + 0.5f, player.pos.y + 0.5f}, 0xff5050, 8, 2.5f, 0.4f);
}

void Game::gainXp(int xp) {
    player.xp += xp;
    while(player.xp >= XpToNext()) {
        player.xp -= XpToNext();
        player.level++;
        pendingLevelUps++;
        Sound(Sfx::LevelUp);
    }
}

void Game::rollOffers() {
    std::vector<Upgrade> all;
    for(int i = 0; i < (int)Upgrade::Count; ++i) all.push_back((Upgrade)i);
    std::shuffle(all.begin(), all.end(), rng);
    offers.assign(all.begin(), all.begin() + 3);
}

void Game::ChooseStat(StatChoice s) {
    if(phase != Phase::ChooseStat) return;
    switch(s) {
    case StatChoice::Attack: player.atk += 1; break;
    case StatChoice::Health: player.maxHp += 3; player.hp = std::min(player.maxHp, player.hp + 3); break;
    case StatChoice::Speed:  player.speed += 1; break;
    }
    rollOffers();
    Sound(Sfx::Upgrade);
    phase = Phase::ChooseUpgrade;
}

void Game::ChooseUpgrade(int index) {
    if(phase != Phase::ChooseUpgrade || index < 0 || index >= (int)offers.size()) return;
    Upgrade u = offers[index];
    player.upgrades[(int)u]++;
    message(std::string("Acquired: ") + UpgradeName(u));
    pendingLevelUps--;
    Sound(Sfx::Upgrade);
    phase = pendingLevelUps > 0 ? Phase::ChooseStat : Phase::Play;
}

bool Game::Anchored() const {
    for(const auto &a : enemies)
        if(a.alive && a.kind == EnemyKind::Anchor && a.stun == 0 &&
           std::max(std::abs(a.pos.x - player.pos.x), std::abs(a.pos.y - player.pos.y)) <= ANCHOR_RADIUS)
            return true;
    return false;
}

int Game::Reach() const { return Anchored() ? 1 : std::max(1, player.EffectiveSpeed()); }

const char *AutoPickName(AutoPick a) {
    switch(a) {
    case AutoPick::Off: return "Off";
    case AutoPick::InAlert: return "In alert";
    default: return "Always";
    }
}

StatChoice Game::SuggestStat() const {
    if(player.hp * 2 < player.maxHp) return StatChoice::Health;          // hurting: survive first
    if(player.speed < 1 + player.level / 5) return StatChoice::Speed;      // keep reach growing slowly
    return player.atk * 4 <= player.maxHp ? StatChoice::Attack : StatChoice::Health;
}

int Game::SuggestUpgrade() const {
    static const Upgrade prio[] = {Upgrade::Vampiric, Upgrade::Lance, Upgrade::Momentum,
                                   Upgrade::MultiShot, Upgrade::HeavyBolts, Upgrade::Shrapnel};
    int best = 0, bestScore = 1 << 30;
    for(int i = 0; i < (int)offers.size(); ++i) {
        int p = 0;
        while(p < 6 && prio[p] != offers[i]) ++p;
        int score = player.upgrades[(int)offers[i]] * 10 + p;   // spread ranks, then priority
        if(score < bestScore) { bestScore = score; best = i; }
    }
    return best;
}

void Game::AutoLevelUp() {
    int guard = 0;
    while(pendingLevelUps > 0 && guard++ < 100) {
        if(phase != Phase::ChooseStat && phase != Phase::ChooseUpgrade) phase = Phase::ChooseStat;
        static const char *statName[] = {"ATK +1", "HP +3", "Reach +1"};
        std::string what;
        if(phase == Phase::ChooseStat) {
            StatChoice s = SuggestStat();
            what = statName[(int)s];
            ChooseStat(s);
        }
        Upgrade u = offers[SuggestUpgrade()];
        ChooseUpgrade(SuggestUpgrade());
        message("AUTO " + (what.empty() ? std::string() : what + ", ") + UpgradeName(u) + " " +
                std::to_string(player.upgrades[(int)u]));
    }
    if(phase != Phase::Dead) phase = Phase::Play;
}

void Game::CycleAutoPick() {
    autoPick = AutoPick((int(autoPick) + 1) % 3);
    if(AutoPickActive() && pendingLevelUps > 0) AutoLevelUp();
}

// ---------------------------------------------------------------------------
void Game::burst(Vec2f at, uint32_t color, int count, float speed, float life) {
    for(int i = 0; i < count; ++i) {
        float a = rndf(0.f, 2.f * PI_F);
        float s = rndf(0.3f, 1.f) * speed;
        Particle p;
        p.pos = at;
        p.vel = {std::cos(a) * s, std::sin(a) * s};
        p.maxLife = p.life = rndf(0.5f, 1.f) * life;
        p.size = rndf(0.6f, 1.4f);
        p.color = color;
        particles.push_back(p);
    }
    if(particles.size() > 3000) particles.erase(particles.begin(), particles.begin() + (particles.size() - 3000));
}

void Game::shatter(const Enemy &e, Vec2i dir) {
    uint32_t col = Archetype(e.kind).color;
    Vec2f c{e.pos.x + 0.5f, e.pos.y + 0.5f};
    int pieces = 12 + rnd(0, 6) + (e.kind == EnemyKind::Brute ? 8 : 0);
    for(int i = 0; i < pieces; ++i) {
        Debris d;
        float along = rndf(0.f, 1.3f);
        d.pos = {c.x + dir.x * along + rndf(-0.6f, 0.6f), c.y + dir.y * along + rndf(-0.6f, 0.6f)};
        d.size = rndf(0.08f, 0.24f);
        d.shape = rnd(0, 2);
        float shade = rndf(0.45f, 0.85f);
        uint32_t r = uint32_t(((col >> 16) & 0xff) * shade), g = uint32_t(((col >> 8) & 0xff) * shade),
                 b = uint32_t((col & 0xff) * shade);
        d.color = (r << 16) | (g << 8) | b;
        debris.push_back(d);
    }
    if(debris.size() > 1500) debris.erase(debris.begin(), debris.begin() + (debris.size() - 1500));
    // Burst biased along the pierce direction
    for(int i = 0; i < 40; ++i) {
        float a = rndf(0.f, 2.f * PI_F);
        float s = rndf(1.f, 6.f);
        Particle p;
        p.pos = c;
        p.vel = {std::cos(a) * s * 0.6f + dir.x * s, std::sin(a) * s * 0.6f + dir.y * s};
        p.maxLife = p.life = rndf(0.35f, 0.9f);
        p.size = rndf(0.8f, 2.0f);
        p.color = i % 3 == 0 ? 0xffffff : col;
        particles.push_back(p);
    }
}

// ---------------------------------------------------------------------------
void Game::ComputeCameraTarget(float viewW, float viewH) {
    float minx = player.pos.x + 0.5f, maxx = minx, miny = player.pos.y + 0.5f, maxy = miny;
    for(auto *e : AlertedEnemies()) {
        minx = std::min(minx, e->pos.x + 0.5f); maxx = std::max(maxx, e->pos.x + 0.5f);
        miny = std::min(miny, e->pos.y + 0.5f); maxy = std::max(maxy, e->pos.y + 0.5f);
    }
    camera.target = {(minx + maxx) * 0.5f, (miny + maxy) * 0.5f};
    const float margin = 5.f;
    float zx = viewW / (maxx - minx + margin), zy = viewH / (maxy - miny + margin);
    camera.targetZoom = std::clamp(std::min(zx, zy), 0.55f, 1.0f);
}

void Game::Animate(float dt, float viewW, float viewH) {
    float kEnt = approach(18.f, dt), kBul = approach(24.f, dt);
    player.vis.x += (player.pos.x - player.vis.x) * kEnt;
    player.vis.y += (player.pos.y - player.vis.y) * kEnt;
    player.bounce = std::max(0.f, player.bounce - dt * 5.f);
    player.hurtFlash = std::max(0.f, player.hurtFlash - dt * 3.f);
    for(auto &e : enemies) {
        e.vis.x += (e.pos.x - e.vis.x) * kEnt;
        e.vis.y += (e.pos.y - e.vis.y) * kEnt;
        e.hitFlash = std::max(0.f, e.hitFlash - dt * 4.f);
        e.lunge = std::max(0.f, e.lunge - dt * 5.f);
        e.alarmFlash = std::max(0.f, e.alarmFlash - dt * 1.2f);
    }
    for(auto &b : bullets) {
        b.vis.x += (b.pos.x - b.vis.x) * kBul;
        b.vis.y += (b.pos.y - b.vis.y) * kBul;
    }
    for(auto &p : particles) {
        p.pos.x += p.vel.x * dt;
        p.pos.y += p.vel.y * dt;
        float damp = std::exp(-4.f * dt);
        p.vel.x *= damp; p.vel.y *= damp;
        p.life -= dt;
    }
    particles.erase(std::remove_if(particles.begin(), particles.end(), [](const Particle &p) { return p.life <= 0.f; }),
                    particles.end());

    ComputeCameraTarget(viewW, viewH);
    float kc = approach(5.f, dt);
    camera.center.x += (camera.target.x - camera.center.x) * kc;
    camera.center.y += (camera.target.y - camera.center.y) * kc;
    camera.zoom += (camera.targetZoom - camera.zoom) * approach(3.f, dt);
    camera.shake = std::max(0.f, camera.shake - dt * 1.6f);
    messageTimer = std::max(0.f, messageTimer - dt);
}

} // namespace ShardWarden
