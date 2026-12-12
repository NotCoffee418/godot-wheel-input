class_name HandbrakeMapping
extends Resource
## Which axis and buttons are the handbrake. Save one .tres file per handbrake.
## New mappings start with the Thrustmaster TSS values, for both positions of its switch:
## on handbrake it sends the axis, on sequential it sends the up and down buttons.

## Part of the joypad name to look for.
## Leave empty to accept any joypad, only useful if just one is connected.
@export var device_name := ""
## Values smaller than this count as 0.
@export_range(0.0, 0.5, 0.01) var deadzone := 0.02

@export_group("Axis")  # -1 = the handbrake does not have this
@export_range(-1, 9) var axis := 1
## Turn on if it reads 1 when released.
@export var invert := false

@export_group("Buttons")  # -1 = the handbrake does not have this
## Fully on while held.
@export_range(-1, 127) var down_button := 1
@export_range(-1, 127) var up_button := 0
