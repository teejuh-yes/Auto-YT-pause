#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>

#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "windowsapp")
using namespace geode::prelude;

// Talks to Windows' media controls on its own thread, so the game never lags.
// It sends a real "pause" or "play", not a toggle.
class MediaController {
	using Manager = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager;
	using Session = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession;
	using Status = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus;

	enum class Command { Pause, Resume };

	std::mutex m_mutex;
	std::condition_variable m_wake;
	std::deque<Command> m_queue;
	std::vector<Session> m_paused; // only what we paused ourselves

	static bool isSpotify(Session const& session) {
		std::wstring id(session.SourceAppUserModelId());
		for (auto& c : id) {
			if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
		}
		return id.find(L"spotify") != std::wstring::npos;
	}

	void pausePlaying() {
		m_paused.clear();
		auto manager = Manager::RequestAsync().get();
		for (auto const& session : manager.GetSessions()) {
			try {
				if (isSpotify(session)) continue;
				auto info = session.GetPlaybackInfo();
				if (!info || info.PlaybackStatus() != Status::Playing) continue;
				if (session.TryPauseAsync().get()) m_paused.push_back(session);
			}
			catch (...) {} // that app closed or refused, try the next one
		}
	}

	void resumePaused() {
		for (auto const& session : m_paused) {
			try {
				session.TryPlayAsync().get();
			}
			catch (...) {} // the tab was closed
		}
		m_paused.clear();
	}

	void run() {
		try {
			winrt::init_apartment();
		}
		catch (...) {
			return;
		}
		while (true) {
			Command command;
			{
				std::unique_lock lock(m_mutex);
				m_wake.wait(lock, [this] { return !m_queue.empty(); });
				command = m_queue.front();
				m_queue.pop_front();
			}
			try {
				if (command == Command::Pause) this->pausePlaying();
				else this->resumePaused();
			}
			catch (...) {} // media controls unavailable
		}
	}

	void send(Command command) {
		{
			std::lock_guard lock(m_mutex);
			m_queue.push_back(command);
		}
		m_wake.notify_one();
	}

	MediaController() {
		std::thread([this] { this->run(); }).detach();
	}

public:
	static MediaController& get() {
		// Never destroyed, because its thread runs until the game closes.
		static auto instance = new MediaController();
		return *instance;
	}

	void pause() { this->send(Command::Pause); }
	void resume() { this->send(Command::Resume); }
};

class $modify(AutoPausePlayLayer, PlayLayer) {
	struct Fields {
		bool m_triggered = false;   // already fired this attempt
		bool m_videoPaused = false; // we asked for a pause, so undo it later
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
		if (Mod::get()->getSettingValue<bool>("resume")) MediaController::get().resume();
	}

	void postUpdate(float dt) {
		PlayLayer::postUpdate(dt);
		if (this->shouldPause()) {
			m_fields->m_triggered = true;
			m_fields->m_videoPaused = true;
			MediaController::get().pause();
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
