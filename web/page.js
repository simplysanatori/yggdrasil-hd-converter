'use strict';
const $ = id => document.getElementById(id);
const TITLE = '0004000000199200';
const PAKS = ['pakchunk0-WindowsNoEditor.pak', 'pakchunk1-WindowsNoEditor.pak'];
const program = URL.createObjectURL(new Blob([$('maker').textContent], {type: 'text/javascript'}));
const picked = {game: null, paks: {}};
let workers = [], running = false;

const size = n => n >= 1e9 ? (n / 1e9).toFixed(1) + ' GB' : Math.max(1, Math.round(n / 1e6)) + ' MB';

// ---- picking the files -----------------------------------------------------------------------

function refresh() {
  $('gameState').textContent = picked.game ? `${picked.game.name}, ${size(picked.game.size)}` : '';
  const missing = PAKS.filter(name => !picked.paks[name]);
  const none = missing.length === PAKS.length;
  $('pakState').textContent = none ? '' : missing.length ? 'Still missing: ' + missing[0] : 'Both files found.';
  const nothing = !$('textures').checked && !voices();
  $('start').disabled = running || !picked.game || missing.length > 0 || nothing;
}

const voices = () => document.querySelector('input[name=voices]:checked').value;

function takePaks(files) {
  const found = [...files].filter(f => PAKS.includes(f.name));
  for (const f of found) picked.paks[f.name] = f;
  refresh();
  $('pakState').classList.toggle('bad', !found.length);
  if (!found.length && files.length) $('pakState').textContent = "Those two files aren't in there.";
}

$('game').onchange = e => { if (e.target.files.length) picked.game = e.target.files[0]; refresh(); };
$('folder').onchange = e => takePaks(e.target.files);
$('paks').onchange = e => takePaks(e.target.files);
$('textures').onchange = refresh;
for (const r of document.querySelectorAll('input[name=voices]')) r.onchange = refresh;
if (!('webkitdirectory' in HTMLInputElement.prototype)) $('folderPick').hidden = true;
// Without a type, Android's file button also offers to record something and asks for the microphone.
if (/Android/.test(navigator.userAgent)) $('game').accept = $('paks').accept = 'application/octet-stream';

// ---- making the files ------------------------------------------------------------------------

// Runs one job in its own worker. Resolves with everything it made.
function run(what, options, progress) {
  return new Promise((resolve, reject) => {
    const made = {files: new Map(), patch: [], places: {}, skipped: []};
    const worker = new Worker(program);
    workers.push(worker);
    worker.onerror = e => reject(new Error(e.message || "The browser can't run this page. Try Chrome."));
    worker.onmessage = ({data}) => {
      if (data.expect) progress(0, data.expect);
      if (data.file) { made.files.set(data.file, {blob: data.blob, crc: data.crc}); progress(1, 0); }
      if ('patch' in data) made.patch.push({at: data.patch, blob: data.blob});
      if (data.place) made.places[data.place.split('/').pop()] = data.at;
      if (data.log && data.log.startsWith('Skipped')) made.skipped.push(data.log);
      if (data.error) { worker.terminate(); reject(new Error(data.error)); }
      if (data.done) { worker.terminate(); resolve(made); }
    };
    worker.postMessage({what, options, game: picked.game, paks: PAKS.map(name => picked.paks[name])});
  });
}

function step(title) {
  let done = 0, all = 0;
  $('step').textContent = title;
  $('bar').removeAttribute('value');
  return (more, expected) => {
    done += more; all += expected;
    if (!done) return;
    $('bar').max = all;
    $('bar').value = Math.min(done, all);
    $('step').textContent = `${title}: ${Math.min(done, all)} of ${all}`;
  };
}

async function makeTextures() {
  const cores = navigator.hardwareConcurrency || 2, small = (navigator.deviceMemory || 8) < 4;
  const parts = small ? 1 : Math.min(4, Math.max(1, cores - 1));
  const progress = step('Making the textures');
  const jobs = [];
  for (let i = 1; i <= parts; i++) jobs.push(run('textures', parts > 1 ? ['--part', String(i), '--parts', String(parts)] : [], progress));
  const all = await Promise.all(jobs);
  return {files: new Map(all.flatMap(m => [...m.files])), skipped: all.flatMap(m => m.skipped)};
}

function finish() {
  for (const w of workers) w.terminate();
  workers = [];
  running = false;
  $('work').hidden = true;
  refresh();
}

$('stop').onclick = finish;
$('start').onclick = async () => {
  running = true;
  refresh();
  $('failed').hidden = $('results').hidden = true;
  $('work').hidden = false;
  clearSaves();
  const language = voices(), skipped = [];
  let lock = null;
  try {
    try { lock = await navigator.wakeLock.request('screen'); } catch {}
    if ($('textures').checked) {
      const made = await makeTextures();
      skipped.push(...made.skipped);
      offerTextures(made);
    }
    if (language) {
      const made = await run('voices', ['--voices', language], step('Making the films'));
      skipped.push(...made.skipped);
      offerVoices(made, language);
    }
  } catch (e) {
    $('error').textContent = e.message;
    $('failed').hidden = false;
  }
  if (lock) lock.release();
  $('skippedBox').hidden = !skipped.length;
  $('skippedTitle').textContent = `${skipped.length} left out`;
  $('skipped').textContent = skipped.join('\n');
  $('results').hidden = !$('saves').children.length;
  finish();
  ($('failed').hidden ? $('results') : $('failed')).scrollIntoView({behavior: 'smooth'});
};

// ---- saving ----------------------------------------------------------------------------------

function clearSaves() {
  for (const b of $('saves').querySelectorAll('button')) URL.revokeObjectURL(b.dataset.url);
  $('saves').replaceChildren();
}

function offer(title, blob, name, help) {
  const box = document.createElement('div'), button = document.createElement('button'), text = document.createElement('p');
  box.className = 'save';
  button.textContent = `${title} (${size(blob.size)})`;
  button.dataset.url = URL.createObjectURL(blob);
  button.dataset.name = name;
  button.onclick = () => {
    const a = document.createElement('a');
    a.href = button.dataset.url;
    a.download = name;
    document.body.append(a);
    a.click();
    a.remove();
  };
  text.className = 'soft';
  text.innerHTML = help;
  box.append(button, text);
  $('saves').append(box);
}

function offerTextures(made) {
  offer('Save the HD textures', zip(made.files, `load/textures/${TITLE}/`), 'yggdrasil-hd-textures.zip',
    'Unpack it in the Azahar folder and turn on <b>Use custom textures</b>.');
}

function offerVoices(made, language) {
  const name = `yggdrasil-dub-${language}`, films = made.files;
  offer('Save the voices as a mod', zip(films, `load/mods/${TITLE}/`), name + '.zip',
    'Unpack it in the Azahar folder. Works together with the English translation.');
  // Without a type, Chrome on Android adds .txt to the name.
  offer('Save the voices as an xdelta patch', new Blob(made.patch.sort((a, b) => a.at - b.at).map(p => p.blob), {type: 'application/octet-stream'}), name + '.xdelta',
    'For the same <code>.3ds</code> file you picked here, in an app like UniPatcher.');
  const parts = [];
  let at = 0;
  for (const [path, f] of [...films].sort((a, b) => place(a) - place(b))) {
    parts.push(picked.game.slice(at, place([path])), f.blob);
    at = place([path]) + f.blob.size;
  }
  parts.push(picked.game.slice(at));
  const dot = picked.game.name.lastIndexOf('.');
  offer('Save the patched 3DS game', new Blob(parts, {type: 'application/octet-stream'}), `${picked.game.name.slice(0, dot)} (${language === 'en' ? 'English' : 'Japanese'} voices)${picked.game.name.slice(dot)}`,
    'Your game with the voices already in it, for emulators.');
  function place([path]) { return made.places[path.split('/').pop()]; }
}

// A zip without packing: the pictures and films are packed already.
function zip(files, folder) {
  const parts = [], index = [];
  let at = 0, indexSize = 0;
  const record = (signature, fields) => {
    const b = new DataView(new ArrayBuffer(4 + fields.reduce((n, f) => n + f[0], 0)));
    b.setUint32(0, signature, true);
    let p = 4;
    for (const [bytes, value] of fields) { bytes === 2 ? b.setUint16(p, value, true) : b.setUint32(p, value, true); p += bytes; }
    return b.buffer;
  };
  const DATE = 0x21;                            // 1 January 1980
  for (const [path, {blob, crc}] of files) {
    const name = new TextEncoder().encode(folder + path);
    const shared = [[2, 20], [2, 0x800], [2, 0], [2, 0], [2, DATE], [4, crc], [4, blob.size], [4, blob.size], [2, name.length], [2, 0]];
    parts.push(record(0x04034b50, shared), name, blob);
    index.push(record(0x02014b50, [[2, 20], ...shared, [2, 0], [2, 0], [2, 0], [4, 0], [4, at]]), name);
    indexSize += 46 + name.length;
    at += 30 + name.length + blob.size;
  }
  const end = record(0x06054b50, [[2, 0], [2, 0], [2, files.size], [2, files.size], [4, indexSize], [4, at], [2, 0]]);
  return new Blob([...parts, ...index, end], {type: 'application/zip'});
}

refresh();
