#include "portal.h"
#include "backlight_controller.h"
#include "allsky_engine.h"
#include <WiFi.h>
#include <math.h>

static WebServer server(80);
static DNSServer dnsServer;
static bool apModeActive = false;
static bool serverStarted = false;
static AppConfig *activeConfig = nullptr;
bool Portal::pendingLiveRefresh = false;

static const char PORTAL_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0, viewport-fit=cover">
<title>Allsky & Radar View Setup</title>
<link rel="stylesheet" href="https://unpkg.com/leaflet@1.9.4/dist/leaflet.css" />
<script src="https://unpkg.com/leaflet@1.9.4/dist/leaflet.js"></script>
<style>
  :root {
    --bg: #0b111a;
    --card: #131c2a;
    --border: #1f3047;
    --primary: #00d2ff;
    --accent: #00f2a0;
    --warn: #ffb84d;
    --text: #e6f1ff;
    --text-muted: #7e9bb6;
    --danger: #ff4757;
  }
  * { box-sizing: border-box; margin: 0; padding: 0; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; -webkit-tap-highlight-color: transparent; }
  body { background: var(--bg); color: var(--text); padding: 14px 14px 0; min-height: 100vh; }
  .container { max-width: 760px; margin: 0 auto; padding-bottom: 88px; }

  .header { text-align: center; padding: 8px 0 12px; }
  .header h1 { font-size: 20px; color: var(--primary); letter-spacing: 0.8px; }
  .header p { color: var(--text-muted); font-size: 12px; margin-top: 3px; }
  .badge { display: inline-block; background: rgba(0,210,255,0.12); border: 1px solid var(--primary); color: var(--primary); padding: 2px 10px; border-radius: 12px; font-size: 11px; margin-top: 6px; }

  .tabs {
    position: sticky; top: 0; z-index: 50;
    display: grid; grid-template-columns: repeat(4, 1fr); gap: 6px;
    background: rgba(11,17,26,0.95); backdrop-filter: blur(8px);
    padding: 8px 0 10px; margin-bottom: 10px;
    border-bottom: 1px solid var(--border);
  }
  .tab-btn {
    min-height: 44px; padding: 6px 4px;
    background: #101926; border: 1px solid var(--border); border-radius: 10px;
    color: var(--text-muted); font-size: 12px; font-weight: 600;
    cursor: pointer; display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 2px;
    transition: all 0.15s;
  }
  .tab-btn .ico { font-size: 15px; line-height: 1; }
  .tab-btn.active { background: rgba(0,210,255,0.14); border-color: var(--primary); color: var(--primary); box-shadow: 0 0 0 1px rgba(0,210,255,0.2) inset; }

  .tab-panel { display: none; }
  .tab-panel.active { display: block; }

  .card { background: var(--card); border: 1px solid var(--border); border-radius: 12px; padding: 16px; margin-bottom: 14px; box-shadow: 0 4px 16px rgba(0,0,0,0.35); }
  .card-title { font-size: 14px; font-weight: 600; color: var(--primary); margin-bottom: 12px; display: flex; align-items: center; justify-content: space-between; gap: 8px; flex-wrap: wrap; }
  .status-pill { font-size: 11px; font-weight: 600; padding: 3px 9px; border-radius: 10px; background: #080d14; border: 1px solid var(--border); color: var(--accent); }

  .stat-grid { display: grid; grid-template-columns: repeat(2, 1fr); gap: 8px; margin-bottom: 14px; }
  .stat { background: #0b121c; border: 1px solid #1a293d; border-radius: 8px; padding: 8px 10px; }
  .stat-k { font-size: 10px; text-transform: uppercase; letter-spacing: 0.5px; color: var(--text-muted); margin-bottom: 2px; }
  .stat-v { font-size: 13px; font-weight: 600; color: var(--text); }
  @media (min-width: 560px) { .stat-grid { grid-template-columns: repeat(5, 1fr); } }

  .seg { display: grid; grid-template-columns: 1fr 1fr; gap: 6px; background: #080d14; border: 1px solid var(--border); border-radius: 10px; padding: 4px; margin-bottom: 12px; }
  .seg button { min-height: 38px; border: none; border-radius: 7px; background: transparent; color: var(--text-muted); font-size: 13px; font-weight: 600; cursor: pointer; transition: all 0.15s; }
  .seg button.active { background: linear-gradient(135deg, #00d2ff, #0088ff); color: #04101c; }

  .form-group { margin-bottom: 12px; }
  .form-group:last-child { margin-bottom: 0; }
  label { display: block; font-size: 11px; font-weight: 600; color: var(--text-muted); text-transform: uppercase; letter-spacing: 0.4px; margin-bottom: 5px; }
  input[type="text"], input[type="password"], input[type="number"], select {
    width: 100%; min-height: 42px; padding: 9px 12px; background: #080d14; border: 1px solid var(--border); border-radius: 8px; color: var(--text); font-size: 14px; outline: none; transition: border 0.2s;
  }
  input:focus, select:focus { border-color: var(--primary); }

  .row { display: flex; gap: 10px; }
  .row > div { flex: 1; min-width: 0; }
  .row-stack { display: flex; gap: 10px; }
  .row-stack > div { flex: 1; min-width: 0; }
  .inline-action { display: flex; gap: 8px; align-items: stretch; }
  .inline-action select { flex: 1; min-width: 0; }
  .grid-2 { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; }

  .btn { display: inline-flex; align-items: center; justify-content: center; width: 100%; min-height: 44px; padding: 10px 14px; font-size: 14px; font-weight: 600; border-radius: 9px; cursor: pointer; border: none; transition: opacity 0.15s; }
  .btn:active { opacity: 0.8; }
  .btn-primary { background: linear-gradient(135deg, #00d2ff, #0088ff); color: #04101c; }
  .btn-secondary { background: #1c2a3e; color: var(--text); border: 1px solid var(--border); font-size: 13px; min-height: 40px; }
  .btn-quick { width: auto; min-height: 42px; padding: 0 14px; white-space: nowrap; font-size: 13px; font-weight: 700; background: linear-gradient(135deg, #00f2a0, #00b0ff); color: #04101c; }
  .btn-quick-blue { background: linear-gradient(135deg, #00d2ff, #0077ff); color: #fff; }
  .btn-danger { background: rgba(255,71,87,0.14); color: var(--danger); border: 1px solid var(--danger); font-size: 13px; }

  .presets { display: flex; flex-wrap: wrap; gap: 6px; margin-top: 6px; }
  .preset-btn { background: #0b1420; border: 1px solid var(--border); color: var(--text-muted); font-size: 12px; padding: 6px 10px; border-radius: 7px; cursor: pointer; }
  .preset-btn:hover { border-color: var(--primary); color: var(--primary); }

  .checkbox-group { display: flex; align-items: center; gap: 10px; margin-top: 10px; min-height: 30px; }
  .checkbox-group input { width: 20px; height: 20px; accent-color: var(--primary); cursor: pointer; flex-shrink: 0; }
  .checkbox-group label { margin-bottom: 0; text-transform: none; font-size: 13px; font-weight: 500; color: var(--text); cursor: pointer; }

  .range-wrap.is-disabled { opacity: 0.45; pointer-events: none; }
  .range-container { display: flex; align-items: center; gap: 12px; }
  .range-container input[type="range"] { flex: 1; height: 32px; accent-color: var(--primary); cursor: pointer; }
  .range-val { font-size: 14px; font-weight: 700; color: var(--primary); min-width: 66px; text-align: right; font-variant-numeric: tabular-nums; }
  .hint { font-size: 11px; color: var(--text-muted); margin-top: 5px; }
  .feedback { font-size: 12px; color: var(--accent); margin-top: 6px; min-height: 16px; text-align: right; }

  .divider { border: none; border-top: 1px solid var(--border); margin: 14px 0; }
  #map { height: 260px; width: 100%; border-radius: 8px; border: 1px solid var(--border); background: #080d14; }
  .leaflet-container { background: #0b111a; }

  .save-bar {
    position: fixed; left: 0; right: 0; bottom: 0; z-index: 60;
    background: rgba(11,17,26,0.96); backdrop-filter: blur(8px);
    border-top: 1px solid var(--border);
    padding: 10px 14px calc(10px + env(safe-area-inset-bottom));
  }
  .save-bar-inner { max-width: 760px; margin: 0 auto; }

  @media (max-width: 599px) {
    body { padding: 10px 10px 0; }
    .card { padding: 14px; }
    .row-stack, .grid-2 { display: grid; grid-template-columns: 1fr; gap: 10px; }
    .tab-btn { font-size: 11px; }
  }
</style>
</head>
<body>
<div class="container">
  <div class="header">
    <h1>ALLSKY &amp; RADAR VIEW</h1>
    <p>Dual/Single Display Weather &amp; Sky Scope</p>
    <div class="badge">v1.3.1 &bull; Dual GC9B72 360&times;360 &bull; MQTT &bull; RainViewer</div>
  </div>

  <nav class="tabs" aria-label="Settings sections">
    <button type="button" class="tab-btn" data-tab="system" onclick="switchTab('system')"><span class="ico">&#x2699;&#xFE0F;</span><span>System</span></button>
    <button type="button" class="tab-btn active" data-tab="display" onclick="switchTab('display')"><span class="ico">&#x1F5A5;&#xFE0F;</span><span>Display</span></button>
    <button type="button" class="tab-btn" data-tab="radar" onclick="switchTab('radar')"><span class="ico">&#x1F327;&#xFE0F;</span><span>Radar</span></button>
    <button type="button" class="tab-btn" data-tab="mqtt" onclick="switchTab('mqtt')"><span class="ico">&#x1F4E1;</span><span>MQTT</span></button>
  </nav>

  <form action="/save" method="POST" id="cfg-form">
    <!-- TAB 1: SYSTEM -->
    <section class="tab-panel" id="tab-system">
      <div class="card">
        <div class="card-title">&#x1F4F6; Wi-Fi Connection</div>
        <button type="button" class="btn btn-secondary" onclick="scanWifi()" style="margin-bottom:10px;">Scan Wi-Fi Networks</button>
        <div id="wifi-scan-list"></div>
        <div class="form-group">
          <label for="ssid">Wi-Fi SSID</label>
          <input type="text" name="ssid" id="ssid" value="{{SSID}}" placeholder="Your Wi-Fi SSID">
        </div>
        <div class="form-group">
          <label for="pass">Password</label>
          <input type="password" name="pass" id="pass" value="{{PASS}}" placeholder="Wi-Fi Password">
        </div>
      </div>

      <div class="card">
        <div class="card-title">Device Management</div>
        <button type="button" class="btn btn-danger" onclick="if(confirm('Reboot device?')) document.getElementById('reboot-form').submit();">Reboot Device</button>
        <div style="text-align:center; margin-top:16px; font-size:12px; color:var(--text-muted);">
          <a href="https://github.com/oldjiberjaber/AllskyRadarView" target="_blank" style="color:var(--primary); text-decoration:none; display:inline-flex; align-items:center; gap:6px;">
            <svg height="15" width="15" viewBox="0 0 16 16" fill="currentColor"><path d="M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82.64-.18 1.32-.27 2-.27.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38A8.013 8.013 0 0016 8c0-4.42-3.58-8-8-8z"></path></svg>
            oldjiberjaber/AllskyRadarView (v1.3.1)
          </a>
        </div>
      </div>
    </section>

    <!-- TAB 2: DISPLAY -->
    <section class="tab-panel active" id="tab-display">
      <div class="card" style="border-color:var(--primary);">
        <div class="card-title">
          <span>&#x1F4A1; Live Backlight &amp; Presence</span>
          <span class="status-pill" id="bl-status">{{BL_STATUS}}</span>
        </div>
        <div class="stat-grid">
          <div class="stat"><div class="stat-k">Backlight</div><div class="stat-v" id="bl-level">{{BL_LEVEL}}</div></div>
          <div class="stat"><div class="stat-k">Presence</div><div class="stat-v" id="bl-presence">{{BL_PRESENCE}}</div></div>
          <div class="stat"><div class="stat-k">Sensor</div><div class="stat-v" id="bl-sensor">{{BL_SENSOR}}</div></div>
          <div class="stat"><div class="stat-k">Lux</div><div class="stat-v" id="bl-lux">{{BL_LUX}}</div></div>
          <div class="stat"><div class="stat-k">MQTT</div><div class="stat-v" id="bl-mqtt">{{BL_MQTT}}</div></div>
        </div>

        <label>Backlight Mode</label>
        <div class="seg">
          <button type="button" id="seg-auto" onclick="setBacklightMode(1)">Auto (Motion)</button>
          <button type="button" id="seg-manual" onclick="setBacklightMode(0)">Manual</button>
        </div>

        <div id="auto-range-wrap">
          <div class="form-group">
            <label for="auto_min">Auto Dark Floor (Min %)</label>
            <div class="range-container">
              <input type="range" name="auto_min" id="auto_min" min="5" max="80" value="{{AUTO_MIN}}" oninput="onAutoRangeInput('min')" onchange="onAutoRangeCommit()">
              <span class="range-val" id="amin-val">{{AUTO_MIN}}%</span>
            </div>
          </div>
          <div class="form-group" style="margin-bottom:4px;">
            <label for="auto_max">Auto Daylight Ceiling (Max %)</label>
            <div class="range-container">
              <input type="range" name="auto_max" id="auto_max" min="20" max="100" value="{{AUTO_MAX}}" oninput="onAutoRangeInput('max')" onchange="onAutoRangeCommit()">
              <span class="range-val" id="amax-val">{{AUTO_MAX}}%</span>
            </div>
          </div>
          <div class="hint">Gamma 2.2 curve calibrated 5&ndash;1000 lx &bull; smooth ramp</div>
        </div>

        <div class="range-wrap" id="brightness-wrap">
          <label for="brightness-slider">Manual Brightness (Live PWM 0&ndash;255)</label>
          <div class="range-container">
            <input type="range" name="brightness" id="brightness-slider" min="0" max="255" value="{{BRIGHTNESS}}" oninput="onBrightnessInput(this.value)" onchange="onBrightnessCommit(this.value)">
            <span class="range-val" id="bval">{{BRIGHTNESS}}/255</span>
          </div>
        </div>
        <div class="hint" id="brightness-hint">Switch to Manual above to adjust live</div>
        <div class="feedback" id="bl-feedback"></div>
      </div>

      <div class="card" style="border-color:var(--accent);">
        <div class="card-title" style="color:var(--accent);">&#x1F5A5;&#xFE0F; Operating Mode</div>
        <div class="form-group">
          <label for="mode">Screen Routing</label>
          <div class="inline-action">
            <select name="mode" id="mode" onchange="updateModeUI()">
              <option value="0" {{MODE_0}}>Dual Screens (Allsky + Radar)</option>
              <option value="1" {{MODE_1}}>Single: Radar Only</option>
              <option value="2" {{MODE_2}}>Single: Allsky Only</option>
              <option value="3" {{MODE_3}}>Single: Timed Carousel</option>
            </select>
            <button type="button" id="btn-apply-mode" class="btn btn-quick" onclick="applyModeQuick()">&#x26A1; Switch</button>
          </div>
          <div class="feedback" id="mode-status"></div>
        </div>
        <div class="form-group" id="carousel-group" style="display:none;">
          <label for="car_int">Carousel Switch Interval (Seconds)</label>
          <input type="number" name="car_int" id="car_int" min="5" max="300" value="{{CAR_INT}}">
        </div>
      </div>

      <div class="card">
        <div class="card-title">Overlays &amp; Time</div>
        <div class="checkbox-group">
          <input type="checkbox" name="rings" id="rings" value="1" {{RINGS_CHECKED}}>
          <label for="rings">Show Tactical Range Rings &amp; Cardinal Markers</label>
        </div>
        <div class="checkbox-group">
          <input type="checkbox" name="clock" id="clock" value="1" {{CLOCK_CHECKED}}>
          <label for="clock">Show Local Time &amp; Capture Timestamp</label>
        </div>
        <div class="form-group" style="margin-top:12px;">
          <label for="tz">Timezone (POSIX string)</label>
          <input type="text" name="tz" id="tz" value="{{TZ}}" placeholder="GMT0BST,M3.5.0/1,M10.5.0">
        </div>
      </div>
    </section>

    <!-- TAB 3: RADAR -->
    <section class="tab-panel" id="tab-radar">
      <div class="card">
        <div class="card-title">&#x1F327;&#xFE0F; Radar &amp; Cloud Layer</div>
        <div class="form-group">
          <label for="product">Layer Source</label>
          <div class="inline-action">
            <select name="product" id="product">
              <option value="0" {{PROD_0}}>RainViewer Radar (Default)</option>
              <option value="1" {{PROD_1}}>OpenWeatherMap Cloud Cover</option>
            </select>
            <button type="button" id="btn-apply-layer" class="btn btn-quick btn-quick-blue" onclick="applyLayerQuick()">&#x26A1; Switch</button>
          </div>
          <div class="feedback" id="layer-status"></div>
        </div>
        <div class="form-group">
          <label for="owm_key">OpenWeatherMap API Key</label>
          <input type="password" name="owm_key" id="owm_key" value="{{OWM_KEY}}" placeholder="32-character OWM API Key">
        </div>
      </div>

      <div class="card">
        <div class="card-title">&#x1F4CD; Radar Center Location</div>
        <div class="form-group">
          <label for="loc">Location Label</label>
          <input type="text" name="loc" id="loc" value="{{LOC}}" placeholder="e.g. London, UK" maxlength="32">
        </div>
        <div class="row">
          <div class="form-group">
            <label for="lat">Latitude</label>
            <input type="number" step="0.0001" name="lat" id="lat" value="{{LAT}}">
          </div>
          <div class="form-group">
            <label for="lon">Longitude</label>
            <input type="number" step="0.0001" name="lon" id="lon" value="{{LON}}">
          </div>
        </div>
        <div class="row" style="margin-top:4px;">
          <button type="button" class="btn btn-secondary" onclick="detectGPS()">&#x1F4CD; Use GPS</button>
          <button type="button" class="btn btn-secondary" onclick="toggleMap()" style="border-color:var(--primary); color:var(--primary);">&#x1F5FA;&#xFE0F; Map Picker</button>
        </div>
        <div id="map-container" style="display:none; margin-top:10px;">
          <div id="map"></div>
          <div class="hint" style="text-align:center;">Click map or drag the pin. Blue circle = radar scope area.</div>
        </div>
        <label style="margin-top:12px;">Quick Presets</label>
        <div class="presets">
          <button type="button" class="preset-btn" onclick="setLoc('London, UK', 51.5074, -0.1278)">London</button>
          <button type="button" class="preset-btn" onclick="setLoc('New York, US', 40.7128, -74.0060)">New York</button>
          <button type="button" class="preset-btn" onclick="setLoc('Paris, FR', 48.8566, 2.3522)">Paris</button>
          <button type="button" class="preset-btn" onclick="setLoc('Berlin, DE', 52.5200, 13.4050)">Berlin</button>
          <button type="button" class="preset-btn" onclick="setLoc('Tokyo, JP', 35.6762, 139.6503)">Tokyo</button>
          <button type="button" class="preset-btn" onclick="setLoc('Sydney, AU', -33.8688, 151.2093)">Sydney</button>
          <button type="button" class="preset-btn" onclick="setLoc('Los Angeles, US', 34.0522, -118.2437)">LA</button>
          <button type="button" class="preset-btn" onclick="setLoc('Chicago, US', 41.8781, -87.6298)">Chicago</button>
        </div>
      </div>

      <div class="card">
        <div class="card-title">Visuals, Animation &amp; Telemetry</div>
        <div class="grid-2">
          <div class="form-group">
            <label for="zoom-select">Zoom Level</label>
            <select name="zoom" id="zoom-select">
              <option value="4" {{ZOOM_4}}>Z4 (~200 km)</option>
              <option value="5" {{ZOOM_5}}>Z5 (~100 km)</option>
              <option value="6" {{ZOOM_6}}>Z6 (~50 km)</option>
              <option value="7" {{ZOOM_7}}>Z7 (~25 km)</option>
            </select>
          </div>
          <div class="form-group">
            <label for="color">Color Palette</label>
            <select name="color" id="color">
              <option value="2" {{COL_2}}>Universal Blue</option>
              <option value="1" {{COL_1}}>Original RainViewer</option>
              <option value="3" {{COL_3}}>TITAN Weather</option>
              <option value="4" {{COL_4}}>The Weather Channel</option>
              <option value="5" {{COL_5}}>Meteored</option>
              <option value="6" {{COL_6}}>NEXRAD Level III</option>
              <option value="7" {{COL_7}}>Rainbow</option>
              <option value="8" {{COL_8}}>Dark Sky</option>
              <option value="0" {{COL_0}}>Black &amp; White</option>
            </select>
          </div>
          <div class="form-group">
            <label for="refresh">Refresh Interval</label>
            <select name="refresh" id="refresh">
              <option value="5" {{REF_5}}>5 Minutes</option>
              <option value="10" {{REF_10}}>10 Minutes</option>
              <option value="15" {{REF_15}}>15 Minutes</option>
              <option value="30" {{REF_30}}>30 Minutes</option>
            </select>
          </div>
          <div class="form-group">
            <label for="aframes">History Frames</label>
            <select name="aframes" id="aframes">
              <option value="5" {{AFRAME_5}}>5 Frames (~40m)</option>
              <option value="3" {{AFRAME_3}}>3 Frames (~20m)</option>
              <option value="8" {{AFRAME_8}}>8 Frames (~1.2h)</option>
              <option value="0" {{AFRAME_0}}>Static Only</option>
            </select>
          </div>
          <div class="form-group">
            <label for="aspeed">Frame Speed</label>
            <select name="aspeed" id="aspeed">
              <option value="400" {{ASPEED_400}}>Fast (400 ms)</option>
              <option value="700" {{ASPEED_700}}>Normal (700 ms)</option>
              <option value="1000" {{ASPEED_1000}}>Slow (1.0 s)</option>
            </select>
          </div>
          <div class="form-group">
            <label for="adwell">Live Frame Pause</label>
            <select name="adwell" id="adwell">
              <option value="2000" {{ADWELL_2000}}>2.0 s</option>
              <option value="3500" {{ADWELL_3500}}>3.5 s</option>
              <option value="5000" {{ADWELL_5000}}>5.0 s</option>
            </select>
          </div>
        </div>
        <div class="checkbox-group">
          <input type="checkbox" name="smooth" id="smooth" value="1" {{SMOOTH_CHECKED}}>
          <label for="smooth">Smooth radar interpolation</label>
        </div>
        <div class="checkbox-group">
          <input type="checkbox" name="snow" id="snow" value="1" {{SNOW_CHECKED}}>
          <label for="snow">Show distinct snow/ice colors</label>
        </div>
        <hr class="divider">
        <div class="checkbox-group" style="margin-top:0;">
          <input type="checkbox" name="telem" id="telem" value="1" {{TELEM_CHECKED}}>
          <label for="telem">Open-Meteo Temp, Humidity &amp; Wind Vector</label>
        </div>
        <div class="form-group" style="margin-top:10px;">
          <label for="units">Units</label>
          <select name="units" id="units">
            <option value="0" {{UNIT_0}}>Celsius (&deg;C) &amp; km/h</option>
            <option value="1" {{UNIT_1}}>Fahrenheit (&deg;F) &amp; mph</option>
          </select>
        </div>
      </div>
    </section>

    <!-- TAB 4: MQTT -->
    <section class="tab-panel" id="tab-mqtt">
      <div class="card">
        <div class="card-title">&#x1F4E1; Allsky &amp; Motion Sensor (MQTT Stream)</div>
        <div class="row-stack">
          <div class="form-group" style="flex:2;">
            <label for="mq_host">MQTT Broker IP / Host</label>
            <input type="text" name="mq_host" id="mq_host" value="{{MQ_HOST}}" placeholder="e.g. 192.168.0.6">
          </div>
          <div class="form-group" style="flex:1;">
            <label for="mq_port">Port</label>
            <input type="number" name="mq_port" id="mq_port" value="{{MQ_PORT}}" placeholder="1883">
          </div>
        </div>
        <div class="form-group">
          <label for="mq_topic">Allsky Image Topic</label>
          <input type="text" name="mq_topic" id="mq_topic" value="{{MQ_TOPIC}}" placeholder="indi-allsky/thumbnail">
        </div>
        <div class="row-stack">
          <div class="form-group">
            <label for="mq_user">MQTT User (Optional)</label>
            <input type="text" name="mq_user" id="mq_user" value="{{MQ_USER}}">
          </div>
          <div class="form-group">
            <label for="mq_pass">MQTT Password (Optional)</label>
            <input type="password" name="mq_pass" id="mq_pass" value="{{MQ_PASS}}">
          </div>
        </div>
        <hr class="divider">
        <div class="form-group">
          <label for="auto_bl">Motion Sensor Backlight Control</label>
          <select name="auto_bl" id="auto_bl" onchange="syncBacklightUI(this.value === '1')">
            <option value="1" {{AUTO_BL_1}}>Enabled &mdash; Auto Backlight &amp; Presence (Default)</option>
            <option value="0" {{AUTO_BL_0}}>Disabled &mdash; Manual Brightness (Previous Mode)</option>
          </select>
        </div>
        <div class="form-group" id="motion-topic-group">
          <label for="mq_motion">Motion Sensor MQTT Topic</label>
          <input type="text" name="mq_motion" id="mq_motion" value="{{MQ_MOTION}}" placeholder="zigbee2mqtt/StudyMotion">
          <div class="hint">Subscribes to &lt;topic&gt; and &lt;topic&gt;/availability</div>
        </div>
      </div>
    </section>
  </form>

  <form id="reboot-form" action="/restart" method="POST" style="display:none;"></form>
</div>

<div class="save-bar">
  <div class="save-bar-inner">
    <button type="submit" form="cfg-form" class="btn btn-primary">Save &amp; Apply Configuration</button>
  </div>
</div>

<script>
var map = null;
var marker = null;
var rangeCircle = null;
var brTimer = null;
var isDraggingBr = false;

function switchTab(name) {
  var btns = document.querySelectorAll('.tab-btn');
  var panels = document.querySelectorAll('.tab-panel');
  btns.forEach(function(b) { b.classList.toggle('active', b.getAttribute('data-tab') === name); });
  panels.forEach(function(p) { p.classList.toggle('active', p.id === 'tab-' + name); });
  try { sessionStorage.setItem('ar_tab', name); } catch (e) {}
  if (name === 'radar' && map) {
    var mc = document.getElementById('map-container');
    if (mc && mc.style.display !== 'none') setTimeout(function() { map.invalidateSize(); }, 150);
  }
}

(function restoreTab() {
  try {
    var saved = sessionStorage.getItem('ar_tab');
    if (saved && document.getElementById('tab-' + saved)) switchTab(saved);
  } catch (e) {}
})();

function updateModeUI() {
  var mode = parseInt(document.getElementById('mode').value);
  var carGroup = document.getElementById('carousel-group');
  if (carGroup) carGroup.style.display = (mode === 3) ? 'block' : 'none';
}
updateModeUI();

function syncBacklightUI(isAuto) {
  var sel = document.getElementById('auto_bl');
  if (sel) sel.value = isAuto ? '1' : '0';
  var bAuto = document.getElementById('seg-auto');
  var bMan = document.getElementById('seg-manual');
  if (bAuto) bAuto.classList.toggle('active', isAuto);
  if (bMan) bMan.classList.toggle('active', !isAuto);
  var mg = document.getElementById('motion-topic-group');
  if (mg) mg.style.display = isAuto ? 'block' : 'none';
  var arWrap = document.getElementById('auto-range-wrap');
  if (arWrap) arWrap.style.display = isAuto ? 'block' : 'none';
  var wrap = document.getElementById('brightness-wrap');
  if (wrap) wrap.style.display = isAuto ? 'none' : 'block';
  var hint = document.getElementById('brightness-hint');
  if (hint) {
    hint.style.display = isAuto ? 'none' : 'block';
    hint.innerText = isAuto ? '' : 'Drag slider for live PWM preview; release to save';
  }
}

var arTimer = null;
function clampAutoRange(changed) {
  var mnEl = document.getElementById('auto_min');
  var mxEl = document.getElementById('auto_max');
  if (!mnEl || !mxEl) return { mn: 10, mx: 100 };
  var mn = parseInt(mnEl.value, 10) || 10;
  var mx = parseInt(mxEl.value, 10) || 100;
  if (mn > mx) {
    if (changed === 'min') { mx = mn; mxEl.value = mx; }
    else { mn = mx; mnEl.value = mn; }
  }
  var mnV = document.getElementById('amin-val');
  var mxV = document.getElementById('amax-val');
  if (mnV) mnV.innerText = mn + '%';
  if (mxV) mxV.innerText = mx + '%';
  return { mn: mn, mx: mx };
}

function sendAutoRange(save) {
  var r = clampAutoRange('');
  var fb = document.getElementById('bl-feedback');
  fetch('/set-brightness?auto_min=' + r.mn + '&auto_max=' + r.mx + '&save=' + (save ? '1' : '0'), { method: 'POST' })
    .then(function(res) { return res.json(); })
    .then(function(d) {
      var lvl = document.getElementById('bl-level');
      if (lvl) lvl.innerText = d.brightness_pct + '% (' + d.brightness_pwm + '/255)';
      if (save && fb) {
        fb.innerText = 'Saved range ' + d.auto_min_pct + '%\u2013' + d.auto_max_pct + '%';
        setTimeout(function() { if (fb) fb.innerText = ''; }, 1800);
      }
    })
    .catch(function() {});
}

function onAutoRangeInput(changed) {
  isDraggingBr = true;
  clampAutoRange(changed);
  if (arTimer) clearTimeout(arTimer);
  arTimer = setTimeout(function() { sendAutoRange(false); }, 120);
}

function onAutoRangeCommit() {
  isDraggingBr = false;
  if (arTimer) clearTimeout(arTimer);
  sendAutoRange(true);
}

(function initBlUI() {
  var sel = document.getElementById('auto_bl');
  syncBacklightUI(!sel || sel.value === '1');
})();

function setBacklightMode(isAuto) {
  syncBacklightUI(isAuto === 1);
  var fb = document.getElementById('bl-feedback');
  if (fb) fb.innerText = isAuto ? 'Switching to Auto...' : 'Switching to Manual...';
  var val = document.getElementById('brightness-slider').value;
  var url = '/set-brightness?auto_bl=' + isAuto + (isAuto === 0 ? '&value=' + encodeURIComponent(val) : '') + '&save=1';
  fetch(url, { method: 'POST' })
    .then(function(r) { return r.json(); })
    .then(function(d) {
      if (fb) fb.innerText = d.auto_brightness ? 'Auto mode active' : ('Manual PWM ' + d.brightness_pwm + '/255 saved');
      refreshStatus();
      setTimeout(function() { if (fb) fb.innerText = ''; }, 2500);
    })
    .catch(function() { if (fb) fb.innerText = 'Error updating mode'; });
}

function sendBrightness(val, save) {
  var fb = document.getElementById('bl-feedback');
  fetch('/set-brightness?value=' + encodeURIComponent(val) + '&save=' + (save ? '1' : '0'), { method: 'POST' })
    .then(function(r) { return r.json(); })
    .then(function(d) {
      var lvl = document.getElementById('bl-level');
      if (lvl) lvl.innerText = d.brightness_pct + '% (' + d.brightness_pwm + '/255)';
      if (save && fb) {
        fb.innerText = 'Saved PWM ' + d.brightness_pwm + '/255';
        setTimeout(function() { if (fb) fb.innerText = ''; }, 1800);
      }
    })
    .catch(function() {});
}

function onBrightnessInput(val) {
  isDraggingBr = true;
  var bval = document.getElementById('bval');
  if (bval) bval.innerText = val + '/255';
  var sel = document.getElementById('auto_bl');
  if (sel && sel.value === '1') return;
  if (brTimer) clearTimeout(brTimer);
  brTimer = setTimeout(function() { sendBrightness(val, false); }, 120);
}

function onBrightnessCommit(val) {
  isDraggingBr = false;
  var bval = document.getElementById('bval');
  if (bval) bval.innerText = val + '/255';
  var sel = document.getElementById('auto_bl');
  if (sel && sel.value === '1') return;
  if (brTimer) clearTimeout(brTimer);
  sendBrightness(val, true);
}

function getRadarRadiusMeters(zoom) {
  if (zoom <= 4) return 200000;
  if (zoom == 5) return 100000;
  if (zoom == 6) return 50000;
  return 25000;
}

function initOrUpdateMap() {
  var lat = parseFloat(document.getElementById('lat').value) || 51.5074;
  var lon = parseFloat(document.getElementById('lon').value) || -0.1278;
  var zoomSelect = document.getElementById('zoom-select');
  var zoomLevel = parseInt(zoomSelect ? zoomSelect.value : 6) || 6;
  var mapZoom = zoomLevel + 2;

  if (!map) {
    map = L.map('map').setView([lat, lon], mapZoom);
    L.tileLayer('https://tile.openstreetmap.org/{z}/{x}/{y}.png', {
      attribution: '&copy; OpenStreetMap contributors',
      maxZoom: 19
    }).addTo(map);

    marker = L.marker([lat, lon], { draggable: true }).addTo(map);
    rangeCircle = L.circle([lat, lon], {
      radius: getRadarRadiusMeters(zoomLevel),
      color: '#00d2ff', fillColor: '#00d2ff', fillOpacity: 0.15, weight: 2, dashArray: '5, 5'
    }).addTo(map);

    marker.on('dragend', function() {
      var pos = marker.getLatLng();
      updateFromLatLng(pos.lat, pos.lng);
    });
    map.on('click', function(e) {
      marker.setLatLng(e.latlng);
      updateFromLatLng(e.latlng.lat, e.latlng.lng);
    });
    if (zoomSelect) {
      zoomSelect.addEventListener('change', function() {
        var newZ = parseInt(this.value) || 6;
        if (rangeCircle) rangeCircle.setRadius(getRadarRadiusMeters(newZ));
        if (map) map.setZoom(newZ + 2);
      });
    }
  } else {
    map.setView([lat, lon], mapZoom);
    marker.setLatLng([lat, lon]);
    rangeCircle.setLatLng([lat, lon]);
    rangeCircle.setRadius(getRadarRadiusMeters(zoomLevel));
    map.invalidateSize();
  }
}

function updateFromLatLng(lat, lng) {
  document.getElementById('lat').value = lat.toFixed(4);
  document.getElementById('lon').value = lng.toFixed(4);
  if (rangeCircle) rangeCircle.setLatLng([lat, lng]);
  fetch('https://nominatim.openstreetmap.org/reverse?format=json&lat=' + lat + '&lon=' + lng)
    .then(function(res) { return res.json(); })
    .then(function(data) {
      if (data && data.address) {
        var city = data.address.city || data.address.town || data.address.village || data.address.county || 'Custom';
        var country = data.address.country_code ? data.address.country_code.toUpperCase() : '';
        document.getElementById('loc').value = (city + ', ' + country).substring(0, 32);
      }
    }).catch(function() {});
}

function toggleMap() {
  var container = document.getElementById('map-container');
  if (container.style.display === 'none') {
    container.style.display = 'block';
    setTimeout(initOrUpdateMap, 150);
  } else {
    container.style.display = 'none';
  }
}

function setLoc(name, lat, lon) {
  document.getElementById('loc').value = name;
  document.getElementById('lat').value = lat;
  document.getElementById('lon').value = lon;
  if (map) initOrUpdateMap();
}

function detectGPS() {
  if (navigator.geolocation) {
    navigator.geolocation.getCurrentPosition(function(pos) {
      var lat = pos.coords.latitude;
      var lon = pos.coords.longitude;
      document.getElementById('lat').value = lat.toFixed(4);
      document.getElementById('lon').value = lon.toFixed(4);
      document.getElementById('loc').value = 'My Location';
      updateFromLatLng(lat, lon);
      if (map) initOrUpdateMap();
    }, function() { alert('Could not obtain GPS coordinates.'); });
  } else { alert('Geolocation not supported by browser.'); }
}

function scanWifi() {
  var list = document.getElementById('wifi-scan-list');
  list.innerHTML = '<div class="hint" style="color:var(--primary);margin-bottom:8px;">Scanning networks...</div>';
  fetch('/scan').then(function(res) { return res.json(); }).then(function(data) {
    if (!data.length) { list.innerHTML = '<div class="hint" style="margin-bottom:8px;">No networks found.</div>'; return; }
    var html = '<div class="presets" style="margin-bottom:12px;">';
    data.forEach(function(net) {
      var s = String(net.ssid).replace(/'/g, '');
      html += '<button type="button" class="preset-btn" onclick="document.getElementById(\'ssid\').value=\'' + s + '\'">' + s + ' (' + net.rssi + 'dBm)</button>';
    });
    html += '</div>';
    list.innerHTML = html;
  }).catch(function() { list.innerHTML = '<div class="hint" style="color:var(--danger);margin-bottom:8px;">Scan failed.</div>'; });
}

function applyLayerQuick() {
  var prod = document.getElementById('product').value;
  var key = document.getElementById('owm_key') ? encodeURIComponent(document.getElementById('owm_key').value) : '';
  var btn = document.getElementById('btn-apply-layer');
  var status = document.getElementById('layer-status');
  btn.innerText = 'Switching...'; btn.disabled = true;
  fetch('/switch-layer?product=' + prod + '&owm_key=' + key, { method: 'POST' })
    .then(function(r) { return r.json(); })
    .then(function() {
      btn.innerText = 'Applied';
      status.innerText = 'Switched to ' + (prod == '1' ? 'OWM Cloud Cover' : 'Precipitation Radar');
      setTimeout(function() { btn.innerText = '\u26A1 Switch'; btn.disabled = false; status.innerText = ''; }, 2200);
    })
    .catch(function() { btn.innerText = '\u26A1 Switch'; btn.disabled = false; status.innerText = 'Error applying layer'; });
}

function applyModeQuick() {
  var mode = document.getElementById('mode').value;
  var carIntInput = document.getElementById('car_int');
  var carInt = carIntInput ? carIntInput.value : 30;
  var btn = document.getElementById('btn-apply-mode');
  var status = document.getElementById('mode-status');
  btn.innerText = 'Switching...'; btn.disabled = true;
  fetch('/switch-mode?mode=' + mode + '&car_int=' + carInt, { method: 'POST' })
    .then(function(r) { return r.json(); })
    .then(function() {
      btn.innerText = 'Applied';
      var modeNames = ['Dual Screens', 'Radar Only', 'Allsky Only', 'Timed Carousel'];
      status.innerText = 'Switched to ' + (modeNames[parseInt(mode)] || 'Selected Mode');
      setTimeout(function() { btn.innerText = '\u26A1 Switch'; btn.disabled = false; status.innerText = ''; }, 2200);
    })
    .catch(function() { btn.innerText = '\u26A1 Switch'; btn.disabled = false; status.innerText = 'Error switching mode'; });
}

function refreshStatus() {
  fetch('/status')
    .then(function(r) { return r.json(); })
    .then(function(d) {
      var st = document.getElementById('bl-status');
      if (st) {
        st.innerText = d.status || 'Unknown';
        if (!d.auto_brightness) st.style.color = '#00d2ff';
        else if (d.status === 'OFF (No Presence)') st.style.color = '#7e9bb6';
        else if (d.status === 'Sensor Offline (Fallback ON)') st.style.color = '#ffb84d';
        else st.style.color = '#00f2a0';
      }
      var lvl = document.getElementById('bl-level');
      if (lvl && !isDraggingBr) lvl.innerText = d.brightness_pct + '% (' + d.brightness_pwm + '/255)';
      var pr = document.getElementById('bl-presence');
      if (pr) pr.innerText = d.auto_brightness ? (d.presence ? 'Detected' : 'None') : 'Disabled';
      var sn = document.getElementById('bl-sensor');
      if (sn) sn.innerText = d.auto_brightness ? (d.sensor_online ? 'Online' : 'Offline') : 'Disabled';
      var lx = document.getElementById('bl-lux');
      if (lx) lx.innerText = d.auto_brightness ? (d.lux_received ? (Number(d.lux).toFixed(1) + ' lx (' + d.lux_age_sec + 's)') : 'Waiting...') : 'Disabled';
      var mq = document.getElementById('bl-mqtt');
      if (mq) mq.innerText = d.mqtt_connected ? 'Connected' : 'Disconnected';
    })
    .catch(function() {});
}
setInterval(refreshStatus, 3000);
</script>
</body>
</html>
)rawliteral";

void Portal::setupRoutes() {
    server.on("/", HTTP_GET, handleRoot);
    server.on("/save", HTTP_POST, handleSave);
    server.on("/switch-mode", HTTP_ANY, handleSwitchMode);
    server.on("/switch-layer", HTTP_ANY, handleSwitchLayer);
    server.on("/set-brightness", HTTP_ANY, handleSetBrightness);
    server.on("/scan", HTTP_GET, handleScan);
    server.on("/status", HTTP_GET, handleStatus);
    server.on("/restart", HTTP_POST, handleRestart);
    server.on("/favicon.ico", HTTP_GET, []() { server.send(204); });
    server.onNotFound(handleNotFound);
}

void Portal::startAP(AppConfig &currentConfig) {
    activeConfig = &currentConfig;
    apModeActive = true;

    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP("AllskyRadar-Setup", "");

    IPAddress apIP(192, 168, 4, 1);
    WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));

    dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
    dnsServer.start(53, "*", apIP);

    setupRoutes();
    server.begin();
    serverStarted = true;
    Serial.printf("[PORTAL] Captive Access Point started: SSID='AllskyRadar-Setup', IP=%s\n", WiFi.softAPIP().toString().c_str());
}

void Portal::startLocalServer(AppConfig &currentConfig) {
    activeConfig = &currentConfig;
    apModeActive = false;

    setupRoutes();
    server.begin();
    serverStarted = true;
    Serial.printf("[PORTAL] Local HTTP Server running at http://%s/\n", WiFi.localIP().toString().c_str());
}

void Portal::handle() {
    if (!serverStarted) return;
    if (apModeActive) {
        dnsServer.processNextRequest();
    }
    server.handleClient();
}

bool Portal::isAPMode() {
    return apModeActive;
}

bool Portal::isRunning() {
    return serverStarted;
}

void Portal::handleRoot() {
    if (!activeConfig) {
        server.send(500, "text/plain", "Configuration pointer missing");
        return;
    }

    String html = FPSTR(PORTAL_HTML);

    // Operating Mode
    html.replace("{{MODE_0}}", activeConfig->display_mode == MODE_DUAL_DISPLAY ? "selected" : "");
    html.replace("{{MODE_1}}", activeConfig->display_mode == MODE_SINGLE_RADAR ? "selected" : "");
    html.replace("{{MODE_2}}", activeConfig->display_mode == MODE_SINGLE_ALLSKY ? "selected" : "");
    html.replace("{{MODE_3}}", activeConfig->display_mode == MODE_SINGLE_CAROUSEL ? "selected" : "");
    html.replace("{{CAR_INT}}", String(activeConfig->carousel_interval_sec));

    // Wi-Fi
    html.replace("{{SSID}}", String(activeConfig->wifi_ssid));
    html.replace("{{PASS}}", String(activeConfig->wifi_pass));

    // Allsky MQTT
    html.replace("{{MQ_HOST}}", String(activeConfig->mqtt_host));
    html.replace("{{MQ_PORT}}", String(activeConfig->mqtt_port));
    html.replace("{{MQ_TOPIC}}", String(activeConfig->mqtt_topic));
    html.replace("{{MQ_USER}}", String(activeConfig->mqtt_user));
    html.replace("{{MQ_PASS}}", String(activeConfig->mqtt_pass));
    html.replace("{{MQ_MOTION}}", String(activeConfig->motion_topic));
    html.replace("{{AUTO_BL_1}}", activeConfig->auto_brightness ? "selected" : "");
    html.replace("{{AUTO_BL_0}}", !activeConfig->auto_brightness ? "selected" : "");

    // Location & Radar
    html.replace("{{LOC}}", String(activeConfig->location_name));
    html.replace("{{LAT}}", String(activeConfig->latitude, 4));
    html.replace("{{LON}}", String(activeConfig->longitude, 4));

    // Data Product
    html.replace("{{PROD_0}}", activeConfig->data_product == 0 ? "selected" : "");
    html.replace("{{PROD_1}}", activeConfig->data_product == 1 ? "selected" : "");
    html.replace("{{OWM_KEY}}", String(activeConfig->owm_api_key));

    // Telemetry & Units
    html.replace("{{TELEM_CHECKED}}", activeConfig->show_telemetry ? "checked" : "");
    html.replace("{{UNIT_0}}", activeConfig->temp_units == 0 ? "selected" : "");
    html.replace("{{UNIT_1}}", activeConfig->temp_units == 1 ? "selected" : "");

    // Zoom
    html.replace("{{ZOOM_4}}", activeConfig->zoom == 4 ? "selected" : "");
    html.replace("{{ZOOM_5}}", activeConfig->zoom == 5 ? "selected" : "");
    html.replace("{{ZOOM_6}}", activeConfig->zoom == 6 ? "selected" : "");
    html.replace("{{ZOOM_7}}", activeConfig->zoom == 7 ? "selected" : "");

    // Colors
    for (int i = 0; i <= 8; i++) {
        char tag[16];
        snprintf(tag, sizeof(tag), "{{COL_%d}}", i);
        html.replace(tag, activeConfig->color_scheme == i ? "selected" : "");
    }

    // Motion Loop & History
    html.replace("{{AFRAME_0}}", activeConfig->anim_frames == 0 ? "selected" : "");
    html.replace("{{AFRAME_3}}", activeConfig->anim_frames == 3 ? "selected" : "");
    html.replace("{{AFRAME_5}}", activeConfig->anim_frames == 5 ? "selected" : "");
    html.replace("{{AFRAME_8}}", activeConfig->anim_frames == 8 ? "selected" : "");

    html.replace("{{ASPEED_400}}", activeConfig->anim_speed_ms == 400 ? "selected" : "");
    html.replace("{{ASPEED_700}}", activeConfig->anim_speed_ms == 700 ? "selected" : "");
    html.replace("{{ASPEED_1000}}", activeConfig->anim_speed_ms == 1000 ? "selected" : "");

    html.replace("{{ADWELL_2000}}", activeConfig->anim_dwell_ms == 2000 ? "selected" : "");
    html.replace("{{ADWELL_3500}}", activeConfig->anim_dwell_ms == 3500 ? "selected" : "");
    html.replace("{{ADWELL_5000}}", activeConfig->anim_dwell_ms == 5000 ? "selected" : "");

    // Refresh intervals
    html.replace("{{REF_5}}", activeConfig->refresh_interval_min == 5 ? "selected" : "");
    html.replace("{{REF_10}}", activeConfig->refresh_interval_min == 10 ? "selected" : "");
    html.replace("{{REF_15}}", activeConfig->refresh_interval_min == 15 ? "selected" : "");
    html.replace("{{REF_30}}", activeConfig->refresh_interval_min == 30 ? "selected" : "");

    // Checkboxes
    html.replace("{{SMOOTH_CHECKED}}", activeConfig->smooth ? "checked" : "");
    html.replace("{{SNOW_CHECKED}}", activeConfig->snow ? "checked" : "");
    html.replace("{{RINGS_CHECKED}}", activeConfig->show_range_rings ? "checked" : "");
    html.replace("{{CLOCK_CHECKED}}", activeConfig->show_clock ? "checked" : "");

    // Display & System
    html.replace("{{BRIGHTNESS}}", String(activeConfig->brightness));
    html.replace("{{AUTO_MIN}}", String(activeConfig->auto_min_pct));
    html.replace("{{AUTO_MAX}}", String(activeConfig->auto_max_pct));
    html.replace("{{TZ}}", String(activeConfig->timezone));

    // Backlight & Presence Diagnostics
    bool autoActive = (activeConfig->auto_brightness != 0) && (activeConfig->motion_topic[0] != '\0');
    BacklightSnapshot snap = BacklightController::getSnapshot();
    const char *blStatus = BacklightController::getStatusText(snap, *activeConfig);
    uint8_t activePwm = autoActive ? snap.activePwm : activeConfig->brightness;
    uint8_t activePct = autoActive ? snap.activePct : (uint8_t)lroundf((activeConfig->brightness * 100.0f) / 255.0f);
    html.replace("{{BL_STATUS}}", String(blStatus));
    html.replace("{{BL_LEVEL}}", String(activePct) + "% (" + String(activePwm) + "/255)");
    html.replace("{{BL_PRESENCE}}", autoActive ? (snap.studyPresence ? "Detected" : "None") : "Disabled");
    html.replace("{{BL_SENSOR}}", autoActive ? (snap.studyMotionOnline ? "Online" : "Offline") : "Disabled");
    unsigned long luxAgeSec = (snap.luxTimestamp == 0) ? 0UL : ((millis() - snap.luxTimestamp) / 1000UL);
    html.replace("{{BL_LUX}}", autoActive ? (snap.luxTimestamp == 0 ? String("Waiting...") : (String(snap.localLux, 1) + " lx (" + String(luxAgeSec) + "s)")) : String("Disabled"));
    html.replace("{{BL_MQTT}}", AllskyEngine::isConnected() ? "Connected" : "Disconnected");

    server.send(200, "text/html", html);
}

void Portal::handleSave() {
    if (!activeConfig) return;

    char oldSsid[33];
    char oldPass[65];
    strncpy(oldSsid, activeConfig->wifi_ssid, sizeof(oldSsid) - 1);
    strncpy(oldPass, activeConfig->wifi_pass, sizeof(oldPass) - 1);
    oldSsid[sizeof(oldSsid) - 1] = '\0';
    oldPass[sizeof(oldPass) - 1] = '\0';

    if (server.hasArg("mode")) activeConfig->display_mode = server.arg("mode").toInt();
    if (server.hasArg("car_int")) activeConfig->carousel_interval_sec = server.arg("car_int").toInt();

    if (server.hasArg("ssid")) strncpy(activeConfig->wifi_ssid, server.arg("ssid").c_str(), sizeof(activeConfig->wifi_ssid) - 1);
    if (server.hasArg("pass")) strncpy(activeConfig->wifi_pass, server.arg("pass").c_str(), sizeof(activeConfig->wifi_pass) - 1);

    if (server.hasArg("mq_host")) strncpy(activeConfig->mqtt_host, server.arg("mq_host").c_str(), sizeof(activeConfig->mqtt_host) - 1);
    if (server.hasArg("mq_port")) activeConfig->mqtt_port = server.arg("mq_port").toInt();
    if (server.hasArg("mq_topic")) strncpy(activeConfig->mqtt_topic, server.arg("mq_topic").c_str(), sizeof(activeConfig->mqtt_topic) - 1);
    if (server.hasArg("mq_user")) strncpy(activeConfig->mqtt_user, server.arg("mq_user").c_str(), sizeof(activeConfig->mqtt_user) - 1);
    if (server.hasArg("mq_pass")) strncpy(activeConfig->mqtt_pass, server.arg("mq_pass").c_str(), sizeof(activeConfig->mqtt_pass) - 1);

    if (server.hasArg("loc")) strncpy(activeConfig->location_name, server.arg("loc").c_str(), sizeof(activeConfig->location_name) - 1);
    if (server.hasArg("product")) activeConfig->data_product = server.arg("product").toInt();
    if (server.hasArg("owm_key")) strncpy(activeConfig->owm_api_key, server.arg("owm_key").c_str(), sizeof(activeConfig->owm_api_key) - 1);
    if (server.hasArg("units")) activeConfig->temp_units = server.arg("units").toInt();
    activeConfig->show_telemetry = server.hasArg("telem") ? 1 : 0;

    if (server.hasArg("lat")) activeConfig->latitude = server.arg("lat").toFloat();
    if (server.hasArg("lon")) activeConfig->longitude = server.arg("lon").toFloat();
    if (server.hasArg("zoom")) activeConfig->zoom = server.arg("zoom").toInt();
    if (server.hasArg("color")) activeConfig->color_scheme = server.arg("color").toInt();
    if (server.hasArg("refresh")) activeConfig->refresh_interval_min = server.arg("refresh").toInt();

    if (server.hasArg("aframes")) activeConfig->anim_frames = server.arg("aframes").toInt();
    if (server.hasArg("aspeed")) activeConfig->anim_speed_ms = server.arg("aspeed").toInt();
    if (server.hasArg("adwell")) activeConfig->anim_dwell_ms = server.arg("adwell").toInt();

    activeConfig->smooth = server.hasArg("smooth") ? 1 : 0;
    activeConfig->snow = server.hasArg("snow") ? 1 : 0;
    activeConfig->show_range_rings = server.hasArg("rings") ? 1 : 0;
    activeConfig->show_clock = server.hasArg("clock") ? 1 : 0;

    if (server.hasArg("auto_bl")) {
        activeConfig->auto_brightness = (server.arg("auto_bl").toInt() != 0) ? 1 : 0;
    }
    if (server.hasArg("mq_motion")) {
        String mt = server.arg("mq_motion");
        mt.trim();
        while (mt.endsWith("/")) {
            mt.remove(mt.length() - 1);
        }
        if (mt.length() == 0 && activeConfig->auto_brightness) {
            mt = DEFAULT_MOTION_TOPIC;
        }
        strncpy(activeConfig->motion_topic, mt.c_str(), sizeof(activeConfig->motion_topic) - 1);
        activeConfig->motion_topic[sizeof(activeConfig->motion_topic) - 1] = '\0';
    }
    if (server.hasArg("auto_min")) {
        int mn = server.arg("auto_min").toInt();
        if (mn < 5) mn = 5;
        if (mn > 80) mn = 80;
        activeConfig->auto_min_pct = (uint8_t)mn;
    }
    if (server.hasArg("auto_max")) {
        int mx = server.arg("auto_max").toInt();
        if (mx < 20) mx = 20;
        if (mx > 100) mx = 100;
        activeConfig->auto_max_pct = (uint8_t)mx;
    }
    if (activeConfig->auto_max_pct < activeConfig->auto_min_pct) {
        activeConfig->auto_max_pct = activeConfig->auto_min_pct;
    }
    if (server.hasArg("brightness")) {
        int br = server.arg("brightness").toInt();
        if (br < 0) br = 0;
        if (br > 255) br = 255;
        activeConfig->brightness = (uint8_t)br;
    }
    if (server.hasArg("tz")) strncpy(activeConfig->timezone, server.arg("tz").c_str(), sizeof(activeConfig->timezone) - 1);

    BacklightController::setAutoRange(activeConfig->auto_min_pct, activeConfig->auto_max_pct);
    ConfigManager::save(*activeConfig);

    bool wifiChanged = (strcmp(oldSsid, activeConfig->wifi_ssid) != 0) || (strcmp(oldPass, activeConfig->wifi_pass) != 0);

    if (wifiChanged || apModeActive) {
        String resp = "<html><body style='background:#0b111a;color:#00d2ff;font-family:sans-serif;text-align:center;padding-top:50px;'>"
                      "<h2>Wi-Fi Updated!</h2><p style='color:#e6f1ff;margin-top:10px;'>Rebooting device to connect to new network...</p>"
                      "<script>setTimeout(function(){ window.location.href='/'; }, 4000);</script></body></html>";
        server.send(200, "text/html", resp);
        delay(1000);
        ESP.restart();
    } else {
        setenv("TZ", activeConfig->timezone, 1);
        tzset();
        pendingLiveRefresh = true;

        String resp = "<html><body style='background:#0b111a;color:#00d2ff;font-family:sans-serif;text-align:center;padding-top:50px;'>"
                      "<h2>Settings Applied!</h2><p style='color:#00f2a0;font-size:18px;margin-top:10px;'>Updating display live (No reboot required)...</p>"
                      "<script>setTimeout(function(){ window.location.href='/'; }, 1500);</script></body></html>";
        server.send(200, "text/html", resp);
    }
}

bool Portal::isLiveRefreshRequested() {
    bool r = pendingLiveRefresh;
    pendingLiveRefresh = false;
    return r;
}

void Portal::handleSwitchMode() {
    if (!activeConfig) {
        server.send(500, "application/json", "{\"status\":\"error\"}");
        return;
    }
    if (server.hasArg("mode")) {
        activeConfig->display_mode = server.arg("mode").toInt();
        if (server.hasArg("car_int")) {
            activeConfig->carousel_interval_sec = server.arg("car_int").toInt();
        }
        ConfigManager::save(*activeConfig);
        pendingLiveRefresh = true;
        const char* modeNames[] = {"Dual Screens", "Radar Only", "Allsky Only", "Timed Carousel"};
        int m = activeConfig->display_mode;
        const char* name = (m >= 0 && m <= 3) ? modeNames[m] : "Unknown";
        Serial.printf("[PORTAL] Quick switched display mode to: %d (%s)\n", m, name);
    }
    server.send(200, "application/json", "{\"status\":\"ok\",\"mode\":" + String(activeConfig->display_mode) + "}");
}

void Portal::handleSwitchLayer() {
    if (!activeConfig) {
        server.send(500, "application/json", "{\"status\":\"error\"}");
        return;
    }
    if (server.hasArg("product")) {
        activeConfig->data_product = server.arg("product").toInt();
    }
    if (server.hasArg("owm_key")) {
        strncpy(activeConfig->owm_api_key, server.arg("owm_key").c_str(), sizeof(activeConfig->owm_api_key) - 1);
    }
    ConfigManager::save(*activeConfig);
    pendingLiveRefresh = true;
    Serial.printf("[PORTAL] Quick switched layer source to: %s\n", 
        activeConfig->data_product == 1 ? "OPENWEATHERMAP CLOUD" : "PRECIPITATION RADAR");
    server.send(200, "application/json", "{\"status\":\"ok\",\"product\":" + String(activeConfig->data_product) + "}");
}

void Portal::handleSetBrightness() {
    if (!activeConfig) {
        server.send(500, "application/json", "{\"status\":\"error\"}");
        return;
    }

    bool autoChanged = false;
    bool shouldSave = server.hasArg("save") && (server.arg("save").toInt() != 0);

    if (server.hasArg("auto_bl")) {
        uint8_t newAuto = (server.arg("auto_bl").toInt() != 0) ? 1 : 0;
        if (newAuto != activeConfig->auto_brightness) {
            activeConfig->auto_brightness = newAuto;
            autoChanged = true;
        }
    }
    bool rangeChanged = false;
    if (server.hasArg("auto_min")) {
        int mn = server.arg("auto_min").toInt();
        if (mn < 5) mn = 5;
        if (mn > 80) mn = 80;
        activeConfig->auto_min_pct = (uint8_t)mn;
        rangeChanged = true;
    }
    if (server.hasArg("auto_max")) {
        int mx = server.arg("auto_max").toInt();
        if (mx < 20) mx = 20;
        if (mx > 100) mx = 100;
        activeConfig->auto_max_pct = (uint8_t)mx;
        rangeChanged = true;
    }
    if (activeConfig->auto_max_pct < activeConfig->auto_min_pct) {
        activeConfig->auto_max_pct = activeConfig->auto_min_pct;
        rangeChanged = true;
    }
    if (server.hasArg("value")) {
        int br = server.arg("value").toInt();
        if (br < 0) br = 0;
        if (br > 255) br = 255;
        activeConfig->brightness = (uint8_t)br;
    }

    if (rangeChanged) {
        BacklightController::setAutoRange(activeConfig->auto_min_pct, activeConfig->auto_max_pct);
    }
    if (autoChanged) {
        AllskyEngine::init(*activeConfig);
    }
    if (shouldSave) {
        ConfigManager::save(*activeConfig);
    }

    BacklightSnapshot snap = BacklightController::getSnapshot();
    bool activeAuto = (activeConfig->auto_brightness != 0) && (activeConfig->motion_topic[0] != '\0');
    const char *blStatus = BacklightController::getStatusText(snap, *activeConfig);
    uint8_t activePwm = activeAuto ? snap.activePwm : activeConfig->brightness;
    uint8_t activePct = activeAuto ? snap.activePct : (uint8_t)lroundf((activeConfig->brightness * 100.0f) / 255.0f);

    char json[320];
    snprintf(json, sizeof(json),
        "{\"status\":\"ok\",\"auto_brightness\":%s,\"brightness\":%u,"
        "\"auto_min_pct\":%u,\"auto_max_pct\":%u,"
        "\"brightness_pct\":%u,\"brightness_pwm\":%u,\"bl_status\":\"%s\"}",
        activeAuto ? "true" : "false",
        (unsigned int)activeConfig->brightness,
        (unsigned int)activeConfig->auto_min_pct,
        (unsigned int)activeConfig->auto_max_pct,
        (unsigned int)activePct,
        (unsigned int)activePwm,
        blStatus
    );
    server.send(200, "application/json", json);
}

void Portal::handleScan() {
    int n = WiFi.scanNetworks();
    String json = "[";
    for (int i = 0; i < n; ++i) {
        if (i > 0) json += ",";
        json += "{\"ssid\":\"" + WiFi.SSID(i) + "\",\"rssi\":" + String(WiFi.RSSI(i)) + "}";
    }
    json += "]";
    server.send(200, "application/json", json);
}

void Portal::handleStatus() {
    if (!activeConfig) {
        server.send(500, "application/json", "{\"error\":\"config_missing\"}");
        return;
    }

    BacklightSnapshot snap = BacklightController::getSnapshot();
    bool activeAuto = (activeConfig->auto_brightness != 0) && (activeConfig->motion_topic[0] != '\0');
    const char *statusText = BacklightController::getStatusText(snap, *activeConfig);
    uint8_t activePwm = activeAuto ? snap.activePwm : activeConfig->brightness;
    uint8_t activePct = activeAuto ? snap.activePct : (uint8_t)lroundf((activeConfig->brightness * 100.0f) / 255.0f);

    char safeTopic[64];
    size_t ti = 0;
    for (size_t i = 0; activeConfig->motion_topic[i] != '\0' && ti < sizeof(safeTopic) - 1; i++) {
        unsigned char c = (unsigned char)activeConfig->motion_topic[i];
        if (c >= 0x20 && c != '"' && c != '\\') {
            safeTopic[ti++] = (char)c;
        }
    }
    safeTopic[ti] = '\0';

    unsigned long luxAgeSec = (snap.luxTimestamp == 0) ? 0UL : ((millis() - snap.luxTimestamp) / 1000UL);
    char json[480];
    snprintf(json, sizeof(json),
        "{\"mqtt_connected\":%s,\"auto_brightness\":%s,\"motion_topic\":\"%s\",\"status\":\"%s\","
        "\"auto_min_pct\":%u,\"auto_max_pct\":%u,"
        "\"presence\":%s,\"sensor_online\":%s,\"lux_received\":%s,"
        "\"lux\":%.1f,\"lux_age_sec\":%lu,\"brightness_pct\":%u,\"brightness_pwm\":%u}",
        AllskyEngine::isConnected() ? "true" : "false",
        activeAuto ? "true" : "false",
        safeTopic,
        statusText,
        (unsigned int)activeConfig->auto_min_pct,
        (unsigned int)activeConfig->auto_max_pct,
        snap.studyPresence ? "true" : "false",
        snap.studyMotionOnline ? "true" : "false",
        (snap.luxTimestamp != 0) ? "true" : "false",
        snap.localLux,
        luxAgeSec,
        (unsigned int)activePct,
        (unsigned int)activePwm
    );
    server.send(200, "application/json", json);
}

void Portal::handleRestart() {
    server.send(200, "text/html", "<html><body style='background:#0b111a;color:#00d2ff;font-family:sans-serif;text-align:center;padding-top:50px;'><h2>Rebooting...</h2></body></html>");
    delay(1000);
    ESP.restart();
}

void Portal::handleNotFound() {
    if (apModeActive) {
        server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
        server.send(302, "text/plain", "");
    } else {
        server.send(404, "text/plain", "Not Found");
    }
}
