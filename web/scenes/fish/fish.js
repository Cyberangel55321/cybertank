(() => {
  const SPECIES = [
    { id: 0, name: "小丑鱼",   tag: "中层 · 抢食" },
    { id: 1, name: "金黄鱼",   tag: "上层 · 抢食" },
    { id: 2, name: "蓝紫斗鱼", tag: "中层 · 抢食" },
    { id: 3, name: "蓝唐王鱼", tag: "中下 · 抢食" },
    { id: 4, name: "拟真海龟", tag: "悠游 · 抢食" },
    { id: 5, name: "发光水母", tag: "脉冲 · 滤食" },
    { id: 6, name: "迷你海马", tag: "水草 · 悬游" },
    { id: 7, name: "红龙虾",   tag: "沙底 · 走/游" },
    { id: 8, name: "小螃蟹",   tag: "沙底 · 走/游" },
    { id: 9, name: "珍珠贝壳", tag: "极慢 · 吐泡" }
  ];

  let st = {
    feed: 0, fps: 0, bars: 0,
    counts: [1,1,1,1,1,1,1,1,1,1], total: 10, max_per: 4, max_total: 14
  };

  function buildFishList() {
    const box = document.getElementById("fishList");
    box.innerHTML = "";
    const icons = window.FISH_ICONS || [];
    SPECIES.forEach((sp, i) => {
      const cnt = st.counts[i] || 0;
      const canAdd = cnt < st.max_per && st.total < st.max_total;
      const row = document.createElement("div");
      row.className = "fish-item" + (cnt > 0 ? " active" : "");
      row.innerHTML = `
        <div class="fish-left">
          <div class="fish-icon">${icons[i] || ""}</div>
          <div>
            <div class="fish-name">${sp.name}</div>
            <div class="fish-tag">${sp.tag}</div>
          </div>
        </div>
        <div class="stepper">
          <button type="button" ${cnt <= 0 ? "disabled" : ""} data-d="-1">−</button>
          <b>${cnt}</b>
          <button type="button" ${!canAdd ? "disabled" : ""} data-d="1">+</button>
        </div>
      `;
      row.querySelectorAll("button").forEach(btn => {
        btn.onclick = () => changeFish(sp.id, cnt + Number(btn.dataset.d));
      });
      box.appendChild(row);
    });
  }

  function render() {
    CT.renderTelemetry(st);
    document.getElementById("feedCount").textContent = "已投喂 " + st.feed;
    document.getElementById("fishCap").textContent = `当前 ${st.total} / 上限 ${st.max_total} 只`;
    buildFishList();
  }

  async function sync() {
    try {
      st = await CT.api("/api/state");
      render();
    } catch (e) {}
  }

  async function changeFish(id, cnt) {
    if (cnt < 0) cnt = 0;
    if (cnt > st.max_per) cnt = st.max_per;
    st = await CT.api(`/api/fish?id=${id}&cnt=${cnt}`);
    render();
  }

  window.doFeed = async (n) => {
    st = await CT.api("/api/feed?n=" + n);
    render();
    CT.toast("已投喂 +" + n);
  };

  window.fishAllOn = async () => {
    st = await CT.api("/api/fish?default=1");
    render();
    CT.toast("已开启全部 10 种生物");
  };

  window.fishAllOff = async () => {
    st = await CT.api("/api/fish?clear=1");
    render();
    CT.toast("已清空鱼缸生物");
  };

  async function init() {
    try { await CT.api("/api/scene?id=1"); } catch (e) {}
    sync();
    setInterval(sync, 2500);
  }

  init();
})();
