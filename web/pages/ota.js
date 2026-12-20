(() => {
  let pickedBin = null;
  let localUploading = false;
  let remoteActive = false;
  let fastTimer = null;

  function setLocalProg(pct, text) {
    const wrap = document.getElementById("otaProgWrap");
    const bar = document.getElementById("otaProgBar");
    const info = document.getElementById("binInfo");
    if (pct >= 0) {
      wrap.style.display = "block";
      bar.style.width = Math.min(100, Math.max(0, pct)) + "%";
    } else {
      wrap.style.display = "none";
    }
    if (text) {
      info.style.display = "block";
      info.textContent = text;
    } else {
      info.style.display = "none";
      info.textContent = "";
    }
  }

  function setRemoteProg(pct, text) {
    const wrap = document.getElementById("remoteProgWrap");
    const bar = document.getElementById("remoteProgBar");
    const info = document.getElementById("remoteInfo");
    if (pct >= 0) {
      wrap.style.display = "block";
      bar.style.width = Math.min(100, Math.max(0, pct)) + "%";
    } else {
      wrap.style.display = "none";
    }
    if (text) {
      info.style.display = "block";
      info.textContent = text;
    } else {
      info.style.display = "none";
      info.textContent = "";
    }
  }

  function renderOta(ota) {
    document.getElementById("curFw").textContent = "v" + ota.fw;
    document.getElementById("slotInfo").innerHTML =
      `当前运行分区：<b>${ota.active_slot}</b> &nbsp;·&nbsp; 升级目标分区：<b>${ota.target_slot}</b>`;

    const verEl = document.getElementById("remoteVerText");
    const badge = document.getElementById("remoteBadge");
    const upBtn = document.getElementById("remoteUpBtn");
    const forceBtn = document.getElementById("remoteForceBtn");
    const checkBtn = document.getElementById("checkBtn");

    const busyOta = (ota.state === "RUNNING" || ota.state === "VERIFYING");
    checkBtn.disabled = busyOta || ota.check_state === "BUSY";

    if (busyOta) {
      remoteActive = true;
      upBtn.style.display = "none";
      forceBtn.style.display = "none";
      const kb = ota.total > 0
        ? ` (${(ota.written / 1024).toFixed(0)} / ${(ota.total / 1024).toFixed(0)} KB)`
        : "";
      setRemoteProg(ota.percent, `${ota.msg || "正在升级"} · ${ota.percent}%${kb}`);
      return;
    }

    if (ota.state === "SUCCESS") {
      remoteActive = false;
      stopFastPoll();
      setRemoteProg(100, "升级完成！设备正在重启，5 秒后自动刷新...");
      setTimeout(() => window.location.reload(), 5500);
      return;
    }

    if (ota.state === "FAILED" && remoteActive) {
      remoteActive = false;
      stopFastPoll();
      setRemoteProg(-1, `升级失败：${ota.msg || "连接异常"}`);
      CT.toast("升级失败，已恢复原系统");
      return;
    }

    if (ota.check_state === "BUSY") {
      verEl.textContent = "正在获取新版本...";
      badge.style.display = "none";
      upBtn.style.display = "none";
      forceBtn.style.display = "none";
      setRemoteProg(-1, "");
    } else if (ota.check_state === "OK") {
      verEl.textContent = "最新版本 v" + ota.remote_ver;
      badge.style.display = "inline-block";
      badge.textContent = ota.has_update ? "发现新版本" : "已是最新";
      setRemoteProg(-1, ota.remote_notes || "");
      upBtn.style.display = ota.has_update ? "inline-flex" : "none";
      forceBtn.style.display = ota.has_update ? "none" : "inline-flex";
    } else if (ota.check_state === "ERR") {
      verEl.textContent = "检查更新失败";
      badge.style.display = "none";
      upBtn.style.display = "none";
      forceBtn.style.display = "none";
      setRemoteProg(-1, ota.check_msg || "请确认已连接外网 Wi-Fi");
    }
  }

  function startFastPoll() {
    if (fastTimer) return;
    fastTimer = setInterval(async () => {
      try {
        const ota = await CT.api("/api/ota_status");
        renderOta(ota);
        if (ota.check_state !== "BUSY" && ota.state === "IDLE") {
          stopFastPoll();
        }
      } catch (e) {}
    }, 600);
  }

  function stopFastPoll() {
    if (fastTimer) {
      clearInterval(fastTimer);
      fastTimer = null;
    }
  }

  async function refreshStatus() {
    if (localUploading) return;
    try {
      const [st, ota] = await Promise.all([
        CT.api("/api/state"),
        CT.api("/api/ota_status")
      ]);
      CT.renderTelemetry(st);
      renderOta(ota);
    } catch (e) {}
  }

  window.checkRemote = async () => {
    try {
      const ota = await CT.api("/api/ota_check");
      renderOta(ota);
      startFastPoll();
    } catch (e) {
      CT.toast("检查更新失败");
    }
  };

  window.startRemoteOta = async (force) => {
    try {
      const res = await fetch("/api/ota_remote_start" + (force ? "?force=1" : ""), { method: "POST" });
      const data = await res.json();
      if (!res.ok) {
        CT.toast(data.msg || "无法启动升级");
        return;
      }
      remoteActive = true;
      renderOta(data);
      startFastPoll();
      CT.toast("已开始升级，请勿断电");
    } catch (e) {
      CT.toast("启动升级失败");
    }
  };

  window.onBinPicked = (file) => {
    if (!file) return;
    if (!file.name.toLowerCase().endsWith(".bin")) {
      CT.toast("请选择 .bin 固件文件");
      return;
    }
    pickedBin = file;
    document.getElementById("startBtn").disabled = false;
    setLocalProg(-1, `已选择：${file.name} (${(file.size / 1024).toFixed(1)} KB)`);
  };

  window.startLocalOta = () => {
    if (localUploading || !pickedBin) return;
    localUploading = true;
    document.getElementById("startBtn").disabled = true;
    document.getElementById("pickBtn").disabled = true;
    setLocalProg(0, "正在上传固件...");

    const fd = new FormData();
    fd.append("firmware", pickedBin, pickedBin.name);
    const xhr = new XMLHttpRequest();
    xhr.open("POST", "/api/ota_upload?size=" + pickedBin.size);

    xhr.upload.onprogress = (ev) => {
      if (ev.lengthComputable) {
        const pct = Math.round(ev.loaded * 100 / ev.total);
        setLocalProg(pct, `正在升级：${pct}% (${(ev.loaded / 1024).toFixed(0)} / ${(ev.total / 1024).toFixed(0)} KB)`);
      }
    };

    xhr.onload = () => {
      if (xhr.status === 200) {
        setLocalProg(100, "升级完成！设备正在重启，5 秒后自动刷新...");
        CT.toast("升级成功，设备重启中");
        setTimeout(() => window.location.reload(), 5500);
      } else {
        localUploading = false;
        document.getElementById("startBtn").disabled = false;
        document.getElementById("pickBtn").disabled = false;
        setLocalProg(-1, "升级失败，已恢复原系统");
        CT.toast("升级失败，已恢复原系统");
      }
    };

    xhr.onerror = () => {
      localUploading = false;
      document.getElementById("startBtn").disabled = false;
      document.getElementById("pickBtn").disabled = false;
      setLocalProg(-1, "连接中断，已恢复原系统");
      CT.toast("传输中断，已恢复原系统");
    };

    xhr.send(fd);
  };

  refreshStatus();
  setInterval(refreshStatus, 3000);
})();
