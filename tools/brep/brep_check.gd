## Reads a glTF 2.1 binary and checks its KHR_brep data against the rules of
## the KHR_brep draft (KhronosGroup/glTF#2763), independently of the writer.
## check(path) returns { "errors": [...], "breps": n, "solids": n, ... }.
extends RefCounted

var j: Dictionary
var bin: PackedByteArray
var errors: Array[String] = []


func check(path: String) -> Dictionary:
	errors.clear()
	var f := FileAccess.get_file_as_bytes(path)
	if f.size() < 20 or f.decode_u32(0) != 0x46546C67:
		return {"errors": ["not a GLB"]}
	var jl := f.decode_u32(12)
	j = JSON.parse_string(f.slice(20, 20 + jl).get_string_from_utf8())
	var o := 20 + jl
	bin = f.slice(o + 8, o + 8 + f.decode_u32(o)) if o < f.size() else PackedByteArray()
	var asset: Dictionary = j.get("asset", {})
	_req(asset.get("version") == "2.1" and asset.get("minVersion") == "2.0", "asset version is not 2.1 with minVersion 2.0")
	var used: Array = j.get("extensionsUsed", [])
	var required: Array = j.get("extensionsRequired", [])
	for e in ["KHR_brep", "KHR_brep_curve_nurbs", "KHR_brep_surface_nurbs"]:
		_req(used.has(e), "%s not in extensionsUsed" % e)
		_req(not required.has(e), "%s required although every B-rep node has a fallback mesh" % e)
	var arrays: Array = j.get("extensions", {}).get("KHR_brep", {}).get("brepArrays", [])
	var instanced := {}
	for n in j.get("nodes", []):
		if n.get("extensions", {}).has("KHR_brep"):
			var bi: int = n["extensions"]["KHR_brep"]["brepArray"]
			_req(bi >= 0 and bi < arrays.size(), "node points past brepArrays")
			_req(n.has("mesh"), "B-rep node without a fallback mesh")
			instanced[bi] = true
	var total := {"errors": errors, "arrays": arrays.size(), "breps": 0, "solids": 0, "sheets": 0, "faces": 0, "edges": 0, "vertices": 0, "genus": []}
	for ai in arrays.size():
		_req(instanced.has(ai), "brepArray %d is not instantiated" % ai)
		_check_array(arrays[ai], total)
	return total


func _req(ok: bool, msg: String) -> void:
	if not ok and errors.size() < 50:
		errors.append(msg)


func _acc(d: Dictionary, name: String, allowed: Array, type: String) -> Array:
	if not d.has(name):
		return []
	var a: Dictionary = j["accessors"][d[name]]
	_req(allowed.has(int(a["componentType"])), "%s: component type %d not allowed" % [name, a["componentType"]])
	_req(a["type"] == type, "%s: type %s, not %s" % [name, a["type"], type])
	var v: Dictionary = j["bufferViews"][a["bufferView"]]
	var n: int = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[type] * int(a["count"])
	var off: int = int(v.get("byteOffset", 0)) + int(a.get("byteOffset", 0))
	var out := []
	out.resize(n)
	for i in n:
		match int(a["componentType"]):
			5121: out[i] = bin.decode_u8(off + i)
			5123: out[i] = bin.decode_u16(off + 2 * i)
			5125: out[i] = bin.decode_u32(off + 4 * i)
			5126: out[i] = bin.decode_float(off + 4 * i)
	return out


func _sum(a: Array) -> int:
	var s := 0
	for x in a:
		s += x
	return s


func _check_array(d: Dictionary, total: Dictionary) -> void:
	const IDX := [5121, 5123, 5125]
	const FLT := [5126, 5130, 5131]
	const U8 := [5121]
	for name in ["shellWireEdgeCount", "shellPointType", "shellPointPosition", "loopVertexIndex"]:
		_req(not d.has(name), "%s present although no shell or loop uses it (MUST be undefined)" % name)
	var tol := _acc(d, "brepTolerance", FLT, "SCALAR")
	var ext := _acc(d, "brepExtent", FLT, "VEC3")
	var brc := _acc(d, "brepRegionCount", U8, "SCALAR")
	var rsc := _acc(d, "regionShellCount", IDX, "SCALAR")
	var rty := _acc(d, "regionType", U8, "SCALAR")
	var sfc := _acc(d, "shellFaceuseCount", IDX, "SCALAR")
	var fuf := _acc(d, "faceuseFaceIndex", IDX, "SCALAR")
	var fuo := _acc(d, "faceuseOrientation", U8, "SCALAR")
	var flc := _acc(d, "faceLoopCount", IDX, "SCALAR")
	var lec := _acc(d, "loopEdgeuseCount", IDX, "SCALAR")
	var eue := _acc(d, "edgeuseEdgeIndex", IDX, "SCALAR")
	var euo := _acc(d, "edgeuseOrientation", U8, "SCALAR")
	var eur := _acc(d, "edgeuseRadialEntryType", U8, "SCALAR")
	var eun := _acc(d, "edgeuseNextRadialEdgeuseIndex", IDX, "SCALAR")
	var evi := _acc(d, "edgeVertexIndices", IDX, "VEC2")
	var vpt := _acc(d, "vertexPointType", U8, "SCALAR")
	var vpp := _acc(d, "vertexPointPosition", FLT, "VEC3")
	var cx: Dictionary = d.get("extensions", {}).get("KHR_brep_curve_nurbs", {})
	var sx: Dictionary = d.get("extensions", {}).get("KHR_brep_surface_nurbs", {})
	var ccv := _acc(cx, "edgeCurveNurbsControlVertices", FLT, "VEC3")
	var ccn := _acc(cx, "edgeCurveNurbsVertexCount", IDX, "SCALAR")
	var scv := _acc(sx, "surfaceNurbsControlVertices", FLT, "VEC3")
	var snu := _acc(sx, "surfaceNurbsVertexCountU", IDX, "SCALAR")
	var snv := _acc(sx, "surfaceNurbsVertexCountV", IDX, "SCALAR")
	var nb := tol.size()
	_req(ext.size() == 6 * nb and brc.size() == nb, "brep counts disagree")
	_req(rsc.size() == _sum(brc) and rty.size() == rsc.size(), "region counts disagree")
	_req(sfc.size() == _sum(rsc), "shell counts disagree")
	_req(fuf.size() == _sum(sfc) and fuo.size() == fuf.size(), "face-use counts disagree")
	var nface := flc.size()
	_req(lec.size() == _sum(flc), "loop counts disagree")
	var neu := _sum(lec)
	_req(eue.size() == neu and euo.size() == neu and eur.size() == neu and eun.size() == neu, "edge-use counts disagree")
	var ne := evi.size() / 2
	var nv := vpp.size() / 3
	_req(vpt.size() == nv, "vertex counts disagree")
	_req(ccn.size() == ne and snu.size() == nface and snv.size() == nface, "curve or surface counts disagree")
	if not errors.is_empty():
		return
	# Geometry is checked in double precision (GDScript floats), not Vector3.
	var V := func(i: int) -> Array: return [vpp[3 * i], vpp[3 * i + 1], vpp[3 * i + 2]]
	# Loops: one a face here; offsets of each face's edge-uses.
	var face_eu0 := PackedInt32Array()
	var face_neu := PackedInt32Array()
	var li := 0
	var ui := 0
	for fi in nface:
		face_eu0.append(ui)
		var cnt := 0
		for k in flc[fi]:
			cnt += lec[li]
			li += 1
		face_neu.append(cnt)
		ui += cnt
	# Faces: exactly two face-uses, one each way.
	var fu_seen := {}
	for k in fuf.size():
		var key := Vector2i(fuf[k], fuo[k])
		_req(not fu_seen.has(key), "face %d used twice on one side" % fuf[k])
		fu_seen[key] = true
	for fi in nface:
		_req(fu_seen.has(Vector2i(fi, 0)) and fu_seen.has(Vector2i(fi, 1)), "face %d lacks a face-use on one side" % fi)
	# Edges, curves and surfaces.
	var ctol: float = tol.max() if nb > 0 else 0.0
	var cofs := 0
	for e in ne:
		_req(evi[2 * e] < nv and evi[2 * e + 1] < nv and evi[2 * e] != evi[2 * e + 1], "edge %d vertices" % e)
		var c0 := [ccv[3 * cofs], ccv[3 * cofs + 1], ccv[3 * cofs + 2]]
		var k1: int = cofs + ccn[e] - 1
		var c1 := [ccv[3 * k1], ccv[3 * k1 + 1], ccv[3 * k1 + 2]]
		_req(_len(_sub(c0, V.call(evi[2 * e]))) <= ctol * 4 and _len(_sub(c1, V.call(evi[2 * e + 1]))) <= ctol * 4, "edge %d curve does not join its vertices" % e)
		cofs += ccn[e]
	var sofs := 0
	var eus_of_edge := {}
	for fi in nface:
		var n_: int = snu[fi] * snv[fi]
		var P := []
		for k in n_:
			P.append([scv[3 * (sofs + k)], scv[3 * (sofs + k) + 1], scv[3 * (sofs + k) + 2]])
		sofs += n_
		var nrm := _cross(_sub(P[snv[fi]], P[0]), _sub(P[1], P[0]))
		var nlen := _len(nrm)
		# Loop: head to tail, on the surface, winding with the normal.
		var winding := [0.0, 0.0, 0.0]
		var first := -1
		var prev := -1
		for k in face_neu[fi]:
			var u := face_eu0[fi] + k
			var e: int = eue[u]
			var a: int = evi[2 * e] if euo[u] == 0 else evi[2 * e + 1]
			var b: int = evi[2 * e + 1] if euo[u] == 0 else evi[2 * e]
			if k == 0:
				first = a
			else:
				_req(prev == a, "face %d loop is not head to tail" % fi)
			prev = b
			_req(absf(_dot(_sub(V.call(a), P[0]), nrm)) <= ctol * 4 * nlen, "face %d: a loop vertex is off its surface" % fi)
			var w := _cross(V.call(a), V.call(b))
			winding = [winding[0] + w[0], winding[1] + w[1], winding[2] + w[2]]
			if not eus_of_edge.has(e):
				eus_of_edge[e] = []
			eus_of_edge[e].append(u)
		_req(prev == first, "face %d loop does not close" % fi)
		_req(_dot(winding, nrm) > 0.0, "face %d loop winds against its surface normal" % fi)
	var shell_of := {}
	var sk := 0
	for sh in sfc.size():
		for k in sfc[sh]:
			shell_of[Vector2i(fuf[sk], fuo[sk])] = sh
			sk += 1
	# Radial cycles: each edge's edge-uses form one cycle; on a two-face edge the
	# entry sides differ.
	for e in eus_of_edge:
		var ring: Array = eus_of_edge[e]
		var visited := {}
		var u: int = ring[0]
		for step in ring.size():
			_req(not visited.has(u) and eue[u] == e, "edge %d radial cycle is broken" % e)
			visited[u] = true
			u = eun[u]
		_req(u == ring[0] and visited.size() == ring.size(), "edge %d radial cycle does not close over its edge-uses" % e)
		# Between a face left and the next face entered lies one region, so
		# the exit side of each and the entry side of the next are face-uses
		# of one shell.
		for x in ring:
			var y: int = eun[x]
			var fx := _face_of(face_eu0, x)
			var fy := _face_of(face_eu0, y)
			_req(shell_of.get(Vector2i(fx, 1 - eur[x]), -1) == shell_of.get(Vector2i(fy, eur[y]), -2), "edge %d: the region between two faces is not one shell" % e)
	_req(eus_of_edge.size() == ne, "an edge has no edge-use")
	# Per B-rep: regions, solids, Euler characteristic of closed solids.
	var ri := 0
	var si := 0
	var fk := 0
	for b in nb:
		var faces := {}
		var nreg: int = brc[b]
		_req(rty[ri] == 0, "brep %d: first region is not void" % b)
		var solid := false
		for r in nreg:
			if rty[ri] == 1:
				solid = true
			for s in rsc[ri]:
				for k in sfc[si]:
					faces[fuf[fk]] = true
					if solid and rty[ri] == 1:
						_req(fuo[fk] == 1, "brep %d: solid region uses a face on its normal side" % b)
					fk += 1
				si += 1
			ri += 1
		var verts := {}
		var edges := {}
		for fi in faces:
			for k in face_neu[fi]:
				var e: int = eue[face_eu0[fi] + k]
				edges[e] = true
				verts[evi[2 * e]] = true
				verts[evi[2 * e + 1]] = true
		total["breps"] += 1
		total["faces"] += faces.size()
		total["edges"] += edges.size()
		total["vertices"] += verts.size()
		if solid:
			total["solids"] += 1
			# A pinch vertex, where parts of the surface touch at one point,
			# counts once for each fan of faces around it.
			var fan := {}
			for e in edges:
				var ring: Array = eus_of_edge[e]
				for vv in [evi[2 * e], evi[2 * e + 1]]:
					for k in range(1, ring.size()):
						_fan_union(fan, Vector2i(vv, _face_of(face_eu0, ring[0])), Vector2i(vv, _face_of(face_eu0, ring[k])))
					_fan_union(fan, Vector2i(vv, _face_of(face_eu0, ring[0])), Vector2i(vv, _face_of(face_eu0, ring[0])))
			var fans := 0
			for key in fan:
				if _fan_find(fan, key) == key:
					fans += 1
			var chi: int = fans - edges.size() + faces.size()
			_req(chi % 2 == 0 and chi <= 2, "brep %d: Euler characteristic %d of a closed solid" % [b, chi])
			total["genus"].append((2 - chi) / 2)
		else:
			total["sheets"] += 1


static func _face_of(face_eu0: PackedInt32Array, u: int) -> int:
	return face_eu0.bsearch(u, false) - 1 if face_eu0.bsearch(u, false) > 0 else 0


static func _sub(a: Array, b: Array) -> Array:
	return [a[0] - b[0], a[1] - b[1], a[2] - b[2]]


static func _dot(a: Array, b: Array) -> float:
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


static func _cross(a: Array, b: Array) -> Array:
	return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


static func _len(a: Array) -> float:
	return sqrt(_dot(a, a))


static func _fan_find(p: Dictionary, k: Vector2i) -> Vector2i:
	if not p.has(k):
		p[k] = k
	while p[k] != k:
		p[k] = p[p[k]]
		k = p[k]
	return k


static func _fan_union(p: Dictionary, a: Vector2i, b: Vector2i) -> void:
	var ra := _fan_find(p, a)
	var rb := _fan_find(p, b)
	if ra != rb:
		p[ra] = rb
