#pragma once
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

// A worker thread whose sleeps can be interrupted, so that it can be stopped and
// joined promptly when SAR unloads. Any thread still running SAR code (including
// the statically linked CRT's thread exit path) when the module is freed crashes
// the game, so these must always be stopped before unloading.
class StoppableThread {
public:
	StoppableThread() = default;
	StoppableThread(const StoppableThread &) = delete;
	StoppableThread &operator=(const StoppableThread &) = delete;

	// Don't join here: this runs during static destruction, i.e. inside DllMain
	// under the loader lock, where joining would deadlock. Stop() should already
	// have been called; if not, detach rather than std::terminate.
	~StoppableThread() {
		if (this->thread.joinable()) this->thread.detach();
	}

	// Starts fn(*this) on a new thread, stopping any previous one first.
	template <typename F>
	void Start(F fn) {
		this->Stop();
		{
			std::lock_guard<std::mutex> lock(this->mutex);
			this->stopping = false;
		}
		this->thread = std::thread([this, fn]() { fn(*this); });
	}

	// Sleeps for the given time. Returns false (early) if Stop() was called.
	bool SleepFor(std::chrono::milliseconds duration) {
		std::unique_lock<std::mutex> lock(this->mutex);
		return !this->cv.wait_for(lock, duration, [this] { return this->stopping; });
	}

	bool IsStopping() {
		std::lock_guard<std::mutex> lock(this->mutex);
		return this->stopping;
	}

	// Asks the thread to stop, wakes it if sleeping, and waits for it to exit.
	void Stop() {
		{
			std::lock_guard<std::mutex> lock(this->mutex);
			this->stopping = true;
		}
		this->cv.notify_all();
		if (this->thread.joinable() && this->thread.get_id() != std::this_thread::get_id()) {
			this->thread.join();
		}
	}

private:
	std::thread thread;
	std::mutex mutex;
	std::condition_variable cv;
	bool stopping = false;
};
