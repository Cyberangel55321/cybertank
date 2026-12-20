(() => {
  let pickedBin = null;
  let uploading = false;

  function setProg(pct, text) {
    const wrap = document.getElementById("otaProgWrap");
    const bar = document.getElementById("otaProgBar");
    const info = document.getElementById("binInfo");
    if (pct >= 0) {
      wrap.style.display = "block";
      bar.style.width = Math.min(100, Math.max(0, pct)) + "%";
    } else {
      wrap.style.display = "none";
    }
    if (text) info.textContent = text;
  }

  async function refreshStatus() {
    if (uploading) return;
    try {
      const [st, ota] = await Promise.all([
        CT.api("/api/state"),
        CT.api("/api/ota_status")
      ]);
      CT.renderTelemetry(st);
      document.getElementById("curFw").textContent = "v" + ota.fw;
      document.getElementById("slotInfo").innerHTML =
        `当前运行分区：<b>${ota.active_slot}</b> &nbsp;·&nbsp; 升级目标分区：<b>${ota.target_slot}</b><br>` +
        `双槽安全机制：写入非活动分区，失败自动回退，NVS 与 FFat 素材不受影响。`;
    } catch (e) {}
  }

  window.onBinPicked = (file) => {
    if (!file) return;
    if (!file.name.toLowerCase().endsWith(".bin")) {
      CT.toast("请选择 .bin 固件文件");
      return;
    }
    pickedBin = file;
    document.getElementById("startBtn").disabled = false;
    setProg(-1, `已选择：${file.name} (${(file.size / 1024).toFixed(1)} KB)，点击下方开始升级`);
  };

  window.startLocalOta = () => {
    if (uploading || !pickedBin) return;
    uploading = true;
    document.getElementById("startBtn").disabled = true;
    document.getElementById("pickBtn").disabled = true;
    setProg(0, "正在建立升级通道并写入非活动槽位...");

    const fd = new FormData();
    fd.append("firmware", pickedBin, pickedBin.name);
    const xhr = new XMLHttpRequest();
    xhr.open("POST", "/api/ota_upload?size=" + pickedBin.size);

    xhr.upload.onprogress = (ev) => {
      if (ev.lengthComputable) {
        const pct = Math.round(ev.loaded * 100 / ev.total);
        setProg(pct, `正在上传并写入固件：${pct}% (${(ev.loaded / 1024).toFixed(0)} / ${(ev.total / 1024).toFixed(0)} KB)`);
      }
    };

    xhr.onload = () => {
      if (xhr.status === 200) {
        setProg(100, "固件校验通过！设备正在重启切换新槽位，5 秒后自动刷新...");
        CT.toast("升级成功，设备重启中");
        setTimeout(() => window.location.reload(), 5500);
      } else {
        uploading = false;
        document.getElementById("startBtn").disabled = false;
        document.getElementById("pickBtn").disabled = false;
        setProg(-1, "升级失败，设备已安全恢复原系统");
        CT.toast("OTA 升级失败，已恢复原系统");
      }
    };

    xhr.onerror = () => {
      uploading = false;
      document.getElementById("startBtn").disabled = false;
      document.getElementById("pickBtn").disabled = false;
      setProg(-1, "网络连接中断，设备将自动恢复原系统");
      CT.toast("传输中断，已自动保护原系统");
    };

    xhr.send(fd);
  };

  refreshStatus();
  setInterval(refreshStatus, 3000);
})();
