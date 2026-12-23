import { dotnet } from './_framework/dotnet.js'

// Lines to the page and to the server (its log is what the checks read)
const log = document.getElementById('log')
let last = Promise.resolve() // one after another, so the log keeps their order
const send = text => { log.textContent += text + '\n'; last = last.then(() => fetch('/log', { method: 'POST', body: text })) }
window.addEventListener('error', e => send('ERROR ' + e.message))
window.addEventListener('unhandledrejection', e => send('ERROR ' + (e.reason?.stack ?? e.reason)))
for (const kind of ['log', 'warn', 'error']) {
    const original = console[kind].bind(console)
    console[kind] = (...args) => { original(...args); send((kind === 'log' ? '' : kind.toUpperCase() + ' ') + args.join(' ')) }
}
const start = performance.now()
send('isolated ' + crossOriginIsolated + ', WebGPU ' + !!navigator.gpu)
try {
    const runtime = await dotnet.withModuleConfig({ canvas: document.getElementById('canvas') }).create()
    send(`runtime ready in ${(performance.now() - start).toFixed(0)} ms`)
    const file = await fetch('Sample.dll')
    if (file.ok) runtime.Module.FS.writeFile('/Sample.dll', new Uint8Array(await file.arrayBuffer()))
    // The game's pack, whole, into the module's file system (outside the WebAssembly memory)
    const pack = await fetch('Game.mpak')
    if (pack.ok) {
        const before = performance.now()
        const bytes = new Uint8Array(await pack.arrayBuffer())
        runtime.Module.FS.writeFile('/Game.mpak', bytes, { canOwn: true })
        send(`the pack: ${(bytes.length / 1048576).toFixed(0)} MB in ${(performance.now() - before).toFixed(0)} ms`)
    }
    const engine = new Promise(done => window.spikeDone = done)
    await runtime.runMain()
    if (pack.ok) await engine // the engine's part goes on in the frame loop
} catch (e) { send('ERROR ' + (e.stack ?? e)) }
send('PAGE DONE')
