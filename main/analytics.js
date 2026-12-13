(() => {
  const element = id => document.getElementById(id);
  const set = (id, text) => {
    if (element(id).textContent !== String(text)) element(id).textContent = text;
  };
  const integer = new Intl.NumberFormat('en');
  const localDate = new Intl.DateTimeFormat('en-GB', {dateStyle: 'short', timeStyle: 'short'});
  const dayLabel = new Intl.DateTimeFormat('en-GB', {day: 'numeric', month: 'short'});
  const timezone = Intl.DateTimeFormat().resolvedOptions().timeZone;
  const slotMs = 900000;
  const panel = element('analytics-panel');
  let cached;
  let busy = false;
  let illustrative = false;
  const hourLabel = new Intl.DateTimeFormat('en-GB', {hour: '2-digit', minute: '2-digit', hourCycle: 'h23'});
  const plotDescriptions = ['Physical detections', 'Red-light crossings',
    'Intervals grouped by vehicle count', 'Share of intervals at or below each count'];
  const sampleVolumes = [8, 12, 10, 18, 16, 12, 14, 22, 31, 49, 37, 19];
  const sampleCrossings = [0, 1, 0, 1, 0, 0, 1, 1, 2, 4, 1, 1];

  async function fetchData(view) {
    const query = view ? '?view=' + view : '';
    const response = await fetch('/api/analytics' + query, {cache: 'no-store', signal: AbortSignal.timeout(6000)});
    if (!response.ok) throw new Error('Analytics data unavailable');
    return response.json();
  }

  function syncClock() {
    return fetch('/api/analytics/time', {
      method: 'POST', headers: {'X-Traffic-UTC': String(Date.now())}, signal: AbortSignal.timeout(4000)
    }).catch(() => {});
  }

  const rate = (vehicles, crossings) => vehicles > 0 && crossings <= vehicles
    ? (100 * crossings / vehicles).toFixed(2) + '%' : '—';

  function groupTime(time, mode) {
    const date = new Date(time);
    if (mode === 'day') return new Date(date.getFullYear(), date.getMonth(), date.getDate()).getTime();
    return mode === 'hour' ? time - date.getMinutes() * 60000 : time;
  }

  function periods(bins, mode) {
    const groups = new Map();
    for (const [slot, vehicles, crossings, simulatedNS, simulatedEW, samples, covered] of bins) {
      const time = groupTime(slot * slotMs, mode);
      const group = groups.get(time) || {time, vehicles: 0, crossings: 0, simulatedNS: 0, simulatedEW: 0, samples: 0, covered: 0};
      group.vehicles += vehicles;
      group.crossings += crossings;
      group.simulatedNS += simulatedNS;
      group.simulatedEW += simulatedEW;
      group.samples += samples;
      group.covered += covered;
      groups.set(time, group);
    }
    return [...groups.values()].sort((a, b) => a.time - b.time);
  }

  function describe(point, mode) {
    const label = mode === 'day' ? dayLabel.format(point.time) : localDate.format(point.time);
    return label + ' · ' + point.vehicles + ' detected · ' + point.crossings + ' possible violations · ' +
      rate(point.covered, point.crossings) + ' violation rate · Simulated N–S / E–W ' +
      point.simulatedNS + ' / ' + point.simulatedEW;
  }

  const svgNS = 'http://www.w3.org/2000/svg';
  function svg(name, attributes, text) {
    const node = document.createElementNS(svgNS, name);
    for (const [key, value] of Object.entries(attributes)) node.setAttribute(key, value);
    if (text !== undefined) node.textContent = text;
    return node;
  }

  function drawPlot(id, title, points, {bars, color, percent, detail}) {
    const root = element(id);
    const figure = svg('svg', {viewBox: '0 0 560 230', class: 'analytics-svg', 'aria-label': title});
    root.replaceChildren(figure);
    const top = 17, baseline = 197, left = 43, right = 546;
    const step = (right - left) / Math.max(1, points.length);
    const ticks = percent ? 25 : Math.max(1, Math.ceil(Math.max(0, ...points.map(p => p.value || 0)) / 4));
    const height = value => (baseline - top) * value / (ticks * 4);
    const center = index => left + (index + .5) * step;
    for (let i = 0; i <= 4; i++) {
      const y = baseline - height(ticks * i);
      figure.append(svg('line', {x1: left, y1: y, x2: right, y2: y, class: 'plot-grid'}));
      figure.append(svg('text', {x: left - 7, y: y + 4, 'text-anchor': 'end', class: 'plot-axis'},
        ticks * i + (percent ? '%' : '')));
    }
    if (!points.length) {
      figure.append(svg('text', {x: 295, y: 109, 'text-anchor': 'middle', class: 'plot-axis'}, 'No timed observations'));
      return;
    }
    const labelsEvery = Math.max(1, Math.ceil(points.length / 12));
    let path = '', connected = false;
    points.forEach((point, index) => {
      const x = center(index);
      if (index % labelsEvery === 0 || index === points.length - 1 && points.length % labelsEvery !== 1) {
        figure.append(svg('text', {x, y: 218, 'text-anchor': 'middle', class: 'plot-axis'}, point.label));
      }
      if (point.value === null) {
        connected = false;
        return;
      }
      const y = baseline - height(point.value);
      if (bars) {
        const width = Math.min(46, step * .76);
        figure.append(svg('rect', {x: x - width / 2, y, width, height: baseline - y, rx: 4, fill: color}));
      } else {
        path += (connected ? ' L' : ' M') + x + ' ' + y;
        connected = true;
      }
    });
    if (!bars) {
      figure.append(svg('path', {d: path, fill: 'none', stroke: color, 'stroke-width': 2.2}));
      points.forEach((point, i) => {
        if (point.value !== null) figure.append(svg('circle', {
          cx: center(i), cy: baseline - height(point.value), r: 3.4, fill: color, stroke: 'var(--surface)', 'stroke-width': 1.3
        }));
      });
    }
    points.forEach((point, i) => {
      const label = detail(point);
      const hit = svg('rect', {x: left + i * step, y: top, width: step, height: baseline - top,
        class: 'plot-target', fill: 'transparent', tabindex: 0, 'aria-label': label});
      hit.append(svg('title', {}, label));
      hit.addEventListener('focus', () => set('analytics-point', label));
      hit.addEventListener('click', () => set('analytics-point', label));
      figure.append(hit);
    });
  }

  function drawDistribution(observed) {
    const max = Math.max(0, ...observed.map(p => p.vehicles));
    const width = Math.max(1, Math.ceil((max + 1) / 8));
    const buckets = Array.from({length: observed.length ? 1 + Math.floor(max / width) : 0}, (_, i) => ({
      label: width === 1 ? String(i) : (i * width) + '–' + ((i + 1) * width - 1), value: 0,
    }));
    for (const point of observed) buckets[Math.floor(point.vehicles / width)].value++;
    drawPlot('plot-frequency', 'Frequency of vehicle counts per interval', buckets, {
      bars: true, color: '#47727d',
      detail: point => point.label + ' vehicles · ' + point.value + ' observed intervals',
    });
    let accumulated = 0;
    const curve = observed.length ? [{label: '<0', value: 0}, ...buckets.map((point, i) => {
      accumulated += point.value;
      return {label: '≤' + ((i + 1) * width - 1), value: Math.round(100 * accumulated / observed.length)};
    })] : [];
    drawPlot('plot-cumulative', 'Cumulative frequency of vehicle counts', curve, {
      bars: false, color: 'var(--accent)', percent: true,
      detail: point => point.label + ' vehicles · ' + point.value + '% of observed intervals',
    });
  }

  function renderCharts(groups, mode) {
    const groupName = mode === 'day' ? 'day' : mode === 'quarter' ? '15 minutes' : 'hour';
    set('plot-volume-title', 'Vehicle volume by ' + groupName);
    set('plot-red-title', 'Possible violations by ' + groupName);
    const observed = groups.slice(-(mode === 'day' ? 7 : 48));
    let columns = [];
    if (observed.length) {
      const size = mode === 'hour' ? 3600000 : slotMs;
      const last = observed.at(-1).time;
      const first = Math.max(observed[0].time, last - 47 * size);
      columns = mode === 'day' ? observed.map(point => point.time) :
        Array.from({length: 1 + Math.floor((last - first) / size)}, (_, i) => last - i * size).reverse();
    }
    const byTime = new Map(observed.map(point => [point.time, point]));
    const titleTime = mode === 'day' ? dayLabel : hourLabel;
    const series = (field) => columns.map(time => ({
      label: titleTime.format(time), value: byTime.get(time)?.[field] ?? null,
      details: byTime.has(time) ? describe(byTime.get(time), mode) : localDate.format(time) + ' · No observations',
    }));
    const detail = point => point.details;
    drawPlot('plot-volume', 'Vehicle volume', series('vehicles'), {bars: true, color: 'var(--accent)', detail});
    drawPlot('plot-red', 'Possible red-light violations', series('crossings'), {bars: false, color: 'var(--danger)', detail});
    drawDistribution(observed);
    set('analytics-point', observed.length ? describe(observed.at(-1), mode) :
      'Timed activity will appear after clock synchronization and a flash checkpoint.');
  }

  function showIllustrative() {
    const start = new Date();
    start.setHours(8, 0, 0, 0);
    const groups = sampleVolumes.map((vehicles, i) => ({
      time: start.getTime() + i * 3600000, vehicles, crossings: sampleCrossings[i], covered: vehicles,
      simulatedNS: 0, simulatedEW: 0,
    }));
    set('analytics-status', 'Illustrative data only. ESP32 measurements appear under Live data.');
    set('analytics-chart-source', 'Illustrative data only. ESP32 measurements appear under Live data.');
    for (const id of ['analytics-vehicles-note', 'analytics-crossings-note', 'analytics-covered', 'analytics-peak-note']) {
      set(id, 'Illustrative value');
    }
    for (const note of document.querySelectorAll('.analytics-chart-note')) note.textContent = 'Illustrative data';
    set('analytics-vehicles', sampleVolumes.reduce((a, b) => a + b));
    set('analytics-crossings', sampleCrossings.reduce((a, b) => a + b));
    set('analytics-rate', rate(sampleVolumes.reduce((a, b) => a + b), sampleCrossings.reduce((a, b) => a + b)));
    set('analytics-peak', '17:00');
    set('analytics-comparison', 'Example observation period · 08:00–19:00');
    renderCharts(groups, 'hour');
  }

  function populate(id, entries) {
    const rows = entries.map(entry => {
      const row = document.createElement('tr');
      for (const value of entry) {
        const cell = document.createElement('td');
        if (value instanceof Node) cell.append(value);
        else cell.textContent = value;
        row.append(cell);
      }
      return row;
    });
    element(id).replaceChildren(...rows);
  }

  const seconds = (sum, count) => count ? (sum / count / 1000).toFixed(1) + ' s' : '—';
  const names = {
    session: 'Session started', clock_sync: 'Clock synchronized', vehicle_detected: 'Vehicle detected',
    red_light_crossing: 'Possible red-light violation', simulated_demand: 'Simulated arrival',
    phase_transition: 'Signal phase changed', emergency_requested: 'Emergency requested',
    priority_green: 'Priority green', ultrasonic_sample: 'Ultrasonic health sample', camera_sample: 'Camera health sample',
    uvc_error: 'Camera error', uvc_recovery: 'Camera recovered'
  };

  const evidenceViewer = element('evidence-viewer');
  const evidenceImage = element('evidence-viewer-image');
  const evidenceStatus = element('evidence-viewer-status');
  const evidenceDirectLink = element('evidence-viewer-link');
  let renderedSnapshots;

  evidenceImage.addEventListener('load', () => {
    if (!evidenceViewer.open) return;
    evidenceImage.hidden = false;
    evidenceStatus.hidden = true;
  });
  evidenceImage.addEventListener('error', () => {
    if (!evidenceViewer.open) return;
    evidenceImage.hidden = true;
    evidenceStatus.hidden = false;
    evidenceStatus.textContent = 'The snapshot is unavailable or has expired.';
  });
  evidenceViewer.addEventListener('close', () => {
    if (!evidenceViewer.open) evidenceImage.removeAttribute('src');
  });

  function evidenceLink(photo) {
    if (!/^\/api\/analytics\?view=evidence&(?:id=\d+|session=\d+&time=\d+)$/.test(photo.evidence_ref)) return '—';
    const link = document.createElement('a');
    const time = photo.timestamp_utc === null ? '' : localDate.format(photo.timestamp_utc);
    link.href = photo.evidence_ref;
    link.className = 'evidence-link';
    link.textContent = 'View snapshot';
    link.setAttribute('aria-label', time ? 'View snapshot from ' + time : 'View crossing snapshot');
    link.addEventListener('click', event => {
      if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return;
      event.preventDefault();
      set('evidence-viewer-time', time ? 'North–South · ' + time : 'North–South');
      evidenceImage.hidden = true;
      evidenceStatus.hidden = false;
      evidenceStatus.textContent = 'Loading snapshot.';
      evidenceDirectLink.href = link.href;
      evidenceViewer.showModal();
      evidenceImage.src = link.href;
    });
    return link;
  }

  function renderSnapshots(snapshots, clockSynced) {
    if (renderedSnapshots !== snapshots) {
      populate('analytics-snapshots', snapshots.slice().sort((a, b) => b.timestamp_utc - a.timestamp_utc)
        .map(photo => [localDate.format(photo.timestamp_utc), evidenceLink(photo)]));
      renderedSnapshots = snapshots;
    }
    element('analytics-evidence-list').hidden = !snapshots.length;
    element('analytics-evidence-empty').hidden = Boolean(snapshots.length);
    set('analytics-evidence-empty', clockSynced ? 'No crossing snapshots are available.' : 'Waiting for clock synchronization.');
  }

  function render(meta, bins, events) {
    set('analytics-chart-source', 'Physical detections from the HC-SR04');
    set('analytics-vehicles-note', 'Physical N–S detections');
    set('analytics-crossings-note', 'N–S red-light crossings');
    set('analytics-peak-note', 'Highest observed hour');
    document.querySelectorAll('.analytics-chart-note').forEach((note, i) => note.textContent = plotDescriptions[i]);
    const vehicles = meta.modes.reduce((sum, m) => sum + m.vehicles, 0);
    const crossings = meta.modes.reduce((sum, m) => sum + m.crossings, 0);
    set('analytics-vehicles', integer.format(vehicles));
    set('analytics-crossings', integer.format(crossings));
    const covered = meta.modes.reduce((sum, m) => sum + m.covered, 0);
    set('analytics-rate', rate(covered, crossings));
    set('analytics-covered', integer.format(covered) + ' detections with known signal state');
    const storage = meta.storage === 'ESP_OK' ? 'LittleFS log' : 'Storage status ' + meta.storage;
    const clock = meta.clock_synced ? 'Browser time · ' + timezone : 'Waiting for browser time';
    const queued = meta.pending ? ' · ' + meta.pending + ' queued' : '';
    const missed = meta.dropped ? ' · ' + meta.dropped + ' dropped' : '';
    const untimed = meta.untimed_vehicles ? ' · ' + meta.untimed_vehicles + ' detections without UTC' : '';
    set('analytics-status', storage + ' · ' + clock + queued + missed + untimed);

    const hourly = periods(bins, 'hour');
    const peak = hourly.reduce((best, point) => point.vehicles > (best?.vehicles || 0) ? point : best, null);
    set('analytics-peak', peak ? hourLabel.format(peak.time) : '—');
    if (peak) set('analytics-peak-note', dayLabel.format(peak.time) + ' · ' + peak.vehicles + ' detections');
    const comparable = hourly.filter(point => point.samples >= 108);
    const quiet = comparable.reduce((best, point) => !best || point.vehicles < best.vehicles ? point : best, null);
    const comparablyBusy = comparable.reduce((best, point) => !best || point.vehicles > best.vehicles ? point : best, null);
    const redPeak = hourly.reduce((best, point) => point.crossings > (best?.crossings || 0) ? point : best, null);
    const compare = comparable.length >= 2 ? 'Well-sampled hours · ' + comparablyBusy.vehicles +
      ' detections at ' + localDate.format(comparablyBusy.time) + ' vs ' + quiet.vehicles +
      ' at ' + localDate.format(quiet.time) + '.' : 'At least two well-sampled hours are needed for a peak and low comparison.';
    const red = redPeak ? ' Most possible violations · ' + redPeak.crossings + ' at ' + localDate.format(redPeak.time) + '.' : '';
    set('analytics-comparison', compare + red);
    const period = element('analytics-period').value;
    renderCharts(periods(bins, period), period);

    const rows = [
      ['N–S physical arrivals', m => m.vehicles],
      ['N–S simulated arrivals', m => m.simulated[0]],
      ['E–W simulated arrivals', m => m.simulated[1]],
      ['Signal changes', m => m.transitions],
      ['Mean completed green · N–S', m => seconds(m.green_ms[0], m.greens[0])],
      ['Mean completed green · E–W', m => seconds(m.green_ms[1], m.greens[1])],
      ['Mean completed green · low demand (0–2)', m => seconds(m.load_green_ms[0], m.load_greens[0])],
      ['Mean completed green · high demand (3+)', m => seconds(m.load_green_ms[1], m.load_greens[1])],
      ['Last phase change pending demand · N–S / E–W', m => m.pending.join(' / ')],
      ['Emergency requests · red / yellow / green', m => m.emergency.slice(1).join(' / ')],
      ['Mean response to priority green', m => seconds(m.priority_ms, m.priorities)],
      ['Priority greens reached', m => m.priorities]
    ];
    populate('analytics-modes', rows.map(([label, metric]) => [label, ...meta.modes.map(metric)]));
    const r = meta.reliability;
    set('analytics-reliability', [
      integer.format(r.valid_echoes) + ' valid echoes', integer.format(r.missing_echoes) + ' missed echoes',
      integer.format(r.frames_received) + ' frames received', integer.format(r.frames_processed) + ' processed',
      integer.format(r.decode_errors) + ' decode errors', integer.format(r.camera_errors) + ' UVC errors',
      integer.format(r.recoveries) + ' UVC recoveries'
    ].join(' · '));

    populate('analytics-events', events.slice().reverse().map(event => [
      event.event_id,
      event.timestamp_utc === null ? 'Session ' + event.session + ' · +' + (event.uptime_ms / 1000).toFixed(1) + ' s'
        : localDate.format(event.timestamp_utc),
      names[event.event_type] || event.event_type,
      event.approach === 'north_south' ? 'N–S' : event.approach === 'east_west' ? 'E–W' : '—',
      event.signal_state === 'off' ? '—' : event.signal_state,
      event.evidence_available ? evidenceLink(event) : '—'
    ]));
  }

  async function refresh() {
    if (busy || illustrative || panel.hidden || document.hidden) return;
    busy = true;
    try {
      const meta = await fetchData();
      if (!meta.clock_synced) await syncClock();
      const evidenceChanged = !cached || meta.session !== cached.session ||
        meta.evidence_revision !== cached.evidenceRevision || meta.clock_synced !== cached.clockSynced;
      const snapshots = evidenceChanged ? await fetchData('snapshots') : cached.snapshots;
      if (!cached || meta.last_id !== cached.lastId || meta.session !== cached.session) {
        const bins = await fetchData('bins');
        const events = await fetchData('events');
        cached = {lastId: meta.last_id, session: meta.session, bins, events};
      } else if (evidenceChanged) {
        cached.events = await fetchData('events');
      }
      cached.snapshots = snapshots;
      cached.evidenceRevision = meta.evidence_revision;
      cached.clockSynced = meta.clock_synced;
      if (!illustrative) {
        renderSnapshots(snapshots, meta.clock_synced);
        render(meta, cached.bins, cached.events);
      }
    } catch {
      if (!illustrative) set('analytics-status', 'The analytics log is temporarily unavailable.');
    } finally {
      busy = false;
    }
  }

  function setSource(example) {
    illustrative = example;
    element('analytics-live').setAttribute('aria-pressed', String(!example));
    element('analytics-example').setAttribute('aria-pressed', String(example));
    element('analytics-live-details').hidden = example;
    element('analytics-evidence-link').hidden = example;
    element('analytics-export').hidden = example;
    element('analytics-period').disabled = example;
    if (example) showIllustrative();
    else {
      set('analytics-status', 'Loading measurements from the ESP32.');
      for (const id of ['analytics-vehicles', 'analytics-crossings', 'analytics-rate', 'analytics-peak']) set(id, '—');
      for (const id of ['analytics-vehicles-note', 'analytics-crossings-note', 'analytics-covered', 'analytics-peak-note',
        'analytics-point', 'analytics-comparison']) set(id, '');
      set('analytics-chart-source', 'Loading physical detections');
      for (const note of document.querySelectorAll('.analytics-chart-note')) note.textContent = '';
      for (const id of ['plot-volume', 'plot-red', 'plot-frequency', 'plot-cumulative']) element(id).replaceChildren();
      refresh();
    }
  }

  element('analytics-live').addEventListener('click', () => setSource(false));
  element('analytics-example').addEventListener('click', () => setSource(true));
  element('analytics-period').addEventListener('change', () => {
    const period = element('analytics-period').value;
    if (cached && !illustrative) renderCharts(periods(cached.bins, period), period);
  });
  new MutationObserver(refresh).observe(panel, {attributes: true, attributeFilter: ['hidden']});
  document.addEventListener('visibilitychange', refresh);
  syncClock();
  setInterval(refresh, 10000);
})();
