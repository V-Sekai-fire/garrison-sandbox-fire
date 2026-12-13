extends RefCounted
## Port of the client's web/terrain.js (crates/common/src/terrain.rs): only for
## drawing and sensible clicks; the server decides what is legal.
const WORLD := 10000.0
const SHORE_WIDTH := 500.0
const OFFSHORE_X := 4500.0
const TOWN_COUNT := 10
const CELL := 25.0
const PIER_CELLS := 8
const DOCK_CELLS := 3
const DOCK_DY := 40.0
const BUILDING_INLAND := 60.0

static func coast_x(y: float) -> float:
	return 1000.0 + 120.0 * sin(TAU * y / 2500.0) + 60.0 * sin(TAU * y / 900.0)
static func town_y(i: int) -> float:
	return 500.0 + 1000.0 * i
static func nearest_town(y: float) -> int:
	return clampi(roundi((y - 500.0) / 1000.0), 0, TOWN_COUNT - 1)
static func building_pos(i: int) -> Vector2:
	return Vector2(coast_x(town_y(i)) - BUILDING_INLAND, town_y(i))
static func coast_strip(y: float, cells: int) -> Rect2:
	var y0: float = floor(y / CELL) * CELL
	var x0: float = floor(coast_x(y0 + CELL / 2.0) / CELL) * CELL
	return Rect2(x0, y0, cells * CELL, CELL)
static func on_dock(x: float, y: float) -> bool:
	return coast_strip(town_y(nearest_town(y - DOCK_DY)) + DOCK_DY, DOCK_CELLS).has_point(Vector2(x, y))
static func on_pier(x: float, y: float) -> bool:
	var k := roundi((y - 250.0) / 500.0)
	if k < 0: return false
	var py := 250.0 + 500.0 * k
	if py > WORLD: return false
	return coast_strip(py, PIER_CELLS).has_point(Vector2(x, y))
static func is_land(x: float, y: float) -> bool:
	return x < coast_x(y)
static func zone_at(x: float, y: float) -> int:
	if x < coast_x(y) + SHORE_WIDTH: return 0
	if x < OFFSHORE_X: return 1
	return 2
static func is_open_water(x: float, y: float) -> bool:
	return not is_land(x, y) and not on_pier(x, y) and not on_dock(x, y)
