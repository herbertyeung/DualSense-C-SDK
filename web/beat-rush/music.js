// All sound is synthesized locally. Musical events use the Web Audio clock.
class Soundtrack {
  constructor() {
    this.audio = new AudioContext({ latencyHint: 'interactive' });
    this.master = this.audio.createGain();
    this.master.gain.value = 0.68;
    const limiter = this.audio.createDynamicsCompressor();
    limiter.threshold.value = -13;
    limiter.ratio.value = 5;
    limiter.attack.value = 0.002;
    // Catch coincident hit and drum transients during compressor attack.
    const ceiling = this.audio.createWaveShaper();
    ceiling.curve = Float32Array.from({ length: 2049 }, (_, i) => {
      const x = i / 1024 - 1;
      const peak = Math.max(0, Math.abs(x) - 0.43);
      return Math.sign(x) * (Math.min(0.43, Math.abs(x)) + 0.23 * Math.tanh(peak / 0.23));
    });
    this.master.connect(limiter).connect(ceiling).connect(this.audio.destination);
    this.noise = this.audio.createBuffer(1, this.audio.sampleRate * 0.4, this.audio.sampleRate);
    const channel = this.noise.getChannelData(0);
    for (let i = 0; i < channel.length; i++) channel[i] = Math.random() * 2 - 1;
    this.bus = this.audio.createGain();
    this.bus.connect(this.master);
  }

  mute(muted) {
    this.master.gain.setTargetAtTime(muted ? 0 : 0.68, this.audio.currentTime, 0.008);
  }

  tone(at, hz, duration, level, type = 'sine', endHz = hz, attack = 0.003) {
    const osc = this.audio.createOscillator();
    osc.type = type;
    osc.frequency.setValueAtTime(hz, at);
    if (hz !== endHz) osc.frequency.exponentialRampToValueAtTime(endHz, at + duration * 0.62);
    this.envelope(osc, osc, at, duration, level, attack);
  }

  hiss(at, duration, level, cutoff) {
    const sound = this.audio.createBufferSource();
    sound.buffer = this.noise;
    const hp = this.audio.createBiquadFilter();
    hp.type = 'highpass';
    hp.frequency.value = cutoff;
    sound.connect(hp);
    this.envelope(sound, hp, at, duration, level, 0.001);
  }

  envelope(source, output, at, duration, level, attack) {
    const env = this.audio.createGain();
    env.gain.setValueAtTime(0, at);
    env.gain.linearRampToValueAtTime(level, at + attack);
    env.gain.exponentialRampToValueAtTime(0.0001, at + duration);
    output.connect(env).connect(this.bus);
    source.start(at);
    source.stop(at + duration + 0.005);
  }

  start(seed, chart) {
    this.bus.disconnect();
    this.bus = this.audio.createGain();
    this.bus.connect(this.master);
    this.beats = new Set(chart.map((note) => note.tick));
    this.seed = seed;
    this.step = -16;
    this.startTime = this.audio.currentTime + 2.08;
    this.schedule();
  }

  get time() {
    return this.audio.currentTime - this.startTime;
  }

  schedule() {
    while (this.step < 240 && this.step * 0.125 < this.time + 0.18) {
      const step = this.step++;
      const at = this.startTime + step * 0.125;
      if (at < this.audio.currentTime) continue;
      if (step < 0) {
        if (step % 4 === 0) {
          this.tone(at, step === -4 ? 1175 : 784, 0.12, 0.3, 'triangle');
          this.hiss(at, 0.06, 0.15, 4700);
        }
        continue;
      }
      if (step < 224) this.arrange(step, at);
    }
  }

  // A fast pitch drop gives the kick its attack. The slower tail carries the beat.
  kick(at, level) {
    const osc = this.audio.createOscillator();
    osc.frequency.setValueAtTime(235, at);
    osc.frequency.exponentialRampToValueAtTime(76, at + 0.032);
    osc.frequency.exponentialRampToValueAtTime(47, at + 0.19);
    const gain = this.audio.createGain();
    gain.gain.setValueAtTime(0, at);
    gain.gain.linearRampToValueAtTime(level, at + 0.003);
    gain.gain.exponentialRampToValueAtTime(level * 0.55, at + 0.105);
    gain.gain.exponentialRampToValueAtTime(0.0001, at + 0.37);
    osc.connect(gain).connect(this.bus);
    osc.start(at);
    osc.stop(at + 0.38);
    this.tone(at, 380, 0.15, level * 0.35, 'triangle', 108);
    this.hiss(at, 0.032, level * 0.14, 3400);
  }

  bass(at, hz, level) {
    // Keep the bend audible on speakers that roll off the fundamental.
    for (const [partial, weight] of [[1, 1], [2, 0.58], [3, 0.46], [5, 0.22]]) {
      const osc = this.audio.createOscillator();
      const pitch = hz * partial;
      osc.frequency.setValueAtTime(pitch * 1.72, at);
      osc.frequency.exponentialRampToValueAtTime(pitch * 0.96, at + 0.052);
      osc.frequency.exponentialRampToValueAtTime(pitch, at + 0.102);
      this.envelope(osc, osc, at, 0.48, level * weight, 0.009);
    }
  }

  arrange(step, at) {
    const bar = Math.floor(step / 16);
    const i = step % 16;
    const root = [45, 41, 48, 43][(bar + (this.seed % 4)) % 4];
    const hz = (note) => 440 * 2 ** ((note - 69) / 12);
    const chords = [0, root === 45 ? 3 : 4, 7, 12, 19];
    const fill = bar % 4 === 3;
    const drop = fill && i >= 12;
    if (drop) {
      if (i === 12 || i === 15) this.hiss(at, 0.09, 0.18, 4200);
    } else {
      if (i % 4 === 0 || (bar % 2 && i === 7)) {
        this.kick(at, i === 0 ? 0.92 : i === 7 ? 0.46 : 0.72);
      }
      if (i === 4 || i === 12) {
        this.hiss(at, 0.19, 0.32, 1400);
        this.hiss(at + 0.015, 0.14, 0.16, 2600);
        this.tone(at, 228, 0.19, 0.29, 'triangle', 125);
      }
      if (i % 2 === 0 || (bar > 6 && i === 15)) {
        this.hiss(at, i % 4 ? 0.105 : 0.043, 0.13, 6400);
      }
      if (i === 0 || i === 8) {
        this.bass(at + 0.058, hz(root - 12), 0.46);
        for (const pitch of chords.slice(0, 3))
          this.tone(at, hz(root + pitch + 12), 1.05, 0.075, 'triangle', undefined, 0.065);
      }
      if ([3, 6, 10, 14].includes(i)) {
        const interval = i === 6 ? 7 : i === 14 ? 12 : 0;
        this.bass(at, hz(root - 12 + interval), i === 3 ? 0.27 : 0.35);
      }
    }
    if (this.beats.has(step)) {
      const choice = (this.seed + bar * 3 + [0, 2, 1, 3, 2, 0, 4, 1][i / 2]) % 5;
      const freq = hz(root + 12 + chords[choice]);
      this.tone(at, freq, 0.29, 0.15, 'triangle');
      this.tone(at, freq * 2, 0.16, 0.044);
      this.tone(at + 0.1875, freq, 0.23, 0.032, 'triangle');
    }
  }

  hit(grade, combo, towardCamera = false) {
    const t = this.audio.currentTime;
    this.hiss(t, 0.115, 0.18, 1400);
    this.hiss(t, 0.053, 0.17, 3200);
    if (grade === 'empty') return;
    this.tone(t, 194, 0.145, 0.68, 'sine', 43);
    this.tone(t + 0.018, 126, 0.13, 0.28, 'triangle', 54);
    this.hiss(t + (grade === 'perfect' ? 0.106 : 0.074), 0.1, 0.13, 920);
    const crack = towardCamera ? 560 : 740;
    this.tone(t, crack, 0.058, 0.38, 'triangle', crack * 0.62);
    this.tone(t + 0.003, crack * 1.8, 0.038, 0.17, 'sine', crack * 1.4);
    this.hiss(t, 0.032, 0.44, 780);
    this.hiss(t + 0.008, 0.08, 0.24, 2100);
    const bell = grade === 'perfect' ? 880 : 659;
    this.tone(t, bell, 0.067, 0.055, 'triangle');
    this.tone(t, bell * 1.5, 0.055, 0.03);
    if (combo % 10 === 0) [880, 1108, 1318].forEach((hz, i) => this.tone(t + 0.047 * i, hz, 0.23, 0.16));
  }

  finish() {
    const now = this.audio.currentTime;
    [440, 554, 659, 880].forEach((hz, i) => this.tone(now + i * 0.085, hz, 0.6, 0.24, 'triangle'));
  }
}
