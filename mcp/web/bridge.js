// Added to the editor's page by the MCP server (lib/editor-link.mjs): carries out its commands
// with the editor's automation functions (editor/src/EditorAutomation.cpp).

(() => {
  const STEP_SECONDS = 1 / 30;
  const TILE = 384; // pixels a side of one picture of a preview

  const editor = () => window.particlesEditor;

  function framing(canvas) {
    // The middle square: what editorFrameSystem fits the effect into.
    const side = Math.min(canvas.width, canvas.height);
    return [(canvas.width - side) / 2, (canvas.height - side) / 2, side, side];
  }

  // What changed against the empty stage: for models that cannot see pictures, and as a check.
  function measure(pixels, empty) {
    let covered = 0;
    let burnt = 0;
    const sum = [0, 0, 0];
    for (let i = 0; i < pixels.length; i += 4) {
      const change = Math.abs(pixels[i] - empty[i]) + Math.abs(pixels[i + 1] - empty[i + 1]) + Math.abs(pixels[i + 2] - empty[i + 2]);
      if (change < 24) continue;
      ++covered;
      for (let c = 0; c < 3; ++c) sum[c] += pixels[i + c];
      if (Math.min(pixels[i], pixels[i + 1], pixels[i + 2]) > 235) ++burnt;
    }
    const share = (count, total) => Math.round((1000 * count) / Math.max(total, 1)) / 10;
    return {
      coveredPercent: share(covered, pixels.length / 4),
      whitePercent: share(burnt, covered),
      averageColor: sum.map((value) => Math.round(value / Math.max(covered, 1))),
    };
  }

  const commands = {
    list: () => editor().editorListSystems(),
    save: ({ name }) => editor().editorSaveSystem(name),
    load: ({ xml, replace, position }) => editor().editorLoadSystem(xml, replace, position ?? null),
    remove: ({ name }) => editor().editorRemoveSystem(name),
    report: ({ message }) => editor().editorReport(message),

    frame: ({ name, center, radius, yaw, pitch }) =>
      editor().editorFrameSystem(name, center[0], center[1], center[2], radius, yaw, pitch),

    // Plays the effect from its start and takes a picture at each of `times` (seconds). It is
    // stepped here, not by the browser's frames: the same moments every time, faster than real
    // time, and also while the tab is hidden.
    preview: ({ name, center, radius, yaw, pitch, times }) => {
      const app = editor();
      const canvas = document.getElementById('viewport');
      if (!canvas.width || !canvas.height) throw new Error('the viewport has no size: is the browser window minimized?');
      if (!app.editorFrameSystem(name, center[0], center[1], center[2], radius, yaw, pitch)) {
        throw new Error(`there is no particle system "${name}" in the editor`);
      }

      const columns = Math.min(times.length, times.length === 4 ? 2 : 3);
      const sheet = document.createElement('canvas');
      sheet.width = columns * TILE;
      sheet.height = Math.ceil(times.length / columns) * TILE;
      const context = sheet.getContext('2d', { willReadFrequently: true });
      const take = (x, y) => context.drawImage(canvas, ...framing(canvas), x, y, TILE, TILE);

      app.editorRestartSystem(name);
      app.editorStep(0); // nothing is born in no time: the empty stage
      take(0, 0);
      const empty = context.getImageData(0, 0, TILE, TILE).data;

      let time = 0;
      const frames = times.map((target, index) => {
        while (time < target - STEP_SECONDS / 2) {
          app.editorStep(STEP_SECONDS);
          time += STEP_SECONDS;
        }
        const x = (index % columns) * TILE;
        const y = Math.floor(index / columns) * TILE;
        take(x, y);
        const frame = { time: target, ...measure(context.getImageData(x, y, TILE, TILE).data, empty) };
        context.font = '16px system-ui, sans-serif';
        context.fillStyle = '#000a';
        context.fillRect(x, y, 58, 24);
        context.fillStyle = '#fff';
        context.fillText(`${target} s`, x + 6, y + 17);
        return frame;
      });
      return { frames, image: sheet.toDataURL('image/jpeg', 0.88).split(',')[1], mimeType: 'image/jpeg' };
    },

    // Draws an SVG picture into a PNG file.
    rasterize: async ({ svg, width, height }) => {
      const url = URL.createObjectURL(new Blob([svg], { type: 'image/svg+xml' }));
      try {
        const image = new Image(width, height);
        image.src = url;
        await image.decode().catch(() => {
          throw new Error('the SVG cannot be drawn: check that it is complete, valid XML with xmlns="http://www.w3.org/2000/svg"');
        });
        const canvas = document.createElement('canvas');
        canvas.width = width;
        canvas.height = height;
        canvas.getContext('2d').drawImage(image, 0, 0, width, height);
        return canvas.toDataURL('image/png').split(',')[1];
      } finally {
        URL.revokeObjectURL(url);
      }
    },
  };

  async function answer({ id, command, parameters }) {
    let body;
    try {
      body = { id, result: (await commands[command](parameters)) ?? null };
    } catch (error) {
      body = { id, error: String(error?.message ?? error) };
    }
    await fetch('bridge/answer', { method: 'POST', body: JSON.stringify(body) });
  }

  // The application starts after the page: connect when its functions can be called.
  const waiting = setInterval(() => {
    if (!editor()?.editorIsReady?.()) return;
    clearInterval(waiting);
    // Reconnects by itself when the server is started again on the same port.
    const events = new EventSource(`bridge/events?page=${crypto.randomUUID()}`);
    events.onopen = () => commands.report({ message: 'Connected to the MCP server' });
    // One at a time, in order.
    let last = Promise.resolve();
    events.onmessage = (event) => {
      last = last.then(() => answer(JSON.parse(event.data))).catch((error) => console.error(error));
    };
  }, 200);
})();
