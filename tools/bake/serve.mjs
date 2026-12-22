// A static file server for view.html (bake-time viewing only).
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
const root = path.dirname(new URL(import.meta.url).pathname), port = Number(process.argv[2] || 8092);
const types = { '.html': 'text/html', '.json': 'application/json', '.js': 'text/javascript' };
http.createServer((q, r) => {
	const f = path.join(root, decodeURIComponent(q.url.split('?')[0]) === '/' ? 'view.html' : decodeURIComponent(q.url.split('?')[0]));
	if (!f.startsWith(root) || !fs.existsSync(f)) return r.writeHead(404).end();
	r.writeHead(200, { 'content-type': types[path.extname(f)] || 'application/octet-stream' });
	fs.createReadStream(f).pipe(r);
}).listen(port, '127.0.0.1', () => console.log(`http://127.0.0.1:${port}/`));
