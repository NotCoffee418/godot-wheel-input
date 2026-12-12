extends Control
## Shows everything the wheel, pedals, shifter and handbrake send, and tries out the motor.
## Open wheel_panel.tscn and press F6. The motor is off until "Motor on" is ticked.
## Escape or space lets go of the wheel.

var _wheel: Node  # the WheelInput autoload
var _bars: Dictionary[String, ProgressBar] = {}
var _labels: Dictionary[String, Label] = {}
var _sliders: Dictionary[String, HSlider] = {}
var _motor_on: CheckButton
var _old_strength := 0.0


func _ready() -> void:
	_wheel = get_node_or_null("/root/WheelInput")
	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for side: String in ["left", "top", "right", "bottom"]:
		margin.add_theme_constant_override("margin_" + side, 16)
	add_child(margin)
	var columns := HBoxContainer.new()
	columns.add_theme_constant_override("separation", 48)
	margin.add_child(columns)
	if not _wheel:
		_add_label(columns, "Turn on the Wheel Input plugin in Project Settings > Plugins first.")
		set_process(false)
		return
	_build_readings(_add_column(columns, "Readings"))
	_build_motor(_add_column(columns, "Motor"))
	_old_strength = _wheel.motor.max_strength
	_sliders["strength"].value = _old_strength
	_wheel.motor.turn_finished.connect(_on_turn_finished)
	_keep_wheel_out(self)


func _exit_tree() -> void:
	if _wheel:
		_wheel.motor.stop()
		_wheel.motor.max_strength = _old_strength


# Godot's menu actions also listen to the wheel and pedals. Without this, steering would move the
# motor sliders.
func _keep_wheel_out(node: Node) -> void:
	if node is Control:
		(node as Control).focus_mode = Control.FOCUS_NONE
	for child in node.get_children():
		_keep_wheel_out(child)


func _build_readings(box: VBoxContainer) -> void:
	for key: String in ["wheel", "shifter", "handbrake"]:
		_labels[key] = _add_label(box, "")
	box.add_child(HSeparator.new())
	_add_bar(box, "Steering", -1.0)
	for key: String in ["Throttle", "Brake", "Clutch", "Handbrake"]:
		_add_bar(box, key, 0.0)
	_labels["gear"] = _add_label(box, "")
	_labels["gear"].add_theme_font_size_override("font_size", 40)


func _build_motor(box: VBoxContainer) -> void:
	var stop := _add_button(box, "STOP  (Escape or space)", _stop)
	stop.custom_minimum_size.y = 52
	stop.modulate = Color(1.0, 0.45, 0.4)
	_labels["status"] = _add_label(box, "")
	_labels["status"].autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_motor_on = CheckButton.new()
	_motor_on.text = "Motor on"
	_motor_on.toggled.connect(_on_motor_toggled)
	box.add_child(_motor_on)
	_add_bar(box, "Force now", 0.0)
	_add_slider(box, "strength", "Strongest force allowed", 0.0, 1.0)
	box.add_child(HSeparator.new())
	_add_slider(box, "friction", "Friction", 0.0, 1.0)
	_add_slider(box, "damping", "Damping (more when fast)", 0.0, 1.0)
	_add_slider(box, "centering", "Centering", 0.0, 1.0)
	_add_slider(box, "centering_stiffness", "Centering stiffness", 0.0, 4.0)
	_add_slider(box, "center", "Center to (left .. right)", -0.9, 0.9)
	_add_slider(box, "vibration", "Vibration", 0.0, 1.0)
	_add_slider(box, "vibration_hz", "Vibrations per second", 10.0, 100.0)
	_sliders["vibration_hz"].value = 30.0
	_add_slider(box, "vibration2", "Vibration 2", 0.0, 1.0)
	_add_slider(box, "vibration2_hz", "Vibrations 2 per second", 10.0, 100.0)
	_sliders["vibration2_hz"].value = 30.0
	box.add_child(HSeparator.new())
	_add_slider(box, "target", "Turn to (left .. right)", -0.9, 0.9)
	_add_slider(box, "seconds", "Seconds", 0.5, 5.0)
	_sliders["seconds"].value = 2.0
	var row := HBoxContainer.new()
	box.add_child(row)
	_add_button(row, "Turn there", func() -> void: _turn(_sliders["target"].value))
	_add_button(row, "Turn to the middle", func() -> void: _turn(0.0))
	_labels["turn"] = _add_label(box, "")


func _process(_delta: float) -> void:
	for key: String in ["wheel", "shifter", "handbrake"]:
		var id: int = _wheel.get(key + "_device")
		_labels[key].text = "%s: %s" % [key.capitalize(), Input.get_joy_name(id) if id >= 0 else "not found"]
	_bars["Steering"].value = Input.get_axis("steer_left", "steer_right")
	for key: String in ["Throttle", "Brake", "Clutch", "Handbrake"]:
		_bars[key].value = Input.get_action_strength(key.to_lower())
	_labels["gear"].text = "Gear %s%s" % [_wheel.gear_text(), "     Handbrake UP" if _wheel.handbrake_up() else ""]

	var motor: Node = _wheel.motor
	_motor_on.disabled = not motor.available()
	if _motor_on.disabled and _motor_on.button_pressed:
		_stop()
	_labels["status"].text = "Motor: %s\nWheel position from the motor: %.2f" % [motor.status(), motor.wheel_position()]
	_bars["Force now"].value = motor.force()
	if _motor_on.button_pressed:
		motor.max_strength = _sliders["strength"].value
		motor.friction = _sliders["friction"].value
		motor.damping = _sliders["damping"].value
		motor.centering = _sliders["centering"].value
		motor.centering_stiffness = _sliders["centering_stiffness"].value
		motor.center = _sliders["center"].value
		motor.vibration = _sliders["vibration"].value
		motor.vibration_hz = _sliders["vibration_hz"].value
		motor.vibration2 = _sliders["vibration2"].value
		motor.vibration2_hz = _sliders["vibration2_hz"].value


func _is_stop_key(event: InputEvent) -> bool:
	return event is InputEventKey and event.is_pressed() and (event as InputEventKey).keycode in [KEY_ESCAPE, KEY_SPACE]


func _unhandled_key_input(event: InputEvent) -> void:
	if _wheel and _is_stop_key(event):
		_stop()


func _stop() -> void:
	_motor_on.set_pressed_no_signal(false)
	_wheel.motor.stop()


func _on_motor_toggled(on: bool) -> void:
	if not on:
		_stop()


func _turn(target: float) -> void:
	if not _motor_on.button_pressed:
		_labels["turn"].text = "Tick \"Motor on\" first."
	elif _wheel.motor.turn_to(target, _sliders["seconds"].value):
		_labels["turn"].text = "Turning to %.2f. Hold the wheel to cancel." % target
	else:
		_labels["turn"].text = "Can't turn: " + _wheel.motor.status()


func _on_turn_finished(arrived: bool) -> void:
	_labels["turn"].text = "%s at %.2f" % ["Arrived" if arrived else "Cancelled", _wheel.motor.wheel_position()]


func _add_column(parent: Control, title: String) -> VBoxContainer:
	var box := VBoxContainer.new()
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.add_theme_constant_override("separation", 2)
	parent.add_child(box)
	_add_label(box, title).add_theme_font_size_override("font_size", 26)
	return box


func _add_label(parent: Control, text: String) -> Label:
	var label := Label.new()
	label.text = text
	parent.add_child(label)
	return label


func _add_bar(parent: Control, title: String, from: float) -> void:
	_add_label(parent, title)
	var bar := ProgressBar.new()
	bar.min_value = from
	bar.max_value = 1.0
	bar.step = 0.001
	bar.show_percentage = false
	bar.custom_minimum_size.y = 18
	parent.add_child(bar)
	_bars[title] = bar


func _add_slider(parent: Control, key: String, title: String, from: float, to: float) -> void:
	var row := HBoxContainer.new()
	parent.add_child(row)
	var label := _add_label(row, "")
	label.custom_minimum_size.x = 280
	var slider := HSlider.new()
	slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	slider.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	slider.min_value = from
	slider.max_value = to
	slider.step = 0.01
	slider.value_changed.connect(func(value: float) -> void: label.text = "%s: %.2f" % [title, value])
	slider.value = maxf(from, 0.0)
	label.text = "%s: %.2f" % [title, slider.value]
	row.add_child(slider)
	_sliders[key] = slider


func _add_button(parent: Control, text: String, pressed: Callable) -> Button:
	var button := Button.new()
	button.text = text
	button.pressed.connect(pressed)
	parent.add_child(button)
	return button
