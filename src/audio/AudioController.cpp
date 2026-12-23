#include "AudioController.hpp"

void AudioController::init() {
    FMOD_RESULT result = FMOD::System_Create(&system);

    if (result != FMOD_OK) {
        std::cerr << "Error initializing FMOD\n";
        return;
    }

    result = system->init(32, FMOD_INIT_NORMAL, nullptr);
}

void AudioController::update(double deltaTime) {
    if (system) {
        system->update();
    }

    for (auto& [name, sound] : soundMap) {
        if (sound.loopFrequency > 0.0f) {
            sound.timeSinceLastPlay += deltaTime;
            if (sound.timeSinceLastPlay >= sound.loopFrequency) {
                playSound(name);
                sound.timeSinceLastPlay = 0.0f;
            }
        }
    }
}

void AudioController::loadSound(const std::string& name, const std::string& filename, bool is3D,
                                bool isLooping) {
    if (soundMap.find(name) != soundMap.end()) {
        std::cerr << "Sound file " << name << " load attempt but it already exists.\n";
        return;
    }

    FMOD_MODE mode = FMOD_DEFAULT;
    mode |= is3D ? FMOD_3D : FMOD_2D;
    mode |= isLooping ? FMOD_LOOP_NORMAL : FMOD_LOOP_OFF;

    FMOD::Sound* sound = nullptr;
    FMOD_RESULT result = system->createSound(filename.c_str(), mode, nullptr, &sound);

    if (result != FMOD_OK) {
        std::cerr << "Error creating sound " << name << std::endl;
        return;
    }

    soundMap[name] = Sound{name, sound, is3D, isLooping};
}

void AudioController::setLoopPoints(const std::string& name, unsigned int start,
                                    unsigned int end) {
    auto it = soundMap.find(name);
    if (it == soundMap.end()) return;
    FMOD_RESULT result =
        it->second.soundPtr->setLoopPoints(start, FMOD_TIMEUNIT_PCM, end, FMOD_TIMEUNIT_PCM);
    if (result != FMOD_OK) {
        std::cerr << "Error setting loop points of sound " << name << std::endl;
        return;
    }
    it->second.hasLoopPoints = true;
}

void AudioController::playSound(const std::string& name, float volume, float pitch,
                                unsigned int startMs) {
    auto it = soundMap.find(name);
    if (it != soundMap.end()) {
        FMOD::Channel* channel = nullptr;
        system->playSound(it->second.soundPtr, nullptr, true, &channel);
        if (channel) {
            channel->setVolume(volume);
            channel->setPitch(pitch);
            channel->setPosition(startMs, FMOD_TIMEUNIT_MS);
            channel->setPaused(false);
            it->second.activeChannels.push_back(channel);
        }
    }
}

void AudioController::stopSound(const std::string& name) {
    auto it = soundMap.find(name);
    if (it == soundMap.end()) return;

    for (FMOD::Channel* ch : it->second.activeChannels) {
        if (ch) ch->stop();
    }
    it->second.activeChannels.clear();
}

void AudioController::setLoopVolume(const std::string& name, float volume) {
    auto it = soundMap.find(name);
    if (it == soundMap.end()) return;
    Sound& sound = it->second;

    unsigned int length = 0;
    sound.soundPtr->getLength(&length, FMOD_TIMEUNIT_MS);
    if (length == 0) return;

    if (volume <= 0.0f) {
        if (!sound.activeChannels.empty()) stopSound(name);
        return;
    }

    if (sound.hasLoopPoints) {
        if (sound.activeChannels.empty()) {
            playSound(name, volume);
            if (!sound.activeChannels.empty()) sound.activeChannels[0]->setPriority(0);
        }
        for (FMOD::Channel* channel : sound.activeChannels) channel->setVolume(volume);
        return;
    }

    // Two copies half a length apart, each silent as it wraps, so the other covers its seam.
    if (sound.activeChannels.empty()) {
        for (unsigned int copy = 0; copy < 2; copy++) {
            FMOD::Channel* channel = nullptr;
            system->playSound(sound.soundPtr, nullptr, true, &channel);
            if (!channel) continue;
            channel->setPriority(0);  // never dropped to make room for gunshots
            channel->setVolume(0.0f);
            channel->setPosition(copy * length / 2, FMOD_TIMEUNIT_MS);
            channel->setPaused(false);
            sound.activeChannels.push_back(channel);
        }
    }
    for (FMOD::Channel* channel : sound.activeChannels) {
        unsigned int position = 0;
        channel->getPosition(&position, FMOD_TIMEUNIT_MS);
        // Half a length apart these are a sine and a cosine, so the loudness stays even.
        float progress = static_cast<float>(position) / static_cast<float>(length);
        channel->setVolume(volume * std::abs(std::sin(progress * 3.14159265f)));
    }
}

void AudioController::setPaused(bool paused) {
    if (!system) return;
    FMOD::ChannelGroup* master = nullptr;
    system->getMasterChannelGroup(&master);
    if (master) master->setPaused(paused);
    system->update();  // the world's own update, which normally does this, stops while paused
}

void AudioController::cleanup() {
    for (auto& pair : soundMap) {
        if (pair.second.soundPtr) {
            pair.second.soundPtr->release();
            // delete pair.second; // Not needed, as pair.second is not a pointer
            pair.second.soundPtr = nullptr;
        }
    }
    soundMap.clear();

    if (system) {
        system->close();
        system->release();
        delete system;
        system = nullptr;
    }
}
