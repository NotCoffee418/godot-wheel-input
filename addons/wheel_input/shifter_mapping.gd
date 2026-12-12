class_name ShifterMapping
extends Resource
## Which button is which gear on an H-pattern shifter. Save one .tres file per shifter.
## New mappings start with the Thrustmaster shifter buttons.

## Part of the joypad name to look for.
## Leave empty to accept any joypad, only useful if just one is connected.
@export var device_name := ""

@export_group("Gears")  # -1 = the shifter does not have this gear
@export_range(-1, 127) var gear_1 := 0
@export_range(-1, 127) var gear_2 := 1
@export_range(-1, 127) var gear_3 := 2
@export_range(-1, 127) var gear_4 := 3
@export_range(-1, 127) var gear_5 := 4
@export_range(-1, 127) var gear_6 := 5
@export_range(-1, 127) var gear_7 := 6
@export_range(-1, 127) var reverse := 7


## Gear number -> button. Reverse is gear -1.
func buttons() -> Dictionary[int, int]:
	return {
		-1: reverse,
		1: gear_1,
		2: gear_2,
		3: gear_3,
		4: gear_4,
		5: gear_5,
		6: gear_6,
		7: gear_7,
	}
