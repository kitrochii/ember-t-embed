const previews = [
  ["home", "Home"], ["menu", "Apps"], ["ring", "LED ring"], ["timer", "Stopwatch"]
];
const screen = document.querySelector("#screen");
let index = 0;
function show(delta) {
  index = (index + delta + previews.length) % previews.length;
  const [file, name] = previews[index];
  screen.src = `docs/${file}.gif?v=035`;
  screen.alt = `Ember: ${name}`;
  document.querySelector("output").textContent = name;
}
document.querySelector("#prev").onclick = () => show(-1);
document.querySelector("#next").onclick = () => show(1);
document.addEventListener("keydown", event => {
  if (event.altKey || event.ctrlKey || event.metaKey || document.querySelector("esp-web-install-dialog")) return;
  if (event.key === "ArrowLeft") show(-1);
  if (event.key === "ArrowRight") show(1);
});
let start;
screen.addEventListener("touchstart", e => { start = e.touches[0].clientX; }, { passive: true });
screen.addEventListener("touchend", e => {
  const dx = e.changedTouches[0].clientX - start;
  if (Math.abs(dx) > 45) show(dx < 0 ? 1 : -1);
});

try {
  await import("https://cdn.jsdelivr.net/npm/esp-web-tools@10.5.2/dist/web/install-button.js");
  document.querySelector("#flash").disabled = false;
} catch {
  document.querySelector("esp-web-install-button").textContent =
    "USB installer unavailable. Reload the page or download a .bin file.";
}
