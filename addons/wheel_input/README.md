# Wheel Input

Godot 4 addon that turns a steering wheel, pedals, H-pattern shifter and handbrake into normal input actions,
and controls the wheel's motor (force feedback).

Works out of the box with the Thrustmaster T300, the Thrustmaster H-pattern shifter and the TSS Handbrake.
Other hardware needs a [mapping file](#other-hardware).

| | Windows | Linux, Mac |
|---|---|---|
| Wheel, pedals, shifter, handbrake | yes | untested, probably needs its own mapping files |
| Force feedback | yes, 64-bit | no |

Made for Godot 4.8. It may work from 4.4 on, but that is untested.

## Install

1. Download `wheel_input_....zip` from the [releases](https://github.com/NotCoffee418/godot-wheel-input/releases).
2. Copy its `addons` folder into your project folder. If your project already has an `addons` folder, merge them.

The files have to end up in `addons/wheel_input` in your project, the addon doesn't work from another folder.

Then in Godot:

1. Project > Reload Current Project.
2. Turn on **Wheel Input** in Project Settings > Plugins. This adds the `WheelInput` autoload and the input actions.
3. Open `addons/wheel_input/panel/wheel_panel.tscn` and press F6. This test panel shows if everything is read correctly,
   and can try out the motor.

There is nothing to build, the releases include the library for the motor. A clone of this repo does not, see
[Building the library](#building-the-library).

## Demo

A small car to drive around with, using the pedals, gears, handbrake and force feedback. It also works with a keyboard.

Clone [this repo](https://github.com/NotCoffee418/godot-wheel-input), [build the library](#building-the-library) if you
want force feedback, then open the folder in Godot and press F5. P opens the test panel. The code in `demo/demo.gd` is a
short example of how to use the addon in a game. The ZIP from [Install](#install) has only the addon.

## Reading the inputs

Use the input actions like any other action:

```gdscript
func _physics_process(_delta: float) -> void:
	var steer := Input.get_axis("steer_left", "steer_right")     # -1 full left .. 1 full right
	var throttle := Input.get_action_strength("throttle")        # 0 released .. 1 floored
	var brake := Input.get_action_strength("brake")
	if Input.is_action_just_pressed("handbrake_up"):
		print("lever pushed up")
```

| Action | Value |
|---|---|
| `steer_left`, `steer_right` | 0 .. 1 |
| `throttle`, `brake`, `clutch`, `handbrake` | 0 .. 1 |
| `handbrake_up` | pressed while the lever is pushed up |
| `gear_1` .. `gear_7`, `gear_reverse` | pressed while in that gear |

Add keys or gamepad buttons to these actions in Project Settings > Input Map, then the game works without a wheel too.
They are real input events, so `event.is_action_pressed("gear_1")` in `_input(event)` also works.

For gears, the signal is usually easier:

```gdscript
func _ready() -> void:
	WheelInput.gear_changed.connect(_on_gear_changed)

func _on_gear_changed(gear: int) -> void:
	print(gear)  # -1 reverse, 0 neutral, 1 .. 7
```

The shifter is in neutral for a moment on every shift, so the signal also fires with 0 in between.

These read only the hardware and ignore keys and gamepads:

| `WheelInput.` | |
|---|---|
| `steer()` | -1 .. 1 |
| `throttle()`, `brake()`, `clutch()`, `handbrake()` | 0 .. 1 |
| `handbrake_up()` | true while the lever is pushed up |
| `gear()` | -1 reverse, 0 neutral, 1 .. 7 |
| `gear_text()` | `"R"`, `"N"` or the number, for a dashboard |
| `wheel_device`, `shifter_device`, `handbrake_device` | Godot's joypad number, -1 = not found |

## Force feedback

```gdscript
WheelInput.motor.friction = 0.2
WheelInput.motor.centering = 0.15
WheelInput.motor.turn_to(0.0, 2.0)
```

Everything is off until your game sets it. The addon gives you the effects, what to feel and when is up to you.

| `WheelInput.motor.` | |
|---|---|
| `friction` | 0 .. 1, the same resistance at any speed |
| `damping` | 0 .. 1, more resistance when turning faster |
| `centering` | 0 .. 1, pull towards `center` |
| `centering_stiffness` | 0 .. 4, how much harder `centering` pulls close to its center |
| `center` | -1 .. 1, where `centering` pulls to. 0 is the middle |
| `vibration` | 0 .. 1, how hard the wheel vibrates |
| `vibration_hz` | 10 .. 100, how many times per second |
| `vibration2`, `vibration2_hz` | a second vibration at the same time, like a skid or kerb on top of the engine |
| `max_strength` | 0 .. 1, the most force everything together may use. Starts at the project setting |
| `needs_focus` | true by default, false keeps the motor on while another window is active. For [VR](#vr) |
| `turn_to(target, seconds)` | turns the wheel to -1 .. 1, then lets go. Returns false if it can't start |
| `turn_finished(arrived)` | signal, `arrived` is false if the turn was cancelled |
| `is_turning()` | true during `turn_to()` |
| `stop()` | cancels a turn, sets all effects to 0, and lets go right away |
| `available()` | true if there is a wheel with a motor |
| `status()` | what the motor is doing, as text |
| `force()` | the most force the motor can give right now |
| `wheel_position()` | -1 .. 1, read by the motor library instead of Godot |

The effects stay on until you change them. They are off during a `turn_to()`. Together they never use more than
`max_strength`: when they ask for more, they are all scaled down.
`centering` by itself is weak close to its center. `centering_stiffness` fixes that, but use some `damping` with it,
otherwise the wheel can wobble.
Without a wheel or on another system than Windows, all of this does nothing, so you don't have to check for it.

For example an engine you can feel, and a wheel that pulls against a slide:

```gdscript
func _physics_process(_delta: float) -> void:
	WheelInput.motor.vibration = lerpf(0.03, 0.12, engine_load)
	WheelInput.motor.vibration_hz = lerpf(12.0, 32.0, rpm / max_rpm)  # 70 feels like an electric toothbrush
	WheelInput.motor.centering = 0.5
	WheelInput.motor.center = slide_angle / max_steer_angle
```

`demo/demo.gd` in this repo does this for a whole car.

### VR

With a headset on, the driver can't see which window is active on the PC. Without this, a popup or a click on another
program turns the force feedback off until someone clicks the game again:

```gdscript
WheelInput.motor.needs_focus = false
```

Also turn off "Ignore Joypad on Unfocused Application" in Project Settings, otherwise the wheel and pedals stop too.

### Safety

- The wheel is let go when the game is paused, tabbed out, frozen or crashed, and when another program takes the motor.
  After that the effects fade back in, but a turn stays cancelled.
  Only letting go when tabbed out can be turned off, with [`needs_focus`](#vr).
- Holding the wheel cancels a turn.
- Force always fades in, the turning speed is limited, and `max_strength` is 0.3 by default.
- Only resistance, springs and vibration are used, never a force that just pushes.
- `centering` with a `center` other than 0 does turn the wheel by itself if nobody holds it.

Still: keep thumbs out of the spokes, and try new values in the panel with a low strength first.

## Settings

Project Settings > Wheel Input:

| | |
|---|---|
| Wheel / Shifter / Handbrake Mapping | which mapping file to use, empty = no such device |
| Motor Max Strength | the most force feedback the game may use, 0 = none |
| Debug Print | prints the device names at launch, and all values 10x a second |

## Other hardware

A mapping file says which axis or button does what.

1. Turn on Debug Print and run the game. It prints a line like `WheelInput: device 1 is "44F B66E"` per device.
2. Duplicate the closest file from `addons/wheel_input/mappings/` to a folder of your own, outside `addons/wheel_input`.
3. Select it and change it in the inspector. **Device Name** is a part of the printed name.
4. Pick it in Project Settings > Wheel Input.
5. Check it in the panel. If something goes the wrong way, turn on its **Invert** option.

### Remapping in-game

There is no remap menu included, but mappings can be changed while running:

```gdscript
const SAVED := "user://wheel_mapping.tres"

func _ready() -> void:
	if FileAccess.file_exists(SAVED):
		WheelInput.wheel_mapping = load(SAVED)

func set_gas_axis(axis: int) -> void:
	var mapping: WheelMapping = WheelInput.wheel_mapping.duplicate()
	mapping.gas_axis = axis
	WheelInput.wheel_mapping = mapping
	ResourceSaver.save(mapping, SAVED)
```

`shifter_mapping` and `handbrake_mapping` work the same way.

## Problems

- **Steering stays 0.00 after launch:** another program already has the wheel, often the open Godot editor.
  Turn the wheel a bit.
- **A pedal or the handbrake reads 0 until it's used once:** on purpose, Godot doesn't know its real position before that.
- **Everything reads 0 while tabbed out:** turn off "Ignore Joypad on Unfocused Application" in Project Settings.
  The motor also lets go while tabbed out, unless [`needs_focus`](#vr) is false.
- **The motor is greyed out in the panel:** the text above it says why. "The native library is not loaded" usually goes
  away with Project > Reload Current Project. If `wheel_motor.dll` is missing, see
  [Building the library](#building-the-library).
- **Another program is using the motor:** close other games that use the wheel. It tries again every second.
- **Menus react to the wheel and pedals:** Godot's own `ui_*` actions listen to every joypad. Remove the joypad events
  from them in the Input Map.
- **TSS Handbrake:** with its switch on handbrake, down is precise and up does nothing. On sequential both are on/off.

## Building the library

Only needed if you cloned this repo, or changed something in `addons/wheel_input/native/src`. Without the library
everything works except force feedback, and Godot prints a few errors about it at launch.

Close Godot and run `addons/wheel_input/native/build.bat`, which needs Visual Studio with C++. It puts `wheel_motor.dll`
in `addons/wheel_input/bin`. No Visual Studio? Copy that file from the ZIP of a
[release](https://github.com/NotCoffee418/godot-wheel-input/releases).

`build.bat test` tests the motor code on a simulated wheel. A connected T300 is only read, never moved.

## Releasing a new version

Push a tag that starts with `v`, like `v1.0` or `v0.1-alpha`. GitHub then builds the library and makes a release with the
ZIP, with that version in its `plugin.cfg`. Versions with a `-`, alpha, beta or rc in the name are marked as pre-release.

## AI use

The code, documentation and demo were made with help from Claude (Anthropic), and tested on real hardware.

## License

[MIT](LICENSE)
