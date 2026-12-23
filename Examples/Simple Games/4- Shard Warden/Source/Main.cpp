// Shard Warden — a turn-based grid "pierce" roguelite built on Gorgon.
//
// Every move the player makes gives the world exactly one turn: enemies
// close in or attack, bullets fly, the auto-volley fires. Bump enemies to
// attack: lethal hits pierce through and shatter them, non-lethal hits
// bounce you back.

#include <Gorgon/EntryPoint.h>
#include <Gorgon/Scene.h>
#include <Gorgon/UI.h>

#include "GameScene.h"
#include "Audio.h"
#include "Logic.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace ShardWarden;

namespace {

const Bullet *FindBullet(const Game &g, Vec2i dir, int owner = -1) {
    for(auto &b : g.bullets)
        if(b.alive && b.dir == dir && b.ownerId == owner) return &b;
    return nullptr;
}

int RunSelfTest() {
    int passed = 0, failed = 0;
    auto check = [&](const char *name, bool ok) {
        std::cout << (ok ? "  [PASS] " : "  [FAIL] ") << name << std::endl;
        (ok ? passed : failed)++;
    };
    std::cout << "=== Shard Warden self-test ===" << std::endl;

    // 1. Enemies close in by one tile per player move; nothing moves without a turn.
    {
        Game g(7);
        g.ClearArena(20, 11);
        g.autoFire = false;
        g.SetPlayerPos({4, 5});
        Enemy &e = g.SpawnEnemy(EnemyKind::Grunt, {8, 5});
        int id = e.id;
        for(int i = 0; i < 30; ++i) g.Animate(0.016f, 20, 15);
        bool still = g.EnemyById(id)->pos == Vec2i{8, 5};
        g.Wait();
        check("Turn: idle frames don't advance world; 1 move = enemy closes in 1 tile",
              still && g.EnemyById(id)->pos == Vec2i{7, 5} && g.turn == 1);
        g.Move({1, 0}); // player to 5, grunt to 6 (adjacent)
        g.Wait();       // grunt attacks
        check("Enemy turn: adjacent melee enemy attacks instead of moving",
              g.player.hp == g.player.maxHp - 1 && g.EnemyById(id)->pos == Vec2i{6, 5} && g.camera.shake > 0.f);
    }

    // 2. Bounce: non-lethal bump returns player to the same tile, stuns, shakes camera.
    {
        Game g(3);
        g.ClearArena(20, 11);
        g.autoFire = false;
        g.SetPlayerPos({4, 5});
        Enemy &b = g.SpawnEnemy(EnemyKind::Grunt, {5, 5}); // 3 HP vs 2 ATK
        int id = b.id;
        auto rep = g.Move({1, 0});
        Enemy *br = g.EnemyById(id);
        check("Bounce: non-lethal bump keeps player in place, damages target",
              rep.bounced && g.player.pos == Vec2i{4, 5} && br && br->hp == br->maxHp - g.player.atk);
        check("Bounce: attacked enemy stunned (skipped its turn), camera shakes",
              g.player.hp == g.player.maxHp && g.camera.shake >= 0.4f && g.player.bounce > 0.f);
        g.Animate(2.f, 20, 15);
        check("Camera shake decays over time", g.camera.shake == 0.f);
    }

    // 3. Pierce: lethal bump lands behind the enemy, shatters it, grants XP + speed bonus.
    {
        Game g(4);
        g.ClearArena(20, 11);
        g.autoFire = false;
        g.SetPlayerPos({4, 5});
        g.player.atk = 3;
        g.SpawnEnemy(EnemyKind::Grunt, {5, 5});
        auto rep = g.Move({1, 0});
        check("Pierce: lethal bump lands on the tile behind the enemy",
              rep.pierced && g.player.pos == Vec2i{6, 5} && g.AliveEnemies() == 0);
        check("Pierce: enemy shatters into persistent debris + burst particles",
              g.debris.size() >= 12 && g.particles.size() >= 40);
        size_t debrisBefore = g.debris.size();
        for(int i = 0; i < 200; ++i) g.Animate(0.016f, 20, 15);
        check("Debris persists after particles fade", g.debris.size() == debrisBefore && g.particles.empty());
        check("Kill grants XP; pierce grants temporary speed bonus",
              g.player.xp == Archetype(EnemyKind::Grunt).xp && g.player.kills == 1 && g.player.speedBonus > 0 &&
                  g.player.EffectiveSpeed() > g.player.speed);
        int turns = g.player.speedBonusTurns;
        for(int i = 0; i < turns; ++i) g.Wait();
        check("Speed bonus expires after its duration", g.player.speedBonus == 0);
    }

    // 4. Pierce against a wall: land on the dead enemy's tile.
    {
        Game g(5);
        g.ClearArena(12, 10);
        g.autoFire = false;
        g.SetPlayerPos({9, 5});
        g.player.atk = 5;
        g.SpawnEnemy(EnemyKind::Grunt, {10, 5}); // wall at x=11
        g.Move({1, 0});
        check("Pierce into wall lands on the enemy's tile", g.player.pos == Vec2i{10, 5});
    }

    // 5. Multi-pierce (Lance) vs single pierce.
    {
        Game g(6);
        g.ClearArena(20, 11);
        g.autoFire = false;
        g.SetPlayerPos({4, 5});
        g.player.atk = 3;
        g.SpawnEnemy(EnemyKind::Grunt, {5, 5});
        g.SpawnEnemy(EnemyKind::Grunt, {6, 5});
        g.Move({1, 0});
        bool single = g.player.pos == Vec2i{5, 5} && g.AliveEnemies() == 1;

        Game h(6);
        h.ClearArena(20, 11);
        h.autoFire = false;
        h.SetPlayerPos({4, 5});
        h.player.atk = 3;
        h.player.upgrades[(int)Upgrade::Lance] = 1;
        h.SpawnEnemy(EnemyKind::Grunt, {5, 5});
        h.SpawnEnemy(EnemyKind::Grunt, {6, 5});
        auto rep = h.Move({1, 0});
        check("Single pierce stops at a second enemy", single);
        check("Lance upgrade pierces through multiple enemies",
              h.player.pos == Vec2i{7, 5} && h.AliveEnemies() == 0 && rep.kills == 2);
    }

    // 6. Auto-fire in 4 cardinal directions; bullets move 2 tiles per turn and hit.
    {
        Game g(8);
        g.ClearArena(20, 11);
        g.SetPlayerPos({4, 5});
        Enemy &b = g.SpawnEnemy(EnemyKind::Brute, {9, 5});
        b.stun = 99; // keep it stationary
        int id = b.id;
        g.Wait();
        const Bullet *r = FindBullet(g, {1, 0});
        bool four = g.bullets.size() == 4 && FindBullet(g, {-1, 0}) && FindBullet(g, {0, 1}) && FindBullet(g, {0, -1});
        check("Space (wait) fires the volley in 4 cardinal directions", four && r && r->pos == Vec2i{5, 5});
        for(int i = 0; i < 20; ++i) g.Animate(0.016f, 20, 15);
        r = FindBullet(g, {1, 0});
        bool frozen = r && r->pos == Vec2i{5, 5};
        g.Wait();
        r = FindBullet(g, {1, 0});
        check("Bullets only advance on turns (2 tiles/turn)", frozen && r && r->pos == Vec2i{7, 5});
        g.Wait();
        Enemy *br = g.EnemyById(id);
        check("Player bullet hits enemy for damage", br && br->hp == br->maxHp - 1);

        Game m(8);
        m.ClearArena(20, 11);
        m.SetPlayerPos({4, 5});
        m.player.upgrades[(int)Upgrade::MultiShot] = 1;
        m.Wait();
        check("Multi Shot upgrade adds diagonal bolts", m.bullets.size() == 8 && FindBullet(m, {1, 1}));
    }

    // 6b. Bolts have no range limit, and only stun every 3rd hit or at low HP.
    {
        Game g(18);
        g.ClearArena(30, 11);
        g.SetPlayerPos({2, 5});
        Enemy &b = g.SpawnEnemy(EnemyKind::Brute, {22, 5}); // 20 tiles away, 7 HP
        b.speed = 0;  // stationary target
        b.vision = 0;
        int id = b.id;
        std::vector<int> stunsAfterHit; // timesStunned after each hit
        int prevHp = b.maxHp;
        for(int t = 0; t < 40 && stunsAfterHit.size() < 5; ++t) {
            g.Wait();
            Enemy *e = g.EnemyById(id);
            if(!e) break;
            for(int k = e->hp; k < prevHp; ++k) stunsAfterHit.push_back(e->timesStunned);
            prevHp = e->hp;
        }
        check("Bolts keep flying past the old 6-tile range until they hit something",
              !stunsAfterHit.empty());
        // HP 7 -> 6,5 (no stun), 4 (3rd hit: stun), 3 (no), 2 (<= 1/3 HP: stun)
        check("Bolt hits 1-2 don't stun; 3rd hit stuns",
              stunsAfterHit.size() >= 3 && stunsAfterHit[0] == 0 && stunsAfterHit[1] == 0 && stunsAfterHit[2] == 1);
        check("Bolt that leaves enemy at low HP stuns",
              stunsAfterHit.size() >= 5 && stunsAfterHit[3] == 1 && stunsAfterHit[4] == 2);
        bool wallsOnly = true;
        for(auto &bl : g.bullets) wallsOnly = wallsOnly && g.Walkable(bl.pos);
        check("Bolts only vanish on walls/bodies (all live bolts on open tiles)", wallsOnly);
    }

    // 7. Infighting: a ranged enemy's bolt hits another enemy -> they fight each other.
    {
        Game g(9);
        g.ClearArena(20, 11);
        g.autoFire = false;
        g.SetPlayerPos({2, 5});
        Enemy &gr = g.SpawnEnemy(EnemyKind::Grunt, {6, 5});
        gr.stun = 3;
        gr.hp = gr.maxHp = 10;
        int gid = gr.id;
        Enemy &sp = g.SpawnEnemy(EnemyKind::Spitter, {8, 5});
        int sid = sp.id;
        g.Wait(); // spitter (aligned, in range) fires at the player
        bool shot = FindBullet(g, {-1, 0}, sid) != nullptr;
        g.Wait(); // bolt travels 8->6 and strikes the grunt
        Enemy *grunt = g.EnemyById(gid);
        Enemy *spit = g.EnemyById(sid);
        check("Ranged enemy fires bolts along a cardinal line", shot);
        check("Stray enemy bolt damages the enemy in its path",
              grunt && grunt->hp == grunt->maxHp - Archetype(EnemyKind::Spitter).atk && g.player.hp == g.player.maxHp);
        check("Infighting: victim and shooter switch aggro onto each other",
              grunt && spit && grunt->aggroId == sid && spit->aggroId == gid && g.infightCount >= 1);
        grunt->stun = 0;
        g.bullets.clear(); // isolate the grunt's decision from further bolts
        Vec2i before = grunt->pos;
        g.Wait();
        grunt = g.EnemyById(gid);
        check("Infighting: grunt advances on the spitter, not the player",
              grunt && grunt->pos.x > before.x);
    }

    // 8. Speed: fast enemies act more often (energy system).
    {
        Game g(10);
        g.ClearArena(20, 11);
        g.autoFire = false;
        g.SetPlayerPos({2, 5});
        Enemy &s = g.SpawnEnemy(EnemyKind::Skitter, {9, 5});
        int id = s.id;
        g.Wait();
        g.Wait();
        check("Skitter (speed 150) moves 3 tiles in 2 turns", g.EnemyById(id)->pos == Vec2i{6, 5});

    }

    // 8b. Player speed = reach: attack from SPEED tiles away, pierce lands SPEED tiles behind.
    {
        Game g(20);
        g.ClearArena(20, 11);
        g.autoFire = false;
        g.SetPlayerPos({2, 5});
        g.player.speed = 3;
        g.player.atk = 3;
        g.SpawnEnemy(EnemyKind::Grunt, {5, 5}); // 3 tiles away
        auto rep = g.Move({1, 0});
        check("Speed 3: kill an enemy 3 tiles away and land 3 tiles behind it (6 travelled)",
              rep.pierced && g.player.pos == Vec2i{8, 5} && g.AliveEnemies() == 0);

        Game b(21);
        b.ClearArena(20, 11);
        b.autoFire = false;
        b.SetPlayerPos({2, 5});
        b.player.speed = 3;
        Enemy &br = b.SpawnEnemy(EnemyKind::Brute, {5, 5});
        int bid = br.id;
        auto rb = b.Move({1, 0});
        Enemy *brp = b.EnemyById(bid);
        check("Speed 3: non-lethal reach attack bounces back to the starting tile",
              rb.bounced && b.player.pos == Vec2i{2, 5} && brp && brp->hp == brp->maxHp - b.player.atk &&
                  std::abs(b.player.bounceDist - 2.45f) < 0.01f);

        Game o(22);
        o.ClearArena(20, 11);
        o.autoFire = false;
        o.SetPlayerPos({2, 5});
        o.player.speed = 2;
        Enemy &og = o.SpawnEnemy(EnemyKind::Grunt, {5, 5});
        int oid = og.id;
        o.Move({1, 0});
        check("Enemy beyond reach: plain 1-tile move, no attack",
              o.player.pos == Vec2i{3, 5} && o.EnemyById(oid)->hp == o.EnemyById(oid)->maxHp);

        Game w(23);
        w.ClearArena(20, 11);
        w.autoFire = false;
        w.SetPlayerPos({2, 5});
        w.player.speed = 3;
        w.SetTile({4, 5}, Tile::Wall);
        Enemy &wg = w.SpawnEnemy(EnemyKind::Grunt, {5, 5});
        int wid = wg.id;
        w.SetTile({3, 5}, Tile::Floor);
        w.Move({1, 0});
        check("Walls block reach attacks", w.player.pos == Vec2i{3, 5} && w.EnemyById(wid)->hp == w.EnemyById(wid)->maxHp);

        Game f(24);
        f.ClearArena(20, 11);
        f.SetPlayerPos({4, 5});
        f.Move({1, 0});
        f.Move({0, 1});
        bool noFireOnMove = f.bullets.empty();
        f.Wait();
        check("Moving never fires; standing still (Space) fires the cross", noFireOnMove && f.bullets.size() == 4);
    }

    // 9. Level-up: XP from kills -> choose stat -> choose upgrade; Vampiric regen.
    {
        Game g(11);
        g.ClearArena(20, 11);
        g.autoFire = false;
        g.SetPlayerPos({4, 5});
        g.player.atk = 3;
        g.player.xp = g.XpToNext() - 1;
        g.SpawnEnemy(EnemyKind::Grunt, {5, 5});
        g.Move({1, 0});
        bool chooseStat = g.phase == Phase::ChooseStat && g.player.level == 2;
        auto blocked = g.Move({1, 0});
        int atk = g.player.atk;
        g.ChooseStat(StatChoice::Attack);
        bool chooseUp = g.phase == Phase::ChooseUpgrade && g.Offers().size() == 3 && g.player.atk == atk + 1;
        Upgrade picked = g.Offers()[0];
        g.ChooseUpgrade(0);
        check("Kill XP triggers level-up; movement blocked while choosing", chooseStat && !blocked.acted);
        check("Stat choice (ATK) applied, then 3 upgrade offers", chooseUp);
        check("Upgrade applied and play resumes",
              g.player.upgrades[(int)picked] == 1 && g.phase == Phase::Play);

        Game h(12);
        h.ClearArena(20, 11);
        h.autoFire = false;
        h.SetPlayerPos({4, 5});
        h.player.atk = 3;
        h.player.hp = 5;
        h.player.upgrades[(int)Upgrade::Vampiric] = 1;
        h.SpawnEnemy(EnemyKind::Grunt, {5, 5});
        h.Move({1, 0});
        check("Vampiric Shards: regen on melee kill", h.player.hp == 6);

        Game v(19);
        v.ClearArena(20, 11);
        v.SetPlayerPos({4, 5});
        v.player.hp = 5;
        v.player.upgrades[(int)Upgrade::Vampiric] = 1;
        Enemy &vg = v.SpawnEnemy(EnemyKind::Grunt, {5, 5});
        vg.hp = 1;
        vg.speed = 0;
        v.Wait(); // volley bolt kills the adjacent grunt
        check("Vampiric Shards: bolt kills do NOT regen", v.AliveEnemies() == 0 && v.player.hp == 5);

        Game a(25);
        a.ClearArena(20, 11);
        a.SetPlayerPos({4, 5});
        a.player.atk = 9;
        Enemy &ab = a.SpawnEnemy(EnemyKind::Brute, {6, 5});
        ab.speed = 0;
        int abid = ab.id;
        a.Wait();
        a.Wait();
        Enemy *abp = a.EnemyById(abid);
        check("ATK buffs melee only: bolt damage ignores ATK", abp && abp->hp == abp->maxHp - 1);

        Game k(13);
        k.ClearArena(20, 11);
        k.autoFire = false;
        k.pendingLevelUps = 1;
        k.phase = Phase::ChooseStat;
        int hp = k.player.maxHp, spd = k.player.speed;
        k.ChooseStat(StatChoice::Health);
        k.ChooseUpgrade(1);
        k.pendingLevelUps = 1;
        k.phase = Phase::ChooseStat;
        k.ChooseStat(StatChoice::Speed);
        check("Health and Speed stat choices", k.player.maxHp == hp + 3 && k.player.speed == spd + 1);
    }

    // 10. Camera: frames player + alerted enemies; hidden enemies ignored; smooth follow.
    {
        Game g(14);
        g.ClearArena(40, 22);
        g.SetPlayerPos({5, 10});
        g.ComputeCameraTarget(20, 15);
        bool alone = std::abs(g.camera.target.x - 5.5f) < 0.01f && std::abs(g.camera.target.y - 10.5f) < 0.01f;
        g.SpawnEnemy(EnemyKind::Grunt, {11, 10});  // 6 tiles: sees player
        g.SpawnEnemy(EnemyKind::Grunt, {30, 10});  // too far: unseen
        g.RefreshAwareness();
        auto alerted = g.AlertedEnemies();
        g.ComputeCameraTarget(20, 15);
        bool framed = alerted.size() == 1 && std::abs(g.camera.target.x - 8.5f) < 0.01f;
        float d0 = std::abs(g.camera.center.x - g.camera.target.x);
        g.Animate(0.05f, 20, 15);
        float d1 = std::abs(g.camera.center.x - g.camera.target.x);
        check("Camera centers on player when no enemy sees them", alone);
        check("Camera frames player + only enemies that see the player", framed);
        check("Camera moves smoothly toward target (not a snap)", d1 < d0 && d1 > 0.01f);

        Game w(15);
        w.ClearArena(40, 22);
        w.SetPlayerPos({5, 10});
        for(int y = 5; y < 16; ++y) w.SetTile({8, y}, Tile::Wall);
        w.SpawnEnemy(EnemyKind::Grunt, {10, 10});
        w.RefreshAwareness();
        check("Walls block enemy vision (hidden from camera)", w.AlertedEnemies().empty());

        Game z(16);
        z.ClearArena(60, 22);
        z.SetPlayerPos({5, 10});
        z.SpawnEnemy(EnemyKind::Spitter, {12, 10});
        z.SpawnEnemy(EnemyKind::Spitter, {5, 3});
        z.RefreshAwareness();
        z.ComputeCameraTarget(10, 8);
        check("Camera zooms out to fit several alerted enemies", z.camera.targetZoom < 1.f);
    }

    // 11. Procedural floor generation sanity.
    {
        Game g(17);
        g.NewRun();
        int stairs = 0;
        for(int y = 0; y < g.Height(); ++y)
            for(int x = 0; x < g.Width(); ++x) stairs += g.At({x, y}) == Tile::Stairs;
        bool enemiesOk = g.AliveEnemies() >= 5;
        for(auto &e : g.enemies) enemiesOk = enemiesOk && g.Walkable(e.pos) && e.pos != g.player.pos;
        check("Floor generation: stairs + enemies on walkable tiles", stairs == 1 && enemiesOk && g.Walkable(g.player.pos));

        Game hi(17);
        hi.NewRun();
        int baseCount = hi.AliveEnemies(), baseW = hi.Width();
        hi.player.level = 6;
        hi.GenerateFloor();
        check("Enemy count scales with player level (and arena grows)",
              hi.AliveEnemies() >= baseCount + 12 && hi.Width() > baseW);
        // Play a scripted run of random moves to make sure nothing breaks.
        unsigned s = 1;
        for(int i = 0; i < 2000; ++i) {
            s = s * 1103515245u + 12345u;
            Vec2i d[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            if(g.phase == Phase::ChooseStat) g.ChooseStat((StatChoice)((s >> 8) % 3));
            else if(g.phase == Phase::ChooseUpgrade) g.ChooseUpgrade((s >> 9) % 3);
            else if(g.phase == Phase::Dead) g.NewRun();
            else g.Move(d[(s >> 16) % 4]);
            g.Animate(0.016f, 30, 18);
        }
        check("2000-step random soak run stays consistent", g.player.hp >= 0 && g.player.hp <= g.player.maxHp);
    }

    // 13. Counter-enemies.
    auto arena = [](unsigned seed, int w, int h, Vec2i p) {
        Game g(seed);
        g.ClearArena(w, h);
        g.autoFire = false;
        g.SetPlayerPos(p);
        return g;
    };
    auto countKind = [](const Game &g, EnemyKind k) {
        int n = 0;
        for(auto &e : g.enemies) n += (e.alive && e.kind == k) ? 1 : 0;
        return n;
    };
    {
        Game g = arena(30, 20, 11, {4, 5});
        g.player.atk = 9;
        Enemy &s = g.SpawnEnemy(EnemyKind::Shieldbearer, {5, 5}); // spawns facing the player
        int sid = s.id;
        auto rep = g.Move({1, 0});
        Enemy *sp = g.EnemyById(sid);
        check("Shieldbearer: frontal lunge glances off (bounce, no damage)",
              rep.bounced && sp && sp->hp == sp->maxHp && g.player.pos == Vec2i{4, 5});

        Game f = arena(31, 20, 11, {5, 4});
        f.player.atk = 9;
        Enemy &fs = f.SpawnEnemy(EnemyKind::Shieldbearer, {5, 5});
        fs.facing = {-1, 0}; // shield to the west, we strike from the north
        f.Move({0, 1});
        check("Shieldbearer: flanking hit kills it", countKind(f, EnemyKind::Shieldbearer) == 0);

        Game t = arena(32, 20, 11, {4, 5});
        Enemy &ts = t.SpawnEnemy(EnemyKind::Shieldbearer, {5, 5});
        ts.stun = 1;
        int tid = ts.id;
        t.Move({1, 0});
        Enemy *tp = t.EnemyById(tid);
        check("Shieldbearer: shield drops while stunned", tp && tp->hp < tp->maxHp);

        // Guard break: 2 blocked hits shatter the shield, the 3rd hit lands.
        Game gb = arena(42, 20, 11, {4, 5});
        gb.player.atk = 9;
        gb.player.hp = gb.player.maxHp = 50;
        gb.SpawnEnemy(EnemyKind::Shieldbearer, {5, 5});
        auto b1 = gb.Move({1, 0});
        auto b2 = gb.Move({1, 0});
        auto b3 = gb.Move({1, 0});
        check("Shieldbearer: 2 blocks crack the shield, 3rd frontal hit kills",
              b1.bounced && b2.bounced && b3.pierced && countKind(gb, EnemyKind::Shieldbearer) == 0);

        // Turn cooldown: after turning it can't turn again for a couple of turns.
        Game tc = arena(43, 20, 11, {5, 2});
        Enemy &ts2 = tc.SpawnEnemy(EnemyKind::Shieldbearer, {5, 5});
        ts2.facing = {-1, 0};
        ts2.speed = 100; // Shieldbearers are speed 80; act every turn for a deterministic test
        int tsid = ts2.id;
        tc.Wait(); // turns north to face us
        Enemy *t2 = tc.EnemyById(tsid);
        bool turned = t2 && t2->facing == Vec2i{0, -1} && t2->shieldTurnCd > 0;
        tc.SetPlayerPos({t2->pos.x + 3, t2->pos.y}); // jump to its east side
        tc.Wait();
        t2 = tc.EnemyById(tsid);
        check("Shieldbearer: turns to face you, then can't turn again right away",
              turned && t2 && t2->facing == Vec2i{0, -1});
        tc.Wait();
        tc.Wait();
        t2 = tc.EnemyById(tsid);
        check("Shieldbearer: turns again once the cooldown is over", t2 && t2->facing != Vec2i{0, -1});
    }
    {
        Game g = arena(33, 20, 11, {4, 5});
        g.player.atk = 9;
        g.SpawnEnemy(EnemyKind::Splitter, {5, 5});
        g.Move({1, 0});
        bool near = true;
        for(auto &e : g.enemies)
            near = near && std::max(std::abs(e.pos.x - g.player.pos.x), std::abs(e.pos.y - g.player.pos.y)) <= 3;
        check("Splitter: pierce bursts it into 2 dazed Skitters around you",
              countKind(g, EnemyKind::Splitter) == 0 && countKind(g, EnemyKind::Skitter) == 2 && near &&
                  g.player.hp == g.player.maxHp);

        Game b = arena(34, 20, 11, {4, 5});
        Enemy &bs = b.SpawnEnemy(EnemyKind::Splitter, {5, 5});
        bs.hp = 1;
        bs.speed = 0;
        b.autoFire = true;
        b.Wait();
        check("Splitter: bolt kill does not split", b.AliveEnemies() == 0);
    }
    {
        Game g = arena(35, 20, 11, {4, 5});
        Enemy &l = g.SpawnEnemy(EnemyKind::Lurker, {5, 5}); // orthogonally adjacent: can't attack from here
        int lid = l.id;
        g.Wait();
        Enemy *lp = g.EnemyById(lid);
        bool diag = lp && std::abs(lp->pos.x - 4) == 1 && std::abs(lp->pos.y - 5) == 1;
        check("Lurker: never attacks orthogonally, slides to a diagonal", g.player.hp == g.player.maxHp && diag);
        g.Wait();
        check("Lurker: attacks from the diagonal",
              g.player.hp == g.player.maxHp - Archetype(EnemyKind::Lurker).atk);
    }
    {
        Game g = arena(36, 20, 11, {4, 5});
        g.player.atk = 9;
        g.SpawnEnemy(EnemyKind::Spiker, {5, 5});
        g.Move({1, 0});
        check("Spiker: thorns hurt you even on a killing blow",
              countKind(g, EnemyKind::Spiker) == 0 && g.player.hp == g.player.maxHp - g.ThornDamage());
    }
    {
        Game g = arena(37, 20, 11, {2, 5});
        g.player.speed = 3;
        Enemy &b = g.SpawnEnemy(EnemyKind::Blinker, {5, 5}); // in your line, within reach
        int bid = b.id;
        g.Wait();
        Enemy *bp = g.EnemyById(bid);
        check("Blinker: teleports out of your lines when lined up in reach",
              bp && bp->pos.x != 2 && bp->pos.y != 5 && bp->blinkCd > 0);

        Game x = arena(38, 7, 3, {1, 1}); // 5x1 corridor: nowhere off your line to go
        x.player.speed = 3;
        Enemy &xb = x.SpawnEnemy(EnemyKind::Blinker, {3, 1});
        int xid = xb.id;
        x.Wait();
        Enemy *xp = x.EnemyById(xid);
        check("Blinker: boxed in, it can't escape your line", xp && xp->pos.y == 1);
    }
    {
        Game g = arena(39, 20, 11, {2, 5});
        Enemy &n = g.SpawnEnemy(EnemyKind::Nest, {15, 5});
        int nid = n.id;
        for(int i = 0; i < 9; ++i) g.Wait();
        int kids = 0;
        for(auto &e : g.enemies) kids += (e.alive && e.parentId == nid) ? 1 : 0;
        Enemy *np = g.EnemyById(nid);
        check("Nest: immobile and spawns Skitters over time", np && np->pos == Vec2i{15, 5} && kids >= 2);
        for(int i = 0; i < 40; ++i) g.Wait();
        kids = 0;
        for(auto &e : g.enemies) kids += (e.alive && e.parentId == nid) ? 1 : 0;
        check("Nest: at most 4 living children", kids <= 4);
    }
    {
        Game g = arena(40, 40, 11, {4, 5});
        g.player.atk = 9;
        g.player.hp = g.player.maxHp = 100;
        Enemy &obs = g.SpawnEnemy(EnemyKind::Grunt, {6, 8}); // the witness
        obs.vision = 10;
        obs.speed = 0;
        int oid = obs.id;
        Enemy &farE = g.SpawnEnemy(EnemyKind::Grunt, {35, 5}); // can't see anything
        farE.vision = 1;
        int fid = farE.id;
        int farX = 0;
        bool reportedEarly = false;
        for(int i = 0; i < 3; ++i) {
            g.SpawnEnemy(EnemyKind::Grunt, g.player.pos + Vec2i{1, 0});
            if(i == 2) { Vec2i fp = g.EnemyById(fid)->pos; farX = std::abs(fp.x - 6) + std::abs(fp.y - 8); }
            if(i < 2) { g.Move({1, 0}); reportedEarly = reportedEarly || g.reportCount > 0; }
            else g.Move({1, 0});
        }
        check("Witness: 2 deaths seen -> no report yet; 3rd death -> ALARM",
              !reportedEarly && g.reportCount == 1 && g.rallyActive && g.rallyPos == Vec2i{6, 8} &&
                  g.EnemyById(oid)->witnessed == 0);
        { Vec2i fp = g.EnemyById(fid)->pos;
          check("Alarm: unaware enemies converge on the reporter's location", std::abs(fp.x - 6) + std::abs(fp.y - 8) < farX); }

        // A second report a few turns later rallies again but does not replay the alarm sound.
        for(int i = 0; i < 3; ++i) {
            g.EnemyById(oid)->vision = 20; // pierce speed-bonus carries us further each kill
            g.pendingLevelUps = 0; // skip level-up screens: they'd block the moves
            g.phase = Phase::Play;
            g.SpawnEnemy(EnemyKind::Grunt, g.player.pos + Vec2i{1, 0});
            g.Move({1, 0});
        }
        int alarms = 0;
        for(auto s : g.sfx) alarms += s == Sfx::Alarm;
        check("Alarm sound has a cooldown (2 reports in a few turns -> 1 alarm sound)",
              g.reportCount == 2 && alarms == 1);

        // Pathfinding: an enemy behind a wall routes around it instead of freezing.
        {
            auto manhattan = [](Vec2i a, Vec2i b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y); };
            Game pw = arena(77, 21, 13, {15, 6});
            for(int y = 2; y <= 10; ++y) pw.SetTile({10, y}, Tile::Wall); // wall between us
            Enemy &we = pw.SpawnEnemy(EnemyKind::Grunt, {5, 6});
            int wid = we.id;
            pw.rallyActive = true; pw.rallyTurns = 99; pw.rallyPos = {15, 6};
            pw.player.hp = pw.player.maxHp = 999;
            pw.SetPlayerPos({18, 11});
            int start = manhattan(we.pos, Vec2i{15, 6});
            for(int t = 0; t < 25; ++t) { pw.EnemyById(wid)->vision = 0; pw.Wait(); }
            Enemy *after = pw.EnemyById(wid);
            check("Rally: enemy walled off routes around the wall (BFS) instead of getting stuck",
                  after && manhattan(after->pos, Vec2i{15, 6}) <= 2 && start > 2);
        }

        // Shrapnel: a packed crowd no longer chain-reacts; only the pierced enemy dies.
        {
            Game sh = arena(80, 20, 11, {3, 5});
            sh.player.atk = 50;
            sh.player.upgrades[(int)Upgrade::Shrapnel] = 5;
            for(int y = 3; y <= 7; ++y)
                for(int x = 4; x <= 8; ++x)
                    if(!(x == 4 && y == 5)) sh.SpawnEnemy(EnemyKind::Grunt, {x, y}).hp = 2;
            sh.SpawnEnemy(EnemyKind::Grunt, {4, 5});
            int before = (int)sh.enemies.size();
            auto r = sh.Move({1, 0});
            int alive = 0;
            for(auto &e : sh.enemies) alive += e.alive ? 1 : 0;
            check("Shrapnel: no chain reaction in a crowd, only pierced enemies die",
                  r.pierced && r.kills == 1 && alive == before - 1);
        }
        // Duelist: parries a lunge from 2+ tiles, falls to an adjacent hit.
        {
            Game du = arena(81, 20, 11, {3, 5});
            du.player.atk = 50; du.player.speed = 3;
            du.player.hp = du.player.maxHp = 30;
            Enemy &d1 = du.SpawnEnemy(EnemyKind::Duelist, {6, 5});
            int did = d1.id;
            auto r1 = du.Move({1, 0});
            bool parried = r1.bounced && du.EnemyById(did) && du.player.hp < 30 && du.player.pos == Vec2i{3, 5};
            Game du2 = arena(82, 20, 11, {3, 5});
            du2.player.atk = 50; du2.player.speed = 3;
            du2.SpawnEnemy(EnemyKind::Duelist, {4, 5});
            auto r2 = du2.Move({1, 0});
            check("Duelist: parries long-reach lunges (bounce + damage), dies to an adjacent hit", parried && r2.pierced);
        }
        // Anchor: inside its field your reach is 1.
        {
            Game an = arena(83, 20, 11, {3, 5});
            an.player.speed = 4;
            int free = an.Reach();
            an.SpawnEnemy(EnemyKind::Anchor, {3, 8});
            check("Anchor: dampening field caps reach to 1 (reach 4 -> 1)", free == 4 && an.Reach() == 1 && an.Anchored());
        }

        // Auto-pick: during an alarm level-ups resolve instantly, no menu.
        {
            Game ap = arena(78, 20, 11, {5, 5});
            ap.autoPick = AutoPick::InAlert;
            ap.rallyActive = true; ap.rallyTurns = 50; ap.rallyPos = {2, 2};
            int lvl = ap.player.level;
            for(int i = 0; i < 6 && ap.player.level == lvl; ++i) {
                ap.SpawnEnemy(EnemyKind::Brute, ap.player.pos + Vec2i{1, 0}).hp = 1;
                ap.player.atk = 50;
                ap.Move({1, 0});
            }
            int ranks = 0;
            for(int u = 0; u < (int)Upgrade::Count; ++u) ranks += ap.player.upgrades[u];
            check("Auto-pick (in alert): level-up applied with no menu pause",
                  ap.player.level > lvl && ap.phase == Phase::Play && ap.pendingLevelUps == 0 && ranks > 0);
            Game off = arena(79, 20, 11, {5, 5});
            off.autoPick = AutoPick::InAlert; // no alarm -> menu as usual
            off.player.xp = off.XpToNext() - 1;
            off.SpawnEnemy(EnemyKind::Grunt, off.player.pos + Vec2i{1, 0}).hp = 1;
            off.player.atk = 50;
            off.Move({1, 0});
            check("Auto-pick (in alert): outside an alarm the menu still opens", off.phase == Phase::ChooseStat);
            off.CycleAutoPick(); // -> Always: resolves the open menu immediately
            check("Tab to 'Always' resolves the open level-up at once",
                  off.autoPick == AutoPick::Always && off.phase == Phase::Play && off.pendingLevelUps == 0);
        }
    }
    {
        Game g(41);
        g.NewRun();
        g.player.level = 8;
        g.depth = 20;
        g.GenerateFloor();
        int kinds = 0;
        for(int k = 0; k < (int)EnemyKind::Count; ++k) kinds += countKind(g, (EnemyKind)k) > 0;
        check("Depth 20 floor mixes in the counter-enemies (incl. Nest)",
              kinds >= 7 && countKind(g, EnemyKind::Nest) >= 1);
        unsigned s = 7;
        for(int i = 0; i < 3000; ++i) {
            s = s * 1103515245u + 12345u;
            Vec2i d[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            if(g.phase == Phase::ChooseStat) g.ChooseStat((StatChoice)((s >> 8) % 3));
            else if(g.phase == Phase::ChooseUpgrade) g.ChooseUpgrade((s >> 9) % 3);
            else if(g.phase == Phase::Dead) { g.NewRun(); g.depth = 20; g.GenerateFloor(); }
            else if((s >> 20) % 5 == 0) g.Wait();
            else g.Move(d[(s >> 16) % 4]);
            g.Animate(0.016f, 30, 18);
        }
        bool sane = g.player.hp >= 0 && g.player.hp <= g.player.maxHp && g.AliveEnemies() <= 120;
        check("3000-step deep-floor soak with all enemy types stays consistent", sane);
    }

    // 14. Logic emits sound events for the scene to play.
    {
        auto has = [](const Game &g, Sfx s) {
            for(auto x : g.sfx) if(x == s) return true;
            return false;
        };
        Game g(50);
        g.ClearArena(20, 11);
        g.SetPlayerPos({4, 5});
        g.sfx.clear();
        g.Move({0, 1});
        bool step = has(g, Sfx::Step);
        g.sfx.clear();
        g.Wait();
        bool shoot = has(g, Sfx::Shoot);
        g.sfx.clear();
        g.SpawnEnemy(EnemyKind::Brute, g.player.pos + Vec2i{1, 0});
        g.Move({1, 0});
        bool bounce = has(g, Sfx::Bounce);
        g.sfx.clear();
        g.player.atk = 99;
        g.Move({1, 0});
        check("Sound events: step, volley, bounce, pierce + shatter",
              step && shoot && bounce && has(g, Sfx::Pierce) && has(g, Sfx::Shatter));
        for(int i = 0; i < 200; ++i) g.Wait();
        check("Sound event queue is bounded when nobody drains it", g.sfx.size() <= 64);
    }

    // 12. Procedural sprites rasterise headlessly.
    {
        Gorgon::Initialize("ShardWardenTest");
        Sprites sp;
        sp.Generate();
        SoundBank sb;
        sb.Generate();
        bool allSfx = true;
        for(auto &w : sb.raw) allSfx = allSfx && w.GetSize() > 500;
        bool allNotes = true;
        for(int i = 0; i < SoundBank::MelodyLength(); ++i) {
            auto it = sb.notes.find(SoundBank::MelodyNote(i));
            allNotes = allNotes && it != sb.notes.end() && it->second.GetSize() > 1000;
            int b = SoundBank::BassNote(i);
            if(b >= 0) allNotes = allNotes && sb.notes.count(b);
        }
        check("All sound effects synthesised procedurally", allSfx);
        check("Every melody & bass note synthesised", allNotes);
        int start = sb.MusicStep();
        for(int i = 0; i < SoundBank::MelodyLength(); ++i) sb.PlayMusicStep(); // no device: advances silently
        const float loopSec = SoundBank::AlertBarSeconds() * SoundBank::ALERT_BARS;
        bool alertAssets = std::abs(float(sb.breakLoop.GetSize()) - loopSec * 44100.f) < 4.f &&
                           sb.kick.GetSize() > 0 && sb.snare.GetSize() > 0;
        for(int bar = 0; bar < SoundBank::ALERT_BARS; ++bar) {
            for(int st = 0; st < 8; ++st) alertAssets = alertAssets && sb.piano.count(SoundBank::AlertArpNote(bar, st));
            for(int i = 0; i < 4; ++i) alertAssets = alertAssets && sb.treble.count(SoundBank::AlertTrebleNote(bar, i));
        }
        float peakLoop = 0.f;
        for(unsigned long i = 0; i < sb.breakLoop.GetSize(); ++i) peakLoop = std::max(peakLoop, std::fabs(sb.breakLoop(i, 0)));
        alertAssets = alertAssets && peakLoop > 0.5f && peakLoop <= 0.86f;
        check("Alert harmony follows the loop: bar 0 at 0s, bar 1 after one bar, wraps after 4",
              SoundBank::AlertBarAt(0.f) == 0 && SoundBank::AlertBarAt(SoundBank::AlertBarSeconds() * 1.01f) == 1 &&
              SoundBank::AlertBarAt(loopSec + 0.01f) == 0);
        check("Alert mode: 4-bar breakcore loop @182bpm (drums+sub+pads+glitter+stabs), reverb piano & treble notes", alertAssets);
        check("Alert mode: steps->piano, bounce/block->drums, kills->treble",
              SoundBank::AlertMapping(Sfx::Step) == AlertVoice::Silent &&
              SoundBank::AlertMapping(Sfx::Bounce) == AlertVoice::Drum &&
              SoundBank::AlertMapping(Sfx::Block) == AlertVoice::HeavyDrum &&
              SoundBank::AlertMapping(Sfx::Shatter) == AlertVoice::Treble &&
              SoundBank::AlertMapping(Sfx::Explode) == AlertVoice::Treble &&
              SoundBank::AlertMapping(Sfx::Hurt) == AlertVoice::Normal);
        sb.SetAlert(true);
        bool on = sb.IsAlert();
        sb.SetAlert(false);
        check("Alert mode toggles (headless-safe)", on && !sb.IsAlert());
        float lowEnergy = 0.f;
        for(unsigned long i = 0; i < sb.blockDrum.GetSize(); ++i) lowEnergy += std::fabs(sb.blockDrum(i, 0));
        check("Block drum: deep, long boom (>= 0.5 s, strong body)",
              sb.blockDrum.GetSize() >= unsigned(0.5f * 44100) && lowEnergy / sb.blockDrum.GetSize() > 0.05f);
        check("Alarm = horn + klaxon layered (2 s)", sb.raw[(size_t)Sfx::Alarm].GetSize() == unsigned(2.0f * 44100));
        check("Music advances one note per step and loops", sb.MusicStep() == start &&
              SoundBank::MelodyNote(SoundBank::MelodyLength()) == SoundBank::MelodyNote(0));

        check("Procedural CGI sprites generated", sp.player.GetWidth() == 32 && sp.enemy[(int)EnemyKind::Nest].GetWidth() == 32 && sp.enemy[(int)EnemyKind::Lurker].GetWidth() == 32 &&
                                                      sp.shard[2].GetWidth() == 16);
    }

    std::cout << "=== Result: " << passed << "/" << (passed + failed) << " passed ===" << std::endl;
    return failed == 0 ? 0 : 1;
}

} // namespace

int Main(const std::vector<std::string> &args) {
    bool smoke = false;
    for(size_t i = 0; i < args.size(); ++i) {
        if(args[i] == "--export-audio") {
            // Writes the alarm and the alert-mode loop as WAV files for previewing.
            std::string dir = i + 1 < args.size() ? args[i + 1] : ".";
            SoundBank sb;
            sb.Generate();
            bool ok = sb.raw[(size_t)Sfx::Alarm].ExportWav(dir + "/alarm.wav") &&
                      sb.breakLoop.ExportWav(dir + "/alert_loop.wav") &&
                      sb.blockDrum.ExportWav(dir + "/block_drum.wav");
            std::cout << (ok ? "exported to " : "export FAILED to ") << dir << std::endl;
            return ok ? 0 : 1;
        }
    }
    for(auto &a : args) {
        if(a == "--selftest") return RunSelfTest();
        if(a == "--smoke") smoke = true;
    }

    Gorgon::Initialize("ShardWarden");
    Gorgon::SceneManager manager({1024, 704}, "Shard Warden - Gorgon");
    // Window X button: stop the scene loop too, otherwise the process keeps running with no window.
    manager.ClosingEvent.Register([&manager](bool &) { manager.Quit(); });
    Gorgon::UI::Initialize(6);
    manager.NewScene<GameScene>(SCENE_GAME, smoke);
    manager.SwitchScene(SCENE_GAME);
    manager.Run();
    if(smoke) std::cout << "[PASS] smoke run completed" << std::endl;
    return 0;
}
