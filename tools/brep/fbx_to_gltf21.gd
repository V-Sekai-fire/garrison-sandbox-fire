## Converts FBX files to glTF 2.1 binaries with KHR_brep.
##   godot --headless --path tools/brep -s fbx_to_gltf21.gd -- <in.fbx|dir> <out dir> [atlas.png]
## FBX import keeps geometric pivots as helper nodes (FBXState
## allow_geometry_helper_nodes). An atlas, when given, becomes every
## material's albedo texture (the packs ship their atlas beside the FBX).
extends SceneTree

const KhrBrep := preload("khr_brep_export.gd")


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() < 2:
		printerr("usage: -- <in.fbx|dir> <out dir> [atlas.png]")
		quit(2)
		return
	var atlas: Texture2D = null
	if args.size() > 2:
		atlas = ImageTexture.create_from_image(Image.load_from_file(args[2]))
	var files: PackedStringArray = [args[0]] if args[0].to_lower().ends_with(".fbx") else _find_fbx(args[0])
	DirAccess.make_dir_recursive_absolute(args[1])
	var ext := KhrBrep.new()
	GLTFDocument.register_gltf_document_extension(ext)
	var failed := 0
	for f in files:
		var fstate := FBXState.new()
		fstate.allow_geometry_helper_nodes = true
		var fdoc := FBXDocument.new()
		if fdoc.append_from_file(f, fstate) != OK:
			printerr("import failed: ", f)
			failed += 1
			continue
		var scene := fdoc.generate_scene(fstate)
		if atlas:
			_apply_atlas(scene, atlas)
		var gstate := GLTFState.new()
		var gdoc := GLTFDocument.new()
		var out := args[1].path_join(f.get_file().get_basename() + ".glb")
		if gdoc.append_from_scene(scene, gstate) != OK or gdoc.write_to_filesystem(gstate, out) != OK:
			printerr("export failed: ", f)
			failed += 1
		else:
			print(out)
		scene.free()
	GLTFDocument.unregister_gltf_document_extension(ext)
	quit(1 if failed else 0)


func _find_fbx(dir: String) -> PackedStringArray:
	var out := PackedStringArray()
	for d in DirAccess.get_directories_at(dir):
		out.append_array(_find_fbx(dir.path_join(d)))
	for f in DirAccess.get_files_at(dir):
		if f.to_lower().ends_with(".fbx"):
			out.append(dir.path_join(f))
	return out


func _apply_atlas(node: Node, atlas: Texture2D) -> void:
	if node is MeshInstance3D and node.mesh:
		for s in node.mesh.get_surface_count():
			var m := StandardMaterial3D.new()
			var old = node.mesh.surface_get_material(s)
			m.resource_name = old.resource_name if old else "Atlas"
			m.albedo_texture = atlas
			m.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
			node.mesh.surface_set_material(s, m)
	for c in node.get_children():
		_apply_atlas(c, atlas)
