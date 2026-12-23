#pragma once

// Procedural sound effects: every sample is synthesised in code (no files).

#include "Logic.h"

#include <Gorgon/Containers/Wave.h>

#ifdef GORGON_AUDIO_SUPPORT
#include <Gorgon/Audio.h>
#include <Gorgon/Audio/Controllers.h>
#include <Gorgon/Multimedia/Wave.h>
#endif

#include <array>
#include <map>
#include <memory>
#include <vector>

namespace ShardWarden {

// How a sound event is re-voiced while the alarm (alert mode) is active.
enum class AlertVoice : uint8_t { Normal, Silent, Drum, HeavyDrum, Treble };

class SoundBank {
public:
    void Generate();               // synthesise all waves in RAM (headless-safe)
    bool Init();                   // open the audio device; false if unavailable
    void Play(Sfx s, float gain = 1.f);
    void PlayEvents(std::vector<Sfx> &events); // dedupes per frame, then clears
    void ToggleMute() { muted = !muted; updateLoop(); }
    bool IsMuted() const { return muted; }

    // Turn-driven music: every world turn plays the next note of a looping
    // melody (A minor pentatonic), with a bass note on every 4th step.
    void PlayMusicStep();
    void ToggleMusic() { musicOn = !musicOn; updateLoop(); }
    bool IsMusicOn() const { return musicOn; }
    int MusicStep() const { return musicStep; }
    static int MelodyLength();
    static int MelodyNote(int step);   // MIDI note for a step (loops)
    static int BassNote(int step);     // MIDI note, or -1 when no bass on this step
    std::map<int, Gorgon::Containers::Wave> notes; // MIDI -> synthesised pluck

    // Alert mode: breakbeat loop in the background, steps become piano notes,
    // bounces/blocks become drums, kills become treble notes.
    void SetAlert(bool on);
    bool IsAlert() const { return alert; }
    static AlertVoice AlertMapping(Sfx s);
    std::map<int, Gorgon::Containers::Wave> piano;  // MIDI -> piano note
    std::map<int, Gorgon::Containers::Wave> treble; // MIDI(+24) -> glockenspiel-like note
    Gorgon::Containers::Wave breakLoop, kick, snare, blockDrum;
    static constexpr float BREAK_BPM = 182.f;
    static constexpr int ALERT_BARS = 4;          // Em - C - G - D
    static float AlertBarSeconds() { return 4.f * 60.f / BREAK_BPM; }
    static int AlertBarAt(float loopSeconds);     // which chord the loop is on
    static int AlertArpNote(int bar, int step);   // piano note for a step over that chord
    static int AlertTrebleNote(int bar, int i);   // kill bell, chord tone two octaves up

    std::array<Gorgon::Containers::Wave, (size_t)Sfx::Count> raw;
    bool generated = false;

private:
    bool muted = false;
    bool musicOn = true;
    int musicStep = 0;
    bool alert = false;
    int lastMelodyNote = 69;
    int alertStep = 0;
    int lastTrebleNote = 93;
    int currentAlertBar() const;
    void playRaw(int midi, float gain);
    void updateLoop();
#ifdef GORGON_AUDIO_SUPPORT
    bool ready = false;
    std::array<Gorgon::Multimedia::Wave, (size_t)Sfx::Count> waves;
    static constexpr size_t VOICES = 16;
    std::array<std::unique_ptr<Gorgon::Audio::BasicController>, VOICES> voices;
    size_t next = 0;
    std::map<int, Gorgon::Multimedia::Wave> noteWaves;
    static constexpr size_t MUSIC_VOICES = 10; // separate pool so SFX never cut the tune
    std::array<std::unique_ptr<Gorgon::Audio::BasicController>, MUSIC_VOICES> musicVoices;
    size_t nextMusic = 0;
    std::map<int, Gorgon::Multimedia::Wave> pianoWaves, trebleWaves;
    Gorgon::Multimedia::Wave breakWave, kickWave, snareWave, blockDrumWave;
    std::unique_ptr<Gorgon::Audio::BasicController> loopVoice;
    bool loopPlaying = false;
    void playWave(Gorgon::Multimedia::Wave &w, float gain);
#endif
};

} // namespace ShardWarden
