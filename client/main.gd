extends Node3D
# Spike: the tilted perspective camera of docs/DESIGN.md (about 42 degrees down,
# a 30-degree field of view) over a ground plane with a few coloured boxes.
func _ready() -> void:
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.55, 0.75, 0.95)
	add_child(env)
	var cam := Camera3D.new()
	cam.fov = 30.0
	cam.rotation_degrees = Vector3(-42.0, 0.0, 0.0)
	cam.position = Vector3(0.0, 140.0, 156.0)
	add_child(cam)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50.0, 30.0, 0.0)
	add_child(sun)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(400.0, 400.0)
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.35, 0.6, 0.3)
	plane.material = gm
	ground.mesh = plane
	add_child(ground)
	var crowd := MultiMeshInstance3D.new()
	crowd.set_script(load("res://crowd.gd"))
	add_child(crowd)
	for i in 9:
		var box := MeshInstance3D.new()
		var bm := BoxMesh.new()
		bm.size = Vector3(10.0, 20.0, 10.0)
		var m := StandardMaterial3D.new()
		m.albedo_color = Color.from_hsv(float(i) / 9.0, 0.7, 0.9)
		bm.material = m
		box.mesh = bm
		box.position = Vector3((i % 3 - 1) * 50.0, 10.0, (i / 3 - 1) * 50.0)
		add_child(box)
