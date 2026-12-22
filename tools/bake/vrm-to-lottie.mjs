// Bake a VRM (glTF 2 + MToon) to one Lottie frame and to the client's 2D
// paths (fish.js style: SVG path data plus a flat fill). Baby step: the rest
// pose, one orthographic front view, MToon's lit/shade band per triangle.
//
//   node vrm-to-lottie.mjs <in.vrm> <out-dir> [size=512]
//
// Writes <out-dir>/frame.json (Lottie 5.7) and <out-dir>/paths.json
// ({ w, h, paths: [{ f: "#rrggbb", d: "M.. L.. Z ..." }] }).
import fs from 'node:fs';
import path from 'node:path';
import { PNG } from 'pngjs';
import jpeg from 'jpeg-js';

const [, , inPath, outDir, sizeArg] = process.argv;
const SIZE = Number(sizeArg || 512);
const buf = fs.readFileSync(inPath);
const jsonLen = buf.readUInt32LE(12);
const gltf = JSON.parse(buf.subarray(20, 20 + jsonLen).toString('utf8'));
const binStart = 20 + jsonLen + 8;
const bin = buf.subarray(binStart, binStart + buf.readUInt32LE(20 + jsonLen));

const COMP = { 5120: Int8Array, 5121: Uint8Array, 5122: Int16Array, 5123: Uint16Array, 5125: Uint32Array, 5126: Float32Array };
const NCOMP = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4 };
function accessor(i) {
	const a = gltf.accessors[i], v = gltf.bufferViews[a.bufferView];
	const T = COMP[a.componentType], n = NCOMP[a.type];
	const stride = v.byteStride || n * T.BYTES_PER_ELEMENT;
	const base = (v.byteOffset || 0) + (a.byteOffset || 0);
	const out = new Float64Array(a.count * n);
	const dv = new DataView(bin.buffer, bin.byteOffset);
	const get = { 5120: 'getInt8', 5121: 'getUint8', 5122: 'getInt16', 5123: 'getUint16', 5125: 'getUint32', 5126: 'getFloat32' }[a.componentType];
	for (let k = 0; k < a.count; k++)
		for (let c = 0; c < n; c++) out[k * n + c] = dv[get](base + k * stride + c * T.BYTES_PER_ELEMENT, true);
	return { data: out, n, count: a.count };
}

// textures: decoded once, sampled nearest at a triangle's centroid UV
const images = new Map();
function image(texIndex) {
	if (texIndex == null) return null;
	const src = gltf.textures[texIndex].source;
	if (images.has(src)) return images.get(src);
	const im = gltf.images[src], v = gltf.bufferViews[im.bufferView];
	const bytes = bin.subarray(v.byteOffset || 0, (v.byteOffset || 0) + v.byteLength);
	const dec = im.mimeType === 'image/png' ? PNG.sync.read(Buffer.from(bytes)) : jpeg.decode(bytes, { useTArray: true });
	const out = { w: dec.width, h: dec.height, px: bleed(dec.width, dec.height, dec.data), alpha: Uint8Array.from({ length: dec.width * dec.height }, (_, i) => dec.data[i * 4 + 3]) };
	images.set(src, out);
	return out;
}

// Bleed: an atlas leaves transparent gaps between UV islands, and their RGB
// is whatever the painter left there (the green and red specks of the first
// bake). Grow each island into the gaps: each pass fills every transparent
// texel that touches a filled one with the mean of its filled 8 neighbours.
// The original alpha is kept apart for the cutout test.
function bleed(w, h, src, passes = 16) {
	const px = Uint8Array.from(src);
	let filled = Uint8Array.from({ length: w * h }, (_, i) => (src[i * 4 + 3] >= 128 ? 1 : 0));
	for (let p = 0; p < passes; p++) {
		const next = Uint8Array.from(filled);
		let changed = 0;
		for (let y = 0; y < h; y++)
			for (let x = 0; x < w; x++) {
				const i = y * w + x;
				if (filled[i]) continue;
				let r = 0, g = 0, b = 0, n = 0;
				for (let dy = -1; dy <= 1; dy++)
					for (let dx = -1; dx <= 1; dx++) {
						const xx = x + dx, yy = y + dy;
						if ((dx || dy) && xx >= 0 && yy >= 0 && xx < w && yy < h && filled[yy * w + xx]) {
							const j = (yy * w + xx) * 4;
							r += px[j], g += px[j + 1], b += px[j + 2], n++;
						}
					}
				if (n) px[i * 4] = r / n, px[i * 4 + 1] = g / n, px[i * 4 + 2] = b / n, next[i] = 1, changed++;
			}
		filled = next;
		if (!changed) break;
	}
	return px;
}
function sample(img, u, v) {
	if (!img) return [1, 1, 1, 1];
	u -= Math.floor(u), v -= Math.floor(v);
	const x = Math.min(img.w - 1, Math.floor(u * img.w)), y = Math.min(img.h - 1, Math.floor(v * img.h));
	const o = (y * img.w + x) * 4;
	return [img.px[o] / 255, img.px[o + 1] / 255, img.px[o + 2] / 255, (img.alpha ? img.alpha[y * img.w + x] : img.px[o + 3]) / 255];
}

// MToon per material: VRM 0.x materialProperties, or VRM 1.0 VRMC_materials_mtoon
function mtoon(mi) {
	const m = gltf.materials[mi];
	const v0 = gltf.extensions?.VRM?.materialProperties?.[mi];
	if (v0 && v0.shader === 'VRM/MToon') {
		const vp = v0.vectorProperties, fp = v0.floatProperties;
		return {
			color: vp._Color || [1, 1, 1, 1], shade: vp._ShadeColor || [1, 1, 1, 1], shift: fp._ShadeShift ?? 0,
			tex: v0.textureProperties._MainTex, cutoff: fp._Cutoff ?? 0.5, blend: fp._BlendMode ?? 0, cull: fp._CullMode ?? 2,
		};
	}
	const pbr = m.pbrMetallicRoughness || {}, x = m.extensions?.VRMC_materials_mtoon || {};
	return {
		color: pbr.baseColorFactor || [1, 1, 1, 1], shade: x.shadeColorFactor ? [...x.shadeColorFactor, 1] : [1, 1, 1, 1],
		shift: x.shadingShiftFactor ?? 0, tex: pbr.baseColorTexture?.index, cutoff: m.alphaCutoff ?? 0.5,
		blend: m.alphaMode === 'MASK' ? 1 : m.alphaMode === 'BLEND' ? 2 : 0, cull: m.doubleSided ? 0 : 2,
	};
}

// The front view: VRM 0.x faces -Z, so the camera sits at -Z looking +Z;
// screen x = -x, screen y = -y. VRM 1.0 faces +Z: flip x and depth.
const vrm1 = !!gltf.extensions?.VRMC_vrm;
const L = norm([-0.4, 0.6, vrm1 ? 0.7 : -0.7]); // key light from the camera's upper left
function norm(v) { const l = Math.hypot(...v) || 1; return v.map((c) => c / l); }

const tris = [];
let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
for (const node of gltf.nodes) {
	if (node.mesh == null) continue;
	for (const prim of gltf.meshes[node.mesh].primitives) {
		if ((prim.mode ?? 4) !== 4) continue;
		const P = accessor(prim.attributes.POSITION), N = prim.attributes.NORMAL != null ? accessor(prim.attributes.NORMAL) : null;
		const UV = prim.attributes.TEXCOORD_0 != null ? accessor(prim.attributes.TEXCOORD_0) : null;
		const I = prim.indices != null ? accessor(prim.indices).data : Float64Array.from({ length: P.count }, (_, k) => k);
		const mt = mtoon(prim.material ?? 0), img = image(mt.tex);
		for (let t = 0; t + 2 < I.length; t += 3) {
			const vi = [I[t], I[t + 1], I[t + 2]];
			const p = vi.map((k) => [P.data[k * 3], P.data[k * 3 + 1], P.data[k * 3 + 2]]);
			// screen and depth (orthographic)
			const s = p.map(([x, y, z]) => [vrm1 ? x : -x, -y, vrm1 ? -z : z]);
			const area = (s[1][0] - s[0][0]) * (s[2][1] - s[0][1]) - (s[2][0] - s[0][0]) * (s[1][1] - s[0][1]);
			if (mt.cull === 2 && area <= 0) continue; // back face
			let uv = [0.5, 0.5];
			if (UV) uv = [0, 1].map((c) => vi.reduce((acc, k) => acc + UV.data[k * 2 + c], 0) / 3);
			const tex = sample(img, uv[0], uv[1]);
			const alpha = tex[3] * mt.color[3];
			if ((mt.blend === 1 && alpha < mt.cutoff) || (mt.blend >= 2 && alpha < 0.5)) continue;
			let n = N ? norm([0, 1, 2].map((c) => vi.reduce((acc, k) => acc + N.data[k * 3 + c], 0))) : [0, 0, -1];
			const ndl = n[0] * L[0] + n[1] * L[1] + n[2] * L[2];
			const lit = ndl + mt.shift > 0; // MToon's band at toony 1: lit or shade
			const band = lit ? mt.color : mt.shade;
			const rgb = [0, 1, 2].map((c) => Math.round(Math.min(1, tex[c] * band[c]) * 15) / 15); // 16 levels a channel
			const depth = (s[0][2] + s[1][2] + s[2][2]) / 3;
			tris.push({ s, rgb, depth });
			for (const [x, y] of s) minX = Math.min(minX, x), maxX = Math.max(maxX, x), minY = Math.min(minY, y), maxY = Math.max(maxY, y);
		}
	}
}
// fit to SIZE x SIZE with a margin
const scale = (SIZE * 0.9) / Math.max(maxX - minX, maxY - minY);
const ox = (SIZE - (maxX - minX) * scale) / 2 - minX * scale, oy = (SIZE - (maxY - minY) * scale) / 2 - minY * scale;
const hex = (rgb) => '#' + rgb.map((c) => Math.round(c * 255).toString(16).padStart(2, '0')).join('');
const f1 = (v) => Math.round(v * 10) / 10;
// Merge touching triangles of one colour into polygons, so the edges inside a
// colour region are never drawn (two anti-aliased fills meeting on an edge
// leave a seam). Vertices on the same 0.1 px screen point are one vertex
// (this also joins a mesh's UV-seam duplicates). Each component keeps the
// edges that have no reversed twin inside it; they chain into loops (an
// outer loop and holes), filled nonzero.
const vid = new Map(), verts = [];
const vkey = (x, y) => { const k = x + ',' + y; let i = vid.get(k); if (i == null) vid.set(k, (i = verts.length)), verts.push([x, y]); return i; };
const T = tris.map((t) => {
	let v = t.s.map(([x, y]) => vkey(f1(x * scale + ox), f1(y * scale + oy)));
	const [a, b, c] = v.map((i) => verts[i]);
	if ((b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]) < 0) v = [v[0], v[2], v[1]]; // one winding for all
	return { v, f: hex(t.rgb), rgb: t.rgb, depth: t.depth };
}).filter((t) => t.v[0] !== t.v[1] && t.v[1] !== t.v[2] && t.v[0] !== t.v[2]);
const parent = T.map((_, i) => i);
const find = (i) => { while (parent[i] !== i) i = parent[i] = parent[parent[i]]; return i; };
const byEdge = new Map();
T.forEach((t, i) => {
	for (let e = 0; e < 3; e++) {
		const a = t.v[e], b = t.v[(e + 1) % 3], k = (a < b ? a + ':' + b : b + ':' + a) + '|' + t.f;
		const j = byEdge.get(k);
		if (j == null) byEdge.set(k, i);
		else parent[find(i)] = find(j);
	}
});
const comps = new Map();
T.forEach((t, i) => { const r = find(i); if (!comps.has(r)) comps.set(r, []); comps.get(r).push(t); });
const regions = [];
for (const ts of comps.values()) {
	const count = new Map(); // directed edge -> uses
	for (const t of ts) for (let e = 0; e < 3; e++) { const k = t.v[e] + '>' + t.v[(e + 1) % 3]; count.set(k, (count.get(k) || 0) + 1); }
	const next = new Map(); // boundary: a directed edge whose reverse is not in the component
	for (const [k, n] of count) {
		const [a, b] = k.split('>').map(Number);
		let left = n - (count.get(b + '>' + a) || 0);
		for (; left > 0; left--) { if (!next.has(a)) next.set(a, []); next.get(a).push(b); }
	}
	const loops = [];
	for (const [a0] of next) {
		while (next.get(a0)?.length) {
			const loop = [a0];
			let a = a0;
			for (let guard = 0; guard < 1e6; guard++) {
				const b = next.get(a).pop();
				if (b === a0) break;
				loop.push(b);
				a = b;
				if (!next.get(a)?.length) break;
			}
			if (loop.length >= 3) loops.push(loop.map((i) => verts[i]));
		}
	}
	const depth = ts.reduce((s, t) => s + t.depth, 0) / ts.length;
	regions.push({ f: ts[0].f, rgb: ts[0].rgb, depth, loops, tris: ts.length });
}
regions.sort((a, b) => b.depth - a.depth); // painter's order: far first
const runs = regions.map((r) => ({ f: r.f, rgb: r.rgb, tris: r.loops }));
fs.mkdirSync(outDir, { recursive: true });
// the client's 2D format: path data and a fill, drawn in order
const paths = runs.map((r) => ({ f: r.f, d: r.tris.map((p) => 'M' + p.map(([x, y]) => x + ' ' + y).join('L') + 'Z').join('') }));
fs.writeFileSync(path.join(outDir, 'paths.json'), JSON.stringify({ w: SIZE, h: SIZE, paths }));
// Lottie 5.7: one shape layer a run; the first layer draws on top, so reverse
const zero = { a: 0, k: [0, 0] };
const layers = runs.map((r, i) => ({
	ddd: 0, ind: i + 1, ty: 4, nm: `run${i}`, sr: 1, ip: 0, op: 1, st: 0, bm: 0,
	ks: { o: { a: 0, k: 100 }, r: { a: 0, k: 0 }, p: zero, a: zero, s: { a: 0, k: [100, 100] } },
	shapes: [{
		ty: 'gr', nm: 'g', it: [
			...r.tris.map((p) => ({ ty: 'sh', ks: { a: 0, k: { c: true, v: p, i: p.map(() => [0, 0]), o: p.map(() => [0, 0]) } } })),
			{ ty: 'fl', c: { a: 0, k: [...r.rgb, 1] }, o: { a: 0, k: 100 }, r: 1 },
			{ ty: 'tr', p: zero, a: zero, s: { a: 0, k: [100, 100] }, r: { a: 0, k: 0 }, o: { a: 0, k: 100 } },
		],
	}],
})).reverse();
fs.writeFileSync(path.join(outDir, 'frame.json'), JSON.stringify({ v: '5.7.0', fr: 20, ip: 0, op: 1, w: SIZE, h: SIZE, nm: path.basename(inPath), ddd: 0, assets: [], layers }));
console.log(JSON.stringify({ triangles: tris.length, regions: runs.length, loops: runs.reduce((n, r) => n + r.tris.length, 0), runs: runs.length, colours: new Set(runs.map((r) => r.f)).size, lottieKB: Math.round(fs.statSync(path.join(outDir, 'frame.json')).size / 1024), pathsKB: Math.round(fs.statSync(path.join(outDir, 'paths.json')).size / 1024) }));
