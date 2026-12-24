#include "audio.hpp"
#include "engine_sound.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_MP3
#define MA_NO_FLAC
#define MA_NO_VORBIS
#define MA_NO_ENGINE
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#include <miniaudio.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

float mix(float a, float b, float amount) { return a + (b - a) * amount; }

float smooth(float low, float high, float value)
{
    const float t = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct Loop {
    std::vector<float> waveform;
    float phase = 0.0f;

    void load(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), {});
        if (bytes.empty()) return;

        auto config = ma_decoder_config_init(ma_format_f32, 1, gameAudioRate);
        ma_uint64 frames = 0;
        void* pcm = nullptr;
        if (ma_decode_memory(bytes.data(), bytes.size(), &config, &frames, &pcm) != MA_SUCCESS) return;
        const auto freePcm = [](void* data) { ma_free(data, nullptr); };
        const std::unique_ptr<void, decltype(freePcm)> memory(pcm, freePcm);
        const auto* samples = static_cast<const float*>(pcm);
        if (frames >= 16) waveform.assign(samples, samples + frames);
    }

    float sample(float rate)
    {
        if (waveform.empty()) return 0.0f;
        const std::size_t i = static_cast<std::size_t>(phase);
        const std::size_t next = i + 1 < waveform.size() ? i + 1 : 0;
        const float result = mix(waveform[i], waveform[next], phase - static_cast<float>(i));
        phase += rate;
        if (phase >= waveform.size()) phase -= static_cast<float>(waveform.size());
        return result;
    }
};

constexpr std::array<float, 4> recordedRpm{2977.0f, 4438.0f, 6040.0f, 7252.0f};
constexpr std::array<const char*, 4> galeRecordings{
    "gale-2977.wav", "gale-4438.wav", "gale-6040.wav", "gale-7252.wav"
};
constexpr float galeIdleRecordedRpm = 1230.0f;
constexpr float tau = 6.28318531f;

} // namespace

struct MotorVoice {
    std::atomic<float> targetRpm{idleRpm}, targetThrottle{0.0f}, targetSlip{0.0f}, targetSpeed{0.0f}, targetGain{0.0f};
    std::atomic<float> targetTurbo{0.0f}, targetBoost{0.0f};
    std::atomic<float> targetTurbineCoupling{1.0f};
    std::atomic<unsigned> targetTurbineEngagements{0};
    std::atomic<CarModel> model{CarModel::SlimRider};
    std::atomic<EngineChoice> engineChoice{EngineChoice::Stock};
    std::atomic<bool> shifting{false}, afterfire{false}, electricOnlyMode{false};

    EngineSound engine;
    std::array<Loop, galeRecordings.size()> recordings;
    Loop galeIdle, tires, dieselRecording;
    bool hasRecordings = false;
    float rpm = idleRpm, load = 0.0f, cut = 1.0f, slip = 0.0f, speed = 0.0f, gain = 0.0f;
    float recordingBody = 0.0f, road = 0.0f, roadHigh = 0.0f;
    float galeIdleBody = 0.0f;
    float dieselBody = 0.0f, turbo = 0.0f, boost = 0.0f, turboPhase = 0.0f;
    float turbineCoupling = 1.0f, rumblePhase = 0.0f, windLow = 0.0f, windHigh = 0.0f;
    float motorPhase = 0.0f;
    float clunkAge = 1.0f;
    unsigned lastTurbineEngagements = 0;
    std::array<float, 2> dc{};
    float lastThrottle = 0.0f;
    bool lastAfterfire = false;
    int pops = 0, untilPop = 0;
    std::uint32_t noiseState = 591762u;

    void update(CarModel model,const CarState& car,bool driving);

    explicit MotorVoice(const std::filesystem::path& assets)
    {
        for (std::size_t i = 0; i < recordings.size(); ++i) recordings[i].load(assets / galeRecordings[i]);
        galeIdle.load(assets / "gale-1230.wav");
        hasRecordings = std::all_of(recordings.begin(), recordings.end(), [](const Loop& loop) {
            return !loop.waveform.empty();
        });
        tires.load(assets / "tire-squeal.wav");
        dieselRecording.load(assets / "diesel-idle.wav");

    }

    float random()
    {
        noiseState = noiseState * 1664525u + 1013904223u;
        return static_cast<float>(noiseState >> 8) * (1.0f / 8388608.0f) - 1.0f;
    }

    float recordedExhaust()
    {
        std::array<float, recordedRpm.size()> samples{};
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const float rate = std::clamp(rpm / recordedRpm[i], 0.50f, 2.0f);
            samples[i] = recordings[i].sample(rate);
        }

        std::size_t lo = 0;
        while (lo + 2 < recordedRpm.size() && rpm > recordedRpm[lo + 1]) ++lo;
        const float blend = smooth(recordedRpm[lo], recordedRpm[lo + 1], rpm);
        return mix(samples[lo], samples[lo + 1], blend);
    }

    void render(float* output, ma_uint32 frames, int lane = -1)
    {
        const float revs = targetRpm.load(std::memory_order_relaxed);
        const float throttle = targetThrottle.load(std::memory_order_relaxed);
        const float sliding = targetSlip.load(std::memory_order_relaxed);
        const float velocity = targetSpeed.load(std::memory_order_relaxed);
        const float volume = targetGain.load(std::memory_order_relaxed);
        const auto carModel = model.load(std::memory_order_relaxed);
        const auto choice = engineChoice.load(std::memory_order_relaxed);
        const bool flatPlane = carModel == CarModel::Gale;
        const bool ev = electricOnlyMode.load(std::memory_order_relaxed);
        const bool turbine = isTurbine(carModel, choice) && !ev;
        const bool compressionIgnition = choice == EngineChoice::Diesel;
        const bool shift = shifting.load(std::memory_order_relaxed);
        const bool fire = afterfire.load(std::memory_order_relaxed);
        const float shaft = targetTurbo.load(std::memory_order_relaxed);
        const float pressure = targetBoost.load(std::memory_order_relaxed);
        const float coupling = targetTurbineCoupling.load(std::memory_order_relaxed);
        const auto engagements = targetTurbineEngagements.load(std::memory_order_relaxed);
        if (turbine && volume > 0.0f && engagements > lastTurbineEngagements) clunkAge = 0.0f;
        if (!turbine || volume == 0.0f) clunkAge = 1.0f;
        lastTurbineEngagements = engagements;
        engine.select(carModel, choice);
        if (volume == 0.0f || compressionIgnition || carModel == CarModel::Maelstrom) {
            pops = 0;
        } else if (fire && !lastAfterfire) {
            pops = 1;
            untilPop = 220;
        } else if (revs > 2900.0f && lastThrottle > 0.62f && throttle < 0.14f) {
            pops = 2;
            untilPop = 1080;
        }
        lastThrottle = throttle;
        lastAfterfire = fire;

        for (ma_uint32 frame = 0; frame < frames; ++frame) {
            rpm += (revs - rpm) * 0.00145f;
            const float exhaustLoad = throttle * (shift ? 0.18f : 1.0f);
            load += (exhaustLoad - load) * (exhaustLoad > load ? 0.0010f : 0.0019f);
            cut += ((shift ? 0.43f : 1.0f) - cut) * 0.0022f;
            slip += (sliding - slip) * (sliding > slip ? 0.0023f : 0.0010f);
            speed += (velocity - speed) * 0.0006f;
            gain += (volume - gain) * 0.0011f;
            const float noise = random();

            if (pops > 0 && --untilPop <= 0) {
                engine.afterfire((pops == 2 ? 0.43f : 0.26f) * (1.0f + 0.17f * noise));
                --pops;
                untilPop = 2750 + static_cast<int>(720.0f * noise);
            }
            EngineSound::Stereo motor;
            if (ev) {
                motorPhase = std::fmod(motorPhase + tau * (85.0f + 19.0f * speed) / gameAudioRate, tau);
                const float tone = (std::sin(motorPhase) + 0.14f * std::sin(2.0f * motorPhase)) *
                    (0.022f + 0.058f * load) * smooth(0.0f, 3.0f, speed + load);
                motor = {tone, 0.94f * tone};
            } else if (turbine) {
                const float spool = std::clamp((rpm - maelstromIdleRpm) / (maelstromMaxRpm - maelstromIdleRpm), 0.0f, 1.0f);
                turbineCoupling += (coupling - turbineCoupling) * 0.0025f;
                const float pitch = (75.0f + 1050.0f * std::pow(spool, 1.45f)) * (1.0f - 0.12f * turbineCoupling);
                turboPhase += tau * pitch / gameAudioRate;
                if (turboPhase > tau) turboPhase -= tau;
                const float harmonic = mix(0.12f, 0.20f, turbineCoupling);
                const float whine = (std::sin(turboPhase) + harmonic * std::sin(2.0f * turboPhase)) *
                                    mix(0.042f, 0.032f, spool);
                windLow += (noise - windLow) * 0.012f;
                windHigh += (noise - windHigh) * 0.092f;
                const float rumblePitch = 29.0f + (39.0f - 5.0f * turbineCoupling) * spool;
                rumblePhase += tau * rumblePitch / gameAudioRate;
                if (rumblePhase > tau) rumblePhase -= tau;
                const float roar = smooth(0.38f, 0.94f, spool);
                const float tearing = (windHigh - windLow) * mix(0.065f, 1.25f, roar) *
                    (0.90f + 0.19f * std::sin(rumblePhase + windLow * 4.0f)) * (1.0f - 0.13f * turbineCoupling);
                const float rumble = smooth(0.54f, 0.96f, spool) *
                    (0.15f * std::sin(rumblePhase + windLow * 3.5f) + 0.040f * std::sin(rumblePhase * 2.0f) +
                     0.89f * windLow);
                float clunk = 0.0f;
                if (clunkAge < 0.24f) {
                    const float t = clunkAge;
                    clunk = 0.44f * std::sin(tau * 60.0f * t) * std::exp(-30.0f * t) +
                            0.24f * std::sin(tau * 182.0f * t) * std::exp(-72.0f * t) +
                            (0.14f * std::sin(tau * 493.0f * t) + 0.09f * noise) * std::exp(-140.0f * t);
                    clunkAge += 1.0f / gameAudioRate;
                }
                motor = {whine + tearing + rumble + clunk, whine * 0.94f + tearing * 0.88f + rumble + clunk * 0.95f};
            } else {
                motor = engine.sample(rpm, load, cut, noise);
            }
            if (compressionIgnition) {
                const float recording = dieselRecording.sample(std::clamp(rpm / 1050.0f, 0.78f, 4.35f));
                dieselBody += (recording - dieselBody) * mix(0.10f, 0.42f, load);
                const float combustion = dieselRecording.waveform.empty() ? motor[0] * 0.8f :
                    (dieselBody + (recording - dieselBody) * load * 0.65f) * (0.48f + load * 0.86f) * cut;
                turbo += (shaft - turbo) * 0.0014f;
                boost += (pressure - boost) * 0.0009f;
                turboPhase += tau * (280.0f + turbo * 2420.0f) / gameAudioRate;
                if (turboPhase > tau) turboPhase -= tau;
                const float whistle = (std::sin(turboPhase) + 0.16f * std::sin(2.0f * turboPhase)) *
                                      turbo * turbo * (0.024f + 0.022f * boost);
                const float rush = (roadHigh - road) * turbo * (0.045f * load + 0.025f * (1.0f - load));
                motor = {combustion + whistle + rush, combustion + whistle * 0.92f + rush * 0.82f};
            } else if (flatPlane) {
                if (hasRecordings) {
                    const float recording = recordedExhaust();
                    recordingBody += (recording - recordingBody) * mix(0.072f, 0.48f, load);
                    const float recordingGain = smooth(1680.0f, 3100.0f, rpm) * mix(0.51f, 0.91f, load);
                    for (auto& channel : motor) {
                        channel = mix(channel, (recordingBody + (recording - recordingBody) * load * 0.55f) *
                            (0.40f + 1.17f * load) * cut, recordingGain);
                    }
                }
                if (rpm < 3100.0f && !galeIdle.waveform.empty()) {
                    const float recording = galeIdle.sample(rpm / galeIdleRecordedRpm);
                    galeIdleBody += (recording - galeIdleBody) * mix(0.065f, 0.35f, load);
                    const float exhaust = (galeIdleBody + (recording - galeIdleBody) * load * 0.45f) *
                                          (0.50f + 0.79f * load) * cut;
                    const float idleMix = 0.94f * (1.0f - smooth(1700.0f, 3100.0f, rpm));
                    for (auto& channel : motor) channel = mix(channel, exhaust, idleMix);
                }
            }

            road += (noise - road) * 0.038f;
            roadHigh += (noise - roadHigh) * 0.28f;
            const float air = (road * 0.13f + (roadHigh - road) * 0.035f) * smooth(5.0f, 59.0f, speed) +
                (road * 0.10f + (roadHigh - road) * 0.22f) * smooth(23.0f, 62.0f, speed);
            float tire = tires.sample(0.83f + 0.26f * smooth(5.0f, 47.0f, speed) + slip * 0.12f);
            if (tires.waveform.empty()) tire = roadHigh - road;
            tire *= slip * (0.23f + 0.43f * slip);
            for (std::size_t side = 0; side < motor.size(); ++side) {
                const float signal = motor[side] * (flatPlane ? 1.11f : 1.26f) +
                    air * (side == 0 ? 1.0f : 0.87f) + tire;
                dc[side] += (signal - dc[side]) * 0.0019f;
                const float centered = (signal - dc[side]) * gain;
                const auto sample = centered / (1.0f + 0.45f * std::abs(centered));
                const auto mix = sample * (int(side)==lane ? .68f : .32f);
                auto& channel = output[frame * 2 + side];
                if (lane == 1) channel += mix;
                else channel = lane == 0 ? mix : sample;
            }
        }
    }
};

struct GameAudio::Playback {
    ma_device device{};
    bool open = false;
    MotorVoice primary, secondary;
    std::atomic<bool> paired{false};

    explicit Playback(const std::filesystem::path& assets) : primary(assets), secondary(assets)
    {
        auto config = ma_device_config_init(ma_device_type_playback);
        config.playback.format = ma_format_f32;
        config.playback.channels = 2;
        config.sampleRate = gameAudioRate;
        config.periodSizeInFrames = 512;
        config.pUserData = this;
        config.dataCallback = [](ma_device* device, void* output, const void*, ma_uint32 frames) {
            auto& audio = *static_cast<Playback*>(device->pUserData);
            const bool pair = audio.paired.load(std::memory_order_acquire);
            audio.primary.render(static_cast<float*>(output), frames, pair ? 0 : -1);
            if (pair) audio.secondary.render(static_cast<float*>(output), frames, 1);
        };
        if (ma_device_init(nullptr, &config, &device) != MA_SUCCESS) return;
        open = ma_device_start(&device) == MA_SUCCESS;
        if (!open) ma_device_uninit(&device);
    }

    ~Playback()
    {
        if (open) ma_device_uninit(&device);
    }
};

GameAudio::GameAudio(const std::filesystem::path& assets) : playback_(std::make_unique<Playback>(assets)) {}
GameAudio::~GameAudio() = default;

void GameAudio::update(CarModel model, const CarState& car, bool driving, const CarState* rival, CarModel rivalModel)
{
    playback_->primary.update(model,car,driving);
    if (rival) playback_->secondary.update(rivalModel,*rival,driving);
    playback_->paired.store(rival != nullptr,std::memory_order_release);
}

void MotorVoice::update(CarModel model, const CarState& car, bool driving)
{
    float skid = 0.0f, totalSlip = 0.0f;
    for (const auto& wheel : car.wheels) {
        skid = std::max(skid, wheel.slip);
        totalSlip += wheel.slip;
    }
    const float speed = glm::length(car.velocity);
    const float motion = smooth(1.0f, 6.0f, speed);
    const float load = driving ? car.engineLoad : 0.0f;
    this->model.store(model, std::memory_order_relaxed);
    this->engineChoice.store(car.setup.engine, std::memory_order_relaxed);
    this->electricOnlyMode.store(electricOnly(model, car), std::memory_order_relaxed);
    this->afterfire.store(driving && car.afterfire > 0.0f, std::memory_order_relaxed);
    this->targetTurbo.store(driving ? car.turboSpeed : 0.0f, std::memory_order_relaxed);
    this->targetBoost.store(driving ? car.boost : 0.0f, std::memory_order_relaxed);
    this->targetTurbineCoupling.store(car.turbineCoupling, std::memory_order_relaxed);
    this->targetTurbineEngagements.store(car.turbineEngagements, std::memory_order_relaxed);
    this->targetRpm.store(std::max(car.rpm, idleRpm), std::memory_order_relaxed);
    this->targetThrottle.store(load, std::memory_order_relaxed);
    this->targetSlip.store(driving ? (skid * 0.76f + totalSlip * 0.06f) * motion : 0.0f, std::memory_order_relaxed);
    this->targetSpeed.store(driving ? speed : 0.0f, std::memory_order_relaxed);
    this->shifting.store(driving && car.shiftTime > 0.0f, std::memory_order_relaxed);
    this->targetGain.store(driving ? 0.82f : 0.0f, std::memory_order_relaxed);
}
