// Original pixel lettering and skyline. The static scenery is redrawn only on resize.
function randomStream(seed) {
  return () => {
    seed = (Math.imul(1664525, seed) + 1013904223) >>> 0;
    return seed / 4294967296;
  };
}

function drawTitle() {
  const ctx = document.querySelector('#logo').getContext('2d');
  const letters = {
    B: ['1111110', '1100011', '1100011', '1111110', '1100011', '1100011', '1111110'],
    E: ['111111', '110000', '110000', '111110', '110000', '110000', '111111'],
    A: ['0111110', '1100011', '1100011', '1111111', '1100011', '1100011', '1100011'],
    T: ['111111', '001100', '001100', '001100', '001100', '001100', '001100'],
    R: ['1111110', '1100011', '1100011', '1111110', '1101100', '1100110', '1100011'],
    U: ['1100011', '1100011', '1100011', '1100011', '1100011', '1100011', '0111110'],
    S: ['0111111', '1100000', '1100000', '0111110', '0000011', '0000011', '1111110'],
    H: ['1100011', '1100011', '1100011', '1111111', '1100011', '1100011', '1100011'],
  };
  const blocks = [];
  let left = 38;
  for (const letter of 'BEAT RUSH') {
    if (letter === ' ') {
      left += 8;
      continue;
    }
    const glyph = letters[letter];
    glyph.forEach((row, y) =>
      [...row].forEach((bit, x) => {
        if (bit === '1') blocks.push([left + x * 4, 7 + y * 6, left > 155]);
      })
    );
    left += glyph[0].length * 4 + 4;
  }
  function layer(offset, pad, fill) {
    for (const [x, y, hot] of blocks) {
      for (let i = -pad; i < 6 + pad; i++) {
        const row = y + i;
        ctx.fillStyle = typeof fill === 'function' ? fill(row, hot) : fill;
        ctx.fillRect(x + Math.floor((26 - row) / 5), row + offset, 4 + pad * 2, 1);
      }
    }
  }
  for (const flip of [false, true]) {
    ctx.save();
    if (flip) {
      ctx.translate(326, 0);
      ctx.scale(-1, 1);
    }
    ['#ffe888', '#ff9945', '#ff4c57'].forEach((color, i) => {
      ctx.fillStyle = color;
      const x = 2 + i * 6;
      ctx.fillRect(x, 20 + i * 8, 40 - x, 4);
      ctx.fillRect(x + 4, 24 + i * 8, 36 - x, 2);
    });
    ctx.restore();
  }
  layer(7, 4, '#120c2c');
  layer(0, 4, '#120c2c');
  layer(5, 2, '#762351');
  layer(3, 1, '#a13348');
  layer(0, 1, '#280e31');
  layer(1, 0, '#ff4619');
  layer(0, 0, (y, hot) =>
    hot
      ? y < 10
        ? '#fff9bb'
        : y < 19
        ? '#ffeb73'
        : y < 28
        ? '#ffd344'
        : y < 38
        ? '#ff9b2d'
        : '#ff682c'
      : y < 26
      ? '#fffdf4'
      : y < 38
      ? '#ffe9e2'
      : '#ffc5bf'
  );
}

function drawSky(canvas, w, h) {
  const random = randomStream(826);
  const pixel = Math.max(1.5, Math.min(w / 220, h / 330));
  const width = (canvas.width = Math.ceil(w / pixel));
  const height = (canvas.height = Math.ceil(h / pixel));
  const ctx = canvas.getContext('2d');
  const horizon = Math.round(height * 0.6);
  const center = width / 2;
  const rect = (color, x, y, a, b) => {
    ctx.fillStyle = color;
    ctx.fillRect(Math.floor(x), Math.floor(y), Math.ceil(a), Math.ceil(b));
  };
  const sky = ctx.createLinearGradient(0, 0, 0, height);
  for (const [pos, color] of [
    [0, '#0c0a28'],
    [0.19, '#2d175a'],
    [0.34, '#76307e'],
    [0.46, '#e05279'],
    [0.59, '#ffa659'],
    [0.63, '#4d215e'],
    [0.76, '#1b113a'],
    [1, '#0c0921'],
  ])
    sky.addColorStop(pos, color);
  rect(sky, 0, 0, width, height);
  for (let i = 0; i < width * 0.55; i++) {
    const x = random() * width,
      y = random() * height * 0.42;
    rect(random() < 0.5 ? '#ffd9bc88' : '#dac9ff66', x, y, 1, 1);
    if (random() < 0.07) {
      rect('#ffe2bc', x - 1, y, 3, 1);
      rect('#ffffdc', x, y - 2, 1, 5);
    }
  }
  const sunY = Math.round(height * 0.515);
  const radius = Math.round(Math.min(height * 0.14, width * 0.23));
  const glow = ctx.createRadialGradient(center, sunY, 0, center, sunY, radius * 2);
  glow.addColorStop(0, '#ffbb52');
  glow.addColorStop(1, '#ff843000');
  rect(glow, 0, 0, width, height);
  const sun = ctx.createLinearGradient(0, sunY - radius, 0, sunY + radius);
  sun.addColorStop(0, '#fff398');
  sun.addColorStop(0.55, '#ffad38');
  sun.addColorStop(1, '#ff4050');
  for (let row = -radius; row <= radius; row++) {
    if (row > -radius * 0.25 && (row + radius) % 6 < 1 + Math.floor((row / radius + 0.25) * 3)) continue;
    const half = Math.round(Math.sqrt(radius * radius - row * row));
    rect(sun, center - half, sunY + row, half * 2, 1);
  }
  // Stepped, side-lit cloud banks.
  for (let i = 0; i < 26; i++) {
    const x = random() * width;
    const base = height * (0.27 + random() * 0.26);
    if (Math.abs(x - center) < radius * 1.3) continue;
    const length = 10 + random() * width * 0.12;
    const color = base > height * 0.4 ? '#b23976' : '#592475';
    for (let j = 0; j < 10; j++) {
      const top = base - random() * length * 0.16;
      rect(color, x + random() * length * 0.6, top, length * 0.4, base - top + 1);
    }
    rect('#ff907989', x - 4, base + 1, length + 8, 1);
    rect('#ff998078', x + 8, base + 4, length * 0.45, 1);
  }
  // Distant hills and three independently generated building silhouettes.
  for (let x = 0; x < width; x++) {
    const edge = Math.min(1, Math.abs(x - center) / (width * 0.4));
    const y =
      horizon - height * (0.045 + edge * 0.12 + 0.018 * Math.sin(x * 0.06) + 0.009 * Math.cos(x * 0.18));
    rect('#843366', x, y, 1, horizon - y + 5);
  }
  const windows = ['#ffaf68', '#ed607c', '#9574da', '#66d6d1', '#854fb5'];
  for (let depth = 0; depth < 3; depth++) {
    const wall = ['#672968', '#351955', '#150f32'][depth];
    const side = ['#81376e', '#492166', '#241643'][depth];
    for (let x = -4; x < width; ) {
      const edge = Math.min(1, Math.abs(x - center) / (width * 0.44));
      const bw = Math.floor(5 + depth * 4 + random() * 12);
      const size = height * (0.015 + random() * 0.064 + edge * (0.08 + random() * 0.19) - depth * 0.024);
      const y = horizon - Math.floor(size);
      if (Math.abs(x - center) < radius * 0.7 && y < horizon - radius * 0.22) {
        x += bw;
        continue;
      }
      const end = horizon + Math.floor(height * 0.06);
      rect(wall, x, y, bw, end - y);
      rect(side, x, y, Math.ceil(bw * 0.23), end - y);
      if (random() > 0.4) {
        rect(wall, x + 2, y - 3, bw * 0.55, 4);
        const antenna = Math.floor(random() * 18);
        rect(wall, x + 4, y - antenna, 1, antenna);
        rect('#ff7969', x + 4, y - antenna, 1, 1);
      }
      const glowColor = windows[Math.floor(random() * windows.length)];
      for (let wy = y + 3; wy < horizon; wy += 4) {
        for (let wx = x + 2; wx < x + bw - 1; wx += 3) {
          if (random() < 0.36) rect(glowColor, wx, wy, 1, 2);
        }
      }
      if (depth === 2 && random() < 0.45) {
        rect('#d54d92', x + 1, y, 2, size * 0.65);
        rect('#ffb096', x + 1, y, 1, size * 0.65);
      }
      x += bw + Math.floor(random() * 3);
    }
  }
  const floor = Math.floor(height * 0.655);
  for (let y = floor; y < height; y++) {
    const t = (y - floor) / (height - floor);
    ctx.globalAlpha = 0.55 - 0.4 * t;
    if (Math.floor(14 * Math.sqrt(t)) !== Math.floor(14 * Math.sqrt(t + 1 / (height - floor))))
      rect('#853796', 0, y, width, 1);
    for (let i = -18; i <= 18; i++) rect('#8336a0', center + i * (0.035 + 0.128 * t) * width, y, 1, 1);
  }
  ctx.globalAlpha = 1;
}
