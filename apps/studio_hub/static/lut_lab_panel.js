/* Project a7C II — Studio Hub Wave 27 Parametric Spectral LUT Lab Panel (`lut_lab_panel.js`)
 * Drop-in vanilla ES2020 extension for the `LUTs & Screen` view (`apps/studio_hub/static/`).
 * Connects directly to GET /api/lut-lab/recipes and POST /api/lut-lab/generate, feeding the
 * generated 33^3 .cube straight into the existing 3D MLUT Pusher (`#mlut-push-btn`) or download!
 */
(function () {
  "use strict";

  async function initSpectralLutLab(hooks) {
    const mount = document.getElementById("lut-lab-mount");
    if (!mount) return;

    const res = await fetch("/api/lut-lab/recipes", { cache: "no-store" });
    if (!res.ok) return;
    const spec = await res.json();

    mount.innerHTML = `
      <div class="surface-card padded-card">
        <div class="card-head">
          <div>
            <h3 class="card-title">Spectral Print-Film LUT Lab (33³ .cube)</h3>
            <p class="card-sub">Synthesize custom Kodak 2383 / Fuji 3513DI / ARRI Reveal / CineStill 800T .cube LUTs and push straight to volatile RAM</p>
          </div>
          <span class="mono-quiet">S-Log3 → Rec.709</span>
        </div>
        <div class="field-group">
          <label class="field-label" for="lab-recipe">Base Photochemical Stock</label>
          <select id="lab-recipe" class="text-input"></select>
        </div>
        <div class="codec-grid">
          <label class="field-group">
            <span class="field-label">Contrast (<span id="lab-contrast-v">+0.00</span>)</span>
            <input type="range" id="lab-contrast" min="-0.50" max="0.50" step="0.05" value="0.00" />
          </label>
          <label class="field-group">
            <span class="field-label">Split Warmth (<span id="lab-warmth-v">+0.00</span>)</span>
            <input type="range" id="lab-warmth" min="-1.00" max="1.00" step="0.05" value="0.00" />
          </label>
          <label class="field-group">
            <span class="field-label">Shadow Density (<span id="lab-shadow-v">+0.00</span>)</span>
            <input type="range" id="lab-shadow" min="-0.50" max="0.50" step="0.05" value="0.00" />
          </label>
          <label class="field-group">
            <span class="field-label">Highlight Shoulder (<span id="lab-shoulder-v">+0.00</span>)</span>
            <input type="range" id="lab-shoulder" min="-0.50" max="0.50" step="0.05" value="0.00" />
          </label>
          <label class="field-group">
            <span class="field-label">Saturation (<span id="lab-sat-v">1.00</span>)</span>
            <input type="range" id="lab-sat" min="0.00" max="1.60" step="0.05" value="1.00" />
          </label>
          <label class="field-group">
            <span class="field-label">Exposure Trim EV (<span id="lab-ev-v">+0.00</span>)</span>
            <input type="range" id="lab-ev" min="-2.00" max="2.00" step="0.10" value="0.00" />
          </label>
        </div>
        <div class="card-actions">
          <button type="button" id="lab-gen-load-btn" class="btn-primary btn-sm">Generate 33³ → Load into Pusher</button>
          <button type="button" id="lab-download-btn" class="btn-secondary btn-sm">Download .cube</button>
          <button type="button" id="lab-reset-btn" class="btn-ghost btn-sm">Reset Sliders</button>
        </div>
      </div>
    `;

    const recipeSelect = document.getElementById("lab-recipe");
    for (const r of spec.recipes || []) {
      const opt = document.createElement("option");
      opt.value = String(r.id || "");
      opt.textContent = String(r.label || r.id || "");
      recipeSelect.appendChild(opt);
    }

    const bindVal = (id, outId, signed) => {
      const inp = document.getElementById(id);
      const out = document.getElementById(outId);
      const upd = () => {
        const v = Number(inp.value);
        out.textContent = (signed && v >= 0 ? "+" : "") + v.toFixed(2);
      };
      inp.addEventListener("input", upd);
      upd();
    };
    bindVal("lab-contrast", "lab-contrast-v", true);
    bindVal("lab-warmth", "lab-warmth-v", true);
    bindVal("lab-shadow", "lab-shadow-v", true);
    bindVal("lab-shoulder", "lab-shoulder-v", true);
    bindVal("lab-sat", "lab-sat-v", false);
    bindVal("lab-ev", "lab-ev-v", true);

    async function requestCube(size) {
      const payload = {
        recipe: document.getElementById("lab-recipe").value,
        size,
        contrast: Number(document.getElementById("lab-contrast").value),
        split_warmth: Number(document.getElementById("lab-warmth").value),
        shadow_density: Number(document.getElementById("lab-shadow").value),
        highlight_shoulder: Number(document.getElementById("lab-shoulder").value),
        saturation: Number(document.getElementById("lab-sat").value),
        exposure_ev: Number(document.getElementById("lab-ev").value),
      };
      const r = await fetch("/api/lut-lab/generate", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(payload),
      });
      const data = await r.json();
      if (!r.ok || !data.valid) throw new Error(data.error || "LUT generation failed");
      return data;
    }

    document.getElementById("lab-gen-load-btn").addEventListener("click", async () => {
      try {
        const data = await requestCube(33);
        if (hooks && typeof hooks.onCubeGenerated === "function") {
          hooks.onCubeGenerated(data.cube_text, data.filename, data.inspection);
        }
      } catch (err) {
        if (hooks && typeof hooks.onError === "function") hooks.onError(String(err));
      }
    });

    document.getElementById("lab-download-btn").addEventListener("click", async () => {
      try {
        const data = await requestCube(33);
        const blob = new Blob([data.cube_text], { type: "text/plain;charset=utf-8" });
        const url = URL.createObjectURL(blob);
        const a = document.createElement("a");
        a.href = url;
        a.download = data.filename;
        a.click();
        URL.revokeObjectURL(url);
      } catch (err) {
        if (hooks && typeof hooks.onError === "function") hooks.onError(String(err));
      }
    });

    document.getElementById("lab-reset-btn").addEventListener("click", () => {
      for (const [id, val] of [
        ["lab-contrast", "0.00"],
        ["lab-warmth", "0.00"],
        ["lab-shadow", "0.00"],
        ["lab-shoulder", "0.00"],
        ["lab-sat", "1.00"],
        ["lab-ev", "0.00"],
      ]) {
        const el = document.getElementById(id);
        el.value = val;
        el.dispatchEvent(new Event("input"));
      }
    });
  }

  window.initSpectralLutLab = initSpectralLutLab;
})();
