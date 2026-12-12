## GLTFDocumentExtension that writes glTF 2.1 with KHR_brep. Each node with a
## mesh gets a BrepArray built from that mesh (brep_from_mesh.gd); the mesh
## stays on the node as the fallback, so KHR_brep and its NURBS companions
## are used, not required. The asset says version 2.1, minVersion 2.0.
extends GLTFDocumentExtension

const Builder := preload("brep_from_mesh.gd")
const USED := ["KHR_brep", "KHR_brep_curve_nurbs", "KHR_brep_surface_nurbs"]

var brep_arrays: Array = []
var stats: Array = []


func _export_preflight(_state: GLTFState, _root: Node) -> Error:
	brep_arrays.clear()
	stats.clear()
	return OK


func _export_node(_state: GLTFState, _gltf_node: GLTFNode, json: Dictionary, node: Node) -> Error:
	if not node is MeshInstance3D or (node as MeshInstance3D).mesh == null:
		return OK
	var b := Builder.build((node as MeshInstance3D).mesh)
	if b.is_empty():
		return OK
	var ext: Dictionary = json.get("extensions", {})
	ext["KHR_brep"] = {"brepArray": brep_arrays.size()}
	json["extensions"] = ext
	brep_arrays.append(b)
	var s: Dictionary = b["stats"].duplicate()
	s["node"] = node.name
	stats.append(s)
	return OK


func _export_post(state: GLTFState) -> Error:
	var json := state.json
	var asset: Dictionary = json.get("asset", {})
	asset["version"] = "2.1"
	asset["minVersion"] = "2.0"
	json["asset"] = asset
	if brep_arrays.is_empty():
		return OK
	var bufs := state.buffers
	if bufs.is_empty():
		bufs.append(PackedByteArray())
	var bin: PackedByteArray = bufs[0]
	if not json.has("accessors"):
		json["accessors"] = []
	if not json.has("bufferViews"):
		json["bufferViews"] = []
	var out: Array = []
	for b in brep_arrays:
		var d := {}
		for name in b["props"]:
			d[name] = _accessor(json, bin, b["props"][name])
		d["extensions"] = {
			"KHR_brep_curve_nurbs": _accessors(json, bin, b["nurbs_curve"]),
			"KHR_brep_surface_nurbs": _accessors(json, bin, b["nurbs_surface"]),
		}
		out.append(d)
	bufs[0] = bin
	state.buffers = bufs
	var root_ext: Dictionary = json.get("extensions", {})
	root_ext["KHR_brep"] = {"brepArrays": out}
	json["extensions"] = root_ext
	var used: Array = json.get("extensionsUsed", [])
	for e in USED:
		if not used.has(e):
			used.append(e)
	json["extensionsUsed"] = used
	state.json = json
	return OK


func _accessors(json: Dictionary, bin: PackedByteArray, props: Dictionary) -> Dictionary:
	var d := {}
	for name in props:
		d[name] = _accessor(json, bin, props[name])
	return d


## Appends one accessor and its buffer view; component type 0 means the
## smallest unsigned integer type that holds every value.
func _accessor(json: Dictionary, bin: PackedByteArray, spec: Array) -> int:
	var values = spec[0]
	var comp: int = spec[1]
	var type: String = spec[2]
	var ncomp: int = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[type]
	if comp == 0:
		var mx := 0
		for v in values:
			mx = maxi(mx, v)
		comp = 5121 if mx < 256 else (5123 if mx < 65536 else 5125)
	var size: int = {5121: 1, 5123: 2, 5125: 4, 5126: 4}[comp]
	while bin.size() % 4 != 0:
		bin.append(0)
	var off := bin.size()
	bin.resize(off + values.size() * size)
	for i in values.size():
		match comp:
			5121: bin.encode_u8(off + i, values[i])
			5123: bin.encode_u16(off + i * 2, values[i])
			5125: bin.encode_u32(off + i * 4, values[i])
			5126: bin.encode_float(off + i * 4, values[i])
	json["bufferViews"].append({"buffer": 0, "byteOffset": off, "byteLength": values.size() * size})
	json["accessors"].append({"bufferView": json["bufferViews"].size() - 1, "componentType": comp,
		"count": values.size() / ncomp, "type": type})
	return json["accessors"].size() - 1
