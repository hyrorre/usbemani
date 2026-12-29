'use strict';
const $ = id => document.getElementById(id);
const names = ['1','2','3','4','5','6','7','E1','E2','E3','E4'];
const header = [77, 53, 82, 1]; // M5R + protocol version
const defaults = i => ({button:i+1, ap:10, rp:5, repeat:5});
let keys = names.map((_,i) => defaults(i));
let selected = 0, device = null, busy = false, dirty = false, temporary = false;
let calibration = null, latest = null;
const keyButtons = [], channels = [];

function message(text, error = false) {
  $('message').textContent = text;
  $('message').classList.toggle('error', error);
}

function status() {
  const online = !!device;
  $('status').textContent = online ? '接続中' : '未接続';
  $('status').classList.toggle('online', online);
  $('connect').textContent = online ? '切断' : 'USB 接続';
  $('connect').disabled = busy;
  for (const id of ['apply','save','read','calibrate']) $(id).disabled = !online || busy;
  $('changes').textContent = busy ? '通信中…' : !online ? 'プレビュー' :
    dirty ? '未適用の変更あり' : temporary ? '一時適用中・未保存' : '本体と同期済み';
  document.querySelector('.panels').inert = busy;
}

function changed() {
  dirty = true;
  status();
}

for (let i = 0; i <= 13; i++) $('mapping').add(new Option(i ? 'ボタン ' + i : '無効', i));
names.forEach((name,i) => {
  const button = document.createElement('button');
  button.className = 'key' + (i >= 7 ? ' extra' : i % 2 ? ' dark' : '');
  button.style.gridRow = i >= 7 ? 1 : i % 2 ? 2 : 3;
  button.style.gridColumn = (i >= 7 ? (i-7)*2 + 1 : i+1) + ' / span 2';
  button.textContent = name;
  button.onclick = () => { selected = i; render(); };
  $('keys').append(button);
  keyButtons.push(button);
  const channel = document.createElement('div');
  channel.className = 'channel';
  channel.innerHTML = '<div><i></i></div>';
  channel.append(name);
  $('monitor').append(channel);
  channels.push(channel);
});

function control(prop, label, min, max) {
  const block = document.createElement('div');
  block.className = 'control';
  block.innerHTML = '<div class="line"><label for="' + prop + '">' + label +
    '</label><span><input type="number" id="' + prop + '">%</span></div><input type="range">';
  const [number, slider] = block.querySelectorAll('input');
  slider.setAttribute('aria-label', block.querySelector('label').textContent);
  for (const input of [number, slider]) {
    input.min = min;
    input.max = max;
    input.value = keys[selected][prop];
    input.oninput = () => {
      if (!input.value || !input.validity.valid) return;
      keys[selected][prop] = input.valueAsNumber;
      (input === number ? slider : number).value = input.value;
      if (prop === 'ap' && !keys[selected].repeat) {
        const key = keys[selected];
        key.rp = Math.min(key.rp, key.ap-1);
        for (const el of $('rp').closest('.control').querySelectorAll('input')) {
          el.max = key.ap-1;
          el.value = key.rp;
        }
      }
      changed();
    };
    input.onchange = () => { input.value = keys[selected][prop]; };
    input.onblur = input.onchange;
  }
  $('controls').append(block);
}

function render() {
  const key = keys[selected];
  keyButtons.forEach((button,i) => {
    button.setAttribute('aria-pressed', i === selected);
    button.title = keys[i].button ? 'ボタン ' + keys[i].button : '無効';
  });
  $('selected').textContent = selected < 7 ? 'KEY ' + names[selected] : names[selected];
  $('mapping').value = key.button;
  $('rapid').checked = !!key.repeat;
  $('controls').replaceChildren();
  control('ap','<b>AP</b>初回の押下点',1,100);
  if (key.repeat) {
    control('rp','<b>RP</b>解除する戻り幅',1,100);
    control('repeat','再入力の押し込み幅',1,100);
    $('hint').textContent = '押し込んだ位置からの戻り幅と、戻した位置からの押し込み幅で判定します。';
  } else {
    control('rp','<b>RP</b>解除点',0,key.ap-1);
    $('hint').textContent = '固定モードでは RP を AP より浅く設定します。AP を下げると RP も必要に応じて下がります。';
  }
  displayReading();
  status();
}

$('mapping').onchange = e => {
  keys[selected].button = Number(e.target.value);
  keyButtons[selected].title = e.target.selectedOptions[0].textContent;
  changed();
};
$('rapid').onchange = e => {
  const key = keys[selected];
  key.repeat = e.target.checked ? 5 : 0;
  key.rp = key.repeat ? Math.max(1,key.rp) : Math.min(key.rp,key.ap-1);
  changed();
  render();
};
$('reset').onclick = () => { keys[selected] = defaults(selected); changed(); render(); };
$('copy').onclick = () => {
  const source = keys[selected];
  keys = keys.map(key => ({...source, button:key.button}));
  changed();
  message('割り当てを維持して、全キーに判定設定をコピーしました。');
};

// Serialize SET/GET pairs. The firmware has one response slot, shared with monitoring.
let queue = Promise.resolve();
function request(id, payload = []) {
  const target = device;
  const run = async () => {
    if (!target || target !== device) throw Error('接続が切れました。');
    const packet = new Uint8Array(63);
    packet[0] = id;
    packet.set(payload,1);
    await target.sendFeatureReport(255,packet);
    const view = await target.receiveFeatureReport(255);
    if (target !== device) throw Error('接続が切れました。');
    let bytes = new Uint8Array(view.buffer, view.byteOffset, view.byteLength);
    if (bytes.length === 64 && bytes[0] === 255) bytes = bytes.subarray(1);
    if (bytes.length !== 63 || bytes[0] !== 0)
      throw Error('応答が正しくありません。mini-5 の対応ファームと設定値を確認してください。');
    return bytes.slice(1);
  };
  const result = queue.then(run);
  queue = result.catch(() => {});
  return result;
}

function checkHeader(data) {
  if (!header.every((value,i) => data[i] === value))
    throw Error('このファームウェアは mini-5 設定に対応していません。');
}

async function readSettings() {
  const data = await request(0x10);
  checkHeader(data);
  const next = names.map((_,i) => {
    const [button,ap,rp,repeat] = data.slice(4+i*4,8+i*4);
    if (button > 13 || !ap || ap > 100 || rp > 100 || repeat > 100 || (repeat ? !rp : rp >= ap))
      throw Error('本体の設定値が範囲外です。');
    return {button,ap,rp,repeat};
  });
  const up = await request(1,[0]), down = await request(1,[1]);
  const word = (a,i) => a[2*i] + 256*a[2*i+1];
  const missing = names.filter((_,i) => word(up,i) === word(down,i) ||
    word(up,i) > 4095 || word(down,i) > 4095);
  temporary = !!data[48];
  keys = next;
  dirty = false;
  render();
  message(missing.length ? '未校正のキーがあります。センサー校正を実行してください。' :
    '本体の設定を読み込みました。', !!missing.length);
}

async function apply(save) {
  const payload = header.concat(keys.flatMap(k => [k.button,k.ap,k.rp,k.repeat]));
  const response = await request(0x11,payload);
  if (!payload.every((v,i) => v === response[i])) throw Error('適用結果が一致しません。再読込してください。');
  dirty = false;
  temporary = !!response[48];
  if (save) {
    const stored = await request(0x12,header);
    if (!payload.every((v,i) => v === stored[i])) throw Error('保存結果を確認できません。');
    temporary = false;
  }
  message(save ? '設定と校正値を本体に保存しました。' : temporary ?
    '電源を切るまで一時適用します。残すには本体に保存してください。' : '本体の設定に変更はありません。');
}

async function perform(action) {
  if (busy) return;
  busy = true;
  status();
  try { await action(); }
  catch (err) { message(err.name === 'NotFoundError' ? 'デバイスが選択されませんでした。' : err.message,true); }
  finally { busy = false; status(); }
}

function disconnected() {
  device = null;
  calibration = latest = null;
  temporary = false;
  $('wizard').close();
  displayReading();
  status();
  message('切断しました。再接続時に本体から設定を読み込みます。');
}
navigator.hid?.addEventListener('disconnect', event => {
  if (event.device === device) disconnected();
});
$('connect').onclick = () => perform(async () => {
  if (device) {
    await device.close();
    disconnected();
    return;
  }
  if (!navigator.hid) throw Error('PC 版 Chrome / Edge で HTTPS または localhost から開いてください。');
  const [target] = await navigator.hid.requestDevice({filters:[{vendorId:0x0573,productId:0x9a9b}]});
  if (!target) return;
  await target.open();
  device = target;
  try { await readSettings(); }
  catch (err) {
    disconnected();
    await target.close().catch(() => {});
    throw err;
  }
});
$('read').onclick = () => perform(readSettings);
$('apply').onclick = () => perform(() => apply(false));
$('save').onclick = () => perform(() => apply(true));

function displayReading() {
  $('reading').textContent = latest ? names[selected] + ' · ' + latest.depth[selected] + '%' : '—';
  channels.forEach((el,i) => {
    const on = !!(latest?.mask & (1 << i));
    el.querySelector('i').style.height = (latest?.depth[i] ?? 0) + '%';
    el.classList.toggle('on',on);
    keyButtons[i].classList.toggle('on',on);
  });
}

async function monitor() {
  if (device && !busy) {
    const target = device;
    try {
      const data = await request(0x13);
      latest = {
        raw:names.map((_,i) => data[i*3] + 256*data[i*3+1]),
        depth:names.map((_,i) => Math.round(data[i*3+2]*100/255)),
        mask:data[33] + 256*data[34]
      };
      displayReading();
      if (calibration) capture(latest.raw);
    } catch (err) {
      if (device === target) {
        disconnected();
        await target.close().catch(() => {});
        message('入力を読み取れません。USB を再接続してください。',true);
      }
    }
  }
  setTimeout(monitor,40);
}

$('calibrate').onclick = () => {
  $('step').textContent = 'すべてのキーから手を離し、測定開始を押してください。';
  $('next').textContent = '測定開始';
  $('next').disabled = false;
  $('progress').replaceChildren();
  $('wizard').showModal();
};
$('cancel').onclick = () => $('wizard').close();
$('wizard').onclose = () => { calibration = null; };
$('next').onclick = () => {
  if (!calibration) {
    calibration = {samples:[], up:null, down:null};
    $('step').textContent = '静止位置を測定中です。キーに触れないでください。';
    $('next').disabled = true;
    return;
  }
  const {up,down} = calibration;
  const bytes = value => [value & 255,value >> 8];
  const payload = header.concat(up.flatMap((value,i) => bytes(value).concat(bytes(down[i]))));
  $('wizard').close();
  perform(async () => {
    await request(0x14,payload);
    temporary = true;
    message('校正値を一時適用しました。入力を確認して「本体に保存」を押してください。');
  });
};

function capture(raw) {
  const c = calibration;
  c.samples.push(raw);
  const count = c.up ? 3 : 12;
  if (c.samples.length < count) return;
  const mean = names.map((_,i) => Math.round(c.samples.reduce((sum,row) => sum+row[i],0)/count));
  if (!c.up) {
    c.up = mean;
    c.down = mean.slice();
    c.samples = [];
    $('step').textContent = '全11キーを順に底まで押し、各キーを約 0.5 秒保持して離してください。緑は動きを検出したキーです。全キーが緑になったら、手を離して校正値を適用してください。';
    $('next').textContent = '校正値を適用';
    for (const name of names) {
      const el = document.createElement('span');
      el.textContent = name;
      $('progress').append(el);
    }
    return;
  }
  c.samples.shift();
  let complete = true;
  mean.forEach((value,i) => {
    const delta = v => Math.abs(v-c.up[i]);
    if (delta(value) > delta(c.down[i])) c.down[i] = value;
    const found = delta(c.down[i]) >= 32;
    $('progress').children[i].classList.toggle('done',found);
    // Reject an upside-down capture (e.g. a held key during baseline sampling).
    complete &&= found && delta(value) <= Math.max(8,delta(c.down[i]) * 0.1);
  });
  $('next').disabled = !complete;
}

render();
monitor();
