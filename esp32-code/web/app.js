'use strict';

// Verbindung zur Kamera über einen WebSocket (/ws):
//   Kamera -> Browser  binär: 4 Byte Kopf (Byte 0: 0 = Vorschau, 1 = Foto) + 10000 Byte Bild (2 Bit pro Pixel)
//   Kamera -> Browser  Text:  Zustand als JSON (Modus, Akku, Bildeinstellungen)
//   Browser -> Kamera  Text:  "photo", "flash", "sleep", "reset" oder "set <name> <wert>"

const SIZE = 200;
const HEADER = 4;
const SEND_INTERVAL = 40;       // Regler höchstens alle 40 ms senden
const SILENCE_LIMIT = 4000;     // so lange ohne Nachricht -> neu verbinden

const $ = id => document.getElementById(id);
const canvas = $('view');
const buttons = [...document.querySelectorAll('button[data-command]')];
const sliders = [...document.querySelectorAll('input[type=range]')];

// ---------------------------------------------------------------- Bild zeichnen

// Farbcodes des E-Papers: 0 Schwarz, 1 Weiß, 2 Gelb, 3 Rot (hier als ABGR)
const COLORS = [0xff000000, 0xffffffff, 0xff00ffff, 0xff0000ff];

// Jedes Byte enthält 4 Pixel. Die Tabelle liefert sie fertig ausgepackt.
const UNPACK = new Uint32Array(256 * 4);
for (let byte = 0; byte < 256; byte++) {
    for (let i = 0; i < 4; i++) UNPACK[byte * 4 + i] = COLORS[(byte >> (6 - 2 * i)) & 3];
}

const context = canvas.getContext('2d', { alpha: false });
const image = context.createImageData(SIZE, SIZE);
const pixels = new Uint32Array(image.data.buffer);

let latest = null;              // neuestes, noch nicht gezeichnetes Bild
let drawn = 0;                  // gezeichnete Bilder seit der letzten Messung
let fps = 0;

function show(frame) {
    if (!latest) requestAnimationFrame(draw);
    latest = frame;
}

function draw() {
    for (let i = 0, p = 0; i < latest.length; i++) {
        const entry = latest[i] * 4;
        pixels[p++] = UNPACK[entry];
        pixels[p++] = UNPACK[entry + 1];
        pixels[p++] = UNPACK[entry + 2];
        pixels[p++] = UNPACK[entry + 3];
    }
    latest = null;
    context.putImageData(image, 0, 0);
    drawn++;
}

function fitCanvas() {
    const space = canvas.parentElement.clientWidth - 24;
    const scale = Math.max(1, Math.floor(space * devicePixelRatio / SIZE));
    canvas.style.width = `${scale * SIZE / devicePixelRatio}px`;
}

// ---------------------------------------------------------------- Zustand anzeigen

let mode = 'offline';
let problem = '';
let printStart = 0;
let printTime = 0;

const MESSAGES = {
    offline: 'Verbindung getrennt, verbinde neu…',
    live: 'Live',
    capture: 'Foto wird aufgenommen…',
    print: 'E-Paper wird beschrieben…',
    sleep: 'Kamera schläft. Zum Aufwecken den Auslöser drücken.',
};

const PROBLEMS = {
    nodisplay: 'Kein E-Paper erkannt. Aufstecken und noch einmal auslösen.',
    nocamera: 'Kamera antwortet nicht. Steckt das Kamerakabel richtig?',
};

function setMode(nextMode, nextProblem = '') {
    mode = nextMode;
    problem = nextProblem;
    for (const button of buttons) button.disabled = mode !== 'live';
    for (const slider of sliders) slider.disabled = mode === 'offline' || mode === 'sleep';
    updateStatus();
}

function updateStatus() {
    const status = $('status');
    status.classList.toggle('problem', problem !== '' || mode === 'offline' || mode === 'sleep');
    status.textContent = PROBLEMS[problem] ?? MESSAGES[mode];
    if (mode === 'live' && !problem && fps) status.textContent = `Live · ${fps} Bilder/s`;

    const progress = $('progress');
    progress.hidden = mode !== 'print';
    if (mode === 'print') {
        const elapsed = performance.now() - printStart;
        progress.value = Math.min(99, 100 * elapsed / printTime);
        const left = Math.ceil((printTime - elapsed) / 1000);
        if (left > 0) status.textContent = `E-Paper wird beschrieben, noch ${left} s`;
    }
}

function applyState(state) {
    if (state.mode === 'print') {
        printTime = state.printMs;
        printStart = performance.now() - state.elapsedMs;
    }
    setMode(state.mode, state.problem);

    $('battery').hidden = !state.battery;
    if (state.battery) $('battery').textContent = `🔋 ${state.battery.percent} % (${state.battery.volts.toFixed(2)} V)`;

    // Wer gerade einen Regler zieht, soll ihn nicht unter dem Finger verschoben bekommen.
    if (performance.now() - lastInput < 1500) return;
    for (const slider of sliders) {
        slider.value = state.settings[slider.name];
        showValue(slider);
    }
}

// ---------------------------------------------------------------- Bedienung

let lastInput = -Infinity;
const unsent = new Map();       // Reglername -> Wert, der noch gesendet werden muss
let sendTimer = 0;

function showValue(slider) {
    slider.parentElement.querySelector('output').textContent = `${slider.value} %`;
}

function sendSliders() {
    sendTimer = 0;
    for (const [name, value] of unsent) send(`set ${name} ${value}`);
    unsent.clear();
}

for (const slider of sliders) {
    showValue(slider);
    slider.addEventListener('input', () => {
        lastInput = performance.now();
        showValue(slider);
        unsent.set(slider.name, slider.value);
        sendTimer ||= setTimeout(sendSliders, SEND_INTERVAL);
    });
}

for (const button of buttons) {
    button.addEventListener('click', () => {
        lastInput = -Infinity;
        send(button.dataset.command);
    });
}

// ---------------------------------------------------------------- Verbindung

let socket = null;
let lastMessage = 0;

function send(text) {
    if (socket?.readyState === WebSocket.OPEN) socket.send(text);
}

function connect() {
    if (socket || document.hidden) return;
    const ws = socket = new WebSocket(`ws://${location.host}/ws`);
    ws.binaryType = 'arraybuffer';
    lastMessage = performance.now();
    ws.onmessage = ({ data }) => {
        lastMessage = performance.now();
        if (typeof data === 'string') return applyState(JSON.parse(data));
        // Nach dem Auslösen kann noch ein Vorschaubild unterwegs sein. Es soll das Foto nicht überdecken.
        const isPhoto = new Uint8Array(data)[0] === 1;
        if (isPhoto || mode === 'live') show(new Uint8Array(data, HEADER));
    };
    ws.onclose = () => { if (socket === ws) disconnect(); };
}

function disconnect() {
    const old = socket;
    socket = null;
    old?.close();
    if (mode !== 'sleep') setMode('offline');
}

// Einmal pro Sekunde: Bildrate anzeigen, tote Verbindung erkennen, neu verbinden.
let lastTick = performance.now();
setInterval(() => {
    const now = performance.now();
    fps = Math.round(drawn * 1000 / (now - lastTick));
    drawn = 0;
    lastTick = now;
    updateStatus();
    if (socket && now - lastMessage > SILENCE_LIMIT) disconnect();
    if (!socket) connect();
}, 1000);

// Im Hintergrund keine Bilder anfordern, das spart Akku auf beiden Seiten.
document.addEventListener('visibilitychange', () => document.hidden ? disconnect() : connect());
addEventListener('resize', fitCanvas);

fitCanvas();
connect();
