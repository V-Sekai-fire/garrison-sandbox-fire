## Checks every .glb under a directory with brep_check.gd and prints a JSON
## summary; exits 1 if any file breaks a rule.
##   godot --headless --path tools/brep -s check.gd -- <dir|file.glb>
extends SceneTree

const Check := preload("brep_check.gd")


func _init() -> void:
	var arg: String = OS.get_cmdline_user_args()[0]
	var files: PackedStringArray = [arg] if arg.ends_with(".glb") else _glbs(arg)
	var bad := 0
	var sum := {"files": 0, "breps": 0, "solids": 0, "sheets": 0, "faces": 0, "edges": 0, "vertices": 0}
	for f in files:
		var r: Dictionary = Check.new().check(f)
		sum["files"] += 1
		for k in ["breps", "solids", "sheets", "faces", "edges", "vertices"]:
			sum[k] += r.get(k, 0)
		if not r["errors"].is_empty():
			bad += 1
			print("FAIL ", f.get_file(), " ", r["errors"].slice(0, 3))
	sum["failed"] = bad
	print(JSON.stringify(sum))
	quit(1 if bad else 0)


func _glbs(dir: String) -> PackedStringArray:
	var out := PackedStringArray()
	for d in DirAccess.get_directories_at(dir):
		out.append_array(_glbs(dir.path_join(d)))
	for f in DirAccess.get_files_at(dir):
		if f.ends_with(".glb"):
			out.append(dir.path_join(f))
	return out
