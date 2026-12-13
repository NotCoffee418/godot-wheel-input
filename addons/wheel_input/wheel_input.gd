extends Node
## Autoload "WheelInput". Turns a steering wheel + pedals + H-pattern shifter + handbrake into
## normal input actions, so other code does not need to know about this addon:
##     Input.get_axis("steer_left", "steer_right")    -1 full left .. 1 full right
##     Input.get_action_strength("throttle")           0 released .. 1 floored
## Keys and gamepads can be bound to the same actions in Project Settings > Input Map.
## The functions below read only the wheel, shifter and handbrake themselves.

const WheelMotor := preload("res://addons/wheel_input/wheel_motor.gd")

## -1 reverse, 0 neutral, 1 .. 7. Also passes through 0 on every shift.
signal gear_changed(gear: int)

const GEAR_ACTIONS: Dictionary[int, StringName] = {
	-1: &"gear_reverse",
	1: &"gear_1",
	2: &"gear_2",
	3: &"gear_3",
	4: &"gear_4",
	5: &"gear_5",
	6: &"gear_6",
	7: &"gear_7",
}
## The device number on the events this addon sends, so they never mix with keys or gamepads.
const EVENT_DEVICE := 100
const ACTIONS: Array[StringName] = [
	&"steer_left", &"steer_right", &"throttle", &"brake", &"clutch", &"handbrake", &"handbrake_up",
	&"gear_reverse", &"gear_1", &"gear_2", &"gear_3", &"gear_4", &"gear_5", &"gear_6", &"gear_7",
]
## Project Settings > Wheel Input, with the defaults. An empty mapping means there is no such device.
const SETTINGS: Dictionary[String, Variant] = {
	"wheel_input/wheel_mapping": "res://addons/wheel_input/mappings/thrustmaster_t300.tres",
	"wheel_input/shifter_mapping": "res://addons/wheel_input/mappings/thrustmaster_shifter.tres",
	"wheel_input/handbrake_mapping": "res://addons/wheel_input/mappings/thrustmaster_tss_handbrake.tres",
	"wheel_input/motor_max_strength": 0.3,
	"wheel_input/debug_print": false,
}

## The mappings can be swapped while running, the device is then looked up again.
## To remap in-game: duplicate() one, change the copy, then assign the copy here.
var wheel_mapping: WheelMapping:
	set(value):
		wheel_mapping = value
		_pick_devices()
var shifter_mapping: ShifterMapping:
	set(value):
		shifter_mapping = value
		_pick_devices()
var handbrake_mapping: HandbrakeMapping:
	set(value):
		handbrake_mapping = value
		_pick_devices()
## Prints the connected devices, and the values 10x a second.
var debug_print := false

## Force feedback, see wheel_motor.gd.
var motor: WheelMotor

var wheel_device := -1
var shifter_device := -1
var handbrake_device := -1
var _moved: Dictionary[Vector2i, bool] = {}  # (device, axis) that can be trusted, see _pedal()
var _sent: Dictionary[StringName, float] = {}  # last value sent per action
var _last_gear := 0
var _t := 0.0


func _ready() -> void:
	process_mode = Node.PROCESS_MODE_ALWAYS  # also while paused, just like normal input
	for action in ACTIONS:
		if not InputMap.has_action(action):
			InputMap.add_action(action)
	debug_print = _setting("wheel_input/debug_print")
	motor = WheelMotor.new()
	motor.name = "Motor"
	motor.max_strength = _setting("wheel_input/motor_max_strength")
	add_child(motor)
	wheel_mapping = _load_mapping("wheel_input/wheel_mapping") as WheelMapping
	shifter_mapping = _load_mapping("wheel_input/shifter_mapping") as ShifterMapping
	handbrake_mapping = _load_mapping("wheel_input/handbrake_mapping") as HandbrakeMapping
	Input.joy_connection_changed.connect(_on_joy_connection_changed)
	_check_devices()


func _setting(key: String) -> Variant:
	return ProjectSettings.get_setting(key, SETTINGS[key])


func _load_mapping(key: String) -> Resource:
	var path: String = _setting(key)
	return load(path) if path else null


func _notification(what: int) -> void:
	# Godot can zero all axes when the window loses focus, see the project setting
	# "Ignore Joypad on Unfocused Application". It also lets go of actions, so send them again.
	if what == NOTIFICATION_APPLICATION_FOCUS_OUT:
		_moved.clear()
		_sent.clear()


func _on_joy_connection_changed(_id: int, _connected: bool) -> void:
	_pick_devices()
	_check_devices()


func _pick_devices() -> void:
	_moved.clear()
	wheel_device = _find_device(wheel_mapping.device_name) if wheel_mapping else -1
	shifter_device = _find_device(shifter_mapping.device_name) if shifter_mapping else -1
	handbrake_device = _find_device(handbrake_mapping.device_name) if handbrake_mapping else -1
	motor.use_wheel(wheel_device, wheel_mapping.invert_steer if wheel_mapping else false)


func _find_device(device_name: String) -> int:
	var found := -1
	for id in Input.get_connected_joypads():
		if device_name.is_empty() or device_name in Input.get_joy_name(id):
			found = id
	return found


func _check_devices() -> void:
	if not debug_print:
		return
	for id in Input.get_connected_joypads():
		print("WheelInput: device %d is \"%s\"" % [id, Input.get_joy_name(id)])
	if wheel_mapping and wheel_device < 0:
		push_warning("WheelInput: wheel not found")
	if shifter_mapping and shifter_device < 0:
		push_warning("WheelInput: shifter not found")
	if handbrake_mapping and handbrake_device < 0:
		push_warning("WheelInput: handbrake not found")


func _input(event: InputEvent) -> void:
	# right away, so the actions are never a frame behind the hardware
	if event is InputEventJoypadMotion or event is InputEventJoypadButton:
		_update_actions()


func _process(delta: float) -> void:
	_update_actions()  # for changes without an event, like unplugging or a new mapping
	_t += delta
	if debug_print and _t >= 0.1:
		_t = 0.0
		print("steer %.2f  gas %.2f  brake %.2f  clutch %.2f  gear %s  handbrake %.2f%s" % [
			steer(), throttle(), brake(), clutch(), gear_text(), handbrake(), " UP" if handbrake_up() else ""])


func _update_actions() -> void:
	var s := steer()
	_set_action(&"steer_left", -s)
	_set_action(&"steer_right", s)
	_set_action(&"throttle", throttle())
	_set_action(&"brake", brake())
	_set_action(&"clutch", clutch())
	_set_action(&"handbrake", handbrake())
	_set_action(&"handbrake_up", 1.0 if handbrake_up() else 0.0)
	var current := gear()
	for g in GEAR_ACTIONS:
		_set_action(GEAR_ACTIONS[g], 1.0 if g == current else 0.0)
	if current != _last_gear:
		_last_gear = current
		gear_changed.emit(current)


func _set_action(action: StringName, value: float) -> void:
	value = maxf(value, 0.0)
	if _sent.get(action, -1.0) == value:
		return
	_sent[action] = value
	var event := InputEventAction.new()
	event.action = action
	event.device = EVENT_DEVICE
	event.pressed = value > 0.0
	event.strength = value
	Input.parse_input_event(event)


func steer() -> float:
	if wheel_device < 0:
		return 0.0
	var x := Input.get_joy_axis(wheel_device, wheel_mapping.steer_axis as JoyAxis)
	if wheel_mapping.invert_steer:
		x = -x
	return signf(x) * _cut_deadzone(absf(x), wheel_mapping.steer_deadzone)


func throttle() -> float:
	return _wheel_pedal(wheel_mapping.gas_axis, wheel_mapping.invert_gas) if wheel_mapping else 0.0


func brake() -> float:
	return _wheel_pedal(wheel_mapping.brake_axis, wheel_mapping.invert_brake) if wheel_mapping else 0.0


func clutch() -> float:
	return _wheel_pedal(wheel_mapping.clutch_axis, wheel_mapping.invert_clutch) if wheel_mapping else 0.0


## -1 reverse, 0 neutral, 1 .. 7
func gear() -> int:
	if not shifter_mapping:
		return 0
	var buttons := shifter_mapping.buttons()
	for g in buttons:
		if _pressed(shifter_device, buttons[g]):
			return g
	return 0


## "R", "N" or the gear number, for printing or a dashboard.
func gear_text() -> String:
	var g := gear()
	return "R" if g < 0 else "N" if g == 0 else str(g)


## 0 released .. 1 fully pulled down
func handbrake() -> float:
	if not handbrake_mapping:
		return 0.0
	var m := handbrake_mapping
	var down := _pressed(handbrake_device, m.down_button)
	if down or handbrake_up():
		# the TSS only sends these on sequential, where its axis is stuck in the middle
		_moved.erase(Vector2i(handbrake_device, m.axis))
		return 1.0 if down else 0.0
	return _pedal(handbrake_device, m.axis, m.invert, m.deadzone)


## True while the lever is pushed up. The TSS only sends this with its switch on sequential.
func handbrake_up() -> bool:
	return handbrake_mapping != null and _pressed(handbrake_device, handbrake_mapping.up_button)


func _pressed(id: int, button: int) -> bool:
	return id >= 0 and button >= 0 and Input.is_joy_button_pressed(id, button as JoyButton)


func _wheel_pedal(axis: int, invert: bool) -> float:
	return _pedal(wheel_device, axis, invert, wheel_mapping.deadzone)


func _pedal(id: int, axis: int, invert: bool, deadzone: float) -> float:
	if id < 0 or axis < 0:
		return 0.0
	var raw := Input.get_joy_axis(id, axis as JoyAxis)
	# an axis without data reads 0, the middle, which would look like half pressed,
	# so only trust it once it has been away from the middle
	var key := Vector2i(id, axis)
	if absf(raw) > 0.1:
		_moved[key] = true
	if not _moved.has(key):
		return 0.0
	if invert:
		raw = -raw
	return _cut_deadzone((1.0 - raw) / 2.0, deadzone)  # +1 released -> 0, -1 floored -> 1


## 0 inside the deadzone, then smoothly up to 1 instead of jumping to the deadzone value.
func _cut_deadzone(value: float, deadzone: float) -> float:
	return clampf((value - deadzone) / (1.0 - deadzone), 0.0, 1.0)
