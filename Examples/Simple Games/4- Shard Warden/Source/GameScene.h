#pragma once

#include "Logic.h"
#include "Audio.h"

#include <Gorgon/Scene.h>
#include <Gorgon/Graphics/Bitmap.h>
#include <Gorgon/Graphics/BlankImage.h>

namespace ShardWarden {

enum SceneIDs : Gorgon::SceneID { SCENE_GAME = 1 };

// Procedurally generated sprites (CGI rasterised in CPU memory).
struct Sprites {
    Gorgon::Graphics::Bitmap player, floor, wall, stairs;
    Gorgon::Graphics::Bitmap enemy[(int)EnemyKind::Count];
    Gorgon::Graphics::Bitmap boltPlayer, boltEnemy, dot, glow;
    Gorgon::Graphics::Bitmap shard[3];
    Gorgon::Graphics::BlankImage white{Gorgon::Graphics::RGBA(255, 255, 255, 255)};
    bool generated = false, prepared = false;

    void Generate();   // headless-safe
    void Prepare();    // needs graphics context
};

class GameScene : public Gorgon::Scene {
public:
    GameScene(Gorgon::SceneManager &parent, Gorgon::SceneID id, bool smoke);
    bool RequiresKeyInput() const override { return true; }
    void KeyEvent(Gorgon::Input::Key key, float state) override;

protected:
    void first_activation() override;
    void doframe(unsigned delta) override;
    void render() override;

private:
    float viewTilesW() const;
    float viewTilesH() const;

    Game game;
    Sprites sprites;
    SoundBank sounds;
    int lastTurn = 0;
    bool smoke = false;
    int smokeFrames = 0;
    float time = 0.f;
};

} // namespace ShardWarden
