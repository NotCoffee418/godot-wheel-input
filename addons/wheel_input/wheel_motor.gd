extends Node
## WheelInput.motor: force feedback for the steering wheel.
##     WheelInput.motor.friction = 0.4          heavier steering, stays until changed
##     WheelInput.motor.turn_to(0.0, 2.0)       turn to the middle in 2 seconds, then let go
##     WheelInput.motor.stop()                  let go of everything right away
## Lets go by itself when the game is paused, tabbed out or frozen, and when another program takes the
## motor. After that friction, damping and centering fade back in, but a turn stays cancelled.
## Does nothing without the native library or a force feedback wheel, see available().

## arrived is false when it was cancelled, or when someone held the wheel.
signal turn_finished(arrived: bool)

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
const STATE_READY := 1
const STATE_ACTIVE := 2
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
## The most force everything together may use, 0 .. 1 of what the wheel can do.
var max_strength := 0.3:
	set(value):
		max_strength = clampf(value, 0.0, 1.0)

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
		return STATUS[_state()]
	if ClassDB.class_exists(&"WheelMotorDriver"):
		return STATUS[0]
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
	if not available() or not _driver.call(&"has_position") or get_tree().paused or not _focused:
		return false
	_turn_from = wheel_position()
	_turn_target = clampf(target, -0.95, 0.95)  # stay away from the end stops
	_turn_seconds = maxf(maxf(seconds, 0.1), absf(_turn_target - _turn_from) / MAX_TURN_SPEED)
	_turn_time = 0.0
	_behind_time = 0.0
	_turning = true
	return true


## Cancels a turn, sets friction, damping and centering to 0, and lets go of the wheel right away.
func stop() -> void:
	friction = 0.0
	damping = 0.0
	centering = 0.0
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
	if ids != Vector2i.ZERO and ClassDB.class_exists(&"WheelMotorDriver"):
		_driver = ClassDB.instantiate(&"WheelMotorDriver")
		_driver.call(&"open", ids.x, ids.y, DisplayServer.window_get_native_handle(DisplayServer.WINDOW_HANDLE))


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
		_let_go()
	elif what == NOTIFICATION_APPLICATION_FOCUS_IN:
		_focused = true


func _process(delta: float) -> void:
	if not _driver:
		return
	if get_tree().paused or not _focused:
		_let_go()
		return
	if _turning:
		_update_turn(delta)
	if _turning:
		# a bit of damping against overshoot, and no friction to fight against
		_feed(_turn_center(), 1.0, 0.2, 0.0, 4.0)
	else:
		_feed(0.0, centering, damping, friction, 0.0)


func _feed(center: float, spring: float, damper: float, rub: float, stiffness: float) -> void:
	_driver.call(&"feed", -center if _inverted else center, spring, damper, rub, stiffness, max_strength)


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
