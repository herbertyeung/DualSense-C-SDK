'use strict';
const assert = require('node:assert/strict');
const Camp = require('../samples/camp/game.js');

function run(camp, seconds, input = {}) {
  let releases = 0;
  const controls = { rain: 0, air: 0, wind: 0, lift: 0, camera: 0, blow: 0, ...input };
  for (let i = 0; i < seconds * 60; i++) releases += Number(camp.step(1 / 60, controls));
  return releases;
}

const camp = new Camp();
run(camp, 1, { blow: 0.45 });
assert(camp.heat > 50);
run(camp, 3, { blow: 1 });
assert.equal(camp.heat, 0);
run(camp, 2, { air: 1 });
assert.equal(camp.heat, 0);
camp.act('wood');
assert(camp.heat > 0);
run(camp, 5, { air: 1 });
assert.equal(camp.heat, 100);
run(camp, 6, { rain: 1 });
assert.equal(camp.heat, 0);
camp.act('reset');
for (let stage = 0; stage < 3; stage++) {
  const [low, high] = camp.target;
  camp.heat = (low + high) / 2;
  assert.equal(run(camp, stage + 3.1, { air: 0.09 }), 1);
}
assert(camp.won);
assert.equal(run(camp, 15), 0);
camp.act('reset');
camp.act('wood');
camp.act('wood');
run(camp, 1);
assert(camp.progress > 0);
camp.act('storm');
run(camp, 2.5);
assert.equal(camp.progress, 0);
camp.act('left');
run(camp, 0.2);
assert(camp.wind < -0.4);
camp.act('bell');
camp.act('water');
camp.act('wood');
assert(camp.awake && camp.embers && camp.splash);
run(camp, 4, { camera: 1, lift: -1 });
assert.equal(camp.awake + camp.embers + camp.splash, 0);
assert.equal(camp.camera, 1);
assert.equal(camp.lift, -1);
run(camp, 1);
assert.equal(camp.lift, -1);
console.log('PASS camp heat, breath, rain, relight, stages, reset, wind');
