extends Node2D
## A small car to drive around with, as an example of how a game uses the Wheel Input addon.
## Also works with the keyboard, the keys are bound in Project Settings > Input Map.
## Everything is in meters and seconds, the camera is just zoomed in a lot.

## The top speed per gear. Lower gears pull harder.
const TOP_SPEEDS: Dictionary[int, float] = {
	-1: -10.0, 1: 12.0, 2: 19.0, 3: 26.0, 4: 33.0, 5: 40.0, 6: 47.0, 7: 54.0,
}
const POWER := 80.0
const BRAKE_POWER := 12.0
const GRIP := 14.0
const MAX_STEER := 0.6  # how far the front wheels turn, in radians
const WHEELBASE := 2.6
const ROAD_WIDTH := 12.0
const TEST_PANEL := preload("res://addons/wheel_input/panel/wheel_panel.tscn")

var _velocity := Vector2.ZERO
var _gear := 1
var _road := Curve2D.new()
var _feedback_on := true
var _panel: Control  # the open test panel, or null

@onready var _car: Node2D = $Car
@onready var _front_wheels: Array[Node2D] = [$Car/FrontLeft, $Car/FrontRight]
@onready var _info: Label = $Hud/Info
@onready var _panel_background: ColorRect = $Hud/PanelBackground


func _ready() -> void:
	# the signal only comes from a real shifter, see _read_gear_keys() for the keyboard
	WheelInput.gear_changed.connect(_on_gear_changed)
	if WheelInput.shifter_device >= 0:
		_gear = WheelInput.gear()
	_build_road()
	_car.position = _road.sample_baked(0.0)
	_car.rotation = Vector2.UP.angle_to(_road.sample_baked(1.0) - _road.sample_baked(0.0))


func _exit_tree() -> void:
	WheelInput.motor.stop()  # everything stays on until it is changed


func _on_gear_changed(gear: int) -> void:
	_gear = gear


func _physics_process(delta: float) -> void:
	# these are normal input actions, so it doesn't matter if they come from a wheel or a keyboard
	var steer := Input.get_axis("steer_left", "steer_right")
	var throttle := Input.get_action_strength("throttle")
	var brake := Input.get_action_strength("brake")
	var clutch := Input.get_action_strength("clutch")
	var handbrake := Input.get_action_strength("handbrake")
	_read_gear_keys()

	var on_road := _road.get_closest_point(_car.position).distance_to(_car.position) < ROAD_WIDTH / 2.0
	var ahead := -_car.transform.y
	var right := _car.transform.x
	var speed := _velocity.dot(ahead)  # negative when going backwards
	var slide := _velocity.dot(right)

	if _gear != 0:
		var top_speed := TOP_SPEEDS[_gear]
		speed = move_toward(speed, top_speed, POWER / absf(top_speed) * throttle * (1.0 - clutch) * delta)
	var drag := 0.5 if on_road else 3.0
	speed = move_toward(speed, 0.0, (drag + brake * BRAKE_POWER + handbrake * 5.0) * delta)
	var grip := GRIP if on_road else GRIP * 0.5
	slide = move_toward(slide, 0.0, lerpf(grip, 3.0, handbrake) * delta)
	_velocity = ahead * speed + right * slide

	var wheel_angle := steer * MAX_STEER / (1.0 + absf(speed) / 12.0)  # turns less at high speed
	_car.position += _velocity * delta
	_car.rotation += speed / WHEELBASE * tan(wheel_angle) * delta
	for wheel in _front_wheels:
		wheel.rotation = steer * MAX_STEER

	if _feedback_on:
		_update_motor(speed, slide, throttle, handbrake, on_road)
	_update_info(speed)


## All of this is the choice of this demo. The addon does nothing with the motor by itself, so another game
## can use other effects, or none.
func _update_motor(speed: float, slide: float, throttle: float, handbrake: float, on_road: bool) -> void:
	# no need to check if there is a wheel, without one this does nothing
	var motor := WheelInput.motor
	var fast := minf(absf(speed) / 25.0, 1.0)
	motor.friction = lerpf(0.3, 0.05, fast)  # heavy when parked
	motor.damping = 0.1 if on_road else 0.4  # slow and heavy on grass
	motor.centering = fast * lerpf(0.6, 0.1, handbrake)  # goes light in a slide
	# in a slide the front wheels want to point where the car is going, so it helps to steer against it
	motor.center = clampf(atan2(slide, speed) / MAX_STEER, -0.5, 0.5) if speed > 3.0 else 0.0

	# the engine, faster with more revs and stronger with more throttle
	var revs := clampf(speed / TOP_SPEEDS[_gear], 0.0, 1.0) if _gear != 0 else throttle
	motor.vibration = lerpf(0.04, 0.12, throttle)
	motor.vibration_hz = lerpf(12.0, 32.0, revs)
	# on top of that: bumps in the grass, or the tires in a slide
	if on_road:
		motor.vibration2 = clampf(absf(slide) / 10.0, 0.0, 0.3)
		motor.vibration2_hz = 40.0
	else:
		motor.vibration2 = 0.4 * fast
		motor.vibration2_hz = lerpf(10.0, 25.0, fast)


func _read_gear_keys() -> void:
	for gear: int in WheelInput.GEAR_ACTIONS:
		if Input.is_action_just_pressed(WheelInput.GEAR_ACTIONS[gear]):
			_gear = gear


func _unhandled_key_input(event: InputEvent) -> void:
	if not event.is_pressed() or event.is_echo():
		return
	match (event as InputEventKey).physical_keycode:
		KEY_F:
			_feedback_on = not _feedback_on
			if not _feedback_on:
				WheelInput.motor.stop()
		KEY_P:
			_toggle_panel()
		KEY_BACKSPACE:
			get_tree().reload_current_scene()


## The addon's own panel, to check the hardware and try out the motor.
func _toggle_panel() -> void:
	if _panel:
		_panel.queue_free()
		_panel = null
	else:
		WheelInput.motor.stop()
		_panel = TEST_PANEL.instantiate()
		_panel_background.add_child(_panel)
	_panel_background.visible = _panel != null
	set_physics_process(_panel == null)  # the car waits, so it doesn't use the motor at the same time


func _update_info(speed: float) -> void:
	var device := WheelInput.wheel_device
	_info.text = "%d km/h   gear %s\n\nWheel: %s\nForce feedback: %s" % [
		roundi(absf(speed) * 3.6),
		"R" if _gear < 0 else "N" if _gear == 0 else str(_gear),
		Input.get_joy_name(device) if device >= 0 else "not found, use the keyboard",
		WheelInput.motor.status() if _feedback_on else "off",
	]


func _build_road() -> void:
	_road.bake_interval = 1.0
	for i in 121:
		var angle := TAU * i / 120.0
		_road.add_point(Vector2.from_angle(angle) * Vector2(130.0, 90.0) * (1.0 + 0.2 * sin(angle * 3.0)))


func _draw() -> void:
	var random := RandomNumberGenerator.new()
	random.seed = 1
	for i in 3000:  # spots in the grass, to see the car move
		var spot := Vector2(random.randf_range(-250.0, 250.0), random.randf_range(-200.0, 200.0))
		draw_circle(spot, random.randf_range(0.3, 1.2), Color(0.2, 0.36, 0.2))
	var line := _road.get_baked_points()
	line.append(line[1])  # overlap a bit, else there is a gap where the loop closes
	draw_polyline(line, Color(0.85, 0.85, 0.85), ROAD_WIDTH + 0.6)
	draw_polyline(line, Color(0.25, 0.25, 0.28), ROAD_WIDTH)
	for i in range(0, line.size() - 3, 8):
		draw_line(line[i], line[i + 3], Color(0.85, 0.85, 0.85), 0.2)
