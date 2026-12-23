#include "GameScene.h"

#include <Gorgon/CGI/Circle.h>
#include <Gorgon/CGI/Polygon.h>
#include <Gorgon/Geometry/PointList.h>
#include <Gorgon/Input/Keyboard.h>
#include <Gorgon/Widgets/Registry.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <sstream>

namespace ShardWarden {

using namespace Gorgon;
using Gorgon::Geometry::Pointf;
using Gorgon::Geometry::PointList;
using Gorgon::Graphics::Bitmap;
using Gorgon::Graphics::RGBA;
using Gorgon::Graphics::RGBAf;

namespace {
const float TILE_PX = 32.f;
const int HUD_H = 52;
const float PI_F = 3.14159265358979f;

Bitmap Blank(int s) {
    Bitmap b({s, s}, Graphics::ColorMode::RGBA);
    b.Clear();
    return b;
}

PointList<Pointf> Poly(float cx, float cy, float r, int n, float rot) {
    PointList<Pointf> pts;
    for(int i = 0; i < n; ++i) {
        float a = rot + 2.f * PI_F * i / n;
        pts.Push({cx + std::cos(a) * r, cy + std::sin(a) * r});
    }
    return pts;
}

PointList<Pointf> Star(float cx, float cy, float ro, float ri, int n, float rot) {
    PointList<Pointf> pts;
    for(int i = 0; i < n * 2; ++i) {
        float r = (i % 2 == 0) ? ro : ri;
        float a = rot + PI_F * i / n;
        pts.Push({cx + std::cos(a) * r, cy + std::sin(a) * r});
    }
    return pts;
}

RGBA Hex(uint32_t c, uint8_t a = 255) { return RGBA(uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c), a); }

// Single float-only entry point avoids int/float overload ambiguity.
void DS(const Graphics::RectangularDrawable &d, Graphics::Layer &l, float x, float y, float w, float h,
        RGBAf c = RGBAf(1.f, 1.f, 1.f, 1.f)) {
    d.DrawStretched(l, x, y, w, h, c);
}

RGBAf HexF(uint32_t c, float a = 1.f) {
    return RGBAf(((c >> 16) & 0xff) / 255.f, ((c >> 8) & 0xff) / 255.f, (c & 0xff) / 255.f, a);
}
} // namespace

// ============================================================================
void Sprites::Generate() {
    if(generated) return;
    using CGI::SolidFill;

    player = Blank(32);
    CGI::Polyfill(player, Poly(16, 16, 14, 4, 0), SolidFill<RGBA>({40, 230, 255, 255}));
    CGI::Polyfill(player, Poly(16, 16, 8, 4, 0), SolidFill<RGBA>({200, 250, 255, 255}));
    CGI::Circle(player, Pointf{16, 16}, 3.f, SolidFill<RGBA>({255, 255, 255, 255}));

    floor = Blank(32);
    CGI::Rectangle(floor, Geometry::Rectanglef{0, 0, 32, 32}, SolidFill<RGBA>({30, 34, 52, 255}));
    CGI::Rectangle(floor, Geometry::Rectanglef{1, 1, 30, 30}, SolidFill<RGBA>({38, 43, 64, 255}));
    CGI::Circle(floor, Pointf{16, 16}, 1.5f, SolidFill<RGBA>({52, 58, 86, 255}));

    wall = Blank(32);
    CGI::Rectangle(wall, Geometry::Rectanglef{0, 0, 32, 32}, SolidFill<RGBA>({70, 66, 96, 255}));
    CGI::Rectangle(wall, Geometry::Rectanglef{2, 2, 28, 28}, SolidFill<RGBA>({98, 92, 132, 255}));
    CGI::Rectangle(wall, Geometry::Rectanglef{2, 15, 28, 2}, SolidFill<RGBA>({70, 66, 96, 255}));
    CGI::Rectangle(wall, Geometry::Rectanglef{15, 2, 2, 13}, SolidFill<RGBA>({70, 66, 96, 255}));

    stairs = Blank(32);
    for(int i = 0; i < 4; ++i)
        CGI::Rectangle(stairs, Geometry::Rectanglef{4.f + i * 3.f, 6.f + i * 6.f, 24.f - i * 6.f, 4.f},
                       SolidFill<RGBA>({255, 220, 90, 255}));

    // Enemies
    enemy[(int)EnemyKind::Grunt] = Blank(32);
    CGI::Polyfill(enemy[(int)EnemyKind::Grunt], Poly(16, 16, 13, 4, PI_F / 4), SolidFill<RGBA>(Hex(0xff4a5a)));
    CGI::Circle(enemy[(int)EnemyKind::Grunt], Pointf{16, 16}, 4.f, SolidFill<RGBA>({255, 220, 220, 255}));

    enemy[(int)EnemyKind::Skitter] = Blank(32);
    CGI::Polyfill(enemy[(int)EnemyKind::Skitter], Poly(16, 17, 13, 3, -PI_F / 2), SolidFill<RGBA>(Hex(0xffa030)));
    CGI::Circle(enemy[(int)EnemyKind::Skitter], Pointf{16, 18}, 3.f, SolidFill<RGBA>({255, 245, 200, 255}));

    enemy[(int)EnemyKind::Brute] = Blank(32);
    CGI::Polyfill(enemy[(int)EnemyKind::Brute], Poly(16, 16, 15, 6, 0), SolidFill<RGBA>(Hex(0xb060ff)));
    CGI::Polyfill(enemy[(int)EnemyKind::Brute], Poly(16, 16, 9, 6, PI_F / 6), SolidFill<RGBA>({90, 30, 160, 255}));
    CGI::Circle(enemy[(int)EnemyKind::Brute], Pointf{16, 16}, 4.f, SolidFill<RGBA>({255, 160, 255, 255}));

    enemy[(int)EnemyKind::Spitter] = Blank(32);
    CGI::Circle(enemy[(int)EnemyKind::Spitter], Pointf{16, 16}, 12.f, SolidFill<RGBA>(Hex(0x50f090)));
    CGI::Circle(enemy[(int)EnemyKind::Spitter], Pointf{16, 16}, 6.f, SolidFill<RGBA>({20, 60, 40, 255}));
    CGI::Circle(enemy[(int)EnemyKind::Spitter], Pointf{16, 16}, 2.5f, SolidFill<RGBA>({220, 255, 230, 255}));

    {
        auto &sb = enemy[(int)EnemyKind::Shieldbearer];
        sb = Blank(32);
        CGI::Circle(sb, Pointf{16, 16}, 12.f, SolidFill<RGBA>(Hex(0x5aa0ff)));
        CGI::Circle(sb, Pointf{16, 16}, 7.f, SolidFill<RGBA>({25, 45, 95, 255}));
        CGI::Circle(sb, Pointf{16, 16}, 3.f, SolidFill<RGBA>({210, 230, 255, 255}));

        auto &sp = enemy[(int)EnemyKind::Splitter];
        sp = Blank(32);
        CGI::Circle(sp, Pointf{11, 16}, 8.5f, SolidFill<RGBA>(Hex(0xff60c8)));
        CGI::Circle(sp, Pointf{21, 16}, 8.5f, SolidFill<RGBA>(Hex(0xd040a0)));
        CGI::Circle(sp, Pointf{11, 16}, 2.5f, SolidFill<RGBA>({255, 230, 245, 255}));
        CGI::Circle(sp, Pointf{21, 16}, 2.5f, SolidFill<RGBA>({255, 230, 245, 255}));

        auto &lu = enemy[(int)EnemyKind::Lurker]; // points diagonally: it lives off your cross
        lu = Blank(32);
        CGI::Polyfill(lu, Star(16, 16, 15, 5, 4, PI_F / 4), SolidFill<RGBA>(Hex(0x30e0d0)));
        CGI::Circle(lu, Pointf{16, 16}, 3.f, SolidFill<RGBA>({220, 255, 250, 255}));

        auto &sk = enemy[(int)EnemyKind::Spiker];
        sk = Blank(32);
        CGI::Polyfill(sk, Star(16, 16, 15, 8, 8, 0), SolidFill<RGBA>(Hex(0xe8e040)));
        CGI::Circle(sk, Pointf{16, 16}, 5.f, SolidFill<RGBA>({120, 100, 20, 255}));

        auto &bl = enemy[(int)EnemyKind::Blinker];
        bl = Blank(32);
        CGI::Circle(bl, Pointf{16, 16}, 11.f, 3.f, SolidFill<RGBA>(Hex(0xd8d8ff)));
        CGI::Circle(bl, Pointf{16, 16}, 4.f, SolidFill<RGBA>({255, 255, 255, 255}));

        auto &du = enemy[(int)EnemyKind::Duelist]; // diamond with a crossed-blade slash
        du = Blank(32);
        CGI::Polyfill(du, Star(16, 16, 15.f, 4.f, 4, 0), SolidFill<RGBA>(Hex(0xff7050)));
        CGI::Polyfill(du, Poly(16, 16, 6.f, 4, PI_F / 4), SolidFill<RGBA>({255, 235, 220, 255}));

        auto &an = enemy[(int)EnemyKind::Anchor]; // heavy square with a ring
        an = Blank(32);
        CGI::Polyfill(an, Poly(16, 16, 14.5f, 4, PI_F / 4), SolidFill<RGBA>(Hex(0x90a8c0)));
        CGI::Circle(an, Pointf{16, 16}, 7.f, 2.5f, SolidFill<RGBA>({30, 40, 60, 255}));

        auto &ne = enemy[(int)EnemyKind::Nest];
        ne = Blank(32);
        CGI::Polyfill(ne, Poly(16, 16, 15.5f, 6, PI_F / 6), SolidFill<RGBA>(Hex(0xb02840)));
        CGI::Circle(ne, Pointf{11, 12}, 3.f, SolidFill<RGBA>({40, 5, 12, 255}));
        CGI::Circle(ne, Pointf{21, 12}, 3.f, SolidFill<RGBA>({40, 5, 12, 255}));
        CGI::Circle(ne, Pointf{16, 21}, 3.f, SolidFill<RGBA>({40, 5, 12, 255}));
    }

    boltPlayer = Blank(16);
    CGI::Circle(boltPlayer, Pointf{8, 8}, 5.f, SolidFill<RGBA>({120, 255, 240, 255}));
    CGI::Circle(boltPlayer, Pointf{8, 8}, 2.5f, SolidFill<RGBA>({255, 255, 255, 255}));

    boltEnemy = Blank(16);
    CGI::Circle(boltEnemy, Pointf{8, 8}, 5.5f, SolidFill<RGBA>({120, 255, 120, 255}));
    CGI::Circle(boltEnemy, Pointf{8, 8}, 2.5f, SolidFill<RGBA>({240, 255, 200, 255}));

    dot = Blank(8);
    CGI::Circle(dot, Pointf{4, 4}, 3.2f, SolidFill<RGBA>({255, 255, 255, 255}));

    glow = Blank(64);
    for(int i = 0; i < 12; ++i)
        CGI::Circle(glow, Pointf{32, 32}, 30.f - i * 2.4f, SolidFill<RGBA>({255, 255, 255, 18}));

    // Shard fragments (white, tinted when drawn)
    shard[0] = Blank(16);
    CGI::Polyfill(shard[0], PointList<Pointf>{{2, 14}, {8, 1}, {14, 12}}, SolidFill<RGBA>({255, 255, 255, 255}));
    shard[1] = Blank(16);
    CGI::Polyfill(shard[1], PointList<Pointf>{{1, 6}, {12, 2}, {15, 9}, {5, 15}}, SolidFill<RGBA>({255, 255, 255, 255}));
    shard[2] = Blank(16);
    CGI::Polyfill(shard[2], PointList<Pointf>{{3, 3}, {15, 7}, {2, 13}}, SolidFill<RGBA>({255, 255, 255, 255}));

    generated = true;
}

void Sprites::Prepare() {
    Generate();
    if(prepared) return;
    for(Bitmap *b : {&player, &floor, &wall, &stairs, &boltPlayer, &boltEnemy, &dot, &glow, &shard[0], &shard[1], &shard[2]})
        b->Prepare();
    for(auto &e : enemy) e.Prepare();
    prepared = true;
}

// ============================================================================
GameScene::GameScene(SceneManager &parent, SceneID id, bool smoke)
    : Scene(parent, id), game((unsigned)std::time(nullptr)), smoke(smoke) {
    game.NewRun();
}

void GameScene::first_activation() {
    sprites.Prepare();
    sounds.Init(); // silently stays quiet if no audio device
    lastTurn = game.turn;
}

float GameScene::viewTilesW() const {
    auto sz = graphics.GetCalculatedSize();
    return std::max(8.f, sz.Width / TILE_PX);
}

float GameScene::viewTilesH() const {
    auto sz = graphics.GetCalculatedSize();
    return std::max(6.f, (sz.Height - HUD_H) / TILE_PX);
}

void GameScene::KeyEvent(Input::Key key, float state) {
    using namespace Input::Keyboard;
    if(state < 0.5f) return;
    if(key == Keycodes::Escape) { parent->Quit(); return; }
    if(key == Keycodes::M) { sounds.ToggleMute(); return; }
    if(key == Keycodes::N) { sounds.ToggleMusic(); return; }

    switch(game.phase) {
    case Phase::Play:
        if(key == Keycodes::Up || key == Keycodes::W) game.Move({0, -1});
        else if(key == Keycodes::Down || key == Keycodes::S) game.Move({0, 1});
        else if(key == Keycodes::Left || key == Keycodes::A) game.Move({-1, 0});
        else if(key == Keycodes::Right || key == Keycodes::D) game.Move({1, 0});
        else if(key == Keycodes::Space || key == Keycodes::Numpad_5) game.Wait();
        else if(key == Keycodes::R) game.NewRun();
        else if(key == Keycodes::Tab) game.CycleAutoPick();
        break;
    case Phase::ChooseStat:
    case Phase::ChooseUpgrade:
        if(key == Keycodes::Tab) { game.CycleAutoPick(); break; }
        if(key == Keycodes::Enter) { game.AutoLevelUp(); break; }   // auto-pick just this time
        if(game.phase != Phase::ChooseStat) goto upgradeKeys;
        if(key == Keycodes::Number_1 || key == Keycodes::Numpad_1) game.ChooseStat(StatChoice::Attack);
        else if(key == Keycodes::Number_2 || key == Keycodes::Numpad_2) game.ChooseStat(StatChoice::Health);
        else if(key == Keycodes::Number_3 || key == Keycodes::Numpad_3) game.ChooseStat(StatChoice::Speed);
        break;
    upgradeKeys:
        if(key == Keycodes::Number_1 || key == Keycodes::Numpad_1) game.ChooseUpgrade(0);
        else if(key == Keycodes::Number_2 || key == Keycodes::Numpad_2) game.ChooseUpgrade(1);
        else if(key == Keycodes::Number_3 || key == Keycodes::Numpad_3) game.ChooseUpgrade(2);
        break;
    case Phase::Dead:
        if(key == Keycodes::R || key == Keycodes::Enter) game.NewRun();
        break;
    }
}

void GameScene::doframe(unsigned delta) {
    float dt = std::min(0.1f, delta / 1000.f);
    time += dt;
    if(smoke) {
        // Scripted inputs to exercise the full render path, then quit.
        static const Vec2i script[] = {{1, 0}, {0, 1}, {1, 0}, {0, -1}, {1, 0}, {-1, 0}};
        if(smokeFrames % 10 == 0) {
            if(game.phase == Phase::ChooseStat) game.ChooseStat(StatChoice::Attack);
            else if(game.phase == Phase::ChooseUpgrade) game.ChooseUpgrade(0);
            else if(game.phase == Phase::Dead) game.NewRun();
            else game.Move(script[(smokeFrames / 10) % 6]);
        }
        if(smokeFrames == 60) { // exercise alert-mode audio (loop, piano, drums, treble) for real
            game.rallyActive = true;
            game.rallyTurns = 999;
            game.rallyPos = game.player.pos;
            game.Sound(Sfx::Alarm);
            game.Sound(Sfx::Bounce);
            game.Sound(Sfx::Shatter);
        }
        if(++smokeFrames > 180) parent->Quit();
    }
    game.Animate(dt, viewTilesW(), viewTilesH());
    // Music: one note per world turn (every move / attack / Space).
    if(game.turn != lastTurn) {
        sounds.SetAlert(game.rallyActive); // so the very first alarm step is already a piano note
        sounds.PlayMusicStep();
        lastTurn = game.turn;
    }
    sounds.SetAlert(game.rallyActive); // breakbeat + piano/drum/treble while the alarm is up
    sounds.PlayEvents(game.sfx);
}

void GameScene::render() {
    graphics.Clear();
    auto sz = graphics.GetCalculatedSize();
    const auto &cam = game.camera;
    const float tpx = TILE_PX * cam.zoom;
    const float cx = sz.Width * 0.5f, cy = HUD_H + (sz.Height - HUD_H) * 0.5f;

    Pointf shake{0.f, 0.f};
    if(cam.shake > 0.01f) {
        float s = cam.shake * TILE_PX;
        shake.X = ((std::rand() % 200) / 100.f - 1.f) * s;
        shake.Y = ((std::rand() % 200) / 100.f - 1.f) * s;
    }
    auto toScreen = [&](float wx, float wy) {
        return Pointf{(wx - cam.center.x) * tpx + cx + shake.X, (wy - cam.center.y) * tpx + cy + shake.Y};
    };

    DS(sprites.white, graphics, 0, 0, sz.Width, sz.Height, RGBAf(0.04f, 0.04f, 0.08f, 1.f));

    // --- tiles, lit around the player ---
    const auto &pl = game.player;
    int x0 = std::max(0, int(cam.center.x - cx / tpx) - 2), x1 = std::min(game.Width() - 1, int(cam.center.x + cx / tpx) + 2);
    int y0 = std::max(0, int(cam.center.y - (cy - HUD_H) / tpx) - 2),
        y1 = std::min(game.Height() - 1, int(cam.center.y + (cy - HUD_H) / tpx) + 2);
    for(int y = y0; y <= y1; ++y)
        for(int x = x0; x <= x1; ++x) {
            Tile t = game.At({x, y});
            float d = std::hypot(x - pl.vis.x, y - pl.vis.y);
            float light = std::clamp(1.15f - d / 11.f, 0.22f, 1.f);
            Pointf p = toScreen((float)x, (float)y);
            Bitmap &b = t == Tile::Wall ? sprites.wall : sprites.floor;
            DS(b, graphics, p.X, p.Y, tpx + 0.5f, tpx + 0.5f, RGBAf(light, light, light, 1.f));
            if(t == Tile::Stairs) {
                float pulse = 0.7f + 0.3f * std::sin(time * 4.f);
                DS(sprites.stairs, graphics, p.X, p.Y, tpx, tpx, RGBAf(1.f, 1.f, 1.f, pulse));
            }
        }

    // --- persistent debris (shattered enemies) ---
    for(const auto &d : game.debris) {
        float s = d.size * tpx;
        Pointf p = toScreen(d.pos.x, d.pos.y);
        DS(sprites.shard[d.shape], graphics, p.X - s * 0.5f, p.Y - s * 0.5f, s, s, HexF(d.color, 0.9f));
    }

    // --- bullets ---
    for(const auto &b : game.bullets) {
        Pointf p = toScreen(b.vis.x + 0.5f, b.vis.y + 0.5f);
        float s = tpx * 0.45f;
        DS(sprites.glow, graphics, p.X - s, p.Y - s, s * 2, s * 2,
                                   b.ownerId < 0 ? RGBAf(0.4f, 1.f, 0.95f, 0.5f) : RGBAf(0.4f, 1.f, 0.4f, 0.5f));
        DS(b.ownerId < 0 ? sprites.boltPlayer : sprites.boltEnemy, graphics,p.X - s * 0.5f, p.Y - s * 0.5f, s, s);
    }

    // --- alarm rally point ---
    if(game.rallyActive) {
        Pointf rp = toScreen(game.rallyPos.x + 0.5f, game.rallyPos.y + 0.5f);
        float pulse = 0.5f + 0.5f * std::sin(time * 8.f);
        float r = tpx * (1.2f + pulse * 0.6f);
        DS(sprites.glow, graphics, rp.X - r, rp.Y - r, r * 2, r * 2, RGBAf(1.f, 0.15f, 0.1f, 0.35f + 0.3f * pulse));
    }

    // --- enemies: always visible to the player, shaded by the same darkness as the floor.
    // Vision radius only decides whether an enemy has noticed you (glow + "!" + camera framing).
    // Anchor dampening fields (reach drops to 1 inside)
    for(const auto &e : game.enemies) {
        if(!e.alive || e.kind != EnemyKind::Anchor || e.stun > 0) continue;
        Pointf c = toScreen(e.vis.x + 0.5f, e.vis.y + 0.5f);
        float r = tpx * (Game::ANCHOR_RADIUS + 0.5f);
        DS(sprites.white, graphics, c.X - r, c.Y - r, r * 2, r * 2, RGBAf(0.55f, 0.65f, 0.8f, 0.07f));
        DS(sprites.white, graphics, c.X - r, c.Y - r, r * 2, 2, RGBAf(0.6f, 0.7f, 0.9f, 0.5f));
        DS(sprites.white, graphics, c.X - r, c.Y + r - 2, r * 2, 2, RGBAf(0.6f, 0.7f, 0.9f, 0.5f));
        DS(sprites.white, graphics, c.X - r, c.Y - r, 2, r * 2, RGBAf(0.6f, 0.7f, 0.9f, 0.5f));
        DS(sprites.white, graphics, c.X + r - 2, c.Y - r, 2, r * 2, RGBAf(0.6f, 0.7f, 0.9f, 0.5f));
    }
    for(const auto &e : game.enemies) {
        if(!e.alive) continue;
        float l = std::sin(e.lunge * PI_F) * 0.35f;
        float wx = e.vis.x + e.lungeDir.x * l, wy = e.vis.y + e.lungeDir.y * l;
        Pointf p = toScreen(wx, wy);
        uint32_t col = Archetype(e.kind).color;
        float d = std::hypot(e.vis.x - pl.vis.x, e.vis.y - pl.vis.y);
        float light = std::clamp(1.15f - d / 11.f, 0.3f, 1.f);
        if(e.seesPlayer) {
            DS(sprites.glow, graphics, p.X - tpx * 0.5f, p.Y - tpx * 0.5f, tpx * 2, tpx * 2, HexF(col, 0.35f * light + 0.1f));
            // Alert marker
            DS(sprites.white, graphics, p.X + tpx * 0.5f - 2, p.Y - tpx * 0.55f, 4, tpx * 0.25f, RGBAf(1.f, 0.85f, 0.2f, 1.f));
            DS(sprites.white, graphics, p.X + tpx * 0.5f - 2, p.Y - tpx * 0.22f, 4, 4, RGBAf(1.f, 0.85f, 0.2f, 1.f));
        }
        float f = e.hitFlash;
        RGBAf tint(light, light * (1.f - f * 0.3f), light * (1.f - f * 0.3f), 1.f);
        DS(sprites.enemy[(int)e.kind], graphics, p.X, p.Y, tpx, tpx, tint);
        if(f > 0.f) DS(sprites.enemy[(int)e.kind], graphics, p.X, p.Y, tpx, tpx, RGBAf(3.f, 3.f, 3.f, f * 0.7f));
        // HP bar
        float frac = std::clamp(e.hp / float(e.maxHp), 0.f, 1.f);
        DS(sprites.white, graphics, p.X + 2, p.Y - 5, tpx - 4, 3, RGBAf(0.1f, 0.1f, 0.1f, 0.8f));
        DS(sprites.white, graphics, p.X + 2, p.Y - 5, (tpx - 4) * frac, 3, HexF(col));
        // Stun pips
        if(e.stun > 0) {
            for(int i = 0; i < 3; ++i) {
                float a = time * 5.f + i * 2.094f;
                float r = tpx * 0.3f;
                DS(sprites.dot, graphics, p.X + tpx * 0.5f + std::cos(a) * r - 3, p.Y - 2 + std::sin(a) * r * 0.35f - 6,
                                          6, 6, RGBAf(1.f, 0.95f, 0.3f, 1.f));
            }
        }
        // Shieldbearer: shield bar on the facing side (faded while stunned = shield down)
        if(e.kind == EnemyKind::Shieldbearer) {
            // blue = guarding & ready to turn, orange = can't turn yet (flank!), red tint = cracked,
            // faint = down (stunned / guard broken)
            bool down = e.stun > 0 || e.shieldDown > 0;
            RGBAf sc = e.shieldTurnCd > 0 ? RGBAf(1.f, 0.6f, 0.2f, 1.f) : RGBAf(0.75f, 0.9f, 1.f, 1.f);
            if(e.shieldCracks > 0) sc = RGBAf(1.f, 0.35f, 0.3f, 1.f);
            if(down) sc.A = 0.2f;
            float t = tpx * 0.14f;
            if(e.facing.x != 0)
                DS(sprites.white, graphics, p.X + (e.facing.x > 0 ? tpx - t : 0.f), p.Y + tpx * 0.1f, t, tpx * 0.8f, sc);
            else
                DS(sprites.white, graphics, p.X + tpx * 0.1f, p.Y + (e.facing.y > 0 ? tpx - t : 0.f), tpx * 0.8f, t, sc);
        }
        // Witness pips: red dots = deaths seen (3 = it reports you)
        for(int i = 0; i < e.witnessed; ++i)
            DS(sprites.dot, graphics, p.X + tpx * 0.3f + i * 7.f, p.Y + tpx + 1, 5, 5, RGBAf(1.f, 0.25f, 0.2f, 1.f));
        if(e.alarmFlash > 0.f) {
            float r = tpx * (1.f + (1.f - e.alarmFlash) * 2.f);
            DS(sprites.glow, graphics, p.X + tpx * 0.5f - r, p.Y + tpx * 0.5f - r, r * 2, r * 2, RGBAf(1.f, 0.2f, 0.1f, e.alarmFlash));
        }
        // Infighting marker
        if(e.aggroId >= 0)
            DS(sprites.white, graphics, p.X + tpx - 6, p.Y + 2, 4, tpx * 0.35f, RGBAf(1.f, 0.2f, 0.2f, 1.f));
    }

    // --- player ---
    if(game.phase != Phase::Dead) {
        float off = std::sin(pl.bounce * PI_F) * pl.bounceDist; // lunge out & back on a bounce
        Pointf p = toScreen(pl.vis.x + pl.bounceDir.x * off, pl.vis.y + pl.bounceDir.y * off);
        bool fast = pl.speedBonusTurns > 0;
        DS(sprites.glow, graphics, p.X - tpx * 0.5f, p.Y - tpx * 0.5f, tpx * 2, tpx * 2,
                                   fast ? RGBAf(1.f, 0.9f, 0.3f, 0.6f) : RGBAf(0.2f, 0.85f, 1.f, 0.45f));
        float hf = pl.hurtFlash;
        DS(sprites.player, graphics, p.X, p.Y, tpx, tpx, RGBAf(1.f, 1.f - hf * 0.7f, 1.f - hf * 0.7f, 1.f));
    }

    // --- particles ---
    for(const auto &pt : game.particles) {
        Pointf p = toScreen(pt.pos.x, pt.pos.y);
        float a = std::clamp(pt.life / pt.maxLife, 0.f, 1.f);
        float s = 5.f * pt.size * cam.zoom;
        DS(sprites.dot, graphics, p.X - s * 0.5f, p.Y - s * 0.5f, s, s, HexF(pt.color, a));
    }

    // --- HUD ---
    DS(sprites.white, graphics, 0, 0, sz.Width, HUD_H, RGBAf(0.06f, 0.07f, 0.13f, 0.95f));
    auto reg = Widgets::Registry::Active().Printer(Graphics::NamedFont::Regular);
    auto h1 = Widgets::Registry::Active().Printer(Graphics::NamedFont::H1);
    auto h2 = Widgets::Registry::Active().Printer(Graphics::NamedFont::H2);

    // HP bar
    float hpFrac = std::clamp(pl.hp / float(pl.maxHp), 0.f, 1.f);
    DS(sprites.white, graphics, 12, 8, 160, 14, RGBAf(0.2f, 0.05f, 0.08f, 1.f));
    DS(sprites.white, graphics, 12, 8, 160 * hpFrac, 14, RGBAf(0.95f, 0.25f, 0.35f, 1.f));
    float xpFrac = std::clamp(pl.xp / float(game.XpToNext()), 0.f, 1.f);
    DS(sprites.white, graphics, 12, 28, 160, 8, RGBAf(0.08f, 0.1f, 0.2f, 1.f));
    DS(sprites.white, graphics, 12, 28, 160 * xpFrac, 8, RGBAf(0.4f, 0.75f, 1.f, 1.f));

    std::ostringstream s1;
    s1 << "HP " << pl.hp << "/" << pl.maxHp << "   ATK " << pl.atk << "   SPD " << game.Reach() << (game.Anchored() ? " (ANCHORED)" : "");
    if(pl.speedBonusTurns > 0) s1 << " (+" << pl.speedBonus << " " << pl.speedBonusTurns << "t)";
    s1 << "   LV " << pl.level << "  XP " << pl.xp << "/" << game.XpToNext();
    reg.SetColor(RGBA(230, 240, 255, 255));
    reg.Print(graphics, s1.str(), 184, 6, sz.Width - 196, Graphics::TextAlignment::Left);

    std::ostringstream s2;
    s2 << "Depth " << game.depth << "   Turn " << game.turn << "   Kills " << pl.kills << "   Foes " << game.AliveEnemies()
       << "   Space = fire cross";
    if(game.rallyActive) s2 << "   ALARM " << game.rallyTurns << "t";
    bool anyUp = false;
    for(int i = 0; i < (int)Upgrade::Count; ++i)
        if(pl.upgrades[i]) {
            s2 << (anyUp ? ", " : "   | ") << UpgradeName((Upgrade)i) << " " << pl.upgrades[i];
            anyUp = true;
        }
    reg.SetColor(RGBA(160, 180, 220, 255));
    reg.Print(graphics, s2.str(), 184, 28, sz.Width - 196, Graphics::TextAlignment::Left);

    if(game.messageTimer > 0.f) {
        h2.SetColor(RGBAf(1.f, 0.9f, 0.5f, std::min(1.f, game.messageTimer)));
        h2.Print(graphics, game.lastMessage, 0, HUD_H + 10, sz.Width, Graphics::TextAlignment::Center);
    }

    reg.SetColor(RGBA(120, 130, 160, 255));
    reg.Print(graphics, "Move/Attack: WASD/Arrows   Fire (stand still): Space   Restart: R   Mute: M   Music: N   Quit: Esc", 0, sz.Height - 24, sz.Width - 10,
              Graphics::TextAlignment::Right);

    // --- overlays ---
    if(game.phase == Phase::ChooseStat || game.phase == Phase::ChooseUpgrade) {
        DS(sprites.white, graphics, 0, 0, sz.Width, sz.Height, RGBAf(0.f, 0.f, 0.05f, 0.7f));
        float bx = sz.Width * 0.5f - 260, by = sz.Height * 0.5f - 130;
        DS(sprites.white, graphics, bx, by, 520, 300, RGBAf(0.1f, 0.12f, 0.22f, 0.97f));
        DS(sprites.white, graphics, bx, by, 520, 3, RGBAf(0.3f, 0.9f, 1.f, 1.f));
        h1.SetColor(RGBA(120, 240, 255, 255));
        h1.Print(graphics, "LEVEL UP!  (Lv " + std::to_string(pl.level - game.pendingLevelUps + 1) + ")", bx, by + 14, 520,
                 Graphics::TextAlignment::Center);
        reg.SetColor(RGBA(230, 240, 255, 255));
        if(game.phase == Phase::ChooseStat) {
            reg.Print(graphics, "Choose a stat to upgrade:", bx, by + 70, 520, Graphics::TextAlignment::Center);
            h2.SetColor(RGBA(255, 220, 120, 255));
            h2.Print(graphics, "[1] ATK +1 (melee)   (now " + std::to_string(pl.atk) + ")", bx + 40, by + 110, 440, Graphics::TextAlignment::Left);
            h2.Print(graphics, "[2] Health +3   (now " + std::to_string(pl.maxHp) + ")", bx + 40, by + 150, 440, Graphics::TextAlignment::Left);
            h2.Print(graphics, "[3] Speed (reach) +1   (now " + std::to_string(pl.speed) + ")", bx + 40, by + 190, 440, Graphics::TextAlignment::Left);
        } else {
            reg.Print(graphics, "Choose an upgrade:", bx, by + 70, 520, Graphics::TextAlignment::Center);

            const auto &offers = game.Offers();
            for(size_t i = 0; i < offers.size(); ++i) {
                h2.SetColor(RGBA(255, 220, 120, 255));
                h2.Print(graphics, "[" + std::to_string(i + 1) + "] " + UpgradeName(offers[i]) + "  (rank " +
                                       std::to_string(pl.upgrades[(int)offers[i]] + 1) + ")",
                         bx + 30, by + 98 + i * 50.f, 460, Graphics::TextAlignment::Left);
                reg.SetColor(RGBA(180, 200, 230, 255));
                reg.Print(graphics, UpgradeDesc(offers[i]), bx + 60, by + 124 + i * 50.f, 440, Graphics::TextAlignment::Left);
            }
        }
        reg.SetColor(RGBA(150, 230, 255, 255));
        reg.Print(graphics, std::string("[Enter] auto-pick this   [Tab] auto-pick: ") + AutoPickName(game.autoPick),
                  bx, by + 268, 520, Graphics::TextAlignment::Center);
    } else if(game.phase == Phase::Dead) {
        DS(sprites.white, graphics, 0, 0, sz.Width, sz.Height, RGBAf(0.1f, 0.f, 0.02f, 0.6f));
        h1.SetColor(RGBA(255, 90, 110, 255));
        h1.Print(graphics, "SHATTERED", 0, sz.Height * 0.5f - 60, sz.Width, Graphics::TextAlignment::Center);
        h2.SetColor(RGBA(230, 240, 255, 255));
        h2.Print(graphics,
                 "Depth " + std::to_string(game.depth) + "  |  Level " + std::to_string(pl.level) + "  |  Kills " +
                     std::to_string(pl.kills),
                 0, sz.Height * 0.5f, sz.Width, Graphics::TextAlignment::Center);
        reg.SetColor(RGBA(200, 210, 230, 255));
        reg.Print(graphics, "Press R or Enter to try again", 0, sz.Height * 0.5f + 44, sz.Width, Graphics::TextAlignment::Center);
    }
}

} // namespace ShardWarden
