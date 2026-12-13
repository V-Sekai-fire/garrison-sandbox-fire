extends Node3D
## Phase 1 of the port of Tidepool's browser client (web/app.js) to Godot 4.8:
## the core contract only (walk, see others, the hotspot, the crab trap, boats).
## Fishing (0xA0+ extensions) is phase 2. Core x, y map to Godot x, z.

const HELLO := 1
const MOVE := 2
const USE := 3
const LAYER := 4
const WELCOME := 0x81
const STATE := 0x82
const LEAVE := 0x83
const INFO := 0x84
const RESULT := 0x85
const HOTSPOT := 0x86
const TICK_END := 0x87
const REJECT := 0x88
const CAST := 0xA1
const HOOK := 0xA2
const FIGHT_END := 0xA3
const SELL := 0xA4
const FISH := 0xA1
const WALLET := 0xA2
const F_CAST_OK := 1
const F_NIBBLE := 2
const F_BITE := 3
const F_FIGHT := 4
const F_CAUGHT := 5
const F_ESCAPED := 6
const F_SPOOKED := 7
const F_MISSED := 8
const REJECTS := {1: "Not right now", 2: "Too far. Cast closer.", 3: "That's not open water", 4: "You need a bigger boat for that water", 5: "Cooler is full. Sell at a fish house.", 6: "Walk up to a fish house first", 7: "Not enough money", 11: "Cooler is empty", 12: "Slow down", 16: "You can't launch a boat here", 17: "That boat is locked"}
const Terrain := preload("res://terrain.gd")
const FightSim := preload("res://fightsim.gd")
const TRAP := ["a hermit crab", "a blue crab", "a stone crab", "a lobster", "a sunken coin purse", "a pirate's doubloon"]
const FIG_SCALE := 6.0

var net: Node
var host := "127.0.0.1:8097"
var figure: PackedScene
var cam: Camera3D
var hud: Label
var toast_text := ""
var toast_until := 0.0
var hot: MeshInstance3D

var my_id := 0
var my_tick := 0
var my_layer := 0
var me: Node3D
var me_target := Vector3.ZERO
var ents := {} # id -> {node, target, name}
var dir := Vector2.ZERO
var move_seq := 0
var use_seq := 0
var layer_seq := 0
var G := {} # data/game_data.json
var cells := PackedByteArray()
var wallet := {"cents": 0, "cooler": 0, "cap": 6, "boat": 0}
var fishing := {} # phase, bx, by
var fight := {} # sim, start, ticks, pressed, last, toggles, done
var bobber: MeshInstance3D
var meter: Control

func _ready() -> void:
	if OS.has_feature("web"):
		host = str(JavaScriptBridge.eval("location.host"))
	figure = load("res://assets/godette.vrm")
	_world()
	_load_map()
	_load_game_data()
	me = _new_figure("you")
	net = Node.new()
	net.set_script(load("res://net.gd"))
	add_child(net)
	net.opened.connect(func(): var b = net.payload(); net.put_str(b, "Countess"); net.send(HELLO, b))
	net.closed.connect(func(): _toast("Lost the connection. Reload to rejoin.", 600.0))
	net.frame.connect(_on_frame)
	net.open("ws://%s/ws" % host)

func _world() -> void:
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.62, 0.8, 0.95)
	env.environment.fog_enabled = true
	env.environment.fog_light_color = Color(0.62, 0.8, 0.95)
	env.environment.fog_density = 0.004
	add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-55.0, 25.0, 0.0)
	add_child(sun)
	cam = Camera3D.new()
	cam.fov = 30.0
	cam.far = 2000.0
	cam.rotation_degrees = Vector3(-42.0, 0.0, 0.0)
	add_child(cam)
	hot = MeshInstance3D.new()
	var ring := TorusMesh.new()
	ring.inner_radius = 0.96
	ring.outer_radius = 1.0
	var hm := StandardMaterial3D.new()
	hm.albedo_color = Color(1.0, 0.55, 0.2)
	hm.emission_enabled = true
	hm.emission = Color(1.0, 0.45, 0.1)
	ring.material = hm
	hot.mesh = ring
	hot.visible = false
	add_child(hot)
	bobber = MeshInstance3D.new()
	var bs := SphereMesh.new()
	bs.radius = 1.2
	bs.height = 2.4
	var bm := StandardMaterial3D.new()
	bm.albedo_color = Color(0.95, 0.25, 0.2)
	bs.material = bm
	bobber.mesh = bs
	bobber.visible = false
	add_child(bobber)
	var layer := CanvasLayer.new()
	meter = Control.new()
	meter.set_script(load("res://fightmeter.gd"))
	meter.set_anchors_preset(Control.PRESET_FULL_RECT)
	meter.mouse_filter = Control.MOUSE_FILTER_IGNORE
	layer.add_child(meter)
	hud = Label.new()
	hud.position = Vector2(12, 8)
	hud.add_theme_color_override("font_color", Color.WHITE)
	hud.add_theme_color_override("font_outline_color", Color(0.05, 0.1, 0.2))
	hud.add_theme_constant_override("outline_size", 6)
	layer.add_child(hud)
	add_child(layer)

## The core terrain map, served by the bridge at /data: a 400 x 400 grid of
## 25-unit cells, each a hex bitmask of the layers allowed there.
func _load_map() -> void:
	var req := HTTPRequest.new()
	add_child(req)
	req.request_completed.connect(func(_res, code, _h, body):
		if code == 200: _build_ground(body.get_string_from_utf8()))
	req.request("http://%s/data/tidepool_terrain.txt" % host)

func _load_game_data() -> void:
	var req := HTTPRequest.new()
	add_child(req)
	req.request_completed.connect(func(_res, code, _h, body):
		if code == 200: G = JSON.parse_string(body.get_string_from_utf8()))
	req.request("http://%s/data/game_data.json" % host)

func _cell(x: float, y: float) -> int:
	if cells.is_empty(): return 0
	return cells[clampi(int(y / 25.0), 0, 399) * 400 + clampi(int(x / 25.0), 0, 399)]

func _build_ground(text: String) -> void:
	var rows: Array[String] = []
	for line in text.split("\n"):
		if line.length() == 400: rows.append(line)
	cells.resize(160000)
	for y in rows.size():
		for x in 400:
			cells[y * 400 + x] = ("0x" + rows[y][x]).hex_to_int()
	var img := Image.create(400, 400, false, Image.FORMAT_RGB8)
	for y in rows.size():
		for x in 400:
			var m := ("0x" + rows[y][x]).hex_to_int()
			var c := Color(0.18, 0.2, 0.22)
			if m & 1: c = Color(0.86, 0.8, 0.6) # on foot: land
			elif m & 2: c = Color(0.45, 0.78, 0.82) # skiff: shallows
			elif m & 4: c = Color(0.25, 0.55, 0.75) # bay boat
			elif m & 8: c = Color(0.1, 0.3, 0.55) # offshore boat
			img.set_pixel(x, y, c)
	var tex := ImageTexture.create_from_image(img)
	var mat := StandardMaterial3D.new()
	mat.albedo_texture = tex
	mat.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
	var plane := PlaneMesh.new()
	plane.size = Vector2(10000.0, 10000.0)
	plane.material = mat
	var ground := MeshInstance3D.new()
	ground.mesh = plane
	ground.position = Vector3(5000.0, 0.0, 5000.0)
	add_child(ground)

func _new_figure(label: String) -> Node3D:
	var n: Node3D = figure.instantiate()
	n.scale = Vector3.ONE * FIG_SCALE
	add_child(n)
	var l := Label3D.new()
	l.text = label
	l.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	l.position = Vector3(0.0, 2.1, 0.0)
	l.pixel_size = 0.004
	l.outline_size = 8
	n.add_child(l)
	return n

func _toast(t: String, secs := 4.0) -> void:
	toast_text = t
	toast_until = Time.get_ticks_msec() / 1000.0 + secs

func _on_frame(op: int, r: StreamPeerBuffer) -> void:
	match op:
		WELCOME:
			my_id = r.get_u32()
			my_tick = r.get_u32()
			me_target = Vector3(r.get_float(), 0.0, r.get_float())
			me.position = me_target
			var nm: String = net.get_str(r)
			me.get_child(me.get_child_count() - 1).text = nm
			_toast("On the air as %s. WASD to walk, T for the crab trap, E for a boat." % nm, 8.0)
			print("welcome id ", my_id, " at ", me_target)
		STATE:
			r.get_u32()
			var n := r.get_u16()
			for i in n:
				var id := r.get_u32()
				var p := Vector3(r.get_float(), 0.0, r.get_float())
				r.get_u8()
				if not ents.has(id):
					ents[id] = {"node": _new_figure(""), "target": p}
					ents[id].node.position = p
				ents[id].target = p
		LEAVE:
			r.get_u32()
			for i in r.get_u16():
				var id := r.get_u32()
				if ents.has(id):
					ents[id].node.queue_free()
					ents.erase(id)
		INFO:
			var id := r.get_u32()
			var nm: String = net.get_str(r)
			if not ents.has(id):
				ents[id] = {"node": _new_figure(nm), "target": Vector3.ZERO}
				ents[id].node.visible = false
			var nd: Node3D = ents[id].node
			nd.get_child(nd.get_child_count() - 1).text = nm
		RESULT:
			r.get_u32()
			var outcome := r.get_u16()
			_toast("Crab trap: %s!" % (TRAP[outcome] if outcome < TRAP.size() else "something"))
		HOTSPOT:
			r.get_u32()
			var hx := r.get_float()
			var hy := r.get_float()
			var rad := r.get_float()
			hot.position = Vector3(hx, 0.5, hy)
			hot.scale = Vector3(rad, 6.0, rad)
			hot.visible = true
		TICK_END:
			my_tick = r.get_u32()
			r.get_u32()
			me_target = Vector3(r.get_float(), 0.0, r.get_float())
			r.get_u8()
			if r.get_position() < r.get_size():
				my_layer = r.get_u8()
		REJECT:
			var rop := r.get_u8()
			var reason := r.get_u8()
			if rop == CAST: fishing = {}
			if rop == FIGHT_END or rop == HOOK: _end_fishing()
			_toast(REJECTS.get(reason, "Not allowed (op %d, reason %d)" % [rop, reason]))
		FISH:
			_on_fish(r)
		WALLET:
			wallet.cents = r.get_u64()
			wallet.cooler = r.get_u8()
			wallet.cap = r.get_u8()
			wallet.boat = r.get_u8()

func _on_fish(r: StreamPeerBuffer) -> void:
	var t := r.get_u8()
	match t:
		F_CAST_OK:
			fishing = {"phase": "waiting", "bx": r.get_float(), "by": r.get_float()}
			var zone := r.get_u8()
			if r.get_u8(): _toast("You cast into the frenzy. Bites come faster here.")
			bobber.position = Vector3(fishing.bx, 0.6, fishing.by)
			bobber.visible = true
		F_NIBBLE:
			if fishing: bobber.position.y = 0.2
		F_BITE:
			var w := r.get_u16()
			if fishing:
				fishing.phase = "biting"
				bobber.position.y = -0.8
				_toast("Bite! Click or press Space to hook (%d ms)" % w, 1.5)
		F_FIGHT:
			var seed := r.get_u32()
			var style := r.get_u8()
			var p := {"style": style, "h": r.get_double(), "fill": r.get_double(), "drain": r.get_double(), "sc": r.get_double(), "rs": r.get_double(), "max_ticks": 0}
			p.max_ticks = r.get_u16()
			var sim = FightSim.new(seed, p)
			fight = {"sim": sim, "start": Time.get_ticks_usec(), "ticks": 0, "pressed": _pressing(), "last": false, "toggles": PackedInt32Array(), "done": ""}
			meter.sim = sim
			if fishing: fishing.phase = "fighting"
			_toast("Fish on! Hold the mouse or Space to raise the bar; keep the fish inside it.", 3.0)
		F_CAUGHT:
			var sp := r.get_u16()
			var wh := r.get_u32()
			r.get_u8()
			var value := r.get_u64()
			var nm := str(G.species[sp].name) if G.has("species") and sp < G.species.size() else "a fish"
			_toast("Caught %s, %.2f lb, worth $%.2f!" % [nm, wh / 100.0, value / 100.0], 5.0)
			_end_fishing()
		F_ESCAPED:
			var reason := r.get_u8()
			_toast(["It won the fight and snapped the line", "Too slow. It spat the hook.", "", "It wore you out", "Server rejected that fight (too fast)", "Server rejected that fight (too slow)"][reason] if reason < 6 else "It got away")
			_end_fishing()
		F_SPOOKED:
			_toast("Spooked it. Wait for the bobber to go under.")
			_end_fishing()
		F_MISSED:
			_toast("Missed it. Hook the moment the bobber goes under.")
			_end_fishing()

func _end_fishing() -> void:
	fishing = {}
	fight = {}
	meter.sim = null
	meter.queue_redraw()
	bobber.visible = false

func _pressing() -> bool:
	return Input.is_key_pressed(KEY_SPACE) or Input.is_mouse_button_pressed(MOUSE_BUTTON_LEFT)

## The ground point under the mouse, through the tilted camera.
func _mouse_world() -> Vector2:
	var mp := get_viewport().get_mouse_position()
	var o := cam.project_ray_origin(mp)
	var d := cam.project_ray_normal(mp)
	if absf(d.y) < 1e-4: return Vector2(-1, -1)
	var k := -o.y / d.y
	var hit := o + d * k
	return Vector2(hit.x, hit.z)

func _primary() -> void:
	if fight: return
	if fishing and fishing.phase == "casting": return
	if fishing and (fishing.phase == "waiting" or fishing.phase == "biting"):
		net.send(HOOK)
		fishing.phase = "hooking"
		return
	if fishing: return
	var a := _mouse_world()
	var d := a.distance_to(Vector2(me_target.x, me_target.z))
	var cast_range: float = G.world.cast_range if G.has("world") else 80.0
	if not Terrain.is_open_water(a.x, a.y): _toast("Cast onto open water"); return
	if d > cast_range: _toast("Too far. Get closer to the water."); return
	if dir != Vector2.ZERO: _toast("Stop moving to cast"); return
	if wallet.cooler >= wallet.cap: _toast("Your cooler is full. Sell at a fish house (Q)."); return
	var b = net.payload(); b.put_float(a.x); b.put_float(a.y); net.send(CAST, b)
	fishing = {"phase": "casting", "bx": a.x, "by": a.y}

## The fight at 60 Hz in real time, recording each press or release tick.
func _step_fight() -> void:
	if not fight or fight.done != "": return
	fight.pressed = _pressing()
	var want := int((Time.get_ticks_usec() - fight.start) / (1000000.0 / 60.0))
	while fight.ticks < want and fight.done == "":
		if fight.pressed != fight.last:
			fight.toggles.append(fight.ticks)
			fight.last = fight.pressed
		var res: String = fight.sim.step(fight.pressed)
		fight.ticks += 1
		if res != "":
			fight.done = res
			var b = net.payload()
			b.put_u16(fight.toggles.size())
			for tk in fight.toggles: b.put_u16(tk)
			net.send(FIGHT_END, b)
			_toast("Landed it!" if res == "landed" else "The line snapped...", 2.0)
	meter.queue_redraw()

func _unhandled_input(e: InputEvent) -> void:
	if e is InputEventMouseButton and e.pressed and e.button_index == MOUSE_BUTTON_LEFT and my_id:
		_primary()
	if e is InputEventKey and e.pressed and not e.echo and my_id:
		if e.keycode == KEY_SPACE:
			_primary()
		elif e.keycode == KEY_Q:
			net.send(SELL)
		elif e.keycode == KEY_T:
			use_seq += 1
			var b = net.payload(); b.put_u32(use_seq); net.send(USE, b)
		elif e.keycode == KEY_E:
			var c := _cell(me_target.x, me_target.z)
			if not (c & 1 and c & 2):
				_toast("Walk onto a fish house dock to launch a boat")
				return
			layer_seq += 1
			var b = net.payload(); b.put_u32(layer_seq); b.put_u8(0 if my_layer != 0 else 1 + int(wallet.boat)); net.send(LAYER, b)

func _process(dt: float) -> void:
	if my_id:
		var d := Vector2(
			float(Input.is_key_pressed(KEY_D) or Input.is_key_pressed(KEY_RIGHT)) - float(Input.is_key_pressed(KEY_A) or Input.is_key_pressed(KEY_LEFT)),
			float(Input.is_key_pressed(KEY_S) or Input.is_key_pressed(KEY_DOWN)) - float(Input.is_key_pressed(KEY_W) or Input.is_key_pressed(KEY_UP)))
		if d != dir:
			dir = d
			move_seq += 1
			var b = net.payload(); b.put_u32(move_seq); b.put_float(d.x); b.put_float(d.y); net.send(MOVE, b)
	_step_fight()
	if fishing and dir != Vector2.ZERO and not fight: _end_fishing()
	var k := 1.0 - exp(-dt * 12.0)
	_step_figure(me, me_target, k)
	for id in ents:
		var e: Dictionary = ents[id]
		if e.target != Vector3.ZERO:
			e.node.visible = true
			_step_figure(e.node, e.target, k)
	# the tilted camera: about 42 degrees down, the screen's far edge ~155 ahead
	cam.position = me.position + Vector3(0.0, 175.0, 195.0)
	var now := Time.get_ticks_msec() / 1000.0
	if my_id and int(now) != int(now - dt):
		print("status tick ", my_tick, " in view ", ents.size(), " layer ", my_layer, " me ", me.position.round())
	hud.text = "Garrison (port of Tidepool's client) | $%.2f | cooler %d/%d | boat %d | layer %d | in view %d\nClick water to cast, Space or click to hook, hold to reel; Q sell; E boat at a dock; T crab trap\n%s" % [
		wallet.cents / 100.0, wallet.cooler, wallet.cap, wallet.boat, my_layer, ents.size(), toast_text if now < toast_until else ""]

func _step_figure(n: Node3D, target: Vector3, k: float) -> void:
	var to := target - n.position
	if to.length() > 60.0:
		n.position = target
	else:
		n.position += to * k
	if Vector2(to.x, to.z).length() > 0.05:
		n.rotation.y = atan2(to.x, to.z)
