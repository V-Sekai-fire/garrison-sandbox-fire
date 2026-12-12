## Controls for the converter and the checker. Each line prints PASS or FAIL;
## exit 1 on any FAIL.
##  - a BoxMesh is one closed solid: 8 vertices, 18 edges, 12 faces, genus 0;
##  - a box with its top removed is one sheet, not a solid;
##  - planted: a flipped radial entry side, a reversed edge-use and asset
##    version 2.0 each make the checker fail.
##   godot --headless --path tools/brep -s check_controls.gd
extends SceneTree

const KhrBrep := preload("khr_brep_export.gd")
const Check := preload("brep_check.gd")
var failed := 0


func _init() -> void:
	var dir := OS.get_cache_dir().path_join("brep_controls")
	DirAccess.make_dir_recursive_absolute(dir)
	var box := _export(BoxMesh.new(), dir.path_join("box.glb"))
	var r: Dictionary = Check.new().check(box)
	_expect("box passes the checker", r["errors"].is_empty(), str(r["errors"]))
	_expect("box is one solid, V 8 E 18 F 12, genus 0",
		r["solids"] == 1 and r["sheets"] == 0 and r["vertices"] == 8 and r["edges"] == 18 and r["faces"] == 12 and r["genus"] == [0], str(r))
	var open := _export(_open_box(), dir.path_join("open_box.glb"))
	r = Check.new().check(open)
	_expect("open box passes the checker", r["errors"].is_empty(), str(r["errors"]))
	_expect("open box is one sheet", r["sheets"] == 1 and r["solids"] == 0, str(r))
	_expect("planted: flipped radial entry fails", _planted(box, dir, "edgeuseRadialEntryType"), "")
	_expect("planted: reversed edge-use fails", _planted(box, dir, "edgeuseOrientation"), "")
	_expect("planted: version 2.0 fails", _planted(box, dir, "version"), "")
	quit(1 if failed else 0)


func _expect(name: String, ok: bool, detail: String) -> void:
	print(("PASS " if ok else "FAIL ") + name + ("" if ok else " " + detail))
	if not ok:
		failed += 1


func _export(mesh: Mesh, path: String) -> String:
	var root := Node3D.new()
	var mi := MeshInstance3D.new()
	mi.name = "Part"
	mi.mesh = mesh
	root.add_child(mi)
	var ext := KhrBrep.new()
	GLTFDocument.register_gltf_document_extension(ext)
	var st := GLTFState.new()
	var doc := GLTFDocument.new()
	doc.append_from_scene(root, st)
	doc.write_to_filesystem(st, path)
	GLTFDocument.unregister_gltf_document_extension(ext)
	root.free()
	return path


## The BoxMesh without the two triangles of its +Y face.
func _open_box() -> ArrayMesh:
	var arr := BoxMesh.new().get_mesh_arrays()
	var v: PackedVector3Array = arr[Mesh.ARRAY_VERTEX]
	var idx: PackedInt32Array = arr[Mesh.ARRAY_INDEX]
	var keep := PackedInt32Array()
	for t in range(0, idx.size(), 3):
		if v[idx[t]].y > 0.49 and v[idx[t + 1]].y > 0.49 and v[idx[t + 2]].y > 0.49:
			continue
		keep.append_array([idx[t], idx[t + 1], idx[t + 2]])
	var out := []
	out.resize(Mesh.ARRAY_MAX)
	out[Mesh.ARRAY_VERTEX] = v
	out[Mesh.ARRAY_INDEX] = keep
	var m := ArrayMesh.new()
	m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, out)
	return m


## Copies the GLB with one planted defect and returns whether the checker fails.
func _planted(src: String, dir: String, what: String) -> bool:
	var b := FileAccess.get_file_as_bytes(src)
	var jl := b.decode_u32(12)
	var j: Dictionary = JSON.parse_string(b.slice(20, 20 + jl).get_string_from_utf8())
	var bin0 := 20 + jl + 8
	if what == "version":
		j["asset"]["version"] = "2.0"
	else:
		var a: Dictionary = j["accessors"][j["extensions"]["KHR_brep"]["brepArrays"][0][what]]
		var off: int = bin0 + int(j["bufferViews"][a["bufferView"]].get("byteOffset", 0))
		b.encode_u8(off, 1 - b.decode_u8(off))
	var js := JSON.stringify(j).to_utf8_buffer()
	while js.size() % 4 != 0:
		js.append(32)
	var out := PackedByteArray()
	out.append_array(b.slice(0, 12))
	out.resize(20)
	out.encode_u32(12, js.size())
	out.encode_u32(16, 0x4E4F534A)
	out.append_array(js)
	out.append_array(b.slice(20 + jl))
	out.encode_u32(8, out.size())
	var path := dir.path_join("planted_%s.glb" % what)
	var f := FileAccess.open(path, FileAccess.WRITE)
	f.store_buffer(out)
	f.close()
	var r: Dictionary = Check.new().check(path)
	return not r["errors"].is_empty()
