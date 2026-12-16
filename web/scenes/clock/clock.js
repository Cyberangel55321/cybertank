(() => {
  const THEMES = [
    { id: 0, name: "冰川极光", desc: "纯白时 · 冰川蓝分 · 翡翠青秒", c1: "#f2f8ff", c2: "#38bdf8", c3: "#2dd4bf" },
    { id: 1, name: "日落珊瑚", desc: "暖雪白时 · 琥珀珊瑚分 · 柔金秒", c1: "#fff5ec", c2: "#ff9262", c3: "#ffc680" },
    { id: 2, name: "赛博霓虹", desc: "冰白时 · 霓虹青分 · 电光紫粉秒", c1: "#f0f8ff", c2: "#2ce0f4", c3: "#e87af8" },
    { id: 3, name: "翡翠森夜", desc: "月光白时 · 翡翠绿分 · 薄荷青秒", c1: "#f0fff8", c2: "#34da9e", c3: "#78f4d8" },
    { id: 4, name: "樱花奶糖", desc: "奶霜白时 · 通透樱花粉分 · 蜜桃粉秒", c1: "#fff2f7", c2: "#ff85b3", c3: "#ffbad6" },
    { id: 5, name: "极光炫彩", desc: "6 位独立光谱 · 丝滑流动全息彩虹", c1: "#ff7a7a", c2: "#5ce68a", c3: "#68b5ff" }
  ];

  const MASCOTS = [
    { bit: 1, name: "Claude",   desc: "暖橘珊瑚小方怪",   color: "#d97757" },
    { bit: 2, name: "Gemini",   desc: "薰衣草紫猫耳小怪", color: "#9b86e8" },
    { bit: 4, name: "DeepSeek", desc: "深海科技蓝小鲸鱼", color: "#4a7cff" },
    { bit: 8, name: "GPT",      desc: "珠光银白小神龙",   color: "#e6ecf8" }
  ];

  let st = { clock_theme: 0, clock_mascots: 15, city: "--", manual_loc: 0, temp: 0, hum: 0, weather_ok: 0, fps: 0, bars: 0 };

  function renderMascots() {
    const box = document.getElementById("mascotList");
    if (!box) return;
    const mask = Number(st.clock_mascots ?? 15);
    box.innerHTML = "";
    MASCOTS.forEach(m => {
      const on = (mask & m.bit) !== 0;
      const row = document.createElement("div");
      row.className = "fish-item" + (on ? " active" : "");
      row.innerHTML = `
        <div class="fish-left">
          <span style="width:16px;height:16px;border-radius:6px;background:${m.color};border:1px solid rgba(255,255,255,.28);flex:none"></span>
          <div>
            <div class="fish-name">${m.name}</div>
            <div class="fish-tag">${m.desc}</div>
          </div>
        </div>
        <button class="du-toggle ${on ? "on" : ""}" type="button" aria-label="切换 ${m.name}"></button>
      `;
      row.querySelector("button").onclick = () => setMascotMask(on ? (mask & ~m.bit) : (mask | m.bit));
      box.appendChild(row);
    });
  }

  function renderThemes() {
    const box = document.getElementById("themeList");
    box.innerHTML = "";
    THEMES.forEach(t => {
      const active = (st.clock_theme || 0) === t.id;
      const row = document.createElement("div");
      row.className = "scene-card" + (active ? " active" : "");
      row.innerHTML = `
        <div class="scene-info">
          <div class="scene-title-row">
            <span class="scene-dot"></span>
            <h3>${t.name}</h3>
            <span class="scene-status">当前</span>
          </div>
          <div class="muted">${t.desc}</div>
        </div>
        <div style="display:flex;gap:5px;flex:none">
          <span style="width:12px;height:12px;border-radius:50%;background:${t.c1};border:1px solid rgba(255,255,255,.25)"></span>
          <span style="width:12px;height:12px;border-radius:50%;background:${t.c2}"></span>
          <span style="width:12px;height:12px;border-radius:50%;background:${t.c3}"></span>
        </div>
      `;
      row.onclick = () => pickTheme(t.id, t.name);
      box.appendChild(row);
    });
  }

  function render() {
    CT.renderTelemetry(st);
    document.getElementById("cityText").textContent = st.city || "--";
    document.getElementById("locMode").textContent = st.manual_loc ? "精准锁定" : "IP 自动";
    document.getElementById("weatherMeta").textContent = st.weather_ok
      ? `实时温度 ${Number(st.temp).toFixed(1)}°C · 相对湿度 ${st.hum}% · 每小时自动校准`
      : "正在后台同步定位与天气...";
    renderMascots();
    renderThemes();
  }

  async function sync() {
    try {
      st = await CT.api("/api/state");
      render();
    } catch (e) {}
  }

  async function pickTheme(id, name) {
    st.clock_theme = id;
    renderThemes();
    try {
      st = await CT.api("/api/clock_theme?id=" + id);
      render();
      CT.toast("已切换主题：" + name);
    } catch (e) {}
  }

  window.setMascotMask = async (mask) => {
    st.clock_mascots = mask;
    renderMascots();
    try {
      st = await CT.api("/api/clock_mascots?mask=" + mask);
      render();
    } catch (e) {}
  };

  window.setCity = async () => {
    const el = document.getElementById("cityInput");
    const q = (el.value || "").trim();
    if (!q) {
      CT.toast("请先输入城市或区县名");
      return;
    }
    try {
      st = await CT.api("/api/weather_loc?q=" + encodeURIComponent(q));
      el.value = "";
      render();
      CT.toast("正在精准定位：" + q);
    } catch (e) {}
  };

  window.useAutoLoc = async () => {
    try {
      st = await CT.api("/api/weather_loc?auto=1");
      render();
      CT.toast("已切换回 IP 自动定位");
    } catch (e) {}
  };

  window.syncWeather = async () => {
    try {
      st = await CT.api("/api/weather_sync");
      render();
      CT.toast("已触发后台校准时钟与天气");
    } catch (e) {}
  };

  async function init() {
    try { await CT.api("/api/scene?id=2"); } catch (e) {}
    sync();
    setInterval(sync, 2500);
  }

  init();
})();
