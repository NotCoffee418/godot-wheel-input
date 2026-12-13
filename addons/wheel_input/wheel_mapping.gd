class_name WheelMapping
extends Resource
## Which axis does what on a steering wheel. Save one .tres file per wheel.
## New mappings start with the Thrustmaster T300 axes.

## Part of the joypad name to look for. Godot prints the names when debug print is on.
## Leave empty to accept any joypad, only useful if just one is connected.
@export var device_name := ""
## Steering values smaller than this count as 0. Best kept at 0: on a 1080 degree wheel, 0.01 is already
## more than 5 degrees to each side without steering.
@export_range(0.0, 0.1, 0.001) var steer_deadzone := 0.0
## Pedal values smaller than this count as 0.
@export_range(0.0, 0.5, 0.01) var deadzone := 0.02

@export_group("Axes")
@export_range(0, 9) var steer_axis := 0
@export_range(0, 9) var gas_axis := 2
@export_range(0, 9) var brake_axis := 1
## -1 = the pedals have no clutch.
@export_range(-1, 9) var clutch_axis := 3

@export_group("Invert")  # all off is correct for the T300
## Turn on if steering goes the wrong way.
@export var invert_steer := false
## Turn on if the gas reads 1 when released.
@export var invert_gas := false
## Turn on if the brake reads 1 when released.
@export var invert_brake := false
## Turn on if the clutch reads 1 when released.
@export var invert_clutch := false
