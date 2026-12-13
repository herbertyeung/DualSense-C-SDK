'use strict';
const clamp = (value, min = 0, max = 1) => Math.max(min, Math.min(max, value));
const ease = (value, target, speed, dt) => value + (target - value) * (1 - Math.exp(-speed * dt));

class Camp {
  constructor() {
    this.targets = [[58, 80], [39, 57], [70, 86]];
    this.heat = 46;
    this.stage = this.progress = this.rain = this.wind = this.gust = this.blow = 0;
    this.time = this.camera = this.lift = this.storm = this.flash = 0;
    this.weather = 0;
  }

  get target() { return this.targets[this.stage] || [0, 100]; }
  get won() { return this.stage === this.targets.length; }
  get balanced() { return this.heat >= this.target[0] && this.heat <= this.target[1]; }

  act(action) {
    switch (action) {
      case 'wood': this.heat = clamp(this.heat + 13, 18, 100); break;
      case 'water': this.heat = Math.max(0, this.heat - 14); break;
      case 'storm': this.storm = 2; this.flash = 1; break;
      case 'weather': this.weather = (this.weather + 1) % 3; break;
      case 'left': this.gust = -1; break;
      case 'right': this.gust = 1; break;
      case 'reset': Object.assign(this, new Camp()); break;
    }
  }

  step(dt, input) {
    dt = clamp(dt, 0, 0.08);
    this.time += dt;
    this.storm = Math.max(0, this.storm - dt);
    this.flash = Math.max(0, this.flash - dt * 2.4);
    this.gust = ease(this.gust, 0, 1.4, dt);
    this.wind = ease(this.wind, clamp(input.wind + this.gust, -1, 1), 7, dt);
    this.camera = ease(this.camera, input.camera, 4, dt);
    this.lift = ease(this.lift, input.lift, 4, dt);
    this.blow = ease(this.blow, clamp(input.blow), 10, dt);
    const weather = this.weather === 1 ? 0.43 : 0;
    this.rain = ease(this.rain, Math.max(input.rain, weather, this.storm > 0 ? 0.9 : 0), 6, dt);
    const air = clamp(input.air);
    // A sustained gust cools the coals faster than a gentle breath feeds them.
    const breath = 36 * this.blow - 96 * Math.pow(this.blow, 4);
    if (this.heat > 0) {
      const cooling = 1.1 + this.heat * 0.024 + this.rain * 23 + (this.weather === 2 ? 2 : 0);
      this.heat = clamp(this.heat + dt * (air * 28 + breath - cooling), 0, 100);
    }
    if (this.won) return false;
    const direction = this.balanced ? 1 : -1.8;
    this.progress = clamp(this.progress + dt * direction / (3 + this.stage));
    if (this.progress < 1) return false;
    this.progress = 0;
    this.stage++;
    return true;
  }
}

if (typeof module !== 'undefined') module.exports = Camp;
