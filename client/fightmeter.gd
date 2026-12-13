extends Control
## The fight meter: the fish, your bar (hold to raise it), and progress.
var sim: RefCounted = null
func _draw() -> void:
	if sim == null: return
	var w := 46.0
	var hgt := 300.0
	var o := Vector2(size.x - 120.0, (size.y - hgt) / 2.0)
	draw_rect(Rect2(o, Vector2(w, hgt)), Color(0.05, 0.12, 0.22, 0.85))
	var bar_y: float = o.y + hgt * (1.0 - sim.bar - sim.h)
	draw_rect(Rect2(Vector2(o.x + 4, bar_y), Vector2(w - 8, hgt * sim.h)), Color(0.3, 0.85, 0.5, 0.75) if sim.inside else Color(0.9, 0.6, 0.3, 0.6))
	var fy: float = o.y + hgt * (1.0 - sim.fish)
	draw_circle(Vector2(o.x + w / 2.0, fy), 8.0, Color(0.95, 0.85, 0.3))
	draw_rect(Rect2(Vector2(o.x + w + 10, o.y), Vector2(10, hgt)), Color(0.1, 0.1, 0.12, 0.85))
	var p: float = clampf(sim.prog, 0.0, 1.0)
	draw_rect(Rect2(Vector2(o.x + w + 10, o.y + hgt * (1.0 - p)), Vector2(10, hgt * p)), Color(0.35, 0.75, 1.0))
