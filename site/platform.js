// Point the main download at the visitor's system. The page works without this:
// every package is linked in the Download section, and the Mac one is the default.
(() => {
  const ua = navigator.userAgent;
  const data = navigator.userAgentData;
  const platform = (data && data.platform) || navigator.platform || "";
  let os = null;
  if (/Android|iPhone|iPad|iPod/i.test(ua)) os = "mobile";
  else if (/Win/i.test(platform)) os = "windows";
  else if (/Mac/i.test(platform)) os = navigator.maxTouchPoints > 1 ? "mobile" : "mac"; // iPadOS reports a Mac
  else if (/Linux|X11|CrOS/i.test(platform + ua)) os = "linux";

  const apply = (arch) => {
    const primary = document.getElementById("primary");
    const label = document.getElementById("primary-label");
    const meta = document.getElementById("primary-meta");
    const systems = document.querySelector(".systems");
    if (!primary || !label || !meta || !systems) return;
    if (os === "mobile") {
      primary.href = "#download";
      label.textContent = "See the downloads";
      meta.textContent = "Player runs on Mac, Windows and Linux computers.";
      return;
    }
    if (!os) return;
    const link = document.querySelector(`.system [data-pick~="${os}-${arch}"]`);
    if (!link) return;
    primary.href = link.href;
    label.textContent = link.dataset.label;
    meta.textContent = link.dataset.meta;
    systems.dataset.detected = os;
    link.closest(".system").dataset.detected = "";
  };

  const fallback = /aarch64|arm64/i.test(ua) ? "arm64" : "x86_64";
  const ready = (fn) => document.readyState === "loading" ? document.addEventListener("DOMContentLoaded", fn) : fn();
  if (os === "mac") return ready(() => apply("arm64"));
  if (data && data.getHighEntropyValues && (os === "windows" || os === "linux")) {
    data.getHighEntropyValues(["architecture"])
      .then((v) => ready(() => apply(v.architecture === "arm" ? "arm64" : "x86_64")))
      .catch(() => ready(() => apply(fallback)));
  } else {
    ready(() => apply(fallback));
  }
})();
