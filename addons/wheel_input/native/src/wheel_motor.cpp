#include "wheel_motor.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace wheel {

static int64_t now_ms() {
	using namespace std::chrono;
	return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// NaN and infinity become 0, so a bad number from the game means no force
static float limit(float p_value, float p_min, float p_max) {
	return std::isfinite(p_value) ? std::min(std::max(p_value, p_min), p_max) : 0.0f;
}

void Motor::open(std::unique_ptr<Backend> p_backend) {
	close();
	backend = std::move(p_backend);
	quit = false;
	thread = std::thread(&Motor::run, this);
}

void Motor::close() {
	quit = true;
	if (thread.joinable()) {
		thread.join();
	}
	backend.reset();
	let_go();
	state = STATE_CLOSED;
	position_known = false;
}

void Motor::feed(const Command &p_command) {
	std::lock_guard<std::mutex> lock(mutex);
	command.center = limit(p_command.center, -1.0f, 1.0f);
	command.spring = std::isfinite(p_command.center) ? limit(p_command.spring, 0.0f, 1.0f) : 0.0f;
	command.damper = limit(p_command.damper, 0.0f, 1.0f);
	command.friction = limit(p_command.friction, 0.0f, 1.0f);
	command.stiffness = limit(p_command.stiffness, 0.0f, 4.0f);
	command.strength = limit(p_command.strength, 0.0f, 1.0f);
	for (int i = 0; i < VIBRATIONS; i++) {
		command.vibration[i] = std::isfinite(p_command.vibration_hz[i]) ? limit(p_command.vibration[i], 0.0f, 1.0f) : 0.0f;
		command.vibration_hz[i] = limit(p_command.vibration_hz[i], MIN_VIBRATION_HZ, MAX_VIBRATION_HZ);
	}
	last_feed = now_ms();
}

void Motor::let_go() {
	std::lock_guard<std::mutex> lock(mutex);
	command = Command();
	last_feed = 0;
}

Output Motor::mix(const Command &p_command, float p_center, float p_position, float p_fade) {
	// shared out, so all effects at their maximum together are still within the strength
	const float total = std::accumulate(p_command.vibration, p_command.vibration + VIBRATIONS, p_command.spring + p_command.damper + p_command.friction);
	const float scale = 10000.0f * p_command.strength * p_fade / std::max(total, 1.0f);
	// a spring is weak close to its center, so aim a little further than where the wheel should end up
	const float lead = limit(p_command.stiffness * (p_center - p_position), -MAX_LEAD, MAX_LEAD);
	Output o;
	o.friction = long(p_command.friction * scale); // rounded down, so the sum stays within the strength
	o.damper = long(p_command.damper * scale);
	o.spring_max = long(p_command.spring * scale);
	o.spring_slope = o.spring_max > 0 ? long(10000.0f * p_fade) : 0;
	for (int i = 0; i < VIBRATIONS; i++) {
		o.vibration[i] = long(p_command.vibration[i] * scale);
		o.vibration_hz[i] = o.vibration[i] > 0 ? std::lround(p_command.vibration_hz[i]) : 0;
	}
	o.center = std::lround(limit(p_center + lead, -1.0f, 1.0f) * 1000.0f) * 10;
	return o;
}

void Motor::run() {
	const State opened = backend->open();
	state = opened;
	if (opened == STATE_IDLE) {
		control();
	}
	force_limit = 0.0f;
	backend->close();
}

void Motor::control() {
	bool ours = false;
	float fade = 0.0f;
	float center = 0.0f;
	float vibration[VIBRATIONS] = {};
	Output sent;
	int64_t last = now_ms();
	int64_t last_renew = 0, last_check = 0, last_wanted = 0, next_try = 0;

	const auto stop = [&](State p_state, bool p_lost) {
		if (ours) {
			backend->drop(p_lost);
			ours = false;
		}
		force_limit = 0.0f;
		state = p_state;
	};

	while (!quit) {
		std::this_thread::sleep_for(std::chrono::milliseconds(4));
		const int64_t now = now_ms();
		const float dt = std::min((now - last) / 1000.0f, 0.05f);
		last = now;

		float pos = 0.0f;
		const bool known = backend->read(pos);
		if (known) {
			position = pos;
		}
		position_known = known;

		Command c;
		int64_t fed_at;
		{
			std::lock_guard<std::mutex> lock(mutex);
			c = command;
			fed_at = last_feed;
		}
		if (!known) {
			c.spring = 0.0f; // never pull without knowing where the wheel is
		}
		const bool vibrating = std::any_of(c.vibration, c.vibration + VIBRATIONS, [](float v) { return v > 0.0f; });
		if (c.strength > 0.0f && (c.spring > 0.0f || c.damper > 0.0f || c.friction > 0.0f || vibrating)) {
			last_wanted = now;
		}

		State next = STATE_ACTIVE;
		if (fed_at == 0) {
			next = STATE_IDLE;
		} else if (now - fed_at > FEED_TIMEOUT_MS) {
			next = STATE_NOT_FED;
		} else if (needs_focus && !backend->focused()) {
			next = STATE_NOT_FOCUSED;
		} else if (last_wanted == 0 || now - last_wanted > IDLE_MS) {
			next = STATE_IDLE;
		}
		if (next != STATE_ACTIVE) {
			stop(next, false);
			last_wanted = 0;
			continue;
		}

		if (ours && now - last_check >= 50) {
			last_check = now;
			if (!backend->still_ours()) {
				stop(STATE_TAKEN, true);
				next_try = now + RETRY_MS;
			}
		}
		if (!ours) {
			if (now < next_try) {
				continue;
			}
			if (!backend->take()) {
				stop(STATE_TAKEN, true);
				next_try = now + RETRY_MS;
				continue;
			}
			ours = true;
			fade = 0.0f;
			center = pos; // start where the wheel is, so the spring never jumps
			std::fill(vibration, vibration + VIBRATIONS, 0.0f);
			sent = Output();
			last_renew = 0;
		}

		fade = std::min(fade + dt / FADE_IN_SECONDS, 1.0f);
		if (c.spring > 0.0f) {
			center += limit(c.center - center, -MAX_CENTER_SPEED * dt, MAX_CENTER_SPEED * dt);
		} else {
			center = pos;
		}
		for (int i = 0; i < VIBRATIONS; i++) {
			vibration[i] = std::min(c.vibration[i], vibration[i] + dt / VIBRATION_RISE_SECONDS);
			c.vibration[i] = vibration[i];
		}
		const Output out = mix(c, center, pos, fade);
		const bool renew = now - last_renew >= RENEW_MS;
		if (renew || !(out == sent)) {
			if (!backend->apply(out, renew)) {
				stop(STATE_TAKEN, true);
				next_try = now + RETRY_MS;
				continue;
			}
			sent = out;
			if (renew) {
				last_renew = now;
			}
		}
		force_limit = out.total() / 10000.0f;
		state = STATE_ACTIVE;
	}
	stop(STATE_CLOSED, false);
}

} // namespace wheel
