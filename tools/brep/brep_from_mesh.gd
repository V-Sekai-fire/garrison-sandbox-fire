## Builds KHR_brep data (glTF KHR_brep draft, KhronosGroup/glTF#2763) from a
## triangle mesh. Every triangle is a planar face: an order-2 (bilinear) NURBS
## surface patch whose parallelogram contains the triangle, trimmed by its
## three straight edges, each an order-2 NURBS line (KHR_brep_curve_nurbs,
## KHR_brep_surface_nurbs). Positions are welded within the tolerance.
##
## A connected part whose every edge joins exactly two faces in opposite
## directions is a closed solid: a B-rep with the infinite void region and one
## solid region. Any other part is a sheet: one void region whose shell uses
## both sides of every face. Radial edge order is the right-hand rule about
## the edge curve's direction (start vertex to end vertex).
extends RefCounted

const U8 := 5121
const U16 := 5123
const U32 := 5125
const F32 := 5126

## Returns { "props": { name: [values, componentType, type] },
##           "nurbs_curve": {...}, "nurbs_surface": {...}, "stats": {...} },
## or an empty Dictionary when the mesh has no usable triangle.
static func build(mesh: Mesh) -> Dictionary:
	var pos := PackedVector3Array()
	var tris := PackedInt32Array()
	for s in mesh.get_surface_count():
		if mesh is ArrayMesh and (mesh as ArrayMesh).surface_get_primitive_type(s) != Mesh.PRIMITIVE_TRIANGLES:
			continue
		var arr := mesh.surface_get_arrays(s)
		var v: PackedVector3Array = arr[Mesh.ARRAY_VERTEX]
		var idx: PackedInt32Array = arr[Mesh.ARRAY_INDEX] if arr[Mesh.ARRAY_INDEX] != null else PackedInt32Array()
		if idx.is_empty():
			idx.resize(v.size())
			for i in v.size():
				idx[i] = i
		var base := pos.size()
		pos.append_array(v)
		# Godot's front faces wind clockwise; glTF's counter-clockwise.
		for t in range(0, idx.size() - 2, 3):
			tris.append(base + idx[t])
			tris.append(base + idx[t + 2])
			tris.append(base + idx[t + 1])
	if tris.is_empty():
		return {}
	var lo := pos[0]
	var hi := pos[0]
	for p in pos:
		lo = lo.min(p)
		hi = hi.max(p)
	var diag := maxf((hi - lo).length(), 1e-9)
	var tol := diag * 1e-6
	# Weld.
	var key_to_v := {}
	var vpos := PackedVector3Array()
	var remap := PackedInt32Array()
	remap.resize(pos.size())
	for i in pos.size():
		var k := Vector3i((pos[i] / tol).round())
		if not key_to_v.has(k):
			key_to_v[k] = vpos.size()
			vpos.append(pos[i])
		remap[i] = key_to_v[k]
	# Faces: drop degenerate and coincident triangles.
	var faces: Array[PackedInt32Array] = []
	var seen := {}
	var dropped_degenerate := 0
	var dropped_coincident := 0
	for t in range(0, tris.size(), 3):
		var a := remap[tris[t]]
		var b := remap[tris[t + 1]]
		var c := remap[tris[t + 2]]
		# Degenerate within the tolerance: a repeated vertex or a height at most tol.
		var longest := maxf((vpos[b] - vpos[a]).length(), maxf((vpos[c] - vpos[b]).length(), (vpos[a] - vpos[c]).length()))
		if a == b or b == c or a == c or (vpos[b] - vpos[a]).cross(vpos[c] - vpos[a]).length() <= tol * longest:
			dropped_degenerate += 1
			continue
		var s := [a, b, c]
		s.sort()
		var sk := Vector3i(s[0], s[1], s[2])
		if seen.has(sk):
			dropped_coincident += 1
			continue
		seen[sk] = true
		faces.append(PackedInt32Array([a, b, c]))
	if faces.is_empty():
		return {}
	# Parts: faces joined through shared vertices (union-find).
	var parent := PackedInt32Array()
	parent.resize(vpos.size())
	for i in vpos.size():
		parent[i] = i
	for f in faces:
		_union(parent, f[0], f[1])
		_union(parent, f[1], f[2])
	var part_of_root := {}
	var parts: Array = []
	for fi in faces.size():
		var r := _find(parent, faces[fi][0])
		if not part_of_root.has(r):
			part_of_root[r] = parts.size()
			parts.append([])
		parts[part_of_root[r]].append(fi)
	# Directed edge counts, to tell solids from sheets and to orient solids.
	var solid := []
	for part in parts:
		var dir := {}
		for fi in part:
			var f: PackedInt32Array = faces[fi]
			for k in 3:
				var d := Vector2i(f[k], f[(k + 1) % 3])
				dir[d] = dir.get(d, 0) + 1
		var closed := true
		for d in dir:
			if dir[d] != 1 or dir.get(Vector2i(d.y, d.x), 0) != 1:
				closed = false
				break
		if closed:
			var vol := 0.0
			for fi in part:
				var f: PackedInt32Array = faces[fi]
				vol += vpos[f[0]].dot(vpos[f[1]].cross(vpos[f[2]]))
			if vol < 0.0:
				for fi in part:
					var f: PackedInt32Array = faces[fi]
					faces[fi] = PackedInt32Array([f[0], f[2], f[1]])
		solid.append(closed)
	# Global numbering in B-rep order: faces, then loops (one a face), edge-uses.
	var face_order := PackedInt32Array()
	for part in parts:
		for fi in part:
			face_order.append(fi)
	var edge_of := {}
	var edge_vi := PackedInt32Array()
	var eu_edge := PackedInt32Array()
	var eu_orient := PackedInt32Array()
	var eu_face := PackedInt32Array()
	for nf in face_order.size():
		var f: PackedInt32Array = faces[face_order[nf]]
		for k in 3:
			var a := f[k]
			var b := f[(k + 1) % 3]
			var ek := Vector2i(mini(a, b), maxi(a, b))
			if not edge_of.has(ek):
				edge_of[ek] = edge_vi.size() / 2
				edge_vi.append(ek.x)
				edge_vi.append(ek.y)
			eu_edge.append(edge_of[ek])
			eu_orient.append(0 if a == ek.x else 1)
			eu_face.append(nf)
	var ne := edge_vi.size() / 2
	var eus_of_edge: Array = []
	eus_of_edge.resize(ne)
	for e in ne:
		eus_of_edge[e] = PackedInt32Array()
	for u in eu_edge.size():
		eus_of_edge[eu_edge[u]].append(u)
	var face_normal := PackedVector3Array()
	var face_centre := PackedVector3Array()
	for nf in face_order.size():
		var f: PackedInt32Array = faces[face_order[nf]]
		face_normal.append((vpos[f[1]] - vpos[f[0]]).cross(vpos[f[2]] - vpos[f[0]]))
		face_centre.append((vpos[f[0]] + vpos[f[1]] + vpos[f[2]]) / 3.0)
	var eu_next := PackedInt32Array()
	eu_next.resize(eu_edge.size())
	var eu_entry := PackedInt32Array()
	eu_entry.resize(eu_edge.size())
	for e in ne:
		var s := vpos[edge_vi[2 * e]]
		var t := vpos[edge_vi[2 * e + 1]]
		var d := (t - s).normalized()
		var x := d.cross(Vector3.RIGHT if absf(d.x) < 0.9 else Vector3.UP).normalized()
		var y := d.cross(x)
		var mid := (s + t) * 0.5
		var ring: Array = []
		for u in eus_of_edge[e]:
			var w := face_centre[eu_face[u]] - mid
			w -= d * w.dot(d)
			ring.append([atan2(w.dot(y), w.dot(x)), u])
			eu_entry[u] = 1 if face_normal[eu_face[u]].dot(d.cross(w)) > 0.0 else 0
		ring.sort_custom(func(p, q): return p[0] < q[0])
		for i in ring.size():
			eu_next[ring[i][1]] = ring[(i + 1) % ring.size()][1]
	# Topology arrays.
	var brep_tol := PackedFloat32Array()
	var brep_ext := PackedFloat32Array()
	var brep_regions := PackedInt32Array()
	var region_shells := PackedInt32Array()
	var region_type := PackedInt32Array()
	var shell_fu := PackedInt32Array()
	var fu_face := PackedInt32Array()
	var fu_orient := PackedInt32Array()
	var nf_base := 0
	var n_solid := 0
	for pi in parts.size():
		var part: Array = parts[pi]
		var plo := vpos[faces[part[0]][0]]
		var phi := plo
		for fi in part:
			for k in 3:
				plo = plo.min(vpos[faces[fi][k]])
				phi = phi.max(vpos[faces[fi][k]])
		brep_tol.append(tol)
		for v in [plo - Vector3.ONE * tol, phi + Vector3.ONE * tol]:
			brep_ext.append(v.x); brep_ext.append(v.y); brep_ext.append(v.z)
		var n := part.size()
		if solid[pi]:
			n_solid += 1
			brep_regions.append(2)
			region_shells.append(1); region_type.append(0)
			region_shells.append(1); region_type.append(1)
			shell_fu.append(n); shell_fu.append(n)
			for i in n:
				fu_face.append(nf_base + i); fu_orient.append(0)
			for i in n:
				fu_face.append(nf_base + i); fu_orient.append(1)
		else:
			brep_regions.append(1)
			region_shells.append(1); region_type.append(0)
			shell_fu.append(2 * n)
			for i in n:
				fu_face.append(nf_base + i); fu_orient.append(0)
				fu_face.append(nf_base + i); fu_orient.append(1)
		nf_base += n
	var nfaces := face_order.size()
	var loop_eu := PackedInt32Array()
	var face_loops := PackedInt32Array()
	var face_surf := PackedInt32Array()
	for i in nfaces:
		loop_eu.append(3); face_loops.append(1); face_surf.append(0)
	var vtype := PackedInt32Array()
	var vflat := PackedFloat32Array()
	for p in vpos:
		vtype.append(1)
		vflat.append(p.x); vflat.append(p.y); vflat.append(p.z)
	# Geometry: order-2 NURBS lines and bilinear patches.
	var c_count := PackedInt32Array(); var c_cv := PackedFloat32Array()
	var c_order := PackedInt32Array(); var c_knots := PackedFloat32Array(); var c_w := PackedFloat32Array()
	for e in ne:
		c_count.append(2); c_order.append(2)
		for vi in [edge_vi[2 * e], edge_vi[2 * e + 1]]:
			c_cv.append(vpos[vi].x); c_cv.append(vpos[vi].y); c_cv.append(vpos[vi].z); c_w.append(1.0)
		c_knots.append_array(PackedFloat32Array([0, 0, 1, 1]))
	var s_nu := PackedInt32Array(); var s_nv := PackedInt32Array(); var s_cv := PackedFloat32Array()
	var s_ou := PackedInt32Array(); var s_ov := PackedInt32Array()
	var s_ku := PackedFloat32Array(); var s_kv := PackedFloat32Array(); var s_w := PackedFloat32Array()
	for nf in nfaces:
		var f: PackedInt32Array = faces[face_order[nf]]
		var p0 := vpos[f[0]]; var p1 := vpos[f[1]]; var p2 := vpos[f[2]]
		s_nu.append(2); s_nv.append(2); s_ou.append(2); s_ov.append(2)
		# Row-major in U: P(u, v) = p0 + u (p1 - p0) + v (p2 - p0); normal (p1-p0) x (p2-p0).
		for p in [p0, p2, p1, p1 + p2 - p0]:
			s_cv.append(p.x); s_cv.append(p.y); s_cv.append(p.z); s_w.append(1.0)
		s_ku.append_array(PackedFloat32Array([0, 0, 1, 1]))
		s_kv.append_array(PackedFloat32Array([0, 0, 1, 1]))
	return {
		"props": {
			"brepTolerance": [brep_tol, F32, "SCALAR"],
			"brepExtent": [brep_ext, F32, "VEC3"],
			"brepRegionCount": [brep_regions, U8, "SCALAR"],
			"regionShellCount": [region_shells, 0, "SCALAR"],
			"regionType": [region_type, U8, "SCALAR"],
			"shellFaceuseCount": [shell_fu, 0, "SCALAR"],
			"faceuseFaceIndex": [fu_face, 0, "SCALAR"],
			"faceuseOrientation": [fu_orient, U8, "SCALAR"],
			"faceLoopCount": [face_loops, 0, "SCALAR"],
			"faceSurfaceType": [face_surf, U8, "SCALAR"],
			"loopEdgeuseCount": [loop_eu, 0, "SCALAR"],
			"edgeuseEdgeIndex": [eu_edge, 0, "SCALAR"],
			"edgeuseOrientation": [eu_orient, U8, "SCALAR"],
			"edgeuseRadialEntryType": [eu_entry, U8, "SCALAR"],
			"edgeuseNextRadialEdgeuseIndex": [eu_next, 0, "SCALAR"],
			"edgeVertexIndices": [edge_vi, 0, "VEC2"],
			"vertexPointType": [vtype, U8, "SCALAR"],
			"vertexPointPosition": [vflat, F32, "VEC3"],
		},
		"nurbs_curve": {
			"edgeCurveNurbsVertexCount": [c_count, 0, "SCALAR"],
			"edgeCurveNurbsControlVertices": [c_cv, F32, "VEC3"],
			"edgeCurveNurbsOrder": [c_order, 0, "SCALAR"],
			"edgeCurveNurbsKnots": [c_knots, F32, "SCALAR"],
			"edgeCurveNurbsWeights": [c_w, F32, "SCALAR"],
		},
		"nurbs_surface": {
			"surfaceNurbsVertexCountU": [s_nu, 0, "SCALAR"],
			"surfaceNurbsVertexCountV": [s_nv, 0, "SCALAR"],
			"surfaceNurbsControlVertices": [s_cv, F32, "VEC3"],
			"surfaceNurbsOrderU": [s_ou, 0, "SCALAR"],
			"surfaceNurbsOrderV": [s_ov, 0, "SCALAR"],
			"surfaceNurbsKnotsU": [s_ku, F32, "SCALAR"],
			"surfaceNurbsKnotsV": [s_kv, F32, "SCALAR"],
			"surfaceNurbsWeights": [s_w, F32, "SCALAR"],
		},
		"stats": {
			"breps": parts.size(), "solids": n_solid, "faces": nfaces, "edges": ne,
			"vertices": vpos.size(), "dropped_degenerate": dropped_degenerate,
			"dropped_coincident": dropped_coincident,
		},
	}


static func _find(parent: PackedInt32Array, i: int) -> int:
	while parent[i] != i:
		parent[i] = parent[parent[i]]
		i = parent[i]
	return i


static func _union(parent: PackedInt32Array, a: int, b: int) -> void:
	var ra := _find(parent, a)
	var rb := _find(parent, b)
	if ra != rb:
		parent[ra] = rb
