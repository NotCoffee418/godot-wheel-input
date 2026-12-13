extends Node
## WheelInput.motor: force feedback for the steering wheel.
##     WheelInput.motor.friction = 0.4          heavier steering, stays until changed
##     WheelInput.motor.turn_to(0.0, 2.0)       turn to the middle in 2 seconds, then let go
##     WheelInput.motor.stop()                  let go of everything right away
## Nothing happens until the game asks for it, so what to feel and when is up to the game.
## Lets go by itself when the game is paused, tabbed out (see needs_focus) or frozen, and when another
## program takes the motor. After that everything fades back in, but a turn stays cancelled.
## Does nothing without the native library or a force feedback wheel, see available().

## arrived is false when it was cancelled, or when someone held the wheel.
signal turn_finished(arrived: bool)

const MAX_CENTER := 0.95  # stay away from the end stops
const MAX_TURN_SPEED := 0.4  # per second, 1 is from the middle to full lock
const MAX_BEHIND := 0.15  # how far the wheel may stay behind a turn before it gives up
const MAX_BEHIND_SECONDS := 0.4
const ARRIVED := 0.02
# in the order of the states in the native library
const STATUS: Array[String] = [
	"no wheel connected", "ready", "active", "let go, the game is not the active window",
	"let go, the game was frozen", "let go, another program is using the motor", "wheel not found",
	"this wheel has no force feedback", "could not open the wheel",
]
const STATUS_PAUSED := "let go, the game is paused"
const STATE_READY := 1
const STATE_ACTIVE := 2
const STATE_NOT_FOCUSED := 3
const STATE_TAKEN := 5
const LIBRARY := "res://addons/wheel_input/bin/wheel_motor.dll"

## Constant resistance while turning, 0 .. 1.
var friction := 0.0:
	set(value):
		friction = clampf(value, 0.0, 1.0)
## Resistance that grows with the turning speed, 0 .. 1.
var damping := 0.0:
	set(value):
		damping = clampf(value, 0.0, 1.0)
## Pull towards the middle, 0 .. 1.
var centering := 0.0:
	set(value):
		centering = clampf(value, 0.0, 1.0)
## How much harder centering pulls close to its center, where it is weak by itself, 0 .. 4.
## Use some damping with it, otherwise the wheel can wobble around the center.
var centering_stiffness := 0.0:
	set(value):
		centering_stiffness = clampf(value, 0.0, 4.0)
## Where centering pulls to, -1 full left .. 1 full right. 0 is the middle.
var center := 0.0:
	set(value):
		center = clampf(value, -MAX_CENTER, MAX_CENTER)
## How hard the wheel vibrates, 0 .. 1. For an engine, kerbs, gravel and so on.
var vibration := 0.0:
	set(value):
		vibration = clampf(value, 0.0, 1.0)
## How many times per second it vibrates, 10 .. 100.
var vibration_hz := 30.0:
	set(value):
		vibration_hz = clampf(value, 10.0, 100.0)
## A second vibration at the same time, so a skid or kerb can be felt on top of the engine.
var vibration2 := 0.0:
	set(value):
		vibration2 = clampf(value, 0.0, 1.0)
var vibration2_hz := 30.0:
	set(value):
		vibration2_hz = clampf(value, 10.0, 100.0)
## The most force everything together may use, 0 .. 1 of what the wheel can do.
var max_strength := 0.3:
	set(value):
		max_strength = clampf(value, 0.0, 1.0)
## Let go while another window is active. Turn this off for VR, where the driver can't see which window
## is active. Everything else that lets go of the wheel keeps working.
var needs_focus := true:
	set(value):
		needs_focus = value
		if _driver:
			_driver.call(&"set_needs_focus", needs_focus)
		if _is_tabbed_out():
			_let_go()

var _driver: Object  # WheelMotorDriver from the native library
var _wheel_ids := Vector2i.ZERO  # (vendor, product) that is open
var _inverted := false
var _focused := true
var _turning := false
var _turn_from := 0.0
var _turn_target := 0.0
var _turn_seconds := 0.0
var _turn_time := 0.0
var _behind_time := 0.0


## True when there is a wheel with a motor. It can still be let go at the moment, see status().
func available() -> bool:
	return _driver != null and _state() >= STATE_READY and _state() <= STATE_TAKEN


func status() -> String:
	if _driver:
		# the library can't know these, it only sees that the game asks for nothing
		if available() and get_tree().paused:
			return STATUS_PAUSED
		if available() and _is_tabbed_out():
			return STATUS[STATE_NOT_FOCUSED]
		return STATUS[_state()]
	if _library_fits():
		return STATUS[0]
	if ClassDB.class_exists(&"WheelMotorDriver"):
		return "wheel_motor.dll is too old, run addons/wheel_input/native/build.bat and restart Godot"
	if OS.get_name() != "Windows":
		return "only works on Windows"
	# the releases include the library, a clone of the repo does not
	if OS.has_feature("editor") and not FileAccess.file_exists(LIBRARY):
		return "wheel_motor.dll is missing, run addons/wheel_input/native/build.bat and restart Godot"
	return "the native library is not loaded"


## -1 full left .. 1 full right. Read from the wheel itself, so it is also right just after launch.
func wheel_position() -> float:
	if not _driver:
		return 0.0
	var raw: float = _driver.call(&"get_position")
	return -raw if _inverted else raw


## The most force the motor can give at this moment, 0 .. 1.
func force() -> float:
	return _driver.call(&"get_force_limit") if _driver else 0.0


func is_turning() -> bool:
	return _turning


## Turns the wheel to target (-1 .. 1), then lets go. Takes longer than asked if that would be too fast.
## Gives up when someone holds the wheel. Returns false if it can't start.
func turn_to(target: float, seconds := 1.5) -> bool:
	_end_turn(false)
	if not is_finite(target) or not is_finite(seconds) or max_strength <= 0.0:
		return false
	if not available() or not _driver.call(&"has_position") or get_tree().paused or _is_tabbed_out():
		return false
	_turn_from = wheel_position()
	_turn_target = clampf(target, -MAX_CENTER, MAX_CENTER)
	_turn_seconds = maxf(maxf(seconds, 0.1), absf(_turn_target - _turn_from) / MAX_TURN_SPEED)
	_turn_time = 0.0
	_behind_time = 0.0
	_turning = true
	return true


## Cancels a turn, sets friction, damping, centering, center and vibration to 0, and lets go right away.
func stop() -> void:
	friction = 0.0
	damping = 0.0
	centering = 0.0
	center = 0.0
	vibration = 0.0
	vibration2 = 0.0
	_let_go()


## Called by WheelInput when the wheel or its mapping changes. device -1 = no wheel.
func use_wheel(device: int, inverted: bool) -> void:
	if inverted != _inverted:
		_let_go()
		_inverted = inverted
	var ids := Vector2i.ZERO
	if device >= 0:
		var info := Input.get_joy_info(device)
		ids = Vector2i(int(info.get("vendor_id", 0)), int(info.get("product_id", 0)))
	if ids == _wheel_ids:
		return
	_close()
	_wheel_ids = ids
	if ids != Vector2i.ZERO and _library_fits():
		_driver = ClassDB.instantiate(&"WheelMotorDriver")
		_driver.call(&"set_needs_focus", needs_focus)
		_driver.call(&"open", ids.x, ids.y, DisplayServer.window_get_native_handle(DisplayServer.WINDOW_HANDLE))


# after updating a clone of the repo, the library can still be the old one
func _library_fits() -> bool:
	return ClassDB.class_exists(&"WheelMotorDriver") and \
			ClassDB.class_has_method(&"WheelMotorDriver", &"set_needs_focus")


func _is_tabbed_out() -> bool:
	return needs_focus and not _focused


func _state() -> int:
	return _driver.call(&"get_state")


func _close() -> void:
	_end_turn(false)
	_wheel_ids = Vector2i.ZERO
	if _driver:
		_driver.call(&"close")
		_driver = null


func _let_go() -> void:
	_end_turn(false)
	if _driver:
		_driver.call(&"let_go")


func _exit_tree() -> void:
	_close()


func _notification(what: int) -> void:
	if what == NOTIFICATION_APPLICATION_FOCUS_OUT:
		_focused = false
		if needs_focus:
			_let_go()
	elif what == NOTIFICATION_APPLICATION_FOCUS_IN:
		_focused = true


func _process(delta: float) -> void:
	if not _driver:
		return
	if get_tree().paused or _is_tabbed_out():
		_let_go()
		return
	if _turning:
		_update_turn(delta)
	if _turning:
		# a bit of damping against overshoot, and no friction to fight against
		_feed(_turn_center(), 1.0, 0.2, 0.0, 4.0, 0.0, 0.0)
	else:
		_feed(center, centering, damping, friction, centering_stiffness, vibration, vibration2)


func _feed(target: float, spring: float, damper: float, rub: float, stiffness: float, shake: float,
		shake2: float) -> void:
	_driver.call(&"feed", -target if _inverted else target, spring, damper, rub, stiffness, max_strength,
			shake, vibration_hz, shake2, vibration2_hz)


func _turn_center() -> float:
	return lerpf(_turn_from, _turn_target, smoothstep(0.0, 1.0, _turn_time / _turn_seconds))


func _update_turn(delta: float) -> void:
	_turn_time += minf(delta, 0.05)  # so a slow frame can't make it jump
	if _state() > STATE_ACTIVE and _turn_time > 0.2:  # let go for some reason
		_end_turn(false)
		return
	var pos := wheel_position()
	_behind_time = _behind_time + delta if absf(_turn_center() - pos) > MAX_BEHIND else 0.0
	if _behind_time > MAX_BEHIND_SECONDS:
		_end_turn(false)
	elif _turn_time >= _turn_seconds and absf(_turn_target - pos) < ARRIVED:
		_end_turn(true)
	elif _turn_time > _turn_seconds + 1.5:
		_end_turn(false)


func _end_turn(arrived: bool) -> void:
	if _turning:
		_turning = false
		turn_finished.emit(arrived)
