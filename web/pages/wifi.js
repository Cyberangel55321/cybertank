(() => {
  let selectedSsid = "";
  let scanTimer = null;

  function renderStatus(st) {
    const connected = st.sta_status === "CONNECTED";
    document.getElementById("curSsid").textContent = st.sta_ssid || "未连接家庭网络";
    document.getElementById("curSig").innerHTML = CT.signalHtml(st.bars);
    document.getElementById("curMeta").textContent = connected
      ? `已连接 · IP ${st.sta_ip} · 域名 http://${st.mdns}`
      : `状态: ${st.sta_status} · 热点 ${st.ap_ip}`;
    document.getElementById("forgetBtn").style.display = st.sta_ssid ? "inline-flex" : "none";
  }

  function renderList(list, curSsid) {
    const box = document.getElementById("scanList");
    if (!list || list.length === 0) {
      box.innerHTML = `<div class="muted" style="padding:12px 0">未扫描到 2.4GHz 网络，请点击右上角重新扫描</div>`;
      return;
    }
    box.innerHTML = "";
    list.forEach(item => {
      const row = document.createElement("div");
      row.className = "wifi-row" + (item.ssid === curSsid ? " current" : "");
      row.innerHTML = `
        <div>
          <div style="font-size:14px;font-weight:600">${item.ssid}</div>
          <div class="muted">${item.ssid === curSsid ? "当前已记住网络" : (item.secured ? "WPA/WPA2 加密" : "开放网络")}</div>
        </div>
        <div class="wifi-meta">
          ${item.secured ? '<span class="muted">锁</span>' : ''}
          ${CT.signalHtml(item.bars)}
        </div>
      `;
      row.onclick = () => openModal(item.ssid, item.secured);
      box.appendChild(row);
    });
  }

  function openModal(ssid, secured) {
    selectedSsid = ssid;
    document.getElementById("modalTitle").textContent = ssid;
    document.getElementById("modalHint").textContent = secured
      ? "输入密码后将持久化保存到设备，重启自动重连"
      : "开放网络可直接连接并保存";
    const inp = document.getElementById("wifiPass");
    inp.value = "";
    inp.style.display = secured ? "block" : "none";
    document.getElementById("passModal").classList.add("open");
    if (secured) setTimeout(() => inp.focus(), 100);
  }

  window.closeModal = () => {
    document.getElementById("passModal").classList.remove("open");
  };

  window.confirmConnect = async () => {
    const pass = document.getElementById("wifiPass").value;
    closeModal();
    CT.toast("正在连接 " + selectedSsid + " ...");
    const st = await CT.api(`/api/wifi_connect?ssid=${encodeURIComponent(selectedSsid)}&pass=${encodeURIComponent(pass)}`);
    renderStatus(st);
  };

  window.forgetWifi = async () => {
    const st = await CT.api("/api/wifi_forget");
    renderStatus(st);
    CT.toast("已忘记网络，不再自动连接");
  };

  async function pollScan() {
    try {
      const res = await CT.api("/api/wifi_scan");
      if (res.scanning) {
        document.getElementById("scanStatus").textContent = "正在扫描 2.4GHz 网络...";
        scanTimer = setTimeout(pollScan, 900);
        return;
      }
      document.getElementById("scanStatus").textContent = `发现 ${res.list.length} 个网络`;
      const st = await CT.api("/api/state");
      renderStatus(st);
      renderList(res.list, st.sta_ssid);
    } catch (e) {
      document.getElementById("scanStatus").textContent = "扫描失败，请重试";
    }
  }

  window.startScan = async () => {
    clearTimeout(scanTimer);
    document.getElementById("scanStatus").textContent = "正在扫描 2.4GHz 网络...";
    await CT.api("/api/wifi_scan?start=1");
    scanTimer = setTimeout(pollScan, 900);
  };

  async function init() {
    try {
      const st = await CT.api("/api/state");
      renderStatus(st);
    } catch (e) {}
    startScan();
    setInterval(async () => {
      try {
        const st = await CT.api("/api/state");
        renderStatus(st);
      } catch (e) {}
    }, 3000);
  }

  init();
})();
