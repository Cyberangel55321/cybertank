(() => {
  async function sync() {
    try {
      const st = await CT.api("/api/state");
      CT.renderTelemetry(st);
    } catch (e) {}
  }

  window.pulseTree = async () => {
    const st = await CT.api("/api/feed?n=1");
    CT.renderTelemetry(st);
    CT.toast("已触发彩灯跃动");
  };

  async function init() {
    try { await CT.api("/api/scene?id=0"); } catch (e) {}
    sync();
    setInterval(sync, 2500);
  }

  init();
})();
