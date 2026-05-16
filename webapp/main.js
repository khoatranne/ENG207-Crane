const SERVICE_UUID = "19b10000-e8f2-537e-4f6c-d104768a1214";
const STATUS_CHAR_UUID = "19b10001-e8f2-537e-4f6c-d104768a1214";
const CMD_CHAR_UUID = "19b10002-e8f2-537e-4f6c-d104768a1214";

let bleDevice = null;
let cmdCharacteristic = null;
let statusCharacteristic = null;

// UI Elements
const connectBtn = document.getElementById('connectBtn');
const modeVal = document.getElementById('modeVal');
const e1Val = document.getElementById('e1Val');
const e2Val = document.getElementById('e2Val');
const m1Val = document.getElementById('m1Val');
const m2Val = document.getElementById('m2Val');
const terminal = document.getElementById('terminal');

// Calibration Elements
const m1MinDisplay = document.getElementById('m1MinDisplay');
const m1MaxDisplay = document.getElementById('m1MaxDisplay');
const m2MinDisplay = document.getElementById('m2MinDisplay');
const m2MaxDisplay = document.getElementById('m2MaxDisplay');

// Sliders
const m1TargetSlider = document.getElementById('m1TargetSlider');
const m1TargetVal = document.getElementById('m1TargetVal');
const m1LiveSlider = document.getElementById('m1LiveSlider');
const m1LiveVal = document.getElementById('m1LiveVal');

const m2TargetSlider = document.getElementById('m2TargetSlider');
const m2TargetVal = document.getElementById('m2TargetVal');
const m2LiveSlider = document.getElementById('m2LiveSlider');
const m2LiveVal = document.getElementById('m2LiveVal');

const stopBtn = document.getElementById('stopBtn');
const zeroBtn = document.getElementById('zeroBtn');

// State
let e1 = 0, e2 = 0;
let m1Min = null, m1Max = null;
let m2Min = null, m2Max = null;

function log(msg) {
    const div = document.createElement('div');
    div.textContent = `[${new Date().toLocaleTimeString()}] ${msg}`;
    terminal.appendChild(div);
    terminal.scrollTop = terminal.scrollHeight;
    console.log(msg);
}

connectBtn.addEventListener('click', async () => {
    if (bleDevice && bleDevice.gatt.connected) {
        bleDevice.gatt.disconnect();
    } else {
        await connectBLE();
    }
});

async function connectBLE() {
    try {
        log('Requesting BLE Device...');
        bleDevice = await navigator.bluetooth.requestDevice({
            filters: [{ namePrefix: 'Crane_ESP32' }],
            optionalServices: [SERVICE_UUID]
        });

        bleDevice.addEventListener('gattserverdisconnected', onDisconnected);

        log('Connecting to GATT Server...');
        const server = await bleDevice.gatt.connect();

        log('Getting Service...');
        const service = await server.getPrimaryService(SERVICE_UUID);

        log('Getting Characteristics...');
        statusCharacteristic = await service.getCharacteristic(STATUS_CHAR_UUID);
        cmdCharacteristic = await service.getCharacteristic(CMD_CHAR_UUID);

        log('Starting Notifications...');
        await statusCharacteristic.startNotifications();
        statusCharacteristic.addEventListener('characteristicvaluechanged', handleStatusUpdate);

        connectBtn.textContent = 'Disconnect BLE';
        connectBtn.classList.remove('primary');
        connectBtn.classList.add('danger');
        modeVal.textContent = 'Manual';
        
        log('Connected!');

    } catch (error) {
        log('Error: ' + error);
    }
}

function onDisconnected() {
    log('Device Disconnected');
    connectBtn.textContent = 'Connect BLE';
    connectBtn.classList.add('primary');
    connectBtn.classList.remove('danger');
    modeVal.textContent = 'Disconnected';
    statusBuffer = "";
    
    // Reset UI
    e1Val.textContent = '0';
    e2Val.textContent = '0';
    m1Val.textContent = '0';
    m2Val.textContent = '0';
    e1 = 0;
    e2 = 0;
}

let statusBuffer = "";

function handleStatusUpdate(event) {
    const value = event.target.value;
    const decoder = new TextDecoder('utf-8');
    const chunk = decoder.decode(value);
    
    statusBuffer += chunk;
    
    let newlineIndex;
    while ((newlineIndex = statusBuffer.indexOf('\n')) !== -1) {
        const line = statusBuffer.substring(0, newlineIndex);
        statusBuffer = statusBuffer.substring(newlineIndex + 1);
        
        try {
            if(line.trim() === "") continue;
            const data = JSON.parse(line);
            updateUI(data);
        } catch (e) {
            log('Parse error: ' + e + " on string: " + line);
        }
    }
}

function updateUI(data) {
    if (data.e1 !== undefined) {
        e1 = data.e1;
        e1Val.textContent = e1;
        updateLiveSlider(1);
    }
    if (data.e2 !== undefined) {
        e2 = data.e2;
        e2Val.textContent = e2;
        updateLiveSlider(2);
    }
    if (data.m1 !== undefined) m1Val.textContent = data.m1;
    if (data.m2 !== undefined) m2Val.textContent = data.m2;
    if (data.mode !== undefined) {
        modeVal.textContent = data.mode.charAt(0).toUpperCase() + data.mode.slice(1);
    }
}

function updateLiveSlider(motor) {
    if (motor === 1 && m1Min !== null && m1Max !== null) {
        let range = m1Max - m1Min;
        if (range !== 0) {
            let p = ((e1 - m1Min) / range) * 100;
            p = Math.max(0, Math.min(100, p));
            m1LiveSlider.value = p;
            m1LiveVal.textContent = p.toFixed(1) + '%';
        }
    } else if (motor === 2 && m2Min !== null && m2Max !== null) {
        let range = m2Max - m2Min;
        if (range !== 0) {
            let p = ((e2 - m2Min) / range) * 100;
            p = Math.max(0, Math.min(100, p));
            m2LiveSlider.value = p;
            m2LiveVal.textContent = p.toFixed(1) + '%';
        }
    }
}

async function sendCommand(cmdObj) {
    if (!cmdCharacteristic) {
        log('Not connected');
        return;
    }
    try {
        const cmdStr = JSON.stringify(cmdObj) + "\n";
        const encoder = new TextEncoder();
        const data = encoder.encode(cmdStr);
        await cmdCharacteristic.writeValueWithoutResponse(data);
        log('Sent: ' + cmdStr.trim());
    } catch (error) {
        log('Send Error: ' + error);
    }
}

// Calibration Functions
window.stepMotor = function(motor, step) {
    let t1 = (motor === 1) ? (e1 + step) : e1;
    let t2 = (motor === 2) ? (e2 + step) : e2;
    sendCommand({ cmd: "target", t1: t1, t2: t2 });
};

window.setMin = function(motor) {
    if (motor === 1) {
        m1Min = e1;
        m1MinDisplay.textContent = m1Min;
    } else {
        m2Min = e2;
        m2MinDisplay.textContent = m2Min;
    }
    checkEnableSliders();
};

window.setMax = function(motor) {
    if (motor === 1) {
        m1Max = e1;
        m1MaxDisplay.textContent = m1Max;
    } else {
        m2Max = e2;
        m2MaxDisplay.textContent = m2Max;
    }
    checkEnableSliders();
};

function checkEnableSliders() {
    if (m1Min !== null && m1Max !== null) {
        m1TargetSlider.disabled = false;
        updateLiveSlider(1); // initialize live view
    }
    if (m2Min !== null && m2Max !== null) {
        m2TargetSlider.disabled = false;
        updateLiveSlider(2);
    }
}

// Control Sliders
m1TargetSlider.addEventListener('input', (e) => {
    let pct = parseFloat(e.target.value);
    m1TargetVal.textContent = pct.toFixed(1) + '%';
});

m1TargetSlider.addEventListener('change', (e) => {
    if (m1Min !== null && m1Max !== null) {
        let pct = parseFloat(e.target.value) / 100.0;
        let target = Math.round(m1Min + (m1Max - m1Min) * pct);
        sendCommand({ cmd: "target", t1: target, t2: e2 });
    }
});

m2TargetSlider.addEventListener('input', (e) => {
    let pct = parseFloat(e.target.value);
    m2TargetVal.textContent = pct.toFixed(1) + '%';
});

m2TargetSlider.addEventListener('change', (e) => {
    if (m2Min !== null && m2Max !== null) {
        let pct = parseFloat(e.target.value) / 100.0;
        let target = Math.round(m2Min + (m2Max - m2Min) * pct);
        sendCommand({ cmd: "target", t1: e1, t2: target });
    }
});

stopBtn.addEventListener('click', () => {
    sendCommand({ cmd: "stop" });
});

zeroBtn.addEventListener('click', () => {
    sendCommand({ cmd: "zero" });
    // Also reset calibration visually if they zero encoders, as min/max would be invalid.
    m1Min = m1Max = m2Min = m2Max = null;
    m1MinDisplay.textContent = "Not set";
    m1MaxDisplay.textContent = "Not set";
    m2MinDisplay.textContent = "Not set";
    m2MaxDisplay.textContent = "Not set";
    
    m1TargetSlider.disabled = true;
    m2TargetSlider.disabled = true;
    
    m1LiveSlider.value = 0; m1LiveVal.textContent = "0%";
    m2LiveSlider.value = 0; m2LiveVal.textContent = "0%";
    m1TargetSlider.value = 0; m1TargetVal.textContent = "0%";
    m2TargetSlider.value = 0; m2TargetVal.textContent = "0%";
});
