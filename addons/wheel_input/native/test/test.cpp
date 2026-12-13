// Tests the motor control against a simulated wheel. A real T300 is only read, its motor is never used.
#include "../src/wheel_motor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>

using namespace wheel;
using Clock = std::chrono::steady_clock;

struct Sim {
	std::atomic<float> pos{ 0.67f }, hands{ 0.0f }; // hands: force of the driver, -1 .. 1
	std::atomic<bool> focused{ true }, taken{ false }, known{ true }, freeze_renew{ false };
	std::atomic<int> takes{ 0 }, drops{ 0 }, closes{ 0 };
	std::atomic<bool> active{ false };
	std::atomic<long> max_total{ 0 }, total{ 0 }, center{ 0 }, vibration{ 0 }, vibration_hz{ 0 }, vibration2{ 0 }, vibration2_hz{ 0 }, max_vibration_step{ 0 };
	std::atomic<float> max_center_step{ 0.0f }, max_total_step{ 0.0f };
	std::atomic<float> motor_force{ 0.0f }; // what the motor really does
};

class SimBackend : public Backend {
	Sim &s;
	Output out;
	float vel = 0.0f;
	double waves[VIBRATIONS] = {};
	bool ours = false;
	Clock::time_point last = Clock::now(), renewed = Clock::now();

public:
	explicit SimBackend(Sim &p_sim) : s(p_sim) {}
	State open() override { return STATE_IDLE; }
	void close() override { s.closes++; }
	bool focused() override { return s.focused; }
	bool read(float &r_position) override {
		const auto now = Clock::now();
		const float dt = std::min(std::chrono::duration<float>(now - last).count(), 0.05f);
		last = now;
		// effects that are not renewed run out by themselves, also when their numbers still change
		const Output playing = now - renewed > std::chrono::milliseconds(Motor::EFFECT_DURATION_MS) ? Output() : out;
		for (int i = 0; i < 20; i++) {
			const float h = dt / 20.0f, p = s.pos;
			const float spring = -std::min(std::max((p - playing.center / 10000.0f) * playing.spring_slope / 10000.0f, -playing.spring_max / 10000.0f), playing.spring_max / 10000.0f);
			const float damp = -std::min(std::max(vel * playing.damper / 10000.0f, -playing.damper / 10000.0f), playing.damper / 10000.0f);
			float shake = 0.0f;
			for (int w = 0; w < VIBRATIONS; w++) {
				waves[w] += h * playing.vibration_hz[w];
				shake += playing.vibration[w] / 10000.0f * float(std::sin(waves[w] * 6.283185307));
			}
			const float drive = spring + damp + shake + s.hands;
			s.motor_force = spring + damp + shake;
			const float grip = 0.04f + playing.friction / 10000.0f; // own friction + the effect
			float a = 0.0f;
			if (std::fabs(vel) < 0.002f && std::fabs(drive) <= grip) {
				vel = 0.0f;
			} else {
				a = drive - grip * (vel != 0.0f ? (vel > 0 ? 1.0f : -1.0f) : (drive > 0 ? 1.0f : -1.0f));
			}
			vel += a * 14.0f * h;
			s.pos = std::min(std::max(p + vel * h, -1.0f), 1.0f);
		}
		r_position = s.pos;
		return s.known;
	}
	bool take() override {
		if (s.taken) { return false; }
		s.takes++; ours = s.active = true; out = Output();
		return true;
	}
	bool still_ours() override { return !s.taken; }
	bool apply(const Output &o, bool p_renew) override {
		if (!ours || s.taken) { return false; }
		s.max_total = std::max(s.max_total.load(), o.total());
		s.max_total_step = std::max(s.max_total_step.load(), float(o.total() - out.total()));
		if (out.spring_max > 0) { s.max_center_step = std::max(s.max_center_step.load(), std::fabs(float(o.center - out.center)) / 10000.0f); }
		s.max_vibration_step = std::max(s.max_vibration_step.load(), o.vibration[0] - out.vibration[0]);
		out = o; s.total = o.total(); s.center = o.center; s.vibration = o.vibration[0]; s.vibration_hz = o.vibration_hz[0]; s.vibration2 = o.vibration[1]; s.vibration2_hz = o.vibration_hz[1];
		if (p_renew && !s.freeze_renew) { renewed = Clock::now(); }
		return true;
	}
	void drop(bool) override { s.drops++; ours = s.active = false; out = Output(); s.total = s.vibration = s.vibration2 = 0; }
};

static int checks = 0, fails = 0;
static void ok(bool p_good, const char *p_what, double p_value = 0.0) {
	checks++;
	if (!p_good) { fails++; printf("FAIL %s (%.3f)\n", p_what, p_value); }
}
static void wait(float p_seconds, const std::function<void()> &p_each = [] {}) {
	const auto end = Clock::now() + std::chrono::duration<float>(p_seconds);
	while (Clock::now() < end) { p_each(); std::this_thread::sleep_for(std::chrono::milliseconds(11)); } // a 90 fps game
}
static Command want(float friction, float strength) { Command c; c.friction = friction; c.strength = strength; return c; }

int main() {
	const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
	{ // friction: limit, fade in, giving it back
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s));
		wait(0.1f); ok(s.takes == 0 && m.get_state() == STATE_IDLE, "does not touch the motor until asked");
		wait(0.1f, [&] { m.feed(want(0.0f, 0.3f)); }); ok(s.takes == 0, "zero force does not take the motor");
		wait(0.25f, [&] { m.feed(want(1.0f, 0.3f)); }); ok(s.total > 500 && s.total < 2500, "still fading in", s.total);
		wait(0.5f, [&] { m.feed(want(1.0f, 0.3f)); }); ok(s.total == 3000, "full friction", s.total);
		ok(std::fabs(m.get_force_limit() - 0.3f) < 0.001f, "reports its force", m.get_force_limit());
		ok(s.max_total_step < 800, "no sudden force", s.max_total_step);
		wait(2.4f, [&] { m.feed(want(0.0f, 0.3f)); }); ok(!s.active, "gives the motor back when unused");
	}
	{ // the game freezes
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s));
		wait(0.8f, [&] { m.feed(want(1.0f, 1.0f)); }); ok(s.active, "active");
		wait(0.35f); ok(!s.active && m.get_state() == STATE_NOT_FED, "frozen game lets go", m.get_state());
		m.feed(want(1.0f, 1.0f)); wait(0.06f, [&] { m.feed(want(1.0f, 1.0f)); }); ok(s.active && s.total < 3000, "comes back softly", s.total);
		m.let_go(); wait(0.03f); ok(!s.active && m.get_state() == STATE_IDLE, "let_go is immediate", m.get_state());
	}
	{ // tabbing out
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s));
		wait(0.8f, [&] { m.feed(want(1.0f, 1.0f)); });
		s.focused = false; wait(0.03f, [&] { m.feed(want(1.0f, 1.0f)); });
		ok(!s.active && m.get_state() == STATE_NOT_FOCUSED && m.get_force_limit() == 0.0f, "tabbed out lets go", m.get_state());
		s.focused = true; wait(0.06f, [&] { m.feed(want(1.0f, 1.0f)); }); ok(s.active && s.total < 3000, "tabbed in comes back softly", s.total);
	}
	{ // another window is active, but the game doesn't need the focus, like in VR
		Sim s; Motor m; m.set_needs_focus(false); m.open(std::make_unique<SimBackend>(s)); s.focused = false;
		wait(0.8f, [&] { m.feed(want(1.0f, 1.0f)); }); ok(s.active && s.total == 10000 && m.get_state() == STATE_ACTIVE, "stays on without focus", s.total);
		wait(0.35f); ok(!s.active && m.get_state() == STATE_NOT_FED, "frozen game still lets go without focus", m.get_state());
		wait(0.3f, [&] { m.feed(want(1.0f, 1.0f)); }); ok(s.active, "comes back without focus");
		s.taken = true; wait(0.1f, [&] { m.feed(want(1.0f, 1.0f)); }); ok(!s.active && m.get_state() == STATE_TAKEN, "another program can still take it", m.get_state());
		s.taken = false; wait(1.3f, [&] { m.feed(want(1.0f, 1.0f)); }); ok(s.active, "and gets it back without focus");
		m.set_needs_focus(true); wait(0.03f, [&] { m.feed(want(1.0f, 1.0f)); });
		ok(!s.active && m.get_state() == STATE_NOT_FOCUSED, "needing the focus again lets go", m.get_state());
	}
	{ // another program takes the motor
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s));
		wait(0.3f, [&] { m.feed(want(1.0f, 1.0f)); });
		s.taken = true; wait(0.1f, [&] { m.feed(want(1.0f, 1.0f)); }); ok(!s.active && m.get_state() == STATE_TAKEN, "notices it lost the motor", m.get_state());
		const int before = s.takes; wait(0.5f, [&] { m.feed(want(1.0f, 1.0f)); }); ok(s.takes == before && m.get_force_limit() == 0.0f, "does not fight over it");
		s.taken = false; wait(1.8f, [&] { m.feed(want(1.0f, 1.0f)); }); ok(s.active, "gets it back");
	}
	{ // turning to a position, like WheelInput.motor.turn_to() does
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s)); wait(0.05f);
		const auto turn = [&](float from, float to, float strength, float seconds, float extra) {
			const auto t0 = Clock::now();
			wait(seconds + extra, [&] {
				float t = std::min(std::chrono::duration<float>(Clock::now() - t0).count() / seconds, 1.0f); t = t * t * (3 - 2 * t);
				Command c; c.center = from + (to - from) * t; c.spring = 1.0f; c.damper = 0.2f; c.stiffness = 4.0f; c.strength = strength; m.feed(c);
			});
		};
		turn(0.67f, 0.0f, 0.3f, 2.0f, 1.0f); ok(std::fabs(s.pos) < 0.03f, "turns to the middle", s.pos); printf("  turned to middle: %.3f\n", s.pos.load());
		turn(0.0f, -0.5f, 0.3f, 1.5f, 1.0f); ok(std::fabs(s.pos + 0.5f) < 0.03f, "turns left", s.pos); printf("  turned to -0.5: %.3f\n", s.pos.load());
		ok(s.max_total <= 3000, "turning stays within the strength", s.max_total);
		const float before = s.pos; s.hands = -0.45f; turn(-0.5f, 0.5f, 0.3f, 1.5f, 0.2f); ok(s.pos <= before + 0.02f, "hands win from the motor", s.pos);
		s.hands = 0.0f;
	}
	{ // a bug in the game asks for a jump to the other side
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s)); s.pos = -0.9f;
		Command c; c.center = 0.9f; c.spring = 1.0f; c.stiffness = 4.0f; c.strength = 1.0f;
		wait(0.5f, [&] { m.feed(c); }); ok(s.center / 10000.0f < -0.9f + 0.55f + Motor::MAX_LEAD, "spring center speed is limited", s.center / 10000.0f);
	}
	{ // vibration
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s)); s.pos = 0.2f;
		const auto shake = [](float vibration, float hz, float strength) { Command c; c.vibration[0] = vibration; c.vibration_hz[0] = hz; c.strength = strength; return c; };
		wait(0.8f, [&] { m.feed(want(0.1f, 1.0f)); }); ok(s.active && s.vibration == 0 && s.vibration_hz == 0, "no vibration unless asked", s.vibration);
		Command both = shake(1.0f, 30.0f, 1.0f); both.friction = 0.1f;
		wait(0.4f, [&] { m.feed(both); }); ok(s.vibration > 8900 && s.total <= 10000, "vibration and friction share the strength", s.vibration);
		ok(s.max_vibration_step < 6000, "vibration does not start at once", s.max_vibration_step);
		wait(0.1f, [&] { m.feed(want(0.1f, 1.0f)); }); ok(s.vibration == 0 && s.active, "vibration stops right away", s.vibration);
		wait(0.3f, [&] { m.feed(shake(1.0f, 1.0f, 0.3f)); }); ok(s.vibration == 3000 && s.vibration_hz == 10, "never slow enough to swing the wheel", s.vibration_hz);
		wait(1.0f, [&] { m.feed(shake(1.0f, 10.0f, 0.3f)); }); ok(std::fabs(s.pos - 0.2f) < 0.05f, "vibration does not turn the wheel", s.pos);
		wait(0.1f, [&] { m.feed(shake(1.0f, 5000.0f, 0.3f)); }); ok(s.vibration_hz == 100, "fastest vibration", s.vibration_hz);
		wait(0.1f, [&] { m.feed(shake(1.0f, nan, 0.3f)); }); ok(s.vibration == 0, "NaN Hz means no vibration", s.vibration);
		wait(0.1f, [&] { m.feed(shake(nan, 30.0f, 0.3f)); }); ok(s.vibration == 0, "NaN vibration means no vibration", s.vibration);
		wait(0.3f, [&] { m.feed(shake(0.5f, 30.0f, 0.3f)); }); ok(s.active && s.vibration == 1500, "vibration on its own", s.vibration);
		wait(0.35f); ok(!s.active && s.vibration == 0, "frozen game stops the vibration", m.get_state());
	}
	{ // two vibrations at the same time
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s));
		Command c; c.vibration[0] = 0.2f; c.vibration_hz[0] = 20.0f; c.vibration[1] = 0.4f; c.vibration_hz[1] = 45.0f; c.strength = 0.5f;
		wait(0.8f, [&] { m.feed(c); });
		ok(s.vibration == 1000 && s.vibration_hz == 20 && s.vibration2 == 2000 && s.vibration2_hz == 45, "two separate vibrations", s.vibration2);
		c.vibration[0] = 0.0f; wait(0.1f, [&] { m.feed(c); }); ok(s.vibration == 0 && s.vibration2 == 2000, "one stops, the other goes on", s.vibration2);
		c.vibration[0] = c.vibration[1] = 1.0f; wait(0.3f, [&] { m.feed(c); }); ok(s.vibration == 2500 && s.vibration2 == 2500, "two vibrations share the strength", s.total);
	}
	{ // pulling to another place than the middle, like WheelInput.motor.center does
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s)); s.pos = 0.0f;
		Command c; c.center = 0.4f; c.spring = 1.0f; c.damper = 0.5f; c.strength = 0.5f;
		wait(0.1f, [&] { m.feed(c); }); ok(s.center < 2000, "center moves at a limited speed", s.center);
		wait(3.0f, [&] { m.feed(c); }); ok(s.pos > 0.2f && s.pos < 0.45f, "pulls to the new center", s.pos); printf("  pulled to 0.4: %.3f\n", s.pos.load());
		const float there = s.pos; s.hands = -0.45f; wait(1.0f, [&] { m.feed(c); }); ok(s.pos < there - 0.1f, "hands win from the center", s.pos);
	}
	{ // centering so close to the middle that its pull is less than the wheel's own friction, without and with
	  // WheelInput.motor.centering_stiffness
		float ends[2] = {}, forces[2] = {};
		for (int i = 0; i < 2; i++) {
			Sim s; Motor m; m.open(std::make_unique<SimBackend>(s)); s.pos = 0.035f;
			Command c; c.spring = 1.0f; c.damper = 0.2f; c.stiffness = i * 4.0f; c.strength = 0.3f;
			wait(0.05f, [&] { m.feed(c); });
			wait(2.5f, [&] { m.feed(c); if (s.pos > 0.02f) { forces[i] = std::max(forces[i], -s.motor_force.load()); } });
			ends[i] = s.pos; ok(s.max_total <= 3000, "stiffness stays within the strength", s.max_total);
			const float before = s.pos; s.hands = 0.45f; wait(0.5f, [&] { m.feed(c); }); ok(s.pos > before + 0.1f, "hands win from a stiff center", s.pos);
		}
		printf("  centering from 0.035 ends at %.3f, with stiffness at %.3f. strongest pull %.3f and %.3f\n", ends[0], ends[1], forces[0], forces[1]);
		ok(std::fabs(ends[1]) < 0.02f && std::fabs(ends[1]) < std::fabs(ends[0]), "stiffness gets closer to the middle", ends[1]);
		ok(forces[1] > forces[0] * 1.5f, "stiffness pulls harder near the middle", forces[1]);
	}
	{ // everything at once, and nonsense numbers
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s));
		Command c; c.spring = c.damper = c.friction = c.vibration[0] = c.vibration[1] = 50.0f; c.vibration_hz[0] = c.vibration_hz[1] = 30.0f; c.stiffness = 1000.0f; c.center = -70.0f; c.strength = 0.4f;
		wait(0.8f, [&] { m.feed(c); }); ok(s.max_total <= 4000 && s.max_total > 3900, "all effects share the strength", s.max_total);
		c.strength = 99.0f; wait(0.3f, [&] { m.feed(c); }); ok(s.max_total <= 10000, "never more than the wheel's maximum", s.max_total);
		Command n; n.center = n.spring = n.damper = n.friction = n.stiffness = nan; n.strength = 1.0f;
		wait(0.1f, [&] { m.feed(n); }); ok(s.total == 0, "NaN means no force", s.total);
		n.spring = 1.0f; wait(0.1f, [&] { m.feed(n); }); ok(s.total == 0, "spring to NaN means no force", s.total);
		n.center = 0.0f; n.strength = inf; wait(0.1f, [&] { m.feed(n); }); ok(s.total == 0, "infinite strength means no force", s.total);
	}
	{ // position not known yet, like right after launch
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s)); s.known = false;
		Command c; c.spring = 1.0f; c.strength = 1.0f; wait(0.3f, [&] { m.feed(c); }); ok(!s.active && !m.has_position(), "no spring without a known position");
		s.known = true; wait(0.2f, [&] { m.feed(c); }); ok(s.active, "spring once it is known");
	}
	{ // motor thread dies: effects are not renewed any more and must run out
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s)); s.pos = 0.8f; s.hands = 0.3f;
		Command c; c.spring = 1.0f; c.strength = 1.0f; wait(0.5f, [&] { m.feed(c); }); ok(std::fabs(s.motor_force) > 0.2f, "pulling", s.motor_force);
		s.freeze_renew = true; s.hands = 0.0f; s.pos = 0.8f; wait(1.1f, [&] { m.feed(c); });
		ok(s.active && s.motor_force == 0.0f, "effects run out by themselves", s.motor_force);
	}
	{ // closing while active, opening again, closing twice
		Sim s; Motor m; m.open(std::make_unique<SimBackend>(s));
		wait(0.3f, [&] { m.feed(want(1.0f, 1.0f)); }); m.close(); ok(!s.active && s.drops == 1 && s.closes == 1 && m.get_state() == STATE_CLOSED, "close lets go");
		m.close(); m.feed(want(1.0f, 1.0f)); ok(m.get_state() == STATE_CLOSED, "feeding a closed motor does nothing");
		m.open(std::make_unique<SimBackend>(s)); wait(0.1f); ok(m.get_state() != STATE_CLOSED, "opens again"); m.let_go();
	}
	{ // a wheel that is not there: the real code, but with ids that don't exist
		Motor m; m.open(make_directinput_backend(0x1234, 0x5678, nullptr)); wait(0.5f, [&] { m.feed(want(1.0f, 1.0f)); });
		ok(m.get_state() == STATE_NO_DEVICE, "missing wheel", m.get_state());
		m.open(make_directinput_backend(0x044F, 0xB695, nullptr)); wait(0.5f, [&] { m.feed(want(1.0f, 1.0f)); });
		ok(m.get_state() == STATE_NO_FORCE_FEEDBACK || m.get_state() == STATE_NO_DEVICE, "handbrake has no motor", m.get_state());
	}
	{ // the real wheel, only reading: never fed, so the motor is never taken
		Motor m; m.open(make_directinput_backend(0x044F, 0xB66E, nullptr)); wait(1.5f);
		printf("  real wheel, reading only: state %d, position %s %.3f\n", m.get_state(), m.has_position() ? "known" : "unknown", m.get_position());
		ok(m.get_state() == STATE_IDLE || m.get_state() == STATE_NO_DEVICE, "real wheel opens for reading", m.get_state());
	}
	printf("checks %d fails %d\n", checks, fails);
	return fails;
}
