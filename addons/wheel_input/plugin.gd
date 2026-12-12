@tool
extends EditorPlugin
## Adds the WheelInput autoload, the input actions and the project settings.

const PATH := "res://addons/wheel_input/wheel_input.gd"
const WheelInputScript := preload(PATH)
const AUTOLOAD := "WheelInput"


func _enable_plugin() -> void:
	add_autoload_singleton(AUTOLOAD, PATH)
	for action: StringName in WheelInputScript.ACTIONS:
		var key := "input/" + action
		if not ProjectSettings.has_setting(key):
			ProjectSettings.set_setting(key, {"deadzone": 0.2, "events": []})
	ProjectSettings.save()


func _disable_plugin() -> void:
	remove_autoload_singleton(AUTOLOAD)
	# keep the actions that got keys bound to them
	for action: StringName in WheelInputScript.ACTIONS:
		var key := "input/" + action
		if not ProjectSettings.has_setting(key):
			continue
		var setting: Dictionary = ProjectSettings.get_setting(key)
		var events: Array = setting["events"]
		if events.is_empty():
			ProjectSettings.set_setting(key, null)
	ProjectSettings.save()


func _enter_tree() -> void:
	for key: String in WheelInputScript.SETTINGS:
		var default: Variant = WheelInputScript.SETTINGS[key]
		if not ProjectSettings.has_setting(key):
			ProjectSettings.set_setting(key, default)
		ProjectSettings.set_initial_value(key, default)
		ProjectSettings.set_as_basic(key, true)
		if default is String:
			ProjectSettings.add_property_info({
				"name": key, "type": TYPE_STRING, "hint": PROPERTY_HINT_FILE, "hint_string": "*.tres"})
		elif default is float:
			ProjectSettings.add_property_info({
				"name": key, "type": TYPE_FLOAT, "hint": PROPERTY_HINT_RANGE, "hint_string": "0,1,0.05"})
