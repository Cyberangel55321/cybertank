window.CT = (() => {
  async function api(url) {
    const res = await fetch(url, { cache: "no-store" });
    return await res.json();
  }

  function toast(msg) {
    const el = document.getElementById("toast");
    if (!el) return;
    el.textContent = msg;
    el.classList.add("show");
    clearTimeout(el._t);
    el._t = setTimeout(() => el.classList.remove("show"), 1800);
  }

  function signalHtml(bars) {
    const n = Math.max(0, Math.min(4, Number(bars) || 0));
    const cls = n <= 1 ? "sig weak" : (n === 2 ? "sig warn" : "sig");
    const heights = [4, 7, 10, 14];
    let out = `<span class="${cls}" aria-label="信号 ${n} 格">`;
    for (let i = 0; i < 4; i++) {
      out += `<i class="${i < n ? "on" : ""}" style="height:${heights[i]}px"></i>`;
    }
    return out + "</span>";
  }

  function renderTelemetry(st) {
    const sig = document.getElementById("topSig");
    if (sig) sig.innerHTML = signalHtml(st.bars);

    const netName = document.getElementById("netName");
    if (netName) netName.textContent = st.sta_ssid ? st.sta_ssid : "配网";

    const fps = document.getElementById("fpsVal");
    if (fps) fps.textContent = (st.fps || 0).toFixed(1) + " FPS";

    const addr = document.getElementById("hostAddr");
    if (addr) addr.textContent = st.sta_ssid ? `http://${st.mdns}` : `http://${st.ap_ip}`;
  }

  return { api, toast, signalHtml, renderTelemetry };
})();
