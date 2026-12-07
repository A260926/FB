import {compile,serialize,stringify} from '../index.js';
import http from 'node:http'
import {readFile} from 'node:fs/promises'
import {fileURLToPath} from 'node:url'
import {dirname, join, normalize, extname} from 'node:path'

const here = dirname(fileURLToPath(import.meta.url))
const root = join(here, '..')

// ---------------------------------------------------------------------------
// Original CLI demo (unchanged output): classic mode for the two headline
// inputs. `node support/demo.mjs` keeps working exactly as before.
// ---------------------------------------------------------------------------
const inputs=['.card{color:red;&{color:blue;}color:green;}', '.card{color:red;@media (min-width:1px){color:blue;}color:green;}'];
for (const input of inputs) console.log(JSON.stringify({input,output:serialize(compile(input),stringify)}));

// ---------------------------------------------------------------------------
// CSS nesting mode comparison report.
// ---------------------------------------------------------------------------
const nest = (input) => serialize(compile(input, {nesting: 'css'}), stringify)

const showcase = [
	{
		name: 'source order (red / &{}blue / green)',
		input: '.card{color:red;&{color:blue;}color:green;}',
		expected: '.card{color:red;}.card{color:blue;}.card{color:green;}'
	},
	{
		name: 'conditional group order',
		input: '.card{color:red;@media (min-width:1px){color:blue;}color:green;}',
		expected: '.card{color:red;}@media (min-width:1px){.card{color:blue;}}.card{color:green;}'
	},
	{
		name: 'comma list max specificity via :is()',
		input: '.card,#dialog{&{color:blue;}}.card.special{color:purple;}',
		expected: ':is(.card,#dialog){color:blue;}.card.special{color:purple;}'
	},
	{
		name: 'bare segment keeps parent weight',
		input: '.card,#dialog{color:red;@media (min-width:1px){color:green;}}.card.special{color:purple;}',
		expected: '.card,#dialog{color:red;}@media (min-width:1px){.card,#dialog{color:green;}}.card.special{color:purple;}'
	}
]

console.log('\n--- compile(css, { nesting: "css" }) ---')
let reportOk = true
for (const caseItem of showcase) {
	const output = nest(caseItem.input)
	const ok = output === caseItem.expected
	if (!ok) reportOk = false
	console.log(`${ok ? 'PASS' : 'FAIL'} ${caseItem.name}`)
	console.log(`  input : ${caseItem.input}`)
	console.log(`  output: ${output}`)
}
console.log(`\nCLI comparison: ${reportOk ? 'all expected outputs matched' : 'mismatch (see above)'}`)
console.log('Real-DOM comparison page: open support/demo.html directly, or run: node support/demo.mjs --serve')

// ---------------------------------------------------------------------------
// Optional local static server for support/demo.html (zero dependencies).
// ---------------------------------------------------------------------------
if (process.argv.includes('--serve')) {
	const portArg = process.argv.find(arg => arg.startsWith('--port='))
	const port = Number(portArg ? portArg.split('=')[1] : (process.env.PORT || 8765))
	const host = process.env.HOST || '127.0.0.1'

	const mime = {
		'.html': 'text/html; charset=utf-8',
		'.js': 'text/javascript; charset=utf-8',
		'.mjs': 'text/javascript; charset=utf-8',
		'.css': 'text/css; charset=utf-8',
		'.json': 'application/json; charset=utf-8',
		'.svg': 'image/svg+xml',
		'.png': 'image/png',
		'.ico': 'image/x-icon'
	}

	const server = http.createServer(async (req, res) => {
		try {
			const url = new URL(req.url, `http://${host}:${port}`)
			let pathname = decodeURIComponent(url.pathname)

			if (pathname === '/') pathname = '/support/demo.html'

			const filePath = normalize(join(root, pathname))
			if (!filePath.startsWith(root)) {
				res.writeHead(403, {'content-type': 'text/plain; charset=utf-8'})
				res.end('403 Forbidden')
				return
			}

			const data = await readFile(filePath)
			res.writeHead(200, {
				'content-type': mime[extname(filePath)] || 'application/octet-stream',
				'cache-control': 'no-cache'
			})
			res.end(data)
		}
		catch (error) {
			res.writeHead(404, {'content-type': 'text/plain; charset=utf-8'})
			res.end('404 Not Found: ' + (error && error.message ? error.message : String(error)))
		}
	})

	server.on('error', (error) => {
		console.error(`\nFailed to start demo server on ${host}:${port}: ${error.message}`)
		if (error && error.code === 'EPERM')
			console.error('Local port binding is blocked by the sandbox. You can open support/demo.html directly in a browser (it uses the bundled support/stylis.bundle.js).')
		process.exit(1)
	})

	server.listen(port, host, () => {
		console.log(`\nDemo page serving the repo at http://${host}:${port}/support/demo.html`)
		console.log('Press Ctrl+C to stop.')
	})
}
