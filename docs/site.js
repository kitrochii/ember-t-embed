const screens = [
  ["home.gif", "Главный экран"], ["menu.png", "Меню"], ["wifi.png", "Wi-Fi"],
  ["ble.png", "Bluetooth"], ["ring.png", "Подсветка"], ["timer.png", "Секундомер"]
];
let turn = 0;
function rotate(delta) {
  turn += delta;
  const index = ((turn % screens.length) + screens.length) % screens.length;
  const [file, name] = screens[index];
  const screen = document.querySelector("#screen");
  screen.src = `docs/${file}`;
  screen.alt = name;
  document.querySelector("#caption").textContent = `0${index+1} / 06 · ${name}`;
  document.querySelector(".dial i").style.transform = `rotate(${turn * 60}deg)`;
}
document.querySelector("#prev").onclick = () => rotate(-1);
document.querySelector("#next").onclick = document.querySelector(".dial").onclick = () => rotate(1);

try {
  await import("https://cdn.jsdelivr.net/npm/esp-web-tools@10.5.2/dist/web/install-button.js");
  document.querySelector(".primary").disabled = false;
} catch {
  document.querySelector("esp-web-install-button").textContent =
    "Не удалось загрузить USB‑установщик. Обнови страницу или скачай полный образ ниже.";
}
