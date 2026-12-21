// Textures and models an effect can use by file name: the demo's, and the ones added over MCP,
// which are kept next to the effects.

import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

const MAX_IMAGE_BYTES = 8 * 1024 * 1024;
const MAX_IMAGE_SIZE = 8192;

// What the file names do not say.
const NOTES = {
  'smoke_5x5.png': 'a puff of smoke that swirls and dissolves; grey with alpha: AlphaBlend, lit',
  'flame_8x8.png': 'a licking tongue of fire, loops; with alpha: Additive',
  'explosion_8x6.png': 'a fiery explosion that burns out into dark smoke; with alpha: AlphaBlend, playback OverLifetime',
  'fireball_5x4.png': 'a bright orange blast; with alpha: AlphaBlend or Additive, playback OverLifetime',
  'teal_burst_8x8.jpg': 'a cyan magical burst of sparks on black: Additive only, playback OverLifetime',
  'heat_haze.png': 'a distortion map for the blend mode Distortion: hot air over a fire, distortionStrength about 0.03',
  'crystal.fbx': 'a blue crystal shard, about 1 unit tall, with its own texture',
  'rock.fbx': 'a grey stone, about 1 unit wide, with its own texture',
};

// { width, height, type } of a PNG or JPEG file, or null for anything else.
export function readImageInfo(bytes) {
  const png = [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a];
  if (bytes.length > 24 && png.every((byte, i) => bytes[i] === byte)) {
    return { type: 'png', width: bytes.readUInt32BE(16), height: bytes.readUInt32BE(20) };
  }
  if (bytes.length > 4 && bytes[0] === 0xff && bytes[1] === 0xd8) {
    // The size is in the start-of-frame segment (C0..CF but for the tables C4, C8, CC).
    for (let at = 2; at + 9 < bytes.length && bytes[at] === 0xff;) {
      const marker = bytes[at + 1];
      if (marker >= 0xc0 && marker <= 0xcf && ![0xc4, 0xc8, 0xcc].includes(marker)) {
        return { type: 'jpg', width: bytes.readUInt16BE(at + 7), height: bytes.readUInt16BE(at + 5) };
      }
      at += 2 + bytes.readUInt16BE(at + 2);
    }
  }
  return null;
}

// A PNG file of raw RGBA pixels, for images that were made in memory and have no file.
export function encodePng(width, height, pixels) {
  const chunk = (type, data) => {
    const body = Buffer.concat([Buffer.from(type, 'latin1'), data]);
    const length = Buffer.alloc(4);
    length.writeUInt32BE(data.length);
    const crc = Buffer.alloc(4);
    crc.writeUInt32BE(zlib.crc32(body));
    return Buffer.concat([length, body, crc]);
  };
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0);
  header.writeUInt32BE(height, 4);
  header.set([8, 6, 0, 0, 0], 8); // 8 bits, RGBA
  // Every row starts with its filter: 0, none.
  const rows = Buffer.alloc((width * 4 + 1) * height);
  for (let y = 0; y < height; ++y) pixels.copy(rows, (width * 4 + 1) * y + 1, width * 4 * y, width * 4 * (y + 1));
  const signature = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
  return Buffer.concat([signature, chunk('IHDR', header), chunk('IDAT', zlib.deflateSync(rows)), chunk('IEND', Buffer.alloc(0))]);
}

export class AssetLibrary {
  // `texturesDir` is where saveTexture puts new textures.
  constructor(assetsDir, texturesDir) {
    this.texturesDir = texturesDir;
    this.textures = new Map(); // file name -> { name, bytes, width, height, note?, frames? }
    this.meshes = new Map();   // file name -> { name, bytes, note? }
    this.fields = new Map();   // .fga file name -> { name, bytes }: only those found in effects

    for (const dir of [path.join(assetsDir, 'textures'), texturesDir]) {
      for (const file of listFiles(dir)) {
        const bytes = fs.readFileSync(path.join(dir, file));
        if (readImageInfo(bytes)) this.#addTexture(file, bytes);
      }
    }
    for (const file of listFiles(path.join(assetsDir, 'models'))) {
      if (file.endsWith('.fbx')) this.#addMesh(file, fs.readFileSync(path.join(assetsDir, 'models', file)));
    }
  }

  #addTexture(name, bytes) {
    const { width, height } = readImageInfo(bytes);
    const texture = { name, bytes, width, height, note: NOTES[name] };
    // "smoke_5x5.png" is a flipbook of 5 columns and 5 rows.
    const grid = /_(\d+)x(\d+)\.\w+$/.exec(name);
    if (grid && width % grid[1] === 0 && height % grid[2] === 0) {
      texture.frames = { width: width / grid[1], height: height / grid[2], count: grid[1] * grid[2] };
    }
    this.textures.set(name, texture);
    return texture;
  }

  #addMesh(name, bytes) {
    this.meshes.set(name, { name, bytes, note: NOTES[name] });
  }

  // Keep a file found in an effect under its name, so the effect can be written again. Another
  // file of the same name gets a new name, which is returned.
  keepTexture(name, bytes) {
    // Made in memory: a name without an extension.
    return this.#keep(this.textures, path.extname(name) ? name : `${name || 'texture'}.png`, bytes, (n, b) => this.#addTexture(n, b));
  }

  keepMesh(name, bytes) {
    return this.#keep(this.meshes, name || 'mesh.fbx', bytes, (n, b) => this.#addMesh(n, b));
  }

  keepField(name, bytes) {
    return this.#keep(this.fields, name || 'field.fga', bytes, (n, b) => this.fields.set(n, { name: n, bytes: b }));
  }

  #keep(known, name, bytes, add) {
    for (const asset of known.values()) if (asset.bytes.equals(bytes)) return asset.name;
    const extension = path.extname(name);
    const stem = name.slice(0, name.length - extension.length);
    for (let i = 1; ; ++i) {
      const candidate = i === 1 ? name : `${stem}-${i}${extension}`;
      if (known.has(candidate)) continue;
      add(candidate, bytes);
      return candidate;
    }
  }

  // Adds an image file and saves it for later sessions.
  saveTexture(name, bytes) {
    const info = readImageInfo(bytes);
    if (!info) throw new Error('the data is not a PNG or JPEG image');
    if (bytes.length > MAX_IMAGE_BYTES || Math.max(info.width, info.height) > MAX_IMAGE_SIZE) {
      throw new Error(`the image is too big: at most ${MAX_IMAGE_BYTES >> 20} MB and ${MAX_IMAGE_SIZE} pixels a side`);
    }
    const stem = name.replace(/\.(png|jpe?g)$/i, '').replace(/[^\p{L}\p{N}_-]+/gu, '_').slice(0, 60) || 'texture';
    const file = `${stem}.${info.type}`;
    const known = this.textures.get(file);
    if (known && !fs.existsSync(path.join(this.texturesDir, file))) {
      throw new Error(`"${file}" is already the name of another texture: choose another name`);
    }
    fs.mkdirSync(this.texturesDir, { recursive: true });
    fs.writeFileSync(path.join(this.texturesDir, file), bytes);
    return this.#addTexture(file, bytes);
  }
}

function listFiles(dir) {
  return fs.existsSync(dir) ? fs.readdirSync(dir).filter((file) => fs.statSync(path.join(dir, file)).isFile()) : [];
}
