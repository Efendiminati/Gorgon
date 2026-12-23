#pragma once

// Shard Warden — pure, engine-independent turn-based game logic.
// Everything here is deterministic and headless so it can be exercised by
// the --selftest mode without a window or GPU.

#include <cstdint>
#include <random>
#include <string>
#include <vector>
#include <map>

namespace ShardWarden {

struct Vec2i {
    int x = 0, y = 0;
    bool operator==(const Vec2i &o) const { return x == o.x && y == o.y; }
    bool operator!=(const Vec2i &o) const { return !(*this == o); }
    Vec2i operator+(const Vec2i &o) const { return {x + o.x, y + o.y}; }
    Vec2i operator-(const Vec2i &o) const { return {x - o.x, y - o.y}; }
    Vec2i operator*(int s) const { return {x * s, y * s}; }
};

struct Vec2f {
    float x = 0.f, y = 0.f;
};

enum class Tile : uint8_t { Floor, Wall, Stairs };

enum class EnemyKind : uint8_t {
    Grunt, Skitter, Brute, Spitter,
    // Counter-enemies (unlock with depth)
    Shieldbearer, // d4+: frontal shield bounces lunges (drops while stunned)
    Splitter,     // d6+: pierced -> bursts into 2 Skitters around you
    Lurker,       // d8+: moves & attacks diagonally only, never in your cross
    Spiker,       // d10+: thorns hurt you on every melee hit
    Blinker,      // d12+: teleports out of your line when you line up
    Nest,         // d15+: immobile, spawns Skitters until destroyed
    // Speed-build counters
    Duelist,      // d9+: parries long-reach lunges (2+ tiles): you must fight it up close
    Anchor,       // d11+: dampening aura, your reach is 1 within 3 tiles of it
    Count
};

struct EnemyArchetype {
    const char *name;
    int hp;
    int atk;
    int speed;      // energy per turn; 100 == one action per (base-speed) player move
    int vision;     // tiles
    int range;      // 1 = melee, >1 = ranged (cardinal line shots)
    int xp;
    uint32_t color; // 0xRRGGBB
};

const EnemyArchetype &Archetype(EnemyKind k);

struct Enemy {
    int id = 0;
    EnemyKind kind = EnemyKind::Grunt;
    Vec2i pos;
    int hp = 1, maxHp = 1;
    int atk = 1, speed = 100, vision = 6, range = 1;
    int energy = 0;
    int stun = 0;          // turns of stun remaining
    int boltHits = 0;      // bolt hits since last bolt-stun
    int timesStunned = 0;  // stat (HUD/tests)
    int aggroId = -1;      // id of another enemy we are fighting (-1 = player)
    Vec2i facing{-1, 0};   // Shieldbearer shield direction
    int shieldTurnCd = 0;  // turns until the shield can turn again
    int shieldCracks = 0;  // blocked hits; 2 = guard break
    int shieldDown = 0;    // turns the shield stays broken
    int blinkCd = 0;       // Blinker teleport cooldown (turns)
    int spawnTimer = 0;    // Nest spawn timer
    int parentId = -1;     // Nest that spawned us
    int witnessed = 0;     // deaths seen since last report
    bool alive = true;
    bool seesPlayer = false;
    // visuals
    Vec2f vis;
    float hitFlash = 0.f;
    float lunge = 0.f;     // 0..1 attack lunge animation
    float alarmFlash = 0.f;
    Vec2i lungeDir;
};

struct Bullet {
    int id = 0;
    Vec2i pos;
    Vec2i dir;
    int ownerId = -1;      // -1 = player, otherwise enemy id
    int damage = 1;
    int speed = 2;         // tiles per turn
    bool alive = true;
    Vec2f vis;
};

struct Particle {
    Vec2f pos, vel;
    float life = 0.f, maxLife = 1.f;
    float size = 1.f;
    uint32_t color = 0xffffff;
};

// Persistent shattered fragment left on the floor.
struct Debris {
    Vec2f pos;
    float size = 0.2f;
    int shape = 0;
    uint32_t color = 0xffffff;
};

enum class Upgrade : uint8_t {
    MultiShot,    // adds diagonal shots, then extra bolts
    Vampiric,     // regen on kill
    Lance,        // +1 pierce-through
    HeavyBolts,   // +1 bolt damage
    Shrapnel,     // shattered enemies damage neighbours
    Momentum,     // longer / stronger pierce speed bonus
    Count
};

const char *UpgradeName(Upgrade u);
const char *UpgradeDesc(Upgrade u);

// Sound events emitted by the logic; the scene drains and plays them.
enum class Sfx : uint8_t {
    Step, Bounce, Block, Pierce, Shatter, Shoot, EnemyShoot, BoltHit, Explode, Hurt,
    Split, Blink, NestSpawn, Alarm, LevelUp, Upgrade, Descend, Death,
    Count
};

enum class Phase : uint8_t { Play, ChooseStat, ChooseUpgrade, Dead };

enum class StatChoice : uint8_t { Attack, Health, Speed };
// Level-up auto-pick: never, only while the alarm is up (keeps the rhythm), or always.
enum class AutoPick : uint8_t { Off, InAlert, Always };
const char *AutoPickName(AutoPick a);

struct Player {
    Vec2i pos;
    int hp = 10, maxHp = 10;
    int atk = 2;
    int speed = 1;            // REACH in tiles: attack enemies up to this far away;
                              // a pierce lands this many tiles behind the victim
    int speedBonus = 0;       // temporary bonus reach (after a pierce)
    int speedBonusTurns = 0;
    int level = 1;
    int xp = 0;
    int kills = 0;
    int upgrades[(int)Upgrade::Count] = {};
    // visuals
    Vec2f vis;
    float bounce = 0.f;       // 0..1 bounce-back animation
    Vec2i bounceDir;
    float bounceDist = 0.45f; // how far the lunge travels before snapping back
    float hurtFlash = 0.f;

    int EffectiveSpeed() const { return speed + speedBonus; }
    int PierceCount() const;  // number of enemies the player may pierce in one bump
};

struct Camera {
    Vec2f center;   // smoothed, in tiles
    Vec2f target;
    float zoom = 1.f, targetZoom = 1.f;
    float shake = 0.f;
};

struct TurnReport {
    bool acted = false;
    bool bounced = false;
    bool pierced = false;
    int kills = 0;
    int damageTaken = 0;
};

class Game {
public:
    explicit Game(unsigned seed = 1);

    // --- setup ---
    void NewRun();                       // full reset + first floor
    void GenerateFloor();                // procedural floor for current depth
    void ClearArena(int w, int h);       // empty walled arena (tests)
    Enemy &SpawnEnemy(EnemyKind kind, Vec2i pos);
    void SetPlayerPos(Vec2i p);

    // --- turn actions (each valid action == one world turn) ---
    TurnReport Move(Vec2i dir);
    TurnReport Wait();
    void ChooseStat(StatChoice s);
    void ChooseUpgrade(int index);       // index into Offers()
    void AutoLevelUp();                  // resolve all pending level-ups with sensible picks, no pause
    void CycleAutoPick();                // Off -> In alert -> Always (resolves pending ones if now active)
    int Reach() const;                    // effective reach, after Anchor dampening
    bool Anchored() const;                // inside an active Anchor's aura
    static constexpr int ANCHOR_RADIUS = 3;
    bool AutoPickActive() const { return autoPick == AutoPick::Always || (autoPick == AutoPick::InAlert && rallyActive); }
    StatChoice SuggestStat() const;
    int SuggestUpgrade() const;          // index into Offers()

    // --- real-time presentation update (animations, camera) ---
    void Animate(float dt, float viewW_tiles, float viewH_tiles);

    // --- queries ---
    int Width() const { return w; }
    int Height() const { return h; }
    Tile At(Vec2i p) const;
    void SetTile(Vec2i p, Tile t);
    bool InBounds(Vec2i p) const { return p.x >= 0 && p.y >= 0 && p.x < w && p.y < h; }
    bool Walkable(Vec2i p) const;
    Enemy *EnemyAt(Vec2i p);
    Enemy *EnemyById(int id);
    bool LineOfSight(Vec2i a, Vec2i b) const;
    bool CanSee(const Enemy &e, Vec2i target) const;
    void RefreshAwareness();
    int XpToNext() const { return 4 + player.level * 4; }
    int AliveEnemies() const;
    std::vector<const Enemy *> AlertedEnemies() const;

    // Computes the camera framing (center + zoom) for player + alerted enemies.
    void ComputeCameraTarget(float viewW_tiles, float viewH_tiles);

    const std::vector<Upgrade> &Offers() const { return offers; }

    Player player;
    std::vector<Enemy> enemies;
    std::vector<Bullet> bullets;
    std::vector<Particle> particles;
    std::vector<Debris> debris;
    Camera camera;
    Phase phase = Phase::Play;
    int depth = 1;
    int turn = 0;
    int pendingLevelUps = 0;
    bool autoFire = true;
    AutoPick autoPick = AutoPick::InAlert;
    static constexpr int ENEMY_TEMPO = 100;     // enemy energy needed per action
    static constexpr int BOLT_HITS_TO_STUN = 3; // bolts stun only every Nth hit...
    // ...or when the hit leaves the enemy at <= 1/3 HP.
    int EnemyCountForFloor() const;
    static constexpr int SHIELD_TURN_COOLDOWN = 2; // shield can turn at most every 2 turns
    static constexpr int SHIELD_CRACKS_TO_BREAK = 2;
    static constexpr int SHIELD_BROKEN_TURNS = 3;
    static constexpr int WITNESS_TO_REPORT = 3; // deaths an enemy must see to raise the alarm
    static constexpr int RALLY_TURNS = 30;
    static constexpr int ALARM_SOUND_COOLDOWN = 12; // turns before the alarm sound may play again
    int lastAlarmSoundTurn = -1000;
    int ThornDamage() const { return 2 + depth / 8; }
    bool ShieldBlocks(const Enemy &e, Vec2i attackDir) const;
    // Alarm / rally: when a witness reports, every enemy that isn't already
    // engaging the player converges on the reporter's location.
    bool rallyActive = false;
    Vec2i rallyPos;
    int rallyTurns = 0;
    int reportCount = 0;
    std::vector<Sfx> sfx;      // pending sound events (drained by the scene)
    void Sound(Sfx s) { if(sfx.size() < 64) sfx.push_back(s); }
    std::string lastMessage;
    float messageTimer = 0.f;

    // event counters (used by audio-less feedback & tests)
    int bounceCount = 0;
    int pierceCount = 0;
    int infightCount = 0;

private:
    void worldTurn(TurnReport &rep, bool volley);
    void advanceBullets(TurnReport &rep);
    void enemiesAct(TurnReport &rep);
    void enemyAct(Enemy &e, TurnReport &rep);
    void enemyStepToward(Enemy &e, Vec2i goal, bool keepAway);
    void enemyStepDiagonal(Enemy &e, Vec2i goal);
    void enemyStepDiagonalImpl(Enemy &e, Vec2i goal);
    bool pathStep(Enemy &e, Vec2i goal);                // BFS step around walls; true if moved
    const std::vector<int> &distanceField(Vec2i goal);  // walls-only BFS, cached per turn
    std::map<int, std::vector<int>> flowCache;
    int flowCacheTurn = -1;
    bool tryBlink(Enemy &e);
    void turnShield(Enemy &e, Vec2i goal);
    void witnessDeath(const Enemy &dead);
    void report(Enemy &witness);
    void flushSpawns();
    struct PendingSpawn {
        EnemyKind kind;
        Vec2i origin;
        bool aroundPlayer;
        int parentId;
        int stun;
    };
    std::vector<PendingSpawn> pendingSpawns; // queued so the enemy vector never grows mid-iteration
    void autoFireVolley();
    void damageEnemy(Enemy &e, int dmg, int sourceId, bool byPlayer, bool fromBolt = false);
    void killEnemy(Enemy &e, bool byPlayer, bool shatter, Vec2i dir, bool melee);
    void damagePlayer(int dmg, TurnReport &rep);
    void gainXp(int xp);
    void rollOffers();
    void burst(Vec2f at, uint32_t color, int count, float speed, float life);
    void shatter(const Enemy &e, Vec2i dir);
    void message(const std::string &m);
    void cleanup();
    int rnd(int lo, int hi);     // inclusive
    float rndf(float lo, float hi);

    int w = 0, h = 0;
    std::vector<Tile> tiles;
    std::vector<Upgrade> offers;
    std::mt19937 rng;
    int nextId = 1;
};

} // namespace ShardWarden
