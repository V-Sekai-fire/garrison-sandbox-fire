# KHR_brep converter (Godot)

Godot scripts that write glTF 2.1 files with exact solids in `KHR_brep`, the
Khronos draft in KhronosGroup/glTF#2763, and its companions
`KHR_brep_curve_nurbs` and `KHR_brep_surface_nurbs`. They are bake tools: they
run in a Godot editor build, not in `web/` or the server.

- `fbx_to_gltf21.gd`: converts FBX files to `.glb`. The FBX import keeps
  geometric pivots as helper nodes (`FBXState.allow_geometry_helper_nodes`).
  An atlas PNG, when given, becomes every material's albedo texture.
- `khr_brep_export.gd`: a `GLTFDocumentExtension`. It gives every mesh node a
  BrepArray and writes `asset.version` 2.1 with `minVersion` 2.0. The mesh
  stays on the node as the fallback, so the extensions are used, not
  required.
- `brep_from_mesh.gd`: builds the B-rep from a triangle mesh.
- `brep_check.gd`, `check.gd`: an independent reader that checks every file
  against the rules of the draft.
- `check_controls.gd`: the controls for both.

## How a mesh becomes a B-rep

- Positions are welded within the tolerance (one millionth of the mesh's
  diagonal). A triangle with a repeated vertex, or with a height within the
  tolerance, is degenerate and dropped. A second triangle on the same three
  vertices is coincident and dropped.
- Every triangle is a planar face. Its surface is an order-2 (bilinear) NURBS
  patch on the triangle's parallelogram, with control vertices row-major in U.
  Its normal is (p1 - p0) x (p2 - p0), the glTF front side. Its one loop has
  three edge-uses, counter-clockwise about the normal.
- Every edge is an order-2 NURBS line from its start vertex to its end vertex.
- A connected part is a closed solid when each of its edges joins exactly two
  faces in opposite directions. It is then oriented outwards, and its B-rep
  has the infinite void region and one solid region. Any other part is a
  sheet: one void region whose shell uses both sides of every face.
- Radial order around an edge follows the right-hand rule about the edge
  curve's direction. The entry side is the side of the face that the rotation
  comes from.
- Properties the draft says MUST be undefined are left out:
  `shellWireEdgeCount`, `shellPointType`, `shellPointPosition` and
  `loopVertexIndex`.

## What the checker checks

- Version 2.1 with `minVersion` 2.0. The extensions are used, not required.
  Every B-rep node has a fallback mesh.
- Allowed component types, and every count the draft relates.
- Each face has exactly two face-uses, one for each side.
- Each loop is head to tail and closed, lies on its surface, and winds with
  the surface normal. The plane checks are in double precision.
- Each edge's curve joins its vertices.
- Each edge's edge-uses form one radial cycle. Between a face that is left
  and the next face that is entered lies one region: the exit side of the one
  and the entry side of the other are face-uses of one shell.
- The first region of every B-rep is void, and a solid region uses its faces
  on their back side. A closed solid has an even Euler characteristic of at
  most 2, with a pinch vertex counted once for each fan of faces around it.

## Run

```sh
G=godot.linuxbsd.editor.x86_64
$G --headless --path tools/brep -s check_controls.gd
$G --headless --path tools/brep -s fbx_to_gltf21.gd -- <in.fbx|dir> <out dir> [atlas.png]
$G --headless --path tools/brep -s check.gd -- <out dir>
```

## Measured

On the desk with Godot 4.8.beta (e630b680, Linux, single precision):

- `check_controls.gd`: 7 of 7. A `BoxMesh` is one solid (8 vertices, 18
  edges, 12 faces, genus 0); the box with its top removed is one sheet. Each
  of three planted defects makes the checker fail: a flipped radial entry
  side, a reversed edge-use, and version 2.0.
- Minions Art's ten free packs: 266 FBX files converted in about 40 s. All
  266 pass the checker. They hold 3,224 B-reps (2,490 closed solids, 734
  sheets), 429,111 faces, 647,402 edges and 223,323 vertices.
- Godot reads 100 of the files back: 100 of 100 load, each with its meshes
  and its atlas.

The draft's own cube sample (`samples/cube.breparray.json`) is not
consistent with the right-hand rule written in the draft: its radial entry
sides agree on 5 of its 12 edges and are swapped on the other 7. Its edge
curves, its loop windings and its next-radial order agree with the draft.
This converter follows the written rule.

Not measured: the draft's validity requirements (its "Requirements" section
is a TODO); self-intersection between parts; UV trim curves (none are
written).
