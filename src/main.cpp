#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Windows.h>

using namespace geode::prelude;

// Presses the keyboard's play/pause media key. Windows passes it to whatever
// media is active, so the browser doesn't need to be focused.
static void pressPlayPause() {
	INPUT inputs[2] = {};
	for (auto& input : inputs) {
		input.type = INPUT_KEYBOARD;
		input.ki.wVk = VK_MEDIA_PLAY_PAUSE;
		input.ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
	}
	inputs[1].ki.dwFlags |= KEYEVENTF_KEYUP;

	if (SendInput(2, inputs, sizeof(INPUT)) != 2) {
		log::warn("Couldn't press the play/pause key");
	}
}

class $modify(AutoPausePlayLayer, PlayLayer) {
	struct Fields {
		bool m_triggered = false;   // already fired this attempt
		bool m_videoPaused = false; // we paused it, so we should resume it
	};

	bool shouldPause() {
		auto mod = Mod::get();
		if (m_fields->m_triggered || m_hasCompletedLevel || m_isPlatformer) return false;
		if (!m_player1 || m_player1->m_isDead) return false;
		if (!mod->getSettingValue<bool>("enabled")) return false;
		if (m_isPracticeMode && !mod->getSettingValue<bool>("practice")) return false;
		if (m_isTestMode && !mod->getSettingValue<bool>("startpos")) return false;
		return this->getCurrentPercent() >= mod->getSettingValue<int64_t>("percent");
	}

	void resumeVideo() {
		if (!m_fields->m_videoPaused) return;
		m_fields->m_videoPaused = false;
		if (Mod::get()->getSettingValue<bool>("resume")) pressPlayPause();
	}

	void postUpdate(float dt) {
		PlayLayer::postUpdate(dt);
		if (this->shouldPause()) {
			m_fields->m_triggered = true;
			m_fields->m_videoPaused = true;
			pressPlayPause();
		}
	}

	void destroyPlayer(PlayerObject* player, GameObject* object) {
		PlayLayer::destroyPlayer(player, object);
		// The game also calls this without killing you, so check for a real death.
		if (m_player1 && m_player1->m_isDead) this->resumeVideo();
	}

	void levelComplete() {
		PlayLayer::levelComplete();
		this->resumeVideo();
	}

	void resetLevel() {
		this->resumeVideo();
		PlayLayer::resetLevel();
		m_fields->m_triggered = false;
	}

	void onQuit() {
		this->resumeVideo();
		PlayLayer::onQuit();
	}
};
