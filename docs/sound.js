// Töne ohne Dateien: Triebwerksrauschen und kurze Klänge aus der Web Audio API.
'use strict';

const Sound = (() => {
  let ctx = null, engineGain = null, muted = false;

  // Browser erlauben Ton erst nach einer Eingabe; darum wird hier erst dann aufgebaut.
  function unlock() {
    if (ctx || muted) return;
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) return;
    ctx = new AC();
    const len = 2 * ctx.sampleRate;
    const buffer = ctx.createBuffer(1, len, ctx.sampleRate);
    const data = buffer.getChannelData(0);
    for (let i = 0; i < len; i++) data[i] = Math.random() * 2 - 1;
    const noise = ctx.createBufferSource();
    noise.buffer = buffer;
    noise.loop = true;
    const filter = ctx.createBiquadFilter();
    filter.type = 'lowpass';
    filter.frequency.value = 420;
    engineGain = ctx.createGain();
    engineGain.gain.value = 0;
    noise.connect(filter).connect(engineGain).connect(ctx.destination);
    noise.start();
  }

  function engine(level) { // 0..1
    if (!ctx) return;
    engineGain.gain.setTargetAtTime(muted ? 0 : 0.22 * level, ctx.currentTime, 0.05);
  }

  function tones(freqs, step = 0.11, type = 'triangle', volume = 0.12) {
    if (!ctx || muted) return;
    freqs.forEach((f, i) => {
      const osc = ctx.createOscillator(), gain = ctx.createGain();
      const t0 = ctx.currentTime + i * step;
      osc.type = type;
      osc.frequency.value = f;
      gain.gain.setValueAtTime(0, t0);
      gain.gain.linearRampToValueAtTime(volume, t0 + 0.015);
      gain.gain.exponentialRampToValueAtTime(0.001, t0 + step * 2.2);
      osc.connect(gain).connect(ctx.destination);
      osc.start(t0);
      osc.stop(t0 + step * 2.4);
    });
  }

  function crash() {
    if (!ctx || muted) return;
    const osc = ctx.createOscillator(), gain = ctx.createGain();
    osc.type = 'sawtooth';
    osc.frequency.setValueAtTime(160, ctx.currentTime);
    osc.frequency.exponentialRampToValueAtTime(35, ctx.currentTime + 0.5);
    gain.gain.setValueAtTime(0.2, ctx.currentTime);
    gain.gain.exponentialRampToValueAtTime(0.001, ctx.currentTime + 0.6);
    osc.connect(gain).connect(ctx.destination);
    osc.start();
    osc.stop(ctx.currentTime + 0.65);
  }

  return {
    unlock,
    engine,
    crash,
    landed: () => tones([392, 523, 659]),
    stamp: () => tones([523, 659, 784, 1047], 0.09),
    hint: () => tones([660], 0.08, 'sine', 0.06),
    setMuted(m) {
      muted = m;
      if (ctx && m) engineGain.gain.value = 0;
    },
    get muted() { return muted; },
  };
})();
