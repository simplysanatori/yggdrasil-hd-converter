// Runs the program on the files the person picked. They are read in place; nothing is uploaded.
onmessage = async ({data}) => {
  let last = '';
  const log = text => { last = text; postMessage({log: text}); };
  try {
    const maker = await Maker({
      print: log, printErr: log,
      expect: count => postMessage({expect: count}),
      takeFile: (path, bytes, crc) => postMessage({file: path.replace(/^\/out\//, ''), blob: new Blob([bytes]), crc}),
      takePatch: (at, bytes) => postMessage({patch: at, blob: new Blob([bytes])}),
      takePlace: (name, at) => postMessage({place: name, at}),
    });
    for (const [folder, files] of [['/ds', [data.game]], ['/pc', data.paks]]) {
      maker.FS.mkdir(folder);
      maker.FS.mount(maker.WORKERFS, {files}, folder);
    }
    const code = maker.callMain([data.what, '--3ds', '/ds/' + data.game.name, '--pc', '/pc', '--out', '/out', '--threads', '1', ...data.options]);
    postMessage(code === 1 ? {error: last} : {done: true});
  } catch (e) {
    postMessage({error: /memory|allocat/i.test(e) ? 'The browser ran out of memory. Close other tabs and try again.' : String(e)});
  }
};
