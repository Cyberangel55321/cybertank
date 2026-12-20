(() => {
  const SCENE_NAMES = ["极夜圣诞树", "热带像素鱼缸", "全息时钟与天气", "画廊"];
  let st = { scene: 0, mirror: 1, bright: 160, fps: 0, bars: 0 };

  function render() {
    CT.renderTelemetry(st);
    for (let i = 0; i < 4; i++) {
      const card = document.getElementById("card" + i);
      if (card) card.classList.toggle("active", st.scene === i);
    }
    document.getElementById("brightVal").textContent = st.bright;
    document.getElementById("brightRange").value = st.bright;
    document.getElementById("mirrorToggle").classList.toggle("on", !!st.mirror);
    const fw = document.getElementById("fwBadge");
    if (fw && st.fw) fw.textContent = "v" + st.fw;
    const sm = document.getElementById("slotMeta");
    if (sm && st.slot) sm.textContent = "运行槽位 " + st.slot + " · A/B 双槽安全升级";
  }

  async function sync() {
    try {
      st = await CT.api("/api/state");
      render();
    } catch (e) {}
  }

  window.quickSwitch = async (id) => {
    if (st.scene === id) return;
    st.scene = id;
    render();
    try {
      st = await CT.api("/api/scene?id=" + id);
      render();
      CT.toast("已切换至 " + (SCENE_NAMES[id] || ("场景 " + id)));
    } catch (e) {}
  };

  window.setBright = async (v) => {
    st = await CT.api("/api/bright?v=" + v);
    render();
  };

  window.toggleMirror = async () => {
    st = await CT.api("/api/mirror?en=" + (st.mirror ? 0 : 1));
    render();
    CT.toast(st.mirror ? "镜像已开启" : "镜像已关闭");
  };

  sync();
  setInterval(sync, 2500);
})();
