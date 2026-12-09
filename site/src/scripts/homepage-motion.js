// Copyright (C) 2026 Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
const header = document.querySelector('.site-header-shell');
const hero = document.querySelector('.hero');
const heroArt = hero.querySelector('.hero-art');
const eras = document.querySelector('.eras');
const stage = eras.querySelector('.eras-stage');
const menu = document.querySelector('.home-boot-menu');
const grid = stage.querySelector('.eras-grid');
const board = stage.querySelector('[data-era-board]');
const stages = Array.from(board.querySelectorAll('[data-era-milestone]'), item => item.dataset);
const plates = Array.from(board.querySelectorAll('.era-plate'), plate => ({
  value: plate.querySelector('[data-plate-value]'),
  hinge: plate.querySelector('[data-plate-hinge]'),
  old: plate.querySelector('[data-plate-old]'),
}));
const engine = board.querySelector('[data-era-engine]');
const detail = board.querySelector('[data-era-detail]');
const compact = matchMedia('(max-width:760px)');
const quiet = matchMedia('(prefers-reduced-motion: reduce), (max-height:520px)');
let current = 0;
let frame = 0;

function showMilestone(index) {
  const { family, version, engine: processor, detail: description } = stages[index];
  const letters = [family, ...version.padEnd(5, '\u00a0')];
  const direction = index > current ? -1 : 1;
  plates.forEach(({value, hinge, old}, position) => {
    const next = letters[position];
    if (value.textContent === next) return;
    old.textContent = value.textContent;
    value.textContent = next;
    hinge.getAnimations().forEach(animation => animation.cancel());
    hinge.animate([
      { opacity:1, transform:'rotateX(0deg)' },
      { opacity:.9, transform:`rotateX(${direction * 72}deg)`, offset:.78 },
      { opacity:0, transform:`rotateX(${direction * 90}deg)` },
    ], { duration:215, delay:position * 16, fill:'backwards', easing:'ease-in' });
  });
  engine.textContent = processor;
  detail.textContent = description;
  board.toggleAttribute('data-last', index === stages.length - 1);
  current = index;
}

function render() {
  frame = 0;
  if (quiet.matches) return;
  const heroProgress = Math.max(0, Math.min(1, window.scrollY / hero.offsetHeight));
  const pin = compact.matches ? board : grid;
  const pinHeight = pin.offsetHeight;
  const topInset = header.offsetHeight + parseFloat(getComputedStyle(stage).getPropertyValue('--era-header-gap'));
  const pinTop = Math.max(topInset, (window.innerHeight + topInset - pinHeight) / 2);
  const travel = parseFloat(getComputedStyle(stage, '::after').height);
  const tail = parseFloat(getComputedStyle(eras).getPropertyValue('--era-tail'));
  const remaining = stage.getBoundingClientRect().bottom - pinTop - pinHeight;
  const progress = Math.max(0, Math.min(1, 1 - (remaining - tail) / (travel - tail)));
  const index = Math.round(progress * (stages.length - 1));

  stage.style.setProperty('--era-pin', pinTop + 'px');
  heroArt.style.setProperty('--hero-parallax', Math.round(heroProgress * (compact.matches ? 14 : 27)) + 'px');
  board.style.setProperty('--era-progress', progress.toFixed(3));
  if (index !== current) showMilestone(index);
  const menuReady = remaining <= 1 && menu.getBoundingClientRect().top <= window.innerHeight * .57;
  eras.toggleAttribute('data-era-pending', !menuReady);
}

function requestRender() {
  if (!frame && !quiet.matches) frame = requestAnimationFrame(render);
}

function syncMotion() {
  stage.classList.toggle('eras-stage--animated', !quiet.matches);
  eras.classList.toggle('eras--animated', !quiet.matches);
  if (quiet.matches) {
    heroArt.style.removeProperty('--hero-parallax');
    eras.removeAttribute('data-era-pending');
  } else {
    requestRender();
  }
}

addEventListener('scroll', requestRender, { passive:true });
addEventListener('resize', requestRender, { passive:true });
const alignment = new ResizeObserver(requestRender);
[header, grid, board].forEach(element => alignment.observe(element));
document.addEventListener('okapia:target', requestRender);
quiet.addEventListener('change', syncMotion);
syncMotion();
