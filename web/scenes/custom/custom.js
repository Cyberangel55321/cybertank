(() => {
  let pickedFile = null;
  let previewSource = null;
  let previewKind = "";
  let busy = false;

  const pCanvas = document.getElementById("previewCanvas");
  const pCtx = pCanvas.getContext("2d", { willReadFrequently: true });

  function drawEmptyPreview() {
    pCtx.fillStyle = "#000";
    pCtx.fillRect(0, 0, 216, 216);
    pCtx.strokeStyle = "rgba(56,189,248,0.28)";
    pCtx.strokeRect(12, 12, 192, 192);
    pCtx.fillStyle = "#8a99ad";
    pCtx.font = "13px sans-serif";
    pCtx.textAlign = "center";
    pCtx.fillText("25.4mm 棱镜实时预览", 108, 112);
  }

  function sanitizeFilename(raw) {
    let base = (raw || "anim").replace(/\.[^.]+$/, "");
    base = base.replace(/[^a-zA-Z0-9_-]/g, "");
    if (!base) base = "anim_" + (Date.now() % 10000);
    if (base.length > 22) base = base.slice(0, 22);
    return base;
  }

  function drawScaledToCanvas(ctx, src, sw, sh, dstW, dstH, fitMode, blackTh) {
    ctx.fillStyle = "#000";
    ctx.fillRect(0, 0, dstW, dstH);
    const scale = (fitMode === "cover")
      ? Math.max(dstW / sw, dstH / sh)
      : Math.min(dstW / sw, dstH / sh);
    const dw = Math.round(sw * scale);
    const dh = Math.round(sh * scale);
    const dx = Math.round((dstW - dw) / 2);
    const dy = Math.round((dstH - dh) / 2);
    ctx.drawImage(src, dx, dy, dw, dh);

    if (blackTh > 0) {
      const img = ctx.getImageData(0, 0, dstW, dstH);
      const d = img.data;
      for (let i = 0; i < d.length; i += 4) {
        if (d[i] <= blackTh && d[i + 1] <= blackTh && d[i + 2] <= blackTh) {
          d[i] = 0;
          d[i + 1] = 0;
          d[i + 2] = 0;
        }
      }
      ctx.putImageData(img, 0, 0);
    }
  }

  function canvasToRgb565BE(ctx, w, h) {
    const d = ctx.getImageData(0, 0, w, h).data;
    const out = new Uint8Array(w * h * 2);
    let p = 0;
    for (let i = 0; i < d.length; i += 4) {
      const c = ((d[i] & 0xF8) << 8) | ((d[i + 1] & 0xFC) << 3) | (d[i + 2] >> 3);
      out[p++] = (c >> 8) & 0xFF;
      out[p++] = c & 0xFF;
    }
    return out;
  }

  function buildCtanBlob(w, h, fps, frames) {
    const hdr = new ArrayBuffer(16);
    const dv = new DataView(hdr);
    dv.setUint8(0, 67);
    dv.setUint8(1, 84);
    dv.setUint8(2, 65);
    dv.setUint8(3, 78);
    dv.setUint16(4, w, true);
    dv.setUint16(6, h, true);
    dv.setUint16(8, frames.length, true);
    dv.setUint16(10, fps, true);
    dv.setUint32(12, 0, true);
    return new Blob([hdr, ...frames], { type: "application/octet-stream" });
  }

  function setProgress(pct, text) {
    const wrap = document.getElementById("progWrap");
    const bar = document.getElementById("progBar");
    const info = document.getElementById("encodeInfo");
    if (pct >= 0) {
      wrap.style.display = "block";
      bar.style.width = Math.min(100, Math.max(0, pct)) + "%";
    } else {
      wrap.style.display = "none";
    }
    if (text) info.textContent = text;
  }

  window.refreshPreview = () => {
    if (!previewSource) return;
    const fit = document.getElementById("fitMode").value;
    const th = Number(document.getElementById("blackRange").value) || 0;
    const sw = previewSource.videoWidth || previewSource.naturalWidth || previewSource.width || 216;
    const sh = previewSource.videoHeight || previewSource.naturalHeight || previewSource.height || 216;
    drawScaledToCanvas(pCtx, previewSource, sw, sh, 216, 216, fit, th);
  };

  window.onFilePicked = (file) => {
    if (!file) return;
    pickedFile = file;
    document.getElementById("animName").value = sanitizeFilename(file.name);
    const isVideo = file.type.startsWith("video/");
    const isGif = file.type === "image/gif" || file.name.toLowerCase().endsWith(".gif");
    document.getElementById("videoOpts").style.display = isVideo ? "flex" : "none";
    document.getElementById("uploadBtn").disabled = false;

    const url = URL.createObjectURL(file);
    if (isVideo) {
      previewKind = "video";
      const vid = document.createElement("video");
      vid.muted = true;
      vid.playsInline = true;
      vid.src = url;
      vid.onloadeddata = () => {
        vid.currentTime = Math.min(0.2, (vid.duration || 1) * 0.1);
      };
      vid.onseeked = () => {
        previewSource = vid;
        refreshPreview();
        document.getElementById("encodeInfo").textContent =
          `视频就绪（时长 ${(vid.duration || 0).toFixed(1)}s），将按 108×108 2x 全息格式抽帧`;
      };
    } else {
      previewKind = isGif ? "gif" : "image";
      const img = new Image();
      img.onload = () => {
        previewSource = img;
        refreshPreview();
        document.getElementById("encodeInfo").textContent = isGif
          ? `GIF 就绪（${img.naturalWidth}×${img.naturalHeight}），将逐帧提取为 108×108 动画`
          : `图片就绪（${img.naturalWidth}×${img.naturalHeight}），将输出 216×216 高清全息帧 (93KB)`;
      };
      img.src = url;
    }
  };

  async function encodeGif(file, fit, th) {
    if (typeof ImageDecoder === "undefined") {
      return null;
    }
    const buf = await file.arrayBuffer();
    const dec = new ImageDecoder({ data: buf, type: "image/gif" });
    await dec.tracks.ready;
    const total = Math.min(dec.tracks.selectedTrack.frameCount || 1, 90);
    if (total <= 1) return null;

    const work = document.createElement("canvas");
    work.width = 108;
    work.height = 108;
    const ctx = work.getContext("2d", { willReadFrequently: true });
    const frames = [];
    let avgDurUs = 83333;

    for (let i = 0; i < total; i++) {
      const res = await dec.decode({ frameIndex: i });
      const vf = res.image;
      if (i === 0 && vf.duration > 10000) avgDurUs = vf.duration;
      drawScaledToCanvas(ctx, vf, vf.displayWidth || vf.codedWidth, vf.displayHeight || vf.codedHeight, 108, 108, fit, th);
      frames.push(canvasToRgb565BE(ctx, 108, 108));
      vf.close();
      setProgress(Math.round((i + 1) * 50 / total), `正在解码 GIF 第 ${i + 1}/${total} 帧...`);
    }
    dec.close();
    let fps = Math.round(1000000 / avgDurUs);
    if (fps < 4) fps = 8;
    if (fps > 25) fps = 20;
    return buildCtanBlob(108, 108, fps, frames);
  }

  async function encodeVideo(file, fit, th) {
    const fps = Number(document.getElementById("fpsSelect").value) || 12;
    const maxSec = Number(document.getElementById("durSelect").value) || 4;
    const url = URL.createObjectURL(file);
    const vid = document.createElement("video");
    vid.muted = true;
    vid.playsInline = true;
    vid.src = url;

    await new Promise((resolve, reject) => {
      vid.onloadedmetadata = resolve;
      vid.onerror = reject;
    });

    const dur = Math.min(vid.duration || maxSec, maxSec);
    const total = Math.min(Math.max(1, Math.floor(dur * fps)), 90);
    const work = document.createElement("canvas");
    work.width = 108;
    work.height = 108;
    const ctx = work.getContext("2d", { willReadFrequently: true });
    const frames = [];

    for (let i = 0; i < total; i++) {
      const t = Math.min(dur - 0.02, i / fps);
      await new Promise(resolve => {
        vid.onseeked = resolve;
        vid.currentTime = Math.max(0, t);
      });
      drawScaledToCanvas(ctx, vid, vid.videoWidth, vid.videoHeight, 108, 108, fit, th);
      frames.push(canvasToRgb565BE(ctx, 108, 108));
      setProgress(Math.round((i + 1) * 50 / total), `正在抽帧视频 ${i + 1}/${total}...`);
    }
    URL.revokeObjectURL(url);
    return buildCtanBlob(108, 108, fps, frames);
  }

  function uploadBlob(blob, filename) {
    return new Promise((resolve, reject) => {
      const fd = new FormData();
      fd.append("file", blob, filename);
      const xhr = new XMLHttpRequest();
      xhr.open("POST", "/api/custom_upload");
      xhr.upload.onprogress = (ev) => {
        if (ev.lengthComputable) {
          const pct = 50 + Math.round(ev.loaded * 50 / ev.total);
          setProgress(pct, `正在上传 ${filename} (${(ev.loaded / 1024).toFixed(0)} / ${(ev.total / 1024).toFixed(0)} KB)...`);
        }
      };
      xhr.onload = () => {
        if (xhr.status === 200) resolve(JSON.parse(xhr.responseText));
        else reject(new Error("HTTP " + xhr.status));
      };
      xhr.onerror = () => reject(new Error("network"));
      xhr.send(fd);
    });
  }

  window.startConvertAndUpload = async () => {
    if (busy || !pickedFile || !previewSource) return;
    busy = true;
    const btn = document.getElementById("uploadBtn");
    btn.disabled = true;

    try {
      const fit = document.getElementById("fitMode").value;
      const th = Number(document.getElementById("blackRange").value) || 0;
      const fname = sanitizeFilename(document.getElementById("animName").value) + ".ctan";
      let blob = null;

      if (previewKind === "video") {
        blob = await encodeVideo(pickedFile, fit, th);
      } else if (previewKind === "gif") {
        blob = await encodeGif(pickedFile, fit, th);
      }

      if (!blob) {
        setProgress(35, "正在编码 216×216 高清全息图...");
        const work = document.createElement("canvas");
        work.width = 216;
        work.height = 216;
        const ctx = work.getContext("2d", { willReadFrequently: true });
        const sw = previewSource.naturalWidth || previewSource.width;
        const sh = previewSource.naturalHeight || previewSource.height;
        drawScaledToCanvas(ctx, previewSource, sw, sh, 216, 216, fit, th);
        blob = buildCtanBlob(216, 216, 1, [canvasToRgb565BE(ctx, 216, 216)]);
      }

      const data = await uploadBlob(blob, fname);
      setProgress(100, `上传完成：${fname} (${(blob.size / 1024).toFixed(1)} KB)，已在棱镜播放`);
      renderList(data);
      CT.toast("上传成功并已开始播放");
    } catch (e) {
      setProgress(-1, "上传失败，请确认文件体积未超过剩余空间");
      CT.toast("转码或上传失败");
    } finally {
      busy = false;
      btn.disabled = false;
    }
  };

  function renderList(data) {
    const stat = document.getElementById("diskStat");
    if (stat && data) {
      const usedMb = (data.used_kb / 1024).toFixed(2);
      const totMb = (data.total_kb / 1024).toFixed(1);
      stat.textContent = `已用 ${usedMb} / ${totMb} MB`;
    }
    const box = document.getElementById("fileList");
    if (!box) return;
    box.innerHTML = "";
    const files = (data && data.files) ? data.files : [];
    if (files.length === 0) {
      box.innerHTML = `<div class="muted" style="padding:8px 2px">暂无自定义动画，请在上方选择图片/GIF/MP4 上传</div>`;
      return;
    }
    files.forEach(f => {
      const active = f.name === data.active;
      const row = document.createElement("div");
      row.className = "scene-card" + (active ? " active" : "");
      row.innerHTML = `
        <div class="scene-info">
          <div class="scene-title-row">
            <span class="scene-dot"></span>
            <h3>${f.name.replace(/\.ctan$/, "")}</h3>
            <span class="scene-status">播放中</span>
          </div>
          <div class="muted">${(f.size / 1024).toFixed(1)} KB</div>
        </div>
        <button class="btn btn-sm btn-coral" type="button">删除</button>
      `;
      row.onclick = () => selectAnim(f.name);
      row.querySelector("button").onclick = (ev) => {
        ev.stopPropagation();
        deleteAnim(f.name);
      };
      box.appendChild(row);
    });
  }

  async function selectAnim(name) {
    try {
      const data = await CT.api("/api/custom_select?name=" + encodeURIComponent(name));
      renderList(data);
      CT.toast("正在播放：" + name.replace(/\.ctan$/, ""));
    } catch (e) {}
  }

  async function deleteAnim(name) {
    try {
      const data = await CT.api("/api/custom_delete?name=" + encodeURIComponent(name));
      renderList(data);
      CT.toast("已删除：" + name.replace(/\.ctan$/, ""));
    } catch (e) {}
  }

  window.loadList = async () => {
    try {
      const data = await CT.api("/api/custom_list");
      renderList(data);
    } catch (e) {}
  };

  async function sync() {
    try {
      const st = await CT.api("/api/state");
      CT.renderTelemetry(st);
    } catch (e) {}
  }

  drawEmptyPreview();
  sync();
  loadList();
  setInterval(sync, 3000);
})();
