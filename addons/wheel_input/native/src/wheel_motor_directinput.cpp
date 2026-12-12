// The real wheel, through DirectInput.

#define DIRECTINPUT_VERSION 0x0800
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <dinput.h>

#include "wheel_motor.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace wheel {

class DirectInputBackend : public Backend {
	enum { SPRING, DAMPER, FRICTION, VIBRATION, EFFECT_COUNT = VIBRATION + VIBRATIONS };
	using Clock = std::chrono::steady_clock;

	const DWORD product; // product id in the high half, vendor id in the low half
	const HWND game_window;
	HWND own_window = nullptr;
	bool com = false;
	IDirectInput8W *input = nullptr;
	IDirectInputDevice8W *reader = nullptr; // shared, only for the position
	IDirectInputDevice8W *motor = nullptr; // exclusive while in control
	IDirectInputEffect *effects[EFFECT_COUNT] = {};
	GUID instance = {};
	bool found = false;
	DWORD reading_since = 0;
	LONG first_x = 0;
	bool position_known = false;

	struct Wave {
		bool works = true;
		long hz = 0; // 0 = not playing
		double phase = 0.0; // where the wave was at phase_time, 0 .. 1
		Clock::time_point phase_time = Clock::now();
		DWORD start_phase = 0; // where it was last started, in 1/100 degrees
	} waves[VIBRATIONS];

	static BOOL CALLBACK on_device(const DIDEVICEINSTANCEW *p_device, void *p_self) {
		DirectInputBackend *self = static_cast<DirectInputBackend *>(p_self);
		if (p_device->guidProduct.Data1 != self->product) {
			return DIENUM_CONTINUE;
		}
		self->instance = p_device->guidInstance;
		self->found = true;
		return DIENUM_STOP;
	}

	void set_auto_center(bool p_on) {
		DIPROPDWORD prop = {};
		prop.diph.dwSize = sizeof(prop);
		prop.diph.dwHeaderSize = sizeof(prop.diph);
		prop.diph.dwHow = DIPH_DEVICE;
		prop.dwData = p_on ? DIPROPAUTOCENTER_ON : DIPROPAUTOCENTER_OFF;
		motor->SetProperty(DIPROP_AUTOCENTER, &prop.diph);
	}

	// Spring, damper and friction are conditions on the steering axis and only differ in their numbers.
	static DICONDITION condition(int p_effect, const Output &p_output) {
		DICONDITION c = {};
		if (p_effect == SPRING) {
			c.lOffset = p_output.center;
			c.lPositiveCoefficient = c.lNegativeCoefficient = p_output.spring_slope;
			c.dwPositiveSaturation = c.dwNegativeSaturation = DWORD(p_output.spring_max);
		} else {
			const long value = p_effect == DAMPER ? p_output.damper : p_output.friction;
			c.lPositiveCoefficient = c.lNegativeCoefficient = value;
			c.dwPositiveSaturation = c.dwNegativeSaturation = DWORD(value);
		}
		return c;
	}

	bool create_effect(int p_effect, void *p_numbers, DWORD p_size) {
		static const GUID *const types[] = { &GUID_Spring, &GUID_Damper, &GUID_Friction, &GUID_Sine };
		DWORD axis = DIJOFS_X;
		LONG direction = 0;
		DIEFFECT e = {};
		e.dwSize = sizeof(e);
		e.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
		e.dwDuration = Motor::EFFECT_DURATION_MS * 1000;
		e.dwGain = DI_FFNOMINALMAX;
		e.dwTriggerButton = DIEB_NOTRIGGER;
		e.cAxes = 1;
		e.rgdwAxes = &axis;
		e.rglDirection = &direction;
		e.cbTypeSpecificParams = p_size;
		e.lpvTypeSpecificParams = p_numbers;
		if (FAILED(motor->CreateEffect(*types[std::min<int>(p_effect, VIBRATION)], &e, &effects[p_effect], nullptr))) {
			effects[p_effect] = nullptr;
			return false;
		}
		return true;
	}

	bool create_effects() {
		for (int i = SPRING; i <= FRICTION; i++) {
			DICONDITION c = condition(i, Output()); // all zero
			if (!effects[i] && !create_effect(i, &c, sizeof(c))) {
				return false;
			}
		}
		return true;
	}

	bool change_effect(int p_effect, void *p_numbers, DWORD p_size, DWORD p_flags = 0) {
		DIEFFECT e = {};
		e.dwSize = sizeof(e);
		e.cbTypeSpecificParams = p_size;
		e.lpvTypeSpecificParams = p_numbers;
		return SUCCEEDED(effects[p_effect]->SetParameters(&e, DIEP_TYPESPECIFICPARAMS | p_flags));
	}

	// Only made when a game asks for it. A wheel that can't vibrate still does everything else.
	void vibrate(int p_index, long p_force, long p_hz, bool p_renew) {
		Wave &wave = waves[p_index];
		const int effect = VIBRATION + p_index;
		const Clock::time_point now = Clock::now();
		wave.phase = std::fmod(wave.phase + std::chrono::duration<double>(now - wave.phase_time).count() * wave.hz, 1.0);
		wave.phase_time = now;
		if (p_force == 0) {
			if (wave.hz != 0) {
				effects[effect]->Stop();
				wave.hz = 0;
			}
			return;
		}
		if (!wave.works) {
			return;
		}
		DIPERIODIC w = {};
		w.dwMagnitude = DWORD(p_force);
		w.dwPhase = wave.start_phase;
		w.dwPeriod = DWORD(1000000 / p_hz);
		// change it while it plays if the wheel can do that, because a restart can be felt
		if (!p_renew && wave.hz != 0 && change_effect(effect, &w, sizeof(w), DIEP_NORESTART)) {
			wave.hz = p_hz;
			return;
		}
		w.dwPhase = wave.start_phase = DWORD(wave.phase * 36000.0) % 36000; // go on where the wave was
		wave.works = (effects[effect] ? change_effect(effect, &w, sizeof(w)) : create_effect(effect, &w, sizeof(w))) &&
				SUCCEEDED(effects[effect]->Start(1, 0));
		wave.hz = p_hz;
		if (!wave.works) {
			release_effect(effect);
		}
	}

	void release_effect(int p_effect) {
		if (effects[p_effect]) {
			effects[p_effect]->Release(); // this also stops it
			effects[p_effect] = nullptr;
		}
		if (p_effect >= VIBRATION) {
			waves[p_effect - VIBRATION].hz = 0;
		}
	}

	void release_effects() {
		for (int i = 0; i < EFFECT_COUNT; i++) {
			release_effect(i);
		}
	}

public:
	DirectInputBackend(uint16_t p_vendor, uint16_t p_product, void *p_window) :
			product(DWORD(MAKELONG(p_vendor, p_product))), game_window(static_cast<HWND>(p_window)) {}

	State open() override {
		com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
		const HINSTANCE module = GetModuleHandleW(nullptr);
		// DirectInput wants a window of this thread. Focus is checked on the real one, see focused().
		own_window = CreateWindowExW(0, L"STATIC", L"Wheel Input", 0, 0, 0, 0, 0, nullptr, nullptr, module, nullptr);
		if (!own_window || FAILED(DirectInput8Create(module, DIRECTINPUT_VERSION, IID_IDirectInput8W, reinterpret_cast<void **>(&input), nullptr))) {
			return STATE_ERROR;
		}
		input->EnumDevices(DI8DEVCLASS_GAMECTRL, on_device, this, DIEDFL_ATTACHEDONLY);
		if (!found) {
			return STATE_NO_DEVICE;
		}
		if (FAILED(input->CreateDevice(instance, &reader, nullptr)) || FAILED(input->CreateDevice(instance, &motor, nullptr))) {
			return STATE_ERROR;
		}
		DIDEVCAPS caps = {};
		caps.dwSize = sizeof(caps);
		if (FAILED(motor->GetCapabilities(&caps)) || !(caps.dwFlags & DIDC_FORCEFEEDBACK)) {
			return STATE_NO_FORCE_FEEDBACK;
		}
		if (FAILED(reader->SetDataFormat(&c_dfDIJoystick2)) || FAILED(reader->SetCooperativeLevel(own_window, DISCL_NONEXCLUSIVE | DISCL_BACKGROUND)) ||
				FAILED(motor->SetDataFormat(&c_dfDIJoystick2)) || FAILED(motor->SetCooperativeLevel(own_window, DISCL_EXCLUSIVE | DISCL_BACKGROUND))) {
			return STATE_ERROR;
		}
		DIPROPRANGE range = {};
		range.diph.dwSize = sizeof(range);
		range.diph.dwHeaderSize = sizeof(range.diph);
		range.diph.dwObj = DIJOFS_X;
		range.diph.dwHow = DIPH_BYOFFSET;
		range.lMin = -10000;
		range.lMax = 10000;
		if (FAILED(reader->SetProperty(DIPROP_RANGE, &range.diph))) {
			return STATE_ERROR;
		}
		return STATE_IDLE;
	}

	void close() override {
		release_effects();
		for (IDirectInputDevice8W **device : { &reader, &motor }) {
			if (*device) {
				(*device)->Unacquire();
				(*device)->Release();
				*device = nullptr;
			}
		}
		if (input) {
			input->Release();
			input = nullptr;
		}
		if (own_window) {
			DestroyWindow(own_window);
			own_window = nullptr;
		}
		if (com) {
			CoUninitialize();
			com = false;
		}
	}

	bool focused() override {
		const HWND active = GetForegroundWindow();
		if (!active || IsIconic(active)) {
			return false;
		}
		DWORD process = 0;
		GetWindowThreadProcessId(active, &process);
		if (process == GetCurrentProcessId()) {
			return true;
		}
		// started from the editor, the game can be embedded in the editor's window
		return game_window && IsWindowVisible(game_window) && (GetAncestor(game_window, GA_ROOT) == active || GetAncestor(game_window, GA_ROOTOWNER) == active);
	}

	bool read(float &r_position) override {
		MSG message;
		while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}
		DIJOYSTATE2 now = {};
		reader->Poll();
		if (FAILED(reader->GetDeviceState(sizeof(now), &now))) {
			reader->Acquire();
			reading_since = 0;
			position_known = false;
			return false;
		}
		if (reading_since == 0) {
			reading_since = GetTickCount();
			first_x = now.lX;
		}
		// the first readings are a made up middle position, until the wheel sends its real one
		if (now.lX != first_x || GetTickCount() - reading_since > 1000) {
			position_known = true;
		}
		r_position = std::min(std::max(now.lX / 10000.0f, -1.0f), 1.0f);
		return position_known;
	}

	bool take() override {
		for (Wave &wave : waves) {
			wave.works = true; // try again, it may have failed because the motor was lost
		}
		set_auto_center(false); // otherwise the wheel adds its own spring
		if (SUCCEEDED(motor->Acquire()) && still_ours() && create_effects()) {
			return true;
		}
		motor->Unacquire();
		release_effects();
		set_auto_center(true);
		return false;
	}

	bool still_ours() override {
		DWORD flags = 0;
		return SUCCEEDED(motor->GetForceFeedbackState(&flags)) && !(flags & DIGFFS_DEVICELOST);
	}

	bool apply(const Output &p_output, bool p_renew) override {
		for (int i = SPRING; i <= FRICTION; i++) {
			DICONDITION c = condition(i, p_output);
			if (!change_effect(i, &c, sizeof(c))) {
				return false;
			}
			if (p_renew && FAILED(effects[i]->Start(1, 0))) {
				return false;
			}
		}
		for (int i = 0; i < VIBRATIONS; i++) {
			vibrate(i, p_output.vibration[i], p_output.vibration_hz[i], p_renew);
		}
		return true;
	}

	void drop(bool p_lost) override {
		for (Wave &wave : waves) {
			wave.hz = 0;
		}
		for (IDirectInputEffect *effect : effects) {
			if (effect) {
				effect->Stop();
			}
		}
		if (!p_lost) {
			motor->SendForceFeedbackCommand(DISFFC_STOPALL);
		}
		motor->Unacquire();
		if (p_lost) {
			release_effects(); // they are gone from the wheel, make new ones next time
		}
		set_auto_center(true); // how it was
	}
};

std::unique_ptr<Backend> make_directinput_backend(uint16_t p_vendor, uint16_t p_product, void *p_window) {
	return std::make_unique<DirectInputBackend>(p_vendor, p_product, p_window);
}

} // namespace wheel
