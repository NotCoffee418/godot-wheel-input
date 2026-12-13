#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <numeric>
#include <thread>

// Controls the motor of a force feedback wheel, on its own thread. Does not depend on Godot.
//
// Safety, all enforced here so a bug or freeze in the game can't get around it:
// - Only uses friction, damper, spring and vibration effects. The first three give way to the hands on
//   the wheel, and vibration is too fast to turn it. There is no effect that just pushes in one direction.
// - All effects together never exceed the given strength.
// - Lets go when feed() is not called for a moment: the game hangs, loads, or is at a breakpoint.
// - Lets go when the game is not the active window, unless set_needs_focus(false), or when another program
//   takes the motor.
// - Every effect ends by itself within a second unless it is renewed, so also when the game crashes.
// - Forces always fade in, and the spring center only moves at a limited speed.
namespace wheel {

enum State {
	STATE_CLOSED,
	STATE_IDLE, // ready, no force asked for
	STATE_ACTIVE, // controlling the motor
	STATE_NOT_FOCUSED, // let go, the game is not the active window
	STATE_NOT_FED, // let go, the game stopped calling feed()
	STATE_TAKEN, // another program has the motor, tries again every second
	STATE_NO_DEVICE,
	STATE_NO_FORCE_FEEDBACK,
	STATE_ERROR,
};

constexpr int VIBRATIONS = 2; // that can be felt at the same time

// What the game asks for. Everything is 0 .. 1 unless noted.
struct Command {
	float center = 0.0f; // of the spring, -1 .. 1
	float spring = 0.0f;
	float damper = 0.0f;
	float friction = 0.0f;
	float stiffness = 0.0f; // 0 .. 4, how much harder the spring pulls near its center
	float strength = 0.0f; // the most force all effects together may use
	float vibration[VIBRATIONS] = {};
	float vibration_hz[VIBRATIONS] = {}; // MIN_VIBRATION_HZ .. MAX_VIBRATION_HZ
};

// What goes to the wheel, in DirectInput units: -10000 .. 10000.
struct Output {
	long center = 0;
	long spring_slope = 0;
	long spring_max = 0;
	long damper = 0;
	long friction = 0;
	long vibration[VIBRATIONS] = {};
	long vibration_hz[VIBRATIONS] = {}; // in Hz, 0 while there is no vibration
	bool operator==(const Output &o) const {
		return center == o.center && spring_slope == o.spring_slope && spring_max == o.spring_max && damper == o.damper && friction == o.friction &&
				std::equal(vibration, vibration + VIBRATIONS, o.vibration) && std::equal(vibration_hz, vibration_hz + VIBRATIONS, o.vibration_hz);
	}
	long total() const { return std::accumulate(vibration, vibration + VIBRATIONS, spring_max + damper + friction); }
};

// The wheel itself. Everything except the constructor and destructor is called from the motor thread.
class Backend {
public:
	virtual ~Backend() = default;
	virtual State open() = 0; // STATE_IDLE when it worked
	virtual void close() = 0; // also called when open() failed
	virtual bool focused() = 0;
	virtual bool read(float &r_position) = 0; // -1 .. 1, false while not known yet
	virtual bool take() = 0; // get control of the motor, without any force
	virtual bool still_ours() = 0;
	virtual bool apply(const Output &p_output, bool p_renew) = 0;
	virtual void drop(bool p_lost) = 0; // stop everything and give up control
};

std::unique_ptr<Backend> make_directinput_backend(uint16_t p_vendor, uint16_t p_product, void *p_window);

class Motor {
public:
	~Motor() { close(); }
	void open(std::unique_ptr<Backend> p_backend);
	void close();
	void feed(const Command &p_command); // call every frame while force is wanted
	void let_go(); // until the next feed()
	void set_needs_focus(bool p_needs) { needs_focus = p_needs; } // false: stay on while another window is active

	State get_state() const { return state; }
	float get_position() const { return position; }
	bool has_position() const { return position_known; }
	float get_force_limit() const { return force_limit; } // 0 .. 1, the most force the wheel can give right now

	static constexpr int FEED_TIMEOUT_MS = 250;
	static constexpr int RENEW_MS = 400;
	static constexpr int EFFECT_DURATION_MS = 1000;
	static constexpr int RETRY_MS = 1000;
	static constexpr int IDLE_MS = 2000; // gives the motor back after this long without any force
	static constexpr float FADE_IN_SECONDS = 0.5f;
	static constexpr float MAX_CENTER_SPEED = 1.0f; // per second
	static constexpr float MAX_LEAD = 0.2f;
	static constexpr float MIN_VIBRATION_HZ = 10.0f; // slower would swing the wheel around
	static constexpr float MAX_VIBRATION_HZ = 100.0f;
	static constexpr float VIBRATION_RISE_SECONDS = 0.1f; // from nothing to the most

private:
	void run();
	void control();
	static Output mix(const Command &p_command, float p_center, float p_position, float p_fade);

	std::unique_ptr<Backend> backend;
	std::thread thread;
	std::mutex mutex; // guards command and last_feed
	Command command;
	int64_t last_feed = 0; // 0 = never, or let go
	std::atomic<bool> quit{ false };
	std::atomic<bool> needs_focus{ true };
	std::atomic<State> state{ STATE_CLOSED };
	std::atomic<float> position{ 0.0f };
	std::atomic<bool> position_known{ false };
	std::atomic<float> force_limit{ 0.0f };
};

} // namespace wheel
